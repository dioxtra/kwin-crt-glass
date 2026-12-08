// SPDX-License-Identifier: GPL-2.0-or-later
#include "crteffect.h"
#include "crtshader.h"

#include <core/output.h>
#include <core/rect.h>
#include <core/region.h>
#include <core/rendertarget.h>
#include <core/renderviewport.h>
#include <effect/effecthandler.h>
#include <effect/effectwindow.h>
#include <opengl/glutils.h>

#include <KConfigGroup>
#include <KGlobalAccel>
#include <KSharedConfig>

#include <QAction>
#include <QMatrix4x4>
#include <QVector2D>

#include <algorithm>

namespace KWin
{

CrtEffect::CrtEffect()
{
    QAction *toggleAction = new QAction(this);
    toggleAction->setObjectName(QStringLiteral("ToggleCRTGlass"));
    toggleAction->setText(QStringLiteral("CRT Glass: Toggle"));
    const QList<QKeySequence> toggleShortcut{QKeySequence(Qt::META | Qt::CTRL | Qt::Key_C)};
    KGlobalAccel::self()->setDefaultShortcut(toggleAction, toggleShortcut);
    KGlobalAccel::self()->setShortcut(toggleAction, toggleShortcut);
    connect(toggleAction, &QAction::triggered, this, &CrtEffect::toggle);

    QAction *presetAction = new QAction(this);
    presetAction->setObjectName(QStringLiteral("NextCRTGlassPreset"));
    presetAction->setText(QStringLiteral("CRT Glass: Next Preset"));
    const QList<QKeySequence> presetShortcut{QKeySequence(Qt::META | Qt::CTRL | Qt::Key_X)};
    KGlobalAccel::self()->setDefaultShortcut(presetAction, presetShortcut);
    KGlobalAccel::self()->setShortcut(presetAction, presetShortcut);
    connect(presetAction, &QAction::triggered, this, &CrtEffect::nextPreset);

    connect(effects, &EffectsHandler::screenRemoved, this, [this](LogicalOutput *screen) {
        effects->makeOpenGLContextCurrent();
        m_offscreen.erase(screen);
    });

    reconfigure(ReconfigureAll);
}

CrtEffect::~CrtEffect()
{
    effects->makeOpenGLContextCurrent();
    m_offscreen.clear();
    m_shader.reset();
}

bool CrtEffect::supported()
{
    return effects->isOpenGLCompositing();
}

void CrtEffect::reconfigure(ReconfigureFlags)
{
    KSharedConfig::Ptr config = KSharedConfig::openConfig(QStringLiteral("kwinrc"));
    config->reparseConfiguration();
    const KConfigGroup group = config->group(QLatin1String(CrtGlass::kGroup));

    m_params = CrtGlass::readParams(group, &m_preset);
    m_disableOnFullscreen = group.readEntry(CrtGlass::kFullscreenKey, CrtGlass::kFullscreenDefault);

    effects->addRepaintFull();
}

bool CrtEffect::isActive() const
{
    return m_enabled && !m_shaderFailed;
}

bool CrtEffect::blocksDirectScanout() const
{
    // With auto-off on, a fullscreen window is shown untouched anyway, so let
    // KWin scan it out directly (lower latency for games and video).
    return !m_disableOnFullscreen;
}

bool CrtEffect::isBypassed(LogicalOutput *screen) const
{
    if (!m_disableOnFullscreen || !screen) {
        return false;
    }
    const Rect screenRect = screen->geometry();
    const QList<EffectWindow *> stack = effects->stackingOrder();
    // Look at the topmost real window on this screen; docks, OSDs, popups and
    // notifications are ignored.
    for (auto it = stack.crbegin(); it != stack.crend(); ++it) {
        const EffectWindow *w = *it;
        if (w->isDeleted() || w->isMinimized() || !w->isOnCurrentDesktop() || !w->isVisible()) {
            continue;
        }
        if (!w->isNormalWindow() && !w->isDialog()) {
            continue;
        }
        if (w->screen() != screen) {
            continue;
        }
        // Borderless "fullscreen" windows that just cover the output count too.
        return w->isFullScreen() || w->frameGeometry().contains(RectF(screenRect));
    }
    return false;
}

bool CrtEffect::isAnimated() const
{
    return m_params.noise > 0.0f || m_params.flicker > 0.0f;
}

void CrtEffect::toggle()
{
    m_enabled = !m_enabled;
    effects->addRepaintFull();
}

void CrtEffect::nextPreset()
{
    const auto &list = CrtGlass::presets();
    auto it = std::find_if(list.begin(), list.end(), [this](const CrtGlass::Preset &p) {
        return m_preset == QLatin1String(p.name);
    });
    const CrtGlass::Preset &next = (it == list.end() || std::next(it) == list.end()) ? list.front() : *std::next(it);

    // Switching presets drops the per-key overrides so the preset shows as designed.
    KSharedConfig::Ptr config = KSharedConfig::openConfig(QStringLiteral("kwinrc"));
    KConfigGroup group = config->group(QLatin1String(CrtGlass::kGroup));
    CrtGlass::clearOverrides(group);
    group.writeEntry(CrtGlass::kPresetKey, QString::fromLatin1(next.name));
    config->sync();

    m_enabled = true;
    reconfigure(ReconfigureAll);
}

bool CrtEffect::ensureShader()
{
    if (m_shader) {
        return true;
    }
    if (m_shaderFailed) {
        return false;
    }

    const QByteArray core(kCrtFragmentShader);
    m_shader = ShaderManager::instance()->generateCustomShader(ShaderTrait::MapTexture, QByteArray(), core);

    if (!m_shader) {
        // Fall back to legacy GLSL for drivers without core-profile shaders.
        QByteArray legacy = core;
        legacy.replace("#version 140", "");
        legacy.replace("in vec2 texcoord0;", "varying vec2 texcoord0;");
        legacy.replace("out vec4 fragColor;", "");
        legacy.replace("fragColor", "gl_FragColor");
        legacy.replace("texture(", "texture2D(");
        m_shader = ShaderManager::instance()->generateCustomShader(ShaderTrait::MapTexture, QByteArray(), legacy);
    }

    if (!m_shader) {
        qWarning("kwin-crt: failed to compile the CRT shader, disabling the effect");
        m_shader.reset();
        m_shaderFailed = true;
        return false;
    }
    return true;
}

CrtEffect::Offscreen *CrtEffect::ensureOffscreen(LogicalOutput *screen, const QSize &size)
{
    Offscreen &data = m_offscreen[screen];
    if (!data.texture || data.texture->size() != size) {
        data.framebuffer.reset();
        data.texture = GLTexture::allocate(GL_RGBA8, size);
        if (!data.texture) {
            return nullptr;
        }
        data.texture->setFilter(GL_LINEAR);
        data.texture->setWrapMode(GL_CLAMP_TO_EDGE);
        data.framebuffer = std::make_unique<GLFramebuffer>(data.texture.get());
        if (!data.framebuffer->valid()) {
            data.framebuffer.reset();
            data.texture.reset();
            return nullptr;
        }
    }
    return &data;
}

void CrtEffect::prePaintScreen(ScreenPrePaintData &data)
{
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - m_startTime);
    m_time = float(elapsed.count() % 3600000) / 1000.0f;

    if (isBypassed(data.screen)) {
        effects->prePaintScreen(data);
        return;
    }

    // The warp moves pixels around, so partial repaints would leave stale areas.
    data.mask |= PAINT_SCREEN_TRANSFORMED;
    data.paint = Region::infinite();
    effects->prePaintScreen(data);
}

void CrtEffect::postPaintScreen()
{
    effects->postPaintScreen();
    if (isAnimated()) {
        // Noise and flicker need a new frame every refresh, except on screens
        // showing a fullscreen window untouched.
        const QList<LogicalOutput *> screens = effects->screens();
        for (LogicalOutput *screen : screens) {
            if (!isBypassed(screen)) {
                effects->addRepaint(screen->geometry());
            }
        }
    }
}

bool CrtEffect::paintScreen(const RenderTarget &renderTarget, const RenderViewport &viewport, int mask, const Region &deviceRegion, LogicalOutput *screen)
{
    if (isBypassed(screen)) {
        return effects->paintScreen(renderTarget, viewport, mask, deviceRegion, screen);
    }

    const QSize size = viewport.deviceSize();
    Offscreen *offscreen = ensureShader() ? ensureOffscreen(screen, size) : nullptr;
    if (!offscreen) {
        return effects->paintScreen(renderTarget, viewport, mask, deviceRegion, screen);
    }

    // 1. Render the whole desktop into our own texture.
    RenderTarget offscreenTarget(offscreen->framebuffer.get(), renderTarget.colorDescription());
    RenderViewport offscreenViewport(viewport.renderRect(), viewport.scale(), offscreenTarget, QPoint(0, 0));
    GLFramebuffer::pushFramebuffer(offscreen->framebuffer.get());
    const bool ok = effects->paintScreen(offscreenTarget, offscreenViewport, mask, Region::infinite(), screen);
    GLFramebuffer::popFramebuffer();
    if (!ok) {
        return false; // GPU reset: stop rendering right away
    }

    // 2. Draw it back through the CRT shader. The shader writes opaque pixels
    // everywhere (black outside the tube), so no clear is needed.
    const float scale = float(viewport.scale());
    const CrtGlass::Params &p = m_params;
    const Rect deviceRect = viewport.scaledRenderRect();
    QMatrix4x4 model;
    model.translate(deviceRect.x(), deviceRect.topLeft().y());

    ShaderManager::instance()->pushShader(m_shader.get());
    m_shader->setUniform(GLShader::Mat4Uniform::ModelViewProjectionMatrix, viewport.projectionMatrix() * model);
    m_shader->setUniform("resolution", QVector2D(size.width(), size.height()));
    m_shader->setUniform("time", m_time);
    m_shader->setUniform("curvature", p.curvature);
    m_shader->setUniform("cornerRadius", p.cornerRadius * scale);
    m_shader->setUniform("bezelSize", p.bezelSize * scale);
    m_shader->setUniform("scanlineStrength", p.scanlineStrength);
    m_shader->setUniform("scanlineSize", p.scanlineSize * scale);
    m_shader->setUniform("maskStrength", p.maskStrength);
    m_shader->setUniform("maskSize", p.maskSize * scale);
    m_shader->setUniform("bloomStrength", p.bloomStrength);
    m_shader->setUniform("bloomRadius", p.bloomRadius * scale);
    m_shader->setUniform("glare", p.glare);
    m_shader->setUniform("vignette", p.vignette);
    m_shader->setUniform("brightness", p.brightness);
    m_shader->setUniform("aberration", p.aberration * scale);
    m_shader->setUniform("monochrome", p.monochrome);
    m_shader->setUniform("tint", p.tint);
    m_shader->setUniform("noise", p.noise);
    m_shader->setUniform("flicker", p.flicker);

    offscreen->texture->bind();
    offscreen->texture->render(QSizeF(deviceRect.size()));
    offscreen->texture->unbind();
    ShaderManager::instance()->popShader();
    return true;
}

} // namespace KWin

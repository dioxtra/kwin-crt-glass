// SPDX-License-Identifier: GPL-2.0-or-later
#include "crteffect.h"
#include "crtshader.h"

#include <core/output.h>
#include <core/rect.h>
#include <core/region.h>
#include <core/rendertarget.h>
#include <core/renderviewport.h>
#include <effect/effecthandler.h>
#include <opengl/glutils.h>

#include <KConfigGroup>
#include <KGlobalAccel>
#include <KSharedConfig>

#include <QAction>
#include <QMatrix4x4>
#include <QStringList>
#include <QVector2D>

#include <algorithm>
#include <array>

namespace KWin
{

namespace
{

struct Preset
{
    const char *name;
    CrtParams params;
};

CrtParams makeParams(std::initializer_list<std::pair<const char *, float>> values, QVector3D tint = {1, 1, 1})
{
    CrtParams p;
    p.tint = tint;
    for (const auto &[key, value] : values) {
        const QByteArray k(key);
        if (k == "curvature") p.curvature = value;
        else if (k == "corner") p.cornerRadius = value;
        else if (k == "bezel") p.bezelSize = value;
        else if (k == "scan") p.scanlineStrength = value;
        else if (k == "scanSize") p.scanlineSize = value;
        else if (k == "mask") p.maskStrength = value;
        else if (k == "maskSize") p.maskSize = value;
        else if (k == "bloom") p.bloomStrength = value;
        else if (k == "bloomRadius") p.bloomRadius = value;
        else if (k == "glare") p.glare = value;
        else if (k == "vignette") p.vignette = value;
        else if (k == "brightness") p.brightness = value;
        else if (k == "aberration") p.aberration = value;
        else if (k == "mono") p.monochrome = value;
        else if (k == "noise") p.noise = value;
        else if (k == "flicker") p.flicker = value;
    }
    return p;
}

// Keep in sync with preview/template.html and crt-glass.
const std::array<Preset, 6> &presets()
{
    static const std::array<Preset, 6> list{{
        {"subtle", makeParams({})},
        {"arcade", makeParams({{"curvature", 0.035f}, {"corner", 32}, {"scan", 0.40f}, {"scanSize", 4}, {"mask", 0.55f}, {"maskSize", 2},
                               {"bloom", 0.30f}, {"bloomRadius", 3}, {"glare", 0.20f}, {"vignette", 0.40f}, {"brightness", 1.45f}, {"aberration", 1.0f}})},
        {"tv", makeParams({{"curvature", 0.05f}, {"corner", 60}, {"bezel", 40}, {"scan", 0.40f}, {"scanSize", 3}, {"mask", 0.40f}, {"maskSize", 2},
                           {"bloom", 0.45f}, {"bloomRadius", 4}, {"glare", 0.60f}, {"vignette", 0.55f}, {"brightness", 1.40f}, {"aberration", 1.2f}})},
        {"retro", makeParams({{"curvature", 0.05f}, {"corner", 60}, {"bezel", 40}, {"scan", 0.45f}, {"scanSize", 3}, {"mask", 0.45f}, {"maskSize", 2},
                              {"bloom", 0.45f}, {"bloomRadius", 4}, {"glare", 0.60f}, {"vignette", 0.60f}, {"brightness", 1.45f}, {"aberration", 1.5f},
                              {"noise", 0.06f}, {"flicker", 0.08f}})},
        {"green", makeParams({{"curvature", 0.04f}, {"corner", 40}, {"scan", 0.50f}, {"mask", 0.20f}, {"bloom", 0.50f}, {"bloomRadius", 3},
                              {"glare", 0.30f}, {"vignette", 0.45f}, {"brightness", 1.30f}, {"aberration", 0.0f}, {"mono", 1.0f}},
                             {0.25f, 1.0f, 0.40f})},
        {"amber", makeParams({{"curvature", 0.04f}, {"corner", 40}, {"scan", 0.50f}, {"mask", 0.20f}, {"bloom", 0.50f}, {"bloomRadius", 3},
                              {"glare", 0.30f}, {"vignette", 0.45f}, {"brightness", 1.30f}, {"aberration", 0.0f}, {"mono", 1.0f}},
                             {1.0f, 0.62f, 0.15f})},
    }};
    return list;
}

const Preset &findPreset(const QString &name)
{
    for (const Preset &p : presets()) {
        if (name == QLatin1String(p.name)) {
            return p;
        }
    }
    return presets().front();
}

void readFloat(const KConfigGroup &group, const char *key, float &target)
{
    if (group.hasKey(key)) {
        target = float(group.readEntry(key, double(target)));
    }
}

} // namespace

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
    const KConfigGroup group = config->group(QStringLiteral("Effect-crt"));

    // Preset first, then any individual key in kwinrc overrides it.
    const QString presetName = group.readEntry("Preset", QStringLiteral("subtle"));
    const Preset &preset = findPreset(presetName);
    m_preset = QLatin1String(preset.name);
    CrtParams p = preset.params;

    readFloat(group, "Curvature", p.curvature);
    readFloat(group, "CornerRadius", p.cornerRadius);
    readFloat(group, "BezelSize", p.bezelSize);
    readFloat(group, "ScanlineStrength", p.scanlineStrength);
    readFloat(group, "ScanlineSize", p.scanlineSize);
    readFloat(group, "MaskStrength", p.maskStrength);
    readFloat(group, "MaskSize", p.maskSize);
    readFloat(group, "BloomStrength", p.bloomStrength);
    readFloat(group, "BloomRadius", p.bloomRadius);
    readFloat(group, "Glare", p.glare);
    readFloat(group, "Vignette", p.vignette);
    readFloat(group, "Brightness", p.brightness);
    readFloat(group, "Aberration", p.aberration);
    readFloat(group, "Monochrome", p.monochrome);
    readFloat(group, "Noise", p.noise);
    readFloat(group, "Flicker", p.flicker);
    if (group.hasKey("Tint")) {
        // "r,g,b" in 0..1
        const QStringList parts = group.readEntry("Tint", QString()).split(QLatin1Char(','));
        if (parts.size() == 3) {
            p.tint = QVector3D(parts[0].toFloat(), parts[1].toFloat(), parts[2].toFloat());
        }
    }

    p.scanlineSize = std::max(1.0f, p.scanlineSize);
    p.maskSize = std::max(1.0f, p.maskSize);
    p.bezelSize = std::max(0.0f, p.bezelSize);
    m_params = p;

    effects->addRepaintFull();
}

bool CrtEffect::isActive() const
{
    return m_enabled && !m_shaderFailed;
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
    const auto &list = presets();
    auto it = std::find_if(list.begin(), list.end(), [this](const Preset &p) {
        return m_preset == QLatin1String(p.name);
    });
    const Preset &next = (it == list.end() || std::next(it) == list.end()) ? list.front() : *std::next(it);

    // Switching presets drops the per-key overrides so the preset shows as designed.
    KSharedConfig::Ptr config = KSharedConfig::openConfig(QStringLiteral("kwinrc"));
    KConfigGroup group = config->group(QStringLiteral("Effect-crt"));
    group.deleteGroup();
    group.writeEntry("Preset", QString::fromLatin1(next.name));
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

    // The warp moves pixels around, so partial repaints would leave stale areas.
    data.mask |= PAINT_SCREEN_TRANSFORMED;
    data.paint = Region::infinite();
    effects->prePaintScreen(data);
}

void CrtEffect::postPaintScreen()
{
    effects->postPaintScreen();
    if (isAnimated()) {
        // Noise and flicker need a new frame every refresh.
        effects->addRepaintFull();
    }
}

bool CrtEffect::paintScreen(const RenderTarget &renderTarget, const RenderViewport &viewport, int mask, const Region &deviceRegion, LogicalOutput *screen)
{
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
    const CrtParams &p = m_params;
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

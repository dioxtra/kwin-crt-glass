// SPDX-License-Identifier: GPL-2.0-or-later
#include "crteffect.h"
#include "crtshader.h"

#include <core/colorspace.h>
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
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QMatrix4x4>
#include <QVector2D>

#include <algorithm>

namespace KWin
{

namespace
{

// Records the RetroArch shader's state for the settings page and `crt-glass status`.
void reportStatus(const char *state, const QString &message)
{
    if (qstrcmp(state, "error") == 0) {
        qWarning("kwin-crt: %s", qPrintable(message));
    }
    const QString path = CrtGlass::statusFile();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (file.open(QIODevice::WriteOnly)) {
        file.write(QByteArray(state) + '\n' + message.toUtf8() + '\n' + QDateTime::currentDateTime().toString(Qt::ISODate).toUtf8() + '\n');
        file.commit();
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

    connect(effects, &EffectsHandler::windowDeleted, this, [this](EffectWindow *window) {
        m_isGame.erase(window);
    });
    connect(effects, &EffectsHandler::screenRemoved, this, [this](LogicalOutput *screen) {
        effects->makeOpenGLContextCurrent();
        m_offscreen.erase(screen);
        m_bypassReasons.erase(screen);
        if (m_frameScreen == screen) {
            m_frameScreen = nullptr;
        }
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
    m_fullscreenMode = CrtGlass::readFullscreenMode(group);
    m_gameApps = CrtGlass::readGameApps(group);
    m_isGame.clear();
    m_disabledScreens = group.readEntry(CrtGlass::kDisabledScreensKey, QStringList());

    const bool retroArch = group.readEntry(CrtGlass::kModeKey, QStringLiteral("builtin")) == QLatin1String("retroarch");
    const QString preset = group.readEntry(CrtGlass::kShaderPresetKey, QString::fromLatin1(CrtGlass::kDefaultShaderPreset));
    const QString resolved = CrtGlass::resolveShaderPreset(preset);
    const int pixelSize = std::clamp(group.readEntry(CrtGlass::kPixelSizeKey, 1), 1, CrtGlass::kMaxPixelSize);
    if (retroArch != m_retroArch || resolved != m_shaderPreset) {
        dropShaderChains();
        m_retroArchFailed = false;
    }
    m_retroArch = retroArch;
    m_shaderPreset = resolved;
    m_pixelSize = pixelSize;
    if (m_retroArch && m_shaderPreset.isEmpty()) {
        reportStatus("error", QStringLiteral("RetroArch shader preset \"%1\" not found, using the built-in shader").arg(preset));
        m_retroArchFailed = true;
    } else if (!m_retroArch) {
        reportStatus("off", QStringLiteral("Built-in CRT Glass shader in use"));
    }

    effects->addRepaintFull();
}

void CrtEffect::dropShaderChains()
{
    effects->makeOpenGLContextCurrent();
    for (auto &[screen, offscreen] : m_offscreen) {
        offscreen.chain.reset();
        offscreen.frame = 0;
    }
}

bool CrtEffect::useRetroArch() const
{
    return m_retroArch && !m_retroArchFailed;
}

bool CrtEffect::isActive() const
{
    return m_enabled && !m_shaderFailed;
}

bool CrtEffect::blocksDirectScanout() const
{
    // Asked for the screen being painted: let a fullscreen game on it go straight
    // to the display, whatever the other monitors show.
    if (m_frameScreen) {
        return !m_frameBypassed;
    }
    // Outside a frame, block unless every screen is bypassed.
    const QList<LogicalOutput *> screens = effects->screens();
    return !std::all_of(screens.begin(), screens.end(), [this](LogicalOutput *screen) {
        return isBypassed(screen);
    });
}

bool CrtEffect::isBypassed(LogicalOutput *screen) const
{
    if (screen && screen == m_frameScreen) {
        return m_frameBypassed;
    }
    return computeBypass(screen, nullptr);
}

bool CrtEffect::computeBypass(LogicalOutput *screen, QString *reason) const
{
    if (!screen) {
        return false;
    }
    if (m_disabledScreens.contains(screen->name())) {
        if (reason) {
            *reason = QStringLiteral("turned off for this screen in the settings");
        }
        return true;
    }
    if (m_fullscreenMode == CrtGlass::FullscreenMode::Keep) {
        return false;
    }
    const Rect screenRect = screen->geometry();
    const QList<EffectWindow *> stack = effects->stackingOrder();
    // Walk down from the top. The first window that fills the screen, of any type,
    // turns the effect off: games under Wine/Proton are not always "normal"
    // windows, and some are unmanaged X11 windows. A normal window or dialog that
    // does not fill the screen keeps it on. Docks, OSDs, popups and notifications
    // are looked through.
    for (auto it = stack.crbegin(); it != stack.crend(); ++it) {
        const EffectWindow *w = *it;
        if (w->isDeleted() || w->isMinimized() || !w->isOnCurrentDesktop() || !w->isVisible()) {
            continue;
        }
        if (!w->frameGeometry().intersects(RectF(screenRect))) {
            continue;
        }
        if (w->isDesktop()) {
            return false;
        }
        if (w->isFullScreen() || w->frameGeometry().contains(RectF(screenRect))) {
            // In games mode a fullscreen video or browser keeps the CRT look.
            const bool game = isGame(w);
            if (m_fullscreenMode == CrtGlass::FullscreenMode::Games && !game) {
                if (reason) {
                    *reason = QStringLiteral("over \"%1\" (%2), not recognised as a game")
                                  .arg(w->caption().isEmpty() ? w->windowClass() : w->caption(), w->windowClass());
                }
                return false;
            }
            if (reason) {
                *reason = QStringLiteral("%1 \"%2\" (%3) fills the screen")
                              .arg(game ? QStringLiteral("game") : QStringLiteral("window"),
                                   w->caption().isEmpty() ? w->windowClass() : w->caption(), w->windowClass());
            }
            return true;
        }
        if (w->isNormalWindow() || w->isDialog()) {
            return false;
        }
    }
    return false;
}

bool CrtEffect::isGame(const EffectWindow *window) const
{
    if (const auto it = m_isGame.find(window); it != m_isGame.end()) {
        return it->second;
    }

    bool game = false;
    // windowClass() is "<resource name> <resource class>".
    const QString windowClass = window->windowClass().toLower();
    const QStringList parts = windowClass.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    for (const QString &part : parts) {
        // Proton games under Steam are steam_app_<id>; Wine windows are named after the .exe.
        if (part.startsWith(QLatin1String("steam_app_")) || part.endsWith(QLatin1String(".exe")) || part == QLatin1String("gamescope")) {
            game = true;
        }
    }
    for (const QString &app : m_gameApps) {
        if (windowClass.contains(app)) {
            game = true;
        }
    }
    // Anything Steam starts, native Linux games included, carries its game id in
    // the environment.
    if (!game && window->pid() > 0) {
        QFile envFile(QStringLiteral("/proc/%1/environ").arg(window->pid()));
        if (envFile.open(QIODevice::ReadOnly)) {
            const QList<QByteArray> vars = envFile.readAll().split('\0');
            for (const QByteArray &var : vars) {
                if ((var.startsWith("SteamGameId=") || var.startsWith("STEAM_COMPAT_APP_ID=")) && !var.endsWith("=") && !var.endsWith("=0")) {
                    game = true;
                    break;
                }
            }
        }
    }

    // A window may get its class a moment after it appears; decide again later then.
    if (!windowClass.isEmpty()) {
        m_isGame[window] = game;
    }
    return game;
}

void CrtEffect::noteBypass(LogicalOutput *screen, bool bypassed, const QString &reason)
{
    // Written only when something changes, for `crt-glass status`.
    QString state;
    if (bypassed) {
        state = QStringLiteral("effect off, ") + reason;
    } else {
        state = QStringLiteral("CRT effect drawn");
        if (!reason.isEmpty()) {
            state += QLatin1Char(' ') + reason;
        }
    }
    auto it = m_bypassReasons.find(screen);
    if (it != m_bypassReasons.end() && it->second == state) {
        return;
    }
    m_bypassReasons[screen] = state;
    QStringList lines;
    for (const auto &[output, why] : m_bypassReasons) {
        lines << output->name() + QStringLiteral(": ") + why;
    }
    const QString path = CrtGlass::statusFile() + QStringLiteral("-screens");
    QSaveFile file(path);
    if (file.open(QIODevice::WriteOnly)) {
        file.write(lines.join(QLatin1Char('\n')).toUtf8() + '\n');
        file.commit();
    }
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
    if (m_retroArch) {
        // Cycle through the well-known RetroArch presets that are installed.
        QStringList installed;
        for (const CrtGlass::KnownShader &known : CrtGlass::knownShaders()) {
            if (!CrtGlass::resolveShaderPreset(QString::fromLatin1(known.preset)).isEmpty()) {
                installed << QString::fromLatin1(known.preset);
            }
        }
        if (installed.isEmpty()) {
            return;
        }
        KSharedConfig::Ptr config = KSharedConfig::openConfig(QStringLiteral("kwinrc"));
        KConfigGroup group = config->group(QLatin1String(CrtGlass::kGroup));
        const QString current = group.readEntry(CrtGlass::kShaderPresetKey, QString::fromLatin1(CrtGlass::kDefaultShaderPreset));
        const int index = installed.indexOf(current);
        group.writeEntry(CrtGlass::kShaderPresetKey, installed.at((index + 1) % installed.size()));
        config->sync();
        m_enabled = true;
        reconfigure(ReconfigureAll);
        return;
    }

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

CrtEffect::Offscreen *CrtEffect::ensureOffscreen(LogicalOutput *screen, const QSize &size, unsigned int format)
{
    Offscreen &data = m_offscreen[screen];
    if (!data.texture || data.texture->size() != size || data.format != format) {
        data.framebuffer.reset();
        data.format = format;
        data.texture = GLTexture::allocate(format, size);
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

    QString reason;
    m_frameScreen = data.screen;
    m_frameBypassed = computeBypass(data.screen, &reason);
    if (data.screen) {
        noteBypass(data.screen, m_frameBypassed, reason);
    }
    if (m_frameBypassed) {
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
    m_frameScreen = nullptr;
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
    if (useRetroArch()) {
        return paintRetroArch(renderTarget, viewport, mask, deviceRegion, screen);
    }

    const QSize size = viewport.deviceSize();
    // Plain sRGB output fits in 8 bits. With HDR, ICC profiles or other colour
    // management KWin renders in linear light, which bands badly in 8 bits.
    const GLenum format = renderTarget.colorDescription() == ColorDescription::sRGB ? GL_RGBA8 : GL_RGBA16F;
    Offscreen *offscreen = ensureShader() ? ensureOffscreen(screen, size, format) : nullptr;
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
    m_shader->setUniform("sharpness", p.sharpness);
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

bool CrtEffect::paintRetroArch(const RenderTarget &renderTarget, const RenderViewport &viewport, int mask, const Region &deviceRegion, LogicalOutput *screen)
{
    const QSize size = viewport.deviceSize();
    Offscreen *offscreen = ensureOffscreen(screen, size, GL_RGBA8);
    if (!offscreen) {
        return effects->paintScreen(renderTarget, viewport, mask, deviceRegion, screen);
    }

    // RetroArch shaders expect gamma-encoded sRGB input, whatever the output uses.
    RenderTarget offscreenTarget(offscreen->framebuffer.get(), ColorDescription::sRGB);
    RenderViewport offscreenViewport(viewport.renderRect(), viewport.scale(), offscreenTarget, QPoint(0, 0));
    GLFramebuffer::pushFramebuffer(offscreen->framebuffer.get());
    const bool ok = effects->paintScreen(offscreenTarget, offscreenViewport, mask, Region::infinite(), screen);
    if (!ok) {
        GLFramebuffer::popFramebuffer();
        return false;
    }

    // Shrink the desktop first if asked: the shaders then draw each desktop pixel as
    // a bigger "CRT pixel", like a low-resolution console picture.
    GLTexture *input = offscreen->texture.get();
    QSize inputSize = size;
    if (m_pixelSize > 1) {
        inputSize = QSize(std::max(1, size.width() / m_pixelSize), std::max(1, size.height() / m_pixelSize));
        if (!offscreen->small || offscreen->small->size() != inputSize) {
            offscreen->smallFramebuffer.reset();
            offscreen->small = GLTexture::allocate(GL_RGBA8, inputSize);
            if (offscreen->small) {
                offscreen->small->setFilter(GL_LINEAR);
                offscreen->small->setWrapMode(GL_CLAMP_TO_EDGE);
                offscreen->smallFramebuffer = std::make_unique<GLFramebuffer>(offscreen->small.get());
            }
        }
        if (offscreen->smallFramebuffer && offscreen->smallFramebuffer->valid()) {
            offscreen->smallFramebuffer->blitFromFramebuffer(Rect(QPoint(0, 0), size), Rect(QPoint(0, 0), inputSize), GL_LINEAR);
            input = offscreen->small.get();
        } else {
            inputSize = size;
        }
    }
    GLFramebuffer::popFramebuffer();

    if (!offscreen->result || offscreen->result->size() != size) {
        offscreen->result = GLTexture::allocate(GL_RGBA8, size);
        if (!offscreen->result) {
            return false;
        }
        offscreen->result->setFilter(GL_LINEAR);
        offscreen->result->setWrapMode(GL_CLAMP_TO_EDGE);
    }

    QString error;
    if (!offscreen->chain) {
        offscreen->chain = CrtGlass::SlangChain::create(m_shaderPreset, &error);
        if (!offscreen->chain) {
            reportStatus("error", QStringLiteral("Could not load %1: %2. Using the built-in shader.").arg(m_shaderPreset, error));
            m_retroArchFailed = true;
            effects->addRepaintFull();
            return paintScreen(renderTarget, viewport, mask, deviceRegion, screen);
        }
        offscreen->frame = 0;
        reportStatus("ok", QStringLiteral("Running %1 on %2 (%3)")
                               .arg(QFileInfo(m_shaderPreset).completeBaseName(),
                                    QString::fromLatin1(reinterpret_cast<const char *>(glGetString(GL_VERSION))),
                                    QString::fromLatin1(reinterpret_cast<const char *>(glGetString(GL_RENDERER)))));
    }
    if (!offscreen->chain->render(input->texture(), inputSize, offscreen->result->texture(), size, ++offscreen->frame, &error)) {
        reportStatus("error", QStringLiteral("%1 failed while drawing: %2. Using the built-in shader.").arg(m_shaderPreset, error));
        offscreen->chain.reset();
        m_retroArchFailed = true;
        effects->addRepaintFull();
        return paintScreen(renderTarget, viewport, mask, deviceRegion, screen);
    }

    // Draw the shader output, converting from sRGB to whatever the output uses.
    const Rect deviceRect = viewport.scaledRenderRect();
    QMatrix4x4 model;
    model.translate(deviceRect.x(), deviceRect.topLeft().y());
    glDisable(GL_BLEND);
    ShaderBinder binder(ShaderTrait::MapTexture | ShaderTrait::TransformColorspace);
    binder.shader()->setUniform(GLShader::Mat4Uniform::ModelViewProjectionMatrix, viewport.projectionMatrix() * model);
    binder.shader()->setColorspaceUniforms(ColorDescription::sRGB, renderTarget.colorDescription(), RenderingIntent::Perceptual);
    offscreen->result->render(QSizeF(deviceRect.size()));
    return true;
}

} // namespace KWin

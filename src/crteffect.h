// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "crtpresets.h"
#include "retroarch.h"

#include <effect/effect.h>

#include <QString>
#include <QStringList>

#include <chrono>
#include <map>
#include <memory>

namespace KWin
{

class GLFramebuffer;
class GLShader;
class GLTexture;
class LogicalOutput;

class CrtEffect : public Effect
{
    Q_OBJECT

public:
    CrtEffect();
    ~CrtEffect() override;

    static bool supported();

    void reconfigure(ReconfigureFlags flags) override;
    void prePaintScreen(ScreenPrePaintData &data) override;
    bool paintScreen(const RenderTarget &renderTarget, const RenderViewport &viewport, int mask, const Region &deviceRegion, LogicalOutput *screen) override;
    void postPaintScreen() override;
    bool isActive() const override;
    bool blocksDirectScanout() const override;
    // Run early in the chain so the CRT pass wraps every other effect's output.
    int requestedEffectChainPosition() const override
    {
        return 5;
    }

private:
    struct Offscreen
    {
        std::unique_ptr<GLTexture> texture;
        std::unique_ptr<GLFramebuffer> framebuffer;
        unsigned int format = 0;

        // RetroArch mode: the shrunk desktop, the shader output and the shader chain.
        // Each screen gets its own chain, since shaders keep per-size history buffers.
        std::unique_ptr<GLTexture> small;
        std::unique_ptr<GLFramebuffer> smallFramebuffer;
        std::unique_ptr<GLTexture> result;
        std::unique_ptr<CrtGlass::SlangChain> chain;
        uint64_t frame = 0;
    };

    Offscreen *ensureOffscreen(LogicalOutput *screen, const QSize &size, unsigned int format);
    bool ensureShader();
    bool isAnimated() const;
    bool isBypassed(LogicalOutput *screen) const;
    bool computeBypass(LogicalOutput *screen, QString *reason) const;
    bool isGame(const EffectWindow *window) const;
    void noteBypass(LogicalOutput *screen, bool bypassed, const QString &reason);
    bool useRetroArch() const;
    bool paintRetroArch(const RenderTarget &renderTarget, const RenderViewport &viewport, int mask, const Region &deviceRegion, LogicalOutput *screen);
    void dropShaderChains();
    void toggle();
    void nextPreset();

    bool m_enabled = true;
    bool m_shaderFailed = false;
    std::unique_ptr<GLShader> m_shader;
    std::map<LogicalOutput *, Offscreen> m_offscreen;

    QString m_preset;
    CrtGlass::Params m_params;
    CrtGlass::FullscreenMode m_fullscreenMode = CrtGlass::kFullscreenDefault;
    QStringList m_gameApps;
    mutable std::map<const EffectWindow *, bool> m_isGame; // detection is cached per window

    // The screen KWin is painting right now and whether it is bypassed. KWin asks
    // blocksDirectScanout() between prePaintScreen() and postPaintScreen() for that
    // screen, so a fullscreen game keeps direct scanout even if another monitor
    // still shows the CRT effect.
    LogicalOutput *m_frameScreen = nullptr;
    bool m_frameBypassed = false;
    std::map<LogicalOutput *, QString> m_bypassReasons; // last reported state per screen
    QStringList m_disabledScreens;

    bool m_retroArch = false;
    QString m_shaderPreset; // resolved path
    int m_pixelSize = 1;
    bool m_retroArchFailed = false;
    std::chrono::steady_clock::time_point m_startTime = std::chrono::steady_clock::now();
    float m_time = 0.0f;
};

} // namespace KWin

// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "crtpresets.h"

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
    };

    Offscreen *ensureOffscreen(LogicalOutput *screen, const QSize &size, unsigned int format);
    bool ensureShader();
    bool isAnimated() const;
    bool isBypassed(LogicalOutput *screen) const;
    void toggle();
    void nextPreset();

    bool m_enabled = true;
    bool m_shaderFailed = false;
    std::unique_ptr<GLShader> m_shader;
    std::map<LogicalOutput *, Offscreen> m_offscreen;

    QString m_preset;
    CrtGlass::Params m_params;
    bool m_disableOnFullscreen = CrtGlass::kFullscreenDefault;
    QStringList m_disabledScreens;
    std::chrono::steady_clock::time_point m_startTime = std::chrono::steady_clock::now();
    float m_time = 0.0f;
};

} // namespace KWin

// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <effect/effect.h>

#include <QString>
#include <QVector3D>

#include <chrono>
#include <map>
#include <memory>

namespace KWin
{

class GLFramebuffer;
class GLShader;
class GLTexture;
class LogicalOutput;

struct CrtParams
{
    float curvature = 0.03f;
    float cornerRadius = 28.0f;
    float bezelSize = 0.0f;
    float scanlineStrength = 0.30f;
    float scanlineSize = 3.0f;
    float maskStrength = 0.35f;
    float maskSize = 1.0f;
    float bloomStrength = 0.15f;
    float bloomRadius = 2.0f;
    float glare = 0.25f;
    float vignette = 0.35f;
    float brightness = 1.25f;
    float aberration = 0.8f;
    float monochrome = 0.0f;
    QVector3D tint{1.0f, 1.0f, 1.0f};
    float noise = 0.0f;
    float flicker = 0.0f;
};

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
    };

    Offscreen *ensureOffscreen(LogicalOutput *screen, const QSize &size);
    bool ensureShader();
    bool isAnimated() const;
    void toggle();
    void nextPreset();

    bool m_enabled = true;
    bool m_shaderFailed = false;
    std::unique_ptr<GLShader> m_shader;
    std::map<LogicalOutput *, Offscreen> m_offscreen;

    QString m_preset;
    CrtParams m_params;
    std::chrono::steady_clock::time_point m_startTime = std::chrono::steady_clock::now();
    float m_time = 0.0f;
};

} // namespace KWin

// SPDX-License-Identifier: GPL-2.0-or-later
// Parameters, presets and config reading shared by the effect and its settings module.
#pragma once

#include <KConfigGroup>

#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <QString>
#include <QStringList>
#include <QVector3D>

#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <utility>

namespace CrtGlass
{

// Defaults are the "subtle" preset.
struct Params
{
    float curvature = 0.03f;
    float cornerRadius = 28.0f;
    float bezelSize = 0.0f;
    float sharpness = 0.5f;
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

// One tunable value: kwinrc key, settings label and slider range.
struct ParamInfo
{
    const char *key;
    const char *label;
    float Params::*field;
    float min;
    float max;
    float step;
    int decimals;
};

inline constexpr int kParamCount = 17;

// Same ranges as the sliders in preview/template.html.
inline const std::array<ParamInfo, kParamCount> &paramTable()
{
    static const std::array<ParamInfo, kParamCount> table{{
        {"Curvature", "Curvature", &Params::curvature, 0.0f, 0.15f, 0.005f, 3},
        {"CornerRadius", "Corner radius", &Params::cornerRadius, 0.0f, 100.0f, 1.0f, 0},
        {"BezelSize", "Bezel size", &Params::bezelSize, 0.0f, 120.0f, 1.0f, 0},
        {"Sharpness", "Text sharpness", &Params::sharpness, 0.0f, 1.0f, 0.05f, 2},
        {"ScanlineStrength", "Scanline strength", &Params::scanlineStrength, 0.0f, 1.0f, 0.01f, 2},
        {"ScanlineSize", "Scanline size", &Params::scanlineSize, 1.0f, 8.0f, 0.5f, 1},
        {"MaskStrength", "Mask strength", &Params::maskStrength, 0.0f, 1.0f, 0.01f, 2},
        {"MaskSize", "Mask size", &Params::maskSize, 1.0f, 4.0f, 1.0f, 0},
        {"BloomStrength", "Bloom strength", &Params::bloomStrength, 0.0f, 1.0f, 0.01f, 2},
        {"BloomRadius", "Bloom radius", &Params::bloomRadius, 0.0f, 10.0f, 0.5f, 1},
        {"Glare", "Glass glare", &Params::glare, 0.0f, 1.0f, 0.01f, 2},
        {"Vignette", "Vignette", &Params::vignette, 0.0f, 1.0f, 0.01f, 2},
        {"Brightness", "Brightness", &Params::brightness, 0.5f, 2.0f, 0.01f, 2},
        {"Aberration", "Colour fringing", &Params::aberration, 0.0f, 4.0f, 0.1f, 1},
        {"Monochrome", "Monochrome", &Params::monochrome, 0.0f, 1.0f, 0.01f, 2},
        {"Noise", "Grain", &Params::noise, 0.0f, 0.3f, 0.005f, 3},
        {"Flicker", "Flicker", &Params::flicker, 0.0f, 0.5f, 0.01f, 2},
    }};
    return table;
}

inline constexpr const char *kGroup = "Effect-crt";
inline constexpr const char *kPresetKey = "Preset";
inline constexpr const char *kTintKey = "Tint";
inline constexpr const char *kFullscreenKey = "DisableOnFullscreen"; // 1.x only, read for upgrades
inline constexpr const char *kFullscreenModeKey = "FullscreenMode"; // keep, games or all
inline constexpr const char *kGameAppsKey = "GameApps"; // extra window classes that count as games
inline constexpr const char *kDisabledScreensKey = "DisabledScreens"; // comma-separated output names

// RetroArch shader mode (librashader).
inline constexpr const char *kModeKey = "Mode"; // "builtin" or "retroarch"
inline constexpr const char *kShaderPresetKey = "ShaderPreset"; // .slangp, absolute or relative to a shader folder
inline constexpr const char *kPixelSizeKey = "PixelSize"; // the desktop is shrunk by this before the shader
inline constexpr const char *kDefaultShaderPreset = "crt/crt-guest-advanced.slangp";
inline constexpr int kMaxPixelSize = 4;

// Well-known RetroArch CRT presets: offered in the settings when installed, and
// cycled with Meta+Ctrl+X in RetroArch mode.
struct KnownShader
{
    const char *label;
    const char *preset;
};

inline const std::array<KnownShader, 10> &knownShaders()
{
    static const std::array<KnownShader, 10> list{{
        {"Guest Advanced (balanced, popular)", "crt/crt-guest-advanced.slangp"},
        {"Guest Advanced HD (for 1440p / 4K)", "crt/crt-guest-advanced-hd.slangp"},
        {"Guest Advanced fast", "crt/crt-guest-advanced-fast.slangp"},
        {"Lottes", "crt/crt-lottes.slangp"},
        {"Easymode halation", "crt/crt-easymode-halation.slangp"},
        {"Geom (curved)", "crt/crt-geom.slangp"},
        {"Hyllian", "crt/crt-hyllian.slangp"},
        {"Sines", "crt/crt-sines.slangp"},
        {"Royale (heavy)", "crt/crt-royale.slangp"},
        {"zfast CRT (very light)", "crt/zfast-crt.slangp"},
    }};
    return list;
}

// Where RetroArch's slang shaders are usually installed, most specific first.
inline QStringList shaderFolders()
{
    QStringList folders;
    const QString home = QDir::homePath();
    folders << home + QStringLiteral("/.config/retroarch/shaders/shaders_slang")
            << home + QStringLiteral("/.var/app/org.libretro.RetroArch/config/retroarch/shaders/shaders_slang");
    const QStringList dataDirs = QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation);
    for (const QString &dir : dataDirs) {
        folders << dir + QStringLiteral("/libretro/shaders/shaders_slang");
    }
    folders << QStringLiteral("/usr/share/libretro/shaders/shaders_slang") << QStringLiteral("/usr/local/share/libretro/shaders/shaders_slang");
    folders.removeDuplicates();
    return folders;
}

// The effect writes what happened with the RetroArch shader here ("ok", "error" or
// "off" on the first line, details on the second), so the settings page and
// crt-glass can explain a silent fallback to the built-in shader.
inline QString statusFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/kwin-crt-status");
}

// Turns "crt/crt-lottes.slangp" into a full path; returns an empty string if not found.
inline QString resolveShaderPreset(const QString &preset)
{
    if (preset.isEmpty()) {
        return QString();
    }
    if (QDir::isAbsolutePath(preset)) {
        return QFileInfo::exists(preset) ? preset : QString();
    }
    for (const QString &folder : shaderFolders()) {
        const QString path = folder + QLatin1Char('/') + preset;
        if (QFileInfo::exists(path)) {
            return path;
        }
    }
    return QString();
}
// What to do when a window fills a screen.
enum class FullscreenMode {
    Keep, // draw the CRT look anyway, games included (default)
    Games, // step aside for games only, so they keep their frame rate
    All, // step aside for every fullscreen window
};
inline constexpr FullscreenMode kFullscreenDefault = FullscreenMode::Keep;

inline QString fullscreenModeName(FullscreenMode mode)
{
    switch (mode) {
    case FullscreenMode::Keep:
        return QStringLiteral("keep");
    case FullscreenMode::All:
        return QStringLiteral("all");
    case FullscreenMode::Games:
        break;
    }
    return QStringLiteral("games");
}

inline FullscreenMode readFullscreenMode(const KConfigGroup &group)
{
    const QString mode = group.readEntry(kFullscreenModeKey, QString());
    if (mode == QLatin1String("keep")) {
        return FullscreenMode::Keep;
    }
    if (mode == QLatin1String("all")) {
        return FullscreenMode::All;
    }
    if (mode == QLatin1String("games")) {
        return FullscreenMode::Games;
    }
    // 1.x had a "Turn off over fullscreen windows" box that its settings page
    // always saved, so it says little about what people want: use the default.
    return kFullscreenDefault;
}

// Window classes (or parts of them) listed by the user as games, lower case.
inline QStringList readGameApps(const KConfigGroup &group)
{
    QStringList apps;
    const QStringList entries = group.readEntry(kGameAppsKey, QStringList());
    for (const QString &entry : entries) {
        const QString app = entry.trimmed().toLower();
        if (!app.isEmpty()) {
            apps << app;
        }
    }
    return apps;
}

struct Preset
{
    const char *name;
    const char *label;
    Params params;
};

inline Params makeParams(std::initializer_list<std::pair<float Params::*, float>> values, QVector3D tint = {1, 1, 1})
{
    Params p;
    p.tint = tint;
    for (const auto &[field, value] : values) {
        p.*field = value;
    }
    return p;
}

// Keep in sync with preview/template.html and crt-glass.
inline const std::array<Preset, 6> &presets()
{
    using P = Params;
    static const std::array<Preset, 6> list{{
        {"subtle", "Subtle", makeParams({})},
        {"arcade", "Arcade", makeParams({{&P::curvature, 0.035f}, {&P::cornerRadius, 32}, {&P::scanlineStrength, 0.40f}, {&P::scanlineSize, 4},
                                         {&P::maskStrength, 0.55f}, {&P::maskSize, 2}, {&P::bloomStrength, 0.30f}, {&P::bloomRadius, 3},
                                         {&P::glare, 0.20f}, {&P::vignette, 0.40f}, {&P::brightness, 1.45f}, {&P::aberration, 1.0f}})},
        {"tv", "TV", makeParams({{&P::curvature, 0.05f}, {&P::cornerRadius, 60}, {&P::bezelSize, 40}, {&P::scanlineStrength, 0.40f},
                                 {&P::scanlineSize, 3}, {&P::maskStrength, 0.40f}, {&P::maskSize, 2}, {&P::bloomStrength, 0.45f},
                                 {&P::bloomRadius, 4}, {&P::glare, 0.60f}, {&P::vignette, 0.55f}, {&P::brightness, 1.40f}, {&P::aberration, 1.2f}})},
        {"retro", "Retro TV", makeParams({{&P::curvature, 0.05f}, {&P::cornerRadius, 60}, {&P::bezelSize, 40}, {&P::scanlineStrength, 0.45f},
                                          {&P::scanlineSize, 3}, {&P::maskStrength, 0.45f}, {&P::maskSize, 2}, {&P::bloomStrength, 0.45f},
                                          {&P::bloomRadius, 4}, {&P::glare, 0.60f}, {&P::vignette, 0.60f}, {&P::brightness, 1.45f},
                                          {&P::aberration, 1.5f}, {&P::noise, 0.06f}, {&P::flicker, 0.08f}})},
        {"green", "Green phosphor", makeParams({{&P::curvature, 0.04f}, {&P::cornerRadius, 40}, {&P::scanlineStrength, 0.50f}, {&P::maskStrength, 0.20f},
                                                {&P::bloomStrength, 0.50f}, {&P::bloomRadius, 3}, {&P::glare, 0.30f}, {&P::vignette, 0.45f},
                                                {&P::brightness, 1.30f}, {&P::aberration, 0.0f}, {&P::monochrome, 1.0f}},
                                               {0.25f, 1.0f, 0.40f})},
        {"amber", "Amber phosphor", makeParams({{&P::curvature, 0.04f}, {&P::cornerRadius, 40}, {&P::scanlineStrength, 0.50f}, {&P::maskStrength, 0.20f},
                                                {&P::bloomStrength, 0.50f}, {&P::bloomRadius, 3}, {&P::glare, 0.30f}, {&P::vignette, 0.45f},
                                                {&P::brightness, 1.30f}, {&P::aberration, 0.0f}, {&P::monochrome, 1.0f}},
                                               {1.0f, 0.62f, 0.15f})},
    }};
    return list;
}

inline const Preset &findPreset(const QString &name)
{
    for (const Preset &p : presets()) {
        if (name == QLatin1String(p.name)) {
            return p;
        }
    }
    return presets().front();
}

inline QString tintToString(const QVector3D &tint)
{
    return QStringLiteral("%1,%2,%3").arg(tint.x(), 0, 'g', 3).arg(tint.y(), 0, 'g', 3).arg(tint.z(), 0, 'g', 3);
}

inline bool sameValue(const ParamInfo &info, float a, float b)
{
    return std::abs(a - b) < info.step * 0.5f;
}

inline bool sameTint(const QVector3D &a, const QVector3D &b)
{
    return (a - b).length() < 0.01f;
}

// Reads the preset, then applies any per-key override on top of it.
inline Params readParams(const KConfigGroup &group, QString *presetName = nullptr)
{
    const QString name = group.readEntry(kPresetKey, QStringLiteral("subtle"));
    const Preset &preset = findPreset(name);
    if (presetName) {
        *presetName = QLatin1String(preset.name);
    }
    Params p = preset.params;
    for (const ParamInfo &info : paramTable()) {
        if (group.hasKey(info.key)) {
            p.*info.field = float(group.readEntry(info.key, double(p.*info.field)));
        }
    }
    if (group.hasKey(kTintKey)) {
        // "r,g,b" in 0..1
        const QStringList parts = group.readEntry(kTintKey, QString()).split(QLatin1Char(','));
        if (parts.size() == 3) {
            p.tint = QVector3D(parts[0].toFloat(), parts[1].toFloat(), parts[2].toFloat());
        }
    }
    p.scanlineSize = std::max(1.0f, p.scanlineSize);
    p.maskSize = std::max(1.0f, p.maskSize);
    p.bezelSize = std::max(0.0f, p.bezelSize);
    return p;
}

// Removes the per-key overrides but keeps the preset and the behaviour options.
inline void clearOverrides(KConfigGroup &group)
{
    for (const ParamInfo &info : paramTable()) {
        group.deleteEntry(info.key);
    }
    group.deleteEntry(kTintKey);
}

} // namespace CrtGlass

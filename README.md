# CRT Glass

A full-screen CRT effect for KDE Plasma. It puts your whole desktop behind a CRT tube, in the spirit of
[ShaderGlass](https://github.com/mausimus/ShaderGlass) on Windows, but as a native KWin effect: no overlay
window, no screen capture, and it works on Wayland.

- RGB phosphor slot mask and scanlines
- Subtle barrel curvature with rounded tube corners (off by default if you set `Curvature=0`)
- Phosphor bloom, glass glare and an optional plastic bezel
- Vignette and chromatic aberration at the edges
- Green and amber monochrome phosphor presets
- Optional grain and flicker
- Six presets, switchable with a shortcut
- A settings page in System Settings with a slider for everything
- Turns itself off over fullscreen games and video, and can be switched off per monitor
- Text stays sharp through the curvature (adjustable)

Requires **KWin 6.8 or newer** with OpenGL compositing. Tested to build against KWin 6.8.4.

## Install

KWin plugins only load into the exact KWin version they were compiled against, so CRT Glass is built on
your machine. **Rebuild after every Plasma update** with the same command.

```bash
git clone https://github.com/dioxtra/kwin-crt-glass.git
cd kwin-crt-glass
```

**Arch, CachyOS, EndeavourOS** (installs as a pacman package, remove with `pacman -R kwin-effect-crt-glass`):

```bash
cd packaging/arch && makepkg -si && crt-glass on
```

**Fedora, openSUSE, Debian/Ubuntu (and Arch)**:

```bash
bash install.sh --deps   # first time: also installs the build dependencies
bash install.sh          # later rebuilds
```

Build dependencies, if you'd rather install them yourself: CMake, extra-cmake-modules, a C++20 compiler,
KWin development headers, Qt 6, KF6 GlobalAccel / Config / CoreAddons / KCMUtils / WidgetsAddons, libepoxy
and the Vulkan headers.

**Upgrading from 1.0:** the plugin file is now `crt.so` (1.0 installed `kwin_effect_crt.so`, which KWin
registered under the wrong id, so `crt-glass on` failed). The Arch package replaces it on its own; after
`install.sh`, run `crt-glass on` once.

## Usage

| Shortcut | Action |
|---|---|
| `Meta+Ctrl+C` | toggle the effect |
| `Meta+Ctrl+X` | next preset |

Change them in System Settings → Keyboard → Shortcuts → KWin.

**Settings page:** System Settings → Desktop Effects → CRT Glass → configure button. Pick a preset, adjust
any slider on top of it, and apply. "Back to preset" drops your adjustments.

By default the effect steps aside on any screen showing a fullscreen window (games, video players,
borderless windows that cover the whole screen), so those keep direct scanout and their full frame rate.
Untick "Turn off over fullscreen windows" if you want CRT games too. With more than one monitor, the
settings page also lets you pick which ones get the effect.

From a terminal:

```bash
crt-glass                # preset picker
crt-glass tv             # switch preset directly
crt-glass list           # list presets
crt-glass set Glare 0.8  # override a single value on top of the preset
crt-glass reset          # drop all overrides
crt-glass on             # enable, or reload after a rebuild
crt-glass off            # disable
```

## Presets

| Preset | Look |
|---|---|
| `subtle` | default: light curvature, fine mask, text stays readable |
| `arcade` | coarse phosphor mask and strong scanlines |
| `tv` | bezel, glass glare, heavy bloom |
| `retro` | `tv` plus grain and flicker |
| `green`, `amber` | monochrome phosphor terminal |

## Tuning

Open `preview/index.html` in a browser. It runs the exact same shader on a sample desktop (or on a
screenshot you load) with a slider for every setting, and prints the matching config lines.

Settings live in `~/.config/kwinrc` under `[Effect-crt]`. `Preset` picks the base look and any key below
overrides it. The settings page and `crt-glass set` write them and reload the effect for you.

| Key | Range | Notes |
|---|---|---|
| `Curvature` | 0–0.15 | 0 = flat |
| `CornerRadius` | px | rounded tube corners |
| `Sharpness` | 0–1 | 0 = soft bilinear, 1 = nearly pixel-exact text (default 0.5) |
| `BezelSize` | px | plastic frame; shrinks the picture (see below) |
| `ScanlineStrength`, `ScanlineSize` | 0–1, px | |
| `MaskStrength`, `MaskSize` | 0–1, px | `MaskSize=2` gives a coarse mask |
| `BloomStrength`, `BloomRadius` | 0–1, px | |
| `Glare` | 0–1 | reflection on the glass |
| `Vignette`, `Brightness`, `Aberration` | | |
| `Monochrome`, `Tint` | 0–1, `r,g,b` | e.g. `Tint=0.25,1,0.4` |
| `Noise`, `Flicker` | 0–0.3, 0–0.5 | above 0 the screen is redrawn every frame |
| `DisableOnFullscreen` | `true`/`false` | step aside over fullscreen windows (default `true`) |
| `DisabledScreens` | output names | e.g. `HDMI-A-1`, comma-separated; those monitors are left alone |

## Known limitations

- **Pointer offset.** Curvature and the bezel move the picture, but clicks still land on the real
  position. With the default curvature the offset is a few pixels in the corners; a large `BezelSize`
  makes it noticeable near the edges. The hardware cursor isn't drawn through the shader; to have it
  warped too, add `KWIN_FORCE_SW_CURSOR=1` to `/etc/environment` and log in again.
- **Photosensitivity.** `Flicker` and the `retro` preset flash the screen. They are off in every other preset.
- **Performance.** While the effect is drawn, KWin repaints the whole screen on every change, and
  windowed games or videos can't use direct scanout or hardware overlays. Fullscreen windows avoid
  this by default; for windowed games, toggle the effect with `Meta+Ctrl+C`.
- **HDR** output is clipped, because the intermediate buffer is 8-bit.
- **Older Plasma.** KWin's plugin API changed a lot during Plasma 6; versions before 6.8 won't build.

## How it works

The effect renders the whole output into an offscreen texture each frame, then draws it back through a
single fragment shader (`src/crtshader.h`). The phosphor mask uses physical screen pixels, so it stays
sharp at any scale factor.

CI builds every push, and every Monday, against Arch's newest KWin, so API breaks show up before you update.

## License

GPL-2.0-or-later, like KWin itself.

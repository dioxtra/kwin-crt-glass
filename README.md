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
- Works over fullscreen games and video; can step aside for games only, or be switched off per monitor
- Text stays sharp through the curvature (adjustable)

**RetroArch shaders:** besides its own light shader, CRT Glass can run any RetroArch slang preset
(`crt-guest-advanced`, `crt-royale`, `crt-lottes`, ...), the same shader library ShaderGlass uses, through
[librashader](https://github.com/SnowflakePowered/librashader).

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

Over fullscreen windows the effect does what **Fullscreen windows** in the settings says
(`crt-glass fullscreen keep|games|all`):

- **Keep the CRT look** (default): games, video and everything else get the CRT look. KWin then
  composites the game instead of sending it straight to the display, which costs a little GPU time
  and up to a frame of latency.
- **Turn off for games only:** if a game stutters, this gives it direct scanout and its full frame
  rate back, while fullscreen video and browsers keep the CRT look. Steam games (Proton and native),
  Wine programs and gamescope are recognised by themselves; add others under "Also count as games"
  by window class (`crt-glass set GameApps "minecraft,supertuxkart"`).
- **Turn off for every fullscreen window:** the 1.x behaviour.

`crt-glass status` shows, per screen, whether the effect is drawn or which window made it step aside,
with its window class. With more than one monitor, each screen decides on its own, and the settings
page lets you pick which monitors get the effect at all.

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

## RetroArch shaders

Install librashader and the shader pack (Arch: `sudo pacman -S librashader libretro-shaders-slang`), then
in the settings page set **Shader** to "RetroArch shader" and pick a preset, or from a terminal:

```bash
crt-glass shaders                    # list installed CRT presets
crt-glass shader crt-guest-advanced  # use one (a bare name means crt/<name>.slangp)
crt-glass shader ~/my/preset.slangp  # or any .slangp file
crt-glass pixel 2                    # shrink the desktop 2x first: chunkier, more authentic CRT pixels
crt-glass builtin                    # back to the built-in shader
```

`Meta+Ctrl+X` cycles through the well-known CRT presets while in RetroArch mode. Shaders are looked up in
`~/.config/retroarch/shaders/shaders_slang`, the RetroArch Flatpak and `/usr/share/libretro/shaders/shaders_slang`.

- **Pixel size** matters a lot: these shaders were made for 240p games. `2×` on a 1440p/4K screen gives the
  classic look; `1×` keeps text readable on 1080p.
- **GPU cost:** `zfast-crt` and `crt-lottes` are light, `crt-guest-advanced` is moderate, `crt-royale` is
  heavy at 4K. The first load of a preset compiles it, which can freeze the screen for a moment.
- If a preset fails to load, the effect falls back to the built-in shader. `crt-glass status` (or the
  settings page) shows why; the journal has it too: `journalctl --user -b | grep kwin-crt`.
- Works with KWin's OpenGL ES 3 renderer (the Wayland default) and with desktop OpenGL 3.3+.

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
| `FullscreenMode` | `keep`/`games`/`all` | over fullscreen windows: stay (default), step aside for games, always step aside |
| `GameApps` | comma list | extra window classes treated as games |
| `DisabledScreens` | output names | e.g. `HDMI-A-1`, comma-separated; those monitors are left alone |

## Known limitations

- **Pointer offset.** Curvature and the bezel move the picture, but clicks still land on the real
  position. With the default curvature the offset is a few pixels in the corners; a large `BezelSize`
  makes it noticeable near the edges. The hardware cursor isn't drawn through the shader; to have it
  warped too, add `KWIN_FORCE_SW_CURSOR=1` to `/etc/environment` and log in again.
- **Photosensitivity.** `Flicker` and the `retro` preset flash the screen. They are off in every other preset.
- **Performance.** While the effect is drawn, KWin repaints the whole screen on every change, and
  windowed games or videos can't use direct scanout or hardware overlays. Set "Fullscreen windows" to
  "Turn off for games only" if a game stutters; for windowed games, toggle the effect with `Meta+Ctrl+C`.
- **HDR:** the built-in shader keeps HDR range; RetroArch shaders render in SDR.
- **Older Plasma.** KWin's plugin API changed a lot during Plasma 6; versions before 6.8 won't build.

## How it works

The effect renders the whole output into an offscreen texture each frame, then draws it back through a
single fragment shader (`src/crtshader.h`). The phosphor mask uses physical screen pixels, so it stays
sharp at any scale factor.

CI builds every push, and every Monday, against Arch's newest KWin, so API breaks show up before you update.

## License

GPL-2.0-or-later, like KWin itself.

`third_party/librashader/librashader.h` is librashader's C header (MIT); librashader itself (MPL-2.0) is
loaded at run time and is not bundled. RetroArch shaders come from your system and keep their own licenses.

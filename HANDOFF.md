# Handoff: continuing on a real KDE machine

Work so far was done on Windows: everything was built in an Arch Docker container, but KWin itself never
ran there. This branch picks up on a real Plasma 6.8+ desktop, where the effect can finally be tested
for real. Delete this file before merging.

## Build and install

The owner's KDE machine runs **Fedora**, so use the install script rather than the Arch package:

```bash
./install.sh          # installs build deps with dnf, builds, installs, runs crt-glass on
crt-glass on          # after later rebuilds: unloads the old copy and loads the new one
crt-glass status      # mode, per-screen state, last RetroArch report
```

Escape hatches if the screen goes bad: `Meta+Ctrl+C` toggles the effect, `crt-glass builtin` leaves
RetroArch mode, `crt-glass off` disables it.

RetroArch mode on Fedora: librashader is not in the Fedora repos (look for a COPR, or build it with
cargo from github.com/SnowflakePowered/librashader). For the shaders, clone
github.com/libretro/slang-shaders into `~/.config/retroarch/shaders/shaders_slang`, which the effect
already searches.

## What this branch adds (1.3.0, not yet tested in a real KWin)

- **Fullscreen mode** (`FullscreenMode` = `keep` | `games` | `all`, `crt-glass fullscreen ...`,
  settings page "Fullscreen windows"). The default is now `keep`: the CRT look stays over
  fullscreen games and video, because the owner wants CRT games. `games` steps aside only for
  games; `all` is the old 1.x behaviour. The old `DisableOnFullscreen` key is ignored and removed on save.
- **Game detection** (`CrtEffect::isGame`, cached per window): window class `steam_app_*`, any
  `*.exe` part (Wine/Proton), `gamescope`, the user's `GameApps` list (substring match on the
  lower-cased class), or `SteamGameId` / `STEAM_COMPAT_APP_ID` in `/proc/<pid>/environ`.
- `crt-glass status` now also says when a fullscreen window was *not* recognised as a game, with its
  window class, so it can be added to `GameApps`.

## Open problems, in priority order

1. **RetroArch mode: a friend's screen went completely black** (version 1.2.x, preset unknown).
   Not reproduced. The headless test (`tests/slangtest`, Mesa llvmpipe, both GLES 3.2 and desktop GL)
   renders correctly and restores GL state. Suspects:
   - The final draw in `CrtEffect::paintRetroArch`: it uses KWin's `GLTexture::render()` with
     `ShaderTrait::MapTexture | TransformColorspace` on a texture from `GLTexture::allocate()`,
     unlike the built-in path, which draws with our own shader. Check the texture matrix /
     content transform and the colour-space uniforms there first.
   - librashader on a real driver (radeonsi, iris, NVIDIA) behaving differently from llvmpipe.
   - A long shader compile freezing the compositor (ES has no librashader shader cache, since DSA
     is desktop-only); `crt-guest-advanced` and `crt-royale` are the heavy ones.

   To narrow it down: try `crt-glass shader zfast-crt` (lightest), then `crt-lottes`, then
   `crt-guest-advanced`; check `crt-glass status` and `journalctl --user -b | grep -i -E 'kwin-crt|librashader'`.
   Run the shader test on the real GPU too (no software rendering this time):
   ```bash
   cmake -B build -DBUILD_SLANG_TEST=ON && cmake --build build
   SLANGTEST_GLES=1 build/bin/slangtest /usr/share/libretro/shaders/shaders_slang/crt/crt-lottes.slangp /tmp/out.png 2
   ```
   If slangtest looks right on the GPU but KWin shows black, the bug is in the effect's draw path, not
   in librashader.
2. **Stutter in games (Doom Eternal under Proton).** 1.2.2 made direct scanout a per-screen
   decision and widened fullscreen detection. With the new default `keep`, games are always
   composited through the shader, so measure: compare `crt-glass fullscreen keep` with
   `crt-glass fullscreen games`, and check that `crt-glass status` names the game window.
3. **"Settings don't stick"** was reported once. A KCMultiDialog save/close/reopen test passes,
   and since 1.2.2 `load()` rereads kwinrc. Ask for exact steps if it happens again.

## Things learned the hard way

- KWin derives the effect id from the plugin file name: the plugin must be `crt.so` (`OUTPUT_NAME crt`).
- KWin on Wayland renders with **OpenGL ES 3**, not desktop GL. Always test GL code with an ES context.
- KWin computes damage after `prePaintScreen`, so the effect paints the whole screen every frame.
- `blocksDirectScanout()` is asked between `prePaintScreen` and `postPaintScreen` of one output,
  so it can answer per screen.
- KWin sources: `gh api "repos/KDE/kwin/contents/<path>?ref=v6.8.4" -H "Accept: application/vnd.github.raw"`.
- The settings page can be tested without System Settings by loading `kwin_crt_config.so` with
  `KPluginFactory` or `KCMultiDialog` under `QT_QPA_PLATFORM=offscreen`.

## Before merging

Delete this file, run CI, update the README if behaviour changed, and decide whether `keep` stays the
default for the public release.

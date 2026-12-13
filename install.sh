#!/usr/bin/env bash
# Builds and installs the CRT Glass KWin effect (Plasma 6), then turns it on.
set -euo pipefail
cd "$(dirname "$0")"

if [[ "${1:-}" == "--deps" ]]; then
    if command -v pacman >/dev/null; then
        sudo pacman -S --needed base-devel cmake extra-cmake-modules kwin qt6-base kglobalaccel kconfig kcoreaddons kcmutils kwidgetsaddons libepoxy vulkan-headers
    elif command -v dnf >/dev/null; then
        sudo dnf install -y gcc-c++ cmake extra-cmake-modules kwin-devel qt6-qtbase-devel kf6-kglobalaccel-devel kf6-kconfig-devel kf6-kcoreaddons-devel kf6-kcmutils-devel kf6-kwidgetsaddons-devel libepoxy-devel libdrm-devel vulkan-headers vulkan-loader-devel
    elif command -v zypper >/dev/null; then
        sudo zypper install -y gcc-c++ cmake kf6-extra-cmake-modules kwin6-devel qt6-base-devel kf6-kglobalaccel-devel kf6-kconfig-devel kf6-kcoreaddons-devel kf6-kcmutils-devel kf6-kwidgetsaddons-devel libepoxy-devel libdrm-devel vulkan-devel
    elif command -v apt >/dev/null; then
        sudo apt install -y g++ cmake extra-cmake-modules kwin-dev qt6-base-dev libkf6globalaccel-dev libkf6config-dev libkf6coreaddons-dev libkf6kcmutils-dev libkf6widgetsaddons-dev libepoxy-dev libdrm-dev libvulkan-dev
    else
        echo "Unknown package manager; install the dependencies listed in the README by hand." >&2
        exit 1
    fi
fi

cmake -B build -S . -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build -j"$(nproc)"
sudo cmake --install build
# Versions before 1.1 installed the effect as kwin_effect_crt.so, which KWin registered under the
# wrong id. Remove it so it doesn't show up as a second, broken "CRT Glass".
plugin=$(grep -m1 '/kwin/effects/plugins/crt\.so$' build/install_manifest.txt || true)
[[ -n "$plugin" ]] && sudo rm -f "$(dirname "$plugin")/kwin_effect_crt.so"
sudo install -Dm755 crt-glass /usr/local/bin/crt-glass

echo
echo "CRT Glass installed. Pick a preset with: crt-glass"
echo "Optional, for RetroArch shaders: librashader and the slang shader pack (see README)."
/usr/local/bin/crt-glass on

cmake_minimum_required(VERSION 3.20)
project(kwin-effect-crt VERSION 1.2.2 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(ECM 6.0 REQUIRED NO_MODULE)
set(CMAKE_MODULE_PATH ${ECM_MODULE_PATH})

include(KDEInstallDirs)
include(KDECMakeSettings)
include(KDECompilerSettings NO_POLICY_SCOPE)

find_package(Qt6 6.6 REQUIRED COMPONENTS Core Gui Widgets DBus)
find_package(KF6 REQUIRED COMPONENTS Config CoreAddons GlobalAccel KCMUtils WidgetsAddons)
# The effect API changed a lot during Plasma 6; this code targets KWin 6.8.
find_package(KWin 6.8 REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(EPOXY REQUIRED IMPORTED_TARGET epoxy)

# RetroArch shader support. librashader is loaded at run time (dlopen), so it is not a
# build dependency; its MIT-licensed C header is vendored in third_party/librashader.
add_library(crt_retroarch STATIC src/retroarch.cpp src/retroarch.h)
set_target_properties(crt_retroarch PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(crt_retroarch PUBLIC Qt6::Core PkgConfig::EPOXY ${CMAKE_DL_LIBS})

# KWin takes the effect id from the file name, so the plugin must be crt.so to match
# "Id": "crt" in src/metadata.json, the kwinrc keys and crt-glass.
kcoreaddons_add_plugin(kwin_effect_crt INSTALL_NAMESPACE "kwin/effects/plugins")
set_target_properties(kwin_effect_crt PROPERTIES OUTPUT_NAME crt)
target_sources(kwin_effect_crt PRIVATE
    src/main.cpp
    src/crteffect.cpp
    src/crteffect.h
    src/crtpresets.h
    src/crtshader.h
)
target_link_libraries(kwin_effect_crt PRIVATE
    KWin::kwin
    KF6::ConfigCore
    KF6::CoreAddons
    KF6::GlobalAccel
    Qt6::Core
    Qt6::Gui
    PkgConfig::EPOXY
    crt_retroarch
)

# Settings page: System Settings > Desktop Effects > CRT Glass > Configure.
# The id must match X-KDE-ConfigModule in src/metadata.json.
kcoreaddons_add_plugin(kwin_crt_config INSTALL_NAMESPACE "kwin/effects/configs")
target_sources(kwin_crt_config PRIVATE
    src/kcm/crtconfig.cpp
    src/kcm/crtconfig.h
)
target_link_libraries(kwin_crt_config PRIVATE
    KF6::ConfigCore
    KF6::CoreAddons
    KF6::KCMUtils
    KF6::WidgetsAddons
    Qt6::DBus
    Qt6::Widgets
    crt_retroarch
)

# Headless check of the RetroArch path: renders a test image through a preset with
# Mesa's software renderer. Run by CI; see tests/slangtest.cpp.
option(BUILD_SLANG_TEST "Build the headless RetroArch shader test" OFF)
if(BUILD_SLANG_TEST)
    add_executable(slangtest tests/slangtest.cpp)
    target_link_libraries(slangtest PRIVATE crt_retroarch Qt6::Gui)
endif()

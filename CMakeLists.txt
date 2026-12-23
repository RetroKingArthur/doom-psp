cmake_minimum_required(VERSION 3.16)

# PSP build (EBOOT.PBP), with the PSP toolchain wrapper:
#   psp-cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
#   cmake --build build -j
# The version: the VERSION file's (X.Y.Z; a release is tagged with it).
file(STRINGS ${CMAKE_SOURCE_DIR}/VERSION DOOM_PSP_VERSION LIMIT_COUNT 1)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/VERSION)
project(doom_psp VERSION ${DOOM_PSP_VERSION} LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# ---------------------------------------------------------------------------
# Engine: portable game code. Knows nothing about the platform.
# ---------------------------------------------------------------------------
# Subsystems (see README): core, wad, render, play, game, ui, sound, sys.
# The launcher (src/launcher, with its installation and validation) is no
# part of the engine, but built with it: the engine's start-up runs it, and
# it uses the engine's code (it draws and reads WADs with it, the
# installation writes the settings).
file(GLOB_RECURSE DOOM_ENGINE_SOURCES CONFIGURE_DEPENDS
    ${CMAKE_SOURCE_DIR}/src/engine/*.cpp
    ${CMAKE_SOURCE_DIR}/src/launcher/*.cpp
    ${CMAKE_SOURCE_DIR}/src/program/*.cpp
)
add_library(doom_engine STATIC
    ${DOOM_ENGINE_SOURCES}
    src/platform/Platform.cpp
)
target_include_directories(doom_engine PUBLIC
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/engine
)
target_compile_options(doom_engine PRIVATE
    -Wall -Wextra
    # The 1993 code base relies on these idioms pervasively; they are
    # reviewed and harmless, so keep the build output focused.
    -Wno-unused-parameter -Wno-sign-compare -Wno-missing-field-initializers
    -Wno-implicit-fallthrough -Wno-unused-but-set-variable
    # GCC-only diagnostics.
    $<$<CXX_COMPILER_ID:GNU>:-Wno-unused-but-set-parameter -Wno-maybe-uninitialized>
    # Intentional: snprintf truncation is the point of using it.
    $<$<CXX_COMPILER_ID:GNU>:-Wno-format-truncation>
)
# Doom relies on signed 32-bit wraparound in fixed point and angle maths.
target_compile_options(doom_engine PUBLIC -fwrapv -fno-strict-aliasing)
# sqrt as the FPU's own instruction: with errno set on a negative argument
# (C's default) GCC calls the library, which on the PSP is newlib's bit-by-
# bit software square root. Nothing reads errno after maths calls.
target_compile_options(doom_engine PUBLIC -fno-math-errno)
# Expose POSIX extensions (strdup, strcasecmp, alloca...) from newlib in
# strict ISO C++ mode.
target_compile_definitions(doom_engine PUBLIC _DEFAULT_SOURCE)
target_compile_definitions(doom_engine PRIVATE DOOM_PSP_VERSION="${PROJECT_VERSION}")
# The UI's sprite sheet built in, its index made constants (render/v_art).
include(${CMAKE_SOURCE_DIR}/cmake/EmbedFile.cmake)
include(${CMAKE_SOURCE_DIR}/cmake/SpriteHeader.cmake)
doom_embed(doom_engine ui_png ${CMAKE_SOURCE_DIR}/art/ui.png ${CMAKE_BINARY_DIR}/generated/ui_png.inc)
doom_sprite_header(doom_engine ${CMAKE_SOURCE_DIR}/art/ui.txt ${CMAKE_BINARY_DIR}/generated/art_sprites.inc)

# The code not run as a game is played (the launcher, the menus and
# settings, the intermission and finale, the network) made small (-Os):
# 0.8 MB more for the zone on a 32 MB PSP, the game as fast (measured on a
# PSP-3000 without its extra memory, Legacy of Rust's MAP13). The rest, as
# fast as it can be (-O3).
option(DOOM_SMALL_COLD "The code not run as a game is played made small (-Os)" ON)
if(DOOM_SMALL_COLD)
    file(GLOB_RECURSE DOOM_COLD_SOURCES CONFIGURE_DEPENDS
        ${CMAKE_SOURCE_DIR}/src/launcher/*.cpp
        ${CMAKE_SOURCE_DIR}/src/engine/net/*.cpp)
    file(GLOB DOOM_COLD_UI CONFIGURE_DEPENDS
        ${CMAKE_SOURCE_DIR}/src/engine/ui/m_*.cpp
        ${CMAKE_SOURCE_DIR}/src/engine/ui/v_popup.cpp
        ${CMAKE_SOURCE_DIR}/src/engine/ui/v_rows.cpp
        ${CMAKE_SOURCE_DIR}/src/engine/ui/f_finale.cpp
        ${CMAKE_SOURCE_DIR}/src/engine/ui/wi_*.cpp)
    set_source_files_properties(${DOOM_COLD_SOURCES} ${DOOM_COLD_UI}
        PROPERTIES COMPILE_OPTIONS -Os)
endif()
# The music's FM chip (third_party/dbopl, GPL-2.0+: DOSBox's emulator of the
# OPL2 and OPL3). Third-party code: built as upstream does, warnings off.
add_library(dbopl STATIC ${CMAKE_SOURCE_DIR}/third_party/dbopl/dbopl.c)
target_compile_options(dbopl PRIVATE -w)
target_include_directories(dbopl SYSTEM PUBLIC ${CMAKE_SOURCE_DIR}/third_party/dbopl)
target_link_libraries(doom_engine PUBLIC dbopl)
# TinySoundFont (third_party/tinysoundfont, MIT, header only): the SoundFont music.
target_include_directories(doom_engine SYSTEM PRIVATE ${CMAKE_SOURCE_DIR}/third_party/tinysoundfont)
# DMXOPL3 (third_party/dmxopl, MIT): an OPL instrument bank, built in (a header).
target_include_directories(doom_engine SYSTEM PRIVATE ${CMAKE_SOURCE_DIR}/third_party/dmxopl)
# zlib: PNG pictures (core/m_png: players' icons). The PSP toolchain's
# libz, else the system's.
if(PLATFORM_PSP)
    target_link_libraries(doom_engine PUBLIC z)
else()
    find_package(ZLIB REQUIRED)
    target_link_libraries(doom_engine PUBLIC ZLIB::ZLIB)
endif()


if(NOT PLATFORM_PSP)
    message(FATAL_ERROR "DOOM for PSP is built with the PSP toolchain: psp-cmake -S . -B build")
endif()

# ---------------------------------------------------------------------------
# Media Engine support (third_party/psp-me-core, MIT): runs audio mixing on
# the PSP's second CPU. Its kernel calls go through the custom firmware's
# kernel bridge (src/platform/psp/KernelCall.c: ARK-4, ARK-5, PRO), not a
# kernel module of its own (no kcall.prx).
# ---------------------------------------------------------------------------
enable_language(ASM)
set(ME_CORE_DIR ${CMAKE_SOURCE_DIR}/third_party/psp-me-core)
add_library(psp_me_core STATIC
    ${ME_CORE_DIR}/me-lib.c
    ${ME_CORE_DIR}/me-core-custom.c
    ${ME_CORE_DIR}/me-core-mapping.c
    ${ME_CORE_DIR}/context.S
)
# Third-party code: built as upstream does, warnings off (verify.sh rejects
# warnings in our own code).
target_compile_options(psp_me_core PRIVATE -Os -G0 -fno-pic -w)
# SYSTEM: its headers define functions; their warnings are not ours.
target_include_directories(psp_me_core SYSTEM PUBLIC ${ME_CORE_DIR})

# ---------------------------------------------------------------------------
# PSP backend + executable
# ---------------------------------------------------------------------------
add_executable(doom
    src/platform/psp/main.cpp
    src/platform/psp/GuContext.cpp
    src/platform/psp/PspAudio.cpp
    src/platform/psp/PspCrash.cpp
    src/platform/psp/CrashHandler.S
    src/platform/psp/FloorCorners.S
    src/platform/psp/PspDialogs.cpp
    src/platform/psp/PspFileSystem.cpp
    src/platform/psp/PspInput.cpp
    src/platform/psp/KernelCall.c
    src/platform/psp/KUBridge.S
    src/platform/psp/BuiltinSoundFont.S
    src/platform/psp/PspMediaEngine.cpp
    src/platform/psp/PspNetwork.cpp
    src/platform/psp/PolygonTest.S
    src/platform/psp/PspPng.cpp
    src/platform/psp/PspRenderer3D.cpp
    src/platform/psp/PspSaveStorage.cpp
    src/platform/psp/PspShots.cpp
    src/platform/psp/PspTextureCache.cpp
    src/platform/psp/PspSystem.cpp
    src/platform/psp/PspTls.cpp
    src/platform/psp/PspVideo.cpp
    src/platform/psp/SceIo.cpp
    src/platform/psp/SystemCtrlForUser.S
)
target_compile_options(doom PRIVATE -Wall -Wextra)
# A link map, to turn an address from the log (a Media Engine fault, say)
# into a function: the EBOOT's ELF is stripped.
target_link_options(doom PRIVATE -Wl,-Map=${CMAKE_BINARY_DIR}/doom.map)
# The built-in SoundFont, its bytes taken in by .incbin; SETTINGS calls it by
# its file's name. Another .sf2: -DBUILTIN_SOUNDFONT=/path/to/it.sf2.
set(BUILTIN_SOUNDFONT ${CMAKE_SOURCE_DIR}/third_party/hl1mgm/HL1MGM.sf2
    CACHE FILEPATH "The SoundFont built into the EBOOT")
get_filename_component(BUILTIN_SOUNDFONT_NAME ${BUILTIN_SOUNDFONT} NAME_WLE)
string(TOUPPER ${BUILTIN_SOUNDFONT_NAME} BUILTIN_SOUNDFONT_NAME)
set_source_files_properties(src/platform/psp/BuiltinSoundFont.S PROPERTIES
    COMPILE_DEFINITIONS "BUILTIN_SOUNDFONT=\"${BUILTIN_SOUNDFONT}\""
    OBJECT_DEPENDS ${BUILTIN_SOUNDFONT})
set_source_files_properties(src/platform/psp/PspAudio.cpp PROPERTIES
    COMPILE_DEFINITIONS "BUILTIN_SOUNDFONT_NAME=\"${BUILTIN_SOUNDFONT_NAME}\"")
target_link_libraries(doom PRIVATE
    doom_engine
    psp_me_core
    pspgu pspdisplay pspge
    pspaudio
    pspctrl
    pspnet_adhocctl pspnet_adhoc pspnet_apctl pspnet_resolver pspnet_inet pspnet
    psppower
    psputility
    pspwlan
    mbedtls mbedx509 mbedcrypto # (secure connections: PspTls)
    psprtc
    z
)

# The XMB's icon and background: the project's own pictures (no game's
# artwork).
set(XMB_ICON ${CMAKE_SOURCE_DIR}/src/platform/psp/xmb/ICON0.PNG)
set(XMB_BACKGROUND ${CMAKE_SOURCE_DIR}/src/platform/psp/xmb/PIC1.PNG)

# MEMSIZE 1: the PSP-2000 and later give the game their 52 MB (the
# toolchain's default, 2, keeps it to the PSP-1000's 24 MB, for the Vita).
# Big maps need it: Legacy of Rust's MAP13.
# The EBOOT is packed after linking: new pictures relink it.
set_property(TARGET doom APPEND PROPERTY LINK_DEPENDS ${XMB_ICON} ${XMB_BACKGROUND})

# The XMB's version (APP_VER: "01.00", the major and minor version).
math(EXPR _major "${PROJECT_VERSION_MAJOR}")
math(EXPR _minor "${PROJECT_VERSION_MINOR}")
string(LENGTH "${_major}" _l)
if(_l LESS 2)
    set(_major "0${_major}")
endif()
string(LENGTH "${_minor}" _l)
if(_l LESS 2)
    set(_minor "0${_minor}")
endif()
set(DOOM_PSP_APP_VER "${_major}.${_minor}")

# A test copy beside the game (PSP/GAME/<another folder>/): its name on the
# PSP's menu, and the game's WADS it reads (DOOM_WADS_DIR, ms0:/...).
set(DOOM_XMB_TITLE "DOOM" CACHE STRING "The name on the PSP's menu")
set(DOOM_WADS_DIR "" CACHE STRING "A test copy's WADS folder: the game's")
if(DOOM_WADS_DIR)
    target_compile_definitions(doom PRIVATE DOOM_WADS_DIR="${DOOM_WADS_DIR}")
endif()
create_pbp_file(
    TARGET doom
    TITLE "${DOOM_XMB_TITLE}"
    ICON_PATH ${XMB_ICON}
    BACKGROUND_PATH ${XMB_BACKGROUND}
    PREVIEW_PATH NULL
    VERSION ${DOOM_PSP_APP_VER}
    MEMSIZE 1
)

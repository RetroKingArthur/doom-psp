# The PS Vita build (eboot.bin in DOOM.vpk), with vitasdk's toolchain:
#   cmake -S . -B build-vita -DCMAKE_TOOLCHAIN_FILE=$VITASDK/share/vita.toolchain.cmake \
#         -DCMAKE_BUILD_TYPE=Release
#   cmake --build build-vita -j
# vitasdk's libraries: vdpm install zlib vgx (its libvcg compiles the shaders).
#
# Included by CMakeLists.txt once the engine (doom_engine) is defined.

include("${VITASDK}/share/vita.cmake" REQUIRED)

# The PSP's MIPS compiler makes char signed, ARM's unsigned: the engine as
# on the PSP (its text, its tables, a demo played the same).
target_compile_options(doom_engine PUBLIC -fsigned-char)
# A frame at the most: the Vita's screen, 960x544 (NATIVE's: core/doomdef.h).
target_compile_definitions(doom_engine PUBLIC DOOM_MAX_SCREEN_WIDTH=960 DOOM_MAX_SCREEN_HEIGHT=544)

add_executable(doom_vita
    src/platform/vita/main.cpp
    src/platform/vita/Gxm.cpp
    src/platform/vita/VitaFileSystem.cpp
    src/platform/vita/VitaInput.cpp
    src/platform/vita/VitaNetwork.cpp
    src/platform/vita/VitaRenderer3D.cpp
    src/platform/vita/VitaSaveStorage.cpp
    src/platform/vita/VitaSystem.cpp
    src/platform/vita/VitaVideo.cpp
)
target_compile_options(doom_vita PRIVATE -Wall -Wextra)
target_link_options(doom_vita PRIVATE -Wl,-Map=${CMAKE_BINARY_DIR}/doom_vita.map)
target_link_libraries(doom_vita PRIVATE
    doom_engine
    vcg z m
    SceAppUtil_stub
    SceCommonDialog_stub
    SceCtrl_stub
    SceDisplay_stub
    SceGxm_stub
    SceNet_stub
    SceNetCtl_stub
    ScePspnetAdhoc_stub
    ScePower_stub
    SceRtc_stub
    SceSysmodule_stub
)

# The LiveArea's version ("01.00": the major and minor version).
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

set(DOOM_VITA_TITLE "DOOM" CACHE STRING "The name under the LiveArea's bubble")
set(DOOM_VITA_TITLEID "DMPS00001" CACHE STRING "The app's title ID (four letters, five digits)")
# (The code knows it too: the system's network dialog is given it.)
target_compile_definitions(doom_vita PRIVATE DOOM_VITA_TITLEID="${DOOM_VITA_TITLEID}")
set(_sys ${CMAKE_SOURCE_DIR}/src/platform/vita/sce_sys)
# (UNSAFE: the system's ad-hoc network modules load only so.)
vita_create_self(eboot.bin doom_vita UNSAFE)
vita_create_vpk(DOOM.vpk ${DOOM_VITA_TITLEID} eboot.bin
    VERSION "${_major}.${_minor}"
    NAME "${DOOM_VITA_TITLE}"
    FILE ${_sys}/icon0.png sce_sys/icon0.png
    FILE ${_sys}/livearea/contents/bg.png sce_sys/livearea/contents/bg.png
    FILE ${_sys}/livearea/contents/startup.png sce_sys/livearea/contents/startup.png
    FILE ${_sys}/livearea/contents/template.xml sce_sys/livearea/contents/template.xml
)

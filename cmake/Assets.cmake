# Our own files, built into the program: one list, for the PSP build
# (CMakeLists.txt) and the host build (the dev repository's). Read through
# core/a_assets (assets::builtin, assets::read: the game folder's ART/ first).
#
#   include(cmake/Assets.cmake)
#   doom_assets(<target> [SOUNDFONT])
#
#   ui.png              the UI's sprite sheet (render/v_art); art/ui.txt places
#                       its pictures, made constants (art::sprites)
#   icons/<NAME>.PNG    the default player icons (art/icons/), put in the
#                       Memory Stick's icons/ by the installation
#   soundfont.sf2       the SoundFont built in (SOUNDFONT: the PSP's; another
#                       .sf2: -DBUILTIN_SOUNDFONT=/path/to/it.sf2)
include(${CMAKE_CURRENT_LIST_DIR}/EmbedFile.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/SpriteHeader.cmake)
get_filename_component(DOOM_GAME_DIR ${CMAKE_CURRENT_LIST_DIR}/.. ABSOLUTE)
set(BUILTIN_SOUNDFONT ${DOOM_GAME_DIR}/third_party/hl1mgm/HL1MGM.sf2
    CACHE FILEPATH "The SoundFont built into the EBOOT")

function(doom_assets target)
    cmake_parse_arguments(ASSETS "SOUNDFONT" "" "" ${ARGN})
    set(pairs ui.png ${DOOM_GAME_DIR}/art/ui.png)
    file(GLOB icons CONFIGURE_DEPENDS ${DOOM_GAME_DIR}/art/icons/*.PNG)
    list(SORT icons)
    foreach(icon IN LISTS icons)
        get_filename_component(name ${icon} NAME)
        list(APPEND pairs icons/${name} ${icon})
    endforeach()
    if(ASSETS_SOUNDFONT)
        list(APPEND pairs soundfont.sf2 ${BUILTIN_SOUNDFONT})
        # (SETTINGS calls it by its file's name.)
        get_filename_component(fontName ${BUILTIN_SOUNDFONT} NAME_WLE)
        string(TOUPPER ${fontName} fontName)
        target_compile_definitions(${target} PRIVATE BUILTIN_SOUNDFONT_NAME="${fontName}")
    endif()
    doom_embed_files(${target} ${CMAKE_BINARY_DIR}/generated/assets.inc ${pairs})
    doom_sprite_header(${target} ${DOOM_GAME_DIR}/art/ui.txt
                       ${CMAKE_BINARY_DIR}/generated/art_sprites.inc)
endfunction()

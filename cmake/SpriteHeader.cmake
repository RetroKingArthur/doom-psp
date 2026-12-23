# The sprite sheet's pictures as C++ constants: art/ui.txt's lines
# ("buttons.cross 0 0 8 8": a name, its place and size in art/ui.png) made
# into art::sprites::buttons::cross and so on, at build time, made again when
# the index changes (render/v_art.h includes it).
#
#   include(cmake/SpriteHeader.cmake)
#   doom_sprite_header(<target> <art/ui.txt> <output .inc>)
#
# (This file is also the script that writes it: cmake -P.)
if(CMAKE_SCRIPT_MODE_FILE)
    file(STRINGS "${IN}" lines)
    set(out "// Made from ${IN} by cmake/SpriteHeader.cmake: do not edit.\n")
    set(all "")
    foreach(line IN LISTS lines)
        if(line STREQUAL "")
            continue()
        endif()
        if(NOT line MATCHES "^([A-Za-z_][A-Za-z0-9_]*(\\.[A-Za-z_][A-Za-z0-9_]*)+) +([0-9]+) +([0-9]+) +([0-9]+) +([0-9]+)$")
            message(FATAL_ERROR "${IN}: not \"group.name x y width height\": ${line}")
        endif()
        set(name ${CMAKE_MATCH_1})
        set(rect "${CMAKE_MATCH_3}, ${CMAKE_MATCH_4}, ${CMAKE_MATCH_5}, ${CMAKE_MATCH_6}")
        string(REGEX MATCH "[A-Za-z0-9_]+$" leaf "${name}")
        string(REGEX REPLACE "\\.[A-Za-z0-9_]+$" "" group "${name}")
        string(REPLACE "." "::" group "${group}")
        string(APPEND out "namespace sprites::${group} {\ninline constexpr Sprite ${leaf}{${rect}};\n}\n")
        string(REPLACE "." "::" qualified "${name}")
        string(APPEND all "    &${qualified},\n")
    endforeach()
    string(APPEND out "namespace sprites {\n// Every one (art::init checks each is inside the sheet).\ninline constexpr const Sprite* all[] = {\n${all}};\n}\n")
    file(WRITE "${OUT}" "${out}")
    return()
endif()

function(doom_sprite_header target input output)
    add_custom_command(
        OUTPUT ${output}
        COMMAND ${CMAKE_COMMAND} -DIN=${input} -DOUT=${output}
                -P ${CMAKE_CURRENT_FUNCTION_LIST_FILE}
        DEPENDS ${input} ${CMAKE_CURRENT_FUNCTION_LIST_FILE}
        VERBATIM)
    target_sources(${target} PRIVATE ${output})
    get_filename_component(dir ${output} DIRECTORY)
    target_include_directories(${target} PUBLIC ${dir})
endfunction()

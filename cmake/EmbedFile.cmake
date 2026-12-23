# Built-in files: a file's bytes as a C++ array, made at build time and made
# again when the file changes (art/ui.png, the UI's sprite sheet).
#
#   include(cmake/EmbedFile.cmake)
#   doom_embed(<target> <name> <input file> <output .inc>)
#
# The .inc holds `alignas(4) const unsigned char <name>[]` and
# `const std::size_t <name>_size`; the target's sources include it by its file
# name. (This file is also the script that writes it: cmake -P.)
if(CMAKE_SCRIPT_MODE_FILE)
    file(READ "${IN}" hex HEX)
    string(LENGTH "${hex}" length)
    math(EXPR size "${length} / 2")
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
    file(WRITE "${OUT}"
        "// Made from ${IN} by cmake/EmbedFile.cmake: do not edit.\n"
        "alignas(4) const unsigned char ${NAME}[] = {${bytes}};\n"
        "const std::size_t ${NAME}_size = ${size};\n")
    return()
endif()

function(doom_embed target name input output)
    add_custom_command(
        OUTPUT ${output}
        COMMAND ${CMAKE_COMMAND} -DIN=${input} -DOUT=${output} -DNAME=${name}
                -P ${CMAKE_CURRENT_FUNCTION_LIST_FILE}
        DEPENDS ${input} ${CMAKE_CURRENT_FUNCTION_LIST_FILE}
        VERBATIM)
    target_sources(${target} PRIVATE ${output})
    get_filename_component(dir ${output} DIRECTORY)
    target_include_directories(${target} PRIVATE ${dir})
endfunction()

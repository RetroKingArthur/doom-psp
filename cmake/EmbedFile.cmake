# Built-in files: files' bytes as C++ arrays, made at build time and made
# again when one changes (cmake/Assets.cmake lists ours; core/a_assets reads
# them).
#
#   include(cmake/EmbedFile.cmake)
#   doom_embed_files(<target> <output .inc> <name> <file> [<name> <file>...])
#
# The .inc holds each file as `alignas(64) const unsigned char` (the
# SoundFont is read from where it lies by the Media Engine: cache lines) and
# a table, `const BuiltinFile kBuiltinFiles[]` of {name, data, size}, for a
# source that declares BuiltinFile first. (This file is also the script that
# writes it: cmake -P.)
if(CMAKE_SCRIPT_MODE_FILE)
    string(REPLACE "|" ";" names "${NAMES}")
    string(REPLACE "|" ";" files "${FILES}")
    set(out "// Made by cmake/EmbedFile.cmake: do not edit.\n")
    set(table "")
    set(index 0)
    foreach(name file IN ZIP_LISTS names files)
        file(READ "${file}" hex HEX)
        string(LENGTH "${hex}" length)
        math(EXPR size "${length} / 2")
        string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
        string(APPEND out "// ${file}\nalignas(64) const unsigned char kBuiltin${index}[] = {${bytes}};\n")
        string(APPEND table "    {\"${name}\", kBuiltin${index}, ${size}},\n")
        math(EXPR index "${index} + 1")
    endforeach()
    string(APPEND out "const BuiltinFile kBuiltinFiles[] = {\n${table}};\n")
    file(WRITE "${OUT}" "${out}")
    return()
endif()

function(doom_embed_files target output)
    set(names "")
    set(files "")
    set(rest ${ARGN})
    while(rest)
        list(POP_FRONT rest name file)
        list(APPEND names ${name})
        list(APPEND files ${file})
    endwhile()
    string(REPLACE ";" "|" joinedNames "${names}")
    string(REPLACE ";" "|" joinedFiles "${files}")
    add_custom_command(
        OUTPUT ${output}
        COMMAND ${CMAKE_COMMAND} "-DNAMES=${joinedNames}" "-DFILES=${joinedFiles}" -DOUT=${output}
                -P ${CMAKE_CURRENT_FUNCTION_LIST_FILE}
        DEPENDS ${files} ${CMAKE_CURRENT_FUNCTION_LIST_FILE}
        VERBATIM)
    target_sources(${target} PRIVATE ${output})
    get_filename_component(dir ${output} DIRECTORY)
    target_include_directories(${target} PRIVATE ${dir})
endfunction()

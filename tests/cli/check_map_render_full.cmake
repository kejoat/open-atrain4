# `openA4-cli map render --full` (#170): the whole map as one PNG. Inputs: CLI, WORK_DIR, REAL (ON/OFF).
# REAL=OFF, without game data: --help describes --full, and missing input files end in an error exit without a picture.
# REAL=ON, with the player's own data (local only, never in CI): A4_TEST_EXE = the unpatched _.EXE (its folder holds
# TILE.DAT, T01..T08.X32, MT.X32, TV.DAT, PLT1.COL), A4_TEST_MAPS = map folders separated by ';'. The first map is
# written at scale 1 and 2: the printed size must match the PNG header, be larger than the 640 x 480 view and double
# with --scale 2. Without the variables it prints SKIPPED.
file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")

if(NOT REAL)
    execute_process(COMMAND "${CLI}" map render --help OUTPUT_VARIABLE help RESULT_VARIABLE rc)
    if(NOT rc EQUAL 0 OR NOT help MATCHES "--full +the whole map as one picture")
        message(FATAL_ERROR "map render --help (exit ${rc}) does not describe --full:\n${help}")
    endif()
    execute_process(COMMAND "${CLI}" map render "${WORK_DIR}/no-such-map" --exe "${WORK_DIR}/no-such.exe"
                            --out "${WORK_DIR}/missing.png" --full
                    OUTPUT_VARIABLE output ERROR_VARIABLE errors RESULT_VARIABLE rc)
    if(NOT rc MATCHES "^[12]$" OR EXISTS "${WORK_DIR}/missing.png")
        message(FATAL_ERROR "map render --full without input files: exit '${rc}', expected the error exit 1 or 2 and "
                            "no picture\n${output}\n${errors}")
    endif()
    return()
endif()

if("$ENV{A4_TEST_EXE}" STREQUAL "" OR "$ENV{A4_TEST_MAPS}" STREQUAL "")
    message(STATUS "SKIPPED: A4_TEST_EXE or A4_TEST_MAPS not set (runs locally only)")
    return()
endif()

# The width and height of a PNG from its IHDR chunk (bytes 16..23, big endian).
function(png_size path out_w out_h)
    file(READ "${path}" header OFFSET 16 LIMIT 8 HEX)
    string(SUBSTRING "${header}" 0 8 w)
    string(SUBSTRING "${header}" 8 8 h)
    math(EXPR w "0x${w}")
    math(EXPR h "0x${h}")
    set(${out_w} ${w} PARENT_SCOPE)
    set(${out_h} ${h} PARENT_SCOPE)
endfunction()

set(maps "$ENV{A4_TEST_MAPS}")
list(GET maps 0 map)
foreach(scale IN ITEMS 1 2)
    set(png "${WORK_DIR}/full-${scale}.png")
    execute_process(COMMAND "${CLI}" map render "${map}" --exe "$ENV{A4_TEST_EXE}" --out "${png}" --full
                            --scale ${scale}
                    OUTPUT_VARIABLE output ERROR_VARIABLE errors RESULT_VARIABLE rc)
    if(NOT rc EQUAL 0 OR NOT EXISTS "${png}")
        message(FATAL_ERROR "map render ${map} --full --scale ${scale}: exit ${rc}\n${output}\n${errors}")
    endif()
    if(NOT output MATCHES "whole map ([0-9]+) x ([0-9]+), scale ${scale}, written")
        message(FATAL_ERROR "map render --full --scale ${scale}: no size line in the output:\n${output}")
    endif()
    set(printed_w ${CMAKE_MATCH_1})
    set(printed_h ${CMAKE_MATCH_2})
    png_size("${png}" w h)
    if(NOT w EQUAL printed_w OR NOT h EQUAL printed_h)
        message(FATAL_ERROR "--scale ${scale}: the PNG is ${w} x ${h}, the output says ${printed_w} x ${printed_h}")
    endif()
    set(w${scale} ${w})
    set(h${scale} ${h})
endforeach()
if(w1 LESS_EQUAL 640 OR h1 LESS_EQUAL 480)
    message(FATAL_ERROR "the whole map (${w1} x ${h1}) is not larger than the 640 x 480 view")
endif()
math(EXPR w_twice "${w1} * 2")
math(EXPR h_twice "${h1} * 2")
if(NOT w2 EQUAL w_twice OR NOT h2 EQUAL h_twice)
    message(FATAL_ERROR "--scale 2 gives ${w2} x ${h2}, expected twice ${w1} x ${h1}")
endif()
message(STATUS "map render --full ${map}: ${w1} x ${h1}, at scale 2 ${w2} x ${h2}")

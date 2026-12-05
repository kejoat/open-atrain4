# Runs `openA4-cli mod check` on a fixture mod and checks the exit code and the output (roadmap M8.14).
# Inputs: CLI (openA4-cli), MOD (folder), EXPECT_RC (exit code), EXPECT (regex the output must match),
# optional EXTRA (more arguments, ;-list), optional ZIP_DIR (pack MOD into <ZIP_DIR>/<name>.zip and check the zip).
set(target "${MOD}")
if(ZIP_DIR)
    get_filename_component(name "${MOD}" NAME)
    file(REMOVE_RECURSE "${ZIP_DIR}")
    file(MAKE_DIRECTORY "${ZIP_DIR}")
    file(GLOB entries RELATIVE "${MOD}" "${MOD}/*")
    set(target "${ZIP_DIR}/${name}.zip")
    execute_process(COMMAND "${CMAKE_COMMAND}" -E tar cf "${target}" --format=zip ${entries}
                    WORKING_DIRECTORY "${MOD}" RESULT_VARIABLE zip_rc)
    if(NOT zip_rc EQUAL 0)
        message(FATAL_ERROR "cannot pack ${MOD} into ${target}")
    endif()
endif()
execute_process(COMMAND "${CLI}" --log-level warn mod check "${target}" ${EXTRA}
                OUTPUT_VARIABLE output ERROR_VARIABLE errors RESULT_VARIABLE rc)
message(STATUS "${output}")
if(NOT rc EQUAL EXPECT_RC)
    message(FATAL_ERROR "mod check ${target}: exit code ${rc}, expected ${EXPECT_RC}\n${errors}")
endif()
if(NOT output MATCHES "${EXPECT}")
    message(FATAL_ERROR "mod check ${target}: the output does not match '${EXPECT}'")
endif()

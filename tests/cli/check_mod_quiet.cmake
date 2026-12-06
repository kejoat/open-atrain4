# `openA4-cli mod list` without --log-level prints only its result: nothing on stderr (the default level of `mod` is
# warn; debug builds would otherwise print dozens of debug lines). Inputs: CLI, MODS, EXPECT_RC.
unset(ENV{OPENA4_LOG})
execute_process(COMMAND "${CLI}" mod list --mods-dir "${MODS}" OUTPUT_VARIABLE output ERROR_VARIABLE errors
                RESULT_VARIABLE rc)
message(STATUS "${output}")
if(NOT rc EQUAL EXPECT_RC)
    message(FATAL_ERROR "mod list ${MODS}: exit code ${rc}, expected ${EXPECT_RC}\n${errors}")
endif()
if(NOT output MATCHES "mods folder: ")
    message(FATAL_ERROR "mod list ${MODS}: no result in the output")
endif()
if(EXPECT_RC EQUAL 0 AND NOT errors STREQUAL "")
    message(FATAL_ERROR "mod list printed log lines without --log-level:\n${errors}")
endif()

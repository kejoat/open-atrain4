# Headless smoke run of the first start without game data (ADR 0018), no game files needed: 1) --version prints the
# CMake project version; 2) an empty user folder shows the import screen for a few frames; 3) --import of a missing
# source exits 3 with a JSON result; 4) headless without --data or --user-dir is a usage error.
file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")

execute_process(COMMAND "${APP}" --version OUTPUT_VARIABLE out RESULT_VARIABLE result)
if(NOT result EQUAL 0 OR NOT out MATCHES "^OpenA4 ${VERSION}")
    message(FATAL_ERROR "openA4 --version: exit ${result}, output '${out}' (expected 'OpenA4 ${VERSION}')")
endif()

execute_process(
    COMMAND "${APP}" --headless --frames 10 --user-dir "${WORK_DIR}/user" --log-level debug
    OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE result)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "openA4 first start (import screen) failed with exit code ${result}\n${out}\n${err}")
endif()
if(NOT EXISTS "${WORK_DIR}/user/logs/openA4.log")
    message(FATAL_ERROR "the first start wrote no log")
endif()
file(READ "${WORK_DIR}/user/logs/openA4.log" log)
if(NOT log MATCHES "first-run import screen")
    message(FATAL_ERROR "the first start did not show the import screen:\n${log}")
endif()

execute_process(
    COMMAND "${APP}" --import "${WORK_DIR}/no-such-cd.cue" --no-audio --user-dir "${WORK_DIR}/user"
    OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE result)
if(NOT result EQUAL 3 OR NOT out MATCHES "\"status\": \"source-problem\"")
    message(FATAL_ERROR "openA4 --import <missing>: exit ${result} (expected 3), output:\n${out}\n${err}")
endif()
if(EXISTS "${WORK_DIR}/user/data/import.json")
    message(FATAL_ERROR "a failed import wrote import.json")
endif()

execute_process(COMMAND "${APP}" --headless --frames 1 OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE result)
if(NOT result EQUAL 2)
    message(FATAL_ERROR "openA4 --headless without --data/--user-dir: exit ${result} (expected 2)\n${err}")
endif()

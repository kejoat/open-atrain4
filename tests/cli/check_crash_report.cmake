# Runs "openA4-cli selftest-crash <KIND>" and checks the crash report it writes (registered in src/cli/CMakeLists.txt).
# Inputs: CLI (executable), KIND (segv|abort|exception), WORK_DIR (scratch folder), SKIP_REASON (skip if set).
if(SKIP_REASON)
    message("SKIPPED: ${SKIP_REASON}")
    return()
endif()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")
# Module level info: the DEBUG marker must still appear in the report (ring buffer) but not in the log file.
execute_process(
    COMMAND "${CLI}" --log-level info --log-file "${WORK_DIR}/openA4.log" --crash-dir "${WORK_DIR}/crash"
            selftest-crash ${KIND}
    RESULT_VARIABLE result
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err
    TIMEOUT 150)
set(context "exit: ${result}\n--- stdout ---\n${out}\n--- stderr ---\n${err}")

if(result EQUAL 0)
    message(FATAL_ERROR "selftest-crash ${KIND} exited with 0, expected a crash\n${context}")
endif()

file(GLOB reports "${WORK_DIR}/crash/crash-*.txt")
list(LENGTH reports count)
if(NOT count EQUAL 1)
    message(FATAL_ERROR "expected 1 crash report in ${WORK_DIR}/crash, found ${count}: ${reports}\n${context}")
endif()
file(READ "${reports}" report)

if(KIND STREQUAL "segv")
    set(reason_regex "reason: +(SIGSEGV|EXCEPTION_ACCESS_VIOLATION)")
elseif(KIND STREQUAL "abort")
    set(reason_regex "reason: +SIGABRT")
else()
    set(reason_regex "reason: +unhandled C\\+\\+ exception [^\n]*selftest: unhandled exception \\(kind exception\\)")
endif()

set(expected
    "OpenA4 crash report"
    "== Active scopes"
    "#0 SelftestCrash [kind=${KIND}]"
    "#1 LoadMap [file=SELFTEST.MAP slot=3]"
    "#2 TickTrain [train=7 x=17 y=42]  in "
    "tick_train ("
    "selftest_crash.cpp:"
    "SelftestWorker [worker=1 job=idle]"
    "selftest-crash: loading map SELFTEST.MAP into slot 3"
    "selftest-crash: debug marker 4711"
    "selftest-crash: crashing now (${KIND})"
    "== Stack trace (symbolized) =="
    "crash_now"
    "game date: 1995-04-01"
    "== End of report ==")
set(missing "")
foreach(text IN LISTS expected)
    string(FIND "${report}" "${text}" pos)
    if(pos EQUAL -1)
        string(APPEND missing "  '${text}'\n")
    endif()
endforeach()
if(NOT report MATCHES "${reason_regex}")
    string(APPEND missing "  regex '${reason_regex}'\n")
endif()
if(missing)
    message(FATAL_ERROR "crash report ${reports} lacks:\n${missing}--- report ---\n${report}\n${context}")
endif()

file(READ "${WORK_DIR}/openA4.log" log_text)
string(FIND "${log_text}" "debug marker 4711" pos)
if(NOT pos EQUAL -1)
    message(FATAL_ERROR "DEBUG line reached the log file although the level is info:\n${log_text}")
endif()
string(FIND "${log_text}" "loading map SELFTEST.MAP" pos)
if(pos EQUAL -1)
    message(FATAL_ERROR "INFO line missing from the log file:\n${log_text}")
endif()
if(WIN32)
    string(REGEX REPLACE "\\.txt$" ".dmp" dump "${reports}")
    if(NOT EXISTS "${dump}")
        message(FATAL_ERROR "minidump ${dump} missing\n--- report ---\n${report}")
    endif()
endif()
message(STATUS "crash report OK: ${reports}")

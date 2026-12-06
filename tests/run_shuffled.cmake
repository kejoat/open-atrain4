# ctest "oa4_tests.shuffled": the whole Catch2 suite in ONE process in random order. ctest runs every test case in its
# own process, so it cannot see a case that leaves process-wide state (statics, temp folders, the working directory)
# behind for a later one; this run can. Opt-in: skipped unless OPENA4_TEST_SHUFFLE is set (build.ps1 -Shuffle,
# OPENA4_TEST_SHUFFLE=1 ./build.sh test). The seed is OPENA4_TEST_SHUFFLE_SEED or a fresh random one; a failure prints
# the seed so the same order can be replayed. OPENA4_TEST_SHUFFLE_FILTER limits the run to a Catch2 test spec.
#   cmake -DTEST_EXE=<path to oa4_tests> -P run_shuffled.cmake
if("$ENV{OPENA4_TEST_SHUFFLE}" STREQUAL "" OR "$ENV{OPENA4_TEST_SHUFFLE}" STREQUAL "0")
    message("shuffled run not requested (set OPENA4_TEST_SHUFFLE=1)")
    return()
endif()
if(NOT TEST_EXE)
    message(FATAL_ERROR "run_shuffled.cmake: TEST_EXE is not set")
endif()

if(NOT "$ENV{OPENA4_TEST_SHUFFLE_SEED}" STREQUAL "")
    set(seed "$ENV{OPENA4_TEST_SHUFFLE_SEED}")
else()
    string(RANDOM LENGTH 9 ALPHABET 0123456789 seed)
    string(REGEX REPLACE "^0+" "" seed "${seed}")
    if(seed STREQUAL "")
        set(seed 1)
    endif()
endif()

# Optional Catch2 test spec to shuffle only a part of the suite, e.g. "[app]" (the whole suite takes long in Debug)
set(spec "$ENV{OPENA4_TEST_SHUFFLE_FILTER}")
message("oa4_tests ${spec} --order rand --rng-seed ${seed}")
execute_process(COMMAND "${TEST_EXE}" ${spec} --order rand --rng-seed "${seed}" RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "the shuffled suite failed with seed ${seed} (exit ${rc}); replay this order with "
                        "OPENA4_TEST_SHUFFLE_SEED=${seed} OPENA4_TEST_SHUFFLE_FILTER=${spec}")
endif()
message("shuffled suite passed with seed ${seed}")

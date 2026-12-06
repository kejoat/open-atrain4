# Unit tests (Catch2), one executable for all modules: every tests/<module>/*_test.cpp is picked up automatically,
# so modules can add tests without editing this file. Tests that need the original game data are skipped unless
# A4_GAME_DIR is set.
find_package(Catch2 3 CONFIG REQUIRED)
find_package(libzip CONFIG REQUIRED)  # the mod package tests build their zip files in memory
find_package(ZLIB REQUIRED)  # the local-only picture test reads the RGB captures of the original
find_package(unofficial-sodium CONFIG REQUIRED)  # the mod index tests make real Ed25519 key pairs (D12)
include(Catch)

file(GLOB_RECURSE OA4_TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*_test.cpp")
add_executable(oa4_tests ${OA4_TEST_SOURCES})
# Link every oa4 module library that exists (modules register themselves in the global property).
get_property(OA4_MODULES GLOBAL PROPERTY OA4_MODULE_TARGETS)
# imgui: the editor shell test runs ImGui frames in a bare context (no window).
find_package(imgui CONFIG REQUIRED)
target_link_libraries(oa4_tests PRIVATE ${OA4_MODULES} Catch2::Catch2WithMain libzip::zip imgui::imgui ZLIB::ZLIB)
target_link_libraries(oa4_tests PRIVATE unofficial-sodium::sodium)
target_compile_definitions(oa4_tests PRIVATE SODIUM_STATIC=1)
if(WIN32)
    target_link_libraries(oa4_tests PRIVATE ws2_32)  # the loopback HTTP server of https_fetcher_test.cpp
endif()
openA4_configure_target(oa4_tests)
catch_discover_tests(oa4_tests)
# The whole suite in one process in random order, opt-in (OPENA4_TEST_SHUFFLE=1, build.ps1 -Shuffle): finds test cases
# that leak process-wide state into later ones, which the per-case ctest runs above cannot see. Skipped otherwise.
add_test(NAME oa4_tests.shuffled
         COMMAND "${CMAKE_COMMAND}" "-DTEST_EXE=$<TARGET_FILE:oa4_tests>" -P "${CMAKE_CURRENT_SOURCE_DIR}/run_shuffled.cmake")
set_tests_properties(oa4_tests.shuffled PROPERTIES SKIP_REGULAR_EXPRESSION "shuffled run not requested" TIMEOUT 3600
                                                   LABELS shuffle)

# Mod manifest samples (tests/mods/manifests/{good,bad,bad-semantic}), shared with scripts/ci/check_mod_schema.py.
target_compile_definitions(oa4_tests PRIVATE OA4_MOD_SAMPLES_DIR="${PROJECT_SOURCE_DIR}/tests/mods/manifests")
# Lua sandbox scripts with recorded expected output (tests/scripting/data), checked on every CI platform.
target_compile_definitions(oa4_tests PRIVATE OA4_SCRIPTING_DATA_DIR="${PROJECT_SOURCE_DIR}/tests/scripting/data")
# Lua test mods (tests/scripting/mods), e.g. the D11 sample "monthly subsidy" (M8.9).
target_compile_definitions(oa4_tests PRIVATE OA4_SCRIPTING_MODS_DIR="${PROJECT_SOURCE_DIR}/tests/scripting/mods")
# Sample mods for players (examples/mods, M8.15): loaded by tests/scripting/example_mods_test.cpp.
target_compile_definitions(oa4_tests PRIVATE OA4_EXAMPLE_MODS_DIR="${PROJECT_SOURCE_DIR}/examples/mods")

# libFuzzer targets for the inputs a mod or a foreign save controls (off by default; need clang with
# -fsanitize=fuzzer): mod.json, zip packages, PNG and WAV assets, MUX videos, FLI/FLC animations, the save sidecar,
# mod storage, the mod index with its signature file, the Lua lint (M8.4, M8.13, M8.16, D4) and editor command
# sequences (M9.12). Each target is also a ctest "fuzz-smoke.<name>" (label fuzz-smoke): a short run with a fixed
# seed from the seed files of the repository; the linux-clang-sanitize preset (CI) builds and runs them.
option(OPENA4_BUILD_FUZZERS "Build the libFuzzer targets (needs a compiler that supports -fsanitize=fuzzer)" OFF)
option(OPENA4_FUZZERS_REQUIRED "Stop the configure step when OPENA4_BUILD_FUZZERS cannot build them (CI)" OFF)
# full: -fsanitize=fuzzer-no-link in every module (long fuzzing campaigns; slows the other tests of the build down),
# light: only the edge counters (enough guidance for the smoke runs, cheap for the unit tests), off: none.
set(OPENA4_FUZZ_MODULE_COVERAGE "full" CACHE STRING "Coverage instrumentation of the modules for the fuzzers: full, light or off")
set(OPENA4_FUZZ_SMOKE_SECONDS "5" CACHE STRING "Length of each fuzz-smoke ctest in seconds")
if(OPENA4_BUILD_FUZZERS)
    include(CheckCXXSourceCompiles)
    set(CMAKE_REQUIRED_FLAGS "-fsanitize=fuzzer")
    check_cxx_source_compiles("#include <cstdint>\n#include <cstddef>\nextern \"C\" int LLVMFuzzerTestOneInput(const std::uint8_t*, std::size_t) { return 0; }" OA4_HAVE_LIBFUZZER)
    unset(CMAKE_REQUIRED_FLAGS)
    if(OA4_HAVE_LIBFUZZER)
        # Coverage instrumentation in the modules too: without it libFuzzer only sees the target's own file and
        # cannot steer into the parsers.
        if(OPENA4_FUZZ_MODULE_COVERAGE STREQUAL "full")
            set(oa4_module_coverage -fsanitize=fuzzer-no-link)
        elseif(OPENA4_FUZZ_MODULE_COVERAGE STREQUAL "light")
            set(oa4_module_coverage -fsanitize-coverage=inline-8bit-counters,pc-table)
        elseif(NOT OPENA4_FUZZ_MODULE_COVERAGE STREQUAL "off")
            message(FATAL_ERROR "OPENA4_FUZZ_MODULE_COVERAGE must be full, light or off, not '${OPENA4_FUZZ_MODULE_COVERAGE}'")
        endif()
        if(oa4_module_coverage)
            foreach(module IN LISTS OA4_MODULES)
                target_compile_options(${module} PRIVATE ${oa4_module_coverage})
            endforeach()
        endif()
        # oa4_add_fuzzer(<name> <source> LIBS <targets>... [SEEDS <dirs>...]): the target and its smoke ctest. libFuzzer
        # writes new inputs only into its first corpus folder, so that one is in the build tree; the seed folders of
        # the repository come after it and stay untouched.
        function(oa4_add_fuzzer name source)
            cmake_parse_arguments(PARSE_ARGV 2 arg "" "" "LIBS;SEEDS")
            add_executable(${name} ${source})
            target_link_libraries(${name} PRIVATE ${arg_LIBS})
            openA4_configure_target(${name})
            target_compile_options(${name} PRIVATE -fsanitize=fuzzer,address,undefined)
            target_link_options(${name} PRIVATE -fsanitize=fuzzer,address,undefined)
            set(work "${CMAKE_CURRENT_BINARY_DIR}/fuzz-smoke/${name}")
            file(MAKE_DIRECTORY "${work}/corpus")
            set(seeds "")
            foreach(dir IN LISTS arg_SEEDS)
                list(APPEND seeds "${PROJECT_SOURCE_DIR}/${dir}")
            endforeach()
            add_test(NAME fuzz-smoke.${name}
                     COMMAND ${name} -seed=1 -max_total_time=${OPENA4_FUZZ_SMOKE_SECONDS} -timeout=20 -rss_limit_mb=2048
                             -max_len=65536 -print_final_stats=1 "-artifact_prefix=${work}/" "${work}/corpus" ${seeds}
                     WORKING_DIRECTORY "${work}")
            set_tests_properties(fuzz-smoke.${name} PROPERTIES LABELS fuzz-smoke TIMEOUT 300)
        endfunction()
        oa4_add_fuzzer(fuzz_manifest mods/fuzz/manifest_fuzz.cpp LIBS oa4::mods
                       SEEDS tests/mods/manifests/good tests/mods/manifests/bad tests/mods/manifests/bad-semantic)
        oa4_add_fuzzer(fuzz_zip_package mods/fuzz/zip_fuzz.cpp LIBS oa4::mods)
        oa4_add_fuzzer(fuzz_png fuzz/png_fuzz.cpp LIBS oa4::content)
        oa4_add_fuzzer(fuzz_wav fuzz/wav_fuzz.cpp LIBS oa4::formats)
        oa4_add_fuzzer(fuzz_mux fuzz/mux_fuzz.cpp LIBS oa4::formats)
        oa4_add_fuzzer(fuzz_flic fuzz/flic_fuzz.cpp LIBS oa4::formats)
        oa4_add_fuzzer(fuzz_sidecar fuzz/sidecar_fuzz.cpp LIBS oa4::save)
        oa4_add_fuzzer(fuzz_storage fuzz/storage_fuzz.cpp LIBS oa4::scripting)
        oa4_add_fuzzer(fuzz_mod_index mods/fuzz/mod_index_fuzz.cpp LIBS oa4::mods)
        oa4_add_fuzzer(fuzz_lua_lint fuzz/lua_lint_fuzz.cpp LIBS oa4::scripting
                       SEEDS examples/mods/loyalty_bonus/scripts tests/scripting/mods tests/cli/mod-check)
        # Editor command sequences (M9.12); the synthetic tables come from a test helper that includes Catch2.
        oa4_add_fuzzer(fuzz_editor_commands fuzz/editor_commands_fuzz.cpp LIBS oa4::editor Catch2::Catch2)
    elseif(OPENA4_FUZZERS_REQUIRED)
        message(FATAL_ERROR "OPENA4_FUZZERS_REQUIRED: the compiler does not support -fsanitize=fuzzer (libFuzzer missing?)")
    else()
        message(WARNING "OPENA4_BUILD_FUZZERS is ON but the compiler does not support -fsanitize=fuzzer; skipping")
    endif()
endif()

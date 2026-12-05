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

# Mod manifest samples (tests/mods/manifests/{good,bad,bad-semantic}), shared with scripts/ci/check_mod_schema.py.
target_compile_definitions(oa4_tests PRIVATE OA4_MOD_SAMPLES_DIR="${PROJECT_SOURCE_DIR}/tests/mods/manifests")
# Lua sandbox scripts with recorded expected output (tests/scripting/data), checked on every CI platform.
target_compile_definitions(oa4_tests PRIVATE OA4_SCRIPTING_DATA_DIR="${PROJECT_SOURCE_DIR}/tests/scripting/data")
# Lua test mods (tests/scripting/mods), e.g. the D11 sample "monthly subsidy" (M8.9).
target_compile_definitions(oa4_tests PRIVATE OA4_SCRIPTING_MODS_DIR="${PROJECT_SOURCE_DIR}/tests/scripting/mods")
# Sample mods for players (examples/mods, M8.15): loaded by tests/scripting/example_mods_test.cpp.
target_compile_definitions(oa4_tests PRIVATE OA4_EXAMPLE_MODS_DIR="${PROJECT_SOURCE_DIR}/examples/mods")

# libFuzzer targets for the inputs a mod or a foreign save controls (off by default; need clang with
# -fsanitize=fuzzer): mod.json, zip packages, PNG and WAV assets, MUX videos, the save sidecar, mod storage (M8.4,
# M8.13), FLI/FLC animations and the mod index with its signature file (D4).
option(OPENA4_BUILD_FUZZERS "Build the libFuzzer targets (needs a compiler that supports -fsanitize=fuzzer)" OFF)
if(OPENA4_BUILD_FUZZERS)
    include(CheckCXXSourceCompiles)
    set(CMAKE_REQUIRED_FLAGS "-fsanitize=fuzzer")
    check_cxx_source_compiles("#include <cstdint>\n#include <cstddef>\nextern \"C\" int LLVMFuzzerTestOneInput(const std::uint8_t*, std::size_t) { return 0; }" OA4_HAVE_LIBFUZZER)
    unset(CMAKE_REQUIRED_FLAGS)
    if(OA4_HAVE_LIBFUZZER)
        # Coverage instrumentation in the modules too: without it libFuzzer only sees the target's own file and
        # cannot steer into the parsers.
        foreach(module IN LISTS OA4_MODULES)
            target_compile_options(${module} PRIVATE -fsanitize=fuzzer-no-link)
        endforeach()
        function(oa4_add_fuzzer name source)
            add_executable(${name} ${source})
            target_link_libraries(${name} PRIVATE ${ARGN})
            openA4_configure_target(${name})
            target_compile_options(${name} PRIVATE -fsanitize=fuzzer,address,undefined)
            target_link_options(${name} PRIVATE -fsanitize=fuzzer,address,undefined)
        endfunction()
        oa4_add_fuzzer(fuzz_manifest mods/fuzz/manifest_fuzz.cpp oa4::mods)
        oa4_add_fuzzer(fuzz_zip_package mods/fuzz/zip_fuzz.cpp oa4::mods)
        oa4_add_fuzzer(fuzz_png fuzz/png_fuzz.cpp oa4::content)
        oa4_add_fuzzer(fuzz_wav fuzz/wav_fuzz.cpp oa4::formats)
        oa4_add_fuzzer(fuzz_mux fuzz/mux_fuzz.cpp oa4::formats)
        oa4_add_fuzzer(fuzz_flic fuzz/flic_fuzz.cpp oa4::formats)
        oa4_add_fuzzer(fuzz_sidecar fuzz/sidecar_fuzz.cpp oa4::save)
        oa4_add_fuzzer(fuzz_storage fuzz/storage_fuzz.cpp oa4::scripting)
        oa4_add_fuzzer(fuzz_mod_index mods/fuzz/mod_index_fuzz.cpp oa4::mods)
    else()
        message(WARNING "OPENA4_BUILD_FUZZERS is ON but the compiler does not support -fsanitize=fuzzer; skipping")
    endif()
endif()

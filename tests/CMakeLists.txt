# Unit tests (Catch2), one executable for all modules: every tests/<module>/*_test.cpp is picked up automatically,
# so modules can add tests without editing this file. Tests that need the original game data are skipped unless
# A4_GAME_DIR is set.
find_package(Catch2 3 CONFIG REQUIRED)
find_package(libzip CONFIG REQUIRED)  # the mod package tests build their zip files in memory
include(Catch)

file(GLOB_RECURSE OA4_TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*_test.cpp")
add_executable(oa4_tests ${OA4_TEST_SOURCES})
# Link every oa4 module library that exists (modules register themselves in the global property).
get_property(OA4_MODULES GLOBAL PROPERTY OA4_MODULE_TARGETS)
# imgui: the editor shell test runs ImGui frames in a bare context (no window).
find_package(imgui CONFIG REQUIRED)
target_link_libraries(oa4_tests PRIVATE ${OA4_MODULES} Catch2::Catch2WithMain libzip::zip imgui::imgui)
openA4_configure_target(oa4_tests)
catch_discover_tests(oa4_tests)

# Mod manifest samples (tests/mods/manifests/{good,bad,bad-semantic}), shared with scripts/ci/check_mod_schema.py.
target_compile_definitions(oa4_tests PRIVATE OA4_MOD_SAMPLES_DIR="${PROJECT_SOURCE_DIR}/tests/mods/manifests")
# Lua sandbox scripts with recorded expected output (tests/scripting/data), checked on every CI platform.
target_compile_definitions(oa4_tests PRIVATE OA4_SCRIPTING_DATA_DIR="${PROJECT_SOURCE_DIR}/tests/scripting/data")
# Lua test mods (tests/scripting/mods), e.g. the D11 sample "monthly subsidy" (M8.9).
target_compile_definitions(oa4_tests PRIVATE OA4_SCRIPTING_MODS_DIR="${PROJECT_SOURCE_DIR}/tests/scripting/mods")

# libFuzzer targets for the mod.json parser and the zip package reader (off by default; need clang with
# -fsanitize=fuzzer).
option(OPENA4_BUILD_FUZZERS "Build the libFuzzer targets (needs a compiler that supports -fsanitize=fuzzer)" OFF)
if(OPENA4_BUILD_FUZZERS)
    include(CheckCXXSourceCompiles)
    set(CMAKE_REQUIRED_FLAGS "-fsanitize=fuzzer")
    check_cxx_source_compiles("#include <cstdint>\n#include <cstddef>\nextern \"C\" int LLVMFuzzerTestOneInput(const std::uint8_t*, std::size_t) { return 0; }" OA4_HAVE_LIBFUZZER)
    unset(CMAKE_REQUIRED_FLAGS)
    if(OA4_HAVE_LIBFUZZER)
        add_executable(fuzz_manifest mods/fuzz/manifest_fuzz.cpp)
        target_link_libraries(fuzz_manifest PRIVATE oa4::mods)
        openA4_configure_target(fuzz_manifest)
        target_compile_options(fuzz_manifest PRIVATE -fsanitize=fuzzer,address)
        target_link_options(fuzz_manifest PRIVATE -fsanitize=fuzzer,address)
        add_executable(fuzz_zip_package mods/fuzz/zip_fuzz.cpp)
        target_link_libraries(fuzz_zip_package PRIVATE oa4::mods)
        openA4_configure_target(fuzz_zip_package)
        target_compile_options(fuzz_zip_package PRIVATE -fsanitize=fuzzer,address)
        target_link_options(fuzz_zip_package PRIVATE -fsanitize=fuzzer,address)
    else()
        message(WARNING "OPENA4_BUILD_FUZZERS is ON but the compiler does not support -fsanitize=fuzzer; skipping")
    endif()
endif()

# Unit tests (Catch2), one executable for all modules: every tests/<module>/*_test.cpp is picked up automatically,
# so modules can add tests without editing this file. Tests that need the original game data are skipped unless
# A4_GAME_DIR is set.
find_package(Catch2 3 CONFIG REQUIRED)
include(Catch)

file(GLOB_RECURSE OA4_TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*_test.cpp")
add_executable(oa4_tests ${OA4_TEST_SOURCES})
# Link every oa4 module library that exists (modules register themselves in the global property).
get_property(OA4_MODULES GLOBAL PROPERTY OA4_MODULE_TARGETS)
target_link_libraries(oa4_tests PRIVATE ${OA4_MODULES} Catch2::Catch2WithMain)
openA4_configure_target(oa4_tests)
catch_discover_tests(oa4_tests)

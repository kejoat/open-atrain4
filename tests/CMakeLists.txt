# Unit tests (Catch2). Tests that need the original game data are skipped unless A4_GAME_DIR is set.
find_package(Catch2 3 CONFIG REQUIRED)
include(Catch)

add_executable(oa4_tests core/version_test.cpp)
target_link_libraries(oa4_tests PRIVATE oa4::core Catch2::Catch2WithMain)
openA4_configure_target(oa4_tests)
catch_discover_tests(oa4_tests)

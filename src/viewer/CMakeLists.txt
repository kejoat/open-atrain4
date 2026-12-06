# openA4-viewer: asset browser (M2.8), map screen (M3.5-M3.7, --map) and platform/render diagnostics (M2.7 test pattern).
# A tool next to openA4-cli, not the game (that is src/app), so it gets its own folder.
find_package(imgui CONFIG REQUIRED)

# Data folder scan, asset loaders, the game's UI data and the synthetic data writer: shared with the game (src/app).
add_library(oa4_viewer_data STATIC data_set.cpp assets.cpp game_ui.cpp synthetic_data.cpp mod_assets.cpp)
add_library(oa4::viewer_data ALIAS oa4_viewer_data)
target_include_directories(oa4_viewer_data PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(oa4_viewer_data PUBLIC oa4::core oa4::formats oa4::content oa4::mods oa4::ui oa4::platform)
openA4_configure_target(oa4_viewer_data)

add_executable(openA4-viewer main.cpp test_pattern.cpp draw.cpp browser.cpp selftest.cpp map_viewer.cpp ui_demo.cpp)
target_include_directories(openA4-viewer PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(openA4-viewer PRIVATE oa4::viewer_data oa4::core oa4::formats oa4::content oa4::render oa4::ui
                                            oa4::platform imgui::imgui)
openA4_configure_target(openA4-viewer)

# Smoke tests: dummy video/audio drivers + software renderer, three frames. Run in CI on every platform.
if(OPENA4_BUILD_TESTS)
    enable_testing()
    add_test(NAME viewer.smoke-headless
             COMMAND openA4-viewer --headless --frames 3 --tone --log-level debug)
    # Browser mode with a small synthetic data folder written by the viewer itself (no game files).
    add_test(NAME viewer.make-synthetic-data
             COMMAND openA4-viewer --write-synthetic-data "${CMAKE_CURRENT_BINARY_DIR}/synthetic-data")
    add_test(NAME viewer.smoke-browser
             COMMAND openA4-viewer --headless --frames 20 --data "${CMAKE_CURRENT_BINARY_DIR}/synthetic-data"
                     --log-level debug)
    add_test(NAME viewer.selftest-synthetic
             COMMAND openA4-viewer --selftest-load-all --data "${CMAKE_CURRENT_BINARY_DIR}/synthetic-data")
    # Fixtures, not DEPENDS: ctest runs the writer first also under -j and when only a consumer is selected (-R, -I).
    set_tests_properties(viewer.make-synthetic-data PROPERTIES FIXTURES_SETUP viewer_synthetic_data)
    set_tests_properties(viewer.smoke-browser viewer.selftest-synthetic PROPERTIES FIXTURES_REQUIRED viewer_synthetic_data)
    # M8.5 + D6 (b): a synthetic mod over the synthetic data; the self test must use 9 replacements (2 of them HD art)
    # and reject 2 (wrong sizes).
    add_test(NAME viewer.make-synthetic-mod
             COMMAND openA4-viewer --write-synthetic-mod "${CMAKE_CURRENT_BINARY_DIR}/synthetic-mods/synthetic_art")
    add_test(NAME viewer.selftest-mod
             COMMAND openA4-viewer --selftest-load-all --data "${CMAKE_CURRENT_BINARY_DIR}/synthetic-data"
                     --mods-dir "${CMAKE_CURRENT_BINARY_DIR}/synthetic-mods")
    set_tests_properties(viewer.make-synthetic-mod PROPERTIES FIXTURES_SETUP viewer_synthetic_mod)
    set_tests_properties(viewer.selftest-mod PROPERTIES
        FIXTURES_REQUIRED "viewer_synthetic_data;viewer_synthetic_mod"
        PASS_REGULAR_EXPRESSION "mods: 1 loaded, 9 replacement\\(s\\) used, 2 rejected\n0 failure\\(s\\)")
    add_test(NAME viewer.smoke-browser-mod
             COMMAND openA4-viewer --headless --frames 20 --data "${CMAKE_CURRENT_BINARY_DIR}/synthetic-data"
                     --mods-dir "${CMAKE_CURRENT_BINARY_DIR}/synthetic-mods" --log-level debug)
    set_tests_properties(viewer.smoke-browser-mod PROPERTIES
        FIXTURES_REQUIRED "viewer_synthetic_data;viewer_synthetic_mod")
    # LeakSanitizer: system libraries SDL loads at runtime (D-Bus, X11, Mesa) keep allocations until exit.
    set_tests_properties(viewer.smoke-headless viewer.smoke-browser viewer.selftest-synthetic viewer.selftest-mod
                         viewer.smoke-browser-mod PROPERTIES
        TIMEOUT 60
        ENVIRONMENT "LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tests/viewer/lsan.supp:print_suppressions=0")
    # See src/cli/CMakeLists.txt: the root test file must include this folder's tests directly.
    set_property(DIRECTORY "${PROJECT_SOURCE_DIR}" APPEND PROPERTY TEST_INCLUDE_FILES
                 "${CMAKE_CURRENT_BINARY_DIR}/CTestTestfile.cmake")
endif()

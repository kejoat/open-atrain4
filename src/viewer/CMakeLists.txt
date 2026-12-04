# openA4-viewer: asset viewer and diagnostics tool (M2.7 platform/render test pattern; M2.8 asset browser).
# A tool next to openA4-cli, not the game (that will be src/app), so it gets its own folder.
find_package(imgui CONFIG REQUIRED)

add_executable(openA4-viewer main.cpp test_pattern.cpp)
target_include_directories(openA4-viewer PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(openA4-viewer PRIVATE oa4::core oa4::formats oa4::render oa4::platform imgui::imgui)
openA4_configure_target(openA4-viewer)

# Smoke test: dummy video/audio drivers + software renderer, three frames, test tone. Runs in CI on every platform.
if(OPENA4_BUILD_TESTS)
    enable_testing()
    add_test(NAME viewer.smoke-headless
             COMMAND openA4-viewer --headless --frames 3 --tone --log-level debug)
    # LeakSanitizer: system libraries SDL loads at runtime (D-Bus, X11, Mesa) keep allocations until exit.
    set_tests_properties(viewer.smoke-headless PROPERTIES
        TIMEOUT 60
        ENVIRONMENT "LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tests/viewer/lsan.supp:print_suppressions=0")
    # See src/cli/CMakeLists.txt: the root test file must include this folder's tests directly.
    set_property(DIRECTORY "${PROJECT_SOURCE_DIR}" APPEND PROPERTY TEST_INCLUDE_FILES
                 "${CMAKE_CURRENT_BINARY_DIR}/CTestTestfile.cmake")
endif()

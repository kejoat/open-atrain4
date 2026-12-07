# app: the game. The library (oa4::app) holds the screens, menus, windows, simulation loop and save slots without SDL,
# so the state machine is unit-tested (tests/app); openA4 adds the platform layer (window, input, presentation).
# Game windows, tools and audio (docs/roadmap/game-ui.md) are globbed: a package adds its file without editing this.
file(GLOB OA4_APP_GAME_UI_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/windows/*.cpp"
     "${CMAKE_CURRENT_SOURCE_DIR}/src/tools/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/src/audio/*.cpp")
# The remake's own texts and the checks of mod texts against them: a module of its own, so `openA4-cli mod check`
# can use them without the game (oa4::app pulls in the viewer data and the platform layer).
openA4_add_module(app_texts
    SOURCES src/texts.cpp
    DEPS oa4::core oa4::formats oa4::mods oa4::ui)
openA4_add_module(app
    SOURCES
        src/accred_form.cpp
        src/app_window.cpp
        src/classic_restart.cpp
        src/first_run.cpp
        src/game_app.cpp
        src/game_app_panel.cpp
        src/game_art.cpp
        src/game_data.cpp
        src/game_mods.cpp
        src/news_notices.cpp
        src/picture_job.cpp
        src/hd_layers.cpp
        src/rule_page.cpp
        src/rule_window.cpp
        src/session.cpp
        src/user_data.cpp
        src/video_player.cpp
        ${OA4_APP_GAME_UI_SOURCES}
    DEPS oa4::app_texts oa4::core oa4::formats oa4::content oa4::mods oa4::scripting oa4::world oa4::sim oa4::save oa4::render oa4::ui
         oa4::viewer_data)

find_package(imgui CONFIG REQUIRED)
add_executable(openA4 main.cpp import_screen.cpp)
target_link_libraries(openA4 PRIVATE oa4::app oa4::editor_ui oa4::platform imgui::imgui)
openA4_configure_target(openA4)
if(WIN32)
    # A GUI program: no console window when started from the Start menu; main.cpp attaches to the parent console
    # for --help/--version. The entry point stays main().
    set_target_properties(openA4 PROPERTIES WIN32_EXECUTABLE ON)
    if(MSVC)
        target_link_options(openA4 PRIVATE /ENTRY:mainCRTStartup)
    endif()
endif()

if(OPENA4_BUILD_TESTS)
    enable_testing()
    # Headless smoke run on the player's own data: needs A4_TEST_DATA (a data folder); CI has no game data, so the
    # test reports SKIPPED there.
    add_test(NAME app.smoke-headless
             COMMAND ${CMAKE_COMMAND} "-DAPP=$<TARGET_FILE:openA4>" "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/smoke"
                     -P "${PROJECT_SOURCE_DIR}/tests/app/smoke.cmake")
    set_tests_properties(app.smoke-headless PROPERTIES SKIP_REGULAR_EXPRESSION "SKIPPED:" TIMEOUT 300
        ENVIRONMENT "LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tests/viewer/lsan.supp:print_suppressions=0")
    # Map editor (M9.3) on synthetic data: runs everywhere, CI included.
    add_test(NAME app.editor-smoke-headless
             COMMAND ${CMAKE_COMMAND} "-DAPP=$<TARGET_FILE:openA4>"
                     "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/editor-smoke" -P "${PROJECT_SOURCE_DIR}/tests/app/editor_smoke.cmake")
    set_tests_properties(app.editor-smoke-headless PROPERTIES TIMEOUT 120
        ENVIRONMENT "LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tests/viewer/lsan.supp:print_suppressions=0")
    # First start without game data (ADR 0018): import screen, --import, --version; runs everywhere, CI included.
    add_test(NAME app.first-run-headless
             COMMAND ${CMAKE_COMMAND} "-DAPP=$<TARGET_FILE:openA4>" "-DVERSION=${PROJECT_VERSION}"
                     "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/first-run" -P "${PROJECT_SOURCE_DIR}/tests/app/first_run_smoke.cmake")
    set_tests_properties(app.first-run-headless PROPERTIES TIMEOUT 120
        ENVIRONMENT "LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tests/viewer/lsan.supp:print_suppressions=0")
    set_property(DIRECTORY "${PROJECT_SOURCE_DIR}" APPEND PROPERTY TEST_INCLUDE_FILES
                 "${CMAKE_CURRENT_BINARY_DIR}/CTestTestfile.cmake")
endif()

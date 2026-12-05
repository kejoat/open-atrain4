# openA4-cli: headless command-line tool (import, identify, self-tests); used by the installer and by tests.
# Subcommands live in commands/<name>.cpp and register themselves (see command.hpp); new files are picked up on the
# next configure, so work packages can add commands without editing this file.
file(GLOB OA4_CLI_COMMANDS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/commands/*.cpp")
add_executable(openA4-cli main.cpp command.cpp args.cpp ${OA4_CLI_COMMANDS})
target_include_directories(openA4-cli PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(openA4-cli PRIVATE oa4::core oa4::formats oa4::content oa4::mods oa4::world oa4::sim oa4::save oa4::render)
openA4_configure_target(openA4-cli)

# Crash handler end-to-end tests: run "openA4-cli selftest-crash <kind>" and check the written report.
if(OPENA4_BUILD_TESTS)
    enable_testing()
    foreach(kind IN ITEMS segv abort exception)
        set(skip_reason "")
        if(kind STREQUAL "segv" AND MSVC AND OPENA4_SANITIZE)
            # MSVC's ASan runtime handles access violations itself and terminates before our SEH filter runs.
            set(skip_reason "MSVC AddressSanitizer intercepts access violations before the crash handler")
        endif()
        add_test(NAME cli.selftest-crash.${kind}
                 COMMAND ${CMAKE_COMMAND} "-DCLI=$<TARGET_FILE:openA4-cli>" "-DKIND=${kind}"
                         "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/selftest-crash-${kind}"
                         "-DSKIP_REASON=${skip_reason}"
                         -P "${PROJECT_SOURCE_DIR}/tests/cli/check_crash_report.cmake")
        set_tests_properties(cli.selftest-crash.${kind} PROPERTIES SKIP_REGULAR_EXPRESSION "SKIPPED:" TIMEOUT 180)
    endforeach()
    # The root enables testing only after add_subdirectory(src), so src/ gets no CTestTestfile that would list this
    # folder; let the root test file include ours directly.
    set_property(DIRECTORY "${PROJECT_SOURCE_DIR}" APPEND PROPERTY TEST_INCLUDE_FILES
                 "${CMAKE_CURRENT_BINARY_DIR}/CTestTestfile.cmake")
endif()

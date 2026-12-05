# openA4-cli: headless command-line tool (import, identify, self-tests); used by the installer and by tests.
# Subcommands live in commands/<name>.cpp and register themselves (see command.hpp); new files are picked up on the
# next configure, so work packages can add commands without editing this file.
file(GLOB OA4_CLI_COMMANDS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/commands/*.cpp")
add_executable(openA4-cli main.cpp command.cpp args.cpp ${OA4_CLI_COMMANDS})
target_include_directories(openA4-cli PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(openA4-cli PRIVATE oa4::core oa4::formats oa4::content oa4::mods oa4::world oa4::sim oa4::scripting oa4::save oa4::editor oa4::render)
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
    # Player commands from a JSON list (synthetic economy run, no game data): the loan before 9:00 is refused, the one
    # at 9:00 is taken, the early repayment refused; the journal is written.
    add_test(NAME cli.sim-commands
             COMMAND openA4-cli sim run --days 2 --commands "${PROJECT_SOURCE_DIR}/tests/cli/sim_commands.json"
                     --journal "${CMAKE_CURRENT_BINARY_DIR}/sim-commands-journal.json")
    set_tests_properties(cli.sim-commands PROPERTIES TIMEOUT 120
        PASS_REGULAR_EXPRESSION "cmd tick 2818 [^;]*loan_take amount=100000 term=1 -> ok.*loan_repay slot=0 -> no_early_repayment")
    # Editor scripts (M9.13 tooling): a script on the blank template is applied and saved; a refused line saves nothing.
    add_test(NAME cli.map-edit
             COMMAND openA4-cli map edit --blank --profile 3 --script "${PROJECT_SOURCE_DIR}/tests/cli/map_edit.jsonl"
                     --out "${CMAKE_CURRENT_BINARY_DIR}/map-edit-out" --force)
    set_tests_properties(cli.map-edit PROPERTIES TIMEOUT 120
        PASS_REGULAR_EXPRESSION "3 line\\(s\\) applied, 0 refused.*map 'CTEST HILL'.*saved ")
    add_test(NAME cli.map-edit-refused
             COMMAND openA4-cli map edit --blank --script "${PROJECT_SOURCE_DIR}/tests/cli/map_edit_refused.jsonl"
                     --out "${CMAKE_CURRENT_BINARY_DIR}/map-edit-refused" --force)
    set_tests_properties(cli.map-edit-refused PROPERTIES TIMEOUT 120
        PASS_REGULAR_EXPRESSION "line 3: set_height x=3 y=4 height=99 refused.*nothing saved")
    # The generated tables of docs/modding/rules.md must match the rule catalogue (M8.1).
    add_test(NAME cli.rules-doc
             COMMAND ${CMAKE_COMMAND} "-DCLI=$<TARGET_FILE:openA4-cli>" "-DDOC=${PROJECT_SOURCE_DIR}/docs/modding/rules.md"
                     -P "${PROJECT_SOURCE_DIR}/tests/cli/check_rules_doc.cmake")
    # The generated table of docs/modding/map-rules.md must match the validator's rule catalogue (M9.10).
    add_test(NAME cli.map-rules-doc
             COMMAND ${CMAKE_COMMAND} "-DCLI=$<TARGET_FILE:openA4-cli>" "-DDOC=${PROJECT_SOURCE_DIR}/docs/modding/map-rules.md"
                     -P "${PROJECT_SOURCE_DIR}/tests/cli/check_map_rules_doc.cmake")
    # docs/modding/lua-api.md must match the API registry and the hook catalogue (M8.9).
    add_test(NAME cli.lua-api-doc
             COMMAND ${CMAKE_COMMAND} "-DCLI=$<TARGET_FILE:openA4-cli>" "-DDOC=${PROJECT_SOURCE_DIR}/docs/modding/lua-api.md"
                     -P "${PROJECT_SOURCE_DIR}/tests/cli/check_lua_api_doc.cmake")
    # A rule option from the command line reaches the run (tweak.monthly_payment on 1 May).
    add_test(NAME cli.sim-option
             COMMAND openA4-cli sim run --days 31 --option tweak.monthly_payment --option tweak.monthly_payment.amount=777)
    set_tests_properties(cli.sim-option PROPERTIES TIMEOUT 120
        PASS_REGULAR_EXPRESSION "rule option tweak.monthly_payment.amount=777")
    # Rule patches of a mod (M8.6): the fixture mod patches one key; the run reports the changed rules hash. Without
    # --mods-dir the run is vanilla.
    add_test(NAME cli.sim-rule-patch
             COMMAND openA4-cli sim run --days 1 --mods-dir "${PROJECT_SOURCE_DIR}/tests/cli/mods-rules")
    set_tests_properties(cli.sim-rule-patch PROPERTIES TIMEOUT 120
        PASS_REGULAR_EXPRESSION "rules hash sha256:[0-9a-f]+ \\(1 key\\(s\\) patched by mods\\)")
    add_test(NAME cli.sim-vanilla-rules COMMAND openA4-cli sim run --days 1)
    set_tests_properties(cli.sim-vanilla-rules PROPERTIES TIMEOUT 120
        PASS_REGULAR_EXPRESSION "rules hash sha256:[0-9a-f]+ \\(0 key\\(s\\) patched by mods\\)")
    # The root enables testing only after add_subdirectory(src), so src/ gets no CTestTestfile that would list this
    # folder; let the root test file include ours directly.
    set_property(DIRECTORY "${PROJECT_SOURCE_DIR}" APPEND PROPERTY TEST_INCLUDE_FILES
                 "${CMAKE_CURRENT_BINARY_DIR}/CTestTestfile.cmake")
endif()

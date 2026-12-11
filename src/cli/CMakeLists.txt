# openA4-cli: headless command-line tool (import, identify, self-tests); used by the installer and by tests.
# Subcommands live in commands/<name>.cpp and register themselves (see command.hpp); new files are picked up on the
# next configure, so work packages can add commands without editing this file.
file(GLOB OA4_CLI_COMMANDS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/commands/*.cpp")
add_executable(openA4-cli main.cpp command.cpp args.cpp mod_check.cpp mods_folder.cpp ${OA4_CLI_COMMANDS})
target_include_directories(openA4-cli PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(openA4-cli PRIVATE oa4::app_texts oa4::core oa4::formats oa4::content oa4::mods oa4::world oa4::sim oa4::scripting oa4::save oa4::editor oa4::mapgen oa4::render)
openA4_configure_target(openA4-cli)
openA4_add_program_icon(openA4-cli)  # a console tool, but it shows the project's icon in Explorer like openA4.exe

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
             COMMAND openA4-cli sim run --days 2 --modern --commands "${PROJECT_SOURCE_DIR}/tests/cli/sim_commands.json"
                     --journal "${CMAKE_CURRENT_BINARY_DIR}/sim-commands-journal.json")
    set_tests_properties(cli.sim-commands PROPERTIES TIMEOUT 120
        PASS_REGULAR_EXPRESSION "cmd tick 2818 [^;]*loan_take amount=100000 term=1 -> ok.*loan_repay slot=0 -> no_early_repayment.*set_rule option=tweak.no_tax value=1 -> ok.*set_rule option=tweak.start_capital value=1 -> rule_locked")
    # Editor scripts (M9.13 tooling): a script on the blank template is applied and saved; a refused line saves nothing.
    add_test(NAME cli.map-edit
             COMMAND openA4-cli map edit --blank --profile 3 --script "${PROJECT_SOURCE_DIR}/tests/cli/map_edit.jsonl"
                     --out "${CMAKE_CURRENT_BINARY_DIR}/map-edit-out" --force)
    # The tests below read what this one writes: a fixture, so ctest runs it first also under -j and -R/-I subsets.
    set_tests_properties(cli.map-edit PROPERTIES TIMEOUT 120 FIXTURES_SETUP cli_map_edit
        PASS_REGULAR_EXPRESSION "3 line\\(s\\) applied, 0 refused.*map 'CTEST HILL'.*saved ")
    # The validator on the map the script wrote (exit 0, counts line) and on a package of it; a missing folder exits 1.
    add_test(NAME cli.map-validate
             COMMAND openA4-cli map validate "${CMAKE_CURRENT_BINARY_DIR}/map-edit-out")
    set_tests_properties(cli.map-validate PROPERTIES TIMEOUT 120 FIXTURES_REQUIRED cli_map_edit
        PASS_REGULAR_EXPRESSION "map-edit-out: 0 errors, [0-9]+ warnings, [0-9]+ info")
    add_test(NAME cli.map-validate-package-export
             COMMAND openA4-cli map export "${CMAKE_CURRENT_BINARY_DIR}/map-edit-out" --as package --force
                     --author CTest --license CC0-1.0 --out "${CMAKE_CURRENT_BINARY_DIR}/map-edit-pkg.zip")
    set_tests_properties(cli.map-validate-package-export PROPERTIES TIMEOUT 120 FIXTURES_REQUIRED cli_map_edit
                         FIXTURES_SETUP cli_map_package)
    add_test(NAME cli.map-validate-package
             COMMAND openA4-cli map validate "${CMAKE_CURRENT_BINARY_DIR}/map-edit-pkg.zip")
    set_tests_properties(cli.map-validate-package PROPERTIES TIMEOUT 120 FIXTURES_REQUIRED "cli_map_edit;cli_map_package"
        PASS_REGULAR_EXPRESSION "map-edit-pkg.zip maps/[a-z0-9_-]+: 0 errors")
    add_test(NAME cli.map-validate-missing
             COMMAND openA4-cli map validate "${CMAKE_CURRENT_BINARY_DIR}/no-such-map")
    set_tests_properties(cli.map-validate-missing PROPERTIES TIMEOUT 120 WILL_FAIL TRUE)
    # The map generator skeleton (#409): the same seed writes the same map, which `map validate` accepts; invalid
    # parameters are a usage error (exit 2) and name the field.
    add_test(NAME cli.map-generate
             COMMAND openA4-cli map generate --seed 4242 --params "${PROJECT_SOURCE_DIR}/tests/cli/map_generate.json"
                     --out "${CMAKE_CURRENT_BINARY_DIR}/map-generate-out" --force)
    set_tests_properties(cli.map-generate PROPERTIES TIMEOUT 120 FIXTURES_SETUP cli_map_generate
        PASS_REGULAR_EXPRESSION "seed 4242.*map 'CTEST GEN' state [0-9a-f]+.*saved ")
    add_test(NAME cli.map-generate-validate
             COMMAND openA4-cli map validate "${CMAKE_CURRENT_BINARY_DIR}/map-generate-out")
    set_tests_properties(cli.map-generate-validate PROPERTIES TIMEOUT 120 FIXTURES_REQUIRED cli_map_generate
        PASS_REGULAR_EXPRESSION "map-generate-out: 0 errors, [0-9]+ warnings, [0-9]+ info")
    add_test(NAME cli.map-generate-bad-params
             COMMAND openA4-cli map generate --seed 1 --params "${PROJECT_SOURCE_DIR}/tests/cli/map_generate_bad.json"
                     --out "${CMAKE_CURRENT_BINARY_DIR}/map-generate-bad" --force)
    set_tests_properties(cli.map-generate-bad-params PROPERTIES TIMEOUT 120
        PASS_REGULAR_EXPRESSION "towns: 99 is outside 2..16")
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
    # The lint rule table of docs/modding/mod-check.md (M8.14) and the mod.json reference against the schema.
    add_test(NAME cli.lint-rules-doc
             COMMAND ${CMAKE_COMMAND} "-DCLI=$<TARGET_FILE:openA4-cli>" "-DDOC=${PROJECT_SOURCE_DIR}/docs/modding/mod-check.md"
                     "-DCOMMAND=mod;lint-rules;--markdown"
                     -P "${PROJECT_SOURCE_DIR}/tests/cli/check_generated_part.cmake")
    add_test(NAME cli.manifest-doc
             COMMAND ${CMAKE_COMMAND} "-DSCHEMA=${PROJECT_SOURCE_DIR}/data/schema/mod.schema.json"
                     "-DDOC=${PROJECT_SOURCE_DIR}/docs/modding/manifest.md"
                     -P "${PROJECT_SOURCE_DIR}/tests/cli/check_manifest_doc.cmake")
    # mod check (M8.14): both sample mods pass (folder and zip), the fixtures of tests/cli/mod-check fail at the stage
    # they are made for; warnings fail only with --strict.
    set(mod_check_cases
        "samples-data|examples/mods/cheap_stations|0|rules: 1 of 1 file.*OK, 0 error"
        "samples-lua|examples/mods/loyalty_bonus|0|determinism: 92 day.*identical.*OK, 0 error"
        "migrate|examples/mods/loyalty_bonus|0|migrate: save of version '1.0.0' loaded as 1.1.0.*OK, 0 error"
        "lost-state|tests/cli/mod-check/lost_state|1|state-outside-storage.*error   determinism.*saved and loaded at"
        "broken-script|tests/cli/mod-check/broken_script|1|error   scripts +scripts/main.lua: the sim script cannot start.*main.lua:3:"
        "bad-rules|tests/cli/mod-check/bad_rules|1|error   rules +rules/bad.json /set/economy.no_such_key"
        "risky|tests/cli/mod-check/risky|0|float-division.*pairs-storage.*OK, 0 error\\(s\\), 2 warning"
        "risky-strict|tests/cli/mod-check/risky|1|FAILED, 0 error\\(s\\), 2 warning\\(s\\) \\(--strict\\)"
        "samples-assets|examples/mods/sound_and_type|0|assets: 1 font\\(s\\), 2 sound/music file\\(s\\), 0 error.*texts/de.json, 2 text.*umlauts.*OK, 0 error\\(s\\), 2 warning"
        "bad-assets|tests/cli/mod-check/bad_assets|1|error   assets +fonts/ASC99L.M16.png: not a font file.*error   assets +music/TRACK01.ogg: music files are.*error   assets +sounds/BEEP.VOC.ogg: .*not an Ogg Vorbis.*remake/bank_closed: .*does not fit.*remake/mod_suspended: placeholder %3.*remake/no_such_text: no such text id.*remake/ok: .*has 4 characters.*messages/DIALH.TXT/3: .*does not fit.*FAILED, 8 error")
    # Sanitizer builds on the shared CI runner are 10-50x slower (samples-lua: 3 s native, 160 s under ASan), so they get
    # more headroom; native builds keep the tight limit that catches real hangs.
    set(mod_check_timeout 300)
    if(OPENA4_SANITIZE)
        set(mod_check_timeout 1200)
    endif()
    foreach(case IN LISTS mod_check_cases)
        string(REPLACE "|" ";" fields "${case}")
        list(GET fields 0 name)
        list(GET fields 1 mod)
        list(GET fields 2 expected_rc)
        list(GET fields 3 expected)
        set(extra "--days;92")
        if(name STREQUAL "risky-strict")
            set(extra "--days;0;--strict")
        elseif(name STREQUAL "migrate")
            set(extra "--days;0;--migrate-from;1.0.0")
        endif()
        add_test(NAME cli.mod-check.${name}
                 COMMAND ${CMAKE_COMMAND} "-DCLI=$<TARGET_FILE:openA4-cli>" "-DMOD=${PROJECT_SOURCE_DIR}/${mod}"
                         "-DEXPECT_RC=${expected_rc}" "-DEXPECT=${expected}" "-DEXTRA=${extra}"
                         -P "${PROJECT_SOURCE_DIR}/tests/cli/check_mod_check.cmake")
        set_tests_properties(cli.mod-check.${name} PROPERTIES TIMEOUT ${mod_check_timeout})
    endforeach()
    add_test(NAME cli.mod-check.zip
             COMMAND ${CMAKE_COMMAND} "-DCLI=$<TARGET_FILE:openA4-cli>"
                     "-DMOD=${PROJECT_SOURCE_DIR}/examples/mods/loyalty_bonus" "-DEXPECT_RC=0"
                     "-DEXPECT=loyalty_bonus.zip.*identical.*OK, 0 error" "-DEXTRA=--days;40"
                     "-DZIP_DIR=${CMAKE_CURRENT_BINARY_DIR}/mod-check-zip"
                     -P "${PROJECT_SOURCE_DIR}/tests/cli/check_mod_check.cmake")
    set_tests_properties(cli.mod-check.zip PROPERTIES TIMEOUT ${mod_check_timeout})
    # `mod list`: quiet by default, exit code 1 when a package is rejected, 0 otherwise.
    add_test(NAME cli.mod-list.quiet
             COMMAND ${CMAKE_COMMAND} "-DCLI=$<TARGET_FILE:openA4-cli>" "-DMODS=${PROJECT_SOURCE_DIR}/examples/mods"
                     "-DEXPECT_RC=0" -P "${PROJECT_SOURCE_DIR}/tests/cli/check_mod_quiet.cmake")
    add_test(NAME cli.mod-list.rejected
             COMMAND ${CMAKE_COMMAND} "-DCLI=$<TARGET_FILE:openA4-cli>"
                     "-DMODS=${PROJECT_SOURCE_DIR}/tests/cli/mods-rejected" "-DEXPECT_RC=1"
                     -P "${PROJECT_SOURCE_DIR}/tests/cli/check_mod_quiet.cmake")
    # `map render --full` (#170): usage and error exit without game data; the picture itself with A4_TEST_EXE and
    # A4_TEST_MAPS (local only, SKIPPED otherwise).
    add_test(NAME cli.map-render-full
             COMMAND ${CMAKE_COMMAND} "-DCLI=$<TARGET_FILE:openA4-cli>" "-DREAL=OFF"
                     "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/map-render-full"
                     -P "${PROJECT_SOURCE_DIR}/tests/cli/check_map_render_full.cmake")
    add_test(NAME cli.map-render-full-real
             COMMAND ${CMAKE_COMMAND} "-DCLI=$<TARGET_FILE:openA4-cli>" "-DREAL=ON"
                     "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/map-render-full-real"
                     -P "${PROJECT_SOURCE_DIR}/tests/cli/check_map_render_full.cmake")
    set_tests_properties(cli.map-render-full-real PROPERTIES SKIP_REGULAR_EXPRESSION "SKIPPED:" TIMEOUT 300)
    # Language packs (#269): the template names every text; a missing file is an error.
    add_test(NAME cli.language-template COMMAND openA4-cli language template)
    set_tests_properties(cli.language-template PROPERTIES TIMEOUT 60
        PASS_REGULAR_EXPRESSION "pack.language = xx.*options = OPTIONS.*history_graph = HISTORY")
    add_test(NAME cli.language-check-missing COMMAND openA4-cli language check "${CMAKE_CURRENT_BINARY_DIR}/no-such-pack.txt")
    set_tests_properties(cli.language-check-missing PROPERTIES TIMEOUT 60 WILL_FAIL TRUE)
    add_test(NAME cli.mod-check.missing COMMAND openA4-cli mod check "${CMAKE_CURRENT_BINARY_DIR}/no-such-mod")
    set_tests_properties(cli.mod-check.missing PROPERTIES WILL_FAIL TRUE)
    # The support bundle lists the installed mods (M8.12 follow-up): the sample mods as a mods folder.
    add_test(NAME cli.support-bundle-mods
             COMMAND ${CMAKE_COMMAND} "-DCLI=$<TARGET_FILE:openA4-cli>" "-DMODS=${PROJECT_SOURCE_DIR}/examples/mods"
                     "-DOUT=${CMAKE_CURRENT_BINARY_DIR}/support-bundle-mods"
                     "-DEXPECT=mods.folder: .*examples/mods;mods.installed\\[1\\]: cheap_stations 1.0.0 sha256:[0-9a-f]+ \\(cheap_stations.*on, load order 1\\);mods.installed\\[3\\]: loyalty_bonus 1.1.0"
                     -P "${PROJECT_SOURCE_DIR}/tests/cli/check_support_bundle.cmake")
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
    # --rng-clock picks the random term (ADR 0014 amendment); an unknown value is a usage error.
    add_test(NAME cli.sim-rng-clock COMMAND openA4-cli sim run --days 1 --rng-clock nominal)
    set_tests_properties(cli.sim-rng-clock PROPERTIES TIMEOUT 120)
    add_test(NAME cli.sim-rng-clock-bad COMMAND openA4-cli sim run --days 1 --rng-clock bios)
    set_tests_properties(cli.sim-rng-clock-bad PROPERTIES TIMEOUT 120 WILL_FAIL TRUE)
    # import --probe / --json-progress for the Windows setup wizard (#172), on a made-up floppy edition.
    add_test(NAME cli.import-probe
             COMMAND ${CMAKE_COMMAND} "-DCLI=$<TARGET_FILE:openA4-cli>"
                     "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/import-probe"
                     -P "${PROJECT_SOURCE_DIR}/tests/cli/check_import_probe.cmake")
    set_tests_properties(cli.import-probe PROPERTIES TIMEOUT 180)
    # The root enables testing only after add_subdirectory(src), so src/ gets no CTestTestfile that would list this
    # folder; let the root test file include ours directly.
    set_property(DIRECTORY "${PROJECT_SOURCE_DIR}" APPEND PROPERTY TEST_INCLUDE_FILES
                 "${CMAKE_CURRENT_BINARY_DIR}/CTestTestfile.cmake")
endif()

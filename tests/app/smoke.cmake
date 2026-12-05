# Headless smoke run of openA4 on the player's own data folder (A4_TEST_DATA): new game on the first map, 120 frames
# at full speed, a save into slot 1 of a throw-away user folder, a screenshot. Without A4_TEST_DATA (CI) the test is
# skipped: the game needs the original files (the executable's tables are checked by hash), which CI never has.
if(NOT DEFINED ENV{A4_TEST_DATA} OR "$ENV{A4_TEST_DATA}" STREQUAL "")
    message("SKIPPED: set A4_TEST_DATA to an imported data folder or a game folder to run the openA4 smoke test")
    return()
endif()
file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")
execute_process(
    COMMAND "${APP}" --headless --data "$ENV{A4_TEST_DATA}" --user-dir "${WORK_DIR}/user" --new-game 1 --speed 80
            --frames 120 --save-slot 1 --shot "${WORK_DIR}/smoke.png" --log-level debug
    RESULT_VARIABLE result)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "openA4 smoke run failed with exit code ${result}")
endif()
foreach(f AV.DAT MB.DAT CE.DAT CI.DAT CJ.DAT SAV OPENA4.JSON)
    if(NOT EXISTS "${WORK_DIR}/user/saves/SAV01/${f}")
        message(FATAL_ERROR "the smoke run did not write ${f} into slot 1")
    endif()
endforeach()
if(NOT EXISTS "${WORK_DIR}/smoke.png")
    message(FATAL_ERROR "the smoke run wrote no screenshot")
endif()

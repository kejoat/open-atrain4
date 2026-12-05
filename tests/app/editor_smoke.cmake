# Headless smoke run of the map editor (openA4 --editor) on synthetic data: no game files, the built-in preview
# graphics. 1) a new blank map, 30 frames of the ImGui shell, Save as; 2) the saved folder opened again and saved
# under another name: the 13 map files must be byte-identical (a no-op round trip); 3) a missing folder fails.
file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")
set(map_files MB.DAT MR.DAT MH.DAT MA.DAT DC.DAT DB.DAT DR.DAT AP.DAT PB.DAT AS.DAT SB.DAT AT.DAT AV.DAT)

execute_process(
    COMMAND "${APP}" --editor --headless --frames 30 --user-dir "${WORK_DIR}/user" --save-as "${WORK_DIR}/maps/smoke"
            --log-level debug
    RESULT_VARIABLE result)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "openA4 --editor (new blank map) failed with exit code ${result}")
endif()
foreach(f ${map_files} OPENA4.JSON)
    if(NOT EXISTS "${WORK_DIR}/maps/smoke/${f}")
        message(FATAL_ERROR "the editor smoke run did not write ${f}")
    endif()
endforeach()

execute_process(
    COMMAND "${APP}" --editor "${WORK_DIR}/maps/smoke" --headless --frames 30 --user-dir "${WORK_DIR}/user"
            --save-as "${WORK_DIR}/maps/again" --log-level debug
    RESULT_VARIABLE result)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "openA4 --editor <folder> failed with exit code ${result}")
endif()
foreach(f ${map_files})
    file(SHA256 "${WORK_DIR}/maps/smoke/${f}" a)
    file(SHA256 "${WORK_DIR}/maps/again/${f}" b)
    if(NOT a STREQUAL b)
        message(FATAL_ERROR "${f} changed in an open/save round trip without edits")
    endif()
endforeach()

execute_process(
    COMMAND "${APP}" --editor "${WORK_DIR}/no-such-map" --headless --frames 2 --user-dir "${WORK_DIR}/user"
    RESULT_VARIABLE result OUTPUT_QUIET ERROR_QUIET)
if(result EQUAL 0)
    message(FATAL_ERROR "openA4 --editor on a missing folder must fail")
endif()

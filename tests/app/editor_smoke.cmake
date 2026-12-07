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

# UI scale 200 %: the panels run at twice the size (the map view is unaffected); the scale is logged and, being a
# command-line override, never written to the settings.
execute_process(
    COMMAND "${APP}" --editor --headless --frames 10 --user-dir "${WORK_DIR}/user200" --ui-scale 200
            --log-level debug
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "openA4 --editor --ui-scale 200 failed with exit code ${result}")
endif()
if(NOT "${out}${err}" MATCHES "ImGui scale 2[.]00")
    message(FATAL_ERROR "the editor did not apply the 200 % UI scale:\n${out}${err}")
endif()
if(EXISTS "${WORK_DIR}/user200/openA4.json")
    file(READ "${WORK_DIR}/user200/openA4.json" settings_text)
    if(settings_text MATCHES "\"ui_scale\": *200")
        message(FATAL_ERROR "--ui-scale must not be stored in the settings")
    endif()
endif()
execute_process(COMMAND "${APP}" --editor --headless --frames 2 --ui-scale abc RESULT_VARIABLE result
                OUTPUT_QUIET ERROR_QUIET)
if(result EQUAL 0)
    message(FATAL_ERROR "openA4 --ui-scale abc must fail")
endif()

# Screenshots (#171): --shot writes the map picture, --window-shot the window with the panels; --editor-mode picks
# simple or expert mode for the run, so the two window pictures differ (expert mode shows more panels).
foreach(mode simple expert)
    execute_process(
        COMMAND "${APP}" --editor --headless --frames 10 --editor-mode ${mode} --shot "${WORK_DIR}/${mode}-map.png"
                --window-shot "${WORK_DIR}/${mode}-window.png" --window 1280x800
        RESULT_VARIABLE result OUTPUT_QUIET ERROR_QUIET)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "openA4 --editor --editor-mode ${mode} with screenshots failed with exit code ${result}")
    endif()
    foreach(png map window)
        if(NOT EXISTS "${WORK_DIR}/${mode}-${png}.png")
            message(FATAL_ERROR "openA4 --editor --editor-mode ${mode} wrote no ${png} screenshot")
        endif()
    endforeach()
endforeach()
file(SHA256 "${WORK_DIR}/simple-window.png" simple_window)
file(SHA256 "${WORK_DIR}/expert-window.png" expert_window)
if(simple_window STREQUAL expert_window)
    message(FATAL_ERROR "--editor-mode simple and expert give the same window picture")
endif()
foreach(bad "--editor --editor-mode pro" "--editor-mode expert" "--editor --press load")
    separate_arguments(bad_args UNIX_COMMAND "${bad}")
    execute_process(COMMAND "${APP}" ${bad_args} --headless --frames 2 RESULT_VARIABLE result OUTPUT_QUIET
                    ERROR_QUIET)
    if(result EQUAL 0)
        message(FATAL_ERROR "openA4 ${bad} must fail")
    endif()
endforeach()

execute_process(
    COMMAND "${APP}" --editor "${WORK_DIR}/no-such-map" --headless --frames 2 --user-dir "${WORK_DIR}/user"
    RESULT_VARIABLE result OUTPUT_QUIET ERROR_QUIET)
if(result EQUAL 0)
    message(FATAL_ERROR "openA4 --editor on a missing folder must fail")
endif()

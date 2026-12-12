# The real command line for display effects (#441), headless, no game files: 1) --shader <mod>:<preset> with the
# sample mod enabled starts and logs the preset; 2) command-line strengths win over the preset's values;
# 3) a Classic run with a built-in --shader still starts; 4) a missing mod or preset, and an unknown built-in
# preset, are usage errors (exit 2) with a clear message.
file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}/user/mods")
file(COPY "${MODS}/display_presets" DESTINATION "${WORK_DIR}/user/mods")
set(log_file "${WORK_DIR}/user/logs/openA4.log")

function(run_app expect_exit)
    file(REMOVE "${log_file}")
    execute_process(COMMAND "${APP}" --headless --frames 3 --user-dir "${WORK_DIR}/user" --log-level debug ${ARGN}
                    OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE result)
    if(NOT result EQUAL ${expect_exit})
        message(FATAL_ERROR "openA4 ${ARGN}: exit ${result}, expected ${expect_exit}\n${out}\n${err}")
    endif()
    set(run_err "${err}" PARENT_SCOPE)
    set(run_log "" PARENT_SCOPE)
    if(EXISTS "${log_file}")
        file(READ "${log_file}" text)
        set(run_log "${text}" PARENT_SCOPE)
    endif()
endfunction()

run_app(0 --shader display_presets:soft-crt)
if(NOT run_log MATCHES "preset 'soft-crt' of mod 'display_presets' \\(effect crt, strength 80\\)")
    message(FATAL_ERROR "the mod preset was not applied:\n${run_log}")
endif()

run_app(0 --shader display_presets:soft-crt --effect-strength 50)
if(NOT run_log MATCHES "preset 'soft-crt' of mod 'display_presets' \\(effect crt, strength 50\\)")
    message(FATAL_ERROR "the command-line strength did not win over the preset:\n${run_log}")
endif()

run_app(0 --shader display_presets:soft-crt --scanlines 10)
if(NOT run_log MATCHES "preset 'soft-crt' of mod 'display_presets'")
    message(FATAL_ERROR "per-part override run failed:\n${run_log}")
endif()

run_app(0 --classic --shader scanlines)
run_app(0 --shader crt)

run_app(2 --shader display_presets:no-such-preset)
if(NOT run_err MATCHES "display_presets")
    message(FATAL_ERROR "missing preset: unclear error:\n${run_err}")
endif()
run_app(2 --shader no_such_mod:soft-crt)
if(NOT run_err MATCHES "no_such_mod")
    message(FATAL_ERROR "missing mod: unclear error:\n${run_err}")
endif()
run_app(2 --shader no-such-effect)

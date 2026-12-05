# `openA4-cli support-bundle` lists the installed mods of a mods folder in the manifest (roadmap M8.12 follow-up).
# Inputs: CLI (openA4-cli), MODS (a mods folder), OUT (an empty work folder), EXPECT (;-list of regexes the manifest
# must match).
file(REMOVE_RECURSE "${OUT}")
execute_process(COMMAND "${CLI}" --log-level warn support-bundle "${OUT}" --mods-dir "${MODS}"
                OUTPUT_VARIABLE output ERROR_VARIABLE errors RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "support-bundle failed with ${rc}\n${errors}")
endif()
file(GLOB manifests "${OUT}/opena4-support-*/manifest.txt")
list(LENGTH manifests count)
if(NOT count EQUAL 1)
    message(FATAL_ERROR "expected one support bundle in ${OUT}, found ${count}")
endif()
file(READ "${manifests}" manifest)
message(STATUS "${manifest}")
foreach(pattern IN LISTS EXPECT)
    if(NOT manifest MATCHES "${pattern}")
        message(FATAL_ERROR "the support bundle manifest does not match '${pattern}'")
    endif()
endforeach()

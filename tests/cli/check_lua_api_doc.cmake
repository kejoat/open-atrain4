# Checks that docs/modding/lua-api.md equals `openA4-cli mod api --markdown` (roadmap M8.9).
# Inputs: CLI (path of openA4-cli), DOC (path of lua-api.md).
execute_process(COMMAND "${CLI}" mod api --markdown OUTPUT_VARIABLE generated RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "openA4-cli mod api --markdown failed with ${rc}")
endif()
file(READ "${DOC}" doc)
string(REPLACE "\r\n" "\n" doc "${doc}")
string(REPLACE "\r\n" "\n" generated "${generated}")
if(NOT doc STREQUAL generated)
    message(FATAL_ERROR "${DOC} is out of date: regenerate it with `openA4-cli mod api --markdown --out ${DOC}`")
endif()
message(STATUS "lua-api.md matches the API registry")

# scripting: the Lua 5.5 sandbox for mod scripts (design docs/design/mod-api.md section 4): one state per mod and
# context, library allowlist, mod-local require, instruction budget, memory cap; the Lua API v1 (M8.9): the sim
# context on the sim's hook dispatch (lua_hooks), the ui context (mods_ui), storage, the API registry that generates
# docs/modding/lua-api.md. No SDL; a host stub is here for tests. Lua (oa4-lua overlay port, compiled as C++) and
# sol2 are MIT licensed.
find_package(oa4-lua CONFIG REQUIRED)
find_package(sol2 CONFIG REQUIRED)
openA4_add_module(scripting
    SOURCES
        src/sandbox.cpp
        src/library.cpp
        src/convert.cpp
        src/host_stub.cpp
        src/api_bind.cpp
        src/api_registry.cpp
        src/mod_info.cpp
        src/storage.cpp
        src/lua_hooks.cpp
        src/mods_ui.cpp
        src/mod_errors.cpp
        src/lua_lint.cpp
    DEPS oa4::core oa4::sim oa4::mods)
target_link_libraries(oa4_scripting PUBLIC oa4-lua::lua sol2::sol2)
# Public: every user of sol2 must see the same settings (oa4/scripting/sol.hpp).
target_compile_definitions(oa4_scripting PUBLIC
    SOL_ALL_SAFETIES_ON=1 SOL_USING_CXX_LUA=1 SOL_EXCEPTIONS_SAFE_PROPAGATION=1 SOL_PRINT_ERRORS=0)
# No contraction of a*b+c into FMA in our own float code either (same bits on every platform).
if(NOT MSVC)
    target_compile_options(oa4_scripting PRIVATE -ffp-contract=off)
endif()

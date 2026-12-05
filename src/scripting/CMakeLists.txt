# scripting: the Lua 5.4 sandbox for mod scripts (design docs/design/mod-api.md section 4): one state per mod and
# context, library allowlist, mod-local require, instruction budget, memory cap; and the Lua side of the sim's hook
# dispatch (lua_hooks: sandboxed mod states as sim::ModHooks, M8.8). No SDL; a host stub is here for tests. Lua (oa4-lua overlay port, compiled as C++) and sol2 are
# MIT licensed.
find_package(oa4-lua CONFIG REQUIRED)
find_package(sol2 CONFIG REQUIRED)
openA4_add_module(scripting
    SOURCES
        src/sandbox.cpp
        src/library.cpp
        src/convert.cpp
        src/host_stub.cpp
        src/lua_hooks.cpp
    DEPS oa4::core oa4::sim)
target_link_libraries(oa4_scripting PUBLIC oa4-lua::lua sol2::sol2)
# Public: every user of sol2 must see the same settings (oa4/scripting/sol.hpp).
target_compile_definitions(oa4_scripting PUBLIC
    SOL_ALL_SAFETIES_ON=1 SOL_USING_CXX_LUA=1 SOL_EXCEPTIONS_SAFE_PROPAGATION=1 SOL_PRINT_ERRORS=0)
# No contraction of a*b+c into FMA in our own float code either (same bits on every platform).
if(NOT MSVC)
    target_compile_options(oa4_scripting PRIVATE -ffp-contract=off)
endif()

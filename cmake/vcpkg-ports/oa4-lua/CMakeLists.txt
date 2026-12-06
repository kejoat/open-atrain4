# Builds Lua's core and standard libraries as one static C++ library (no interpreter, no compiler tool).
cmake_minimum_required(VERSION 3.25)
project(oa4-lua LANGUAGES CXX)

file(GLOB lua_sources "${PROJECT_SOURCE_DIR}/src/*.c")
# Not built: the stand-alone interpreter and compiler, and the libraries the sandbox never opens (io, os, debug,
# package, and linit.c's luaL_openlibs that would open them all): their code is simply not in the binary.
foreach(unused lua.c luac.c liolib.c loslib.c ldblib.c loadlib.c linit.c)
    list(REMOVE_ITEM lua_sources "${PROJECT_SOURCE_DIR}/src/${unused}")
endforeach()
list(APPEND lua_sources "${PROJECT_SOURCE_DIR}/oa4_lua_det.c")
set_source_files_properties(${lua_sources} PROPERTIES LANGUAGE CXX)

add_library(lua STATIC ${lua_sources})
set_target_properties(lua PROPERTIES OUTPUT_NAME "oa4-lua")
target_include_directories(lua PUBLIC
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/src>"
    "$<INSTALL_INTERFACE:include>")
# The overrides header is only needed while compiling Lua itself.
target_include_directories(lua PRIVATE "${PROJECT_SOURCE_DIR}")
# LUA_COMPAT_GLOBAL=0: 'global' is a reserved word, as the Lua 5.5 manual defines the language (upstream's default
# still allows it as a name; that compatibility option will be removed, so mods must not rely on it).
target_compile_definitions(lua PRIVATE "LUA_USER_H=\"oa4_lua_user.h\"" LUA_COMPAT_GLOBAL=0)
if(MSVC)
    target_compile_definitions(lua PRIVATE _CRT_SECURE_NO_WARNINGS)
    # Explicit even though it is MSVC's default: never /fp:fast, no contraction to FMA.
    target_compile_options(lua PRIVATE /fp:precise)
else()
    # GCC contracts a*b+c into FMA by default where the target has it (ARM64): results would differ per platform.
    target_compile_options(lua PRIVATE -ffp-contract=off -fno-fast-math)
endif()
if(UNIX)
    find_library(HAVE_LIBM NAMES m)
    if(HAVE_LIBM)
        target_link_libraries(lua PRIVATE m)
    endif()
endif()

install(FILES src/lua.h src/luaconf.h src/lualib.h src/lauxlib.h src/lua.hpp oa4_lua.h DESTINATION include)
install(TARGETS lua EXPORT oa4-lua-targets ARCHIVE DESTINATION lib LIBRARY DESTINATION lib RUNTIME DESTINATION bin)
install(EXPORT oa4-lua-targets NAMESPACE oa4-lua:: DESTINATION share/oa4-lua FILE oa4-lua-config.cmake)

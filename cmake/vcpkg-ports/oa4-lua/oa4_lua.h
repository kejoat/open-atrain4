/*
** OpenA4 additions to Lua 5.5 (installed next to lua.h; the library is compiled as C++, so no extern "C").
*/
#ifndef OA4_LUA_H
#define OA4_LUA_H

#include "lua.h"

/* lua_newstate with a constant string hash seed (upstream's luaL_makeseed mixes time and an address in), so pairs()
   visits keys in the same order on every run and PC. */
lua_State *oa4_lua_newstate(lua_Alloc allocate, void *userdata);

/* Turns weak tables off for this state: '__mode' fields are ignored by the GC from now on (call once after
   oa4_lua_newstate, before any script runs). */
void oa4_lua_disable_weak_tables(lua_State *L);

/* Call from a hook right before it raises an error: keeps hooks on for the code that runs while the error
   propagates (message handlers, coroutines). */
void oa4_lua_allow_hooks(lua_State *L);

/* Work of the pattern matcher (string.find, match, gmatch, gsub) that the count hook cannot see: every match step,
   scanned character and compared byte is reported to this function (one for the process; NULL = none). It may raise
   a Lua error (e.g. an exhausted instruction budget); the matcher holds no resources that would leak. */
typedef void (*oa4_lua_StepFunction)(lua_State *L, size_t steps);
void oa4_lua_set_step_function(oa4_lua_StepFunction function);

/* Bytes compared by string equality and ordering ('==' and '<' of long strings, table keys), one memcmp/strcoll per
   VM instruction that the count hook cannot see: reported to this function (one for the process; NULL = none). It is
   called without a lua_State and must not raise an error; the host adds the cost to the running call's count. */
typedef void (*oa4_lua_CompareFunction)(size_t bytes);
void oa4_lua_set_compare_function(oa4_lua_CompareFunction function);

#endif

/*
** OpenA4 additions to Lua 5.4 (installed next to lua.h; the library is compiled as C++, so no extern "C").
*/
#ifndef OA4_LUA_H
#define OA4_LUA_H

#include "lua.h"

/* Turns weak tables off for this state: '__mode' fields are ignored by the GC from now on (call once after
   lua_newstate, before any script runs). */
void oa4_lua_disable_weak_tables(lua_State *L);

/* Call from a hook right before it raises an error: keeps hooks on for the code that runs while the error
   propagates (message handlers, coroutines). */
void oa4_lua_allow_hooks(lua_State *L);

#endif

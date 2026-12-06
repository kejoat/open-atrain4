/*
** OpenA4 overrides for Lua 5.4, included by lua.h through LUA_USER_H while the library itself is compiled.
** Every value here removes a source of run-to-run or platform-to-platform differences (mod-api.md section 4.1).
*/
#ifndef OA4_LUA_USER_H
#define OA4_LUA_USER_H

/* String hash seed: upstream mixes time(NULL) and addresses in, which changes pairs() order between runs. */
#define luai_makeseed(L) ((unsigned int)0x0A4A4A4Au)

/* table.sort pivot: upstream randomises it with clock()/time() for large arrays; equal elements would then end
   up in a different order from run to run. */
#define l_randomizePivot() 0u

/* Exponentiation: C pow() is not guaranteed to round the same on MSVC and glibc. Integer exponents are computed
   by square-and-multiply (only + and *, IEEE-exact per step); any other exponent is an error. */
double oa4_lua_numpow(lua_State *L, double a, double b);
#define luai_numpow(L, a, b) oa4_lua_numpow(L, a, b)

/* Float to text: NaN/inf the same on every C library (see oa4_lua_number2str). */
int oa4_lua_number2str(char *buff, size_t size, double n);
#undef lua_number2str
#define lua_number2str(s, sz, n) oa4_lua_number2str((s), (sz), (n))

/* Hex floats ('%a', string.format("%q", 0.1)): without this macro Lua uses its own exact formatter instead of
   sprintf, whose output differs between MSVC and glibc. */
#undef lua_number2strx

/* Pattern matching work (lstrlib.c, patched by lstrlib-match-steps.patch): forwarded to the host's step function
   (oa4_lua_set_step_function in oa4_lua.h), which may raise an error. */
void oa4_lua_match_steps(lua_State *L, size_t steps);

/* String comparisons (lstring.c luaS_eqlngstr, lvm.c l_strcmp; lvm-compare-bytes.patch): the bytes compared are
   forwarded to the host's compare function (oa4_lua_set_compare_function), which only counts (no lua_State here). */
void oa4_lua_compare_bytes(size_t bytes);

#endif

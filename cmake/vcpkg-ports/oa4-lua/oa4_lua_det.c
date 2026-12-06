/*
** Deterministic helpers for the OpenA4 Lua build (see oa4_lua_user.h). Compiled as C++ with the rest of Lua.
*/
#define LUA_CORE

#include <math.h>

#include <stdio.h>
#include <string.h>

#include "lua.h"
#include "ldebug.h"
#include "lgc.h"
#include "lstate.h"
#include "lstring.h"
#include "ltm.h"
#include "oa4_lua.h"

double oa4_lua_numpow(lua_State *L, double a, double b) {
  double r = 1.0;
  double x = a;
  unsigned long long n;
  int negative;
  if (b == 2.0) return a * a;
  /* NaN fails both comparisons; 2^63 is the first value that no longer fits the loop counter. */
  if (!(fabs(b) < 9223372036854775808.0) || b != floor(b))
    luaG_runerror(L, "exponent must be an integer in the mod sandbox (got %f); use math.sqrt for roots", b);
  negative = b < 0.0;
  n = (unsigned long long)(negative ? -b : b);
  while (n != 0) {
    if (n & 1u) r *= x;
    n >>= 1;
    if (n != 0) x *= x;
  }
  return negative ? 1.0 / r : r;
}

int oa4_lua_nonfinite2str(char *buff, size_t size, double n) {
  /* NaN and infinities print differently on MSVC ("-nan(ind)") and glibc ("-nan"). */
  if (n != n) return snprintf(buff, size, "nan"); /* also no sign: 0/0 is -nan on x86 but +nan on ARM */
  if (n == HUGE_VAL) return snprintf(buff, size, "inf");
  if (n == -HUGE_VAL) return snprintf(buff, size, "-inf");
  return 0;
}

lua_State *oa4_lua_newstate(lua_Alloc allocate, void *userdata) {
  return lua_newstate(allocate, userdata, 0x0A4A4A4Au);
}

void oa4_lua_disable_weak_tables(lua_State *L) {
  /* The GC finds '__mode' by pointer comparison with this interned short string. Replacing it with a long string
     object that no table key can ever be pointer-equal to makes every '__mode' field invisible to the GC, also one
     a script adds after setmetatable(). Weak tables would make results depend on when the GC runs. */
  TString *ts = luaS_createlngstrobj(L, 6);
  memcpy(getlngstr(ts), "__mode", 6);
  luaC_fix(L, obj2gco(ts));
  G(L)->tmname[TM_MODE] = ts;
}

static oa4_lua_StepFunction step_function = NULL;

void oa4_lua_set_step_function(oa4_lua_StepFunction function) {
  step_function = function;
}

void oa4_lua_match_steps(lua_State *L, size_t steps) {
  if (step_function != NULL) step_function(L, steps);
}

static oa4_lua_CompareFunction compare_function = NULL;

void oa4_lua_set_compare_function(oa4_lua_CompareFunction function) {
  compare_function = function;
}

void oa4_lua_compare_bytes(size_t bytes) {
  if (compare_function != NULL) compare_function(bytes);
}

void oa4_lua_allow_hooks(lua_State *L) {
  /* Lua turns hooks off while a hook runs and turns them back on only when the hook returns. A hook that raises an
     error never returns, so the error's message handler (xpcall) and a dead coroutine would run without hooks, out
     of the instruction budget's reach. */
  L->allowhook = 1;
}

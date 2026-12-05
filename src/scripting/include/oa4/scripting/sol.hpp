#pragma once
// sol2 as configured for OpenA4 (mod-api.md section 4.1). Include this, never <sol/sol.hpp> directly: the settings
// must be the same in every translation unit. The oa4::scripting target also sets them as public definitions.
//   SOL_ALL_SAFETIES_ON              type and argument checks on every crossing (numbers, userdata, function results)
//   SOL_USING_CXX_LUA                Lua is compiled as C++: include lua.h without extern "C"
//   SOL_EXCEPTIONS_SAFE_PROPAGATION  never catch(...): Lua's own errors are C++ exceptions and must pass through
//   SOL_PRINT_ERRORS=0               errors go to our log, not to std::cerr

#ifndef SOL_ALL_SAFETIES_ON
#define SOL_ALL_SAFETIES_ON 1
#endif
#ifndef SOL_USING_CXX_LUA
#define SOL_USING_CXX_LUA 1
#endif
#ifndef SOL_EXCEPTIONS_SAFE_PROPAGATION
#define SOL_EXCEPTIONS_SAFE_PROPAGATION 1
#endif
#ifndef SOL_PRINT_ERRORS
#define SOL_PRINT_ERRORS 0
#endif

#include <sol/sol.hpp>  // IWYU pragma: export

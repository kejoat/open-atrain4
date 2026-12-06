// The sandboxed standard library (design docs/design/mod-api.md section 4.3): allowlists per library, wrapped
// getmetatable/setmetatable/print/require, and cost charging for C functions whose work the count hook cannot see.

#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <exception>
#include <initializer_list>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/core/log.hpp"
#include "sandbox_impl.hpp"

namespace oa4::scripting {

namespace {

// Longest module name accepted by require().
constexpr std::size_t kMaxModuleName = 128;
// Marks a module whose chunk is running (cycle detection in require()).
constexpr int kLoadingMarker = 0;

// Turns std::exceptions of a C function into Lua errors (Lua is compiled as C++: its own errors are exceptions of
// another type and pass through untouched).
template <int (*Function)(lua_State*)>
int guarded(lua_State* lua) {
    std::array<char, 256> message{};
    try {
        return Function(lua);
    } catch (const std::exception& error) {
        const std::string_view what = error.what();
        std::memcpy(message.data(), what.data(), std::min(what.size(), message.size() - 1));
    }
    return luaL_error(lua, "%s", message.data());
}

// Calls the wrapped original (upvalue 1) with all arguments and returns all its results.
int call_original(lua_State* lua) {
    const int count = lua_gettop(lua);
    lua_pushvalue(lua, lua_upvalueindex(1));
    lua_insert(lua, 1);
    lua_call(lua, count, LUA_MULTRET);
    return lua_gettop(lua);
}

// Number of elements in [first, last] (0 if empty), without overflow.
std::uint64_t span_length(lua_Integer first, lua_Integer last) {
    if (last < first) {
        return 0;
    }
    return static_cast<std::uint64_t>(last) - static_cast<std::uint64_t>(first) + 1;
}

// Length as the table functions see it (honours __len, which may run script code and is budgeted itself).
std::uint64_t table_length(lua_State* lua, int index) {
    const lua_Integer length = luaL_len(lua, index);
    return length > 0 ? static_cast<std::uint64_t>(length) : 0;
}

// --- base ---

int sandbox_getmetatable(lua_State* lua) {
    luaL_checkany(lua, 1);
    // Strings and host userdata share metatables with the host (string methods, sol2 usertypes): hidden, so a
    // script cannot add a __gc finalizer or replace methods behind the host's back.
    if (lua_type(lua, 1) != LUA_TTABLE) {
        lua_pushnil(lua);
        return 1;
    }
    return call_original(lua);
}

int sandbox_setmetatable(lua_State* lua) {
    if (lua_type(lua, 2) == LUA_TTABLE) {
        // Finalizers and weak tables run when the GC decides: not deterministic. (__mode added later is ignored,
        // see oa4_lua_disable_weak_tables; __gc added later never marks the object, per Lua's own rules.)
        for (const char* field : {"__gc", "__mode"}) {
            lua_pushstring(lua, field);
            const bool present = lua_rawget(lua, 2) != LUA_TNIL;
            lua_pop(lua, 1);
            if (present) {
                return luaL_error(lua, "setmetatable: '%s' is not allowed in mod scripts", field);
            }
        }
    }
    return call_original(lua);
}

int sandbox_print(lua_State* lua) {
    const int count = lua_gettop(lua);
    luaL_Buffer buffer;
    luaL_buffinit(lua, &buffer);
    for (int i = 1; i <= count; ++i) {
        if (i > 1) {
            luaL_addchar(&buffer, '\t');
        }
        luaL_tolstring(lua, i, nullptr);
        luaL_addvalue(&buffer);
    }
    luaL_pushresult(&buffer);
    std::size_t length = 0;
    const char* text = lua_tolstring(lua, -1, &length);
    const auto& impl = impl_of(lua);
    const std::string_view line(text, length);
    if (impl.config.print) {
        impl.config.print(line);
    } else {
        OA4_LOG_TO(log::Level::info, *impl.mod_log, "print: {}", log::untrusted(line, 4096));
    }
    return 0;
}

// Message handler wrapper for xpcall (upvalue 1: the script's handler). After an abort the script's handler is
// skipped: it would only raise again at its first instruction, recursively, until the C stack limit.
int sandbox_message_handler(lua_State* lua) {
    if (impl_of(lua).abort != Abort::none) {
        lua_settop(lua, 1);
        return 1;
    }
    return call_original(lua);
}

int sandbox_xpcall(lua_State* lua) {
    luaL_checkany(lua, 2);
    lua_pushvalue(lua, 2);
    lua_pushcclosure(lua, sandbox_message_handler, 1);
    lua_replace(lua, 2);
    return call_original(lua);
}

// require(name): scripts/<name with '.' as '/'>.lua of the same mod package, text chunks only, run once and cached
// (upvalue 1 is the cache table).
int sandbox_require(lua_State* lua) {
    std::size_t length = 0;
    const char* raw = luaL_checklstring(lua, 1, &length);
    const std::string_view name(raw, length);
    bool valid = !name.empty() && name.size() <= kMaxModuleName && name.front() != '.' && name.back() != '.' &&
                 name.find("..") == std::string_view::npos;
    for (const char c : name) {
        valid = valid &&
                ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '.');
    }
    if (!valid) {
        return luaL_error(lua, "require: invalid module name '%s' (letters, digits, '_' and '.' only)", raw);
    }
    lua_settop(lua, 1);
    const int cache = lua_upvalueindex(1);
    lua_pushvalue(lua, 1);
    if (lua_rawget(lua, cache) != LUA_TNIL) {
        if (lua_touserdata(lua, -1) == &kLoadingMarker) {
            return luaL_error(lua, "require: module '%s' requires itself (cycle)", raw);
        }
        return 1;
    }
    lua_pop(lua, 1);

    std::string path = "scripts/" + std::string(name) + ".lua";
    std::replace(path.begin() + 8, path.end() - 4, '.', '/');
    const auto& impl = impl_of(lua);
    std::optional<std::string> text;
    if (impl.config.source) {
        text = impl.config.source(path);
    }
    if (!text) {
        return luaL_error(lua, "require: module '%s' not found (no file %s in this mod)", raw, path.c_str());
    }
    lua_pushvalue(lua, 1);
    lua_pushlightuserdata(lua, const_cast<int*>(&kLoadingMarker));  // NOLINT(*-const-cast): identity only
    lua_rawset(lua, cache);

    const std::string chunk_name = "=" + path;
    int status = luaL_loadbufferx(lua, text->data(), text->size(), chunk_name.c_str(), "t");
    if (status == LUA_OK) {
        lua_pushvalue(lua, 1);
        status = lua_pcall(lua, 1, 1, 0);
    }
    if (status != LUA_OK) {
        // Forget the marker so a later require reports the real error again, then re-raise (also a budget abort:
        // the re-armed hook would raise it again anyway).
        lua_pushvalue(lua, 1);
        lua_pushnil(lua);
        lua_rawset(lua, cache);
        return lua_error(lua);
    }
    if (lua_isnil(lua, -1)) {
        lua_pop(lua, 1);
        lua_pushboolean(lua, 1);
    }
    lua_pushvalue(lua, 1);
    lua_pushvalue(lua, -2);
    lua_rawset(lua, cache);
    return 1;
}

// --- string ---

int sandbox_string_rep(lua_State* lua) {
    std::size_t length = 0;
    std::size_t separator = 0;
    luaL_checklstring(lua, 1, &length);
    const lua_Integer count = luaL_checkinteger(lua, 2);
    luaL_optlstring(lua, 3, "", &separator);
    if (count <= 0 || length + separator == 0) {
        // Upstream loops `count` times even for empty pieces: string.rep("", 2^62) would never return.
        lua_pushliteral(lua, "");
        return 1;
    }
    // The copy loop runs after the result buffer is allocated: a result above the cap fails as a memory abort first,
    // anything else is charged by its size.
    const auto pieces = static_cast<std::uint64_t>(count);
    const std::uint64_t cap = impl_of(lua).config.limits.memory_cap;
    if (length + separator <= cap / pieces) {
        charge(lua, pieces * (length + separator) / 16);
    }
    return call_original(lua);
}

// find/match/gmatch/gsub: charged by subject length up front; the matcher itself reports every step on top
// (oa4_lua_set_step_function, sandbox.cpp), which bounds backtracking too.
int sandbox_string_scan(lua_State* lua) {
    std::size_t subject = 0;
    std::size_t pattern = 0;
    luaL_checklstring(lua, 1, &subject);
    luaL_checklstring(lua, 2, &pattern);
    charge(lua, (subject + pattern) / 4);
    return call_original(lua);
}

// --- string and utf8 functions that scan their input (security re-review R1) ---
// Their results are new strings, which the allocator charges by length (as all string copies); what is charged here
// is the reading the count hook cannot see. The string cap (Limits::max_string) bounds the work of one call.

// A string position as the string and utf8 libraries read it: negative counts from the end, then clamped to 0..len.
std::uint64_t string_position(lua_Integer position, std::size_t length) {
    if (position >= 0) {
        return std::min(static_cast<std::uint64_t>(position), static_cast<std::uint64_t>(length));
    }
    const std::uint64_t back = 0U - static_cast<std::uint64_t>(position);
    return back > length ? 0 : length - back + 1;
}

// Bytes in [first, last] (1-based, already clamped to the string).
std::uint64_t byte_span(std::uint64_t first, std::uint64_t last) {
    first = std::max<std::uint64_t>(first, 1);
    return last < first ? 0 : last - first + 1;
}

// utf8.len(s [, i [, j]]): reads i..j.
int sandbox_utf8_len(lua_State* lua) {
    std::size_t length = 0;
    luaL_checklstring(lua, 1, &length);
    const std::uint64_t first = string_position(luaL_optinteger(lua, 2, 1), length);
    const std::uint64_t last = string_position(luaL_optinteger(lua, 3, -1), length);
    charge_bytes(lua, byte_span(first, last));
    return call_original(lua);
}

// utf8.codepoint(s [, i [, j]]) and string.byte(s [, i [, j]]): read i..j and return a value per character or byte,
// charged per byte like table.unpack per element.
int sandbox_string_values(lua_State* lua) {
    std::size_t length = 0;
    luaL_checklstring(lua, 1, &length);
    const lua_Integer raw_first = luaL_optinteger(lua, 2, 1);
    const std::uint64_t first = string_position(raw_first, length);
    const std::uint64_t last = string_position(luaL_optinteger(lua, 3, raw_first), length);
    charge(lua, byte_span(first, last));
    return call_original(lua);
}

// utf8.offset(s, n [, i]): reads forward from i to the end at most (n > 0), else back to the start.
int sandbox_utf8_offset(lua_State* lua) {
    std::size_t length = 0;
    luaL_checklstring(lua, 1, &length);
    const lua_Integer n = luaL_checkinteger(lua, 2);
    const lua_Integer fallback = n >= 0 ? 1 : static_cast<lua_Integer>(length) + 1;
    const std::uint64_t start = string_position(luaL_optinteger(lua, 3, fallback), length + 1);
    charge_bytes(lua, n > 0 ? byte_span(start, length) : byte_span(1, start));
    return call_original(lua);
}

// The iterator of utf8.codes (upvalue 1: the original): each step skips the continuation bytes after the position,
// which a script calling the iterator by hand can make the whole string. Counted first, then charged.
int sandbox_utf8_codes_step(lua_State* lua) {
    std::size_t length = 0;
    const char* text = luaL_checklstring(lua, 1, &length);
    const auto at = static_cast<std::uint64_t>(lua_tointeger(lua, 2));
    std::uint64_t end = at;
    while (end < length && (static_cast<unsigned char>(text[end]) & 0xC0U) == 0x80U) {
        ++end;
    }
    charge_bytes(lua, end - std::min(at, end));
    return call_original(lua);
}

int sandbox_utf8_codes(lua_State* lua) {
    const int results = call_original(lua);
    if (results >= 1 && lua_iscfunction(lua, 1) != 0) {
        lua_pushvalue(lua, 1);
        lua_pushcclosure(lua, guarded<sandbox_utf8_codes_step>, 1);
        lua_replace(lua, 1);
    }
    return results;
}

// string.pack/packsize/unpack: the format is read option by option (one value each); unpack's 'z' option scans the
// data for its end. In the sim context the platform-dependent options are refused (security re-review R5).
void check_pack_format(lua_State* lua) {
    std::size_t length = 0;
    const char* raw = luaL_checklstring(lua, 1, &length);
    const std::string_view format(raw, length);
    charge(lua, format.size());
    if (impl_of(lua).config.context == Context::sim) {
        for (std::size_t i = 0; i < format.size(); ++i) {
            const char c = format[i];
            const bool bare_align = c == '!' && (i + 1 >= format.size() || format[i + 1] < '0' || format[i + 1] > '9');
            if (c == 'l' || c == 'L' || c == 'T' || bare_align) {
                luaL_error(lua,
                           "format option '%c'%s differs between platforms (not allowed in the sim context; use sized "
                           "options such as i8, I4, !8)",
                           c, bare_align ? " without a size" : "");
                return;  // not reached: luaL_error does not return
            }
        }
    }
}

int sandbox_string_pack(lua_State* lua) {
    check_pack_format(lua);
    return call_original(lua);
}

int sandbox_string_unpack(lua_State* lua) {
    check_pack_format(lua);
    std::size_t data = 0;
    luaL_checklstring(lua, 2, &data);
    std::size_t format = 0;
    const char* text = lua_tolstring(lua, 1, &format);
    if (std::string_view(text, format).find('z') != std::string_view::npos) {
        const std::uint64_t start = string_position(luaL_optinteger(lua, 3, 1), data);
        charge_bytes(lua, byte_span(start, data));
    }
    return call_original(lua);
}

// string.format in the sim context: NaN and infinity print differently per C library in %e/%f/%g.
int sandbox_string_format_sim(lua_State* lua) {
    std::size_t length = 0;
    const char* format = luaL_checklstring(lua, 1, &length);
    const std::string_view text(format, length);
    int argument = 1;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '%') {
            continue;
        }
        ++i;
        if (i < text.size() && text[i] == '%') {
            continue;
        }
        while (i < text.size() && std::string_view("-+ #0123456789.").find(text[i]) != std::string_view::npos) {
            ++i;
        }
        if (i >= text.size()) {
            break;  // upstream reports the invalid conversion
        }
        ++argument;
        if (std::string_view("eEfFgG").find(text[i]) != std::string_view::npos &&
            lua_type(lua, argument) == LUA_TNUMBER && !std::isfinite(lua_tonumber(lua, argument))) {
            return luaL_error(lua, "string.format: argument #%d is NaN or infinite (not allowed in the sim context)",
                              argument);
        }
    }
    return call_original(lua);
}

// --- table ---

int sandbox_table_concat(lua_State* lua) {
    luaL_checktype(lua, 1, LUA_TTABLE);
    const lua_Integer first = luaL_optinteger(lua, 3, 1);
    const lua_Integer last = lua_isnoneornil(lua, 4) ? luaL_len(lua, 1) : luaL_checkinteger(lua, 4);
    charge(lua, span_length(first, last));
    return call_original(lua);
}

int sandbox_table_unpack(lua_State* lua) {
    const lua_Integer first = luaL_optinteger(lua, 2, 1);
    const lua_Integer last = lua_isnoneornil(lua, 3) ? luaL_len(lua, 1) : luaL_checkinteger(lua, 3);
    charge(lua, span_length(first, last));
    return call_original(lua);
}

int sandbox_table_move(lua_State* lua) {
    const lua_Integer first = luaL_checkinteger(lua, 2);
    const lua_Integer last = luaL_checkinteger(lua, 3);
    charge(lua, span_length(first, last));
    return call_original(lua);
}

// table.create(nseq [, nrec]) (Lua 5.5): allocates and clears the slots, work the count hook cannot see; charged per
// slot like table.move per element (sizes out of range are left to the original's error).
int sandbox_table_create(lua_State* lua) {
    const auto slots = [](lua_Integer size) { return size > 0 ? static_cast<std::uint64_t>(size) : 0; };
    charge(lua, slots(luaL_checkinteger(lua, 1)) + slots(luaL_optinteger(lua, 2, 0)));
    return call_original(lua);
}

// insert/remove shift the elements after the position: up to the table length.
int sandbox_table_shift(lua_State* lua) {
    luaL_checktype(lua, 1, LUA_TTABLE);
    charge(lua, table_length(lua, 1));
    return call_original(lua);
}

int sandbox_table_sort(lua_State* lua) {
    luaL_checktype(lua, 1, LUA_TTABLE);
    const std::uint64_t length = table_length(lua, 1);
    const auto depth = static_cast<std::uint64_t>(std::bit_width(length));  // ~log2(n) comparisons per element
    const std::uint64_t limit = std::numeric_limits<std::uint64_t>::max() / 64;
    charge(lua, length > limit ? std::numeric_limits<std::uint64_t>::max() : length * depth);
    return call_original(lua);
}

// --- setup ---

// Keeps only `allowed` in the table at the top of the stack.
void keep_only(lua_State* lua, std::initializer_list<std::string_view> allowed) {
    const int table = lua_gettop(lua);
    std::vector<std::string> remove;
    lua_pushnil(lua);
    while (lua_next(lua, table) != 0) {
        lua_pop(lua, 1);
        if (lua_type(lua, -1) == LUA_TSTRING) {
            std::size_t length = 0;
            const char* key = lua_tolstring(lua, -1, &length);
            const std::string_view name(key, length);
            if (std::find(allowed.begin(), allowed.end(), name) == allowed.end()) {
                remove.emplace_back(name);
            }
        }
    }
    for (const std::string& name : remove) {
        lua_pushnil(lua);
        lua_setfield(lua, table, name.c_str());
    }
}

// Replaces table[name] (table at the top of the stack) with `wrapper`, which gets the original as upvalue 1.
void wrap(lua_State* lua, const char* name, lua_CFunction wrapper) {
    const int table = lua_gettop(lua);
    lua_getfield(lua, table, name);
    lua_pushcclosure(lua, wrapper, 1);
    lua_setfield(lua, table, name);
}

void open(lua_State* lua, const char* name, lua_CFunction opener) {
    luaL_requiref(lua, name, opener, 1);
    lua_pop(lua, 1);
}

}  // namespace

void open_sandbox_library(lua_State* lua, Sandbox::Impl& impl) {
    open(lua, LUA_GNAME, luaopen_base);
    open(lua, LUA_STRLIBNAME, luaopen_string);
    open(lua, LUA_TABLIBNAME, luaopen_table);
    open(lua, LUA_UTF8LIBNAME, luaopen_utf8);
    open(lua, LUA_COLIBNAME, luaopen_coroutine);
    open(lua, LUA_MATHLIBNAME, luaopen_math);

    lua_pushglobaltable(lua);
    // Not here: load loadfile dofile collectgarbage require(upstream) warn, and the io os debug package libraries
    // (never opened).
    keep_only(lua, {"assert", "error",        "ipairs",       "next",     "pairs",    "pcall",    "xpcall",
                    "select", "type",         "tostring",     "tonumber", "rawequal", "rawget",   "rawset",
                    "rawlen", "getmetatable", "setmetatable", "print",    "_G",       "_VERSION", "string",
                    "table",  "utf8",         "coroutine",    "math"});
    wrap(lua, "getmetatable", guarded<sandbox_getmetatable>);
    wrap(lua, "setmetatable", guarded<sandbox_setmetatable>);
    wrap(lua, "xpcall", sandbox_xpcall);
    lua_pushcfunction(lua, guarded<sandbox_print>);
    lua_setfield(lua, -2, "print");
    lua_newtable(lua);  // require cache
    lua_pushcclosure(lua, guarded<sandbox_require>, 1);
    lua_setfield(lua, -2, "require");

    lua_getfield(lua, -1, LUA_STRLIBNAME);
    keep_only(lua, {"byte", "char", "find", "format", "gmatch", "gsub", "len", "lower", "match", "rep", "reverse",
                    "sub", "upper", "pack", "packsize", "unpack"});  // no dump
    wrap(lua, "rep", guarded<sandbox_string_rep>);
    for (const char* scan : {"find", "match", "gmatch", "gsub"}) {
        wrap(lua, scan, guarded<sandbox_string_scan>);
    }
    wrap(lua, "byte", guarded<sandbox_string_values>);
    wrap(lua, "pack", guarded<sandbox_string_pack>);
    wrap(lua, "packsize", guarded<sandbox_string_pack>);
    wrap(lua, "unpack", guarded<sandbox_string_unpack>);
    if (impl.config.context == Context::sim) {
        wrap(lua, "format", guarded<sandbox_string_format_sim>);
    }
    lua_pop(lua, 1);

    lua_getfield(lua, -1, LUA_UTF8LIBNAME);
    wrap(lua, "len", guarded<sandbox_utf8_len>);
    wrap(lua, "codepoint", guarded<sandbox_string_values>);
    wrap(lua, "offset", guarded<sandbox_utf8_offset>);
    wrap(lua, "codes", guarded<sandbox_utf8_codes>);
    lua_pop(lua, 1);

    lua_getfield(lua, -1, LUA_TABLIBNAME);
    wrap(lua, "concat", guarded<sandbox_table_concat>);
    wrap(lua, "unpack", guarded<sandbox_table_unpack>);
    wrap(lua, "move", guarded<sandbox_table_move>);
    wrap(lua, "create", guarded<sandbox_table_create>);
    wrap(lua, "insert", guarded<sandbox_table_shift>);
    wrap(lua, "remove", guarded<sandbox_table_shift>);
    wrap(lua, "sort", guarded<sandbox_table_sort>);
    lua_pop(lua, 1);

    if (impl.config.context == Context::sim) {
        // Only functions that are exact on every platform (sqrt is correctly rounded by IEEE 754).
        lua_getfield(lua, -1, LUA_MATHLIBNAME);
        keep_only(lua, {"abs", "max", "min", "tointeger", "type", "ult", "maxinteger", "mininteger", "floor", "ceil",
                        "fmod", "huge", "pi", "sqrt"});
        lua_pop(lua, 1);
    }
    lua_pop(lua, 1);  // globals

    // The string metatable stays reachable for method calls ("x"):upper(); getmetatable hides it (see above).
    // package.loaded (registry) still holds the unwrapped libraries; scripts cannot reach the registry.
}

}  // namespace oa4::scripting

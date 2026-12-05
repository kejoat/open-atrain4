#include "oa4/scripting/storage.hpp"

#include <lauxlib.h>
#include <lua.h>

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <format>
#include <stdexcept>
#include <utility>
#include <vector>

#include "oa4/mods/json_value.hpp"

namespace oa4::scripting {

namespace {

struct Key {
    bool integer = false;
    std::int64_t number = 0;
    std::string text;
};

bool key_less(const Key& a, const Key& b) {
    if (a.integer != b.integer) {
        return a.integer;  // integer keys first
    }
    return a.integer ? a.number < b.number : a.text < b.text;
}

std::string key_path(const std::string& path, const Key& k) {
    return k.integer ? std::format("{}[{}]", path, k.number) : std::format("{}.{}", path, k.text);
}

void write_string(std::string& out, std::string_view s) {
    out += '"';
    for (const char ch : s) {
        const auto c = static_cast<unsigned char>(ch);
        if (c == '"') {
            out += "\\\"";
        } else if (c == '\\') {
            out += "\\\\";
        } else if (c < 0x20 || c >= 0x7F) {
            out += std::format("\\u{:04x}", c);
        } else {
            out += ch;
        }
    }
    out += '"';
}

void check_size(const std::string& out, const std::string& path) {
    if (out.size() > kStorageMaxBytes) {
        throw std::runtime_error(std::format("{}: storage is larger than {} bytes", path, kStorageMaxBytes));
    }
}

void write_value(lua_State* lua, int index, std::string& out, int depth, const std::string& path);

void write_table(lua_State* lua, int index, std::string& out, int depth, const std::string& path) {
    if (depth > kStorageMaxDepth) {
        throw std::runtime_error(
            std::format("{}: tables nest deeper than {} levels (or contain themselves)", path, kStorageMaxDepth));
    }
    if (lua_getmetatable(lua, index) != 0) {
        lua_pop(lua, 1);
        throw std::runtime_error(std::format("{}: tables with a metatable cannot be stored", path));
    }
    std::vector<Key> keys;
    lua_pushnil(lua);
    while (lua_next(lua, index) != 0) {
        lua_pop(lua, 1);
        // Every entry takes at least 7 bytes of text ("s:":0,): more keys cannot fit, so stop before copying them all.
        if (keys.size() > kStorageMaxBytes / 7) {
            lua_pop(lua, 1);
            throw std::runtime_error(std::format("{}: storage is larger than {} bytes", path, kStorageMaxBytes));
        }
        if (lua_type(lua, -1) == LUA_TSTRING) {
            std::size_t n = 0;
            const char* s = lua_tolstring(lua, -1, &n);
            // Checked before the copy: a key is written before the size check runs, escaped up to 6 times longer.
            if (n > kStorageMaxString) {
                throw std::runtime_error(
                    std::format("{}: key of {} bytes is longer than {}", path, n, kStorageMaxString));
            }
            keys.push_back({.integer = false, .number = 0, .text = std::string(s, n)});
        } else if (lua_isinteger(lua, -1) != 0) {
            keys.push_back({.integer = true, .number = lua_tointeger(lua, -1), .text = {}});
        } else {
            throw std::runtime_error(
                std::format("{}: keys must be integers or strings, found a {}", path, luaL_typename(lua, -1)));
        }
    }
    std::ranges::sort(keys, key_less);
    out += '{';
    bool first = true;
    for (const Key& k : keys) {
        if (!first) {
            out += ',';
        }
        first = false;
        write_string(out, k.integer ? std::format("i:{}", k.number) : "s:" + k.text);
        out += ':';
        if (k.integer) {
            lua_pushinteger(lua, k.number);
        } else {
            lua_pushlstring(lua, k.text.data(), k.text.size());
        }
        lua_rawget(lua, index);
        write_value(lua, lua_gettop(lua), out, depth, key_path(path, k));
        lua_pop(lua, 1);
        check_size(out, path);
    }
    out += '}';
}

void write_value(lua_State* lua, int index, std::string& out, int depth, const std::string& path) {
    switch (lua_type(lua, index)) {
        case LUA_TBOOLEAN:
            out += lua_toboolean(lua, index) != 0 ? "true" : "false";
            return;
        case LUA_TNUMBER:
            if (lua_isinteger(lua, index) == 0) {
                throw std::runtime_error(
                    std::format("{}: floats cannot be stored (use integers, e.g. per mille)", path));
            }
            out += std::format("{}", lua_tointeger(lua, index));
            return;
        case LUA_TSTRING: {
            std::size_t n = 0;
            const char* s = lua_tolstring(lua, index, &n);
            if (n > kStorageMaxString) {
                throw std::runtime_error(
                    std::format("{}: string of {} bytes is longer than {}", path, n, kStorageMaxString));
            }
            write_string(out, std::string_view(s, n));
            return;
        }
        case LUA_TTABLE:
            luaL_checkstack(lua, 4, "storage");
            write_table(lua, index, out, depth + 1, path);
            return;
        default:
            throw std::runtime_error(std::format("{}: a {} cannot be stored", path, luaL_typename(lua, index)));
    }
}

// JSON strings of the storage text hold one byte per code point (0..255).
std::string bytes_of(const std::string& utf8) {
    std::string out;
    out.reserve(utf8.size());
    for (std::size_t i = 0; i < utf8.size();) {
        const auto c = static_cast<unsigned char>(utf8[i]);
        if (c < 0x80) {
            out += static_cast<char>(c);
            ++i;
        } else if ((c & 0xE0U) == 0xC0U && i + 1 < utf8.size()) {
            const unsigned cp = ((c & 0x1FU) << 6U) | (static_cast<unsigned char>(utf8[i + 1]) & 0x3FU);
            if (cp > 0xFF) {
                throw std::runtime_error(std::format("storage text: character U+{:04X} is not a byte", cp));
            }
            out += static_cast<char>(cp);
            i += 2;
        } else {
            throw std::runtime_error("storage text: character outside U+0000..U+00FF");
        }
    }
    return out;
}

void push_value(lua_State* lua, const mods::JsonValue& v, int depth) {
    using T = mods::JsonValue::Type;
    luaL_checkstack(lua, 4, "storage");
    switch (v.type) {
        case T::boolean:
            lua_pushboolean(lua, v.boolean ? 1 : 0);
            return;
        case T::integer:
            lua_pushinteger(lua, v.integer);
            return;
        case T::string: {
            const std::string s = bytes_of(v.string);
            lua_pushlstring(lua, s.data(), s.size());
            return;
        }
        case T::object:
            if (depth > kStorageMaxDepth) {
                throw std::runtime_error("storage text: tables nest too deep");
            }
            lua_createtable(lua, 0, static_cast<int>(v.members.size()));
            for (const mods::JsonMember& m : v.members) {
                const std::string key = bytes_of(m.key);
                if (key.starts_with("i:")) {
                    std::int64_t n = 0;
                    const char* end = key.data() + key.size();
                    const auto [ptr, ec] = std::from_chars(key.data() + 2, end, n);
                    if (ec != std::errc{} || ptr != end) {
                        throw std::runtime_error(std::format("storage text: bad integer key '{}'", key));
                    }
                    lua_pushinteger(lua, n);
                } else if (key.starts_with("s:")) {
                    lua_pushlstring(lua, key.data() + 2, key.size() - 2);
                } else {
                    throw std::runtime_error(std::format("storage text: key '{}' has no i: / s: prefix", key));
                }
                push_value(lua, m.value, depth + 1);
                lua_rawset(lua, -3);
            }
            return;
        default:
            throw std::runtime_error("storage text: only booleans, integers, strings and objects are allowed");
    }
}

}  // namespace

std::string storage_text(lua_State* lua, int index) {
    index = lua_absindex(lua, index);
    if (lua_type(lua, index) != LUA_TTABLE) {
        throw std::runtime_error(
            std::format("storage: oa4.storage must be a table, found a {}", luaL_typename(lua, index)));
    }
    std::string out;
    write_table(lua, index, out, 1, "storage");
    return out;
}

void push_storage(lua_State* lua, std::string_view text) {
    if (text.size() > kStorageMaxBytes + 1024) {
        throw std::runtime_error("storage text: too large");
    }
    const mods::JsonParseResult parsed = mods::parse_json(text);
    if (!parsed.value) {
        throw std::runtime_error("storage text: " + parsed.error);
    }
    if (!parsed.value->is_object()) {
        throw std::runtime_error("storage text: the top level must be an object");
    }
    push_value(lua, *parsed.value, 1);
}

}  // namespace oa4::scripting

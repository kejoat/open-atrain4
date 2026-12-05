#pragma once
// `oa4.storage` (design docs/design/mod-api.md section 6.5): the only Lua data that survives saving and loading.
// Allowed values: booleans, integers, strings (at most 64 KiB) and tables with integer or string keys, nesting at
// most 16 levels, at most 1 MiB in total. No floats, functions, userdata or metatables.
//
// The text form is canonical JSON (same table -> same bytes, so sidecars are stable): a table is an object whose
// keys are "i:<integer>" (sorted numerically) followed by "s:<string>" (sorted bytewise); bytes outside printable
// ASCII are written as \u00XX, so the text is plain ASCII and any Lua string survives.

#include <cstddef>
#include <string>
#include <string_view>

struct lua_State;

namespace oa4::scripting {

inline constexpr std::size_t kStorageMaxString = std::size_t{64} * 1024;
inline constexpr std::size_t kStorageMaxBytes = std::size_t{1024} * 1024;
inline constexpr int kStorageMaxDepth = 16;

// Canonical text of the table at stack index `index`. Throws std::runtime_error naming the offending path
// ("storage.a[3]: floats are not allowed") for values that may not be stored. Call inside a protected call.
[[nodiscard]] std::string storage_text(lua_State* lua, int index);
// Pushes the table that `text` describes. Throws std::runtime_error for text that is not valid storage.
void push_storage(lua_State* lua, std::string_view text);

}  // namespace oa4::scripting

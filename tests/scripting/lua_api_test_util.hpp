#pragma once
// Helpers for the Lua API v1 tests (M8.9): mods from in-memory scripts and texts.

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "oa4/scripting/mod_info.hpp"

namespace oa4::scripting::test {

using Files = std::map<std::string, std::string, std::less<>>;

inline ScriptSource files(Files content) {
    return [content = std::move(content)](std::string_view path) -> std::optional<std::string> {
        const auto found = content.find(path);
        if (found == content.end()) {
            return std::nullopt;
        }
        return found->second;
    };
}

inline TextLookup texts(Files content) {
    return [content = std::move(content)](std::string_view key) -> std::optional<std::string> {
        const auto found = content.find(key);
        if (found == content.end()) {
            return std::nullopt;
        }
        return found->second;
    };
}

// A mod whose script `path` is `script`, with its own texts.
inline ModInfo mod(std::string id, std::string script, Files mod_texts = {}, std::string path = "scripts/main.lua") {
    ModInfo info;
    info.id = std::move(id);
    info.version = "1.0.0";
    info.source = files({{std::move(path), std::move(script)}});
    info.text = texts(std::move(mod_texts));
    return info;
}

}  // namespace oa4::scripting::test

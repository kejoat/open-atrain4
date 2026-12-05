#pragma once
// Small strict JSON parser (RFC 8259) for mod manifests: a value tree, duplicate keys and invalid UTF-8 are errors,
// nesting is limited. The writer lives in oa4/content/json.hpp.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace oa4::mods {

struct JsonMember;

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct JsonValue {
    enum class Type : std::uint8_t { null, boolean, integer, number, string, array, object };

    Type type = Type::null;
    bool boolean = false;
    std::int64_t integer = 0;  // Type::integer
    double number = 0.0;       // Type::number (fraction, exponent or beyond int64)
    std::string string{};
    std::vector<JsonValue> items{};  // Type::array
    // A named struct, not std::pair (pair<string, JsonValue> needs the complete type, libstdc++ checks it); no {}
    // initializer either: it would instantiate the vector destructor while JsonMember is still incomplete.
    std::vector<JsonMember> members;  // Type::object, in file order

    [[nodiscard]] bool is_string() const noexcept { return type == Type::string; }
    [[nodiscard]] bool is_object() const noexcept { return type == Type::object; }
    [[nodiscard]] bool is_array() const noexcept { return type == Type::array; }
    [[nodiscard]] bool is_bool() const noexcept { return type == Type::boolean; }
    // JSON Schema "integer": also 3.0.
    [[nodiscard]] bool is_integer() const noexcept;
    [[nodiscard]] std::int64_t as_integer() const noexcept;  // only if is_integer()
    // Member of an object or nullptr.
    [[nodiscard]] const JsonValue* find(std::string_view key) const noexcept;
};

struct JsonMember {
    std::string key;
    JsonValue value;
};
// NOLINTEND(readability-redundant-member-init)

// NOLINTBEGIN(readability-redundant-member-init)
struct JsonParseResult {
    std::optional<JsonValue> value{};
    std::string error{};  // "line 3, column 5: expected ':'" when value is empty
};
// NOLINTEND(readability-redundant-member-init)

inline constexpr int kMaxJsonDepth = 64;
// Values (of any type, also nested) in one document. A JSON value costs about 100 bytes in memory, so without a cap a
// few MiB of "[0,0,0,...]" would take gigabytes (mod files are untrusted input, M8.13).
inline constexpr std::size_t kMaxJsonValues = 500'000;
// Largest JSON data file of a mod that is parsed (rule patches, texts/<lang>.json, maps/<f>/map.json); mod.json has
// its own limit (kMaxManifestBytes).
inline constexpr std::size_t kMaxDataFileBytes = std::size_t{4} * 1024 * 1024;

[[nodiscard]] JsonParseResult parse_json(std::string_view text);

// Compact JSON text of a value, cut after `max_chars` characters with "..." (for error messages).
[[nodiscard]] std::string json_excerpt(const JsonValue& value, std::size_t max_chars = 80);

// Number of Unicode code points of valid UTF-8 text (JSON Schema minLength/maxLength count code points).
[[nodiscard]] std::size_t utf8_length(std::string_view text) noexcept;

}  // namespace oa4::mods

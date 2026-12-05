#pragma once
// Small JSON value with parser and writer for the OPENA4.JSON sidecar. Objects keep their key order and numbers keep
// their source text, so unknown content survives a read-modify-write cycle unchanged (ADR 0006).

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace oa4::save {

namespace detail {
class JsonParser;
}

class Json {
public:
    enum class Kind : std::uint8_t { null, boolean, number, string, array, object };

    Json() = default;
    [[nodiscard]] static Json boolean(bool value);
    [[nodiscard]] static Json number(std::int64_t value);
    [[nodiscard]] static Json string(std::string value);
    // A number kept as its source text (must be valid JSON number syntax; the parser checks it).
    [[nodiscard]] static Json raw_number(std::string text);
    [[nodiscard]] static Json array();
    [[nodiscard]] static Json object();

    // Throws formats::FormatError ("line:column: what") for malformed text or nesting deeper than 64.
    [[nodiscard]] static Json parse(std::string_view text);
    // Pretty-printed with two-space indent and a trailing newline at top level when `pretty`.
    [[nodiscard]] std::string dump(bool pretty = true) const;

    [[nodiscard]] Kind kind() const noexcept { return kind_; }
    [[nodiscard]] bool is_object() const noexcept { return kind_ == Kind::object; }
    [[nodiscard]] bool is_array() const noexcept { return kind_ == Kind::array; }
    [[nodiscard]] bool as_bool(bool fallback = false) const noexcept;
    // Integer value; fallback for non-numbers and numbers that are not plain integers in int64 range.
    [[nodiscard]] std::int64_t as_int(std::int64_t fallback = 0) const noexcept;
    [[nodiscard]] const std::string& as_string() const noexcept {
        return text_;
    }  // string value, or the source text of a number

    // Object access (insertion order). set() replaces an existing key in place.
    [[nodiscard]] const Json* find(std::string_view key) const noexcept;
    void set(std::string key, Json value);
    // Removes `key` from an object; false when it is not there.
    bool erase(std::string_view key);
    [[nodiscard]] const std::vector<std::string>& keys() const noexcept { return keys_; }
    // Array/object element access.
    [[nodiscard]] const std::vector<Json>& items() const noexcept { return items_; }
    void push_back(Json value);

    bool operator==(const Json&) const = default;

private:
    friend class detail::JsonParser;  // builds objects without set()'s linear key search

    Kind kind_ = Kind::null;
    bool flag_ = false;
    std::string text_;  // string value, or the number's source text
    std::vector<std::string> keys_;
    std::vector<Json> items_;  // array elements, or object values parallel to keys_
};

}  // namespace oa4::save

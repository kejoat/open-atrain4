#pragma once
// Minimal JSON writer for import results, import.json and JSON-lines logs (no parser needed so far).
//
//   JsonWriter w;
//   w.begin_object().key("id").value("de-cd").key("files").value(std::uint64_t{650}).end_object();

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace oa4::content {

class JsonWriter {
public:
    explicit JsonWriter(bool pretty = false) : pretty_(pretty) {}

    JsonWriter& begin_object();
    JsonWriter& end_object();
    JsonWriter& begin_array();
    JsonWriter& end_array();
    JsonWriter& key(std::string_view name);
    JsonWriter& value(std::string_view text);
    JsonWriter& value(const char* text) { return value(std::string_view{text}); }
    JsonWriter& value(std::uint64_t number);
    JsonWriter& value(std::int64_t number);
    JsonWriter& value(int number) { return value(static_cast<std::int64_t>(number)); }
    JsonWriter& value(double number);
    JsonWriter& value(bool flag);
    JsonWriter& null();

    // The document so far (complete once every begin_* has its end_*).
    [[nodiscard]] const std::string& str() const noexcept { return out_; }

private:
    void before_value();
    void newline();

    std::string out_;
    std::vector<bool> first_;  // per open container: no element written yet
    bool pretty_ = false;
    bool after_key_ = false;
};

// JSON string literal including the quotes; control characters are escaped, bytes >= 0x80 are passed through.
[[nodiscard]] std::string json_quote(std::string_view text);

}  // namespace oa4::content

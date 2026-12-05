#include "oa4/mods/json_value.hpp"

#include <cmath>
#include <cstdlib>
#include <format>
#include <unordered_set>

#include "oa4/content/json.hpp"

namespace oa4::mods {

bool JsonValue::is_integer() const noexcept {
    if (type == Type::integer) {
        return true;
    }
    return type == Type::number && std::isfinite(number) && number == std::floor(number) && std::fabs(number) < 9.0e15;
}

std::int64_t JsonValue::as_integer() const noexcept {
    return type == Type::integer ? integer : static_cast<std::int64_t>(number);
}

const JsonValue* JsonValue::find(std::string_view key) const noexcept {
    for (const auto& [name, value] : members) {
        if (name == key) {
            return &value;
        }
    }
    return nullptr;
}

std::size_t utf8_length(std::string_view text) noexcept {
    std::size_t n = 0;
    for (const char c : text) {
        if ((static_cast<unsigned char>(c) & 0xC0U) != 0x80U) {
            ++n;
        }
    }
    return n;
}

namespace {

class Parser {
public:
    explicit Parser(std::string_view text) : text_(text) {}

    JsonParseResult run() {
        JsonValue value;
        skip_ws();
        if (!parse_value(value, 0)) {
            return {.value = std::nullopt, .error = error_};
        }
        skip_ws();
        if (pos_ != text_.size()) {
            fail("unexpected text after the JSON document");
            return {.value = std::nullopt, .error = error_};
        }
        return {.value = std::move(value), .error = {}};
    }

private:
    bool fail(const std::string& message) {
        if (error_.empty()) {
            std::size_t line = 1;
            std::size_t col = 1;
            for (std::size_t i = 0; i < pos_ && i < text_.size(); ++i) {
                if (text_[i] == '\n') {
                    ++line;
                    col = 1;
                } else if ((static_cast<unsigned char>(text_[i]) & 0xC0U) != 0x80U) {
                    ++col;
                }
            }
            error_ = std::format("line {}, column {}: {}", line, col, message);
        }
        return false;
    }

    void skip_ws() {
        while (pos_ < text_.size() &&
               (text_[pos_] == ' ' || text_[pos_] == '\t' || text_[pos_] == '\n' || text_[pos_] == '\r')) {
            ++pos_;
        }
    }

    bool consume(std::string_view word) {
        if (text_.substr(pos_, word.size()) == word) {
            pos_ += word.size();
            return true;
        }
        return false;
    }

    bool parse_value(JsonValue& out, int depth) {
        if (depth > kMaxJsonDepth) {
            return fail(std::format("nesting deeper than {} levels", kMaxJsonDepth));
        }
        if (++values_ > kMaxJsonValues) {
            return fail(std::format("more than {} values", kMaxJsonValues));
        }
        if (pos_ >= text_.size()) {
            return fail("unexpected end of document");
        }
        const char c = text_[pos_];
        switch (c) {
            case '{':
                return parse_object(out, depth);
            case '[':
                return parse_array(out, depth);
            case '"':
                out.type = JsonValue::Type::string;
                return parse_string(out.string);
            case 't':
                out.type = JsonValue::Type::boolean;
                out.boolean = true;
                return consume("true") || fail("invalid literal, expected 'true'");
            case 'f':
                out.type = JsonValue::Type::boolean;
                out.boolean = false;
                return consume("false") || fail("invalid literal, expected 'false'");
            case 'n':
                out.type = JsonValue::Type::null;
                return consume("null") || fail("invalid literal, expected 'null'");
            default:
                if (c == '-' || (c >= '0' && c <= '9')) {
                    return parse_number(out);
                }
                if (static_cast<unsigned char>(c) < 0x20U || static_cast<unsigned char>(c) >= 0x7FU) {
                    return fail(std::format("unexpected byte 0x{:02x}", static_cast<unsigned char>(c)));
                }
                return fail(std::format("unexpected character '{}'", c));
        }
    }

    bool parse_object(JsonValue& out, int depth) {
        out.type = JsonValue::Type::object;
        ++pos_;
        skip_ws();
        if (pos_ < text_.size() && text_[pos_] == '}') {
            ++pos_;
            return true;
        }
        // Duplicate check: linear for small objects, a hash set from kLinearKeys members on (a linear check of
        // every key would make an object with many keys quadratic).
        constexpr std::size_t kLinearKeys = 16;
        std::unordered_set<std::string> seen;
        while (true) {
            skip_ws();
            if (pos_ >= text_.size() || text_[pos_] != '"') {
                return fail("expected a quoted property name");
            }
            std::string key;
            if (!parse_string(key)) {
                return false;
            }
            if (out.members.size() == kLinearKeys) {
                for (const JsonMember& m : out.members) {
                    seen.insert(m.key);
                }
            }
            const bool duplicate =
                out.members.size() < kLinearKeys ? out.find(key) != nullptr : !seen.insert(key).second;
            if (duplicate) {
                return fail(std::format("duplicate property {}", quoted_excerpt(key)));
            }
            skip_ws();
            if (pos_ >= text_.size() || text_[pos_] != ':') {
                return fail("expected ':'");
            }
            ++pos_;
            skip_ws();
            JsonValue member;
            if (!parse_value(member, depth + 1)) {
                return false;
            }
            out.members.push_back(JsonMember{std::move(key), std::move(member)});
            skip_ws();
            if (pos_ < text_.size() && text_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (pos_ < text_.size() && text_[pos_] == '}') {
                ++pos_;
                return true;
            }
            return fail("expected ',' or '}'");
        }
    }

    bool parse_array(JsonValue& out, int depth) {
        out.type = JsonValue::Type::array;
        ++pos_;
        skip_ws();
        if (pos_ < text_.size() && text_[pos_] == ']') {
            ++pos_;
            return true;
        }
        while (true) {
            skip_ws();
            JsonValue item;
            if (!parse_value(item, depth + 1)) {
                return false;
            }
            out.items.push_back(std::move(item));
            skip_ws();
            if (pos_ < text_.size() && text_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (pos_ < text_.size() && text_[pos_] == ']') {
                ++pos_;
                return true;
            }
            return fail("expected ',' or ']'");
        }
    }

    bool parse_hex4(unsigned& code) {
        if (pos_ + 4 > text_.size()) {
            return fail("incomplete \\u escape");
        }
        code = 0;
        for (int i = 0; i < 4; ++i) {
            const char h = text_[pos_++];
            code <<= 4U;
            if (h >= '0' && h <= '9') {
                code |= static_cast<unsigned>(h - '0');
            } else if (h >= 'a' && h <= 'f') {
                code |= static_cast<unsigned>(h - 'a' + 10);
            } else if (h >= 'A' && h <= 'F') {
                code |= static_cast<unsigned>(h - 'A' + 10);
            } else {
                --pos_;
                return fail("invalid hex digit in \\u escape");
            }
        }
        return true;
    }

    static void append_utf8(std::string& out, unsigned cp) {
        if (cp < 0x80U) {
            out += static_cast<char>(cp);
        } else if (cp < 0x800U) {
            out += static_cast<char>(0xC0U | (cp >> 6U));
            out += static_cast<char>(0x80U | (cp & 0x3FU));
        } else if (cp < 0x10000U) {
            out += static_cast<char>(0xE0U | (cp >> 12U));
            out += static_cast<char>(0x80U | ((cp >> 6U) & 0x3FU));
            out += static_cast<char>(0x80U | (cp & 0x3FU));
        } else {
            out += static_cast<char>(0xF0U | (cp >> 18U));
            out += static_cast<char>(0x80U | ((cp >> 12U) & 0x3FU));
            out += static_cast<char>(0x80U | ((cp >> 6U) & 0x3FU));
            out += static_cast<char>(0x80U | (cp & 0x3FU));
        }
    }

    // Validates one multi-byte UTF-8 sequence starting at pos_ (lead byte >= 0x80) and copies it.
    bool copy_utf8(std::string& out) {
        const auto lead = static_cast<unsigned char>(text_[pos_]);
        std::size_t len = 0;
        unsigned cp = 0;
        if (lead >= 0xC2 && lead <= 0xDF) {
            len = 2;
            cp = lead & 0x1FU;
        } else if (lead >= 0xE0 && lead <= 0xEF) {
            len = 3;
            cp = lead & 0x0FU;
        } else if (lead >= 0xF0 && lead <= 0xF4) {
            len = 4;
            cp = lead & 0x07U;
        } else {
            return fail("invalid UTF-8 byte in string");
        }
        if (pos_ + len > text_.size()) {
            return fail("truncated UTF-8 sequence in string");
        }
        for (std::size_t i = 1; i < len; ++i) {
            const auto b = static_cast<unsigned char>(text_[pos_ + i]);
            if ((b & 0xC0U) != 0x80U) {
                return fail("invalid UTF-8 sequence in string");
            }
            cp = (cp << 6U) | (b & 0x3FU);
        }
        const unsigned minimum = len == 2 ? 0x80U : (len == 3 ? 0x800U : 0x10000U);
        if (cp < minimum || cp > 0x10FFFFU || (cp >= 0xD800U && cp <= 0xDFFFU)) {
            return fail("invalid UTF-8 sequence in string");
        }
        out.append(text_.substr(pos_, len));
        pos_ += len;
        return true;
    }

    bool parse_string(std::string& out) {
        ++pos_;  // opening quote
        while (true) {
            if (pos_ >= text_.size()) {
                return fail("unterminated string");
            }
            const char c = text_[pos_];
            if (c == '"') {
                ++pos_;
                return true;
            }
            if (static_cast<unsigned char>(c) < 0x20U) {
                return fail("control character in string (must be escaped)");
            }
            if (c == '\\') {
                ++pos_;
                if (pos_ >= text_.size()) {
                    return fail("unterminated string");
                }
                const char e = text_[pos_++];
                switch (e) {
                    case '"':
                        out += '"';
                        break;
                    case '\\':
                        out += '\\';
                        break;
                    case '/':
                        out += '/';
                        break;
                    case 'b':
                        out += '\b';
                        break;
                    case 'f':
                        out += '\f';
                        break;
                    case 'n':
                        out += '\n';
                        break;
                    case 'r':
                        out += '\r';
                        break;
                    case 't':
                        out += '\t';
                        break;
                    case 'u': {
                        unsigned cp = 0;
                        if (!parse_hex4(cp)) {
                            return false;
                        }
                        if (cp >= 0xD800U && cp <= 0xDBFFU) {
                            unsigned low = 0;
                            if (!consume("\\u") || !parse_hex4(low) || low < 0xDC00U || low > 0xDFFFU) {
                                return fail("invalid UTF-16 surrogate pair in \\u escape");
                            }
                            cp = 0x10000U + ((cp - 0xD800U) << 10U) + (low - 0xDC00U);
                        } else if (cp >= 0xDC00U && cp <= 0xDFFFU) {
                            return fail("lone UTF-16 surrogate in \\u escape");
                        }
                        append_utf8(out, cp);
                        break;
                    }
                    default:
                        --pos_;
                        if (static_cast<unsigned char>(e) < 0x20U || static_cast<unsigned char>(e) >= 0x7FU) {
                            return fail(std::format("invalid escape: backslash and byte 0x{:02x}",
                                                    static_cast<unsigned char>(e)));
                        }
                        return fail(std::format("invalid escape '\\{}'", e));
                }
                continue;
            }
            if (static_cast<unsigned char>(c) >= 0x80U) {
                if (!copy_utf8(out)) {
                    return false;
                }
                continue;
            }
            out += c;
            ++pos_;
        }
    }

    bool parse_number(JsonValue& out) {
        const std::size_t start = pos_;
        bool integral = true;
        if (text_[pos_] == '-') {
            ++pos_;
        }
        if (pos_ >= text_.size() || text_[pos_] < '0' || text_[pos_] > '9') {
            return fail("invalid number");
        }
        if (text_[pos_] == '0') {
            ++pos_;
        } else {
            while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') {
                ++pos_;
            }
        }
        if (pos_ < text_.size() && text_[pos_] == '.') {
            integral = false;
            ++pos_;
            if (pos_ >= text_.size() || text_[pos_] < '0' || text_[pos_] > '9') {
                return fail("invalid number: digits expected after '.'");
            }
            while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') {
                ++pos_;
            }
        }
        if (pos_ < text_.size() && (text_[pos_] == 'e' || text_[pos_] == 'E')) {
            integral = false;
            ++pos_;
            if (pos_ < text_.size() && (text_[pos_] == '+' || text_[pos_] == '-')) {
                ++pos_;
            }
            if (pos_ >= text_.size() || text_[pos_] < '0' || text_[pos_] > '9') {
                return fail("invalid number: digits expected in the exponent");
            }
            while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') {
                ++pos_;
            }
        }
        const std::string token(text_.substr(start, pos_ - start));
        if (integral && token.size() <= 18) {  // always fits int64
            out.type = JsonValue::Type::integer;
            out.integer = std::strtoll(token.c_str(), nullptr, 10);
        } else {
            out.type = JsonValue::Type::number;
            out.number = std::strtod(token.c_str(), nullptr);
        }
        return true;
    }

    // A key for an error message: quoted, control characters escaped, cut after 64 characters.
    static std::string quoted_excerpt(const std::string& key) {
        JsonValue v;
        v.type = JsonValue::Type::string;
        v.string = key;
        return json_excerpt(v, 66);
    }

    std::string_view text_;
    std::size_t pos_ = 0;
    std::size_t values_ = 0;
    std::string error_;
};

void dump(const JsonValue& v, std::string& out, std::size_t limit) {
    if (out.size() >= limit) {
        return;
    }
    switch (v.type) {
        case JsonValue::Type::null:
            out += "null";
            break;
        case JsonValue::Type::boolean:
            out += v.boolean ? "true" : "false";
            break;
        case JsonValue::Type::integer:
            out += std::to_string(v.integer);
            break;
        case JsonValue::Type::number:
            out += std::format("{}", v.number);
            break;
        case JsonValue::Type::string:
            out += content::json_quote(v.string);
            break;
        case JsonValue::Type::array:
            out += '[';
            for (std::size_t i = 0; i < v.items.size() && out.size() < limit; ++i) {
                if (i != 0) {
                    out += ',';
                }
                dump(v.items[i], out, limit);
            }
            out += ']';
            break;
        case JsonValue::Type::object:
            out += '{';
            for (std::size_t i = 0; i < v.members.size() && out.size() < limit; ++i) {
                if (i != 0) {
                    out += ',';
                }
                out += content::json_quote(v.members[i].key);
                out += ':';
                dump(v.members[i].value, out, limit);
            }
            out += '}';
            break;
    }
}

}  // namespace

JsonParseResult parse_json(std::string_view text) {
    return Parser(text).run();
}

std::string json_excerpt(const JsonValue& value, std::size_t max_chars) {
    std::string out;
    dump(value, out, max_chars);
    if (out.size() > max_chars) {
        // Do not cut inside a UTF-8 sequence.
        std::size_t cut = max_chars;
        while (cut > 0 && (static_cast<unsigned char>(out[cut]) & 0xC0U) == 0x80U) {
            --cut;
        }
        out.resize(cut);
        out += "...";
    }
    return out;
}

}  // namespace oa4::mods

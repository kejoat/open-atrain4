#include "oa4/save/json.hpp"

#include <charconv>
#include <cstddef>
#include <format>
#include <unordered_map>

#include "oa4/formats/error.hpp"

namespace oa4::save {

namespace {
constexpr int kMaxDepth = 64;
}  // namespace

namespace detail {

class JsonParser {
public:
    explicit JsonParser(std::string_view text) : s_(text) {}

    Json run() {
        Json v = value(0);
        skip_ws();
        if (pos_ != s_.size()) {
            fail("unexpected text after the JSON value");
        }
        return v;
    }

private:
    [[noreturn]] void fail(const std::string& what) const {
        std::size_t line = 1;
        std::size_t col = 1;
        for (std::size_t i = 0; i < pos_ && i < s_.size(); ++i) {
            if (s_[i] == '\n') {
                ++line;
                col = 1;
            } else {
                ++col;
            }
        }
        throw formats::FormatError(std::format("JSON {}:{}: {}", line, col, what));
    }

    void skip_ws() {
        while (pos_ < s_.size() && (s_[pos_] == ' ' || s_[pos_] == '\t' || s_[pos_] == '\n' || s_[pos_] == '\r')) {
            ++pos_;
        }
    }

    [[nodiscard]] bool eat(char c) {
        skip_ws();
        if (pos_ < s_.size() && s_[pos_] == c) {
            ++pos_;
            return true;
        }
        return false;
    }

    bool literal(std::string_view word) {
        if (s_.substr(pos_, word.size()) == word) {
            pos_ += word.size();
            return true;
        }
        return false;
    }

    Json value(int depth) {
        if (depth > kMaxDepth) {
            fail("nesting deeper than 64");
        }
        skip_ws();
        if (pos_ >= s_.size()) {
            fail("unexpected end of text");
        }
        const char c = s_[pos_];
        if (c == '{') {
            return object(depth);
        }
        if (c == '[') {
            return array(depth);
        }
        if (c == '"') {
            return Json::string(string());
        }
        if (literal("true")) {
            return Json::boolean(true);
        }
        if (literal("false")) {
            return Json::boolean(false);
        }
        if (literal("null")) {
            return Json{};
        }
        if (c == '-' || (c >= '0' && c <= '9')) {
            return number();
        }
        fail(std::format("unexpected character '{}'", c));
    }

    Json number() {
        const std::size_t start = pos_;
        if (s_[pos_] == '-') {
            ++pos_;
        }
        const auto digits = [&] {
            const std::size_t from = pos_;
            while (pos_ < s_.size() && s_[pos_] >= '0' && s_[pos_] <= '9') {
                ++pos_;
            }
            return pos_ != from;
        };
        if (!digits()) {
            fail("digit expected");
        }
        if (pos_ < s_.size() && s_[pos_] == '.') {
            ++pos_;
            if (!digits()) {
                fail("digit expected after '.'");
            }
        }
        if (pos_ < s_.size() && (s_[pos_] == 'e' || s_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < s_.size() && (s_[pos_] == '+' || s_[pos_] == '-')) {
                ++pos_;
            }
            if (!digits()) {
                fail("digit expected in exponent");
            }
        }
        return Json::raw_number(std::string(s_.substr(start, pos_ - start)));
    }

    static void append_utf8(std::string& out, unsigned cp) {
        if (cp < 0x80) {
            out += static_cast<char>(cp);
        } else if (cp < 0x800) {
            out += static_cast<char>(0xC0 | (cp >> 6U));
            out += static_cast<char>(0x80 | (cp & 0x3FU));
        } else if (cp < 0x10000) {
            out += static_cast<char>(0xE0 | (cp >> 12U));
            out += static_cast<char>(0x80 | ((cp >> 6U) & 0x3FU));
            out += static_cast<char>(0x80 | (cp & 0x3FU));
        } else {
            out += static_cast<char>(0xF0 | (cp >> 18U));
            out += static_cast<char>(0x80 | ((cp >> 12U) & 0x3FU));
            out += static_cast<char>(0x80 | ((cp >> 6U) & 0x3FU));
            out += static_cast<char>(0x80 | (cp & 0x3FU));
        }
    }

    unsigned hex4() {
        if (pos_ + 4 > s_.size()) {
            fail("truncated \\u escape");
        }
        unsigned v = 0;
        const auto r = std::from_chars(s_.data() + pos_, s_.data() + pos_ + 4, v, 16);
        if (r.ec != std::errc{} || r.ptr != s_.data() + pos_ + 4) {
            fail("bad \\u escape");
        }
        pos_ += 4;
        return v;
    }

    std::string string() {
        ++pos_;  // opening quote
        std::string out;
        while (true) {
            if (pos_ >= s_.size()) {
                fail("unterminated string");
            }
            const char c = s_[pos_++];
            if (c == '"') {
                return out;
            }
            if (static_cast<unsigned char>(c) < 0x20) {
                --pos_;
                fail("control character in string");
            }
            if (c != '\\') {
                out += c;
                continue;
            }
            if (pos_ >= s_.size()) {
                fail("unterminated escape");
            }
            const char e = s_[pos_++];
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
                    unsigned cp = hex4();
                    if (cp >= 0xD800 && cp < 0xDC00 && s_.substr(pos_, 2) == "\\u") {
                        pos_ += 2;
                        const unsigned lo = hex4();
                        if (lo >= 0xDC00 && lo < 0xE000) {
                            cp = 0x10000 + ((cp - 0xD800) << 10U) + (lo - 0xDC00);
                        } else {
                            fail("unpaired surrogate in \\u escape");
                        }
                    }
                    append_utf8(out, cp);
                    break;
                }
                default:
                    --pos_;
                    fail(std::format("bad escape '\\{}'", e));
            }
        }
    }

    Json array(int depth) {
        ++pos_;
        Json a = Json::array();
        if (eat(']')) {
            return a;
        }
        do {
            a.push_back(value(depth + 1));
        } while (eat(','));
        if (!eat(']')) {
            fail("',' or ']' expected");
        }
        return a;
    }

    Json object(int depth) {
        ++pos_;
        Json o = Json::object();
        if (eat('}')) {
            return o;
        }
        // Key -> position: Json::set() searches linearly, which made an object with many keys quadratic (a foreign
        // save could stall the load). A repeated key replaces the earlier value in place, as set() does.
        std::unordered_map<std::string, std::size_t> index;
        do {
            skip_ws();
            if (pos_ >= s_.size() || s_[pos_] != '"') {
                fail("object key (string) expected");
            }
            std::string key = string();
            if (!eat(':')) {
                fail("':' expected");
            }
            Json item = value(depth + 1);
            const auto [it, added] = index.try_emplace(key, o.keys_.size());
            if (added) {
                o.keys_.push_back(std::move(key));
                o.items_.push_back(std::move(item));
            } else {
                o.items_[it->second] = std::move(item);
            }
        } while (eat(','));
        if (!eat('}')) {
            fail("',' or '}' expected");
        }
        return o;
    }

    std::string_view s_;
    std::size_t pos_ = 0;
};

}  // namespace detail

namespace {

void quote(std::string& out, const std::string& text) {
    out += '"';
    for (const char c : text) {
        switch (c) {
            case '"':
                out += "\\\"";
                break;
            case '\\':
                out += "\\\\";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\r':
                out += "\\r";
                break;
            case '\t':
                out += "\\t";
                break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    out += std::format("\\u{:04x}", static_cast<unsigned>(static_cast<unsigned char>(c)));
                } else {
                    out += c;
                }
        }
    }
    out += '"';
}

}  // namespace

Json Json::boolean(bool value) {
    Json j;
    j.kind_ = Kind::boolean;
    j.flag_ = value;
    return j;
}

Json Json::number(std::int64_t value) {
    Json j;
    j.kind_ = Kind::number;
    j.text_ = std::to_string(value);
    return j;
}

Json Json::raw_number(std::string text) {
    Json j;
    j.kind_ = Kind::number;
    j.text_ = std::move(text);
    return j;
}

Json Json::string(std::string value) {
    Json j;
    j.kind_ = Kind::string;
    j.text_ = std::move(value);
    return j;
}

Json Json::array() {
    Json j;
    j.kind_ = Kind::array;
    return j;
}

Json Json::object() {
    Json j;
    j.kind_ = Kind::object;
    return j;
}

Json Json::parse(std::string_view text) {
    return detail::JsonParser(text).run();
}

bool Json::as_bool(bool fallback) const noexcept {
    return kind_ == Kind::boolean ? flag_ : fallback;
}

std::int64_t Json::as_int(std::int64_t fallback) const noexcept {
    if (kind_ != Kind::number) {
        return fallback;
    }
    std::int64_t v = 0;
    const auto r = std::from_chars(text_.data(), text_.data() + text_.size(), v);
    return (r.ec == std::errc{} && r.ptr == text_.data() + text_.size()) ? v : fallback;
}

const Json* Json::find(std::string_view key) const noexcept {
    if (kind_ != Kind::object) {
        return nullptr;
    }
    for (std::size_t i = 0; i < keys_.size(); ++i) {
        if (keys_[i] == key) {
            return &items_[i];
        }
    }
    return nullptr;
}

void Json::set(std::string key, Json value) {
    if (kind_ != Kind::object) {
        *this = object();
    }
    for (std::size_t i = 0; i < keys_.size(); ++i) {
        if (keys_[i] == key) {
            items_[i] = std::move(value);
            return;
        }
    }
    keys_.push_back(std::move(key));
    items_.push_back(std::move(value));
}

bool Json::erase(std::string_view key) {
    for (std::size_t i = 0; kind_ == Kind::object && i < keys_.size(); ++i) {
        if (keys_[i] == key) {
            keys_.erase(keys_.begin() + static_cast<std::ptrdiff_t>(i));
            items_.erase(items_.begin() + static_cast<std::ptrdiff_t>(i));
            return true;
        }
    }
    return false;
}

void Json::push_back(Json value) {
    if (kind_ != Kind::array) {
        *this = array();
    }
    items_.push_back(std::move(value));
}

namespace {
void dump_into(const Json& j, std::string& out, bool pretty, int level) {
    const auto newline = [&](int lv) {
        if (pretty) {
            out += '\n';
            out.append(static_cast<std::size_t>(lv) * 2, ' ');
        }
    };
    switch (j.kind()) {
        case Json::Kind::null:
            out += "null";
            break;
        case Json::Kind::boolean:
            out += j.as_bool() ? "true" : "false";
            break;
        case Json::Kind::number:
            out += j.as_string().empty() ? "0" : j.as_string();
            break;
        case Json::Kind::string:
            quote(out, j.as_string());
            break;
        case Json::Kind::array:
            if (j.items().empty()) {
                out += "[]";
                break;
            }
            out += '[';
            for (std::size_t i = 0; i < j.items().size(); ++i) {
                out += i == 0 ? "" : ",";
                newline(level + 1);
                dump_into(j.items()[i], out, pretty, level + 1);
            }
            newline(level);
            out += ']';
            break;
        case Json::Kind::object:
            if (j.keys().empty()) {
                out += "{}";
                break;
            }
            out += '{';
            for (std::size_t i = 0; i < j.keys().size(); ++i) {
                out += i == 0 ? "" : ",";
                newline(level + 1);
                quote(out, j.keys()[i]);
                out += pretty ? ": " : ":";
                dump_into(j.items()[i], out, pretty, level + 1);
            }
            newline(level);
            out += '}';
            break;
    }
}
}  // namespace

std::string Json::dump(bool pretty) const {
    std::string out;
    dump_into(*this, out, pretty, 0);
    if (pretty) {
        out += '\n';
    }
    return out;
}

}  // namespace oa4::save

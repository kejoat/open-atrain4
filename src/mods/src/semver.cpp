#include "oa4/mods/semver.hpp"

#include <algorithm>
#include <format>

namespace oa4::mods {
namespace {

bool is_digit(char c) {
    return c >= '0' && c <= '9';
}

// "0" or a number without leading zero, 1..9 digits; advances `pos`.
std::optional<std::uint32_t> parse_number(std::string_view text, std::size_t& pos) {
    const std::size_t start = pos;
    while (pos < text.size() && is_digit(text[pos])) {
        ++pos;
    }
    const std::size_t len = pos - start;
    if (len == 0 || len > 9 || (len > 1 && text[start] == '0')) {
        return std::nullopt;
    }
    std::uint32_t value = 0;
    for (std::size_t i = start; i < pos; ++i) {
        value = value * 10U + static_cast<std::uint32_t>(text[i] - '0');
    }
    return value;
}

// X.Y.Z at `pos` (core version without prerelease).
std::optional<Semver> parse_core(std::string_view text, std::size_t& pos) {
    Semver v;
    const auto major = parse_number(text, pos);
    if (!major || pos >= text.size() || text[pos] != '.') {
        return std::nullopt;
    }
    ++pos;
    const auto minor = parse_number(text, pos);
    if (!minor || pos >= text.size() || text[pos] != '.') {
        return std::nullopt;
    }
    ++pos;
    const auto patch = parse_number(text, pos);
    if (!patch) {
        return std::nullopt;
    }
    v.major = *major;
    v.minor = *minor;
    v.patch = *patch;
    return v;
}

bool all_digits(std::string_view s) {
    return !s.empty() && std::ranges::all_of(s, is_digit);
}

std::strong_ordering compare_identifier(std::string_view a, std::string_view b) {
    const bool a_num = all_digits(a);
    const bool b_num = all_digits(b);
    if (a_num && b_num) {  // numeric: by value (leading zeros tolerated), longer number is larger
        const auto strip = [](std::string_view s) {
            const auto nz = s.find_first_not_of('0');
            return nz == std::string_view::npos ? std::string_view{} : s.substr(nz);
        };
        const auto x = strip(a);
        const auto y = strip(b);
        if (x.size() != y.size()) {
            return x.size() <=> y.size();
        }
        return x.compare(y) <=> 0;
    }
    if (a_num != b_num) {
        return a_num ? std::strong_ordering::less : std::strong_ordering::greater;
    }
    return a.compare(b) <=> 0;
}

std::strong_ordering compare_prerelease(std::string_view a, std::string_view b) {
    if (a.empty() || b.empty()) {  // a release is larger than any prerelease
        return a.empty() <=> b.empty();
    }
    while (!a.empty() || !b.empty()) {
        if (a.empty()) {
            return std::strong_ordering::less;
        }
        if (b.empty()) {
            return std::strong_ordering::greater;
        }
        const auto da = a.find('.');
        const auto db = b.find('.');
        const auto c = compare_identifier(a.substr(0, da), b.substr(0, db));
        if (c != 0) {
            return c;
        }
        a = da == std::string_view::npos ? std::string_view{} : a.substr(da + 1);
        b = db == std::string_view::npos ? std::string_view{} : b.substr(db + 1);
    }
    return std::strong_ordering::equal;
}

std::strong_ordering compare_core(const Semver& a, const Semver& b) {
    if (const auto c = a.major <=> b.major; c != 0) {
        return c;
    }
    if (const auto c = a.minor <=> b.minor; c != 0) {
        return c;
    }
    return a.patch <=> b.patch;
}

std::optional<Comparator::Op> parse_op(std::string_view text, std::size_t& pos) {
    using Op = Comparator::Op;
    const auto two = text.substr(pos, 2);
    if (two == ">=") {
        pos += 2;
        return Op::ge;
    }
    if (two == "<=") {
        pos += 2;
        return Op::le;
    }
    if (pos < text.size()) {
        const char c = text[pos];
        if (c == '>' || c == '<' || c == '=') {
            ++pos;
            return c == '>' ? Op::gt : (c == '<' ? Op::lt : Op::eq);
        }
    }
    return std::nullopt;
}

}  // namespace

std::string Semver::to_string() const {
    return prerelease.empty() ? std::format("{}.{}.{}", major, minor, patch)
                              : std::format("{}.{}.{}-{}", major, minor, patch, prerelease);
}

std::optional<Semver> parse_semver(std::string_view text) {
    std::size_t pos = 0;
    auto v = parse_core(text, pos);
    if (!v) {
        return std::nullopt;
    }
    if (pos == text.size()) {
        return v;
    }
    if (text[pos] != '-' || pos + 1 >= text.size()) {
        return std::nullopt;
    }
    const auto tag = text.substr(pos + 1);
    const bool ok = std::ranges::all_of(tag, [](char c) {
        return is_digit(c) || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '.' || c == '-';
    });
    if (!ok) {
        return std::nullopt;
    }
    v->prerelease = std::string(tag);
    return v;
}

std::strong_ordering compare_versions(const Semver& a, const Semver& b) {
    if (const auto c = compare_core(a, b); c != 0) {
        return c;
    }
    return compare_prerelease(a.prerelease, b.prerelease);
}

std::optional<VersionRange> VersionRange::parse(std::string_view text) {
    using Op = Comparator::Op;
    VersionRange range;
    range.text_ = std::string(text);
    if (text == "*") {
        return range;
    }
    std::size_t pos = 0;
    if (!text.empty() && (text[0] == '^' || text[0] == '~')) {
        const bool caret = text[0] == '^';
        pos = 1;
        auto base = parse_core(text, pos);
        if (!base || pos != text.size()) {
            return std::nullopt;
        }
        Semver upper;
        if (!caret || base->major > 0) {
            upper = caret ? Semver{.major = base->major + 1} : Semver{.major = base->major, .minor = base->minor + 1};
        } else if (base->minor > 0) {
            upper = {.major = 0, .minor = base->minor + 1};
        } else {
            upper = {.major = 0, .minor = 0, .patch = base->patch + 1};
        }
        range.comparators_.push_back({.op = Op::ge, .version = *base});
        range.comparators_.push_back({.op = Op::lt, .version = upper});
        return range;
    }
    if (!text.empty() && is_digit(text[0])) {  // bare X.Y.Z: exactly that version
        auto v = parse_core(text, pos);
        if (!v || pos != text.size()) {
            return std::nullopt;
        }
        range.comparators_.push_back({.op = Op::eq, .version = *v});
        return range;
    }
    while (true) {
        const auto op = parse_op(text, pos);
        if (!op) {
            return std::nullopt;
        }
        auto v = parse_core(text, pos);
        if (!v) {
            return std::nullopt;
        }
        range.comparators_.push_back({.op = *op, .version = *v});
        if (pos == text.size()) {
            return range;
        }
        if (text[pos] != ' ') {
            return std::nullopt;
        }
        ++pos;
    }
}

bool VersionRange::contains(const Semver& version) const {
    using Op = Comparator::Op;
    return std::ranges::all_of(comparators_, [&](const Comparator& c) {
        const auto order = compare_core(version, c.version);
        switch (c.op) {
            case Op::eq:
                return order == 0;
            case Op::lt:
                return order < 0;
            case Op::le:
                return order <= 0;
            case Op::gt:
                return order > 0;
            case Op::ge:
                return order >= 0;
        }
        return false;
    });
}

}  // namespace oa4::mods

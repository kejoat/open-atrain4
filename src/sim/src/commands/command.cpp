#include "oa4/sim/commands/command.hpp"

#include <algorithm>
#include <format>
#include <limits>
#include <type_traits>

#include "oa4/sim/rules.hpp"

namespace oa4::sim::cmd {

SetName make_set_name(bool company, std::string_view name) {
    SetName c;
    c.company = company ? 1 : 0;
    const std::size_t n = std::min<std::size_t>(name.size(), static_cast<std::size_t>(SetName::kMaxLength));
    c.length = static_cast<std::int32_t>(n);
    for (std::size_t i = 0; i < n; ++i) {
        c.text[i / 4] |=
            static_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::uint8_t>(name[i])) << (8U * (i % 4)));
    }
    return c;
}

std::string name_text(const SetName& c) {
    std::string out;
    const auto n = static_cast<std::size_t>(std::clamp(c.length, 0, SetName::kMaxLength));
    for (std::size_t i = 0; i < n; ++i) {
        out.push_back(static_cast<char>((static_cast<std::uint32_t>(c.text[i / 4]) >> (8U * (i % 4))) & 0xFFU));
    }
    return out;
}

NameText make_name_text(std::string_view text) {
    NameText n;
    const std::size_t len = std::min<std::size_t>(text.size(), static_cast<std::size_t>(NameText::kMaxLength));
    n.length = static_cast<std::int32_t>(len);
    for (std::size_t i = 0; i < len; ++i) {
        n.text[i / 4] |=
            static_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::uint8_t>(text[i])) << (8U * (i % 4)));
    }
    return n;
}

std::string name_text(const NameText& n) {
    std::string out;
    const auto len = static_cast<std::size_t>(std::clamp(n.length, 0, NameText::kMaxLength));
    for (std::size_t i = 0; i < len; ++i) {
        out.push_back(static_cast<char>((static_cast<std::uint32_t>(n.text[i / 4]) >> (8U * (i % 4))) & 0xFFU));
    }
    return out;
}

SetRule make_set_rule(std::string_view id, std::int32_t value) noexcept {
    return {.option = option_key(id), .value = value};
}

namespace {

template <class T>
CommandRecord record_of(const T& c) {
    CommandRecord r{.name = std::string{T::kName}, .fields = {}};
    T::fields(c, [&r](std::string_view key, const std::int32_t& v) { r.fields.emplace_back(std::string{key}, v); });
    return r;
}

// Fills command T from the record; false with `error` set for an unknown field or an out-of-range value. Missing
// fields keep their defaults.
template <class T>
bool fill(const CommandRecord& r, T& out, std::string& error) {
    for (const auto& [key, value] : r.fields) {
        if (value < std::numeric_limits<std::int32_t>::min() || value > std::numeric_limits<std::int32_t>::max()) {
            error = std::format("command {}: field '{}' = {} is outside the i32 range", r.name, key, value);
            return false;
        }
        bool known = false;
        T::fields(out, [&](std::string_view k, std::int32_t& field) {
            if (k == key) {
                known = true;
                field = static_cast<std::int32_t>(value);
            }
        });
        if (!known) {
            error = std::format("command {}: unknown field '{}'", r.name, key);
            return false;
        }
    }
    return true;
}

template <std::size_t... I>
std::optional<Command> parse(const CommandRecord& r, std::string& error, std::index_sequence<I...> /*unused*/) {
    std::optional<Command> out;
    const auto try_one = [&](auto tag) {
        using T = typename decltype(tag)::type;
        if (out || !error.empty() || r.name != T::kName) {
            return;
        }
        T c{};
        if (fill(r, c, error)) {
            out = c;
        }
    };
    (try_one(std::type_identity<std::variant_alternative_t<I, Command>>{}), ...);
    if (!out && error.empty()) {
        error = std::format("unknown command '{}'", r.name);
    }
    return out;
}

template <std::size_t... I>
std::vector<std::string_view> names(std::index_sequence<I...> /*unused*/) {
    return {std::variant_alternative_t<I, Command>::kName...};
}

}  // namespace

std::string_view name(const Command& c) noexcept {
    return std::visit([](const auto& v) { return std::remove_cvref_t<decltype(v)>::kName; }, c);
}

std::string to_string(const Command& c) {
    if (const auto* rule = std::get_if<SetRule>(&c)) {
        const OptionInfo* info = find_option_key(rule->option);
        return info != nullptr ? std::format("{} option={} value={}", SetRule::kName, info->id, rule->value)
                               : std::format("{} option={} value={}", SetRule::kName, rule->option, rule->value);
    }
    const CommandRecord r = to_record(c);
    std::string s = r.name;
    for (const auto& [key, value] : r.fields) {
        s += std::format(" {}={}", key, value);
    }
    return s;
}

CommandRecord to_record(const Command& c) {
    return std::visit([](const auto& v) { return record_of(v); }, c);
}

std::optional<Command> from_record(const CommandRecord& r, std::string& error) {
    error.clear();
    return parse(r, error, std::make_index_sequence<std::variant_size_v<Command>>{});
}

std::vector<std::string_view> command_names() {
    return names(std::make_index_sequence<std::variant_size_v<Command>>{});
}

std::vector<std::string_view> mod_command_names() {
    std::vector<std::string_view> out = command_names();
    std::erase(out, SetRule::kName);
    return out;
}

}  // namespace oa4::sim::cmd

#include "oa4/app/message_log.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <format>
#include <string_view>
#include <system_error>

#include "oa4/app/news_notices.hpp"
#include "oa4/core/log.hpp"

namespace oa4::app {
namespace {

constexpr std::array<std::string_view, kLogKindCount> kKindIds{"news", "advisor", "bank", "stock", "construction"};

std::optional<LogKind> kind_from_id(std::string_view id) noexcept {
    const auto it = std::ranges::find(kKindIds, id);
    if (it == kKindIds.end()) {
        return std::nullopt;
    }
    return static_cast<LogKind>(it - kKindIds.begin());
}

// "YYY-MM-DD HH" -> year, month, day, hour; nullopt for anything else or a value out of range.
std::optional<std::array<unsigned, 4>> parse_date(const std::string& text) {
    constexpr std::array<unsigned, 4> kMax{999, 12, 31, 23};
    std::array<unsigned, 4> out{};
    const char* p = text.data();
    const char* const end = p + text.size();
    for (std::size_t i = 0; i < out.size(); ++i) {
        const auto [next, ec] = std::from_chars(p, end, out[i]);
        if (ec != std::errc{} || out[i] > kMax[i]) {
            return std::nullopt;
        }
        p = next;
        if (i + 1 < out.size()) {
            if (p == end || *p != (i == 2 ? ' ' : '-')) {
                return std::nullopt;
            }
            ++p;
        }
    }
    return p == end ? std::optional{out} : std::nullopt;
}

// Entries written before #313 name a picture-only event "ZEITUNGSBILD n" / "NEWSPAPER PICTURE n": give them the
// descriptive name and keep the number as the detail.
void migrate_picture_entry(LogEntry& e) {
    constexpr std::array<std::pair<std::string_view, bool>, 2> kOld{
        {{"ZEITUNGSBILD ", true}, {"NEWSPAPER PICTURE ", false}}};
    if (e.kind != LogKind::news) {
        return;
    }
    for (const auto& [prefix, german] : kOld) {
        if (!e.text.starts_with(prefix)) {
            continue;
        }
        unsigned n = 0;
        const char* const first = e.text.data() + prefix.size();
        const char* const last = e.text.data() + e.text.size();
        const auto [end, ec] = std::from_chars(first, last, n);
        if (ec == std::errc{} && end == last && n >= 1 && n <= 149) {
            e.news = static_cast<std::uint8_t>(n);
            e.text = news_title(n, german);
        }
        return;
    }
}

}  // namespace

std::string_view log_kind_id(LogKind kind) noexcept {
    return kKindIds.at(static_cast<std::size_t>(kind));
}

void MessageLog::add(LogEntry entry) {
    if (entry.text.size() > kMessageLogTextMax) {
        entry.text.resize(kMessageLogTextMax);
    }
    entries_.push_back(std::move(entry));
    while (entries_.size() > kMessageLogCapacity) {
        entries_.pop_front();
    }
}

std::vector<std::size_t> MessageLog::filtered(LogFilter filter) const {
    std::vector<std::size_t> out;
    for (std::size_t i = entries_.size(); i-- > 0;) {
        if ((filter & log_bit(entries_[i].kind)) != 0) {
            out.push_back(i);
        }
    }
    return out;
}

save::Json MessageLog::to_json() const {
    if (entries_.empty()) {
        return {};
    }
    save::Json list = save::Json::array();
    for (const LogEntry& e : entries_) {
        save::Json o = save::Json::object();
        o.set("date", save::Json::string(std::format("{:03}-{:02}-{:02} {:02}", e.year, e.month, e.day, e.hour)));
        o.set("kind", save::Json::string(std::string{log_kind_id(e.kind)}));
        o.set("speaker", save::Json::string(e.speaker));
        o.set("text", save::Json::string(e.text));
        if (e.news != 0) {
            o.set("news", save::Json::number(e.news));
        }
        if (e.site) {
            save::Json at = save::Json::array();
            at.push_back(save::Json::number(e.site->x));
            at.push_back(save::Json::number(e.site->y));
            at.push_back(save::Json::number(e.site->level));
            o.set("at", std::move(at));
        }
        list.push_back(std::move(o));
    }
    return list;
}

std::size_t MessageLog::from_json(const save::Json& json) {
    entries_.clear();
    if (!json.is_array()) {
        OA4_LOG_WARN("app", "sidecar 'message_log' is not a list; ignored");
        return 0;
    }
    const auto text_of = [](const save::Json& o, std::string_view key) -> const std::string* {
        const save::Json* v = o.find(key);
        return v != nullptr && v->kind() == save::Json::Kind::string ? &v->as_string() : nullptr;
    };
    for (const save::Json& o : json.items()) {
        LogEntry e;
        const std::string* date = o.is_object() ? text_of(o, "date") : nullptr;
        const std::string* kind = o.is_object() ? text_of(o, "kind") : nullptr;
        const std::string* speaker = o.is_object() ? text_of(o, "speaker") : nullptr;
        const std::string* text = o.is_object() ? text_of(o, "text") : nullptr;
        const std::optional<LogKind> k = kind != nullptr ? kind_from_id(*kind) : std::nullopt;
        const std::optional<std::array<unsigned, 4>> when = date != nullptr ? parse_date(*date) : std::nullopt;
        const bool ok = when && k && speaker != nullptr && text != nullptr;
        if (!ok) {
            OA4_LOG_WARN("app", "sidecar 'message_log': an entry is not valid; dropped");
            continue;
        }
        e = {.year = static_cast<std::uint16_t>((*when)[0]),
             .month = static_cast<std::uint8_t>((*when)[1]),
             .day = static_cast<std::uint8_t>((*when)[2]),
             .hour = static_cast<std::uint8_t>((*when)[3]),
             .kind = *k,
             .speaker = *speaker,
             .text = *text,
             .site = std::nullopt};
        if (const save::Json* nw = o.find("news"); nw != nullptr) {
            const std::int64_t id = nw->as_int(0);
            e.news = id >= 1 && id <= 149 ? static_cast<std::uint8_t>(id) : std::uint8_t{0};
        }
        migrate_picture_entry(e);
        if (const save::Json* at = o.find("at"); at != nullptr && at->is_array() && at->items().size() == 3) {
            const std::int64_t x = at->items()[0].as_int(-1);
            const std::int64_t yy = at->items()[1].as_int(-1000);
            const std::int64_t lv = at->items()[2].as_int(-1);
            if (x >= 0 && x <= 127 && yy >= -64 && yy <= 255 && lv >= 0 && lv <= 15) {
                e.site = LogSite{.x = static_cast<int>(x), .y = static_cast<int>(yy), .level = static_cast<int>(lv)};
            }
        }
        add(std::move(e));
    }
    OA4_LOG_DEBUG("app", "sidecar 'message_log': {} entries taken", entries_.size());
    return entries_.size();
}

std::optional<LogSite> command_site(const sim::cmd::Command& command) {
    const sim::cmd::CommandRecord r = sim::cmd::to_record(command);
    const auto field = [&r](std::string_view name) -> std::optional<std::int64_t> {
        for (const auto& [n, v] : r.fields) {
            if (n == name) {
                return v;
            }
        }
        return std::nullopt;
    };
    const auto x = field("x");
    if (x && *x >= 0 && *x < 128) {
        if (const auto ys = field("ys")) {  // a screen cell at the view level
            const std::int64_t level = field("view_level").value_or(0);
            return LogSite{
                .x = static_cast<int>(*x), .y = static_cast<int>(*ys + 2 * level), .level = static_cast<int>(level)};
        }
        if (const auto y = field("y")) {
            return LogSite{.x = static_cast<int>(*x),
                           .y = static_cast<int>(*y),
                           .level = static_cast<int>(field("level").value_or(0))};
        }
    }
    return std::nullopt;
}

}  // namespace oa4::app

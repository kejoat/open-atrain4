#include "oa4/save/sidecar.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <format>
#include <limits>
#include <optional>
#include <utility>

#include "oa4/core/log.hpp"
#include "oa4/formats/error.hpp"
#include "oa4/sim/arith.hpp"

namespace oa4::save {

namespace {
constexpr std::array<std::string_view, 9> kKnownKeys{"format",     "version", "release",     "vanilla",       "options",
                                                     "rules_hash", "mods",    "remake_only", "pending_events"};
constexpr std::array<std::string_view, 10> kModKeys{"id",       "version", "package", "api",       "remake_only",
                                                    "settings", "storage", "rng",     "suspended", "errors"};
// Highest error count read back (Limits::max_errors is 3; anything above only means "suspend at the next error").
constexpr std::int64_t kMaxErrorCount = 1000;

// Bounds for a sidecar from a foreign save (security review M8.13): each list is walked with linear searches, and
// every pending event runs mod handlers at the next flush.
constexpr std::size_t kMaxMods = 256;
constexpr std::size_t kMaxPendingEvents = 1024;
constexpr std::size_t kMaxUnknownKeys = 256;  // unknown keys kept per object (top level, each mod record)
constexpr std::size_t kMaxEventName = 128;    // as an emit allows
constexpr std::size_t kMaxExcerpt = 200;      // of a dropped record in a message

// A dropped value for a message: compact JSON, one line, cut.
std::string excerpt(const Json& json) {
    return log::untrusted(json.dump(false), kMaxExcerpt);
}

void note(std::vector<std::string>& problems, std::string text) {
    OA4_LOG_WARN("save", "OPENA4.JSON: {}", text);
    problems.push_back(std::move(text));
}

std::string string_of(const Json* v) {
    return v != nullptr && v->kind() == Json::Kind::string ? v->as_string() : std::string{};
}

std::string hex64(std::uint64_t value) {
    return std::format("{:016x}", value);
}

std::optional<std::uint64_t> parse_hex64(std::string_view text) {
    std::uint64_t value = 0;
    if (text.empty() || text.size() > 16) {
        return std::nullopt;
    }
    const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), value, 16);
    if (ec != std::errc{} || end != text.data() + text.size()) {
        return std::nullopt;
    }
    return value;
}

Json event_to_json(const sim::HookEvent& e) {
    Json out = Json::object();
    out.set("hook", Json::string(std::string(sim::to_string(e.id))));
    Json args = Json::array();
    for (const std::int64_t a : e.args) {
        args.push_back(Json::number(a));
    }
    out.set("args", std::move(args));
    if (!e.name.empty()) {
        out.set("name", Json::string(e.name));
    }
    if (e.depth != 0) {
        out.set("depth", Json::number(e.depth));
    }
    return out;
}

std::optional<sim::HookEvent> event_from_json(const Json& json, std::string& problem) {
    const sim::HookInfo* info = json.is_object() ? sim::find_hook(string_of(json.find("hook"))) : nullptr;
    if (info == nullptr || info->kind != sim::HookKind::event) {
        problem = std::format("pending event {} is not a known event hook; dropped", excerpt(json));
        return std::nullopt;
    }
    if (string_of(json.find("name")).size() > kMaxEventName) {
        problem =
            std::format("pending event {} has a name longer than {} characters; dropped", excerpt(json), kMaxEventName);
        return std::nullopt;
    }
    sim::HookEvent e{.id = info->id, .args = {}, .name = string_of(json.find("name")), .depth = 0};
    if (const Json* a = json.find("args"); a != nullptr && a->is_array()) {
        for (std::size_t i = 0; i < a->items().size() && i < sim::kHookArgs; ++i) {
            e.args[i] = a->items()[i].as_int(0);
        }
    }
    if (const Json* d = json.find("depth")) {
        e.depth = static_cast<unsigned>(std::clamp<std::int64_t>(d->as_int(0), 0, sim::kMaxEmitDepth));
    }
    if (e.id == sim::HookId::mod_event && e.name.empty()) {
        problem = "pending mod event without a name; dropped";
        return std::nullopt;
    }
    return e;
}

}  // namespace

Json SidecarMod::to_json() const {
    Json out = Json::object();
    out.set("id", Json::string(id));
    out.set("version", Json::string(version));
    out.set("package", Json::string(package));
    out.set("api", Json::string(api));
    if (remake_only) {
        out.set("remake_only", Json::boolean(true));
    }
    out.set("settings", settings);
    out.set("storage", Json::string(storage));
    out.set("rng", Json::string(hex64(rng)));
    if (suspended.empty()) {
        out.set("suspended", Json{});
    } else {
        Json s = Json::object();
        s.set("reason", Json::string(suspended));
        s.set("date", Json::string(suspended_at));
        out.set("suspended", std::move(s));
    }
    if (errors > 0) {  // absent = 0: saves without mod errors keep their M8.10 layout
        out.set("errors", Json::number(errors));
    }
    for (std::size_t i = 0; i < unknown.keys().size(); ++i) {
        out.set(unknown.keys()[i], unknown.items()[i]);
    }
    return out;
}

std::optional<SidecarMod> SidecarMod::from_json(const Json& json, std::string* problem) {
    const auto fail = [problem, &json](std::string_view what) -> std::optional<SidecarMod> {
        if (problem != nullptr) {
            *problem = std::format("mod record {} {}; dropped", excerpt(json), what);
        }
        return std::nullopt;
    };
    if (!json.is_object()) {
        return fail("is not an object");
    }
    SidecarMod m;
    m.id = string_of(json.find("id"));
    if (m.id.empty()) {
        return fail("has no \"id\"");
    }
    m.version = string_of(json.find("version"));
    m.package = string_of(json.find("package"));
    m.api = string_of(json.find("api"));
    if (const Json* v = json.find("remake_only")) {
        m.remake_only = v->as_bool(false);
    }
    if (const Json* v = json.find("settings"); v != nullptr && v->is_object()) {
        m.settings = *v;
    }
    if (const Json* v = json.find("storage"); v != nullptr && v->kind() == Json::Kind::string) {
        m.storage = v->as_string();
    }
    if (const Json* v = json.find("rng"); v != nullptr) {
        const std::optional<std::uint64_t> rng = parse_hex64(string_of(v));
        if (!rng) {
            return fail("has a bad \"rng\" (16 hex digits expected)");
        }
        m.rng = *rng;
    }
    if (const Json* v = json.find("suspended"); v != nullptr && v->is_object()) {
        m.suspended = string_of(v->find("reason"));
        m.suspended_at = string_of(v->find("date"));
        if (m.suspended.empty()) {
            m.suspended = "suspended";
        }
    }
    if (const Json* v = json.find("errors"); v != nullptr && v->kind() == Json::Kind::number) {
        m.errors = static_cast<int>(std::clamp<std::int64_t>(v->as_int(), 0, kMaxErrorCount));
    }
    for (std::size_t i = 0; i < json.keys().size(); ++i) {
        if (std::ranges::find(kModKeys, json.keys()[i]) == kModKeys.end() &&
            m.unknown.keys().size() < kMaxUnknownKeys) {
            m.unknown.set(json.keys()[i], json.items()[i]);
        }
    }
    return m;
}

const SidecarMod* Sidecar::find_mod(std::string_view id) const noexcept {
    const auto it = std::ranges::find(mods, id, &SidecarMod::id);
    return it == mods.end() ? nullptr : &*it;
}

Sidecar Sidecar::from_json_text(std::string_view text) {
    const Json root = Json::parse(text);
    if (!root.is_object()) {
        throw formats::FormatError("OPENA4.JSON: the top level must be an object");
    }
    Sidecar s;
    if (const Json* v = root.find("version")) {
        s.read_version = static_cast<std::uint32_t>(std::clamp<std::int64_t>(v->as_int(1), 0, 0xFFFF'FFFF));
    } else {
        s.read_version = 1;  // the first sidecars of release 0.x
    }
    // Migration: older layouts are read into the current one; a newer file keeps its number (written back as is).
    s.version = std::max(s.read_version, kSidecarVersion);
    if (const Json* v = root.find("release")) {
        s.release = v->as_string();
    }
    if (const Json* v = root.find("vanilla")) {
        s.vanilla = v->as_bool(true);
    }
    if (const Json* v = root.find("remake_only")) {
        s.remake_only = v->as_bool(false);
    }
    if (const Json* v = root.find("options"); v != nullptr && v->is_object()) {
        s.options = *v;
    }
    if (const Json* v = root.find("mods"); v != nullptr && v->is_array()) {
        for (const Json& item : v->items()) {
            if (s.mods.size() >= kMaxMods) {
                note(s.problems, std::format("more than {} mod records; the rest is dropped", kMaxMods));
                break;
            }
            std::string problem;
            if (std::optional<SidecarMod> m = SidecarMod::from_json(item, &problem)) {
                if (s.find_mod(m->id) != nullptr) {
                    note(s.problems, std::format("mod '{}' is listed twice; the second record is dropped", m->id));
                    continue;
                }
                s.mods.push_back(std::move(*m));
            } else if (s.read_version >= 2) {
                note(s.problems, std::move(problem));
            } else {
                OA4_LOG_INFO("save", "OPENA4.JSON version 1: placeholder mod entry {} dropped", excerpt(item));
            }
        }
    }
    if (const Json* v = root.find("pending_events"); v != nullptr && v->is_array()) {
        for (const Json& item : v->items()) {
            if (s.pending_events.size() >= kMaxPendingEvents) {
                note(s.problems, std::format("more than {} pending events; the rest is dropped", kMaxPendingEvents));
                break;
            }
            std::string problem;
            if (std::optional<sim::HookEvent> e = event_from_json(item, problem)) {
                s.pending_events.push_back(std::move(*e));
            } else {
                note(s.problems, std::move(problem));
            }
        }
    }
    if (const Json* v = root.find("rules_hash"); v != nullptr && v->kind() == Json::Kind::string) {
        s.rules_hash = v->as_string();
    }
    for (std::size_t i = 0; i < root.keys().size(); ++i) {
        const std::string& key = root.keys()[i];
        if (std::ranges::find(kKnownKeys, key) == kKnownKeys.end()) {
            if (s.unknown.keys().size() >= kMaxUnknownKeys) {
                note(s.problems, std::format("more than {} unknown keys; the rest is dropped", kMaxUnknownKeys));
                break;
            }
            s.unknown.set(key, root.items()[i]);
        }
    }
    return s;
}

std::string Sidecar::to_json_text() const {
    Json root = Json::object();
    root.set("format", Json::string("openA4-save"));
    root.set("version", Json::number(version));
    root.set("release", Json::string(release));
    root.set("vanilla", Json::boolean(vanilla));
    if (remake_only) {
        root.set("remake_only", Json::boolean(true));
    }
    root.set("options", options);
    if (!rules_hash.empty()) {
        root.set("rules_hash", Json::string(rules_hash));
    }
    Json list = Json::array();
    for (const SidecarMod& m : mods) {
        list.push_back(m.to_json());
    }
    root.set("mods", std::move(list));
    if (!pending_events.empty()) {
        Json events = Json::array();
        for (const sim::HookEvent& e : pending_events) {
            events.push_back(event_to_json(e));
        }
        root.set("pending_events", std::move(events));
    }
    for (std::size_t i = 0; i < unknown.keys().size(); ++i) {
        root.set(unknown.keys()[i], unknown.items()[i]);
    }
    return root.dump();
}

std::string_view to_string(ModChange change) noexcept {
    switch (change) {
        case ModChange::missing:
            return "missing";
        case ModChange::version:
            return "other version";
        case ModChange::package:
            return "changed files";
    }
    return "?";
}

std::string ModDifference::to_string() const {
    if (change == ModChange::missing) {
        return std::format("{}: missing (saved with {})", id, saved);
    }
    return std::format("{}: {} (saved {}, installed {})", id, save::to_string(change), saved, installed);
}

ModComparison compare_mods(std::span<const SidecarMod> saved, std::span<const SidecarMod> installed) {
    ModComparison out;
    for (const SidecarMod& s : saved) {
        const auto it = std::ranges::find(installed, s.id, &SidecarMod::id);
        if (it == installed.end()) {
            out.differences.push_back({.change = ModChange::missing, .id = s.id, .saved = s.version, .installed = {}});
        } else if (it->version != s.version) {
            out.differences.push_back(
                {.change = ModChange::version, .id = s.id, .saved = s.version, .installed = it->version});
        } else if (!s.package.empty() && it->package != s.package) {
            out.differences.push_back(
                {.change = ModChange::package, .id = s.id, .saved = s.package, .installed = it->package});
        }
    }
    for (const SidecarMod& i : installed) {
        if (std::ranges::find(saved, i.id, &SidecarMod::id) == saved.end()) {
            out.not_in_save.push_back(i.id);
        }
    }
    return out;
}

namespace {
constexpr std::string_view kRetiredCashCap = "tweak.higher_cash_cap";
}  // namespace

Json options_to_json(const sim::RuleOptions& options) {
    Json out = Json::object();
    for (const std::string& entry : sim::active_options(options)) {
        const auto eq = entry.find('=');
        if (eq == std::string::npos) {
            out.set(entry, Json::boolean(true));
        } else {
            const sim::OptionInfo* info = sim::find_option(std::string_view(entry).substr(0, eq));
            out.set(entry.substr(0, eq), Json::number(info != nullptr ? sim::option_number(options, *info) : 0));
        }
    }
    return out;
}

bool options_had_retired_cash_cap(const Json& json) {
    const Json* v = json.is_object() ? json.find(kRetiredCashCap) : nullptr;
    return v != nullptr && v->kind() == Json::Kind::boolean && v->as_bool();
}

sim::RuleOptions options_from_json(const Json& json, std::vector<std::string>* problems) {
    sim::RuleOptions options;
    const auto problem = [problems](std::string text) {
        OA4_LOG_WARN("save", "OPENA4.JSON options: {}", text);
        if (problems != nullptr) {
            problems->push_back(std::move(text));
        }
    };
    if (!json.is_object()) {
        if (json.kind() != Json::Kind::null) {
            problem("\"options\" is not an object; no rule options are used");
        }
        return options;
    }
    for (std::size_t i = 0; i < json.keys().size(); ++i) {
        std::string id = json.keys()[i];
        const Json& value = json.items()[i];
        if (id == "bank_always_open" || id == "no_tax") {
            id = "tweak." + id;  // version-1 names
        }
        if (id == "tweak.cash_floor" || id == "tweak.cash_floor.amount") {
            // Retired (issue #137, replaced by tweak.start_capital): the game loads without it.
            OA4_LOG_INFO("save", "OPENA4.JSON options: the retired rule option '{}' is dropped", id);
            continue;
        }
        if (id == kRetiredCashCap) {
            // Retired (issue #213): the session turns on tweak.cash_64bit when the saved money needs it.
            OA4_LOG_DEBUG("save", "OPENA4.JSON options: the retired rule option '{}' is not read", id);
            continue;
        }
        const sim::OptionInfo* info = sim::find_option(id);
        if (info == nullptr) {
            problem(std::format("unknown rule option '{}' (written by a newer release?) is ignored", id));
            continue;
        }
        std::string error;
        if (info->is_switch()) {
            if (value.kind() != Json::Kind::boolean) {
                problem(std::format("rule option '{}' must be true or false; ignored", id));
            } else if (!sim::set_option(options, id, value.as_bool(), &error)) {
                problem(error);
            }
        } else if (value.kind() != Json::Kind::number) {
            problem(std::format("rule option '{}' must be a number; ignored", id));
        } else if (!sim::set_option_number(options, id, value.as_int(info->min - 1LL), &error)) {
            problem(error);
        }
    }
    return options;
}

namespace {

constexpr std::int64_t kWideBound = 2 * sim::kCashMax64;  // aktiva and capital: cash plus the i32 asset values

Json wide_array(std::span<const std::int64_t> values) {
    Json out = Json::array();
    for (const std::int64_t v : values) {
        out.push_back(Json::number(v));
    }
    return out;
}

// One wide value: taken when json is an integer and AV.DAT (ield, as decoded) holds its clamp.
class Money64Reader {
public:
    explicit Money64Reader(std::vector<std::string>* problems) : problems_(problems) {}

    void value(const Json* json, std::string_view name, std::int64_t bound, std::int64_t& field) {
        if (json == nullptr) {
            return;
        }
        if (json->kind() != Json::Kind::number) {
            problem(std::format("money64.{} is not a number; AV.DAT's value is kept", name));
            return;
        }
        const std::int64_t v = std::clamp(json->as_int(0), -bound, bound);
        if (sim::clamp_i32(v) != field) {
            // The original (or a tool) wrote another value since: the sidecar is stale for this field.
            OA4_LOG_INFO("save", "OPENA4.JSON money64.{} = {} does not match AV.DAT ({}); AV.DAT's value is kept", name,
                         v, field);
            return;
        }
        field = v;
        ++taken_;
    }

    void array(const Json* json, std::string_view name, std::int64_t bound, std::span<std::int64_t> fields) {
        if (json == nullptr) {
            return;
        }
        if (!json->is_array() || json->items().size() != fields.size()) {
            problem(
                std::format("money64.{} is not an array of {} numbers; AV.DAT's values are kept", name, fields.size()));
            return;
        }
        for (std::size_t i = 0; i < fields.size(); ++i) {
            value(&json->items()[i], std::format("{}[{}]", name, i), bound, fields[i]);
        }
    }

    [[nodiscard]] std::size_t taken() const noexcept { return taken_; }

    void problem(std::string text) {
        OA4_LOG_WARN("save", "OPENA4.JSON: {}", text);
        if (problems_ != nullptr) {
            problems_->push_back(std::move(text));
        }
    }

private:
    std::vector<std::string>* problems_;
    std::size_t taken_ = 0;
};

}  // namespace

Json money64_to_json(const sim::GameState& s) {
    if (s.money_fits_i32()) {
        return {};
    }
    Json out = Json::object();
    out.set("cash", Json::number(s.cash));
    out.set("min_cash", Json::number(s.min_cash));
    Json hist = Json::array();
    for (const auto& row : s.cash_hist) {
        hist.push_back(wide_array(row));
    }
    out.set("cash_hist", std::move(hist));
    out.set("aktiva", wide_array(s.aktiva));
    out.set("capital", wide_array(s.capital));
    out.set("profit", Json::number(s.profit));
    return out;
}

Json freight_stops_to_json(const sim::transport::FreightStops& f) {
    if (f.empty()) {
        return {};
    }
    Json stops = Json::array();
    for (std::size_t slot = 0; slot < f.blocked.size(); ++slot) {
        for (std::size_t st = 0; st < f.blocked[slot].size(); ++st) {
            if (f.blocked[slot][st] != 0) {
                Json e = Json::array();
                e.push_back(Json::number(static_cast<std::int64_t>(slot)));
                e.push_back(Json::number(static_cast<std::int64_t>(st)));
                e.push_back(Json::number(f.blocked[slot][st]));
                stops.push_back(std::move(e));
            }
        }
    }
    Json origins = Json::array();
    for (std::size_t slot = 0; slot < f.origin.size(); ++slot) {
        if (f.origin[slot].set) {
            Json e = Json::array();
            e.push_back(Json::number(static_cast<std::int64_t>(slot)));
            e.push_back(Json::number(f.origin[slot].x));
            e.push_back(Json::number(f.origin[slot].y));
            origins.push_back(std::move(e));
        }
    }
    Json out = Json::object();
    out.set("stops", std::move(stops));
    out.set("origins", std::move(origins));
    return out;
}

std::size_t apply_freight_stops(const Json& json, sim::transport::FreightStops& f, std::vector<std::string>* problems) {
    namespace tr = sim::transport;
    const auto problem = [problems](std::string text) {
        OA4_LOG_WARN("save", "OPENA4.JSON freight_stops: {}", text);
        if (problems != nullptr) {
            problems->push_back(std::move(text));
        }
    };
    f = {};
    if (!json.is_object()) {
        if (json.kind() != Json::Kind::null) {
            problem("not an object; ignored");
        }
        return 0;
    }
    // Three integers each in 0..hi[i]; nullopt for anything else.
    const auto triple = [](const Json& e,
                           std::array<std::int64_t, 3> hi) -> std::optional<std::array<std::int64_t, 3>> {
        if (!e.is_array() || e.items().size() != 3) {
            return std::nullopt;
        }
        std::array<std::int64_t, 3> v{};
        for (std::size_t i = 0; i < 3; ++i) {
            const Json& n = e.items()[i];
            if (n.kind() != Json::Kind::number) {
                return std::nullopt;
            }
            v[i] = n.as_int(-1);
            if (v[i] < 0 || v[i] > hi[i]) {
                return std::nullopt;
            }
        }
        return v;
    };
    std::size_t taken = 0;
    constexpr std::int64_t kLastTrain = tr::kFirstBusSlot - 1;
    if (const Json* stops = json.find("stops"); stops != nullptr && stops->is_array()) {
        for (const Json& e : stops->items()) {
            const auto v =
                triple(e, {kLastTrain, static_cast<std::int64_t>(tr::kStationCount) - 1, tr::FreightStops::kMask});
            if (!v) {
                problem(std::format("stop entry {} is not [train slot 0..29, station 0..59, bits 0..3]; skipped",
                                    excerpt(e)));
                continue;
            }
            f.blocked[static_cast<std::size_t>((*v)[0])][static_cast<std::size_t>((*v)[1])] =
                static_cast<std::uint8_t>((*v)[2]);
            ++taken;
        }
    }
    if (const Json* origins = json.find("origins"); origins != nullptr && origins->is_array()) {
        for (const Json& e : origins->items()) {
            const auto v = triple(e, {kLastTrain, 127, 127});
            if (!v) {
                problem(
                    std::format("origin entry {} is not [train slot 0..29, x 0..127, y 0..127]; skipped", excerpt(e)));
                continue;
            }
            f.origin[static_cast<std::size_t>((*v)[0])] = {
                .x = static_cast<std::uint8_t>((*v)[1]), .y = static_cast<std::uint8_t>((*v)[2]), .set = true};
            ++taken;
        }
    }
    OA4_LOG_DEBUG("save", "OPENA4.JSON freight_stops: {} entries taken", taken);
    return taken;
}

std::size_t apply_money64(const Json& json, sim::GameState& s, std::vector<std::string>* problems) {
    Money64Reader r(problems);
    if (!json.is_object()) {
        if (json.kind() != Json::Kind::null) {
            r.problem("money64 is not an object; ignored");
        }
        return 0;
    }
    r.value(json.find("cash"), "cash", sim::kCashMax64, s.cash);
    r.value(json.find("min_cash"), "min_cash", sim::kCashMax64, s.min_cash);
    if (const Json* hist = json.find("cash_hist")) {
        if (!hist->is_array() || hist->items().size() != s.cash_hist.size()) {
            r.problem(std::format("money64.cash_hist is not an array of {} arrays; AV.DAT's values are kept",
                                  s.cash_hist.size()));
        } else {
            for (std::size_t p = 0; p < s.cash_hist.size(); ++p) {
                r.array(&hist->items()[p], std::format("cash_hist[{}]", p), sim::kCashMax64, s.cash_hist[p]);
            }
        }
    }
    r.array(json.find("aktiva"), "aktiva", kWideBound, s.aktiva);
    r.array(json.find("capital"), "capital", kWideBound, s.capital);
    r.value(json.find("profit"), "profit", kWideBound, s.profit);
    OA4_LOG_DEBUG("save", "OPENA4.JSON money64: {} value(s) taken, cash {}", r.taken(), s.cash);
    return r.taken();
}

namespace {

// The words of a ship record (count_limits "ships") and of a plane record ("planes"), in their AV order.
std::array<std::int16_t*, 10> ship_words(sim::ShipRecord& r) {
    return {&r.active, &r.dock.x, &r.dock.y, &r.dir, &r.entry.x, &r.entry.y, &r.in_dir, &r.edge.x, &r.edge.y, &r.cargo};
}

std::array<std::int16_t*, 24> plane_words(sim::PlaneRecord& r) {
    return {&r.active,    &r.dir,       &r.phase,     &r.counter,     &r.pos.x,    &r.pos.y,
            &r.pos.level, &r.prev.x,    &r.prev.y,    &r.prev.level,  &r.home_x,   &r.home_y,
            &r.ground,    &r.entry.x,   &r.entry.y,   &r.entry.level, &r.approach, &r.liftoff_x,
            &r.liftoff_y, &r.descent_x, &r.descent_y, &r.steps,       &r.spare[0], &r.spare[1]};
}

template <typename Record, typename Words>
Json records_json(const std::vector<Record>& records, std::size_t from, Words words) {
    Json out = Json::array();
    for (std::size_t i = from; i < records.size(); ++i) {
        Record r = records[i];
        Json e = Json::array();
        for (const std::int16_t* w : words(r)) {
            e.push_back(Json::number(*w));
        }
        out.push_back(std::move(e));
    }
    return out;
}

// One record from an array of i16 numbers; false for anything else.
template <typename Record, typename Words>
bool record_from_json(const Json& e, Record& r, Words words) {
    auto w = words(r);
    if (!e.is_array() || e.items().size() != w.size()) {
        return false;
    }
    for (std::size_t k = 0; k < w.size(); ++k) {
        const Json& n = e.items()[k];
        if (n.kind() != Json::Kind::number) {
            return false;
        }
        const std::int64_t v = n.as_int(std::numeric_limits<std::int64_t>::min());
        if (v < std::numeric_limits<std::int16_t>::min() || v > std::numeric_limits<std::int16_t>::max()) {
            return false;
        }
        *w[k] = static_cast<std::int16_t>(v);
    }
    return true;
}

}  // namespace

Json count_limits_to_json(const sim::GameState& s) {
    const bool ships = s.ships.records.size() > sim::kShipRecords;
    const bool current = std::cmp_greater_equal(s.ships.current, sim::kShipRecords);
    const bool planes = s.planes.records.size() > sim::kPlaneRecords;
    if (!ships && !current && !planes) {
        return {};
    }
    Json out = Json::object();
    if (ships) {
        out.set("ships", records_json(s.ships.records, sim::kShipRecords, ship_words));
    }
    if (current) {
        out.set("ship_current", Json::number(s.ships.current));
    }
    if (planes) {
        out.set("planes", records_json(s.planes.records, sim::kPlaneRecords, plane_words));
    }
    return out;
}

std::size_t apply_count_limits(const Json& json, std::uint16_t av_ports, std::uint16_t av_airport, sim::GameState& s,
                               std::vector<std::string>* problems) {
    const auto problem = [problems](std::string text) {
        OA4_LOG_WARN("save", "OPENA4.JSON count_limits: {}", text);
        if (problems != nullptr) {
            problems->push_back(std::move(text));
        }
    };
    if (!json.is_object()) {
        if (json.kind() != Json::Kind::null) {
            problem("not an object; ignored");
        }
        return 0;
    }
    std::size_t taken = 0;
    if (const Json* ships = json.find("ships"); ships != nullptr) {
        if (av_ports <= sim::kShipRecords) {
            // The original (or a tool) removed ports since: its five records are the whole story.
            OA4_LOG_INFO("save",
                         "OPENA4.JSON count_limits: AV.DAT counts {} ports; the further ship records are "
                         "not taken",
                         av_ports);
        } else if (!ships->is_array()) {
            problem("\"ships\" is not an array; ignored");
        } else {
            for (const Json& e : ships->items()) {
                sim::ShipRecord r;
                if (s.ships.records.size() >= sim::kMaxShipRecords || !record_from_json(e, r, ship_words)) {
                    problem(std::format("ship record {} is not 10 i16 numbers (or too many); skipped", excerpt(e)));
                    continue;
                }
                s.ships.records.push_back(r);
                ++taken;
            }
        }
    }
    if (const Json* cur = json.find("ship_current"); cur != nullptr) {
        const std::int64_t v = cur->kind() == Json::Kind::number ? cur->as_int(-1) : -1;
        if (s.ships.current != static_cast<std::int16_t>(sim::kShipRecords - 1)) {
            OA4_LOG_INFO("save", "OPENA4.JSON count_limits: ship_current {} is stale (AV.DAT says {})", v,
                         s.ships.current);
        } else if (v < static_cast<std::int64_t>(sim::kShipRecords) ||
                   v >= static_cast<std::int64_t>(s.ships.records.size())) {
            problem(std::format("ship_current {} is not one of the further records; AV.DAT's value is kept", v));
        } else {
            s.ships.current = static_cast<std::int16_t>(v);
        }
    }
    if (const Json* planes = json.find("planes"); planes != nullptr) {
        if (av_airport == 0) {
            OA4_LOG_INFO("save", "OPENA4.JSON count_limits: no airport in AV.DAT; the further planes are not taken");
        } else if (!planes->is_array() || planes->items().size() % 2 != 0) {
            problem("\"planes\" is not an array of plane pairs; ignored");
        } else {
            for (std::size_t i = 0; i + 1 < planes->items().size(); i += 2) {
                std::array<sim::PlaneRecord, 2> pair{};
                if (s.planes.records.size() + 2 > sim::kMaxPlaneRecords ||
                    !record_from_json(planes->items()[i], pair[0], plane_words) ||
                    !record_from_json(planes->items()[i + 1], pair[1], plane_words)) {
                    problem(std::format("plane pair {} is not two records of 24 i16 numbers (or too many); skipped",
                                        i / 2));
                    continue;
                }
                s.planes.records.insert(s.planes.records.end(), pair.begin(), pair.end());
                taken += 2;
            }
        }
    }
    OA4_LOG_DEBUG("save", "OPENA4.JSON count_limits: {} record(s) taken, {} ship / {} plane records", taken,
                  s.ships.records.size(), s.planes.records.size());
    return taken;
}

Json extra_buses_to_json(const sim::transport::Network& net) {
    namespace tr = sim::transport;
    const auto num = [](std::size_t v) { return Json::number(static_cast<std::int64_t>(v)); };
    Json vehicles = Json::array();
    for (unsigned slot = tr::kFirstExtraBusSlot; slot < tr::kAllSlots; ++slot) {
        const tr::Vehicle& v = net.vehicles[slot];
        if (v.model == 0) {
            continue;
        }
        Json bytes = Json::array();
        for (const std::uint8_t b : v.to_bytes()) {
            bytes.push_back(Json::number(b));
        }
        Json e = Json::array();
        e.push_back(num(slot));
        e.push_back(std::move(bytes));
        vehicles.push_back(std::move(e));
    }
    const tr::ExtraBuses& x = net.extra_buses;
    const tr::ExtraBuses fresh{};
    Json stops = Json::array();
    for (std::size_t st = 0; st < tr::kBusStopCount; ++st) {
        for (std::size_t k = 0; k < tr::kExtraBusSlots; ++k) {
            if (x.turn[st][k] != fresh.turn[st][k] || x.pm[st][k] != fresh.pm[st][k] ||
                x.nibble[st][k] != fresh.nibble[st][k]) {
                Json e = Json::array();
                e.push_back(num(st));
                e.push_back(num(tr::kFirstExtraBusSlot + k));
                e.push_back(Json::number(x.turn[st][k]));
                e.push_back(Json::number(x.pm[st][k]));
                e.push_back(Json::number(x.nibble[st][k]));
                stops.push_back(std::move(e));
            }
        }
    }
    Json junctions = Json::array();
    for (std::size_t j = 0; j < tr::kPbRecords; ++j) {
        for (std::size_t k = 0; k < tr::kExtraBusSlots; ++k) {
            if (x.pb[j][k] != 0) {
                Json e = Json::array();
                e.push_back(num(j));
                e.push_back(num(tr::kFirstExtraBusSlot + k));
                e.push_back(Json::number(x.pb[j][k]));
                junctions.push_back(std::move(e));
            }
        }
    }
    if (vehicles.items().empty() && stops.items().empty() && junctions.items().empty() && x.diagram_vehicle == 0) {
        return {};
    }
    Json out = Json::object();
    out.set("vehicles", std::move(vehicles));
    out.set("stops", std::move(stops));
    out.set("junctions", std::move(junctions));
    if (x.diagram_vehicle != 0) {
        out.set("diagram_vehicle", num(x.diagram_vehicle));
    }
    return out;
}

std::size_t apply_extra_buses(const Json& json, sim::transport::Network& net, std::vector<std::string>* problems) {
    namespace tr = sim::transport;
    const auto problem = [problems](std::string text) {
        OA4_LOG_WARN("save", "OPENA4.JSON extra_buses: {}", text);
        if (problems != nullptr) {
            problems->push_back(std::move(text));
        }
    };
    if (!json.is_object()) {
        if (json.kind() != Json::Kind::null) {
            problem("not an object; ignored");
        }
        return 0;
    }
    // An integer in lo..hi; nullopt for anything else.
    const auto int_in = [](const Json& n, std::int64_t lo, std::int64_t hi) -> std::optional<std::int64_t> {
        if (n.kind() != Json::Kind::number) {
            return std::nullopt;
        }
        const std::int64_t v = n.as_int(std::numeric_limits<std::int64_t>::min());
        return v < lo || v > hi ? std::nullopt : std::optional<std::int64_t>{v};
    };
    // An array of `hi.size()` integers, each in lo[i]..hi[i].
    const auto ints = [&int_in](const Json& e, std::span<const std::int64_t> lo,
                                std::span<const std::int64_t> hi) -> std::optional<std::vector<std::int64_t>> {
        if (!e.is_array() || e.items().size() != hi.size()) {
            return std::nullopt;
        }
        std::vector<std::int64_t> out;
        for (std::size_t i = 0; i < hi.size(); ++i) {
            const auto v = int_in(e.items()[i], lo[i], hi[i]);
            if (!v) {
                return std::nullopt;
            }
            out.push_back(*v);
        }
        return out;
    };
    constexpr auto kFirst = static_cast<std::int64_t>(tr::kFirstExtraBusSlot);
    constexpr auto kLast = static_cast<std::int64_t>(tr::kAllSlots) - 1;
    std::size_t taken = 0;
    if (const Json* vehicles = json.find("vehicles"); vehicles != nullptr && vehicles->is_array()) {
        for (const Json& e : vehicles->items()) {
            const std::optional<std::int64_t> slot =
                e.is_array() && e.items().size() == 2 ? int_in(e.items()[0], kFirst, kLast) : std::nullopt;
            const Json* bytes = slot ? &e.items()[1] : nullptr;
            std::array<std::uint8_t, tr::kVehicleBytes> rec{};
            bool ok = bytes != nullptr && bytes->is_array() && bytes->items().size() == rec.size();
            for (std::size_t i = 0; ok && i < rec.size(); ++i) {
                const auto b = int_in(bytes->items()[i], 0, 255);
                ok = b.has_value();
                rec[i] = ok ? static_cast<std::uint8_t>(*b) : 0;
            }
            if (!ok || rec[1] < 43 || rec[1] > 52) {
                problem(
                    std::format("vehicle {} is not [slot 52..61, [64 bytes of a bus record]]; skipped", excerpt(e)));
                continue;
            }
            net.vehicles[static_cast<std::size_t>(*slot)] = tr::Vehicle::from_bytes(rec);
            ++taken;
        }
    }
    if (const Json* stops = json.find("stops"); stops != nullptr && stops->is_array()) {
        constexpr std::array<std::int64_t, 5> lo{0, kFirst, 0, 0, 0};
        constexpr std::array<std::int64_t, 5> hi{static_cast<std::int64_t>(tr::kBusStopCount) - 1, kLast, 1, 1, 15};
        for (const Json& e : stops->items()) {
            const auto v = ints(e, lo, hi);
            if (!v || !net.bus_stops.active(static_cast<std::size_t>((*v)[0]))) {
                problem(std::format("stop entry {} is not [bus stop in use, slot 52..61, turn, pm, nibble]; skipped",
                                    excerpt(e)));
                continue;
            }
            const auto st = static_cast<std::size_t>((*v)[0]);
            const auto k = static_cast<std::size_t>((*v)[1] - kFirst);
            net.extra_buses.turn[st][k] = static_cast<std::uint8_t>((*v)[2]);
            net.extra_buses.pm[st][k] = static_cast<std::uint8_t>((*v)[3]);
            net.extra_buses.nibble[st][k] = static_cast<std::uint8_t>((*v)[4]);
            ++taken;
        }
    }
    if (const Json* junctions = json.find("junctions"); junctions != nullptr && junctions->is_array()) {
        constexpr std::array<std::int64_t, 3> lo{0, kFirst, 0};
        constexpr std::array<std::int64_t, 3> hi{static_cast<std::int64_t>(tr::kPbRecords) - 1, kLast, 255};
        for (const Json& e : junctions->items()) {
            const auto v = ints(e, lo, hi);
            if (!v || net.pb[static_cast<std::size_t>((*v)[0]) * tr::kPbBytes] == 0) {
                problem(
                    std::format("junction entry {} is not [PB record in use, slot 52..61, byte]; skipped", excerpt(e)));
                continue;
            }
            net.extra_buses.pb[static_cast<std::size_t>((*v)[0])][static_cast<std::size_t>((*v)[1] - kFirst)] =
                static_cast<std::uint8_t>((*v)[2]);
            ++taken;
        }
    }
    if (const Json* dv = json.find("diagram_vehicle"); dv != nullptr) {
        if (const auto slot = int_in(*dv, kFirst, kLast)) {
            net.extra_buses.diagram_vehicle = static_cast<std::uint8_t>(*slot);
            ++taken;
        } else {
            problem(std::format("diagram_vehicle {} is not a slot 52..61; ignored", excerpt(*dv)));
        }
    }
    OA4_LOG_DEBUG("save", "OPENA4.JSON extra_buses: {} entries taken", taken);
    return taken;
}

}  // namespace oa4::save

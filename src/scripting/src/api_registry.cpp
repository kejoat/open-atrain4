#include <algorithm>
#include <array>
#include <format>
#include <string>

#include "oa4/scripting/api.hpp"
#include "oa4/sim/commands/command.hpp"
#include "oa4/sim/mod_hooks.hpp"

namespace oa4::scripting {

namespace {

constexpr ApiEntry fn(std::string_view name, std::uint8_t contexts, std::string_view signature,
                      std::string_view summary) {
    return {.name = name,
            .kind = ApiKind::function,
            .contexts = contexts,
            .signature = signature,
            .summary = summary,
            .since = 0};
}
constexpr ApiEntry value(std::string_view name, std::uint8_t contexts, std::string_view signature,
                         std::string_view summary) {
    return {.name = name,
            .kind = ApiKind::value,
            .contexts = contexts,
            .signature = signature,
            .summary = summary,
            .since = 0};
}
constexpr ApiEntry hook(std::string_view name, std::uint8_t contexts, std::string_view signature,
                        std::string_view summary) {
    return {.name = name,
            .kind = ApiKind::hook,
            .contexts = contexts,
            .signature = signature,
            .summary = summary,
            .since = 0};
}

// Order = order in the reference. Every function and value here must be bound, and nothing else (test).
constexpr std::array kRegistry{
    // --- version, registration, mod info ---
    value("oa4.API_MAJOR", kInBoth, "oa4.API_MAJOR -> integer", "Major version of the Lua API (1)."),
    value("oa4.API_REVISION", kInBoth, "oa4.API_REVISION -> integer",
          "Revision of the Lua API this OpenA4 provides; grows with every addition."),
    fn("oa4.on", kInBoth, "oa4.on(hook, fn)",
       "Registers an event handler `fn(ev)` (sim hooks, `game.*`, mod events `<mod_id>.<name>`; ui: `ui.*`). Only "
       "while the main script runs."),
    fn("oa4.filter", kInSim, "oa4.filter(hook, fn)",
       "Registers a filter `fn(value, ctx) -> value` for a filter hook. Only while the main script runs. Filters "
       "are pure: no effects, no random draws, no storage writes."),
    value("oa4.mod.id", kInBoth, "oa4.mod.id -> string", "The mod's id from mod.json."),
    value("oa4.mod.version", kInBoth, "oa4.mod.version -> string", "The mod's version from mod.json."),
    value("oa4.mod.settings", kInBoth, "oa4.mod.settings -> table",
          "The mod's settings by id (boolean, integer or the choice's string), with the player's values."),
    fn("oa4.text", kInBoth, "oa4.text(key, ...) -> string",
       "The mod's own text `key` (texts/<lang>.json, member \"mod\") in the menu language, English as fallback; "
       "`%1`..`%9` are replaced by the arguments. A missing key gives `[key]` and one warning."),
    fn("oa4.log.trace", kInBoth, "oa4.log.trace(...)",
       "Writes the arguments to the game log (TRACE), tagged with the mod id."),
    fn("oa4.log.debug", kInBoth, "oa4.log.debug(...)", "Same at DEBUG."),
    fn("oa4.log.info", kInBoth, "oa4.log.info(...)", "Same at INFO (like `print`)."),
    fn("oa4.log.warn", kInBoth, "oa4.log.warn(...)", "Same at WARN."),
    fn("oa4.log.error", kInBoth, "oa4.log.error(...)", "Same at ERROR (does not count as a script error)."),
    // --- read API (design 6.2) ---
    fn("oa4.date", kInBoth, "oa4.date() -> {year, month, day, hour, weekday, season, day_type}",
       "The game date; weekday 0 = Monday, season 0..3, day_type 0 working day, 1 Sunday, 2 holiday, 4 New Year, "
       "6 Saturday."),
    fn("oa4.cash", kInBoth, "oa4.cash() -> integer", "Cash in units of 10 DM."),
    fn("oa4.loans", kInBoth, "oa4.loans() -> {{slot, amount, rate, due_year, due_month, due_day}, ...}",
       "The taken loans (slot 0..2)."),
    fn("oa4.accounts", kInBoth, "oa4.accounts(period, category [, age]) -> {income, expense}",
       "Income and expense of `\"trains\"`, `\"buses\"` or `\"subsidiaries\"` for the `\"day\"`, `\"month\"` or "
       "`\"year\"` (fiscal year); age 0 = running period, 1..11 = previous ones."),
    fn("oa4.rules.get", kInBoth, "oa4.rules.get(key) -> integer",
       "The effective value of a rule key (rules.md), mod patches included. Error for an unknown key."),
    fn("oa4.options.get", kInBoth, "oa4.options.get(id) -> boolean or integer",
       "A rule option of the running game (`fix.*`, `tweak.*`): switches as booleans, parameters as integers."),
    fn("oa4.stations", kInBoth,
       "oa4.stations() -> {{index, x, y, level, size, growth, passengers, revenue, freight}, ...}",
       "The train stations in use (index 0..59); empty without a transport model."),
    fn("oa4.bus_stops", kInBoth, "oa4.bus_stops() -> {{index, x, y, level, size, growth, ...}, ...}",
       "The bus stops in use (index 0..39), same fields as stations."),
    fn("oa4.vehicles", kInBoth, "oa4.vehicles() -> {{slot, model, cars, on_map, x, y, load, station}, ...}",
       "The bought vehicles (slots 0..29 trains, 30..49 and 52..61 buses); x, y = head car."),
    fn("oa4.cell", kInBoth, "oa4.cell(x, y) -> {ground_level, height, landclass, track}",
       "One map cell (0..127); error without a map."),
    fn("oa4.stocks", kInBoth, "oa4.stocks() -> {{company, price, last_price, held}, ...}",
       "The stock market: price now and last Saturday, shares held."),
    fn("oa4.economy.status", kInBoth, "oa4.economy.status() -> {index, phase, bank_rate, bank_closed, surcharge}",
       "The economy index and phase and the bank's state."),
    fn("oa4.subsidiaries", kInBoth, "oa4.subsidiaries() -> {{category, index, x, y, counter, last}, ...}",
       "The subsidiaries; empty without a city model."),
    // --- sim state ---
    value("oa4.storage", kInSim, "oa4.storage -> table",
          "The mod's saved data, kept with the game: booleans, integers, strings and tables only (scripting.md)."),
    fn("oa4.random", kInSim, "oa4.random(lo, hi) -> integer / oa4.random(n) -> integer",
       "Uniform integer in [lo, hi] (or 1..n) from the mod's own generator, saved with the game. Event handlers and "
       "game.init only."),
    // --- effects (design 6.3; event handlers only, one transaction per handler) ---
    fn("oa4.economy.book", kInSim, "oa4.economy.book(category, kind, amount)",
       "Books `amount` (0..999,999,999) as `\"income\"` or `\"expense\"` of a category, through the game's booking "
       "rules."),
    fn("oa4.economy.set_index", kInSim, "oa4.economy.set_index(value)",
       "Sets the economy index, clamped to the game's range."),
    fn("oa4.bank.set_closed", kInSim, "oa4.bank.set_closed(closed)", "Opens or closes the bank (the news-event flag)."),
    fn("oa4.messages.show", kInSim, "oa4.messages.show(key, ...)",
       "Shows the mod's text `key` in a message box after the tick; up to 4 integers for `%1`..`%4`."),
    fn("oa4.news.fire", kInSim, "oa4.news.fire(id)",
       "Fires news `id` (1..149) through the game's news handler, including its variant draw."),
    fn("oa4.city.add_growth_budget", kInSim, "oa4.city.add_growth_budget(site, amount)",
       "Adds -30,000..30,000 to the growth budget of growth site 0..99 (stations 0..59, bus stops 60..99)."),
    fn("oa4.events.emit", kInSim, "oa4.events.emit(name, ...)",
       "Publishes the mod event `<mod_id>.<name>` with up to 4 integers (`ev.data`), dispatched in the same flush."),
    // --- ui context (design 6.4) ---
    fn("oa4.ui.message", kInUi, "oa4.ui.message(key, ...)",
       "Shows the mod's text `key` (arguments for `%1`..`%9`) in a message box."),
    fn("oa4.ui.extras_entry", kInUi, "oa4.ui.extras_entry(key, fn) -> id",
       "Adds an entry with the text `key` to the mod's page in the Extras menu (System > Mods, EXTRAS, in a running "
       "game); `fn()` runs when it is chosen."),
    fn("oa4.ui.dialog", kInUi,
       "oa4.ui.dialog{title, text, fields = {{id, label, value, min, max}, ...}, buttons = {{id, label}, ...}, "
       "on_close} -> id",
       "Opens a simple dialog in the game's style (labels are text keys, at most 8 number fields and 4 buttons); "
       "`on_close(button, values)` gets the button id and the field values by id (Esc: the button `cancel`, else "
       "the last one; no buttons: one `ok`)."),
    fn("oa4.commands.<name>", kInUi, "oa4.commands.<name>{field = value, ...}",
       "Issues a player command, exactly like a click (see *Player commands*); it runs at the start of the next "
       "tick and is recorded for replays."),
    // --- lifecycle and ui hooks ---
    hook("game.init", kInSim, "fn(ctx)",
         "New game, after set-up and before the first tick (also when the mod is new to a loaded save): fill "
         "`oa4.storage`. Random draws allowed, no effects."),
    hook("game.migrate", kInSim, "fn(ctx, from_version, storage) -> storage",
         "Loading a save written by another version of the mod: return the converted storage table."),
    hook("game.load", kInSim, "fn(ctx)",
         "After a save is loaded and `oa4.storage` restored: rebuild caches. Must not change storage (undone)."),
    hook("game.save", kInSim, "fn(ctx)", "Before the game is saved: last chance to update `oa4.storage`."),
    hook("ui.screen_opened", kInUi, "fn(ev)", "A screen opened: `ev.name`."),
    hook("ui.window_opened", kInUi, "fn(ev)", "A window opened: `ev.name`, `ev.id`."),
    hook("ui.message_shown", kInUi, "fn(ev)", "A message box was shown: `ev.name` (file), `ev.id` (text id)."),
};

std::string_view contexts_text(std::uint8_t c) {
    return c == kInBoth ? "sim, ui" : (c == kInSim ? "sim" : "ui");
}

std::string args_text(const sim::HookInfo& info) {
    std::string out;
    for (const std::string_view a : info.args) {
        if (!a.empty()) {
            out += std::format("{}`{}`", out.empty() ? "" : ", ", a);
        }
    }
    return out.empty() ? "-" : out;
}

}  // namespace

std::span<const ApiEntry> api_registry() noexcept {
    return kRegistry;
}

const ApiEntry* find_api(std::string_view name) noexcept {
    const auto found = std::ranges::find(kRegistry, name, &ApiEntry::name);
    return found == kRegistry.end() ? nullptr : &*found;
}

std::span<const Deprecation> api_deprecations() noexcept {
    return {};
}

ApiConfig default_api() noexcept {
    return {.revision = kApiRevision, .deprecations = api_deprecations()};
}

std::string api_markdown() {
    std::string md = std::format(
        "# Lua API reference\n\n"
        "<!-- Generated by `openA4-cli mod api --markdown` from the API registry and the hook catalogue: do not "
        "edit. -->\n\n"
        "Lua API **{0}.{1}** (`oa4.API_MAJOR` = {0}, `oa4.API_REVISION` = {1}). A mod declares the API it was "
        "written for in `mod.json` (`\"api\": \"{0}.{1}\"`); OpenA4 loads it when the major version matches and the "
        "revision is not newer than its own. The sandbox rules (libraries, limits, determinism) are in "
        "[scripting.md](scripting.md); a complete example is [example-monthly-subsidy.md](example-monthly-subsidy.md)."
        "\n\n"
        "Contexts: **sim** runs inside the game's tick (deterministic, changes the game only through effects); "
        "**ui** runs between ticks for messages and windows and changes the game only through player commands. "
        "Ids (slots, stations, companies) are the game's own numbers from 0; lists are Lua arrays from 1.\n\n"
        "## Functions and values\n\n"
        "| Name | Context | Since | Usage | What it does |\n|---|---|---|---|---|\n",
        kApiMajor, kApiRevision);
    for (const ApiEntry& e : kRegistry) {
        if (e.kind == ApiKind::hook) {
            continue;
        }
        md += std::format("| `{}` | {} | {}.{} | `{}` | {} |\n", e.name, contexts_text(e.contexts), kApiMajor, e.since,
                          e.signature, e.summary);
    }
    md +=
        "\n## Player commands (ui context)\n\n"
        "`oa4.commands.<name>{field = value, ...}` issues the same command a click does (fields are integers; "
        "missing fields keep the default shown). An unknown command or field is an error; whether the command "
        "succeeds is decided when it runs, with the game's own messages.\n\n"
        "| Command | Fields (default) |\n|---|---|\n";
    for (const std::string_view name : sim::cmd::mod_command_names()) {
        std::string error;
        const auto command = sim::cmd::from_record({.name = std::string(name), .fields = {}}, error);
        std::string fields;
        if (command) {
            for (const auto& [key, v] : sim::cmd::to_record(*command).fields) {
                fields += std::format("{}`{}` ({})", fields.empty() ? "" : ", ", key, v);
            }
        }
        md += std::format("| `{}` | {} |\n", name, fields.empty() ? "-" : fields);
    }
    md +=
        "\n## Hooks\n\n"
        "Hook names are stable; a hook whose meaning changes gets a new name. Filters get the game's value (or the "
        "previous mod's result) and return the value to use; a result outside the range is refused and the "
        "game's value stays. Event handlers run at the end of the tick, before the game-end check, each as one "
        "transaction of effects. The spec column names the place in `docs/spec/` the hook belongs to.\n\n"
        "### Filters (sim, `oa4.filter(hook, function(value, ctx) ... end)`)\n\n"
        "| Hook | `ctx` fields | Result | Spec |\n|---|---|---|---|\n";
    for (const sim::HookInfo& h : sim::hook_catalogue()) {
        if (h.kind != sim::HookKind::filter) {
            continue;
        }
        const std::string result = h.id == sim::HookId::economy_bank_open ? std::string("boolean")
                                                                          : std::format("integer {}..{}", h.min, h.max);
        md += std::format("| `{}` | {} | {} | {} |\n", h.name, args_text(h), result, h.spec);
    }
    md +=
        "\n### Events (sim, `oa4.on(hook, function(ev) ... end)`)\n\n"
        "`ev.hook` is the hook name. Mod events (`<mod_id>.<name>`, see `oa4.events.emit`) carry `ev.data` (4 "
        "integers).\n\n"
        "| Hook | `ev` fields | Spec |\n|---|---|---|\n";
    for (const sim::HookInfo& h : sim::hook_catalogue()) {
        if (h.kind != sim::HookKind::event || h.id == sim::HookId::mod_event) {
            continue;
        }
        md += std::format("| `{}` | {} | {} |\n", h.name, args_text(h), h.spec);
    }
    md +=
        "\n### Lifecycle and ui hooks (`oa4.on`)\n\n"
        "`ctx` is `{version = <the mod's version>}`.\n\n"
        "| Hook | Context | Handler | When |\n|---|---|---|---|\n";
    for (const ApiEntry& e : kRegistry) {
        if (e.kind == ApiKind::hook) {
            md += std::format("| `{}` | {} | `{}` | {} |\n", e.name, contexts_text(e.contexts), e.signature, e.summary);
        }
    }
    md += "\n## Deprecated names\n\n";
    if (api_deprecations().empty()) {
        md +=
            "None in this API version. A deprecated name keeps working for mods that declare an older revision; "
            "each mod gets one warning per name and session.\n";
    } else {
        md += "| Name | Use instead | Deprecated in |\n|---|---|---|\n";
        for (const Deprecation& d : api_deprecations()) {
            md += std::format("| `{}` | `{}` | {}.{} |\n", d.name, d.replacement, kApiMajor, d.revision);
        }
    }
    return md;
}

std::string api_text() {
    std::string out = std::format("# Lua API {}.{}\n", kApiMajor, kApiRevision);
    for (const ApiEntry& e : kRegistry) {
        out += std::format("{:<28} {:<8} {}\n", e.name, contexts_text(e.contexts), e.signature);
    }
    for (const sim::HookInfo& h : sim::hook_catalogue()) {
        if (h.id != sim::HookId::mod_event) {
            out += std::format("{:<28} {:<8} {} ({})\n", h.name, "sim",
                               h.kind == sim::HookKind::filter ? "filter" : "event", args_text(h));
        }
    }
    return out;
}

}  // namespace oa4::scripting

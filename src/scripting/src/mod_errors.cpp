#include "oa4/scripting/mod_errors.hpp"

#include <format>

#include "oa4/core/log.hpp"
#include "oa4/sim/game_state.hpp"
#include "oa4/sim/mod_hooks.hpp"

namespace oa4::scripting {

namespace {

bool module_char(char c) noexcept {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' ||
           c == '.';
}

// Every line of `text` indented by `indent` (the traceback has its own tabs after it).
void append_indented(std::string& out, std::string_view text, std::string_view indent) {
    while (!text.empty()) {
        const auto end = text.find('\n');
        out += '\n';
        out += indent;
        out += text.substr(0, end);
        text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
    }
}

}  // namespace

std::string mod_log_name(std::string_view mod_id) {
    std::string name = "mods.";
    for (const char c : mod_id) {
        name += module_char(c) ? c : '_';
    }
    if (mod_id.empty()) {
        name += '_';
    }
    return name;
}

log::Module& mod_log(std::string_view mod_id) {
    return log::module(mod_log_name(mod_id));
}

std::string format_mod_error(const ModErrorRecord& r) {
    std::string out = std::format("mod '{}' {} ({}) hook '{}'", r.mod, r.version.empty() ? "?" : r.version,
                                  to_string(r.context), r.hook);
    out += r.details.date.empty() ? std::string{" (no game date)"} : std::format(" at {}", r.details.date);
    if (r.outcome == Outcome::error) {
        out += std::format(": error {} of {}: {}", r.errors, r.max_errors, r.message);
    } else {
        out += std::format(": {} (suspended at once): {}", to_string(r.outcome), r.message);
    }
    out += std::format("\n  arguments: {}", r.details.args.empty() ? "(none)" : r.details.args);
    out += std::format("\n  counters: {} of {} instructions, {} of {} bytes", r.instructions, r.budget, r.memory,
                       r.memory_cap);
    if (r.traceback.empty()) {
        out += "\n  (no Lua traceback)";
    } else {
        append_indented(out, r.traceback, "  ");
    }
    return out;
}

std::string game_date_text(const sim::GameState& state) {
    return std::format("{:03}-{:02}-{:02} {:02}:00 tick {}", state.year, state.month, state.day, state.hour,
                       state.sub_tick);
}

std::string hook_args_text(const sim::HookInfo& info, std::span<const std::int64_t> values) {
    std::string out;
    for (std::size_t k = 0; k < sim::kHookArgs && k < values.size(); ++k) {
        if (!info.args[k].empty()) {
            out += std::format("{}{}={}", out.empty() ? "" : " ", info.args[k], values[k]);
        }
    }
    return out;
}

std::string event_args_text(const sim::HookEvent& event) {
    if (event.id == sim::HookId::mod_event) {
        return std::format("name={} data=[{}, {}, {}, {}]", log::untrusted(event.name, 128), event.args[0],
                           event.args[1], event.args[2], event.args[3]);
    }
    return hook_args_text(sim::hook_info(event.id), event.args);
}

}  // namespace oa4::scripting

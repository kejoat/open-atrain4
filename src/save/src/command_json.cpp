#include "oa4/save/command_json.hpp"

#include <cstdint>
#include <format>
#include <limits>

#include "oa4/core/log.hpp"
#include "oa4/formats/error.hpp"
#include "oa4/sim/rules.hpp"

namespace oa4::save {
namespace {
constexpr std::string_view kRetiredCashCap = "tweak.higher_cash_cap";
constexpr std::int64_t kNotInt = std::numeric_limits<std::int64_t>::min();

// set_rule names its option by id in JSON (readable journals); the command itself carries sim::option_key(id).
bool is_rule_option(std::string_view command, std::string_view key) noexcept {
    return command == sim::cmd::SetRule::kName && key == "option";
}
}  // namespace

Json commands_to_json(std::span<const sim::cmd::Issued> commands) {
    Json list = Json::array();
    for (const sim::cmd::Issued& c : commands) {
        Json entry = Json::object();
        entry.set("tick", Json::number(static_cast<std::int64_t>(c.tick)));
        if (c.free) {
            entry.set("free", Json::boolean(true));
        }
        const sim::cmd::CommandRecord r = sim::cmd::to_record(c.command);
        entry.set("cmd", Json::string(r.name));
        for (const auto& [key, value] : r.fields) {
            const sim::OptionInfo* option =
                is_rule_option(r.name, key) ? sim::find_option_key(static_cast<std::int32_t>(value)) : nullptr;
            entry.set(key, option != nullptr ? Json::string(std::string(option->id)) : Json::number(value));
        }
        list.push_back(std::move(entry));
    }
    Json root = Json::object();
    root.set("format", Json::string("openA4-commands"));
    root.set("version", Json::number(1));
    root.set("commands", std::move(list));
    return root;
}

std::vector<sim::cmd::Issued> commands_from_json(const Json& json) {
    const Json* list = &json;
    if (json.is_object()) {
        if (const Json* format = json.find("format"); format != nullptr && format->as_string() != "openA4-commands") {
            throw formats::FormatError(
                std::format("command list: format '{}' is not openA4-commands", format->as_string()));
        }
        list = json.find("commands");
        if (list == nullptr) {
            throw formats::FormatError("command list: no 'commands' array");
        }
    }
    if (!list->is_array()) {
        throw formats::FormatError("command list: 'commands' is not an array");
    }
    std::vector<sim::cmd::Issued> out;
    std::uint64_t last_tick = 0;
    for (std::size_t i = 0; i < list->items().size(); ++i) {
        const Json& e = list->items()[i];
        if (!e.is_object()) {
            throw formats::FormatError(std::format("command {}: not an object", i));
        }
        const Json* tick = e.find("tick");
        const Json* name = e.find("cmd");
        if (tick == nullptr || tick->kind() != Json::Kind::number || tick->as_int(-1) < 0) {
            throw formats::FormatError(std::format("command {}: 'tick' is missing or not a number >= 0", i));
        }
        if (name == nullptr || name->kind() != Json::Kind::string) {
            throw formats::FormatError(std::format("command {}: 'cmd' is missing or not a string", i));
        }
        sim::cmd::Issued issued;
        issued.tick = static_cast<std::uint64_t>(tick->as_int(0));
        if (issued.tick < last_tick) {
            throw formats::FormatError(
                std::format("command {}: tick {} is before the previous command's tick {}", i, issued.tick, last_tick));
        }
        last_tick = issued.tick;
        sim::cmd::CommandRecord r;
        r.name = name->as_string();
        if (const Json* option = e.find("option"); is_rule_option(r.name, "option") && option != nullptr &&
                                                   option->kind() == Json::Kind::string &&
                                                   option->as_string() == kRetiredCashCap) {
            // Retired switch (issue #213): an old journal still replays, without this command.
            OA4_LOG_WARN("save", "command {}: set_rule of the retired option '{}' is ignored", i, kRetiredCashCap);
            continue;
        }
        for (std::size_t k = 0; k < e.keys().size(); ++k) {
            const std::string& key = e.keys()[k];
            const Json& v = e.items()[k];
            if (key == "tick" || key == "cmd") {
                continue;
            }
            if (key == "free") {
                if (v.kind() != Json::Kind::boolean) {
                    throw formats::FormatError(std::format("command {}: 'free' is not a boolean", i));
                }
                issued.free = v.as_bool();
                continue;
            }
            if (v.kind() == Json::Kind::boolean) {
                r.fields.emplace_back(key, v.as_bool() ? 1 : 0);
                continue;
            }
            if (v.kind() == Json::Kind::string && is_rule_option(r.name, key)) {
                if (sim::find_option(v.as_string()) == nullptr) {
                    throw formats::FormatError(
                        std::format("command {} ({}): unknown rule option '{}'", i, r.name, v.as_string()));
                }
                r.fields.emplace_back(key, sim::option_key(v.as_string()));
                continue;
            }
            if (v.kind() != Json::Kind::number || v.as_int(kNotInt) == kNotInt) {
                throw formats::FormatError(
                    std::format("command {} ({}): field '{}' is not an integer", i, r.name, key));
            }
            r.fields.emplace_back(key, v.as_int());
        }
        std::string error;
        const auto command = sim::cmd::from_record(r, error);
        if (!command) {
            throw formats::FormatError(std::format("command {}: {}", i, error));
        }
        issued.command = *command;
        out.push_back(std::move(issued));
    }
    OA4_LOG_DEBUG("save", "command list: {} commands", out.size());
    return out;
}

std::vector<sim::cmd::Issued> parse_commands(std::string_view text) {
    return commands_from_json(Json::parse(text));
}

}  // namespace oa4::save

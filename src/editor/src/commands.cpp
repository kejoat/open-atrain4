#include "oa4/editor/commands.hpp"

#include <cstdint>
#include <format>
#include <limits>
#include <type_traits>

namespace oa4::editor {
namespace {

template <class... Ts>
struct Overloaded : Ts... {
    using Ts::operator()...;
};

// Calls f.template operator()<T>() for the editor-only alternative named `n`; false when no alternative has the name.
// Plain recursion instead of a pack-expanded template lambda: Clang 18 crashes on the latter (CI, Ubuntu 24.04).
template <std::size_t I, class F>
bool with_editor_type_from(std::string_view n, F& f) {
    if constexpr (I >= std::variant_size_v<Command>) {
        return false;
    } else {
        using T = std::variant_alternative_t<I, Command>;
        if (T::kName == n) {
            f.template operator()<T>();
            return true;
        }
        return with_editor_type_from<I + 1>(n, f);
    }
}

template <class F>
bool with_editor_type(std::string_view n, F&& f) {
    // Alternative 0 is SimCommand (no kName); the editor-only commands follow.
    return with_editor_type_from<1>(n, f);
}

}  // namespace

std::string_view name(const Command& c) noexcept {
    return std::visit(Overloaded{[](const SimCommand& s) { return sim::cmd::name(s.command); },
                                 [](const auto& e) { return std::decay_t<decltype(e)>::kName; }},
                      c);
}

std::string to_string(const Command& c) {
    return std::visit(Overloaded{[](const SimCommand& s) { return sim::cmd::to_string(s.command); },
                                 [](const auto& e) {
                                     std::string out{std::decay_t<decltype(e)>::kName};
                                     std::decay_t<decltype(e)>::fields(e, [&out](std::string_view key, const auto& v) {
                                         if constexpr (std::is_same_v<std::decay_t<decltype(v)>, std::string>) {
                                             out += std::format(" {}=\"{}\"", key, v);
                                         } else {
                                             out += std::format(" {}={}", key, v);
                                         }
                                     });
                                     return out;
                                 }},
                      c);
}

save::Json to_json(const Command& c) {
    save::Json out = save::Json::object();
    std::visit(Overloaded{[&out](const SimCommand& s) {
                              const sim::cmd::CommandRecord r = sim::cmd::to_record(s.command);
                              out.set("cmd", save::Json::string(r.name));
                              for (const auto& [key, value] : r.fields) {
                                  out.set(key, save::Json::number(value));
                              }
                          },
                          [&out](const auto& e) {
                              out.set("cmd", save::Json::string(std::string{std::decay_t<decltype(e)>::kName}));
                              std::decay_t<decltype(e)>::fields(e, [&out](std::string_view key, const auto& v) {
                                  if constexpr (std::is_same_v<std::decay_t<decltype(v)>, std::string>) {
                                      out.set(std::string{key}, save::Json::string(v));
                                  } else {
                                      out.set(std::string{key}, save::Json::number(v));
                                  }
                              });
                          }},
               c);
    return out;
}

std::optional<Command> from_json(const save::Json& json, std::string& error) {
    if (!json.is_object()) {
        error = "command is not an object";
        return std::nullopt;
    }
    const save::Json* cmd = json.find("cmd");
    if (cmd == nullptr || cmd->kind() != save::Json::Kind::string) {
        error = "'cmd' is missing or not a string";
        return std::nullopt;
    }
    const std::string& n = cmd->as_string();
    std::optional<Command> out;
    const bool editor_type = with_editor_type(n, [&]<class T>() {
        T value{};
        bool good = true;
        T::fields(value, [&](std::string_view key, auto& field) {
            const save::Json* v = json.find(key);
            if (v == nullptr || !good) {
                return;  // missing fields keep their defaults
            }
            if constexpr (std::is_same_v<std::decay_t<decltype(field)>, std::string>) {
                if (v->kind() != save::Json::Kind::string) {
                    error = std::format("{}: field '{}' is not a string", n, key);
                    good = false;
                    return;
                }
                field = v->as_string();
            } else {
                constexpr std::int64_t kBad = std::numeric_limits<std::int64_t>::min();
                const std::int64_t i = v->kind() == save::Json::Kind::number ? v->as_int(kBad) : kBad;
                if (i < std::numeric_limits<std::int32_t>::min() || i > std::numeric_limits<std::int32_t>::max()) {
                    error = std::format("{}: field '{}' is not a 32-bit integer", n, key);
                    good = false;
                    return;
                }
                field = static_cast<std::int32_t>(i);
            }
        });
        // Unknown fields are an error: a journal from a newer release must not replay half a command.
        for (const std::string& key : json.keys()) {
            bool known = key == "cmd";
            T::fields(value, [&](std::string_view k, const auto&) { known = known || k == key; });
            if (!known && good) {
                error = std::format("{}: unknown field '{}'", n, key);
                good = false;
            }
        }
        if (good) {
            out = Command{value};
        }
    });
    if (editor_type) {
        return out;
    }
    sim::cmd::CommandRecord r;
    r.name = n;
    for (std::size_t k = 0; k < json.keys().size(); ++k) {
        const std::string& key = json.keys()[k];
        if (key == "cmd") {
            continue;
        }
        const save::Json& v = json.items()[k];
        constexpr std::int64_t kBad = std::numeric_limits<std::int64_t>::min();
        const std::int64_t i = v.kind() == save::Json::Kind::number ? v.as_int(kBad) : kBad;
        if (i == kBad) {
            error = std::format("{}: field '{}' is not an integer", n, key);
            return std::nullopt;
        }
        r.fields.emplace_back(key, i);
    }
    auto sim_command = sim::cmd::from_record(r, error);
    if (!sim_command) {
        return std::nullopt;
    }
    return Command{SimCommand{*sim_command}};
}

bool allowed_in_editor(const sim::cmd::Command& c) noexcept {
    using namespace sim::cmd;
    // A deny list, so construction commands added to sim later (buildings, land) work in the editor at once.
    return !(std::holds_alternative<BankOpen>(c) || std::holds_alternative<SharesBuy>(c) ||
             std::holds_alternative<SharesSell>(c) || std::holds_alternative<SetSpeed>(c) ||
             std::holds_alternative<SetPause>(c) || std::holds_alternative<SetFastForward>(c) ||
             std::holds_alternative<SetViewLevel>(c) || std::holds_alternative<ReportOpen>(c) ||
             std::holds_alternative<SubsidiaryMarketOpen>(c) || std::holds_alternative<GrowthOpen>(c) ||
             std::holds_alternative<SubsidiaryBuy>(c) || std::holds_alternative<SubsidiarySell>(c) ||
             std::holds_alternative<StockOpen>(c) || std::holds_alternative<StockClose>(c) ||
             // Super Projects: the editor sets them with set_super_project (super_project_commands.hpp)
             std::holds_alternative<SuperProjectPick>(c) || std::holds_alternative<SuperProjectStart>(c) ||
             std::holds_alternative<SuperProjectOpen>(c) ||
             // the game's demolish tool buys out town buildings; the editor has its own demolish
             std::holds_alternative<BuildingDemolish>(c) || std::holds_alternative<BuildingReserve>(c) ||
             std::holds_alternative<DemolishGoods>(c) ||
             // the game's player portals; the editor sets portals with set_portal (transport_commands.hpp)
             std::holds_alternative<PortalBuild>(c));
}

}  // namespace oa4::editor

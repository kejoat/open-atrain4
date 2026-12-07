#include "oa4/scripting/mods_ui.hpp"

#include <algorithm>
#include <format>
#include <limits>
#include <optional>
#include <stdexcept>
#include <utility>

#include "api_bind.hpp"
#include "oa4/core/log.hpp"
#include "oa4/scripting/convert.hpp"
#include "oa4/scripting/mod_errors.hpp"
#include "oa4/scripting/sol.hpp"

namespace oa4::scripting {

struct ModsUi::Mod : detail::ModState {};

struct ModsUi::OpenDialog {
    Mod* mod = nullptr;
    int on_close = LUA_NOREF;
    int chain = 0;  // dialogs opened in a row from on_close handlers before this one
    std::vector<UiDialogField> fields;
    std::vector<UiDialogButton> buttons;
};

namespace {

using Mod = ModsUi::Mod;

constexpr std::size_t kMaxFields = 8;
constexpr std::size_t kMaxButtons = 4;
constexpr std::int64_t kFieldMax = 999'999'999;
// Host-side queues and lists live outside the Lua memory cap: each is bounded (security review M8.13).
constexpr std::size_t kMaxPendingMessages = 32;  // all mods, until the app takes them
constexpr std::size_t kMaxExtrasPerMod = 16;
constexpr std::size_t kMaxOpenDialogsPerMod = 4;
constexpr std::size_t kMaxIdChars = 32;  // field and button ids
// Player commands one ui call may issue (security re-review R2): the 65th is a Lua error.
constexpr std::size_t kMaxCommandsPerCall = 64;
// Dialogs a mod may open in a row from on_close handlers (re-review R3): a mod that answers every close with a new
// dialog would keep the player in its dialogs; the next one is a Lua error (three of them suspend the mod, D5).
constexpr int kMaxDialogChain = 16;

// A string from the script for a window: at most kMaxTextBytes, control characters as '?' (the game's string
// drawers stop at the first code below 0x20, so they would cut the text).
std::string window_text(std::string_view s) {
    std::string out(s.substr(0, kMaxTextBytes));
    for (char& c : out) {
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f) {
            c = '?';
        }
    }
    return out;
}

// A message or label argument as text: integers, strings and booleans.
std::string arg_text(const sol::object& v, std::string_view what) {
    switch (v.get_type()) {
        case sol::type::string:
            return window_text(v.as<std::string_view>());
        case sol::type::boolean:
            return v.as<bool>() ? "true" : "false";
        case sol::type::number:
            return std::to_string(checked_integer(v, std::numeric_limits<std::int64_t>::min(),
                                                  std::numeric_limits<std::int64_t>::max(), what));
        default:
            throw std::invalid_argument(std::format("{}: values must be integers, strings or booleans, got {}", what,
                                                    sol::type_name(v.lua_state(), v.get_type())));
    }
}

// Specs are read with raw access: an __index or __len metamethod would run script code in the middle of the host
// function (re-entrancy: a dialog opened while another one is being counted, re-review R3).
std::size_t raw_length(const sol::table& t) {
    lua_State* lua = t.lua_state();
    t.push(lua);
    const std::size_t n = lua_rawlen(lua, -1);
    lua_pop(lua, 1);
    return n;
}

std::string string_field(const sol::table& t, std::string_view key, std::string_view what, bool required,
                         std::size_t max_bytes = kMaxTextBytes) {
    const auto v = t.raw_get<sol::object>(key);
    if (v.get_type() == sol::type::lua_nil && !required) {
        return {};
    }
    if (v.get_type() != sol::type::string) {
        throw std::invalid_argument(std::format("{}: '{}' must be a string", what, key));
    }
    const auto text = v.as<std::string_view>();
    if (text.size() > max_bytes) {
        throw std::invalid_argument(
            std::format("{}: '{}' has {} bytes, at most {}", what, key, text.size(), max_bytes));
    }
    return std::string(text);
}

std::size_t mods_entries(const std::vector<ExtrasEntry>& list, std::string_view mod) {
    return static_cast<std::size_t>(std::ranges::count(list, mod, &ExtrasEntry::mod));
}

std::int64_t int_field(const sol::table& t, std::string_view key, std::int64_t fallback, std::string_view what) {
    const auto v = t.raw_get<sol::object>(key);
    if (v.get_type() == sol::type::lua_nil) {
        return fallback;
    }
    return checked_integer(v, -kFieldMax, kFieldMax, std::format("{}: {}", what, key));
}

}  // namespace

ModsUi::ModsUi(CommandSink sink, Limits limits, ApiConfig api) : sink_(std::move(sink)), limits_(limits), api_(api) {}

ModsUi::~ModsUi() = default;

ModsUi::Mod* ModsUi::find(std::string_view mod_id) const noexcept {
    for (const auto& m : mods_) {
        if (m->info.id == mod_id) {
            return m.get();
        }
    }
    return nullptr;
}

const Sandbox* ModsUi::sandbox(std::string_view mod_id) const noexcept {
    const Mod* m = find(mod_id);
    return m == nullptr ? nullptr : m->box.get();
}

std::vector<std::string> ModsUi::bound_api(std::string_view mod_id) {
    Mod* m = find(mod_id);
    return m == nullptr ? std::vector<std::string>{} : detail::bound_names(*m);
}

CallResult ModsUi::add_mod(ModInfo info, std::string_view main) {
    OA4_LOG_SCOPE("ModsUi::add_mod", "mod={} version={} main={}", info.id, info.version, main);
    if (find(info.id) != nullptr) {
        return {.outcome = Outcome::error, .message = std::format("mod '{}' is already loaded", info.id)};
    }
    auto mod = std::make_unique<Mod>();
    mod->info = std::move(info);
    mod->context = Context::ui;
    mod->api = api_;
    mod->world = &world_;
    mod->state = have_snapshot_ ? &snapshot_ : nullptr;
    Mod* mp = mod.get();
    ModsUi* self = this;
    CallResult result = detail::bind_mod(*mod, limits_, [self, mp](sol::table& api) {
        sol::state_view state(api.lua_state());
        sol::table ui = state.create_table();
        ui.set_function("message", [self, mp](std::string_view key, sol::variadic_args data) {
            if (self->messages_.size() >= kMaxPendingMessages) {
                throw std::invalid_argument(
                    std::format("oa4.ui.message: {} messages already wait for the player", self->messages_.size()));
            }
            if (data.size() > 9) {
                throw std::invalid_argument(std::format("oa4.ui.message: at most 9 values, got {}", data.size()));
            }
            std::vector<std::string> args;
            for (const auto& v : data) {
                args.push_back(arg_text(v.get<sol::object>(), "oa4.ui.message"));
            }
            self->messages_.push_back(
                {.mod = mp->info.id, .key = std::string(key), .text = detail::resolve_text(*mp, key, args)});
        });
        ui.set_function("extras_entry", [self, mp](std::string_view key, const sol::function& fn) -> int {
            if (!fn.valid() || fn.get_type() != sol::type::function) {
                throw std::invalid_argument("oa4.ui.extras_entry: the second argument must be a function");
            }
            if (mods_entries(self->extras_, mp->info.id) >= kMaxExtrasPerMod) {
                throw std::invalid_argument(
                    std::format("oa4.ui.extras_entry: at most {} entries per mod", kMaxExtrasPerMod));
            }
            lua_State* lua = fn.lua_state();
            fn.push(lua);
            const int ref = luaL_ref(lua, LUA_REGISTRYINDEX);
            const int id = self->next_id_++;
            self->extras_.push_back({.id = id, .mod = mp->info.id, .label = detail::resolve_text(*mp, key, {})});
            self->extras_refs_[id] = {mp, ref};
            return id;
        });
        ui.set_function("dialog", [self, mp](const sol::table& spec) -> int {
            constexpr std::string_view kWhat = "oa4.ui.dialog";
            const auto check_open = [self, mp] {
                const auto open_of_mod = std::ranges::count_if(
                    self->open_dialogs_, [mp](const auto& entry) { return entry.second->mod == mp; });
                if (static_cast<std::size_t>(open_of_mod) >= kMaxOpenDialogsPerMod) {
                    throw std::invalid_argument(
                        std::format("oa4.ui.dialog: {} dialogs of this mod are already open", open_of_mod));
                }
            };
            check_open();
            const int chain = self->closing_chain_ + 1;
            if (chain > kMaxDialogChain) {
                throw std::invalid_argument(std::format(
                    "{}: {} dialogs in a row from on_close; the player can disable this mod in the mod manager", kWhat,
                    chain));
            }
            UiDialog d;
            d.mod = mp->info.id;
            d.title = detail::resolve_text(*mp, string_field(spec, "title", kWhat, true), {});
            if (const std::string text = string_field(spec, "text", kWhat, false); !text.empty()) {
                d.text = detail::resolve_text(*mp, text, {});
            }
            if (const auto fields = spec.raw_get<sol::object>("fields"); fields.get_type() == sol::type::table) {
                const auto list = fields.as<sol::table>();
                const std::size_t count = raw_length(list);
                if (count > kMaxFields) {  // checked before the work, not after
                    throw std::invalid_argument(std::format("{}: at most {} fields", kWhat, kMaxFields));
                }
                for (std::size_t i = 1; i <= count; ++i) {
                    const auto f = list.raw_get<sol::table>(i);
                    UiDialogField field;
                    field.id = string_field(f, "id", kWhat, true, kMaxIdChars);
                    field.label = detail::resolve_text(*mp, string_field(f, "label", kWhat, true), {});
                    field.min = int_field(f, "min", 0, kWhat);
                    field.max = int_field(f, "max", kFieldMax, kWhat);
                    if (field.min > field.max) {
                        throw std::invalid_argument(std::format("{}: field '{}' has min > max", kWhat, field.id));
                    }
                    field.value = std::clamp(int_field(f, "value", field.min, kWhat), field.min, field.max);
                    d.fields.push_back(std::move(field));
                }
            }
            if (const auto buttons = spec.raw_get<sol::object>("buttons"); buttons.get_type() == sol::type::table) {
                const auto list = buttons.as<sol::table>();
                const std::size_t count = raw_length(list);
                if (count > kMaxButtons) {
                    throw std::invalid_argument(std::format("{}: at most {} buttons", kWhat, kMaxButtons));
                }
                for (std::size_t i = 1; i <= count; ++i) {
                    const auto b = list.raw_get<sol::table>(i);
                    d.buttons.push_back(
                        {.id = string_field(b, "id", kWhat, true, kMaxIdChars),
                         .label = detail::resolve_text(*mp, string_field(b, "label", kWhat, true), {})});
                }
            }
            if (d.buttons.empty()) {
                d.buttons.push_back({.id = "ok", .label = "OK"});
            }
            if (d.fields.size() > kMaxFields || d.buttons.size() > kMaxButtons) {
                throw std::invalid_argument(
                    std::format("{}: at most {} fields and {} buttons", kWhat, kMaxFields, kMaxButtons));
            }
            auto open = std::make_unique<OpenDialog>();
            open->mod = mp;
            open->chain = chain;
            const auto on_close = spec.raw_get<sol::object>("on_close");
            if (on_close.get_type() == sol::type::function) {
                lua_State* lua = on_close.lua_state();
                on_close.push(lua);
                open->on_close = luaL_ref(lua, LUA_REGISTRYINDEX);
            } else if (on_close.get_type() != sol::type::lua_nil) {
                throw std::invalid_argument(std::format("{}: on_close must be a function", kWhat));
            }
            check_open();  // again right before the insert: nothing above may have opened one, but the limit must hold
            d.id = self->next_id_++;
            open->fields = d.fields;
            open->buttons = d.buttons;
            self->open_dialogs_[d.id] = std::move(open);
            self->new_dialogs_.push_back(d);
            return d.id;
        });
        api["ui"] = ui;

        sol::table commands = state.create_table();
        for (const std::string_view name : sim::cmd::mod_command_names()) {
            commands.set_function(name, [self, mp, cmd = std::string(name)](const sol::object& fields) {
                if (self->call_commands_ >= kMaxCommandsPerCall) {
                    throw std::invalid_argument(
                        std::format("oa4.commands.{}: at most {} player commands per call", cmd, kMaxCommandsPerCall));
                }
                ++self->call_commands_;
                sim::cmd::CommandRecord record{.name = cmd, .fields = {}};
                if (fields.get_type() == sol::type::table) {
                    for (const auto& [key, value] : fields.as<sol::table>()) {
                        if (key.get_type() != sol::type::string) {
                            throw std::invalid_argument(
                                std::format("oa4.commands.{}: field names must be strings", cmd));
                        }
                        record.fields.emplace_back(
                            key.as<std::string>(),
                            checked_integer(value, std::numeric_limits<std::int32_t>::min(),
                                            std::numeric_limits<std::int32_t>::max(),
                                            std::format("oa4.commands.{}: {}", cmd, key.as<std::string>())));
                    }
                } else if (fields.get_type() != sol::type::lua_nil) {
                    throw std::invalid_argument(std::format("oa4.commands.{}: the argument must be a table", cmd));
                }
                std::ranges::sort(record.fields);  // pairs() order does not matter, but logs read better sorted
                std::string error;
                const std::optional<sim::cmd::Command> command = sim::cmd::from_record(record, error);
                if (!command) {
                    throw std::invalid_argument(std::format("oa4.commands.{}: {}", cmd, error));
                }
                OA4_LOG_DEBUG("mods", "mod '{}' issues command {}", mp->info.id, sim::cmd::to_string(*command));
                if (self->sink_) {
                    self->sink_(mp->info.id, *command);
                }
            });
        }
        api["commands"] = commands;
    });
    if (!result.ok()) {
        return result;
    }
    call_commands_ = 0;
    result = detail::run_main(*mod, main);
    if (!result.ok()) {
        return result;
    }
    OA4_LOG_INFO("mods", "mod '{}' {} loaded (ui, load order {})", mod->info.id, mod->info.version, mods_.size() + 1);
    mods_.push_back(std::move(mod));
    return result;
}

void ModsUi::refresh(const sim::GameState& state, const WorldView& world) {
    snapshot_ = state;
    world_ = world;
    have_snapshot_ = true;
    for (const auto& m : mods_) {
        m->state = &snapshot_;
    }
}

void ModsUi::notify(UiEvent event, std::string_view name, std::int64_t id) {
    const std::string_view hook = detail::kUiHooks[static_cast<std::size_t>(event)];
    for (const auto& mp : mods_) {
        Mod& m = *mp;
        if (!detail::has_named(m, hook)) {
            continue;
        }
        const auto details = [this, name, id] {
            return CallDetails{.args = std::format("name={} id={}", log::untrusted(name, 128), id), .date = date()};
        };
        call_commands_ = 0;
        (void)m.box->protect(
            hook,
            [&m, hook, name, id](lua_State* lua) {
                if (!detail::push_list(lua, m.handlers_ref, hook)) {
                    return;
                }
                const lua_Integer n = luaL_len(lua, -1);
                for (lua_Integer i = 1; i <= n; ++i) {
                    lua_rawgeti(lua, -1, i);
                    lua_createtable(lua, 0, 3);
                    detail::set_string(lua, "hook", hook);
                    detail::set_string(lua, "name", name);
                    detail::set_integer(lua, "id", id);
                    lua_call(lua, 1, 0);
                }
            },
            details);
    }
}

bool ModsUi::activate_extras(int id) {
    const auto found = extras_refs_.find(id);
    if (found == extras_refs_.end()) {
        OA4_LOG_WARN("mods", "ModsUi::activate_extras: no entry {}", id);
        return false;
    }
    const auto [mod, ref] = found->second;
    call_commands_ = 0;
    (void)mod->box->protect(
        "extras_entry",
        [ref](lua_State* lua) {
            lua_rawgeti(lua, LUA_REGISTRYINDEX, ref);
            lua_call(lua, 0, 0);
        },
        [this, id] { return CallDetails{.args = std::format("entry={}", id), .date = date()}; });
    return true;
}

bool ModsUi::close_dialog(int id, std::string_view button,
                          std::span<const std::pair<std::string, std::int64_t>> values) {
    const auto found = open_dialogs_.find(id);
    if (found == open_dialogs_.end()) {
        OA4_LOG_WARN("mods", "ModsUi::close_dialog: no open dialog {}", id);
        return false;
    }
    OpenDialog& d = *found->second;
    if (std::ranges::find(d.buttons, button, &UiDialogButton::id) == d.buttons.end()) {
        OA4_LOG_WARN("mods", "ModsUi::close_dialog: dialog {} of mod '{}' has no button '{}'", id, d.mod->info.id,
                     button);
        return false;
    }
    for (const auto& [field, value] : values) {
        for (UiDialogField& f : d.fields) {
            if (f.id == field) {
                f.value = std::clamp(value, f.min, f.max);
            }
        }
    }
    const std::unique_ptr<OpenDialog> closed = std::move(found->second);
    open_dialogs_.erase(found);
    if (closed->on_close == LUA_NOREF) {
        return true;
    }
    const auto details = [this, id, button] {
        return CallDetails{.args = std::format("dialog={} button={}", id, log::untrusted(button, 64)), .date = date()};
    };
    call_commands_ = 0;
    closing_chain_ = closed->chain;
    (void)closed->mod->box->protect(
        "dialog.on_close",
        [&closed, button](lua_State* lua) {
            lua_rawgeti(lua, LUA_REGISTRYINDEX, closed->on_close);
            luaL_unref(lua, LUA_REGISTRYINDEX, closed->on_close);
            lua_pushlstring(lua, button.data(), button.size());
            lua_createtable(lua, 0, static_cast<int>(closed->fields.size()));
            for (const UiDialogField& f : closed->fields) {
                detail::set_integer(lua, f.id, f.value);
            }
            lua_call(lua, 2, 0);
        },
        details);
    closing_chain_ = -1;
    return true;
}

std::string ModsUi::date() const {
    return have_snapshot_ ? game_date_text(snapshot_) : std::string{};
}

std::vector<ModSuspension> ModsUi::take_suspensions() {
    std::vector<ModSuspension> out;
    for (const auto& m : mods_) {
        if (std::optional<ModSuspension> s = m->box->take_suspension()) {
            out.push_back(std::move(*s));
        }
    }
    return out;
}

}  // namespace oa4::scripting

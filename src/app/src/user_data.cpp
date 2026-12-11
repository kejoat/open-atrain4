#include "oa4/app/user_data.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <ctime>
#include <format>
#include <fstream>
#include <iterator>
#include <memory>

#include "oa4/core/log.hpp"
#include "oa4/mods/display_preset.hpp"
#include "oa4/save/json.hpp"

namespace oa4::app {

namespace fs = std::filesystem;

namespace {

// Environment variable, empty when unset (read once at start).
std::string env(const char* name) {
#ifdef _WIN32
    char* value = nullptr;
    std::size_t size = 0;
    if (_dupenv_s(&value, &size, name) != 0 || value == nullptr) {
        return {};
    }
    const std::unique_ptr<char, decltype(&std::free)> owner{value, &std::free};
    return std::string{value};
#else
    const char* value = std::getenv(name);  // NOLINT(concurrency-mt-unsafe): read once at start
    return value == nullptr ? std::string{} : std::string{value};
#endif
}

// Migration of a file without "fixes_profile": at least this many fix keys, all true, count as an old "Fix all" (the
// catalogue then had 30 or more fixes; one or a few hand-picked fixes stay custom).
constexpr std::size_t kLegacyFixAllMin = 30;

// The rule-changing extras ("rule_extras"; before #101 inside "extras").
constexpr std::array<std::string_view, 6> kRuleExtraKeys{"auto_connect", "station_rails", "project_map",
                                                         "build_over",   "sp_build_over", "reserve_buildings"};

// "mods": {"enabled": ["id", ...], "defaults": {"id": {"setting": value}}}; wrong types are skipped with a warning.
ModChoices read_mod_choices(const save::Json& j) {
    ModChoices out;
    if (const save::Json* en = j.find("enabled"); en != nullptr && en->is_array()) {
        std::vector<std::string> ids;
        for (const save::Json& v : en->items()) {
            if (v.kind() == save::Json::Kind::string && std::ranges::find(ids, v.as_string()) == ids.end()) {
                ids.push_back(v.as_string());
            } else {
                OA4_LOG_WARN("app", "settings: mods.enabled entry {} ignored", v.dump(false));
            }
        }
        out.enabled = std::move(ids);
    }
    if (const save::Json* d = j.find("defaults"); d != nullptr && d->is_object()) {
        for (std::size_t i = 0; i < d->keys().size(); ++i) {
            const save::Json& values = d->items()[i];
            if (!values.is_object()) {
                continue;
            }
            for (std::size_t k = 0; k < values.keys().size(); ++k) {
                const save::Json& v = values.items()[k];
                const std::string& key = values.keys()[k];
                if (v.kind() == save::Json::Kind::boolean) {
                    out.defaults[d->keys()[i]][key] = v.as_bool();
                } else if (v.kind() == save::Json::Kind::number) {
                    out.defaults[d->keys()[i]][key] = v.as_int();
                } else if (v.kind() == save::Json::Kind::string) {
                    out.defaults[d->keys()[i]][key] = v.as_string();
                } else {
                    OA4_LOG_WARN("app", "settings: mods.defaults.{}.{} = {} ignored", d->keys()[i], key, v.dump(false));
                }
            }
        }
    }
    return out;
}

save::Json write_mod_choices(const ModChoices& m) {
    save::Json j = save::Json::object();
    if (m.enabled) {
        save::Json a = save::Json::array();
        for (const std::string& id : *m.enabled) {
            a.push_back(save::Json::string(id));
        }
        j.set("enabled", std::move(a));
    }
    save::Json d = save::Json::object();
    for (const auto& [id, values] : m.defaults) {
        save::Json o = save::Json::object();
        for (const auto& [key, v] : values) {
            if (const bool* b = std::get_if<bool>(&v)) {
                o.set(key, save::Json::boolean(*b));
            } else if (const std::int64_t* n = std::get_if<std::int64_t>(&v)) {
                o.set(key, save::Json::number(*n));
            } else {
                o.set(key, save::Json::string(std::get<std::string>(v)));
            }
        }
        d.set(id, std::move(o));
    }
    j.set("defaults", std::move(d));
    return j;
}

}  // namespace

fs::path UserDirs::slot_folder(unsigned slot) const {
    return saves / std::format("SAV{:02}", slot);
}

fs::path UserDirs::autosave_folder(unsigned n) const {
    return saves / std::format("AUTO{:02}", n);
}

fs::path UserDirs::quick_folder() const {
    return saves / "QUICK";
}

std::string_view autosave_mode_name(AutosaveMode mode) noexcept {
    switch (mode) {
        case AutosaveMode::monthly:
            return "monthly";
        case AutosaveMode::quarterly:
            return "quarterly";
        case AutosaveMode::off:
            break;
    }
    return "off";
}

UserDirs user_dirs_at(const fs::path& root, bool portable) {
    return {.root = root,
            .saves = root / "saves",
            .logs = root / "logs",
            .crash = root / "crash",
            .mods = root / "mods",
            .languages = root / "languages",
            .data = root / "data",
            .portable = portable};
}

UserDirs resolve_user_dirs(const fs::path& override_dir, const fs::path& exe_dir) {
    if (!override_dir.empty()) {
        return user_dirs_at(override_dir);
    }
    std::error_code ec;
    if (!exe_dir.empty() && fs::exists(exe_dir / kPortableMarker, ec)) {
        return user_dirs_at(exe_dir / "userdata", true);
    }
#ifdef _WIN32
    if (const std::string appdata = env("APPDATA"); !appdata.empty()) {
        return user_dirs_at(fs::path(appdata) / "OpenA4");
    }
#else
    if (const std::string xdg = env("XDG_DATA_HOME"); !xdg.empty()) {
        return user_dirs_at(fs::path(xdg) / "OpenA4");
    }
    if (const std::string home = env("HOME"); !home.empty()) {
        return user_dirs_at(fs::path(home) / ".local" / "share" / "OpenA4");
    }
#endif
    OA4_LOG_WARN("app", "no per-user data folder found in the environment; using {}", (exe_dir / "userdata").string());
    return user_dirs_at(exe_dir / "userdata", true);
}

bool ensure_user_dirs(const UserDirs& dirs, std::string* error) {
    for (const fs::path& p : {dirs.root, dirs.saves, dirs.logs, dirs.crash, dirs.mods, dirs.languages}) {
        std::error_code ec;
        fs::create_directories(p, ec);
        if (ec) {
            if (error != nullptr) {
                *error = std::format("cannot create the folder {}: {}", p.string(), ec.message());
            }
            return false;
        }
    }
    return true;
}

std::optional<DipOptions> read_dip_dat(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    std::array<unsigned char, 16> b{};
    in.read(reinterpret_cast<char*>(b.data()), static_cast<std::streamsize>(b.size()));
    if (!in || in.gcount() != static_cast<std::streamsize>(b.size())) {
        OA4_LOG_INFO("app", "DIP.DAT not readable at {} (need 16 bytes); using the original's defaults", file.string());
        return std::nullopt;
    }
    const auto word = [&](std::size_t at) { return static_cast<unsigned>(b[at] | (b[at + 1] << 8U)); };
    DipOptions o;
    o.messages = word(0x04) != 0;
    o.quick_menu = word(0x08) != 0;
    o.hour12 = word(0x0C) == 12;
    o.day_night = word(0x0E) != 0;
    OA4_LOG_INFO("app", "DIP.DAT {}: messages {}, Symbolleiste {}, clock {} h, day/night {}", file.string(), o.messages,
                 o.quick_menu, o.hour12 ? 12 : 24, o.day_night);
    return o;
}

namespace {

bool get_bool(const save::Json& obj, std::string_view key, bool fallback) {
    const save::Json* v = obj.find(key);
    return v != nullptr && v->kind() == save::Json::Kind::boolean ? v->as_bool(fallback) : fallback;
}

// Display effect keys (#406). An unknown preset or a value outside 0..100 is logged and replaced by the default.
void load_display_effect(const save::Json& j, render::EffectSpec& e) {
    if (const save::Json* v = j.find("display_effect"); v != nullptr && v->kind() == save::Json::Kind::string) {
        if (render::is_preset(v->as_string()) || mods::parse_preset_ref(v->as_string()).has_value()) {
            e.preset = v->as_string();
        } else {
            OA4_LOG_WARN("app", "settings: unknown \"display_effect\" '{}'; off is used", v->as_string());
        }
    }
    const auto percent = [&](std::string_view key, int low, int high, int& out) {
        if (const save::Json* v = j.find(key); v != nullptr && v->kind() == save::Json::Kind::number) {
            const std::int64_t n = v->as_int(-1);
            if (n < low || n > high) {
                OA4_LOG_WARN("app", "settings: \"{}\" {} is outside {}..{}; ignored", key, n, low, high);
                return;
            }
            out = static_cast<int>(n);
        }
    };
    const auto optional_percent = [&](std::string_view key, int high, std::optional<int>& out) {
        int v = -1;
        percent(key, 0, high, v);
        if (v >= 0) {
            out = v;
        }
    };
    percent("display_effect_strength", 0, 100, e.strength);
    optional_percent("display_scanlines", 100, e.scanlines);
    optional_percent("display_mask", 100, e.mask);
    optional_percent("display_curvature", 100, e.curvature);
    optional_percent("display_vignette", 100, e.vignette);
    optional_percent("display_glow", 100, e.glow);
    optional_percent("display_soft_edge", 100, e.soft_edge);
    optional_percent("display_effect_budget_ms", 1000, e.budget_ms);
}

void store_display_effect(save::Json& j, const render::EffectSpec& e) {
    j.set("display_effect", save::Json::string(e.preset));
    j.set("display_effect_strength", save::Json::number(e.strength));
    const auto put = [&](const char* key, const std::optional<int>& v) {
        if (v.has_value()) {
            j.set(key, save::Json::number(*v));
        }
    };
    put("display_scanlines", e.scanlines);
    put("display_mask", e.mask);
    put("display_curvature", e.curvature);
    put("display_vignette", e.vignette);
    put("display_glow", e.glow);
    put("display_soft_edge", e.soft_edge);
    put("display_effect_budget_ms", e.budget_ms);
}

}  // namespace

Settings load_settings(const fs::path& file, bool& found) {
    Settings s;
    found = false;
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        OA4_LOG_INFO("app", "no settings file at {}; using defaults", file.string());
        return s;
    }
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    try {
        const save::Json j = save::Json::parse(text);
        if (!j.is_object()) {
            OA4_LOG_WARN("app", "settings file {} is not a JSON object; using defaults", file.string());
            return s;
        }
        found = true;
        if (const save::Json* lang = j.find("language")) {
            s.language = parse_language(lang->as_string());
        }
        s.messages = get_bool(j, "messages", s.messages);
        s.hour12 = get_bool(j, "hour12", s.hour12);
        s.day_night = get_bool(j, "day_night", s.day_night);
        s.quick_menu = get_bool(j, "quick_menu", s.quick_menu);
        s.fullscreen = get_bool(j, "fullscreen", s.fullscreen);
        if (const save::Json* f = j.find("display_format"); f != nullptr && f->kind() == save::Json::Kind::string) {
            if (const auto format = parse_display_format(f->as_string())) {
                s.display_format = *format;
            } else {
                OA4_LOG_WARN("app", "settings: unknown \"display_format\" '{}'; AUTO is used", f->as_string());
            }
        }
        if (const save::Json* r = j.find("resolution"); r != nullptr && r->kind() == save::Json::Kind::string) {
            s.resolution = parse_resolution(r->as_string());
            if (s.resolution == render::Size{} && r->as_string() != "auto") {
                OA4_LOG_WARN("app", "settings: \"resolution\" '{}' is no size of 640x480 or more; AUTO is used",
                             r->as_string());
            }
        }
        if (const save::Json* zoom = j.find("zoom")) {
            s.zoom = static_cast<int>(std::clamp<std::int64_t>(zoom->as_int(0), 0, 16));
        }
        load_display_effect(j, s.display_effect);
        if (const save::Json* ed = j.find("editor"); ed != nullptr && ed->is_object()) {
            if (const save::Json* scale = ed->find("ui_scale")) {
                const auto v = static_cast<int>(std::clamp<std::int64_t>(scale->as_int(0), 0, 250));
                s.editor_ui_scale = v == 0 ? 0 : std::max(v, 75);  // keep in step with editor_ui/ui_scale.hpp
            }
            if (const save::Json* drive = ed->find("dosbox_drive_c");
                drive != nullptr && drive->kind() == save::Json::Kind::string) {
                s.editor_dosbox_drive_c = drive->as_string();
            }
            s.editor_expert = get_bool(*ed, "expert", s.editor_expert);
        }
        if (const save::Json* speed = j.find("speed")) {
            s.speed = static_cast<int>(std::clamp<std::int64_t>(speed->as_int(kDefaultSpeed), 0, kSpeedMax));
        }
        if (const save::Json* v = j.find("music_volume")) {
            s.music_volume = static_cast<int>(std::clamp<std::int64_t>(v->as_int(100), 0, 100));
        }
        if (const save::Json* v = j.find("effects_volume")) {
            s.effects_volume = static_cast<int>(std::clamp<std::int64_t>(v->as_int(100), 0, 100));
        }
        s.news_videos = get_bool(j, "news_videos", true);
        s.mux_videos = get_bool(j, "mux_videos", true);
        s.mouse_confine = get_bool(j, "mouse_confine", false);
        s.mute = get_bool(j, "mute", false);
        if (const save::Json* lp = j.find("language_pack"); lp != nullptr && lp->kind() == save::Json::Kind::string) {
            s.language_pack = lp->as_string();
        }
        if (const save::Json* a = j.find("autosave"); a != nullptr && a->kind() == save::Json::Kind::string) {
            const std::string& v = a->as_string();
            if (v == "monthly") {
                s.autosave = AutosaveMode::monthly;
            } else if (v == "quarterly") {
                s.autosave = AutosaveMode::quarterly;
            } else if (v != "off") {
                OA4_LOG_WARN("app", "settings: autosave '{}' is not off, monthly or quarterly; using off", v);
            }
        }
        s.record_replays = get_bool(j, "record_replays", true);
        if (const save::Json* m = j.find("music_source"); m != nullptr && m->kind() == save::Json::Kind::string) {
            if (const auto src = audio::parse_music_source(m->as_string())) {
                s.music_source = *src;
            } else {
                OA4_LOG_WARN("app", "settings: music_source '{}' is not auto, cd, adlib or mod; using auto",
                             m->as_string());
            }
        }
        if (const save::Json* e = j.find("extras"); e != nullptr && e->is_object()) {
            // Classic is chosen per launch (--classic, KLASSISCH; issue #47): a Classic choice stored by an older
            // version is dropped, and the presets it brought (all off) go back to the remake's.
            const bool stored_classic = get_bool(*e, "classic_canvas", false);
            s.extras.smooth_scrolling = get_bool(*e, "smooth_scrolling", false);
            s.extras.edge_scrolling = get_bool(*e, "edge_scrolling", false);
            // "wheel": "zoom" | "scroll"; the older "mouse_wheel": true meant scrolling.
            if (const save::Json* w = e->find("wheel"); w != nullptr && w->kind() == save::Json::Kind::string) {
                s.extras.wheel = w->as_string() == "scroll" ? WheelMode::scroll : WheelMode::zoom;
            } else if (get_bool(*e, "mouse_wheel", false)) {
                s.extras.wheel = WheelMode::scroll;
            }
            s.extras.drag_scrolling = get_bool(*e, "drag_scrolling", false);
            s.extras.ghost_preview = get_bool(*e, "ghost_preview", true);
            if (e->find("title_edge_fill") != nullptr) {  // not written again, so this happens once
                OA4_LOG_INFO("app",
                             "settings: \"title_edge_fill\" is no longer a setting (the title edge fill is always "
                             "on outside Classic, #102); ignored");
            }
            s.extras.one_click_messages = get_bool(*e, "one_click_messages", true);
            if (e->find("full_system_button") != nullptr) {  // not written again, so this happens once
                OA4_LOG_INFO("app",
                             "settings: \"full_system_button\" is no longer a setting (full edge areas are always "
                             "on outside Classic, #99); ignored");
            }
            s.extras.right_click_closes_menu = get_bool(*e, "right_click_closes_menu", true);
            s.extras.better_menus = get_bool(*e, "better_menus", true);
            s.extras.auto_pause_messages = get_bool(*e, "auto_pause_messages", false);
            s.extras.colour_blind = get_bool(*e, "colour_blind", false);
            s.extras.larger_text = get_bool(*e, "larger_text", false);
            s.extras.better_pictures = get_bool(*e, "better_pictures", false);
            if (const save::Json* f = e->find("picture_format");
                f != nullptr && f->kind() == save::Json::Kind::string &&
                !content::parse_format(f->as_string(), s.extras.picture_format)) {
                OA4_LOG_WARN("app", "settings: picture_format '{}' is not bmp, png or jpg; using bmp", f->as_string());
            }
            // Pictures (#181): the old pair of keys is one mode now; "better pictures off" meant the original's BMP.
            set_picture_mode(s.extras, picture_mode(s.extras));
            if (stored_classic) {
                s.extras.ghost_preview = s.extras.one_click_messages = true;
                s.extras.right_click_closes_menu = s.extras.better_menus = true;
                OA4_LOG_INFO("app",
                             "settings: the Classic choice stored by an older version is dropped (Classic is "
                             "chosen per launch now); the remake presets are back");
            }
            if (const save::Json* m = e->find("magnify")) {
                s.extras.max_magnify = static_cast<int>(std::clamp<std::int64_t>(m->as_int(3), 1, 3));
            }
        }
        // The rule-changing extras live on the SPIELREGELN page and in "rule_extras" (#101); a file from before keeps
        // them in "extras" and is moved once (the old keys are not written again).
        const save::Json* rx = j.find("rule_extras");
        if (rx == nullptr || !rx->is_object()) {
            rx = nullptr;
            if (const save::Json* e = j.find("extras"); e != nullptr && e->is_object()) {
                for (const std::string_view key : kRuleExtraKeys) {
                    if (e->find(key) != nullptr) {
                        rx = e;
                        OA4_LOG_INFO("app",
                                     "settings: the rule extras moved from \"extras\" to \"rule_extras\" "
                                     "(SPIELREGELN page)");
                        break;
                    }
                }
            }
        }
        if (rx != nullptr) {
            s.extras.auto_connect = get_bool(*rx, "auto_connect", false);
            s.extras.station_rails = get_bool(*rx, "station_rails", false);
            s.extras.project_map = get_bool(*rx, "project_map", false);
            s.extras.build_over = get_bool(*rx, "build_over", false);
            s.extras.sp_build_over = get_bool(*rx, "sp_build_over", false);
            s.extras.reserve_buildings = get_bool(*rx, "reserve_buildings", false);
        }
        if (const save::Json* r = j.find("rules"); r != nullptr && r->is_object()) {
            if (r->find("tweak.cash_floor") != nullptr || r->find("tweak.cash_floor.amount") != nullptr) {
                // Retired (issue #137): not written again, so this happens once.
                OA4_LOG_INFO("app",
                             "settings: the retired rule tweak.cash_floor (Mindestkasse) is dropped; see "
                             "tweak.start_capital");
            }
            for (const sim::OptionInfo& info : sim::option_catalogue()) {
                const save::Json* v = r->find(info.id);
                if (v == nullptr) {
                    continue;
                }
                if (info.is_switch()) {
                    sim::set_option(s.rules, info.id, get_bool(*r, info.id, false));
                } else if (std::string err; !sim::set_option_number(s.rules, info.id, v->as_int(info.min), &err)) {
                    OA4_LOG_WARN("app", "settings: option {}: {}", info.id, err);
                }
            }
            // The profile decides over fixes the file does not list (added by a later version).
            std::size_t fix_keys = 0;
            std::size_t fix_keys_on = 0;
            for (const sim::OptionInfo& info : sim::option_catalogue()) {
                if (info.kind == sim::OptionKind::fix && info.is_switch() && r->find(info.id) != nullptr) {
                    ++fix_keys;
                    fix_keys_on += sim::option_flag(s.rules, info) ? 1U : 0U;
                }
            }
            const save::Json* p = j.find("fixes_profile");
            if (p != nullptr && p->kind() == save::Json::Kind::string) {
                const std::string name = p->as_string();
                if (name == "all") {
                    s.fixes_profile = FixesProfile::all;
                } else if (name == "none") {
                    s.fixes_profile = FixesProfile::none;
                } else if (name != "custom") {
                    OA4_LOG_WARN("app", "settings: unknown fixes_profile '{}'; using custom", name);
                }
            } else if (fix_keys >= kLegacyFixAllMin && fix_keys_on == fix_keys) {
                // A file from before the profile: a long list of fixes that are all on is an old "Fix all".
                s.fixes_profile = FixesProfile::all;
                OA4_LOG_INFO("app", "settings: {} fixes all on and no fixes_profile; migrated to fixes_profile all",
                             fix_keys);
            }
            std::vector<std::string> changed;
            if (apply_fixes_profile(s.rules, s.fixes_profile, &changed) > 0) {
                std::string ids;
                for (const std::string& id : changed) {
                    ids += (ids.empty() ? "" : ", ") + id;
                }
                OA4_LOG_INFO("app", "settings: fixes_profile {} changed {} fix(es): {}",
                             fixes_profile_name(s.fixes_profile), changed.size(), ids);
            }
        }
        // The Börse refresh was an Optionen extra until #100; now it is the fix fix.ui.boerse_refresh. The stored
        // value becomes the fix once (not written again) unless the fixes profile decides.
        if (const save::Json* e = j.find("extras");
            e != nullptr && e->is_object() && e->find("boerse_refresh") != nullptr) {
            const bool on = get_bool(*e, "boerse_refresh", true);
            if (s.fixes_profile == FixesProfile::custom) {
                s.rules.fix.boerse_refresh = on;
            }
            OA4_LOG_INFO("app", "settings: extras.boerse_refresh ({}) moved to the fix fix.ui.boerse_refresh ({})",
                         on ? "on" : "off", s.rules.fix.boerse_refresh ? "on" : "off");
        }
        if (const save::Json* m = j.find("mods"); m != nullptr && m->is_object()) {
            s.mods = read_mod_choices(*m);
        }
        if (const save::Json* k = j.find("keys"); k != nullptr && k->is_object()) {
            for (std::size_t i = 0; i < k->keys().size(); ++i) {
                const save::Json& v = k->items()[i];
                if (v.kind() == save::Json::Kind::string) {
                    s.key_overrides[k->keys()[i]] = v.as_string();  // checked when the table takes them (keymap.cpp)
                } else {
                    OA4_LOG_WARN("app", "settings: keys.{} ignored (not a text)", k->keys()[i]);
                }
            }
        }
        OA4_LOG_INFO("app", "settings read from {}", file.string());
    } catch (const std::exception& e) {
        OA4_LOG_WARN("app", "settings file {} is malformed ({}); using defaults", file.string(), e.what());
        s = Settings{};
    }
    return s;
}

std::string_view fixes_profile_name(FixesProfile p) noexcept {
    switch (p) {
        case FixesProfile::all:
            return "all";
        case FixesProfile::none:
            return "none";
        case FixesProfile::custom:
            break;
    }
    return "custom";
}

std::size_t apply_fixes_profile(sim::RuleOptions& rules, FixesProfile profile, std::vector<std::string>* changed) {
    if (profile == FixesProfile::custom) {
        return 0;
    }
    const bool on = profile == FixesProfile::all;
    std::size_t n = 0;
    for (const sim::OptionInfo& info : sim::option_catalogue()) {
        if (info.kind != sim::OptionKind::fix || !info.is_switch() || sim::option_flag(rules, info) == on) {
            continue;
        }
        sim::set_option(rules, info.id, on);
        ++n;
        if (changed != nullptr) {
            changed->emplace_back(info.id);
        }
    }
    return n;
}

PictureMode picture_mode(const Extras& e) noexcept {
    if (!e.better_pictures) {
        return PictureMode::classic_bmp;
    }
    switch (e.picture_format) {
        case content::ImageFormat::png:
            return PictureMode::png;
        case content::ImageFormat::jpg:
            return PictureMode::jpg;
        case content::ImageFormat::bmp:
            break;
    }
    return PictureMode::bmp;
}

void set_picture_mode(Extras& e, PictureMode mode) noexcept {
    e.better_pictures = mode != PictureMode::classic_bmp;
    switch (mode) {
        case PictureMode::png:
            e.picture_format = content::ImageFormat::png;
            break;
        case PictureMode::jpg:
            e.picture_format = content::ImageFormat::jpg;
            break;
        case PictureMode::classic_bmp:
        case PictureMode::bmp:
            e.picture_format = content::ImageFormat::bmp;
            break;
    }
}

void apply_classic_run(Extras& e) noexcept {
    e.classic_canvas = true;
    // The presets of choosing Classic in Optionen (windows/options.cpp): the original cursor, black bars around the
    // title, the original's message box, System hit box and sub-menus.
    e.ghost_preview = false;
    e.one_click_messages = false;
    e.right_click_closes_menu = false;  // sub-menus stay open on a right click
    e.auto_pause_messages = false;      // accessibility options are Modern only (#267)
    e.colour_blind = false;
    e.larger_text = false;
    e.better_menus = false;                        // tool windows open over the menu, which is not clickable meanwhile
    e.picture_format = content::ImageFormat::bmp;  // the BMP button writes the original's 8-bit screen BMP
    e.better_pictures = false;
}

void keep_stored_classic_choice(Extras& to_store, const Extras& stored) noexcept {
    to_store.classic_canvas = stored.classic_canvas;
    to_store.ghost_preview = stored.ghost_preview;
    to_store.one_click_messages = stored.one_click_messages;
    to_store.right_click_closes_menu = stored.right_click_closes_menu;
    to_store.better_menus = stored.better_menus;
    to_store.auto_pause_messages = stored.auto_pause_messages;
    to_store.colour_blind = stored.colour_blind;
    to_store.larger_text = stored.larger_text;
    to_store.picture_format = stored.picture_format;
    to_store.better_pictures = stored.better_pictures;
}

void apply_classic_run(Settings& s) {
    apply_classic_run(s.extras);
    // The rule-changing extras are tweaks too; the stored values come back in keep_stored_classic_choice.
    s.extras.build_over = false;
    s.extras.sp_build_over = false;
    s.extras.reserve_buildings = false;
    s.extras.auto_connect = false;
    s.extras.station_rails = false;
    s.extras.project_map = false;
    s.rules = sim::RuleOptions{};
    // The Patches page's profile does not reach the run either (it would switch fixes on again, #84); "none" matches
    // the vanilla rules. The stored profile comes back in keep_stored_classic_choice, so the file keeps it.
    s.fixes_profile = FixesProfile::none;
    s.mods = ModChoices{};
    s.mods.enabled = std::vector<std::string>{};  // an empty list: no mod is loaded (nullopt would load all)
}

void keep_stored_classic_choice(Settings& to_store, const Settings& stored) {
    keep_stored_classic_choice(to_store.extras, stored.extras);
    to_store.extras.build_over = stored.extras.build_over;
    to_store.extras.sp_build_over = stored.extras.sp_build_over;
    to_store.extras.reserve_buildings = stored.extras.reserve_buildings;
    to_store.extras.auto_connect = stored.extras.auto_connect;
    to_store.extras.station_rails = stored.extras.station_rails;
    to_store.extras.project_map = stored.extras.project_map;
    to_store.rules = stored.rules;
    to_store.fixes_profile = stored.fixes_profile;
    to_store.mods = stored.mods;
}

bool save_settings(const fs::path& file, const Settings& s, std::string* error) {
    save::Json j = save::Json::object();
    if (s.language) {
        j.set("language", save::Json::string(std::string{language_code(*s.language)}));
    }
    j.set("messages", save::Json::boolean(s.messages));
    j.set("hour12", save::Json::boolean(s.hour12));
    j.set("day_night", save::Json::boolean(s.day_night));
    j.set("quick_menu", save::Json::boolean(s.quick_menu));
    j.set("speed", save::Json::number(s.speed));
    j.set("music_volume", save::Json::number(s.music_volume));
    j.set("effects_volume", save::Json::number(s.effects_volume));
    j.set("news_videos", save::Json::boolean(s.news_videos));
    j.set("mux_videos", save::Json::boolean(s.mux_videos));
    j.set("mouse_confine", save::Json::boolean(s.mouse_confine));
    j.set("mute", save::Json::boolean(s.mute));
    j.set("autosave", save::Json::string(std::string{autosave_mode_name(s.autosave)}));
    j.set("language_pack", save::Json::string(s.language_pack));
    j.set("record_replays", save::Json::boolean(s.record_replays));
    j.set("music_source", save::Json::string(std::string{audio::music_source_name(s.music_source)}));
    j.set("fullscreen", save::Json::boolean(s.fullscreen));
    j.set("display_format", save::Json::string(std::string{format_key(s.display_format)}));
    j.set("resolution", save::Json::string(resolution_key(s.resolution)));
    j.set("zoom", save::Json::number(s.zoom));
    store_display_effect(j, s.display_effect);
    save::Json ed = save::Json::object();
    ed.set("ui_scale", save::Json::number(s.editor_ui_scale));
    ed.set("dosbox_drive_c", save::Json::string(s.editor_dosbox_drive_c));
    ed.set("expert", save::Json::boolean(s.editor_expert));
    j.set("editor", std::move(ed));
    save::Json e = save::Json::object();
    // classic_canvas is never stored: Classic is chosen per launch (issue #47).
    e.set("smooth_scrolling", save::Json::boolean(s.extras.smooth_scrolling));
    e.set("edge_scrolling", save::Json::boolean(s.extras.edge_scrolling));
    e.set("wheel", save::Json::string(s.extras.wheel == WheelMode::scroll ? "scroll" : "zoom"));
    e.set("drag_scrolling", save::Json::boolean(s.extras.drag_scrolling));
    e.set("ghost_preview", save::Json::boolean(s.extras.ghost_preview));
    e.set("one_click_messages", save::Json::boolean(s.extras.one_click_messages));
    e.set("right_click_closes_menu", save::Json::boolean(s.extras.right_click_closes_menu));
    e.set("better_menus", save::Json::boolean(s.extras.better_menus));
    e.set("auto_pause_messages", save::Json::boolean(s.extras.auto_pause_messages));
    e.set("colour_blind", save::Json::boolean(s.extras.colour_blind));
    e.set("larger_text", save::Json::boolean(s.extras.larger_text));
    e.set("better_pictures", save::Json::boolean(s.extras.better_pictures));
    e.set("picture_format", save::Json::string(std::string{content::format_key(s.extras.picture_format)}));
    e.set("magnify", save::Json::number(s.extras.max_magnify));
    j.set("extras", std::move(e));
    save::Json rx = save::Json::object();
    rx.set("auto_connect", save::Json::boolean(s.extras.auto_connect));
    rx.set("station_rails", save::Json::boolean(s.extras.station_rails));
    rx.set("project_map", save::Json::boolean(s.extras.project_map));
    rx.set("build_over", save::Json::boolean(s.extras.build_over));
    rx.set("sp_build_over", save::Json::boolean(s.extras.sp_build_over));
    rx.set("reserve_buildings", save::Json::boolean(s.extras.reserve_buildings));
    j.set("rule_extras", std::move(rx));
    // Options by id: a switch that is on as true, the number of a tweak that is on (like the save sidecar).
    save::Json r = save::Json::object();
    for (const sim::OptionInfo& info : sim::option_catalogue()) {
        if (info.is_switch()) {
            if (sim::option_flag(s.rules, info)) {
                r.set(std::string{info.id}, save::Json::boolean(true));
            }
            continue;
        }
        const sim::OptionInfo* parent = sim::find_option(info.parent);
        if (parent != nullptr && sim::option_flag(s.rules, *parent)) {
            r.set(std::string{info.id}, save::Json::number(sim::option_number(s.rules, info)));
        }
    }
    j.set("rules", std::move(r));
    j.set("fixes_profile", save::Json::string(std::string{fixes_profile_name(s.fixes_profile)}));
    j.set("mods", write_mod_choices(s.mods));
    if (!s.key_overrides.empty()) {
        save::Json keys = save::Json::object();
        for (const auto& [id, chord] : s.key_overrides) {
            keys.set(id, save::Json::string(chord));
        }
        j.set("keys", std::move(keys));
    }
    std::error_code ec;
    if (file.has_parent_path()) {
        fs::create_directories(file.parent_path(), ec);
    }
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    const std::string text = j.dump();
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    if (!out) {
        if (error != nullptr) {
            *error = std::format("cannot write the settings file {}", file.string());
        }
        OA4_LOG_ERROR("app", "cannot write the settings file {}", file.string());
        return false;
    }
    OA4_LOG_INFO("app", "settings written to {}", file.string());
    return true;
}

fs::path backup_and_reset_settings(const fs::path& file, std::string_view stamp) {
    std::error_code ec;
    if (!fs::is_regular_file(file, ec)) {
        OA4_LOG_INFO("app", "--reset-settings: no settings file at {}, the defaults are used", file.string());
        return {};
    }
    std::string when{stamp};
    if (when.empty()) {
        const std::time_t now = std::time(nullptr);
        std::tm local{};
#ifdef _WIN32
        localtime_s(&local, &now);
#else
        localtime_r(&now, &local);
#endif
        std::array<char, 32> buf{};
        std::strftime(buf.data(), buf.size(), "%Y%m%d-%H%M%S", &local);
        when = buf.data();
    }
    fs::path backup = file;
    backup += ".bak-" + when;
    for (int n = 2; fs::exists(backup, ec); ++n) {  // two resets in one second keep both
        backup = file;
        backup += std::format(".bak-{}-{}", when, n);
    }
    fs::copy_file(file, backup, fs::copy_options::none, ec);
    if (ec) {
        OA4_LOG_ERROR("app", "--reset-settings: cannot back up {} to {}: {}; the settings are left as they are",
                      file.string(), backup.string(), ec.message());
        return {};
    }
    fs::remove(file, ec);
    if (ec) {
        OA4_LOG_ERROR("app", "--reset-settings: cannot remove {}: {}", file.string(), ec.message());
    }
    OA4_LOG_INFO("app", "--reset-settings: old settings saved to {}, starting with the defaults", backup.string());
    return backup;
}

}  // namespace oa4::app

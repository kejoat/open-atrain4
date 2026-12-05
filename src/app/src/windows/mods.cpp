// System > Mods (roadmap M8.11): the mod manager's logic (ModsPage) and its window in the original's style.
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <format>
#include <memory>
#include <string_view>
#include <utility>

#include "oa4/app/mods_page.hpp"
#include "oa4/app/rule_page.hpp"
#include "oa4/core/log.hpp"
#include "oa4/mods/json_value.hpp"
#include "oa4/mods/mod_setup.hpp"

namespace oa4::app {

namespace {

struct Tr {
    std::string_view de;
    std::string_view en;
};

std::string tr(Language lang, const Tr& t) {
    return std::string{lang == Language::de ? t.de : t.en};
}

std::string join(const std::vector<std::string>& items, std::string_view sep = ", ") {
    std::string out;
    for (const std::string& s : items) {
        out += (out.empty() ? "" : std::string{sep}) + s;
    }
    return out;
}

// The game's font draws '_' as an arrow: ids show a hyphen instead.
std::string game_text(std::string_view utf8) {
    std::string out = to_game_text(utf8);
    std::ranges::replace(out, '_', '-');
    return out;
}

bool contains(const std::vector<std::string>& v, std::string_view id) {
    return std::ranges::find(v, id) != v.end();
}

ModState state_of(mods::ExclusionReason r) {
    using R = mods::ExclusionReason;
    switch (r) {
        case R::disabled:
            return ModState::off;
        case R::incompatible_game:
        case R::incompatible_api:
        case R::wrong_edition:
            return ModState::incompatible;
        case R::missing_dependency:
        case R::dependency_disabled:
        case R::dependency_version:
        case R::dependency_excluded:
            return ModState::missing_dependency;
        case R::not_installed:
        case R::conflict:
        case R::cycle:
            return ModState::error;
    }
    return ModState::error;
}

std::string reason_label(mods::ExclusionReason r, Language lang) {
    using R = mods::ExclusionReason;
    switch (r) {
        case R::disabled:
            return tr(lang, {"ausgeschaltet", "disabled"});
        case R::not_installed:
            return tr(lang, {"nicht installiert", "not installed"});
        case R::incompatible_game:
            return tr(lang, {"andere Spielversion", "other game version"});
        case R::incompatible_api:
            return tr(lang, {"andere Mod-API", "other mod API"});
        case R::wrong_edition:
            return tr(lang, {"andere Edition", "other edition"});
        case R::missing_dependency:
            return tr(lang, {"Abhaengigkeit fehlt", "missing dependency"});
        case R::dependency_disabled:
            return tr(lang, {"Abhaengigkeit ausgeschaltet", "dependency disabled"});
        case R::dependency_version:
            return tr(lang, {"Abhaengigkeit in falscher Version", "dependency has the wrong version"});
        case R::dependency_excluded:
            return tr(lang, {"Abhaengigkeit nicht ladbar", "dependency cannot load"});
        case R::conflict:
            return tr(lang, {"Konflikt", "conflict"});
        case R::cycle:
            return tr(lang, {"Ladereihenfolge im Kreis", "load order cycle"});
    }
    return {};
}

std::string_view lang_code(Language lang) {
    return lang == Language::de ? "de" : "en";
}

}  // namespace

// --- ModsPage ----------------------------------------------------------------------------------------------------

ModsPage::ModsPage(std::shared_ptr<const GameMods> mods, ModChoices choices, Language language, bool running)
    : mods_(std::move(mods)), choices_(std::move(choices)), initial_(choices_), language_(language), running_(running) {
    if (mods_ && mods_->loaded() != nullptr) {
        available_ = mods_->loaded()->catalog().available();
    }
    rebuild();
    if (!rows_.empty()) {
        selected_ = 0;
    }
}

void ModsPage::reload(std::shared_ptr<const GameMods> mods) {
    mods_ = std::move(mods);
    available_.clear();
    if (mods_ && mods_->loaded() != nullptr) {
        available_ = mods_->loaded()->catalog().available();
    }
    rule_key_cache_.clear();
    rebuild();
    if (selected_ < 0 && !rows_.empty()) {
        selected_ = 0;
    }
}

std::vector<std::string> ModsPage::enabled_list() const {
    if (choices_.enabled) {
        return *choices_.enabled;
    }
    std::vector<std::string> ids;
    for (const mods::Package* p : available_) {
        ids.push_back(p->manifest->id);
    }
    return ids;
}

void ModsPage::rebuild() {
    const std::string keep = current() != nullptr ? current()->id : std::string{};
    mods::ResolveRequest request;
    request.game_version = mods::running_game_version();
    request.enabled = choices_.enabled;
    resolution_ = mods::resolve(available_, request);

    const auto find_available = [&](std::string_view id) -> const mods::Package* {
        const auto it = std::ranges::find_if(available_, [&](const mods::Package* p) { return p->manifest->id == id; });
        return it == available_.end() ? nullptr : *it;
    };
    const auto display_name = [&](const mods::ModManifest& m) {
        const std::string_view n = m.name.get(lang_code(language_));
        return n.empty() ? m.id : std::string{n};
    };
    const auto make_row = [&](const std::string& id, bool enabled) {
        ModRow row;
        row.id = id;
        row.enabled = enabled;
        const mods::Package* p = find_available(id);
        if (p != nullptr) {
            row.package = p;
            row.name = display_name(*p->manifest);
            row.version = p->manifest->version.to_string();
            row.file = p->location.filename().string();
            row.game_affecting = is_game_affecting(*p->manifest);
        } else {
            row.name = id;
        }
        if (const mods::ExcludedMod* ex = resolution_.find_excluded(id)) {
            row.state = state_of(ex->reason);
            if (ex->reason != mods::ExclusionReason::disabled) {
                row.reason = reason_label(ex->reason, language_) + ": " + ex->detail;
            }
        } else {
            row.state = ModState::on;
        }
        return row;
    };

    rows_.clear();
    const std::vector<std::string> order = enabled_list();
    for (const std::string& id : order) {
        rows_.push_back(make_row(id, true));
    }
    for (const mods::Package* p : available_) {
        if (!contains(order, p->manifest->id)) {
            rows_.push_back(make_row(p->manifest->id, false));
        }
    }
    // Packages the catalog rejected or shadowed: shown with the reason, never loadable.
    if (mods_ && mods_->loaded() != nullptr) {
        for (const mods::CatalogEntry& e : mods_->loaded()->catalog().entries) {
            if (e.status == mods::PackageStatus::ok) {
                continue;
            }
            ModRow row;
            row.package = &e.package;
            row.file = e.package.location.filename().string();
            row.state = ModState::error;
            row.reason = e.reason;
            if (row.reason.empty() && !e.package.errors.empty()) {
                row.reason = e.package.errors.front().to_string();
            }
            if (e.package.manifest) {
                row.id = e.package.manifest->id;
                row.name = display_name(*e.package.manifest);
                row.version = e.package.manifest->version.to_string();
                row.game_affecting = is_game_affecting(*e.package.manifest);
            } else {
                row.id = row.file;
                row.name = row.file;
            }
            rows_.push_back(std::move(row));
        }
    }
    selected_ = rows_.empty() ? -1 : std::min(selected_, static_cast<int>(rows_.size()) - 1);
    if (!keep.empty()) {
        const auto it = std::ranges::find(rows_, keep, &ModRow::id);
        if (it != rows_.end()) {
            selected_ = static_cast<int>(it - rows_.begin());
        }
    }
}

void ModsPage::select(int row) {
    selected_ = rows_.empty() ? -1 : std::clamp(row, 0, static_cast<int>(rows_.size()) - 1);
}

void ModsPage::select_step(int step) {
    select(selected_ + step);
}

const ModRow* ModsPage::current() const noexcept {
    return selected_ >= 0 && selected_ < static_cast<int>(rows_.size()) ? &rows_[static_cast<std::size_t>(selected_)]
                                                                        : nullptr;
}

bool ModsPage::locked(const ModRow& row) const noexcept {
    return running_ && row.game_affecting;
}

bool ModsPage::toggle() {
    const ModRow* row = current();
    if (row == nullptr) {
        return false;
    }
    const ModRow r = *row;
    if (locked(r)) {
        message_ = tr(language_, {"Laufendes Spiel: dieser Mod aendert das Spiel selbst und gilt erst im naechsten "
                                  "neuen Spiel.",
                                  "Running game: this mod changes the game itself and applies to the next new game "
                                  "only."});
        OA4_LOG_INFO("mods", "manager: '{}' is fixed for the running game (D3 (c))", r.id);
        return false;
    }
    std::vector<std::string> list = enabled_list();
    if (r.enabled) {
        std::erase(list, r.id);
    } else {
        const bool usable =
            std::ranges::any_of(available_, [&](const mods::Package* p) { return p->manifest->id == r.id; });
        if (!usable) {
            message_ = tr(language_, {"Dieses Paket hat Fehler und kann nicht eingeschaltet werden.",
                                      "This package has errors and cannot be enabled."});
            OA4_LOG_INFO("mods", "manager: '{}' cannot be enabled: {}", r.id, r.reason);
            return false;
        }
        list.push_back(r.id);
        if (r.package != nullptr && r.package->manifest && !r.package->manifest->contents.maps.empty()) {
            maps_need_restart_ = true;
        }
    }
    choices_.enabled = std::move(list);
    if (r.game_affecting) {
        game_changed_ = true;
    }
    message_.clear();
    OA4_LOG_INFO("mods", "manager: '{}' {}", r.id, r.enabled ? "disabled" : "enabled");
    rebuild();
    return true;
}

bool ModsPage::move(int delta) {
    const ModRow* row = current();
    if (row == nullptr) {
        return false;
    }
    const ModRow r = *row;
    std::vector<std::string> list = enabled_list();
    const auto it = std::ranges::find(list, r.id);
    if (!r.enabled || it == list.end()) {
        message_ =
            tr(language_, {"Nur eingeschaltete Mods haben eine Reihenfolge.", "Only enabled mods have an order."});
        return false;
    }
    const auto at = static_cast<std::ptrdiff_t>(it - list.begin());
    const std::ptrdiff_t to = at + delta;
    if (to < 0 || to >= static_cast<std::ptrdiff_t>(list.size())) {
        message_.clear();
        return false;
    }
    const auto is_game = [&](const std::string& id) {
        const auto row_it = std::ranges::find(rows_, id, &ModRow::id);
        return row_it != rows_.end() && row_it->game_affecting;
    };
    if (running_ && (r.game_affecting || is_game(list[static_cast<std::size_t>(to)]))) {
        message_ = tr(language_, {"Laufendes Spiel: die Reihenfolge spielveraendernder Mods gilt erst im naechsten "
                                  "neuen Spiel.",
                                  "Running game: the order of game-changing mods applies to the next new game "
                                  "only."});
        return false;
    }
    std::swap(list[static_cast<std::size_t>(at)], list[static_cast<std::size_t>(to)]);
    choices_.enabled = std::move(list);
    if (r.game_affecting) {
        game_changed_ = true;
    }
    message_.clear();
    OA4_LOG_INFO("mods", "manager: '{}' moved {} to position {}", r.id, delta < 0 ? "up" : "down", to + 1);
    rebuild();
    return true;
}

const std::vector<std::string>& ModsPage::rule_keys(const mods::Package& package) const {
    const auto cached = rule_key_cache_.find(package.hash);
    if (cached != rule_key_cache_.end()) {
        return cached->second;
    }
    std::vector<std::string> keys;
    for (const std::string& file : package.manifest->contents.rules) {
        std::vector<std::uint8_t> bytes;
        if (const auto err = mods::read_package_file(package, file, bytes)) {
            keys.push_back("!" + file + ": " + *err);
            continue;
        }
        const mods::JsonParseResult parsed =
            mods::parse_json(std::string_view{reinterpret_cast<const char*>(bytes.data()), bytes.size()});
        if (!parsed.value) {
            keys.push_back("!" + file + ": " + parsed.error);
            continue;
        }
        const mods::JsonValue* set = parsed.value->find("set");
        if (set == nullptr || !set->is_object()) {
            keys.push_back("!" + file + ": no \"set\" object");
            continue;
        }
        for (const mods::JsonMember& m : set->members) {
            keys.push_back(m.key);
        }
    }
    return rule_key_cache_.emplace(package.hash, std::move(keys)).first->second;
}

std::vector<std::string> ModsPage::detail_lines(std::size_t columns) const {
    const Language L = language_;
    std::vector<std::string> paragraphs;  // UTF-8
    const ModRow* row = current();
    if (row == nullptr) {
        paragraphs.push_back(tr(L, {"Keine Mods installiert. Mods kommen in den Mods-Ordner (Knopf unten).",
                                    "No mods installed. Put mods into the mods folder (button below)."}));
        if (mods_ == nullptr || mods_->loaded() == nullptr) {
            paragraphs.push_back(tr(L, {"Der Mods-Ordner konnte nicht gelesen werden, siehe Logdatei.",
                                        "The mods folder could not be read, see the log file."}));
        }
    } else {
        paragraphs.push_back(row->name + (row->version.empty() ? std::string{} : " " + row->version));
        const mods::ModManifest* m =
            row->package != nullptr && row->package->manifest ? &*row->package->manifest : nullptr;
        if (m != nullptr) {
            const std::string authors = join(m->authors);
            paragraphs.push_back(tr(L, {"Autor: ", "Author: "}) + (authors.empty() ? "?" : authors));
            paragraphs.push_back(tr(L, {"Lizenz: ", "Licence: "}) + m->license);
        }
        static constexpr std::array<Tr, 5> kStateText{{{"Status: an", "Status: on"},
                                                       {"Status: aus", "Status: off"},
                                                       {"Status: Fehler", "Status: error"},
                                                       {"Status: nicht kompatibel", "Status: incompatible"},
                                                       {"Status: Abhaengigkeit fehlt", "Status: missing dependency"}}};
        std::string status = tr(L, kStateText[static_cast<std::size_t>(row->state)]);
        if (!row->reason.empty()) {
            status += " - " + row->reason;
        }
        paragraphs.push_back(std::move(status));
        if (const std::size_t n = extras().size(); n > 0) {
            paragraphs.push_back(std::format("{}{}{}", tr(L, {"Extras: ", "Extras: "}), n,
                                             tr(L, {" Eintraege (Knopf EXTRAS)", " entries (button EXTRAS)"})));
        }
        if (!row->file.empty()) {
            paragraphs.push_back(tr(L, {"Datei: ", "File: "}) + row->file);
        }
        if (m != nullptr) {
            if (const std::string_view d = m->description.get(lang_code(L)); !d.empty()) {
                paragraphs.emplace_back();
                paragraphs.emplace_back(d);
            }
            paragraphs.emplace_back();
            std::vector<std::string> errors;
            std::vector<std::string> changes;
            if (!m->contents.rules.empty() && row->package != nullptr) {
                std::vector<std::string> keys;
                for (const std::string& k : rule_keys(*row->package)) {
                    (k.starts_with('!') ? errors : keys).push_back(k.starts_with('!') ? k.substr(1) : k);
                }
                constexpr std::size_t kShown = 8;
                std::string line = tr(L, {"- Regeln: ", "- Rules: "});
                for (std::size_t i = 0; i < keys.size() && i < kShown; ++i) {
                    line += (i == 0 ? "" : ", ") + keys[i];
                }
                if (keys.size() > kShown) {
                    line += std::format(" (+{})", keys.size() - kShown);
                }
                changes.push_back(std::move(line));
            }
            if (!m->contents.assets.empty() && row->package != nullptr) {
                const std::string prefix = m->contents.assets + "/";
                const auto n = std::ranges::count_if(
                    row->package->files, [&](const mods::PackageFile& f) { return f.path.starts_with(prefix); });
                changes.push_back(std::format("{}{} ({} {})", tr(L, {"- Bilder und Klaenge: ", "- Assets: "}),
                                              m->contents.assets, n, tr(L, {"Dateien", "files"})));
            }
            if (!m->contents.maps.empty()) {
                changes.push_back(tr(L, {"- Karten: ", "- Maps: "}) + join(m->contents.maps));
            }
            if (m->contents.scripts) {
                std::vector<std::string> sc;
                if (!m->contents.scripts->sim.empty()) {
                    sc.push_back(tr(L, {"Simulation (", "simulation ("}) + m->contents.scripts->sim + ")");
                }
                if (!m->contents.scripts->ui.empty()) {
                    sc.push_back("UI (" + m->contents.scripts->ui + ")");
                }
                changes.push_back(tr(L, {"- Skripte: ", "- Scripts: "}) + join(sc));
            }
            if (!m->contents.texts.empty()) {
                changes.push_back(tr(L, {"- Texte: ", "- Texts: "}) + m->contents.texts);
            }
            paragraphs.push_back(tr(L, {"Aendert:", "Changes:"}));
            if (changes.empty()) {
                changes.push_back(tr(L, {"- nichts (nur Angaben)", "- nothing (metadata only)"}));
            }
            for (std::string& c : changes) {
                paragraphs.push_back(std::move(c));
            }
            // Rule keys another enabled mod sets too.
            if (row->package != nullptr && !m->contents.rules.empty() && row->enabled) {
                for (const std::string& key : rule_keys(*row->package)) {
                    if (key.starts_with('!')) {
                        continue;
                    }
                    for (const ModRow& other : rows_) {
                        if (&other != row && other.state == ModState::on && other.package != nullptr &&
                            other.package->manifest && !other.package->manifest->contents.rules.empty()) {
                            const auto& ok = rule_keys(*other.package);
                            if (std::ranges::find(ok, key) != ok.end()) {
                                errors.push_back(tr(L, {"Regel ", "Rule "}) + key +
                                                 tr(L, {" setzt auch ", " is also set by "}) + other.id);
                            }
                        }
                    }
                }
            }
            if (!m->dependencies.empty()) {
                std::vector<std::string> deps;
                for (const mods::Dependency& d : m->dependencies) {
                    deps.push_back(d.id + " " + d.range.text() +
                                   (d.optional ? tr(L, {" (optional)", " (optional)"}) : ""));
                }
                paragraphs.push_back(tr(L, {"Braucht: ", "Needs: "}) + join(deps));
            }
            if (!m->conflicts.empty()) {
                std::vector<std::string> cs;
                for (const mods::Conflict& c : m->conflicts) {
                    cs.push_back(c.id + " " + c.range.text());
                }
                paragraphs.push_back(tr(L, {"Konflikt mit: ", "Conflicts with: "}) + join(cs));
            }
            for (const std::string& e : errors) {
                paragraphs.push_back(tr(L, {"! ", "! "}) + e);
            }
            paragraphs.emplace_back();
            paragraphs.push_back(row->game_affecting
                                     ? tr(L, {"Aendert das Spiel selbst: Aenderungen gelten erst im naechsten neuen "
                                              "Spiel.",
                                              "Changes the game itself: changes apply to the next new game only."})
                                     : tr(L, {"Nur Aussehen und Klang: Aenderungen gelten sofort.",
                                              "Cosmetic only: changes apply at once."}));
        }
        if (row->package != nullptr && !row->package->errors.empty()) {
            paragraphs.emplace_back();
            paragraphs.push_back(tr(L, {"Pruefung:", "Validation:"}));
            constexpr std::size_t kMaxErrors = 12;
            for (std::size_t i = 0; i < row->package->errors.size() && i < kMaxErrors; ++i) {
                paragraphs.push_back("- " + row->package->errors[i].to_string());
            }
            if (row->package->errors.size() > kMaxErrors) {
                paragraphs.push_back(std::format("(+{})", row->package->errors.size() - kMaxErrors));
            }
        }
    }
    std::vector<std::string> lines;
    for (const std::string& p : paragraphs) {
        for (std::string& l : wrap_text(game_text(p), columns)) {
            lines.push_back(std::move(l));
        }
    }
    return lines;
}

std::vector<scripting::ExtrasEntry> ModsPage::extras() const {
    std::vector<scripting::ExtrasEntry> out;
    if (const ModRow* row = current()) {
        for (const scripting::ExtrasEntry& e : extras_) {
            if (e.mod == row->id) {
                out.push_back(e);
            }
        }
    }
    return out;
}

bool ModsPage::has_extras() const {
    const ModRow* row = current();
    return row != nullptr && std::ranges::any_of(extras_, [row](const auto& e) { return e.mod == row->id; });
}

bool ModsPage::has_settings() const noexcept {
    const ModRow* row = current();
    return row != nullptr && row->package != nullptr && row->package->manifest &&
           !row->package->manifest->settings.empty();
}

ModSettingValue ModsPage::effective_setting(const std::string& mod, const mods::Setting& s) const {
    ModSettingValue def;
    switch (s.type) {
        case mods::Setting::Type::boolean:
            def = s.default_bool;
            break;
        case mods::Setting::Type::integer:
            def = s.default_int;
            break;
        case mods::Setting::Type::choice:
            def = s.default_choice;
            break;
    }
    if (const auto m = choices_.defaults.find(mod); m != choices_.defaults.end()) {
        if (const auto v = m->second.find(s.id); v != m->second.end() && v->second.index() == def.index()) {
            return v->second;
        }
    }
    return def;
}

std::string ModsPage::settings_value_text(const mods::Setting&, const ModSettingValue& v) const {
    if (const bool* b = std::get_if<bool>(&v)) {
        return *b ? tr(language_, {"AN", "ON"}) : tr(language_, {"AUS", "OFF"});
    }
    if (const std::int64_t* n = std::get_if<std::int64_t>(&v)) {
        return std::to_string(*n);
    }
    return std::get<std::string>(v);
}

std::vector<ModSettingRow> ModsPage::setting_rows() const {
    std::vector<ModSettingRow> out;
    if (!has_settings()) {
        return out;
    }
    const ModRow& row = *current();
    for (const mods::Setting& s : row.package->manifest->settings) {
        const std::string_view n = s.name.get(lang_code(language_));
        out.push_back({.id = s.id,
                       .name = n.empty() ? s.id : std::string{n},
                       .value = settings_value_text(s, effective_setting(row.id, s))});
    }
    return out;
}

bool ModsPage::step_setting(std::size_t index, int delta) {
    if (!has_settings()) {
        return false;
    }
    const ModRow row = *current();
    if (locked(row)) {
        message_ = tr(language_, {"Laufendes Spiel: Einstellungen dieses Mods gelten erst im naechsten neuen Spiel.",
                                  "Running game: this mod's settings apply to the next new game only."});
        return false;
    }
    const auto& settings = row.package->manifest->settings;
    if (index >= settings.size()) {
        return false;
    }
    const mods::Setting& s = settings[index];
    ModSettingValue v = effective_setting(row.id, s);
    switch (s.type) {
        case mods::Setting::Type::boolean:
            v = !std::get<bool>(v);
            break;
        case mods::Setting::Type::integer: {
            std::int64_t n = std::get<std::int64_t>(v) + delta;
            if (s.min && s.max && n > *s.max) {
                n = *s.min;
            } else if (s.min && s.max && n < *s.min) {
                n = *s.max;
            }
            if (s.min) {
                n = std::max(n, *s.min);
            }
            if (s.max) {
                n = std::min(n, *s.max);
            }
            v = n;
            break;
        }
        case mods::Setting::Type::choice: {
            if (s.choices.empty()) {
                return false;
            }
            const auto it = std::ranges::find(s.choices, std::get<std::string>(v));
            const auto n = static_cast<std::ptrdiff_t>(s.choices.size());
            const std::ptrdiff_t at = it == s.choices.end() ? 0 : it - s.choices.begin();
            v = s.choices[static_cast<std::size_t>(((at + delta) % n + n) % n)];
            break;
        }
    }
    auto& per_mod = choices_.defaults[row.id];
    const bool is_default = (s.type == mods::Setting::Type::boolean && std::get<bool>(v) == s.default_bool) ||
                            (s.type == mods::Setting::Type::integer && std::get<std::int64_t>(v) == s.default_int) ||
                            (s.type == mods::Setting::Type::choice && std::get<std::string>(v) == s.default_choice);
    if (is_default) {
        per_mod.erase(s.id);
    } else {
        per_mod[s.id] = v;
    }
    if (per_mod.empty()) {
        choices_.defaults.erase(row.id);
    }
    if (row.game_affecting) {
        game_changed_ = true;
    }
    message_.clear();
    OA4_LOG_INFO("mods", "manager: '{}' setting '{}' = {}", row.id, s.id, settings_value_text(s, v));
    return true;
}

// --- window ------------------------------------------------------------------------------------------------------

namespace {

constexpr int kListSlots = 12;
constexpr std::int32_t kRowH = 18;
constexpr std::int32_t kListX = 16;
constexpr std::int32_t kListY = 34;
constexpr std::int32_t kListW = 230;
constexpr std::int32_t kArrowW = 18;
constexpr std::int32_t kDetailX = 272;
constexpr std::int32_t kDetailW = 292;
constexpr std::int32_t kDetailH = kListSlots * kRowH;
constexpr std::size_t kDetailCols = (kDetailW - 8) / 8;
constexpr int kDetailSlots = (kDetailH - 4) / 16;
constexpr std::int32_t kButtonY = 306;
constexpr std::int32_t kButton2Y = 332;
constexpr std::size_t kNameCols = 18;

constexpr std::int32_t kIdRow = 1000;  // + slot
constexpr std::int32_t kIdListUp = 1020;
constexpr std::int32_t kIdListDown = 1021;
constexpr std::int32_t kIdDetailUp = 1022;
constexpr std::int32_t kIdDetailDown = 1023;
constexpr std::int32_t kIdToggle = 1030;
constexpr std::int32_t kIdUp = 1031;
constexpr std::int32_t kIdDown = 1032;
constexpr std::int32_t kIdSettings = 1033;
constexpr std::int32_t kIdFolder = 1034;
constexpr std::int32_t kIdOk = 1035;
constexpr std::int32_t kIdBack = 1036;
constexpr std::int32_t kIdOnline = 1037;
// Online page (mod index)
constexpr std::int32_t kIdUrlField = 1040;
constexpr std::int32_t kIdKeyField = 1041;
constexpr std::int32_t kIdOnlineToggle = 1042;
constexpr std::int32_t kIdCheck = 1043;
constexpr std::int32_t kIdInstall = 1044;
constexpr std::int32_t kIdPaste = 1045;
constexpr std::int32_t kIdClear = 1046;
constexpr std::int32_t kIdDone = 1047;
constexpr int kOnlineSlots = 9;
constexpr std::int32_t kOnlineListY = 80;
constexpr std::int32_t kOnlineH = kOnlineSlots * kRowH;
constexpr int kOnlineDetailSlots = (kOnlineH - 4) / 16;
constexpr std::int32_t kFieldX = 112;
constexpr std::int32_t kFieldW = 470;
constexpr std::size_t kFieldCols = (kFieldW - 8) / 8;
constexpr std::uint16_t kKeyBackspace = 8;
constexpr std::uint16_t kKeyEnter = 13;
constexpr std::int32_t kIdExtras = 1038;
constexpr std::int32_t kIdSupport = 1039;

struct Ui {
    ModsPage* page = nullptr;
    ModsHooks hooks;
    render::Point at{};
    bool settings_mode = false;
    bool extras_mode = false;            // the selected mod's Extras entries (running game)
    int first = 0;                       // first visible row of the list / settings / entries
    int setting_sel = 0;                 // selected setting in settings mode
    int extras_sel = 0;                  // selected entry in extras mode
    int detail_first = 0;                // first visible details line
    std::unique_ptr<OnlinePage> online;  // created when the Online page is first opened
    bool online_mode = false;
};

std::string state_tag(ModState s, Language lang) {
    static constexpr std::array<Tr, 5> kTags{
        {{"AN", "ON"}, {"AUS", "OFF"}, {"FEHLER", "ERROR"}, {"INKOMPAT.", "INCOMPAT."}, {"ABH.FEHLT", "MISSING"}}};
    return game_text(tr(lang, kTags[static_cast<std::size_t>(s)]));
}

void clamp_scroll(Ui& ui) {
    if (ui.online_mode && ui.online) {
        const OnlinePage& o = *ui.online;
        const int total = static_cast<int>(o.rows().size());
        ui.first = std::clamp(ui.first, 0, std::max(0, total - kOnlineSlots));
        if (o.selected() >= 0) {
            if (o.selected() < ui.first) {
                ui.first = o.selected();
            } else if (o.selected() >= ui.first + kOnlineSlots) {
                ui.first = o.selected() - kOnlineSlots + 1;
            }
        }
        const auto lines = static_cast<int>(o.detail_lines(kDetailCols).size());
        ui.detail_first = std::clamp(ui.detail_first, 0, std::max(0, lines - kOnlineDetailSlots));
        return;
    }
    int total = static_cast<int>(ui.page->rows().size());
    int sel = ui.page->selected();
    if (ui.settings_mode) {
        total = static_cast<int>(ui.page->setting_rows().size());
        sel = ui.setting_sel;
    } else if (ui.extras_mode) {
        total = static_cast<int>(ui.page->extras().size());
        ui.extras_sel = std::clamp(ui.extras_sel, 0, std::max(0, total - 1));
        sel = ui.extras_sel;
    }
    ui.first = std::clamp(ui.first, 0, std::max(0, total - kListSlots));
    if (sel >= 0) {
        if (sel < ui.first) {
            ui.first = sel;
        } else if (sel >= ui.first + kListSlots) {
            ui.first = sel - kListSlots + 1;
        }
    }
    const auto lines = static_cast<int>(ui.page->detail_lines(kDetailCols).size());
    ui.detail_first = std::clamp(ui.detail_first, 0, std::max(0, lines - kDetailSlots));
}

std::vector<WindowButton> make_buttons(Ui& ui) {
    const Language L = ui.page->language();
    const auto label = [&](const Tr& t) { return game_text(tr(L, t)); };
    std::vector<WindowButton> b;
    if (ui.online_mode && ui.online) {
        const OnlinePage& o = *ui.online;
        b.push_back({.id = kIdUrlField, .rect = {kFieldX, 34, kFieldW, 18}});
        b.push_back({.id = kIdKeyField, .rect = {kFieldX, 56, kFieldW, 18}});
        if (o.editing() != OnlinePage::Field::none) {
            b.push_back({.id = kIdPaste, .rect = {16, kButtonY, 120, 22}, .label = label({"EINFUEGEN", "PASTE"})});
            b.push_back({.id = kIdClear, .rect = {142, kButtonY, 120, 22}, .label = label({"LOESCHEN", "CLEAR"})});
            b.push_back({.id = kIdDone, .rect = {462, kButtonY, 120, 22}, .label = label({"FERTIG", "DONE"})});
            return b;
        }
        const std::size_t n = o.rows().size();
        for (std::size_t i = 0; i < static_cast<std::size_t>(kOnlineSlots); ++i) {
            if (static_cast<std::size_t>(ui.first) + i >= n) {
                break;
            }
            b.push_back({.id = kIdRow + static_cast<std::int32_t>(i),
                         .rect = {kListX, kOnlineListY + kRowH * static_cast<std::int32_t>(i), kListW, kRowH - 2}});
        }
        b.push_back(
            {.id = kIdListUp, .rect = {kListX + kListW + 2, kOnlineListY, kArrowW, kRowH}, .arrow = ButtonArrow::up});
        b.push_back({.id = kIdListDown,
                     .rect = {kListX + kListW + 2, kOnlineListY + kOnlineH - kRowH, kArrowW, kRowH},
                     .arrow = ButtonArrow::down});
        b.push_back({.id = kIdDetailUp,
                     .rect = {kDetailX + kDetailW + 2, kOnlineListY, kArrowW, kRowH},
                     .arrow = ButtonArrow::up});
        b.push_back({.id = kIdDetailDown,
                     .rect = {kDetailX + kDetailW + 2, kOnlineListY + kOnlineH - kRowH, kArrowW, kRowH},
                     .arrow = ButtonArrow::down});
        b.push_back({.id = kIdBack, .rect = {16, kButtonY, 96, 22}, .label = label({"ZURUECK", "BACK"})});
        b.push_back({.id = kIdOnlineToggle,
                     .rect = {118, kButtonY, 120, 22},
                     .label = o.settings().enabled ? label({"ONLINE: AN", "ONLINE: ON"})
                                                   : label({"ONLINE: AUS", "ONLINE: OFF"})});
        b.push_back({.id = kIdCheck, .rect = {244, kButtonY, 96, 22}, .label = label({"PRUEFEN", "CHECK"})});
        b.push_back({.id = kIdInstall, .rect = {346, kButtonY, 120, 22}, .label = label({"INSTALLIEREN", "INSTALL"})});
        b.push_back({.id = kIdOk, .rect = {518, kButtonY, 64, 22}, .label = label({"OK", "OK"})});
        return b;
    }
    if (ui.settings_mode) {
        const std::size_t n = ui.page->setting_rows().size();
        for (std::size_t i = 0; i < n && i < static_cast<std::size_t>(kListSlots); ++i) {
            b.push_back({.id = kIdRow + static_cast<std::int32_t>(i),
                         .rect = {kListX + 360, kListY + kRowH * static_cast<std::int32_t>(i), 190, kRowH - 2}});
        }
        b.push_back({.id = kIdBack, .rect = {16, kButtonY, 120, 22}, .label = label({"ZURUECK", "BACK"})});
        b.push_back({.id = kIdOk, .rect = {518, kButtonY, 64, 22}, .label = label({"OK", "OK"})});
        return b;
    }
    if (ui.extras_mode) {
        const std::size_t n = ui.page->extras().size();
        for (std::size_t i = 0; i < static_cast<std::size_t>(kListSlots); ++i) {
            if (static_cast<std::size_t>(ui.first) + i >= n) {
                break;
            }
            b.push_back({.id = kIdRow + static_cast<std::int32_t>(i),
                         .rect = {kListX, kListY + kRowH * static_cast<std::int32_t>(i), 546, kRowH - 2}});
        }
        b.push_back({.id = kIdBack, .rect = {16, kButtonY, 120, 22}, .label = label({"ZURUECK", "BACK"})});
        b.push_back({.id = kIdOk, .rect = {518, kButtonY, 64, 22}, .label = label({"OK", "OK"})});
        return b;
    }
    const std::size_t n = ui.page->rows().size();
    for (std::size_t i = 0; i < static_cast<std::size_t>(kListSlots); ++i) {
        if (static_cast<std::size_t>(ui.first) + i >= n) {
            break;
        }
        b.push_back({.id = kIdRow + static_cast<std::int32_t>(i),
                     .rect = {kListX, kListY + kRowH * static_cast<std::int32_t>(i), kListW, kRowH - 2}});
    }
    b.push_back({.id = kIdListUp, .rect = {kListX + kListW + 2, kListY, kArrowW, kRowH}, .arrow = ButtonArrow::up});
    b.push_back({.id = kIdListDown,
                 .rect = {kListX + kListW + 2, kListY + kDetailH - kRowH, kArrowW, kRowH},
                 .arrow = ButtonArrow::down});
    b.push_back(
        {.id = kIdDetailUp, .rect = {kDetailX + kDetailW + 2, kListY, kArrowW, kRowH}, .arrow = ButtonArrow::up});
    b.push_back({.id = kIdDetailDown,
                 .rect = {kDetailX + kDetailW + 2, kListY + kDetailH - kRowH, kArrowW, kRowH},
                 .arrow = ButtonArrow::down});
    b.push_back({.id = kIdToggle, .rect = {16, kButtonY, 96, 22}, .label = label({"EIN/AUS", "ON/OFF"})});
    b.push_back({.id = kIdUp, .rect = {118, kButtonY, 40, 22}, .arrow = ButtonArrow::up, .scrolls = false});
    b.push_back({.id = kIdDown, .rect = {164, kButtonY, 40, 22}, .arrow = ButtonArrow::down, .scrolls = false});
    b.push_back({.id = kIdSettings, .rect = {210, kButtonY, 136, 22}, .label = label({"EINSTELLUNGEN", "SETTINGS"})});
    b.push_back({.id = kIdFolder, .rect = {352, kButtonY, 80, 22}, .label = label({"ORDNER", "FOLDER"})});
    if (ui.hooks.make_online) {
        b.push_back({.id = kIdOnline, .rect = {438, kButtonY, 74, 22}, .label = label({"ONLINE", "ONLINE"})});
    }
    b.push_back({.id = kIdOk, .rect = {518, kButtonY, 64, 22}, .label = label({"OK", "OK"})});
    if (ui.page->has_extras()) {
        b.push_back({.id = kIdExtras, .rect = {16, kButton2Y, 96, 22}, .label = label({"EXTRAS", "EXTRAS"})});
    }
    b.push_back(
        {.id = kIdSupport, .rect = {118, kButton2Y, 160, 22}, .label = label({"SUPPORT-PAKET", "SUPPORT BUNDLE"})});
    return b;
}

ModalWindow make_window(const std::shared_ptr<Ui>& ui);

void refresh(const std::shared_ptr<Ui>& ui) {
    clamp_scroll(*ui);
    if (ui->hooks.refresh) {
        ui->hooks.refresh(make_window(ui));
    }
}

void changed(const std::shared_ptr<Ui>& ui) {
    if (ui->hooks.changed) {
        ui->hooks.changed(ui->page->choices());
    }
}

// Hands what the Online page changed to the game: its settings (openA4.json) and newly installed packages.
void online_effects(const std::shared_ptr<Ui>& ui) {
    if (!ui->online) {
        return;
    }
    if (ui->online->take_settings_changed() && ui->hooks.online_settings) {
        ui->hooks.online_settings(ui->online->settings());
    }
    if (ui->online->take_installed() && ui->hooks.installed) {
        ui->hooks.installed();
    }
}

WindowAction online_click(const std::shared_ptr<Ui>& ui, std::int32_t id) {
    OnlinePage& o = *ui->online;
    if (id == kIdOk) {
        return WindowAction::close;
    }
    if (id == kIdUrlField || id == kIdKeyField) {
        o.finish_edit();
        o.edit(id == kIdUrlField ? OnlinePage::Field::url : OnlinePage::Field::key);
    } else if (id == kIdPaste) {
        if (ui->hooks.clipboard) {
            o.paste(ui->hooks.clipboard());
        }
    } else if (id == kIdClear) {
        while (!o.edit_text().empty()) {
            o.backspace();
        }
    } else if (id == kIdDone) {
        o.finish_edit();
    } else if (id >= kIdRow && id < kIdRow + kOnlineSlots) {
        o.select(ui->first + (id - kIdRow));
        ui->detail_first = 0;
    } else if (id == kIdListUp || id == kIdListDown) {
        ui->first += id == kIdListUp ? -3 : 3;
    } else if (id == kIdDetailUp || id == kIdDetailDown) {
        ui->detail_first += id == kIdDetailUp ? -3 : 3;
    } else if (id == kIdOnlineToggle) {
        o.toggle_enabled();
    } else if (id == kIdCheck) {
        o.check();
    } else if (id == kIdInstall) {
        o.install();
    } else if (id == kIdBack) {
        o.finish_edit();
        ui->online_mode = false;
        ui->first = std::max(0, ui->page->selected() - kListSlots + 1);
        ui->detail_first = 0;
    }
    online_effects(ui);
    refresh(ui);
    return WindowAction::redraw;
}

WindowAction online_key(const std::shared_ptr<Ui>& ui, std::uint16_t code) {
    OnlinePage& o = *ui->online;
    if (o.editing() != OnlinePage::Field::none) {
        if (code == kKeyEnter) {
            o.finish_edit();
        } else if (code == kKeyBackspace) {
            o.backspace();
        } else if (code >= 0x20 && code < 0x7F) {
            o.type(static_cast<char>(code));
        } else {
            return WindowAction::keep;
        }
        online_effects(ui);
        refresh(ui);
        return WindowAction::redraw;
    }
    const char c = static_cast<char>(code < 0x80 ? std::tolower(static_cast<int>(code)) : 0);
    switch (c) {
        case 'b':
        case 'n':
            o.select_step(c == 'b' ? -1 : 1);
            ui->detail_first = 0;
            break;
        case 'c':
            return online_click(ui, kIdCheck);
        case 'i':
            return online_click(ui, kIdInstall);
        case 'q':
            return online_click(ui, kIdBack);
        case '-':
            ui->detail_first -= 3;
            break;
        case '+':
        case '=':
            ui->detail_first += 3;
            break;
        default:
            return WindowAction::keep;
    }
    refresh(ui);
    return WindowAction::redraw;
}

WindowAction click(const std::shared_ptr<Ui>& ui, std::int32_t id) {
    if (ui->online_mode && ui->online) {
        return online_click(ui, id);
    }
    ModsPage& page = *ui->page;
    if (id == kIdOnline && ui->hooks.make_online) {
        if (!ui->online) {
            ui->online = ui->hooks.make_online();
        }
        ui->online_mode = ui->online != nullptr;
        ui->first = 0;
        ui->detail_first = 0;
        refresh(ui);
        return WindowAction::redraw;
    }
    if (id == kIdOk) {
        return WindowAction::close;
    }
    if (id >= kIdRow && id < kIdRow + kListSlots) {
        const int idx = ui->first + (id - kIdRow);
        if (ui->extras_mode) {
            const std::vector<scripting::ExtrasEntry> entries = page.extras();
            if (idx >= 0 && idx < static_cast<int>(entries.size()) && ui->hooks.activate_extras) {
                OA4_LOG_INFO("mods", "manager: Extras entry {} of '{}' chosen",
                             entries[static_cast<std::size_t>(idx)].id, entries[static_cast<std::size_t>(idx)].mod);
                ui->hooks.activate_extras(entries[static_cast<std::size_t>(idx)].id);
                return WindowAction::close;  // the callback runs once the window is gone (its dialogs need the room)
            }
        } else if (ui->settings_mode) {
            ui->setting_sel = idx;
            if (page.step_setting(static_cast<std::size_t>(idx), 1)) {
                changed(ui);
            }
        } else {
            page.select(idx);
            ui->detail_first = 0;
        }
    } else if (id == kIdListUp || id == kIdListDown) {
        ui->first += id == kIdListUp ? -3 : 3;
    } else if (id == kIdDetailUp || id == kIdDetailDown) {
        ui->detail_first += id == kIdDetailUp ? -3 : 3;
    } else if (id == kIdToggle) {
        if (page.toggle()) {
            changed(ui);
        }
    } else if (id == kIdUp || id == kIdDown) {
        if (page.move(id == kIdUp ? -1 : 1)) {
            changed(ui);
        }
    } else if (id == kIdSettings) {
        if (page.has_settings()) {
            ui->settings_mode = true;
            ui->setting_sel = 0;
            ui->first = 0;
        } else {
            ui->settings_mode = false;
        }
    } else if (id == kIdFolder) {
        const bool ok = ui->hooks.open_folder && ui->hooks.open_folder();
        if (!ok) {
            OA4_LOG_WARN("mods", "manager: the mods folder could not be opened");
        }
    } else if (id == kIdExtras) {
        if (page.has_extras()) {
            ui->extras_mode = true;
            ui->settings_mode = false;
            ui->extras_sel = 0;
            ui->first = 0;
        }
    } else if (id == kIdSupport) {
        if (ui->hooks.support_bundle) {
            ui->hooks.support_bundle();
            return WindowAction::close;  // the game writes the bundle and shows where in a window of its own
        }
        OA4_LOG_WARN("mods", "manager: support bundle not available here");
    } else if (id == kIdBack) {
        ui->settings_mode = false;
        ui->extras_mode = false;
        ui->first = std::max(0, page.selected() - kListSlots + 1);
    }
    refresh(ui);
    return WindowAction::redraw;
}

WindowAction key(const std::shared_ptr<Ui>& ui, std::uint16_t code) {
    if (ui->online_mode && ui->online) {
        return online_key(ui, code);
    }
    ModsPage& page = *ui->page;
    const char c = static_cast<char>(code < 0x80 ? std::tolower(static_cast<int>(code)) : 0);
    if (ui->extras_mode) {
        const int n = static_cast<int>(page.extras().size());
        if (c == 'b' || c == 'n') {
            ui->extras_sel = std::clamp(ui->extras_sel + (c == 'b' ? -1 : 1), 0, std::max(0, n - 1));
        } else if (c == ' ' || c == 'e') {
            if (n > 0) {
                return click(ui, kIdRow + ui->extras_sel - ui->first);
            }
        } else if (c == 'q') {
            ui->extras_mode = false;
        } else {
            return WindowAction::keep;
        }
        refresh(ui);
        return WindowAction::redraw;
    }
    if (ui->settings_mode) {
        const int n = static_cast<int>(page.setting_rows().size());
        if (c == 'b' || c == 'n') {
            ui->setting_sel = std::clamp(ui->setting_sel + (c == 'b' ? -1 : 1), 0, std::max(0, n - 1));
        } else if (c == ' ' || c == 'e' || c == '+' || c == '=' || c == '-') {
            if (page.step_setting(static_cast<std::size_t>(ui->setting_sel), c == '-' ? -1 : 1)) {
                changed(ui);
            }
        } else if (c == 'q') {
            ui->settings_mode = false;
        } else {
            return WindowAction::keep;
        }
        refresh(ui);
        return WindowAction::redraw;
    }
    switch (c) {
        case 'b':
            page.select_step(-1);
            ui->detail_first = 0;
            break;
        case 'n':
            page.select_step(1);
            ui->detail_first = 0;
            break;
        case ' ':
        case 'e':
            return click(ui, kIdToggle);
        case 'u':
            return click(ui, kIdUp);
        case 'd':
            return click(ui, kIdDown);
        case 's':
            return click(ui, kIdSettings);
        case 'o':
            return click(ui, kIdFolder);
        case 'w':  // "web": the Online page
            return click(ui, kIdOnline);
        case 'x':
            return click(ui, kIdExtras);
        case 'p':
            return click(ui, kIdSupport);
        case '-':
            ui->detail_first -= 3;
            break;
        case '+':
        case '=':
            ui->detail_first += 3;
            break;
        default:
            return WindowAction::keep;
    }
    refresh(ui);
    return WindowAction::redraw;
}

void paint_list(Ui& ui, ui::Canvas& c, const ui::FmtFonts& f, render::Point o) {
    const ModsPage& page = *ui.page;
    const Language L = page.language();
    const auto& rows = page.rows();
    if (rows.empty()) {
        draw_label(c, f, {o.x + kListX + 4, o.y + kListY + 2},
                   game_text(tr(L, {"KEINE MODS GEFUNDEN", "NO MODS FOUND"})));
    }
    for (int slot = 0; slot < kListSlots; ++slot) {
        const auto idx = static_cast<std::size_t>(ui.first + slot);
        if (idx >= rows.size()) {
            break;
        }
        const ModRow& r = rows[idx];
        const std::int32_t y = o.y + kListY + kRowH * slot;
        std::string name = game_text(r.name);
        if (name.size() > kNameCols) {
            name = name.substr(0, kNameCols - 2) + "..";
        }
        draw_label(c, f, {o.x + kListX + 12, y + 1}, name);
        draw_label_right(c, f, o.x + kListX + kListW - 4, y + 1, state_tag(r.state, L));
        if (static_cast<int>(idx) == page.selected()) {  // keyboard / mouse row marker (like the rules page)
            for (std::int32_t i = 0; i < 4; ++i) {
                c.box(o.x + kListX + 2 + i, y + 4 + i, o.x + kListX + 2 + i, y + 11 - i, ui::colour::black);
            }
        }
    }
}

void paint_settings(Ui& ui, ui::Canvas& c, const ui::FmtFonts& f, render::Point o) {
    const std::vector<ModSettingRow> rows = ui.page->setting_rows();
    for (int slot = 0; slot < kListSlots; ++slot) {
        const auto idx = static_cast<std::size_t>(ui.first + slot);
        if (idx >= rows.size()) {
            break;
        }
        const std::int32_t y = o.y + kListY + kRowH * slot;
        std::string name = game_text(rows[idx].name);
        if (name.size() > 44) {
            name = name.substr(0, 42) + "..";
        }
        draw_label(c, f, {o.x + kListX + 12, y + 1}, name);
        draw_label_right(c, f, o.x + kListX + 360 + 186, y + 1, game_text(rows[idx].value));
        if (static_cast<int>(idx) == ui.setting_sel) {
            for (std::int32_t i = 0; i < 4; ++i) {
                c.box(o.x + kListX + 2 + i, y + 4 + i, o.x + kListX + 2 + i, y + 11 - i, ui::colour::black);
            }
        }
    }
}

std::string online_tag(mods::OfferState s, Language lang) {
    static constexpr std::array<Tr, 5> kTags{{{"NEU", "NEW"},
                                              {"UPDATE", "UPDATE"},
                                              {"INSTALL.", "INSTALLED"},
                                              {"ORDNER", "FOLDER"},
                                              {"INKOMPAT.", "INCOMPAT."}}};
    return game_text(tr(lang, kTags[static_cast<std::size_t>(s)]));
}

// A text field: its value (the end of it while editing, with a cursor) in a white box.
void paint_field(ui::Canvas& c, const ui::FmtFonts& f, render::Point o, std::int32_t y, std::string_view label,
                 std::string value, bool editing) {
    draw_label(c, f, {o.x + 16, o.y + y + 1}, game_text(label));
    draw_value_box(c, {o.x + kFieldX, o.y + y, kFieldW, 18});
    if (editing) {
        value += "_";  // the game font's arrow marks the cursor
        if (value.size() > kFieldCols) {
            value = value.substr(value.size() - kFieldCols);
        }
        draw_label(c, f, {o.x + kFieldX + 4, o.y + y + 1}, to_game_text(value));
        return;
    }
    if (value.size() > kFieldCols) {
        value = value.substr(0, kFieldCols - 2) + "..";
    }
    draw_label(c, f, {o.x + kFieldX + 4, o.y + y + 1}, to_game_text(value));
}

void paint_online(Ui& ui, ui::Canvas& c, const ui::FmtFonts& f, render::Point o) {
    const OnlinePage& page = *ui.online;
    const Language L = page.language();
    const bool edit_url = page.editing() == OnlinePage::Field::url;
    const bool edit_key = page.editing() == OnlinePage::Field::key;
    paint_field(c, f, o, 34, tr(L, {"ADRESSE", "ADDRESS"}), edit_url ? page.edit_text() : page.settings().url,
                edit_url);
    std::string key = edit_key ? page.edit_text() : page.settings().public_key;
    paint_field(c, f, o, 56, tr(L, {"SCHLUESSEL", "KEY"}), key, edit_key);

    const auto& rows = page.rows();
    for (int slot = 0; slot < kOnlineSlots; ++slot) {
        const auto idx = static_cast<std::size_t>(ui.first + slot);
        if (idx >= rows.size()) {
            break;
        }
        const OnlineRow& r = rows[idx];
        const std::int32_t y = o.y + kOnlineListY + kRowH * slot;
        std::string name = game_text(r.name.empty() ? r.id : r.name);
        if (name.size() > kNameCols) {
            name = name.substr(0, kNameCols - 2) + "..";
        }
        draw_label(c, f, {o.x + kListX + 12, y + 1}, name);
        draw_label_right(c, f, o.x + kListX + kListW - 4, y + 1, online_tag(r.state, L));
        if (static_cast<int>(idx) == page.selected()) {
            for (std::int32_t i = 0; i < 4; ++i) {
                c.box(o.x + kListX + 2 + i, y + 4 + i, o.x + kListX + 2 + i, y + 11 - i, ui::colour::black);
            }
        }
    }
    draw_value_box(c, {o.x + kDetailX, o.y + kOnlineListY, kDetailW, kOnlineH});
    const std::vector<std::string> lines = page.detail_lines(kDetailCols);
    for (int i = 0; i < kOnlineDetailSlots; ++i) {
        const auto at = static_cast<std::size_t>(ui.detail_first + i);
        if (at >= lines.size()) {
            break;
        }
        draw_label(c, f, {o.x + kDetailX + 4, o.y + kOnlineListY + 2 + 16 * i}, lines[at]);
    }
    const auto line = [&](std::int32_t y, std::string text) {
        if (text.size() > 71) {
            text = text.substr(0, 69) + "..";
        }
        draw_label(c, f, {o.x + 16, o.y + y}, game_text(text));
    };
    line(250, page.message());
    if (page.busy()) {
        line(266, std::format("{} {} KB", tr(L, {"Empfangen:", "Received:"}), page.progress() / 1024));
    } else {
        line(266, page.index_line());
    }
    line(282, page.editing() != OnlinePage::Field::none
                  ? tr(L, {"Tippen oder EINFUEGEN, EINGABE fertig", "Type or PASTE, ENTER when done"})
                  : tr(L, {"B/N Mod, C pruefen, I installieren, Q zurueck, +/- Text",
                           "B/N mod, C check, I install, Q back, +/- text"}));
}

void paint_extras(Ui& ui, ui::Canvas& c, const ui::FmtFonts& f, render::Point o) {
    const std::vector<scripting::ExtrasEntry> entries = ui.page->extras();
    for (int slot = 0; slot < kListSlots; ++slot) {
        const auto idx = static_cast<std::size_t>(ui.first + slot);
        if (idx >= entries.size()) {
            break;
        }
        const std::int32_t y = o.y + kListY + kRowH * slot;
        std::string label = game_text(entries[idx].label);
        if (label.size() > 66) {
            label = label.substr(0, 64) + "..";
        }
        draw_label(c, f, {o.x + kListX + 12, y + 1}, label);
        if (static_cast<int>(idx) == ui.extras_sel) {
            for (std::int32_t i = 0; i < 4; ++i) {
                c.box(o.x + kListX + 2 + i, y + 4 + i, o.x + kListX + 2 + i, y + 11 - i, ui::colour::black);
            }
        }
    }
}

ModalWindow make_window(const std::shared_ptr<Ui>& ui) {
    const Language L = ui->page->language();
    ModalWindow w;
    w.name = "mods";
    w.save_id = kModsWindowId;
    w.rect = {ui->at.x, ui->at.y, kModsWindowSize.w, kModsWindowSize.h};
    std::string caption = tr(L, {"MODS", "MODS"});
    if ((ui->settings_mode || ui->extras_mode) && ui->page->current() != nullptr) {
        caption = (ui->extras_mode ? std::string{"EXTRAS"} : caption) + " - " + ui->page->current()->name;
    }
    if (ui->online_mode) {
        caption += " - ONLINE";
    }
    w.caption = game_text(caption);
    w.buttons = make_buttons(*ui);
    w.paint = [ui](ui::Canvas& c, const ui::FmtFonts& f, render::Point o) {
        if (ui->online_mode && ui->online) {
            paint_online(*ui, c, f, o);
            return;
        }
        const ModsPage& page = *ui->page;
        const Language lang = page.language();
        if (ui->settings_mode) {
            paint_settings(*ui, c, f, o);
        } else if (ui->extras_mode) {
            paint_extras(*ui, c, f, o);
        } else {
            paint_list(*ui, c, f, o);
            draw_value_box(c, {o.x + kDetailX, o.y + kListY, kDetailW, kDetailH});
            const std::vector<std::string> lines = page.detail_lines(kDetailCols);
            for (int i = 0; i < kDetailSlots; ++i) {
                const auto at = static_cast<std::size_t>(ui->detail_first + i);
                if (at >= lines.size()) {
                    break;
                }
                draw_label(c, f, {o.x + kDetailX + 4, o.y + kListY + 2 + 16 * i}, lines[at]);
            }
        }
        std::string note = page.message();
        if (note.empty() && page.running()) {
            note = tr(lang, {"Laufendes Spiel: spielveraendernde Mods sind gesperrt (nur im naechsten neuen Spiel).",
                             "Running game: game-changing mods are locked (next new game only)."});
        } else if (note.empty() && page.game_change_pending()) {
            note =
                tr(lang, {"Aenderungen gelten ab dem naechsten neuen Spiel.", "Changes apply from the next new game."});
        }
        if (page.restart_for_maps() && note.empty()) {
            note = tr(lang, {"Karten neu eingeschalteter Mods erscheinen nach einem Neustart.",
                             "Maps of newly enabled mods appear after a restart."});
        }
        if (note.size() > 71) {
            note = note.substr(0, 71);
        }
        draw_label(c, f, {o.x + 16, o.y + 256}, game_text(note));
        std::string keys = tr(lang, {"B/N Mod, E Ein/Aus, U/D Reihe, S Einstellungen, O Ordner, W Online",
                                     "B/N mod, E on/off, U/D order, S settings, O folder, W online, +/- text"});
        if (ui->settings_mode) {
            keys = tr(lang, {"B/N Zeile, LEER/E/+ weiter, - zurueck, Q zurueck zur Liste",
                             "B/N row, SPACE/E/+ next, - previous, Q back to the list"});
        } else if (ui->extras_mode) {
            keys = tr(lang, {"B/N Eintrag, LEER/E ausfuehren, Q zurueck zur Liste",
                             "B/N entry, SPACE/E run, Q back to the list"});
        }
        draw_label(c, f, {o.x + 16, o.y + 274}, game_text(keys));
        if (!ui->settings_mode && !ui->extras_mode) {
            draw_label(c, f, {o.x + 286, o.y + kButton2Y + 3},
                       game_text(tr(lang, {"X Extras, P Support-Paket", "X extras, P support bundle"})));
        }
    };
    w.on_click = [ui](std::int32_t id) { return click(ui, id); };
    w.on_key = [ui](std::uint16_t code) { return key(ui, code); };
    return w;
}

}  // namespace

ModalWindow build_mods_window(ModsPage& page, const ModsHooks& hooks, render::Point at) {
    auto ui = std::make_shared<Ui>();
    ui->page = &page;
    ui->hooks = hooks;
    ui->at = at;
    clamp_scroll(*ui);
    if (hooks.poll) {
        // The game calls this every frame: finished online jobs (and download progress) refresh the window.
        *hooks.poll = [weak = std::weak_ptr<Ui>(ui)] {
            const auto locked = weak.lock();
            if (!locked || !locked->online || !locked->online->poll()) {
                return false;
            }
            online_effects(locked);
            refresh(locked);
            return true;
        };
    }
    return make_window(ui);
}

}  // namespace oa4::app

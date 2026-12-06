// The Online page of the Mods window (design docs/design/mod-index.md): logic and worker jobs, no drawing.
#include "oa4/app/mod_index_page.hpp"

#include <algorithm>
#include <chrono>
#include <format>
#include <utility>

#include "oa4/content/edition.hpp"
#include "oa4/core/log.hpp"
#include "oa4/mods/mod_setup.hpp"

namespace oa4::app {

namespace {

constexpr std::size_t kMaxUrlChars = mods::kMaxIndexUrlChars;
constexpr std::size_t kMaxKeyChars = 256;

std::string trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n')) {
        s.remove_prefix(1);
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n')) {
        s.remove_suffix(1);
    }
    return std::string{s};
}

// Lines of a pasted text, trimmed, empty ones left out.
std::vector<std::string> lines_of(std::string_view text) {
    std::vector<std::string> out;
    while (!text.empty()) {
        const auto nl = text.find('\n');
        if (std::string line = trim(text.substr(0, nl)); !line.empty()) {
            out.push_back(std::move(line));
        }
        if (nl == std::string_view::npos) {
            break;
        }
        text.remove_prefix(nl + 1);
    }
    return out;
}

bool printable(char c) {
    return c >= 0x20 && c < 0x7F;
}

// The game's font draws '_' as an arrow: show a hyphen (as the installed-mods page does).
std::string game_text(std::string_view utf8) {
    std::string out = to_game_text(utf8);
    std::ranges::replace(out, '_', '-');
    return out;
}

// Word wrap of a UTF-8 text to `columns` characters of the game's encoding; long words are cut.
void wrap(std::string_view utf8, std::size_t columns, std::vector<std::string>& out) {
    const std::string text = game_text(utf8);
    std::string line;
    std::size_t at = 0;
    while (at < text.size()) {
        const auto end = text.find(' ', at);
        std::string word = text.substr(at, end == std::string::npos ? std::string::npos : end - at);
        at = end == std::string::npos ? text.size() : end + 1;
        while (word.size() > columns) {
            if (!line.empty()) {
                out.push_back(std::move(line));
                line.clear();
            }
            out.push_back(word.substr(0, columns));
            word.erase(0, columns);
        }
        if (!line.empty() && line.size() + 1 + word.size() > columns) {
            out.push_back(std::move(line));
            line.clear();
        }
        line += (line.empty() ? "" : " ") + word;
    }
    if (!line.empty()) {
        out.push_back(std::move(line));
    }
}

std::int64_t system_now() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
        .count();
}

// Counts the received bytes for the progress line.
class CountingFetcher final : public mods::Fetcher {
public:
    CountingFetcher(mods::Fetcher& inner, std::atomic<std::uint64_t>& counter) : inner_(inner), counter_(counter) {}
    [[nodiscard]] std::optional<std::string> fetch(std::string_view url, std::uint64_t max_bytes,
                                                   const Sink& sink) override {
        counter_ = 0;
        return inner_.fetch(url, max_bytes, [&](std::span<const std::uint8_t> chunk) {
            counter_ += chunk.size();
            return sink(chunk);
        });
    }

private:
    mods::Fetcher& inner_;
    std::atomic<std::uint64_t>& counter_;
};

// File names of `paths`, comma-separated, for the status line.
std::string file_names(const std::vector<std::filesystem::path>& paths) {
    std::string out;
    for (const auto& p : paths) {
        out += (out.empty() ? "" : ", ") + log::path_str(p.filename());
    }
    return out;
}

}  // namespace

struct OnlinePage::JobResult {
    bool install = false;
    mods::IndexResult index{};
    mods::InstallResult installed{};
    std::string label{};  // "'id' 1.2.0" of an install
};

OnlinePage::OnlinePage(ModIndexSettings settings, Language language, OnlineEnv env, mods::Catalog installed)
    : settings_(std::move(settings)), language_(language), env_(std::move(env)), installed_(std::move(installed)) {
    if (!env_.now) {
        env_.now = system_now;
    }
    load_cache();
}

OnlinePage::~OnlinePage() {
    if (job_.valid()) {
        cancel_->store(true);
        job_.wait();
    }
}

std::string OnlinePage::tr(std::string_view de, std::string_view en) const {
    return std::string{language_ == Language::de ? de : en};
}

std::vector<mods::MinisignPublicKey> OnlinePage::trusted_keys(std::string& error) const {
    std::vector<mods::MinisignPublicKey> keys(mods::builtin_index_keys().begin(), mods::builtin_index_keys().end());
    if (!settings_.public_key.empty()) {
        std::string why;
        if (auto key = mods::parse_minisign_public_key(settings_.public_key, why)) {
            keys.push_back(*key);
        } else {
            error = tr("Der Schluessel ist kein minisign-Schluessel: ", "The key is not a minisign public key: ") + why;
            return {};
        }
    }
    if (keys.empty()) {
        error = tr("Kein Schluessel: den oeffentlichen minisign-Schluessel des Index eintragen.",
                   "No key: enter the index's minisign public key.");
    }
    return keys;
}

mods::IndexClientConfig OnlinePage::client_config(mods::Fetcher* fetcher) const {
    std::string ignored;
    return {.url = settings_.url,
            .keys = trusted_keys(ignored),
            .backend = env_.backend,
            .fetcher = fetcher,
            .cache_dir = env_.cache_dir,
            .now = env_.now(),
            .key_state_file = env_.key_state_file};
}

std::string OnlinePage::key_text() const {
    std::string ignored;
    if (const auto key = mods::parse_minisign_public_key(settings_.public_key, ignored)) {
        return "ID " + mods::key_id_text(key->key_id) + " " + lines_of(settings_.public_key).back();
    }
    return settings_.public_key;
}

void OnlinePage::load_cache() {
    index_.reset();
    if (!settings_.enabled || settings_.url.empty()) {
        rebuild_rows();
        return;
    }
    std::string error;
    if (trusted_keys(error).empty()) {
        rebuild_rows();
        return;
    }
    auto cached = mods::load_cached_index(client_config(nullptr));
    if (cached.index) {
        index_ = std::move(cached.index);
    }
    rebuild_rows();
}

void OnlinePage::rebuild_rows() {
    offers_.clear();
    rows_.clear();
    if (index_) {
        offers_ = mods::list_offers(index_->index, installed_, mods::running_game_version());
        const std::string_view lang = language_ == Language::de ? "de" : "en";
        for (const mods::Offer& o : offers_) {
            rows_.push_back({.id = o.mod->id,
                             .name = std::string{o.mod->name.get(lang)},
                             .version = o.version != nullptr ? o.version->version.to_string() : std::string{},
                             .installed = o.installed_version,
                             .state = o.state});
        }
    }
    selected_ = rows_.empty() ? -1 : std::clamp(selected_, 0, static_cast<int>(rows_.size()) - 1);
}

void OnlinePage::toggle_enabled() {
    settings_.enabled = !settings_.enabled;
    settings_changed_ = true;
    message_ = settings_.enabled ? tr("Online-Index eingeschaltet.", "Online index switched on.")
                                 : tr("Online-Index ausgeschaltet.", "Online index switched off.");
    OA4_LOG_INFO("mods", "online index {}", settings_.enabled ? "on" : "off");
    load_cache();
}

void OnlinePage::edit(Field field) {
    editing_ = field;
    edit_text_ = field == Field::url ? settings_.url : (field == Field::key ? settings_.public_key : std::string{});
}

void OnlinePage::type(char c) {
    const std::size_t max = editing_ == Field::url ? kMaxUrlChars : kMaxKeyChars;
    if (editing_ != Field::none && printable(c) && edit_text_.size() < max) {
        edit_text_ += c;
    }
}

void OnlinePage::backspace() {
    if (editing_ != Field::none && !edit_text_.empty()) {
        edit_text_.pop_back();
    }
}

void OnlinePage::paste(std::string_view text) {
    if (editing_ == Field::none) {
        return;
    }
    const auto lines = lines_of(text);
    if (lines.empty()) {
        return;
    }
    // A whole .pub file has a comment line first: the key is its last line. A URL is one line.
    std::string value = editing_ == Field::key ? lines.back() : lines.front();
    std::erase_if(value, [](char c) { return !printable(c); });
    const std::size_t max = editing_ == Field::url ? kMaxUrlChars : kMaxKeyChars;
    edit_text_ = value.substr(0, max);
}

void OnlinePage::finish_edit() {
    if (editing_ == Field::none) {
        return;
    }
    std::string& target = editing_ == Field::url ? settings_.url : settings_.public_key;
    const std::string value = trim(edit_text_);
    editing_ = Field::none;
    if (value == target) {
        return;
    }
    const bool url = &target == &settings_.url;
    target = value;
    settings_changed_ = true;
    message_.clear();
    // A new key or address decides what the game may install: say what was set and warn (review I5).
    std::string why;
    if (url && !value.empty()) {
        message_ = tr("Neue Adresse. Nur Adressen eintragen, denen Sie vertrauen; PRUEFEN laedt von dort.",
                      "New address. Enter only addresses you trust; CHECK loads from there.");
    } else if (!url && !value.empty()) {
        if (const auto key = mods::parse_minisign_public_key(value, why)) {
            message_ = tr("Neuer Schluessel ID ", "New key ID ") + mods::key_id_text(key->key_id) +
                       tr(". Nur den Schluessel des Herausgebers verwenden: was er signiert, kann installiert werden.",
                          ". Use only the publisher's key: what it signs can be installed.");
        }
    }
    OA4_LOG_INFO("mods", "online index: {} changed", url ? "URL" : "public key");
    load_cache();
}

bool OnlinePage::check() {
    if (busy()) {
        return false;
    }
    if (!settings_.enabled) {
        message_ = tr("Der Online-Index ist ausgeschaltet.", "The online index is switched off.");
        return false;
    }
    if (!settings_.url.starts_with("https://") && !settings_.url.starts_with("file://")) {
        message_ = tr("Adresse fehlt: die URL der index.json (https:// oder file://) eintragen.",
                      "No address: enter the URL of the index.json (https:// or file://).");
        return false;
    }
    std::string error;
    if (trusted_keys(error).empty()) {
        message_ = error;
        return false;
    }
    cancel_->store(false);
    progress_ = 0;
    message_ = tr("Pruefe den Index ...", "Checking the index ...");
    const mods::IndexClientConfig base = client_config(nullptr);
    const OnlineEnv env = env_;
    job_ = std::async(std::launch::async, [base, env, cancel = cancel_, this] {
        auto result = std::make_shared<JobResult>();
        mods::HttpOptions http = env.http;
        http.cancel = cancel.get();
        mods::HttpsFetcher https(http);
        CountingFetcher counting(https, progress_);
        mods::IndexClientConfig config = base;
        config.fetcher = &counting;
        result->index = mods::refresh_index(config);  // the mods folder is unchanged: no new scan
        return result;
    });
    return true;
}

bool OnlinePage::install() {
    if (busy()) {
        return false;
    }
    if (!index_ || selected_ < 0 || static_cast<std::size_t>(selected_) >= offers_.size()) {
        message_ = tr("Erst PRUEFEN und einen Mod waehlen.", "CHECK first and choose a mod.");
        return false;
    }
    const mods::Offer& offer = offers_[static_cast<std::size_t>(selected_)];
    if (offer.version == nullptr) {
        message_ = tr("Keine Version fuer diese Spielversion.", "No version for this game version.");
        return false;
    }
    if (offer.state == mods::OfferState::folder) {
        message_ = tr("Als Ordner installiert (Entwicklerkopie): wird nicht ersetzt.",
                      "Installed as a folder (development copy): not replaced.");
        return false;
    }
    if (offer.state == mods::OfferState::installed) {
        message_ = tr("Schon installiert.", "Already installed.");
        return false;
    }
    cancel_->store(false);
    progress_ = 0;
    message_ = tr("Lade ", "Downloading ") + offer.mod->id + " " + offer.version->version.to_string() + " ...";
    const mods::VerifiedIndex where{.index = {}, .url = index_->url, .checked = index_->checked, .from_cache = false};
    const mods::IndexMod mod = *offer.mod;
    const mods::IndexVersion version = *offer.version;
    const OnlineEnv env = env_;
    job_ = std::async(std::launch::async, [where, mod, version, env, installed = installed_, cancel = cancel_, this] {
        auto result = std::make_shared<JobResult>();
        result->install = true;
        result->label = mod.id + " " + version.version.to_string();
        mods::HttpOptions http = env.http;
        http.cancel = cancel.get();
        mods::HttpsFetcher https(http);
        CountingFetcher counting(https, progress_);
        const auto originals = mods::OriginalFiles::from(content::EditionDb::builtin());
        // The catalog the page has names the older copies: no scan of the whole folder (poll() updates it). Only a
        // page opened without one (no mods loaded) lets the install scan the folder.
        result->installed = mods::install_from_index(where, mod, version, counting, env.mods_dir,
                                                     {.limits = {}, .originals = &originals, .cancel = cancel.get()},
                                                     installed.dir.empty() ? nullptr : &installed);
        return result;
    });
    return true;
}

bool OnlinePage::poll() {
    if (!job_.valid()) {
        return false;
    }
    if (job_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
        const std::uint64_t now = progress_.load();
        if (now >= shown_progress_ + 64 * 1024 || now < shown_progress_) {
            shown_progress_ = now;
            return true;
        }
        return false;
    }
    shown_progress_ = 0;
    const std::shared_ptr<JobResult> r = job_.get();
    if (r->install) {
        if (r->installed.ok()) {
            mods::update_catalog(installed_, r->installed.removed, std::move(r->installed.package));
            message_ = r->label +
                       tr(" installiert; in der Mod-Liste einschalten.", " installed; switch it on in the mod list.");
            if (!r->installed.removed.empty()) {
                message_ += tr(" Entfernt: ", " Removed: ") + file_names(r->installed.removed) + ".";
            }
            if (!r->installed.kept.empty()) {
                message_ += tr(" Nicht aelter, bleibt: ", " Not older, kept: ") + file_names(r->installed.kept) + ".";
            }
            installed_changed_ = true;
        } else {
            message_ = tr("Installation fehlgeschlagen: ", "Installation failed: ") + r->installed.error;
        }
    } else if (r->index.index) {
        index_ = std::move(r->index.index);
        message_ = std::format("{} {}", tr("Index geprueft:", "Index checked:"), index_->index.mods.size()) +
                   tr(" Mods.", " mods.");
    } else {
        message_ = tr("Index abgelehnt: ", "Index refused: ") + r->index.error;
    }
    rebuild_rows();
    return true;
}

void OnlinePage::select(int row) {
    if (row >= 0 && row < static_cast<int>(rows_.size())) {
        selected_ = row;
    }
}

void OnlinePage::select_step(int step) {
    if (!rows_.empty()) {
        selected_ = std::clamp(selected_ + step, 0, static_cast<int>(rows_.size()) - 1);
    }
}

std::string OnlinePage::index_line() const {
    if (!index_) {
        return {};
    }
    const auto days = std::chrono::sys_days{
        std::chrono::floor<std::chrono::days>(std::chrono::sys_seconds{std::chrono::seconds{index_->checked}})};
    const std::chrono::year_month_day ymd{days};
    return std::format("{} ({} {:02}.{:02}.{})", index_->index.name, tr("Stand", "as of"),
                       static_cast<unsigned>(ymd.day()), static_cast<unsigned>(ymd.month()),
                       static_cast<int>(ymd.year()));
}

std::vector<std::string> OnlinePage::detail_lines(std::size_t columns) const {
    std::vector<std::string> out;
    if (selected_ < 0 || static_cast<std::size_t>(selected_) >= offers_.size()) {
        if (!settings_.enabled) {
            wrap(tr("Der Online-Index ist aus. EIN/AUS schaltet ihn ein; dann ADRESSE (URL der index.json) und "
                    "SCHLUESSEL (oeffentlicher minisign-Schluessel) eintragen und PRUEFEN druecken.",
                    "The online index is off. ON/OFF switches it on; then enter the ADDRESS (URL of the index.json) "
                    "and the KEY (minisign public key) and press CHECK."),
                 columns, out);
        } else {
            wrap(tr("PRUEFEN laedt den Index und prueft seine Signatur.",
                    "CHECK loads the index and verifies its "
                    "signature."),
                 columns, out);
        }
        out.emplace_back();
        wrap(tr("Das Spiel verbindet sich nur auf Knopfdruck. Der Server sieht dabei nur Ihre IP-Adresse und welche "
                "Dateien geladen werden; das Spiel sendet keine weiteren Daten.",
                "The game connects only when you press a button. The server sees only your IP address and which "
                "files are fetched; the game sends nothing else."),
             columns, out);
        return out;
    }
    const mods::Offer& o = offers_[static_cast<std::size_t>(selected_)];
    const std::string_view lang = language_ == Language::de ? "de" : "en";
    wrap(std::string{o.mod->name.get(lang)} + " (" + o.mod->id + ")", columns, out);
    std::string state;
    switch (o.state) {
        case mods::OfferState::available:
            state = tr("Neu: ", "New: ") + o.version->version.to_string();
            break;
        case mods::OfferState::update:
            state = tr("Update: ", "Update: ") + o.installed_version + " -> " + o.version->version.to_string();
            // Said before the click: the update deletes these older zips (review R8).
            if (const auto older = mods::older_zips(installed_, o.mod->id, o.version->version); !older.empty()) {
                state += tr(". Entfernt dann: ", ". Then removes: ") + file_names(older);
            }
            break;
        case mods::OfferState::installed:
            state = tr("Installiert: ", "Installed: ") + o.installed_version;
            break;
        case mods::OfferState::folder:
            state = tr("Als Ordner installiert: ", "Installed as a folder: ") + o.installed_version;
            break;
        case mods::OfferState::incompatible:
            state = tr("Keine Version fuer diese Spielversion", "No version for this game version");
            break;
    }
    wrap(state, columns, out);
    if (o.version != nullptr) {
        wrap(std::format("{} {} KB", tr("Groesse:", "Size:"), (o.version->size + 1023) / 1024), columns, out);
    }
    std::string authors;
    for (const auto& a : o.mod->authors) {
        authors += (authors.empty() ? "" : ", ") + a;
    }
    wrap(tr("Autoren: ", "Authors: ") + authors, columns, out);
    wrap(tr("Lizenz: ", "Licence: ") + o.mod->license, columns, out);
    if (!o.mod->description.empty()) {
        out.emplace_back();
        wrap(std::string{o.mod->description.get(lang)}, columns, out);
    }
    if (!o.mod->homepage.empty()) {
        out.emplace_back();
        wrap(o.mod->homepage, columns, out);
    }
    return out;
}

}  // namespace oa4::app

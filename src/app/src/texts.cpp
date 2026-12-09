#include "oa4/app/texts.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <format>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include "oa4/formats/font.hpp"
#include "oa4/mods/mod_texts.hpp"
#include "oa4/ui/message.hpp"

namespace oa4::app {

namespace {

struct Entry {
    std::string_view de;
    std::string_view en;
};

// In the order of the Text enum (UTF-8; converted to the game's encoding on use).
constexpr std::array<Entry, static_cast<std::size_t>(Text::count_)> kTexts{{
    {"OPTIONEN", "OPTIONS"},
    {"SPIELTAKT", "GAME SPEED"},
    {"PAUSE", "PAUSE"},
    {"TASTE ODER KLICK", "PRESS A KEY OR CLICK"},
    {"SPIELINFO", "GAME INFO"},
    {"NOCH NICHT UMGESETZT", "NOT IMPLEMENTED YET"},
    {"OK", "OK"},
    {"ENDE", "CLOSE"},
    {"EIN", "ON"},
    {"AUS", "OFF"},
    {"MITTEILUNGEN", "MESSAGES"},
    {"UHR", "CLOCK"},
    {"24 ST.", "24 HRS"},
    {"12 ST.", "AM / PM"},
    {"TAG UND NACHT", "DAY AND NIGHT"},
    {"SPRACHE", "LANGUAGE"},
    {"DEUTSCH", "ENGLISH"},
    {"KLASSISCH 640X480", "CLASSIC 640X480"},
    {"WEICHES SCROLLEN", "SMOOTH SCROLLING"},
    {"RANDSCROLLEN", "EDGE SCROLLING"},
    {"MAUSRAD", "MOUSE WHEEL"},
    {"ZOOM", "ZOOM"},
    {"SCROLLEN", "SCROLL"},
    {"ZIEHEN (MITTL. TASTE)", "DRAG (MIDDLE BUTTON)"},
    {"VIDEOS", "VIDEOS"},
    {"MUSIK-LAUTSTÄRKE", "MUSIC VOLUME"},
    {"EFFEKTE", "EFFECTS"},
    {"LANGSAM", "SLOW"},
    {"SCHNELL", "FAST"},
    {"UMSATZ", "SALES"},
    {"BERICHT", "REPORT"},
    {"FILIALEN", "SUBSIDIARIES"},
    {"WACHSTUM", "GROWTH"},
    {"BÖRSE", "STOCKS"},
    {"BANK", "BANK"},
    {"ZÜGE & BUSSE", "TRAINS & BUSES"},
    {"BAUEN", "BUILD"},
    {"PROJEKT", "PROJECT"},
    {"ZINS", "RATE"},
    {"KREDITRAHMEN", "CREDIT LIMIT"},
    {"BETRAG", "AMOUNT"},
    {"LAUFZEIT", "TERM"},
    {"1 JAHR", "1 YEAR"},
    {"JAHRE", "YEARS"},
    {"ZINSEN", "INTEREST"},
    {"KREDITE", "LOANS"},
    {"FÄLLIG", "DUE"},
    {"BILANZ", "BALANCE SHEET"},
    {"KASSE", "CASH"},
    {"GRUNDSTÜCKE", "LAND"},
    {"GEBÄUDE", "BUILDINGS"},
    {"FAHRZEUGE", "VEHICLES"},
    {"AKTIEN", "SHARES"},
    {"AKTIVA", "TOTAL ASSETS"},
    {"EINKOMMENSTEUER", "INCOME TAX"},
    {"VERMÖGENSTEUER", "WEALTH TAX"},
    {"VERBINDLICHKEITEN", "LIABILITIES"},
    {"STAMMKAPITAL", "SHARE CAPITAL"},
    {"GEWINNVORTRAG", "RETAINED PROFIT"},
    {"KAPITAL", "EQUITY"},
    {"ERTRÄGE (GJ)", "REVENUE (YEAR)"},
    {"AUFWAND (GJ)", "EXPENSES (YEAR)"},
    {"ERGEBNIS (GJ)", "PROFIT (YEAR)"},
    {"STEUERSCHULD", "TAX DUE"},
    {"DIE BANK IST HEUTE GESCHLOSSEN.", "THE BANK IS CLOSED TODAY."},
    {"SIE HABEN BEREITS FÜNF KREDITE.", "YOU ALREADY HAVE FIVE LOANS."},
    {"GLÜCKWUNSCH! SIE HABEN DAS SPIEL GEWONNEN.", "CONGRATULATIONS! YOU HAVE WON THE GAME."},
    {"DAS SPIEL IST VERLOREN.", "THE GAME IS LOST."},
    {"VERLOREN: DIE KASSE IST LEER (KONKURS).", "LOST: THE CASH IS GONE (BANKRUPT)."},
    {"VERLOREN: DAS JAHR 999 IST ZU ENDE.", "LOST: YEAR 999 HAS ENDED."},
    {"VERLOREN: FEINDLICHE ÜBERNAHME. EIN INVESTOR HÄLT %1 VON %2 A-IV-AKTIEN.",
     "LOST: HOSTILE TAKEOVER. AN INVESTOR HOLDS %1 OF THE %2 A-IV SHARES."},
    {"DAS SPIEL KONNTE NICHT GELADEN WERDEN.", "THE GAME COULD NOT BE LOADED."},
    {"DAS SPIEL KONNTE NICHT GESPEICHERT WERDEN.", "THE GAME COULD NOT BE SAVED."},
    {"DIESER SPEICHERPLATZ IST LEER.", "THIS SLOT IS EMPTY."},
    {"DIESES SPIEL NUTZT REMAKE-REGELN ODER MODS UND LÄSST SICH IN KLASSISCH NICHT LADEN.",
     "THIS GAME USES REMAKE RULES OR MODS AND CANNOT BE LOADED IN CLASSIC."},
    {"PATCHES", "PATCHES"},  // owner decision 2026-12-05: the same word in both languages
    {"SPIELREGELN", "GAMEPLAY TWEAKS"},
    {"PROFIL: ALLE FIXES", "PROFILE: ALL FIXES"},
    {"PROFIL: KEINE FIXES", "PROFILE: NO FIXES"},
    {"PROFIL: EIGENE AUSWAHL", "PROFILE: CUSTOM"},
    {"GILT FÜR DAS NÄCHSTE NEUE SPIEL", "APPLIES TO THE NEXT NEW GAME"},
    {"LAUFENDES SPIEL: GRAUE REGELN SIND GESPERRT", "RUNNING GAME: GREYED RULES ARE LOCKED"},
    {"ALLES AUS", "ALL OFF"},
    {"GEÄNDERTE REGELN", "MODIFIED RULES"},
    {"ORIGINALREGELN", "ORIGINAL RULES"},
    {"KARTE", "MAP"},
    {"DATUM", "DATE"},
    {"REGELN", "RULES"},
    {"KARTENEDITOR", "MAP EDITOR"},
    {"KLASSISCH", "CLASSIC"},  // title System menu: restarts the program in Classic mode
    {"N / B: REGEL WECHSELN   I: FESTHALTEN   + / -: BLÄTTERN", "N / B: CHANGE RULE   I: PIN   + / -: SCROLL"},
    {"MODS", "MODS"},
    {"MODS KOMMEN MIT EINER SPÄTEREN VERSION.", "MODS WILL COME WITH A LATER VERSION."},
    {"MODS DIESES SPIELS FEHLEN ODER SIND GEÄNDERT:", "MODS OF THIS GAME ARE MISSING OR CHANGED:"},
    {"HAUPTMENÜ", "MAIN MENU"},
    {"UNGESPEICHERT! KLICK", "UNSAVED! CLICK AGAIN"},
    {"MOD %1 ANGEHALTEN: %2. DETAILS IM LOG.", "MOD %1 SUSPENDED: %2. DETAILS IN THE LOG."},
    {"%1 SKRIPTFEHLER, ZULETZT IN %2", "%1 SCRIPT ERRORS, LAST IN %2"},
    {"RECHENZEIT ÜBERSCHRITTEN IN %1", "INSTRUCTION BUDGET EXCEEDED IN %1"},
    {"SPEICHERGRENZE ÜBERSCHRITTEN IN %1", "MEMORY CAP EXCEEDED IN %1"},
    {"MOD %1 KANN NICHT STARTEN: %2", "MOD %1 CANNOT START: %2"},
    {"MOD %1 NICHT GELADEN: %2", "MOD %1 NOT LOADED: %2"},
    {"BAUVORSCHAU", "BUILD PREVIEW"},
    {"HIER NICHT MÖGLICH.", "NOT POSSIBLE HERE."},
    {"NACHRICHT 1 KLICK", "ONE CLICK MESSAGES"},
    {"RECHTSKLICK MENÜ ZU", "R-CLICK CLOSES MENU"},
    {"NEWS-CLIPS", "NEWS ANIMATIONS"},  // #98
    {"ABREISSEN", "DEMOLISH"},
    {"Abreißen", "Demolish"},
    {"S-BAHN NUR AB BAHNSTEIG 5 EINES ZWEIMAL ERWEITERTEN HOCHBAHNHOFS ODER AN IHRER STRECKE.",
     "MONORAIL ONLY FROM PLATFORM 5 OF A TWICE EXPANDED ELEVATED STATION OR FROM ITS TRACK."},
    {"BESSERE MENÜS", "BETTER MENUS"},
    {"WERT BEGRENZT AUF %1 BIS %2", "VALUE KEPT WITHIN %1 TO %2"},
    {"ALLES EIN", "ALL ON"},
    {"NEUES SPIEL", "NEW GAME"},
    {"MAUS AUF EINER REGEL ZEIGT HIER IHRE BESCHREIBUNG. KLICK AUF EINE ÜBERSCHRIFT HÄLT DIE ERKLÄRUNG FEST "
     "(BLAU), EIN ZWEITER KLICK LÖST SIE.",
     "POINT AT A RULE TO SEE ITS DESCRIPTION HERE. A CLICK ON A HEADING KEEPS IT (BLUE), A SECOND CLICK "
     "RELEASES IT."},
    {"WIRKT NUR BEIM START EINES NEUEN SPIELS", "ACTS ONLY WHEN A NEW GAME STARTS"},
    {"IM LAUFENDEN SPIEL GESPERRT:", "LOCKED IN THE RUNNING GAME:"},
    {"SIE WIRKT NUR BEIM START EINES NEUEN SPIELS.", "IT ACTS ONLY WHEN A NEW GAME STARTS."},
    {"DIE ZUFALLSQUELLE GILT FÜR DAS GANZE SPIEL, SONST STIMMT KEINE WIEDERHOLUNG.",
     "THE RANDOM SOURCE HOLDS FOR THE WHOLE GAME, OR NO REPLAY WOULD MATCH."},
    {"DER KATALOG HAT MEHR ALS 511 BAUTEILE: OHNE DIESE REGEL PASST DIE KARTE NICHT INS ORIGINALFORMAT.",
     "THE CATALOGUE HOLDS MORE THAN 511 STACKS: WITHOUT THIS RULE THE MAP NO LONGER FITS THE ORIGINAL FORMAT."},
    {"EIN SUPERPROJEKT IST GEPLANT, ABER NICHT ANGENOMMEN: SEINE KOSTEN SIND NACH DER JETZIGEN REGEL BERECHNET.",
     "A SUPER PROJECT IS PICKED BUT NOT ACCEPTED: ITS COSTS FOLLOW THE CURRENT RULE."},
    {"DIE AKTIENKURSE WÜRDEN ZU DEN ANDEREN BASISKURSEN SPRINGEN.",
     "THE SHARE PRICES WOULD JUMP TO THE OTHER BASE PRICES."},
    {"BILDER", "PICTURES"},  // #181: the row of the BMP button's four modes
    {"BILD GESPEICHERT: %1 IM ORDNER %2", "PICTURE SAVED: %1 IN FOLDER %2"},
    {"BILD NICHT GESPEICHERT: %1", "PICTURE NOT SAVED: %1"},
    {"VERBINDUNG NACH AUSSEN BAUEN?", "BUILD A CONNECTION TO THE OUTSIDE?"},
    {"KOSTEN: %1", "COST: %1"},
    {"JA", "YES"},
    {"NEIN", "NO"},
    {"DAS GELD LIEGT ÜBER DER GRENZE OHNE DIESE REGEL: AUSSCHALTEN WÜRDE ES KÜRZEN.",
     "THE MONEY IS ABOVE THE CAP WITHOUT THIS RULE: SWITCHING IT OFF WOULD CUT IT."},
    {"KLASSISCH: DIE REGELN GELTEN WIE IM ORIGINAL FÜR DAS GANZE SPIEL.",
     "CLASSIC: AS IN THE ORIGINAL, THE RULES HOLD FOR THE WHOLE GAME."},
    // #169 (owner wording, shortened to the box's three lines): the German one for English data and German menus.
    {"NICHT ALLE TEXTE SIND DEUTSCH: DIE DEUTSCHEN SPIELDATEN FEHLEN. DEUTSCHE AUSGABE IMPORTIEREN.",
     "ENGLISH GAME DATA IS MISSING, SO NOT ALL TEXTS ARE IN ENGLISH. IMPORT THE ENGLISH EDITION."},
    {"MAUS IM FENSTER", "MOUSE IN WINDOW"},  // #178
    {"GRAFIK", "GRAPHICS"},
    {"VOLLBILD", "FULLSCREEN"},
    {"FENSTER", "WINDOW"},
    {"FORMAT", "ASPECT RATIO"},
    {"AUFLÖSUNG", "RESOLUTION"},
    {"BEHALTEN? (%1)", "KEEP? (%1)"},
    {"ZUG AUSSERHALB DER KARTE", "TRAIN OUTSIDE THE MAP"},
    {"BUS AUSSERHALB DER KARTE", "BUS OUTSIDE THE MAP"},
    {"BRÜCKEN BEGINNEN AM ENDE EINER HOCHSTRECKE ODER MIT BAUEBENE (UMSCHALT + MAUSRAD).",
     "A BRIDGE STARTS AT THE END OF AN ELEVATED LINE OR WITH A BUILD LEVEL (SHIFT + WHEEL)."},
    {"S-BAHN NUR AB EINEM BAHNSTEIG EINES HOCHBAHNHOFS AB EBENE 4 ODER AN IHRER STRECKE.",
     "MONORAIL ONLY FROM A PLATFORM OF AN ELEVATED STATION ON LEVEL 4 OR UP, OR FROM ITS TRACK."},  // #199
    {"ES STEHEN FREI PLATZIERTE GEBÄUDE.", "FREELY PLACED BUILDINGS STAND ON THE MAP."},
    {"AUTOSAVE", "AUTOSAVE"},  // #260
    {"AUS", "OFF"},
    {"MONATLICH", "MONTHLY"},
    {"QUARTAL", "QUARTERLY"},
    {"SCHNELLSPEICHERUNG LADEN?", "LOAD THE QUICK SAVE?"},
    {"UNGESICHERTES GEHT VERLOREN", "UNSAVED PROGRESS IS LOST"},
    {"ES GIBT NOCH KEINE SCHNELLSPEICHERUNG.", "THERE IS NO QUICK SAVE YET."},
    {"SCHNELL", "QUICK"},  // #263
    {"AUTO", "AUTO"},
    {"FAHRZEUGLISTE", "VEHICLE LIST"},
    {"STATIONSLISTE", "STATION LIST"},
    {"VERLAUF", "HISTORY"},
    {"PAUSE NACH MELDUNG", "PAUSE AFTER MESSAGE"},  // #267
    {"FARBENBLIND-MODUS", "COLOUR-BLIND MODE"},     // #267
    {"SPRACHPAKET", "LANGUAGE PACK"},               // #269
    {"GRÖSSERER TEXT", "LARGER TEXT"},              // #286
    {"WIEDERGABE", "REPLAYS"},
    {"KEINE AUFZEICHNUNG", "NO RECORDED GAME YET"},
    {"WIEDERGABE", "REPLAY"},
    {"ABWEICHUNG - AUFZEICHNUNG STIMMT NICHT MEHR", "DESYNC - THE REPLAY NO LONGER MATCHES"},
    {"ENDE DER AUFZEICHNUNG", "END OF THE RECORDING"},
    {"LEER PAUSE  +/- TEMPO  . TAG  [ ] MONAT  PG JAHR  POS1 ANFANG  ESC ENDE",
     "SPACE PAUSE  +/- SPEED  . DAY  [ ] MONTH  PGUP/DN YEAR  HOME START  ESC EXIT"},
    {"AUFZEICHNEN", "RECORD REPLAYS"},  // #288
    {"MUSIKQUELLE", "MUSIC SOURCE"},    // #289
    {"AUTOMATISCH", "AUTOMATIC"},
    {"CD", "CD"},
    {"ADLIB", "ADLIB"},
    {"MOD", "MOD"},
    {"SCHNELL GESPEICHERT", "QUICK SAVED"},  // #331
    {"SCHNELL GELADEN", "QUICK LOADED"},
    {"KEIN SCHNELLSPEICHERSTAND", "NO QUICK SAVE"},
    {"DAS SPIEL HAT MEHR HÄFEN, FLUGHÄFEN ODER BUSSE ALS DAS ORIGINAL.",
     "THE GAME HAS MORE PORTS, AIRPORTS OR BUSES THAN THE ORIGINAL."},
    {"KEIN FREIES FELD IN DER NÄHE FÜR DIE WARE. STRG + KLICK LÖSCHT SIE.",
     "NO FREE CELL NEARBY. CTRL + CLICK DELETES THE GOODS."},  // #365
    {"BAUEBENE", "BUILD LEVEL"},                               // #400
}};

// The ids of the Text enum, in its order (mods name texts by them).
constexpr std::array<std::string_view, static_cast<std::size_t>(Text::count_)> kNames{{
    "options",
    "speed",
    "pause",
    "pause_hint",
    "info",
    "not_implemented",
    "ok",
    "close",
    "on",
    "off",
    "messages",
    "clock",
    "clock_24",
    "clock_12",
    "day_night",
    "language",
    "language_name",
    "classic_canvas",
    "smooth_scrolling",
    "edge_scrolling",
    "mouse_wheel",
    "wheel_zoom",
    "wheel_scroll",
    "drag_scrolling",
    "mux_videos",
    "music_volume",
    "effects_volume",
    "slow",
    "fast",
    "sales",
    "report",
    "subsidiaries",
    "growth",
    "stocks",
    "bank",
    "trains_buses",
    "build",
    "project",
    "rate",
    "credit_limit",
    "amount",
    "term",
    "year_one",
    "years",
    "interest",
    "loans",
    "due",
    "balance_sheet",
    "cash",
    "land",
    "buildings",
    "vehicles",
    "shares",
    "total_assets",
    "income_tax",
    "wealth_tax",
    "liabilities",
    "share_capital",
    "retained_profit",
    "equity",
    "revenue_ytd",
    "expenses_ytd",
    "profit_ytd",
    "tax_due",
    "bank_closed",
    "no_loan_slot",
    "game_won",
    "game_lost",
    "game_lost_bankrupt",
    "game_lost_year",
    "game_lost_takeover",
    "load_failed",
    "save_failed",
    "slot_empty",
    "classic_save_refused",
    "bug_fixes",
    "gameplay_tweaks",
    "fixes_profile_all",
    "fixes_profile_none",
    "fixes_profile_custom",
    "rules_hint_new",
    "rules_hint_running",
    "all_off",
    "modified_rules",
    "original_rules",
    "info_map",
    "info_date",
    "info_rules",
    "map_editor",
    "classic_restart",
    "rules_hint_keys",
    "mods",
    "mods_later",
    "mods_changed",
    "main_menu",
    "main_menu_unsaved",
    "mod_suspended",
    "mod_cause_errors",
    "mod_cause_budget",
    "mod_cause_memory",
    "mod_cannot_start",
    "mod_not_loaded",
    "ghost_preview",
    "ghost_refused",
    "one_click_messages",
    "right_click_menu",
    "news_animations",
    "demolish",
    "demolish_row",
    "monorail_start",
    "better_menus",
    "rule_clamped",
    "all_on",
    "rule_new_game_only",
    "rules_legend_usage",
    "rules_badge_note",
    "rule_locked",
    "rule_lock_new_game",
    "rule_lock_random",
    "rule_lock_saved",
    "rule_lock_project",
    "rule_lock_prices",
    "picture_format",
    "picture_saved",
    "picture_failed",
    "portal_question",
    "portal_cost",
    "answer_yes",
    "answer_no",
    "rule_lock_money",
    "rule_lock_classic",
    "texts_missing",
    "mouse_confine",
    "graphics",
    "fullscreen",
    "windowed",
    "display_format",
    "resolution",
    "keep_display",
    "train_outside",
    "bus_outside",
    "bridge_start",
    "monorail_start_any",
    "rule_lock_free_placed",
    "autosave",
    "autosave_off",
    "autosave_monthly",
    "autosave_quarterly",
    "quick_load_question",
    "quick_load_unsaved",
    "no_quicksave",
    "slot_quick",
    "slot_autosave",
    "vehicle_list",
    "station_list",
    "history_graph",
    "auto_pause",
    "colour_blind",
    "language_pack",
    "larger_text",
    "replay_view",
    "replay_none",
    "replay_hud",
    "replay_desync",
    "replay_end",
    "replay_keys",
    "record_replays",
    "music_source",
    "music_auto",
    "music_cd",
    "music_adlib",
    "music_mod",
    "quick_saved_note",
    "quick_loaded_note",
    "no_quicksave_note",
    "rule_lock_over_limit",
    "goods_no_room",
    "build_level",
}};

// Mod replacements (game encoding) per language; copied out under the mutex, so text() never sees a half-set table.
using Overrides = std::map<Text, std::string>;
std::mutex g_overrides_mutex;
std::array<std::shared_ptr<const Overrides>, 2> g_overrides;
std::shared_ptr<const Overrides> g_pack;  // the language pack's texts (#269): below the mods' replacements

std::shared_ptr<const Overrides> overrides(Language language) {
    const std::scoped_lock lock(g_overrides_mutex);
    return g_overrides[static_cast<std::size_t>(language)];
}

std::shared_ptr<const Overrides> language_pack_table() {
    const std::scoped_lock lock(g_overrides_mutex);
    return g_pack;
}

// How a text is shown (check_text_override).
enum class Fit : std::uint8_t { caption, message, message_with_values };

Fit fit_of(Text id) noexcept {
    switch (id) {
        case Text::bank_closed:
        case Text::no_loan_slot:
        case Text::game_won:
        case Text::game_lost:
        case Text::game_lost_bankrupt:
        case Text::game_lost_year:
        case Text::load_failed:
        case Text::save_failed:
        case Text::slot_empty:
        case Text::classic_save_refused:
        case Text::mods_later:
        case Text::ghost_refused:
        case Text::monorail_start:
        case Text::not_implemented:  // shown after the window title
        case Text::bridge_start:
        case Text::monorail_start_any:
        case Text::no_quicksave:
        case Text::goods_no_room:
            return Fit::message;
        case Text::game_lost_takeover:
        case Text::mods_changed:
        case Text::mod_suspended:
        case Text::mod_cannot_start:
        case Text::mod_not_loaded:
        case Text::picture_saved:
        case Text::picture_failed:
            return Fit::message_with_values;
        default:
            return Fit::caption;
    }
}

std::set<char> placeholders(std::string_view text) {
    std::set<char> out;
    for (std::size_t i = 0; i + 1 < text.size(); ++i) {
        if (text[i] == '%' && text[i + 1] >= '1' && text[i + 1] <= '9') {
            out.insert(text[++i]);
        }
    }
    return out;
}

}  // namespace

bool is_message_text(Text id) noexcept {
    return fit_of(id) != Fit::caption;
}

std::string_view language_code(Language language) noexcept {
    return language == Language::de ? "de" : "en";
}

std::optional<Language> parse_language(std::string_view code) noexcept {
    if (code == "de") {
        return Language::de;
    }
    if (code == "en") {
        return Language::en;
    }
    return std::nullopt;
}

std::string text(Text id, Language language) {
    if (const auto table = overrides(language)) {
        if (const auto it = table->find(id); it != table->end()) {
            return it->second;
        }
    }
    if (const auto pack = language_pack_table()) {
        if (const auto it = pack->find(id); it != pack->end()) {
            return it->second;
        }
    }
    return to_game_text(builtin_text(id, language));
}

std::string_view builtin_text(Text id, Language language) {
    const Entry& e = kTexts.at(static_cast<std::size_t>(id));
    return language == Language::de ? e.de : e.en;
}

std::string_view text_id_name(Text id) noexcept {
    const auto i = static_cast<std::size_t>(id);
    return i < kNames.size() ? kNames[i] : std::string_view{};
}

std::optional<Text> parse_text_id(std::string_view name) noexcept {
    const auto it = std::ranges::find(kNames, name);
    if (it == kNames.end()) {
        return std::nullopt;
    }
    return static_cast<Text>(it - kNames.begin());
}

void set_text_overrides(Language language, std::map<Text, std::string> texts) {
    auto table = texts.empty() ? nullptr : std::make_shared<const Overrides>(std::move(texts));
    const std::scoped_lock lock(g_overrides_mutex);
    g_overrides[static_cast<std::size_t>(language)] = std::move(table);
}

void set_language_pack_texts(std::map<Text, std::string> texts) {
    auto table = texts.empty() ? nullptr : std::make_shared<const Overrides>(std::move(texts));
    const std::scoped_lock lock(g_overrides_mutex);
    g_pack = std::move(table);
}

std::string text_placeholders(std::string_view text) {
    const std::set<char> found = placeholders(text);
    return {found.begin(), found.end()};
}

void clear_text_overrides() {
    const std::scoped_lock lock(g_overrides_mutex);
    g_overrides = {};
}

std::optional<std::string> check_text_override(Text id, std::string_view game_text) {
    const std::string de = to_game_text(builtin_text(id, Language::de));
    const std::string en = to_game_text(builtin_text(id, Language::en));
    const std::set<char> allowed = [&] {
        std::set<char> a = placeholders(de);
        a.merge(placeholders(en));
        return a;
    }();
    for (const char p : placeholders(game_text)) {
        if (!allowed.contains(p)) {
            std::string have;
            for (const char a : allowed) {
                have += std::format("{}%{}", have.empty() ? "" : " ", a);
            }
            return std::format("placeholder %{} is not filled in for this text ({})", p,
                               have.empty() ? std::string{"it has none"} : "it has " + have);
        }
    }
    const std::size_t longest = std::max(de.size(), en.size());
    const Fit fit = fit_of(id);
    if (fit != Fit::caption && !ui::message_text_fits(game_text)) {
        return std::format("\"{}\" does not fit the message box (at most {} lines of {} characters)",
                           formats::game_text_to_utf8(game_text), ui::kMessageFitLines, ui::kMessageColumns);
    }
    if (fit != Fit::message && game_text.size() > longest) {
        return std::format("\"{}\" has {} characters, the built-in text at most {}",
                           formats::game_text_to_utf8(game_text), game_text.size(), longest);
    }
    return std::nullopt;
}

std::size_t check_mod_texts(mods::ModTexts& texts) {
    std::size_t rejected =
        texts.check_remake([](std::string_view key, const mods::ModText& t) -> std::optional<std::string> {
            const std::optional<Text> id = parse_text_id(key);
            if (!id) {
                return std::string{"no such text id (the list is in docs/modding/assets.md)"};
            }
            return check_text_override(*id, t.game_text);
        });
    rejected += texts.check_messages([](std::string_view key, const mods::ModText& t) -> std::optional<std::string> {
        if (key.starts_with("PNAME.TXT/") || ui::message_record_fits(t.game_text)) {
            return std::nullopt;
        }
        return std::format("\"{}\" does not fit the message box (at most {} lines of {} characters)", t.utf8,
                           ui::kMessageMaxLines, ui::kMessageColumns);
    });
    return rejected;
}

std::map<Text, std::string> remake_overrides(const mods::ModTexts& texts) {
    std::map<Text, std::string> out;
    for (const auto& [key, t] : texts.remake()) {
        if (const std::optional<Text> id = parse_text_id(key)) {
            out.emplace(*id, t.game_text);
        }
    }
    return out;
}

std::string_view text_utf8(Text id, Language language) {
    return builtin_text(id, language);
}

std::string to_game_text(std::string_view utf8) {
    std::string out;
    out.reserve(utf8.size());
    for (std::size_t i = 0; i < utf8.size(); ++i) {
        const auto c = static_cast<unsigned char>(utf8[i]);
        if (c < 0x80) {
            out.push_back(static_cast<char>(std::toupper(c)));
            continue;
        }
        // Two-byte sequences of Latin-1 letters: C3 84/A4 Ae, C3 96/B6 Oe, C3 9C/BC Ue, C3 9F sharp s.
        if (c == 0xC3 && i + 1 < utf8.size()) {
            const auto d = static_cast<unsigned char>(utf8[++i]);
            switch (d) {
                case 0x84:
                case 0xA4:
                    out.push_back('f');
                    break;
                case 0x96:
                case 0xB6:
                    out.push_back('g');
                    break;
                case 0x9C:
                case 0xBC:
                    out.push_back('h');
                    break;
                case 0x9F:
                    out += "SS";
                    break;
                default:
                    out.push_back('?');
                    break;
            }
            continue;
        }
        // Any other multi-byte character: skip its continuation bytes.
        while (i + 1 < utf8.size() && (static_cast<unsigned char>(utf8[i + 1]) & 0xC0U) == 0x80U) {
            ++i;
        }
        out.push_back('?');
    }
    return out;
}

std::string to_message_value(std::string_view utf8, std::size_t max_chars) {
    std::string out = to_game_text(utf8);
    constexpr std::string_view kExtra = " .,:;-+()/!?'&%";
    for (char& c : out) {
        const bool ok = (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || kExtra.find(c) != std::string_view::npos;
        if (!ok) {
            c = '-';
        }
    }
    if (out.size() > max_chars) {
        out.resize(max_chars > 3 ? max_chars - 3 : max_chars);
        if (max_chars > 3) {
            out += "...";
        }
    }
    return out;
}

std::string fill_text(std::string_view text, const std::vector<std::string>& args) {
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '%' && i + 1 < text.size() && text[i + 1] >= '1' && text[i + 1] <= '9') {
            const auto k = static_cast<std::size_t>(text[i + 1] - '1');
            if (k < args.size()) {
                out += args[k];
            }
            ++i;
            continue;
        }
        out += text[i];
    }
    return out;
}

std::string to_small_text(std::string_view game_text) {
    std::string out;
    out.reserve(game_text.size());
    for (const char c : game_text) {
        switch (c) {
            case 'i':
                out += "SS";
                break;
            default:
                out.push_back(c);
                break;
        }
    }
    return out;
}

std::string format_dm(std::int64_t dm, Language language) {
    return format_count(dm, language) + " DM";
}

std::string format_count(std::int64_t n, Language language) {
    const char sep = language == Language::de ? '.' : ',';
    const bool negative = n < 0;
    // Work on the magnitude as unsigned so INT64_MIN cannot overflow.
    std::uint64_t v = negative ? 0U - static_cast<std::uint64_t>(n) : static_cast<std::uint64_t>(n);
    std::string digits;
    int count = 0;
    do {
        if (count > 0 && count % 3 == 0) {
            digits.push_back(sep);
        }
        digits.push_back(static_cast<char>('0' + v % 10U));
        v /= 10U;
        ++count;
    } while (v != 0U);
    if (negative) {
        digits.push_back('-');
    }
    return {digits.rbegin(), digits.rend()};
}

}  // namespace oa4::app

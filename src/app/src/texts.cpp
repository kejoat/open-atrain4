#include "oa4/app/texts.hpp"

#include <array>
#include <cctype>
#include <cstddef>
#include <string>
#include <vector>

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
    {"24 STD.", "24 HOURS"},
    {"12 STD.", "AM/PM"},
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
    {"ÜBERBAUEN (SHIFT)", "BUILD OVER (SHIFT)"},
    {"PROJEKT ÜBERBAUEN", "PROJECT BUILDS OVER"},
    {"RAMPEN ANSCHLIESSEN", "AUTO-CONNECT RAMPS"},
    {"MUSIK-LAUTSTAERKE", "MUSIC VOLUME"},
    {"EFFEKTE", "SOUND EFFECTS"},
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
    {"ALLE BEHEBEN", "FIX ALL"},
    {"ALLE AUS", "NONE"},
    {"PROFIL: ALLE FIXES", "PROFILE: ALL FIXES"},
    {"PROFIL: KEINE FIXES", "PROFILE: NO FIXES"},
    {"PROFIL: EIGENE AUSWAHL", "PROFILE: CUSTOM"},
    {"GILT FÜR DAS NÄCHSTE NEUE SPIEL", "APPLIES TO THE NEXT NEW GAME"},
    {"NUR ANZEIGE: BEI SPIELBEGINN GEWÄHLT", "READ-ONLY: CHOSEN AT GAME START"},
    {"ALLES AUS", "ALL OFF"},
    {"GEÄNDERTE REGELN", "MODIFIED RULES"},
    {"ORIGINALREGELN", "ORIGINAL RULES"},
    {"KARTE", "MAP"},
    {"DATUM", "DATE"},
    {"REGELN", "RULES"},
    {"KARTENEDITOR", "MAP EDITOR"},
    {"KLASSISCH", "CLASSIC"},  // title System menu: restarts the program in Classic mode
    {"I: INFO ZUR ZEILE   N / B: ZEILE WECHSELN", "I: INFO ON THE ROW   N / B: CHANGE ROW"},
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
    {"PROJEKT AUF KARTE", "PROJECT ON MAP"},
    {"TITELRAND FÜLLEN", "FILL TITLE EDGES"},
    {"NACHRICHT 1 KLICK", "ONE CLICK MESSAGES"},
    {"RANDZONEN GANZ", "FULL EDGE AREAS"},
    {"RECHTSKLICK MENÜ ZU", "R-CLICK CLOSES MENU"},
    {"BÖRSE AKTUALISIEREN", "REFRESH EXCHANGE"},
    {"NACHRICHTENFILME", "NEWS ANIMATIONS"},
    {"ABREISSEN", "DEMOLISH"},
    {"Abreißen", "Demolish"},
    {"DIE S-BAHN BEGINNT AN BAHNSTEIG 5 EINES ZWEIMAL ERWEITERTEN HOCHBAHNHOFS ODER AN IHRER STRECKE.",
     "THE MONORAIL STARTS AT PLATFORM 5 OF AN ELEVATED STATION EXPANDED TWICE, OR AT ITS OWN TRACK."},
    {"BESSERE MENÜS", "BETTER MENUS"},
    {"WERT BEGRENZT AUF %1 BIS %2", "VALUE KEPT WITHIN %1 TO %2"},
}};

}  // namespace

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
    const Entry& e = kTexts.at(static_cast<std::size_t>(id));
    return to_game_text(language == Language::de ? e.de : e.en);
}

std::string_view text_utf8(Text id, Language language) {
    const Entry& e = kTexts.at(static_cast<std::size_t>(id));
    return language == Language::de ? e.de : e.en;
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
            case 'f':
                out += "AE";
                break;
            case 'g':
                out += "OE";
                break;
            case 'h':
                out += "UE";
                break;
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

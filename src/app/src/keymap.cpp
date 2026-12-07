#include "oa4/app/keymap.hpp"

#include <algorithm>

#include "oa4/core/log.hpp"

namespace oa4::app {
namespace {

namespace m = chord_mods;
using G = KeyGroup;
using C = KeyContext;

constexpr KeyChord key(ui::Key k, std::uint8_t mods = 0) {
    return {.kind = ChordKind::key, .key = k, .mods = mods};
}
constexpr KeyChord chars(char first, char last = 0, std::uint8_t mods = 0) {
    return {.kind = ChordKind::characters, .ch = first, .ch_last = last, .mods = mods};
}
constexpr KeyChord arrows(std::uint8_t mods = 0) {
    return {.kind = ChordKind::arrows, .mods = mods};
}
constexpr KeyChord any_key() {
    return {.kind = ChordKind::any_key};
}
constexpr KeyChord held(std::uint8_t mods) {
    return {.kind = ChordKind::held, .mods = mods};
}
constexpr KeyChord mouse(Pointer p, std::uint8_t mods = 0) {
    return {.kind = ChordKind::pointer, .mods = mods, .pointer = p};
}

// Texts: upper case as the game's font draws them, at most 20 characters of keys and two lines of description
// (tests/app/keymap_test.cpp checks both in the help window's columns).
constexpr std::array kBindings{
    // Map and view.
    KeyBinding{KeyAction::map_scroll_keys,
               G::map,
               C::map_screen,
               false,
               "R. UMSCHALT + PFEIL",
               "RIGHT SHIFT + ARROW",
               "KARTE VERSCHIEBEN, AUCH MIT POS1, ENDE, BILD AUF UND BILD AB",
               "SCROLL THE MAP, ALSO WITH HOME, END, PAGE UP AND PAGE DOWN",
               {arrows(m::right_shift)}},
    KeyBinding{KeyAction::map_scroll_digits,
               G::map,
               C::map_screen,
               false,
               "1 BIS 9",
               "1 TO 9",
               "KARTE WIE MIT DEM STEUERKREUZ VERSCHIEBEN, 5 ZEICHNET SIE NEU",
               "SCROLL THE MAP LIKE THE ARROW PAD, 5 REDRAWS IT",
               {chars('1', '9')}},
    KeyBinding{KeyAction::satellite,
               G::map,
               C::map_screen,
               false,
               "STRG + S",
               "CTRL + S",
               "SATELLITENKARTE ZUKLAPPEN UND WIEDER AUFKLAPPEN",
               "FOLD THE SATELLITE MAP AWAY AND BACK",
               {chars('s', 0, m::ctrl)}},
    KeyBinding{KeyAction::wheel_map,
               G::map,
               C::map_screen,
               true,
               "MAUSRAD",
               "MOUSE WHEEL",
               "KARTE ZOOMEN ODER VERSCHIEBEN, WIE IN DEN OPTIONEN GEWÄHLT",
               "ZOOM OR SCROLL THE MAP, AS CHOSEN IN THE OPTIONS",
               {mouse(Pointer::wheel)}},
    KeyBinding{KeyAction::wheel_sideways,
               G::map,
               C::map_screen,
               true,
               "UMSCHALT + MAUSRAD",
               "SHIFT + WHEEL",
               "KARTE SEITWÄRTS VERSCHIEBEN, WENN DAS RAD VERSCHIEBT",
               "SCROLL SIDEWAYS WHEN THE WHEEL SCROLLS",
               {mouse(Pointer::wheel, m::shift)}},
    KeyBinding{KeyAction::drag_map,
               G::map,
               C::map_screen,
               true,
               "MITTLERE MAUSTASTE",
               "MIDDLE BUTTON",
               "KARTE ZIEHEN (WENN IN DEN OPTIONEN AN)",
               "DRAG THE MAP (WHEN ON IN THE OPTIONS)",
               {mouse(Pointer::middle_drag)}},
    KeyBinding{KeyAction::edge_scroll,
               G::map,
               C::map_screen,
               true,
               "MAUS AM RAND",
               "MOUSE AT THE EDGE",
               "KARTE VERSCHIEBEN (WENN IN DEN OPTIONEN AN)",
               "SCROLL THE MAP (WHEN ON IN THE OPTIONS)",
               {mouse(Pointer::edge)}},
    KeyBinding{KeyAction::split_drag,
               G::map,
               C::map_screen,
               true,
               "ZWEITE LEISTE ZIEHEN",
               "DRAG SECOND PANEL",
               "DIE GRENZE DER GETEILTEN ANSICHT VERSCHIEBEN",
               "MOVE THE BORDER OF THE SPLIT VIEW",
               {mouse(Pointer::left_drag)}},
    // Pending: #210 (Alt + wheel steps the level), reconciled when it is merged.
    KeyBinding{KeyAction::level_wheel,
               G::map,
               C::map_screen,
               true,
               "ALT + MAUSRAD",
               "ALT + WHEEL",
               "EBENE HÖHER / TIEFER, DAS FENSTER EBENE ZEIGT SIE",
               "LEVEL UP / DOWN, THE LEVEL WINDOW SHOWS IT",
               {mouse(Pointer::wheel, m::alt)}},

    // Tools and building.
    KeyBinding{KeyAction::tool_drag,
               G::tools,
               C::tools,
               false,
               "LINKS ZIEHEN",
               "LEFT DRAG",
               "STRECKE LEGEN ODER FLÄCHE WÄHLEN",
               "LAY A LINE OR PICK AN AREA",
               {mouse(Pointer::left_drag)}},
    KeyBinding{KeyAction::tool_end,
               G::tools,
               C::tools,
               false,
               "RECHTSKLICK / ESC",
               "RIGHT CLICK / ESC",
               "WERKZEUG SCHLIESSEN",
               "CLOSE THE TOOL",
               {mouse(Pointer::right_click), key(ui::Key::escape)}},
    KeyBinding{KeyAction::tool_variant,
               G::tools,
               C::tools,
               true,
               "R / UMSCHALT + R",
               "R / SHIFT + R",
               "NÄCHSTE / VORIGE VARIANTE (BAHNHOF, HALTESTELLE, GEBÄUDE)",
               "NEXT / PREVIOUS VARIANT (STATION, BUS STOP, BUILDING)",
               {chars('r'), chars('r', 0, m::shift)}},
    KeyBinding{KeyAction::super_project_turn,
               G::tools,
               C::super_project,
               true,
               "R (GROSSPROJEKT)",
               "R (SUPER PROJECT)",
               "RICHTUNG DER LINIE DREHEN (WENN DAS PROJEKT AUF DER KARTE GEWÄHLT WIRD)",
               "TURN THE LINE (WHEN THE PROJECT IS PICKED ON THE MAP)",
               {chars('r'), chars('r', 0, m::shift)}},
    KeyBinding{KeyAction::remove_held,
               G::tools,
               C::tools,
               true,
               "STRG HALTEN",
               "HOLD CTRL",
               "ABREISSEN STATT BAUEN, SOLANGE STRG GEDRÜCKT IST",
               "REMOVE INSTEAD OF BUILD WHILE CTRL IS HELD",
               {held(m::ctrl)}},
    // Pending: feat-196-ctrl-remove (the right-click removal needs Ctrl), reconciled when it is merged.
    KeyBinding{KeyAction::remove_click,
               G::tools,
               C::tools,
               true,
               "STRG + RECHTSKLICK",
               "CTRL + RIGHT CLICK",
               "EIGENES GEBÄUDE UNTER DER MAUS ABREISSEN",
               "REMOVE YOUR OWN BUILDING UNDER THE MOUSE",
               {mouse(Pointer::right_click, m::ctrl)}},
    KeyBinding{KeyAction::build_over,
               G::tools,
               C::tools,
               true,
               "UMSCHALT + KLICK",
               "SHIFT + CLICK",
               "FREMDES GEBÄUDE ÜBERBAUEN (WENN IN DEN OPTIONEN AN)",
               "BUILD OVER A BUILDING YOU DO NOT OWN (WHEN ON IN THE OPTIONS)",
               {mouse(Pointer::left_click, m::shift)}},
    // Pending: feat-198-level-hotkeys (E / Q), reconciled when it is merged.
    KeyBinding{KeyAction::level_keys,
               G::tools,
               C::tools,
               true,
               "E / Q",
               "E / Q",
               "EBENE HÖHER / TIEFER, WIE IM FENSTER EBENE",
               "LEVEL UP / DOWN, AS IN THE LEVEL WINDOW",
               {chars('e'), chars('q')}},

    // Menus and windows.
    KeyBinding{KeyAction::menu_left,
               G::windows,
               C::map_screen,
               false,
               "ALT + 1 / 2 / 3",
               "ALT + 1 / 2 / 3",
               "MENÜ BUSSE UND ZÜGE, BAUEN ODER PROJEKT",
               "MENU TRAIN AND BUS, BUILD OR PROJECT",
               {chars('1', '3', m::alt)}},
    KeyBinding{KeyAction::menu_bottom,
               G::windows,
               C::map_screen,
               false,
               "ALT + 4 BIS 9",
               "ALT + 4 TO 9",
               "UMSATZ, BERICHT, FILIALEN, WACHSTUM, BÖRSE, BANK",
               "SALES, REPORT, SUBSIDIARIES, GROWTH, STOCKS, BANK",
               {chars('4', '9', m::alt)}},
    KeyBinding{KeyAction::menu_system,
               G::windows,
               C::map_screen,
               false,
               "ALT + S",
               "ALT + S",
               "SYSTEM-MENÜ",
               "SYSTEM MENU",
               {chars('s', 0, m::alt)}},
    KeyBinding{KeyAction::cancel,
               G::windows,
               C::windows,
               false,
               "ESC / RECHTSKLICK",
               "ESC / RIGHT CLICK",
               "ABBRECHEN, MENÜ ODER FENSTER SCHLIESSEN",
               "CANCEL, CLOSE A MENU OR A WINDOW",
               {key(ui::Key::escape), mouse(Pointer::right_click)}},
    KeyBinding{KeyAction::left_click_key,
               G::windows,
               C::windows,
               false,
               "ENTER / EINFG",
               "ENTER / INSERT",
               "WIE EIN LINKSKLICK",
               "LIKE A LEFT CLICK",
               {key(ui::Key::enter), key(ui::Key::insert)}},
    KeyBinding{KeyAction::right_click_key,
               G::windows,
               C::windows,
               false,
               "ENTF",
               "DELETE",
               "WIE EIN RECHTSKLICK",
               "LIKE A RIGHT CLICK",
               {key(ui::Key::del)}},
    KeyBinding{KeyAction::pointer_keys,
               G::windows,
               C::windows,
               false,
               "PFEILTASTEN",
               "ARROW KEYS",
               "MAUSZEIGER UM 8 PUNKTE BEWEGEN",
               "MOVE THE POINTER BY 8 PIXELS",
               {arrows()}},
    KeyBinding{KeyAction::message_close,
               G::windows,
               C::windows,
               false,
               "TASTE ODER KLICK",
               "ANY KEY OR CLICK",
               "NACHRICHT SCHLIESSEN",
               "CLOSE A MESSAGE",
               {any_key()}},
    KeyBinding{KeyAction::text_type,
               G::windows,
               C::text_entry,
               false,
               "TIPPEN, RÜCKTASTE",
               "TYPE, BACKSPACE",
               "NAMEN EINGEBEN UND KORRIGIEREN",
               "ENTER AND CORRECT A NAME",
               {chars('a', 'z'), chars('0', '9'), key(ui::Key::backspace)}},
    KeyBinding{KeyAction::question_answer,
               G::windows,
               C::question,
               false,
               "J / N",
               "Y / N",
               "FRAGE MIT JA / NEIN BEANTWORTEN",
               "ANSWER A QUESTION YES / NO",
               {chars('j'), chars('y'), chars('n')}},
    KeyBinding{KeyAction::entry_step,
               G::windows,
               C::rule_pages,
               true,
               "N / B",
               "N / B",
               "NÄCHSTER / VORIGER EINTRAG (REGELN, MODS)",
               "NEXT / PREVIOUS ENTRY (RULES, MODS)",
               {chars('n'), chars('b')}},
    KeyBinding{KeyAction::rule_pin,
               G::windows,
               C::rule_pages,
               true,
               "I",
               "I",
               "BESCHREIBUNG DER REGEL FESTHALTEN",
               "PIN THE DESCRIPTION OF THE RULE",
               {chars('i')}},
    KeyBinding{KeyAction::page_scroll,
               G::windows,
               C::rule_pages,
               true,
               "+ / -",
               "+ / -",
               "BLÄTTERN (REGELN, MODS), MUSIK LAUTER / LEISER (OPTIONEN)",
               "SCROLL (RULES, MODS), MUSIC LOUDER / QUIETER (OPTIONS)",
               {chars('+'), chars('='), chars('-')}},
    KeyBinding{KeyAction::volume_effects,
               G::windows,
               C::options,
               true,
               ", / .",
               ", / .",
               "GERÄUSCHE LEISER / LAUTER (OPTIONEN)",
               "SOUND EFFECTS QUIETER / LOUDER (OPTIONS)",
               {chars(','), chars('.'), chars('<')}},
    KeyBinding{KeyAction::mod_toggle,
               G::windows,
               C::mods,
               true,
               "LEER / E",
               "SPACE / E",
               "MOD EIN- ODER AUSSCHALTEN, WERT ÄNDERN",
               "SWITCH A MOD ON OR OFF, CHANGE A VALUE",
               {chars(' '), chars('e')}},
    KeyBinding{KeyAction::mod_move,
               G::windows,
               C::mods,
               true,
               "U / D",
               "U / D",
               "MOD NACH OBEN / UNTEN SCHIEBEN",
               "MOVE A MOD UP / DOWN",
               {chars('u'), chars('d')}},
    KeyBinding{KeyAction::mod_buttons,
               G::windows,
               C::mods,
               true,
               "S, O, X, P",
               "S, O, X, P",
               "EINSTELLUNGEN, ORDNER, EXTRAS, SUPPORT-PAKET",
               "SETTINGS, FOLDER, EXTRAS, SUPPORT BUNDLE",
               {chars('s'), chars('o'), chars('x'), chars('p')}},
    KeyBinding{KeyAction::mod_back,
               G::windows,
               C::mods,
               true,
               "Q",
               "Q",
               "ZURÜCK ZUR MOD-LISTE",
               "BACK TO THE MOD LIST",
               {chars('q')}},
    KeyBinding{KeyAction::video_skip,
               G::windows,
               C::video,
               false,
               "LEER, S / ESC",
               "SPACE, S / ESC",
               "VIDEO ÜBERSPRINGEN / ALLE VIDEOS ÜBERSPRINGEN",
               "SKIP THE VIDEO / SKIP ALL VIDEOS",
               {chars(' '), chars('s'), key(ui::Key::enter), key(ui::Key::escape)}},

    // Game speed.
    KeyBinding{KeyAction::fast_forward,
               G::speed,
               C::map_screen,
               false,
               "KLICK AUF SANDUHR",
               "CLICK THE HOURGLASS",
               "SCHNELLGANG: DIE ZEIT LÄUFT SO SCHNELL WIE MÖGLICH",
               "FAST FORWARD: TIME RUNS AS FAST AS IT CAN",
               {mouse(Pointer::left_click)}},
    // Pending: feat-204-turbo (multipliers on further clicks), reconciled when it is merged.
    KeyBinding{KeyAction::turbo,
               G::speed,
               C::fast_forward,
               true,
               "WEITERE KLICKS",
               "MORE CLICKS",
               "NOCH SCHNELLER: X1,5, X2, X3, X4, X5",
               "FASTER STILL: X1.5, X2, X3, X4, X5",
               {mouse(Pointer::left_click)}},
    KeyBinding{KeyAction::fast_forward_end,
               G::speed,
               C::fast_forward,
               false,
               "ESC / RECHTSKLICK",
               "ESC / RIGHT CLICK",
               "SCHNELLGANG BEENDEN",
               "END FAST FORWARD",
               {key(ui::Key::escape), mouse(Pointer::right_click)}},
    KeyBinding{KeyAction::speed_wheel_menu,
               G::speed,
               C::speed_row,
               true,
               "RAD AUF SPIELTAKT",
               "WHEEL ON GAME SPEED",
               "TEMPO IN DER ZEILE SPIELTAKT DES SYSTEM-MENÜS ÄNDERN",
               "CHANGE THE SPEED ON THE GAME SPEED ROW OF THE SYSTEM MENU",
               {mouse(Pointer::wheel)}},
    // Pending: fix-183-spieltakt-wheel (the wheel on the Spieltakt window), reconciled when it is merged.
    KeyBinding{KeyAction::speed_wheel_window,
               G::speed,
               C::speed_window,
               true,
               "RAD IM FENSTER",
               "WHEEL IN THE WINDOW",
               "DEN SCHIEBER IM FENSTER SPIELTAKT UM EINE STUFE",
               "MOVE THE GAME SPEED SLIDER ONE STEP",
               {mouse(Pointer::wheel)}},

    // Modern extras.
    KeyBinding{KeyAction::help,
               G::extras,
               C::anywhere,
               true,
               "F1 / H",
               "F1 / H",
               "DIESE HILFE ÖFFNEN UND SCHLIESSEN (H NICHT BEIM TIPPEN)",
               "OPEN AND CLOSE THIS HELP (H NOT WHILE TYPING A NAME)",
               {key(ui::Key::f1), chars('h')}},
    KeyBinding{KeyAction::help_scroll,
               G::extras,
               C::help,
               true,
               "PFEILE, BILD AUF/AB",
               "ARROWS, PAGE UP/DOWN",
               "IN DIESER HILFE BLÄTTERN, AUCH MIT DEM MAUSRAD",
               "SCROLL THIS HELP, THE WHEEL TOO",
               {arrows(), mouse(Pointer::wheel)}},
    KeyBinding{KeyAction::fullscreen,
               G::extras,
               C::anywhere,
               false,
               "F11",
               "F11",
               "VOLLBILD AN / AUS",
               "FULL SCREEN ON / OFF",
               {key(ui::Key::f11)}},
    KeyBinding{KeyAction::diagnostics,
               G::extras,
               C::anywhere,
               false,
               "STRG + F1",
               "CTRL + F1",
               "TECHNISCHE ANZEIGE (BILDRATE, KAMERA)",
               "DIAGNOSTICS (FRAME RATE, CAMERA)",
               {key(ui::Key::f1, m::ctrl)}},
    // Pending: feat-178-mouse-confine (Ctrl + Alt frees a confined mouse), reconciled when it is merged.
    KeyBinding{KeyAction::free_mouse,
               G::extras,
               C::anywhere,
               false,
               "STRG + ALT HALTEN",
               "HOLD CTRL + ALT",
               "MAUS AUS DEM FENSTER LASSEN, WENN SIE DARIN GEHALTEN WIRD",
               "LET THE MOUSE OUT WHEN IT IS KEPT IN THE WINDOW",
               {held(m::ctrl | m::alt)}},
    KeyBinding{KeyAction::list_wheel,
               G::extras,
               C::lists,
               true,
               "MAUSRAD IN LISTEN",
               "WHEEL IN LISTS",
               "BLÄTTERN, AM ENDE DER LISTE DIE AUSWAHL WEITERSCHIEBEN",
               "SCROLL, AT THE END OF THE LIST MOVE THE SELECTION",
               {mouse(Pointer::wheel)}},
    KeyBinding{KeyAction::form_skip,
               G::extras,
               C::form,
               true,
               "ESC (FORMULAR)",
               "ESC (ID FORM)",
               "DAS IDENTIFIKATIONSFORMULAR BEIM START ÜBERSPRINGEN",
               "SKIP THE IDENTIFICATION FORM AT THE START",
               {key(ui::Key::escape), mouse(Pointer::right_click)}},
};

// Every action exactly once, in the enum's order of the groups (checked at compile time).
constexpr bool actions_unique() {
    for (std::size_t i = 0; i < kBindings.size(); ++i) {
        for (std::size_t j = i + 1; j < kBindings.size(); ++j) {
            if (kBindings[i].action == kBindings[j].action) {
                return false;
            }
        }
    }
    return true;
}
static_assert(actions_unique(), "a KeyAction appears twice in the key table");

constexpr bool groups_in_order() {
    for (std::size_t i = 1; i < kBindings.size(); ++i) {
        if (kBindings[i].group < kBindings[i - 1].group) {
            return false;
        }
    }
    return true;
}
static_assert(groups_in_order(), "the key table must list its groups in KeyGroup order");

struct GroupTitle {
    std::string_view de;
    std::string_view en;
};
constexpr std::array<GroupTitle, kKeyGroupCount> kGroupTitles{{{"KARTE UND ANSICHT", "MAP AND VIEW"},
                                                               {"WERKZEUGE UND BAUEN", "TOOLS AND BUILDING"},
                                                               {"MENÜS UND FENSTER", "MENUS AND WINDOWS"},
                                                               {"SPIELTEMPO", "GAME SPEED"},
                                                               {"MODERN-EXTRAS", "MODERN EXTRAS"}}};

std::uint8_t mods_of(const ui::KeyInput& in) noexcept {
    std::uint8_t mods = 0;
    if (in.shift_left || in.shift_right) {
        mods |= m::shift;
    }
    if (in.shift_right && !in.shift_left) {
        mods |= m::right_shift;
    }
    if (in.ctrl) {
        mods |= m::ctrl;
    }
    if (in.alt) {
        mods |= m::alt;
    }
    return mods;
}

bool is_arrow(ui::Key k) noexcept {
    switch (k) {
        case ui::Key::up:
        case ui::Key::down:
        case ui::Key::left:
        case ui::Key::right:
        case ui::Key::home:
        case ui::Key::end:
        case ui::Key::page_up:
        case ui::Key::page_down:
            return true;
        default:
            return false;
    }
}

}  // namespace

std::span<const KeyBinding> key_bindings() noexcept {
    return kBindings;
}

const KeyBinding& key_binding(KeyAction action) noexcept {
    const auto it = std::ranges::find(kBindings, action, &KeyBinding::action);
    // Cannot fail: every action has a row (keymap_test.cpp); the first row keeps it from being undefined.
    if (it == kBindings.end()) {
        OA4_LOG_ERROR("app", "key action {} has no row in the key table", static_cast<int>(action));
        return kBindings.front();
    }
    return *it;
}

std::string_view key_group_title(KeyGroup group, Language language) noexcept {
    const GroupTitle& t = kGroupTitles.at(static_cast<std::size_t>(group));
    return language == Language::de ? t.de : t.en;
}

bool chord_matches(const KeyChord& chord, const ui::KeyInput& input) noexcept {
    std::uint8_t mods = mods_of(input);
    // A chord without right_shift accepts either Shift key; one with it only the right one, alone.
    mods &= static_cast<std::uint8_t>((chord.mods & m::right_shift) == 0 ? ~m::right_shift : ~m::shift);
    if (mods != chord.mods) {
        return false;
    }
    switch (chord.kind) {
        case ChordKind::key:
            return input.key == chord.key;
        case ChordKind::characters: {
            if (input.key != ui::Key::character) {
                return false;
            }
            const char last = chord.ch_last != 0 ? chord.ch_last : chord.ch;
            return input.ch >= chord.ch && input.ch <= last;
        }
        case ChordKind::arrows:
            return is_arrow(input.key);
        default:
            return false;
    }
}

bool key_matches(KeyAction action, const ui::KeyInput& input) noexcept {
    return std::ranges::any_of(key_binding(action).chords,
                               [&input](const KeyChord& c) { return chord_matches(c, input); });
}

char key_char(KeyAction action) noexcept {
    for (const KeyChord& c : key_binding(action).chords) {
        if (c.kind == ChordKind::characters) {
            return c.ch;
        }
    }
    return 0;
}

}  // namespace oa4::app

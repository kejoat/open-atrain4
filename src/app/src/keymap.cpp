#include "oa4/app/keymap.hpp"

#include <algorithm>
#include <cctype>
#include <format>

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
constexpr KeyChord fkey(int n) {
    return {.kind = ChordKind::key, .key = ui::Key::function, .ch = static_cast<char>(n)};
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
    KeyBinding{KeyAction::map_arrow_up,
               G::map,
               C::map_screen,
               true,
               "PFEIL HOCH",
               "ARROW UP",
               "KARTE NACH OBEN VERSCHIEBEN, WIE MIT R. UMSCHALT + PFEIL",
               "SCROLL THE MAP UP, LIKE RIGHT SHIFT + ARROW",
               {key(ui::Key::up)}},
    KeyBinding{KeyAction::map_arrow_down,
               G::map,
               C::map_screen,
               true,
               "PFEIL RUNTER",
               "ARROW DOWN",
               "KARTE NACH UNTEN VERSCHIEBEN",
               "SCROLL THE MAP DOWN",
               {key(ui::Key::down)}},
    KeyBinding{KeyAction::map_arrow_left,
               G::map,
               C::map_screen,
               true,
               "PFEIL LINKS",
               "ARROW LEFT",
               "KARTE NACH LINKS VERSCHIEBEN",
               "SCROLL THE MAP LEFT",
               {key(ui::Key::left)}},
    KeyBinding{KeyAction::map_arrow_right,
               G::map,
               C::map_screen,
               true,
               "PFEIL RECHTS",
               "ARROW RIGHT",
               "KARTE NACH RECHTS VERSCHIEBEN",
               "SCROLL THE MAP RIGHT",
               {key(ui::Key::right)}},
    KeyBinding{KeyAction::satellite,
               G::map,
               C::map_screen,
               false,
               "STRG + S",
               "CTRL + S",
               "SATELLITENKARTE ZUKLAPPEN UND WIEDER AUFKLAPPEN",
               "FOLD THE SATELLITE MAP AWAY AND BACK",
               {chars('s', 0, m::ctrl)}},
    KeyBinding{KeyAction::map_overlay,
               G::map,
               C::map_screen,
               true,
               "O",
               "O",
               "KARTEN-OVERLAY WEITERSCHALTEN: BODENWERT, DICHTE, NACHFRAGE, EINZUG, MATERIAL",
               "CYCLE THE MAP OVERLAY: LAND VALUE, DENSITY, DEMAND, CATCHMENT, MATERIAL",
               {chars('o')}},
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
    KeyBinding{KeyAction::reserve_click,
               G::tools,
               C::tools,
               true,
               "ALT + KLICK",
               "ALT + CLICK",
               "GEBÄUDE AUF EIGENEM LAND NUR RESERVIEREN (WENN IN DEN OPTIONEN AN)",
               "ONLY RESERVE A BUILDING ON YOUR OWN LAND (WHEN ON IN THE OPTIONS)",
               {mouse(Pointer::left_click, m::alt)}},
    KeyBinding{KeyAction::level_up,
               G::tools,
               C::tools,
               true,
               "E",
               "E",
               "EBENE HÖHER, WIE IM FENSTER EBENE",
               "LEVEL UP, AS IN THE LEVEL WINDOW",
               {chars('e')}},
    KeyBinding{KeyAction::level_down,
               G::tools,
               C::tools,
               true,
               "Q",
               "Q",
               "EBENE TIEFER, WIE IM FENSTER EBENE",
               "LEVEL DOWN, AS IN THE LEVEL WINDOW",
               {chars('q')}},
    KeyBinding{KeyAction::build_level_wheel,
               G::tools,
               C::tools,
               true,
               "UMSCHALT + MAUSRAD",
               "SHIFT + WHEEL",
               "BAUEBENE VON GLEIS, FAHRBAHN, BRÜCKE (L-3 BIS L08), TUNNEL: EBENE",
               "BUILD LEVEL OF RAIL, ROAD, BRIDGE (L-3 TO L08), TUNNEL: LEVEL",
               {mouse(Pointer::wheel, m::shift)}},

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
    KeyBinding{KeyAction::entry_next,
               G::windows,
               C::rule_pages,
               true,
               "N",
               "N",
               "NÄCHSTE REGEL WÄHLEN (PATCHES, SPIELREGELN)",
               "SELECT THE NEXT RULE (PATCHES, GAME RULES)",
               {chars('n')}},
    KeyBinding{KeyAction::entry_prev,
               G::windows,
               C::rule_pages,
               true,
               "B",
               "B",
               "VORIGE REGEL WÄHLEN (PATCHES, SPIELREGELN)",
               "SELECT THE PREVIOUS RULE (PATCHES, GAME RULES)",
               {chars('b')}},
    KeyBinding{KeyAction::rule_pin,
               G::windows,
               C::rule_pages,
               true,
               "I",
               "I",
               "BESCHREIBUNG DER REGEL FESTHALTEN",
               "PIN THE DESCRIPTION OF THE RULE",
               {chars('i')}},
    KeyBinding{KeyAction::rule_scroll_down,
               G::windows,
               C::rule_pages,
               true,
               "+",
               "+",
               "BESCHREIBUNG NACH UNTEN BLÄTTERN (PATCHES, SPIELREGELN)",
               "SCROLL THE DESCRIPTION DOWN (PATCHES, GAME RULES)",
               {chars('+'), chars('=')}},
    KeyBinding{KeyAction::rule_scroll_up,
               G::windows,
               C::rule_pages,
               true,
               "-",
               "-",
               "BESCHREIBUNG NACH OBEN BLÄTTERN (PATCHES, SPIELREGELN)",
               "SCROLL THE DESCRIPTION UP (PATCHES, GAME RULES)",
               {chars('-')}},
    KeyBinding{KeyAction::volume_music,
               G::windows,
               C::options,
               true,
               "+ / -",
               "+ / -",
               "MUSIK LAUTER / LEISER (OPTIONEN)",
               "MUSIC LOUDER / QUIETER (OPTIONS)",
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
    KeyBinding{KeyAction::mods_nav,
               G::windows,
               C::mods,
               true,
               "N / B, + / -",
               "N / B, + / -",
               "EINTRAG WÄHLEN, BESCHREIBUNG BLÄTTERN (MODS)",
               "SELECT AN ENTRY, SCROLL THE DESCRIPTION (MODS)",
               {chars('n'), chars('b'), chars('+'), chars('-')}},
    KeyBinding{KeyAction::video_skip,
               G::windows,
               C::video,
               false,
               "LEER, S / ESC",
               "SPACE, S / ESC",
               "VIDEO ÜBERSPRINGEN / ALLE VIDEOS ÜBERSPRINGEN",
               "SKIP THE VIDEO / SKIP ALL VIDEOS",
               {chars(' '), chars('s'), key(ui::Key::enter), key(ui::Key::escape)}},
    // The lists and the history of the Modern run (#264); also rows of the System menu.
    KeyBinding{KeyAction::vehicle_list,
               G::windows,
               C::map_screen,
               true,
               "V",
               "V",
               "FAHRZEUGLISTE ÖFFNEN UND SCHLIESSEN (ZEILE KLICKEN: ZUM FAHRZEUG)",
               "OPEN AND CLOSE THE VEHICLE LIST (CLICK A ROW: GO TO THE VEHICLE)",
               {chars('v')}},
    KeyBinding{KeyAction::station_list,
               G::windows,
               C::map_screen,
               true,
               "T",
               "T",
               "STATIONSLISTE ÖFFNEN UND SCHLIESSEN (ZEILE KLICKEN: ZUR STATION)",
               "OPEN AND CLOSE THE STATION LIST (CLICK A ROW: GO TO THE STATION)",
               {chars('t')}},
    KeyBinding{KeyAction::history_graph,
               G::windows,
               C::map_screen,
               true,
               "G",
               "G",
               "VERLAUF VON KASSE, GEWINN, EINWOHNERN UND KURS ÖFFNEN UND SCHLIESSEN",
               "OPEN AND CLOSE THE GRAPHS OF CASH, PROFIT, POPULATION AND SHARE PRICE",
               {chars('g')}},
    // The INFORMATION menu (#315): GESAMTPLAN, LINIEN, FAHRPLÄNE and the log and the lists.
    KeyBinding{KeyAction::info_menu,
               G::windows,
               C::map_screen,
               true,
               "I",
               "I",
               "INFORMATION-MENÜ ÖFFNEN UND SCHLIESSEN (GESAMTPLAN, LINIEN, FAHRPLÄNE, LOG, LISTEN)",
               "OPEN AND CLOSE THE INFORMATION MENU (OVERVIEW, LINE MAP, TIMETABLES, LOG, LISTS)",
               {chars('i')}},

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
    KeyBinding{KeyAction::message_log,
               G::extras,
               C::anywhere,
               true,
               "L",
               "L",
               "NACHRICHTEN-LOG ÖFFNEN UND SCHLIESSEN (L NICHT BEIM TIPPEN)",
               "OPEN AND CLOSE THE MESSAGE LOG (L NOT WHILE TYPING A NAME)",
               {chars('l')}},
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
    KeyBinding{KeyAction::quick_save,
               G::extras,
               C::anywhere,
               true,
               "F5",
               "F5",
               "SCHNELL SPEICHERN (EIGENER PLATZ, ÜBERSCHREIBT KEINEN SPIELSTAND)",
               "QUICK SAVE (OWN SLOT, NEVER OVERWRITES A SAVED GAME)",
               {fkey(5)}},
    KeyBinding{KeyAction::quick_load,
               G::extras,
               C::anywhere,
               true,
               "F9",
               "F9",
               "SCHNELLSPEICHERUNG LADEN, MIT FRAGE BEI UNGESICHERTEM SPIEL",
               "LOAD THE QUICK SAVE, ASKS FIRST WHEN THE GAME IS UNSAVED",
               {fkey(9)}},

    // The map editor (editor_ui; #242): the same table, so the help and the keybindings window show and rebind them.
    KeyBinding{KeyAction::editor_tool_select,
               G::editor,
               C::editor,
               true,
               "S",
               "S",
               "WERKZEUG AUSWÄHLEN: ZEIGT, WAS AUF EINER ZELLE IST",
               "SELECT TOOL: SHOWS WHAT IS ON A CELL",
               {chars('s')}},
    KeyBinding{KeyAction::editor_tool_height,
               G::editor,
               C::editor,
               true,
               "H",
               "H",
               "WERKZEUG GELÄNDE: HÖHEN HEBEN UND SENKEN",
               "TERRAIN TOOL: RAISE AND LOWER THE LAND",
               {chars('h')}},
    KeyBinding{KeyAction::editor_tool_ground,
               G::editor,
               C::editor,
               true,
               "G",
               "G",
               "WERKZEUG BODEN: BODENARTEN MALEN",
               "GROUND TOOL: PAINT GROUND TYPES",
               {chars('g')}},
    KeyBinding{KeyAction::editor_tool_building,
               G::editor,
               C::editor,
               true,
               "B",
               "B",
               "WERKZEUG GEBÄUDE: GEBÄUDE SETZEN",
               "BUILDINGS TOOL: PLACE BUILDINGS",
               {chars('b')}},
    KeyBinding{KeyAction::editor_tool_tower,
               G::editor,
               C::editor,
               true,
               "T",
               "T",
               "WERKZEUG STADT: HÄUSER UND HOCHHÄUSER",
               "TOWN TOOL: HOUSES AND HIGH-RISES",
               {chars('t')}},
    KeyBinding{KeyAction::editor_tool_rail,
               G::editor,
               C::editor,
               true,
               "R",
               "R",
               "WERKZEUG GLEISE LEGEN",
               "RAIL TOOL: LAY TRACK",
               {chars('r')}},
    KeyBinding{KeyAction::editor_tool_road,
               G::editor,
               C::editor,
               true,
               "W",
               "W",
               "WERKZEUG STRASSEN LEGEN",
               "ROAD TOOL: LAY ROADS",
               {chars('w')}},
    KeyBinding{KeyAction::editor_tool_station,
               G::editor,
               C::editor,
               true,
               "A",
               "A",
               "WERKZEUG BAHNHÖFE UND HALTESTELLEN",
               "STATION TOOL: STATIONS AND BUS STOPS",
               {chars('a')}},
    KeyBinding{KeyAction::editor_tool_demolish,
               G::editor,
               C::editor,
               true,
               "D",
               "D",
               "WERKZEUG ABRISS",
               "DEMOLISH TOOL",
               {chars('d')}},
    KeyBinding{KeyAction::editor_tool_vehicle,
               G::editor,
               C::editor,
               true,
               "V",
               "V",
               "WERKZEUG FAHRZEUGE AUF DIE KARTE STELLEN",
               "VEHICLE TOOL: PUT VEHICLES ON THE MAP",
               {chars('v')}},
    KeyBinding{KeyAction::editor_tool_super_project,
               G::editor,
               C::editor,
               true,
               "P",
               "P",
               "WERKZEUG GROSSPROJEKTE",
               "SUPER PROJECT TOOL",
               {chars('p')}},
    KeyBinding{KeyAction::editor_tool_scenario,
               G::editor,
               C::editor,
               true,
               "C",
               "C",
               "WERKZEUG SZENARIO: START, ZIELE, REGELN",
               "SCENARIO TOOL: START, GOALS, RULES",
               {chars('c')}},
    KeyBinding{KeyAction::editor_undo,
               G::editor,
               C::editor,
               true,
               "STRG + Z",
               "CTRL + Z",
               "LETZTEN SCHRITT RÜCKGÄNGIG MACHEN",
               "UNDO THE LAST STEP",
               {chars('z', 0, m::ctrl)}},
    KeyBinding{KeyAction::editor_redo,
               G::editor,
               C::editor,
               true,
               "STRG + Y",
               "CTRL + Y",
               "RÜCKGÄNGIG GEMACHTEN SCHRITT WIEDERHOLEN",
               "REDO AN UNDONE STEP",
               {chars('y', 0, m::ctrl)}},
    KeyBinding{KeyAction::editor_save,
               G::editor,
               C::editor,
               true,
               "STRG + S",
               "CTRL + S",
               "KARTE SPEICHERN",
               "SAVE THE MAP",
               {chars('s', 0, m::ctrl)}},
    KeyBinding{KeyAction::editor_save_as,
               G::editor,
               C::editor,
               true,
               "STRG + UMSCHALT + S",
               "CTRL + SHIFT + S",
               "KARTE UNTER NEUEM NAMEN SPEICHERN",
               "SAVE THE MAP UNDER A NEW NAME",
               {chars('s', 0, m::ctrl | m::shift)}},
    KeyBinding{KeyAction::editor_open,
               G::editor,
               C::editor,
               true,
               "STRG + O",
               "CTRL + O",
               "KARTE ÖFFNEN",
               "OPEN A MAP",
               {chars('o', 0, m::ctrl)}},
    KeyBinding{KeyAction::editor_new,
               G::editor,
               C::editor,
               true,
               "STRG + N",
               "CTRL + N",
               "NEUE LEERE KARTE",
               "NEW BLANK MAP",
               {chars('n', 0, m::ctrl)}},
    KeyBinding{KeyAction::editor_expert,
               G::editor,
               C::editor,
               true,
               "STRG + E",
               "CTRL + E",
               "EXPERTENMODUS AN / AUS",
               "EXPERT MODE ON / OFF",
               {chars('e', 0, m::ctrl)}},
    KeyBinding{KeyAction::editor_overlays,
               G::editor,
               C::editor,
               true,
               "F2",
               "F2",
               "HILFSLINIEN AN / AUS",
               "SHOW / HIDE THE OVERLAYS",
               {fkey(2)}},
    KeyBinding{KeyAction::editor_grid,
               G::editor,
               C::editor,
               true,
               "STRG + G",
               "CTRL + G",
               "ZELLRASTER AN / AUS",
               "CELL GRID ON / OFF",
               {chars('g', 0, m::ctrl)}},
    KeyBinding{KeyAction::editor_half_size,
               G::editor,
               C::editor,
               true,
               "F5",
               "F5",
               "HALBE GRÖSSE (ZOOM) AN / AUS, WIE DAS MAUSRAD",
               "HALF SIZE (ZOOM) ON / OFF, LIKE THE WHEEL",
               {fkey(5)}},
    KeyBinding{KeyAction::editor_rotated,
               G::editor,
               C::editor,
               true,
               "F6",
               "F6",
               "180-GRAD-ANSICHT AN / AUS",
               "180 DEGREE VIEW ON / OFF",
               {fkey(6)}},
    KeyBinding{KeyAction::editor_mesh,
               G::editor,
               C::editor,
               true,
               "F7",
               "F7",
               "GITTER DES SPIELS (MESH) AN / AUS",
               "GRID OF THE GAME (MESH) ON / OFF",
               {fkey(7)}},
    KeyBinding{KeyAction::editor_cut_down,
               G::editor,
               C::editor,
               true,
               "F8",
               "F8",
               "TIEFSTE SICHTBARE EBENE UM EINS SENKEN",
               "LOWER THE DEEPEST VISIBLE LEVEL BY ONE",
               {fkey(8)}},
    KeyBinding{KeyAction::editor_cut_up,
               G::editor,
               C::editor,
               true,
               "F9",
               "F9",
               "TIEFSTE SICHTBARE EBENE UM EINS HEBEN",
               "RAISE THE DEEPEST VISIBLE LEVEL BY ONE",
               {fkey(9)}},
    KeyBinding{KeyAction::editor_level_up,
               G::editor,
               C::editor,
               true,
               "E",
               "E",
               "ARBEITSEBENE HÖHER, WIE IM SPIEL (FRÜHER: BILD AUF)",
               "WORKING LEVEL UP, AS IN THE GAME (BEFORE: PAGE UP)",
               {chars('e')}},
    KeyBinding{KeyAction::editor_level_down,
               G::editor,
               C::editor,
               true,
               "Q",
               "Q",
               "ARBEITSEBENE TIEFER, WIE IM SPIEL (FRÜHER: BILD AB)",
               "WORKING LEVEL DOWN, AS IN THE GAME (BEFORE: PAGE DOWN)",
               {chars('q')}},
    KeyBinding{KeyAction::editor_brush_smaller,
               G::editor,
               C::editor,
               true,
               "KLAMMER AUF",
               "BRACKET OPEN",
               "PINSEL KLEINER",
               "SMALLER BRUSH",
               {chars('[')}},
    KeyBinding{KeyAction::editor_brush_larger,
               G::editor,
               C::editor,
               true,
               "KLAMMER ZU",
               "BRACKET CLOSE",
               "PINSEL GRÖSSER",
               "LARGER BRUSH",
               {chars(']')}},
    KeyBinding{KeyAction::editor_cancel,
               G::editor,
               C::editor,
               true,
               "ESC",
               "ESC",
               "DEN AKTUELLEN STRICH ABBRECHEN",
               "CANCEL THE CURRENT STROKE",
               {key(ui::Key::escape)}},
    KeyBinding{KeyAction::editor_help,
               G::editor,
               C::editor,
               true,
               "F1",
               "F1",
               "DIESE TASTENHILFE ÖFFNEN UND SCHLIESSEN (H IST DAS GELÄNDE-WERKZEUG)",
               "OPEN AND CLOSE THIS KEY HELP (H IS THE TERRAIN TOOL)",
               {key(ui::Key::f1)}},
    KeyBinding{KeyAction::editor_station_turn,
               G::editor,
               C::editor_station,
               true,
               "R / UMSCHALT + R",
               "R / SHIFT + R",
               "NÄCHSTE / VORIGE BAHNHOFSART (STATT SCHIENEN-WERKZEUG)",
               "NEXT / PREVIOUS STATION TYPE (INSTEAD OF THE RAIL TOOL)",
               {chars('r'), chars('r', 0, m::shift)}},
    KeyBinding{KeyAction::editor_remove,
               G::editor,
               C::editor,
               true,
               "STRG HALTEN",
               "HOLD CTRL",
               "ABREISSEN / SENKEN / AUFNEHMEN STATT BAUEN, WIE IM SPIEL",
               "REMOVE / LOWER / PICK UP INSTEAD OF BUILD, AS IN THE GAME",
               {held(m::ctrl)}},
    KeyBinding{KeyAction::editor_build_over,
               G::editor,
               C::editor,
               true,
               "UMSCHALT + KLICK",
               "SHIFT + CLICK",
               "BAUEN UND DABEI WAS DA STEHT ERSETZEN, WIE IM SPIEL",
               "BUILD AND REPLACE WHAT STANDS THERE, AS IN THE GAME",
               {mouse(Pointer::left_click, m::shift)}},
    KeyBinding{KeyAction::editor_level_wheel,
               G::editor,
               C::editor,
               true,
               "ALT + MAUSRAD",
               "ALT + WHEEL",
               "ARBEITSEBENE HÖHER / TIEFER, WIE IM SPIEL",
               "WORKING LEVEL UP / DOWN, AS IN THE GAME",
               {mouse(Pointer::wheel, m::alt)}},
    KeyBinding{KeyAction::editor_zoom_wheel,
               G::editor,
               C::editor,
               true,
               "MAUSRAD",
               "MOUSE WHEEL",
               "KARTE ZOOMEN (NORMAL / HALBE GRÖSSE)",
               "ZOOM THE MAP (NORMAL / HALF SIZE)",
               {mouse(Pointer::wheel)}},
    KeyBinding{KeyAction::editor_pan,
               G::editor,
               C::editor,
               true,
               "MITTLERE MAUSTASTE",
               "MIDDLE BUTTON",
               "KARTE ZIEHEN, PFEILTASTEN VERSCHIEBEN SIE ZELLENWEISE",
               "DRAG THE MAP, THE ARROW KEYS SCROLL IT BY CELLS",
               {mouse(Pointer::middle_drag)}},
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
                                                               {"MODERN-EXTRAS", "MODERN EXTRAS"},
                                                               {"KARTENEDITOR", "MAP EDITOR"}}};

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
            return input.key == chord.key && (chord.key != ui::Key::function || input.ch == chord.ch);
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
    const std::array<KeyChord, 4> chords = effective_chords(action);
    return std::ranges::any_of(chords, [&input](const KeyChord& c) { return chord_matches(c, input); });
}

char key_char(KeyAction action) noexcept {
    for (const KeyChord& c : effective_chords(action)) {
        if (c.kind == ChordKind::characters) {
            return c.ch;
        }
    }
    return 0;
}

bool key_code_matches(KeyAction action, std::uint16_t code) noexcept {
    if (code >= 0x80) {
        return false;
    }
    const char c = static_cast<char>(std::tolower(static_cast<int>(code)));
    return std::ranges::any_of(effective_chords(action), [c](const KeyChord& k) {
        const char last = k.ch_last != 0 ? k.ch_last : k.ch;
        return k.kind == ChordKind::characters && (k.mods == 0 || k.mods == m::shift) && c >= k.ch && c <= last;
    });
}

namespace {

constexpr std::array<std::string_view, kKeyActionCount> kActionIds{"map_scroll_keys",
                                                                   "map_scroll_digits",
                                                                   "map_arrow_up",
                                                                   "map_arrow_down",
                                                                   "map_arrow_left",
                                                                   "map_arrow_right",
                                                                   "satellite",
                                                                   "wheel_map",
                                                                   "wheel_sideways",
                                                                   "drag_map",
                                                                   "edge_scroll",
                                                                   "split_drag",
                                                                   "level_wheel",
                                                                   "tool_drag",
                                                                   "tool_end",
                                                                   "tool_variant",
                                                                   "super_project_turn",
                                                                   "remove_held",
                                                                   "remove_click",
                                                                   "build_over",
                                                                   "reserve_click",
                                                                   "level_up",
                                                                   "level_down",
                                                                   "build_level_wheel",
                                                                   "menu_left",
                                                                   "menu_bottom",
                                                                   "menu_system",
                                                                   "cancel",
                                                                   "left_click_key",
                                                                   "right_click_key",
                                                                   "pointer_keys",
                                                                   "message_close",
                                                                   "text_type",
                                                                   "question_answer",
                                                                   "entry_next",
                                                                   "entry_prev",
                                                                   "rule_pin",
                                                                   "rule_scroll_down",
                                                                   "rule_scroll_up",
                                                                   "volume_effects",
                                                                   "mod_toggle",
                                                                   "mod_move",
                                                                   "mod_buttons",
                                                                   "mod_back",
                                                                   "mods_nav",
                                                                   "volume_music",
                                                                   "video_skip",
                                                                   "fast_forward",
                                                                   "turbo",
                                                                   "fast_forward_end",
                                                                   "speed_wheel_menu",
                                                                   "speed_wheel_window",
                                                                   "help",
                                                                   "help_scroll",
                                                                   "fullscreen",
                                                                   "diagnostics",
                                                                   "free_mouse",
                                                                   "list_wheel",
                                                                   "form_skip",
                                                                   "editor_tool_select",
                                                                   "editor_tool_height",
                                                                   "editor_tool_ground",
                                                                   "editor_tool_building",
                                                                   "editor_tool_tower",
                                                                   "editor_tool_rail",
                                                                   "editor_tool_road",
                                                                   "editor_tool_station",
                                                                   "editor_tool_demolish",
                                                                   "editor_tool_vehicle",
                                                                   "editor_tool_super_project",
                                                                   "editor_tool_scenario",
                                                                   "editor_undo",
                                                                   "editor_redo",
                                                                   "editor_save",
                                                                   "editor_save_as",
                                                                   "editor_open",
                                                                   "editor_new",
                                                                   "editor_expert",
                                                                   "editor_overlays",
                                                                   "editor_grid",
                                                                   "editor_half_size",
                                                                   "editor_rotated",
                                                                   "editor_mesh",
                                                                   "editor_cut_down",
                                                                   "editor_cut_up",
                                                                   "editor_level_up",
                                                                   "editor_level_down",
                                                                   "editor_brush_smaller",
                                                                   "editor_brush_larger",
                                                                   "editor_cancel",
                                                                   "editor_help",
                                                                   "editor_station_turn",
                                                                   "editor_remove",
                                                                   "editor_build_over",
                                                                   "editor_level_wheel",
                                                                   "editor_zoom_wheel",
                                                                   "editor_pan",
                                                                   "quick_save",
                                                                   "quick_load",
                                                                   "message_log",
                                                                   "map_overlay",
                                                                   "vehicle_list",
                                                                   "station_list",
                                                                   "history_graph",
                                                                   "info_menu"};

// The active overrides (the app sets them from the settings; empty = the table). One per action.
std::array<std::optional<KeyChord>, kKeyActionCount> g_override{};

struct KeyName {
    ui::Key key;
    std::string_view text;
    std::string_view de;
    std::string_view en;
};
constexpr std::array kKeyNames{KeyName{ui::Key::enter, "enter", "EINGABE", "ENTER"},
                               KeyName{ui::Key::escape, "escape", "ESC", "ESC"},
                               KeyName{ui::Key::backspace, "backspace", "RÜCK", "BACKSPACE"},
                               KeyName{ui::Key::insert, "insert", "EINFG", "INSERT"},
                               KeyName{ui::Key::del, "delete", "ENTF", "DELETE"},
                               KeyName{ui::Key::up, "up", "PFEIL HOCH", "UP"},
                               KeyName{ui::Key::down, "down", "PFEIL RUNTER", "DOWN"},
                               KeyName{ui::Key::left, "left", "PFEIL LINKS", "LEFT"},
                               KeyName{ui::Key::right, "right", "PFEIL RECHTS", "RIGHT"},
                               KeyName{ui::Key::home, "home", "POS1", "HOME"},
                               KeyName{ui::Key::end, "end", "ENDE", "END"},
                               KeyName{ui::Key::page_up, "pageup", "BILD AUF", "PAGE UP"},
                               KeyName{ui::Key::page_down, "pagedown", "BILD AB", "PAGE DOWN"}};

const KeyName* key_name_of(ui::Key key) noexcept {
    const auto it = std::ranges::find(kKeyNames, key, &KeyName::key);
    return it == kKeyNames.end() ? nullptr : &*it;
}

// Right Shift counts as Shift when keys are compared with each other.
std::uint8_t plain_mods(std::uint8_t mods) noexcept {
    if ((mods & m::right_shift) != 0) {
        mods = static_cast<std::uint8_t>((mods | m::shift) & ~m::right_shift);
    }
    return mods;
}

bool same_chord(const KeyChord& a, const KeyChord& b) noexcept {
    return a.kind == b.kind && a.key == b.key && a.ch == b.ch && a.ch_last == b.ch_last && a.mods == b.mods &&
           a.pointer == b.pointer;
}

bool is_key_chord(const KeyChord& c) noexcept {
    return c.kind == ChordKind::key || c.kind == ChordKind::characters || c.kind == ChordKind::arrows;
}

bool is_editor_context(KeyContext c) noexcept {
    return c == KeyContext::editor || c == KeyContext::editor_station;
}

// True when one key press can match both chords.
bool chords_collide(const KeyChord& a, const KeyChord& b) noexcept {
    if (!is_key_chord(a) || !is_key_chord(b) || plain_mods(a.mods) != plain_mods(b.mods)) {
        return false;
    }
    if (a.kind == ChordKind::arrows || b.kind == ChordKind::arrows) {
        const KeyChord& other = a.kind == ChordKind::arrows ? b : a;
        return other.kind == ChordKind::arrows || (other.kind == ChordKind::key && is_arrow(other.key));
    }
    if (a.kind != b.kind) {
        return false;
    }
    if (a.kind == ChordKind::key) {
        return a.key == b.key && (a.key != ui::Key::function || a.ch == b.ch);
    }
    const char a_last = a.ch_last != 0 ? a.ch_last : a.ch;
    const char b_last = b.ch_last != 0 ? b.ch_last : b.ch;
    return a.ch <= b_last && b.ch <= a_last;
}

}  // namespace

std::string_view key_action_id(KeyAction action) noexcept {
    return kActionIds.at(static_cast<std::size_t>(action));
}

std::optional<KeyAction> key_action_from_id(std::string_view id) noexcept {
    const auto it = std::ranges::find(kActionIds, id);
    if (it == kActionIds.end()) {
        return std::nullopt;
    }
    return static_cast<KeyAction>(it - kActionIds.begin());
}

bool key_rebindable(KeyAction action) noexcept {
    switch (action) {
        case KeyAction::help:
        case KeyAction::message_log:
        case KeyAction::map_overlay:
        case KeyAction::fullscreen:
        case KeyAction::diagnostics:
        case KeyAction::quick_save:
        case KeyAction::quick_load:
        case KeyAction::tool_variant:
        case KeyAction::super_project_turn:
        case KeyAction::map_arrow_up:
        case KeyAction::map_arrow_down:
        case KeyAction::map_arrow_left:
        case KeyAction::map_arrow_right:
        case KeyAction::level_up:
        case KeyAction::level_down:
        case KeyAction::entry_next:
        case KeyAction::entry_prev:
        case KeyAction::rule_pin:
        case KeyAction::rule_scroll_down:
        case KeyAction::rule_scroll_up:
        case KeyAction::vehicle_list:
        case KeyAction::station_list:
        case KeyAction::history_graph:
        case KeyAction::info_menu:
            return true;
        default:
            // The map editor's keys (its handlers ask the table); the held modifier and the mouse rows are listed only.
            return action >= KeyAction::editor_tool_select && action <= KeyAction::editor_station_turn;
    }
}

bool key_char_only(KeyAction action) noexcept {
    return key_rebindable(action) && action != KeyAction::help && action != KeyAction::fullscreen &&
           action != KeyAction::diagnostics && action != KeyAction::map_arrow_up &&
           action != KeyAction::map_arrow_down && action != KeyAction::map_arrow_left &&
           action != KeyAction::map_arrow_right;
}

std::string chord_to_text(const KeyChord& chord) {
    std::string out;
    if ((chord.mods & m::ctrl) != 0) {
        out += "ctrl+";
    }
    if ((chord.mods & m::alt) != 0) {
        out += "alt+";
    }
    if ((chord.mods & (m::shift | m::right_shift)) != 0) {
        out += "shift+";
    }
    switch (chord.kind) {
        case ChordKind::characters:
            out += chord.ch == ' ' ? std::string{"space"} : std::string(1, chord.ch);
            break;
        case ChordKind::key:
            if (chord.key == ui::Key::f1 || chord.key == ui::Key::f11) {
                out += chord.key == ui::Key::f1 ? "f1" : "f11";
            } else if (chord.key == ui::Key::function) {
                out += std::format("f{}", static_cast<int>(chord.ch));
            } else if (const KeyName* n = key_name_of(chord.key)) {
                out += n->text;
            }
            break;
        default:
            break;
    }
    return out;
}

std::optional<KeyChord> chord_from_text(std::string_view text) {
    KeyChord c;
    while (true) {
        const auto plus = text.find('+');
        if (plus == std::string_view::npos || plus == 0 || plus + 1 >= text.size()) {
            break;  // a lone '+' is the key itself
        }
        const std::string_view mod = text.substr(0, plus);
        if (mod == "ctrl") {
            c.mods |= m::ctrl;
        } else if (mod == "alt") {
            c.mods |= m::alt;
        } else if (mod == "shift") {
            c.mods |= m::shift;
        } else {
            return std::nullopt;
        }
        text.remove_prefix(plus + 1);
    }
    if (text.empty()) {
        return std::nullopt;
    }
    if (text == "space") {
        c.kind = ChordKind::characters;
        c.ch = ' ';
        return c;
    }
    if (text.size() == 1) {
        const auto ch = static_cast<unsigned char>(text[0]);
        if (ch <= 0x20 || ch >= 0x7F || std::isupper(ch) != 0) {
            return std::nullopt;
        }
        c.kind = ChordKind::characters;
        c.ch = text[0];
        return c;
    }
    if (const auto it = std::ranges::find(kKeyNames, text, &KeyName::text); it != kKeyNames.end()) {
        c.kind = ChordKind::key;
        c.key = it->key;
        return c;
    }
    if (text[0] == 'f' && text.size() <= 3 && std::isdigit(static_cast<unsigned char>(text[1])) != 0) {
        int n = 0;
        for (const char d : text.substr(1)) {
            if (std::isdigit(static_cast<unsigned char>(d)) == 0) {
                return std::nullopt;
            }
            n = n * 10 + (d - '0');
        }
        if (n < 1 || n > 12) {
            return std::nullopt;
        }
        c.kind = ChordKind::key;
        c.key = n == 1 ? ui::Key::f1 : n == 11 ? ui::Key::f11 : ui::Key::function;
        c.ch = c.key == ui::Key::function ? static_cast<char>(n) : '\0';
        return c;
    }
    return std::nullopt;
}

std::optional<KeyChord> chord_from_input(const ui::KeyInput& input) noexcept {
    KeyChord c;
    c.mods = static_cast<std::uint8_t>(mods_of(input) & ~m::right_shift);
    if (input.key == ui::Key::character) {
        const auto ch = static_cast<unsigned char>(input.ch);
        if (ch < 0x20 || ch >= 0x7F) {
            return std::nullopt;
        }
        c.kind = ChordKind::characters;
        c.ch = input.ch;
        return c;
    }
    if (input.key == ui::Key::other) {
        return std::nullopt;
    }
    c.kind = ChordKind::key;
    c.key = input.key;
    c.ch = input.key == ui::Key::function ? input.ch : '\0';
    return c;
}

std::string chord_label(const KeyChord& chord, Language language) {
    const bool de = language == Language::de;
    std::string out;
    const auto add = [&out](std::string_view part) {
        out += part;
        out += " + ";
    };
    if ((chord.mods & m::ctrl) != 0) {
        add(de ? "STRG" : "CTRL");
    }
    if ((chord.mods & m::alt) != 0) {
        add("ALT");
    }
    if ((chord.mods & (m::shift | m::right_shift)) != 0) {
        add(de ? "UMSCHALT" : "SHIFT");
    }
    if (chord.kind == ChordKind::characters) {
        if (chord.ch == ' ') {
            out += de ? "LEERTASTE" : "SPACE";
        } else {
            out += static_cast<char>(std::toupper(static_cast<unsigned char>(chord.ch)));
        }
    } else if (chord.key == ui::Key::f1) {
        out += "F1";
    } else if (chord.key == ui::Key::f11) {
        out += "F11";
    } else if (chord.key == ui::Key::function) {
        out += std::format("F{}", static_cast<int>(chord.ch));
    } else if (const KeyName* n = key_name_of(chord.key)) {
        out += de ? n->de : n->en;
    }
    return out;
}

void set_key_overrides(const KeyOverrideMap& overrides) {
    g_override.fill(std::nullopt);
    for (const auto& [id, text] : overrides) {
        const std::optional<KeyAction> action = key_action_from_id(id);
        if (!action || !key_rebindable(*action)) {
            OA4_LOG_WARN("app", "key binding '{}' ignored: not a rebindable action", id);
            continue;
        }
        const std::optional<KeyChord> chord = chord_from_text(text);
        if (!chord || (key_char_only(*action) && (chord->kind != ChordKind::characters || chord->mods != 0))) {
            OA4_LOG_WARN("app", "key binding '{}' = '{}' ignored: not a key this action can take", id, text);
            continue;
        }
        g_override.at(static_cast<std::size_t>(*action)) = *chord;
    }
}

std::array<KeyChord, 4> effective_chords(KeyAction action) noexcept {
    const std::optional<KeyChord>& o = g_override.at(static_cast<std::size_t>(action));
    if (!o) {
        return key_binding(action).chords;
    }
    std::array<KeyChord, 4> out{};
    out[0] = *o;
    if (key_char_only(action)) {
        out[1] = *o;  // the handlers of the character actions also take the Shift variant (the other direction)
        out[1].mods = m::shift;
    }
    return out;
}

bool key_overridden(KeyAction action) noexcept {
    return g_override.at(static_cast<std::size_t>(action)).has_value();
}

std::string key_label(KeyAction action, Language language) {
    const std::optional<KeyChord>& o = g_override.at(static_cast<std::size_t>(action));
    if (o) {
        return chord_label(*o, language);
    }
    const KeyBinding& b = key_binding(action);
    return std::string{language == Language::de ? b.keys_de : b.keys_en};
}

std::optional<KeyAction> key_conflict(KeyAction action, const KeyChord& chord) noexcept {
    const KeyContext mine = key_binding(action).context;
    for (const KeyBinding& b : kBindings) {
        if (b.action == action) {
            continue;
        }
        // The map editor is a program part of its own: its keys meet only each other (H is its Height tool, F2 its
        // overlays), never the game's.
        if (is_editor_context(b.context) != is_editor_context(mine)) {
            continue;
        }
        if (b.context != mine && b.context != KeyContext::anywhere && mine != KeyContext::anywhere) {
            continue;
        }
        const std::array<KeyChord, 4> theirs = effective_chords(b.action);
        if (std::ranges::any_of(theirs, [&chord](const KeyChord& c) { return chords_collide(chord, c); })) {
            return b.action;
        }
    }
    return std::nullopt;
}

RebindOutcome rebind_key(KeyOverrideMap& overrides, KeyAction action, const ui::KeyInput& input) {
    if (!key_rebindable(action)) {
        return {RebindResult::not_rebindable};
    }
    std::optional<KeyChord> chord = chord_from_input(input);
    // Esc cancels the capture; the character actions take a plain letter or digit only.
    const bool plain_char = chord && chord->kind == ChordKind::characters && chord->mods == 0 &&
                            std::isgraph(static_cast<unsigned char>(chord->ch)) != 0 &&
                            std::isupper(static_cast<unsigned char>(chord->ch)) == 0;
    if (!chord || (chord->kind == ChordKind::key && chord->key == ui::Key::escape) ||
        (key_char_only(action) && !plain_char)) {
        return {RebindResult::bad_key};
    }
    if (const std::optional<KeyAction> other = key_conflict(action, *chord)) {
        OA4_LOG_INFO("app", "key {} refused for {}: taken by {}", chord_to_text(*chord), key_action_id(action),
                     key_action_id(*other));
        return {RebindResult::conflict, *other};
    }
    const KeyBinding& table = key_binding(action);
    const auto count = std::ranges::count_if(table.chords, [](const KeyChord& c) { return c.kind != ChordKind::none; });
    const bool is_default =
        key_char_only(action) ? same_chord(*chord, table.chords[0]) : count == 1 && same_chord(*chord, table.chords[0]);
    if (is_default) {
        overrides.erase(std::string{key_action_id(action)});
    } else {
        overrides[std::string{key_action_id(action)}] = chord_to_text(*chord);
    }
    set_key_overrides(overrides);
    OA4_LOG_INFO("app", "key of {} is now {}", key_action_id(action), chord_to_text(*chord));
    return {RebindResult::ok};
}

void reset_key(KeyOverrideMap& overrides, KeyAction action) {
    overrides.erase(std::string{key_action_id(action)});
    set_key_overrides(overrides);
}

void reset_all_keys(KeyOverrideMap& overrides) {
    overrides.clear();
    set_key_overrides(overrides);
}

}  // namespace oa4::app

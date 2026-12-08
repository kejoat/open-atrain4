#include "oa4/editor_ui/texts.hpp"

#include <array>
#include <cstddef>

namespace oa4::editor_ui {

namespace {

struct Entry {
    const char* de;
    const char* en;
};

// In the order of the Str enum.
constexpr std::array<Entry, static_cast<std::size_t>(Str::count_)> kTexts{{
    {"Karteneditor", "Map editor"},
    {"Datei", "File"},
    {"Bearbeiten", "Edit"},
    {"Ansicht", "View"},
    {"Neue leere Karte", "New blank map"},
    {"Neu: geleerte Kopie dieser Karte", "New: cleared copy of this map"},
    {"Öffnen ...", "Open ..."},
    {"Speichern", "Save"},
    {"Speichern unter ...", "Save as ..."},
    {"Beenden", "Quit"},
    {"Rückgängig", "Undo"},
    {"Wiederholen", "Redo"},
    {"Halbe Größe", "Half size"},
    {"180°-Ansicht", "180° view"},
    {"Gitter des Spiels (Mesh)", "Game grid (mesh)"},
    {"Tiefste Ebene", "Deepest level"},
    {"Hilfslinien anzeigen", "Show overlays"},
    {"Zellraster", "Cell grid"},
    {"Cursor", "Cursor"},
    {"Pinsel", "Brush"},
    {"Markierungen", "Markers"},
    {"Fensteranordnung zurücksetzen", "Reset panel layout"},
    {"Sprache", "Language"},
    {"Oberflächengröße", "UI scale"},
    {"Automatisch (Bildschirm)", "Automatic (display)"},
    {"Werkzeuge", "Tools"},
    {"Eigenschaften", "Inspector"},
    {"Katalog", "Catalogue"},
    {"Prüfung", "Validation"},
    {"Verlauf", "History"},
    {"Auswählen", "Select"},
    {"Gelände", "Terrain"},
    {"Boden", "Ground"},
    {"Gebäude", "Buildings"},
    {"Stadt", "Town"},
    {"Gleise", "Rail"},
    {"Straßen", "Roads"},
    {"Bahnhöfe", "Stations"},
    {"Abriss", "Demolish"},
    {"Fahrzeuge", "Vehicles"},
    {"Superprojekte", "Super Projects"},
    {"Szenario", "Scenario"},
    {"Folgt mit einem späteren Paket (M9.4 bis M9.9).", "Comes with a later package (M9.4 to M9.9)."},
    {"Heben, Senken, Einebnen, Glätten, Höhe setzen und Wasser mit dem runden Pinsel.",
     "Raise, lower, level, smooth, set height and water with the round brush."},
    {"Arbeitsebene", "Working level"},
    {"Oberfläche", "Surface"},
    {"Pinselgröße", "Brush size"},
    {"Keine Zelle unter dem Mauszeiger", "No cell under the pointer"},
    {"Zelle", "Cell"},
    {"Zelltyp", "Cell type"},
    {"Gleiseintrag", "Track entry"},
    {"Höhe", "Height"},
    {"Ecken", "Corners"},
    {"Gebäudezustand (MA)", "Building state (MA)"},
    {"Landklasse", "Land class"},
    {"Stapel DB", "DB stack"},
    {"Stapel DR", "DR stack"},
    {"Zelltypen (DB)", "Cell types (DB)"},
    {"Gleiseinträge (DR)", "Track entries (DR)"},
    {"Belegte Zeilen", "Rows in use"},
    {"Meldungen der Regelprüfung (Klick springt zur Zelle):", "Checker messages (click jumps to the cell):"},
    {"Keine Meldungen. Die Karte besteht die Regelprüfung.", "No messages. The map passes the checks."},
    {"Fehler", "Errors"},
    {"Warnungen", "Warnings"},
    {"Hinweise", "Notes"},
    {"Ausgangszustand", "Start"},
    {"ältere Schritte verworfen", "older steps dropped"},
    {"schreibgeschützt", "read-only"},
    {"Originalkarte: bleibt unverändert, Änderungen nur mit „Speichern unter“.",
     "Original map: stays unchanged, save changes with \"Save as\" only."},
    {"aus einer Originalkarte: nur lokal", "derived from an original map: local only"},
    {"ungespeichert", "unsaved"},
    {"Ungespeicherte Änderungen verwerfen?", "Discard unsaved changes?"},
    {"Die Karte hat ungespeicherte Änderungen. Speichern, verwerfen oder abbrechen?",
     "The map has unsaved changes. Save them, discard them or cancel?"},
    {"Verwerfen", "Discard"},
    {"Karteneditor verlassen", "Leave the map editor"},
    {"Ungespeicherte Änderungen speichern?", "Save the unsaved changes?"},
    {"Nicht speichern", "Don't save"},
    {"Hauptmenü", "Main menu"},
    {"Karte öffnen", "Open map"},
    {"Ordner (MAPnn oder SAVnn)", "Folder (MAPnn or SAVnn)"},
    {"Bekannte Karten", "Known maps"},
    {"Speichern unter", "Save as"},
    {"Kartenname", "Map name"},
    {"Zielordner", "Target folder"},
    {"OK", "OK"},
    {"Abbrechen", "Cancel"},
    {"Geöffnet", "Opened"},
    {"Öffnen fehlgeschlagen", "Open failed"},
    {"Gespeichert", "Saved"},
    {"Speichern fehlgeschlagen", "Save failed"},
    {"Abgelehnt", "Refused"},
    {"Eine Originalkarte wird nie überschrieben; bitte einen anderen Namen wählen.",
     "An original map is never overwritten; choose another name."},
    {"Der Ordner existiert schon und stammt nicht vom Editor.", "The folder exists and was not written by the editor."},
    {"Keine Änderung.", "No change."},
    {"Vorschaugrafik (ohne Spieldaten)", "Preview graphics (no game data)"},
    {"Exportieren", "Export"},
    {"Kartenordner MAPnn ...", "MAPnn map folder ..."},
    {"Szenario als Spielstand SAVnn ...", "Scenario as save SAVnn ..."},
    {"Mod-Paket ...", "Mod package ..."},
    {"In DOSBox kopieren ...", "Copy to DOSBox ..."},
    {"Ziel (Ordner oder .zip)", "Target (folder or .zip)"},
    {"Vorhandenen Editor-Ordner überschreiben", "Overwrite an existing editor folder"},
    {"DOSBox-Laufwerk C (Ordner)", "DOSBox drive C (folder)"},
    {"Platz (MAP01..MAP10)", "Slot (MAP01..MAP10)"},
    {"Autor", "Author"},
    {"Lizenz (z. B. CC-BY-4.0)", "License (e.g. CC-BY-4.0)"},
    {"Mod-ID (leer = automatisch)", "Mod id (empty = automatic)"},
    {"Als .zip", "As .zip"},
    {"Exportiert", "Exported"},
    {"Export abgelehnt", "Export refused"},
    {"Export blockiert durch Fehler:", "Export blocked by errors:"},
    {"Aus Originalkarten abgeleitete Karten bleiben lokal: kein Mod-Paket (E5).",
     "Maps derived from original maps stay local: no mod package (E5)."},
    {"DOSBox ignoriert Startgeld und -datum; der SAVnn-Export übernimmt sie.",
     "DOSBox ignores start cash and date; the SAVnn export carries them."},
    {"Expertenmodus", "Expert mode"},
    {"Experte", "Expert"},
    {"Was ist hier?", "What is here?"},
    {"Hier ist keine Bodenart, sondern:", "No ground type here but:"},
    {"Bodenart übernommen", "Ground type taken"},
    {"Hier kann keine Linie eines Super-Projekts liegen.", "No Super Project line can pass here."},
    {"Hier steht ein Gebäude oder liegt ein Gleis. Erst abreißen.",
     "A building or track is in the way. Demolish first."},
    {"Die Linie ist an den roten Feldern blockiert.", "The line is blocked at the red cells."},
    {"Unbegrenzter Katalog an (nur Remake)", "Unlimited catalogue on (remake-only)"},
    {"Unbegrenzter Katalog aus", "Unlimited catalogue off"},
    {"Zellen gefunden", "cells found"},
    {"Nächster Befund", "Fix next"},
    {"Springt zum nächsten Befund mit Zelle (Fehler zuerst), zeigt ihn in der Karte und wählt die Zelle.",
     "Jumps to the next finding that has a cell (errors first), centres the map on it and selects the cell."},
    {"wird nach dem Strich neu geprüft", "re-checked after the stroke"},
    {"Klick auf einen Befund springt zur Zelle.", "Click a finding to jump to its cell."},
    {"Rückgängig", "Undo"},
    {"Wiederholen", "Redo"},
    {"Nichts zum Rückgängigmachen", "Nothing to undo"},
    {"Nichts zu wiederholen", "Nothing to redo"},
    {"Schritte", "steps"},
    {"Dieser Befund hat keine Zelle.", "This finding has no cell."},
    {"Hilfe", "Help"},
    {"Tastenbelegung", "Key help"},
    {"Tastenbelegung des Karteneditors", "Key help of the map editor"},
    {"Tasten und Maus des Karteneditors; sie folgen dem Spiel.",
     "Keys and mouse of the map editor; they follow the game."},
    {"Eigene Tasten: im Spiel unter Optionen > Tastenbelegung. Sie gelten auch hier.",
     "Your own keys: in the game under Options > Keybindings. They count here too."},
    {"Alte Tasten (gelten noch eine Version)", "Old keys (work for one more version)"},
    {"Rechtsklick entfernt: jetzt Strg + Klick.", "Right click removes: now Ctrl + click."},
    {"Bild auf / Bild ab: Ebene, jetzt E / Q.", "Page Up / Page Down: level, now E / Q."},
    {"Strg + Mausrad: Ebene, jetzt Alt + Mausrad.", "Ctrl + wheel: level, now Alt + wheel."},
    {"Unterschiede zum Spiel (Absicht)", "Differences from the game (on purpose)"},
    {"Strg + Klick gilt für alles auf der Karte, nicht nur für eigene Gebäude. Im Boden-Werkzeug nimmt es die Bodenart "
     "auf, im Gelände-Werkzeug senkt es das Land.",
     "Ctrl + click works on everything on the map, not only on your own buildings. In the Ground tool it picks up the "
     "ground type, in the Terrain tool it lowers the land."},
    {"Umschalt + Klick ersetzt das Gebäude auf der Zelle ohne Rückfrage und ohne Option.",
     "Shift + click replaces the building on the cell without asking and without an option."},
    {"In den Werkzeugen Bahnhof und Gleise dreht das Mausrad die Auswahl: dort ändert Alt + Mausrad die Ebene und F5 "
     "zoomt.",
     "In the Station and Rail tools the wheel turns the choice: there Alt + wheel changes the level and F5 zooms."},
    {"Taste", "Key"},
    {"Zeigt, was auf der Zelle unter der Maus ist.", "Shows what is on the cell under the pointer."},
    {"Land heben (Klick) oder senken (Strg + Klick) mit dem runden Pinsel.",
     "Raise (click) or lower (Ctrl + click) the land with the round brush."},
    {"Bodenarten malen. Strg + Klick nimmt die Bodenart unter der Maus auf.",
     "Paint ground types. Ctrl + click picks up the ground type under the pointer."},
    {"Gebäude setzen. Strg + Klick reißt ab, Umschalt + Klick ersetzt, was dort steht.",
     "Place buildings. Ctrl + click removes, Shift + click replaces what stands there."},
    {"Häuser, Blöcke und Hochhäuser der Stadt. Strg + Klick entfernt sie.",
     "Houses, blocks and high-rises of the town. Ctrl + click removes them."},
    {"Gleise legen (Klick oder ziehen). Strg + Klick reißt Gleise ab.",
     "Lay track (click or drag). Ctrl + click removes track."},
    {"Straßen legen (Klick oder ziehen). Strg + Klick reißt Straßen ab.",
     "Lay roads (click or drag). Ctrl + click removes roads."},
    {"Bahnhöfe und Bushaltestellen setzen. R dreht die Art, Strg + Klick reißt ab.",
     "Place stations and bus stops. R turns the type, Ctrl + click removes."},
    {"Reißt Gebäude und Anlagen auf der Zelle ab.", "Removes the buildings and works on the cell."},
    {"Fahrzeuge auf die Karte stellen. Strg + Klick nimmt sie weg.",
     "Put vehicles on the map. Ctrl + click takes them off."},
    {"Ein Großprojekt über eine Linie setzen. Strg + Klick löscht es.",
     "Set a super project along a line. Ctrl + click clears it."},
    {"Startbedingungen, Ziele und Regeln des Szenarios.", "Start conditions, goals and rules of the scenario."},
}};

}  // namespace

const char* tr(Str id, Lang lang) noexcept {
    const auto i = static_cast<std::size_t>(id);
    if (i >= kTexts.size()) {
        return "?";
    }
    return lang == Lang::de ? kTexts[i].de : kTexts[i].en;
}

std::string edition_label(std::string_view id, Lang lang) {
    struct Name {
        std::string_view id;
        const char* de;
        const char* en;
    };
    static constexpr std::array<Name, 7> kNames{{
        {"de-cd", "Deutsche CD", "German CD"},
        {"us-cd-ceo", "US-CD (C.E.O.)", "US CD (C.E.O.)"},
        {"us-ceo-netplay", "US-CD (Netplay)", "US CD (netplay)"},
        {"fr-cd", "Französische CD", "French CD"},
        {"en-floppy-a", "Diskette (EN)", "Floppy (EN)"},
        {"en-floppy-v1122", "Diskette (EN, v1.122)", "Floppy (EN, v1.122)"},
        {"de-floppy-v106", "Diskette (DE, v1.06)", "Floppy (DE, v1.06)"},
    }};
    for (const Name& n : kNames) {
        if (n.id == id) {
            return lang == Lang::de ? n.de : n.en;
        }
    }
    return std::string{id};
}

}  // namespace oa4::editor_ui

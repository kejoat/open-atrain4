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
    {"Werkzeuge", "Tools"},
    {"Eigenschaften", "Inspector"},
    {"Katalog", "Catalogue"},
    {"Prüfung", "Validation"},
    {"Verlauf", "History"},
    {"Auswählen", "Select"},
    {"Höhe (roh)", "Height (raw)"},
    {"Boden", "Ground"},
    {"Gebäude", "Buildings"},
    {"Hochhäuser", "Towers"},
    {"Gleise", "Rail"},
    {"Straßen", "Roads"},
    {"Bahnhöfe", "Stations"},
    {"Fahrzeuge", "Vehicles"},
    {"Szenario", "Scenario"},
    {"Folgt mit einem späteren Paket (M9.4 bis M9.9).", "Comes with a later package (M9.4 to M9.9)."},
    {"Linksklick hebt, Rechtsklick senkt den Eckpunkt jeder Zelle im Pinsel um eine Ebene (ohne Regeln, M9.4 "
     "bringt die Geländewerkzeuge).",
     "Left click raises, right click lowers the corner point of every cell in the brush by one level (no rules; "
     "M9.4 brings the terrain tools)."},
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
    {"Die Regelprüfung folgt mit M9.10; hier erscheinen dann ihre Meldungen.",
     "The validator follows with M9.10; its messages will appear here."},
    {"Keine Meldungen.", "No messages."},
    {"Ausgangszustand", "Start"},
    {"ältere Schritte verworfen", "older steps dropped"},
    {"schreibgeschützt", "read-only"},
    {"Originalkarte: bleibt unverändert, Änderungen nur mit „Speichern unter“.",
     "Original map: stays unchanged, save changes with \"Save as\" only."},
    {"aus einer Originalkarte: nur lokal", "derived from an original map: local only"},
    {"ungespeichert", "unsaved"},
    {"Ungespeicherte Änderungen verwerfen?", "Discard unsaved changes?"},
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
}};

}  // namespace

const char* tr(Str id, Lang lang) noexcept {
    const auto i = static_cast<std::size_t>(id);
    if (i >= kTexts.size()) {
        return "?";
    }
    return lang == Lang::de ? kTexts[i].de : kTexts[i].en;
}

}  // namespace oa4::editor_ui

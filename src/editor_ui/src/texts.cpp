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

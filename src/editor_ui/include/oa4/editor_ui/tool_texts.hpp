#pragma once
// All UI texts of the editor tools in one place (German / English, UTF-8). The shell's own texts are in texts.cpp.
// tool_texts_test checks that every entry has both languages and fits its widget.
#include <array>
#include <span>
#include <utility>
#include <vector>

#include "oa4/editor_ui/texts.hpp"

namespace oa4::editor_ui::tt {

namespace scenario {
constexpr UiText kName{"Kartenname (16 Zeichen)", "Map name (16 characters)"};
constexpr UiText kProfile{"Szenario-Profil (Ziel-Slot MAPnn)", "Scenario profile (target slot MAPnn)"};
constexpr UiText kPlaysLike{"Spielt sich wie Karte", "Plays like map"};
constexpr UiText kAmountDm{"Betrag (DM, 0 = leer)", "Amount (DM, 0 = empty)"};
constexpr UiText kRatePercent{"Zins (% pro Jahr)", "Interest (% per year)"};
constexpr UiText kDueDate{"Fällig am (Tag, Monat, Jahr)", "Due on (day, month, year)"};
constexpr UiText kCamera{"Startansicht Fenster", "Start view window"};
constexpr UiText kCell{"Zelle oben links", "Top-left cell"};
constexpr UiText kZoom{"Zoom (1 normal, 2 weit)", "Zoom (1 normal, 2 wide)"};
constexpr UiText kLevel{"Tiefste sichtbare Ebene", "Deepest visible level"};
constexpr UiText kFromView{"Aktuelle Ansicht übernehmen", "Use the current view"};
constexpr UiText kLoans{"Kredite beim Start", "Loans at the start"};
constexpr UiText kLoan{"Kredit", "Loan"};
constexpr UiText kAmount{"Betrag (x 10 DM, 0 = leer)", "Amount (x 10 DM, 0 = empty)"};
constexpr UiText kRate{"Zins (0..1000)", "Rate (0..1000)"};
constexpr UiText kDue{"Fällig (Jahr, Monat, Tag)", "Due (year, month, day)"};
constexpr UiText kStamm{"Stammkapital (x 10 DM)", "Stammkapital (x 10 DM)"};
constexpr UiText kEconomy{"Konjunktur-Index (5..220)", "Economy index (5..220)"};
constexpr UiText kRemake{"Nur im Remake (DOSBox ignoriert das)", "Remake only (DOSBox ignores this)"};
constexpr UiText kCash{"Startkapital (x 10 DM)", "Start cash (x 10 DM)"};
constexpr UiText kDate{"Startdatum (Jahr, Monat, Tag)", "Start date (year, month, day)"};
constexpr UiText kDescDe{"Beschreibung (deutsch)", "Description (German)"};
constexpr UiText kDescEn{"Beschreibung (englisch)", "Description (English)"};
constexpr UiText kApply{"Übernehmen", "Apply"};
constexpr UiText kReset{"Verwerfen", "Discard"};
constexpr UiText kHint{
    "Die Werte gelten erst nach \"Übernehmen\" (ein Rückgängig-Schritt). Startkapital, Startdatum und Beschreibung "
    "liest nur das Remake; das Original setzt bei jedem neuen Spiel 12.500.000 und den 1. April Jahr 1.",
    "The values take effect with \"Apply\" (one undo step). Start cash, start date and description are read by the "
    "remake only; the original starts every new game with 12,500,000 and 1 April year 1."};
constexpr UiText kNewsNever{"Zwei Nachrichten (10 und 34) kommen auf dieser Karte nie.",
                            "Two news items (10 and 34) never appear on this map."};
}  // namespace scenario

namespace super_project {
constexpr UiText kProject{"Projekt", "Project"};
constexpr UiText kDirection{"Richtung", "Direction"};
constexpr UiText kStage{"Stand (0 geplant, 1 im Bau, 2 fertig)", "Stage (0 picked, 1 building, 2 finished)"};
constexpr UiText kCells{"Gebaute Zellen", "Cells built"};
constexpr UiText kClear{"Projekt entfernen", "Remove project"};
constexpr UiText kToEdge{"Zellen bis zum Rand", "cells to the edge"};
constexpr UiText kBlocked{" (blockiert)", " (blocked)"};
constexpr UiText kProgress{"Fortschritt", "Progress"};
constexpr std::array<UiText, 3> kStates{{{"geplant", "planned"}, {"im Bau", "building"}, {"fertig", "finished"}}};
constexpr UiText kIsSet{"Auf dieser Karte gesetzt.", "Set on this map."};
constexpr UiText kNotSet{"Auf dieser Karte noch nicht gesetzt.", "Not set on this map yet."};
constexpr UiText kHint{
    "Linke Taste: das Projekt auf der Linie durch die Zelle setzen (Start am Rand des Dialog-Plans, wie im Spiel). "
    "Rechte Taste: das Projekt entfernen. Die Strecke entsteht mit dem Bauschritt des Spiels.",
    "Left button: set the project on the line through the cell (start on the edge of the dialog's plan, as in the "
    "game). Right button: remove the project. The line is built with the game's build step."};
constexpr UiText kHighSpeed{"Hochgeschwindigkeitsbahn", "High-speed rail"};
constexpr UiText kMaglev{"Schwebebahn", "Maglev"};
constexpr UiText kTotal{"GESAMT", "TOTAL"};
}  // namespace super_project

namespace terrain {
constexpr std::array<UiText, 6> kOpTexts{{
    {"Heben", "Raise"},
    {"Senken", "Lower"},
    {"Einebnen", "Level"},
    {"Glätten", "Smooth"},
    {"Höhe setzen", "Set height"},
    {"Wasser", "Water"},
}};
constexpr UiText kStrength{"Stärke (Viertelebenen)", "Strength (quarter levels)"};
constexpr UiText kHeight{"Höhe (Viertelebenen)", "Height (quarter levels)"};
constexpr UiText kWaterHeight{"Wassertiefe: Eckhöhe", "Water: corner height"};
constexpr UiText kSmoothSlopes{"Hügel glätten", "Smooth hill"};
constexpr UiText kSmoothTip{
    "Hebt und senkt als sanfter Hügel mit gleichmäßigen Hängen statt einer Stufe. Je größer der Pinsel, desto "
    "flacher der Hang.",
    "Raises and lowers as a gentle hill with even slopes instead of one step. The larger the brush, the flatter "
    "the slope."};
constexpr UiText kHint{
    "Linke Taste: Werkzeug, rechte Taste: Heben und Senken vertauscht. Ein Strich ist ein "
    "Rückgängig-Schritt. Zellen mit Gleisen oder Gebäuden bleiben unverändert (rot).",
    "Left button: the tool, right button: raise and lower swapped. A stroke is one undo step. Cells "
    "with tracks or buildings keep their heights (red)."};
constexpr std::array<UiText, 3> kStrengthNames{{{"sanft", "gentle"}, {"mittel", "medium"}, {"stark", "strong"}}};
constexpr std::array<UiText, 3> kWaterNames{{{"flach", "shallow"}, {"tief", "deep"}, {"sehr tief", "very deep"}}};
constexpr UiText kSeaFloor{"Meeresgrund", "Sea floor"};
constexpr UiText kDeepShore{"Tiefes Ufer", "Deep shore"};
constexpr UiText kShore{"Ufer", "Shore"};
constexpr UiText kNormalLand{"Normales Land", "Normal land"};
constexpr UiText kHill{"Hügel", "Hill"};
constexpr UiText kStrengthLabel{"Stärke", "Strength"};
constexpr UiText kHeightLabel{"Höhe", "Height"};
constexpr UiText kLevel3{"Normales Land ist Ebene 3.", "Normal land is level 3."};
constexpr UiText kLakeSea{"See / Meer", "Lake / sea"};
}  // namespace terrain

namespace tower {
constexpr UiText kSprite{"Was die Stadt baut", "What the town builds"};
constexpr UiText kBuilt{"Stockwerke gebaut", "Storeys built"};
constexpr UiText kTarget{"Stockwerke Ziel", "Storeys target"};
constexpr UiText kGrowing{"Wächst (Bit 7)", "Growing (bit 7)"};
constexpr UiText kProtect{"Geschützt, im Besitz (Bit 3)", "Protected, owned (bit 3)"};
constexpr UiText kBuiltSimple{"Stockwerke jetzt", "Storeys now"};
constexpr UiText kTargetSimple{"Wächst bis (Stockwerke)", "Grows up to (storeys)"};
constexpr UiText kGrowingSimple{"Wächst weiter", "Keeps growing"};
constexpr UiText kProtectSimple{"Gehört der Spielerfirma", "Owned by the player's company"};
constexpr UiText kHintSimple{"Linke Taste setzt das Hochhaus auf ebenes Land, rechte Taste entfernt es.",
                             "Left button places the high-rise on flat land, right button removes it."};
constexpr UiText kHouseHint{
    "Linke Taste malt mit dem Pinsel auf ebenem Land (eine Siedlung), rechte Taste macht daraus wieder freies Land.",
    "Left button paints with the brush on flat land (a settlement), right button turns it back into open land."};
constexpr UiText kPreview{"Vorschau (Kartenansicht)", "Preview (map view)"};
constexpr UiText kHint{
    "Linke Taste setzt den Turm, rechte Taste entfernt ihn. Ein geschützter Turm bekommt seinen Eintrag in der "
    "Filialtabelle (Kategorie 12, 13, 18, 19), ein ungeschützter keinen. Die Sprites 0xA2 bis 0xA6 hat das "
    "Gebäude-Werkzeug.",
    "Left button places the tower, right button removes it. A protected tower gets its subsidiary table entry "
    "(category 12, 13, 18, 19), an unprotected one none. Sprites 0xA2 to 0xA6 belong to the building tool."};
constexpr UiText kFixed{"Feste Höhe des Wahrzeichens: %d Stockwerke", "Fixed landmark height: %d storeys"};
constexpr UiText kRoof{"Dach", "roof"};
constexpr UiText kStorey{"Stockwerk", "storey"};
constexpr UiText kGround{"Boden", "ground"};
}  // namespace tower

namespace transport {
constexpr std::array<UiText, 7> kTrackModes{{
    {"Gleis / Straße", "Track / road"},
    {"Tunnel", "Tunnel"},
    {"Brücke", "Bridge"},
    {"Einschienenbahn", "Monorail"},
    {"Steigung", "Slope"},
    {"Portal am Kartenrand", "Map-edge portal"},
    {"Gleisstück (roh)", "Raw track piece"},
}};
constexpr std::array<UiText, 4> kStationModes{{
    {"Bahnhof", "Train station"},
    {"Bushaltestelle", "Bus stop"},
    {"Erweitern", "Expand"},
    {"Verkleinern", "Reduce"},
}};
constexpr UiText kStrictness{"Strenge", "Strictness"};
constexpr UiText kGameRules{"Spielregeln", "Game rules"};
constexpr UiText kFormatOnly{"Nur Format", "Format only"};
constexpr UiText kStrictHint{
    "Spielregeln: nur was ein Spieler bauen kann. Nur Format: auch Portale und rohe Gleisstücke wie in den "
    "Originalkarten; Formatfehler bleiben unmöglich.",
    "Game rules: only what a player can build. Format only: also portals and raw track pieces as in the shipped "
    "maps; format errors stay impossible."};
constexpr UiText kSlopeVariant{"Rampe", "Slope"};
constexpr UiText kSlopeConnect{"Rampe anschließen (Extra)", "Auto-connect ramp (extra)"};
constexpr UiText kSlopeRotate{"Mausrad (beim Gleis auch R): Rampe drehen. Strg+Mausrad: Arbeitsebene.",
                              "Mouse wheel (rail: also R): turn the slope. Ctrl+wheel: working level."};
constexpr UiText kType{"Bahnhof (klein: Land, groß: Stadt)", "Station (small: country, large: city)"};
constexpr UiText kStopType{"Bushaltestelle", "Bus stop"};
constexpr UiText kPiece{"Gleisstück (hex)", "Track piece (hex)"};
constexpr UiText kRepair{"AP/PB-Einträge reparieren", "Repair AP/PB records"};
constexpr UiText kTrackHint{
    "Linke Taste ziehen: bauen, rechte Taste: entfernen (wie das Spielwerkzeug, ohne Kosten). Ebene: Arbeitsebene "
    "oder der Boden der Zelle.",
    "Left drag: build, right button: remove (the game's tool, free of charge). Level: the working level or the "
    "cell's ground."};
constexpr UiText kRecords{"Bahnhöfe und Haltestellen", "Stations and stops"};
constexpr UiText kName{"Name", "Name"};
constexpr UiText kRename{"Umbenennen", "Rename"};
constexpr UiText kNone{"(keine)", "(none)"};
constexpr UiText kDemolishHint{
    "Klick: entfernt Bahnhof, Haltestelle, Gleis, Straße oder Gebäude unter dem Zeiger mit dem passenden "
    "Spielwerkzeug.",
    "Click: removes the station, stop, track, road or building under the pointer with the matching game tool."};
constexpr UiText kSmallStation{
    "Kleiner Bahnhof (Landbahnhof, Typ 0-3): behält seine Größe. Nur große Bahnhöfe (Typ 4-7) lassen sich "
    "erweitern oder verkleinern.",
    "Small (country) station, type 0-3: keeps its size. Only large stations (type 4-7) can be expanded or reduced."};
constexpr UiText kNoStation{"kein Bahnhof an dieser Zelle", "no station at this cell"};
constexpr UiText kNothing{"nichts zu entfernen", "nothing to remove"};
constexpr UiText kNeedsFormatTier{"Nur in der Strenge \"Nur Format\".", "Only with the strictness \"format only\"."};
constexpr UiText kAutoOrient{"Nach dem Gleis ausrichten", "Turn to the track"};
constexpr UiText kRotateHint{
    "R oder Mausrad: nächster Typ (Drehung, dann große Art), Umschalt+R zurück. Ausrichten: auf das gerade Gleis "
    "(die Straße) zeigen, der Bahnhof dreht sich dazu. Strg+Mausrad: Arbeitsebene.",
    "R or mouse wheel: next type (rotation, then the large kind), Shift+R back. Turn to the track: point at the "
    "straight rails (the road), the station turns to them. Ctrl+wheel: working level."};
// The station tool's status codes (transport.md 3.8.4b) and the stage results (3.8.4a) in words.
constexpr std::array<std::pair<int, UiText>, 13> kStationCodes{{
    {-1, {"Ebene unter 0.", "Level below 0."}},
    {-2,
     {"Ein kleiner Bahnhof und eine Haltestelle stehen auf dem Boden; darüber nur ein großer Bahnhof.",
      "A small station and a bus stop stand on the ground; above it only a large station."}},
    {-3, {"Unter der Erde nur ein großer Bahnhof.", "Below the ground only a large station."}},
    {-30, {"Die Zellen darunter sind nicht frei.", "The cells below are not free."}},
    {-4,
     {"Ein Bahnhof braucht 5 gerade Schienen neben dem Gebäude; eine Haltestelle eine Straße.",
      "A station needs 5 straight rails beside the building; a bus stop needs a road."}},
    {-5,
     {"Die Schienen müssen gerade und parallel zum Bahnsteig liegen.",
      "The rails must be straight and parallel to the platform."}},
    {-6, {"Platz für das Gebäude belegt.", "The building's cells are not free."}},
    {-11, {"Ebene unter 0.", "Level below 0."}},
    {-12, {"Hier ist kein Bahnhof.", "No station here."}},
    {-13, {"Hier ist keine Haltestelle.", "No bus stop here."}},
    {-21, {"Platz für die Bahnsteige belegt.", "The platform cells are not free."}},
    {-23, {"Der Bahnhof hat schon seine größte Stufe.", "The station is already at its largest."}},
    {-24, {"Der Bahnhof hat schon seine kleinste Stufe.", "The station is already at its smallest."}},
}};
}  // namespace transport

namespace vehicle {
constexpr UiText kSlot{"Platz", "Slot"};
constexpr UiText kTrain{"Zug", "Train"};
constexpr UiText kBus{"Bus", "Bus"};
constexpr UiText kEmpty{"leer", "empty"};
constexpr UiText kOnMap{"auf der Karte", "on the map"};
constexpr UiText kProject{"Super-Projekt, nur lesen", "Super Project, read-only"};
constexpr UiText kModel{"Modell", "Model"};
constexpr UiText kCars{"Wagen", "Cars"};
constexpr UiText kBuy{"Kaufen (kostenlos)", "Buy (free of charge)"};
constexpr UiText kSell{"Verkaufen", "Sell"};
constexpr UiText kName{"Name", "Name"};
constexpr UiText kRename{"Umbenennen", "Rename"};
constexpr UiText kPlace{"Einsetzen", "Place"};
constexpr UiText kReverse{"Wenden", "Reverse"};
constexpr UiText kHint{
    "Linke Taste: das gewählte Fahrzeug einsetzen (wie das Spielwerkzeug, ohne Kosten) bzw. das Fahrzeug unter dem "
    "Zeiger wenden. Rechte Taste: das Fahrzeug unter dem Zeiger von der Karte nehmen.",
    "Left button: place the selected vehicle (the game's tool, free of charge) or reverse the vehicle under the "
    "pointer. Right button: take the vehicle under the pointer off the map."};
constexpr UiText kSchedule{"Fahrplan", "Schedule"};
constexpr UiText kMonths{"Fährt in den Monaten (SPEZIAL)", "Runs in the months (SPECIAL)"};
constexpr UiText kStops{"Haltestellen (Probefahrt des Spiels)", "Stops (the game's trial run)"};
constexpr UiText kNoStops{"keine Haltestellenliste, Fehler", "no stop list, error"};
constexpr std::array<UiText, 5> kActions{{
    {"DURCH", "PASS"},
    {"NACH", "TO"},
    {"UMKEHR", "TURN"},
    {"AB", "START"},
    {"1 STUNDE", "1 HOUR"},
}};
constexpr UiText kHour{"Abfahrt (Stunde)", "Departure (hour)"};
constexpr UiText kSet{"Setzen", "Set"};
constexpr UiText kSetAll{"Alle setzen", "Set all"};
constexpr UiText kDelete{"Löschen", "Delete"};
constexpr UiText kStation{"Bahnhof / Haltestelle", "Station / stop"};
constexpr UiText kUseStation{"Für die Zeile wählen", "Use for the row"};
constexpr UiText kRaw{"Abfahrt je Bahnhof (AS / SB, roh)", "Departure per station (AS / SB, raw)"};
constexpr UiText kPm{"PM", "PM"};
constexpr UiText kTurn{"UMKEHR", "TURN"};
constexpr UiText kJunctions{"Weichen und Kreuzungen (AP / PB)", "Switches and junctions (AP / PB)"};
constexpr UiText kNoJunctions{"keine Einträge", "no records"};
constexpr UiText kBranch{"Abzweig", "Branch"};
}  // namespace vehicle

namespace generate {
constexpr UiText kMenu{"Karte erzeugen ...", "Generate map ..."};
constexpr UiText kTitle{"Karte erzeugen", "Generate map"};
constexpr UiText kRegion{"Landschaft", "Region"};
constexpr std::array<UiText, 5> kRegions{{{"Insel", "Island"},
                                          {"Küste", "Coast"},
                                          {"Binnenland", "Inland"},
                                          {"Inselgruppe", "Archipelago"},
                                          {"Flusstal", "River valley"}}};
constexpr UiText kSeed{"Startwert (Seed)", "Seed"};
constexpr UiText kRandom{"Zufall", "Random"};
constexpr UiText kSeedTip{"Gleicher Startwert und gleiche Einstellungen ergeben dieselbe Karte (in dieser Version).",
                          "The same seed and settings give the same map (in this version)."};
constexpr UiText kExtent{"Größe der Karte (% von 128 x 128)", "Map size (% of 128 x 128)"};
constexpr UiText kWater{"Wasseranteil (%)", "Water share (%)"};
constexpr UiText kHills{"Hügel", "Hills"};
constexpr std::array<UiText, 4> kHillNames{
    {{"flach", "flat"}, {"sanft", "gentle"}, {"mittel", "medium"}, {"steil", "steep"}}};
constexpr UiText kRivers{"Flüsse", "Rivers"};
constexpr UiText kForest{"Waldanteil an Land (%)", "Forest share of land (%)"};
constexpr UiText kTowns{"Anzahl Städte und Dörfer", "Number of towns and villages"};
constexpr UiText kTownSize{"Größe der Städte", "Town size"};
constexpr std::array<UiText, 3> kTownSizes{{{"klein", "small"}, {"gemischt", "mixed"}, {"groß", "large"}}};
constexpr UiText kCitySize{"Größe der Hauptstadt", "Main city size"};
constexpr std::array<UiText, 3> kCitySizes{{{"klein", "small"}, {"mittel", "medium"}, {"groß", "large"}}};
constexpr UiText kOptions{"Was soll erzeugt werden?", "What to generate"};
constexpr UiText kEmpty{"Leere Karte (nur Gelände und Wasser)", "Empty map (terrain and water only)"};
constexpr UiText kOptTowns{"Städte und Dörfer", "Towns and villages"};
constexpr UiText kOptVegetation{"Pflanzen (Wald, Felder)", "Vegetation (forest, fields)"};
constexpr UiText kOptNetwork{"Verkehrsnetz (Straßen, erste Bahnlinie)", "Transport network (roads, first rail line)"};
constexpr UiText kScenario{"Szenario", "Scenario"};
constexpr UiText kName{"Kartenname (16 Zeichen, leer = Zufallsname)", "Map name (16 characters, empty = random name)"};
constexpr UiText kDifficulty{"Schwierigkeit (Startkapital)", "Difficulty (start cash)"};
constexpr std::array<UiText, 3> kDifficulties{{{"leicht", "easy"}, {"normal", "normal"}, {"schwer", "hard"}}};
constexpr UiText kSlot{"Szenario-Profil (Ziel-Slot MAPnn)", "Scenario profile (target slot MAPnn)"};
constexpr UiText kGenerate{"Erzeugen", "Generate"};
constexpr UiText kAgain{"Neu erzeugen", "Generate again"};
constexpr UiText kUse{"Diese Karte öffnen", "Open this map"};
constexpr UiText kBusy{"Die Karte wird erzeugt ...", "Generating the map ..."};
constexpr UiText kPreview{"Vorschau: Höhen und Wasser, 1 Zelle = 2 Bildpunkte",
                          "Preview: heights and water, 1 cell = 2 pixels"};
constexpr UiText kStale{"Die Einstellungen haben sich geändert: erneut erzeugen.",
                        "The settings changed: generate again."};
constexpr UiText kSeedBad{"Der Startwert muss eine Zahl sein (0 bis 18446744073709551615).",
                          "The seed must be a number (0 to 18446744073709551615)."};
constexpr UiText kFailed{"Erzeugen fehlgeschlagen", "Generation failed"};
constexpr UiText kHint{
    "Die neue Karte ersetzt die aktuelle als ungespeicherte Karte ohne Rückgängig-Schritte; "
    "danach wie gewohnt bearbeiten und speichern.",
    "The new map replaces the current one as an unsaved map with an empty undo history; edit and "
    "save it as usual."};
}  // namespace generate

// Every entry of the tool tables above, flat, for the completeness test.
inline std::vector<UiText> all_tool_texts() {
    std::vector<UiText> out;
    out.push_back(scenario::kName);
    out.push_back(scenario::kProfile);
    out.push_back(scenario::kPlaysLike);
    out.push_back(scenario::kAmountDm);
    out.push_back(scenario::kRatePercent);
    out.push_back(scenario::kDueDate);
    out.push_back(scenario::kCamera);
    out.push_back(scenario::kCell);
    out.push_back(scenario::kZoom);
    out.push_back(scenario::kLevel);
    out.push_back(scenario::kFromView);
    out.push_back(scenario::kLoans);
    out.push_back(scenario::kLoan);
    out.push_back(scenario::kAmount);
    out.push_back(scenario::kRate);
    out.push_back(scenario::kDue);
    out.push_back(scenario::kStamm);
    out.push_back(scenario::kEconomy);
    out.push_back(scenario::kRemake);
    out.push_back(scenario::kCash);
    out.push_back(scenario::kDate);
    out.push_back(scenario::kDescDe);
    out.push_back(scenario::kDescEn);
    out.push_back(scenario::kApply);
    out.push_back(scenario::kReset);
    out.push_back(scenario::kHint);
    out.push_back(super_project::kProject);
    out.push_back(super_project::kDirection);
    out.push_back(super_project::kStage);
    out.push_back(super_project::kCells);
    out.push_back(super_project::kClear);
    out.push_back(super_project::kToEdge);
    out.push_back(super_project::kBlocked);
    out.push_back(super_project::kProgress);
    out.insert(out.end(), super_project::kStates.begin(), super_project::kStates.end());
    out.push_back(super_project::kIsSet);
    out.push_back(super_project::kNotSet);
    out.push_back(super_project::kHint);
    out.insert(out.end(), terrain::kOpTexts.begin(), terrain::kOpTexts.end());
    out.push_back(terrain::kStrength);
    out.push_back(terrain::kHeight);
    out.push_back(terrain::kWaterHeight);
    out.push_back(terrain::kSmoothSlopes);
    out.push_back(terrain::kSmoothTip);
    out.push_back(terrain::kHint);
    out.insert(out.end(), terrain::kStrengthNames.begin(), terrain::kStrengthNames.end());
    out.insert(out.end(), terrain::kWaterNames.begin(), terrain::kWaterNames.end());
    out.push_back(tower::kSprite);
    out.push_back(tower::kBuilt);
    out.push_back(tower::kTarget);
    out.push_back(tower::kGrowing);
    out.push_back(tower::kProtect);
    out.push_back(tower::kBuiltSimple);
    out.push_back(tower::kTargetSimple);
    out.push_back(tower::kGrowingSimple);
    out.push_back(tower::kProtectSimple);
    out.push_back(tower::kHintSimple);
    out.push_back(tower::kHouseHint);
    out.push_back(tower::kPreview);
    out.push_back(tower::kHint);
    out.push_back(tower::kFixed);
    out.push_back(tower::kRoof);
    out.push_back(tower::kStorey);
    out.push_back(tower::kGround);
    out.insert(out.end(), transport::kTrackModes.begin(), transport::kTrackModes.end());
    out.insert(out.end(), transport::kStationModes.begin(), transport::kStationModes.end());
    out.push_back(transport::kStrictness);
    out.push_back(transport::kGameRules);
    out.push_back(transport::kFormatOnly);
    out.push_back(transport::kStrictHint);
    out.push_back(transport::kSlopeVariant);
    out.push_back(transport::kSlopeConnect);
    out.push_back(transport::kSlopeRotate);
    out.push_back(transport::kType);
    out.push_back(transport::kStopType);
    out.push_back(transport::kPiece);
    out.push_back(transport::kRepair);
    out.push_back(transport::kTrackHint);
    out.push_back(transport::kRecords);
    out.push_back(transport::kName);
    out.push_back(transport::kRename);
    out.push_back(transport::kNone);
    out.push_back(transport::kDemolishHint);
    out.push_back(transport::kSmallStation);
    out.push_back(transport::kNoStation);
    out.push_back(transport::kNothing);
    out.push_back(transport::kNeedsFormatTier);
    out.push_back(transport::kAutoOrient);
    out.push_back(transport::kRotateHint);
    for (const auto& e : transport::kStationCodes) {
        out.push_back(e.second);
    }
    out.push_back(vehicle::kSlot);
    out.push_back(vehicle::kTrain);
    out.push_back(vehicle::kBus);
    out.push_back(vehicle::kEmpty);
    out.push_back(vehicle::kOnMap);
    out.push_back(vehicle::kProject);
    out.push_back(vehicle::kModel);
    out.push_back(vehicle::kCars);
    out.push_back(vehicle::kBuy);
    out.push_back(vehicle::kSell);
    out.push_back(vehicle::kName);
    out.push_back(vehicle::kRename);
    out.push_back(vehicle::kPlace);
    out.push_back(vehicle::kReverse);
    out.push_back(vehicle::kHint);
    out.push_back(vehicle::kSchedule);
    out.push_back(vehicle::kMonths);
    out.push_back(vehicle::kStops);
    out.push_back(vehicle::kNoStops);
    out.insert(out.end(), vehicle::kActions.begin(), vehicle::kActions.end());
    out.push_back(vehicle::kHour);
    out.push_back(vehicle::kSet);
    out.push_back(vehicle::kSetAll);
    out.push_back(vehicle::kDelete);
    out.push_back(vehicle::kStation);
    out.push_back(vehicle::kUseStation);
    out.push_back(vehicle::kRaw);
    out.push_back(vehicle::kPm);
    out.push_back(vehicle::kTurn);
    out.push_back(vehicle::kJunctions);
    out.push_back(vehicle::kNoJunctions);
    out.push_back(vehicle::kBranch);
    out.push_back(scenario::kNewsNever);
    out.push_back(super_project::kHighSpeed);
    out.push_back(super_project::kMaglev);
    out.push_back(super_project::kTotal);
    out.push_back(terrain::kSeaFloor);
    out.push_back(terrain::kDeepShore);
    out.push_back(terrain::kShore);
    out.push_back(terrain::kNormalLand);
    out.push_back(terrain::kHill);
    out.push_back(terrain::kStrengthLabel);
    out.push_back(terrain::kHeightLabel);
    out.push_back(terrain::kLevel3);
    out.push_back(terrain::kLakeSea);
    out.push_back(generate::kMenu);
    out.push_back(generate::kTitle);
    out.push_back(generate::kRegion);
    out.push_back(generate::kSeed);
    out.push_back(generate::kRandom);
    out.push_back(generate::kSeedTip);
    out.push_back(generate::kExtent);
    out.push_back(generate::kWater);
    out.push_back(generate::kHills);
    out.push_back(generate::kRivers);
    out.push_back(generate::kForest);
    out.push_back(generate::kTowns);
    out.push_back(generate::kTownSize);
    out.push_back(generate::kCitySize);
    out.push_back(generate::kOptions);
    out.push_back(generate::kEmpty);
    out.push_back(generate::kOptTowns);
    out.push_back(generate::kOptVegetation);
    out.push_back(generate::kOptNetwork);
    out.push_back(generate::kScenario);
    out.push_back(generate::kName);
    out.push_back(generate::kDifficulty);
    out.push_back(generate::kSlot);
    out.push_back(generate::kGenerate);
    out.push_back(generate::kAgain);
    out.push_back(generate::kUse);
    out.push_back(generate::kBusy);
    out.push_back(generate::kPreview);
    out.push_back(generate::kStale);
    out.push_back(generate::kSeedBad);
    out.push_back(generate::kFailed);
    out.push_back(generate::kHint);
    out.insert(out.end(), generate::kRegions.begin(), generate::kRegions.end());
    out.insert(out.end(), generate::kHillNames.begin(), generate::kHillNames.end());
    out.insert(out.end(), generate::kTownSizes.begin(), generate::kTownSizes.end());
    out.insert(out.end(), generate::kCitySizes.begin(), generate::kCitySizes.end());
    out.insert(out.end(), generate::kDifficulties.begin(), generate::kDifficulties.end());
    return out;
}

}  // namespace oa4::editor_ui::tt

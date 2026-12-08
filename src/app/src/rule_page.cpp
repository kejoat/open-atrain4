#include "oa4/app/rule_page.hpp"

#include <algorithm>
#include <array>
#include <utility>

#include "oa4/core/log.hpp"

namespace oa4::app {

namespace {

constexpr std::size_t kMaxDigits = 11;  // 10 billion DM = the largest amount field

constexpr std::array<RuleGroup, 8> kGroups{{
    {"economy", "Wirtschaft", "Economy"},
    {"land", "Grundstückswert", "Land value"},
    {"transport", "Verkehr", "Transport"},
    {"construction", "Bau", "Construction"},
    {"city", "Stadtwachstum", "City growth"},
    {"market", "Börse", "Stock market"},
    {"news", "Nachrichten", "News"},
    {"ui", "Bedienung", "Interface"},
}};

struct Label {
    std::string_view id;
    std::string_view de;
    std::string_view en;
};

// Player words, no internal ids (#176); every name fits its heading bar in the large label font (a test checks it).
constexpr std::array kLabels{
    Label{"fix.economy.saturating_cash", "Kasse ohne Überlauf", "Cash never wraps"},
    Label{"fix.economy.stop_upkeep_size", "Haltestellenkosten", "Bus stop upkeep"},
    Label{"fix.economy.dividend_signed_change", "Kursfall: Dividende", "Dividend on price fall"},
    Label{"fix.economy.leap_day_loans", "Kredit am 29. Februar", "Loans due 29 February"},
    Label{"fix.economy.keep_tax_on_load", "Steuer beim Laden", "Tax kept on load"},
    Label{"fix.economy.no_milestone_marker", "Kassen-Meilensteine", "Cash milestones"},
    Label{"fix.economy.vehicle_value_sell_mode", "Fahrzeugwert", "Vehicle value"},
    Label{"fix.economy.report_after_load", "Bericht nach Laden", "Report after a load"},
    Label{"fix.land.valuation_xy", "Bodenwert der Felder", "Land value per field"},
    Label{"fix.land.last_row", "Letzte Kartenreihe", "Last map row"},
    Label{"fix.transport.station_track_field", "Halt am Bahnhof", "Stopping at stations"},
    Label{"fix.transport.schedule_12_13", "Ungültige Abfahrt", "Invalid departure"},
    Label{"fix.transport.station_revenue_stat", "Bahnhofsertrag", "Station revenue"},
    Label{"fix.transport.boarding_cost_category", "Einstiegskosten Bus", "Bus boarding cost"},
    Label{"fix.transport.freight_income", "Frachteinnahmen", "Freight income"},
    Label{"fix.transport.no_self_block", "Keine Selbstblockade", "No self-blocking"},
    Label{"fix.transport.bus_sale", "Busverkauf ohne Geld", "Sell bus without cash"},
    Label{"fix.transport.removal_fee", "Abbaugebühr Fahrzeug", "Vehicle removal fee"},
    Label{"fix.transport.bus_on_monorail", "Bus nicht auf Monorail", "No bus on monorail"},
    Label{"fix.transport.remove_on_slope", "Abbau am Hang", "Remove on slopes"},
    Label{"fix.transport.reversal_sprites", "Wagen beim Wenden", "Cars when reversing"},
    Label{"fix.transport.station_stat_cap", "Bahnhofsstatistik", "Station statistics"},
    Label{"fix.transport.signed_demand", "Negative Nachfrage", "Negative demand"},
    Label{"fix.construction.drag_price_overflow", "Preis langer Strecken", "Price of long drags"},
    Label{"fix.construction.slope_price", "Hangpreis prüfen", "Slope price test"},
    Label{"fix.construction.station_price", "Bahnhofspreis prüfen", "Station price test"},
    Label{"fix.construction.super_project_cost", "Superprojekt-Preis", "Super Project price"},
    Label{"fix.city.growth_period", "Wachstumstempo", "Growth pace"},
    Label{"fix.city.jitter_range_check", "Wachstum: Kartenrand", "Growth: map edge"},
    Label{"fix.city.all_building_types", "Alle Gebäudetypen", "All building types"},
    Label{"fix.city.material_check", "Material für Wachstum", "Growth needs material"},
    Label{"fix.city.growth_view_independent", "Wachstum ohne Ansicht", "Growth ignores view"},
    Label{"fix.city.stats_start_at_zero", "Stadtstatistik", "City statistics"},
    Label{"fix.market.stock_base_prices", "Aktien-Grundkurse", "Stock base prices"},
    Label{"fix.market.percent_overflow", "Tägliche Kursänderung", "Daily price change"},
    Label{"fix.market.takeover_check", "Übernahmeprüfung", "Takeover check"},
    Label{"fix.market.takeover_warning", "Übernahmewarnung", "Takeover warning"},
    Label{"fix.market.sell_fee", "Verkaufsgebühr Aktien", "Share sale fee"},
    Label{"fix.news.price_op_overflow", "Kurs nach Nachricht", "Price after news"},
    Label{"fix.news.keep_scenario", "Baupreis-Nachricht", "Building price news"},
    Label{"fix.news.group_counter_floor", "Nachrichten-Sperre", "News lock-out"},
    Label{"fix.news.summer_mask", "Sommer-Nachrichten", "Summer news"},
    Label{"fix.news.pick_any_candidate", "Nachrichten-Auswahl", "News pick"},
    Label{"fix.news.cooldown_replace", "Nachrichten-Pause", "News cooldown"},
    Label{"fix.ui.boerse_refresh", "Börse aktualisieren", "Refresh exchange"},
    Label{"fix.ui.message_overflow", "Nachrichtenüberlauf", "Message overflow"},
    Label{"tweak.bank_always_open", "Bank immer geöffnet", "Bank always open"},
    Label{"tweak.no_tax", "Keine Steuer", "No tax"},
    Label{"tweak.monthly_payment", "Monatliche Zahlung", "Monthly payment"},
    Label{"tweak.monthly_payment.amount", "Betrag", "Amount"},
    Label{"tweak.start_capital", "Startgeld", "Start capital"},
    Label{"tweak.start_capital.amount", "Betrag", "Amount"},
    Label{"tweak.higher_loan_limit", "Höherer Kreditrahmen", "Higher loan limit"},
    Label{"tweak.higher_loan_limit.percent", "Prozent der Aktiva", "Percent of assets"},
    Label{"tweak.real_time_rng", "Echtzeit-Zufall", "Real-time random"},
    Label{"tweak.full_share_volume", "Volle Aktienmengen", "Full share volumes"},
    Label{"tweak.unlimited_catalogue", "Unbegrenzter Katalog", "Unlimited catalogue"},
    Label{"tweak.cash_64bit", "Kasse bis 9999 Bio. DM", "Cash up to 9,999 TN DM"},
    Label{kPresetEndless, "Endlosspiel", "Endless game"},
    Label{"tweak.no_win", "Kein Sieg durch Kasse", "No win by cash"},
    Label{"tweak.no_bankruptcy", "Kein Bankrott", "No bankruptcy"},
    Label{"tweak.no_takeover", "Keine Übernahme", "No takeover"},
    Label{"tweak.no_year_limit", "Kein Ende im Jahr 999", "No end in year 999"},
    Label{kExtraAutoConnect, "Rampen anschließen", "Auto-connect ramps"},
    Label{kExtraStationRails, "Bahnhof mit Gleisen", "Station with rails"},
    Label{kExtraProjectMap, "Projekt auf Karte", "Project on map"},
    Label{kExtraBuildOver, "Überbauen (Shift)", "Build over (Shift)"},
    Label{kExtraSpBuildOver, "Projekt überbauen", "Project builds over"},
    Label{kExtraReserve, "Gebäude reservieren", "Reserve buildings"},
    Label{"tweak.player_portals", "Eigene Kartenportale", "Own map-edge portals"},
    Label{"tweak.player_portals.amount", "Grundgebühr", "Base fee"},
    Label{"tweak.player_portals.class.amount", "Je Stadtgrößenstufe", "Per city size class"},
    Label{"tweak.land_content_surcharge", "Bebautes Land teurer", "Surcharge on used land"},
    Label{"tweak.land_content_surcharge.field.percent", "Feld, Prozent", "Field, percent"},
    Label{"tweak.land_content_surcharge.house.percent", "Haus, Prozent", "House, percent"},
    Label{"tweak.demolish_town", "Stadt abreißen", "Demolish the town"},
    Label{"tweak.monorail_any_platform", "S-Bahn an jedem Gleis", "Monorail any platform"},
    Label{"tweak.flexible_tunnels", "Einfachere Tunnel", "Easier tunnels"},
    Label{"tweak.free_building_placement", "Gebäude frei setzen", "Free placement"},
    Label{"tweak.freight_stop_control", "Fracht je Halt", "Freight per stop"},
    Label{"tweak.larger_country_station", "Größerer Landbahnhof", "Larger rural station"},
    Label{"tweak.green_without_material", "Grün ohne Baumaterial", "Greenery: no material"},
    Label{"tweak.more_ports", "Mehr als 5 Häfen", "More than 5 ports"},
    Label{"tweak.more_airports", "Mehrere Flughäfen", "Several airports"},
    Label{"tweak.more_buses", "Bis zu 30 Busse", "Up to 30 buses"},
};

// The tweaks page's groups (#101): each tweak and remake extra by id; a parameter follows its switch.
struct TweakGroup {
    std::string_view de;
    std::string_view en;
    std::array<std::string_view, 7> ids;  // at most seven entries per group (owner decision 2026-12-07)
};

// Only the page's grouping and order (#179): the rule keys, saves, the rule hash and replays do not depend on it.
constexpr std::array kTweakGroups{
    TweakGroup{"Wirtschaft",
               "Economy",
               {"tweak.bank_always_open", "tweak.cash_64bit", "tweak.full_share_volume", "tweak.land_content_surcharge",
                "tweak.green_without_material"}},
    // The construction tweaks in two groups of at most seven (owner decision 2026-12-07): lines and buildings.
    TweakGroup{"Strecken",
               "Routes",
               {kExtraAutoConnect, kExtraStationRails, "tweak.larger_country_station", "tweak.player_portals",
                "tweak.flexible_tunnels", "tweak.monorail_any_platform"}},
    TweakGroup{"Gebäude",
               "Buildings",
               {"tweak.demolish_town", kExtraBuildOver, kExtraSpBuildOver, kExtraProjectMap,
                "tweak.unlimited_catalogue", "tweak.free_building_placement", kExtraReserve}},
    TweakGroup{"Spielende", "Game end", {kPresetEndless, "tweak.no_win", "tweak.no_year_limit"}},
    // #363: the switches that lift the original's count limits join the game group (its other limits:
    // docs/spec/transport.md 3.8.5j); a group of their own would make the page scroll on a 1200-row canvas.
    TweakGroup{"Spielablauf",
               "Game",
               {"tweak.freight_stop_control", "tweak.real_time_rng", "tweak.more_ports", "tweak.more_airports",
                "tweak.more_buses"}},
    TweakGroup{"Mogeln",
               "Cheats",
               {"tweak.monthly_payment", "tweak.start_capital", "tweak.higher_loan_limit", "tweak.no_tax",
                "tweak.no_bankruptcy", "tweak.no_takeover"}},
};

// The extras' switches in Settings::extras.
bool* extra_flag(Extras& e, std::string_view id) noexcept {
    if (id == kExtraAutoConnect) {
        return &e.auto_connect;
    }
    if (id == kExtraStationRails) {
        return &e.station_rails;
    }
    if (id == kExtraProjectMap) {
        return &e.project_map;
    }
    if (id == kExtraBuildOver) {
        return &e.build_over;
    }
    if (id == kExtraSpBuildOver) {
        return &e.sp_build_over;
    }
    if (id == kExtraReserve) {
        return &e.reserve_buildings;
    }
    return nullptr;
}

// One entry per option: the quirk of the original and what the option changes (ORIGINAL / FIX or TWEAK paragraphs).
// In player words (#176): what happens in the game and when; internal ids, bits and addresses only in
// docs/modding/rules.md and rule-patches.md.
struct Detail {
    std::string_view id;
    std::string_view de;
    std::string_view en;
};

constexpr std::array kDetails{
    Detail{"fix.economy.saturating_cash",
           "ORIGINAL: Zinsen, Dividenden, die Steuer im Juni und Kreditrückzahlungen werden ohne die Grenze der Kasse "
           "gebucht. Bei einer riesigen Kasse kann der Betrag plötzlich ins Minus springen.\n"
           "BEHEBUNG: Auch diese Buchungen bleiben an der Grenze der Kasse stehen.",
           "ORIGINAL: Interest, dividends, the June tax and loan repayments are booked without the cash limit. A huge "
           "balance can suddenly jump negative.\n"
           "FIX: These bookings stop at the cash limit like all others."},
    Detail{"fix.economy.stop_upkeep_size",
           "ORIGINAL: Der tägliche Unterhalt einer Bushaltestelle richtet sich nach der Größe eines Bahnhofs. Eine "
           "kleine Haltestelle kann so wie ein großer Bahnhof kosten.\n"
           "BEHEBUNG: Es zählt die Größe der Haltestelle selbst.",
           "ORIGINAL: The daily upkeep of a bus stop follows the size of a train station, so a small stop can cost as "
           "much as a large station.\n"
           "FIX: The size of the stop itself counts."},
    Detail{"fix.economy.dividend_signed_change",
           "ORIGINAL: Die Dividende richtet sich nach der Kursänderung seit letztem Samstag, aber ein gefallener Kurs "
           "zählt wie ein gestiegener.\n"
           "BEHEBUNG: Liegt der Kurs unter dem der Vorwoche, sinkt die Dividende (Satz 8 bis 28).",
           "ORIGINAL: The dividend follows the price change since last Saturday, but a falling price counts like a "
           "rising one.\n"
           "FIX: A price below last week's lowers the dividend (rate 8 to 28)."},
    Detail{"fix.economy.leap_day_loans",
           "ORIGINAL: Ein Kredit, der am 29. Februar fällig ist, wird in Jahren ohne diesen Tag nie angemahnt oder "
           "zurückgezahlt.\n"
           "BEHEBUNG: Er wird am 28. Februar angemahnt und zurückgezahlt.",
           "ORIGINAL: A loan due on 29 February is never reminded or repaid in a year without that day.\n"
           "FIX: It is reminded and repaid on 28 February."},
    Detail{"fix.economy.keep_tax_on_load",
           "ORIGINAL: Lädt man im Juni einen Spielstand, wird die fällige Steuer gestrichen. Ein Spielstand vom 1. "
           "Juni vor 9 Uhr zahlt die Steuer so nie.\n"
           "BEHEBUNG: Die Steuer wird nur außerhalb von April bis Juni gestrichen; ein Spielstand vom 1. Juni vor 9 "
           "Uhr zahlt sie beim Laden.",
           "ORIGINAL: Loading a game in June clears the tax due, so a save from 1 June before 9:00 never pays the "
           "tax.\n"
           "FIX: The tax due is cleared only outside April to June; a save from 1 June before 9:00 pays it on load."},
    Detail{"fix.economy.no_milestone_marker",
           "ORIGINAL: Kann die Steuer oder eine Kreditrate nicht bezahlt werden, fällt die Zählung der "
           "Kassen-Meilensteine (die Meldungen bei 1, 5, 10, 15 und 17 Mrd. DM) zurück.\n"
           "BEHEBUNG: Die Meilensteine bleiben, wo sie sind.",
           "ORIGINAL: When the tax or a loan instalment cannot be paid, the count of cash milestones (the messages "
           "at 1, 5, 10, 15 and 17 bn DM) falls back.\n"
           "FIX: The milestones stay where they are."},
    Detail{"fix.economy.vehicle_value_sell_mode",
           "ORIGINAL: Steht das Zugfenster gerade auf Verkaufen, wenn das Spiel zum Monatsanfang die Fahrzeuge "
           "bewertet, zählen sie nur 6/10 ihres Werts.\n"
           "BEHEBUNG: Die Fahrzeuge zählen immer ihren vollen Wert.",
           "ORIGINAL: If the train window is set to selling when the game values the vehicles each month, they "
           "count only 6/10 of their value.\n"
           "FIX: Vehicles always count their full value."},
    Detail{"fix.economy.report_after_load",
           "ORIGINAL: Wird nach dem Programmstart zuerst ein Spielstand geladen, fällt der Jahresbericht am 1. April "
           "aus, bis einmal ein neues Spiel begonnen wurde.\n"
           "BEHEBUNG: Auch ein so geladenes Spiel bekommt seinen Jahresbericht.",
           "ORIGINAL: When a saved game is loaded first after the program start, the 1 April annual report does not "
           "come until a new game has been started once.\n"
           "FIX: A game loaded like this gets its annual report too."},
    Detail{"fix.land.valuation_xy",
           "ORIGINAL: Beim Bewerten Ihrer Grundstücke nimmt das Spiel für manche Felder den Bodenpreis eines anderen "
           "Feldes (Zeile und Spalte vertauscht).\n"
           "BEHEBUNG: Jedes Feld zählt mit seinem eigenen Preis.",
           "ORIGINAL: When valuing your land, the game takes the land price of another field for some fields (row "
           "and column swapped).\n"
           "FIX: Every field counts with its own price."},
    Detail{"fix.land.last_row",
           "ORIGINAL: Beim Bewerten Ihrer Grundstücke fehlt die letzte Reihe der Karte.\n"
           "BEHEBUNG: Auch die letzte Reihe wird bewertet.",
           "ORIGINAL: When valuing your land, the game skips the last row of the map.\n"
           "FIX: The last row is valued too."},
    Detail{"fix.transport.station_track_field",
           "ORIGINAL: Ob ein Zug an einem Bahnhof hält, prüft das Spiel bei manchen Bahnhofsfeldern am falschen "
           "Gleis.\n"
           "BEHEBUNG: Jedes Feld wird an seinem eigenen Gleis geprüft.",
           "ORIGINAL: Whether a train stops at a station is tested against the wrong track on some station fields.\n"
           "FIX: Every field is tested against its own track."},
    Detail{"fix.transport.schedule_12_13",
           "ORIGINAL: Zwei Abfahrtswerte, die man im Fahrplan nicht wählen kann (nur aus fremden Karten), lassen ein "
           "Fahrzeug unbestimmt lange halten.\n"
           "BEHEBUNG: Es hält eine Stunde wie üblich.",
           "ORIGINAL: Two departure values the schedule cannot pick (they come from foreign maps only) make a "
           "vehicle stop for an undefined time.\n"
           "FIX: It stops one hour as usual."},
    Detail{"fix.transport.station_revenue_stat",
           "ORIGINAL: Die Ertragsstatistik eines Bahnhofs zeigt das Vierfache dessen, was wirklich in die Kasse "
           "kam.\n"
           "BEHEBUNG: Sie zeigt den echten Ertrag.",
           "ORIGINAL: A station's revenue statistic shows four times what really reached your cash.\n"
           "FIX: It shows the real revenue."},
    Detail{"fix.transport.boarding_cost_category",
           "ORIGINAL: Busse buchen ihre Einstiegskosten unter einer falschen Ausgabenart.\n"
           "BEHEBUNG: Die Kosten erscheinen bei den Busausgaben.",
           "ORIGINAL: Buses book their boarding cost under a wrong kind of expense.\n"
           "FIX: The cost shows up as bus expense."},
    Detail{"fix.transport.freight_income",
           "ORIGINAL: Bei großen Frachtmengen rechnet das Spiel die Frachteinnahmen falsch und zahlt zu wenig.\n"
           "BEHEBUNG: Auch große Mengen werden voll bezahlt.",
           "ORIGINAL: For large freight loads the game computes the freight income wrong and pays too little.\n"
           "FIX: Large loads are paid in full too."},
    Detail{"fix.transport.no_self_block",
           "ORIGINAL: Ein fahrendes Fahrzeug kann von den eigenen Wagen blockiert werden.\n"
           "BEHEBUNG: Eigene Wagen blockieren nicht.",
           "ORIGINAL: A moving vehicle can be blocked by its own cars.\n"
           "FIX: A vehicle is never blocked by its own cars."},
    Detail{"fix.transport.bus_sale",
           "ORIGINAL: Zum Verkauf eines Busses muss Geld in der Kasse sein.\n"
           "BEHEBUNG: Der Verkauf braucht kein Geld.",
           "ORIGINAL: Selling a bus needs cash in the till.\n"
           "FIX: Selling a bus needs no cash."},
    Detail{"fix.transport.removal_fee",
           "ORIGINAL: Beim Entfernen eines Fahrzeugs wird die Gebühr des gewählten Fahrzeugs berechnet, teils "
           "doppelt.\n"
           "BEHEBUNG: Es zählt einmal die Gebühr des entfernten Fahrzeugs.",
           "ORIGINAL: Removing a vehicle charges the fee of the selected vehicle, sometimes twice.\n"
           "FIX: The fee of the removed vehicle is charged once."},
    Detail{"fix.transport.bus_on_monorail",
           "ORIGINAL: Busse lassen sich auf Monorail-Gleise stellen.\n"
           "BEHEBUNG: Busse gehen nur auf Straßen.",
           "ORIGINAL: Buses can be placed on monorail track.\n"
           "FIX: Buses can be placed on roads only."},
    Detail{"fix.transport.remove_on_slope",
           "ORIGINAL: Ein Fahrzeug auf einer Rampe lässt sich nicht entfernen (\"Wählen Sie einen anderen "
           "Standort\").\n"
           "BEHEBUNG: Fahrzeuge auf Rampen können entfernt werden. Aufstellen auf Rampen bleibt gesperrt.",
           "ORIGINAL: A vehicle on a ramp cannot be removed (\"Choose another location\").\n"
           "FIX: Vehicles on ramps can be removed. Placing on ramps stays blocked."},
    Detail{"fix.transport.reversal_sprites",
           "ORIGINAL: Wendet ein Zug am Hang, zeigen seine Wagen falsche Bilder.\n"
           "BEHEBUNG: Die Wagen sehen beim Wenden aus wie bei der Fahrt.",
           "ORIGINAL: When a train reverses on a slope, its cars show wrong pictures.\n"
           "FIX: The cars look the same when reversing as when moving."},
    Detail{"fix.transport.station_stat_cap",
           "ORIGINAL: Die Zahlen der Bahnhofsstatistik können über 32.767 hinauslaufen und dann falsch werden oder "
           "langsam immer weiter steigen.\n"
           "BEHEBUNG: Sie bleiben bei 30.000 stehen.",
           "ORIGINAL: The station statistics can run past 32,767 and then go wrong, or creep up forever.\n"
           "FIX: They stop at 30,000."},
    Detail{"fix.transport.signed_demand",
           "ORIGINAL: Fällt die Nachfrage an einem Halt unter null, behandelt das Spiel sie wie eine riesige Zahl, und "
           "es steigen falsche Mengen ein.\n"
           "BEHEBUNG: Bei Nachfrage unter null steigt niemand ein.",
           "ORIGINAL: When the demand at a stop drops below zero, the game treats it like a huge number and wrong "
           "amounts board.\n"
           "FIX: A demand below zero boards nobody."},
    Detail{"fix.construction.drag_price_overflow",
           "ORIGINAL: Zieht man sehr lange Gleise, rechnet das Spiel den Preis falsch und verlangt viel zu wenig.\n"
           "BEHEBUNG: Auch lange Strecken kosten den vollen Preis.",
           "ORIGINAL: When you drag very long track, the game computes the price wrong and charges far too little.\n"
           "FIX: Long drags cost the full price too."},
    Detail{"fix.construction.slope_price",
           "ORIGINAL: Das Hangwerkzeug prüft nur, ob ein Viertel des Preises in der Kasse ist.\n"
           "BEHEBUNG: Es prüft den vollen Preis.",
           "ORIGINAL: The slope tool tests only a quarter of the price against your cash.\n"
           "FIX: The full price is tested."},
    Detail{"fix.construction.station_price",
           "ORIGINAL: Das Bahnhofs- und Haltestellenwerkzeug prüft nur einen Teil des Preises gegen die Kasse und "
           "behält das Geld, wenn der Bau am Ende scheitert.\n"
           "BEHEBUNG: Der volle Preis wird geprüft und bei einem Fehlschlag erstattet.",
           "ORIGINAL: The station and bus-stop tool tests only part of the price against your cash and keeps the "
           "money when the building fails in the end.\n"
           "FIX: The full price is tested and refunded on failure."},
    Detail{"fix.construction.super_project_cost",
           "ORIGINAL: Ist eine HGV- oder Schwebebahnstrecke sehr teuer, wird ihr Gesamtpreis negativ, und ANNEHMEN "
           "zahlt Geld in die Kasse, statt es abzubuchen (z. B. 685,6 Mio. DM auf einer langen Strecke in Berlin).\n"
           "BEHEBUNG: ANNEHMEN bucht den echten Preis ab.",
           "ORIGINAL: When a HGV or Schwebebahn line is very expensive, its total turns negative and ACCEPT credits "
           "you money instead of charging it (e.g. 685.6 million DM on a long line in Berlin).\n"
           "FIX: ACCEPT charges the real price."},
    Detail{"fix.city.growth_period",
           "ORIGINAL: Das Stadtwachstum geht der Reihe nach 101 Bauplätze durch, der letzte ist immer leer. So geht "
           "jeder 101. Wachstumsschritt verloren.\n"
           "BEHEBUNG: Kein Schritt geht verloren.",
           "ORIGINAL: City growth goes through 101 building sites in turn and the last one is always empty, so every "
           "101st growth step is lost.\n"
           "FIX: No step is lost."},
    Detail{"fix.city.jitter_range_check",
           "ORIGINAL: Das Stadtwachstum kann einen Bauplatz jenseits des Kartenrands wählen.\n"
           "BEHEBUNG: Solche Bauplätze werden verworfen.",
           "ORIGINAL: City growth can pick a building site beyond the map edge.\n"
           "FIX: Such sites are dropped."},
    Detail{"fix.city.all_building_types",
           "ORIGINAL: Einige Gebäude entstehen beim Stadtwachstum nie, darunter eine Sorte Geschäftshäuser und "
           "mehrere Gebäudevarianten.\n"
           "BEHEBUNG: Alle diese Gebäude können entstehen.",
           "ORIGINAL: Some buildings never appear through city growth, among them a kind of business building and "
           "several building variants.\n"
           "FIX: All of these buildings can appear."},
    Detail{"fix.city.material_check",
           "ORIGINAL: Eine Stadt baut schon, wenn eine Einheit Baumaterial da ist, auch wenn das Gebäude mehr "
           "braucht.\n"
           "BEHEBUNG: Sie baut erst, wenn genug Material für das ganze Gebäude da ist.",
           "ORIGINAL: A city builds as soon as one unit of material is there, even when the building needs more.\n"
           "FIX: It builds only when there is enough material for the whole building."},
    Detail{"fix.city.growth_view_independent",
           "ORIGINAL: Ob eine Stadt an einer Stelle bauen kann, hängt davon ab, welche Ansicht das Kartenfenster "
           "gerade zeigt.\n"
           "BEHEBUNG: Die Ansicht spielt keine Rolle.",
           "ORIGINAL: Whether a city can build at a place depends on the view the map window shows at that moment.\n"
           "FIX: The view does not matter."},
    Detail{"fix.city.stats_start_at_zero",
           "ORIGINAL: Die stündlich ermittelte Stadtgröße und Einwohnerzahl zählen alte Werte mit, anders als nach "
           "dem Laden.\n"
           "BEHEBUNG: Sie werden jede Stunde neu gezählt.",
           "ORIGINAL: The hourly city size and population counts keep old values, unlike the counts after a load.\n"
           "FIX: They are counted anew every hour."},
    Detail{"fix.market.stock_base_prices",
           "ORIGINAL: Die Grundkurse der Aktien kommen nicht aus der Kursdatei des Spiels, sondern aus anderen, "
           "zufälligen Werten.\n"
           "BEHEBUNG: Sie werden aus der Kursdatei gelesen.",
           "ORIGINAL: The base prices of the shares do not come from the game's price file but from other, random "
           "values.\n"
           "FIX: They are read from the price file."},
    Detail{"fix.market.percent_overflow",
           "ORIGINAL: Bei hohen Kursen rechnet die Börse die tägliche Kursänderung falsch.\n"
           "BEHEBUNG: Sie wird richtig gerechnet (bis 65.535). Die wöchentlichen Handelsmengen bleiben wie im "
           "Original (siehe Spielregel Volle Aktienmengen).",
           "ORIGINAL: With high prices the exchange computes the daily price change wrong.\n"
           "FIX: It is computed right (up to 65,535). The weekly volumes stay as in the original (see the tweak Full "
           "share volumes)."},
    Detail{"fix.market.takeover_check",
           "ORIGINAL: Die wöchentliche Übernahmeprüfung fällt aus, wenn in dieser Woche keine A-IV-Aktien frei "
           "werden.\n"
           "BEHEBUNG: Sie läuft auch dann.",
           "ORIGINAL: The weekly takeover check is skipped when no A-IV shares are released that week.\n"
           "FIX: It runs in that case too."},
    Detail{"fix.market.takeover_warning",
           "ORIGINAL: Gibt es weniger als 4.810 Aktien, rechnet das Spiel die Schwelle der Übernahmewarnung falsch.\n"
           "BEHEBUNG: Die Schwelle stimmt immer.",
           "ORIGINAL: With fewer than 4,810 shares the game computes the takeover warning threshold wrong.\n"
           "FIX: The threshold is always right."},
    Detail{"fix.market.sell_fee",
           "ORIGINAL: Beim Aktienverkauf werden 35 % statt der erhobenen 1 % Gebühr als Ausgabe gebucht.\n"
           "BEHEBUNG: Es wird die tatsächliche Gebühr von 1 % gebucht.",
           "ORIGINAL: A share sale books 35 % as expense, not the 1 % fee it charges.\n"
           "FIX: The 1 % fee is booked."},
    Detail{"fix.news.price_op_overflow",
           "ORIGINAL: Nachrichten, die den A-IV-Kurs ändern, rechnen ihn bei hohem Kurs falsch.\n"
           "BEHEBUNG: Der neue Kurs wird richtig gerechnet (bis 65.535).",
           "ORIGINAL: News that change the A-IV price compute it wrong when the price is high.\n"
           "FIX: The new price is computed right (up to 65,535)."},
    Detail{"fix.news.keep_scenario",
           "ORIGINAL: Die Nachricht, dass Bauen 10 % teurer wird, verstellt dabei auch die Nummer des Szenarios.\n"
           "BEHEBUNG: Nur die Baupreise steigen.",
           "ORIGINAL: The news that building gets 10 % dearer also changes the scenario number.\n"
           "FIX: Only the building prices rise."},
    Detail{"fix.news.group_counter_floor",
           "ORIGINAL: Ein Zähler der Zufallsnachrichten kann unter null fallen; dann kommen manche Nachrichten lange "
           "nicht mehr.\n"
           "BEHEBUNG: Der Zähler bleibt bei null stehen.",
           "ORIGINAL: A counter of the random news can drop below zero; then some news stays away for a long time.\n"
           "FIX: The counter stops at zero."},
    Detail{"fix.news.summer_mask",
           "ORIGINAL: Nachrichten, die nur im Sommer kommen sollen, kommen nie.\n"
           "BEHEBUNG: Sommer-Nachrichten erscheinen.",
           "ORIGINAL: News meant for the summer never comes.\n"
           "FIX: Summer news can appear."},
    Detail{"fix.news.pick_any_candidate",
           "ORIGINAL: Die zufällige Wochennachricht erreicht nicht alle passenden Nachrichten und bringt stattdessen "
           "manchmal immer dieselbe.\n"
           "BEHEBUNG: Jede passende Nachricht kann kommen.",
           "ORIGINAL: The random weekly news does not reach every suitable item and sometimes brings the same one "
           "instead.\n"
           "FIX: Every suitable item can come."},
    Detail{"fix.news.cooldown_replace",
           "ORIGINAL: Nach einer Nachricht soll sie eine Weile pausieren; läuft noch eine Pause, wird die Länge "
           "falsch.\n"
           "BEHEBUNG: Die Pause beginnt richtig neu.",
           "ORIGINAL: After a news item it should rest for a while; when a rest is still running, the length comes out "
           "wrong.\n"
           "FIX: The rest starts anew."},
    Detail{"fix.ui.boerse_refresh",
           "ORIGINAL: Nach einem Kauf zeigt die Börse ANZ. AKTIEN, WERT und GEBÜHR des Kaufs unverändert, bis eine "
           "andere Aktie gewählt wird.\n"
           "BEHEBUNG: Die Felder werden sofort neu gezeichnet. Nur die Anzeige ändert sich.",
           "ORIGINAL: After a buy the exchange keeps showing the old quantity, value and fee until another share is "
           "chosen.\n"
           "FIX: The fields are redrawn at once. Only the display changes."},
    Detail{"fix.ui.message_overflow",
           "ORIGINAL: Ein langer Nachrichtentext läuft über seinen Speicher hinaus und verschiebt die ersten Filialen "
           "(z. B. die Fabriken nach der Begrüßung am Spielstart).\n"
           "BEHEBUNG: Die Filialen behalten ihren Standort.",
           "ORIGINAL: A long message text runs past its memory and moves the first subsidiaries (e.g. the factories "
           "after the greeting at the start).\n"
           "FIX: The subsidiaries keep their site."},
    Detail{"tweak.bank_always_open",
           "ORIGINAL: Bank und Börse sind nur zu bestimmten Stunden und Tagen geöffnet.\n"
           "ÄNDERUNG: Sie sind jeden Tag zu jeder Stunde offen. Eine Nachricht kann sie weiterhin schließen.",
           "ORIGINAL: The bank and stock exchange open only at certain hours and days.\n"
           "TWEAK: They are open every day at every hour. A news closure still applies."},
    Detail{"tweak.no_tax",
           "ORIGINAL: Am 1. Juni wird die Steuer abgebucht.\n"
           "ÄNDERUNG: Die Zahlung entfällt.",
           "ORIGINAL: The tax is paid on 1 June.\n"
           "TWEAK: The payment is skipped."},
    Detail{"tweak.monthly_payment",
           "ORIGINAL: Es gibt keine regelmäßige Zahlung.\n"
           "ÄNDERUNG: Am 1. jedes Monats um 0 Uhr kommt ein fester Betrag in die Kasse. Er zählt nicht als Einkommen "
           "und wird nicht versteuert.",
           "ORIGINAL: There is no regular payment.\n"
           "TWEAK: On day 1 of every month at 0:00 a fixed amount is added to the cash. It is no income and is not "
           "taxed."},
    Detail{"tweak.monthly_payment.amount",
           "Der monatliche Betrag in DM. Tippen Sie Ziffern ein, die Rückschritt-Taste löscht; Eingabe "
           "übernimmt, Esc verwirft. Gespeichert wird in Einheiten zu 10 DM.",
           "The monthly amount in DM. Type digits, backspace deletes; Enter keeps the value, Esc drops it. It is "
           "stored in units of 10 DM."},
    Detail{"tweak.start_capital",
           "ORIGINAL: Jedes neue Spiel beginnt mit dem festen Startgeld des Spiels (oder dem der Karte).\n"
           "ÄNDERUNG: Ein neues Spiel beginnt mit dem gewählten Betrag. Er gilt nur einmal beim Start, danach "
           "nie wieder.",
           "ORIGINAL: Every new game starts with the game's fixed start cash (or the map's).\n"
           "TWEAK: A new game starts with the chosen amount. It applies once at the start, never again."},
    Detail{"tweak.start_capital.amount",
           "Das Startgeld in DM. Tippen Sie Ziffern ein, die Rückschritt-Taste löscht; Eingabe übernimmt, Esc "
           "verwirft.",
           "The start capital in DM. Type digits, backspace deletes; Enter keeps the value, Esc drops it."},
    Detail{"tweak.higher_loan_limit",
           "ORIGINAL: Der Kreditrahmen beträgt 7/10 der Aktiva abzüglich der Kredite.\n"
           "ÄNDERUNG: Der Rahmen ergibt sich aus einem Prozentsatz der Aktiva abzüglich der Kredite.",
           "ORIGINAL: The loan limit is 7/10 of the assets minus the loans.\n"
           "TWEAK: The limit is a percentage of the assets minus the loans."},
    Detail{"tweak.higher_loan_limit.percent",
           "Prozent der Aktiva, die als Kreditrahmen gelten (1 bis 1000). Tippen Sie Ziffern ein; Eingabe übernimmt, "
           "Esc verwirft.",
           "Percent of the assets that count as the loan limit (1 to 1000). Type digits; Enter keeps the value, Esc "
           "drops it."},
    Detail{"tweak.freight_stop_control",
           "ORIGINAL: Güterzüge laden und laden ab, ohne dass Sie es steuern: leer nehmen sie Material auf, beladen "
           "liefern sie es am nächsten Halt ab. Bezahlt wird die Strecke ab dem letzten Halt.\n"
           "ÄNDERUNG: Im Zug-Fahrplan hat jeder Halt eines Güterzugs zwei Schalter: L (laden) und A (abladen). Beide "
           "an = wie im Original. Nur L füllt auch einen halb vollen Zug auf, nur A liefert nur ab, beide aus = "
           "keine Fracht. Bezahlt wird die Strecke ab dem Ladehalt.\n"
           "HINWEIS: Ein Zug ohne A-Halt bleibt voll und verdient nichts. Aus: die Einstellungen bleiben gespeichert, "
           "gelten aber nicht.",
           "ORIGINAL: Freight trains load and unload on their own: empty they pick up material, loaded they deliver "
           "it at the next stop. The distance from the last stop is paid.\n"
           "TWEAK: In the train timetable each stop of a freight train has two toggles: L (load) and U (unload). "
           "Both on = as in the original. Only L also tops up a half-full train, only U only delivers, both off = no "
           "freight. The distance from the loading stop is paid.\n"
           "NOTE: A train without a U stop stays full and earns nothing. Off: the settings are kept but not used."},
    Detail{"tweak.real_time_rng",
           "ORIGINAL: Zufallszahlen folgen einer Uhr, die mit dem Spiel läuft. Gleiche Eingaben ergeben denselben "
           "Ablauf.\n"
           "ÄNDERUNG: Zufallszahlen nutzen zusätzlich die echte Uhr des Rechners. Spiele sind nicht reproduzierbar.",
           "ORIGINAL: Random numbers follow a clock that runs with the game, so equal input gives the same run.\n"
           "TWEAK: Random numbers also use the computer's real clock. Runs are not reproducible."},
    Detail{"tweak.full_share_volume",
           "ORIGINAL: Die wöchentlichen Handelsmengen werden falsch gerechnet: Von den 18.500 A-IV-Aktien kommen nur "
           "84 bis 639 pro Woche frei, bei anderen Firmen oft weniger als die 4 bis 9 %.\n"
           "ÄNDERUNG: Jede Woche kommen 4 bis 9 % der Aktien frei. In schlechten Phasen kauft der fremde Investor "
           "dann etwa dreimal so viele A-IV-Aktien.\n"
           "WICHTIG: Kaufen Sie mit dieser Regel regelmäßig A-IV-Aktien, sonst droht eine feindliche Übernahme.",
           "ORIGINAL: The weekly share volumes are computed wrong: of the 18,500 A-IV shares only 84 to 639 are "
           "released per week, and other companies often release less than 4 to 9 %.\n"
           "TWEAK: Every week 4 to 9 % of the shares are released. In a slump the outside investor then buys about "
           "three times as many A-IV shares.\n"
           "IMPORTANT: With this tweak, buy A-IV shares regularly, otherwise a hostile takeover threatens."},
    Detail{"tweak.unlimited_catalogue",
           "ORIGINAL: Eine Karte kennt höchstens 511 verschiedene Arten von Feldern (Boden, Gleise und Gebäude "
           "zusammen). Sind fast alle vergeben, lehnt das Spiel weitere Bauten ab.\n"
           "ÄNDERUNG: Es gibt keine Grenze. Karten und Spielstände mit mehr als 511 Arten sind nur für das Remake: "
           "das Original zeigt die Felder leer.",
           "ORIGINAL: A map knows at most 511 different kinds of fields (ground, track and buildings together). When "
           "nearly all are used, the game refuses further building.\n"
           "TWEAK: There is no limit. Maps and saves with more than 511 kinds are remake-only: the original shows "
           "the fields empty."},
    Detail{"tweak.cash_64bit",
           "ORIGINAL: Die Kasse hält höchstens 20 Mrd. DM, mehr verfällt.\n"
           "ÄNDERUNG: Die Kasse reicht bis 9.999.999.999.999.990 DM. Der Spielstand behält den vollen Betrag; das "
           "Original liest davon höchstens 21.474.836.470 DM. Passt ein Betrag nicht in sein Feld, steht er abgekürzt "
           "da: 12,345 MRD oder 1,234 BIO. Geldbeträge laufen nie über, sie bleiben an der Grenze stehen.",
           "ORIGINAL: The cash holds at most 20 bn DM; anything above is lost.\n"
           "TWEAK: The cash goes up to 9,999,999,999,999,990 DM. The save keeps the full amount; the original reads "
           "at most 21,474,836,470 DM of it. An amount that does not fit its field is shown abbreviated: 12,345 BN or "
           "1,234 TN. Money never wraps around; it stops at the limit."},
    Detail{kPresetEndless,
           "Schaltet alle vier Spielenden auf einmal ab: kein Sieg durch Kasse, kein Bankrott, keine Übernahme, "
           "kein Ende im Jahr 999. Das Spiel läuft, bis Sie es beenden. EIN schaltet alle vier ein, AUS alle vier "
           "aus; einzeln geschaltet zeigt es AUS.",
           "Turns off all four game ends at once: no win by cash, no bankruptcy, no takeover, no end in year 999. "
           "The game runs until you quit. ON switches all four on, OFF all four off; with only some of them on it "
           "shows OFF."},
    Detail{"tweak.no_win",
           "ORIGINAL: Mit 19 Mrd. DM in der Kasse ist das Spiel gewonnen und endet.\n"
           "ÄNDERUNG: Das Spiel geht weiter. Die Meldungen bei 1, 5, 10, 15 und 17 Mrd. DM bleiben. Geldbeträge "
           "laufen nicht mehr über, sie bleiben an der Grenze der Kasse stehen.",
           "ORIGINAL: With 19 bn DM in cash the game is won and ends.\n"
           "TWEAK: The game goes on. The messages at 1, 5, 10, 15 and 17 bn DM stay. Money no longer wraps around; "
           "it stops at the cash limit."},
    Detail{"tweak.no_bankruptcy",
           "ORIGINAL: Fällt die Kasse auf 0 DM oder darunter, ist das Spiel zur nächsten vollen Stunde verloren.\n"
           "ÄNDERUNG: Die Kasse darf ins Minus gehen (bis -10 Mrd. DM). Käufe und Bauten, die Sie nicht bezahlen "
           "können, lehnt das Spiel weiter ab; die Warnung bei wenig Geld bleibt. Bei negativem Kontostand werden am "
           "24. Überziehungszinsen statt Guthabenzinsen fällig (0,1 % des niedrigsten Stands), gebucht als "
           "Zinsaufwand.",
           "ORIGINAL: When the cash drops to 0 DM or below, the game is lost at the next full hour.\n"
           "TWEAK: The cash may go negative (down to -10 bn DM). Purchases and building you cannot pay are still "
           "refused; the low-cash warning stays. With a negative balance, day 24 charges overdraft interest instead of "
           "paying deposit interest (0.1 % of the lowest balance), booked as an interest expense."},
    Detail{"tweak.no_takeover",
           "ORIGINAL: Hält der fremde Investor mehr als die Hälfte der A-IV-Aktien, wird die Firma übernommen und "
           "das Spiel ist verloren.\n"
           "ÄNDERUNG: Es kommt nur die Übernahme-Warnung, das Spiel geht weiter. Kaufen Sie A-IV-Aktien, um die "
           "Mehrheit zurückzuholen.",
           "ORIGINAL: When the outside investor holds more than half of the A-IV shares, the company is taken over "
           "and the game is lost.\n"
           "TWEAK: Only the takeover warning appears and the game goes on. Buy A-IV shares to win the majority back."},
    Detail{"tweak.no_year_limit",
           "ORIGINAL: Die Uhr zeigt drei Stellen für das Jahr. Nach dem Jahr 999 springt sie auf Jahr 1, und das "
           "Spiel ist verloren.\n"
           "ÄNDERUNG: Das Jahr bleibt bei 999 stehen, Monate und Jahreszeiten laufen weiter. Kredite laufen ihre "
           "volle Zeit und werden pünktlich zurückgezahlt.",
           "ORIGINAL: The clock has three digits for the year. After year 999 it jumps to year 1 and the game is "
           "lost.\n"
           "TWEAK: The year stays at 999; months and seasons go on. Loans run their full term and are repaid on "
           "time."},
    Detail{kExtraAutoConnect,
           "ORIGINAL: Eine Rampe neben einem Straßen- oder Gleisende, das keine Seite zu ihr hat, bleibt ohne "
           "Anschluss.\n"
           "ÄNDERUNG: Die Rampe öffnet dieses Ende. Die Endstücke kosten wie beim Ziehen. Beim Abreißen verlieren "
           "Nachbarstücke die Seite, die ins Leere zeigt.",
           "ORIGINAL: A slope next to a road or track end that has no side toward it stays unconnected.\n"
           "TWEAK: The slope opens that end. The end pieces cost as when dragged. When you remove track, neighbouring "
           "pieces lose the side that points into the gap."},
    Detail{kExtraStationRails,
           "ORIGINAL: Ein Bahnhof braucht fünf gerade Gleise in seiner Richtung; fehlen sie, wird er nicht gebaut.\n"
           "ÄNDERUNG: Der Bahnhof legt die fehlenden geraden Gleise selbst, mit den Regeln und dem Preis des "
           "Gleiswerkzeugs, als ein Schritt. Geht ein Teil nicht (Kurve, Weiche, Wasser, Gebäude, Geld), wird nichts "
           "gebaut. Das Preisfeld zeigt Gleise und Bahnhof zusammen.",
           "ORIGINAL: A station needs five straight rails in its direction; without them it is not built.\n"
           "TWEAK: The station lays the missing straight rails itself, with the rail tool's rules and price, as one "
           "step. If a part cannot be built (curve, switch, water, building, money), nothing is built. The price box "
           "shows rails and station together."},
    Detail{kExtraProjectMap,
           "ORIGINAL: Die Strecke eines Superprojekts wird nur auf der kleinen Karte des Projektfensters gewählt.\n"
           "ÄNDERUNG: Sie lässt sich auch über ein Feld der Hauptkarte wählen, R dreht die Richtung. Regeln und "
           "Preis bleiben gleich.",
           "ORIGINAL: The line of a Super Project is picked on the project window's small map only.\n"
           "TWEAK: It can also be picked through a cell of the main map, R turns the direction. Rules and price stay "
           "the same."},
    Detail{kExtraBuildOver,
           "ORIGINAL: Gebäude, die Ihnen nicht gehören (Hotels, Läden, Häuser, Bürotürme), blockieren den Bauplatz.\n"
           "ÄNDERUNG: Mit gedrückter Umschalttaste ersetzt das Bauwerkzeug solche einzelligen Gebäude.\n"
           "KOSTEN: Das neue Gebäude, der Kauf der ersetzten zum Marktwert, ihr Abriss und das Land; das Preisfeld "
           "zeigt die Summe. Ein Spiel, in dem Sie es nutzen, gilt als Remake-Spiel.",
           "ORIGINAL: Buildings you do not own (hotels, shops, houses, office towers) block the site.\n"
           "TWEAK: With Shift held the building tool replaces such single-cell buildings.\n"
           "COST: The new building, buying the replaced ones at their market value, their removal and the land; the "
           "price box shows the total. A game in which you use it is marked remake-only."},
    Detail{kExtraSpBuildOver,
           "ORIGINAL: Gebäude auf der Strecke eines Superprojekts (HGV, Schwebebahn) verhindern den Bau.\n"
           "ÄNDERUNG: Das Projekt kauft solche Gebäude auf und reißt sie bei ANNEHMEN ab. Geschützte Bauten "
           "blockieren weiter.\n"
           "KOSTEN: Der Kaufpreis wie beim Überbauen kommt zur Projektsumme; ein Feld unter dem Projektfenster zeigt "
           "beides. Ein Spiel, in dem dabei gekauft wird, gilt als Remake-Spiel.",
           "ORIGINAL: Buildings on the line of a Super Project (HGV, Schwebebahn) prevent it.\n"
           "TWEAK: The project buys such buildings and removes them at ACCEPT. Protected objects still block.\n"
           "COST: The buy-out price, as for build over, adds to the project total; a panel below the project window "
           "shows both. A game in which it buys something is marked remake-only."},
    Detail{
        kExtraReserve,
        "ORIGINAL: Ein Gebäude lässt sich nur sofort bauen und bezahlen. Material, das eine Fabrik ablädt, landet "
        "auf jedem freien eigenen Feld.\n"
        "ÄNDERUNG: Mit gehaltener Alt-Taste setzt das Gebäudewerkzeug auf eigenem Land nur einen "
        "Platzhalter (Geisterbild). Er kostet nichts, hält das Feld frei von Materialhaufen und anderen Bauten und "
        "wird mit einem normalen Klick gebaut und bezahlt. ABREISSEN oder Strg + Entfernen nimmt ihn weg. Ein Spiel "
        "mit Platzhaltern gilt als Remake-Spiel.",
        "ORIGINAL: A building can only be built, and paid for, at once. Material that a factory unloads lands on "
        "every free field you own.\n"
        "TWEAK: With Alt held the building tool only puts a placeholder (a ghost) on land you own. It costs nothing, "
        "keeps the field free of material piles and other buildings, and a normal click builds and pays it. "
        "DEMOLISH or Ctrl + remove takes it away. A game with placeholders is marked remake-only."},
    Detail{"tweak.player_portals",
           "ORIGINAL: Nur die Karte selbst hat Verbindungen nach außen. Oft gibt es nur ein eingleisiges Portal, und "
           "Züge, die gleichzeitig hinaus- und hereinfahren, behindern sich.\n"
           "ÄNDERUNG (nur Modern): Ein gerades Gleis bis an den Kartenrand wird auf Wunsch zum Portal. Es kostet "
           "einmalig eine Grundgebühr plus einen Zuschlag je Stadtgrößenstufe (Standard 5 + 2,5 Mio. DM). Abriss mit "
           "ENTFERNEN des Gleiswerkzeugs. "
           "Spielstände damit sind nur für das Remake.",
           "ORIGINAL: Only the map itself has connections to the outside. Often there is a single one-track portal, "
           "and trains leaving and arriving at the same time get in each other's way.\n"
           "TWEAK (Modern only): Straight track laid to the map edge can become a portal. It costs a base fee once "
           "plus a surcharge per city size class (default 5 + 2.5 million DM). Remove it with the rail tool's REMOVE. "
           "Saves with one are "
           "remake-only."},
    Detail{"tweak.demolish_town",
           "ORIGINAL: Das Abrisswerkzeug lehnt Häuser und Felder der Stadt und Gebäude, die niemandem gehören, ab.\n"
           "ÄNDERUNG (nur Modern): Es reißt sie ab, auch große Gebäude ganz. Die Fläche wird Ihr Grundstück; der Stadt "
           "fehlt, was dort stand (Einwohner, Arbeit, Wachstum).\n"
           "KOSTEN: Der Grundstückspreis plus der Abriss, die Preisanzeige zeigt die Summe. Spielstände damit sind nur "
           "für das Remake.",
           "ORIGINAL: The demolish tool refuses the town's houses and fields and buildings nobody owns.\n"
           "TWEAK (Modern only): It takes them away, large buildings whole. The land becomes yours; the town loses "
           "what stood there (residents, jobs, growth).\n"
           "COST: The land price plus the demolition; the price box shows the total. Saves with it are remake-only."},
    Detail{"tweak.monorail_any_platform",
           "ORIGINAL: Die S-Bahn beginnt nur an Bahnsteig 5 eines zweimal erweiterten Hochbahnhofs.\n"
           "ÄNDERUNG (nur Modern): Sie darf an jedem Gleis eines Hochbahnhofs ab Ebene 4 beginnen. Ziehen Sie sie "
           "entlang des Gleises: es wird S-Bahn-Gleis, Züge können es nicht mehr befahren. Quer gezogen bleiben die "
           "Gleise. Spielstände damit sind nur für das Remake.",
           "ORIGINAL: The monorail starts only at platform 5 of an elevated station expanded twice.\n"
           "TWEAK (Modern only): It may start at any track of an elevated station on level 4 or higher. Drag it "
           "along the track: it becomes monorail track and trains can no longer use it. Dragged across, the tracks "
           "stay. Saves with it are remake-only."},
    Detail{"tweak.free_building_placement",
           "ORIGINAL: Große Gebäude (Vergnügungspark, Stadion, Freizeitanlagen, Messehalle, Parks) springen beim "
           "Bauen auf jedes zweite, dritte oder vierte Feld.\n"
           "ÄNDERUNG (nur Modern): Sie lassen sich auf jedes Feld setzen und werden trotzdem vollständig gezeichnet; "
           "Umsatz, Abriss und Verkauf bleiben gleich. Spielstände damit sind nur für das Remake. Solange ein frei "
           "gesetztes Gebäude steht, bleibt die Regel an.",
           "ORIGINAL: Large buildings (amusement park, stadium, leisure parks, trade fair hall, parks) jump to every "
           "second, third or fourth cell while you build.\n"
           "TWEAK (Modern only): They can go on any cell and are still drawn whole; turnover, demolition and sale "
           "stay the same. Saves with one are remake-only. While a freely placed building stands, the rule stays "
           "on."},
    Detail{"tweak.player_portals.amount",
           "Fester Teil der einmaligen Gebühr für ein eigenes Portal (Standard 5 Mio. DM).",
           "Fixed part of the one-time fee for an own portal (default 5 million DM)."},
    Detail{"tweak.player_portals.class.amount",
           "Zuschlag je Stadtgrößenstufe 0 bis 4 (Standard 2,5 Mio. DM): eine große Stadt schickt mehr Fahrgäste "
           "durch ein Portal.",
           "Surcharge per city size class 0 to 4 (default 2.5 million DM): a big city sends more passengers "
           "through a portal."},
    Detail{"tweak.land_content_surcharge",
           "ORIGINAL: Ein Grundstück kostet je nach Stadtviertel gleich viel, ob leer, mit Feld oder mit "
           "Stadthaus.\n"
           "ÄNDERUNG (nur Modern): Ein Feld oder ein Stadthaus auf dem Grundstück kostet einen Aufpreis "
           "(Standard 25 % und 50 %).",
           "ORIGINAL: A lot costs the same within a district, empty, with a field or with a town house.\n"
           "TWEAK (Modern only): A field or a town house on the lot costs a surcharge (default 25 % and 50 %)."},
    Detail{"tweak.land_content_surcharge.field.percent",
           "Aufpreis für ein Feld in Prozent des Grundstückspreises (0 bis 1000).",
           "Surcharge for a field in percent of the lot's price (0 to 1000)."},
    Detail{"tweak.land_content_surcharge.house.percent",
           "Aufpreis für ein Stadthaus in Prozent des Grundstückspreises (0 bis 1000).",
           "Surcharge for a town house in percent of the lot's price (0 to 1000)."},
    Detail{
        "tweak.flexible_tunnels",
        "ORIGINAL: Der Tunnel liegt auf der Ebene der Schnittansicht. Sie klicken auf den Hügel selbst; der Tunnel "
        "reicht von dort je Seite höchstens 31 Felder bis zum ersten Feld, dessen Boden nicht höher als diese Ebene "
        "liegt. Ein Klick vor dem Hügel oder ein zu langer Hügel wird abgelehnt.\n"
        "ÄNDERUNG (nur Modern): Sie können auch vor dem Hügel ansetzen und hindurchziehen; der Tunnel beginnt, wo "
        "die Linie in den Hügel stößt. Keine Längengrenze mehr. In der normalen Ansicht liegt der Tunnel auf der "
        "Bodenhöhe des Startfelds. Preis und Tunnelstücke bleiben wie im Original.",
        "ORIGINAL: The tunnel lies on the level of the cut view. You click on the hill itself; from there the tunnel "
        "reaches at most 31 cells each way to the first cell whose ground is not above that level. A click in front "
        "of the hill or a too long hill is refused.\n"
        "TWEAK (Modern only): You can also start in front of the hill and drag through it; the tunnel begins where "
        "the line meets the hill. No length limit. In the normal view the tunnel lies at the ground height of the "
        "start cell. Price and tunnel pieces stay as in the original."},
    Detail{"tweak.larger_country_station",
           "ORIGINAL: Ein kleiner Bahnhof (Landbahnhof) behält seine Größe: ein Gleis, kein VERGRÖSSERN.\n"
           "ÄNDERUNG: Er lässt sich einmal vergrößern, um ein zweites Gleis und einen zweiten Bahnsteig, mit den "
           "Teilen des großen Bahnhofs. Preis wie im Original für kleine Bahnhöfe: 1 Mio. DM plus Land. "
           "VERKLEINERN nimmt es zurück. Ein drittes Gleis gibt es nicht.",
           "ORIGINAL: A small station (country station) keeps its size: one track, no EXPAND.\n"
           "TWEAK: It can be expanded once, by a second track and a second platform, built from the large "
           "station's pieces. The original's price for a small station: 1 million DM plus land. REDUCE takes it "
           "back. There is no third track."},
    Detail{"tweak.green_without_material",
           "ORIGINAL: Auch Stadtpark und Wald brauchen Baumaterial im Umkreis von 32 Feldern (Park 2 Einheiten, "
           "Wald 1); fehlt es, wird nichts gebaut.\n"
           "ÄNDERUNG: Parks und Wälder brauchen kein Material und nehmen keins. Alle anderen Gebäude brauchen es "
           "weiter.",
           "ORIGINAL: City parks and woods need building material within 32 blocks too (park 2 units, woods 1); "
           "without it nothing is built.\n"
           "TWEAK: Parks and woods need no material and take none. Every other building still needs it."},
    Detail{"tweak.more_ports",
           "ORIGINAL: Es gibt höchstens 5 Häfen; der sechste wird abgelehnt.\n"
           "ÄNDERUNG: Beliebig viele Häfen, jeder mit eigenem Schiff. Weiter fährt immer nur ein Schiff zur Zeit, "
           "reihum. Ein Spiel mit mehr als 5 Häfen ist nur für das Remake; der Schalter bleibt dann an.",
           "ORIGINAL: There are at most 5 ports; the sixth is refused.\n"
           "TWEAK: Any number of ports, each with its own ship. Still only one ship sails at a time, in turn. A game "
           "with more than 5 ports is for the remake only; the switch then stays on."},
    Detail{"tweak.more_airports",
           "ORIGINAL: Es gibt nur einen Flughafen.\n"
           "ÄNDERUNG: Mehrere Flughäfen, jeder mit seinen zwei Flugzeugen und deren Landegebühren. Ein Spiel mit "
           "mehr als einem Flughafen ist nur für das Remake; der Schalter bleibt dann an.",
           "ORIGINAL: There is only one airport.\n"
           "TWEAK: Several airports, each with its own two planes and their landing income. A game with more than "
           "one airport is for the remake only; the switch then stays on."},
    Detail{"tweak.more_buses",
           "ORIGINAL: Es gibt höchstens 20 Busse.\n"
           "ÄNDERUNG: Bis zu 30 Busse. Bus 21 bis 30 fährt jeweils direkt nach Bus 1 bis 10, die ersten 20 fahren wie "
           "im Original. Ein Spiel mit mehr als 20 Bussen ist nur für das Remake; der Schalter bleibt dann an.",
           "ORIGINAL: There are at most 20 buses.\n"
           "TWEAK: Up to 30 buses. Buses 21 to 30 each move right after buses 1 to 10; the first 20 run as in the "
           "original. A game with more than 20 buses is for the remake only; the switch then stays on."},
};

bool ends_with(std::string_view s, std::string_view suffix) noexcept {
    return s.size() >= suffix.size() && s.substr(s.size() - suffix.size()) == suffix;
}

// "fix.<area>.<name>" -> area.
std::string_view area_of(std::string_view id) noexcept {
    if (!id.starts_with("fix.")) {
        return {};
    }
    id.remove_prefix(4);
    return id.substr(0, id.find('.'));
}

// Amount fields are shown and typed in DM (a unit is 10 DM).
bool is_amount(const sim::OptionInfo& info) noexcept {
    return ends_with(info.id, ".amount");
}

}  // namespace

std::span<const RuleGroup> rule_groups() noexcept {
    return kGroups;
}

std::string rule_option_label(std::string_view id, Language language) {
    for (const Label& l : kLabels) {
        if (l.id == id) {
            return to_game_text(language == Language::de ? l.de : l.en);
        }
    }
    return {};
}

std::string rule_option_detail(std::string_view id, Language language) {
    for (const Detail& d : kDetails) {
        if (d.id == id) {
            return to_game_text(language == Language::de ? d.de : d.en);
        }
    }
    return {};
}

std::vector<std::string> wrap_text(std::string_view text, std::size_t columns) {
    std::vector<std::string> lines;
    std::size_t start = 0;
    while (start <= text.size()) {
        std::size_t end = text.find('\n', start);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        if (!lines.empty()) {
            lines.emplace_back();  // a blank line between paragraphs
        }
        std::string line;
        std::string_view para = text.substr(start, end - start);
        while (!para.empty()) {
            const std::size_t sp = para.find(' ');
            const std::string_view word = para.substr(0, sp);
            if (!line.empty() && line.size() + 1 + word.size() > columns) {
                lines.push_back(std::move(line));
                line.clear();
            }
            line += (line.empty() ? "" : " ");
            line += word;
            para = sp == std::string_view::npos ? std::string_view{} : para.substr(sp + 1);
        }
        lines.push_back(std::move(line));
        start = end + 1;
    }
    return lines;
}

RulePage::RulePage(sim::RuleOptions& options, Language language, bool read_only, RuleMode mode, FixesProfile* profile,
                   Extras* extras)
    : options_(&options),
      language_(language),
      read_only_(read_only),
      mode_(mode),
      profile_(profile),
      extras_(mode == RuleMode::tweaks ? extras : nullptr) {}

std::string RulePage::number_text(const sim::OptionInfo& info) const {
    const std::int32_t units = sim::option_number(*options_, info);
    if (is_amount(info)) {
        return format_dm(static_cast<std::int64_t>(units) * 10, language_);
    }
    return std::to_string(units) + " %";
}

std::vector<RuleRow> RulePage::rows() const {
    std::vector<RuleRow> out;
    const auto label_of = [&](const sim::OptionInfo& info) {
        std::string label = rule_option_label(info.id, language_);
        if (label.empty()) {  // a new option without a label: show the id rather than nothing
            label = to_game_text(info.id);
        }
        return label;
    };
    const auto switch_row = [&](const sim::OptionInfo& info, int indent) {
        RuleRow r;
        r.kind = RowKind::option;
        r.label = label_of(info);
        r.value = text(sim::option_flag(*options_, info) ? Text::on : Text::off, language_);
        r.indent = indent;
        r.locked = locked(info);
        r.editable = !r.locked;
        r.id = info.id;
        r.info = &info;
        return r;
    };

    if (mode_ == RuleMode::fixes) {
        for (const RuleGroup& g : kGroups) {
            RuleRow heading;
            heading.kind = RowKind::heading;
            heading.label = to_game_text(language_ == Language::de ? g.de : g.en);
            out.push_back(std::move(heading));
            for (const sim::OptionInfo& info : sim::option_catalogue()) {
                if (info.kind == sim::OptionKind::fix && area_of(info.id) == g.area) {
                    out.push_back(switch_row(info, 1));
                }
            }
        }
        return out;
    }

    // A tweak switch, then its numbers while it is on (a number counts only then).
    const auto add_tweak = [&](const sim::OptionInfo& info) {
        out.push_back(switch_row(info, 1));
        if (!sim::option_flag(*options_, info)) {
            return;
        }
        for (const sim::OptionInfo& p : sim::option_catalogue()) {
            if (p.is_switch() || p.parent != info.id) {
                continue;
            }
            RuleRow r;
            r.kind = RowKind::number;
            r.label = label_of(p);
            r.indent = 2;
            r.locked = locked(p);
            r.editable = !r.locked;
            r.id = p.id;
            r.info = &p;
            r.value = edit_ == &p ? typed_ + "_" : number_text(p);
            out.push_back(std::move(r));
        }
    };
    std::vector<std::string_view> listed;
    for (const TweakGroup& g : kTweakGroups) {
        RuleRow heading;
        heading.kind = RowKind::heading;
        heading.label = to_game_text(language_ == Language::de ? g.de : g.en);
        out.push_back(std::move(heading));
        for (const std::string_view id : g.ids) {
            if (id.empty()) {
                break;
            }
            listed.push_back(id);
            if (id == kPresetEndless) {
                RuleRow r;
                r.label = rule_option_label(id, language_);
                r.value = text(sim::endless_game(*options_) ? Text::on : Text::off, language_);
                r.indent = 1;
                r.editable = !read_only_;
                r.id = id;
                r.preset = true;
                out.push_back(std::move(r));
            } else if (bool* flag = extras_ != nullptr ? extra_flag(*extras_, id) : nullptr) {
                RuleRow r;
                r.label = rule_option_label(id, language_);
                r.value = text(*flag ? Text::on : Text::off, language_);
                r.indent = 1;
                r.editable = true;  // an app setting: also in a running game
                r.id = id;
                r.extra = flag;
                out.push_back(std::move(r));
            } else if (const sim::OptionInfo* info = sim::find_option(id); info != nullptr && info->is_switch()) {
                add_tweak(*info);
            }
        }
    }
    // A tweak no group lists (a new one) still appears, in the last group.
    for (const sim::OptionInfo& info : sim::option_catalogue()) {
        if (info.kind == sim::OptionKind::tweak && info.is_switch() &&
            std::ranges::find(listed, info.id) == listed.end()) {
            add_tweak(info);
        }
    }
    return out;
}

bool RulePage::on(const RuleRow& row) const {
    if (row.preset) {
        return sim::endless_game(*options_);
    }
    if (row.extra != nullptr) {
        return *row.extra;
    }
    return row.info != nullptr && sim::option_flag(*options_, *row.info);
}

void RulePage::activate(const RuleRow& row) {
    finish_edit();
    if (row.preset) {
        if (!read_only_) {
            const bool on = !sim::endless_game(*options_);
            sim::set_endless_game(*options_, on);
            OA4_LOG_INFO("app", "rule preset Endlosspiel: the four game-end tweaks {}", on ? "on" : "off");
        }
        return;
    }
    if (row.extra != nullptr) {
        if (extras_ != nullptr) {
            *row.extra = !*row.extra;
            OA4_LOG_INFO("app", "remake extra {} {}", row.id, *row.extra ? "on" : "off");
        }
        return;
    }
    if (row.info == nullptr || locked(*row.info)) {
        return;  // a locked rule of a running game (#148)
    }
    switch (row.kind) {
        case RowKind::option:
            sim::set_option(*options_, row.info->id, !sim::option_flag(*options_, *row.info));
            if (profile_ != nullptr && row.info->kind == sim::OptionKind::fix) {
                *profile_ = FixesProfile::custom;
            }
            break;
        case RowKind::number:
            edit_ = row.info;
            typed_.clear();
            hint_.clear();
            break;
        case RowKind::heading:
            break;
    }
}

std::optional<Text> rule_lock_text(sim::MidGame m) noexcept {
    switch (m) {
        case sim::MidGame::new_game_only:
            return Text::rule_lock_new_game;
        case sim::MidGame::random_source:
            return Text::rule_lock_random;
        case sim::MidGame::price_base:
            return Text::rule_lock_prices;
        case sim::MidGame::allowed:
        case sim::MidGame::unless_extended:  // the state decides (RuleLock)
        case sim::MidGame::unless_planned:
        case sim::MidGame::unless_over_cap:
        case sim::MidGame::unless_free_placed:
        case sim::MidGame::unless_over_limit:
            break;
    }
    return std::nullopt;
}

std::optional<Text> rule_lock_text(sim::cmd::RuleLock l) noexcept {
    switch (l) {
        case sim::cmd::RuleLock::none:
            break;
        case sim::cmd::RuleLock::new_game_only:
            return Text::rule_lock_new_game;
        case sim::cmd::RuleLock::random_source:
            return Text::rule_lock_random;
        case sim::cmd::RuleLock::price_base:
            return Text::rule_lock_prices;
        case sim::cmd::RuleLock::catalogue_extended:
            return Text::rule_lock_saved;
        case sim::cmd::RuleLock::project_planned:
            return Text::rule_lock_project;
        case sim::cmd::RuleLock::money_over_cap:
            return Text::rule_lock_money;
        case sim::cmd::RuleLock::free_placed:
            return Text::rule_lock_free_placed;
        case sim::cmd::RuleLock::over_limit:
            return Text::rule_lock_over_limit;
    }
    return std::nullopt;
}

std::optional<Text> RulePage::lock_reason(const sim::OptionInfo& info) const {
    if (!read_only_) {
        return std::nullopt;
    }
    if (lock_check_) {
        return lock_check_(info);
    }
    return rule_lock_text(sim::option_mid_game(info.id));
}

bool RulePage::key(char c) {
    if (edit_ == nullptr || locked(*edit_)) {
        return false;
    }
    if (c == 8) {  // backspace
        if (!typed_.empty()) {
            typed_.pop_back();
        }
    } else if (c >= '0' && c <= '9' && typed_.size() < kMaxDigits) {
        typed_.push_back(c);
    } else {
        return false;
    }
    return true;
}

void RulePage::finish_edit() {
    const sim::OptionInfo* info = std::exchange(edit_, nullptr);
    const std::string typed = std::exchange(typed_, {});
    if (info == nullptr || typed.empty() || locked(*info)) {
        return;  // nothing typed: the value stays
    }
    std::int64_t v = 0;
    for (const char d : typed) {
        v = v * 10 + (d - '0');
    }
    if (is_amount(*info)) {
        v /= 10;
    }
    const std::int64_t kept = std::clamp<std::int64_t>(v, info->min, info->max);
    if (kept != v) {
        const auto shown = [&](std::int64_t units) {
            return is_amount(*info) ? format_dm(units * 10, language_) : std::to_string(units) + " %";
        };
        hint_ = fill_text(text(Text::rule_clamped, language_), {shown(info->min), shown(info->max)});
        OA4_LOG_INFO("app", "option {}: typed {} kept within {}..{}", info->id, typed, info->min, info->max);
    }
    std::string error;
    if (!sim::set_option_number(*options_, info->id, kept, &error)) {
        OA4_LOG_WARN("app", "option {}: {}", info->id, error);
        return;
    }
    OA4_LOG_INFO("app", "option {} = {}", info->id, kept);
}

void RulePage::cancel_edit() noexcept {
    edit_ = nullptr;
    typed_.clear();
}

void RulePage::set_all(bool on) {
    const sim::OptionKind kind = mode_ == RuleMode::fixes ? sim::OptionKind::fix : sim::OptionKind::tweak;
    const sim::RuleOptions defaults;
    for (const sim::OptionInfo& info : sim::option_catalogue()) {
        if (info.kind != kind) {
            continue;
        }
        if (info.is_switch()) {
            sim::set_option(*options_, info.id, on);
        } else if (!on) {
            sim::set_option_number(*options_, info.id, sim::option_number(defaults, info));
        }
    }
    if (extras_ != nullptr) {  // "All off" / "All on" on the tweaks page: the remake extras too
        for (const std::string_view id : {kExtraAutoConnect, kExtraStationRails, kExtraProjectMap, kExtraBuildOver,
                                          kExtraSpBuildOver, kExtraReserve}) {
            *extra_flag(*extras_, id) = on;
        }
    }
}

void RulePage::fix_all() {
    finish_edit();
    if (!read_only_ && mode_ == RuleMode::fixes) {
        set_all(true);
        if (profile_ != nullptr) {
            *profile_ = FixesProfile::all;
        }
    }
}

void RulePage::all_on() {
    if (mode_ == RuleMode::fixes) {
        fix_all();
        return;
    }
    finish_edit();
    if (!read_only_) {
        set_all(true);
        OA4_LOG_INFO("app", "gameplay tweaks: all on");
    }
}
void RulePage::clear_all() {
    finish_edit();
    if (!read_only_) {
        set_all(false);
        if (profile_ != nullptr && mode_ == RuleMode::fixes) {
            *profile_ = FixesProfile::none;
        }
    }
}

}  // namespace oa4::app

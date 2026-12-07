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

// At most 26 characters (the value button starts at column 36 of the window).
constexpr std::array kLabels{
    Label{"fix.economy.saturating_cash", "Kasse: Überlauf abfangen", "Cash: clamp bookings"},
    Label{"fix.economy.stop_upkeep_size", "Haltestellen-Unterhalt", "Bus stop upkeep size"},
    Label{"fix.economy.dividend_signed_change", "Dividende bei Kursfall", "Dividend on falling price"},
    Label{"fix.economy.leap_day_loans", "Kredit am 29. Februar", "Loans due 29 February"},
    Label{"fix.economy.keep_tax_on_load", "Steuer beim Laden", "Tax kept on load"},
    Label{"fix.economy.no_milestone_marker", "Kein Meilenstein-Marker", "No milestone marker"},
    Label{"fix.economy.vehicle_value_sell_mode", "Fahrzeugwert ohne Verkauf", "Vehicle value, no sell"},
    Label{"fix.economy.report_after_load", "Jahresbericht nach Laden", "Report after a load"},
    Label{"fix.land.valuation_xy", "Grundstück: Zellenwert", "Land cell valuation"},
    Label{"fix.land.last_row", "Grundstück: letzte Reihe", "Land: last map row"},
    Label{"fix.transport.station_track_field", "Bahnhof: Gleisfeld", "Station track field"},
    Label{"fix.transport.schedule_12_13", "Fahrplan 12 und 13", "Schedule 12 and 13"},
    Label{"fix.transport.station_revenue_stat", "Bahnhof: Ertragsstatistik", "Station revenue stat"},
    Label{"fix.transport.boarding_cost_category", "Einstiegskosten Bus", "Bus boarding cost"},
    Label{"fix.transport.freight_income", "Frachteinnahmen", "Freight income"},
    Label{"fix.transport.no_self_block", "Keine Selbstblockade", "No self-blocking"},
    Label{"fix.transport.bus_sale", "Bus verkaufen ohne Kasse", "Sell bus without cash"},
    Label{"fix.transport.removal_fee", "Abbaugebühr Fahrzeug", "Vehicle removal fee"},
    Label{"fix.transport.bus_on_monorail", "Bus nicht auf Monorail", "No bus on monorail"},
    Label{"fix.transport.reversal_sprites", "Wendebilder", "Reversal sprites"},
    Label{"fix.transport.station_stat_cap", "Bahnhofsstatistik: Grenze", "Station stat limit"},
    Label{"fix.transport.signed_demand", "Negative Nachfrage", "Negative demand"},
    Label{"fix.construction.drag_price_overflow", "Ziehpreis: Überlauf", "Drag price overflow"},
    Label{"fix.construction.slope_price", "Hangpreis prüfen", "Slope price test"},
    Label{"fix.construction.station_price", "Bahnhofspreis prüfen", "Station price test"},
    Label{"fix.construction.super_project_cost", "Superprojekt: Überlauf", "Super Project overflow"},
    Label{"fix.city.growth_period", "Wachstum: 100 Plätze", "Growth: 100 slots"},
    Label{"fix.city.jitter_range_check", "Wachstum: Kartenrand", "Growth: map edge"},
    Label{"fix.city.all_building_types", "Alle Gebäudetypen", "All building types"},
    Label{"fix.city.material_check", "Materialprüfung", "Material check"},
    Label{"fix.city.growth_view_independent", "Wachstum ohne Ansicht", "Growth ignores view"},
    Label{"fix.city.stats_start_at_zero", "Stadtstatistik ab Null", "City stats start at 0"},
    Label{"fix.market.stock_base_prices", "Aktien-Basispreise", "Stock base prices"},
    Label{"fix.market.percent_overflow", "Börse: Prozent-Überlauf", "Market percent overflow"},
    Label{"fix.market.takeover_check", "Übernahmeprüfung", "Takeover check"},
    Label{"fix.market.takeover_warning", "Übernahmewarnung", "Takeover warning"},
    Label{"fix.market.sell_fee", "Verkaufsgebühr Aktien", "Share sale fee"},
    Label{"fix.news.price_op_overflow", "Nachrichten: Kursüberlauf", "News price overflow"},
    Label{"fix.news.keep_scenario", "Nachricht 0x40: Szenario", "News 0x40: scenario"},
    Label{"fix.news.group_counter_floor", "Nachrichten-Zähler", "News group counter"},
    Label{"fix.news.summer_mask", "Sommer-Nachrichten", "Summer news"},
    Label{"fix.news.pick_any_candidate", "Nachrichten-Auswahl", "News pick"},
    Label{"fix.news.cooldown_replace", "Nachrichten-Pause", "News cooldown"},
    Label{"fix.ui.boerse_refresh", "Börse aktualisieren", "Refresh exchange"},
    Label{"fix.ui.message_overflow", "Nachrichtenüberlauf", "Message overflow"},
    Label{"tweak.bank_always_open", "Bank immer geöffnet", "Bank always open"},
    Label{"tweak.no_tax", "Keine Steuer", "No tax"},
    Label{"tweak.monthly_payment", "Monatliche Zahlung", "Monthly payment"},
    Label{"tweak.monthly_payment.amount", "Betrag", "Amount"},
    Label{"tweak.start_capital", "Startkapital", "Start capital"},
    Label{"tweak.start_capital.amount", "Betrag", "Amount"},
    Label{"tweak.higher_loan_limit", "Höherer Kreditrahmen", "Higher loan limit"},
    Label{"tweak.higher_loan_limit.percent", "Prozent der Aktiva", "Percent of assets"},
    Label{"tweak.real_time_rng", "Echtzeit-Zufall", "Real-time random"},
    Label{"tweak.full_share_volume", "Volle Aktienmengen", "Full share volumes"},
    Label{"tweak.unlimited_catalogue", "Unbegrenzter Katalog", "Unlimited catalogue"},
    Label{"tweak.higher_cash_cap", "Kasse bis 21,47 Mrd. DM", "Cash up to 21.47 bn DM"},
    Label{"tweak.cash_64bit", "Kasse bis 9.999 Bio. DM", "Cash up to 9,999 TN DM"},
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
    Label{"tweak.player_portals", "Eigene Kartenportale", "Own map-edge portals"},
    Label{"tweak.player_portals.amount", "Grundgebühr", "Base fee"},
    Label{"tweak.player_portals.class.amount", "Je Stadtgrößenstufe", "Per city size class"},
};

// The tweaks page's groups (#101): each tweak and remake extra by id; a parameter follows its switch.
struct TweakGroup {
    std::string_view de;
    std::string_view en;
    std::array<std::string_view, 7> ids;
};

constexpr std::array kTweakGroups{
    TweakGroup{"Wirtschaft",
               "Economy",
               {"tweak.bank_always_open", "tweak.no_tax", "tweak.monthly_payment", "tweak.start_capital",
                "tweak.higher_loan_limit", "tweak.higher_cash_cap", "tweak.cash_64bit"}},
    TweakGroup{"Börse", "Stock market", {"tweak.full_share_volume"}},
    TweakGroup{"Bau",
               "Construction",
               {kExtraAutoConnect, kExtraStationRails, kExtraBuildOver, kExtraSpBuildOver, kExtraProjectMap,
                "tweak.unlimited_catalogue", "tweak.player_portals"}},
    TweakGroup{"Spielende",
               "Game end",
               {kPresetEndless, "tweak.no_win", "tweak.no_bankruptcy", "tweak.no_takeover", "tweak.no_year_limit"}},
    TweakGroup{"Spielablauf", "Game", {"tweak.real_time_rng"}},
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
    return nullptr;
}

// One entry per option: the quirk of the original and what the option changes (ORIGINAL / FIX or TWEAK paragraphs).
struct Detail {
    std::string_view id;
    std::string_view de;
    std::string_view en;
};

constexpr std::array kDetails{
    Detail{"fix.economy.saturating_cash",
           "ORIGINAL: Guthabenzinsen, Dividenden, die Junisteuer und Kreditrückzahlungen addieren ohne die Begrenzung, "
           "die andere Buchungen nutzen. Bei sehr hoher Kasse kann der Wert überlaufen.\n"
           "BEHEBUNG: Diese Buchungen nutzen die begrenzte Addition wie alle anderen.",
           "ORIGINAL: Deposit interest, dividends, the June tax and loan repayments add to the cash without the clamp "
           "other bookings use. A huge balance can wrap around.\n"
           "FIX: These bookings use the clamped cash add like all others."},
    Detail{
        "fix.economy.stop_upkeep_size",
        "ORIGINAL: Der Unterhalt einer Bushaltestelle richtet sich nach der Größe des Bahnhofs mit gleichem Index. "
        "Eine Haltestelle kann so wie ein großer Bahnhof kosten.\n"
        "BEHEBUNG: Es zählt die Größe der Haltestelle selbst.",
        "ORIGINAL: The upkeep of a bus stop uses the size class of the station with the same index, so a stop can be "
        "charged like a large station.\n"
        "FIX: The size of the stop itself counts."},
    Detail{"fix.economy.dividend_signed_change",
           "ORIGINAL: Die Dividendenrate wird aus dem Kursunterschied zum letzten Samstag berechnet, aber ohne "
           "Vorzeichen. Ein gefallener Kurs senkt die Rate nicht.\n"
           "BEHEBUNG: Ein Kurs unter dem Vorwochenwert senkt die Rate (Bereich 8 bis 28).",
           "ORIGINAL: The dividend rate comes from the price change since last Saturday, computed without a sign. A "
           "falling price does not lower the rate.\n"
           "FIX: A price below last week's lowers the rate (range 8 to 28)."},
    Detail{"fix.economy.leap_day_loans",
           "ORIGINAL: Ein Kredit, der am 29. Februar fällig ist, wird in Jahren ohne diesen Tag nie angemahnt oder "
           "zurückgezahlt.\n"
           "BEHEBUNG: Er wird am 28. Februar angemahnt und zurückgezahlt.",
           "ORIGINAL: A loan due on 29 February is never reminded or repaid in a year without that day.\n"
           "FIX: It is reminded and repaid on 28 February."},
    Detail{"fix.economy.keep_tax_on_load",
           "ORIGINAL: Beim Laden im Juni wird die fällige Steuer gelöscht, und das Spiel springt zur nächsten vollen "
           "Stunde, ohne deren Aufgaben auszuführen. Ein Spielstand vom 1. Juni vor 9 Uhr zahlt die Steuer dann nicht "
           "mehr.\n"
           "BEHEBUNG: Sie wird nur außerhalb von April bis Juni gelöscht; landet das Laden auf 1. Juni 9 Uhr, wird sie "
           "sofort gezahlt.",
           "ORIGINAL: Loading a game in June clears the tax due, and the game jumps to the next full hour without "
           "running its jobs. A save from 1 June before 9:00 then never pays the tax.\n"
           "FIX: The tax due is cleared only outside April to June; a load that lands on 1 June 9:00 pays it at once."},
    Detail{"fix.economy.no_milestone_marker",
           "ORIGINAL: Unbezahlte Steuern oder Kreditraten setzen eine Markierung (0x10 / 0x11), die die Stufe der "
           "Kassen-Meilensteine stört.\n"
           "BEHEBUNG: Die Stufe bleibt unberührt.",
           "ORIGINAL: Unpaid tax or loan repayments set a marker (0x10 / 0x11) that disturbs the cash milestone "
           "level.\n"
           "FIX: The milestone level is left alone."},
    Detail{"fix.economy.vehicle_value_sell_mode",
           "ORIGINAL: Die monatliche Fahrzeugbewertung wird mit 6/10 multipliziert, wenn der Zugdialog im "
           "Verkaufsmodus steht.\n"
           "BEHEBUNG: Der Dialogmodus wird ignoriert.",
           "ORIGINAL: The monthly vehicle valuation is multiplied by 6/10 while the train dialog is in sell mode.\n"
           "FIX: The dialog mode is ignored."},
    Detail{"fix.economy.report_after_load",
           "ORIGINAL: Wird nach dem Programmstart zuerst ein Spielstand geladen, fällt der Jahresbericht am 1. April "
           "aus, bis einmal ein neues Spiel begonnen wurde.\n"
           "BEHEBUNG: Auch ein so geladenes Spiel bekommt seinen Jahresbericht.",
           "ORIGINAL: When a saved game is loaded first after the program start, the 1 April annual report does not "
           "come until a new game has been started once.\n"
           "FIX: A game loaded like this gets its annual report too."},
    Detail{"fix.land.valuation_xy",
           "ORIGINAL: Die Grundstücksbewertung bewertet eine gezählte Zelle mit vertauschter Zeile und Spalte.\n"
           "BEHEBUNG: Der Preis kommt aus der Zelle selbst.",
           "ORIGINAL: The land valuation prices a counted cell with its row and column swapped.\n"
           "FIX: The price comes from the cell itself."},
    Detail{"fix.land.last_row",
           "ORIGINAL: Die Grundstücksbewertung überspringt die letzte Kartenzeile (127).\n"
           "BEHEBUNG: Auch Zeile 127 wird bewertet.",
           "ORIGINAL: The land valuation skips the last map row (127).\n"
           "FIX: Row 127 is valued too."},
    Detail{"fix.transport.station_track_field",
           "ORIGINAL: Der Halte-Test eines Bahnhofs liest bei manchen Zellen die falschen Bits des Gleisfeldes.\n"
           "BEHEBUNG: Er liest das 2-Bit-Feld jeder Zelle.",
           "ORIGINAL: The stop test of a station reads the wrong bits of the track field in some cells.\n"
           "FIX: It reads the 2-bit field of each cell."},
    Detail{"fix.transport.schedule_12_13",
           "ORIGINAL: Die Fahrplaneinträge 12 und 13 verhalten sich anders als der Standardeintrag 14 (eine Stunde "
           "Halt).\n"
           "BEHEBUNG: Sie halten eine Stunde wie Eintrag 14.",
           "ORIGINAL: Schedule entries 12 and 13 behave differently from the default entry 14 (stop one hour).\n"
           "FIX: They stop one hour like entry 14."},
    Detail{"fix.transport.station_revenue_stat",
           "ORIGINAL: Bahnhöfe tragen den Betrag R statt R/4 in ihre Ertragsstatistik ein, also das Vierfache des "
           "gebuchten Einkommens.\n"
           "BEHEBUNG: Es wird das gebuchte Einkommen (R/4) eingetragen.",
           "ORIGINAL: Train stations add R instead of R/4 to their revenue statistic, four times the booked "
           "income.\n"
           "FIX: The booked income (R/4) is added."},
    Detail{"fix.transport.boarding_cost_category",
           "ORIGINAL: Busse buchen ihre Einstiegskosten unter der falschen Ausgabenart.\n"
           "BEHEBUNG: Die Kosten zählen als Busausgabe (Art 1).",
           "ORIGINAL: Buses book their boarding cost under the wrong expense category.\n"
           "FIX: The cost counts as bus expense (category 1)."},
    Detail{"fix.transport.freight_income",
           "ORIGINAL: Die Frachteinnahmen nutzen zwei 16-Bit-Produkte, die bei großen Werten überlaufen und zu wenig "
           "Geld ergeben.\n"
           "BEHEBUNG: Die Rechnung läuft ohne diese Überläufe.",
           "ORIGINAL: Freight income uses two 16-bit products that overflow for large values and pay too little.\n"
           "FIX: The sum is computed without these overflows."},
    Detail{"fix.transport.no_self_block",
           "ORIGINAL: Ein fahrendes Fahrzeug kann von den eigenen Wagen blockiert werden.\n"
           "BEHEBUNG: Eigene Wagen blockieren nicht.",
           "ORIGINAL: A moving vehicle can be blocked by its own cars.\n"
           "FIX: A vehicle is never blocked by its own cars."},
    Detail{"fix.transport.bus_sale",
           "ORIGINAL: Zum Verkauf eines Busses muss Geld in der Kasse sein.\n"
           "BEHEBUNG: Der Verkauf braucht keine Kasse.",
           "ORIGINAL: Selling a bus needs cash in the till.\n"
           "FIX: Selling a bus needs no cash."},
    Detail{"fix.transport.removal_fee",
           "ORIGINAL: Beim Entfernen eines Fahrzeugs wird die Gebühr des gewählten Fahrzeugs berechnet, teils "
           "doppelt.\n"
           "BEHEBUNG: Es zählt einmal die Gebühr des entfernten Fahrzeugs.",
           "ORIGINAL: Removing a vehicle charges the fee of the selected vehicle, sometimes twice.\n"
           "FIX: The placement fee of the removed vehicle is charged once."},
    Detail{"fix.transport.bus_on_monorail",
           "ORIGINAL: Busse lassen sich auf Monorail-Gleisen aufstellen.\n"
           "BEHEBUNG: Busse gehen nur auf Straßenteile.",
           "ORIGINAL: Buses can be placed on monorail track.\n"
           "FIX: Buses can be placed on road pieces only."},
    Detail{"fix.transport.reversal_sprites",
           "ORIGINAL: Beim Wenden werden die Bilder der Wagen anders berechnet als bei einer Fahrt. Maske und "
           "Hangkorrektur fehlen, am Hang erscheinen falsche Bilder.\n"
           "BEHEBUNG: Das Wenden rechnet wie eine Fahrt.",
           "ORIGINAL: On a reversal the car pictures are computed differently from a move. The level mask and slope "
           "fix-up are missing, so slopes show wrong pictures.\n"
           "FIX: A reversal computes the pictures like a move."},
    Detail{"fix.transport.station_stat_cap",
           "ORIGINAL: Die Bahnhofsstatistik kann über 32.767 hinauslaufen oder schleichend weiterzählen.\n"
           "BEHEBUNG: Sie hält bei 30.000 an.",
           "ORIGINAL: The station statistics can run past 32,767 or creep on.\n"
           "FIX: They stop at 30,000."},
    Detail{"fix.transport.signed_demand",
           "ORIGINAL: Eine negative Nachfrage wird wie eine große Zahl behandelt (Halbierung bei Bussen, "
           "Portalgrenzen) und lässt falsch zusteigen.\n"
           "BEHEBUNG: Bei negativer Nachfrage steigt niemand zu.",
           "ORIGINAL: A negative demand is treated like a large number (bus halving, portal caps), so boarding goes "
           "wrong.\n"
           "FIX: A negative demand boards nobody."},
    Detail{"fix.construction.drag_price_overflow",
           "ORIGINAL: Der Preis beim Ziehen von Gleisen rechnet in 16 Bit. Bei sehr langen Strecken läuft er über und "
           "wird zu niedrig.\n"
           "BEHEBUNG: Die Schritte werden in 32 Bit multipliziert.",
           "ORIGINAL: The track drag price is computed in 16 bits. On very long drags it wraps and comes out too "
           "low.\n"
           "FIX: The steps are multiplied in 32 bits."},
    Detail{"fix.construction.slope_price",
           "ORIGINAL: Das Hangwerkzeug prüft nur ein Viertel des Preises gegen die Kasse.\n"
           "BEHEBUNG: Der volle Preis wird geprüft.",
           "ORIGINAL: The slope tool tests only a quarter of the price against your cash.\n"
           "FIX: The full price is tested."},
    Detail{"fix.construction.station_price",
           "ORIGINAL: Das Bahnhofs- und Haltestellenwerkzeug prüft nur einen Teil des Preises und erstattet nichts, "
           "wenn der Eintrag nicht angelegt werden kann.\n"
           "BEHEBUNG: Der volle Preis wird geprüft und bei einem Fehler erstattet.",
           "ORIGINAL: The station and bus-stop tool tests only part of the price and refunds nothing when the record "
           "cannot be created.\n"
           "FIX: The full price is tested and refunded on failure."},
    Detail{"fix.construction.super_project_cost",
           "ORIGINAL: HGV und Schwebebahn rechnen ihre Kostenzeilen und die Summe in 16 Bit. Ist die Summe größer als "
           "32.767, wird der Gesamtpreis negativ, und ANNEHMEN zahlt Geld in die Kasse statt es abzubuchen (z. B. "
           "685,6 Mio. DM auf einer langen Strecke in Berlin).\n"
           "BEHEBUNG: Zeilen und Summe werden ohne Überlauf gerechnet; ANNEHMEN bucht den echten Preis ab.",
           "ORIGINAL: HGV and Schwebebahn compute their cost lines and the total in 16 bits. When the sum passes "
           "32,767 the total turns negative and ACCEPT credits you money instead of charging it (e.g. 685.6 million "
           "DM on a long line in Berlin).\n"
           "FIX: The lines and the sum are computed without the wrap; ACCEPT charges the real price."},
    Detail{"fix.city.growth_period",
           "ORIGINAL: Der Wachstumsplatz-Index läuft von 0 bis 100. Platz 100 ist leer, ein Schritt von 101 verfällt.\n"
           "BEHEBUNG: Der Index läuft von 0 bis 99.",
           "ORIGINAL: The growth site index runs 0 to 100. Slot 100 is idle, so one step in 101 is wasted.\n"
           "FIX: The index runs 0 to 99."},
    Detail{"fix.city.jitter_range_check",
           "ORIGINAL: Ein Wachstumskandidat, den die Zufallsverschiebung vom Kartenrand hinausschiebt, wird nicht "
           "abgelehnt.\n"
           "BEHEBUNG: Solche Kandidaten werden abgelehnt.",
           "ORIGINAL: A growth candidate pushed off the map by the random offset is not rejected.\n"
           "FIX: Such candidates are rejected."},
    Detail{"fix.city.all_building_types",
           "ORIGINAL: Das Wachstum zieht nie Typeintrag 7, nie die Geschäftshäuser 0xF8 und nie die +2-Varianten.\n"
           "BEHEBUNG: Alle diese Gebäude können entstehen.",
           "ORIGINAL: Growth never draws type entry 7, the 0xF8 business buildings or the +2 variants.\n"
           "FIX: All of these buildings can appear."},
    Detail{"fix.city.material_check",
           "ORIGINAL: Die Materialprüfung des Wachstums fragt nur nach einer Einheit statt nach den vollen Kosten.\n"
           "BEHEBUNG: Es werden die vollen Kosten verlangt.",
           "ORIGINAL: The growth material test asks for 1 unit instead of the full cost.\n"
           "FIX: The full cost is required."},
    Detail{"fix.city.growth_view_independent",
           "ORIGINAL: Die Platzprüfung des Stadtwachstums hängt von der Ansicht des Kartenfensters ab.\n"
           "BEHEBUNG: Die Ansicht spielt keine Rolle.",
           "ORIGINAL: The clearance test of town growth depends on the view mode of the map window.\n"
           "FIX: The view mode is ignored."},
    Detail{"fix.city.stats_start_at_zero",
           "ORIGINAL: Die stündlichen Summen für Stadtgröße und Einwohner beginnen nicht bei 0, anders als beim "
           "Laden.\n"
           "BEHEBUNG: Sie beginnen bei 0.",
           "ORIGINAL: The hourly city size and population sums do not start at 0, unlike the sums made at load.\n"
           "FIX: They start at 0."},
    Detail{"fix.market.stock_base_prices",
           "ORIGINAL: Die Basiskurse der Aktien stammen aus Zeiger- und Palettenwörtern statt aus der Datei BASE.DAT.\n"
           "BEHEBUNG: Sie werden aus BASE.DAT gelesen.",
           "ORIGINAL: The stock base prices come from pointer and palette words instead of the file BASE.DAT.\n"
           "FIX: They are read from BASE.DAT."},
    Detail{"fix.market.percent_overflow",
           "ORIGINAL: Die täglichen Kursprozente werden in 16 Bit multipliziert und laufen über.\n"
           "BEHEBUNG: Das Produkt hat 32 Bit, der Wert ist bei 65.535 gedeckelt. Die wöchentlichen Handelsmengen "
           "bleiben wie im Original (siehe Spieltweak Volle Aktienmengen).",
           "ORIGINAL: The daily stock price percentages are multiplied in 16 bits and overflow.\n"
           "FIX: The product has 32 bits, capped at 65,535. The weekly volumes stay as in the original (see the "
           "tweak Full share volumes)."},
    Detail{"fix.market.takeover_check",
           "ORIGINAL: Die wöchentliche Übernahmeprüfung entfällt, wenn das A-IV-Volumen 0 ist.\n"
           "BEHEBUNG: Sie läuft auch dann.",
           "ORIGINAL: The weekly takeover check is skipped when the A-IV volume is 0.\n"
           "FIX: It runs in that case too."},
    Detail{"fix.market.takeover_warning",
           "ORIGINAL: Die Schwelle der Übernahmewarnung (Hälfte minus 2.405) läuft über, wenn weniger als 4.810 "
           "Aktien existieren.\n"
           "BEHEBUNG: Die Schwelle läuft nicht über.",
           "ORIGINAL: The takeover warning threshold (half minus 2,405) wraps when fewer than 4,810 shares exist.\n"
           "FIX: The threshold does not wrap."},
    Detail{"fix.market.sell_fee",
           "ORIGINAL: Beim Aktienverkauf werden 35 % statt der erhobenen 1 % Gebühr als Ausgabe gebucht.\n"
           "BEHEBUNG: Es wird die tatsächliche Gebühr von 1 % gebucht.",
           "ORIGINAL: A share sale books 35 % as expense, not the 1 % fee it charges.\n"
           "FIX: The 1 % fee is booked."},
    Detail{"fix.news.price_op_overflow",
           "ORIGINAL: Die Kursänderungen von A IV durch Nachrichten rechnen in 16 Bit und laufen über.\n"
           "BEHEBUNG: Das Produkt hat 32 Bit, der Wert ist bei 65.535 gedeckelt.",
           "ORIGINAL: The A-IV price changes of news events are computed in 16 bits and overflow.\n"
           "FIX: The product has 32 bits, capped at 65,535."},
    Detail{"fix.news.keep_scenario",
           "ORIGINAL: Nachricht 0x40 erhöht 81 Gebäudepreise und überschreibt dabei die Szenarionummer dahinter.\n"
           "BEHEBUNG: Nur die 81 Preise ändern sich.",
           "ORIGINAL: News 0x40 raises 81 building prices and also overwrites the scenario number after them.\n"
           "FIX: Only the 81 prices change."},
    Detail{"fix.news.group_counter_floor",
           "ORIGINAL: Der Zähler einer Nachrichtengruppe kann unter 0 fallen und sperrt Gruppe 1 bis zum nächsten "
           "Zurücksetzen.\n"
           "BEHEBUNG: Der Zähler bleibt bei 0 stehen.",
           "ORIGINAL: The counter of a news group can drop below 0 and blocks group 1 until the next reset.\n"
           "FIX: The counter stops at 0."},
    Detail{"fix.news.summer_mask",
           "ORIGINAL: Die Jahreszeitenmaske wird mit Vorzeichenerweiterung verglichen. Sommer-Nachrichten kommen nie.\n"
           "BEHEBUNG: Der Vergleich ist ohne Vorzeichen, Sommer-Nachrichten erscheinen.",
           "ORIGINAL: The season mask is compared with sign extension, so summer news never fires.\n"
           "FIX: The comparison is unsigned and summer news can fire."},
    Detail{"fix.news.pick_any_candidate",
           "ORIGINAL: Die Zufallsauswahl erreicht nicht alle Kandidaten und löst stattdessen manchmal Eintrag 0 aus.\n"
           "BEHEBUNG: Alle Kandidaten sind wählbar, Eintrag 0 kommt nie.",
           "ORIGINAL: The random pick does not reach every candidate and sometimes fires pool record 0 instead.\n"
           "FIX: Every candidate can be picked and record 0 never fires."},
    Detail{"fix.news.cooldown_replace",
           "ORIGINAL: Die Pause eines ausgelösten Nachrichteneintrags wird zu einer laufenden Pause hinzugeodert und "
           "wird so falsch.\n"
           "BEHEBUNG: Die Pause wird neu gesetzt.",
           "ORIGINAL: The cooldown of a fired news record is ORed into a running one and comes out wrong.\n"
           "FIX: The cooldown is set anew."},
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
           "TWEAK: On day 1 of every month at 0:00 a fixed amount is added to the cash. It is no income booking and "
           "is not taxed."},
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
           "Das Startkapital in DM. Tippen Sie Ziffern ein, die Rückschritt-Taste löscht; Eingabe übernimmt, Esc "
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
    Detail{"tweak.real_time_rng",
           "ORIGINAL: Zufallszahlen folgen einer Uhr, die mit dem Spiel läuft. Gleiche Eingaben ergeben denselben "
           "Ablauf.\n"
           "ÄNDERUNG: Zufallszahlen nutzen zusätzlich die echte Uhr des Rechners. Spiele sind nicht reproduzierbar.",
           "ORIGINAL: Random numbers follow a clock that runs with the game, so equal input gives the same run.\n"
           "TWEAK: Random numbers use the real-time clock term (BIOS clock). Runs are not reproducible."},
    Detail{"tweak.full_share_volume",
           "ORIGINAL: Die wöchentlichen Handelsmengen laufen in 16 Bit über: Von den 18.500 A-IV-Aktien kommen nur "
           "84 bis 639 pro Woche frei, bei anderen Firmen oft weniger als die 4 bis 9 %.\n"
           "ÄNDERUNG: Jede Woche kommen 4 bis 9 % der Aktien frei. In schlechten Phasen kauft der fremde Investor "
           "dann etwa dreimal so viele A-IV-Aktien.\n"
           "WICHTIG: Kaufen Sie mit diesem Tweak regelmäßig A-IV-Aktien, sonst droht eine feindliche Übernahme.",
           "ORIGINAL: The weekly share volumes overflow in 16 bits: of the 18,500 A-IV shares only 84 to 639 are "
           "released per week, and other companies often release less than 4 to 9 %.\n"
           "TWEAK: Every week 4 to 9 % of the shares are released. In a slump the outside investor then buys about "
           "three times as many A-IV shares.\n"
           "IMPORTANT: With this tweak, buy A-IV shares regularly, otherwise a hostile takeover threatens."},
    Detail{"tweak.unlimited_catalogue",
           "ORIGINAL: Eine Karte kennt höchstens 511 verschiedene Zellstapel. Ist der Katalog fast voll, lehnt das "
           "Spiel weitere Bauten ab.\n"
           "ÄNDERUNG: Der Katalog wächst nach Bedarf. Karten und Spielstände mit mehr als 511 Stapeln sind nur für "
           "das Remake: das Original zeigt den Platz als leer.",
           "ORIGINAL: A map holds at most 511 different cell stacks. When the catalogue is nearly full, the game "
           "refuses further building.\n"
           "TWEAK: The catalogue grows as needed. Maps and saves with more than 511 stacks are remake-only: the "
           "original shows the slot as empty."},
    Detail{"tweak.higher_cash_cap",
           "ORIGINAL: Die Kasse hält höchstens 20 Mrd. DM, mehr verfällt.\n"
           "ÄNDERUNG: Die Grenze liegt bei 21.474.836.470 DM, dem größten Wert, den der Spielstand speichert. "
           "Geldbeträge laufen nie über, sie bleiben an der Grenze stehen.",
           "ORIGINAL: The cash holds at most 20 bn DM; anything above is lost. Without the win by cash this limit "
           "can be reached.\n"
           "TWEAK: The limit is 21,474,836,470 DM, the largest value the save can hold, still 14 digits with commas. "
           "Money never wraps around then; it stops at the limit."},
    Detail{"tweak.cash_64bit",
           "ORIGINAL: Die Kasse hält höchstens 20 Mrd. DM, mehr verfällt.\n"
           "ÄNDERUNG: Die Kasse reicht bis 9.999.999.999.999.990 DM. Der Spielstand behält den vollen Betrag in "
           "OPENA4.JSON; AV.DAT bekommt höchstens 21.474.836.470 DM, damit das Original ihn weiter lesen kann. Passt "
           "ein Betrag nicht in sein Feld, steht er abgekürzt da: 12,345 MRD oder 1,234 BIO. Geldbeträge laufen nie "
           "über, sie bleiben an der Grenze stehen.",
           "ORIGINAL: The cash holds at most 20 bn DM; anything above is lost.\n"
           "TWEAK: The cash goes up to 9,999,999,999,999,990 DM. The save keeps the full amount in OPENA4.JSON; AV.DAT "
           "gets at most 21,474,836,470 DM, so the original can still read it. An amount that does not fit its field "
           "is shown abbreviated: 12,345 BN or 1,234 TN. Money never wraps around; it stops at the limit."},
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
           "ÄNDERUNG: Die Rampe öffnet dieses Ende. Die Endstücke kosten wie beim Ziehen.",
           "ORIGINAL: A slope next to a road or track end that has no side toward it stays unconnected.\n"
           "TWEAK: The slope opens that end. The end pieces cost as when dragged."},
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
    Detail{"tweak.player_portals.amount",
           "Fester Teil der einmaligen Gebühr für ein eigenes Portal (Standard 5 Mio. DM).",
           "Fixed part of the one-time fee for an own portal (default 5 million DM)."},
    Detail{"tweak.player_portals.class.amount",
           "Zuschlag je Stadtgrößenstufe 0 bis 4 (Standard 2,5 Mio. DM): eine große Stadt schickt mehr Fahrgäste "
           "durch ein Portal.",
           "Surcharge per city size class 0 to 4 (default 2.5 million DM): a big city sends more passengers "
           "through a portal."},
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
        for (const std::string_view id :
             {kExtraAutoConnect, kExtraStationRails, kExtraProjectMap, kExtraBuildOver, kExtraSpBuildOver}) {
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

# Glossary German <-> English (in-game names and UI terms)

Pairs of names exactly as the game shows them, German CD edition (`de-cd`) against the English floppy edition
(`en-floppy-v1122`). **The English website uses the English column.** Own work, short labels only (no text dumps).

## How the pairs were made

- **Window labels** come from the layout scripts `A4.FMT` (German) and `a4.fmt` (English). Both have the same 96
  windows and record grammar, so a label is paired with the label at the same record position of the same window
  (window numbers as in the window list of `docs/spec/ui.md` 8.1). Where record counts differ (windows 34, 39, 79, 82)
  the labels are paired by their order in the window and the source says so.
- **Lists, status words and vehicle classes** come from string tables in the game EXEs (`_.EXE`) that have the same
  length and order in both editions, paired by index.
- **Speaker titles** come from `PNAME.TXT` / `pname.txt`, paired by record number.
- Confidence: `verified` = same slot, same meaning. `positional` = same slot in a parallel table, but the English
  wording does not translate the German one literally (the note says how); use the English text, do not infer more.
- The game draws upper case only. The files store umlauts as the letters `f g h` (Ae Oe Ue); this page shows the
  real umlauts. Abbreviations and typos are the game's own (for example `BAHNOF`, `HALTESTALLE`, `ZULET`,
  `RESTARAUNT`, `INKEEPER`).
- Not covered: the System menu items and the bottom-bar buttons are drawn into pictures (`MENUSYS2.256` and others), so
  their wording is not in any text file; the window titles above (Neues Spiel / New Game, Spiel laden / Load,
  Spiel sichern / Save, Spielinfo / Information, Spieltakt / Speed, Beenden / Quit) are the verified names. News and dialogue sentences (`DIAL*.TXT`) are not
  listed; see `docs/spec/formats/texts.md`.

## Terms for the website (quick answers)

| German | English | Where |
|---|---|---|
| BAULAND | BUY LAND | land tool window (`A4.FMT` 49) |
| KAUF / VERK | BUY / SELL | land tool, vehicle markets, Filialen, Börse |
| EIGEN / OFFEN / HÜGEL / AGRAR | YOURS / OPEN / HILL / FARM | land tool counters (window 49) |
| STRAS/SCHI, FREILAND, GEBIRGE, AGRAR | ROAD/TRACK, OPEN SPACE, MOUNTAINS, FARMING | terrain classes in the land lists (EXE table) |
| GRUNDTARIF | BASIC FARE | train and bus purchase windows (32, 37) |
| GESCHÄTZ. WERT | ASSESSED VALUE | Filialen detail window (78) |
| VERGR / VERKL | EXPAND / REDUCE | station window (86) |
| EINRICHTEN | PLACE | placement buttons of the train, bus, bus stop and station tools (31, 33, 36, 38) |
| ANORDNUNG | no such string in either edition (probably the manual's word for the placement tool; the in-game name is EINRICHTEN / PLACE) | |


## System menu and Spielinfo

| German (game) | English (game) | Context | Source |
|---|---|---|---|
| NEUES SPIEL | NEW GAME | System menu > Neues Spiel (new game) window | A4.FMT / a4.fmt window 0, same record position |
| SPIEL LADEN | LOAD | System menu > Spiel laden window | A4.FMT / a4.fmt window 1, same record position |
| SPIEL SICHERN | SAVE | System menu > Spiel sichern window | A4.FMT / a4.fmt window 2, same record position |
| INFORMATION | INFORMATION | System menu > Spielinfo window | A4.FMT / a4.fmt window 5, same record position |
| GESAMTPLAN | FULL MAP | System menu > Spielinfo window; Spielinfo > overview map | A4.FMT / a4.fmt window 5, same record position |
| LINIEN | RAIL LINES | System menu > Spielinfo window; Spielinfo > line map | A4.FMT / a4.fmt window 5, same record position |
| FAHRPLÄNE | SCHEDULE | System menu > Spielinfo window | A4.FMT / a4.fmt window 5, same record position |
| MASSSTAB | SHOW | Spielinfo > overview map | A4.FMT / a4.fmt window 6, same record position; **positional: meanings differ (scale vs show)** |
| ANZEIGE | DISPLAY | Spielinfo > line map | A4.FMT / a4.fmt window 7, same record position |
| ZÜGE | TRAINS | Spielinfo > line map | A4.FMT / a4.fmt window 7, same record position |
| BUSSE | BUSES | Spielinfo > line map | A4.FMT / a4.fmt window 7, same record position |
| BMP-ABZUG | BMP OUT | Spielinfo > line map; Spielinfo > schedule diagram | A4.FMT / a4.fmt window 7, same record position |
| DIAGRAMM | DIAGRAM | Spielinfo > schedule diagram | A4.FMT / a4.fmt window 8, same record position |
| ZUGTYP | VEHICLE TYPE | Spielinfo > schedule diagram | A4.FMT / a4.fmt window 8, same record position |
| KURSBUCH | STATION GUIDE | Spielinfo > schedule diagram | A4.FMT / a4.fmt window 8, same record position |
| STADT | CITY NAME | Spielinfo > name bar | A4.FMT / a4.fmt window 9, same record position |
| BAHN-NAME | R-R NAME | Spielinfo > name bar | A4.FMT / a4.fmt window 9, same record position |
| GESCHWINDIGKEIT | SPEED | System menu > Spieltakt window | A4.FMT / a4.fmt window 10, same record position |
| LANGSAM | SLOW | System menu > Spieltakt window | A4.FMT / a4.fmt window 10, same record position |
| SCHNELL | FAST | System menu > Spieltakt window | A4.FMT / a4.fmt window 10, same record position |
| PROGRAMMIERUNG PAUSE | INTERRUPT TIMER | System menu > Pause programmieren window | A4.FMT / a4.fmt window 11, same record position |
| PAUSENSCHALTUNG | GAME PAUSE TIMER | System menu > Pause programmieren window | A4.FMT / a4.fmt window 11, same record position |
| AUS | OFF | System menu > Pause programmieren window; System menu > Optionen window | A4.FMT / a4.fmt window 11, same record position |
| EIN | ON | System menu > Pause programmieren window; System menu > Optionen window | A4.FMT / a4.fmt window 11, same record position |
| BEENDEN | QUIT | System menu > Beenden window | A4.FMT / a4.fmt window 13, same record position |
| <OK> | <OK> | System menu > Beenden window | A4.FMT / a4.fmt window 13, same record position |
| ZEITGEBER-PAUSE AKTIVIERT; MIT MAUSKLICK WEITER | MID-STOP TIMER ENGAGED; CLICK MOUSE TO CONTINUE | timer-pause banner | A4.FMT / a4.fmt window 15, same record position |
| EDIT | EDIT | on-screen keyboard | A4.FMT / a4.fmt window 19, same record position |
| ANZEIGE | DISPLAY SET | right panel display window | A4.FMT / a4.fmt window 20, same record position |
| NORMAL | NORMAL | right panel display window | A4.FMT / a4.fmt window 20, same record position |
| BREIT | WIDE | right panel display window | A4.FMT / a4.fmt window 20, same record position |
| ZWEI ANSICHTEN: NORMAL UND BREIT | TWO VIEWS: STANDARD AND WIDE | right panel display window | A4.FMT / a4.fmt window 20, same record position |
| ZWEI PERSPEKTIVEN | TWO PERSPECTIVES | right panel display window | A4.FMT / a4.fmt window 21, same record position |
| FAHRPLAN | DEPARTURE TIME | schedule departure-time chooser | A4.FMT / a4.fmt window 23, same record position |
| NACHRICHT | MESSAGE | message window; System menu > Optionen window | A4.FMT / a4.fmt window 24, same record position |
| SCHNELLGANG (KEINE KOMMANDOS) | HIGH-SPEED MODE (NO COMMANDS POSSIBLE) | fast-forward banner | A4.FMT / a4.fmt window 27, same record position |
| SPEZIAL | SPECIAL | schedule window, special months | A4.FMT / a4.fmt window 28, same record position |
| FÄHRT | GO | schedule window, special months | A4.FMT / a4.fmt window 28, same record position; **positional: German "runs", English "go"** |
| NICHT | PAUSE | schedule window, special months | A4.FMT / a4.fmt window 28, same record position; **positional: German "not", English "pause"** |
| NAME | NAME | BMP export name window | A4.FMT / a4.fmt window 29, same record position |
| BESTÄT | CONFIRM | BMP export name window | A4.FMT / a4.fmt window 29, same record position |
| ABBRECH | CANCEL | BMP export name window | A4.FMT / a4.fmt window 29, same record position |
| SICHER? | ARE YOU SURE ? | BMP export name window | A4.FMT / a4.fmt window 29, same record position |
| .BMP FILE WRITE ERROR! | .BMP FILE WRITE ERROR! | BMP error banner | A4.FMT / a4.fmt window 92, same record position |
| ZEITANZEIGE | TIME DISPLAY | System menu > Optionen window | A4.FMT / a4.fmt window 93, same record position |
| 12 ST. | AM / PM | System menu > Optionen window | A4.FMT / a4.fmt window 93, same record position |
| 24 ST. | 24 HOURS | System menu > Optionen window | A4.FMT / a4.fmt window 93, same record position |
| MUSIK | MUSIC | System menu > Optionen window | A4.FMT / a4.fmt window 93, same record position |
| RASTER | MESH | System menu > Optionen window | A4.FMT / a4.fmt window 93, same record position |
| SYMBOLLEISTE | QUICK MENU | System menu > Optionen window | A4.FMT / a4.fmt window 93, same record position |
| TAG/NACHT | DAY & NIGHT | System menu > Optionen window | A4.FMT / a4.fmt window 93, same record position |

## Other windows

| German (game) | English (game) | Context | Source |
|---|---|---|---|
| ZU HOHE STEUERSCHULDEN; SPIEL ZU ENDE | YOU CANNOT PAY YOUR TAXES; GAME OVER | game-over banner (unused) | A4.FMT / a4.fmt window 16, same record position |
| SCHULDEN ZU HOCH; SPIEL ZU ENDE | YOU CANNOT REPAY YOUR DEBTS; GAME OVER | game-over banner (unused) | A4.FMT / a4.fmt window 17, same record position |
| SIE SIND ZAHLUNGSUNFÄHIG; SPIEL ZU ENDE | YOU HAVE BECOME INSOLVENT; GAME OVER | game-over banner (unused) | A4.FMT / a4.fmt window 18, same record position |
| BRAVO | CONGRATULATIONS | milestone banner (unused) | A4.FMT / a4.fmt window 89, same record position |
| SIE HABEN EIN KAPITAL VON ÜBER | YOUR FUNDS EXCEED | milestone banner (unused) | A4.FMT / a4.fmt window 89, same record position |
| EINER MILLIARDE | ONE BILLION MONIES | milestone banner (unused) | A4.FMT / a4.fmt window 89, same record position |

## Tool windows

| German (game) | English (game) | Context | Source |
|---|---|---|---|
| VERLEGEN | LAY | track tool window; road tool window | A4.FMT / a4.fmt window 30, same record position |
| ENTFERNEN | REMOVE | track tool window; train placement tool window; station tool window; road tool window; bus placement tool window; bus stop tool window; factory tool window; amusement tool window; hotel tool window; shop tool window; leisure tool window; park tool window; landmark tool window; housing tool window; office tool window; tunnel tool window; bridge tool window; airport tool window; seaport tool window; monorail tool window | A4.FMT / a4.fmt window 30, same record position |
| GLEIS | TRACKS | track tool window | A4.FMT / a4.fmt window 30, same record position |
| INVENTAR | INVENTORY | train placement tool window | A4.FMT / a4.fmt window 31, same record position |
| EINRICHTEN | PLACE | train placement tool window; station tool window; bus placement tool window; bus stop tool window | A4.FMT / a4.fmt window 31, same record position |
| ZUGAUSWAHL | ROLLING STOCK MARKET | train purchase window | A4.FMT / a4.fmt window 32, same record position |
| KAUF | BUY | train purchase window; bus purchase window; land tool window (BAULAND) | A4.FMT / a4.fmt window 32, same record position |
| VERK | SELL | train purchase window; bus purchase window; land tool window (BAULAND) | A4.FMT / a4.fmt window 32, same record position |
| WAGENANZAHL | # OF CARS | train purchase window | A4.FMT / a4.fmt window 32, same record position |
| TECHNISCHE ANGABEN | ROLLING STOCK MARKET SHEET | train purchase window; bus purchase window | A4.FMT / a4.fmt window 32, same record position |
| KAPAZITÄT: | CAPACITY: | train purchase window; bus purchase window | A4.FMT / a4.fmt window 32, same record position |
| GRUNDTARIF: | BASIC FARE: | train purchase window; bus purchase window | A4.FMT / a4.fmt window 32, same record position |
| BAHNHOF | STATION | station tool window | A4.FMT / a4.fmt window 33, same record position |
| FAHRBAHN | ROADWAY | road tool window | A4.FMT / a4.fmt window 35, same record position |
| FAHRZEUGE | VEHICLE | bus placement tool window | A4.FMT / a4.fmt window 36, same record position |
| BUSAUSWAHL | BUS | bus purchase window | A4.FMT / a4.fmt window 37, same record position |
| HALTESTELLE | BUS STOP | bus stop tool window | A4.FMT / a4.fmt window 38, same record position |
| BAUEN | BUILD | factory tool window; amusement tool window; hotel tool window; shop tool window; leisure tool window; park tool window; landmark tool window; housing tool window; office tool window; tunnel tool window; bridge tool window; airport tool window; seaport tool window; monorail tool window | A4.FMT / a4.fmt window 40, same record position |
| FABRIK | FACTORY | factory tool window | A4.FMT / a4.fmt window 40, same record position |
| VERGNÜGUNG | AMUSEMENT | amusement tool window | A4.FMT / a4.fmt window 41, same record position |
| STADION | STADIUM | amusement tool window | A4.FMT / a4.fmt window 41, same record position |
| AQUARIUM | AQUARIUM | amusement tool window | A4.FMT / a4.fmt window 41, same record position |
| HOTEL | HOTEL | hotel tool window | A4.FMT / a4.fmt window 42, same record position |
| PENSION | BED&BR. | hotel tool window | A4.FMT / a4.fmt window 42, same record position |
| MOTEL | MOTEL | hotel tool window | A4.FMT / a4.fmt window 42, same record position |
| KAUFHAUS | STORES | shop tool window | A4.FMT / a4.fmt window 43, same record position |
| RESTAURANT | RESTAURANT | shop tool window | A4.FMT / a4.fmt window 43, same record position |
| GOLFCLUB | GOLF CLUB | leisure tool window | A4.FMT / a4.fmt window 44, same record position |
| SKIORT | SKI RESORT | leisure tool window | A4.FMT / a4.fmt window 44, same record position |
| JACHTHAFEN | MARINA | leisure tool window | A4.FMT / a4.fmt window 44, same record position |
| STADTPARK | CITY PARK | park tool window | A4.FMT / a4.fmt window 45, same record position |
| WALD | WOODS | park tool window | A4.FMT / a4.fmt window 45, same record position |
| KIRCH/SCHUL | CHUR./SCHO. | park tool window | A4.FMT / a4.fmt window 45, same record position |
| WAHRZEICHEN | MONUMENTS | landmark tool window | A4.FMT / a4.fmt window 46, same record position |
| MESSEHALLE | EXHIBIT HALL | landmark tool window | A4.FMT / a4.fmt window 46, same record position |
| WOHNUNGEN | APARTMENTS | housing tool window | A4.FMT / a4.fmt window 47, same record position |
| HÄUSER | HOUSES | housing tool window | A4.FMT / a4.fmt window 47, same record position |
| VILLEN | CONDOS | housing tool window | A4.FMT / a4.fmt window 47, same record position |
| BÜROHAUS | LEASE BLDG. | office tool window | A4.FMT / a4.fmt window 48, same record position |
| MITTEL | MEDIUM | office tool window | A4.FMT / a4.fmt window 48, same record position |
| HOCH | HIGH | office tool window | A4.FMT / a4.fmt window 48, same record position |
| GROSS | LARGE | office tool window | A4.FMT / a4.fmt window 48, same record position |
| BAULAND | BUY LAND | land tool window (BAULAND) | A4.FMT / a4.fmt window 49, same record position |
| EIGEN | YOURS | land tool window (BAULAND) | A4.FMT / a4.fmt window 49, same record position |
| OFFEN | OPEN | land tool window (BAULAND) | A4.FMT / a4.fmt window 49, same record position |
| HÜGEL | HILL | land tool window (BAULAND) | A4.FMT / a4.fmt window 49, same record position |
| AGRAR | FARM | land tool window (BAULAND) | A4.FMT / a4.fmt window 49, same record position |
| TUNNEL | TUNNEL | tunnel tool window | A4.FMT / a4.fmt window 50, same record position |
| BRÜCKE | BRIDGE | bridge tool window | A4.FMT / a4.fmt window 51, same record position |
| FLUGHAFEN | AIRPORT | airport tool window | A4.FMT / a4.fmt window 52, same record position |
| HAFEN | SEAPORT | seaport tool window | A4.FMT / a4.fmt window 53, same record position |
| S-BAHN | MONORAIL | monorail tool window | A4.FMT / a4.fmt window 54, same record position |

## Super projects

| German (game) | English (game) | Context | Source |
|---|---|---|---|
| HGV | EURO-TGV | Super Project window HGV | A4.FMT / a4.fmt window 55, same record position |
| ROUTENPLAN | ROUTE SPECIFICATION | Super Project window HGV; Super Project window Schwebebahn | A4.FMT / a4.fmt window 55, same record position |
| KOSTENSCHÄTZUNG | COST ESTIMATE | Super Project window HGV; Super Project window Schwebebahn | A4.FMT / a4.fmt window 55, same record position |
| WEGERECHTE | RIGHT-OF-WAY | Super Project window HGV; Super Project window Schwebebahn | A4.FMT / a4.fmt window 55, same record position |
| FORSCHUNG/ENTW | RESEARCH/DEVEL | Super Project window HGV | A4.FMT / a4.fmt window 55, same record position |
| FUNDAMENTE | FOUNDATIONS | Super Project window HGV; Super Project window Schwebebahn | A4.FMT / a4.fmt window 55, same record position |
| INFRASTRUKTUR | INFRASTRUCTURE | Super Project window HGV; Super Project window Schwebebahn | A4.FMT / a4.fmt window 55, same record position |
| SONST. KOSTEN | MISC. COSTS | Super Project window HGV | A4.FMT / a4.fmt window 55, same record position |
| GESAMT | TOTAL | Super Project window HGV; Super Project window Schwebebahn | A4.FMT / a4.fmt window 55, same record position |
| BUDGETPLAN : | BUDGET ESTIMATE: | Super Project window HGV | A4.FMT / a4.fmt window 55, same record position |
| ANNEHMEN | ACCEPT | Super Project window HGV; Super Project window Schwebebahn | A4.FMT / a4.fmt window 55, same record position |
| HOCHGESCHWINDIGKEITSZUG | THE PROJECT OF SUPER EXPRESS RAILROAD | Super Project window HGV | A4.FMT / a4.fmt window 55, same record position |
| SCHWEBEBAHN | MAG-LEV | Super Project window Schwebebahn | A4.FMT / a4.fmt window 56, same record position |
| FORSCHUNG/ENTW | RESEARCH/DEVELOP | Super Project window Schwebebahn | A4.FMT / a4.fmt window 56, same record position |
| SONST. KOSTEN | MISC COSTS | Super Project window Schwebebahn | A4.FMT / a4.fmt window 56, same record position |
| BUDGETPLAN | BUDGET ESTIMATE | Super Project window Schwebebahn | A4.FMT / a4.fmt window 56, same record position |
| DAS SCHWEBEBAHN-PROJEKT | THE MAG-LEV TRANSPORTATION PROJECT | Super Project window Schwebebahn | A4.FMT / a4.fmt window 56, same record position |
| DER HGV HAT DEN BETRIEB AUFGENOMNEN | THE EURO-TGV HAS BEGUN OPERATION | Super Project in service banner (unused) | A4.FMT / a4.fmt window 90, same record position |
| DIE SCHWEBEBAHN HAT DEN BETRIEB AUFGENOMNEN | THE MAG-LEV HAS BEGUN OPERATION | Super Project in service banner (unused) | A4.FMT / a4.fmt window 91, same record position |
| PROJEKT FERTIG | PROJECT COMPLETED | message at completion | _.EXE strings DE 0x6faaa / EN 0x6d796 (single occurrence each) |

## Umsatz and Wachstum

| German (game) | English (game) | Context | Source |
|---|---|---|---|
| BAR | CASH | Umsatz bar | A4.FMT / a4.fmt window 70, same record position |
| SOLL | DEBT | Umsatz bar | A4.FMT / a4.fmt window 70, same record position |
| STEU | TAXES | Umsatz bar | A4.FMT / a4.fmt window 70, same record position |
| ZÜGE | TRAINS | Umsatz bar; Wachstum window | A4.FMT / a4.fmt window 71, same record position |
| BUSSE | BUSES | Umsatz bar; Wachstum window | A4.FMT / a4.fmt window 71, same record position |
| ANDER | OTHERS | Umsatz bar | A4.FMT / a4.fmt window 71, same record position |
| GESAMT | TOTAL | Umsatz bar | A4.FMT / a4.fmt window 72, same record position |
| NACH LAUFZEIT | CALCULATED PER TERM | Umsatz bar | A4.FMT / a4.fmt window 72, same record position |
| HEUTE | TODAY | Umsatz bar | A4.FMT / a4.fmt window 72, same record position |
| 1 MONAT | 1 MONTH | Umsatz bar | A4.FMT / a4.fmt window 72, same record position |
| 1 JAHR | 1 YEAR | Umsatz bar | A4.FMT / a4.fmt window 72, same record position |
| SZENE | SCENE | Wachstum window | A4.FMT / a4.fmt window 80, same record position |
| NAME | NAME | Wachstum window | A4.FMT / a4.fmt window 80, same record position |
| GRÖSSE | SIZE | Wachstum window | A4.FMT / a4.fmt window 80, same record position |
| TYP | TYPE | Wachstum window | A4.FMT / a4.fmt window 80, same record position |
| BÜRGER | CITIZENS | Wachstum window | A4.FMT / a4.fmt window 80, same record position |
| TUNNELS | TUNNELS | Wachstum window | A4.FMT / a4.fmt window 80, same record position |
| BRÜCKEN | BRIDGES | Wachstum window | A4.FMT / a4.fmt window 80, same record position |
| FLUGHAFEN | AIRPORTS | Wachstum window | A4.FMT / a4.fmt window 80, same record position |
| HÄFEN | SEAPORTS | Wachstum window | A4.FMT / a4.fmt window 80, same record position |
| WACHST | GROWTH | Wachstum window | A4.FMT / a4.fmt window 80, same record position |
| 18 JAHRE | 18 YEARS | Wachstum window | A4.FMT / a4.fmt window 80, same record position |
| GESELLSCHAFT | COMPANY | Wachstum window | A4.FMT / a4.fmt window 80, same record position |
| BAHNHÖFE | STATIONS | Wachstum window | A4.FMT / a4.fmt window 80, same record position |
| SCHIENEN | TRACKS | Wachstum window | A4.FMT / a4.fmt window 80, same record position |
| BUSSTATIONEN | BUS STOPS | Wachstum window | A4.FMT / a4.fmt window 80, same record position |
| ABSCHNITTE | ROUTES | Wachstum window | A4.FMT / a4.fmt window 80, same record position |
| VERTEILUNG | DISTRIBUTION | Wachstum window | A4.FMT / a4.fmt window 80, same record position |
| ROHSTOFFE | PRIMARY | Wachstum window | A4.FMT / a4.fmt window 80, same record position; **positional: raw materials vs primary sector** |
| WOHNBAU | HOUSING | Wachstum window | A4.FMT / a4.fmt window 80, same record position; positional |
| INDUSTRIE | SECONDARY | Wachstum window | A4.FMT / a4.fmt window 80, same record position; **positional: industry vs secondary sector** |
| DIENSTLEISTUNG | TERTIARY | Wachstum window | A4.FMT / a4.fmt window 80, same record position; **positional: services vs tertiary sector** |

## Bericht (report)

| German (game) | English (game) | Context | Source |
|---|---|---|---|
| AKTIVA | ASSETS | Bericht: assets | A4.FMT / a4.fmt window 73, same record position |
| BAR | CASH | Bericht: assets | A4.FMT / a4.fmt window 73, same record position |
| LIEGENSCH. | LANDS | Bericht: assets | A4.FMT / a4.fmt window 73, same record position |
| BAUTEN | STRUCTURES | Bericht: assets | A4.FMT / a4.fmt window 73, same record position |
| FAHRZEUGE | VEHICLES | Bericht: assets | A4.FMT / a4.fmt window 73, same record position |
| FILIALEN | SUBSIDIARIES | Bericht: assets; Bericht: income | A4.FMT / a4.fmt window 73, same record position |
| AKTIEN | SECURITIES | Bericht: assets | A4.FMT / a4.fmt window 73, same record position |
| 12 MONATE | 12 MONTHS | Bericht: assets; Bericht: expenses; Bericht: liabilities; Bericht: capital; Bericht: income | A4.FMT / a4.fmt window 73, same record position |
| AUSLAGEN | EXPENSES | Bericht: expenses | A4.FMT / a4.fmt window 74, same record position |
| EISENBAHNEN | RAILWAYS | Bericht: expenses | A4.FMT / a4.fmt window 74, same record position |
| BUSSE | BUSES | Bericht: expenses; Bericht: income | A4.FMT / a4.fmt window 74, same record position |
| FILIALEN | SUBSID. | Bericht: expenses | A4.FMT / a4.fmt window 74, same record position |
| INFRASTRUKTUR | PUBLIC INFRASTRUCTURE | Bericht: expenses | A4.FMT / a4.fmt window 74, same record position |
| PROVISIONEN | FEES | Bericht: expenses | A4.FMT / a4.fmt window 74, same record position |
| ZINSZAHLUNGEN | INTEREST PAYMENTS | Bericht: expenses | A4.FMT / a4.fmt window 74, same record position |
| KURZFRISTIGE GEWINN | CURRENT PROFIT | Bericht: expenses | A4.FMT / a4.fmt window 74, same record position |
| VERBINDLICHKEITEN | LIABILITIES | Bericht: liabilities | A4.FMT / a4.fmt window 75, same record position |
| KREDITE | LOANS | Bericht: liabilities | A4.FMT / a4.fmt window 75, same record position |
| ERTRAGSTEUER | INCOME TAX | Bericht: liabilities | A4.FMT / a4.fmt window 75, same record position |
| VERMÖGENSSTEUER | MISC. TAXES | Bericht: liabilities | A4.FMT / a4.fmt window 75, same record position |
| KAPITAL | EQUITY | Bericht: capital | A4.FMT / a4.fmt window 76, same record position |
| STAMMKAPITAL | INITIAL CAPITAL | Bericht: capital | A4.FMT / a4.fmt window 76, same record position |
| GEWINN | PROFIT | Bericht: capital | A4.FMT / a4.fmt window 76, same record position |
| ERTRÄGE GST | INCOMES | Bericht: income | A4.FMT / a4.fmt window 77, same record position |
| ZÜGE | RAILWAYS | Bericht: income | A4.FMT / a4.fmt window 77, same record position; **positional: same slot as TRAINS elsewhere; income line** |
| LIQUIDATIONEN | SALES | Bericht: income | A4.FMT / a4.fmt window 77, same record position; **positional: liquidations vs sales** |
| ZINSEN U. DIVIDENDEN | INTEREST & DIVIDENDS | Bericht: income | A4.FMT / a4.fmt window 77, same record position |

## Börse (stock market)

| German (game) | English (game) | Context | Source |
|---|---|---|---|
| FIRMA | ISSUE | Börse company list | A4.FMT / a4.fmt window 81, same record position |
| ZULET | CLOSE | Börse company list | A4.FMT / a4.fmt window 81, same record position |
| VAR. | CHANGE | Börse company list | A4.FMT / a4.fmt window 81, same record position |
| AKTIEN | SHARES | Börse company list | A4.FMT / a4.fmt window 81, same record position |
| AKTIEN GESAMT: | TOTAL SHARES: | Börse company list | A4.FMT / a4.fmt window 81, same record position |
| AKTUELLER WERT: | CURRENT VALUE: | Börse company list | A4.FMT / a4.fmt window 81, same record position |
| INFO | LISTING | Börse trade window | A4.FMT / a4.fmt window 82, paired by label order (record counts differ) |
| 13 WOCHEN | 13 WEEKS | Börse trade window | A4.FMT / a4.fmt window 82, paired by label order (record counts differ) |
| ANZ. AKTIEN | SHARES | Börse trade window | A4.FMT / a4.fmt window 82, paired by label order (record counts differ) |
| WERT | VALUE | Börse trade window | A4.FMT / a4.fmt window 82, paired by label order (record counts differ) |
| GEBÜHR | FEES | Börse trade window | A4.FMT / a4.fmt window 82, paired by label order (record counts differ) |
| TRANSAKTION OK? | TRANSACTION OK ? | Börse trade window | A4.FMT / a4.fmt window 82, paired by label order (record counts differ) |
| KAUF | BUY | Börse trade window | A4.FMT / a4.fmt window 82, paired by label order (record counts differ) |
| VERK | SELL | Börse trade window | A4.FMT / a4.fmt window 82, paired by label order (record counts differ) |

## Bank

| German (game) | English (game) | Context | Source |
|---|---|---|---|
| FÄLLIGE KREDITE | LOANS DUE | Bank: due loans | A4.FMT / a4.fmt window 83, same record position |
| FÄLLIG AM | DUE DATE | Bank: due loans | A4.FMT / a4.fmt window 83, same record position |
| ZINS. | RATE | Bank: due loans | A4.FMT / a4.fmt window 83, same record position |
| GESAMT | TOTAL | Bank: due loans | A4.FMT / a4.fmt window 83, same record position |
| SUMME | GRAND TOTAL | Bank: due loans | A4.FMT / a4.fmt window 83, same record position |
| DIESER KREDIT | THIS LOAN | Bank: new loan | A4.FMT / a4.fmt window 84, same record position |
| ZINSSATZ | RATE: | Bank: new loan | A4.FMT / a4.fmt window 84, same record position |
| LAUFZ.: | TERM | Bank: new loan | A4.FMT / a4.fmt window 84, same record position |
| 1 JAHR | 1 YEAR | Bank: new loan | A4.FMT / a4.fmt window 84, same record position |
| 2 JAHRE | 2 YEARS | Bank: new loan | A4.FMT / a4.fmt window 84, same record position |
| 3 JAHRE | 3 YEARS | Bank: new loan | A4.FMT / a4.fmt window 84, same record position |
| MAX. | LIMIT : | Bank: new loan | A4.FMT / a4.fmt window 84, same record position |
| = AKTIVA * 70% | = ASSETS * 70% | Bank: new loan | A4.FMT / a4.fmt window 84, same record position |
| KREDIT | LOAN: | Bank: new loan | A4.FMT / a4.fmt window 84, same record position |
| ZINSEN | INTER. | Bank: new loan | A4.FMT / a4.fmt window 84, same record position |
| FÄLLIG | DUE ON: | Bank: new loan | A4.FMT / a4.fmt window 84, same record position |
| KREDITSUMME? | BORROW THIS ? | Bank: new loan | A4.FMT / a4.fmt window 84, same record position |
| <OK> | <OK> | Bank: new loan | A4.FMT / a4.fmt window 84, same record position |

## Stations and schedules

| German (game) | English (game) | Context | Source |
|---|---|---|---|
| BAHNHOF | STATION: | station window; station window (VERKL/VERGR) | A4.FMT / a4.fmt window 85, same record position |
| PASSAGIERE/MONAT | MONTHLY PASSENGERS: | station window; bus stop window | A4.FMT / a4.fmt window 85, same record position |
| FRACHT/MONAT | FREIGHT PER MONTH: | station window; station window (VERKL/VERGR) | A4.FMT / a4.fmt window 85, same record position |
| UMSATZRANG/MONAT | SALES RANK (THIS MONTH): | station window; bus stop window | A4.FMT / a4.fmt window 85, same record position |
| VERKL | REDUCE | station window (VERKL/VERGR) | A4.FMT / a4.fmt window 86, same record position |
| VERGR | EXPAND | station window (VERKL/VERGR) | A4.FMT / a4.fmt window 86, same record position |
| KOST | COST | station window (VERKL/VERGR) | A4.FMT / a4.fmt window 86, same record position |
| PASSAGIERE/MONAT: | MONTHLY PASSENGERS: | station window (VERKL/VERGR) | A4.FMT / a4.fmt window 86, same record position |
| UMSATZRANG / MONAT | SALES RANK (THIS MONTH): | station window (VERKL/VERGR) | A4.FMT / a4.fmt window 86, same record position |
| HALTEST | BUS STOP | bus stop window | A4.FMT / a4.fmt window 87, same record position |
| ZUG-FAHRPLAN | R-R DIAGRAM DISPLAY | train schedule window | A4.FMT / a4.fmt window 34, paired by label order (record counts differ) |
| BAHNHOF: | STATION: | train schedule window | A4.FMT / a4.fmt window 34, paired by label order (record counts differ) |
| PASSAGIERE PRO MONAT | MONTHLY PASSENGERS: | train schedule window | A4.FMT / a4.fmt window 34, paired by label order (record counts differ) |
| FRACHT PRO MONAT | FREIGHT PER MONTH: | train schedule window | A4.FMT / a4.fmt window 34, paired by label order (record counts differ) |
| UMSATZRANG DIESES MONAT | SALES RANK (THIS MONTH) | train schedule window | A4.FMT / a4.fmt window 34, paired by label order (record counts differ) |
| BUS-FAHRPLAN | BUS ROUTE DISPLAY | bus schedule window | A4.FMT / a4.fmt window 39, paired by label order (record counts differ) |
| HALTESTELLE | STOP | bus schedule window | A4.FMT / a4.fmt window 39, paired by label order (record counts differ) |
| MONATSUMSATZ/RANG | SALES RANK (THIS MONTH) | bus schedule window | A4.FMT / a4.fmt window 39, paired by label order (record counts differ); **positional: monthly sales/rank vs sales rank** |
| SPEZIAL | SPECIAL | train schedule window | A4.FMT / a4.fmt window 34, paired by label order (record counts differ) |
| VERLÄNGERN | SUSPEND | train schedule window | A4.FMT / a4.fmt window 34, paired by label order (record counts differ); **positional: German and English labels differ in meaning (e.g. extend vs suspend)** |
| LÖSCHEN | DELETE | train schedule window | A4.FMT / a4.fmt window 34, paired by label order (record counts differ) |
| DURCH | PASS | train schedule window | A4.FMT / a4.fmt window 34, paired by label order (record counts differ); **positional** |
| NACH | GO | train schedule window | A4.FMT / a4.fmt window 34, paired by label order (record counts differ); **positional** |
| UMKEHR | TURN | train schedule window | A4.FMT / a4.fmt window 34, paired by label order (record counts differ) |
| AB | START | train schedule window | A4.FMT / a4.fmt window 34, paired by label order (record counts differ); **positional** |
| SETZEN | SET | train schedule window | A4.FMT / a4.fmt window 34, paired by label order (record counts differ) |
| ALLE SET | ALL SET | train schedule window | A4.FMT / a4.fmt window 34, paired by label order (record counts differ) |
| 1 STUNDE | 1HOUR | train schedule window | A4.FMT / a4.fmt window 34, paired by label order (record counts differ) |

## Filialen (subsidiaries)

| German (game) | English (game) | Context | Source |
|---|---|---|---|
| FILIALEN | SUBSIDIARY | Filialen list window | A4.FMT / a4.fmt window 79, paired by label order (record counts differ) |
| VERK | SELL | Filialen list window | A4.FMT / a4.fmt window 79, paired by label order (record counts differ) |
| KAUF | BUY | Filialen list window | A4.FMT / a4.fmt window 79, paired by label order (record counts differ) |
| BAR | CASH: | Filialen list window | A4.FMT / a4.fmt window 79, paired by label order (record counts differ) |
| LAND | TERRAIN | Filialen list window | A4.FMT / a4.fmt window 79, paired by label order (record counts differ) |
| GESAMTUMSATZ | TOTAL SALES | Filialen detail window; Total sales line | A4.FMT / a4.fmt window 78 (two-line labels joined); two-line label joined in the table; the original splits it over two rows |
| JAHRESGEWINN | PROFIT THIS TERM | Filialen detail window; Annual profit line | A4.FMT / a4.fmt window 78 (two-line labels joined); two-line label joined in the table; the original splits it over two rows |
| WECHSEL | CHANGE | Filialen detail window; Change column | A4.FMT / a4.fmt window 78 (two-line labels joined); two-line label joined in the table; the original splits it over two rows |
| GESCHÄTZ. WERT | ASSESSED VALUE | Filialen detail window; Assessed value column | A4.FMT / a4.fmt window 78 (two-line labels joined); two-line label joined in the table; the original splits it over two rows |
| MAKLER PROV. | BROKER'S COMMISSION | Filialen detail window; Broker commission column | A4.FMT / a4.fmt window 78 (two-line labels joined); two-line label joined in the table; the original splits it over two rows |
| LAGE PUNKT | SITE POINT | Filialen detail window; Site button | A4.FMT / a4.fmt window 78 (two-line labels joined); two-line label joined in the table; the original splits it over two rows |
| ZU STANDORT | GO TO LOCATION | Filialen detail window; Jump-to-site button | A4.FMT / a4.fmt window 78 (two-line labels joined); two-line label joined in the table; the original splits it over two rows |

## Vehicle classes

| German (game) | English (game) | Context | Source |
|---|---|---|---|
| PERSONENZUG | LOW-SPEED PASSENGER | vehicle list: class of a train or bus model | _.EXE string table at 0x6a5ed (DE) / 0x68f87 (EN), same index (vehicle class) |
| REGIONALZUG | MID-SPEED PASSENGER | vehicle list: class of a train or bus model | _.EXE string table at 0x6a5ed (DE) / 0x68f87 (EN), same index (vehicle class) |
| SCHNELLZUG | HIGH-SPEED PASSENGER | vehicle list: class of a train or bus model | _.EXE string table at 0x6a5ed (DE) / 0x68f87 (EN), same index (vehicle class) |
| S-BAHN-ZUG | LOW-SPEED MONORAIL | vehicle list: class of a train or bus model | _.EXE string table at 0x6a5ed (DE) / 0x68f87 (EN), same index (vehicle class); **positional: German "suburban train", English "monorail" (the game treats S-BAHN as MONORAIL)** |
| EILZUG | MID-SPEED MONORAIL | vehicle list: class of a train or bus model | _.EXE string table at 0x6a5ed (DE) / 0x68f87 (EN), same index (vehicle class); **positional: German "fast train", English "mid-speed monorail"** |
| EIL-GÜTERZUG | MID-SPEED FREIGHT | vehicle list: class of a train or bus model | _.EXE string table at 0x6a5ed (DE) / 0x68f87 (EN), same index (vehicle class) |
| EXPRESS-GÜTERZUG | HIGH-SPEED FREIGHT | vehicle list: class of a train or bus model | _.EXE string table at 0x6a5ed (DE) / 0x68f87 (EN), same index (vehicle class) |
| GÜTERZUG | LOW-SPEED FREIGHT | vehicle list: class of a train or bus model | _.EXE string table at 0x6a5ed (DE) / 0x68f87 (EN), same index (vehicle class) |
| STADTBUS | LOW-SPEED CITY | vehicle list: class of a train or bus model | _.EXE string table at 0x6a5ed (DE) / 0x68f87 (EN), same index (vehicle class) |
| REISEBUS | MID-SPEED TOUR | vehicle list: class of a train or bus model | _.EXE string table at 0x6a5ed (DE) / 0x68f87 (EN), same index (vehicle class) |
| EXPRSS-REISEBUS | EXPRESS TOURING | vehicle list: class of a train or bus model | _.EXE string table at 0x6a5ed (DE) / 0x68f87 (EN), same index (vehicle class) |
| BUSSE | BUSES | vehicle purchase list: categories | _.EXE string table at 0x6ad5b (DE) / 0x696f5 (EN), same index (vehicle list headers) |
| PASSAGIERE | PASSENGER | vehicle purchase list: categories | _.EXE string table at 0x6ad5b (DE) / 0x696f5 (EN), same index (vehicle list headers) |
| GÜTER | FREIGHT | vehicle purchase list: categories | _.EXE string table at 0x6ad5b (DE) / 0x696f5 (EN), same index (vehicle list headers) |
| BUS | BUS | vehicle purchase list: categories | _.EXE string table at 0x6ad5b (DE) / 0x696f5 (EN), same index (vehicle list headers) |
| S-BAHN | MONORAIL | vehicle purchase list: categories | _.EXE string table at 0x6ad5b (DE) / 0x696f5 (EN), same index (vehicle list headers); **positional: German "suburban rail", English "monorail" (same vehicle type, see window 54)** |

## Vehicle status

| German (game) | English (game) | Context | Source |
|---|---|---|---|
| GEPARKT | STORAGE | vehicle info status line | _.EXE string table at 0x6a556 (DE) / 0x68ef6 (EN), same index (vehicle status) |
| IN BEWG | MOVING | vehicle info status line | _.EXE string table at 0x6a556 (DE) / 0x68ef6 (EN), same index (vehicle status) |
| HÄLT | STOPPED | vehicle info status line | _.EXE string table at 0x6a556 (DE) / 0x68ef6 (EN), same index (vehicle status) |
| WARTET | WAITING | vehicle info status line | _.EXE string table at 0x6a556 (DE) / 0x68ef6 (EN), same index (vehicle status) |
| FEIERT. | HOLIDAY | vehicle info status line | _.EXE string table at 0x6a556 (DE) / 0x68ef6 (EN), same index (vehicle status) |
| STAU | CRASH | vehicle info status line | _.EXE string table at 0x6a556 (DE) / 0x68ef6 (EN), same index (vehicle status); **positional: German "traffic jam", English "CRASH"** |
| SPÄT | DELAYED | vehicle info status line | _.EXE string table at 0x6a556 (DE) / 0x68ef6 (EN), same index (vehicle status) |
| HOCH | HIGH | level word (high/medium/low) | _.EXE string table at 0x6a5b6 (DE) / 0x68f56 (EN), same index (level) |
| MITTEL | MEDIUM | level word (high/medium/low) | _.EXE string table at 0x6a5b6 (DE) / 0x68f56 (EN), same index (level) |
| NIEDER | LOW | level word (high/medium/low) | _.EXE string table at 0x6a5b6 (DE) / 0x68f56 (EN), same index (level) |
| BAHNHOF 00 | STATION 00 | list row prefix before the number | _.EXE string table at 0x6a516 (DE) / 0x68eb6 (EN), same index (list captions) |
| BUSSTAT. 00 | BUS STOP 00 | list row prefix before the number | _.EXE string table at 0x6a516 (DE) / 0x68eb6 (EN), same index (list captions) |
| ZUG 00 | TRAIN 00 | list row prefix before the number | _.EXE string table at 0x6a516 (DE) / 0x68eb6 (EN), same index (list captions) |
| BUS 00 | BUS 00 | list row prefix before the number | _.EXE string table at 0x6a516 (DE) / 0x68eb6 (EN), same index (list captions) |

## Buildings and land

| German (game) | English (game) | Context | Source |
|---|---|---|---|
| FABRIK | FACTORY | building and land-use list in the Anlagen/land lists | _.EXE string table at 0x6ae62 (DE) / 0x697fe (EN), same index (buildings) |
| VERGNÜGUNG | AMUSEMENT | building and land-use list in the Anlagen/land lists | _.EXE string table at 0x6ae62 (DE) / 0x697fe (EN), same index (buildings) |
| STADION | STADIUM | building and land-use list in the Anlagen/land lists | _.EXE string table at 0x6ae62 (DE) / 0x697fe (EN), same index (buildings) |
| AQUARIUM | AQUARIUM | building and land-use list in the Anlagen/land lists | _.EXE string table at 0x6ae62 (DE) / 0x697fe (EN), same index (buildings) |
| HOTEL | HOTEL | building and land-use list in the Anlagen/land lists | _.EXE string table at 0x6ae62 (DE) / 0x697fe (EN), same index (buildings) |
| PENSION | BEDS & BR. | building and land-use list in the Anlagen/land lists | _.EXE string table at 0x6ae62 (DE) / 0x697fe (EN), same index (buildings) |
| MOTEL | MOTEL | building and land-use list in the Anlagen/land lists | _.EXE string table at 0x6ae62 (DE) / 0x697fe (EN), same index (buildings) |
| KAUFHAUS | STORES | building and land-use list in the Anlagen/land lists | _.EXE string table at 0x6ae62 (DE) / 0x697fe (EN), same index (buildings) |
| RESTAURANT | RESTAURANT | building and land-use list in the Anlagen/land lists | _.EXE string table at 0x6ae62 (DE) / 0x697fe (EN), same index (buildings) |
| GOLFCLUB | GOLF CLUB | building and land-use list in the Anlagen/land lists | _.EXE string table at 0x6ae62 (DE) / 0x697fe (EN), same index (buildings) |
| SKISTATION | SKI RESORT | building and land-use list in the Anlagen/land lists | _.EXE string table at 0x6ae62 (DE) / 0x697fe (EN), same index (buildings) |
| JACHTHAFEN | MARINA | building and land-use list in the Anlagen/land lists | _.EXE string table at 0x6ae62 (DE) / 0x697fe (EN), same index (buildings) |
| TURM | TOWER | building and land-use list in the Anlagen/land lists | _.EXE string table at 0x6ae62 (DE) / 0x697fe (EN), same index (buildings) |
| WAHRZEICH. | MONUMENTS | building and land-use list in the Anlagen/land lists | _.EXE string table at 0x6ae62 (DE) / 0x697fe (EN), same index (buildings) |
| HANDEL | EXHIBIT H. | building and land-use list in the Anlagen/land lists | _.EXE string table at 0x6ae62 (DE) / 0x697fe (EN), same index (buildings); **positional: abbreviated German "trade", English "exhibit hall"; FMT window 46 has MESSEHALLE/EXHIBIT HALL** |
| WOHNUNGEN | APARTMENTS | building and land-use list in the Anlagen/land lists | _.EXE string table at 0x6ae62 (DE) / 0x697fe (EN), same index (buildings) |
| HÄUSER | HOUSES | building and land-use list in the Anlagen/land lists | _.EXE string table at 0x6ae62 (DE) / 0x697fe (EN), same index (buildings) |
| VILLEN | CONDOS | building and land-use list in the Anlagen/land lists | _.EXE string table at 0x6ae62 (DE) / 0x697fe (EN), same index (buildings) |
| BÜROHAUS | MED. BLDG. | building and land-use list in the Anlagen/land lists | _.EXE string table at 0x6ae62 (DE) / 0x697fe (EN), same index (buildings); **positional: office block vs MED. BLDG. (size step); FMT window 48 has BÜROHAUS/LEASE BLDG.** |
| HOCHHAUS | HIGH BLDG. | building and land-use list in the Anlagen/land lists | _.EXE string table at 0x6ae62 (DE) / 0x697fe (EN), same index (buildings); **positional: German "high-rise", English "high bldg"** |
| WOLKENKRAT | BIG BLDG. | building and land-use list in the Anlagen/land lists | _.EXE string table at 0x6ae62 (DE) / 0x697fe (EN), same index (buildings); **positional: German "skyscraper" (truncated), English "BIG BLDG."** |
| STRAS/SCHI | ROAD/TRACK | building and land-use list in the Anlagen/land lists | _.EXE string table at 0x6ae62 (DE) / 0x697fe (EN), same index (buildings) |
| FREILAND | OPEN SPACE | building and land-use list in the Anlagen/land lists | _.EXE string table at 0x6ae62 (DE) / 0x697fe (EN), same index (buildings) |
| GEBIRGE | MOUNTAINS | building and land-use list in the Anlagen/land lists | _.EXE string table at 0x6ae62 (DE) / 0x697fe (EN), same index (buildings) |
| AGRAR | FARMING | building and land-use list in the Anlagen/land lists | _.EXE string table at 0x6ae62 (DE) / 0x697fe (EN), same index (buildings) |
| LAND | RURAL | town size / rural step | _.EXE string table at 0x6af76 (DE) / 0x69912 (EN), same index (size) |
| STADT | TOWN | town size / rural step | _.EXE string table at 0x6af76 (DE) / 0x69912 (EN), same index (size) |
| KLEIN | SMALL | town size / rural step | _.EXE string table at 0x6af76 (DE) / 0x69912 (EN), same index (size) |
| MITTEL | MEDIUM | town size / rural step | _.EXE string table at 0x6af76 (DE) / 0x69912 (EN), same index (size) |
| GROSS | LARGE | town size / rural step | _.EXE string table at 0x6af76 (DE) / 0x69912 (EN), same index (size) |
| WOHNSTADT | RESIDENTIAL | town / city type | _.EXE string table at 0x6af9a (DE) / 0x69936 (EN), same index (type) |
| TOURISMUS | TOURIST | town / city type | _.EXE string table at 0x6af9a (DE) / 0x69936 (EN), same index (type) |
| GESCHÄFTE | RETAIL | town / city type | _.EXE string table at 0x6af9a (DE) / 0x69936 (EN), same index (type) |
| INDUSTRIE | INDUSTRIAL | town / city type | _.EXE string table at 0x6af9a (DE) / 0x69936 (EN), same index (type) |
| LANDWIRTSCH | AGRICULTURE | town / city type | _.EXE string table at 0x6af9a (DE) / 0x69936 (EN), same index (type) |
| BAHNOF | STATION NAME | name-input prompt (German spelled BAHNOF / HALTESTALLE in the file) | _.EXE string table at 0x6afd6 (DE) / 0x69972 (EN), same index (names); **German string is misspelled in the file** |
| HALTESTALLE | BUS STOP NAME | name-input prompt (German spelled BAHNOF / HALTESTALLE in the file) | _.EXE string table at 0x6afd6 (DE) / 0x69972 (EN), same index (names); **German string is misspelled in the file** |

## Vehicle purchase and sale

| German (game) | English (game) | Context | Source |
|---|---|---|---|
| TYP: | TYPE: | vehicle info panel / purchase list | _.EXE string tables (DE 0x6ad9d..0x6ae53, EN 0x69737..0x6978f), same order |
| KM/H: | SPEED: | vehicle info panel / purchase list | _.EXE string tables (DE 0x6ad9d..0x6ae53, EN 0x69737..0x6978f), same order; **positional: unit "km/h" vs label "speed"** |
| PASSAGIERE: | PASSENGERS: | vehicle info panel / purchase list | _.EXE string tables (DE 0x6ad9d..0x6ae53, EN 0x69737..0x6978f), same order |
| GÜTER: | FREIGHT: | vehicle info panel / purchase list | _.EXE string tables (DE 0x6ad9d..0x6ae53, EN 0x69737..0x6978f), same order |
| KOST: | COST: | vehicle info panel / purchase list | _.EXE string tables (DE 0x6ad9d..0x6ae53, EN 0x69737..0x6978f), same order |
| ERTRAG: | INCOME: | vehicle info panel / purchase list | _.EXE string tables (DE 0x6ad9d..0x6ae53, EN 0x69737..0x6978f), same order |
| KAUF | BUY | vehicle info panel / purchase list | _.EXE string tables (DE 0x6ad9d..0x6ae53, EN 0x69737..0x6978f), same order |
| VERK | SELL | vehicle info panel / purchase list | _.EXE string tables (DE 0x6ad9d..0x6ae53, EN 0x69737..0x6978f), same order |
| KAUF<OK> | BUY <OK> | vehicle info panel / purchase list | _.EXE string tables (DE 0x6ad9d..0x6ae53, EN 0x69737..0x6978f), same order |
| VERK<OK> | SELL<OK> | vehicle info panel / purchase list | _.EXE string tables (DE 0x6ad9d..0x6ae53, EN 0x69737..0x6978f), same order |
| EIGENE | YOUR PROPERTY: | vehicle info panel / purchase list | _.EXE string tables (DE 0x6ad9d..0x6ae53, EN 0x69737..0x6978f), same order |
| AUF DEM MARKT: | ON THE MARKET: | vehicle info panel / purchase list | _.EXE string tables (DE 0x6ad9d..0x6ae53, EN 0x69737..0x6978f), same order |

## Speaker titles

| German (game) | English (game) | Context | Source |
|---|---|---|---|
| BAULEITER: | CONSTRUCTION MANAGER: | speaker line in message boxes (record 00) | PNAME.TXT / pname.txt record 00 |
| VERGNÜGUNGSPARKLEITER: | AMUSEMENT PARK MANAGER: | speaker line in message boxes (record 01) | PNAME.TXT / pname.txt record 01 |
| STADIONMANAGER: | STADIUM MANAGER: | speaker line in message boxes (record 02) | PNAME.TXT / pname.txt record 02 |
| DIREKTOR DES AQUARIUMS: | AQUARIUM DIRECTOR: | speaker line in message boxes (record 03) | PNAME.TXT / pname.txt record 03 |
| HOTELDIREKTOR: | HOTEL DIRECTOR: | speaker line in message boxes (record 04) | PNAME.TXT / pname.txt record 04 |
| PENSIONSVERWALTER: | INKEEPER: | speaker line in message boxes (record 05) | PNAME.TXT / pname.txt record 05 |
| MOTELMANAGER: | MOTEL MANAGER: | speaker line in message boxes (record 06) | PNAME.TXT / pname.txt record 06 |
| KAUFHAUSVERWALTER: | DEPARTMENT STORE ADMINISTRATOR: | speaker line in message boxes (record 07) | PNAME.TXT / pname.txt record 07 |
| RESTAURANTDIREKTOR: | RESTARAUNT DIRECTOR: | speaker line in message boxes (record 08) | PNAME.TXT / pname.txt record 08 |
| GOLFKURSLEITER: | GOLF COURSE MANAGER: | speaker line in message boxes (record 09) | PNAME.TXT / pname.txt record 09 |
| SKIORTDIREKTOR: | SKI RESORT DIRECTOR: | speaker line in message boxes (record 10) | PNAME.TXT / pname.txt record 10 |
| VERWALTER DES JACHTHAFENS: | MARINA ADMINISTRATOR: | speaker line in message boxes (record 11) | PNAME.TXT / pname.txt record 11 |
| DENKMALPFLEGER: | LANDMARK COMPTROLLER: | speaker line in message boxes (record 13) | PNAME.TXT / pname.txt record 13 |
| LEITER DER MESSEHALLE: | EXHIBIT HALL SUPERVISOR: | speaker line in message boxes (record 14) | PNAME.TXT / pname.txt record 14 |
| WOHNUNGSDIREKTOR: | APARTMENT MANAGER: | speaker line in message boxes (record 15) | PNAME.TXT / pname.txt record 15 |
| MIETHAUSVERWALTER: | LEASE BUILDING ADMINISTRATOR: | speaker line in message boxes (record 16) | PNAME.TXT / pname.txt record 16 |
| WER IST DAS? | WHO IS THIS??: | speaker line in message boxes (record 19) | PNAME.TXT / pname.txt record 19 |
| FABRIKDIREKTOR: | FACTORY MANAGER: | speaker line in message boxes (record 20) | PNAME.TXT / pname.txt record 20 |
| WARTUNGSLEITER: | MAINTENANCE SUPERVISOR: | speaker line in message boxes (record 21) | PNAME.TXT / pname.txt record 21 |
| STATIONSLEITER: | STATION MASTER: | speaker line in message boxes (record 22) | PNAME.TXT / pname.txt record 22 |
| BUSLINIENLEITER: | BUS DISPATCHER: | speaker line in message boxes (record 23) | PNAME.TXT / pname.txt record 23 |
| BANKBEAMTER: | BANK CLERK: | speaker line in message boxes (record 24) | PNAME.TXT / pname.txt record 24 |
| BANKDIREKTOR: | BANK SUPERVISOR: | speaker line in message boxes (record 25) | PNAME.TXT / pname.txt record 25 |
| WERTPAPIERMAKLER: | SECURITIES BROKER: | speaker line in message boxes (record 26) | PNAME.TXT / pname.txt record 26 |
| BÖRSENMANAGER: | STOCK EXCHANGE MANAGER: | speaker line in message boxes (record 27) | PNAME.TXT / pname.txt record 27 |
| BUCHHALTUNGSCHEF: | ACCOUNTING MANAGER: | speaker line in message boxes (record 28) | PNAME.TXT / pname.txt record 28 |
| WIRTSCHAFTSEXPERT: | ECONOMIC ANALYST: | speaker line in message boxes (record 29) | PNAME.TXT / pname.txt record 29 |
| PRIVATSEKRETÄR: | PERSONAL ASSISTANT: | speaker line in message boxes (record 30) | PNAME.TXT / pname.txt record 30 |
| STADTPLANER: | URBAN DEVELOPMENT SPECIALIST: | speaker line in message boxes (record 31) | PNAME.TXT / pname.txt record 31 |

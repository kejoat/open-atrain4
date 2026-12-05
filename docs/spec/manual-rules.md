# Game rules and UI facts from the manuals and the README (all editions)

Work package: manual extraction. Everything below is paraphrased in our own words (clean-room rule, ADR 0009); no
passages, images or tables are copied. Sources:

- **US manual** = the printed *C.E.O.* guide (I-Motion, 1995), 40 numbered pages, a scan; page numbers below are the
  printed page numbers. It is the only source of the full game rules. Its screenshots come from the **floppy-era
  build** (the New Game list in Fig. 2.1 shows COME, CLEVELAND, GOTEBORG, VANCOUVER, ILES CAIMANS), so numbers
  shown in figures are examples of that build, not fixed constants.
- **DE booklet** = the German CD booklet *Zug um Zug zum Erfolg* (29 pages). It contains **no gameplay rules**:
  system requirements, install/start, memory troubleshooting and scenario descriptions (pp. 22-29). The German rules
  manual is not among our copies; the US manual is its content counterpart.
- **README (US CD)** = the last-minute notes of the US CD (`README.TXT`, part A = game changes, part B = PC
  troubleshooting). The German `LIESMICH.TXT` on the CD is only the hardware/memory help text (no game rules).
- Code facts are quoted from [`original/README.md`](../../original/README.md) ("orig-README") and
  [`main-loop.md`](main-loop.md).

Status marks for every fact: **[K]** already known or verified (orig-README / main-loop), **[C]** consistent with a
code hypothesis we already have (manual supports it), **[N]** new, not in our docs, **[X]** differs from our
findings or from another source (details in the section *Contradictions*).

Currency: the US manual quotes dollars, the German game DM; the game stores money as i32 in units of 10 DM
**[K]**. Amounts printed in manual figures are screen values of the floppy-era build.

---

## 1. Company and finances

### 1.1 Setting and role
- Story: the player is the successor of the vanished chairman of the "A-IV Group", a diversified conglomerate
  (rail and road transport, real estate, shares), ranked third largest in the world, >45,000 staff in 33 countries,
  >4 billion dollars revenue; the player must expand it and fend off competitors (US p. 4-6). [N, flavour]
- Mission statement: run a rail and road transport company (passengers and freight), a real-estate company (buy/sell
  land, businesses, commercial and residential property) and a share portfolio. Some contracts are already
  profitable; others lose money and must be brought to break-even first, selling the weakest if necessary (US p. 5-6). [N]
- The player competes against other companies that also buy land/shares and build on the map (see 5.3, 6.5). [N]

### 1.2 Economic rules stated in the manual (US p. 6)
- Profit from real-estate speculation is taxed at 50 %; profit of the transport company bears 50 % corporate tax. [C]
  (orig-README: income tax = max(short-term profit, 0)/2 + 10, verified by oracle; whether land-sale gains are part of
  that profit base is open.)
- Credit is limited: the text says "not more than your equity", but the Bank chapter and the README say 70 % of
  assets (see 1.5). [X]
- Loan instalments and tax payments are not negotiable; all liabilities must be settled on or before the due date. [N]

### 1.3 Fiscal year and balance sheet (REPORT window, US p. 31-32)
- Fiscal year runs **1 April to 31 March**. [C] (main-loop: fiscal year end and annual report on 1 April.)
- Opening the Report window stops the game clock; it has five groups, each total with a 12-month trend graph. [N]
- **Assets**: cash (incl. equivalents), land, structures (book value of rail/road buildings, trains and buses
  excluded), vehicles (trains and buses), subsidiaries, securities (book value of shares held). [K] (AKTIVA =
  cash + land + buildings + vehicles + branches + shares.)
- **Expenses**: railways (station upkeep, train running costs, depreciation), buses (same), subsidiaries (operating
  cost incl. procurement), public infrastructure (building/maintaining public buildings from "Various" plus
  contributions to schools and churches), fees (stock-exchange commissions and subsidiary-deal commissions),
  interest payments on loans; **current profit = total income - total expenses**. [N] (depreciation is
  mentioned: vehicles/infrastructure lose book value, rule not located)
- **Liabilities**: loans, income tax (taxes due on profit since the start of the fiscal year), miscellaneous taxes
  (estimated tax on assets). [K] (VERBINDLICH = loans + income tax + wealth tax.)
- **Equity**: initial capital (original share capital) and profit; profit retained = assets - liabilities - capital. [K]
  (KAPITAL, Stammkapital, profit.)
- **Income**: railways, buses, subsidiaries (income during the fiscal year), sales (capital gains from selling
  securities, subsidiaries and land), interest and dividends (interest from a bank deposit plus dividends from
  securities). [N]

### 1.4 SALES window (bottom menu, US p. 30)
- Opens in three growing sizes (each click enlarges, covering more of the map); it only closes on the **fourth**
  click on the word SALES. It does **not** stop the clock (unlike Report, Subsidiaries, Growth, Stock, Bank,
  System). [N]
- First click: cash available for projects and purchases, the DEBT (total bank loans, repaid with interest on the
  agreed dates, charged automatically at maturity) and TAXES (total tax still to pay). Taxes are simplified into
  two groups: income tax on company profit and property tax on land. **A negative cash figure means bankruptcy and
  the game ends.** [C] (check_game_end; orig-README hypothesises a game-over flag when tax exceeds cash.)
- Second click: running sales, costs and profit before tax of the rail company and subsidiaries per category
  (trains, buses, others, total), to spot problem areas. Third click: switches the calculation base between **day,
  month, year**; the 12-month bar graph shows losses red and profits black. [N]
- Tax timing: "an estimate is shown on 1 March of the current year; the total is charged to the bank account in
  June". [X] (code: amount fixed in April, paid on 1 June; see Contradictions.)

### 1.5 Bank (US p. 34, README)
- Open **9:00-17:00 Monday-Friday**, closed at weekends and on holidays; opening the window stops the clock. [K]
  for hours; weekday/holiday rule [C] (calendar_day_type).
- The left side lists every loan with repayment date, interest rate and **monthly payment**; payments (principal
  plus interest) are deducted automatically from cash. **If cash does not cover a payment the company is declared
  bankrupt and the game stops.** [N]
- A loan cannot be repaid early and a payment cannot be postponed. [N]
- Interest rate depends on the **loan term and the economic cycle** (not a fixed number). [X] (orig-README: 8 % p.a.,
  1/2/3 years; possibly only the value in the situations tested.)
- **Maximum loan = 70 % of assets, counting loans already taken** (the manual says "cannot exceed 70 % of your
  assets"; the README adds "including previous loans"). [K] (limit 70 % of AKTIVA; whether existing loans are
  subtracted is not verified in code.)
- Minimum amount to borrow: 10.00 (currency units as displayed) (US p. 34). [N]
- Cash left at the bank earns **0.1 % interest per month**. [C] (main-loop: on day 24, hour 11, cash += value at
  period start / 1000, previously a guess; this matches.)
- Borrowing screen fields (Fig. 66): term in years, limit, loan, interest, due-on date, amount to borrow with
  up/down arrows, OK. Loan table has a "grand total" row. [N]

### 1.6 Stock exchange (US p. 33-34, 38-39)
- Orders go through a broker; open **9:00-17:00 Monday-Friday**, closed at weekends/holidays; clock stops while the
  window is open. [K]/[C]
- **36 listed companies** (one is the player's own "A-IV"). [K] (36 stocks in stock_prices_daily.) Names (US
  edition): A-IV, Akabeni, Alitali, AM Metal, Big Bldg., B M S, Bonetton, Boyer, C M N, Cola Soda, Compoq, DDBP,
  Entendo, Eurosteel, Fadex, Germ. Gas, Genelec, Goldmon, High Sky, Houigues, I D F, Igloo TD, Kyonera, Lavis, Mac
  Donnell, Macrosoft, Morlin, Nostle, OBM, PDK, Respol, Rolls Ross, Sany, Steel Co., Totoya, U T T. Each has a one-line
  business description (US p. 38-39; useful for the stock dialog). [N]
- Columns: close (price at the previous day's close), change vs. the close **of the preceding week** (white triangle
  = up, black inverted triangle = down), shares owned by the group, current value of the holding, 13-week price graph. [N]
- Buy/sell: choose BUY or SELL, pick the company (scroll bar), set the quantity with +/- or INC/DEC, the lower box
  shows price and broker fee, confirm. Sale works the same as purchase. A commission is charged on every
  transaction (added when buying, subtracted when selling). [N]
- **Dividends are paid once a year on 1 July**, depending on the company's performance. [K]
- Scenario hints: Barcelona suggests majority holdings in Euro Steel, Kyonera and Morlin; the abandoned Tokyo
  scenario named Sany, Entendo, Toyota and Steel Corp. (DE p. 25-26). [N]

### 1.7 Subsidiaries / branches (US p. 32)
- Used to **sell your own subsidiaries to competitors and to buy companies they sell**; clock stops. SELL: choose from
  the scroll list; a locate/jump function shows the subsidiary on the map. The offer window shows total sales,
  profit of the current quarter, income growth rate and the commission payable. BUY lists purchasable companies;
  not every company is for sale (the owner may keep it). [N]
- A commission is paid on every buy or sell, depending on the economic situation and the value of the company; added
  to the price on purchase, deducted on sale. [N]
- **Maximum 512 subsidiaries** at a time. [N]
- Subsidiaries are everything built with the BUILD menu (see 3), except donated parks, churches and schools. [N]

### 1.8 Win condition and game end
- The manuals give **no numeric win condition**. The only explicit loss rule: negative cash / unpaid loan payment =
  bankruptcy, game over (1.4, 1.5). The Cayman and Moscow descriptions set a 3-year debt repayment horizon (DE p. 24,
  26; US p. 8). The "World's Best Manager" online contest ranks players by an on-screen score (see 7.5). [N]
- The final year counter: year > 999 ends the game in the code (main-loop) [K]; not mentioned in manuals.

---

## 2. Time and calendar

- The game runs in real time; speed set via **System > Game Speed** slider labelled SLOW ... FAST (US p. 11, Fig. 5).
  [K] (speed 0-80 busy-wait.)
- **Pause Set** (an "interrupt timer" window, Fig. 6): ON/OFF plus a date (year, month, day with up/down arrows); the
  game stops automatically when that date is reached. [C] (main-loop `sim_hourly` step 2: scheduled date event
  `DS:0x0FD2…0x0FD8` opens a fixed window; this is it.)
- **Display Time**: 24-hour or AM/PM clock (US p. 10). [N]
- **Music** by season: Spring, Summer, Autumn, Winter, or Silent. [C] (season music in sim_clock_advance.)
- **Day and Night**: ambient light follows hour and season. [C] (daylight_palette_update.)
- Year numbering starts at "Y 001" (save list and pause timer show Y 001 + month/day). [K]
- Bank and stock exchange: 9-17 h Mon-Fri, not on holidays. [K]/[C]
- Dividends 1 July; taxes charged in June; fiscal year 1 April-31 March. [K]/[X] for the estimate date.
- High-speed mode (hourglass icon): speeds up the clock; **no commands possible**; "only for letting a lot of time
  pass without acting"; a right click ends it (US p. 13). [C] (fast-forward mode in main-loop; code says Esc,
  manual says right mouse button: probably both, not tested.)
- Windows that stop the clock: System menu, the ten sub-menus of TRAIN & BUS (not the menu itself), Report,
  Subsidiaries, Growth, Stock Exchange, Bank. Does **not** stop it: Sales, the TRAIN & BUS menu bar. [K] for modal
  windows in general (verified); the per-window list is [N].

---

## 3. Land and buildings

### 3.1 BUILD menu (US p. 24-26)
All buildings need **raw materials** nearby, produced by factories or delivered by freight trains/ships (from "outside
the map") into warehouse areas next to stations or production areas; the stock is used for construction or forwarded
to other warehouses (US p. 24). Advice: define warehouse land as soon as a station/factory exists, preferably behind a
new station, so station expansion does not penalise you. Building on land you do not own buys the land automatically
and adds it to the price; if the land is not for sale you must wait or choose another plot. Some buildings need large
free areas. [N]

| Category (icon) | Contents | Rules mentioned |
|---|---|---|
| FACTORY | 2 sizes, identical function: short-term storage/accumulation of raw materials | cost differs only by size |
| AMUSEMENT | amusement park, stadium, aquarium | aquarium only on water near the shore |
| LODGING | hotel, bed and breakfast, motel | chosen by development size of the area |
| SHOPS | stores (shopping centres), restaurants | restaurants matter for business areas |
| LEISURE | golf club, ski resort, marina | marina on water near shore; ski area needs a slope of the shown inclination, several can be linked to one big area; target group is wealthy |
| VARIOUS | city park, woods, church, school | "donations" of the group: no income, not owned, but raise district standard, allow luxury residences and higher rents, stimulate growth |
| CULTURE | monuments, exhibition halls | income; cultural events; many visitors especially in summer |
| RESIDENCE | apartments, houses, condos (villas) | rent income; crucial for city growth; invest early |
| LEASE BLDG. | office buildings in 5 sizes: medium (24 storeys), high (28) and large (32) as shown | built in stages of 4 storeys, a crane shows progress, rent only once complete; height selectable via the figure beside the icon |
| REAL EST. | buy/sell land | see 3.2 |

Removing: REMOVE command in the sub-menu, click the building. Example prices from the figures (floppy-era, for scale
only): factory/amusement ~64 million, hotel ~53 million, stores ~115 million, monuments/exhibition hall ~182 million,
apartments/houses/condos ~10 million, office lease ~92 million. [N]

### 3.2 Real estate (REAL EST., US p. 26)
- The window shows areas: **yours**, **open** (for sale), **hill** (relief land where only ski areas can be built) and
  **farm**; plus the price for the current selection. Map colours: owned = dark brown blocks, free land = green,
  brown or grey-white depending on the **season**, occupied land = small houses; agricultural land = green squares. [N]
- BUY, drag an area, click: it turns dark brown. SELL works the same way; the YOURS and OPEN counters change. Built-up
  land (farms) can be bought only together with its buildings; the displayed price includes clearing. Selling land
  and buying it is the way to create warehouse areas for raw materials. [N]
- After removing rails/roads/stations the player **keeps the land**. [N]

### 3.3 PROJECT menu (US p. 26-29)
- The PROJECT and BUILD menus hide each other. Two groups: **Big Project** and **Super Project**. [N]
- **Tunnel**: road or rail; used to cross mountains or extend a line; start block = tunnel entrance, direction by
  mouse, straight highlighted line, click to build. No tunnels below level 0 (the game wants a tunnel before an
  underground rail). A tunnel can be removed only if it is out of order (not connected to the rail network). [N]
- **Bridge**: road or rail; see 4.5; only over water.
- **Airport**: the biggest building; needs at least **128 free blocks**; **only one per map**; can be removed but
  cannot be bought back or sold. [N]
- **Port**: on water next to the shore; creates jobs, stimulates the local economy, receives raw materials from
  production centres outside the map; **max 5 per map**; cannot be sold. [N]
- **Monorail**: construction must start at a station; the station must be a **large elevated station** expanded twice
  and the monorail uses **platform 5** (fifth rail track); single level (that of the starting station); **no
  switches**; the line may run over land or water; it must end at a 5-track station; the rails at the stations must
  be replaced by monorail track; then buy one of the 2 monorail trains and place it. Needs a lot of money to maintain. [N]
- **Super Project** (very expensive, slow payback, many positive effects): **Starlight** (text calls it train #1;
  the figure shows "EURO-TGV" / "TGV EUROPE") and **Mag-Lev** (train #2). Straight lines only, direction chosen by
  the player; cannot cross high relief or skyscrapers (construction stops at once); cost grows with length,
  infrastructure and land price (very high in city centres). A reduced map and a **cost estimate** are shown: right
  of way, research and development, foundations, infrastructure, miscellaneous, total; the estimate recomputes when
  the cursor moves; ACCEPT starts construction. Built in stages; once started it cannot be removed or cancelled; if a
  competitor builds on the planned path during construction, the work stops (halts immediately). Mag-Lev costs much
  more than Starlight. [N]

### 3.4 Growth effects of transport (US p. 16-17, 22-23)
- A station (and later roads) stimulates growth around it; **large stations stimulate more than small ones**; small
  stations in growth areas hamper development (only housing is built, big buildings and shopping centres never
  come). Replace small by large as soon as money allows. [N]
- Stations earn **advertising income and shop rent in proportion to size and location desirability**. [N]
- Roads appear after a rail complex is finished; land prices next to roads rise as companies locate there. [N]
- A development area grows fastest when people and goods can reach it easily. Build a station near each development
  area as soon as feasible. [N]

---

## 4. Railway and road construction

### 4.1 Track
- Five track configurations: one flat ("ground level") and four inclined/elevated (slopes). [N]
- Lay: choose the track icon, click the block next to the last laid block, move to define the new part (a highlighted
  line), left click confirms; it joins the existing track automatically. Right click cancels. Continuing a slope:
  choose the slope icon and extend; to level out, choose flat track and start from the last inclined piece. [N]
- New line: pick an empty block as start, move, click. Remove: REMOVE command then click blocks. [N]
- **Costs** appear on the last line of the sub-menu and include **land purchase plus clearing and levelling**; they
  vary with track type (ordinary < Starlight/monorail), elevation (ground < elevated) and shape (straight < curved).
  After removal you still own the land. [N]
- **Curves** are made from short straight pieces (use the mesh grid as reference). [N]
- **Crossings** (three rules): (1) no crossing at right angles; (2) two different lines cannot cross with only one
  switch point; (3) a crossing needs two switch points forming a junction with 45-degree connections. [N]
- **Bridges** only at **level 0**, only over water (never over dry land: use elevated track there); road bridge and
  rail bridge; select the last laid piece, move toward the water, confirm. Very expensive. [N]
- **Underground**: three underground levels, each can carry rails/roads; slopes connect levels and the surface; to
  change level and build flat, align with the foundations of the next level; tunnels are needed at the surface boundary. [N]
- The level indicator allows building up to **13 levels above ground and 3 below** (L12...L00...L-3 in the picker). [N]
- Roads: same five configurations; **no oblique (diagonal) roads**; costs, bridges and underground as for rail. [N]

### 4.2 Stations (US p. 16-17)
- All scenarios except Cayman Islands start with at least one rail line and one station. [N]
- Two sizes: **small** and **large**, each in 4 orientations matching the track. A **city station can be expanded**
  (and then change size); a **country station keeps its original size**. Small = suburbs/villages, large = city
  centre. [N]
- Restrictions: not on a curve, not in a shunting/switch area, not on a slope, not directly in front of another
  station, not on lake or ocean, only after a line has been started; the station must be adjacent to a **straight
  track of at least 5 blocks** parallel to the platform. **No small elevated or small underground station.** An
  elevated station needs the straight section after the slope to be long enough (at least 5 blocks). [N]
- Remove: REMOVE then click; you keep the land. Rail removal etc. as above. [N]
- **Expansion**: click a station: an info box shows monthly passengers, freight per month, sales rank this month, and
  buttons SIZE / REDUCE / EXPAND with costs. EXPAND adds **2 platforms**, **at most twice** (so up to 5 platforms). [N]
- Cost depends on size, location and whether you own the land; shown at the bottom of the menu. [N]
- Rename: NAME command (see 6.4). [N]

### 4.3 Bus stops and roads (US p. 22-23)
- Small/large bus stops in 4 orientations, same size logic; best for short distances (**under 15 blocks**); build a
  bus stop before the rail station is swamped. [N]
- Restrictions: not on a curve, **not on a slope, not on an elevation**, only after a road has been started; no small
  underground bus stop. [N]

### 4.4 Vehicles
See section 5.

### 4.5 Monorail track
See 3.3.

---

## 5. Trains and buses

### 5.1 Train catalogue (US p. 18, 35-37; icon: concentric circles with +)
- **30 passenger train designs, 10 freight trains and 2 monorails**, ordered by speed (slow = omnibus, medium = rapid
  train, fast = express). Selecting one shows model, capacity, fare class, price (price depends on model and number of
  cars). Passenger models in catalogue order: KIHA 40, 201, 415, 205, 211, KIHA 82, 113, 117, 381, EF 6524, 251, 253,
  AR 3, AR 4, SEI 101, SEI 5000, KI 30000, KI 21000, MEI 8800, MEI 7000, T LINER, MTA, 313, HST, TGV-A, RTG, ICE,
  ET 420, LRC, HGe 4/4. Freight: EF 62, EF 65, EF 66, EF 81, EF 200, DD 51, DF 200, ED 75, ED 76 (can run passengers
  and freight), GP 7. Monorails: MONO-A (large capacity, less comfort), MONO-B (faster and more comfortable). The
  manual gives each a one-line description (origin, power system, use); numeric capacity, speed and price are
  **only in the game data** (the figure example: KIHA-40 high-speed passenger variant capacity 230, basic fare 1010,
  price for a 5-car set about 25 million). [N]
- Purchase: open the PURCHASE sub-menu, the inventory shows slots **1-30**; pick a free (not underlined) number, which
  is assigned to the new train; choose number of cars **1-5**; BUY. Selling needs the train not in service. [N]
- Arrange: bought trains wait in a depot. ARRANGE > POSITION: choose the train number, move to the line (satellite or
  arrows), click the exact track block. **Not on a switch, a slope or a station platform.** An arrow shows direction;
  click the opposite arrow to reverse. [N]

### 5.2 Bus catalogue (US p. 23, 37)
- **10 bus models** for passengers only, ordered by capacity and base fare: TYPE-S (economical suburban, capacity 50,
  basic fare 120, example price 125,000), TYPE-M, H-DECK 1-4, SH-DECK, W-DECK 1-3 (best performance). Inventory
  **slots 1-20**; purchase, sale and placing as for trains; **not on a slope or at a stop**. [N]

### 5.3 Schedules (SCHEDULE menu, clockface icon; US p. 18-20)
- Available only after a train or bus has been bought (README). [N]
- **Defaults** for every train: stop **one hour** at each station on its route; at switches always take the most
  direct line. [N]
- Changing the departure time at the origin automatically shifts all later arrival/departure times according to
  speed, route and distance. If a train arrives later than its scheduled departure it waits until the same time next
  day (example: leave 10:00, arrive 11:00 -> stays until 10:00 next day). [N]
- Per station on the list: change **platform** (+/-, only when several platforms exist), **PASS** (run through without
  stopping), **GO** (ignore the one-hour stop rule and use the time boxes), **TURN** (force reversal and return to a
  station already passed), **START** (mark as original departure station), **DELETE** (remove the station from the
  route; use PASS if it cannot be avoided), **INSERT** (add a station after the current one; picked on the city map in
  the lower right; a new station is automatically inserted into all existing routes of that line), **SUSPEND** button
  seen in the dialog, **SPECIAL** (see below). Substituting one station for another only works for stations on the
  same route. [N]
- **SPECIAL**: assign a special schedule that runs only in selected **months** (selected months are green); intended
  for school holidays when regular trains are full; the train circulates only in the chosen months. [N]
- The schedule window shows train name, type, speed, status and a table of stations with arrival/departure times,
  plus monthly passengers, freight, sales rank for the selected station, and a map. Not usable for trains still
  waiting in the depot ("assign to a route first"). Bus schedules work the same way. [N]
- Route/schedule data can be exported as bitmap (BMP icon) for use in Windows paint programs. [N]

### 5.4 Maintenance and depreciation
- The manual mentions train/bus **operating cost and depreciation** in the Report expense lines and that some trains
  need much maintenance (e.g. the 211: light, high maintenance, not for long routes). Rates are **not given**. [N]

### 5.5 Freight vs. passengers
- Freight trains (10 types, ED 76 usable for both) carry raw materials and goods; buses carry passengers only; the
  station info shows **monthly passengers and freight per month**. Raw material flow: see 3.1. [N]

---

## 6. City growth, demand, news and advisors

### 6.1 GROWTH window (US p. 32)
- Opens a statistics panel and stops the clock; lets you **rename the city and the company** (NAME command). [N]
- SIZE (evaluation of five classes: large city, medium city, small city, village, hamlet), TYPE (commercial,
  industrial, tourist, agricultural or residential city; changes with what you build), CITIZENS (population), TUNNELS,
  BRIDGES, AIRPORTS, SEAPORTS (counts), GROWTH (change in inhabitants over the last **18 years**), STATIONS, TRAINS (incl.
  those in the depot), TRACK (total length), BUS STOPS, BUSES (incl. depot), ROUTES, and a DISTRIBUTION diagram of the
  development level of the sectors (primary/secondary/tertiary labelled in the figure). [N]
- Orig-README/main-loop: growth index and town growth tick; the "city type" classification is not located. [C]

### 6.2 Advisors and messages
- Option **Message** (default ON) enables the advisors' suggestion pop-ups; switching it off removes help messages
  ("experienced players only"). [C] (news/event system in main-loop.)
- The CD versions additionally play video messages (James Coburn as chairman Dwight Owens Barnes) and CNN-style news
  (US edition made with CNN Interactive). [K] (videos known; names differ slightly: manual spells "Owens".)

### 6.3 Seasons and calendar effects
- Seasons affect colours of free land and the music; four seasons. [C]

### 6.4 NAME command (US p. 19)
- Rename cities, companies, trains, buses, stations and bus stops. Trains/buses: SCHEDULE > pick number > NAME; stations
  and bus stops: select on the map then click the name box; cities/companies: GROWTH table. The EDIT window is a
  letter grid with Enter, BS (backspace) and CLR (clear) buttons; the keyboard also works. [N]

---

## 7. User interface

### 7.1 Screen layout
- Centre: MAIN MAP (isometric game space). Menus surround it: top = SYSTEM (and status bar with date); right =
  SATELLITE and view icons; left = TRAIN & BUS, BUILD, PROJECT (grey bands) and their sub-menus; bottom = SALES,
  REPORT, SUBSIDIARIES, GROWTH, STOCK EXCHANGE, BANK. [K]/[N] (bottom button order confirmed in orig-README:
  Umsatz, Bericht, Filialen, Wachstum, Börse, Bank.)

### 7.2 Mouse (US p. 5)
- Left click opens a menu (it changes colour when hovered); left click on the same menu name closes it; **right
  click anywhere closes menus and sub-menus**. TRAIN & BUS, BUILD and PROJECT can only be closed by left clicking on
  them. SATELLITE cannot be closed completely. Double click, click-and-drag are used for moving objects. [K] for
  right click closing; the rest [N].

### 7.3 Keyboard (US p. 6)
| Key | Action |
|---|---|
| Alt-1 | open/close TRAIN & BUS |
| Alt-2 | open/close BUILD |
| Alt-3 | open/close PROJECT |
| Alt-4 | SALES (three stages) |
| Alt-5 | REPORT |
| Alt-6 | SUBSIDIARIES |
| Alt-7 | GROWTH |
| Alt-8 | STOCK EXCHANGE |
| Alt-9 | BANK |
| Alt-S | SYSTEM |
| Ctrl-S | open/close SATELLITE (right satellite in dual-window mode) |
| Esc | cancel open menu actions (except TRAIN & BUS, BUILD, PROJECT) |
| Insert / Delete | emulate left / right mouse button |
| Arrow keys | move the cursor progressively |
| Right Shift + arrows | scroll the map area |

[N] (orig-README only lists Ctrl+F10/F11/F12 and Alt+Enter of DOSBox.)

### 7.4 SYSTEM menu (US p. 9-11)
Entries: NEW GAME, LOAD GAME, SAVE GAME, OPTIONS, GAME INFO, GAME SPEED, PAUSE SET, QUIT. Opening it stops the clock. [K]
- **New Game**: lists the available scenarios (maps); also restarts a scenario; the current game is discarded unless
  saved. A disk/drive icon at the left switches the source drive (default C:); [K] (drive selector verified,
  orig-README "Neues Spiel").
- **Load / Save**: 10 slots; list rows show `MAPn Y 001 MON DD hh:mm` (scenario number, year, date, time) [K]; saving
  into an occupied slot permanently overwrites it. A floppy drive (A:) can be selected as save target. [N]
- **Personal save file / encryption**: the manual describes an *Identification* screen (Mr/Mrs, name, forename, address,
  "Personal save file" secret code) so several players can protect their saves with a code, and says to enter the code
  at every start. The **README cancels this option** ("for legal reasons") in the US edition. [X]/[K] (orig-README:
  Identification stores only NAME.DAT.)
- **Options**: Time Display (24 h or AM/PM), Music (4 seasons or silent), Mesh (grid on ground, default ON; each square
  is a unit of measure), Quick Menu (default ON: icon sets replace the TRAIN & BUS, BUILD and PROJECT menus),
  Message (default ON), Day and Night. [N]
- **Game Info**: FULL MAP, RAIL LINES, SCHEDULE: a complete topographic map, an overview of rail/road networks and a
  report of train/bus schedules (can be converted to BMP). [N]
- **Game Speed**: slider; **Pause Set**: auto-stop date; **Quit**: exit to DOS. [K]

### 7.5 Right-side icons (US p. 11-13)
- **SATELLITE**: reduced map of the whole map incl. rail, roads, moving trains/buses and terrain. Opens in sizes
  minimal / medium / maximum (two clicks on the arrows next to the word); maximum shows half the map. A white
  rectangle marks the visible area; a second rectangle follows the cursor; a click moves the view. At minimal size
  bus and train info are not available. **Seek-and-follow**: choose TRAIN or BUS, then a vehicle number, and the map
  centres on it (if it is temporarily off-map the map centres on its next entry point); the panel shows vehicle
  TYPE, SPEED, NOW (e.g. MOVING), PASSENGERS, COST and INCOME. [N]
- **Arrow keys** (8 arrows): four straight and four diagonal; a movement index (default 1, maximum 99, adjustable
  with +/-) sets blocks per click (1 or 8 etc.). [N]
- **BMP**: saves the displayed map area as a BMP file in the game directory. [N]
- **Display indicator** (stacked boxes): switches between normal and **wide/extended** display ("DISPLAY SET: NORMAL /
  WIDE, TWO VIEWS: STANDARD AND WIDE"); all construction still works. [N]
- **Rotation indicator**: rotates the view by 180 degrees to see hidden spots; view only, no construction. [N]
- **Level indicator** (diamond): hides upper levels to see low buildings, sets the height for laying rail/road, and
  chooses the underground level (up to 13 above, 3 below). [N]
- **Telephone icon**: shows the player's ID code and performance (score) code for the US "World's Best Manager" contest. [N]
- **Two-boxes icon**: split the main screen into two map parts with a second SATELLITE; no SALES menu and no
  construction on the right half while split. **Single-box icon** returns to one view. [N]
- **Hourglass**: high-speed mode (2). [C]

### 7.6 Left and bottom menus
- TRAIN & BUS menu items (Fig. 14): LINE CONST., ARRANGE, PURCHASE, STATION, SCHEDULE (trains); ROAD CONST., ARRANGE,
  PURCHASE, BUS STOP, SCHEDULE (buses). Opening the menu does not stop the clock, opening one of the 10 sub-menus
  does. [N]
- BUILD and PROJECT: see 3. Bottom menus: see 1.4-1.7, 6.1. [K]

### 7.7 Online contest (US edition only)
- US players could submit an ID code first and then the score (README: wrong order is not registered) to a paid
  phone line (0.85 dollars/minute, callers at least 18 years). Score and ID are shown by the telephone icon; players
  must have played long enough to be ranked. [N] (service long defunct; a remake can show the codes or omit them.)

---

## 8. Maps and scenarios

Ten scenarios, sorted by increasing difficulty in the US manual (US p. 7-8); the order equals the CD folder order
`MAP01...MAP10` **[K]**:

| # | Scenario | Setup and goal (summary of manual text) |
|---|---|---|
| 1 | Berlin | after the Allied withdrawal large plots and buildings are free; little money and few subsidiaries; speculate in land and shares, buy competitors out or absorb them and build a giant trade and industry complex |
| 2 | Goteborg | almost no flat land; the existing rail line is unprofitable and does not serve the people; redesign lines and routes; elevated stations and tunnels are the only way to expand; underground work is extremely costly; create jobs and tourism, cover the accumulated deficit (DE: first remove the deficit, then develop the town) |
| 3 | Seattle | two separate development areas split by an arm of the sea; the connecting strip is too narrow for all transport links: use bridges or tunnels. README: replaces Tokyo; map is almost empty, goal is to make it as big and trendy as today's Seattle |
| 4 | Barcelona | industrial potential linked to harbour and rail; develop industry in the north-west, buy property in the city centre; take majority holdings in Euro Steel, Kyonera and Morlin |
| 5 | Vienna (Wien) | not in a crisis but sluggish; mountains in the west are ripe for development; first optimise the city rail net (simplify, it is too complex) to finance expansion outside, then industrial areas, trade, tourism (ski resorts) |
| 6 | Moscow | collapsed economy, huge debts, weak demand; Western banks grant a **3-year** loan; renew rail and road, build modern industry, take over and fix loss-making companies, create trading centres; repayment instalments are a constant problem; minimise taxes by investing; use the stock exchange |
| 7 | Paris | tourism: acquire the **five largest exhibition halls** (DE: five biggest; US: "showrooms") and build more at good spots; build lodging, transport and restaurants so investments pay |
| 8 | London | old underground drains the economy; renovate lines, buy modern railcars, fit timetables to homes and workplaces; own a presence in "the City" in the east |
| 9 | Cayman Islands | very high debt due within **3 years**, almost no assets; set up income sources fast (cost-effective rail/road, industry, residential, retail, leisure) |
| 10 | Washington, D.C. | the group manages the metro (lines/stations exist, subsidiaries own parts, the group takes a large share of revenue) and plans a bus network (stop sizes/locations, models, timetables); real estate and stocks help repay loans |

- All US-manual scenario pages stress the same global loop: build rail/road, develop the area, earn money, repay the
  bank, invest in shares and property. [N]
- DE booklet (pp. 22-29) lists the same ten **but contains Tokyo instead of Seattle** (see Contradictions). Tokyo
  (not in the game): control of Japanese corporations via the Nikkei index (Sany, Entendo for consumer electronics;
  Toyota and Steel Corp. for industry) with an existing empire. [X]
- Map list vs. files: the CD map names Berlin ... Washington D.C. in [`original/README.md`](../../original/README.md)
  agree with the manuals except Seattle (see 8.1). [K]

### 8.1 Seattle vs. Cleveland
orig-README: MAP03 "SEATTLE" is identical to the floppy's CLEVELAND. The US manual's Seattle text (two areas
separated by an inlet) and the README's Seattle text ("virtually empty map") are both written about the same map
slot; the README overrides the manual text. [N]

---

## 9. Differences between the German and US material

| Topic | German booklet / German CD | US manual / README |
|---|---|---|
| Content | install, troubleshooting, 10 scenario texts | full rules manual (40 pp.) + README |
| Scenario #3 | Tokyo (booklet) while the German CD contains Seattle | Seattle (README: replaces Tokyo) |
| Scenario order | Berlin, Goteborg, Wien, Moskau, Barcelona, London, Tokyo, Kaiman, Washington, Paris | by difficulty: Berlin, Goteborg, Seattle, Barcelona, Vienna, Moscow, Paris, London, Cayman, Washington |
| Scenario wording | Barcelona stock goals as bullets; Paris five exhibition halls; London: Royal wish for an underground worthy of the city | essentially the same facts, shorter |
| Install dir | `C:\INFOGRAM\NETWORKS`, start command `A4` | `C:\IMOTION\CEO`, start command `CEO` |
| Launch switches | `/LOW` (lower resolution so the intro videos play), `/C` (no sound, less memory) | `/C` (no sound), `/NV` (no videos) |
| Windows | WINSTALL, icon group INFOGRAMES, no music under Windows | silent version under Windows (intro only) |
| Contest | none | online "World's Best Manager" via phone line (US only) |
| Currency | DM | dollars |
| Credits | Infogrames Entertainment, Cologne | I-Motion / Artdink, made with CNN Interactive |

---

## 10. README (US CD) last-minute changes (part A)

1. Memory requirements to avoid crashes: at least 570 KB (583,680 bytes) conventional memory, 4 MB RAM with 2.7 MB
   free EMS, a VESA-compatible video card and driver, Microsoft-compatible mouse (same as DE p. 2, 14). QEMM
   "stealth" must be off; Windows: same limits after loading Windows. [N]
2. `CEO /C` disables digitised sound (frees memory), `CEO /NV` disables the video clips (CD drives below 250 KB/s
   cannot play them). [N] (orig-README documents `/C` and `/D<x>` of `_.EXE` only; `/NV` and `/LOW` belong to the
   launcher.)
3. Before using the online contest play long enough to be ranked. [N]
4. Under Windows only a silent version (intro still has sound). [N]
5. The Identification menu was changed: the **personal save file option was removed**, so one user can access
   another user's saves on a shared computer. [N]
6. **SCHEDULE sub-menu is not available until a train or bus has been bought.** [N]
7. **Maximum loan = 70 % of assets, including loans already taken.** [K] (70 %; "including" is new.)
8. The phone icon opens a menu showing the personal ID code and the current score; send the ID first, then the score. [N]
9. **Tokyo scenario dropped and replaced by Seattle** (almost empty, few buildings and population). [N]
10. Two bonus demos (Prisoner of Ice, Chaos Control) were added to the CD. [N, irrelevant]
Part B (about 1,900 lines) is general PC memory-management help; no game facts.

---

## 11. Contradictions and discrepancies

1. **Tax estimate date**: the manual says the tax estimate appears on 1 March and is charged in June; code
   analysis (orig-README, main-loop) fixes the amount in April (fiscal year start) and pays it on 1 June. The
   fiscal year (1 April to 31 March) agrees. Likely the manual simplifies; verify what the Sales window shows in March.
2. **Loan limit**: manual p. 6 says credit is limited to the equity; the Bank chapter and README say 70 % of assets.
   orig-README uses 70 % of AKTIVA. The 70 % rule is the one in effect; "equity" is a loose description.
3. **Loan interest**: manual says the rate varies with term and economy; orig-README states 8 % for all terms 1/2/3
   years. Test in other economic states (the economy index `DS:0x1C00` random walk in main-loop).
4. **Property tax**: manual calls it "tax on land owned" (Sales window) and "miscellaneous taxes: estimated tax on
   assets" (Report); code: wealth tax = 5 % of land + buildings + branches (not vehicles, shares, cash). The
   manual's "land" label is a simplification, not a contradiction of the formula.
5. **High-speed mode exit**: manual says right click; code and orig-README say Esc. Both may work.
6. **Personal save file**: manual describes it; README of the US CD says it was removed. The German CD's
   Identification screen has title/name/address only. German build status unknown.
7. **Seattle/Tokyo**: German booklet describes Tokyo, the German CD contains Seattle; US manual describes Seattle
   (two areas) while README describes an almost empty map.
8. **Chairman name**: manual spells "Dwight Owens Barnes"; orig-README writes "Dwight Owen Barnes".
9. **Super project name**: text "Starlight", figure label "EURO-TGV / TGV EUROPE"; the German build calls the two projects
   HGV and SCHWEBEBAHN, the English floppy build EURO-TGV and MAG-LEV ([`super-projects.md`](super-projects.md) 1). The
   "halt when a competitor builds on the path" is the build step's blocked-cell retry (super-projects.md 5.3).
10. **Station size limit**: the manual says expansion at most twice; sizes and the "large vs small" rules apply to
    city stations only; country stations keep their size.

---

## 12. Open questions for reverse engineering

Rules the manuals mention that we have not yet located in the code (candidates for the next work packages):

1. **Win condition and score**: nothing numeric in the manuals; find the game-end check beyond year > 999 and cash
   (check_game_end), exit codes 2 (lost) and 3 (won) in `A4.BAT`, and the contest score formula (ID code and
   performance code, telephone icon).
2. **Bankruptcy rules**: negative cash (Sales window), unpaid loan payment, tax exceeding cash. Where is the
   threshold evaluated and which flag does it set?
3. **Loan rate formula** (term and economy), minimum loan 10.00, monthly instalment calculation, whether existing
   loans reduce the 70 % limit, number of loan slots (5 found).
4. **Tax base**: does the 50 % apply to sales gains (land, shares, subsidiaries) the same way as to operating profit?
   Where is the Sales window's "taxes" estimate computed (manual says March)?
5. **Vehicle data tables**: capacity, speed, fare, price, running cost and maintenance of 30 passenger + 10 freight
   trains, 2 monorails and 10 buses; depreciation rule; location in the data files.
6. **Schedule engine**: default one-hour stop, PASS/GO/TURN/START/INSERT/DELETE/SUSPEND semantics, platform choice,
   waiting until next-day departure, SPECIAL months, behaviour of freight vs passengers; file `AS/AT/AP.DAT`?
7. **Passenger and freight generation, fare and revenue per trip**, station revenue (advertising, shop rent) by size and
   desirability.
8. **City growth and classification**: size classes (large city/.../hamlet), type (commercial/industrial/...),
   growth over 18 years, distribution diagram, influence of large vs small stations; how new buildings choose plots
   (`town_growth_tick`).
9. **Raw materials**: warehouses, factory output, import via freight trains and ports; building cost in materials.
10. **Construction validity rules**: station restrictions (5 straight blocks, no curve/slope/switch), crossing rules,
    bridge only level 0 over water, tunnels, 3 underground and 13 above levels, no diagonal roads, airport needs 128
    blocks and one per map, port max 5, subsidiaries max 512, monorail platform-5 rules.
11. **Super projects**: staged construction, cost estimate components (right-of-way, R&D, foundations, infrastructure,
    misc), halting when a competitor builds on the path, no cancelling.
12. **Competitors**: how rival companies buy land, build and halt construction; subsidiary sale/purchase offers and
    commissions.
13. **Stock market**: commission rates, weekly volume (4-10 % found), dividend amount, trend model, the 13-week graph
    and previous-week comparison, orders executed at 15:00/16:00 (main-loop steps 14-15).
14. **Pause Set** UI and the stored date (`DS:0x0FD2...0x0FD8`): confirm it matches this feature.
15. **Quick menu, Mesh, Message, Day and Night** option storage (saved in savegame or settings?).
16. **Vehicle follow/seek** via the satellite and the vehicle info panel (TYPE, SPEED, NOW, PASSENGERS, COST, INCOME).
17. **Wide display** ("DISPLAY SET NORMAL/WIDE") and dual-map mode: how the original redraws the map and the second
    satellite, for the modern widescreen port.
18. **Bank hours vs weekday**: our flag at `[0x619C]` only covers hours; confirm the Monday-Friday and holiday check
    for bank and stock exchange (message 6+flag).
19. **Fast-forward**: right-click exit and what happens to pending messages.
20. **Launcher switches** `/LOW` and `/NV` (Borland launcher), `/C` in `_.EXE` (known); the DE booklet text of error
    messages (MEMORY 00/01, MOUSE 00/01, VIDEO 00/01, FILE 00/01) as a list of original error codes for the remake's
    diagnostics.
21. **Season effects on land colour**, music per season (four tracks) and the day/night palette steps: data in
    `.COL/.PAL`.
22. **Level indicator mapping** between level numbers (L12 ... L-3) and height units shown (+48 ... -8).
23. **BMP export** format of the map screenshot.

Not analysed: the code sheet and warning leaflet scans of the German box (copy-protection material, no rules).

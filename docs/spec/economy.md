# Economy: money, balance sheet, taxes, bank, year end (German CD build)

Work package M4 RE (`docs/plan.md` M4, `docs/roadmap/dependencies.md`). Behaviour description in our own words
(clean-room rule, ADR 0009). Source: static analysis of `_.EXE.orig` (sha256 `1348…f1ccd`, Ghidra text export +
capstone), the snapshot `m3-berlin-start` (new game *Berlin*, 1 April year 1, 10:00) and Unicorn runs of the original
routines on that snapshot (`original/tools/oracle/`), 2026-12-04.

Markers: *(code)* read from the code, very likely right; *(guess)* interpretation; *(manual)* from
[`manual-rules.md`](manual-rules.md); *(verified: snapshot)* value checked in a memory snapshot; *(verified: oracle)*
the original routine was run in the Unicorn emulator against the formula on random inputs (count given) and matched
every time. Nothing in this file was checked by playing in DOSBox yet (see *Requested in-game checks*).

Conventions as in [`main-loop.md`](main-loop.md): image offset = file offset − 0x5E00; Ghidra `SSSS:OOOO`;
`DS:X` = DGROUP (Ghidra `7448:X−0x40`). Some variables live in two far data segments reached through the segment
table (`mov es,[DS:61xx…6Exx]`): Ghidra **`5c31`** and **`6a1a`** (in the snapshot `5c31` = run-time `0x4DD4`,
`6a1a` = `0x5BBD`); those are written `5c31:X` / `6a1a:X`. All money is **i32 in units of 10 DM** ("units") unless
stated; the UI shows units × 10. Divisions truncate toward zero (MS C `ldiv`/`idiv`).

## 1. Game speed and clock (summary)

Fully specified in [`main-loop.md`](main-loop.md): one tick = one main-loop pass = 1/312 game hour; speed
(`DS:0x0FAA`, 0…80, *Spieltakt*) only adds a CPU busy-wait and **does not change any simulation result**; fast-forward
mode sets speed 80. Nothing in the economy depends on speed or real time; the only randomness in this file is the
economy-index drift (section 10). All economy jobs run at **sub-tick 0** of an hour, inside `sim_hourly`
(`1177:177e`) or `sim_daily` (`408a:0120`, hour 0), and `check_game_end` (`1177:1b0e`) runs later in the **same tick**.

### Money schedule *(code)*

| When (game time) | Routine | Effect |
|---|---|---|
| every tick | `vehicle_step` `4390:00e4` → `408a:0abc` / `408a:0b10` | fares, freight income and running costs per vehicle (section 4) |
| 0:00 daily | `sim_daily` | day 1: monthly subsidiary income, monthly asset valuation; 1 April: fiscal year end (section 7); every day: roll day accounts, station upkeep, **balance sheet** `1177:2a52` (section 5) |
| hourly from day 20 1:00 | `land_valuation_row` `1177:3758` | one map row per hour; after row 127 (day 25, 08:00) the land value is replaced (section 6) |
| 09:00 daily, sub-tick 0 | `tax_payment_9h` `408a:0084` | tax due cleared outside April–June; **1 June: tax paid** (section 8) |
| 10:00, weekday 1 (Tuesday) | `2696:0602` | random stock-market event (M7) |
| 10:00, 1 July | `finance_10h_dividends` `4178:02c2` | **dividends** (section 9.6) |
| 11:00, day 24 | `finance_11h_interest_loans` `4178:039e` | **deposit interest** (section 9.5) |
| 11:00 daily | same | loan reminder 14 days before maturity; **loan repayment** on the due date (section 9.4) |
| 22:00 daily | `economy_index_drift` `4178:0100` | economy index random walk (section 10) |
| start of every hour | `check_game_end` `1177:1b0e` | win / bankruptcy / cash milestones (section 11) |

Correction to `main-loop.md`: the 10:00 market event runs on **weekday 1 = Tuesday** (weekday 0 is Monday, verified
there), not Monday *(code)*.

### Day type `calendar_day_type` `1177:244c` (0:00, stored in `5c31:DDB4`) **(verified 2026-12-05: lock-step run, section 12 / city-and-market.md 11)**

Evaluated in this order, later rules overwrite earlier ones (m = month, d = day, w = weekday, 0 = Monday):

1. type = 0 (working day).
2. Fixed holidays: the two signed bytes per month at `DS:0x3296 + 2(m − 1)` (EXE data: January 1, 0; December 25,
   26; all other months 0, 0, which never match a day) — d equal to either byte → 2.
3. Mondays (w = 0) → 2 when m = 4 and 14 ≤ d ≤ 20, m = 5 and 1 ≤ d ≤ 7, m = 5 and 24 ≤ d ≤ 30, or m = 8 and
   24 ≤ d ≤ 30 (Easter, May Day, Whit and August bank-holiday Mondays as date windows).
4. w = 6 (Sunday) → 1; w = 5 (Saturday) → 6.
5. m = 1 and d ≤ 3, or m = 12 and d ≥ 26 → 4 (New-Year period). **Not in the US CD** (`1178:2450`, issue #280,
   verified): there 1 January and 26 December stay 2 and the other days of the period are working days (17.1).
6. If the result is 2, a music change is requested (`DS:0x2A86` = 8, CD audio; no simulation effect; the US CD
   requests it only at speed ≤ 61).

Only type 0 is a working day (stock prices at 04:00, exchange and bank open, transport day tables). Rules 2 and 3 were
missing from the remake: Como's lock-step run diverged on Monday 14 April year 1 (a type-2 holiday in the original).


## 2. Cash

- **Cash** `DS:0x1178` (i32, units) *(verified: snapshot; README)*.
- Most bookings go through a **saturating add** `1177:2e92` (`*p += v`, result clamped to
  **[−1,000,000,000, 2,000,000,000]** units) *(code)*. Used by: income/expense bookings (section 4), the loan payout,
  and the asset sums of the monthly valuation.
- **Plain i32 add/sub without clamping** *(code)*: deposit interest, dividends, the June tax payment and the loan
  repayment.
- `check_game_end` also contains a clamp to 2,000,000,000, but it is **unreachable**: cash ≥ 1,900,000,000 wins first
  (section 11). The effective 20-billion-DM cap is the saturating add *(code)*.
- **Affordability check** `1177:2ee0(price)`: if cash − price < 0, show message `0x0C` and refuse. Used before
  construction, purchases, station work (callers `2282`, `3465`, `3c1f`, `454e`, `5051`) *(code)*.
- **Low-cash warning** `1177:2f1a(price)`: if cash − price < 100,000 units (1 million DM), message `0x35` (speaker
  `0x21`; the signed 32-bit remainder, so a negative one warns too; a second branch for < 50,000 → `0x36` can never be
  reached) *(code; German and US CD, the floppy's routine is an empty `retf`)*. Its only caller is `2142:0a9c`, which
  `2142:000a` runs after **choosing a tool** (event `0x100 + k`, window drawn) for every tool but the two schedule
  tools (4, 9): price = (sum of the tool's `DS:0x3DC4[k]` price words from `DS:0x0F02`) / count × 1000 (the **mean**
  word × 1000, so it is not the price of the selected variant; 1 for a tool without words). The warning is a message
  box, so it only shows with the NACHRICHT option on. OpenA4 (`city::low_cash_warning_due`, issue #282) does the
  same for every edition except the English floppy (`CurrencyRules::low_cash_warning`).
- Bankruptcy is decided only by cash ≤ 0 at the start of an hour (section 11).

## 3. Accounting data layout *(code; values verified: snapshot)*

### 3.1 History arrays (day / month / year)

Seven arrays, each 3 periods × 12 entries of i32: address = base + 0x30 × period + 4 × age; period 0 = day,
1 = month, 2 = year (fiscal); age 0 = running period, 1…11 = previous periods.

| Base (DS) | Content |
|---|---|
| `0x10B2` | cash at the start of the period |
| `0x142C` / `0x14BC` / `0x154C` | income, category 0 (trains) / 1 (buses) / 2 (subsidiaries) |
| `0x11C4` / `0x1254` / `0x12E4` | expenses, same categories |

Roll `accounts_roll(period)` `408a:087c`: for all seven arrays shift ages 0…10 to 1…11, clear age 0 of the six
income/expense arrays and set age 0 of the cash array to the current cash. Called with period 0 every day at 0:00,
period 1 on day 1, period 2 on 1 April *(code)*.

### 3.2 Fiscal-year scalar sums (cleared on 1 April)

| DS | Meaning | Written by |
|---|---|---|
| `0x15DC` | income: sales gains (subsidiary sales) | `5388:1ab8` *(code; land/stock sale gains do not go here, guess: they are not booked as income)* |
| `0x15E0`, `0x15E4` | never written except load/clear; **not** part of the revenue total | — |
| `0x15E8` | income: interest and dividends | `4178:02c2`, `4178:039e` |
| `0x1374` | expense booked by construction at `2282:0cab` *(guess: public buildings / "Various")* | `2282:04d6` |
| `0x1378` | expense: fees and commissions | stock trades `518d:1082`, `518d:12fc`; subsidiary trades `5388:1891`, `5388:1ad3` *(share sale books 35 % of the value here on top of the 1 % fee: verified in game 2026-12-05, Alitalia 4330 shares / 52,826 units: buy +528, sell +528 +18,489 = 7 × value / 20)* |
| `0x137C` | expense: loan interest | `loan_take` `58ff:0788` |

### 3.3 Balance-sheet columns (fiscal month)

Five series of 12 i32 columns, index **col = 11 − ((month + 8) mod 12)** (`fiscal_month_column` `1177:2a26`):
April = 11, May = 10, …, March = 0. (`1177:2a3e` gives the fiscal month number 1…12.)

| DS | Series |
|---|---|
| `0x1148 + 4·col` | AKTIVA (total assets) |
| `0x1194 + 4·col` | total expenses, fiscal year to date |
| `0x1384 + 4·col` | VERBINDLICH (liabilities) |
| `0x13C4 + 4·col` | KAPITAL (equity) |
| `0x13FC + 4·col` | total revenue, fiscal year to date |

Each column holds the value of the last daily recompute in that month (the report graph). On 1 April columns 0…10 of
all five series are cleared; column 11 is overwritten the same day.

### 3.4 Scalars

| DS | Meaning |
|---|---|
| `0x117C` | lowest cash seen at the daily recomputes since the last interest payment (0 = none yet) |
| `0x1180` / `0x1184` / `0x1188` / `0x118C` / `0x1190` | asset values: land, buildings (stations/stops), vehicles, subsidiaries, shares |
| `0x1380` | fiscal-year-to-date profit (revenue − expenses) |
| `0x13B4` | loans (sum of the 5 loan slots) |
| `0x13B8` / `0x13BC` | income tax / wealth tax (running estimate) |
| `0x13F4` | Stammkapital (share capital; constant during play) |
| `0x13F8` | profit (retained) = KAPITAL − Stammkapital |
| `6a1a:0x64CA` | tax due (fixed on 1 April, paid 1 June) |
| `0x1A76 + 2·i` | shares held of company i (u16, 36 companies); `0x1ABE` = total shares held |
| `0x16CE + 0x1A·i` | share price of company i (u16); `+2` = last Saturday's price (`+2…+0x18` = prices of the last 12 Saturdays, [`city-and-market.md`](city-and-market.md) 4.1) |
| `0x1B60 + 4·k`, `0x1BA0 + 4·k`, `0x1BE0 + 2·k` | loan slot k = 0…4: amount, due date, interest rate (section 9) |

The README memory table (AKTIVA `0x1174`, VERBINDLICH `0x13B0`, KAPITAL `0x13F0`) shows column 11, i.e. April only.

## 4. Bookings: what changes money *(code)*

- `book_income(cat, v)` `1177:2d12`: cash += v (saturating), and v is added (saturating) to age 0 of the day, month
  and year income arrays of category `cat` (0 trains, 1 buses, 2 subsidiaries).
- `book_expense(cat, v)` `1177:2dc0`: cash −= v, v added to the three expense arrays of `cat`.
- `vehicle_book_income/expense(cat, v, slot)` `408a:0abc` / `408a:0b10`: as above plus a 16-bit per-vehicle daily
  counter (bytes `+0x37/0x38` income, `+0x39/0x3A` cost of the 64-byte vehicle record at `5c31:0x8A00`); the counters
  are cleared at 0:00. Called from `vehicle_step` (fares, freight, running costs: M6).
- **Daily station upkeep** (in `sim_daily`, every day 0:00, before the balance sheet): for each of the 60 station
  records (`5c31:0x7C08`, stride 0x3C, active if byte 0 ≠ 0): cost 3 units if the size class (`+3` bits 4–6) < 4,
  else 5; +3 if bits 4–5 of byte `+0x3A` are both set; +3 if bits 2–3 of byte `+0x3B` are both set; booked as
  expense category 0. For each of the 40 bus-stop records (`5c31:0x04C4`, stride 0x34): 1 unit, or 2 if the size
  class is ≥ 4, category 1 — **quirk:** the size class is read from the *station* table with the stop's index
  *(code; total verified: snapshot, Berlin 33 stations = 152 units/day = the day's expense at 0:00)*.
- **Monthly subsidiary result** (day 1, 0:00): for each of the subsidiary categories **1…20** and each object of the
  category (counts `DS:0x15FE + 2·cat`, first index via `1177:27b0`, coordinates `6a1a:0x5D98/0x5F9C`; the loop
  tests first index ≥ 0 **and category > 0**, so category 0 gets no result and no counter step, *verified:
  lock-step, Seattle/Vancouver*): a yearly
  turnover figure T is computed (`1bba:135e` for categories 11 and 20, else `1bba:0a3a`; 4.1); if T ≥ 0:
  m = T / 12, the object's counter `6a1a:0x9364` += m + 1, margin r = m × pct(cat) / 100 with pct from the byte table
  `DS:0x3E03 + 2·cat`; book_income(2, 100·m) and book_expense(2, 100·(m − r)), i.e. net +100·r *(code)*.
- Other bookings (call sites of `book_income`/`book_expense`, meaning partly *guess*): `1b60:0046`, `3465:000e`,
  `3c1f:0f8a`, `41ce:06ee`, `454e:0b3c`, `4fa9:03ba`/`42b4`, `4fa9:0696`, `5051:003c`, `5051:0918` (stock orders at
  15:00/16:00), `2282:04d6` (construction), `5388:167a` (subsidiary trade). Land purchases/sales change
  `0x1180` directly (`2282:2f5e`), stock trades recompute `0x1190` (`518d:088c`).

### 4.1 Turnover of the marina (11) and the large Bürohaus (20) `1bba:135e` *(verified: oracle `test_135e.py`, 3,000 random cases, categories 11/20 and 18/19, all MA states)*

Block nibbles c0…c5 of the cell, w = `DS:0x1630[c]` (w[11] = 66, w[20] = 85), S = city size, I = economy index:

```
V = ((w·(c5 + 10)) / 4 + c5) · (S + 5)              # as 1bba:0a3a
V = V / 6 · (I / 2) / 50
c = 11:  V = V · c1 / 8;                                F = 100
else:    V = (MA built == target) ? V · c2 / (2·(24 − c)) : 0      # c = 20: / 8
         V = V · ((MA & 7) + 3) / 8;                    F = 492
T = V · F / 100 / 4
```

Differences to `1bba:0a3a`: **no month dependence** (the marina earns the same all year), **no news-flag
adjustments** (the flags 253D/253E/2545 that cut tower turnover do not apply), no size factor f; the large towers use /8
instead of /3 in the storey term and 492 % instead of f (100…129 %): the factor after V is 2.5–2.8 x category 18 and
1.8–2.0 x category 19, and V itself uses w[20] = 85 against w[18] = 13, w[19] = 21. Monthly booking as for all
categories (m = T/12, net income 100·m·pct/100, pct `DS:0x3E03 + 2c`: c11 = 34 %, c20 = 42 %).

## 5. Daily balance sheet `balance_sheet_update` `1177:2a52`

Runs at the end of every `sim_daily` (0:00) and once more inside the 1-April block. With col = column of the current
month *(code; tax part verified: oracle 10,000/10,000 in M1.4; all identities below verified: snapshot)*:

1. revenue[col] = year income cat 0 + cat 1 + cat 2 (period 2, age 0) + `0x15DC` + `0x15E8`
2. expenses[col] = year expenses cat 0 + 1 + 2 + `0x1374` + `0x1378` + `0x137C`
3. ytd profit `0x1380` = revenue[col] − expenses[col]
4. AKTIVA[col] = cash + land + buildings + vehicles + subsidiaries + shares
5. income tax `0x13B8` = max(ytd profit, 0) / 2 + 10 (minimum 10 units = 100 DM)
6. wealth tax `0x13BC` = (AKTIVA[col] − shares − vehicles − cash) / 20 = 5 % of land + buildings + subsidiaries
7. VERBINDLICH[col] = wealth tax + income tax + loans
8. profit `0x13F8` = AKTIVA[col] − VERBINDLICH[col] − Stammkapital; KAPITAL[col] = profit + Stammkapital
9. min-cash tracker: if `0x117C` = 0 or cash < `0x117C`, then `0x117C` = cash.

All sums are plain i32 (wrap on overflow, no clamping). Example (Berlin start, *verified: snapshot*): land 847,700,
buildings 7,320,000, vehicles 2,664,000, cash at 0:00 12,499,848 → AKTIVA 23,331,548; ytd profit −152 → income tax
10; wealth tax 408,385; VERBINDLICH 408,395; Stammkapital 25,961,991 → profit −3,038,838.

## 6. Asset valuation *(code; formulas for land, subsidiaries and vehicle prices belong to M6/M7)*

`assets_monthly_valuation` `408a:0b64`, day 1 at 0:00 (before the day's balance sheet) and at new game:

- **shares** `0x1190` = Σ held[i] × price[i] (36 companies, u16 × u16, saturating sum); `0x1ABE` = Σ held[i].
  Also recomputed after every stock trade (`518d:088c`). *(Snapshot: 6,000 A-IV shares bought on 1 April 10:00 are not
  yet in `0x1190`, consistent with this timing.)*
- **loans** `0x13B4` = Σ of the 5 slot amounts.
- **land** `0x1180` = the last completed land valuation `0x15EE`. The valuation (`land_valuation_row` `1177:3758`)
  starts on day 20 (`DS:0x15EC` = 1, sum `0x15EE` = 0) and processes one of the map rows per hour (**rows 0…126 only; row 127 is never valued**, quirk (verified, see [`city-and-market.md`](city-and-market.md))); it counts only flat
  cells (four equal corner heights) that belong to the player (cell-type/track tests, *guess*) and adds the land price
  `2142:0b6c(cell)` (M7). After the last row `0x1180` = sum. Buying or selling land adjusts `0x1180` immediately.
- **buildings** `0x1184` = Σ over active stations of 120,000 units (size class < 4) or 240,000 (≥ 4), ×3 if bit 12 of
  the word at `+0x3A` is set, else ×2 if bit 6 is set; plus per active bus stop 2,575 units if the low 4 bits of
  `+3` are non-zero, else 575.
- **vehicles** `0x1188` = Σ over vehicle slots 0…49 (`5c31:0x8A19 + 0x40·n` = model id, 0 = empty — note: 50 of the
  52 slots) of `vehicle_book_value(model, n)` `1177:386e`, n = the number of cars, **record byte `+0x17`**
  (`408a:0b64` reads `ES:[0x8A2F + 0x40·slot]`; the record base is `5c31:0x8A18`, so +0x17, not +0x2F; transport.md 4.1)
  *(static-read; the price cross-checked with the catalogue)*: v = price(model) × (n − 2) / f, f = 3 for model < 33
  else 6; v = (v + price) × 333 / 4, which is **exactly the current purchase price** of that model with n cars
  (KIHA-40, p = 1680, 2 cars: 139,860 units = 1,398,600 DM). **Vehicles never depreciate.** If `DS:0x1084` ≠ 0,
  v = v × 6 / 10 (quirk: `DS:0x1084` is the train dialog's **sell mode** flag, so the asset value is 60 % while that dialog is in sell mode, see [`transport.md`](transport.md) 6.1). **The flag stays set after the window closes** (nothing resets it; only the buttons 0x3EF / 0x3F0 of `33d2:0006` write it, opening the window does not), so the valuation counts 60 % from the first sale until the next time the train window is put back in buy mode; CD maps 8 and 10 ship the flag set (AV word `0x130` = 1), so there the vehicles count 60 % from the new game until the first train purchase *(verified: lock-step, map 10 1 May 863,218 = 100 % after a train bought on 1 April, #352)* *(verified: oracle, Berlin / Wien / Barcelona 1 June, vehicle assets 2,327,370 instead of 3,878,950, #248)*. Remake: `vehicle_sell` of a train slot sets `vehicle_value_discount`, `vehicle_buy` of a train slot clears it (refused or not; free editor trades, buses and malformed slots leave it); the fix `fix.economy.vehicle_value_sell_mode` (on in Modern) ignores it. Pressing the mode buttons without trading is not modelled. price(model) = u16 table at `DS:0x00EA + 2·model` *(verified: oracle 2000/2000)*.
- **subsidiaries** `0x118C` = Σ over all subsidiary objects of 25 × V, V = `2142:11f4(cat, 5, N, P)` with N = the
  object's counter of this fiscal year `6a1a:0x9364` (negative → 1) and P = last year's counter `6a1a:0x9764`
  (negative → 0) — **not** a turnover — adjusted by the economy phase `5c31:0xDE84`: phase < 2 → V − V/4, 2–3 →
  V − V/10, ≥ 4 → V + V/5 ([`city-and-market.md`](city-and-market.md) 3.4) **(verified 2026-12-05: Como start
  120,865,375 recomputed exactly from the counters)**.

## 7. Fiscal year end: 1 April, 0:00 *(code; loss case verified in game 2026-12-08)*

In game (vanilla headless DOSBox, Berlin, clock poked to 31 March 23:00 of year 4): at 0:00 the loss cover "Schwere
Verluste für A IV-Gruppe" (news 0x74; P = 74,498 − 187,151 = −112,653 units < 0), then the annual report windows
(KURZFRISTIGE GEWINN −1,126,530 DM = P); markers poked into columns 0…10 of all five balance-sheet rows during the
report were 0 afterwards, column 11 restarted and the tax due became VERBINDLICH[11] − loans (393,470). The advisor
text was not shown (NACHRICHT off); the profit variants (text 0x6E / news 0x36, text 0x6F) were not provoked
*(code)*.

The fiscal year runs **1 April – 31 March** *(manual, code)*. Order inside `sim_daily` on 1 April:

1. Day-1 jobs: monthly subsidiary result, `assets_monthly_valuation`.
2. Unless `DS:0x255A` ≠ 0 (set while a new game is initialised, and from the program start until the first new game,
   12 step 2: a game loaded before that **skips this whole step every 1 April**, *quirk*,
   `fix.economy.report_after_load`): copy each subsidiary's counter
   `6a1a:0x9364` to `6a1a:0x9764` (last year), run `balance_sheet_update` (column 11 now holds the **closed fiscal
   year**), open the annual report windows (A4.FMT records 0x4A, 0x4D, 0x49, 0x4C, 0x4B) and an advisor message
   (portrait 0x21): last-year profit P = revenue[11] − expenses[11]; P < 0 → text 0x6D + news 0x74; P ≥ expenses[11] / 10
   → text 0x6E + news 0x36; otherwise text 0x6F. Then the report screen `2767:036a`; afterwards the subsidiary
   counters are cleared.
3. Every day: clear per-vehicle daily counters, `accounts_roll(0)`; weekday 5: `2696:0002`; day 1: clear monthly
   station/stop counters, `DS:0x15FC` −= 3 (min 0), `accounts_roll(1)`.
4. April only: `accounts_roll(2)`; **tax due** `6a1a:0x64CA` = VERBINDLICH[11] − loans (= income tax on last year's
   profit + wealth tax on the current assets); keep last year's city statistics (`DS:0x1678…` → `0x167A…`, 17 words:
   the live population `0x1678` becomes last year's value; **not** gated by `0x255A`, so it also runs at a new game,
   *verified: lock-step, Berlin 5 years*); clear
   balance-sheet columns 0…10 and the fiscal-year sums `0x15DC/E0/E4/E8`, `0x1374/78/7C`.
5. Station upkeep, `balance_sheet_update` (column 11 restarts with the new year).

There is **no other year-end effect** (no dividends paid by the player, no depreciation step, no automatic loan
interest). Year 1000 (after year 999) ends the game (section 11).

## 8. Taxes *(code; verified: oracle + snapshot)*

- **Income tax** = max(fiscal-year-to-date profit, 0) / 2 + 10 units. The profit base is revenue − expenses as in
  section 5: it includes subsidiary sales gains (`0x15DC`), interest and dividends, and charges fees and loan
  interest; land and share sale proceeds are not part of it *(code; manual says real-estate gains are taxed at 50 %
  — not found in code)*.
- **Wealth tax** ("Vermögensteuer", manual: tax on land / assets) = (land + buildings + subsidiaries) / 20.
- Both are recomputed daily as an estimate (Report window). The **amount due is fixed on 1 April 0:00** from the
  closed year (section 7 step 4) and **paid on 1 June at 09:00** (`408a:0084`): if due > cash, `DS:0x0FBC` = 0x10;
  cash −= due (no clamping); due = 0. Every day at 09:00 in months other than April–June the due amount is set to 0.
  *(verified: oracle 500/500 incl. dates around 1 June; **verified in the running vanilla game 2026-12-05**: Berlin y1,
  due 408,395 fixed on 1 April, cash −407,628 = −408,395 + normal income between 7:00 and 14:00 on 1 June)*. Berlin
  start: due 408,395 units = 4,083,950 DM *(verified: snapshot)*.
- Routine details *(static-read + oracle on the original bytes)*: `408a:0084` is a proper far routine (image 0x30924,
  ends with RETF at `408a:011e`, just before `sim_daily` `408a:0120`; Ghidra has no function there because its **only
  caller** is the far call at `1177:185a` in the hour-9 case of `sim_hourly` `1177:177e`). It acts **only at sub-tick 0**
  of the hour (`DS:0x0FB4` = 0, otherwise it returns at once). On 1 June it also calls `fiscal_month_column`
  (`1177:2a26`) but **discards the result** (dead call). No other code charges the tax (every reference to offset
  0x64CA checked: April fix in `sim_daily`, Sales window, save/load, load tail).
- **Test pitfall:** the installed `_.EXE` carries `bank-open` + `no-tax` (Install.ps1); with `no-tax` the due is
  cleared at 09:00 but cash is not reduced (the sandbox run of 2026-12-05 looked like a missing payment for this
  reason). Check `a4patch.py status`, or use the headless tool (vanilla `_.EXE` by default).
- If cash is not enough, cash becomes ≤ 0 and `check_game_end` in the same tick declares bankruptcy (section 11).
  `0x0FBC` is **not** a game-over flag (README hypothesis corrected): it is the cash-milestone level, and 0x10 only
  makes the milestone machine fall back to level 4.
- **Sales window** (`4e91:0542`): shows cash, DEBT = loans `0x13B4`, TAXES = tax due `6a1a:0x64CA` (0 if negative).
  So taxes appear from 1 April to 1 June only; the manual's "estimate on 1 March" does not match the code
  (manual-rules contradiction 1 resolved: April).
- Loading a save: the tail of `4917:000c` (`4917:05ca…0693`) sets the due amount to 0 outside April–May (month < 4 or
  > 5; new game in April/May: due = VERBINDLICH[11] − loans) *(oracle on the tail with a saved due of 777,777)*.
- **A save made on 1 June before 09:00 and loaded again skips that year's tax** *(verified in the running vanilla game
  2026-12-05 and 2026-12-06, Berlin y1, tick gate)*. Two load steps, in this order, cause it:
  1. The deserialiser `av_deserialize` (`55c5:1604`) restores the due (`55c5:2712`) and the clock, then ends with
     sub-tick := 10,000 and one call of `sim_clock_advance` (`55c5:29d7…29de`), so the loaded game starts at **the
     next full hour, sub-tick 0, without running that hour's `sim_hourly` jobs** ([`formats/saves.md`](formats/saves.md)
     4.4). A save from 1 June 08:xx lands on 09:00 sub-tick 0: the tax call of that hour never runs.
  2. The load tail of `4917:000c` then sets the due to 0 because the month is 6 (above). This alone covers saves from
     1 June 00:00…07:59, which land on 01:00…08:00 and reach 09:00 with due 0.

  DOSBox (vanilla code, tick gate only): save 1 June 08:00 sub-tick 0 with due 408,395 → loaded, stopped one tick
  later at **09:00 sub-tick 1, due 0**, cash unchanged; a 15 June 20:06 save came back at 21:00 sub-tick 0. The
  2026-12-05 poll that saw "due 408,395 at 09:00" sampled between step 1 and step 2 inside the load (the REST reads are
  not atomic), so due is **not** visible after the load. A poked date without a load pays normally. A new game started
  in April fixes the due amount from the freshly computed balance sheet. Remake: `apply_load_rules` (saves) and
  `on_game_loaded` (economy) do both steps; `fix.economy.keep_tax_on_load` keeps the due in June and pays the skipped
  09:00 tax when the load lands on 1 June 09:00.

## 9. Bank

### 9.1 Opening *(code)*

`bank_window` `58ff:0002` (not a Ghidra function) refuses with a banker message (portrait 0x1C) when:
day type `5c31:0xDDB4` ≠ 0 (weekend, holiday, New-Year period: text = day type), office-hours flag `6a1a:0x619C` ≠ 0
(before 9:00 → text 8, from 17:00 → text 7), or event flag `DS:0x253F` ≠ 0 (bank closed by a news event; message
0x404). Open: **Monday–Friday working days, 9:00–16:59** *(code; manual: 9–17)*. Patch `bank-open` clears the hour
flag only. The stock exchange (`518d:0278`) uses the same two checks *(code)*.

### 9.2 Interest rate, term, limit

- On opening: **rate `DS:0x1B5E` = clamp(economy index `DS:0x1C00` × 7 / 100, 6, 14) % per year, +5 if event flag
  `DS:0x2547`** *(code; **verified in game 2026-12-08**, vanilla headless DOSBox, Berlin, bank opened on a working day
  at 10:00: index 131 → 9 % (shown in window 84), index poked to 50 → 6 %, 220 → 14 %, 100 with `0x2547` = 1 → 12 %)*.
  The rate is fixed per opening and stored in the loan. (Snapshot: index 131 → 9 %; the stored `0x1B5E` = 8 predates
  the first opening.) Term `DS:0x1B56` = 1, 2 or 3 years (buttons 0x3E8–0x3EA), default 1.
- **Limit** `loan_limit` `58ff:09d8` = AKTIVA[current column] × 7 / 10 − Σ loan slots (for AKTIVA > 306,783,377
  computed as AKTIVA / 10 × 7 to avoid overflow) *(verified: oracle 2000/2000)*. "Including previous loans" (US README)
  is confirmed. The window shows it clamped to 0…999,999,999, and 0 when cash > 1,000,000,000 units.
- Cash > 1,000,000,000 units (10 billion DM): the term, digit and OK buttons only answer with text 0x5A (no loans
  for rich companies) *(code)*.
- Amount `DS:0xAE7C` is entered digit by digit: cursor `DS:0xAE7A` left/right (0x3EB/0x3EC), digit up/down with wrap
  9↔0 and no carry (0x3ED/0x3EE). The last amount is kept in `DS:0x1B58` when the window closes.

### 9.3 Taking a loan `loan_take` `58ff:0788` (OK button 0x3EF) *(code; steps 4–6 verified in game 2026-12-08)*

In game (vanilla headless DOSBox, Berlin, 15 April year 1): 1,000,000 units for 2 years at 9 %: cash +820,000,
`0x137C` +180,000, `0x13B4` = 1,000,000, slot 0 = (1,000,000, due year 3 / 15 April, rate 9); the window showed ZINSEN
900,000 DM for 1 year before the term was switched; the next annual report showed ZINSZAHLUNGEN 1,800,000 DM.

1. Banker portrait 0x1C + size class, size class by the digit count of (loans + amount): < 5 digits 0, 5–7 digits 1,
   more 2.
2. amount = 0 → text 0x59. No free slot among the 5 → refusal message (0x404). amount > limit → text 0x58.
3. If amount > limit × 7 / 10 → news 0x32 (big-loan news, no refusal).
4. **Interest** `loan_interest` `58ff:0710` = amount / 100 × rate × term (0 if cash > 1,000,000,000; max
   999,999,999) *(verified: oracle 2000/2000)*.
5. Slot k: amount, due date = (year + term) << 16 | month << 8 | day (today's month/day, `58ff:06bc`), rate.
6. **Discount loan:** cash += amount − interest (saturating); the full interest is booked at once as expense
   `0x137C` (this fiscal year); at maturity the full amount is repaid. There are **no monthly instalments** in the
   code (manual: monthly payment — contradiction, *code wins*).
7. Redraw (`58ff:031c`): compacts the slot list (moves later slots up over empty ones) and recomputes `0x13B4`.

### 9.4 Reminder and repayment (daily 11:00, `4178:039e`) *(verified: oracle 500/500; repayment verified in game 2026-12-08: the 2-year loan above was gone on its due date, and a slot poked due the next day took 500,000 from cash and from `0x13B4` at the start of 11:00 and was cleared; 29 February quirk verified in game 2026-12-05: loan taken on 29 Feb of a leap year shows "29 FEB J 005" as due date, the date skips 29.2. of the following year and the loan and cash stay untouched, sandbox with `bank-open` only)*

For each non-empty slot: if today = due date − 14 days (`date_sub_14_days` `408a:000e`) → message 9 (portrait 0x21).
If today = due date: if amount > cash, `DS:0x0FBC` = 0x11; cash −= amount (no clamping); loans `0x13B4` −= amount;
the slot is cleared. Cash ≤ 0 then ends the game in the same tick (section 11). Loans cannot be repaid early (no
code path found) *(manual agrees)*.

Quirk *(code)*: a loan taken on 29 February has a due date 29 February of a non-leap year, which never occurs: it is
never repaid and stays in the liabilities.

### 9.5 Deposit interest (day 24, 11:00) *(verified: oracle 2000/2000; in game 2026-12-08: lowest 0:00 cash `0x117C` = 11,363,548 → interest income `0x15E8` +11,363 at 11:00 on 24 April, `0x117C` = 0 afterwards)*

interest = `0x117C` / 1000 (0.1 % of the **lowest cash seen at 0:00 since the last payment**; 0 if none); cash and
`0x15E8` += interest (no clamping); `0x117C` = 0. The window covers the 0:00 recomputes from day 25 of the previous
month to day 24. Matches the manual's 0.1 %/month *(manual)*.

A negative lowest cash gives a negative interest (a charge, truncated toward zero). In the original this cannot
last (cash ≤ 0 ends the game, section 11); it would be booked as negative income in `0x15E8`. **Remake, Modern with
`tweak.no_bankruptcy`** *(remake rule, #166)*: the charge is kept as **overdraft interest** (0.1 % of the lowest
negative cash per month, so endless play does not run up a free overdraft) and booked as an interest expense in
`0x137C` (report: expenses, interest row) instead of reducing the interest income. Classic is unchanged.

### 9.6 Dividends (1 July, 10:00) *(verified: oracle 300/300)*

For each company i with held[i] > 0 (field2 = last Saturday's price `+2`): rate r = clamp(((price − field2) mod 65536) / 20 + 18, 8, 28) (unsigned 16-bit
difference: a price below field2 wraps to a huge value and gives the maximum 28); dividend = held × 50 × r / 100
units. The sum is added to cash and `0x15E8`. Shares of the own company count like any other.

### 9.7 Majority holdings (> 50 % of a company) *(static-read: every code reference to the flag words checked)*

The majority flags `6a1a:61BE` bits 1…15 / `6a1a:61BC` bits 0…15 are read only by the buy routine `518d:0f24` (sets the
bit, news 8 the first time, [`city-and-market.md`](city-and-market.md) 4.6) and the ending routine `4c42:0574`. So a
majority has **no economic effect**: no dividend bonus (dividends are per share, 9.6), no control over the company's
price, subsidiaries or land, no influence on economy, phase or takeover defence. Effects: (1) news 8 once per company
1…31 (for 32…35 the bit is lost and news 8 repeats); (2) at the game end (win, bankruptcy, takeover, year 1000) the
**number of flagged companies** is passed to `4c42:000c`, which composes a numeric **end code** from the count (0, 1,
else 1 + count/4 up to 9), a year value (`DS:0x0FAC`), a money band of a profit figure, the lost flag and `DS:0x0FA6`
**[changed 2026-12-06]** the 8-digit code of the CODES window (formula in [`ui.md`](ui.md) 4.4.1; verified against
the capture panels/14). `DS:0x0FA6` is a per-map constant (below). The flags are cleared at a new game and
saved in AV (`0x0014` = 61BE, `0x0018` = 61BC).

## 10. Economy index and phase *(code; meaning partly guess)*

- Economy index `DS:0x1C00` (5…220): 22:00 daily, r = `random_range(1, 100)` (1…99); if r > 90 it moves by
  (r − 100) × 3 in phase < 2, (r − 100) in phase 2–3, (100 − r) × 2 in phase ≥ 4; clamped 5…220. Used by the loan
  rate, subsidiary values, stock prices (M7).
- Economy phase `5c31:0xDE84` (0…5): set by news events (`4d31:03da`); also decides the subsidiary-value adjustment
  and clears the loan-surcharge flag `0x2547` in the weekly job `4d31:1542` when > 3.

## 11. Game end and milestones `check_game_end` `1177:1b0e` *(code)*

At sub-tick 0 of every hour (same tick as the hourly jobs):

1. cash ≥ 1,900,000,000 units (19 billion DM) → news 0x3A, ending `4c42:0574`, result 3 (**won**, exit code 3).
2. cash **≤ 0** or the year-overflow flag (bit 0 of `6a1a:0x61BE`, set when year 999 rolls over) → fast-forward is
   cancelled, news 0x1F if cash ≤ 0, lose sequence, `DS:0x0FA4` = −1, result 2 (**lost / bankrupt**, exit code 2).
   The same bit is set by the **hostile takeover** (news 0x17, [`city-and-market.md`](city-and-market.md) 4.5), so
   "year overflow" here means "game-over bit". The original names the reason only through the news picture (0x17
   takeover, 0x1F bankruptcy; none for year 999) before the CODES ending. **Remake** (issue #35): the closing own text
   of the accountant names the reason in at most 3 lines of 32 columns (the box holds 3: `VERLOREN: DIE KASSE IST LEER
   (KONKURS).` / `LOST: THE CASH IS GONE (BANKRUPT).`, year 999, or `VERLOREN: FEINDLICHE ÜBERNAHME. EIN INVESTOR HÄLT
   %1 VON %2 A-IV-AKTIEN.` / `LOST: HOSTILE TAKEOVER. AN INVESTOR HOLDS %1 OF THE %2 A-IV SHARES.` with the holder's
   and all A-IV shares the way the exchange shows them, × 10; a test checks every remake text against the box), and the log line `game lost, reason n = …` gives cash, A-IV holding and date.
3. Otherwise (and not in fast-forward): **cash milestones**, state `DS:0x0FBC` (0…5) with hysteresis; message
   `48e8:0008(1, n)` on the way up *(verified in game 2026-12-08: cash poked to 100,050,000 → level 1 at the next full
   hour, the secretary's "GLÜCKWUNSCH: IHR KAPITAL BETRÄGT ÜBER 1 MILLIARDEN" only with NACHRICHT on, with it off the
   level changes silently; 95,000,000 kept level 1, 89,000,000 → 0; cash 1,900,000,000 → win cover news 0x3A at the
   next full hour; bankruptcy at cash ≤ 0 verified in game in #138)*:

   | Level | Up when cash > | to | message n (billion DM) | Down when cash < | to |
   |---|---|---|---|---|---|
   | 0 | 100,000,000 | 1 | 1 | — | — |
   | 1 | 500,000,000 | 2 | 5 | 90,000,000 | 0 |
   | 2 | 1,000,000,000 | 3 | 10 | 450,000,000 | 1 |
   | 3 | 1,500,000,000 | 4 | 15 | 900,000,000 | 2 |
   | 4 | 1,700,000,000 | 5 | 17 | 1,400,000,000 | 3 |
   | 5 | — | — | — | 1,600,000,000 | 4 |

   A level > 5 (the 0x10/0x11 written by unpaid tax/loan) is clamped to 1…5 and decremented. A second machine with
   level `DS:0x0FBE` follows the **track length** `DS:0x16A8` (signed word), computed by `track_stats` `1bba:0452`
   ([`city-and-market.md`](city-and-market.md) 1.9), also with hysteresis, one step per check:

   | Level | Up when length > | to | message n | Down when length < | to |
   |---|---|---|---|---|---|
   | 0 | 200 | 1 | 200 | — | — |
   | 1 | 500 | 2 | 500 | 150 | 0 |
   | 2 | 1000 | 3 | 1000 | 400 | 1 |
   | 3 | 2000 | 4 | 2000 | 800 | 2 |
   | 4 | — | — | — | 1600 | 3 |

   Message `48e8:0008(2, n)` on the way up. The down test of levels 1…3 follows the up test and uses the level the
   check started with. A level above 4 drops by one per check, a negative one (as i16) becomes 0 *(code; verified:
   lock-step, Washington starts with AV level 4 and 929 cells and falls to 3 on day 1)*. Rule keys
   `economy.milestone2.<n>.length` / `.down`.

No other money-based loss exists; negative cash is impossible to keep for more than one hour. The English floppy does
not end the game at the win cash (news 0x3A only, section 17.1).

**Remake options: endless game and raised limits** (issues #57, #58; off in Classic, rule options in the save's
`options` like every `tweak.*`). Each of the four end conditions above can be switched off on its own; the preset
**Endlosspiel** on the Spielregeln page switches all four:

| Option | End condition it removes | What still happens |
|---|---|---|
| `tweak.no_win` | step 1 (cash ≥ `economy.win_cash`) | the cash milestones (1 … 17 bn DM) and their messages |
| `tweak.no_bankruptcy` | cash ≤ 0 in step 2 | cash stays negative down to `economy.cash.min` (−10 bn DM); affordability check (section 2), bank refusals and the low-cash warning 0x35 keep working; the share purchase compares cash signed (the original's unsigned compare would let a negative balance buy); on day 24 a negative lowest cash costs **overdraft interest** (0.1 %, section 9.5), booked as interest expense |
| `tweak.no_takeover` | the takeover's game-over bit | the weekly check ([`city-and-market.md`](city-and-market.md) 4.5) raises the takeover warning instead of news 0x17; news 0x17 from elsewhere (a mod) sets no bit |
| `tweak.no_year_limit` | the year-999 rollover | at the turn of year 999 the year stays 999 (no wrap to 1, no bit); months, seasons, the fiscal year and taxes go on. Loan due dates are `year << 16 \| month << 8 \| day` compares, so every due date after 999 moves one year closer at each frozen turn of the year (a loan keeps its term); the June news 0x28 after news 0x27 likewise. The 3-digit clock never shows more than 999 |

The bits are not cleared, so a save stays readable by the original; `check_game_end` only ignores them. Mods still see
the vanilla reasons in `game.end_check` (the options act before the hook). With any of the four (or
`tweak.cash_64bit`) on, **every money add saturates**: the plain i32 adds of section 2 (interest, dividends, tax,
loan repayment), purchases and sales, news cash, the fiscal-year sums (fees, interest income, sales gain) use the clamp
of the cash bookings, and the balance sheet (section 5) is summed exactly in 64 bits with each stored value clamped to
the i32 range, so nothing wraps.

The cash clamp is the rule key `economy.cash.max` (`economy.cash.min` for the floor), which a mod can set. Raising the win threshold beyond
19 bn DM needs no option: switch the win off or patch `economy.win_cash`.

**`tweak.cash_64bit`: 64-bit cash** (issue #152). Cash and the values that hold it
are 64-bit in the remake: `cash`, `min_cash` (deposit interest), the cash history (BAR chart), AKTIVA and KAPITAL of
every fiscal column and the retained profit. Without the option they never leave the i32 range (the bookings clamp to
`economy.cash.max`, the plain adds wrap like the original's 32-bit registers), so vanilla play is unchanged. With it:

- The cash clamp is **999,999,999,999,999 units** (`sim::kCashMax64`, 9,999,999,999,999,990 DM, about 10,000 trillion
  DM). It is a practical maximum: far below the i64 limit, so a sum of the cap and a few i32 values cannot overflow
  before it is clamped, and below 2^53, so every value is exact in any JSON reader of the sidecar. The floor stays
  `economy.cash.min`.
- Every money add saturates in 64 bits (the list above). AKTIVA, KAPITAL and the retained profit are summed in 64 bits
  and stored in full; the other balance sheet values (revenue, expenses, liabilities, taxes) do not depend on cash and
  keep the i32 clamp.
- The i32 consumers see clamped values: one deposit interest payment is at most 2,147,483,647 units (`min_cash / 1000`
  clamped; the hook value is i32), the game-end events carry the cash clamped, the vanilla loan limit (9.2) uses
  AKTIVA clamped to i32 (`tweak.higher_loan_limit` uses the 64-bit AKTIVA; the limit itself is clamped to the i32 loan
  field).
- The save keeps the full values in the sidecar and AV.DAT the clamp ([`formats/saves.md`](formats/saves.md) 14). The
  original, which has no endless play, would end such a game as won at its next check (2,147,483,647 units are above
  the win threshold).
- Display (Modern, [`ui.md`](ui.md) 8.2): a money field shows the full number while it fits its cells, else whole
  thousand millions or million millions of DM (`12,345 MRD`, `1,234 BIO`; English `BN`, `TN`). The bar charts divide
  64-bit values by a power of ten until they fit the chart routine's i32 arithmetic (the axis labels show two leading
  digits of the scale, so they stay right).

**Out of scope** (need a wider remake save format): a 4-digit year, more loan slots or a wider loan amount field,
64-bit income and expense histories, more vehicles (52), stations (60/40) or subsidiaries (512).

## 12. New game money **(verified 2026-12-05: the new-game branch of `4917:000c` replayed with the original routines in the oracle on Como and Berlin, see [`city-and-market.md`](city-and-market.md) 11)**

`4917:000c` (new game, map slot) in this order (UI calls left out):

1. `4d31:00aa` (news/event reset: phase 1, A-IV price `DS:0x16CE` = 500, …), **then** the 13 map files are read raw
   (`4917:069e`; no CI/CE/CJ for maps) and `55c5:1604` unpacks AV.DAT (date, **weekday**, cash, stock records incl.
   the A-IV price — so the 500 is overwritten: Como starts with its AV price 2000, Berlin with 493 —, held shares,
   subsidiaries and their counters, …), `6a1a:9F88` = 0, `1bba:0182` rebuilds the city tables. (`saves.md` 11 says
   the A-IV price stays 500 for a map; the replay shows the AV value.)
2. `5051:000c` (super-project reset). Then, **only in the first new game after the program start** (`DS:0x255A` is 1
   in the EXE's initial data and is cleared at the end of every new game, step 9): the plain title picture `OVER05.256`
   (fade), the secretary's greeting (own text `DS:0x52D3`, `403b:04d6(0x87, 1, …)`; its 76 bytes run past the message
   buffer into the tool area word and x of subsidiaries 0…14 before the market list of step 4, *quirk*,
   [`ui.md`](ui.md) 3) and **news 0x38**, whose effect
   sets the A-IV price to 2000 and the economy phase to 1 before the first prices of step 6 *(verified in DOSBox
   2026-12-05: first new game CJ[0x38] = 0x80 and the newspaper shown, second new game of the run CJ[0x38] = 0; the
   oracle snapshots and the lock-step of city-and-market.md 11 start with the flag already 0)*. The same flag keeps the
   1 April annual report away (7) from a game **loaded** before the first new game of the run (*quirk*;
   `fix.economy.report_after_load`).
3. Cash = **12,500,000 units** for every map; Stammkapital `0x13F4`, profit `0x13F8`, loans `0x13B4` and each loan
   slot amount **divided by 4** (signed; due dates and rates stay); `0x15DC` = 0.
4. **`5388:1002`** — the subsidiary market list builder — runs once here and **draws random numbers** (rng.md: origin
   `rr(0, 127)` twice, then per cell `rr(0, 60)`, city-and-market.md 3.5): the first draws of a new game belong to it,
   before any stock price (Como 18,380 draws, Berlin 18,549). The clock is still the one the loader left (the map's
   hour + 1, tick 0), which enters the time term of `random_range`.
5. Date = 1 April year 1, 0:00:00, `0x15FC` = 0. **The weekday is not reset**: it stays the AV.DAT value (offset 0x10;
   Berlin 1 = Tuesday, **Como 4 = Friday**). Day type, the Monday jobs, the Tuesday broker and the Saturday shift
   follow from it.
6. `stock_prices_daily` `2696:0040` (draws), `assets_monthly_valuation`; then `sim_daily` with `0x255A` = 1 (no
   annual report; day-1 subsidiary result, roll of the accounts, upkeep, balance sheet).
7. Game-over bits `6a1a:61BE` / `61BC` = 0, `0x0FBC` = 0, scenario `DS:0x0FA4` = map slot + 1; outside A-IV holder
   `D728` and **held A-IV shares `0x1A76`** by scenario ([`city-and-market.md`](city-and-market.md) 4.1). Because this
   comes after step 6, the start valuation and balance sheet still use the **held shares stored in AV.DAT**.
8. `stock_weekly_volume` `518d:00f6` (draws; moves D728 in phase 0…1), then every company's volume is divided by 5,
   2, 3 or 7 by scenario (city-and-market 4.1).
9. Season palette `1177:259a` + `1177:1f9a(1)` (stock base prices, city-and-market 4.2).
10. Tax due `6a1a:0x64CA` = VERBINDLICH[col] − loans when the month is April/May (always for a new game), else 0.
    This step matters: the April block of step 6 fixes the due amount from the VERBINDLICH column **stored in AV.DAT**
    (before the day's balance sheet; Como ≈ 1.1 million), and only this step replaces it with the fresh value
    (Como 6,204,193).

**Start cash** = 12,500,000 + the day-1 result of step 6. Como: **12,539,156** (= the remake's value; the old figure
12,544,265 = 125,442,650 DM was a reading a few days into the game: the original has 12,544,004 on 4 April 0:00),
tax due 6,204,193 (wealth tax on 120,865,375 units of subsidiaries). Berlin: 12,499,848, Stammkapital 25,961,991
*(snapshot)*.

## 13. Settings file DIP.DAT and rule options

### 13.1 DIP.DAT *(code; verified: snapshot + the installed file; every button toggled in game 2026-12-08)*

In game (vanilla headless DOSBox): each Optionen button was clicked, the dialog closed with Esc, and the file read: it
is written only on close, and only words 0x00, 0x04, 0x06, 0x08, 0x0C, 0x0E change; words 0x02, 0x0A and bytes
0x10…0x1F stayed 0.

`dip_dat_load` `270c:041a` reads 32 bytes of `DIP.DAT` (game folder) into `5c31:0xD780`; if the read fails (DOS error
1…127) built-in defaults are used. `dip_dat_save` `270c:051e` writes it back when the System › Options dialog
(`270c:0000`, drawing `270c:0314`) closes. Only the first 8 words are used; **none is an economy rule**:

| File offset | Variable | Default (code) | Shipped file | Meaning (dialog buttons) |
|---|---|---|---|---|
| 0x00 | `DS:0x0E08` | 1 | 1 | music: **0 OHNE, 1 FRÜHLING, 2 SOMMER, 3 HERBST, 4 WINTER** (buttons 0x3EA–0x3EE; the number is the season track asked of the CD-audio module `4820:0196`, ui.md 18.2; *verified in game*) |
| 0x02 | `DS:0x0EDE` | 1 | 0 | no reader found (unused) |
| 0x04 | `DS:0x0EE0` | 1 | 1 | NACHRICHT (advisor pop-ups) 0 AUS / 1 EIN, read in `show_message` (buttons 0x3F3/0x3F4; *verified in game*) |
| 0x06 | `DS:0x0EE2` | 4 | 4 | RASTER (grid): AUS 0, EIN 4 (stored as button × 4; map drawing; map redrawn on change; *verified in game*) |
| 0x08 | `DS:0x0EE4` | 0 | 0 | SYMBOLLEISTE 0 AUS / 1 EIN (buttons 0x3F1/0x3F2 = button − 0x3F1): closes the open left sub-menus and redraws the left panels; EIN = icon strip `MENUQK` (ui.md 9) *(verified headless 2026-12-06)* |
| 0x0A | `DS:0x0EE6` | 0 | 0 | no reader found (unused) |
| 0x0C | `DS:0x0EE8` | 24 | 12 | ZEITANZEIGE 12 / 24 (the number of hours; buttons 0x3E8/0x3E9, `draw_status_clock`; *verified in game*) |
| 0x0E | `DS:0x0EEC` | 1 | 0 | TAG/NACHT 0 AUS / 1 EIN (`daylight_palette_update`; *verified in game*) |

(`DS:0x0EEA` = 3 is set with the defaults but not stored in the file.)

### 13.2 Event flags that change economic rules *(code)*

News events (`4d31:0852` handlers, M7) set byte flags `DS:0x253E…0x2558`; two affect this file: `0x253F` = bank
closed (no loans), `0x2547` = loan-rate surcharge +5 points (cleared weekly when the economy phase > 3). Neither is saved: the news-event flags `DS:253D..2559` are reset on every load by `4d31:00aa`
(see `formats/saves.md`). `0x2546`, `0x2542` select extra news (main-loop step 8).

### 13.3 Hook points for the remake's rule options (plan.md §4)

The original has no economy rule options; the remake's options map to these points: *bank/exchange always open* →
skip the office-hours and day-type refusals (9.1); *no tax* → skip the June-1 subtraction (8); *monthly payment* →
extra booking at day 1; *start capital* → the new game's cash (12, once at the start); *higher loan limit* → the 7/10
factor (9.2); *no win / no bankruptcy / no takeover / no year limit* → the end conditions of `check_game_end` and the
year rollover (11); *64-bit cash* → the width of cash and
the values that hold it, the clamp and the save sidecar (11, [`formats/saves.md`](formats/saves.md) 14); *land
content surcharge* (#190, Modern only) → the land tool's per-cell price ([`transport.md`](transport.md) 3.8.5f): the
original prices a cell by its district alone (land class and block development, `2142:0b6c`), so an empty lot, a
field and a town house in one district cost the same *(verified headless, Berlin: 7,500 DM each)*; with the switch a
field costs `tweak.land_content_surcharge.field.percent` (25) and a town house `.house.percent` (50) more.
In vanilla mode all of them are off. Their ids (`tweak.*`) and the `fix.*` option of each quirk in section 14 are
listed in [`../modding/rules.md`](../modding/rules.md).

## 14. Quirks to reproduce in vanilla mode

1. Saturating bookings vs. unclamped interest/dividend/tax/repayment arithmetic (2).
2. Cash cap clamp in `check_game_end` is dead code; win at 19 billion DM comes first (11).
3. Bus-stop upkeep reads the size class from the station table (4).
4. Vehicle valuation covers only slots 0…49 (6).
5. Dividends: price below last Saturday's price gives the maximum rate 28 (9.6).
6. Loans dated 29 February are never repaid (9.4) *(verified in game 2026-12-05)*.
7. Tax due is zeroed when a game is loaded outside April–May, and a load starts at the next full hour without its
   jobs (8); a save from 1 June before 09:00 loses that year's tax *(verified in game)*.
8. Low-cash warning 0x36 unreachable (2).
9. `0x0FBC` set to 0x10/0x11 only disturbs the milestone level (8, 11).
10. A game loaded before the first new game of the program run has no 1 April annual report (7 step 2, 12 step 2).

## 15. Open questions

Still open (2026-12-07 cleanup, #229; tracked in #243 unless named); the outcome codes of `check_game_end` are answered in 11.

- Closed 2026-12-08 (#225): `DS:0x0FA6` (AV `0x0034`) is a **per-map constant**. The whole program has four
  references (code scan for the operand): the AV loader `5700:03bd` and saver `5500:0de8` copy it, the save check
  value `5500:0ed1` adds it, the CODES window `4c42:06d1` passes its low byte to the end code; nothing else writes
  it, so a game keeps its map's value. Shipped values: German CD MAP01…MAP10 = 1, 3, 2, 2, 1, 2, **11**, 1, 2, 2
  (US CD the same), floppy map01…map05 = 1, 2, 3, 4, 2. Only (low byte mod 10) enters the code (Paris 11 → 1); what
  the designers meant by it (a scenario group for the code contest?) is not visible in the program.
- Closed 2026-12-08 (#243, code scan of every instruction with the operand): `0x15E0`/`0x15E4` are only zeroed (the
  yearly reset `408a:073a`), saved and loaded; nothing fills or shows them (leftovers). `0x15DC` is written only by
  that reset, the new-game set-up, the load and the subsidiary sale (`5388:1ab8`) and read by the report (window 77)
  and the save, so **land and share sales book no income**: they change cash and the asset rows only. `0x253F` is
  set by news 0x20 (`4d31:0de8`) and cleared by its end handler (`4d31:05b1`) and the event reset (`4d31:014a`);
  `0x2547` is set by news 0x41 (`4d31:0f0d`) and cleared by the weekly phase rule (`4d31:15d6`) and the event reset,
  as in city-and-market.md 6.3. Start index and phase per map: city-and-market.md 5.
- Closed 2026-12-08 (#243, in game): DIP.DAT music values 0 OHNE, 1 FRÜHLING, 2 SOMMER, 3 HERBST, 4 WINTER (13.1).

## 16. Requested in-game checks (DOSBox, headless tool or Windows Sandbox)

All done (vanilla headless DOSBox, Berlin, results in the sections named; items 1–3 and 5–7 on 2026-12-08, #243).

0. **Pre-flight:** check the EXE patch state (`py -3 -I original	ools4patch.py status`). The installed `_.EXE`
   carries `bank-open` + `no-tax`; **use the headless tool's vanilla default** (`headless.ps1 start --id N`, a copy of
   `_.EXE.orig` per instance) or revert the patch the check depends on. Poke the date only while a menu/dialog pauses
   the clock (the game runs several game hours per second); a poked month change shows news covers that need a click.
   Speed `DS:0x0FAA` 0 (about 0.15 game hours per second) or 60 (about 0.6) makes hour-exact polling easy; 80 runs
   about 15 game hours per second. Advisor messages (`DS:0x0EE0` = 1) and news covers stop the clock until a click.
1. Bank rate = clamp(index × 7 / 100, 6, 14), +5 with `0x2547`: **done** (9.2).
2. 2-year loan: cash + amount − interest, interest booked in full, due date, repayment at 11:00: **done** (9.3, 9.4).
3. Day 24 interest = 0.1 % of the lowest 0:00 cash: **done** (9.5).
4. 1 June tax payment and the save/load skip: **done 2026-12-05** (8).
5. 1 April: report variant vs. last year's profit, columns 0…10 cleared: **done for the loss variant** (7); the two
   profit variants are code only.
6. Cash milestones, win, bankruptcy: **done** (11; bankruptcy in #138).
7. DIP.DAT: every option toggled and the file diffed: **done** (13.1).

## 17. Money scale of the editions (issue #274) *(code; marked items verified in DOSBox)*

The US CD (*C.E.O.*, dollars) and the English floppy (pounds) keep the German price tables (vehicle prices
`DS:0x00EA`, fares `0x0158`, tool prices `0x0F02`, [`formats/exe-layouts.md`](formats/exe-layouts.md)) and scale money
in their code. Where the German code divides by **4**, the US code divides by **6** and the floppy code by **10**
(D below); most money constants v became `v × 4 / D` (rounded down), a few were changed otherwise. Found by aligning
every routine of the three builds instruction by instruction (immediates and division forms compared); German
addresses, the other builds have the same routine elsewhere. OpenA4: `sim/currency.hpp`, rule key
`economy.currency` (0 DM, 1 dollars, 2 pounds), selected by the imported `_.EXE` (Classic = the imported edition).

| What (German site) | DM | dollars | pounds |
|---|---|---|---|
| divisor D: station / stop price and land `3c1f:0ab8`, its afford test and EXPAND / REDUCE `3c1f:0f8a`, track and tunnel / bridge drag `2282:17a6`, slope `454e:0b3c` / `454e:22f8`, building price `(p << 3) / D` and land `2282:17a6`, land tool `× 5 / D` `2282:291a`, train price `× 333 / D` `1177:386e`, bus price and sale value `3465:04f4`, placement fee `42b4:0890` and its booking, freight and passenger income of trains, boarding and loading cost, the trains' running cost `4n / D` `4390:00e4`, fare display `33d2:05e0`, subsidiary turnover `T = V / D` `1bba:0a3a` / `135e`, trade window figures `5388:13d2`, value of categories 16 / 17 `2142:11f4`, factory income `100 × units / D` and counter `units / D` `1b60:0046` | 4 | 6 | 10 |
| start cash of a new game `4917:000c` **(verified: new game on Goteborg)** | 12,500,000 | 8,333,333 | 5,000,000 |
| map Stammkapital, profit and loans at a new game `÷` **(verified: 100,234,878 → 16,705,813 / 10,023,487)** | 4 | 6 | 10 |
| station / stop asset values `408a:0b64` (small, large, plain stop, stop with building) | 120,000 / 240,000 / 575 / 2,575 | 80,000 / 160,000 / 383 / 1,716 | 48,000 / 96,000 / 230 / 1,030 |
| subsidiary assets `408a:0b64` | `25 V` (64-bit) | `low32(100 V) / 6` | `low32(10 V)` |
| subsidiary value unit u `2142:11f4` (verified in the code of every build: `mov al,0x16; mul` in the US CD and both English floppies, shifts and adds for 11 v in the German CD and floppy) | 11 v / 5 | 22 v / 5 | 22 v / 5 |
| subsidiary value base / growth term `2142:11f4` | 500 u / 30 N | 333 u / 30 N | 200 u / 150 N |
| share price floor, ceiling, weekly up / down `2696:0040`, random spreads | 25, 1525, 250 / 200; 20, 125, 25 | 16, 1016, 166 / 133; 13, 83, 16 | 10, 610, 100 / 80; 8, 50, 10 |
| A IV share price set on every load `4d31:00aa` | 500 | 333 | 200 |
| super project price per cost point `5051:003c` / `0918` | 2,500 / 3,750 | 1,666 / 2,500 | 1,000 / 1,500 |
| plane landing income `4fa9:0696` | 700 | 466 | 280 |
| ship unloading cost per unit `41ce:06ee` (loading income 90 unchanged) | 30 | 20 | 12 |
| factory production fees `1b60:0046` | 2, 25 | 1, 16 | 1, 10 |
| bus fare income `fare × q × load / x` `4390:00e4` (buses book it undivided) | 100 | 100 | 130 |
| end code profit bands `4c42:000c`: first band, step | 2,500,000, 3,750,000 | 1,666,666, 2,500,000 | 1,000,000, 1,500,000 |
| news event cash 1 / 2 / 3, 4, 0x29 / 5 / 0x28 / 0x48 / 0x4F, 0x7A / 0x63 / 0x64 / 0x78 | −500,000 / −1,000,000 / −500,000 / −375,000 / −25,000 / −250,000 / −50,000 / +2,500 / +12,500 / −125,000 | −500,000 / −1,000,000 / −333,333 / −250,000 / −16,666 / −166,666 / −33,333 / +1,666 / +8,333 / −83,333 | −50,000 / −100,000 / −200,000 / −150,000 / −10,000 / −100,000 / −20,000 / +1,000 / +5,000 / none |

Not scaled in any build: the cash limits (−1,000,000,000 / 2,000,000,000), the win cash, the cash milestones, the
loan rich-cash test (1,000,000,000), the station upkeep, the bus running cost (4n), the ship loading income, the
other share-price news effects (2,000, +100, +500), the monthly subsidiary booking (100 m), taxes and the deposit
interest. The US build forgot events 1 and 2 (German amounts), the floppy divides them by 10; its case of event
0x78 is empty and event **0x79** books the 50,000 instead (the news handler's switch decoded per build, #302: the CDs
have no cash on 0x79).

Other rule differences of the **English floppy** (not money):

- Loans `58ff:0788`: the order of the tests is amount 0 (0x59), five slots in use, rich cash, limit (0x58); a sixth
  loan and a loan above 1,000,000,000 cash both get the banker's dialogue line **0x5A** (the build has no own text for
  the sixth loan, so the five-loan limit stays). The interest `58ff:0710` is a plain 32-bit `amount / 100 × rate ×
  term`: no 0 above the rich cash, no 999,999,999 cap.
- Newspaper pictures: see [`ui.md`](ui.md) 3.1 (JOURNAL / TITRE / PHOTO instead of `NEWS<n>.256`).
- The music: AdLib `NW<n>.ADD`, played by OpenA4 ([`formats/adlib-music.md`](formats/adlib-music.md), issue #279).

### 17.1 Code rules of the editions that are not money (issue #280)

Each item compared routine by routine (same method as above), the marked ones checked in the running original
(headless DOSBox). Classic follows the imported edition through the same profile (`economy.currency`,
`CurrencyRules`).

| Item | German CD (reference) | US CD | English floppy | OpenA4 Classic |
|---|---|---|---|---|
| `calendar_day_type` `1177:244c` (day type at 0:00, bank and exchange closed when ≠ 0) | holiday table, Monday windows, weekend, then type **4** for 1–3 January and 26–31 December | **no type 4**: 1 January and 26 December stay holidays (2), 2–3 January and 27–31 December are working days **(verified: US 0 / German 4 on 2 Jan and 27 Dec, US 2 on 1 Jan and 26 Dec)** | as German | follows (`new_year_rest`) |
| holiday tune (`1177:2588`, track 8 at 0:00 of a type-2 day) | `music_play(8)` at every speed (above speed 61 it stops the CD and drops the request) | requested only at speed ≤ 61, so a fast game keeps its track | as German | follows (`holiday_music_slow_only`) |
| status clock `1177:2154`, date printer `28ad:0768`, pause window `586a:023e` cursor | `WDAY d MON … y`, `TT MMM J JJJ` | `YEAR y MON d (WDAY)`, `Y JJJ MMM TT` **(verified: captures)** | as US | follows ([`ui.md`](ui.md) 1, 17) |
| CD driver requests `4864:03bc` / `04fe` (MSCDEX IOCTL control blocks for the CD audio) | sub-channel / control codes 13 and 4 | 12 and 3 | no CD | no game rule (OpenA4 plays decoded tracks) |
| level window `1177:2650` | Esc closes via the window code | an extra `ui_event == 0x1B` test closes it | (learning mode, below) | no rule change |
| sim_clock_advance `1177:14de`, music_play `4820:0196` | | identical (the matcher's "changed" was a jump table) | | — |
| subsidiary sales limit (`0x1C00 / 3 + 10` against `DS:0x15FC`, text 0x13) | | identical | identical | — |
| monthly decay of `DS:0x15FC` | −3, not below 0 | −3 | −3, **one more in the learning mode** **(verified: 10 → 7, 5 → 2, 2 → 0; with scenario 1: 10 → 6)** (the "−1" noted in #274 was a misreading) | −3; learning mode: #281 |
| win `check_game_end` `1177:1b0e` (cash ≥ 1,900,000,000) | news 0x3A, CODES window, game won | as German | **news 0x3A only** (once: its used bit), the game goes on; the check then clamps cash to 2,000,000,000 **(verified: cover shown once, game ran 11 more hours at 1.95 × 10⁹)** | follows (`win_ends_game`; the news through `World::on_win_news`) |
| lose sequence | OVER0x pictures, then `wait_any_event` `2965:006d` | as German | no wait after the pictures | not followed (OpenA4 shows its own closing text) |
| end code `4c42:000c` | | bands only | other register allocation, **same digit formula** (the bands differ, section 17 table) **(verified: the three original routines run under an emulator against OpenA4's formula, 4,920 inputs each, 0 differences)** | follows (bands) |
| save-game protection (floppy `check_game_end` + `1e24:0608`) | — | — | while flag `DS:0x2A70` ≠ 0 and cash ≥ 7,000,000, every game hour a question about the manual (an A IV share price of a past month); a wrong answer repeats it, a right one clears the flag ("WELCOME TO AIV NETWORKS...") **(verified)** | dropped (copy protection, ADR 0011) |
| low-cash warning `1177:2f1a` (after the tool price `2142:0a9c`, section 2) | message 0x35 below 100,000 | as German | an empty routine: never | follows (`low_cash_warning`, #282) |
| learning mode (scenario `DS:0x0FA4` = 1; floppy `DS:0x0FA6`) | only the satellite train / bus toggle is blocked at stages 1 and 2 (`3df6:1754`; not modelled) | as German | the main loop (floppy `0x2000`, speaker `0x23`) refuses events `0x98` / `0xCD` (level window) with line `0x79`, `0x106..0x109` (bus tools) with `0x78`, `0x114 0x115 0x118 0x119 0x11A` with `0x7A` and drops the event; `3df6:13c4` refuses `0xDD` / `0xE2` (the satellite BUS buttons) with `0x78`; the level window `0x79` again; `438a:0184` refuses `0x3EC..0x3EE` with `0x78` (only reachable for the bus schedule, which cannot open: not modelled); tower turnover `1bba:135e`: V / 6 × 12 / 10 instead of V / 6 × (index / 2) / 50; the monthly counter decay 4 instead of 3 **(verified 10 → 6)** | follows for the floppy profile on scenario 1 = Como (`learning_mode`, #281): the refusals in `GameApp::learning_refuses`, turnover and decay in the sim; not the German toggle block |

The floppy's other "unmatched" routines (about 300 by the function matcher) were walked with the byte-window
alignment of section 17: apart from the money sites, the items above and presentation (vehicle follow, options
window, message digits, music timing), the city and economy routines are the same (e.g. `city_block_update`, the
subsidiary sales limit).

### 17.2 The German floppy v1.06 (issue #302) *(code; start cash and date order verified headless)*

The German floppy is the English floppy's program (same module layout and relocations) with German texts and German
money: an alignment of the two floppy programs instruction by instruction (unique 10-instruction anchors, then
operand by operand) leaves only these differences, besides jump tables, DGROUP offsets and one added drive-detection
helper.

| Item | English floppy | German floppy | OpenA4 (`economy.currency` 3, `Currency::dm_floppy`) |
|---|---|---|---|
| divisor D (every site of the table in section 17) | 10 | **4** | 4 |
| money constants (start cash, share prices and spreads, A IV price on load, super projects, plane, ship, factory fees, station values, end-code bands, bus fare divisor) | pounds | **the German CD's** (e.g. start cash 12,500,000 **verified**: a new game on Goteborg started at 12.5 million, the English floppy at 5 million; end code step `15,000,000 / 4`) | German values |
| subsidiary value `2142:11f4` | u = 22 v / 5, base 200 u, growth 150 N | u = **11 v / 5** (German), base 500 u, growth **150 N** (floppy) | `subsidiary_unit` 11, base 500, growth 150 |
| subsidiary asset term `408a:0b64` | `low32(10 V)` | **low 32 bits of 25 V** | `wrap32(f V)` |
| news events 1 / 2 / 0x78 / 0x79 | −50,000 / −100,000 / none / −50,000 | **−125,000 / −250,000 / none / −125,000** (a quarter of the CD's for 1 and 2) | the same (`news_event_cash`) |
| learning mode, tools `0x114 0x115 0x118 0x119 0x11A` | line `0x7A` | line **`0x79`** (the level-window line) | `learning_tool_line` |
| save-game protection threshold | 7,000,000 | 15,000,000 | dropped (ADR 0011) |
| status clock and pause window date | English order | **German order** (`DO 3 APR JAHR 1 7 AM`, **verified**) | `ExeLayout::english_date` false |
| category margin bytes `DS:0x3E02..` (last three) | 60 / 90 / 200 | 50 / 70 / 130 | read from the program |

Everything else follows the English floppy: calendar (German), loans (floppy order, no own sixth-loan text, interest
without cap), win without end, no low-cash warning, learning mode on Como (decay 4, tower turnover × 12 / 10). The
US CD and the English floppy use u = 22 v / 5 in the subsidiary value; OpenA4 models it as
`CurrencyRules::subsidiary_unit` (22 for dollars and pounds, 11 for the German CD and floppy; #303; checked statically
in the code of all four builds, not in a running English build).

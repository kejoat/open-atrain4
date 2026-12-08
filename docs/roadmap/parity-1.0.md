# Parity list for 1.0: Classic mode against the original

Milestone M10 ends when this list is closed ([`../plan.md`](../plan.md) section 7). It collects, from the specs and
the verification records, **every known difference** between the remake's Classic mode and the original, every open
*hypothesis* that can change gameplay, and how each area was verified. Compiled 2026-12-06 from `main` 9e04cac,
**audited 2026-12-07 against the closed issues and `main` 0905a10**; details stay in the linked spec sections (this
list only points to them).

**Classic mode** here means: vanilla rules (no mods, no rule options, every remake extra off), the Classic 640×480
canvas, the German CD data. The target is ADR [0009](../decisions/0009-fidelity-and-clean-room.md): simulation
bit-exact, screen pixel-exact (palette indices) for the same sequence of inputs. Widescreen, HD art, the editor and
the remake extras are outside this list; they must only stay **off** in Classic mode (last section).

Status per row: **Blocker** = must be closed (fixed, verified or explicitly accepted by the owner) before 1.0;
**Should** = fix before 1.0 if cheap, otherwise list in the release notes; **Accepted** = a deliberate or documented
difference that stays.

## 1. How parity was verified

| Area | Method | Coverage | Record |
|---|---|---|---|
| Map rendering | pixel comparison against the original's drawing code (M3.8 exit) | 3 maps × 5 positions, 3,054,225 / 3,054,225 pixels; earlier Berlin + Seattle, 10 positions | [`dependencies.md`](dependencies.md), [`m3.md`](m3.md) |
| Formats and saves | byte round-trips; remake saves loaded in DOSBox | every map and save of the editions round-trips; remake saves run in the original | [`../spec/formats/saves.md`](../spec/formats/saves.md) |
| Single routines | Unicorn oracle, random inputs against the original's machine code | tax, number printer, land, construction tools (8,958 + 12,909 cases on 12 maps), demand (3000/3000), bank, trading, cell setter, … | the *verified: oracle* marks in [`../spec/`](../spec/) |
| Transport | lock-step against the oracle | 30 days × 7 maps identical | [`../spec/transport.md`](../spec/transport.md) |
| City and market (M7) | lock-step, then the C++ remake without alignments | every `random_range` call and the daily state identical for 400 days on Como and Berlin | [`../spec/city-and-market.md`](../spec/city-and-market.md) 11 |
| Whole game session | long parity run: `openA4 --headless --new-game` against the original's first new game in the oracle, full state compared every day | round 3 (#2, 2026-12-06, 9e04cac): all 12 maps identical every day for 5 years or to the game end with the game clock; with the nominal clock four more rules found and fixed, then identical over the re-run spans. No player input; airport planes only since #54 (rows B1, B14) | city-and-market.md 11, transport.md 4.12 |
| News, factories, takeover | oracle lock-step with injected news | every news id 1…149 on Como, Vancouver, Seattle; factory production and demolition on Seattle and Vancouver (#55, c104d9a); takeover inputs week by week on Wien and Moskau (#51, #163) | city-and-market.md 4.5, 11 |
| Airport planes | oracle lock-step, headless DOSBox pixels | plane records identical on Wien (251 days) and Vancouver (121 days), plane pixels identical (#54, 976bb4e) | transport.md 4.13 |
| Vanilla DOSBox end-to-end | headless DOSBox (real-time randomness) vs the remake (nominal clock), 1 game year | round 3: Berlin, Seattle, Paris, Como: cash within ±1.1 %, share prices within ±4.5 % (the original's own spread), population, track length, subsidiaries alike | city-and-market.md 11 |
| User interface | UI parity audit: 232 captures of the original at Classic 640×480 vs the remake | first run 116 exact, 81 minor, 22 major, 11 missing (f1a8844); fixed in #53 (407689c); re-run for #223 on 56f64c21: 40 exact, 190 minor, 0 major (row B2) | [`../spec/ui.md`](../spec/ui.md), [`game-ui.md`](game-ui.md) |
| Editor maps in the original (M9.13) | headless DOSBox, vanilla EXE: editor maps played, saved in the original, loaded in the remake | 3 maps, passed after one fix (zoom 0 → R6003) | [`../design/map-editor.md`](../design/map-editor.md) 9 |
| Videos, FLC, palettes, title | captures compared pixel by pixel | title screen, news pictures (6-bit DAC rule), FLC animations | [`../spec/formats/`](../spec/formats/) |

## 2. Deliberate differences (Accepted unless marked)

| # | Difference | Why | Where | Status |
|---|---|---|---|---|
| A1 | **Random time term**: the original adds the BIOS tick count since start-up (real time) to every random number; the remake uses the **nominal clock** `floor(S × 7 / 720)` of the session's game ticks (saved as `rng.ticks`); pauses do not advance it. Real-time randomness is the rule option `tweak.real_time_rng`. With the nominal clock the vanilla end-to-end year matches within the original's own spread (section 1) | reproducible saves, replays and bug reports (ADR 0014) | ADR [0014](../decisions/0014-random-numbers.md) amendment, [`../spec/rng.md`](../spec/rng.md) | Accepted (owner, 2026-12-06: keep as designed, Classic vs remake documented; reference pace 72.8 BIOS ticks per game day; S continued from the save while the original restarts its term at every program start) |
| A2 | **Memory beyond the EMS page frame** (off-map candidate cells, land price walk at y = 128/129, cursor three rows above the map): the original reads whatever the DOS machine has there; the remake follows the reference DOSBox Staging set-up (zeros at `F000:3E00…3FFF`, fixed UI bytes `6a1a:4B18…4B27`) | other DOS set-ups differ, so one reference had to be chosen | city-and-market.md 1.12 and 2; transport.md 3.8.5 verification | Accepted |
| A3 | Off-map piece lookups in vehicle look-aheads (`1f6e:0536`, near portals) return "no piece" instead of another cell's or foreign memory | never reached in any lock-step run | transport.md 9 | Accepted |
| A4 | Building tools: remove mode with level −1 is refused (−7) instead of reading the previous byte of the cell list; the ski-slope check's uninitialised local is treated as non-zero | undefined behaviour in the original | transport.md 10 | Accepted |
| A5 | Stop length of schedule nibbles 12/13 in untested frames (buses) and car sprites j ≥ n: the original stores undefined values, the remake 0 | undefined values (*hypothesis* that nothing reads them; B14 runs buses) | transport.md 4.4, 9 | Accepted |
| A6 | Real-time pace: the original's speed is a CPU delay loop (speed has no effect on results, main-loop.md); the remake paces in real time. Only the music rule "speed ≤ 61" depends on speed | not simulation state | [`../spec/main-loop.md`](../spec/main-loop.md) | Accepted |
| A7 | Music stays on under the list windows and Optionen (the original stops it) | comfort | ui.md 18.3 | Accepted |
| A8 | Saves get the sidecar `OPENA4.JSON` next to the original files (random state, nominal clock, remake settings); the original files stay loadable by the original | ADR 0006 | saves.md | Accepted |
| A9 | Version number in the title corner (overlay, not on the canvas) | ADR 0018 | — | Accepted |
| A10 | A CD in a drive imports without music (raw CD-audio reads not implemented); an image or installed copy has it | installer scope | [`../installer.md`](../installer.md) | Should (documented on the import screen) |
| A11 | A plane on map row 127: the original's single-cell repaint leaves at most its top 2 pixel rows at the map's bottom edge until the next full redraw; the remake redraws whole frames | not recognisable in practice (#68) | transport.md 4.13 | Accepted |
| A12 | `DS:0x0FA4` (scenario number) = 1 also blocks the TRAIN / BUS toggle at stage ≤ 2; the purpose is unknown, the remake copies the rule | no difference | ui.md | Accepted |

## 3. Known gaps and divergences

Open rows first; closed rows stay until the release for reference.

| # | Gap and state | Status |
|---|---|---|
| B1 | **Whole-session lock-step on current `main`.** Round 3 (#2) and the #55 runs predate the airport planes (#54: main-loop step 12, landing income); the planes were compared only on their own. About 170 commits since | Round 4 ([#219](https://github.com/kejoat/open-atrain4/issues/219), 2026-12-08, main at 662221b8, nominal clock, planes and the first-game greeting overflow included, full state compared every day against the original's code in Unicorn): **0 differing days** on CD maps 01-08 and 10 (1826 days = 5 game years each); Como, Vancouver and CD map 09 were compared until the oracle stopped at a UI path it did not emulate. **#283 (2026-12-08, main at 1fb8af97, same harness)**: the oracle now answers DOS time/memory, EMS, VESA, INT 33h (no buttons, no movement) and INT 16h (one Esc per three empty polls) deterministically, so it runs through those screens. The three "coverage gaps" were the **game-over sequences** of the original: Como bankruptcy on 2 Jun year 2 (day 427), Vancouver bankruptcy on 29 Jan year 2 (day 303), CD map 09 hostile takeover (news 0x17) on 29 Oct year 1 (day 211); the remake ends on the same day in the same way (cash, D728, shares identical). **0 differing days up to and including the end day** on all three (Como 426, Vancouver 302, CD 09 210 days; on the end day itself only the original's own ending dialog differs: news memory on Como/Vancouver, map-layer hashes on CD 09; with that dialog left out CD 09 matches on day 211 too). After a game end the two sides are not comparable (the original runs its ending screens and then continues with the end flag set, the remake continues without them: from the next day the RNG state differs), so "5 full years" does not exist for these three maps in the original either. Control: CD map 01, 400 days, oracle output byte-identical with and without the stubs, 0 differing days against the remake. No divergence, no new issue. **Open**: an end-to-end DOSBox year |
| B14 | Lock-step with player actions (#221). The oracle (the original's own code in Unicorn) and the remake run the same scripted year on three maps (Berlin, Wien, Barcelona): about 50 actions each (loans incl. a 12M loan, rail/road/bus building, train and bus buying and scheduling, freight, subsidiary and share trades, land, a super project, demolition and vehicle sale, switching the window back to buy mode). Round 1 (366 days): Wien and Barcelona identical except fields later fixed under #248; Berlin identical until the bankruptcy on day 181 (#247 RNG counter on tool clicks, #248 sell-mode valuation flag, fixed separately). Round 2 (more actions, game-end dialog answered): Wien 366 and Barcelona 366 days with 0 differing days; Berlin 0 differing days over the 237 days the oracle can run (its game-end path at day 237 leaves the emulated code, so the original cannot be continued; the remake runs on). Berlin's "game-end path leaves the emulated code" at day 237 was the same bankruptcy ending screen as Como/Vancouver in B1; with the #283 oracle stubs the original can be continued past it, but the days after a game end are not comparable (see B1), so the Berlin result stands (not re-run). The driver (scripts, oracle patches) is local-only, not committed | verified, no open divergence beyond #247/#248; passive 5-year run: see B1 (round 4, #283) |
| B2 | **UI parity audit on the release candidate (re-run 2026-12-08 on `main` 56f64c21, #223).** 230 of 232 captures re-taken (title/08 and messages/02 not reproducible): 40 exact, 190 minor (capture timing, session state, test data: trains, cash, market, camera, save slots), 0 major. The System menu windows (system/01-09) now match; 2 real minor findings filed ([#257](https://github.com/kejoat/open-atrain4/issues/257) pause date field 2 px, [#258](https://github.com/kejoat/open-atrain4/issues/258) SPIELTAKT arrow highlight). Dark tile outline under the building cursor: no difference. Market numbers at a game start: not comparable by capture (different save/RNG), needs a same-seed sim check | **Blocker** until #257, #258 are fixed: [#223](https://github.com/kejoat/open-atrain4/issues/223) |
| B6 | Audio: the season change, MUSIK OHNE and the order at 0:00 are traced and checked in DOSBox on branch `fix-201-season-music`; the Friday 19:00, Monday 0:00, 25/26 December and holiday triggers are *code* | closed (#201): the season change, MUSIK OHNE and the 0:00 order checked in DOSBox; the other triggers stay *code* |
| B7 | Börse key 0x40 (`@`) sets the market trend state `DS:0x16C2` = 8 in the original (a hidden trend start, meaning open); the remake leaves it out | closed (#225): verified in DOSBox (unshifted `@` only), implemented (`stock_close` `trend_key`) |
| B15 | Small rules read from the code but never run: report window 75 signedness, the source of the Filialen LAND numbers, the fast-forward command, end code `DS:0x0FA6`, follow centring at zoom 2 / dual view, the message-box click at y ≥ 400, one Berlin Super Project pick, the save overwrite prompt | **Should**: [#225](https://github.com/kejoat/open-atrain4/issues/225) |
| B16 | New-game start speed: the original starts at 80 (`DS:0x0FAA`), the remake at 40 | closed (#208): a new game starts at 80 like the original |
| B17 | Bridge tool refuses a drag from an elevated track end out over water | closed (#194): the start rule documented (transport.md 3.8.2), Modern explains where to click |
| B18 | Long lock-step runs with a scripted player strategy (#259, on `main` 56f64c21). A driver reads the oracle's state every working day and acts through the original's own routines; the remake replays the same commands; the whole state is compared every day. Strategy: own A-IV shares above the takeover defence (9,400 of 18,500), cash above the tax due before 1 June and above loans falling due, bank loans when cash runs low (repaid by the game at their due date), a rail line, a road with buses and one new line, extension, train or bus per year, other companies' shares every 8 weeks, a subsidiary every 26 weeks, blocked vehicles taken off the map. Final queue (13 runs, 2026-12-08): 12 of 13 runs have 0 differing days. Full length: 10 years on maps 3, 6, 7, 8 and the second map-2 run (3,650 days each), 20 years on map 1 (7,300 days) and ~19.7 years on map 4 (7,179 days, loans up to 21 million, takeover defended). Cut short because the oracle stopped (unemulated DOS call or instruction limit), all with 0 differing days up to the stop: map 2 first run 7.8 years, Como 6.7 years, map 5 1.2 years, map 9 0.7 years, Vancouver 0.7 years. Win run on map 1: 2.1 years, cash cap reached, 0 differing days. Run on map 10: 0.7 years, **differs from day 30 (1 May, year 1)**: assets of one company, and so assets total, capital and profit, are higher in the original by 345,288 (own A-IV shares 6,908 at the stop, loan taken); filed as a parity issue. Not yet covered: 10 years on maps 5, 9, 10, Como, Vancouver; 20 years on a third map (map 5 stopped early); the oracle limits need raising. The driver is local-only, not committed | verified without divergence on 7 maps at full length; one divergence open (map 10), 5 runs incomplete |
| B3 | Airport planes | closed: modelled and verified (#54, 976bb4e; transport.md 4.13); the row-127 repaint is A11 (#68) |
| B5 | Oracle runs for factory production, factory demolition, every event id, the takeover ending | closed: #55 (c104d9a; all news ids 1…149 identical, three rules fixed), takeover #51 and #163 (24d7193) |
| B8 | Quick-panel option `DS:0x0EE4` | closed: it is SYMBOLLEISTE (DIP.DAT word 8), a setting in Optionen (#29) |
| B9 | `DS:0x0FA4` rule | moved to A12 |
| B10 | Paris train / growth difference | closed: Paris identical to its takeover in round 3 (#2) |
| B11 | Land tool hover price | closed: 4 × land_price at the ground pick (ui.md 16, 110875c) |
| B12 | Editor maps (M9.13): pixel comparison at 3 camera positions not done | Accepted: the renderer is verified on the original maps (M3.8) |
| B13 | CLI `sim run --map` vs the game session | closed: same `start_new_game` since a0e8dec |

## 4. Open hypotheses that can affect gameplay

Everything else marked *hypothesis* in the specs is UI wording, layout or a name. The ones that can change what a
player sees or gets:

| Hypothesis | Spec | Effect if wrong | Status |
|---|---|---|---|
| Project train after the player removes a tunnel part of a Super Project line | super-projects.md 11 | the project train | **Blocker** as part of B14 (#221) |
| Signedness of window 75's rows | ui.md 12 | wrong sign of very large values | closed (#225): unsigned rows, unsigned totals of 74, 75, 77 (oracle) |
| BAULAND counts also feed the Filialen LAND numbers | city-and-market.md 2 | display (both windows already use `land_counts`) | closed (#225): window 79 calls `1177:3630` (oracle) |
| Music triggers other than the season change (B6) | ui.md 18.2 | which track plays | Should (#201) |
| A click on a tower row's figure steps its storeys (office tool) | ui.md 16 | build UI only | Accepted (matches captures) |
| `DIALH` / `DIALF` = male / female voice texts | texts.md | wrong voice set | Accepted (both files load) |
| Satellite hover rectangle drawn only after the cursor moves | ui.md 4.4 | cosmetic | Accepted |

Closed since 2026-12-06: the growth view-mode quirk (city-and-market.md 1.11.6, *verified: oracle*, modelled through
`view_level`), the station G rise, the summer news and the takeover (lock-step, #51). Several "Open questions" and
"Requested checks" sections of the specs are stale; [#229](https://github.com/kejoat/open-atrain4/issues/229) sorts them
into closed, open (with an issue) and not gameplay-relevant.

## 5. Remake extras that must stay off in Classic mode

Each is off by default, and each that changes rules marks the save as remake-only: build over others' property (P1,
`extras.build_over`), auto-connect slopes (P3), ghost preview (P2, display only), unlimited catalogue (M9.16), Super
Project cost without the 16-bit wrap (`fix.construction.super_project_cost`), the other `fix.*` rule patches,
real-time randomness (`tweak.real_time_rng`), 64-bit cash (`tweak.cash_64bit`, #152), new-game lists longer than ten
rows outside Classic, one-click messages, mod content of every kind. Classic runs vanilla rules without changing the
stored choice (#87). **Check before 1.0 (Should):** [#227](https://github.com/kejoat/open-atrain4/issues/227), one
test that a fresh settings file plus a vanilla new game has every extra off and produces the same state hash as
`openA4-cli sim run` with no options (no such test exists yet).

## 6. How complete is the reverse engineering? (2026-12-07)

| Measure | Value | How it was counted |
|---|---|---|
| Main loop | every step identified and modelled; the last unknown routine (`4fa9:0360`) is the airport planes | main-loop.md |
| Whole-game lock-step | 12 of 12 maps identical every day for 5 years or to the game end, without player input (round 3) | city-and-market.md 11 |
| News | 149 of 149 ids identical in lock-step (0x17, the takeover, through #51) | #55 |
| Named routines | 324 of the EXE's 505 far-called routines (64 %) are in [`../re/labels.csv`](../re/labels.csv) (750 rows, data labels included); near-only helpers are not counted, the C runtime is part of the 505 | relocated far calls (`9A`) of the German CD `_.EXE` against labels.csv |
| Spec markers | "verified" 416 times in 17 spec files; "hypothesis" 48 times in 14 files, 13 of them in the six simulation specs (3 are file-level disclaimers) | text count over `docs/spec/` |
| Formats | every map, save and AV.DAT of the editions round-trips; some AV words have no known meaning but are kept byte-exact | saves.md "Open questions" |

In short: the rules that decide money, growth, the market, vehicles and news are known and checked against the
original's own code for games **without player input**. Open are the same comparison **with** player actions (B14), a
final run on current `main` (B1, B2) and a short list of small display rules (B15).

## 7. Blockers for 1.0 (summary)

1. B1: lock-step round 4 on 12 maps × 5 years with the airport planes, on current `main` (#219).
2. B14: lock-step with player actions (#221).
3. B2: UI parity audit on the release candidate, 0 major differences (#223).

Update this file when a row changes; remove rows that are closed and verified (git keeps the history).

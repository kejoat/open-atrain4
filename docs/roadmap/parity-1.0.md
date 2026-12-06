# Parity list for 1.0: Classic mode against the original

Milestone M10 ends when this list is closed ([`../plan.md`](../plan.md) section 7). It collects, from the specs and
the verification records, **every known difference** between the remake's Classic mode and the original, every open
*hypothesis* that can change gameplay, and how each area was verified. Compiled 2026-12-06 from `main` 9e04cac;
details stay in the linked spec sections (this list only points to them).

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
| Whole game session | long parity run: `openA4 --headless --new-game` against the original's first new game in the oracle, full state compared every day | 12 maps up to 5 years (2026-12-06, f1a8844): Berlin, Göteborg 5 years and Como to its bankruptcy identical apart from D1–D5 below; ships verified afterwards for 400 days on Wien, Barcelona, Washington and Vancouver to its bankruptcy | city-and-market.md 11, transport.md 4.12 |
| Vanilla DOSBox end-to-end | headless DOSBox (real-time randomness) vs the remake, 1 game year | Berlin, Seattle, Como: cash within ±1.2 %, population, track length, subsidiaries alike; share prices ~20 % apart (row A1) | city-and-market.md 11 |
| User interface | UI parity audit: 232 captures of the original at Classic 640×480 vs the remake | 116 exact, 81 minor, 22 major, 11 missing, 2 not reproducible (f1a8844); the ranked fixes are merged since (row B2) | [`../spec/ui.md`](../spec/ui.md), [`game-ui.md`](game-ui.md) |
| Editor maps in the original (M9.13) | headless DOSBox, vanilla EXE: editor maps played, saved in the original, loaded in the remake | 3 maps, passed after one fix (zoom 0 → R6003) | [`../design/map-editor.md`](../design/map-editor.md) 9 |
| Videos, FLC, palettes, title | captures compared pixel by pixel | title screen, news pictures (6-bit DAC rule), FLC animations | [`../spec/formats/`](../spec/formats/) |

## 2. Deliberate differences (Accepted unless marked)

| # | Difference | Why | Where | Status |
|---|---|---|---|---|
| A1 | **Random time term**: the original adds the BIOS tick count since start-up (real time) to every random number; the remake uses the **nominal clock** `floor(S × 7 / 720)` of the session's game ticks (saved as `rng.ticks`); pauses do not advance it. Real-time randomness is the rule option `tweak.real_time_rng`. Explains the ~20 % share-price gap of the vanilla end-to-end year (the deterministic `game_clock` term had a fixed daily drift) | reproducible saves, replays and bug reports (ADR 0014) | ADR [0014](../decisions/0014-random-numbers.md) amendment, [`../spec/rng.md`](../spec/rng.md) | **Blocker (owner decision)**: the amendment is "pending owner review" (reference pace 72.8 BIOS ticks per game day; S continued from the save while the original restarts its term at every program start) |
| A2 | **Memory beyond the EMS page frame** (off-map candidate cells, land price walk at y = 128/129, cursor three rows above the map): the original reads whatever the DOS machine has there; the remake follows the reference DOSBox Staging set-up (zeros at `F000:3E00…3FFF`, fixed UI bytes `6a1a:4B18…4B27`) | other DOS set-ups differ, so one reference had to be chosen | city-and-market.md 1.12 and 2; transport.md 3.8.5 verification | Accepted |
| A3 | Off-map piece lookups in vehicle look-aheads (`1f6e:0536`, near portals) return "no piece" instead of another cell's or foreign memory | never reached in any lock-step run | transport.md 9 | Accepted |
| A4 | Building tools: remove mode with level −1 is refused (−7) instead of reading the previous byte of the cell list; the ski-slope check's uninitialised local is treated as non-zero | undefined behaviour in the original | transport.md 10 | Accepted |
| A5 | Stop length of schedule nibbles 12/13 in untested frames (buses) and car sprites j ≥ n: the original stores undefined values, the remake 0 | undefined values (*hypothesis* that nothing reads them) | transport.md 4.4, 9 | Accepted |
| A6 | Real-time pace: the original's speed is a CPU delay loop (speed has no effect on results, main-loop.md); the remake paces in real time. Only the music rule "speed ≤ 61" depends on speed | not simulation state | [`../spec/main-loop.md`](../spec/main-loop.md) | Accepted |
| A7 | Music stays on under the list windows and Optionen (the original stops it) | comfort | ui.md 18.3 | Accepted |
| A8 | Saves get the sidecar `OPENA4.JSON` next to the original files (random state, nominal clock, remake settings); the original files stay loadable by the original | ADR 0006 | saves.md | Accepted |
| A9 | Version number in the title corner (overlay, not on the canvas) | ADR 0018 | — | Accepted |
| A10 | A CD in a drive imports without music (raw CD-audio reads not implemented); an image or installed copy has it | installer scope | [`../installer.md`](../installer.md) | Should (documented on the import screen) |

## 3. Known gaps and divergences

| # | Gap and state | Status |
|---|---|---|
| B1 | **Long parity re-run after the fixes.** The 2026-12-06 run found D1 (`DS:0x15FC` at a new game), D2 (population history shift), D3 (category-0 subsidiaries in the month result), D4 (ships not modelled), D5 (track milestone going down), and Paris drifting from 1 May (loop B reading y = −1 beyond the frame). All are fixed on `main` (d66cfca, 0684b94, f2b3096, be6b25c, 8ce7760), but the full 12 maps × 5 years run has not been repeated since; Paris (train and growth of stations 24/25 from 1 May) is only *expected* to be fixed by 8ce7760 | **Blocker**: re-run the session lock-step on all 12 maps; every remaining divergence must be fixed or listed here |
| B2 | **UI parity audit re-run.** The ranked findings of the audit (satellite map and stage arrows, map-window windows and CODES, click-through on press, SPIEL SICHERN caption, follow vehicle, FAHRPLAN rows and first vehicle, office storey labels, dashes and offsets in the vehicle windows, System menu behind its sub-windows, Bank per-cent glyph, news palette, list rows and drive box, price field "-") are merged (78d2cf3, 1428fb9, f2a2b0b, 6275d23, a3f6c58, a2f04f6, 87c175d, ed36b43, fd90687, 074ebd5, 6f8b40f) but not re-captured. Open "verify before fixing" items: Gesamtplan 1/8, the dark tile outline under the building cursor, land price "0" vs "-", market numbers at a game start | **Blocker**: repeat the 232-capture audit; 0 major, every minor explained |
| B3 | **Airport planes** (`4fa9:0000` / `0348`, state `5c31:1A7C` / `1AAC`) are reported by the construction tools but not modelled: no planes on the map; whether they touch simulation state (bookings, blocking, sounds) is unknown | **Blocker**: RE the plane routines; model them or show they are display only and draw them |
| B4 | **Tax skip after reloading a 1 June save before 09:00** (verified in the vanilla game: the year's tax is cleared without payment). The mechanism is not understood (*hypothesis*: post-load first-tick state) and no remake test covers it | **Blocker**: find the mechanism (oracle on the load + first ticks) and add a test that the remake skips the tax the same way |
| B5 | Rules never run in the oracle: factory production (`1b60:0002`, no factory on Como or Berlin), `material_ring` / `material_check` as a model, the event effects of city-and-market.md 6.3 other than 0x03, 0x07/0x0A, 0x29, 0x30, 0x3F, 0x40, 0x85…0x95, the takeover ending, the lock-step of the factory demolition | **Blocker**: oracle runs on a map with a factory (editor map or Seattle/London saves) and one per remaining event id |
| B6 | Audio: clock-trigger order (season, Friday 19:00, Monday 0:00, 25/26 December, holiday), season music at a new game, the hold of the speed > 61 rule are *hypotheses* (ui.md 18.3) | **Should**: check in DOSBox with the tick gate; confirm every hook listed in ui.md 18.3 is wired (MUSIK buttons, Spielinfo, game-end number) |
| B7 | Börse key 0x40 (`@`) sets the market trend state `DS:0x16C2` = 8 in the original (a hidden trend start, meaning open); the remake leaves it out | **Should**: implement (one line) or document as a removed debug key |
| B8 | The quick-panel option `DS:0x0EE4` (DIP.DAT, *guess* "Quick Menu") has no setting in the remake; with it on, the original ignores the sub-menu events 0x80…0x83 and zeroes the menu state on load | **Should**: confirm the option's meaning in DOSBox, add the setting |
| B9 | `DS:0x0FA4` (scenario number) also blocks the TRAIN / BUS toggle at stage ≤ 2 when it is 1; the meaning is open | Should (the remake copies the rule) |
| B10 | Paris and other ship maps: one remaining *open* train / growth difference noted in transport.md 4.12 (see B1) | covered by B1 |
| B11 | Land tool hover price (12,000 in a capture vs 7,500 booked) | closed: the hover is the building tools' preview, 4 × land_price at the ground pick (ui.md 16, verified in the original 2026-12-06; 110875c) |
| B12 | Editor maps (M9.13): the pixel comparison at 3 camera positions was not done (the original cannot be frozen without the tick gate) | Accepted: the renderer is verified on the original maps (M3.8); editor maps use the same renderer |
| B13 | The CLI `openA4-cli sim run --map` was the M7 reference and differed from the game session; since a0e8dec it builds its state with `save::start_new_game` like the session | closed |

## 4. Open hypotheses that can affect gameplay

Everything else marked *hypothesis* in the specs is UI wording, layout or a name. The ones that can change what a
player sees or gets:

| Hypothesis | Spec | Effect if wrong | Status |
|---|---|---|---|
| Growth with the map in underground view vs normal view (quirk 1.11.6) and tower storeys only near material piles: requested checks 1–7 of city-and-market.md 10 (station G rise, summer news, takeover at > 50 %, share-sale fees, B[1] buffer) | city-and-market.md 10 | growth and market details | **Blocker** as part of B1/B5 (most are covered by the lock-step; run the remaining in-game checks) |
| A click on a tower row's figure steps its storeys (office tool) | ui.md 16 (1593) | build UI only, not rules | Accepted (matches captures) |
| Sales bar and report rows: the signedness of window 75's rows | ui.md 12 | wrong sign display of very large values | Should |
| BAULAND counts also feed the Filialen LAND numbers | city-and-market.md 2 | display | Should |
| Music trigger order (B6) | ui.md 18.3 | which track plays | Should |
| `DIALH` / `DIALF` = male / female voice texts | texts.md | wrong voice set for a text | Accepted (both files load) |
| Satellite hover rectangle drawn only after the cursor moves | ui.md 4.4 | cosmetic | Accepted |

## 5. Remake extras that must stay off in Classic mode

Each is off by default, and each that changes rules marks the save as remake-only: build over others' property (P1,
`extras.build_over`), auto-connect slopes (P3), ghost preview (P2, display only), unlimited catalogue (M9.16), Super
Project cost without the 16-bit wrap (`fix.construction.super_project_cost`), the other `fix.*` rule patches,
real-time randomness (`tweak.real_time_rng`), new-game lists longer than ten rows outside Classic, title edge fill,
one-click messages and the full System button (Optionen comfort options), mod content of every kind. **Check before
1.0 (Should):** one test that a fresh settings file plus a vanilla new game has every extra and comfort option off and
produces the same state hash as `openA4-cli sim run` with no options.

## 6. Blockers for 1.0 (summary)

1. A1: owner confirms the nominal clock (or chooses another default).
2. B1: long parity re-run on 12 maps × 5 years after the fixes; Paris included.
3. B2: UI parity audit re-run (232 captures), 0 major differences.
4. B3: airport planes (RE + model or draw).
5. B4: the 1 June reload tax skip (mechanism + test).
6. B5: oracle runs for factory production, the remaining event ids, the takeover ending and the factory demolition,
   plus the remaining in-game checks of city-and-market.md 10.

Update this file when a row changes; remove rows that are closed and verified (git keeps the history).

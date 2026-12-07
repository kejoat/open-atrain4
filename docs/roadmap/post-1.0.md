# After 1.0: planned extras

**Owner decision 2026-12-05 (evening): all items here start now** (P1, P2, P3, M9.15 incl. RE, M9.16, D6, MUX, D4 client without hosting); they no longer wait for 1.0. Vanilla stays bit- and pixel-exact; each item is a remake extra that is
**off in vanilla mode** and, where it changes game rules, marks saves as remake-only (like M9.16).

| Item | What | Source |
|---|---|---|
| M9.15 Super Project | RE of the super projects, editor support, placement in the game | [`m9.md`](m9.md), [`../design/super-project.md`](../design/super-project.md) |
| M9.16 Unlimited catalogue | option that lifts the 511 catalogue-stack limit (E7) | [`m9.md`](m9.md) |
| D6 Larger art | replacement art in larger sizes, true-colour/limited-palette PNG. **Engine support built** (started early, owner 2026-12-05): loading, checks, map renderer, `map render --scale`. **Shown in the game window** (2026-12-06, decided by Claude, pending owner review): cosmetic mods (pictures, palettes, sprites) applied in the game, HD map and pictures as layers under the 8-bit canvas. `--bench-frames 600`, release, 1080p window (canvas 960×540 at 2×), new game on map 1 at speed 40 (map redrawn every frame), headless: without HD mods 3.2–3.7 ms per frame (before this change: 3.6–4.1, the same within noise); with 2× true-colour art for all 320 sprites and 20 pictures 46–53 ms at first (map 17–20, conversion 12–14, present 16–19); since the performance pass (2026-12-06, decided by Claude, pending owner review: HD map kept between frames, only changed tiles drawn, converted and uploaded as one window picture, design hd-art.md 5.2) 4.5 ms (vanilla 4.6 in the same run), 4K with 3×/4× art 10–12 ms (vanilla 9–10, before 170). Open: GPU palette path (design option D); mod fonts, sounds and texts in the game | [`m8.md`](m8.md), [`../design/hd-art.md`](../design/hd-art.md) |
| D4 Online mod index | signed static index, client on the Online page of the Mods window: **built** (libcurl + libsodium, D12); **no hosting for now**, no URL or key built in | owner decisions D4, D12, [`../design/mod-index.md`](../design/mod-index.md) |
| P1 Build over others' property | see below | owner idea 2026-12-05 |
| P1b Buy out multi-tile buildings (issue #22) | **done**: see below | owner idea 2026-12-06 |
| P1c Super Projects build over (issue #33) | **done**: see below | owner idea 2026-12-06 |
| P2 Ghost preview and removal highlight | **done** (built early, owner decision 2026-12-05): [`../design/ghost-preview.md`](../design/ghost-preview.md) | owner idea 2026-12-05 |
| P3 Auto-connect slopes | **done** (built early, owner 2026-12-05): see below | owner idea 2026-12-05 |
| W1 English screenshots for the English website | **after 1.0, not now**: re-capture every screenshot on the English site with the English edition (same scenes, windows and states as the German captures), so the English pages show English game text | owner idea 2026-12-06 |
| V1 Verify every game fact in the code | **after 1.0, not now**: audit all facts on the website and in the docs that come only from the manual or observation (not yet from code), and verify each against the original's code / oracle / headless DOSBox; mark what stays unverified | owner idea 2026-12-06 |

## P1 Build over property the player does not own

The original only lets the player build on free land or on land the player owns. Remake option: with **Shift** held
while placing, the tool may also replace buildings and land the player does not own.

- The placement info shows the **total cost**: the building itself + buying the properties that would be replaced +
  removal cost + land price.
- Placement is still refused where something blocks it (anything the original never lets the player buy or remove,
  technical limits such as slopes, stacks, tunnels or vehicles in the way). Which objects the original protects on
  purpose needs an RE pass before the design is fixed.
- Rule change, so saves made with it are remake-only.
- **Done 2026-12-05** (branch `feat-build-over`): RE in [`../spec/transport.md`](../spec/transport.md) 3.8.5g (the
  original has no ownership test when placing; ownership = the subsidiary table, tested only by the remove mode, after
  the booking; what the market never offers). Extra *Überbauen (Shift)* in Optionen, command `building_replace`:
  replaces single-cell market-category buildings the player does not own; purchase at the market valuation (value +
  commission), removal at the remove price, land with the replaced cells as own land; own and multi-cell buildings
  (multi-cell ones with a market category bought whole since P1b), stations, track and water refused; all or
  nothing; `OPENA4.JSON` `"remake_extras": ["build_over"]` + remake-only.

## P1b Buy out multi-tile buildings

Owner idea 2026-12-06 (issue #22). P1 refuses multi-cell buildings. Remake option: with the same Shift gesture, also
allow buying out and replacing **multi-tile buildings** the player does not own. Rule change, so saves made with it are
remake-only (`"remake_extras"`). Off in vanilla mode.

- **Done 2026-12-07** (branch `feat-p22-multicell-buyout`, on top of the cursor snap of #118 / #139): spec
  [`../spec/transport.md`](../spec/transport.md) 3.8.5g (P1b) and 3.8.5h. The class-0 buildings with a market category
  (Vergnügung, Stadion, the leisure buildings, Messehalle) are bought whole from any of their cells: the cursor grid
  tells which cells form one building (`city::footprint_cells`); price = P1's market offer summed over every cell plus
  the remove click's price once; refused when the player owns it (a subsidiary on any of its cells) or one of its cells
  has track. Shared helper `city::town_building` behind build over (`building_replace`), the ABREISSEN tool
  (`building_demolish` / `demolish_target`, outline and ghost on every cell) and the ghost (`building_sketch` clears
  the whole building). Still protected: factories, the big towers 0xA2…0xA6 (never offered; their cells do not tell the
  anchor), tool-15 objects, ski slopes, water projects, airport and port (no market category), and the Super Projects'
  line keeps P1's single-cell rule. *Decided by Claude, pending owner review:* the per-cell purchase (the market lists
  such a building once, at one piece; summing makes the price grow with the size) and the single removal (the
  original's remove click charges one build price for the whole footprint).

## P1c Super Projects build over obstacles on their line

Issue #33. In the original a blocked cell pauses the construction until the obstacle is gone, and a line that is
blocked when picked is refused (a blocked start cell never builds). Remake option **PROJEKT ÜBERBAUEN / PROJECT
BUILDS OVER** (Optionen, after *Überbauen (Shift)*; off by default and in the vanilla reference): the buildings on
the line that P1 may replace are bought at P1's price (Filialen value + commission, plus the removal), shown in a
panel below the super-project window (ABLÖSE and the total with it), and removed at ACCEPT; protected objects (the
player's buildings, stations, track, multi-cell buildings, water, the other project) still block as in the original.
Rule change: `"remake_extras": ["sp_build_over"]` + remake-only.

- **Done 2026-12-06** (branch `feat-sp-buildover-33`): spec [`../spec/super-projects.md`](../spec/super-projects.md)
  12, design [`../design/super-project.md`](../design/super-project.md) 7. Removal at ACCEPT rather than on arrival
  (decided by Claude, pending owner review; reasons in the spec).

## P2 Ghost preview and removal highlight

- While placing, the cursor shows the actual building **semi-transparent** at the target position, tinted slightly
  **red** when placement would be refused (with the reason in the info box).
- While removing, the object under the cursor is **highlighted** (semi-transparent or tinted) so it is clear what will
  be removed.
- Display only, no rule change; vanilla mode keeps the original cursor.
- Owner addition 2026-12-05: growing and shrinking too (station VERGR / VERKL, track extensions, tower storeys).
- **Done:** Optionen → BAUVORSCHAU (on in the remake, off with the Classic canvas); design and implementation in
  [`../design/ghost-preview.md`](../design/ghost-preview.md). The super-project dialog (windows 55 / 56) shows its line too (SP.4, [`../design/super-project.md`](../design/super-project.md) 7).

## P3 Auto-connect slopes and road / track ends

The original refuses a slope (ramp) whose end meets a road or track piece without a side toward it (a corner, a road
running across, a switch without that branch): message "no connecting track". Remake option **RAMPEN ANSCHLIESSEN /
AUTO-CONNECT RAMPS** (Optionen; editor: slope mode checkbox): the click first opens such an end piece, exactly as the
player would by hand (one-step drag toward the slope, remove click on the cell it laid), and the price box shows the
total. Rules, the refusals that stay and why saves are **not** remake-only: [`transport.md`](../spec/transport.md)
3.8.3a. Off = the original.

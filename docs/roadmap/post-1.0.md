# After 1.0: planned extras

Everything here waits until 1.0 is released. Vanilla stays bit- and pixel-exact; each item is a remake extra that is
**off in vanilla mode** and, where it changes game rules, marks saves as remake-only (like M9.16).

| Item | What | Source |
|---|---|---|
| M9.15 Super Project | RE of the super projects, editor support, placement in the game | [`m9.md`](m9.md), [`../design/super-project.md`](../design/super-project.md) |
| M9.16 Unlimited catalogue | option that lifts the 511 catalogue-stack limit (E7) | [`m9.md`](m9.md) |
| D6 Larger art | replacement art in larger sizes, true-colour/limited-palette PNG. **Engine support built** (started early, owner 2026-12-05): loading, checks, map renderer, `map render --scale`; open: showing it in the game window (needs cosmetic mods in the game + a second texture) | [`m8.md`](m8.md), [`../design/hd-art.md`](../design/hd-art.md) |
| D4 Online mod index | signed static index, client in the Mods window (no hosting for now); format, `file://` client and `mod index build|verify` done, HTTPS + signature check wait for D12 | owner decision D4, [`../design/mod-index.md`](../design/mod-index.md) |
| P1 Build over others' property | see below | owner idea 2026-12-05 |
| P2 Ghost preview and removal highlight | see below | owner idea 2026-12-05 |
| P3 Auto-connect ramps and road/track ends | see below | owner idea 2026-12-05 |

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
  commission), removal at the remove price, land with the replaced cells as own land; own and multi-cell buildings,
  stations, track and water refused; all or nothing; `OPENA4.JSON` `"remake_extras": ["build_over"]` + remake-only.

## P2 Ghost preview and removal highlight

- While placing, the cursor shows the actual building **semi-transparent** at the target position, tinted slightly
  **red** when placement would be refused (with the reason in the info box).
- While removing, the object under the cursor is **highlighted** (semi-transparent or tinted) so it is clear what will
  be removed.
- Display only, no rule change; vanilla mode keeps the original cursor.

## P3 Auto-connect ramps and road/track ends

Placing a 4×1 piece such as a ramp is refused when the road or track it joins does not end there (for example a corner
or edge piece without an open side). Remake option: the tool replaces that piece automatically with the matching
open-ended piece (and shows it in the placement preview and cost), as long as nothing else blocks the placement.
Rule change for vanilla behaviour, so it is off in vanilla mode; which joins the original refuses on purpose needs a
short RE check first.

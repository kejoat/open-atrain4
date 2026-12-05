# After 1.0: planned extras

Everything here waits until 1.0 is released. Vanilla stays bit- and pixel-exact; each item is a remake extra that is
**off in vanilla mode** and, where it changes game rules, marks saves as remake-only (like M9.16).

| Item | What | Source |
|---|---|---|
| M9.15 Super Project | RE of the super projects, editor support, placement in the game | [`m9.md`](m9.md), [`../design/super-project.md`](../design/super-project.md) |
| M9.16 Unlimited catalogue | option that lifts the 511 catalogue-stack limit (E7) | [`m9.md`](m9.md) |
| D6 Larger art | replacement art in larger sizes, true-colour/limited-palette PNG | [`m8.md`](m8.md) |
| D4 Online mod index | hosted index of mods (no hosting for now) | owner decision D4 |
| MUX videos | playback of the CD's MUX videos | ADR 0010, [`m2.md`](m2.md) |
| P1 Build over others' property | see below | owner idea 2026-12-05 |
| P2 Ghost preview and removal highlight | **done** (built early, owner decision 2026-12-05): [`../design/ghost-preview.md`](../design/ghost-preview.md) | owner idea 2026-12-05 |

## P1 Build over property the player does not own

The original only lets the player build on free land or on land the player owns. Remake option: with **Shift** held
while placing, the tool may also replace buildings and land the player does not own.

- The placement info shows the **total cost**: the building itself + buying the properties that would be replaced +
  removal cost + land price.
- Placement is still refused where something blocks it (anything the original never lets the player buy or remove,
  technical limits such as slopes, stacks, tunnels or vehicles in the way). Which objects the original protects on
  purpose needs an RE pass before the design is fixed.
- Rule change, so saves made with it are remake-only.

## P2 Ghost preview and removal highlight

- While placing, the cursor shows the actual building **semi-transparent** at the target position, tinted slightly
  **red** when placement would be refused (with the reason in the info box).
- While removing, the object under the cursor is **highlighted** (semi-transparent or tinted) so it is clear what will
  be removed.
- Display only, no rule change; vanilla mode keeps the original cursor.
- Owner addition 2026-12-05: growing and shrinking too (station VERGR / VERKL, track extensions, tower storeys).
- **Done:** Optionen → BAUVORSCHAU (on in the remake, off with the Classic canvas); design and implementation in
  [`../design/ghost-preview.md`](../design/ghost-preview.md). Open: the super projects once their tool exists (M9.15).

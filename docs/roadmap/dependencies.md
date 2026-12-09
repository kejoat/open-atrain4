# Dependency map and parallel tracks

What can run at the same time. Milestones and their exit criteria: [`../plan.md`](../plan.md) section 7; packages:
`m0-m1.md`, `m2.md`, `m3.md`, [`m8.md`](m8.md), [`m9.md`](m9.md), [`game-ui.md`](game-ui.md). Updated whenever a
package starts or finishes.

## Principle

Reverse engineering (RE) of a topic only needs the Ghidra text export, snapshots and captures, so RE of different
topics runs in parallel and **ahead** of the code that uses it. C++ work starts as soon as its spec exists. Each
milestone's exit test (pixel/tick identical to the original) needs both.

Scarce resources (one user at a time): the Windows Sandbox (captures, scripted play), the Ghidra project itself
(writes; the text export is read-only and shared), and the shared files `docs/re/labels.csv`, `original/README.md`
and the skill (merged by the coordinating session only).

## Graph

```mermaid
flowchart LR
  subgraph RE["Reverse engineering (spec first)"]
    R3a["M3 RE: map layers, variants ✔"]
    R3b["M3 RE: runtime sprites, terrain walls, special ids, minimap"]
    R4["M4 RE: clock/speed, balance, taxes, bank/loans, rule options"]
    R4u["M4 RE: window system (A4.FMT drawing), messages, input"]
    R5["M5 RE: all save files (AV/AP/AS/AT/PB/SB/DC/MA/CE/CI/CJ)"]
    R6["M6 RE: tracks, stations, trains/buses, schedules, passengers/freight"]
    R7["M7 RE: city growth, land, branches, stocks, news, win/lose"]
  end
  subgraph CPP["C++ remake"]
    C3m["M3.4 map model"]
    C3r["M3.5 map renderer"]
    C3c["M3.6/3.7 camera, widescreen, map viewer"]
    C4s["M4 sim core: clock, economy"]
    C4u["M4 UI: windows, fonts, messages, input"]
    C5["M5 save/load"]
    C6["M6 transport sim"]
    C7["M7 city/economy sim"]
    C8["M8 mods"]
    C9["M9 map editor"]
    C10["M10 audio/video, installers, 1.0"]
  end
  V3["M3.8 verification: captures 3 maps x 3 views"]
  W["Website (ADR 0016), grows with every milestone"]

  R3a --> C3m --> C3r --> C3c
  R3b --> C3r
  C3r --> V3
  R4 --> C4s
  R4u --> C4u
  C3c --> C4u
  R5 --> C5
  C3m --> C5
  C4s --> C5
  R6 --> C6
  C5 --> C6
  R7 --> C7
  C6 --> C7
  C4u --> C8
  C7 --> C8
  C3r --> C9
  C5 --> C9
  C6 --> C9
  C8 --> C9
  C8 --> C10
  C9 --> C10
```

## Tracks and status (2026-12-05 morning)

| Track | Status |
|---|---|
| RE: M3 map view, M4 economy + UI, M5 saves, M6 transport (+ purchase/construction), M7 city/market | done (specs in docs/spec/); M7 verified in lock-step with the original (all draws of the first fiscal year on Como and Berlin; Como's year-2 bankruptcy is the original's behaviour) |
| M3.4 map model, M3.5 map renderer (pixel-identical: Berlin + Seattle, 10 positions, 1,526,131 pixels) | done |
| M3.6/3.7 camera, widescreen, interactive map app | done |
| M3.8 exit test | **met**: 3 maps × 5 positions, 3,054,225/3,054,225 pixels identical to the original's code |
| M4 sim core (clock, economy, bank), M4 UI layer (pixel-identical regions) | done |
| M5 save/load (all maps round-trip byte-identical) | done; remake saves load in the original (DOSBox, verified) |
| M6 C++ transport simulation | done (save wiring done); lock-step identical to the original (30 days × 7 maps) |
| M7 C++ city/market | done; fixes from the lock-step specs running (goal: 400 days identical on Como + Berlin) |
| M8 mods | **M8.0 command layer and M8.3 manifest validator done**; M8.1 next (after the M7 fixes); D1, D9 and D2 decided, so M8.7 and M8.2 are unblocked; D10 = libzip decided, so M8.4 is unblocked: packages [`m8.md`](m8.md), design [`../design/mod-api.md`](../design/mod-api.md) (owner decisions of 2026-12-05: D3 = (c), D4 = no hosting for now, D10 = libzip: all decided); hook dispatch (M8.8) waits for a stable M6/M7 tick |
| M9 map editor | **planned**: packages [`m9.md`](m9.md), design [`../design/map-editor.md`](../design/map-editor.md) (owner decisions of 2026-12-05: E1-E6, E8, E10 decided, E7 open); M9.0 construction RE done, M9.1 (oracle comparison, slopes, buildings) running; E1, E2 and E4 decided, so M9.2/M9.3 editor core + shell can start; track/station/vehicle tools build on the construction commands (drag and station tool with map editing exist since M8.0; M9.1 adds slopes, buildings and the oracle comparison); mod package export needs M8.3/M8.5 |
| Game UI (windows, panels, tools, sound) | **in progress** (G0b window framework done): packages G0a–G13 in [`game-ui.md`](game-ui.md), spec [`../spec/ui.md`](../spec/ui.md) 8–19 (inventory of every window, number printer verified in the oracle, sim effects of opening Bericht / Filialen / Wachstum); wave 0 = G0a (RE) + G0b (window framework), then up to 5 packages per wave; pixel tests against local captures of the original |
| M9.15 Super Project (editor part + remake extra) | SP.0 (RE) done 2026-12-05 ([`../spec/super-projects.md`](../spec/super-projects.md)); SP.1 (sim) needs M8.0; SP.2/SP.3 need SP.1, M9.3, M9.10; SP.4 needs SP.1, M9.3; plan in [`../design/super-project.md`](../design/super-project.md) |
| M10 release | **done: v1.0.0 released 2026-12-09** ([GitHub Releases](https://github.com/kejoat/open-atrain4/releases/latest)); packaging (ADR [0018](../decisions/0018-installers.md)): first-run import screen, `openA4 --import`, Inno Setup installer and AppImage as manual CI artifacts, version in the title corner; release checklist and draft-release workflow ([`../release.md`](../release.md)); Lua 5.5 for 1.0 (ADR [0019](../decisions/0019-lua-version-for-1.0.md)); open: code signing (owner, SignPath shortly before 1.0), audio/video completeness, the blockers of the parity list [`parity-1.0.md`](parity-1.0.md) |
| Website | owner chooses among mockup variations B1–B4 (local) |

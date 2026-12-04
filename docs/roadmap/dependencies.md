# Dependency map and parallel tracks

What can run at the same time. Milestones and their exit criteria: [`../plan.md`](../plan.md) section 7; packages:
`m0-m1.md`, `m2.md`, `m3.md`. Updated whenever a package starts or finishes.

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
  C8 --> C10
  C9 --> C10
```

## Tracks and status (2026-12-04)

| Track | Can start | Status |
|---|---|---|
| M3 RE rest (runtime sprites, terrain, special ids, minimap) | now | running |
| M3.4 C++ map model | now (spec `docs/spec/formats/maps.md`) | running |
| M4 RE economy/time | now (independent of M3) | running |
| M5 RE save files | now (independent) | running |
| M4 RE window system/messages | now (fonts/texts specs exist) | next free slot |
| M6/M7 RE | now, but lower priority (big) | after M4/M5 RE |
| M3.5 renderer, M3.6/3.7, M3.8 verification | after M3 RE + M3.4 | waiting |
| M4 C++ (sim core, UI) | after M4 RE (UI also after M3.6) | waiting |
| Website | now | running |

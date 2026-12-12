# Performance: the display benchmark

OpenA4 can measure what one frame costs on your machine: the CPU part (turning the game's 8-bit picture into colours
and copying it to the graphics card), the drawing part (scaling, optional display effects, the panels) and the total.
The numbers decide two things for the 1.x line: whether the optional display effects (scanlines, CRT, ...) are cheap
enough on **weak graphics** (integrated Intel/AMD graphics in a laptop), and whether the GPU palette work (#25) is
needed at all. The owner's own PC has a fast graphics card and cannot answer that question, so **measurements from
weak machines are wanted**.

## What is measured

`openA4 --bench-frames <n>` runs the game (new game, speed 40) for n frames with vsync off and prints, per part,
the average, 95th percentile and maximum in milliseconds per frame. With `--bench-json <file>` the same numbers are
written as JSON, the window is hidden (no visible window, nothing to click) and the program waits for the graphics
card after every frame, so `draw` is the real cost and not just the time to queue work.

| Part | Meaning |
|---|---|
| `convert` | CPU: the 8-bit canvas turned into RGBA colours (the palette conversion) |
| `upload` | CPU: the RGBA picture copied into the texture |
| `draw` | scaling, effect passes, panels, and (with `--bench-json`) the wait for the graphics card |
| `present` | `upload` + `draw` + bookkeeping, the old column |
| `sim`, `map`, `ui` | game simulation, map drawing, the rest of the game's own frame |
| `total` | the whole frame without the frame limiter's wait |

The gate for the GPU palette lookup (#25) is `convert` + `upload` at 4K with HD art; the budget for the effects is the
frame-time watchdog (default 40 ms) and the per-preset targets in
[`design/gpu-presentation-and-shaders.md`](design/gpu-presentation-and-shaders.md) section 8.

## Run it yourself

You need the installed or built `openA4` and the folder with your imported game data (the one the game shows in its
log as "imported game data in ..."). Python 3 runs the helper script from this repository (`scripts/bench-display.py`);
nothing is installed.

```text
py -3 -I scripts/bench-display.py --exe "C:\Program Files\OpenA4\openA4.exe" --data "<game data folder>" ^
    --out bench.json --note "Laptop XY, Intel Iris Xe, 2x4 GB"
```

On Linux use `python3` and your paths. The script starts 36 short runs (about 10 seconds each: classic and modern,
1080p / 1440p / 4K, every effect preset), hidden and muted, and prints a table at the end. Close other programs first
and plug the laptop in; run it twice if the numbers jump. Options: `--renderer gpu|compatible|software` (effects
exist only with `gpu`; other renderers measure `off` only), `--sizes`, `--modes`, `--presets`, `--frames` (default 300),
`--user-dir` (a folder whose `mods/` holds HD art, to measure with HD art).

A single run without the script:

```text
openA4 --data <folder> --user-dir <empty folder> --no-intro --no-videos --mute --renderer gpu --window 3840x2160
       --new-game 1 --speed 40 --bench-frames 300 --bench-json one.json --shader crt-curved
```

If the window cannot be that large (a 1080p display), the JSON records the real size (`run.window`); the script's
table uses the size that was asked for, so check `window` before comparing.

## What to send back

The `bench.json` (a few hundred lines of numbers: your CPU model, the system name, the graphics driver SDL chose and
the times; no personal data and no game data) and, for a useful report, the graphics chip and driver version. Attach
it to the issue "Display effects: benchmark on weak hardware" (#440) or send it to the owner. Do not edit the file.

JSON layout (`schema` 1), one run: `run` (version, `renderer`, `gpu_driver`, `gpu_synced`, `effect`, `effect_active`,
`classic`, `window`, `canvas`, `scale`, `dest`, `speed`, `hd_map`, `hd_pictures`, `hd_pixels`), `frames`, `warmup`
(frames left out of the statistics), `parts.<name>.{avg,p95,max}`. The script's file wraps the runs in `results`, each
with `config` (mode, size, preset).

## Reading the numbers

- 60 frames per second need `total` below 16.6 ms; the effect watchdog switches an effect off when the mean frame time
  is above its budget (40 ms by default).
- `effect_active: false` for a preset means the effect did not run (no GPU driver or no shader for it); that row then
  measures `off`.
- The software renderer (`--renderer software`, also used by `--headless`) does everything on the CPU, so its `draw`
  is far larger than on any graphics card; it is a pessimistic stand-in, not a measurement of integrated graphics.

## Results so far

All rows: AMD Ryzen (32 threads), discrete GPU, Windows 11, release build, 200 frames per run (100 for software), no HD
art. **This is not weak hardware**; it only gives the floor. Mean ms per frame.

| Mode | Output | convert | upload | draw | total |
|---|---|---|---|---|---|
| Classic | 1080p / 1440p / 4K | 0.5 | 0.5-0.7 | 0.9 | 2.4-2.6 |
| Modern | 1080p | 2.0 | 0.9 | 1.0 | 4.5 |
| Modern | 1440p | 4.0-4.5 | 1.5 | 1.3 | 7.4-8.4 |
| Modern | 4K | 6.8-7.3 | 2.6-2.8 | 1.8-2.1 | 12.2-13.2 |

- **Effect presets cost nothing measurable** on a fast GPU: scanlines-light to crt-curved differ from `off` by less than
  the noise (about 0.1 ms in `draw`, 4K included). They are expected to matter only on integrated graphics (hypothesis).
- **The CPU conversion dominates and grows with the canvas** (Modern canvas is larger than Classic's 960x540):
  `convert` + `upload` at 4K Modern = 9.4 ms with effects off.
- Software renderer (CPU only, pessimistic stand-in): Modern 4K total 31.9 ms (`draw` 23 ms), Classic 4K 5.9 ms.
- Not measured: WSL lavapipe (the Windows build cannot run there; needs a Linux build), a real integrated GPU, HD art.

## Recommendation for the #25 gate (hypothesis)

The gate says: more than about 3 ms of CPU conversion + upload at 4K with HD art on weak hardware. Already without HD art
the owner's fast PC needs 9.4 ms at 4K Modern, so a weaker CPU will be well above 3 ms: **the gate is met, go on with
#25 (palette lookup on the GPU)**. This stays a hypothesis until a real iGPU laptop is measured (the HD-art case adds
to it). The effects need no extra budget on this evidence; keep the 40 ms watchdog default until iGPU numbers exist.
Raw files: `local/tmp/i440/gpu.json`, `software.json`.

## HD art on the GPU (`--gpu-hd`, #463)

`--bench-scenario static|scroll|palette|both` (with `--bench-frames`) measures the map screen at rest, while panning
(the bench turns smooth scrolling on for the run, whatever the setting says; before #468 the scenario did not move the
camera), during a palette fade, and both. 4K window, 960x540 canvas, synthetic 2x HD art with pictures, release build,
D3D12, 3 x 200 frames, mean total ms per frame, `--gpu-hd off` / `on`:

| Scenario | off | on |
|---|---|---|
| static | 7.0 | 8.3 |
| palette | 62.1 | 16.0 |
| scroll | 57.1 | 30.7 |
| scroll + palette | 65.2 | 34.0 |

The GPU path wins whenever the picture changes (about 2x while scrolling, 4x in a fade) and costs about 1 ms on a
static scene (the composite is redrawn every frame). The earlier "scroll" figures (6.4 / 7.7 ms) were a static scene.

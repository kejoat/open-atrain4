# Building OpenA4

OpenA4 is C++20 with CMake, Ninja and vcpkg (ADR [0001](decisions/0001-language-cpp.md)). vcpkg, its caches and all
build output live inside the repository in the git-ignored folder `local/` (`local/tools/vcpkg`, `local/cache/`,
`local/build/<preset>/`); the build scripts set them up on first use.

## Windows

Requirements: **Visual Studio Build Tools 2026** (or newer) with the C++ workload (includes CMake, Ninja, Windows SDK,
AddressSanitizer) and Git. Example installation in an admin PowerShell:

```powershell
winget install --id Microsoft.VisualStudio.BuildTools -e --override "--wait --passive --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended --add Microsoft.VisualStudio.Component.VC.Llvm.Clang --add Microsoft.VisualStudio.Component.VC.Llvm.ClangToolset"
```

Build and test (loads the Visual Studio environment itself, no developer prompt needed):

```powershell
.\build.ps1                               # configure + build + test, preset windows-debug
.\build.ps1 build -Preset windows-release
.\build.ps1 test -Preset windows-asan     # with AddressSanitizer
.\build.ps1 clean -Preset windows-debug
```

`-BuildDir <folder>` (own build folder, e.g. for parallel builds) is relative to the repository root, or absolute;
`build` and `test` need a configured folder: run `.\build.ps1 configure -BuildDir ...` first (the default action
`all` configures itself); otherwise the script stops with "is not configured yet".

**Load on the machine:** so that several agents (or you) can build at once without freezing the PC, `build.ps1` lowers its
own priority to BelowNormal (cmake, ninja, cl and ctest inherit it) and `build.sh` runs itself under `nice -n 10`
(plus `ionice -c 3` if available). Parallelism is capped at `max(2, logical cores / 4)` jobs for the build, ctest and
vcpkg (`CMAKE_BUILD_PARALLEL_LEVEL`, `CTEST_PARALLEL_LEVEL`, `VCPKG_MAX_CONCURRENCY`). Set the environment variable
`OPENA4_JOBS=<n>` to choose another number. Nothing changes when the `CI` environment variable is set (GitHub Actions
does): CI keeps normal priority and full parallelism, and ctest runs one test per core (`CTEST_PARALLEL_LEVEL` =
logical cores unless already set).

**Compiler cache:** `build.ps1` and `build.sh` compile through **ccache** 4.14.3, shared by all worktrees and build
folders: the cache lives in the main tree's `local\cache\ccache` (Linux: `local/cache/ccache-linux`, 20 GB, oldest
entries evicted), the binary is downloaded once into `local\tools\ccache-4.14.3-*` (SHA-256 checked; on Linux and macOS
a `ccache` in the `PATH` is used first). The configure step writes the launcher with its settings into the build
folder's `CMAKE_CXX_COMPILER_LAUNCHER` (`ccache cache_dir=... base_dir=... hash_dir=false`), so a plain
`cmake --build` uses it too. `base_dir` makes ccache hand paths to the compiler relative to the build folder: a new
worktree hits the entries of another one when its build folder sits at the same place inside it (the default
`local\build\<preset>`, or any relative `-BuildDir`/build-dir argument; a build folder outside the worktree keeps
absolute paths and only hits its own entries). Source paths in log lines and crash reports stay relative to the
repository root either way. With MSVC a launcher switches the debug information to `/Z7` (embedded in the objects,
`cmake/OpenA4Options.cmake`; the PDB is still written at link time). `OPENA4_CCACHE=0` switches the cache off at the
next configure; an existing `CMAKE_CXX_COMPILER_LAUNCHER` environment variable (CI's sccache) is left alone.
Statistics: `local\tools\ccache-4.14.3-windows-x86_64\ccache.exe --dir local\cache\ccache -s`.

**Affected tests only:** `.\build.ps1 -Changed` (`OPENA4_CHANGED=1 ./build.sh`) builds as usual and then runs only
the tests that the changes since the merge base with `origin/main` (`-Base <ref>`, `OPENA4_BASE`) can affect,
committed, uncommitted and untracked files alike (`scripts/ci/affected_tests.py`): `src/<dir>` and `tests/<dir>`
files map to their module, every module that links it (read from the `CMakeLists.txt` files) counts too, and the
selection is the Catch2 cases whose source file lies in `tests/<affected module>` or changed itself, plus the
`cli.*`, `viewer.*`, `app.*` and `fuzz-smoke.*` tests of affected programs. `docs/modding/**` selects the `cli.*-doc`
checks, `examples/mods/**` the scripting and `cli` tests. Anything the map cannot place (`CMakeLists.txt`, `cmake/`,
presets, `vcpkg.json`, `build.*`, shared test headers such as `tests/test_tmp.hpp`, unknown paths) runs the full
suite; docs and website changes run none. The default stays the full suite; run it in full at least once per
integration batch (CI always does).

## Linux

Requirements (Debian/Ubuntu):

```bash
sudo apt install -y build-essential gcc g++ clang clang-tidy clang-format cmake ninja-build git curl zip unzip tar pkg-config autoconf autoconf-archive automake libtool python3
# window systems and devices for SDL3 (vcpkg's X11/Wayland ports use the system libraries; ADR 0015)
sudo apt install -y libx11-dev libxext-dev libxcursor-dev libxi-dev libxfixes-dev libxrandr-dev libxrender-dev libxtst-dev libwayland-dev libxkbcommon-dev libegl-dev libgl-dev libudev-dev
sudo apt install -y libltdl-dev libtool-bin gettext autopoint gperf bison flex python3-venv
```

```bash
./build.sh                                # configure + build + test, preset linux-gcc-debug
./build.sh all linux-clang-sanitize       # Clang with AddressSanitizer + UndefinedBehaviorSanitizer
./build.sh build linux-gcc-release
```

Under WSL, set `appendWindowsPath=false` in `/etc/wsl.conf` (section `[interop]`) so Windows tools in the PATH do not
interfere. If Ubuntu is not the default WSL distribution, call it by name: `wsl -d Ubuntu -- ./build.sh`.
On `/mnt/c`, a folder cannot be renamed while any Windows process (e.g. Defender's on-access scan) still holds a file
in it, so vcpkg ports failed at random with `file RENAME failed ... Permission denied` (BUILD_FAILED); `build.sh`
therefore preloads a small shim there (`scripts/wsl/rename-retry.c`) that retries such renames for up to 30 s. Every
build folder also gets its own vcpkg buildtrees/packages, so parallel builds (Windows and WSL share
`local/tools/vcpkg`) do not wipe each other's sources. In a git worktree created by Windows git, `build.sh` maps the
worktree's Windows `gitdir` path with `wslpath` to find the main tree's `local/`.

**Running the viewer on Linux/WSL:** WSLg (Windows 11) provides a Wayland and an X11 display, so
`local/build/linux-gcc-debug/src/viewer/openA4-viewer` opens a normal window; SDL picks Wayland first. If that fails
(e.g. no GPU acceleration in the VM), try `SDL_VIDEO_DRIVER=x11` or `SDL_RENDER_DRIVER=software`. Sound goes to
WSLg's PulseAudio server (SDL's PulseAudio/PipeWire backends load the system's `libpulse`/`libpipewire` at runtime;
if neither is installed SDL falls back to ALSA). Without a working audio device the viewer logs a warning and runs
silently. `--headless` needs no display at all.

## Playing the game (vertical slice)

`openA4` (`local/build/<preset>/src/app/`) is the game itself, on your own original data:

```text
openA4 [--data <folder>] [--user-dir <dir>] [--new-game <map> | --load <slot>] [--speed 0..80] [--fullscreen] [--classic]
       [--no-intro] [--skip-registration] [--no-videos] [--no-news-anims] [--reset-settings]
openA4 --import <image|drive|folder> [--import ...] [--no-audio]
openA4 --version
```

Display effects (#406, off by default, start parameters and `openA4.json` only): `--crt`, `--shader <preset>`,
`--scanlines|--crt-mask|--curvature|--vignette <0..100>`, `--effect-strength`, `--effect-budget-ms`, `--renderer
auto|gpu|compatible|software`. They need the GPU renderer (Direct3D 12, Vulkan or Metal; on Linux a Vulkan driver is needed, in a VM Mesa's lavapipe works: `VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json`; SDL picks the backend and the matching precompiled shader blob is loaded). `--gpu-shot <png> --frames <n>` opens a
hidden window and writes the frame as the GPU drew it (effect screenshots, no visible window); `--renderer auto` (default, #438) tries the `gpu` driver first and falls back to SDL's default silently (INFO log line);
hidden/headless/offscreen runs keep SDL's default unless `--renderer gpu`, `--gpu-shot` or an effect is given. The
byte-exact test (`tests/platform/gpu_byte_exact_test.cpp`, tag `[gpu]`, part of `oa4_tests`) presents a pattern through
the `gpu` renderer and compares the read-back pixel for pixel; it skips with a log line without a GPU. On Linux without
a GPU: `xvfb-run -a env VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json ./oa4_tests "[gpu]"`. A manual check on
the real game picture is `--renderer gpu --gpu-shot a.png --window-shot b.png` followed by
`py -3 -I scripts/compare-shots.py a.png b.png --ignore <ImGui version text rectangle>`. On the GPU renderer the palette lookup of plain frames runs in a shader too (#25; `--gpu-palette off` = CPU conversion; `py -3 -I scripts/check-gpu-palette.py --exe <openA4.exe> --data <data>` compares both paths byte for byte on the map, Börse, newspaper (focus view), larger-text dialogs and the map editor). HD art: the HD map is recoloured in a shader as well (#454, #463: HD map and HD picture layer; `--gpu-hd on` = GPU, the default; `off` = CPU); give check-gpu-palette.py `--hd-mod <folder>` (made by `scripts/make-hd-test-mod.py <data> <folder>`) to check it. Shaders: `src/platform/shaders/`,
the blobs (DXIL, SPIR-V, MSL) are committed in `src/platform/src/shader_blobs/` so normal builds need no shader compiler.
After editing a shader run `scripts/setup-shader-tools.sh linux win` once (pinned, hash-checked DirectX Shader Compiler
v1.10.2611 and SPIRV-Cross vulkan-sdk-1.4.363.0, installed into `local/tools/shader`), then
`py -3 -I scripts/gen-shaders.py --targets dxil` on Windows and `python3 scripts/gen-shaders.py --targets spirv,msl` on Linux
or in WSL (`wsl -d Ubuntu -- python3 ...`), and commit the result. CI runs the same with `--check` and fails when a blob is
out of date. Tool licences: DXC LLVM/NCSA-style, SPIRV-Cross Apache-2.0; build-time only, not shipped.

Without `--data` the game uses the imported game in the player data folder (`<user dir>/data`); when there is none it
first shows the import screen (ImGui, German/English: CD drives, image and folder dialogs, progress, result;
[installer.md](installer.md#first-start-the-import-screen), ADR 0018). `--import` imports without a window and exits.
The title screen shows the version (the CMake project version) in its bottom-right corner. On Windows `openA4.exe` is
a GUI program; started from a console it prints `--help`/`--version` there.

`--data` takes an imported data folder or your game folder (searched recursively for `A4.FMT`, the maps
`MAP01`..`MAP10` and the **unpatched** German CD `_.EXE`; next to an a4patch-patched one, the backup `_.EXE.orig` is
used). Missing files are named in an error window and in the log; nothing is ever written into the data folder.

- **Videos** (CD editions; [spec](spec/formats/mux-video.md)): like the original's launcher, the intro (credits, logo,
  then the host and the seven Dwight Owen Barnes videos) plays before the title screen and the win or lose video after
  a game end, as 640x480 "Video On Line" desktop videos (320x200 ones stretched to the 4:3 screen). The menu
  language picks the German dub or the English original voices. Esc (or right click) skips the rest of a list, Space,
  Enter, S or a left click one video. The sound follows the effects volume. No intro with `--new-game`, `--load`,
  `--frames` or `--headless`; `--skip-registration` leaves out the registration form (ACCRED) between the two intro video lists, in Modern and Classic (without it Classic stays exact); `--no-videos` turns all videos off (this run); Optionen > VIDEOS / VIDEOS (`"mux_videos": false` in `openA4.json`, on by default, ignored in Classic) does it for good. Floppy editions have no videos. Optionen > MAUS IM FENSTER / MOUSE IN WINDOW (`"mouse_confine": true`, off by default, Classic too) keeps the pointer inside the window; Ctrl+Alt, focus loss and open dialogs release it.
- **Title and System menu** like the original (owner decision 2026-12-05): Neues Spiel (the maps of the data folder),
  Spiel laden / Spiel sichern (ten slots), Optionen, then the remake's entries *Patches* (the same word in German and English),
  *Spielregeln / Gameplay tweaks* and *Mods*, then Spielinfo (map, date and the **modified rules** marker; its buttons
  open the Patches and Gameplay tweaks pages read-only), Spieltakt (speed 0..80), Pause Prog. (a programmed date at which
  the game stops until a key or click), Beenden (asks for confirmation). On the title screen *Karteneditor / Map editor* and *Klass. starten / Start classic* follow *Mods*; in a Classic run the System menu, on the title screen and in a game, shows only the original's rows
  (no Patches, Spielregeln, Mods, Karteneditor or Klass. starten). *Mods* opens the mod manager (below). The remake's entries are cut into the original menu picture `MENUSYS2.256`: each
  is a copy of the Optionen button with the label written in the picture's own letters (a letter the picture lacks,
  such as the M of MODS, uses the date bar's `ASC16S` font, and so does a label too wide for the button).
- **Optionen** in the style of the original's options window (`A4.FMT` window 93: a white bar with the caption per
  option, below it two buttons; the chosen one is drawn as a white box): the original's options first (Mitteilungen,
  Uhr 24/12 h, Tag und Nacht, Sprache DE/EN), a dividing rule, then the remake's (ADR 0008, all off by default):
  (Classic is not an option: it is chosen per launch with `--classic` or the title's KLASSISCH, #92; Spielinfo shows
  its "modified rules" strip only outside a Classic run) Weiches Scrollen, Randscrollen, Mausrad (ZOOM or SCROLLEN),
  Ziehen (middle button), Bauvorschau (on by default; off in a Classic run), *Nachricht 1 Klick* / *One click messages* (on by default,
  off in a Classic run: a message box closes on the first click, also while its voice plays,
  [`spec/ui.md`](spec/ui.md) section 3), *News-Clips* / *News animations* (on by default like the original; AUS =
  the original's `/NV`, a Classic run leaves it alone). The rule-changing extras are on the *Spielregeln / Gameplay
  tweaks* page (below). The music and effects volumes (#97) sit right under the MUSIK choices, as wide as the MUSIK
  block: a heading bar each and a slider like Spieltakt's (click or drag a cell, the - / + arrows step one cell, the
  wheel over a slider one cell per notch; keys - / + music, , / . effects step 10; the first cell = off). Always on
  outside Classic, without a row
  (#99): the **full edge areas**, i.e. the map screen's System button, the left ZÜGE/BUSSE and BAUEN/PROJEKT strips (and
  their open sub-menus) react up to the screen edge, x 0 / y 0 ([`spec/ui.md`](spec/ui.md) section 1; a stored
  `"full_system_button"` from before is ignored with a log line), and the **title edge fill** (#102): the bars
  beside the title screen show its picture's mirrored, stretched edges instead of black ([`spec/ui.md`](spec/ui.md)
  section 5; news pictures keep black sides; a stored `"title_edge_fill"` is ignored with a log line).
  The whole window content scrolls with one scroll column along the window's full height (its arrows, or the mouse
  wheel anywhere over the window); on a taller screen the window grows down to the bottom bar and shows more, up to
  everything. Outside Classic the original's section headings are centred in their bars and the remake's two columns end
  at the original block's right edge (#96). With Klassisch on, Optionen is the original's window alone (no remake options,
  no scroll column; pixel-exact to the original's capture); there
  is no key or option back, only a restart of the program leaves Klassisch. Right click or Esc closes it.
- **Bauvorschau / Build preview** (post-1.0 item P2, [`design/ghost-preview.md`](design/ghost-preview.md)): while a
  build tool is open the object appears semi-transparent at the cursor, red with the reason in a small box when the
  click would be refused; in remove mode what would disappear is highlighted; in a large station's window, resting
  the mouse on VERGR / VERKL shows the platforms the stage adds or takes away. Display only.
- **Abreißen / Demolish** (tool 27, issues #81 / #119, not in a Classic run): one tool for every object, in the
  Symbolleiste directly below the Schwebebahn icon (the PROJEKT label moves down a cell) and as the last row of the BAUEN text menu (on a 640 × 480
  canvas the text menu has no room for it; the Symbolleiste cell is always there). The player's own buildings go with
  their own tool's ENTFERNEN rules and price, also when the mouse is on any cell of a factory or the airport; a town
  building (hotel, shop, house, office tower of the city; an amusement park, stadium, leisure building or exhibition
  hall whole, from any of its cells) is bought out at its market value and removed, the same price as *Überbauen*, and
  the game is then marked remake-only. The tool window's price box shows the price before the
  click (also when the cash is short), Bauvorschau tints the building green or red; a refusal shows the original's
  message on the click. Own track, roads, bridges and monorail go one connection per click (a straight piece as a
  whole), tunnels as a whole from the underground view, stations, bus stops and slopes as a whole, each with its own
  tool's rules, price and messages; a building of the map that cannot be bought shows *Dieses Gebäude gehört nicht der
  AIV-Gruppe*. Only the Super Projects keep their own tools
  ([`spec/ui.md`](spec/ui.md) 16.7, [`spec/transport.md`](spec/transport.md) 3.8.5h).
- **Ctrl = remove** (issue #120, not in a Classic run): while Ctrl is held, the track, road, tunnel, bridge, monorail,
  station, bus-stop and building tools work in ENTFERNEN mode (the green button, the outline, the price and the build
  preview switch at once); releasing it builds again. The land tool keeps buying ([`spec/ui.md`](spec/ui.md) 16.8).
  The station, bus-stop and building tools remove any own object of their menu whichever variant is selected (#323); the tunnel, bridge and ramp tools do the same with one click (#328).
- **Right click removes your own building** (issue #117, not in a Classic run): with a build tool open in BAUEN mode,
  hovering one of your own buildings, stations or bus stops highlights it (outline, removal price, green in the build
  preview) and a right click removes it with its own tool's rules and price; anywhere else a right click closes the
  tool as before. Town buildings are not offered ([`spec/ui.md`](spec/ui.md) 16.9).
- **Mouse** (game window): **wheel on the map zooms** around the pointer, up = zoom in (full size), down = zoom out
  (the original's half size); Optionen → Mausrad → SCROLLEN makes it scroll instead (Shift + wheel: sideways). The
  zoom is off in the Classic canvas, which keeps the original's view. **Wheel in a window** with a scrolling list
  (Patches, Spielregeln, Mods, Optionen) scrolls it like the arrows. The OS mouse cursor is hidden over the game canvas (the
  game draws its own, as the original does) and shown again outside it (window borders, bars around the canvas), when
  the window loses focus, and over the Ctrl+F1 overlay. Left click = left button, right click = Esc/cancel, middle button
  drags the map when *Ziehen* is on.
- **Patches and Gameplay tweaks** (System menu → *Patches* and *Spielregeln / Gameplay tweaks*, roadmap M8.2,
  decision D2): two separate pages in the look of Optionen (#103, [`spec/ui.md`](spec/ui.md) 17.5): per rule a white
  heading bar with its name and below it EIN / AUS across the row (the chosen one green) or its value field; a
  legend below the scrolling list describes the rule under the mouse (what the original does and what the option
  changes), a click on a rule's heading pins it there (also `I` for the rule chosen with `N` / `B`); a rule that
  acts only when a new game starts (the start capital) carries a *NEUES SPIEL / NEW GAME* badge in its heading bar;
  at the bottom *ALLES AUS*, *ALLES EIN* and OK. *Patches* lists all 44
  `fix.*` options by area (economy, land value, transport, construction, city growth, stock market, news, interface;
  the areas are only headings), each with its own switch; the interface fix *Börse aktualisieren* / *Refresh exchange*
  (`fix.ui.boerse_refresh`, an Optionen extra until #100, whose stored value is moved once) redraws the Börse's offered
  quantity and WERT / GEBÜHR at once after a buy ([`spec/ui.md`](spec/ui.md) 15.1); *ALLES EIN* turns every fix on at once,
  *ALLES AUS* turns them all off. The legend shows the profile (`"fixes_profile"` in `openA4.json`): `all` after
  *ALLES EIN* (fixes added by a later version are on too, logged at start), `none` after *ALLES AUS*, `custom` after a single toggle (then the per-key values apply and a key the
  file lacks is off). A file without the key whose 30 or more fixes are all on is read as `all` once. A Classic run
  (KLASSISCH, `--classic`) ignores the profile like every fix (vanilla rules, #87) and never rewrites it.
  *Gameplay tweaks* lists the `tweak.*` options with their number fields (click the number, type digits in DM or
  percent, Backspace; **Enter** keeps the value, clamped to the allowed range with a note when it was outside, and
  leaves the field, as does a click elsewhere; **Esc** leaves it with the old value; *ALLES AUS* resets, *ALLES EIN* turns
  every tweak on); `-` / `+` and the wheel scroll the list, arrows + Enter work as in the whole game outside a value
  field. The
  choice applies to the next new game; it is remembered between runs in `openA4.json` (`"rules"`, by id), not per
  save (saves record what their game used). On a fresh install everything is off (= the original's rules).
  In a running game the pages change the game's own options at once, except five that change only for a new game (dimmed there; issue #148, `docs/modding/rules.md`) and Spielinfo marks it *modified rules* when any option is on. Saves store the options by id in `OPENA4.JSON`
  ([`modding/rules.md`](modding/rules.md)). *Gameplay tweaks* groups its rows under headings (Economy, Routes,
  Buildings, Game end, Game, Cheats; at most seven rows each); Routes and Buildings also hold the **rule-changing remake extras** (issue #101; until then
  in Optionen). They are settings of the program, not of a game: they act at once, also in a running game (where the
  rule options are read-only), are off in a Classic run, and are stored in `openA4.json` under `"rule_extras"` (an
  older file's values in `"extras"` are moved once, with a log line):
  *Rampen anschließen* / *Auto-connect ramps* (P3: a slope opens a road or track end that has no side toward it,
  [`spec/transport.md`](spec/transport.md) 3.8.3a); *Überbauen (Shift)* / *Build over (Shift)*: with it on, holding
  **Shift** while placing a building lets the building tools replace single-cell buildings the player does not own
  (hotels, shops, houses, office towers, landmarks of the city or the map); the price box then shows the total
  (building + buying the replaced buildings at their market value + their removal + land), also when the cash cannot
  pay it, as soon as Shift goes down. Own buildings, multi-cell buildings, stations and track stay protected
  ([`spec/transport.md`](spec/transport.md) 3.8.5g). A game in which it was used is marked remake-only (load list,
  `OPENA4.JSON`). *Projekt überbauen* / *Project builds over*: a Super Project (HGV, Schwebebahn) buys out the same
  kind of buildings on its line at the same price and removes them at ANNEHMEN, so a line that only such buildings
  block can be built; a panel below the project window shows the buy-out and the total with it. Protected objects
  still block the line as in the original; a game in which it bought something is marked remake-only
  ([`spec/super-projects.md`](spec/super-projects.md) 12). *Projekt auf Karte* / *Project on map* (SP.4): the
  super-project dialog also picks its line through a cell of the main map (R turns the direction).
- **Mod manager** (System menu → *Mods*, M8.11; player guide: [`modding/packages.md`](modding/packages.md)): a window in
  the style of the other pages. The left list shows every mod of the `mods` folder with its status (on, off, error,
  incompatible, missing dependency); the right box shows author, licence, status with the exact reason, what the mod
  changes (rule keys, assets, maps, scripts, texts), dependencies, conflicts and validation errors. Buttons: ON/OFF, order
  up / down, mod settings (per-mod defaults for the next new game), open mods folder, OK. Keys: `B`/`N` previous / next
  mod, `E` or Space on/off, `U`/`D` order, `S` settings, `O` folder, `+`/`-` scroll the details. The choice (enabled
  list in load order, per-mod defaults) is stored at once in `openA4.json` under `"mods"`; without it every installed
  mod is on. Mods that change the game itself (rule patches, maps, sim scripts) apply to the **next new game** only: a
  running game shows them locked (D3 (c)); cosmetic mods (texts, pictures, sounds, UI scripts) can be changed any time.
  Maps of a newly enabled mod appear after a restart; the maps of a disabled mod leave the new-game list at once.
- **Mods in saves** (M8.10): a new game uses the enabled mods that change the game (rule patches, maps, sim scripts)
  with the defaults chosen in the mod manager; the save records them
  with version, package hash, settings and script data in `OPENA4.JSON` (version 2; version-1 files still load). A
  loaded game keeps its own mods: missing or changed ones are named in a message, and the data of a missing mod is
  kept for when it comes back.
- **Map screen**: frame, map view with the original's renderer (widescreen: the canvas follows the window, ADR 0007;
  the bottom bar stays 640 wide and centred, the map shows left and right of it down to the screen bottom),
  season/hour palette, clock. The simulation (economy, transport and the city/market/news model, set up like the
  lock-step reference `openA4-cli sim run`: the new game's subsidiary list, first stock prices and share volumes, the
  stock base prices from `PLT1..3.COL` / `BASE.DAT` with the TAG/NACHT option) runs at the pace of the game speed (speed 0 =
  44 ticks/s, 40 = 88 ticks/s, 80 = 4,545 ticks/s, the pace of the original in the DOSBox reference setup) and
  stands still while a menu, window or message is open. Messages with a known text (loan reminders, annual report,
  broker news, bank answers, the takeover warning) appear as the original's message box with portrait. Every news event
  shows its newspaper picture (`NEWS<n>.256` with its palette and `NEWS.VOC`) and then the secretary's message, the
  first new game of a run the secretary's greeting and the newspaper of news 0x38 (city-and-market.md 6.8). The 35
  news ids with an animation play `RE_<n>.FLC` in the picture `RE_<n>.256` instead, as the original does (ui.md 3.2);
  Optionen -> *News-Clips* AUS (saved as `"news_videos": false` in `openA4.json`) or `--no-news-anims` (this
  run) show the newspaper, like the original's `/NV`. Saves keep the news memory (CI/CE/CJ.DAT).
- **Bottom bar**: Bank (opening hours and refusals, rate, limit, amount digit by digit, term, loans; economy.md 9) and
  Bericht (balance sheet of the current fiscal month) work; Umsatz, Filialen, Wachstum, Börse and the left panels show
  a "not implemented yet" note. The bank and report windows use a remake layout in the original's window style (the
  spec does not say which `A4.FMT` records the original draws there).
- **Display, first start** (ADR 0007): without an `openA4.json`, the game starts in borderless fullscreen on the
  current monitor ("monitor best fit"): the canvas has the monitor's aspect ratio (widescreen where the screen is) and
  a whole-number zoom `best_fit_zoom` keeps the UI at about the original's size (height / 540 rounded, at least 1,
  canvas never below 640x480: 1920x1080 -> zoom 2 = canvas 960x540, 2560x1440 -> 3, 3840x2160 -> 4). The choice is
  saved as `fullscreen` and `zoom` in `openA4.json`. Back to the original look: `--classic` for one run (the *OpenA4 Classic* shortcut), or the title menu's KLASSISCH / CLASSIC row (directly above BEENDEN), which starts the program again with
  the same arguments plus `--classic --no-intro` and without the one-shot start options `--new-game`, `--load`,
  `--press`, `--shot`, `--frames`, ...; nothing is stored (Classic is chosen per launch; a Classic choice stored by an older version is dropped on load and logged), so the next plain start is the remake again. **A Classic launch plays the original (#87):**
  vanilla rules (stored fixes, tweaks and the rule-changing extras build over / auto-connect / project map are ignored),
  no mods (the stored selection is ignored), logged once as "Classic: original rules, no mods"; `openA4.json` keeps its
  stored rules, mods and extras for the next Modern start (also after settings changes made in the Classic run). A
  game saved in Classic records vanilla rules; loading a save that carries remake rules, mods or extras in Classic is
  refused with a message (the safer choice: it cannot play with other rules than it was saved with); if the
  restart fails a message box says why); F11 switches between fullscreen and window (stored as `fullscreen` since
  #180); `--window <w>x<h>` skips the
  best fit;
  headless runs never use it. The title screen is always the 640x480 canvas, drawn at the map screen's zoom (capped
  by what fits), so the System menu has the same size on both screens (`app::canvas_scaling`).
- **Graphics settings** (Optionen, last rows, Modern only; issue #180, ADR 0007, `app/display_settings.hpp`):
  `openA4.json` keys `fullscreen` (GRAFIK: VOLLBILD / FENSTER, also F11), `display_format` (`"auto"`, `"4:3"`,
  `"16:9"`, `"16:10"`, `"21:9"`, `"32:9"`: the map screen canvas's shape, ratio mode of `render/scaling.hpp`, the rest
  of the window black bars) and `resolution` (`"auto"` or e.g. `"2560x1440"`: the window size in pixels, in fullscreen
  the display mode closest to it; `"auto"` = the window keeps its size / the desktop's mode, borderless). A change
  applies at once and is written only after BEHALTEN? / KEEP? is answered with JA (J, Enter); without an answer for 10 s
  it is undone. Unknown values are logged and read as `auto`. A Classic run applies `fullscreen` and `resolution` but
  keeps its fixed 640x480 canvas (the format is ignored). `--window` and headless runs keep their window size until the
  player picks a resolution.
- Keys and mouse as in the original: right click = Esc, Alt-1..9 / Alt-S shortcuts, Right Shift + arrows scroll,
  arrows move the cursor; F1 or H the key help (Modern), Ctrl+F1 diagnostics overlay, F11 fullscreen. The key help's neighbour is Optionen > TASTENBELEGUNG / KEYBINDINGS (Modern, #212): rebind F1/H, F11, Ctrl+F1 and the tools' variant key (stored in `openA4.json` under `keys`, only the changes), reset one or all; Classic keeps the original's keys.
  **`--reset-settings`** starts with the default options and key bindings: the current `openA4.json` is first copied to
  `openA4.json.bak-<yyyymmdd-hhmmss>` next to it (path in the log at INFO and on stderr), then removed. Use it when a setting or
  binding makes the game unusable. The mouse wheel zooms the map (remake extra, not
  in the Classic canvas): half size, full size, then 2x and 3x magnification (`openA4.json` `extras.magnify` = the
  highest level, 1..3).
- **Player data** (ADR 0012): `%APPDATA%\OpenA4` (Linux `~/.local/share/OpenA4`) with `saves/SAV01..SAV10`
  (complete original-format save folders + `OPENA4.JSON`), `openA4.json` (settings; the first defaults come from the
  edition's `DIP.DAT`), `logs/openA4.log` and `crash/`. A file `portable.txt` next to the executable switches to
  `<exe dir>/userdata`; `--user-dir` overrides both.
- Logging and crash reports as everywhere (ADR 0003): `--log-level`, `--log-file`, `--crash-dir`.

Screenshots without a window: `--headless --window 1920x1080 --window-shot out.png` (title, map screen); with an empty
`--user-dir` and no imported game, `--headless --frames 30 --shot import.png` writes the first-run import screen (the
frame as the renderer drew it, ImGui included).

Smoke run without a display: `openA4 --headless --data <folder> --user-dir <tmp> --new-game 1 --speed 80 --frames 120
--save-slot 1 --shot out.png` (headless frames advance the game by a fixed 1/60 s; `--press bank|report|system|...`
clicks a button one frame before the end, for screenshots; `--press new_game|load|save` opens the System menu's list
window NEUES SPIEL / SPIEL LADEN / SPIEL SICHERN, on the title screen or in a game (where the System menu opens
first; SPIEL SICHERN needs a game; after `--new-game` the first message is still open, so use `--load <slot>`); `--press dual` switches the split view on, `--press triple` opens three map views where they fit (Modern,
#187); a
window registry name such as `--press tool_rail` opens that game window;
`--window-shot out.png` writes the frame as the window shows it, canvas scaled and the bars included, e.g. with
`--window 3440x1440` to check the title edge fill). The CTest `app.smoke-headless` runs this when
`A4_TEST_DATA` points to a data folder and is skipped otherwise (CI has no game data); the screen flow itself is
unit-tested on synthetic data (`tests/app`).

Scripted play (`--game-script`, #252): `openA4 --headless --data <folder> --user-dir <tmp> --new-game 1 --load 1
--game-script play.jsonl` plays a script through the same input path SDL's events take (`GameInput`, the #183 pointer
seam: the window pixel is mapped to the canvas like a real click, Ctrl / Shift / Alt are held like real keys), so tools,
modifiers, wheel zoom, the hourglass and the like can be checked without a display. It replaces `--frames`, `--press`
and `--bench-frames`; the run ends with the last step (the last frame stays for `--shot` / `--window-shot`). Headless
frames advance the game by a fixed 1/60 s and a script acts only between frames, so a run is repeatable. Every step is
logged (`game_script`); the first failing step prints `play.jsonl:<line>: <what>` and the exit code is 1. The format is
one JSON object per line (`#` lines and empty lines are skipped), like the editor's `--editor-script`:

| Step | Fields |
|---|---|
| `key` | `name` (a-z 0-9 f1-f12 enter escape space tab backspace delete insert home end pageup pagedown up down left right plus minus equals ctrl shift alt), `action` `tap` (default) / `down` / `up`, `mods` `["ctrl","shift","alt"]` (held around a tap) |
| `click`, `move`, `drag` | position: canvas pixels `x`, `y` (what `--shot` shows), or a map cell `cell_x`, `cell_y` (+ optional `level` = working plane, `view` 0..2 = split view; the cell's diamond centre under the current camera); a drag also `to_x`, `to_y` / `to_cell_x`, `to_cell_y`, `steps` (default 4); `button` `left` (default) / `right` / `middle`, `mods` |
| `wheel` | `dy` (+ away from the user), `dx`, position (default canvas centre), `mods` |
| `frames`, `wait_days` | `n`; `wait_days` runs until the game date changed `n` times (gives up after 2,000,000 frames) |
| `speed`, `press`, `open_window` | `value` 0..99; `code` = a button's event code (`GameApp::press`); `name` of a window registry entry |
| `shot` | `file`, `window` (true = the window as shown, else the canvas); the PNG is game data: keep it out of git |
| `save`, `load` | `slot` 1..10 |
| `click_cell`, `drag_cells`, `move_cell` | like `click` / `drag` / `move`, but the position must be a map cell (`cell_x`, `cell_y`, `to_cell_x`, `to_cell_y`, `level`, `view`); pixels are refused. A drag's end cell may lie outside the view (the hidden edge band, #278) as long as its pixel is inside the canvas; start, click and move cells must be in the view |
| `mark` | remembers the cash for `cash_change` / `cash_delta` |
| `query` | `of` = `camera` (log: camera cell and offset of `view`, zoom, magnify, views, picked view) or `cell` (`cell_x`, `cell_y`, `view`, `level`: the cell's canvas pixel, whether it is inside the view, and with a game water, height in quarter levels, ground_level, ground (cell type), flags); the answer goes to the log (`game_script`, INFO); `of` = `vehicle` (`slot` 0..61, 52..61 = buses 21..30 of `tweak.more_buses`: flags, head cell and level, cars, load, countdown, last stop, state, station and the schedule's stops) or `pieces` (`cell_x`, `cell_y`, `w`, `h` (default 1), optional `level`: every track piece of levels 0..11 in the area, i.e. where a ramp, bridge or portal piece really sits; #278) |
| `expect` | every given check must hold: `cash`, `cash_change` (`decrease` / `increase` / `none` since `mark`), `cash_delta` (a number = exactly that change since `mark`, or `{"min":..,"max":..}`), `camera_x` `camera_y` `zoom` (1 full, 2 half) `magnify` `picked_view` (+ `view` = map window, default 0), `cell_x` `cell_y` with `pixel_x` `pixel_y` `visible` (+ `level`, `view`: where a cell step would aim), `x` `y` with `water` `height` `ground_level` `ground`, `x` `y` `level` with `piece` / `piece_not` (track sprite) and `sprite` / `sprite_not` (cell sprite), `window` (name of the open window, `""` = none), `rule` + `value` (switch or number), `speed`, `views`, `fast_forward`, `turbo`, `screen` (`title` / `map`), `year`, `month`, `day`, `message_open`; `vehicle` (slot 0..61) with `model`, `on_map`, `outside` (waiting outside the map), `reversed`, `head_x`, `head_y`, `head_level`, `cars`, `load`, `countdown`, `last_x`, `last_y`, `vehicle_state`, `vehicle_station`, `stops` (array of the schedule's station numbers in order; a failure prints the whole record); `x` `y` (+ `w`, `h`, optional `level`) with `pieces` (exact count) / `pieces_min` of track pieces in the area (a failure lists them) |

Where a ramp or bridge piece sits (#278, checked in saves of a play-test): `expect` / `query` read the track layer at
the map cell and the level you name, which is where the piece is stored. A road ramp that climbs from level 3 to 4 is
four slope pieces (0x74..0x77) on the ramp's own cells at the **lower** level 3 (their far end is drawn at level 4);
nothing is stored at level 4 until track is built from that end. So aiming `expect piece` at the drawn level-4 end finds
nothing; use `query` `of` = `pieces` over the ramp's area (all levels) to see the cells and levels.

Game time stays paused while a tool window is open (the clock runs only on the bare map): close the window (`escape`)
before a `wait_days` or a long `frames` that should let time pass.

Unknown steps and fields are errors, so a typo cannot pass silently. The sources are `src/app/include/oa4/app/game_script.hpp`
(the format in full) and `game_input.hpp`; the tests in `tests/app/app_test.cpp` ("game script (#252)") drive a track
drag with Ctrl+drag removal and the hourglass turbo clicks through them.

Frame-time check: `openA4 --headless --data <folder> --user-dir <tmp> --window 3840x2160 --zoom 4 --new-game 1
--speed 40 --bench-frames 600` prints average, 95th percentile and maximum milliseconds per frame for simulation, map
drawing, UI, palette conversion and present (vsync off during the bench; `--zoom` sets the canvas zoom for one run).
Headless uses SDL's software renderer, so its present is far slower than a GPU's; compare runs on the same machine
and without parallel builds. Reference (release, 2026-12-05, 960x540 canvas at zoom 4, speed 40): about 6 ms per
frame in total, of which map 2 ms, present 4 ms (software), simulation and UI below 0.2 ms.

## Map editor (M9.3 shell, M9.4 terrain, M9.5 catalogue, M9.6 towers, M9.7 tracks and stations, M9.8 vehicles)

```text
openA4 --editor [folder] [--data <folder>] [--user-dir <dir>] [--editor-mode simple|expert]
              [--headless --frames N --save-as <folder> --shot <png> --window-shot <png>]
```

Screenshots of the editor (issue #171): `--shot` writes the last frame's map picture (the game's 8-bit picture, no
panels), `--window-shot` the whole window with the ImGui panels as the renderer drew it (needs `--frames`; pick the
size with `--window 1600x900`). `--editor-mode simple|expert` starts this run in that mode without storing it, so both
modes can be checked headless, e.g. `openA4 --editor MAP01 --data <folder> --headless --frames 30 --editor-mode expert
--window-shot expert.png`. `--press` is a game option and is refused with `--editor`.

Editor scripts (#242): `--editor-script <file>` drives the editor without a mouse, for tests, play-tests and
screenshot series: JSON lines like the editor journal (`{"cmd": ...}` = an editor command, one undo step; `{"do": ...}` =
a step: tool, brush, level, mode, lang, scale, pick (a tile of a picture list by index), click (with ctrl / shift /
button), drag, key, wheel, panel, frames, shot, expect, undo, redo, save_as). Steps run between frames; the run ends with the script (`--frames` is an upper limit), the
first failing step stops it with exit code 1 and `file:line: step -> reason` in the log. Example:
`openA4 --editor --headless --window 1600x900 --editor-script s.jsonl` with `{"do":"tool","name":"ground"}`,
`{"do":"pick","list":"ground","index":1}`, `{"do":"drag","x":20,"y":20,"x2":26,"y2":20}`, `{"do":"frames","n":3}`,
`{"do":"shot","file":"a.png","window":true}`. Aspect = `--window WxH`, DPI = a `scale` step or `--ui-scale`. All steps:
`src/editor_ui/include/oa4/editor_ui/script.hpp` and [modding/map-editor.md](modding/map-editor.md) section 7; tests
`tests/editor_ui/script_test.cpp`.

The map editor is a mode of `openA4` (owner decision E1); it also starts from the title screen: System menu →
**Karteneditor / Map editor**. `folder` is a `MAPnn`/`SAVnn` folder; without it the editor starts with a new blank map.
With `--data` the map is drawn by the game's renderer on your own data, exactly like the game (pixel-identical: the
overlays are drawn on top with Dear ImGui, never into the game picture); without `--data` it uses made-up preview
graphics (terrain diamonds only, no game data), which is what the smoke test and CI use.

- **Panels** (dockable, ADR 0015): tool palette (with working level and brush size), inspector (cell type, track
  entry, height and corners, MA, land class, DB/DR stacks), catalogue (DB/DR rows in use against 512/1024),
  validation (filled by the validator, M9.10) and history (undo steps; click a step to go there). View → Reset panel
  layout restores the default arrangement.
- **UI scale** (`src/editor_ui/src/ui_scale.cpp`): only the ImGui panels scale, the map view keeps its own zoom
  (the map picture stays pixel-exact). Default is Auto = the larger of the display's content scale (Windows "150 %" gives 150 %,
  rounded to 5 %, 75–250 %) and a height-based value, display pixel height / 864 snapped to the nearest preset: 2160 px
  (4K, 5120×2160) 250 %, 1440 px 175 %, 1080 px 125 %, 720 px 75 %. A saved choice always wins. View → UI scale offers Auto and 75, 100, 125, 150, 175, 200, 250 %; Ctrl+Plus / Ctrl+Minus
  step through the presets, Ctrl+0 returns to Auto. A change applies live (fresh copy of the base style with
  `ScaleAllSizes`, font re-rasterised at the scaled size) and is stored in `openA4.json` under `"editor": {"ui_scale":
  n}` (0 = Auto). `--ui-scale <auto|percent>` overrides it for one run without storing it.
- **Files**: new blank map, new cleared copy of the open map, open, save, save as. Original maps (a folder without
  the editor's `OPENA4.JSON` provenance) open **read-only** (E8): you may edit, but only "Save as" writes, into
  `<user dir>/editor/maps/<name>/`; the original folder is never written. Autosave every 3 minutes into
  `<user dir>/editor/autosave/`.
- **Tools**: Select (inspector), Terrain (H, M9.4), Ground and Building (G, B, M9.5), Rail, Road, Stations and
  Demolish (R, W, A, D, M9.7), Town (T, M9.6 / #71), Vehicles and schedules (V, M9.8), Scenario (C, M9.9).
- **Simple and expert mode** (#71): the editor starts in the simple mode for players; **View > Expert mode**
  (Ctrl+E, an "Expert" mark in the menu bar) is stored in `openA4.json` under `"editor": {"expert": true}`
  (`EditorConfig::expert` / `on_expert_changed`). Simple mode keeps the strictness on *Game rules* (leaving expert
  mode resets it and any portal / raw-piece mode) and hides the Catalogue panel, the strictness choice, portals, raw
  pieces, junction repair and the raw numbers of the picture tiles; the Inspector becomes *What is here?*
  (`editor::describe_cell`, `editor_ui/plain.*`: "Field, level 3, flat. Owned by: nobody. Track / road: none.").
  Every tool names the reason a click would be refused at the pointer and in the status line in plain words
  (`plain_refusal`, `TransportTool::reason`); expert mode adds the command's technical message in brackets.
- **Scenario tool** (C; `src/editor_ui/src/tools/scenario_tool.cpp`): map name, scenario profile (target slot, with its
  effects listed), the start view of both map windows (top-left cell, zoom, deepest level; "use the current view"),
  the five loan slots, Stammkapital and economy index, plus the remake-only start cash, start date and description
  de / en (marked "DOSBox ignores this"). The panel edits a copy; **Apply** runs the changed fields' scenario commands
  as one undo step (all or none: a refused value applies nothing and shows the reason) and writes the remake-only
  options into `OPENA4.JSON` (not in the undo history). Undo or another tool's change reloads the panel.
- **Terrain tool** (`src/editor/terrain.*`, `src/editor_ui/src/tools/terrain_tool.cpp`): raise, lower, level (to the
  height under the pointer where the stroke starts), smooth, set height and water, with a round brush (brush size
  1–9 = radius 0–8 cells) and a strength of 1–16 quarter levels. The left button uses the tool, the right button
  swaps raise and lower. A mouse stroke is one undo step; each cell the pointer enters applies the brush once. The
  rules of [`design/map-editor.md`](design/map-editor.md) 4.1 always hold: heights 0–63 quarter levels, the four
  corners of every cell at most 4 quarters apart (the neighbours follow a raised or lowered point, nothing else
  moves), MH bits 6–7 (water frame, slope sub-step) are never touched, and cells with tracks, buildings, towers or
  an MA byte keep their corners: an edit that would move one is refused as a whole with a status message naming the
  cell (clear the cell first). Water sets the water sprite 0x34 at level 3 through the catalogue setter and the
  cell corners to the water height (0–11, default 8). The brush preview shows the brush cells, the cells the
  propagation moves as well (thin outline) and the blocked cells (marker colour). Journal command: `{"cmd":
  "terrain", "tool": "raise", "x", "y", "radius", "strength", "height"}`.
- **Catalogue panel and painting** (M9.5): meters of the cell stacks (DB, `used / 512`; at most 511 distinct stacks,
  row 0 is the void row) and track stacks (DR, `/ 1024`). *Ground* tab: the palette of DB stacks from this map, from
  another map of yours (a read-only source: its stacks are copied into this map's catalogue when painted) or a custom
  stack built sprite by sprite (level 15 … 0, hex, FF = none); "Find cells using entry" marks every cell of the
  chosen row; an optional forest growth stage (MR bits 14–15, read by sprite 0xB8) is applied after the stack
  (scatter and coordinate variants need nothing else); the panel is expert-mode only. The **Ground** tool (G) paints
  **ground types** (#71, `editor/ground.*`, picker `CataloguePanel::draw_ground`): open land 0x00, field 0xB3, forest
  0xB8 with its growth stage (default 3, tall forest), bought land 0x01. `editor::surface_commands` builds the stack
  from the type and the cell's height like the shipped maps (surface on the ground level L, soil 0x36 on the empty
  levels below and on old surfaces of levels 3..L-1, the underground levels 0..2 keep their sprites) and refuses
  slopes (the game's flat test: four equal corners), water, buildings and, unless in expert mode, a track at level L;
  verified in the original (headless DOSBox). Left drag paints the brush area (one undo step per stroke; refused
  brush cells in the marker colour), the right button takes the ground type under the pointer (`pick_surface`). In
  expert mode a stack chosen in the Catalogue panel (or picked with the right button there) paints the raw stack. The
  **Building** tool (B) has its picker in the Tools panel, as grouped picture lists (`CataloguePanel::draw_buildings`,
  `editor_ui/choices.*`): *player buildings* (every building of the game's tools 10–18, airport and port, landmarks
  included, placed with `building_place` in free mode, so multi-cell buildings get their whole footprint and
  subsidiaries their table entry; tool 18 with a storeys slider up to its height limit; right click demolishes),
  *material piles* (1–4 units, only on own land 0x01 or a factory yard 0x0B) and, in expert mode only, *town
  buildings* (the high-rises town growth builds, finished and not owned, storeys within `tower_storeys`),
  *factories* (0x38 / 0x3B plus the category-0 subsidiary entry) and *subsidiary entries* to add or remove. A building always takes its real footprint at
  the cell's ground level (#70): the brush size and the working level are hidden for this tool (they show only for
  the tools that use them: brush for terrain and ground, level for select, rail, road, stations, demolish and
  vehicles). The ghost shows the building at the pointer before the click; a refused one marks the cell red with
  the reason in words at the pointer and in the status line (e.g. "Building material only on own land or a factory
  yard").
  Every paint goes through the game's setter rules (`1f6e:00aa`: equal rows are shared, DC stays equal to the
  recount); when the catalogue is full the edit is refused and the status line names the counts
  (`511 of 511 stacks in use`). **Unlimited catalogue** (M9.16, check box in the panel, off by default): more than
  511 stacks. A map that uses more is saved in a remake-only format (extension in `OPENA4.JSON`,
  [`spec/formats/saves.md`](spec/formats/saves.md) 13): the original game lists it as an empty slot, the MAPnn,
  scenario-save, package and DOSBox exports refuse it, and the game loads it only with the rule option
  `tweak.unlimited_catalogue`. Back at 511 stacks or fewer, saving (or switching the option off, one undo step)
  compacts the catalogue and the map is an original-format map again.
- **Town tool** ("Stadt", #71 item 12; the tower tool of M9.6; `src/editor/tower.*`,
  `src/editor_ui/src/tools/tower_tool.cpp`): what the town builds by itself. *Small houses* (0xBD) and *apartment
  blocks* (0xBC) are painted with the brush through `editor::surface_commands` (flat cells only; the right button
  turns them back into open land); the high-rises 0x98–0x9F (expert mode also 0xA0, 0xA1, 0xA7; the landmarks belong
  to the building tool) are placed one per click on flat land (expert mode: anywhere the format allows). The left
  button places an
  office tower (sprites 0x96–0xA1 and 0xA7 at the cell's ground level; 0xA2–0xA6 have extra cells and stay with the
  building tool), the right button removes it. The panel sets the storeys built and the target (1–8, built never above
  the target; `editor::tower_storeys`: the landmarks 0x96 / 0x97 always get the game's fixed height, built = target =
  the storeys word `DS:0x0EB2` (5 / 3 storeys, as on every shipped map), in both tiers; under *Game rules* the other
  towers stop at the most the game builds or grows: tool 18's height limit, the town growth's tower flag), the *growing* bit (MA bit 7) and the *protected* bit (MA bit 3) (simple mode: *storeys now*, *grows up to*, *keeps growing*, *owned by the player's company*), and in expert mode shows the MA byte and a storey preview: the
  sprites the game's map renderer draws for that MA byte (ground, one sprite per storey, growing or finished roof, as
  they would look on the cell under the pointer). The tower and the subsidiary table stay consistent: a protected
  tower has the entry of its category (0x96: 12, 0x97: 13, 0x98–0x9C: 18, 0x9D–0xA1: 19), an unprotected one none,
  changing the sprite moves the entry, removing the tower removes it. Refused (status line, nothing changes): a roof
  above level 15, anything else in the way (a building, track, a sprite above the tower), a full subsidiary table.
  Every click is one undo step; journal commands `set_tower` and `remove_tower`.
- **Picture lists** (#67, `editor_ui/picture_list.*`, one widget for every tool panel): tiles with a picture, the
  name (German, or the English edition's wording) and the raw number as a small hint (type, variant, sprite). The
  picture is drawn by the game's map renderer: the choice's commands run on a blank scratch map inside a rolled-back
  transaction, and the pixels that differ from the empty map are the thumbnail (a few new ones per frame, cached),
  uploaded as Dear ImGui user textures (`ImTextureData`, 2x nearest neighbour). Without game graphics a tile shows a
  placeholder and the name. Used for station and bus-stop types, slopes, raw track pieces, towers and buildings.
- **Rail, road and station tools** (M9.7; `src/editor/transport.*`, `src/editor_ui/src/tools/transport_tool.cpp`):
  they are the game's own construction tools (the M9.1 commands `track_drag`, `track_slope`, `station_tool`,
  `station_stage` in free mode: no cost, no booking, the same rules), so a tool builds exactly what the game's tool
  builds on the same input. Rail (R): track, tunnel, bridge, monorail, slope (variant 1–4 = rising towards
  direction 1, 3, 5, 7); Road (W): road, tunnel, bridge, slope. Press on the start cell and release on the end cell to
  drag a line (the line through the start that comes closest to the release cell; roads, road bridges and tunnels only
  along the cell axes); slopes and the other modes act on a click. The **right button** is the game's remove mode.
  The level is the working level (tracks 0–11; bridges and monorail need 4 or higher, tunnels a level inside the
  terrain) or, on the surface, the cell's ground level. Stations (A): train station (type 0–7: orientation, 4–7 the
  elevated/underground kind) with the cursor on one end of the building row, next to five straight rails; bus stop
  (type 0–7) next to a road; the type from the picture list, **R** / **Shift+R** or the **mouse wheel** (#65: rotation
  1–4, then the large kind; Ctrl+wheel keeps the working level; in the station tool R no longer selects the rail
  tool); *Turn to the track* (on by default, `editor::auto_station_command`): with the pointer on the straight rails
  (road) the station takes the orientation of the same kind whose track row runs through the pointer, current
  rotation first, building on either side (dry runs), and the right button removes the station / stop under the
  pointer with its own type. Before the click the **ghost** shows the station at the pointer (`editor_ui/ghost.*`, the
  game's BAUVORSCHAU pixels from `render/ghost.hpp` over the editor's map picture); a refused one marks its footprint
  (building and track row) red and names the reason in words at the pointer (the tool's status codes of
  transport.md 3.8.4b). *Expand* / *Reduce* on a station cell (right button: the other one) – only a **large**
  station (type 4–7, the manual's city station; the game's station window 86) changes its size, a small one (type
  0–3, country station, window 85 without stage buttons) keeps it: *Game rules* refuses both, *Format only* allows
  *Reduce* (repairs a small station expanded by an older editor), never *Expand* (no shipped map has one; validator
  rule B-STATION-SIZE). The panel lists the
  stations and stops: rename (16 characters of the game font; umlauts are converted, characters the font lacks are
  refused) and EXPAND / REDUCE the selected one. **Demolish** (D): one click removes what is under the pointer with
  the matching game tool: a station or stop, one connection of a track or road piece (the neighbours stay; click
  again for the rest of a switch), a whole tunnel, a slope, a portal (format tier) or a building. Every drag or click
  is one undo step; the preview shows the cells the command will change (marker colour: refused, with the reason in
  the status line).
- **Strictness** (E3, tool panel of these tools, expert mode only): *Game rules* (default) offers only what a player can build.
  *Format only* adds what the shipped maps contain but a player cannot build: map-edge **portals** (track piece 0x08,
  only in the two outermost columns and rows; right click removes) and **raw track pieces** (any piece of a known kind,
  hex, through the game's track setter; not on station cells). Format errors stay impossible in both tiers. The AP
  (rail switches) and PB (road junctions) records follow every change; *Repair AP/PB records* removes records off
  junction pieces and adds missing ones (choices 0). Journal commands: the sim commands plus `set_portal`,
  `set_track_piece`, `set_stop_name`, `repair_junctions`. Validator rules of this package: F-STOP-DUPLICATE,
  F-STOP-STAGE, F-STOP-PIECE (with `--exe`), F-JUNCTION-DUPLICATE, F-JUNCTION-CELL, B-JUNCTION-RECORD, B-PORTAL-EDGE
  ([`modding/map-rules.md`](modding/map-rules.md)).
- **Vehicle tool** (V, M9.8; `src/editor/vehicle.*`, `src/editor_ui/src/tools/vehicle_tool.cpp`): the game's vehicle
  and schedule commands in free mode (`vehicle_buy`, `vehicle_sell`, `vehicle_place`, `vehicle_remove`,
  `vehicle_reverse`, `schedule_set`, `schedule_months`, `schedule_stop`: no cost, no booking, the same rules). The
  panel picks a slot (trains 0–29, buses 30–49; the Super Project trains 50/51 are shown read-only, E10), buys a model
  of the slot's range (trains 1–42 with 2–5 cars, buses 43–52) and renames it (17 characters of the game font) or
  sells it while it is off the map. On the map the left button **places** the selected vehicle with the game's
  placement (transport.md 6.2: the cars are laid out on the cells ahead of the click, then it turns to face the
  clicked cell and enters it; refused on slopes, switches, road junctions, a piece of the wrong kind or an occupied
  cell) or, in the *Reverse* mode, turns the vehicle under the pointer; the **right button** takes the vehicle there
  off the map. The click level is the working level, else the highest track level of the cell, else its ground. The
  *Schedule* part has the SPECIAL month toggles (AT 0x23), the schedule window's stop list (the game's trial run) with
  its buttons (pass, to, turn, start, one hour, set / set all, delete, platform +/−, station for the row; the game's
  router rewrites the junction choices), and the raw departure nibble, PM and TURN bits of every station or stop. The
  *Switches and junctions* part sets the vehicle's AP bit (trains: branch or not) or PB fields (buses: per pair of
  default directions straight / +2 / −2) at each junction record (`set_junction_choice`). Every action is one undo
  step; journal commands: the sim commands plus `set_vehicle_name` and `set_junction_choice`. Validator rules of this
  package: F-VEHICLE-PIECE and F-VEHICLE-CHAIN (with `--exe`), B-VEHICLE-FLAGS, B-SCHEDULE-DEPARTURE; none fires on
  the original maps or on remake saves with running vehicles.
- **Keys**: Ctrl+Z / Ctrl+Y (or Ctrl+Shift+Z) undo/redo, Ctrl+S save, Ctrl+Shift+S save as, Ctrl+O open, Ctrl+N new;
  tool keys S (select), H (terrain), G (ground), B (building), T (towers), R (rail), W (road), A (stations), D
  (demolish), V (vehicles); F2
  overlays on/off, Ctrl+G cell grid, F5 half size, F6 180° view, F7 the game's mesh, F8/F9 deepest level (underground
  view), PgUp/PgDn or the mouse wheel the working level, `[` `]` brush size, arrows scroll, middle drag pans, Esc
  cancels a stroke or drag, F11 fullscreen.
- Texts in German and English (View → Language; the default is the game's menu language). Logging modules
  `editor.ui` and `editor.io`; crash reports add the current tool, view, provenance and the last journal entries.

**Editor scripts without the GUI** (test maps, bug reports, the DOSBox acceptance of
[`design/map-editor.md`](design/map-editor.md) 9):

```text
openA4-cli map edit <folder> | --blank [--profile 1..10] [--name <name>] --script <file> --out <folder>
                    [--exe <_.EXE>] [--force] [--keep-going]
```

The script has one JSON object per line (empty lines and `#` comments are skipped); every line is one undo step of
the editor. `{"cmd": ...}` is any editor or sim command as the journal writes it; `{"tool": ...}` computes the game
tool's command from map cells like the editor's tools do: `rail`, `road`, `tunnel_rail`, `tunnel_road`,
`bridge_rail`, `bridge_road`, `monorail` with `"from": [x, y], "to": [x, y], "level": L` (`"remove": true` for the
remove mode), `slope` (`"road"`, `"variant"` 1–4, `"at"`, `"level"`), `station` (`"bus"`, `"type"` 0–7, `"at"` = the
tool's cursor cell, `"level"`), `stage` (EXPAND / REDUCE of the station at `"at"`, `"expand"`) and `place` (vehicle
`"slot"` at `"at"`, `"level"` optional). With `--exe` the game's tables are used (needed for the construction tools
to build what the game builds). `"tool"` lines follow the editor's tier rule (`--strictness game_rules`, the default; `format_only` as in the editor's settings): EXPAND and REDUCE of a small station (type 0 to 3) are refused, as in the GUI. A refused line prints the command and the reason and nothing is saved, unless
`--keep-going`; the result is saved like *Save as* (an original map is never written, E8). `map export` then writes
the `MAPnn` folder. CTests `cli.map-edit` and `cli.map-edit-refused` run it on the blank template.

The CTest `app.editor-smoke-headless` (`tests/app/editor_smoke.cmake`) runs the editor headless on synthetic data:
a new blank map, 30 frames, Save as; the saved folder opened again and saved under another name must give
byte-identical map files; a missing folder must fail.

## Running the viewer

`openA4-viewer` (`local/build/<preset>/src/viewer/`) is the asset browser (M2.8) and, without `--data`, a test pattern
for the platform/render core.

```text
openA4-viewer --data <folder> [--headless --frames N] [--log-level ...]
```

`--data` takes an **imported data folder** (`<folder>/editions/<id>/files/**` and `<folder>/editions/<id>/audio/*.flac`,
see [`installer.md`](installer.md)) or a **plain game folder** (any folder holding the original files, e.g. a DOSBox
install; searched recursively). Names are matched ignoring case.

The panel on the left lists the assets by group (Images, Palettes, Sprites, Fonts, Texts, Sounds) with a name filter;
the preview is drawn into a 640×480 indexed canvas right of it at the largest whole-number scale (ADR
[0007](decisions/0007-display-and-input.md)). Load errors (file, offset, values) are logged and shown in the panel
instead of stopping the viewer.

| Asset | Preview and controls |
|---|---|
| `.256`, `.LBM` | the picture; palette box: every `.COL` bank (`PLT1.COL #3`), every `.PAL`, the image's own CMAP, greyscale. Defaults per [`palettes.md`](spec/formats/palettes.md): `OVER*` → `PLTI #3`, `STOCK` → `PLTJ #2`, `NEWS*` → the same-named `.PAL`, `.LBM` → own CMAP, everything else → `PLT1 #3` |
| `.COL`, `.PAL` | 16×16 colour swatches of the bank (switch banks in the palette box) |
| `T01..T08.X32`, `TILE.DAT` | grid of the sprites (16 columns, 10 rows visible; wheel or "first row" scrolls through all 512), id labels, full/half-size toggle (half size = `shrink_half`, both parities), selected sprite: id, sheet, offset, y offset, height |
| `ASC*.M16`, `ASC*.M08` | all glyphs with their codes, colour sliders, a test string drawn with the game font (umlauts typed normally, mapped to the game's own glyphs) |
| `A4.FMT` | window list (index, id, size, records); the chosen window drawn as boxes and 8-pixel text (approximate colours); record kinds that are not drawn (pictures, pictograms, graphic strips) are listed |
| `DIAL*.TXT`, `PNAME.TXT` | table of all records with prefix digits and the text converted to UTF-8 |
| `.VOC`, `.CD`, `.flac` | rate, channels, length; Play/Stop through the audio device (FLAC tracks are decoded on Play) |

"Export PNG" (images, palettes, sprite/font/layout previews) or "Export WAV" (sounds) writes the current preview into
the folder typed into the box below it; the box is empty by default, which disables the button. Exported pictures and
sounds are game data: keep them out of the repository (`local/` is git-ignored).

Keys: Esc quit, F11 fullscreen. Further options: `--frames <n>` (exit after n frames), `--fps <n>`, `--no-vsync`,
`--headless` (dummy video/audio drivers, software renderer: no display needed), `--log-level`, `--log-file`,
`--crash-dir`, `--help`, `--version`; `--log-level debug,sdl=trace` also shows SDL's own messages.

Checks without a window (they never need a display or sound card):

- `openA4-viewer --selftest-load-all --data <folder>` loads every asset through the readers (all sprites in full and
  half size included) and prints a count per type and every failure; exit code 1 if anything fails. On a game folder
  this is the quickest check of the readers against real data.
- `openA4-viewer --export-all <folder> --data <data>` renders every picture, sprite sheet, font and layout window like
  the browser and writes one PNG each (for comparisons; the result is game data).
- `openA4-viewer --write-synthetic-data <folder>` writes a tiny made-up data folder; the CTest smoke tests use it.
- `openA4-viewer --data <data> --mods-dir <mods> [--enable <id>]...` (browser, `--selftest-load-all` or
  `--export-all`) loads the mods of `<mods>` over the data and shows their replaced pictures, sprites, palettes,
  fonts, sounds and texts; the self test then also prints how many replacements were used and rejected (rejections
  are logged with mod, file and values). `--write-synthetic-mod <folder>` writes a made-up mod for the synthetic data
  folder. See [`modding/assets.md`](modding/assets.md).

**Map screen** (M3.5–M3.7): `--map` shows the map screen of a map or save folder (`MAPnn`/`SAVnn` with `MB.DAT`,
`MR.DAT`, …): the original's frame pictures around the full-size map view drawn by `render::MapRenderer` from
[`maps.md`](spec/formats/maps.md), with the season/hour palette ([`palettes.md`](spec/formats/palettes.md)) and the
date in the top bar:

```text
openA4-viewer --map <folder> --exe <_.EXE> [--game <dir>] [--view x,y] [--hour h] [--classic] [--extras]
              [--window WxH] [--shot file.png] [--headless --frames N]
```

`--exe` is the **unpatched** German CD `_.EXE` (the view's tables, the mouse cursor and the weekday/month names are
read from it at run time; a patched EXE is refused, use the backup `_.EXE.orig`), `--game` the game folder with
`TILE.DAT`, `T01..T08.X32`, `MT.X32`, `TV.DAT`, `PLT1..3.COL`, the `MENU*.256` pictures, `A4.FMT` and the fonts
(default: the folder of `--exe`). The view starts at the map's own window position, date, hour and satellite stage
from `AV.DAT`; `--view` and `--hour` override them.

- **Canvas:** by default the canvas follows the window (ADR 0007: whole-number zoom from the window height). A wider
  or taller window shows more map with the same projection; the frame keeps its native size: top bar with the title left, the System
  button centred and the date right, panels left and right, bottom bar centred, gaps filled by repeating plain columns/rows of the frame pictures
  (`ui::compute_map_screen_layout`). Classic (`--classic`, F2) is the fixed 640×480 reference canvas, identical to
  the original's layout.
- **Keys and mouse like the original** ([`ui.md`](spec/ui.md) 4.4, [`maps.md`](spec/formats/maps.md) *Camera
  limits*): Right Shift + arrows, Home, PgUp, End, PgDn and the digit keys 1–9 scroll the map by one step per key
  press (auto-repeat repeats it), one step = s columns / 2s rows with the movement index s (1..99); the camera is
  clamped like the original's (top row always even). Plain arrows move the game's cursor by 8 pixels. In the right
  panel: the satellite map (click moves the view, the XOR rectangle follows the cursor, the marker shows the view;
  Right-Shift scrolling does not move it, as in the original), its scroll bar, the stage arrows and the label, the
  pad and the movement index buttons.
- **View options of the original** (also in the overlay): F5 half size (DISPLAY SET: WIDE), F8/F9 deepest visible
  level D down/up (cut and underground view), F6 the 180° view, F7 the mesh (grid) option.
- **Remake extras** (`--extras`, F3, all off by default): smooth pixel scrolling (held keys), dragging with the middle
  mouse button, edge scrolling and the mouse wheel (Shift + wheel: sideways). The ImGui overlay (Ctrl+F1) shows camera,
  clamp range, satellite marker, canvas, map view and frame rate and switches extras, the view options, the movement
  index, satellite stage, month, hour, day/night colours and the 12-hour clock.
- Esc quits, F11 toggles fullscreen. `--shot` writes the first frame as PNG and `--window` sets the window size
  (e.g. `--headless --frames 2 --window 1920x1080 --shot wide.png` for a widescreen check; the PNG is game data,
  keep it in `local/`).

The map view alone as a file, for comparisons with raw DOSBox captures (the PNG is game data, keep it in `local/`):

```text
openA4-cli map render <folder> --exe <_.EXE> --out view.png [--view x,y] [--game <dir>] [--cut D] [--zoom 1|2]
                      [--rotate] [--mesh 0|4] [--world-edge] [--palette <PLTn.COL> --bank n] [--from-snapshot <dir>]
                      [--trace calls.txt] [--scale 1..4] [--mods-dir <dir> [--enable <id>]...] [--full]
```

`--full` writes the **whole map** instead of the view (the BESSERE BILDER picture of #125, `render::render_full_map`:
every cell at 1:1, all levels, not rotated, 4,144 × 1,280 pixels at scale 1); the website's scenario pictures are made
from it (`website/scripts/make-scenario-pics.mjs`).

`--scale k` writes the picture at k times the size; with `--mods-dir` the sprite art of the mods is applied (1×
replacements, and HD art of scale k, [`modding/hd-art.md`](modding/hd-art.md)), with `--palette/--bank` the HD art is
shown in that palette (night, seasons).

`--from-snapshot` takes a memory snapshot of the running original (`manifest.json`, `mem_00000.bin`,
`mem_A0000.bin`): the runtime map layers and catalogue, the office-tower and vehicle tables, the camera, the deepest
level, zoom, 180° flag, the view variables and the current palette then come from the same moment as the capture.
`--cut` (alias `--level`) sets the deepest visible level, `--zoom 2` the half-size view, `--mesh 0` switches the grid
off, `--world-edge` the Modern map edge (#132, #397: black behind the map, every map cell drawn),
and `--rotate` draws the 180° picture of the camera `--view` (the mirrored camera is computed and clamped like
the game does; the output line names the cell actually drawn). `--view` itself is used unclamped.

Without `--data` and `--map` the viewer shows a test pattern: palette ramp in a centred 640×480 frame, 1-pixel checkerboards in the
corners (non-integer scaling shows as moiré), a game-drawn cross-hair cursor and an ImGui diagnostics panel (window
size, scale k, canvas, mouse in canvas pixels, fps; aspect mode and zoom can be switched live). Keys: Esc quit,
T test tone, R raw mouse (relative mode) on/off, F11 fullscreen; also `--tone`.

## Presets

| Preset | Compiler | Purpose |
|---|---|---|
| `windows-debug` | MSVC | development |
| `windows-release` | MSVC | optimised build with debug info |
| `windows-asan` | MSVC | AddressSanitizer |
| `linux-gcc-debug` / `linux-gcc-release` | GCC | development / optimised |
| `linux-clang-sanitize` | Clang | AddressSanitizer + UndefinedBehaviorSanitizer (mandatory test run, ADR 0001) |

An optional build folder allows parallel builds: `.\build.ps1 -BuildDir local\build\x` or
`./build.sh all <preset> local/build/x`. New modules use `openA4_add_module()` (`cmake/OpenA4Options.cmake`); tests
named `tests/<module>/*_test.cpp` are found automatically. UI demo (M4): `openA4-viewer --ui-demo --data <game folder>`
(title screen, System menu, message box); `--ui-dump <folder>` renders the scenes into PNG files for pixel checks.

### Building from a git worktree

In a linked worktree (`git worktree add -b <branch> local/wt/<name> origin/main`) the build scripts take vcpkg and
all caches from the main working tree's `local/` (found via `git rev-parse --git-common-dir`), so no directory
junctions are needed. The build folder stays inside the worktree (`local/build/<preset>`), so parallel worktrees do not
collide; keep it there (or pass a relative `-BuildDir`) so the shared compiler cache serves a fresh worktree from the
objects other worktrees already compiled. Set `OPENA4_LOCAL_DIR` to use another tools/cache folder; `-Verbose` (`VERBOSE=1` for `build.sh`) prints the
chosen paths.

**Process tags.** With several parallel sessions, a dead session can leave build or test processes behind.
`build.ps1`, `build.sh` and the headless DOSBox tool (`original/tools/headless`) therefore tag their process trees: the
tag is the environment variable `OPENA4_AGENT` (default: the `-BuildDir` folder name, else the worktree folder name,
else `main`; it is exported to child processes). While a build runs, `local/run/<tag>/<pid>.json` records `pid`, `tag`,
`kind`, `cmd`, `started`, `parent_pid` and `worktree` (headless DOSBox instances also the WSL pid and instance number);
the file is removed on normal exit. A process in `local/run/` whose owner is gone can be recognised and stopped without
touching anyone else's work.

All targets compile with warnings as errors; `.clang-format` and `.clang-tidy` define formatting and static analysis.

### Format check before you push

CI rejects code that is not clang-format 21 clean. Run the same check locally (Git Bash, Linux, macOS):

```
scripts/check-format.sh                  # C++ files changed vs origin/main (--dry-run --Werror)
scripts/check-format.sh --fix            # format them in place
scripts/check-format.sh --all            # every file under src/ and tests/
scripts/check-format.sh --install-hook   # opt in: run the check automatically before every git push
```

The first run creates a private venv with the pinned `clang-format~=21.1.0` in `local/tools/fmt-venv` (override with
`FORMAT_VENV`); the system Python is not touched. Remove `.git/hooks/pre-push` to opt out of the hook.

Third-party libraries come from vcpkg (`vcpkg.json`): spdlog, cpptrace, Catch2, libFLAC (BSD-3-Clause, with
libogg; CD audio to FLAC in the importer, [`installer.md`](installer.md)), **libzip** (BSD-3-Clause, with zlib;
reads mod packages in `src/mods`, built without its optional bzip2/lzma/zstd/crypto features), **zlib** (zlib licence;
also used directly by the PNG reader for mod art in `src/content`), **stb** (`stb_image_write.h`, public domain /
MIT, header only; the PNG and JPEG files of the BMP button in `src/content/src/image_export.cpp`, issue #125; the
tests also use `stb_image.h` to read the JPEG back), **Lua 5.5** and **sol2** (both MIT;
the mod script sandbox in `src/scripting`, see below), **SDL3** (zlib; window, input, audio,
presentation; used only by `src/platform`) and **Dear ImGui** (MIT; tool UIs) with its SDL3 platform and SDL_Renderer
backends (ADR [0015](decisions/0015-presentation-sdl-renderer.md)). On Linux, SDL3 is built with its default features (X11, Wayland,
ALSA, PulseAudio, PipeWire, D-Bus, udev); the first build compiles PulseAudio's dependencies (glib, JACK, ...) and
takes a while, later builds use the vcpkg binary cache. The development packages above must be installed. The edition manifests
`data/editions/*.tsv` are compiled into the `content` module; editing or adding one re-runs CMake configure
automatically.

**No sound from automated runs (#448).** Headless mode (`--headless`), `--game-script`, `--editor-script`, `--shot`,
`--window-shot`, `--frames`, `--press` and `--bench-frames` (and the viewer with `--headless` or `--frames`) never open a
real audio device: `oa4::platform::AudioOutput` then opens SDL's dummy driver (override priority, so `SDL_AUDIO_DRIVER`
cannot undo it); the sound board, queues and volumes run unchanged, so the mixer logic stays testable. The log says
`audio: silent (dummy driver, no sound device)` and `audio driver 'dummy' (silent mode: no real device)`. Players get
the same with `--mute`, the setting `"mute": true` in `openA4.json` or the environment variable `OA4_MUTE=1` (also read
by the viewer). A second safety net sets `SDL_AUDIO_DRIVER=dummy`, `SDL_AUDIODRIVER=dummy` and `OA4_MUTE=1` in the
environment of every CTest test (`CMakeLists.txt`, `tests/CMakeLists.txt`), and `build.ps1` exports them around `ctest`;
do the same in your own scripts that start OpenA4. The headless DOSBox tool runs the original with `[mixer] nosound = on`,
`mididevice = none` and the dummy SDL audio driver. Test: `tests/platform/audio_silent_test.cpp`.

**No windows from automated runs (#453).** Every automated mode creates its SDL window hidden (`SDL_WINDOW_HIDDEN`)
and never calls `SDL_ShowWindow` or raises/focuses a window: `--headless`, `--game-script`, `--editor-script`, `--shot`,
`--window-shot`, `--gpu-shot`, `--frames`, `--press`, `--press-window` and `--bench-frames` of `openA4`, and
`--headless`, `--frames` and `--shot` of the viewer. `--gpu-shot` and `--bench-frames` still use the GPU renderer,
just on a hidden window. `oa4::platform::set_windows_hidden()` / `windows_hidden()` (`window.hpp`) carry the mode;
a headless Platform turns it on, and the environment variable `OA4_HIDE_WINDOWS=1` forces it. Safety net like the
audio one: CTest sets `SDL_VIDEO_DRIVER=offscreen` and `OA4_HIDE_WINDOWS=1` for every
test (`CMakeLists.txt`, `tests/CMakeLists.txt`) and `build.ps1` exports them around `ctest`; do the same in your own
scripts that start OpenA4 for tests. Test: `tests/platform/window_hidden_test.cpp`.

Besides the unit tests, CTest runs `viewer.smoke-headless` (`openA4-viewer --headless --frames 3 --tone`: SDL's
dummy video and audio drivers with the software renderer, so it needs no display or sound card; LeakSanitizer
suppressions for system libraries in `tests/viewer/lsan.supp`), `viewer.smoke-browser` and `viewer.selftest-synthetic`
(the browser and the load-all check on a tiny made-up data folder that `viewer.make-synthetic-data` writes; never game
files), `viewer.smoke-browser-mod` and `viewer.selftest-mod` (the same with the synthetic mod of
`viewer.make-synthetic-mod`: 9 replacements used (2 of them HD art), 2 rejected) and `cli.selftest-crash.{segv,abort,exception}`: `openA4-cli selftest-crash <kind>`
crashes on purpose and `tests/cli/check_crash_report.cmake` checks the crash report (scopes with values, last log
lines, stack trace; minidump on Windows). The `segv` variant is skipped under MSVC AddressSanitizer, which handles
access violations itself. Log levels for any run can be set with the environment variable `OPENA4_LOG`
(e.g. `OPENA4_LOG=debug,sim=trace`); the unit tests ignore it.

**Test order (flaky tests).** CTest runs every Catch2 case in its own process, so a case that leaves process-wide state
behind (statics such as the tools' remembered choices, temp folders, the working directory) only fails when cases share
a process. The opt-in ctest `oa4_tests.shuffled` runs the whole suite in **one** process with `--order rand`
(`tests/run_shuffled.cmake`; skipped unless `OPENA4_TEST_SHUFFLE` is set). Run it many times with a fresh seed each:

```powershell
.\build.ps1 test -BuildDir local\build\x -Shuffle -Repeat 20 -TestRegex shuffled   # -Shuffle also randomises ctest's schedule
```

`OPENA4_TEST_SHUFFLE=1 OPENA4_CTEST_ARGS="--repeat until-fail:20 -R shuffled" ./build.sh test <preset> <dir>` on Linux. A
failure prints its seed; `$env:OPENA4_TEST_SHUFFLE_SEED = <seed>` replays that order. `OPENA4_TEST_SHUFFLE_FILTER`
(a Catch2 test spec, e.g. `[app]`, where the windows' process-wide state lives) shuffles only part of the suite: the
whole suite in one Debug process takes up to an hour on a busy machine, `[app]` one to two minutes. Rules for tests: state that
outlives a case is reset by the Catch2 listener before every case (`oa4::app::reset_window_memory()`,
`tests/app/window_memory_test.cpp`); temp folders carry the process id, and a case that changes the working directory,
environment variables or log levels restores them before it ends.

Lua comes from the vcpkg overlay port `cmake/vcpkg-ports/oa4-lua` (registered in `vcpkg.json` under
`vcpkg-configuration.overlay-ports`, so CI and local builds use it the same way): Lua 5.5.1 from lua.org compiled as
C++ (Lua errors are C++ exceptions and unwind destructors; ADR [0019](decisions/0019-lua-version-for-1.0.md)), with
the deterministic settings of the mod sandbox (design `docs/design/mod-api.md` 4.1) added through `LUA_USER_H` and one
extra source file: fixed string-hash seed (`oa4_lua_newstate`), fixed `table.sort` pivot, `^` by square-and-multiply
(integer exponents only), Lua's own exact `%a` formatter, `-ffp-contract=off` / `/fp:precise`, `global` a reserved
word (`LUA_COMPAT_GLOBAL=0`). Lua's own files get four small patches: the pattern matcher and string comparisons
report their work to the instruction budget, NaN/inf print the same on every C library, and `luaL_Buffer` results are
regular strings again (5.5 makes them external strings, which the sandbox allocator could not cap or charge). The io, os, debug and
package libraries are not compiled in at all. sol2 (3.5.0 with vcpkg's Lua 5.5 patch) is used with `SOL_ALL_SAFETIES_ON`,
`SOL_USING_CXX_LUA` and `SOL_EXCEPTIONS_SAFE_PROPAGATION` (set by the `oa4::scripting` target; include
`oa4/scripting/sol.hpp`). The sandbox tests (`tests/scripting`) include an escape suite, budget and memory tests
and `data/determinism.lua`, whose output must equal `data/determinism.expected` byte for byte on every CI platform;
after an intended change, copy the `determinism.actual` that a failing run writes into the test's working directory
over the expected file. Rules for mod authors: [`modding/scripting.md`](modding/scripting.md).

Player commands (`src/sim/include/oa4/sim/commands`, M8.0) can be replayed from a JSON list: `openA4-cli sim run
--days N [--map <folder> --exe <_.EXE>] [--modern] --commands <file> [--journal <file>]` applies every command at step 6 of its
tick, prints one `cmd tick ...` line per command with its result (reason, the original's message, amount booked) and
writes the executed commands to the journal, which replays the run bit-exactly. Format (`oa4/save/command_json.hpp`):
`{"format": "openA4-commands", "version": 1, "commands": [{"tick": 2818, "cmd": "loan_take", "amount": 100000,
"term": 1}, ...]}`; fields left out keep their defaults, `"free": true` marks an editor command (no cost, no booking).
The commands are the player's actions of the windows and tools (bank, vehicles, schedules, construction, buildings,
land, shares, subsidiaries, Super Projects, names, speed / pause / fast forward / view level, the window openings with
a simulation effect; `cmd::command_names()`) plus `set_rule`, a rule option changed in a running Modern game (issue
#148; `{"cmd": "set_rule", "option": "tweak.no_tax", "value": 1}`, refusals in
[`modding/rules.md`](modding/rules.md#changing-rules-in-a-running-game)); `--modern` runs with the Modern game's rules,
which `set_rule` needs (a Classic run refuses it). The game itself records the same journal in Modern mode and writes it
as a replay folder (`openA4 --replay <folder>` plays it back with the input locked and checks state hashes;
[`spec/ui.md`](spec/ui.md) section 21, [`remake/replays`](../website/src/content/docs/remake/replays.mdx)). CTest runs `cli.sim-commands` on `tests/cli/sim_commands.json`
(synthetic economy, no game data; with `--modern` and two `set_rule` lines, one accepted, one locked).

The construction commands (track drag, slope, station / bus-stop tool, station stage; `docs/spec/transport.md` 3.8)
are compared with the original routines by a local oracle script that runs them in an emulator on the player's own
maps. Its remake side is `openA4-cli construction-step`: it reads the tables (a DGROUP image) and, per command, a raw
state image from stdin and writes the changed state plus a result log (messages, affordability tests, bookings,
codes) to stdout; the binary format is described at the top of `src/cli/commands/construction_step.cpp`. It holds no
game data and is not part of CI.

The save module (`src/save`) is checked against real data with `openA4-cli save roundtrip <map-or-save-folder> [--out <dir>]` (keeps the source kind; `save to-save <map> --out <dir>` writes a map as a complete, loadable save, `save newgame` starts a new game) or with the unit test `real map and save folders round-trip`, which reads `A4_TEST_SAVES=<folder>;<folder>...`.

The map editor core (`src/editor`, M9.2; no SDL/ImGui) holds the editable `Document` (opened from a `MAPnn`/`SAVnn` folder, a blank template or a cleared copy), runs editor commands and the sim's player commands in free mode inside transactions, keeps undo/redo as byte diffs of the 13 map files, journals every operation as JSON lines (`JOURNAL.JSONL`, replayable with `editor::replay`) and autosaves into `<user data>/editor/autosave/<name>/`. Its tests (`tests/editor`, tag `[editor]`) use synthetic data only.

The inputs a mod or a foreign save controls have libFuzzer targets (`fuzz_manifest`, `fuzz_zip_package`, `fuzz_png`, `fuzz_wav`, `fuzz_mux`, `fuzz_flic`, `fuzz_sidecar`, `fuzz_storage`, `fuzz_lua_lint`, `fuzz_editor_commands`; [`design/mod-security.md`](design/mod-security.md) section 4): configure with `-DOPENA4_BUILD_FUZZERS=ON` using clang (it needs `-fsanitize=fuzzer`; off by default, on in `linux-clang-sanitize`), build a target and run it on a corpus folder, e.g. `fuzz_manifest <work dir> tests/mods/manifests/good tests/mods/manifests/bad`. Each target is also a 5-second ctest `fuzz-smoke.<target>` with a fixed seed (`ctest -L fuzz-smoke`; length: `OPENA4_FUZZ_SMOKE_SECONDS`); for long runs configure with `OPENA4_FUZZ_MODULE_COVERAGE=full`. `openA4-cli mod validate <folder|zip>` checks a mod package, `openA4-cli mod check <folder|zip> [--days N] [--strict]` checks it completely (rule patches, texts, maps, script load, lint, a determinism run on a synthetic economy; [`modding/mod-check.md`](modding/mod-check.md), `mod lint-rules --markdown` generates its lint table, ctest `cli.lint-rules-doc`; `cli.manifest-doc` checks that `modding/manifest.md` names every schema property), and `openA4-cli mod list [--mods-dir <dir>]` shows the mods folder with each mod's status and load order ([`modding/packages.md`](modding/packages.md)); `openA4-cli sim run ... --mods-dir <dir>` merges the mods' rule patches ([`modding/rule-patches.md`](modding/rule-patches.md)) and prints the rules hash; the samples under `tests/mods/manifests` are also checked against `data/schema/mod.schema.json` by `scripts/ci/check_mod_schema.py` (pip package `jsonschema`, version pinned in the CI workflow).

## Continuous integration

`.github/workflows/ci.yml` runs on pushes to `main` and `int-batch*` only, on PRs to `main`, nightly on `main` and manually on any
branch (`gh workflow run ci.yml --ref <branch>`; #86). Outdated runs of the same branch/PR are cancelled, runs on `main` never. It has two tiers (#59):

- **Fast core** (manual runs on ordinary branches, PRs): `changes`, `guard`, `format`, `website` (if
  changed), `windows (windows-debug)`, `linux (linux-gcc-debug)`.
- **Full matrix**, adding `windows (windows-asan)`, `linux (linux-clang-sanitize)`, `macos` and both package jobs:
  branches named `int-batch*` (push, manual run or PR), manual runs with `full=true`
  (`gh workflow run ci.yml --ref <branch> -f full=true`), every push to `main` and the nightly run on `main`
  (`schedule`, 02:17 UTC).

**No duplicate run on main (#75, #432):** every merge fast-forwards `main` to a commit that already ran CI on its merge branch (`*-rb`, feature or `int-batch*`), so the push to `main` would repeat the matrix and occupy every self-hosted runner. The `changes` job (step `dup`, read-only `actions: read` with `GITHUB_TOKEN`) therefore looks, on a push to `main` only, for another completed `ci.yml` run on the same head SHA (any branch) whose job `gate (required jobs)` succeeded (the run conclusion is not used, a missing macOS runner makes it fail). If found, `code` is false, so `format`, `windows`, `linux`, `macos` and `package` are skipped (the installer is still built on main); `guard` and `website` still run and the gate reports success. The nightly run keeps the full coverage of `main`; schedule, `workflow_dispatch` and pull-request runs never skip. If the API lookup fails or finds nothing, everything runs. Skipped jobs count as passed.

An ordinary branch gets CI through a PR or a manual dispatch; integration batches get the sanitizers and macOS before they reach
`main`. The path gating applies to both tiers. ctest runs one test per core in CI (`build.ps1`/`build.sh` set
`CTEST_PARALLEL_LEVEL`; #44); measured job and step times: [`ci-timings.md`](ci-timings.md).

| Job | What |
|---|---|
| `changes` | picks the tier (above) and decides what runs: a change set of only `docs/**`, `website/src/content/**` (wiki pages and images), issue templates and `*.md` outside `src/ tests/ cmake/ scripts/ packaging/ installer/` skips `format`, `windows`, `linux`, `macos` and the package jobs (skipped jobs do not fail the run). Any other file under `website/` (config, components, scripts, package files) can change the site build and counts as code (#467); the rules live in `scripts/ci/classify-changes.sh`. A push to `main` with no known green full run still takes the light tier when that push itself changed only docs/wiki (a wiki-only push no longer starts the build matrix; `guard` and `website` run, the gate stays green). Everything else (also unknown paths, `CMakeLists.txt`, presets, `vcpkg*.json`, `build.*`, `.github/workflows/**`) counts as code. The nightly run always runs everything; a push to `main` diffs against the last commit on `main` whose full run passed (a green `windows-asan` job, #157) and runs only the docs tier when everything since then is docs or website (full tier if the lookup fails); PRs, branch pushes and manual runs diff against the PR base / the merge base with `origin/main` |
| `website` | `npm ci`, `npm run check`, `npm run build` (npm cache), only when `website/**` changed |
| `guard` | `scripts/ci/check_mod_schema.py` (mod manifest samples against the JSON Schema), then `scripts/ci/check_no_game_data.py` on the changed files: rejects files over 1 MB, game/disc-image extensions, sha256 of known game files (`scripts/ci/known_game_file_hashes.txt`, hashes only) and mentions of where game copies come from; plus the guard's unit tests |
| `format` | `clang-format --dry-run --Werror` over `src/` and `tests/` with a pinned **clang-format 21.1** (pip), same major as local development |
| `windows` | `build.ps1` with `windows-debug` (full tier also `windows-asan`) |
| `linux` | `build.sh` with `linux-gcc-debug` (full tier also `linux-clang-sanitize`) (Ubuntu 24.04, with the SDL3 window-system packages); the sanitizer build also builds the libFuzzer targets and runs their `fuzz-smoke.*` ctests |
| `macos` | full tier only: `macos-clang-debug` (AppleClang), build + unit tests, allowed to fail (ADR 0005); Homebrew tools: `ninja pkg-config` |
| `package` | full tier only, the reusable workflow `package.yml`: **Windows installer** (`windows-release`, Inno Setup, silent install/uninstall smoke test) and **Linux AppImage** (`linux-gcc-release`, `--version` and first-start smoke test), CI artifacts (7 days) |

The **Windows installer** is built only on `main` (push, nightly, manual run on `main` with the full tier), never on `int-batch*` or other branches (#156); after the #75 duplicate skip a push to `main` still builds it, the AppImage is skipped then.
The package jobs run in the full tier (e.g. `gh workflow run ci.yml --ref <branch> -f full=true`); their artifacts
are not published. Release builds come from `.github/workflows/release.yml`, which runs only for a pushed `v*` tag
and creates a **draft** GitHub release from `package.yml`'s packages (the release process: [`release.md`](release.md)).

**Hybrid runner split (#457).** The self-hosted VMs and the free GitHub-hosted runners work in parallel, so a run no longer queues behind other runs on the two VMs. Re-balanced in #462: with the variables on (push, nightly, manual runs of this repository), only the two sanitizer jobs run on the VMs, `windows (windows-asan)` on the Windows VM and `linux (linux-clang-sanitize)` on the Linux VM (one job each, warm local sccache and vcpkg caches); `windows (windows-debug)`, `linux (linux-gcc-debug)`, both package jobs, shaders, website, format and guard always run on GitHub-hosted runners. Why (measured, #462): hosted, windows-asan took 70-85 min and linux-clang-sanitize 55-66 min (or a long queue wait), on the VMs 41-51 and 38-41 min; windows-debug is 16-36 min hosted and linux-gcc-debug 8-9 min, so they cost little there, and the slowest job sets the run time. Hosted jobs use the Actions cache (sccache plus vcpkg binary cache and downloads, keyed by OS, preset and `vcpkg.json`), so only the first run on a new key is slow. The gate is unchanged; pull requests never use the VMs. Remove the variables and everything runs hosted.

**Self-hosted runners (optional).** The owner can move the heavy jobs onto his own VMs (kit and step-by-step
setup: [`ci/runner/README.md`](../ci/runner/README.md)). The `changes` job decides with two outputs:
`linux_self_hosted` is true only when the repository variable `USE_SELF_HOSTED` is `true` **and** the event is a
`push`, `schedule` (nightly) or `workflow_dispatch` **and** the repository is `kejoat/open-atrain4`; `windows_self_hosted` the same with
`USE_SELF_HOSTED_WINDOWS`. Then `linux` and `package-linux` run on the labels `self-hosted, linux, x64, opena4`, and
`windows` and `package-windows` on `self-hosted, windows, x64, opena4` (a `runs-on` expression; the package jobs
live in `package.yml` and get the two outputs as the inputs `linux-self-hosted` / `windows-self-hosted`, which
`release.yml` leaves at `false`); otherwise on
`ubuntu-24.04` / `windows-latest` as before. **Pull requests (also from forks) never use self-hosted runners**, and
neither do forks of the repository. On a self-hosted runner the steps for hosted machines are skipped
(`if: runner.environment == 'github-hosted'`: apt installs, `sccache-action`, `actions/cache` restore/save), and
`SCCACHE_GHA_ENABLED` is `false`: the runner has the tools preinstalled, sccache uses its local disk cache and
`OPENA4_LOCAL_DIR` points `build.sh`/`build.ps1` at a vcpkg folder that is kept between jobs. The runners are
ephemeral (one just-in-time registration per job: a fresh Docker container on Linux, a fresh runner folder and a
standard user on Windows), have no access to the home network, and the registration token never reaches a job.
At start each runner loop removes offline registrations with its own name prefix (leftovers of a power loss or a
killed VM), so the runner list in the repository settings does not fill up.
`changes`, `guard`, `format`, `website` and `macos` always stay on GitHub-hosted runners. To switch a VM off, delete
its variable first; otherwise new runs wait for a runner that is not there. Both tiers use them: the fast core's
`windows (windows-debug)` and `linux (linux-gcc-debug)`, and in the full tier also `windows-asan`,
`linux-clang-sanitize` and both package jobs; the tier only decides which presets run, the variables decide where.

Compiles are cached with **sccache** (`mozilla-actions/sccache-action`, GitHub Actions cache backend; on self-hosted runners its local disk cache) on Windows (both presets, ASan included), Linux and macOS: the jobs set `CMAKE_C/CXX_COMPILER_LAUNCHER=sccache`, so local builds are unaffected. MSVC needs debug info embedded in the objects instead of a shared PDB (`CMAKE_MSVC_DEBUG_INFORMATION_FORMAT=Embedded`, `cmake/OpenA4Options.cmake`: whenever a compiler launcher is set, or with `OPENA4_EMBED_DEBUG_INFO=1`). `SCCACHE_IDLE_TIMEOUT=0` keeps the sccache server alive through the test step, so the `sccache statistics` step shows the real hit rate. Local builds use ccache instead (see "Compiler cache" above). The package jobs do not use sccache. vcpkg binary packages and downloads are cached with `actions/cache` on hosted runners (key: OS, preset, hash of `vcpkg.json`, which
contains the vcpkg baseline, and of the overlay ports in `cmake/vcpkg-ports`). Locally:

```bash
py -3 -I -m unittest discover scripts/ci          # guard unit tests
py -3 -I -m unittest discover scripts/release     # release-notes script tests
py -3 -I scripts/ci/check_no_game_data.py --all    # every tracked file (or --base <rev> for a diff)
py -3 -I scripts/ci/make_known_hashes.py           # regenerate/extend the hash list from the local game copies
```

## Release packages

ADR [0018](decisions/0018-installers.md). Both packages are built from the release layout of `cmake --install`
(`cmake/OpenA4Install.cmake`: `bin/` with `openA4` and `openA4-cli` (+ the MSVC runtime DLLs on Windows),
`share/doc/OpenA4/` with `LICENSE`, `COMMERCIAL.md`, `README.md`, `THIRD_PARTY_NOTICES.md` and `licenses/<port>.txt`, the
licence of every vcpkg library of the build). No game data is ever part of it. The version is the
`project(OpenA4 VERSION ...)` in `CMakeLists.txt`, the only place it is set; the scripts read it from
`openA4 --version`. Output goes to `local/package/` (git-ignored); nothing is uploaded. Version bump, release notes,
tag and draft release: [`release.md`](release.md).

**Windows installer** (Inno Setup 7.1.1; once: download `innosetup-7.1.1-x64.exe` from jrsoftware.org, SHA-256
`8A5A6711C3766A6E5FB74F280BA0E3551E719CE94538D901FDBD1F8F9920B3F0`, signed by Pyrsys B.V., and install it per user
into `local\tools\innosetup-7.1.1`: `/VERYSILENT /CURRENTUSER /PORTABLE=1 /DIR=<repo>\local\tools\innosetup-7.1.1`):

```powershell
.\build.ps1 configure -Preset windows-release -BuildDir local\build\windows-release
.\build.ps1 build -Preset windows-release -BuildDir local\build\windows-release
.\packaging\windows\build-installer.ps1 -BuildDir local\build\windows-release   # -> local\package\windows\OpenA4-<v>-setup-x64.exe
```

`build-installer.ps1` finds `ISCC.exe` in `-Iscc`, `$env:OPENA4_ISCC`, `local\tools\innosetup-*` (of the main working
tree) or Program Files. The script `packaging/windows/openA4.iss` is UTF-8 with BOM (German texts); in its `[Code]`
section no line may start with `[` (ISCC reads it as a section tag), so wrap argument lists after the opening bracket.

The setup wizard imports the game data through `openA4-cli import --probe` / `--json-progress`
([installer.md](installer.md#the-windows-setup-wizard)). To test it without a GUI and without touching
`%APPDATA%`, install portable into a scratch folder with a made-up edition (the fixture that `ctest -R
cli.import-probe` writes to `<build>\src\cli\import-probe`):

```powershell
$fx = 'local\build\windows-release\src\cli\import-probe'   # floppy\, editions\, junk\
.\local\package\windows\OpenA4-<v>-setup-x64.exe /VERYSILENT /SUPPRESSMSGBOXES /CURRENTUSER /DIR=local\tmp\setup-test `
    /TASKS=portable /SOURCES="$fx\floppy" /EDITIONS="$fx\editions"   # exit 0, data in local\tmp\setup-test\userdata\data
# /SOURCES="$fx\junk" ends with exit code 13; the combined log lands next to the setup exe
```

The pages themselves are checked in Windows Sandbox (never on the owner's desktop): copy the setup into
`local\sandbox`, start `original\tools\sandbox\sandbox.ps1 start`, drive the wizard with a `run` script (UI Automation
and SendKeys inside the sandbox, sound muted) and end with `sandbox.ps1 stop`.

**Linux AppImage** (x86_64; `appimagetool` 1.9.1 and the type-2 runtime 20251108 are downloaded once into
`local/tools/appimage` and checked against the SHA-256 hashes in the script):

```bash
./build.sh configure linux-gcc-release && ./build.sh build linux-gcc-release
bash packaging/linux/build-appimage.sh local/build/linux-gcc-release local/package/linux   # -> OpenA4-<v>-x86_64.AppImage
```

The app icon lives in `assets/icon/` (issue #153): the owner's base artwork (1024 to 128), its pixel-look version (64, 48),
hand-placed pixel art (32, 16; `pixel_grids.py`; 24 is the 32 scaled down), the PNGs and
`openA4.ico` (256 as PNG, 128 to 16 as 32-bit BMP), all committed, so packaging needs no image tools. On Windows the
icon is a resource of `openA4.exe` and `openA4-cli.exe` (`openA4_add_program_icon` in `cmake/OpenA4Options.cmake`;
SDL's window class takes it from there), the installer uses `openA4.ico` for the setup and the shortcuts. On Linux
`cmake --install` adds the desktop entry and the hicolor PNGs (16 to 512) that the AppImage uses, and the game sets
the 128 PNG (embedded in `oa4::app::app_icon()`) as the window icon; macOS gets the same window icon (the build makes
no app bundle, so there is no `.icns`). After changing a source, rebuild the files with
`py -3 -I assets/icon/make_icons.py` (needs Pillow, e.g. in a venv) and commit them.

# Random maps: reference for modders

The random map generator (library `mapgen`, CLI `map generate`, editor dialog **File > Generate map ...**) builds a
complete editor map from a parameter set and a seed. Player guide: the wiki page "Generate a random map". Design and
step notes: [`../design/random-map-generator.md`](../design/random-map-generator.md). Deutsch:
[`random-maps.de.md`](random-maps.de.md).

The generator is a producer of editor documents: it emits editor commands (terrain, water, surfaces, building, sim
commands for tracks and stations), never raw map bytes. The result is a normal editor map (the 13 game files,
`OPENA4.JSON`, `THUMB.PNG`) with provenance `generated`, contains no original bytes and may be packaged and shared. It
passes `map validate` (game-rules strictness) with 0 errors; a generator run that would produce errors fails instead.

## Command line

```
openA4-cli map generate --out <folder> [--params <file|inline JSON>] [--seed N] [--slot 1..10] [--name NAME]
                        [--exe <_.EXE>] [--force]
                        [--drive-c <DOSBox drive C> [--replace-slot] [--backup] [--save-slot 1..10]]
```

| Option | Meaning |
|---|---|
| `--out <folder>` | Output folder (required). Refused if it exists, unless `--force`. |
| `--params` | A JSON file, or inline JSON when the value starts with `{`. Missing keys keep their defaults. |
| `--seed N` | Overrides `seed`. Without any seed one is drawn; the first output line is `seed N`. |
| `--slot`, `--name` | Override `slot` and `name`. |
| `--exe <_.EXE>` | The game's tables. **Needed for the transport network** (roads, stations): without them `opt_network` builds nothing and logs a warning. Without `--exe` everything else works. |
| `--drive-c <folder>` | Also copies the map into drive C: of a DOSBox install, slot `--slot` (`MAPnn`). An own map there is replaced only with `--replace-slot`; `--backup` saves the old slot first (`INFOGRAM\BACKUP\MAPnn-<stamp>`); `--save-slot N` also writes the scenario as `SAVnn` (start cash and date). A slot of the game's own maps is never replaced. |

Exit codes: 0 saved, 1 generation or saving failed, 2 usage or invalid parameters (the log names each field), 3 a file
cannot be read. `map dosbox <folder> --drive-c ... --slot N` and `map dosbox --list` do the export without generating.

Same seed, parameters and generator version give identical files on every platform (own PRNG, integer maths, no
unordered containers in the output path). Seeds are reproducible only within one release.

## Parameter file

```json
{
  "seed": "4242",
  "region": "river_valley",
  "water_share": 20,
  "hills": "gentle",
  "rivers": 3,
  "towns": 8,
  "town_size": "mixed",
  "opt_network": true
}
```

| Key | Type / values | Default |
|---|---|---|
| `version` | generator version; a different value than the build's is refused | current (7) |
| `seed` | unsigned 64-bit integer, as a decimal string or number; absent = drawn | drawn |
| `region` | `island`, `coast`, `inland`, `archipelago`, `river_valley` | `coast` |
| `extent` | used part of the 128 x 128 grid in percent, 50..100 | 100 |
| `water_share` | percent of cells under water, 0..70 (within about 3 points) | 25 |
| `hills` | `flat`, `gentle`, `medium`, `steep` | `medium` |
| `rivers` | 0..6 (no rivers with `water_share` 0) | 2 |
| `forest_share` | percent of the land, 0..40 (needs `opt_vegetation`) | 10 |
| `towns` | 2..16 | 6 |
| `town_size` | `small`, `mixed`, `large` | `mixed` |
| `city_size` | area of the main city: `small` (compact town, about 700 cells), `medium` (about 2-3k), `large` (about 4-5k, near the shipped maps); absent = `medium` | `medium` |
| `opt_towns` | towns or villages | true |
| `opt_vegetation` | forest and fields | true |
| `opt_network` | roads between the towns, one rail line with two stations, bus stops (needs `--exe` tables and at least 2 towns) | false |
| `difficulty` | `easy`, `normal`, `hard`: remake-only start cash 20 / 12.5 / 7.5 million units of 10 DM | `normal` |
| `slot` | scenario profile slot, 1..10 | 10 |
| `name` | at most 16 characters; empty = `RANDOM <seed>` | empty |

All three `opt_*` false = the **empty map** (terrain and water only). Unknown keys, wrong types, unknown enum names and
out-of-range values are refused with the field name (exit code 2): a typo never silently changes the map.

## What is stored

- `OPENA4.JSON`: `map.generator` holds the full parameter set (the seed as a decimal string) and the generator
  version, so the map can be regenerated; `map.remake_only` holds start cash and date from `difficulty` (DOSBox
  ignores them: use the `SAVnn` export). Provenance is `generated`.
- `THUMB.PNG`: 256 x 256 preview (1 cell = 2 x 2 pixels, heights and water, no game art). The validator, open and the
  state hash ignore it.
- Start camera of both windows: best town and second town; with no towns land near the middle (never water).

## Generator version

`kGeneratorVersion` (`src/mapgen/include/oa4/mapgen/params.hpp`) is 17. A change that alters the output of existing
parameters bumps it. History: 2 heightfield, water, rivers; 3 smoother hills and meandering rivers; 4 vegetation; 5
towns; 6 transport network; 7 scenario fields; 8 terrain character; 9 network across forest and water; 10 cities; 11 rail bridges and levelled slopes; 12 stations laid out first; 13 city plateau, street grid, city size (#449, #464); 14 no two bridge decks in one cell, hub fallback line (#459); 15 smooth hill ramps, lakes beside the valley river (#435); 16 narrow valley lakes, city plateau only where the city reaches, rail line checks (#460, #469, #466); 17 valley water at most 3 corners from the shore, so seeds that opened into lake-wide basins get river-wide channels (#460). The golden tests (`tests/mapgen`) pin the SHA-256 of generated files;
change them only on an intended output change.

## Limits

See the "Known limits" section of the design document: the network does not cross water, hills or forest (#430), towns
are smaller than the original's cities (#429), terrain and forest character differ from the shipped maps (#426). No vehicles, factories or material sites are generated.

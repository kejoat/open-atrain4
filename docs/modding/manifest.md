# The mod manifest (`mod.json`)

Every OpenA4 mod is a folder or a zip file with a `mod.json` at its root ([packages, the mods folder and the load
order](packages.md)). The file says what the mod is,
which game and API versions it works with, what it needs, and which files it brings. OpenA4 checks it when the mod
is found; a mod with an invalid manifest is not loaded.

Check your manifest at any time:

```
openA4-cli mod validate path/to/my_mod
openA4-cli mod validate path/to/my_mod.zip
```

Exit code 0 means valid, 1 means the package has errors (manifest or [package rules](packages.md), printed one per
line), 2 means the path does not exist. `openA4-cli mod check` runs this check and everything after it (rules, texts,
scripts, a test game; [mod-check.md](mod-check.md)).

The format is also published as a JSON Schema (2020-12): [`data/schema/mod.schema.json`](../../data/schema/mod.schema.json).
Point your editor at it for completion and live checks.

## Minimal example

```json
{
  "manifest": 1,
  "id": "cheaper_buses",
  "name": "Cheaper buses",
  "version": "1.0.0",
  "authors": ["Your Name"],
  "license": "CC-BY-4.0",
  "game": "^0.2.0"
}
```

## Fields

Unknown fields are errors, so typos are caught. Put your own tool data in keys that start with `x-`; they are ignored.

| Field | Required | Meaning |
|---|---|---|
| `manifest` | yes | Manifest format, the number `1`. A higher number gives "needs a newer OpenA4". |
| `id` | yes | 2 to 48 characters: `a-z`, `0-9`, `_`, starting with a letter. Reserved: `opena4`, `vanilla`, `core`, `game`, `mods`. Also the log module name `mods.<id>`. |
| `name` | yes | Display name, at most 48 characters. Plain text, or an object per language: `{"de": "...", "en": "..."}`. |
| `description` | no | Like `name`, up to 2000 characters per language. |
| `version` | yes | Semantic version `MAJOR.MINOR.PATCH`, optionally `-prerelease` (`1.2.0-beta.1`). Numbers without leading zeros, at most 9 digits; no `+build` part. |
| `authors` | yes | List of at least one name (1 to 64 characters). |
| `license` | yes | SPDX license expression, e.g. `MIT`, `CC-BY-4.0`, `MIT OR Apache-2.0`. |
| `homepage` | no | An `http://` or `https://` address. |
| `game` | yes | Version range of OpenA4 releases the mod works with (see below). |
| `api` | with scripts | Lua API version `"MAJOR.REVISION"`, e.g. `"1.0"`. Required when `contents.scripts` exists. |
| `editions` | no | Game editions the mod supports (`"de-cd"`, `"us-cd-ceo"`, ...); default `["any"]`. |
| `dependencies` | no | Mods that must be present (see below). |
| `conflicts` | no | Mods that must not be present, with the version range that conflicts: `{"old_mod": "*"}`. |
| `load_after`, `load_before` | no | Lists of mod ids; ordering hints for mods that edit the same things. No duplicates. |
| `contents` | no | The files the mod brings (see below). |
| `settings` | no | Options the player picks when starting a new game, at most 64 (see below). |
| `recommends_options` | no | Game options the mod works best with: `"tweak.<name>"` or `"fix.<name>"`. |
| `remake_only` | no | `true` if saves need data the original game files cannot hold. Default `false`. |
| `tags` | no | Any of `rules graphics sound texts maps scripts fixes cheats`, used by the mod browser. |

### Version ranges

Used in `game`, `dependencies` and `conflicts`. Spaces matter: comparators are separated by exactly one space.

| Range | Matches |
|---|---|
| `"*"` | every version |
| `"1.2.3"` or `"=1.2.3"` | exactly 1.2.3 |
| `"^1.2.3"` | 1.2.3 up to, not including, 2.0.0 (for `0.x`: `^0.2.3` stops before 0.3.0, `^0.0.3` is only 0.0.3) |
| `"~1.2.3"` | 1.2.3 up to, not including, 1.3.0 |
| `">=1.2.0 <2.0.0"` | all comparators (`>=`, `<=`, `>`, `<`, `=`) must hold |

Prerelease tags are ignored when a version is checked against a range (`1.3.0-beta` counts as 1.3.0).
`||`, `x` wildcards, `1.2` and ranges with prerelease tags are not supported.

### Dependencies

```json
"dependencies": {
  "base_lib": ">=1.2.0 <2.0.0",
  "extra_art": { "version": "^0.3.0", "optional": true }
}
```

The key is a mod id. A required dependency that is missing or has the wrong version stops the mod from loading.
An optional one only has to match when it is installed.

### Contents

All paths are relative to the mod's root: letters, digits, `_`, `.`, `/`, `-`, at most 200 characters, starting with a
letter, digit or `_`, no `..`, no backslashes.

```json
"contents": {
  "rules": ["rules/buses.json"],
  "texts": "texts.json",
  "assets": "assets",
  "maps": ["maps/lakeside"],
  "scripts": { "sim": "lua/sim.lua", "ui": "lua/ui.lua" }
}
```

### Settings

```json
"settings": [
  { "id": "amount", "type": "int", "default": 5, "min": 0, "max": 10, "name": { "en": "Amount" } },
  { "id": "enabled", "type": "bool", "default": true, "name": "Enabled" },
  { "id": "mode", "type": "choice", "default": "fast", "choices": ["fast", "slow"], "name": "Mode" }
]
```

`id`: `a-z`, `0-9`, `_`, at most 32 characters, unique within the mod. `type` is `bool`, `int` or `choice`. Beyond
what the JSON Schema can say, the validator also checks that `default` fits the type, `int` defaults lie between `min`
and `max`, `choice` settings list at least two distinct `choices` that include the default, and `min`/`max`/`choices`
appear only on the matching type.

### Rules beyond the schema

The validator also reports: a mod listing itself in `dependencies`, `conflicts`, `load_after` or `load_before`, and a
conflict with a mod that is also a required dependency.

## Error messages

Each error is one line: the file, the JSON pointer to the problem, the offending value and what is wrong.

```
mod.json /dependencies/foo: "1.x" is not a version range (use "*", "1.2.3", "^1.2.3", "~1.2.3" or comparators like ">=1.2.0 <2.0.0")
mod.json /id: "Sample" is not a valid mod id (2 to 48 characters: a-z, 0-9 and _, starting with a letter)
mod.json /game: required property is missing
mod.json /colour: 1 is an unknown property (custom keys must start with "x-"; check the spelling)
mod.json (document): invalid JSON, line 3, column 3: expected ':'
```

All problems are listed at once, not just the first. A JSON pointer such as `/settings/0/default` means "the
`default` of the first entry of `settings`". Duplicate keys in one object are an error, and the file must be valid
UTF-8 JSON without comments or trailing commas (a byte order mark is accepted).

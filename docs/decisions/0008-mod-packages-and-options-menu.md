# 0008: Mod packages and the extra options menu

- Date: 2026-12-04
- Status: accepted (owner); extends 0002

## Mod package format

How comparable projects do it: Factorio (zip or folder + `info.json`), OpenRCT2 (objects as zip `.parkobj` with
`object.json`, plugins as `.js`), OpenRA (mod folder or `.oramod` zip with a manifest), OpenXcom (folder with
`metadata.yml`), OpenTTD (`.tar` packages from its online catalogue). The common pattern is **one archive or folder
per mod with a small manifest**.

Decision: a mod is a **`.zip` file** (for players) **or a plain folder** (for mod authors while developing) in the
`mods/` folder, with **`mod.json`** at its root (id, name, version (semver), author, description, license, supported
editions, required game version, dependencies, conflicts, load-order hints, contents: rules, assets, texts, maps, Lua
scripts). A folder and a zip with the same id: the folder wins (development override), with a warning.

## Extra options menu

The owner's tweaks and later additions get their own entry in the original **System menu** (e.g. *Erweiterungen /
Extras*), opening a menu in the original style. After a fresh installation **all settings are off (= vanilla)**. New
options are added only after the base game is in a good state and on the owner's request.

# 0012: Menu language and where the game keeps player data

- Date: 2026-12-04
- Status: accepted (owner)

## Language

The remake's own menus (extras/options, mod browser, settings, installer, messages) exist in **German and English**.
Default: the language of the imported edition; switchable in the System menu. The original game texts always come from
the imported edition.

## Player data

Saves, settings, logs, crash reports and mods live in a **per-user folder**: Windows `%APPDATA%\OpenA4`, Linux
`~/.local/share/OpenA4` (XDG). Optional **portable mode** (everything next to the executable, e.g. for USB sticks or
testing), switched on by a marker file next to the executable.

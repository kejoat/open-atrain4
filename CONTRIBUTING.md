# Contributing

This is a personal project. Contributions are welcome, but issues and pull requests may go unanswered.

## No game data

Never submit files from the original game or anything extracted or derived from it (images, sprites, sounds, fonts,
maps, saves, EXE dumps, disassembly listings, text dumps). Small hex excerpts and offsets in documentation are fine.
Screenshots of the running game appear only on the website, with the credit "Screenshot: A IV Network$ (c) Artdink
1995".

## Mods are not contributions

Mods you write for OpenA4 (scripts and data in a mod package) are your own work and may use any licence: the Lua API
and the mod formats are an interface, not a part of OpenA4 you have to license under the AGPL (owner decision D8,
[docs/modding/README.md](docs/modding/README.md#licence-of-your-mod)). The CLA below applies only to changes to this
repository (the sample mods in `examples/mods` are released under CC0 as well).

## Contributor License Agreement (simple project CLA)

The project is released under the [AGPL-3.0-only](LICENSE) and also offered under commercial licenses
(see [COMMERCIAL.md](COMMERCIAL.md)). For that, every contribution requires your agreement to this CLA:

1. You keep the copyright of your contribution.
2. You grant the project owner a perpetual, worldwide, irrevocable, royalty-free license to use, modify, sublicense and
   relicense your contribution under any terms, including commercial licenses.
3. You confirm that you have the right to make the contribution (it is your own work, or you have permission, and it
   contains no game data or code under incompatible licenses).
4. Your contribution is offered to the public under the AGPL-3.0-only.

**How to agree:** put this line in the description of every pull request:

> I agree to the CLA in CONTRIBUTING.md

Pull requests without this line will not be merged. This is a simple CLA, not legal advice.

## Code formatting

Before pushing C++ changes run `scripts/check-format.sh` (use `--fix` to format, `--install-hook` for an opt-in pre-push hook); details in `docs/building.md`, section "Format check before you push".

# 0016: Project website with Astro Starlight on GitHub Pages

- Date: 2026-12-04
- Status: accepted (owner asked for the website; tool choice by Claude, owner informed)

## Context

The owner wants a public website built from this project's documentation: how the original game works behind the
scenes, tips and tricks, and a modding section with simple examples, in English and German with a language switch
(country icon), with an A4 Networks look. The repository is public, so GitHub Pages hosts it for free.

Candidates (checked 2026-12): Material for MkDocs is in maintenance mode (its team moved to Zensical, which is still
young and incompatible with many MkDocs plugins); Docusaurus and VitePress are fine but heavier or weaker on
multilingual docs; **Astro Starlight** is actively developed, has multilingual routing, fallback and a language
picker built in, allows custom CSS and component overrides, and Astro has an official GitHub Pages action.

## Decision

- **Astro Starlight** in the folder `website/` (own `package.json`; Node.js 24 LTS; `package-lock.json` committed for
  reproducible builds). Generated folders (`node_modules/`, `dist/`, `.astro/`) are git-ignored; the npm cache is
  redirected into `local/cache/npm` when building locally (project rule: nothing outside the repo folder).
- **Languages:** English (default, `/`) and German (`/de/`); every page exists in both languages. The built-in language
  picker is replaced by a small component with flag icons (own SVGs).
- **Content:** written in our own words from `original/README.md`, `docs/spec/` and `docs/spec/manual-rules.md`;
  the website explains, the specs stay the technical source (pages link to them on GitHub). Clean room (ADR 0009):
  facts, addresses and formulas yes, no decompiler output.
- **Game data on the website:** screenshots of the running game (DOSBox captures, cropped or scaled, each with the
  credit "Screenshot: A IV Network$ © Artdink 1995") are allowed (owner decision 2026-12-04). Extracted assets stay
  out: no sprites, pictures or portraits as separate files, fonts, logos, sounds, maps or text dumps (project rule 1).
- **Look:** the owner chose mockup B3 ("magazine wiki") on 2026-12-05: warm paper and one red accent, Fraunces / Source
  Serif 4 / Inter (SIL OFL, self-hosted), masthead with section tabs, EN/DE flag switch and light/dark toggle, article
  banner with title card, call-out boxes, own advisor portraits and own SVG diagrams. This replaces the first look that
  imitated the game's map screen (status bar, bevelled panels, Archivo, isometric town scenery).
- **Deployment:** a GitHub Actions workflow (`.github/workflows/pages.yml`) builds `website/` on pushes to `main` that
  touch it and deploys to GitHub Pages (`https://kejoat.github.io/open-atrain4/`). Pages must be enabled once in the
  repository settings (source: GitHub Actions).
- **Modding section:** the original (live trainer, save editor, EXE patches; examples step by step) now; the remake's
  mod system (ADR 0002/0008) is described as planned until it exists.

## Consequences

- One more toolchain (Node) for the website only; the C++ build is unaffected.
- Documentation changes that matter to players should update the website in the same session (project rule 5).

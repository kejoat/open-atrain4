# Website

The project website: <https://kejoat.github.io/open-atrain4/> (once GitHub Pages is enabled). It explains for players
how *A IV Network$* works behind the scenes, with tips, modding examples and the state of the remake, in **English**
(site root) and **German** (`/de/`). Built with [Astro Starlight](https://starlight.astro.build/); decision record:
[`docs/decisions/0016-project-website.md`](../docs/decisions/0016-project-website.md).

## Run it locally

Needs Node.js 24. Keep npm's cache inside the repository (`local/` is git-ignored):

```powershell
cd website
$env:npm_config_cache = "$PWD\..\local\cache\npm"
npm ci              # install the exact versions from package-lock.json
npm run dev         # live preview at http://localhost:4321/open-atrain4/
npm run check       # type check + every page exists in both languages
npm run build       # static site in dist/ (fails on broken internal links)
npm run preview     # serve dist/ locally
```

On Linux/macOS: `export npm_config_cache="$PWD/../local/cache/npm"`.

Deployment is automatic: `.github/workflows/pages.yml` builds and deploys on every push to `main` that touches
`website/`; pull requests are only built.

## Structure

| Path | What |
| --- | --- |
| `astro.config.mjs` | site URL and base path (`/open-atrain4`), languages, sidebar groups, component overrides, link validator |
| `src/content/docs/` | English pages (`.md`, or `.mdx` when a page uses components) |
| `src/content/docs/de/` | German pages: **same file names and folders** as the English ones |
| `src/components/LanguageSelect.astro` | replaces Starlight's language dropdown: flag buttons (own SVGs) to the same page in the other language |
| `src/components/Footer.astro` | Starlight's footer plus the license and "not affiliated / own copy needed" note |
| `src/components/Status.astro` | badge marking where a statement comes from: `verified`, `code`, `manual`, `hypothesis`, `planned` |
| `src/components/PaletteHours.astro`, `YearTimeline.astro`, `MapLayers.astro`, `TickHour.astro` | own SVG diagrams; texts follow the page language |
| `src/styles/a4.css` | the look: grey bevelled panels, red frames, cardboard tones, light and dark theme |
| `src/lib/paths.ts` | base-path helpers for links built in components |
| `public/` | favicon (own SVG) and the license of the bundled heading font |
| `scripts/check-i18n.mjs` | fails if a page exists in only one language |

## Adding a page

1. Write the English page, e.g. `src/content/docs/tips/new-page.md`, with front matter `title`, `description` and
   `sidebar.order`. Folders map to sidebar groups automatically.
2. Write the German page at the same path below `de/`: `src/content/docs/de/tips/new-page.md`.
3. Internal links are absolute **with the base path** and a trailing slash: `/open-atrain4/tips/new-page/` (English),
   `/open-atrain4/de/tips/new-page/` (German). Links into the repository use
   `https://github.com/kejoat/open-atrain4/blob/main/...`.
4. In `.mdx` pages, import components relative to the page, e.g.
   `import Status from '../../../components/Status.astro';` (one more `../` below `de/`), and keep a `<Status ... />`
   badge on the same line as its sentence (a badge alone on a line becomes its own block).
5. `npm run check` and `npm run build` must pass.

## Rules

- **No game data, ever:** no screenshots, pictures, sprites, fonts, logos, sounds, palette dumps or longer quotes from
  the game or its manuals. Diagrams are own SVG or CSS. The repository's guard (`scripts/ci/check_no_game_data.py`)
  checks every change.
- Write in our own words, for interested players. The technical specs in `docs/` stay the source of truth; link to them
  instead of copying details.
- Mark facts by source with `<Status>`: only what was checked in the running game is `verified`.
- Never mention where copies of the game come from; the public wording is "your own copy".
- When a finding changes, update the page in both languages in the same change.

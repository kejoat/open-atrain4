// Crops the running-game captures (local/captures/ui, git-ignored) into the guide pictures of the website:
// wide header banners (src/assets/banners/<page>.webp, shown by PageTitle.astro) and inline screenshots
// (src/assets/screenshots/<name>.webp, shown by Screenshot.astro). Only crops of whole screens of the running game
// (owner decision 2026-12-04, ADR 0016); stored at 1x, the site scales them with nearest-neighbour. Lossless WebP.
// Scene captures (local/captures/scenes) are addressed as ../scenes/<file> relative to the ui dir.
// Usage: node scripts/make-guide-pics.mjs [uiCaptureDir]   (default ../../local/captures/ui)
import { mkdir, stat } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import sharp from 'sharp';

const here = path.dirname(fileURLToPath(import.meta.url));
const ui = path.resolve(process.argv[2] ?? path.join(here, '../../local/captures/ui'));
const assets = path.join(here, '../src/assets');
const MAX_BYTES = 1024 * 1024; // the repository guard rejects files above 1 MB

const c = (left, top, width, height) => ({ left, top, width, height });

/** banners: page slug (guides/<slug>, start/<slug> or scenarios/index) -> capture + crop (about 2.9 : 1 like the banner box; keep the subject in the upper 70 %, the title card covers the rest) */
const BANNERS = {
	'guides/track': ['../scenes/track-rail-bridge-train-berlin.png', c(34, 200, 444, 153)],
	'guides/stations': ['../scenes/stations-london-busy-platforms.png', c(34, 40, 444, 153)],
	'guides/vehicles': ['panels/19_vehicle_2_follow.png', c(130, 170, 350, 121)],
	'guides/schedules': ['tools/05_zug_fahrplan.png', c(0, 16, 640, 221)],
	'guides/passengers-and-freight': ['panels/01_main_screen_night.png', c(30, 190, 450, 155)],
	'guides/super-projects': ['tools/15_projekt_hgv.png', c(0, 20, 480, 165)],
	'guides/city-growth': ['../scenes/growth-berlin-year01.png', c(34, 190, 444, 153)],
	'guides/subsidiaries': ['bottombar/09_filialen_kauf.png', c(0, 226, 640, 221)],
	'guides/stock-market': ['../scenes/boerse-a4-company-13week-chart.png', c(32, 96, 576, 199)],
	'guides/economy': ['bottombar/02_bericht.png', c(0, 0, 640, 221)],
	'guides/finances': ['bottombar/06_bank.png', c(0, 226, 640, 221)],
	'guides/land': ['system/10_spielinfo_gesamtplan.png', c(30, 100, 580, 200)],
	'guides/time': ['../scenes/night-map-berlin.png', c(34, 150, 444, 153)],
	'guides/tips': ['panels/19_vehicle_2_follow.png', c(30, 18, 450, 155)],
	'start/index': ['../scenes/stations-berlin-terminal.png', c(34, 120, 444, 153)],
	'start/controls': ['panels/02_main_screen_day.png', c(0, 258, 640, 222)],
	'scenarios/index': ['title/02_new_game_maplist.png', c(0, 0, 640, 220)],
};

/** inline screenshots: name -> capture + crop */
const SHOTS = {
	'g-track-project': ['panels/05_projekt_open.png', c(16, 232, 300, 215)],
	'g-station-minitalk': ['panels/08_station_minitalk_popup.png', c(128, 196, 258, 118)],
	'g-vehicle-panel': ['panels/19_vehicle_2_follow.png', c(484, 160, 152, 290)],
	'g-schedule-window': ['tools/05_zug_fahrplan.png', c(22, 22, 570, 318)],
	'g-station-info': ['tools/05_zug_fahrplan.png', c(328, 25, 262, 210)],
	'g-monorail-cost': ['tools/16_projekt_schwebebahn.png', c(16, 16, 272, 345)],
	'g-growth-window': ['bottombar/04_wachstum.png', c(32, 272, 560, 176)],
	'g-subsidiaries-table': ['bottombar/03_filialen.png', c(32, 84, 560, 196)],
	'g-report-window': ['bottombar/02_bericht.png', c(32, 16, 560, 432)],
	'g-bank-window': ['bottombar/06_bank.png', c(32, 272, 560, 176)],
	'g-land-panel': ['tools/26_bauen_grundstueck.png', c(16, 16, 300, 200)],
	'g-london-platforms': ['../scenes/stations-london-busy-platforms.png', c(32, 16, 448, 432)],
	'g-train-at-platform': ['../scenes/closeup-train-at-platform-london.png', c(32, 16, 608, 432)],
	'g-news-message': ['../scenes/news-message-netshell-berlin.png', c(0, 0, 640, 480)],
	'g-growth-berlin-year10': ['../scenes/wachstum-window-berlin-year10.png', c(32, 272, 560, 176)],
	'g-clock-bar': ['../scenes/clock-bar-speed-box.png', c(396, 0, 244, 16)],
	'g-stock-sell': ['bottombar/08_boerse_verk.png', c(32, 96, 576, 199)],
	'g-market-listing': ['bottombar/10_filialen_punkt.png', c(32, 84, 576, 372)],
	'g-main-day': ['panels/02_main_screen_day.png', c(0, 0, 640, 480)],
	'g-speed-window': ['system/07_spieltakt.png', c(240, 108, 240, 100)],
};

let failed = 0;
async function build(dir, name, [file, crop]) {
	const dest = path.join(assets, dir, `${name}.webp`);
	try {
		await mkdir(path.dirname(dest), { recursive: true });
		await sharp(path.join(ui, file)).extract(crop).webp({ lossless: true, effort: 6 }).toFile(dest);
		const { size } = await stat(dest);
		if (size > MAX_BYTES) throw new Error(`${size} bytes, above 1 MB`);
		console.log(`${dir}/${name}.webp  ${size}`);
	} catch (err) {
		failed++;
		console.error(`error: ${dest} from ${file}: ${err.message}`);
	}
}
for (const [slug, v] of Object.entries(BANNERS)) await build('banners', slug, v);
for (const [name, v] of Object.entries(SHOTS)) await build('screenshots', name, v);
process.exit(failed ? 1 : 0);

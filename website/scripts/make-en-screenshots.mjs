// English counterparts of the website's game screenshots (issue #23): the same crops as the German pictures
// (make-screenshots.mjs, make-guide-pics.mjs) cut from captures of the English edition (local/captures/en, git-ignored,
// 640 x 480 DOSBox captures). Written as <name>.en.webp next to the German files; the site picks them on English
// pages (Screenshot.astro, PageTitle.astro) and falls back to the German file when one is missing.
// Only crops of whole screens of the running game (owner decision 2026-12-04, ADR 0016); lossless WebP, each < 300 KB.
// Usage: node scripts/make-en-screenshots.mjs [captureDir]   (default ../../local/captures/en)
import { mkdir, stat } from 'node:fs/promises';
import { existsSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import sharp from 'sharp';

const here = path.dirname(fileURLToPath(import.meta.url));
const caps = path.resolve(process.argv[2] ?? path.join(here, '../../local/captures/en'));
const assets = path.join(here, '../src/assets');
const MAX_BYTES = 300 * 1024;
const c = (left, top, width, height) => ({ left, top, width, height });

/** banner page slug -> [capture, crop] (same crops as make-guide-pics.mjs) */
const BANNERS = {
	'guides/track': ['berlin-bridge', c(34, 200, 444, 153)],
	'guides/stations': ['lon-t6', c(34, 40, 444, 153)],
	'guides/vehicles': ['veh2', c(130, 170, 350, 121)],
	'guides/schedules': ['fahrplan', c(0, 16, 640, 221)],
	'guides/passengers-and-freight': ['night', c(30, 190, 450, 155)],
	'guides/super-projects': ['hgv', c(0, 20, 480, 165)],
	'guides/city-growth': ['berlin-growth', c(34, 190, 444, 153)],
	'guides/subsidiaries': ['filialen-kauf', c(0, 226, 640, 221)],
	'guides/stock-market': ['boerse-buy', c(32, 96, 576, 199)],
	'guides/economy': ['bericht', c(0, 0, 640, 221)],
	'guides/finances': ['bank', c(0, 226, 640, 221)],
	'guides/land': ['gesamtplan', c(30, 100, 580, 200)],
	'guides/time': ['night', c(34, 150, 444, 153)],
	'guides/tips': ['veh2', c(30, 18, 450, 155)],
	'start/index': ['berlin-terminal', c(34, 120, 444, 153)],
	'start/controls': ['main-day', c(0, 258, 640, 222)],
	'start/scenarios': ['title-maplist', c(0, 0, 640, 220)],
};

/** inline screenshots: name -> [capture, crop or null for the whole screen] */
const SHOTS = {
	'map-screen': ['berlin-terminal'],
	'map-message': ['msg'],
	'message-window': ['msg', c(218, 336, 376, 114)],
	'title-system': ['title-system'],
	'new-game': ['title-maplist', c(232, 0, 288, 268)],
	'stock-exchange': ['boerse-buy'],
	'cat-train-buy': ['zug-kauf'],
	'cat-rail-tool': ['rail'],
	'cat-road-tool': ['strasse'],
	'cat-station-tool': ['bahnhof'],
	'cat-vehicle-menu': ['zb-open'],
	'cat-subsidiaries': ['filialen-kauf'],
	'g-track-project': ['projekt-open', c(16, 232, 300, 215)],
	'g-station-minitalk': ['minitalk', c(128, 196, 258, 118)],
	'g-vehicle-panel': ['veh2', c(484, 160, 152, 290)],
	'g-schedule-window': ['fahrplan', c(22, 22, 570, 318)],
	'g-station-info': ['fahrplan', c(328, 25, 262, 210)],
	'g-monorail-cost': ['schwebe', c(16, 16, 272, 345)],
	'g-growth-window': ['wachstum', c(32, 272, 560, 176)],
	'g-subsidiaries-table': ['filialen', c(32, 84, 560, 196)],
	'g-report-window': ['bericht', c(32, 16, 560, 432)],
	'g-bank-window': ['bank', c(32, 272, 560, 176)],
	'g-land-panel': ['grundstueck', c(16, 16, 300, 200)],
	'g-london-platforms': ['lon-t6', c(32, 16, 448, 432)],
	'g-train-at-platform': ['lon-close', c(32, 16, 608, 432)],
	'g-news-message': ['news'],
	'g-growth-berlin-year10': ['wachstum-london', c(32, 272, 560, 176)],
	'g-clock-bar': ['main-day', c(396, 0, 244, 16)],
	'g-stock-sell': ['boerse-verk', c(32, 96, 576, 199)],
	'g-market-listing': ['filialen-punkt', c(32, 84, 576, 372)],
	'g-main-day': ['main-day'],
	'g-speed-window': ['spieltakt', c(240, 108, 240, 100)],
};

let failed = 0;
async function build(dir, name, [cap, crop]) {
	const src = path.join(caps, `${cap}.png`);
	if (!existsSync(src)) {
		console.warn(`skipped ${dir}/${name}: no capture ${cap}.png (the German picture stays)`);
		return;
	}
	const dest = path.join(assets, dir, `${name}.en.webp`);
	try {
		await mkdir(path.dirname(dest), { recursive: true });
		let img = sharp(src);
		if (crop) img = img.extract(crop);
		await img.webp({ lossless: true, effort: 6 }).toFile(dest);
		const { size } = await stat(dest);
		if (size > MAX_BYTES) throw new Error(`${size} bytes, above 300 KB`);
		console.log(`${dir}/${name}.en.webp  ${size}`);
	} catch (err) {
		failed++;
		console.error(`error: ${dest} from ${cap}: ${err.message}`);
	}
}
for (const [slug, v] of Object.entries(BANNERS)) await build('banners', slug, v);
for (const [name, v] of Object.entries(SHOTS)) await build('screenshots', name, v);
process.exit(failed ? 1 : 0);

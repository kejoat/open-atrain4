// Turns raw DOSBox captures of the running game (640 x 480, git-ignored in original/capture/) into the small
// lossless WebP screenshots the website shows (owner decision 2026-12-04, ADR 0016). Only whole screens or
// crops of whole screen regions; every use on the site carries the credit "Screenshot: A IV Network$ © Artdink 1995".
// The site scales them up with nearest-neighbour (`image-rendering: pixelated`), so they are stored at 1x.
// Usage: node scripts/make-screenshots.mjs [captureDir]
//        node scripts/make-screenshots.mjs --ui <uiCaptureDir>   (only the catalogue shots, from local/captures/ui)
import { mkdir, stat } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import sharp from 'sharp';

const here = path.dirname(fileURLToPath(import.meta.url));
const uiIdx = process.argv.indexOf('--ui');
const uiDir = uiIdx > 0 ? path.resolve(process.argv[uiIdx + 1]) : null;
const captures = path.resolve((uiIdx > 0 ? null : process.argv[2]) ?? path.join(here, '../../original/capture'));
const out = path.join(here, '../src/assets/screenshots');
const MAX_BYTES = 1024 * 1024; // the repository guard rejects files above 1 MB

/** name -> capture file and optional crop { left, top, width, height } in 640 x 480 pixels */
const SHOTS = {
	'map-screen': { file: 'image0024-raw.png' },
	'map-message': { file: 'image0028-raw.png' },
	'message-window': { file: 'image0028-raw.png', crop: { left: 218, top: 336, width: 376, height: 114 } },
	'title-system': { file: 'image0014-raw.png' },
	'new-game': { file: 'image0016-raw.png', crop: { left: 232, top: 0, width: 288, height: 268 } },
	'stock-exchange': { file: 'image0026-raw.png' },
	// catalogue pages: windows of the running game in context (whole screens), from the UI capture set
	'cat-train-buy': { ui: 'tools/03_zug_kauf.png' },
	'cat-rail-tool': { ui: 'tools/01_schienenbau_hover.png' },
	'cat-road-tool': { ui: 'tools/06_strassenbau.png' },
	'cat-station-tool': { ui: 'tools/04_bahnhof.png' },
	'cat-vehicle-menu': { ui: 'panels/03_zuege_busse_open.png' },
	'cat-subsidiaries': { ui: 'bottombar/09_filialen_kauf.png' },
};

await mkdir(out, { recursive: true });
let failed = 0;
for (const [name, { file, ui, crop }] of Object.entries(SHOTS)) {
	if (Boolean(ui) !== Boolean(uiDir)) continue; // --ui builds only the catalogue shots, the default run the others
	const src = ui ? path.join(uiDir, ui) : path.join(captures, file);
	try {
		let img = sharp(src);
		if (crop) img = img.extract(crop);
		const dest = path.join(out, `${name}.webp`);
		await img.webp({ lossless: true, effort: 6 }).toFile(dest);
		const { size } = await stat(dest);
		if (size > MAX_BYTES) throw new Error(`${dest} is ${size} bytes, above 1 MB`);
		console.log(`${name}.webp  ${size} bytes  (${file ?? ui}${crop ? ' cropped' : ''})`);
	} catch (err) {
		failed++;
		console.error(`error: ${name} from ${src}: ${err.message}`);
	}
}
process.exit(failed ? 1 : 0);

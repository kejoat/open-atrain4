// Pictures of the scenario pages (issue #170) from whole-map renders of the remake on your own game data:
//   openA4-cli map render <MAPnn folder> --exe <_.EXE> --full --out <captureDir>/<slug>-full.png
// (the remake's BESSERE BILDER export: every cell at 1:1, daylight, the state the map starts with). The renders stay
// git-ignored (default local/captures/scenarios); this script writes
//   src/assets/screenshots/scen-<slug>-map.webp       the whole map, black margin trimmed, 1600 px wide (lossy)
//   src/assets/screenshots/scen-<slug>-<name>.webp    small 1x crops around a map cell (lossless)
//   src/assets/banners/scenarios/<slug>.webp          the page banner (2.9 : 1 crop, lossless)
// Usage: node scripts/make-scenario-pics.mjs [captureDir]
import { mkdir, stat } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import sharp from 'sharp';

const here = path.dirname(fileURLToPath(import.meta.url));
const captures = path.resolve(process.argv[2] ?? path.join(here, '../../local/captures/scenarios'));
const assets = path.join(here, '../src/assets');
const MAX_BYTES = 1024 * 1024; // the repository guard rejects files above 1 MB
const MAP_WIDTH = 1600;

/** Pixel centre of map cell (x, y) on its ground level in the full render (render/full_map.cpp: cell (x, y) is drawn
 *  at X = x * 32 + (y & 1) * 16 + 32, Y = y * 8 + 192; 16 px per level). */
const cellPixel = (x, y, level = 3) => [x * 32 + (y & 1) * 16 + 48, y * 8 + 200 - 16 * level];

/** per map: banner centre cell, and the inline crops: name -> [x, y, level, width, height] */
const MAPS = {
	berlin: { banner: [64, 60], crops: { station: [90, 88, 3, 384, 224], portal: [0, 80, 3, 384, 224] } },
	goteborg: { banner: [40, 60], crops: { station: [11, 100, 3, 384, 224], portal: [0, 72, 3, 384, 224] } },
	seattle: { banner: [30, 80], crops: { station: [19, 77, 3, 384, 224], portal: [0, 62, 3, 384, 224] } },
	barcelona: { banner: [70, 60], crops: { station: [106, 61, 3, 384, 224], portal: [127, 17, 3, 384, 224] } },
	vienna: { banner: [95, 40], crops: { station: [86, 59, 3, 384, 224], portal: [0, 36, 6, 384, 224] } },
	moscow: { banner: [66, 57], crops: { station: [19, 68, 3, 384, 224], portal: [0, 102, 3, 384, 224] } },
	paris: { banner: [53, 66], crops: { station: [25, 32, 3, 384, 224], portal: [13, 14, 3, 384, 224] } },
	london: { banner: [62, 60], crops: { station: [69, 82, 3, 384, 224], portal: [0, 22, 3, 384, 224] } },
	'cayman-islands': { banner: [100, 45], crops: { coast: [16, 12, 2, 384, 224] } },
	washington: { banner: [67, 39], crops: { station: [77, 9, 3, 384, 224], portal: [0, 34, 3, 384, 224] } },
	como: { banner: [92, 82], crops: { station: [91, 49, 3, 384, 224], portal: [126, 53, 4, 384, 224] } },
	vancouver: { banner: [70, 61], crops: { station: [112, 70, 5, 384, 224], portal: [0, 92, 5, 384, 224] } },
};

/** A crop of `size` around pixel `centre`, kept inside the picture. */
function box([cx, cy], [w, h], meta) {
	const left = Math.max(0, Math.min(meta.width - w, Math.round(cx - w / 2)));
	const top = Math.max(0, Math.min(meta.height - h, Math.round(cy - h / 2)));
	return { left, top, width: w, height: h };
}

async function write(img, out, lossless) {
	await mkdir(path.dirname(out), { recursive: true });
	await img.webp(lossless ? { lossless: true, effort: 6 } : { quality: 82, effort: 6 }).toFile(out);
	const { size } = await stat(out);
	if (size > MAX_BYTES) throw new Error(`${out}: ${size} bytes, above the 1 MB limit`);
	console.log(`${path.relative(assets, out)}  ${Math.round(size / 1024)} KB`);
}

for (const [slug, spec] of Object.entries(MAPS)) {
	const src = path.join(captures, `${slug}-full.png`);
	const meta = await sharp(src).metadata();
	const shots = path.join(assets, 'screenshots');
	// trim the black margin around the map (pixels the original never draws)
	await write(
		sharp(src).flatten({ background: '#000' }).trim({ background: '#000', threshold: 8 }).resize({ width: MAP_WIDTH }),
		path.join(shots, `scen-${slug}-map.webp`),
		false,
	);
	await write(
		sharp(src).extract(box(cellPixel(...spec.banner), [640, 221], meta)),
		path.join(assets, 'banners', 'scenarios', `${slug}.webp`),
		true,
	);
	for (const [name, [x, y, level, w, h]] of Object.entries(spec.crops)) {
		await write(sharp(src).extract(box(cellPixel(x, y, level), [w, h], meta)), path.join(shots, `scen-${slug}-${name}.webp`), true);
	}
}

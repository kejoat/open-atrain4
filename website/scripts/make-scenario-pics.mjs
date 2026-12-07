// Pictures of the scenario pages (issues #170, #207) from whole-map renders of the remake on your own game data. The
// renders stay git-ignored (default local/captures/scenarios). Two sets:
//   <slug>-start.png  the in-game picture export (BESSERE BILDER, #125) of the map at the start of the game: the same
//                     render_full_map and original art at 1x, in the midday colours of the start date (PLT1.COL bank 3;
//                     the game itself starts at 0:00 in the night colours, too dark for the wiki). `--render` makes them.
//   <slug>-full.png   the same render in daylight (bank 3), the source of the banner and the inline crops:
//                     openA4-cli map render <MAPnn folder> --exe <_.EXE> --full --out <captureDir>/<slug>-full.png
// This script writes
//   src/assets/scenario-maps/<slug>.webp           preview of the whole start map (lossy, <= 150 KB, MapLightbox.astro)
//   src/assets/scenario-maps/<slug>-full-<n>.webp  the whole start map at 1:1 in vertical strips (lossy, each below the
//                                                  guard's 1 MB; the lightbox loads them only when it opens)
//   src/assets/banners/scenarios/<slug>.webp       the page banner (2.9 : 1 crop of the daylight render, lossless)
//   src/assets/screenshots/scen-<slug>-<name>.webp small 1x crops around a map cell (daylight, lossless)
// Usage: node scripts/make-scenario-pics.mjs [captureDir] [--render <openA4-cli> --data <imported data dir>]
//   --render first writes every <slug>-start.png: `save newgame` of the map into a temporary folder (the state the
//   session starts with), then `map render --full` with that palette. --data is the remake's imported data
//   folder (the one holding import.json, e.g. %APPDATA%\OpenA4\data); the primary edition supplies _.EXE and the art.
import { execFileSync } from 'node:child_process';
import { mkdir, mkdtemp, readFile, readdir, rm, stat, unlink } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import { parseArgs } from 'node:util';
import sharp from 'sharp';

const here = path.dirname(fileURLToPath(import.meta.url));
const { values: opts, positionals } = parseArgs({
	allowPositionals: true,
	options: { render: { type: 'string' }, data: { type: 'string' } },
});
const captures = path.resolve(positionals[0] ?? path.join(here, '../../local/captures/scenarios'));
const assets = path.join(here, '../src/assets');
const MAX_BYTES = 1024 * 1024; // the repository guard rejects files above 1 MB
const STRIP_BYTES = 900 * 1024; // margin below the guard for the full-size strips
const PREVIEW_WIDTH = 1400;
const PREVIEW_BYTES = 150 * 1024;
const FULL_QUALITIES = [80, 75, 70, 65, 60]; // tried in turn until the whole map fits FULL_BYTES
const FULL_BYTES = 1536 * 1024; // the full map in all its strips: what the lightbox downloads
// Every map starts on 1 April (render/map_palette.cpp: season 0, PLT1.COL); bank 3 is its daylight (midday) bank.
// The start hour 0:00 would be bank 7, the night colours.
const START_PALETTE = { file: 'PLT1.COL', bank: 3 };

/** Pixel centre of map cell (x, y) on its ground level in the full render (render/full_map.cpp: cell (x, y) is drawn
 *  at X = x * 32 + (y & 1) * 16 + 32, Y = y * 8 + 192; 16 px per level). */
const cellPixel = (x, y, level = 3) => [x * 32 + (y & 1) * 16 + 48, y * 8 + 200 - 16 * level];

/** per map: the edition and folder of the imported data (`--render`), banner centre cell, and the inline crops:
 *  name -> [x, y, level, width, height]. Como and Vancouver exist only on the English floppy release. */
const MAPS = {
	berlin: { map: ['de-cd', 'MAP01'], banner: [64, 60], crops: { station: [90, 88, 3, 384, 224], portal: [0, 80, 3, 384, 224] } },
	goteborg: { map: ['de-cd', 'MAP02'], banner: [40, 60], crops: { station: [11, 100, 3, 384, 224], portal: [0, 72, 3, 384, 224] } },
	seattle: { map: ['de-cd', 'MAP03'], banner: [30, 80], crops: { station: [19, 77, 3, 384, 224], portal: [0, 62, 3, 384, 224] } },
	barcelona: { map: ['de-cd', 'MAP04'], banner: [70, 60], crops: { station: [106, 61, 3, 384, 224], portal: [127, 17, 3, 384, 224] } },
	vienna: { map: ['de-cd', 'MAP05'], banner: [95, 40], crops: { station: [86, 59, 3, 384, 224], portal: [0, 36, 6, 384, 224] } },
	moscow: { map: ['de-cd', 'MAP06'], banner: [66, 57], crops: { station: [19, 68, 3, 384, 224], portal: [0, 102, 3, 384, 224] } },
	paris: { map: ['de-cd', 'MAP07'], banner: [53, 66], crops: { station: [25, 32, 3, 384, 224], portal: [13, 14, 3, 384, 224] } },
	london: { map: ['de-cd', 'MAP08'], banner: [62, 60], crops: { station: [69, 82, 3, 384, 224], portal: [0, 22, 3, 384, 224] } },
	'cayman-islands': { map: ['de-cd', 'MAP09'], banner: [100, 45], crops: { coast: [16, 12, 2, 384, 224] } },
	washington: { map: ['de-cd', 'MAP10'], banner: [67, 39], crops: { station: [77, 9, 3, 384, 224], portal: [0, 34, 3, 384, 224] } },
	como: { map: ['en-floppy-a', 'MAP01'], banner: [92, 82], crops: { station: [91, 49, 3, 384, 224], portal: [126, 53, 4, 384, 224] } },
	vancouver: { map: ['en-floppy-a', 'MAP04'], banner: [70, 61], crops: { station: [112, 70, 5, 384, 224], portal: [0, 92, 5, 384, 224] } },
};

/** A crop of `size` around pixel `centre`, kept inside the picture. */
function box([cx, cy], [w, h], meta) {
	const left = Math.max(0, Math.min(meta.width - w, Math.round(cx - w / 2)));
	const top = Math.max(0, Math.min(meta.height - h, Math.round(cy - h / 2)));
	return { left, top, width: w, height: h };
}

async function writeLossless(img, out) {
	await mkdir(path.dirname(out), { recursive: true });
	await img.webp({ lossless: true, effort: 6 }).toFile(out);
	const { size } = await stat(out);
	if (size > MAX_BYTES) throw new Error(`${out}: ${size} bytes, above the 1 MB limit`);
	console.log(`${path.relative(assets, out)}  ${Math.round(size / 1024)} KB`);
}

/** Folder of an edition's game files: the one holding _.EXE (the CD keeps them in HD/, a floppy release at the top). */
async function gameFolder(files) {
	for (const dir of [files, path.join(files, 'HD')]) {
		if ((await readdir(dir)).includes('_.EXE')) return dir;
	}
	throw new Error(`${files}: no _.EXE in it or in HD/`);
}

/** `--render`: the start-of-game export picture of every map, as the game's BESSERE BILDER button writes it. */
async function renderStartPictures(cli, dataDir) {
	const imported = JSON.parse(await readFile(path.join(dataDir, 'import.json'), 'utf8'));
	const files = (id) => {
		const ed = imported.editions.find((e) => e.id === id);
		if (!ed) throw new Error(`${dataDir}: edition ${id} is not imported`);
		return path.join(dataDir, ed.path, 'files');
	};
	const game = await gameFolder(files(imported.primary)); // the session draws every map with the primary's art
	const scratch = path.join(here, '../../local/tmp'); // temporary files stay in the repository's ignored local/
	await mkdir(scratch, { recursive: true });
	const tmp = await mkdtemp(path.join(scratch, 'scenario-start-'));
	await mkdir(captures, { recursive: true });
	try {
		for (const [slug, { map: [edition, folder] }] of Object.entries(MAPS)) {
			const started = path.join(tmp, slug);
			const run = (...args) => execFileSync(cli, ['--log-level', 'warn', ...args], { stdio: ['ignore', 'pipe', 'inherit'] });
			run('save', 'newgame', path.join(files(edition), folder), '--out', started);
			const out = run('map', 'render', started, '--exe', path.join(game, '_.EXE'), '--full', '--palette',
				path.join(game, START_PALETTE.file), '--bank', String(START_PALETTE.bank), '--out', path.join(captures, `${slug}-start.png`));
			process.stdout.write(`${slug}: ${out}`);
		}
	} finally {
		await rm(tmp, { recursive: true, force: true });
	}
}

/** Lossy WebP of `img` at the highest quality from `start` down that fits `limit` bytes. */
async function fitWebp(img, start, limit, what) {
	for (let q = start; q >= 50; q -= 5) {
		const buf = await img.clone().webp({ quality: q, effort: 6 }).toBuffer();
		if (buf.length <= limit) return buf;
	}
	throw new Error(`${what}: no quality from ${start} down to 50 fits ${limit} bytes`);
}

async function save(buf, out) {
	await mkdir(path.dirname(out), { recursive: true });
	await sharp(buf).toFile(out);
	console.log(`${path.relative(assets, out)}  ${Math.round(buf.length / 1024)} KB`);
}

/** Preview plus 1:1 strips of the start picture (black margin trimmed: pixels the original never draws). */
async function writeStartMap(slug) {
	const { data, info } = await sharp(path.join(captures, `${slug}-start.png`))
		.flatten({ background: '#000' })
		.trim({ background: '#000', threshold: 8 })
		.raw()
		.toBuffer({ resolveWithObject: true });
	const raw = { raw: { width: info.width, height: info.height, channels: info.channels } };
	const dir = path.join(assets, 'scenario-maps');
	await save(await fitWebp(sharp(data, raw).resize({ width: PREVIEW_WIDTH }), 75, PREVIEW_BYTES, `${slug} preview`), path.join(dir, `${slug}.webp`));
	// The highest quality whose whole map fits FULL_BYTES, in the fewest strips that each stay below the guard (strip
	// edges on 16 px, the WebP block size).
	for (const quality of FULL_QUALITIES) {
		for (let n = 1; n <= 6; n++) {
			const step = Math.ceil(info.width / n / 16) * 16;
			const strips = [];
			for (let left = 0; left < info.width; left += step) {
				const width = Math.min(step, info.width - left);
				strips.push(await sharp(data, raw).extract({ left, top: 0, width, height: info.height }).webp({ quality, effort: 6 }).toBuffer());
			}
			if (!strips.every((s) => s.length <= STRIP_BYTES)) continue;
			if (strips.reduce((sum, s) => sum + s.length, 0) > FULL_BYTES) break; // more strips will not be smaller
			for (const old of (await readdir(dir)).filter((f) => f.startsWith(`${slug}-full-`))) await unlink(path.join(dir, old));
			for (const [i, s] of strips.entries()) await save(s, path.join(dir, `${slug}-full-${i + 1}.webp`));
			console.log(`${slug}: full map at quality ${quality}`);
			return;
		}
	}
	throw new Error(`${slug}: the full map does not fit ${FULL_BYTES} bytes at quality ${FULL_QUALITIES.at(-1)}`);
}

if (opts.render) {
	if (!opts.data) throw new Error('--render needs --data <imported data dir> (the folder with import.json)');
	await renderStartPictures(path.resolve(opts.render), path.resolve(opts.data));
}

for (const [slug, spec] of Object.entries(MAPS)) {
	await writeStartMap(slug);
	const src = path.join(captures, `${slug}-full.png`);
	const meta = await sharp(src).metadata();
	const shots = path.join(assets, 'screenshots');
	await writeLossless(sharp(src).extract(box(cellPixel(...spec.banner), [640, 221], meta)), path.join(assets, 'banners', 'scenarios', `${slug}.webp`));
	for (const [name, [x, y, level, w, h]] of Object.entries(spec.crops)) {
		await writeLossless(sharp(src).extract(box(cellPixel(x, y, level), [w, h], meta)), path.join(shots, `scen-${slug}-${name}.webp`));
	}
}

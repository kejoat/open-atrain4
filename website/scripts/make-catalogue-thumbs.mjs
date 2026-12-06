// Finds a small window (THUMB x THUMB pixels of the 1x picture) per catalogue picture for the row thumbnails of the
// catalogue lists: the selected (green) variant of a building tool, else a fixed spot below the window title.
// Offsets only (no image data) go to src/data/catalogue-thumbs.json, in 1x pixels. Run after make-catalogue-pics.mjs.
// Usage: node scripts/make-catalogue-thumbs.mjs
import { readdir, writeFile } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import sharp from 'sharp';

const here = path.dirname(fileURLToPath(import.meta.url));
const dir = path.join(here, '../src/assets/catalogue');
const out = path.join(here, '../src/data/catalogue-thumbs.json');
const THUMB = 36; // must match --th in the list CSS
const GREEN = [65, 130, 81]; // frame of the selected variant in the building tools
const TITLE_H = 13; // title box of the tool windows at 1x

const result = {};
for (const file of (await readdir(dir)).filter((f) => f.endsWith('.webp')).sort()) {
	const stem = file.slice(0, -5);
	const { data, info } = await sharp(path.join(dir, file)).raw().toBuffer({ resolveWithObject: true });
	const w = info.width / 2; // the files hold the 1x picture doubled
	const h = info.height / 2;
	const px = (x, y) => { const i = (y * 2 * info.width + x * 2) * info.channels; return [data[i], data[i + 1], data[i + 2]]; };
	const isGreen = (x, y) => { const p = px(x, y); return p[0] === GREEN[0] && p[1] === GREEN[1] && p[2] === GREEN[2]; };
	const clamp = (v, max) => Math.max(0, Math.min(Math.round(max - THUMB), Math.round(v)));
	let x;
	let y;
	if (/^(buildings|projects)-/.test(stem)) {
		// longest run of rows with a green frame = the selected variant
		const rows = [];
		for (let r = 0; r < h; r++) { let n = 0; for (let c = 0; c < w; c++) if (isGreen(c, r)) n++; rows.push(n >= 6); }
		let best = null;
		for (let r = 0, s = null; r <= h; r++) {
			if (rows[r] && s === null) s = r;
			if (!rows[r] && s !== null) { if (!best || r - s > best[1] - best[0]) best = [s, r]; s = null; }
		}
		if (best) {
			let min = w; let max = 0;
			for (let r = best[0]; r < best[1]; r++) for (let c = 0; c < w; c++) if (isGreen(c, r)) { min = Math.min(min, c); max = Math.max(max, c); }
			x = (min + max) / 2 - THUMB / 2;
			y = best[1] - best[0] <= 40 ? best[0] : (best[0] + best[1]) / 2 - THUMB / 2;
		} else { x = w / 2 - THUMB / 2; y = Math.min(h / 2, 40) - THUMB / 2; }
	} else if (/^projects-0[89]/.test(stem)) {
		x = w / 2 - THUMB / 2; y = h / 2 - THUMB / 4; // route map of the Super Projects, below the title bars
	} else if (/^(stations|track)-/.test(stem)) {
		// each capture shows every variant of the tool; the green ground marks the selected one
		let n = 0; let sy = 0; let top = h; let bot = 0;
		for (let r = TITLE_H; r < h; r++) for (let c = 0; c < w; c++) if (isGreen(c, r)) { n++; sy += r; top = Math.min(top, r); bot = Math.max(bot, r); }
		x = (w - THUMB) / 2;
		if (!n) y = TITLE_H + 1;
		else if (stem.startsWith('stations-')) y = sy / n < (h + TITLE_H) / 2 ? TITLE_H + 1 : (h + TITLE_H) / 2 + 1; // small (upper) or large (lower) half
		else y = (top + bot) / 2 - THUMB / 2; // track: centre on the green row
	} else if (/^projects-0[1-4]/.test(stem)) {
		x = (w - THUMB) / 2; y = TITLE_H + 1;
	} else { x = 2; y = 2; } // vehicles: the front view sits in the top left of the panel
	result[stem] = [clamp(x, w), clamp(y, h)];
}
await writeFile(out, JSON.stringify(result, null, '\t') + '\n');
console.log(`${Object.keys(result).length} thumbnails -> ${path.relative(process.cwd(), out)}`);

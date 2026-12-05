// Crops the framed PICTURE PANEL of each game window out of the catalogue captures (local/captures/catalog/, git-ignored,
// 640 x 480 DOSBox screenshots of the running game) for the catalogue pages. Screenshot crops only, never bare sprites:
// the window's own grey frames stay in the picture. Stored lossless WebP, scaled by a whole factor (nearest neighbour).
// Credit on every page: "Screenshot: A IV Network$ © Artdink 1995". Only the first picture of each catalogue entry is made.
// Usage: node scripts/make-catalogue-pics.mjs [captureDir]
import { mkdir, readdir, readFile, stat } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import sharp from 'sharp';

const here = path.dirname(fileURLToPath(import.meta.url));
const caps = path.resolve(process.argv[2] ?? path.join(here, '../../local/captures/catalog'));
const docs = path.join(here, '../src/content/docs/catalogue');
const out = path.join(here, '../src/assets/catalogue');
const MAX_BYTES = 1024 * 1024;

// colours of the tool panels (x = 26 is inside the picture column)
const TITLE = [255, 243, 247];
const GREEN = [65, 130, 81];
const PANEL = [210, 210, 210];
const same = (a, b) => a[0] === b[0] && a[1] === b[1] && a[2] === b[2];

// which title box of the panel belongs to the item (panels list 1 to 3 items one under the other)
const GROUP = { stadion: 1, aquarium: 2, pension: 1, motel: 2, restaurant: 1, skiort: 1, jachthafen: 2, wald: 1, kirch_schul: 2,
	messehalle: 1, haeuser: 1, villen: 2 };

async function panelBox(file, group) {
	const { data, info } = await sharp(file).raw().toBuffer({ resolveWithObject: true });
	const px = (x, y) => { const i = (y * info.width + x) * info.channels; return [data[i], data[i + 1], data[i + 2]]; };
	// the build / remove box: the last run of 15 rows that is green at both panel edges
	let runTop = -1, bauen = -1;
	for (let y = 17; y < 400 ; y++) {
		if (same(px(26, y), GREEN) && same(px(116, y), GREEN)) { if (runTop < 0) runTop = y; }
		else { if (runTop >= 0 && y - runTop >= 15) bauen = runTop; runTop = -1; } // the last such run: office pictures have a green tab above
	}
	// title boxes above the build box (the price box below it has the same colour)
	const titles = [];
	for (let y = 17; y < bauen; y++) if (same(px(26, y), TITLE) && !same(px(26, y - 1), TITLE)) titles.push(y);
	const top = titles[group] - 1;
	let end = group + 1 < titles.length ? titles[group + 1] - 3 : bauen - 1;
	while (group + 1 >= titles.length && same(px(26, end), PANEL)) end--; // trim the empty panel strip above the box
	return { left: 22, top, width: 98, height: end - top + 2 };
}

/** crop box (640 x 480 pixels) per capture */
async function boxFor(kind, name, file) {
	if (kind === 'trains') return { left: 280, top: 256, width: 256, height: 40 };
	if (kind === 'buses') return { left: 24, top: 256, width: 208, height: 40 };
	if (kind === 'land') return { left: 18, top: 24, width: 106, height: 104 };
	if (name.includes('superprojekt')) return { left: 23, top: 25, width: 258, height: 168 };
	const item = name.replace(/^\d+_/, '').replace(/_\d+$/, '').replace(/_(mittel|hoch|gross)$/, '');
	return panelBox(file, GROUP[item] ?? 0);
}

const used = new Set();
for (const f of await readdir(docs)) {
	if (!f.endsWith('.mdx')) continue;
	for (const m of (await readFile(path.join(docs, f), 'utf8')).matchAll(/pics=\{\["([^"]+)"/g)) used.add(m[1]);
}

await mkdir(out, { recursive: true });
let failed = 0;
for (const stem of [...used].sort()) {
	const [kind, ...rest] = stem.split('-');
	const name = rest.join('-');
	const dir = { trains: 'trains', buses: 'buses', land: 'land', projects: 'projects', stations: 'stations', track: 'track', buildings: 'buildings' }[kind];
	const file = path.join(caps, dir, `${name}.png`);
	try {
		const box = await boxFor(kind, name, file);
		const scale = box.height <= 130 ? 2 : 1;
		let img = sharp(file).extract(box);
		if (scale > 1) img = img.resize(box.width * scale, box.height * scale, { kernel: 'nearest' });
		const dest = path.join(out, `${stem}.webp`);
		await img.webp({ lossless: true, effort: 6 }).toFile(dest);
		const { size } = await stat(dest);
		if (size > MAX_BYTES) throw new Error(`${dest} is ${size} bytes, above 1 MB`);
		console.log(`${stem}  ${box.width}x${box.height} @${scale}x  ${size} B`);
	} catch (err) {
		failed++;
		console.error(`error: ${stem}: ${err.message}`);
	}
}
process.exit(failed ? 1 : 0);

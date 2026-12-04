// Generates the website's own isometric city scenery (ADR 0016): a procedural 2:1 isometric town in the spirit of
// 90s train/city simulations - office towers, flats, red-roof houses, fields, a river with road bridges and two
// elevated rail viaducts with trains. Original art: nothing is traced from or derived from the game.
// Writes a day and a night version (same layout, different palette) to src/assets/scenery/.
// Usage: node scripts/make-city.mjs [--seed N] [--verbose]
import { mkdir, writeFile } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import path from 'node:path';

const args = process.argv.slice(2);
const SEED = Number(args[args.indexOf('--seed') + 1]) || 1995;
const VERBOSE = args.includes('--verbose');
const OUT = path.join(path.dirname(fileURLToPath(import.meta.url)), '../src/assets/scenery');

const W = 1920; // viewport in px; tiles are 32 x 16 (2:1 isometric)
const H = 600;
const C = 40; // tile (C, C) sits in the middle of the picture
const OX = W / 2;
const OY = H / 2 - 2 * C * 8;
const ROAD = 8; // a road every 8 tiles in both directions
const RIVER = [44, 47]; // river band in j
const VIA_A = { i: 40, h: 30 }; // viaduct along j at i = 40
const VIA_B = { j: 32, h: 30 }; // viaduct along i at j = 32
const STATION = { i: 40, j: 32 };

// ---------- helpers ----------

/** Deterministic hash noise in [0, 1) for integer coordinates. */
function rnd(i, j, k = 0) {
	let h = Math.imul(i | 0, 374761393) ^ Math.imul(j | 0, 668265263) ^ Math.imul(k | 0, 2147483647) ^ SEED;
	h = Math.imul(h ^ (h >>> 13), 1274126177);
	h ^= h >>> 16;
	return (h >>> 0) / 4294967296;
}
const r1 = (n) => Math.round(n * 2) / 2; // half pixels are enough and keep the file small
/** Screen position of map point (i, j) at height z. */
const P = (i, j, z = 0) => [r1(OX + (i - j) * 16), r1(OY + (i + j) * 8 - z)];
/** Closed path with relative moves (shorter output). */
const poly = (pts) =>
	`M${pts[0][0]} ${pts[0][1]}` + pts.slice(1).map(([x, y], k) => `l${r1(x - pts[k][0])} ${r1(y - pts[k][1])}`).join('') + 'z';
/** True if any of the points lies near the picture (used to drop objects that cannot be seen). */
const visible = (...pts) => pts.some(([x, y]) => x > -40 && x < W + 40 && y > -20 && y < H + 20);
const inView = (i, j, up = 0) => {
	const [x, y] = P(i, j);
	return x > -80 && x < W + 80 && y > -40 && y - up < H + 20;
};

const isWater = (j) => j >= RIVER[0] && j < RIVER[1];
const isBank = (j) => j === RIVER[0] - 1 || j === RIVER[1];

/** City density 0..1 from the screen position: two downtowns, fields at the top. */
function density(i, j) {
	const [x, y] = P(i, j);
	const blob = (cx, cy, rx, ry) => Math.exp(-(((x - cx) / rx) ** 2) - ((y - cy) / ry) ** 2);
	const d = Math.max(blob(W * 0.2, H * 0.85, 420, 260), blob(W * 0.8, H * 0.55, 380, 240), 0.55 * blob(W * 0.5, H * 0.75, 300, 160));
	const fields = blob(W * 0.47, H * 0.05, 520, 200);
	return Math.max(0, d - 0.5 * fields);
}

// ---------- scene ----------

const ground = []; // [className, d]
const objects = []; // { key, svg }
const add = (key, svg) => objects.push({ key, svg });

/** A box with footprint (i..i+w, j..j+d) from height z0 up to z0 + h; faces get the given classes. */
function box(i, j, w, d, z0, h, cl, key = i + w + j + d) {
	const L0 = P(i, j + d, z0), B0 = P(i + w, j + d, z0), R0 = P(i + w, j, z0);
	const T1 = P(i, j, z0 + h), L1 = P(i, j + d, z0 + h), B1 = P(i + w, j + d, z0 + h), R1 = P(i + w, j, z0 + h);
	if (!visible(L0, B0, R0, T1, L1, B1, R1, P(i + w / 2, j + d / 2, z0 + h / 2))) return;
	add(key, `<path class="${cl.l}" d="${poly([L0, B0, B1, L1])}"/><path class="${cl.r}" d="${poly([B0, R0, R1, B1])}"/><path class="${cl.t}" d="${poly([T1, R1, B1, L1])}"/>`);
}

function tower(i, j, w, d, h, style) {
	const m = 0.12;
	box(i + m, j + m, w - 2 * m, d - 2 * m, 0, h, { l: `${style}l`, r: `${style}r`, t: `${style}t` });
	// roof equipment on bigger towers
	if (h > 70 && rnd(i, j, 9) < 0.6) box(i + w * 0.35, j + d * 0.35, w * 0.3, d * 0.3, h, 6, { l: 'ml', r: 'mr', t: 'mt' }, i + w + j + d + 0.01);
}

function house(i, j, seed) {
	const m = 0.18, w = 1 - 2 * m, d = 1 - 2 * m, h = 7, x = i + m, y = j + m;
	const roof = seed < 0.75 ? 'rf' : 'rg'; // mostly red roofs, some grey-blue
	const L = P(x, y + d, h), B = P(x + w, y + d, h), R = P(x + w, y, h), T = P(x, y, h);
	const M1 = P(x, y + d / 2, h + 6), M2 = P(x + w, y + d / 2, h + 6);
	const L0 = P(x, y + d), B0 = P(x + w, y + d), R0 = P(x + w, y);
	if (!visible(L0, B0, R0, M1)) return;
	add(
		i + j + 2,
		`<path class="hl" d="${poly([L0, B0, B, L])}"/><path class="hr" d="${poly([B0, R0, R, B])}"/>` +
			`<path class="${roof}b" d="${poly([T, R, M2, M1])}"/><path class="${roof}f" d="${poly([L, B, M2, M1])}"/>` +
			`<path class="hr" d="${poly([B, R, M2])}"/>`,
	);
}

function tree(i, j, s) {
	const [x, y] = P(i + 0.5, j + 0.5);
	const r = 4 + s * 3;
	if (!visible([x, y])) return;
	add(i + j + 1.5, `<circle class="tk" cx="${x}" cy="${r1(y - r - 2)}" r="${r1(r)}"/><circle class="tl" cx="${r1(x - r / 3)}" cy="${r1(y - r - 3.5)}" r="${r1(r / 2)}"/>`);
}

/** A ground quad covering tiles i0..i1, j0..j1 (exclusive end). */
const quad = (cl, i0, j0, i1, j1) => ground.push([cl, poly([P(i0, j0), P(i1, j0), P(i1, j1), P(i0, j1)])]);

// range of tiles that can show up in the picture
const I0 = -30, I1 = 110;

// blocks between the roads
for (let bi = Math.floor(I0 / ROAD); bi <= I1 / ROAD; bi++) {
	for (let bj = Math.floor(I0 / ROAD); bj <= I1 / ROAD; bj++) {
		const i0 = bi * ROAD + 1, j0 = bj * ROAD + 1, n = ROAD - 1;
		if (!inView(i0 + 3, j0 + 3, 200) && !inView(i0, j0, 200) && !inView(i0 + n, j0 + n, 200)) continue;
		const d = density(i0 + 3, j0 + 3);
		const r = rnd(bi, bj, 1);
		const wet = isWater(j0) || isWater(j0 + n - 1) || (RIVER[0] > j0 && RIVER[0] < j0 + n);
		let kind;
		if (d > 0.62) kind = 'down';
		else if (d > 0.36) kind = r < 0.15 ? 'park' : 'mixed';
		else if (d > 0.16) kind = r < 0.2 ? 'soil' : r < 0.3 ? 'park' : 'houses';
		else kind = r < 0.55 ? 'field' : r < 0.8 ? 'soil' : 'houses';
		if (VERBOSE) console.error(`block ${bi},${bj} density ${d.toFixed(2)} ${kind}${wet ? ' (river)' : ''}`);

		// ground of the block, split around the river
		const spans = [];
		if (wet) {
			if (j0 < RIVER[0] - 1) spans.push([j0, RIVER[0] - 1]);
			if (j0 + n > RIVER[1] + 1) spans.push([RIVER[1] + 1, j0 + n]);
		} else spans.push([j0, j0 + n]);
		const fill = { down: 'pv', mixed: 'pv', park: 'gr', houses: 'gr', field: 'fd', soil: 'sl' }[kind];
		for (const [a, b] of spans) quad(fill, i0, a, i0 + n, b);

		// lots
		const used = new Set();
		const free = (i, j) => !used.has(`${i},${j}`) && i >= i0 && i < i0 + n && j >= j0 && j < j0 + n && !isWater(j) && !isBank(j);
		const take = (i, j, w, d2) => {
			for (let a = 0; a < w; a++) for (let b = 0; b < d2; b++) used.add(`${i + a},${j + b}`);
		};
		for (let j = j0; j < j0 + n; j++) {
			for (let i = i0; i < i0 + n; i++) {
				if (!free(i, j)) continue;
				const s = rnd(i, j, 2), t = rnd(i, j, 3);
				if (kind === 'down' || kind === 'mixed') {
					const tall = kind === 'down';
					if (free(i + 1, j) && free(i, j + 1) && free(i + 1, j + 1) && s < (tall ? 0.55 : 0.3)) {
						take(i, j, 2, 2);
						const h = tall ? 70 + Math.round(t * 110) : 34 + Math.round(t * 40);
						tower(i, j, 2, 2, h, t < 0.4 ? 'q' : t < 0.75 ? 'o' : 'e');
					} else if (free(i + 1, j) && free(i + 2, j) && s > 0.82 && !tall) {
						take(i, j, 3, 1);
						tower(i, j, 3, 1, 22 + Math.round(t * 14), 'e'); // block of flats
					} else if (s < (tall ? 0.9 : 0.75)) {
						take(i, j, 1, 1);
						const h = tall ? 40 + Math.round(t * 90) : 16 + Math.round(t * 30);
						tower(i, j, 1, 1, h, t < 0.35 ? 'q' : t < 0.7 ? 'o' : 'e');
					} else if (!tall && s < 0.9) {
						take(i, j, 1, 1);
						house(i, j, t);
					} else if (s > 0.95) tree(i, j, t);
				} else if (kind === 'houses') {
					take(i, j, 1, 1);
					if (s < 0.68) house(i, j, t);
					else if (s < 0.85) tree(i, j, t);
				} else if (kind === 'park') {
					take(i, j, 1, 1);
					if (s < 0.55) tree(i, j, t);
				} else if (kind === 'soil') {
					take(i, j, 1, 1);
					if (s < 0.08) house(i, j, t);
				} else if (kind === 'field') {
					take(i, j, 1, 1);
					if (s < 0.025) house(i, j, t);
					else if (s > 0.985) tree(i, j, t);
				}
			}
		}
	}
}

// river: water band with sandy banks
quad('bk', I0, RIVER[0] - 1, I1, RIVER[0]);
quad('bk', I0, RIVER[1], I1, RIVER[1] + 1);
quad('wt', I0, RIVER[0], I1, RIVER[1]);
for (let k = 0; k < 120; k++) {
	// little wave strokes along the current
	const i = I0 + rnd(k, 7, 4) * (I1 - I0), j = RIVER[0] + 0.3 + rnd(k, 8, 4) * 2.4;
	const [x, y] = P(i, j);
	if (x > -20 && x < W + 20 && y > -10 && y < H + 10) ground.push(['wv', `M${x} ${y}l9 4.5`]);
}

// roads (ground level), with bridges over the river
for (let k = Math.ceil(I0 / ROAD) * ROAD; k <= I1; k += ROAD) {
	quad('rd', I0, k, I1, k + 1); // along i
	quad('rd', k, I0, k + 1, I1); // along j
}
for (let k = Math.ceil(I0 / ROAD) * ROAD; k <= I1; k += ROAD) {
	const a = P(I0, k + 0.5), b = P(I1, k + 0.5);
	ground.push(['ln', `M${a[0]} ${a[1]}L${b[0]} ${b[1]}`]);
	const c = P(k + 0.5, I0), e = P(k + 0.5, I1);
	ground.push(['ln', `M${c[0]} ${c[1]}L${e[0]} ${e[1]}`]);
	// bridge: slightly raised deck with railings where a j-road crosses the water
	const j0 = RIVER[0] - 0.2, j1 = RIVER[1] + 0.2;
	ground.push(['bs', poly([P(k, j1), P(k + 1, j1), P(k + 1, j1, 4), P(k, j1, 4)])]);
	ground.push(['bs', poly([P(k + 1, j1), P(k + 1, j0), P(k + 1, j0, 4), P(k + 1, j1, 4)])]);
	ground.push(['bd', poly([P(k, j0, 4), P(k + 1, j0, 4), P(k + 1, j1, 4), P(k, j1, 4)])]);
}

// elevated viaducts: pillars, deck, yellow edge markings, rails
function viaduct(along, at, h) {
	for (let s = I0; s < I1; s++) {
		const [i, j] = along === 'j' ? [at, s] : [s, at];
		if (!inView(i, j, h + 20)) continue;
		if (i === STATION.i && j === STATION.j) continue;
		const key = i + j + 2.2;
		if (s % 2 === 0) box(i + 0.35, j + 0.35, 0.3, 0.3, 0, h - 5, { l: 'pl', r: 'pr', t: 'pr' }, key - 0.1);
		const [w, d, x, y] = along === 'j' ? [0.8, 1, i + 0.1, j] : [1, 0.8, i, j + 0.1];
		box(x, y, w, d, h - 5, 5, { l: 'vl', r: 'vr', t: 'vt' }, key);
		// two rails and the yellow edge lines
		const lines = along === 'j'
			? [[x + 0.06, 'ye'], [x + w - 0.06, 'ye'], [x + 0.3, 'ra'], [x + 0.5, 'ra']]
			: [[y + 0.06, 'ye'], [y + d - 0.06, 'ye'], [y + 0.3, 'ra'], [y + 0.5, 'ra']];
		add(key + 0.001, lines.map(([c, cl]) => {
			const [a, b] = along === 'j' ? [P(c, j, h), P(c, j + 1, h)] : [P(i, c, h), P(i + 1, c, h)];
			return `<path class="${cl}" d="M${a[0]} ${a[1]}L${b[0]} ${b[1]}"/>`;
		}).join(''));
	}
}
viaduct('j', VIA_A.i, VIA_A.h);
viaduct('i', VIA_B.j, VIA_B.h);

// station where the viaducts cross: wide platform with a roof
{
	const { i, j } = STATION, h = VIA_A.h;
	box(i - 0.6, j - 0.6, 2.2, 2.2, 0, h, { l: 'sl2', r: 'sr2', t: 'vt' }, i + j + 3.4);
	box(i - 0.4, j - 0.4, 1.8, 1.8, h + 8, 3, { l: 'rfb', r: 'rff', t: 'rff' }, i + j + 3.5);
}

// trains: white cars with a blue stripe and a red nose
function train(along, at, from, cars, h) {
	for (let c = 0; c < cars; c++) {
		const s = from + c * 1.05;
		const [x, y, w, d] = along === 'j' ? [at + 0.22, s, 0.56, 1] : [s, at + 0.22, 1, 0.56];
		const key = along === 'j' ? at + Math.floor(s) + 2.6 : Math.floor(s) + at + 2.6;
		box(x, y, w, d, h, 8, { l: 'tl2', r: 'tr2', t: 'tt' }, key);
		// stripe along the long visible side
		const st = along === 'j'
			? poly([P(x + w, y + d, h + 3), P(x + w, y, h + 3), P(x + w, y, h + 5), P(x + w, y + d, h + 5)])
			: poly([P(x, y + d, h + 3), P(x + w, y + d, h + 3), P(x + w, y + d, h + 5), P(x, y + d, h + 5)]);
		add(key + 0.001, `<path class="ts" d="${st}"/>`);
		if (c === 0) {
			const nose = along === 'j'
				? poly([P(x, y, h), P(x + w, y, h), P(x + w, y, h + 8), P(x, y, h + 8)])
				: poly([P(x, y + d, h), P(x, y, h), P(x, y, h + 8), P(x, y + d, h + 8)]);
			add(key + 0.002, `<path class="tn" d="${nose}"/>`);
		}
	}
}
train('j', VIA_A.i, 49.1, 5, VIA_A.h);
train('i', VIA_B.j, 14.2, 4, VIA_B.h);
train('i', VIA_B.j, 63.4, 3, VIA_B.h);

// ---------- palettes ----------

const FACADE = {
	// [face colour, window colour] for the patterns of the three tower styles
	day: { ol: ['#c9c9c9', '#4a5f8f'], or: ['#8e8e8e', '#34436a'], ql: ['#6f8fc8', '#c8d8f0'], qr: ['#46639c', '#8fa8d8'], el: ['#ecebe6', '#5a78b0'], er: ['#b4b3ad', '#40568a'] },
	night: { ol: ['#3a3f52', '#f2d36b'], or: ['#25293a', '#c9a64a'], ql: ['#26355a', '#ffe08a'], qr: ['#18223f', '#d9b552'], el: ['#454a5c', '#ffe9a0'], er: ['#2c3040', '#d1aa4c'] },
};
const COLORS = {
	day: {
		bg: '#6ea24f', gr: '#76aa52', fd: 'url(#fd)', sl: 'url(#sl)', pv: '#c9c6bd', rd: '#8f8f8f', ln: '#f4f4f4',
		wt: '#4f7fc0', bk: '#c8b98a', wv: '#a9c7ef', bs: '#7a7a7a', bd: '#a4a4a4',
		ot: '#e2e2e2', qt: '#9db6e2', et: '#ffffff', ml: '#9a9a9a', mr: '#6f6f6f', mt: '#c4c4c4',
		hl: '#f1ede2', hr: '#c2bcae', rff: '#cf3b2c', rfb: '#8f2219', rgf: '#6a7b96', rgb: '#46536a',
		tk: '#2f6b2e', tl: '#5c9a45', pl: '#a8a8a8', pr: '#787878', vl: '#b9b9b9', vr: '#8a8a8a', vt: '#c9c9c9',
		ye: '#f0c419', ra: '#5a5a5a', sl2: '#bdbdbd', sr2: '#8d8d8d', tl2: '#f7f7f7', tr2: '#cfcfcf', tt: '#e9e9e9',
		ts: '#2f56a8', tn: '#d22d20', edge: '#3b3b3b',
	},
	night: {
		bg: '#1d3326', gr: '#21392a', fd: 'url(#fd)', sl: 'url(#sl)', pv: '#3a3d4a', rd: '#2c2e38', ln: '#c9b25a',
		wt: '#142445', bk: '#3a3a3a', wv: '#3a5a8a', bs: '#24262e', bd: '#3a3c46',
		ot: '#50566a', qt: '#3a4a72', et: '#5c6276', ml: '#3a3e4c', mr: '#262a36', mt: '#4c5162',
		hl: '#4e4a44', hr: '#36332e', rff: '#5e2420', rfb: '#3c1714', rgf: '#2e3646', rgb: '#20262f',
		tk: '#122818', tl: '#1f3d24', pl: '#3e414c', pr: '#2a2c35', vl: '#474a56', vr: '#33353e', vt: '#555866',
		ye: '#e3b73a', ra: '#16171c', sl2: '#4a4d5a', sr2: '#33363f', tl2: '#d8dbe6', tr2: '#9ea3b6', tt: '#bfc3d0',
		ts: '#ffd45a', tn: '#ff5a3c', edge: '#0c0d12',
	},
};

function svg(mode) {
	const c = COLORS[mode], f = FACADE[mode];
	const night = mode === 'night';
	// window patterns, slanted to the two visible faces of a box (2:1 isometric = skewY +-26.565 degrees)
	const pat = (id, [face, win], skew) =>
		`<pattern id="${id}" width="8" height="7" patternUnits="userSpaceOnUse" patternTransform="skewY(${skew})">` +
		`<rect width="8" height="7" fill="${face}"/><rect x="1.5" y="2" width="5" height="3.4" fill="${win}"/></pattern>`;
	const litPat = (id, [face, win], skew) =>
		// at night only some windows are lit
		`<pattern id="${id}" width="24" height="14" patternUnits="userSpaceOnUse" patternTransform="skewY(${skew})">` +
		`<rect width="24" height="14" fill="${face}"/>` +
		[[1.5, 2, 1], [9.5, 2, 0], [17.5, 2, 1], [1.5, 9, 0], [9.5, 9, 1], [17.5, 9, 1]]
			.map(([x, y, on]) => `<rect x="${x}" y="${y}" width="5" height="3.4" fill="${on ? win : face}" opacity="${on ? 1 : 0.6}"/>`)
			.join('') +
		`</pattern>`;
	const P2 = night ? litPat : pat;
	const defs =
		P2('ol', f.ol, 26.565) + P2('or', f.or, -26.565) + P2('ql', f.ql, 26.565) + P2('qr', f.qr, -26.565) + P2('el', f.el, 26.565) + P2('er', f.er, -26.565) +
		`<pattern id="fd" width="6" height="4" patternUnits="userSpaceOnUse" patternTransform="skewY(26.565)"><rect width="6" height="4" fill="${night ? '#1f3a26' : '#5f9a3c'}"/><rect y="0" width="6" height="1.2" fill="${night ? '#2c4d32' : '#93c46a'}"/><rect x="2" y="2.2" width="1.2" height="0.8" fill="${night ? '#2c4d32' : '#b9da8f'}"/></pattern>` +
		`<pattern id="sl" width="10" height="6" patternUnits="userSpaceOnUse"><rect width="10" height="6" fill="${night ? '#3b3023' : '#b98d5c'}"/><rect x="2" y="1" width="1.4" height="1" fill="${night ? '#30271c' : '#9f7547'}"/><rect x="7" y="4" width="1.4" height="1" fill="${night ? '#463a2b' : '#caa06f'}"/></pattern>`;
	const css = [
		`.gr{fill:${c.gr}}.fd{fill:url(#fd)}.sl{fill:url(#sl)}.pv{fill:${c.pv}}.rd{fill:${c.rd}}.ln{stroke:${c.ln};stroke-width:1;stroke-dasharray:5 6;fill:none}`,
		`.wt{fill:${c.wt}}.bk{fill:${c.bk}}.wv{stroke:${c.wv};stroke-width:1.2;fill:none}.bs{fill:${c.bs}}.bd{fill:${c.bd}}`,
		`.ol{fill:url(#ol)}.or{fill:url(#or)}.ot{fill:${c.ot}}.ql{fill:url(#ql)}.qr{fill:url(#qr)}.qt{fill:${c.qt}}.el{fill:url(#el)}.er{fill:url(#er)}.et{fill:${c.et}}`,
		`.ml{fill:${c.ml}}.mr{fill:${c.mr}}.mt{fill:${c.mt}}.hl{fill:${c.hl}}.hr{fill:${c.hr}}`,
		`.rff{fill:${c.rff}}.rfb{fill:${c.rfb}}.rgf{fill:${c.rgf}}.rgb{fill:${c.rgb}}.tk{fill:${c.tk}}.tl{fill:${c.tl}}`,
		`.pl{fill:${c.pl}}.pr{fill:${c.pr}}.vl{fill:${c.vl}}.vr{fill:${c.vr}}.vt{fill:${c.vt}}.ye{stroke:${c.ye};stroke-width:1.1;fill:none}.ra{stroke:${c.ra};stroke-width:0.8;fill:none}`,
		`.sl2{fill:${c.sl2}}.sr2{fill:${c.sr2}}.tl2{fill:${c.tl2}}.tr2{fill:${c.tr2}}.tt{fill:${c.tt}}.ts{fill:${c.ts}}.tn{fill:${c.tn}}`,
		`path:not(.ln):not(.wv):not(.ye):not(.ra){stroke:${c.edge};stroke-width:0.35;stroke-opacity:0.55}`,
		`.gr,.fd,.sl,.pv,.rd,.wt,.bk{stroke:none!important}`,
	].join('');
	const sorted = [...objects].sort((a, b) => a.key - b.key);
	const body = ground.map(([cl, d]) => `<path class="${cl}" d="${d}"/>`).join('') + sorted.map((o) => o.svg).join('');
	const title = mode === 'night' ? 'Isometric town at night (own illustration)' : 'Isometric town by day (own illustration)';
	return (
		`<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 ${W} ${H}" width="${W}" height="${H}" preserveAspectRatio="xMidYMid slice">` +
		`<title>${title}</title><!-- generated by website/scripts/make-city.mjs (AGPL-3.0-only); own art, not taken from any game -->` +
		`<defs>${defs}<style>${css}</style></defs><rect width="${W}" height="${H}" fill="${c.bg}"/>${body}</svg>\n`
	);
}

await mkdir(OUT, { recursive: true });
for (const mode of ['day', 'night']) {
	const file = path.join(OUT, `city-${mode}.svg`);
	const text = svg(mode);
	await writeFile(file, text, 'utf8');
	console.log(`${path.relative(process.cwd(), file)}  ${text.length} bytes, ${objects.length} objects`);
}

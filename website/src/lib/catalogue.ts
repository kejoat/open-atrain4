/*
 * Columns, labels and number formats of the catalogue lists (CatalogList.astro, CatalogItem.astro, the client script).
 * One entry per kind of list; the numbers of a row come from the item's `cols` prop, keyed like the columns here.
 */

export type Lang = 'en' | 'de';
export type Kind = 'train' | 'bus' | 'building' | 'station' | 'track';

/** A cell of a row: a plain number, or a number with its own text / second line / upper bound of a range. */
export type Cell = number | { n?: number; max?: number; t?: string; s?: string } | null;
export type Cols = Record<string, Cell>;

interface Column {
	key: string;
	/** header text and the optional second header line, English / German */
	head: [string, string];
	sub?: [string, string];
	/** which end is the natural order of this stat: cheapest first, everything else biggest first */
	dir: 'asc' | 'desc';
	format?: 'mio' | 'approx' | 'speed';
}

const price: Column = { key: 'price', head: ['Price DM', 'Preis DM'], dir: 'asc' };

export const COLUMNS: Record<Kind, Column[]> = {
	train: [
		{ ...price, sub: ['2 cars', '2 Wagen'] },
		{ key: 'seats', head: ['Seats', 'Plätze'], sub: ['per car', 'je Wagen'], dir: 'desc' },
		{ key: 'fare', head: ['Basic fare', 'Grundtarif'], dir: 'desc' },
		{ key: 'speed', head: ['Speed', 'Tempo'], sub: ['blocks/h', 'Blöcke/Std.'], dir: 'desc', format: 'speed' },
		{ key: 'income', head: ['Per stop', 'Je Halt'], sub: ['DM, 5 cars full', 'DM, 5 Wagen voll'], dir: 'desc', format: 'approx' },
	],
	bus: [
		{ ...price, sub: ['per bus', 'je Bus'] },
		{ key: 'seats', head: ['Seats', 'Plätze'], dir: 'desc' },
		{ key: 'fare', head: ['Basic fare', 'Grundtarif'], dir: 'desc' },
		{ key: 'speed', head: ['Speed', 'Tempo'], sub: ['blocks/h', 'Blöcke/Std.'], dir: 'desc', format: 'speed' },
		{ key: 'income', head: ['Per stop', 'Je Halt'], sub: ['DM, full', 'DM, voll'], dir: 'desc', format: 'approx' },
	],
	building: [
		{ ...price, format: 'mio' },
		{ key: 'margin', head: ['Margin', 'Marge'], dir: 'desc' },
		{ key: 'sizes', head: ['Variants', 'Varianten'], dir: 'desc' },
	],
	station: [
		{ ...price, sub: ['plus land', 'plus Land'] },
		{ key: 'upkeep', head: ['Upkeep', 'Unterhalt'], sub: ['DM per day', 'DM pro Tag'], dir: 'asc' },
		{ key: 'book', head: ['Book value', 'Buchwert'], sub: ['DM', 'DM'], dir: 'asc' },
	],
	track: [{ key: 'cost', head: ['Cost DM', 'Kosten DM'], dir: 'asc' }],
};

/** What the list says about itself, by language: filter "all" chip, sort label, status line pieces. */
export const WORDS = {
	en: {
		all: 'All', sort: 'Sort by', name: 'Name', order: 'Game order', asc: 'ascending', desc: 'descending', sorted: 'Sorted by',
		filter: 'Filter by class', none: '–', pros: 'Strengths', cons: 'Weaknesses', noPro: 'No outstanding strength',
		noCon: 'No clear weakness', open: 'Show details', nouns: { models: 'models', entries: 'entries' },
		alt: (name: string) => `${name}: picture panel of the game window`,
	},
	de: {
		all: 'Alle', sort: 'Sortieren nach', name: 'Name', order: 'Spielreihenfolge', asc: 'aufsteigend', desc: 'absteigend', sorted: 'Sortiert nach',
		filter: 'Nach Klasse filtern', none: '–', pros: 'Vorteile', cons: 'Nachteile', noPro: 'Keine herausragende Stärke',
		noCon: 'Keine klare Schwäche', open: 'Details zeigen', nouns: { models: 'Modelle', entries: 'Einträge' },
		alt: (name: string) => `${name}: Bildfeld des Spielfensters`,
	},
} as const;

export const NOUN: Record<Kind, 'models' | 'entries'> = { train: 'models', bus: 'models', building: 'entries', station: 'entries', track: 'entries' };

/** "none" placeholders the pages keep in their strengths / weaknesses lists: shown muted, not counted */
export const NONE_ITEM = /^(No outstanding strength|No clear weakness|Keine herausragende Stärke|Keine klare Schwäche)/;

const NB = ' ';
export const fnum = (n: number, lang: Lang) => (lang === 'de' ? n.toLocaleString('de-DE') : n.toLocaleString('en-US'));
const mio = (n: number, lang: Lang) => {
	const s = (n / 1e6).toFixed(1);
	return lang === 'de' ? s.replace('.', ',') : s;
};

/** Cell text and second line for a column. */
export function cellText(col: Column, cell: Cell | undefined, lang: Lang): { text: string; sub: string } {
	const none = { text: '–', sub: '' };
	if (cell == null) return none;
	const c = typeof cell === 'number' ? { n: cell } : cell;
	const unit = lang === 'de' ? 'Mio.' : 'M';
	let sub = c.s ?? '';
	if (c.n === undefined && c.t === undefined) return none;
	let text = c.t ?? '';
	if (!text && c.n !== undefined) {
		if (col.format === 'mio') {
			text = c.max && c.max !== c.n ? `${mio(c.n, lang)}–${mio(c.max, lang)}${NB}${unit}` : `${mio(c.n, lang)}${NB}${unit}`;
		} else if (col.format === 'approx') text = `≈${NB}${fnum(c.n, lang)}`;
		else text = fnum(c.n, lang);
	}
	if (col.format === 'speed' && c.n !== undefined && !sub) sub = ({ 6: ['fast', 'schnell'], 3: ['medium', 'mittel'], 2: ['slow', 'langsam'] } as Record<number, [string, string]>)[c.n]?.[lang === 'de' ? 1 : 0] ?? '';
	return { text, sub };
}

/** Same money format as the facts boxes: German "5.994.000 DM", English "DM 5,994,000" (also for ranges and "a / b"). */
const MONEY = /(\d[\d,]*(?:\s*[/–]\s*\d[\d,]*)*)\s*DM/g;
export const money = (v: string, lang: Lang) => (lang === 'de' ? v : v.replace(MONEY, `DM${NB}$1`));

export const slug = (s: string) =>
	s.toLowerCase().normalize('NFKD').replace(/[̀-ͯ]/g, '').replace(/[^a-z0-9]+/g, '-').replace(/^-|-$/g, '');

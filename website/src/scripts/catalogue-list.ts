/*
 * Filter and sort for the catalogue lists (CatalogList.astro). Progressive enhancement: the page is complete without
 * this script (game order, every row opens as <details>); the script adds the class chips, the sort header and a
 * polite status line. Sorting cycle per column: natural direction, reversed, then back to the game order.
 */
interface I18n {
	all: string; order: string; asc: string; desc: string; sorted: string; noun: string; filter: string;
	heads: Record<string, string>;
	dirs: Record<string, 'asc' | 'desc'>;
}

function setup(list: HTMLElement) {
	const t: I18n = JSON.parse(list.dataset.i18n ?? '{}');
	const de = document.documentElement.lang.startsWith('de');
	const box = list.querySelector<HTMLElement>('.rows')!;
	const rows = [...box.querySelectorAll<HTMLDetailsElement>(':scope > details.r')];
	rows.forEach((r, i) => (r.dataset.order = String(i)));
	const status = list.querySelector<HTMLElement>('.tl-s')!;
	const chips = list.querySelector<HTMLElement>('.tl-f')!;
	const heads = [...list.querySelectorAll<HTMLElement>('.hh')];
	let key: string | null = null; // null = game order
	let dir: 'asc' | 'desc' = 'asc';
	let group = '';

	const say = () => {
		const shown = rows.filter((r) => !r.hidden).length;
		const how = key ? `${t.sorted} ${t.heads[key]}, ${dir === 'asc' ? t.asc : t.desc}` : t.order;
		status.textContent = `${how} · ${shown} ${t.noun}`;
	};

	const apply = () => {
		const sorted = [...rows].sort((a, b) => {
			if (!key) return Number(a.dataset.order) - Number(b.dataset.order);
			const x = a.dataset[key] ?? '';
			const y = b.dataset[key] ?? '';
			if (x === '' || y === '') return Number(x === '') - Number(y === ''); // rows without a value always last
			const d = key === 'name' ? x.localeCompare(y, de ? 'de' : 'en', { numeric: true }) : Number(x) - Number(y);
			return (dir === 'asc' ? d : -d) || Number(a.dataset.order) - Number(b.dataset.order);
		});
		sorted.forEach((r) => box.append(r));
		heads.forEach((h) => {
			const b = h.querySelector('button')!;
			const on = b.dataset.sort === key;
			if (b.dataset.sort === 'order') b.setAttribute('aria-pressed', String(!key));
			else h.setAttribute('aria-sort', on ? (dir === 'asc' ? 'ascending' : 'descending') : 'none');
			b.dataset.cur = on ? dir : '';
		});
		// narrow lists show three numbers: swap the sorted one in when it is a hidden one
		const idx = key ? Number(list.querySelector<HTMLElement>(`.c[data-k="${key}"]`)?.className.match(/k(\d+)/)?.[1] ?? 0) : 0;
		list.classList.toggle('sx', idx > 3);
		list.querySelectorAll('.c').forEach((c) => c.classList.toggle('sorted', (c as HTMLElement).dataset.k === key));
		say();
	};

	heads.forEach((h) =>
		h.querySelector('button')!.addEventListener('click', (e) => {
			const k = (e.currentTarget as HTMLElement).dataset.sort!;
			if (k === 'order') key = null;
			else if (key !== k) { key = k; dir = k === 'name' ? 'asc' : t.dirs[k]; }
			else if (dir === (k === 'name' ? 'asc' : t.dirs[k])) dir = dir === 'asc' ? 'desc' : 'asc';
			else key = null; // third click: back to the game order
			apply();
		}),
	);

	// class chips, in the order the classes first appear
	const groups: string[] = [];
	rows.forEach((r) => { if (!groups.includes(r.dataset.group!)) groups.push(r.dataset.group!); });
	const chip = (value: string, label: string, n: number) => {
		const b = document.createElement('button');
		b.type = 'button';
		b.setAttribute('aria-pressed', String(value === group));
		b.append(label, ' ');
		const s = document.createElement('span');
		s.textContent = String(n);
		b.append(s);
		b.addEventListener('click', () => {
			group = value;
			chips.querySelectorAll('button').forEach((x) => x.setAttribute('aria-pressed', String(x === b)));
			rows.forEach((r) => (r.hidden = !!group && r.dataset.group !== group));
			say();
		});
		chips.append(b);
	};
	if (groups.length > 1) {
		chip('', t.all, rows.length);
		groups.forEach((g) => chip(g, g, rows.filter((r) => r.dataset.group === g).length));
	}

	// a link to a row opens it
	const openHash = () => {
		const r = rows.find((x) => x.id === decodeURIComponent(location.hash.slice(1)));
		if (r) { r.hidden = false; r.open = true; }
	};
	openHash();
	addEventListener('hashchange', openHash);
	say();
	list.classList.add('on');
}

document.querySelectorAll<HTMLElement>('.a4-list').forEach(setup);

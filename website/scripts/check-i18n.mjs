// Checks that every English page has a German counterpart and vice versa (ADR 0016: same structure in both
// languages). English pages live in src/content/docs/, German ones in src/content/docs/de/.
import { readdirSync, statSync } from 'node:fs';
import { join, relative, sep } from 'node:path';
import { fileURLToPath } from 'node:url';

const DOCS = fileURLToPath(new URL('../src/content/docs/', import.meta.url));
const PAGE = /\.(md|mdx)$/;

/** All page paths below dir, relative to it, without extension, skipping the given subfolders. */
function pages(dir, skip = []) {
	const out = [];
	const walk = (d) => {
		for (const name of readdirSync(d)) {
			const full = join(d, name);
			if (statSync(full).isDirectory()) {
				if (!skip.includes(relative(dir, full))) walk(full);
			} else if (PAGE.test(name)) {
				out.push(relative(dir, full).split(sep).join('/').replace(PAGE, ''));
			}
		}
	};
	walk(dir);
	return new Set(out);
}

const en = pages(DOCS, ['de']);
const de = pages(join(DOCS, 'de'));
const missingDe = [...en].filter((p) => !de.has(p));
const missingEn = [...de].filter((p) => !en.has(p));

for (const p of missingDe) console.error(`i18n: German page missing for ${p} (add src/content/docs/de/${p}.md[x])`);
for (const p of missingEn) console.error(`i18n: English page missing for de/${p} (add src/content/docs/${p}.md[x])`);
if (missingDe.length || missingEn.length) process.exit(1);
console.log(`i18n ok: ${en.size} pages in English and German`);

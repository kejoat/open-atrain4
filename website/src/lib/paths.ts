import { base } from 'astro:config/client';

/** Site base path without trailing slash, e.g. "/open-atrain4" (set by `base` in astro.config.mjs). */
export const BASE: string = base.replace(/\/$/, '');

/** Strips the base path from a URL pathname: "/open-atrain4/de/x/" -> "/de/x/". */
export function withoutBase(pathname: string): string {
	return pathname.startsWith(BASE) ? pathname.slice(BASE.length) || '/' : pathname;
}

/** Link to a page of this site in the given language: page("de", "/reference/about/"). */
export function page(lang: string, path: string): string {
	return `${BASE}${lang === 'de' ? '/de' : ''}${path}`;
}

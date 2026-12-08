// Website of open-atrain4 / OpenA4 (ADR 0016): Astro Starlight, English at /, German at /de/.
// Served from GitHub Pages under https://kejoat.github.io/open-atrain4/ (hence `base`).
import { defineConfig } from 'astro/config';
import starlight from '@astrojs/starlight';
import starlightLinksValidator from 'starlight-links-validator';

const REPO = 'https://github.com/kejoat/open-atrain4';

/** Sidebar group that lists a content folder; `de` is the German group label. */
const group = (label, de, directory) => ({ label, translations: { de }, items: [{ autogenerate: { directory } }] });
/** Sub-group of hand-picked pages (slugs without locale; Starlight localises them). */
const sub = (label, de, items) => ({ label, translations: { de }, items });

/** Old URLs of pages that were merged or moved (2026-12-05 restructure), English and German. */
const MOVED = {
	'how-it-works/time': 'guides/time',
	'how-it-works/money': 'guides/finances',
	'how-it-works/taxes-and-bank': 'guides/finances',
	'guides/transport-clock': 'guides/time',
	'tips/gameplay': 'guides/tips',
	'tips/controls': 'start/controls',
	'tips/scenarios': 'scenarios',
	'start/scenarios': 'scenarios',
	...Object.fromEntries(
		['editions', 'graphics', 'maps-and-saves', 'random-numbers', 'seasons-day-night', 'texts-and-messages', 'the-program'].map(
			(p) => [`how-it-works/${p}`, `reference/${p}`],
		),
	),
};
const redirects = Object.fromEntries(
	Object.entries(MOVED).flatMap(([from, to]) => [
		[`/${from}/`, `/open-atrain4/${to}/`],
		[`/de/${from}/`, `/open-atrain4/de/${to}/`],
	]),
);

export default defineConfig({
	site: 'https://kejoat.github.io',
	base: '/open-atrain4',
	trailingSlash: 'always',
	redirects,
	integrations: [
		starlight({
			title: 'OpenA4',
			description: 'How the 1995 DOS game A IV Network$ (A-Train IV, C.E.O.) works behind the scenes, plus tips, modding and the OpenA4 remake.',
			defaultLocale: 'root',
			locales: {
				root: { label: 'English', lang: 'en' },
				de: { label: 'Deutsch', lang: 'de' },
			},
			favicon: '/favicon.svg',
			social: [{ icon: 'github', label: 'GitHub', href: REPO }],
			editLink: { baseUrl: `${REPO}/edit/main/website/` },
			customCss: [
				// self-hosted variable fonts (SIL OFL 1.1): Fraunces headlines, Source Serif 4 text, Inter interface
				'@fontsource-variable/fraunces/opsz.css',
				'@fontsource-variable/fraunces/opsz-italic.css',
				'@fontsource-variable/source-serif-4/opsz.css',
				'@fontsource-variable/source-serif-4/opsz-italic.css',
				'@fontsource-variable/inter/index.css',
				'./src/styles/a4.css',
			],
			components: {
				// magazine-wiki chrome (ADR 0016, mockup B3): masthead, article head, home cover
				Header: './src/components/Header.astro',
				PageFrame: './src/components/PageFrame.astro',
				PageTitle: './src/components/PageTitle.astro',
				Hero: './src/components/Hero.astro',
				ThemeSelect: './src/components/ThemeSelect.astro',
				LanguageSelect: './src/components/LanguageSelect.astro',
				MobileMenuFooter: './src/components/MobileMenuFooter.astro',
				Footer: './src/components/Footer.astro',
			},
			// ordered by player interest (owner's brief 2026-12-05): getting started, the remake (#338) and guides first, deep reference last
			sidebar: [
				group('Getting started', 'Einstieg', 'start'),
				group('The Remake (OpenA4)', 'Das Remake (OpenA4)', 'remake'),
				group('Scenarios', 'Szenarien', 'scenarios'),
				{
					label: 'Play better',
					translations: { de: 'Besser spielen' },
					items: [
						'guides/first-year',
						'guides/tips',
						'guides/finances',
						sub('Trains & stations', 'Züge & Bahnhöfe', [
							'guides/vehicles',
							'guides/stations',
							'guides/passengers-and-freight',
							'guides/schedules',
							'guides/track',
							'guides/levels',
							'guides/tunnels-and-bridges',
							'guides/super-projects',
						]),
						sub('City & business', 'Stadt & Geschäft', [
							'guides/city-growth',
							'guides/subsidiaries',
							'guides/stock-market',
							'guides/economy',
							'guides/land',
							'guides/map-overlays',
						]),
						'guides/time',
					],
				},
				group('Catalogue', 'Katalog', 'catalogue'),
				{ ...group('Modding', 'Modding', 'modding'), collapsed: true },
				{ ...group('Reference', 'Referenz', 'reference'), collapsed: true },
			],
			plugins: [starlightLinksValidator({ errorOnInconsistentLocale: true })],
		}),
	],
});

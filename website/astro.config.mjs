// Website of open-atrain4 / OpenA4 (ADR 0016): Astro Starlight, English at /, German at /de/.
// Served from GitHub Pages under https://kejoat.github.io/open-atrain4/ (hence `base`).
import { defineConfig } from 'astro/config';
import starlight from '@astrojs/starlight';
import starlightLinksValidator from 'starlight-links-validator';

const REPO = 'https://github.com/kejoat/open-atrain4';

/** Sidebar group that lists a content folder; `de` is the German group label. */
const group = (label, de, directory) => ({ label, translations: { de }, items: [{ autogenerate: { directory } }] });

export default defineConfig({
	site: 'https://kejoat.github.io',
	base: '/open-atrain4',
	trailingSlash: 'always',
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
			sidebar: [
				group('Catalogue', 'Katalog', 'catalogue'),
				group('Guides', 'Spielmechanik', 'guides'),
				group('How the game works', 'So funktioniert das Spiel', 'how-it-works'),
				group('Tips & tricks', 'Tipps & Tricks', 'tips'),
				group('Modding', 'Modding', 'modding'),
				group('The remake (OpenA4)', 'Das Remake (OpenA4)', 'remake'),
				group('Reference', 'Referenz', 'reference'),
			],
			plugins: [starlightLinksValidator({ errorOnInconsistentLocale: true })],
		}),
	],
});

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
				// Archivo (SIL OFL 1.1) with its width axis: bold, slightly wide upper-case labels like the game's menus
				'@fontsource-variable/archivo/wdth.css',
				'./src/styles/a4.css',
			],
			components: {
				// game-style chrome (ADR 0016): status bar, side panel, window title strip, bottom button bar
				Header: './src/components/Header.astro',
				PageFrame: './src/components/PageFrame.astro',
				Sidebar: './src/components/Sidebar.astro',
				PageTitle: './src/components/PageTitle.astro',
				Hero: './src/components/Hero.astro',
				ThemeSelect: './src/components/ThemeSelect.astro',
				LanguageSelect: './src/components/LanguageSelect.astro',
				MobileMenuFooter: './src/components/MobileMenuFooter.astro',
				Footer: './src/components/Footer.astro',
			},
			sidebar: [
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

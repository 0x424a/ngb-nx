// SPDX-License-Identifier: GPL-3.0-or-later
// What every page shares: the head, the bar at the top, and the foot.

import { logo } from './art.ts';
import type { Dictionary } from './dictionary.ts';
import { html, raw, type Markup } from './html.ts';
import { LANGUAGES, type Language } from './languages.ts';
import { PAGES, pageOf, pathOf, upFrom, type Page, type PageId } from './pages.ts';

export interface SiteFacts {
  readonly version: string;
  readonly repository: string;
  readonly address: string;
}

/** Everything a page's template needs to know. */
export interface PageContext {
  readonly d: Dictionary;
  readonly language: Language;
  readonly page: Page;
  readonly facts: SiteFacts;
  /** A relative link to another page in the same language. */
  readonly to: (page: PageId, section?: string) => string;
  /** A link to a file in the repository. */
  readonly repo: (path: string) => string;
}

export function contextOf(d: Dictionary, language: Language, page: Page, facts: SiteFacts): PageContext {
  const up = upFrom(pathOf(language, page));
  return {
    d, language, page, facts,
    to: (id, section) => up + pathOf(language, pageOf(id)) + (section ? `#${section}` : ''),
    repo: (path) => `${facts.repository}/blob/main/${path}`,
  };
}

/** Blocks every connection, so a page could not send a file away even if it tried. */
const POLICY = [
  "default-src 'none'", "script-src 'self'", "worker-src 'self'", "style-src 'self'", "font-src 'self'",
  "img-src 'self' data:", "connect-src 'none'", "form-action 'none'", "base-uri 'none'",
].join('; ');

export interface PageParts {
  readonly title: string;
  readonly description: string;
  readonly main: Markup;
  /** Texts and lists the page's script needs. */
  readonly data?: unknown;
}

export function shell(c: PageContext, parts: PageParts): string {
  const { d, language, page, facts } = c;
  const path = pathOf(language, page);
  const absolute = (l: Language) => facts.address + pathOf(l, page);
  return html`<!doctype html>
<html lang="${language.code}" data-page="${page.id}">
<head>
<meta charset="utf-8">
<meta http-equiv="Content-Security-Policy" content="${POLICY}">
<meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover">
<title>${parts.title}</title>
<meta name="description" content="${parts.description}">
<meta name="theme-color" content="#170b14">
<meta name="referrer" content="no-referrer">
<meta property="og:type" content="website">
<meta property="og:title" content="${parts.title}">
<meta property="og:description" content="${parts.description}">
<meta property="og:url" content="${absolute(language)}">
<meta property="og:image" content="${facts.address}preview.jpg">
<meta name="twitter:card" content="summary_large_image">
<link rel="canonical" href="${absolute(language)}">
${LANGUAGES.map((l) => html`<link rel="alternate" hreflang="${l.code}" href="${absolute(l)}">`)}
<link rel="alternate" hreflang="x-default" href="${absolute(LANGUAGES[0])}">
<link rel="icon" href="/icon.svg" type="image/svg+xml">
<link rel="apple-touch-icon" href="/icon-180.png">
<link rel="stylesheet" href="/src/styles/main.css">${language.code === 'ja' && raw('\n<link rel="stylesheet" href="/src/styles/japanese.css">')}
</head>
<body>
<a class="skip" href="#content">${d.nav.skip}</a>
<header class="top">
<a class="brand" href="${c.to('home')}" aria-label="NGB-NX, ${d.nav.home}">${logo()}</a>
<nav aria-label="${d.nav.label}">${PAGES.filter((p) => p.id !== 'home').map((p) => html`<a href="${c.to(p.id)}"${p.id === page.id && raw(' aria-current="page"')}>${d.nav[p.id]}</a>`)}</nav>
<details class="languages"><summary aria-label="${d.nav.language}"><span>${language.name}</span></summary>
<ul>${LANGUAGES.map((l) => html`<li><a href="${upFrom(path) + pathOf(l, page)}" lang="${l.code}" hreflang="${l.code}" data-language="${l.code}"${l.code === language.code && raw(' aria-current="page"')}>${l.name}</a></li>`)}</ul></details>
</header>
<main id="content" tabindex="-1">
${parts.main}
</main>
${page.id !== 'home' && foot(c)}
${parts.data !== undefined && html`<script type="application/json" id="data">${raw(JSON.stringify(parts.data).replace(/</g, '\\u003c'))}</script>`}
<script type="module" src="/src/ui/pages/${page.id}.ts"></script>
</body>
</html>
`.text;
}

const foot = ({ d, facts, repo }: PageContext): Markup => html`<footer><div class="wrap">
${logo()}
<h2>${d.legal.title}</h2>
<div class="legal"><p>${d.legal.text}</p><p>${d.legal.data}</p><p>${d.legal.art}</p><p>${d.legal.homebrew}</p></div>
<p class="credits"><strong>${d.legal.credits}</strong> ${d.legal.creditsText}</p>
<p class="links"><a href="${facts.repository}">${d.nav.source}</a> <a href="${repo('docs/ATTRIBUTION.md')}">${d.legal.allCredits}</a> <a href="${repo('LICENSE')}">${d.legal.license}</a></p>
</div></footer>`;

/** The author's own captures. The small ones are for phones. */
const CAPTURES = {
  waterfall: html`<source media="(max-width: 760px)" srcset="/src/art/waterfall-small.webp"><img src="/src/art/waterfall.webp" width="1920" height="1080" `,
  sword: html`<source media="(max-width: 760px)" srcset="/src/art/sword-small.webp"><img src="/src/art/sword.webp" width="1280" height="720" `,
  cave: html`<img src="/src/art/player.webp" width="1600" height="1080" `,
} as const;

export interface Cover {
  readonly capture: keyof typeof CAPTURES;
  readonly alt: string;
  readonly title: string;
  readonly text: string;
  readonly sections: readonly (readonly [id: string, name: string])[];
}

/** The top of every page but the first: a capture with the title and one paragraph beside it. */
export const cover = ({ capture, alt, title, text, sections }: Cover): Markup => html`<section class="cover ${capture}">
<picture class="cover-art">${CAPTURES[capture]}alt="${alt}" fetchpriority="high"></picture>
<div class="wrap"><h1>${title}</h1><p class="big">${text}</p>
<ul class="jump">${sections.map(([id, name]) => html`<li><a href="#${id}">${name}</a></li>`)}</ul></div>
</section>`;

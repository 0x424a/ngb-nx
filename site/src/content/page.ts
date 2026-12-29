// SPDX-License-Identifier: GPL-3.0-or-later
// The whole page as HTML, one file per language. Everything a visitor should read is here, so the guide works
// without scripts. src/ui brings the installer, the menu and the pad to life.

import { mark, pad } from './art.ts';
import { COMMANDS, DEFAULT_DISC } from './commands.ts';
import { CONTROLS, LAYOUT_IDS } from './controls.ts';
import { DICTIONARIES, type Dictionary } from './dictionary.ts';
import { fill } from './dictionary-fill.ts';
import { html, raw, type Markup } from './html.ts';
import { LANGUAGES, type LanguageCode } from './languages.ts';
import { COMBOS, MENU, type MenuRow } from './menu.ts';

export interface SiteFacts {
  readonly version: string;
  readonly repository: string;
  readonly address: string;
}

const MAC_UNZIP = 'unzip -o ~/Downloads/ngb-nx-sd.zip \\\n  -d /Volumes/SDCARD';

/** The texts the scripts need. The rest is already in the HTML. */
export const runtimeTexts = (d: Dictionary) => ({
  hero: d.hero, check: d.check, pack: d.pack, faults: d.faults, install: d.install,
  copied: d.program.copied, menuClosed: d.menu.closed,
  layouts: { xbox: d.controls.xbox, switch: d.controls.switch, classic: d.controls.classic },
});
export type RuntimeTexts = ReturnType<typeof runtimeTexts>;

/** Blocks every connection, so the page could not send a file away even if it tried. */
const POLICY = [
  "default-src 'none'", "script-src 'self'", "worker-src 'self'", "style-src 'self'", "font-src 'self'",
  "img-src 'self' data:", "connect-src 'none'", "form-action 'none'", "base-uri 'none'",
].join('; ');

export function renderPage(code: LanguageCode, facts: SiteFacts): string {
  const d = DICTIONARIES[code];
  const up = code === 'en' ? './' : '../';
  const link = (language: (typeof LANGUAGES)[number]) => up + language.page.replace('index.html', '');
  const repo = (path: string) => `${facts.repository}/blob/main/${path}`;
  const absolute = (page: string) => facts.address + page.replace('index.html', '');
  const page = html`<!doctype html>
<html lang="${code}">
<head>
<meta charset="utf-8">
<meta http-equiv="Content-Security-Policy" content="${POLICY}">
<meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover">
<title>${d.meta.title}</title>
<meta name="description" content="${d.meta.description}">
<meta name="theme-color" content="#08060a">
<meta name="referrer" content="no-referrer">
<meta property="og:type" content="website">
<meta property="og:title" content="${d.meta.title}">
<meta property="og:description" content="${d.meta.description}">
<meta property="og:url" content="${absolute(LANGUAGES.find((l) => l.code === code)!.page)}">
<meta property="og:image" content="${facts.address}preview.jpg">
<meta name="twitter:card" content="summary_large_image">
<link rel="canonical" href="${absolute(LANGUAGES.find((l) => l.code === code)!.page)}">
${LANGUAGES.map((l) => html`<link rel="alternate" hreflang="${l.code}" href="${absolute(l.page)}">`)}
<link rel="alternate" hreflang="x-default" href="${facts.address}">
<link rel="icon" href="/icon.svg" type="image/svg+xml">
<link rel="stylesheet" href="/src/styles/main.css">${code === 'ja' && raw('\n<link rel="stylesheet" href="/src/styles/japanese.css">')}
</head>
<body>
<a class="skip" href="#install">${d.nav.skip}</a>
<header class="top">
<a class="brand" href="#install">${mark()}<span>ngb-switch</span></a>
<nav aria-label="${d.nav.label}">
${(['program', 'copy', 'menu', 'controls', 'status', 'help'] as const).map((id) => html`<a href="#${id}">${d.nav[id]}</a>`)}
<a href="${facts.repository}">${d.nav.source}</a>
</nav>
<details class="languages"><summary aria-label="${d.nav.language}"><span>${LANGUAGES.find((l) => l.code === code)!.name}</span></summary>
<ul>${LANGUAGES.map((l) => html`<li><a href="${link(l)}" lang="${l.code}" hreflang="${l.code}" data-language="${l.code}"${l.code === code ? raw(' aria-current="page"') : ''}>${l.name}</a></li>`)}</ul></details>
</header>
<main>
${hero(d)}
${about(d)}
${program(d, facts, repo)}
${copy(d)}
${menu(d, code)}
${controls(d)}
${status(d, facts, repo)}
${help(d, facts)}
</main>
${footer(d, repo)}
<script type="application/json" id="texts">${raw(JSON.stringify(runtimeTexts(d)).replace(/</g, '\\u003c'))}</script>
<script type="module" src="/src/ui/main.ts"></script>
</body>
</html>
`;
  return page.text;
}

/** The game's name is the same in every language. */
const GAME = raw('Ninja<br>Gaiden<br>Black');

const hero = (d: Dictionary): Markup => html`<section class="hero" id="install" aria-labelledby="title">
<div class="scene"><div class="shot"><img src="/src/art/player.webp" width="1600" height="1080" alt="${d.hero.shotAlt}" fetchpriority="high"><canvas class="live" aria-hidden="true"></canvas></div></div>
<canvas class="embers" aria-hidden="true"></canvas>
<div class="disc" data-state="idle"><canvas class="map" role="img" aria-label="${d.hero.discAlt}"></canvas><p class="hub" aria-hidden="true"></p></div>
<div class="front">
<p class="kicker">${d.hero.kicker}</p>
<h1 id="title"><span class="whole">${GAME}</span><span class="cut upper" aria-hidden="true">${GAME}</span><span class="cut lower" aria-hidden="true">${GAME}</span></h1>
<p class="tagline">${d.hero.title}</p>
<p class="lede">${d.hero.lede}</p>
<div id="stage"><noscript><p class="slip">${d.hero.noScript}</p></noscript></div>
<p class="note">${d.hero.note} <a href="#program">${d.hero.noteLink}</a></p>
</div>
<p class="credit">${d.hero.shotCredit}</p>
</section>`;

/** A decorative picture in two sizes. The words around it say everything it shows. */
const art = (name: string, width: number, height: number, kind = ''): Markup =>
  html`<img class="art ${kind}" src="/src/art/${name}.webp" srcset="/src/art/${name}-small.webp ${width / 2}w, /src/art/${name}.webp ${width}w" sizes="max(100vw, 60rem)" width="${width}" height="${height}" alt="" loading="lazy" decoding="async">`;

const about = (d: Dictionary): Markup => html`<section class="about" aria-labelledby="about-title">
<div class="temple" aria-hidden="true">${art('temple', 2400, 1350)}<img class="art bolt" src="/src/art/temple-bolt.webp" width="1200" height="675" alt="" loading="lazy" decoding="async"><canvas class="embers"></canvas></div>
<div class="wrap"><h2 id="about-title">${d.about.title}</h2><p class="big">${d.about.text}</p>
<ul class="facts">${d.about.facts.map(([name, text]) => html`<li><h3>${name}</h3><p>${text}</p></li>`)}</ul></div>
</section>`;

const command = (d: Dictionary, title: string, id: string, text: string): Markup => html`<div class="command">
<h4>${title}</h4>
<button type="button" class="quiet" data-copy="${id}" hidden>${d.program.copy}</button>
<pre tabindex="0"><code id="${id}">${text}</code></pre></div>`;

const program = (d: Dictionary, facts: SiteFacts, repo: (path: string) => string): Markup => {
  const values = { repository: facts.repository, folder: facts.repository.split('/').at(-1)!, disc: DEFAULT_DISC };
  return html`<section class="program" id="program" aria-labelledby="program-title">
<div class="banner"><div class="wrap"><h2 id="program-title">${d.program.title}</h2><p class="big">${d.program.text}</p></div>${art('forge', 1800, 900)}</div>
<div class="wrap split">
<div>
<h3>${d.program.needs}</h3>
<ul class="plain"><li>${d.program.needComputer}</li><li>${d.program.needTools}</li><li>${d.program.needSpace}</li></ul>
<aside class="seal"><h3>${d.program.closedTitle}</h3><p>${d.program.closedText}</p></aside>
</div>
<div class="terminal">
<p class="field" hidden><label for="disc-path">${d.program.path}</label>
<input id="disc-path" type="text" value="${DEFAULT_DISC}" spellcheck="false" autocapitalize="off" autocomplete="off" aria-describedby="disc-path-help">
<small id="disc-path-help">${d.program.pathHelp}</small></p>
${command(d, d.program.stepGet, 'cmd-get', fill(COMMANDS.get, values))}
${command(d, d.program.stepCheck, 'cmd-check', fill(COMMANDS.check, values))}
${command(d, d.program.stepBuild, 'cmd-build', fill(COMMANDS.build, values))}
<p><a href="${repo('docs/USER_GUIDE.md')}">${d.program.guide}</a></p>
</div>
</div></section>`;
};

const copy = (d: Dictionary): Markup => {
  const t = d.copy.tree;
  const rows: [string, string, string][] = [
    ['ngb-switch.nro', t.program, 'must'], ['settings.toml', t.settings, ''], ['game/', t.game, ''],
    ['saves/', t.saves, ''], ['cache/', t.cache, ''], ['logs/', t.logs, ''],
  ];
  return html`<section class="band copy" id="copy" aria-labelledby="copy-title"><div class="wrap split">
<div>
<h2 id="copy-title">${d.copy.title}</h2>
<ol class="steps">${Object.values(d.copy.steps).map(([title, text]) => html`<li><h3>${title}</h3><p>${text}</p></li>`)}</ol>
</div>
<div class="card-side">
${art('card', 1500, 1000, 'card-art')}
<figure class="sd"><figcaption>${d.copy.treeTitle}</figcaption>
<p class="path">switch/ngb-nx/</p>
<dl>${rows.map(([name, text, kind]) => html`<div class="${kind}"><dt>${name}</dt><dd>${text}</dd></div>`)}</dl></figure>
<div class="mac"><p>${d.copy.mac}</p>
<div class="command"><button type="button" class="quiet" data-copy="cmd-unzip" hidden>${d.program.copy}</button><pre tabindex="0"><code id="cmd-unzip">${MAC_UNZIP}</code></pre></div></div>
</div>
</div></section>`;
};

const keys = (buttons: readonly string[]): Markup =>
  html`<span class="keys">${buttons.map((b) => html`<kbd${b.length > 1 ? raw(' class="wide"') : ''}>${b}</kbd>`)}</span>`;

const menu = (d: Dictionary, code: LanguageCode): Markup => {
  const l = code === 'es' ? 1 : 0;
  const row = (r: MenuRow) => {
    const start = r.start ?? 0;
    return html`<li data-values="${JSON.stringify(r.values.map((v) => v[l]))}" data-at="${start}"${r.later ? raw(' data-later') : ''}>
<i>${r.values.length > 1 ? (r.later ? '!' : '+') : ''}</i><span>${r.label[l]}</span><b>${r.values[start]?.[l] ?? ''}</b><em>${r.chip ?? ''}</em></li>`;
  };
  return html`<section class="band menu" id="menu" aria-labelledby="menu-title"><div class="wrap">
<div class="intro"><h2 id="menu-title">${d.menu.title}</h2><p class="big">${d.menu.text}</p>
<button type="button" class="hold" hidden>${keys(COMBOS.menu)}<span>${d.menu.hold}</span></button></div>
<div class="console">
<div class="handheld"><div class="osd" role="group" aria-label="${d.menu.screen}">
<p class="osd-title"><span>${l ? 'Ajustes de ngb-switch' : 'ngb-switch settings'}</span></p>
<div class="tabs" role="tablist" aria-label="${d.menu.pages}">${MENU.map((p, i) => html`<button type="button" role="tab" id="tab-${p.id}" aria-controls="page-${p.id}" aria-selected="${String(i === 0)}">${p.name[l]}</button>`)}</div>
${MENU.map((p, i) => html`<ul class="rows" role="tabpanel" tabindex="0" id="page-${p.id}" aria-labelledby="tab-${p.id}"${i ? raw(' data-idle') : ''}>${p.rows.map(row)}</ul>`)}
<p class="legend"><span class="now">+ ${d.menu.now}</span> <span class="later">! ${d.menu.later}</span></p>
</div></div>
<div class="explain">
<p class="try" hidden>${d.menu.try}</p>
${MENU.map((p, i) => html`<div data-explains="page-${p.id}"${i ? raw(' data-idle') : ''}><h3>${p.name[l]}</h3>
${p.id === 'lab' ? html`<p>${d.menu.lab}</p>` : p.id === 'info' ? html`<p>${d.menu.info}</p>` : ''}
<dl>${p.rows.map((r, n) => r.help && html`<div data-row="${n}"><dt>${r.label[l]}</dt><dd>${d.menu.help[r.help]}</dd></div>`)}</dl></div>`)}
<p class="fine">${d.menu.english}</p>
</div></div>
<h3 class="combos-title">${d.menu.combosTitle}</h3>
<ul class="combos">${(Object.keys(COMBOS) as (keyof typeof COMBOS)[]).map((id) => html`<li>${keys(COMBOS[id])}<div><strong>${d.menu.combos[id][0]}</strong><p>${d.menu.combos[id][1]}</p></div></li>`)}</ul>
</div></section>`;
};

const controls = (d: Dictionary): Markup => {
  const names = { xbox: [d.controls.xbox, d.controls.xboxText], switch: [d.controls.switch, d.controls.switchText], classic: [d.controls.classic, d.controls.classicText] } as const;
  const labels = new Map(CONTROLS.map((c) => [c.id, { button: c.button, sends: c.sends.xbox }]));
  return html`<section class="band controls" id="controls" aria-labelledby="controls-title"><div class="wrap">
<div class="intro"><h2 id="controls-title">${d.controls.title}</h2><p class="big">${d.controls.text}</p></div>
<fieldset class="layouts"><legend>${d.controls.pick}</legend>
${LAYOUT_IDS.map((id, i) => html`<label><input type="radio" name="layout" value="${id}"${i === 0 ? raw(' checked') : ''}><strong>${names[id][0]}</strong><span>${names[id][1]}</span></label>`)}</fieldset>
${pad(labels, d.controls.padAlt)}
<div class="scroll"><table><caption>${d.controls.table}</caption>
<thead><tr><th scope="col">${d.controls.on}</th>${LAYOUT_IDS.map((id) => html`<th scope="col">${names[id][0]}</th>`)}</tr></thead>
<tbody>${CONTROLS.map((c) => html`<tr data-control-row="${c.id}"><th scope="row">${c.button}</th>${LAYOUT_IDS.map((id) => html`<td data-layout="${id}">${c.sends[id]}</td>`)}</tr>`)}</tbody></table></div>
<p>${d.controls.stick}</p>
</div></section>`;
};

const status = (d: Dictionary, facts: SiteFacts, repo: (path: string) => string): Markup => html`<section class="band status" id="status" aria-labelledby="status-title"><div class="wrap">
<div class="intro"><h2 id="status-title">${d.status.title}</h2><p class="version">${fill(d.status.version, { version: facts.version })}</p></div>
<div class="columns">
${([['works', d.status.worksList], ['rough', d.status.roughList], ['planned', d.status.plannedList]] as const).map(([id, list]) => html`<div class="${id}"><h3>${d.status[id]}</h3><ul>${list.map((t) => html`<li>${t}</li>`)}</ul></div>`)}
</div>
<p>${d.status.note} <a href="${repo('docs/ROADMAP.md')}">${d.status.more}</a></p>
</div></section>`;

const help = (d: Dictionary, facts: SiteFacts): Markup => html`<section class="band help" id="help" aria-labelledby="help-title"><div class="wrap split">
<div><h2 id="help-title">${d.help.title}</h2><p><a class="button" href="${facts.repository}/issues">${d.help.report}</a></p></div>
<div class="answers">${d.help.items.map(([q, a], i) => html`<details${i === 0 ? raw(' open') : ''}><summary>${q}</summary><p>${a}</p></details>`)}</div>
</div></section>`;

const footer = (d: Dictionary, repo: (path: string) => string): Markup => html`<footer>
${art('path', 2400, 1000)}
<div class="wrap split"><div><h2>${d.legal.title}</h2><p>${d.legal.text}</p><p>${d.legal.data}</p><p>${d.legal.art}</p><p>${d.legal.homebrew}</p></div>
<div><h3>${d.legal.credits}</h3><p>${d.legal.creditsText}</p>
<p><a href="${repo('docs/ATTRIBUTION.md')}">${d.legal.allCredits}</a><br><a href="${repo('LICENSE')}">${d.legal.license}</a></p></div></div></footer>`;

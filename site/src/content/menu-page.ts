// SPDX-License-Identifier: GPL-3.0-or-later
// The port's own menu as a working copy, its button combinations, and what each button sends.

import { pad } from './art.ts';
import { CONTROLS, LAYOUT_IDS } from './controls.ts';
import type { Dictionary } from './dictionary.ts';
import { html, raw, type Markup } from './html.ts';
import type { LanguageCode } from './languages.ts';
import { COMBOS, MENU, type MenuRow } from './menu.ts';
import { cover, type PageContext, type PageParts } from './shell.ts';

export const menuPage = ({ d, language }: PageContext): PageParts => ({
  title: `${d.nav.menu} | ${d.meta.site}`,
  description: d.meta.menu,
  data: { closed: d.menu.closed },
  main: html`${cover({
    capture: 'sword', alt: d.captures.sword, title: d.menu.title, text: d.menu.text,
    sections: [['screen', d.menu.pages], ['combos', d.menu.combosTitle], ['controls', d.nav.controls]],
  })}
${screen(d, language.code)}
${controls(d)}`,
});

const keys = (buttons: readonly string[]): Markup =>
  html`<span class="keys">${buttons.map((b) => html`<kbd${b.length > 1 ? raw(' class="wide"') : ''}>${b}</kbd>`)}</span>`;

const screen = (d: Dictionary, code: LanguageCode): Markup => {
  const l = code === 'es' ? 1 : 0;
  const row = (r: MenuRow) => {
    const start = r.start ?? 0;
    return html`<li data-values="${JSON.stringify(r.values.map((v) => v[l]))}" data-at="${start}"${r.later ? raw(' data-later') : ''}>
<i>${r.values.length > 1 ? (r.later ? '!' : '+') : ''}</i><span>${r.label[l]}</span><b>${r.values[start]?.[l] ?? ''}</b><em>${r.chip ?? ''}</em></li>`;
  };
  return html`<section class="band" id="screen" aria-label="${d.menu.screen}"><div class="wrap">
<div class="try" hidden><button type="button" class="hold">${keys(COMBOS.menu)}<span>${d.menu.hold}</span></button><p>${d.menu.try}</p></div>
<div class="console">
<div class="osd" role="group" aria-label="${d.menu.screen}">
<p class="osd-title"><span>${l ? 'Ajustes de ngb-switch' : 'ngb-switch settings'}</span></p>
<div class="tabs" role="tablist" aria-label="${d.menu.pages}">${MENU.map((p, i) => html`<button type="button" role="tab" id="tab-${p.id}" aria-controls="page-${p.id}" aria-selected="${String(i === 0)}">${p.name[l]}</button>`)}</div>
${MENU.map((p, i) => html`<ul class="rows" role="tabpanel" tabindex="0" id="page-${p.id}" aria-labelledby="tab-${p.id}"${i ? raw(' data-idle') : ''}>${p.rows.map(row)}</ul>`)}
<p class="legend"><span class="now">+ ${d.menu.now}</span> <span class="later">! ${d.menu.later}</span></p>
</div>
<div class="explain">
${MENU.map((p, i) => html`<div data-explains="page-${p.id}"${i ? raw(' data-idle') : ''}><h3>${p.name[l]}</h3>
${p.id === 'lab' ? html`<p>${d.menu.lab}</p>` : p.id === 'info' ? html`<p>${d.menu.info}</p>` : ''}
<dl>${p.rows.map((r, n) => r.help && html`<div data-row="${n}"><dt>${r.label[l]}</dt><dd>${d.menu.help[r.help]}</dd></div>`)}</dl></div>`)}
<p class="fine">${d.menu.english}</p>
</div></div>
</div></section>
<section class="band" id="combos" aria-labelledby="combos-title"><div class="wrap">
<h2 id="combos-title">${d.menu.combosTitle}</h2>
<ul class="combos">${(Object.keys(COMBOS) as (keyof typeof COMBOS)[]).map((id) => html`<li>${keys(COMBOS[id])}<div><strong>${d.menu.combos[id][0]}</strong><p>${d.menu.combos[id][1]}</p></div></li>`)}</ul>
</div></section>`;
};

const controls = (d: Dictionary): Markup => {
  const names = { xbox: [d.controls.xbox, d.controls.xboxText], switch: [d.controls.switch, d.controls.switchText], classic: [d.controls.classic, d.controls.classicText] } as const;
  const labels = new Map(CONTROLS.map((c) => [c.id, { button: c.button, sends: c.sends.xbox }]));
  return html`<section class="band controls" id="controls" aria-labelledby="controls-title"><div class="wrap">
<h2 id="controls-title">${d.controls.title}</h2><p class="big">${d.controls.text}</p>
<fieldset class="layouts"><legend>${d.controls.pick}</legend>
${LAYOUT_IDS.map((id, i) => html`<label><input type="radio" name="layout" value="${id}"${i === 0 ? raw(' checked') : ''}><strong>${names[id][0]}</strong><span>${names[id][1]}</span></label>`)}</fieldset>
${pad(labels, d.controls.padAlt)}
<div class="scroll"><table><caption>${d.controls.table}</caption>
<thead><tr><th scope="col">${d.controls.on}</th>${LAYOUT_IDS.map((id) => html`<th scope="col">${names[id][0]}</th>`)}</tr></thead>
<tbody>${CONTROLS.map((c) => html`<tr data-control-row="${c.id}"><th scope="row">${c.button}</th>${LAYOUT_IDS.map((id) => html`<td data-layout="${id}">${c.sends[id]}</td>`)}</tr>`)}</tbody></table></div>
<p>${d.controls.stick}</p>
</div></section>`;
};

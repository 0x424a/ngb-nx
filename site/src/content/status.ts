// SPDX-License-Identifier: GPL-3.0-or-later
// Where the port stands, and the questions people ask.

import { fill } from './dictionary-fill.ts';
import { html, raw, type Markup } from './html.ts';
import { cover, type PageContext, type PageParts } from './shell.ts';

export const status = (c: PageContext): PageParts => {
  const { d } = c;
  return {
    title: `${d.nav.status} | ${d.meta.site}`,
    description: d.meta.status,
    main: html`${cover({
      capture: 'cave', alt: '', title: d.status.title, text: `${d.about.title} ${d.about.text}`,
      sections: [['state', d.nav.status], ['help', d.help.title]],
    })}
${state(c)}
${help(c)}`,
  };
};

const state = ({ d, facts, repo }: PageContext): Markup => html`<section class="band" id="state" aria-label="${d.nav.status}"><div class="wrap">
<p class="version">${fill(d.status.version, { version: facts.version })}</p>
<div class="columns">
${([['works', d.status.worksList], ['rough', d.status.roughList], ['planned', d.status.plannedList]] as const).map(([id, list]) => html`<div class="${id}"><h2>${d.status[id]}</h2><ul>${list.map((t) => html`<li>${t}</li>`)}</ul></div>`)}
</div>
<p>${d.status.note} <a href="${repo('docs/ROADMAP.md')}">${d.status.more}</a></p>
</div></section>`;

const help = ({ d, facts }: PageContext): Markup => html`<section class="band help" id="help" aria-labelledby="help-title"><div class="wrap">
<h2 id="help-title">${d.help.title}</h2>
<div class="answers">${d.help.items.map(([q, a], i) => html`<details${i === 0 ? raw(' open') : ''}><summary>${q}</summary><p>${a}</p></details>`)}</div>
<p><a class="button" href="${facts.repository}/issues">${d.help.report}</a></p>
</div></section>`;

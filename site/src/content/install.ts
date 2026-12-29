// SPDX-License-Identifier: GPL-3.0-or-later
// Three steps: the disc, the game program, the SD card. The first one is the installer itself (src/ui/installer.ts).

import { COMMANDS, DEFAULT_DISC } from './commands.ts';
import type { Dictionary } from './dictionary.ts';
import { fill } from './dictionary-fill.ts';
import { html, type Markup } from './html.ts';
import { cover, type PageContext, type PageParts } from './shell.ts';

const MAC_UNZIP = 'unzip -o ~/Downloads/ngb-nx-sd.zip \\\n  -d /Volumes/SDCARD';

/** The texts the scripts need. The rest is already in the HTML. */
export const installTexts = (d: Dictionary) => ({
  hero: d.hero, check: d.check, pack: d.pack, faults: d.faults, install: d.install, copied: d.program.copied,
  layouts: { xbox: d.controls.xbox, switch: d.controls.switch, classic: d.controls.classic },
});
export type InstallTexts = ReturnType<typeof installTexts>;

export const install = (c: PageContext): PageParts => {
  const { d } = c;
  return {
    title: `${d.nav.install} | ${d.meta.site}`,
    description: d.meta.description,
    data: installTexts(d),
    main: html`${cover({
      capture: 'waterfall', alt: d.captures.waterfall, title: d.nav.install, text: d.hero.lede,
      sections: [['disc', d.hero.checkTitle], ['program', d.nav.program], ['copy', d.nav.copy]],
    })}
${disc(d)}
${program(c)}
${card(d)}`,
  };
};

const step = (id: string, number: number, title: string, about: Markup, work: Markup): Markup => html`<section class="step" id="${id}" aria-labelledby="${id}-title"><div class="wrap">
<div class="step-about"><p class="number" aria-hidden="true">${number}</p><h2 id="${id}-title">${title}</h2>${about}</div>
<div class="step-work">${work}</div>
</div></section>`;

const disc = (d: Dictionary): Markup => step('disc', 1, d.hero.checkTitle,
  html`<p>${d.hero.note} <a href="#program">${d.hero.noteLink}</a></p>`,
  html`<div id="stage" data-over="${d.hero.dropNow}"><noscript><p class="slip">${d.hero.noScript}</p></noscript></div>`);

const command = (d: Dictionary, title: string, id: string, text: string): Markup => html`<div class="command">
<h3>${title}</h3>
<button type="button" class="quiet" data-copy="${id}" hidden>${d.program.copy}</button>
<pre tabindex="0"><code id="${id}">${text}</code></pre></div>`;

const program = ({ d, facts, repo }: PageContext): Markup => {
  const values = { repository: facts.repository, folder: facts.repository.split('/').at(-1)!, disc: DEFAULT_DISC };
  return step('program', 2, d.program.title,
    html`<p>${d.program.text}</p>
<h3>${d.program.needs}</h3>
<ul class="plain"><li>${d.program.needComputer}</li><li>${d.program.needTools}</li><li>${d.program.needSpace}</li></ul>`,
    html`<aside class="notice"><h3>${d.program.firstTitle}</h3><p>${d.program.firstText}</p></aside>
<p class="field" hidden><label for="disc-path">${d.program.path}</label>
<input id="disc-path" type="text" value="${DEFAULT_DISC}" spellcheck="false" autocapitalize="off" autocomplete="off" aria-describedby="disc-path-help">
<small id="disc-path-help">${d.program.pathHelp}</small></p>
${command(d, d.program.stepGet, 'cmd-get', fill(COMMANDS.get, values))}
${command(d, d.program.stepCheck, 'cmd-check', fill(COMMANDS.check, values))}
${command(d, d.program.stepBuild, 'cmd-build', fill(COMMANDS.build, values))}
<p><a href="${repo('docs/USER_GUIDE.md')}">${d.program.guide}</a></p>`);
};

const card = (d: Dictionary): Markup => {
  const t = d.copy.tree;
  const rows: [string, string][] = [
    ['ngb-switch.nro', t.program], ['settings.toml', t.settings], ['game/', t.game], ['saves/', t.saves], ['cache/', t.cache], ['logs/', t.logs],
  ];
  return step('copy', 3, d.copy.title,
    html`<figure class="tree"><figcaption>${d.copy.treeTitle}</figcaption><p class="path">switch/ngb-nx/</p>
<dl>${rows.map(([name, text]) => html`<div><dt>${name}</dt><dd>${text}</dd></div>`)}</dl></figure>`,
    html`<ol class="steps">${Object.values(d.copy.steps).map(([title, text]) => html`<li><h3>${title}</h3><p>${text}</p></li>`)}</ol>
<div class="mac"><p>${d.copy.mac}</p>
<div class="command"><button type="button" class="quiet" data-copy="cmd-unzip" hidden>${d.program.copy}</button><pre tabindex="0"><code id="cmd-unzip">${MAC_UNZIP}</code></pre></div></div>`);
};

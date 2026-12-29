// SPDX-License-Identifier: GPL-3.0-or-later
// What the installer shows in each state. Pure functions from state to markup.

import { fill } from '../content/dictionary-fill.ts';
import { html, type Markup } from '../content/html.ts';
import type { InstallTexts } from '../content/install.ts';
import type { FaultCode } from '../core/errors.ts';
import { GAME_LANGUAGES, LAYOUTS, MENU_LANGUAGES, type Choices } from '../core/settings.ts';
import { formatBytes } from './format.ts';
import type { Program, State } from './state.ts';

export interface Abilities {
  readonly folders: boolean;
  readonly card: boolean;
}
export interface ViewContext {
  readonly texts: InstallTexts;
  readonly language: string;
  readonly can: Abilities;
  readonly choices: Choices;
  readonly downloadUrl: string | null;
}

export const ZIP_NAMES = { 'first-install': 'ngb-nx-sd.zip', update: 'ngb-nx-update.zip' } as const;

export function view(state: State, c: ViewContext): Markup {
  switch (state.at) {
    case 'idle':
      return idle(c);
    case 'reading':
      return slip(html`${heading(c.texts.check.reading)}<p>${c.texts.check.readingText}</p><div class="bar endless" role="progressbar" aria-label="${c.texts.check.reading}"><i></i></div>`);
    case 'checked':
      return checked(state, c);
    case 'update':
      return update(state, c);
    case 'packing':
      return packing(state, c);
    case 'done':
      return done(state, c);
    case 'failed':
      return failed(state, c);
  }
}

const slip = (inside: Markup, tone = ''): Markup => html`<div class="slip ${tone}">${inside}</div>`;
const heading = (text: string): Markup => html`<h3 tabindex="-1" data-focus>${text}</h3>`;
const button = (act: string, text: string, kind = ''): Markup => html`<button type="button" class="button ${kind}" data-act="${act}">${text}</button>`;
const link = (act: string, text: string): Markup => html`<button type="button" class="quiet" data-act="${act}">${text}</button>`;
const picker = (pick: string, text: string, kind = '', folder = false): Markup =>
  html`<label class="button ${kind}"><input type="file" data-pick="${pick}" ${folder ? html`webkitdirectory` : ''}><span>${text}</span></label>`;

const idle = ({ texts: { hero }, can }: ViewContext): Markup => html`<div class="start">
<p class="drop">${hero.drop}</p>
<div class="actions">${picker('image', hero.pickImage, 'main')}${can.folders && picker('folder', hero.pickFolder, '', true)}</div>
<p class="hint">${hero.formats}</p>
<p>${link('update', hero.update)}</p></div>`;

function checked(state: Extract<State, { at: 'checked' }>, c: ViewContext): Markup {
  const { check } = c.texts;
  const { report } = state;
  const words = {
    match: [check.match, check.matchText], sections: [check.sections, check.sectionsText],
    other: [check.other, check.otherText], unknown: [check.unknown, check.unknownText],
  } as const;
  const [title, text] = words[report.verdict];
  const good = report.verdict === 'match' || report.verdict === 'sections';
  const values = {
    version: report.version, files: new Intl.NumberFormat(c.language).format(report.files), size: formatBytes(report.bytes, c.language),
    title: report.titleName || '?', regions: report.regions.join(', ') || check.noRegion,
  };
  return slip(html`${heading(title)}<p>${fill(text, values)}</p>
<details class="print"><summary>${check.fingerprint}</summary><code>${report.sha256}</code></details>
${state.accepted
    ? html`${options(state.program, state.programFault, c)}${places(c, report.bytes + (state.program?.size ?? 0))}<p class="foot">${link('reset', check.another)}</p>`
    : html`<div class="actions">${button('reset', check.another, 'main')}${button('accept', check.anyway)}</div>`}`, good ? 'good' : 'warn');
}

const programRow = (program: Program | null, fault: FaultCode | null, c: ViewContext, none: string, pick: string): Markup => {
  const { pack, faults } = c.texts;
  return html`<div class="program-row"><div>${program
    ? html`<p>${fill(pack.programReady, { name: program.name, size: formatBytes(program.size, c.language) })}</p>${!program.isGameBuild && html`<p class="warning">${pack.programOdd}</p>`}`
    : html`<p>${none}</p>`}${fault && html`<p class="warning" role="alert">${faults[fault]}</p>`}</div>
${program ? link('drop-program', pack.programRemove) : picker('program', pick, 'small')}</div>`;
};

function options(program: Program | null, fault: FaultCode | null, c: ViewContext): Markup {
  const { pack } = c.texts;
  const names = new Intl.DisplayNames(c.language, { type: 'language' });
  const codes: Record<string, string> = {
    english: 'en', japanese: 'ja', german: 'de', french: 'fr', spanish: 'es', italian: 'it', korean: 'ko', chinese_trad: 'zh-Hant', portuguese: 'pt', en: 'en', es: 'es',
  };
  const languageName = (id: string) => (id === 'auto' ? pack.sameAsConsole : (names.of(codes[id]!) ?? id));
  const layouts = c.texts.layouts;
  const select = (name: keyof Choices, label: string, ids: readonly string[], text: (id: string) => string) =>
    html`<label>${label}<select data-choice="${name}">${ids.map((id) => html`<option value="${id}" ${c.choices[name] === id ? html`selected` : ''}>${text(id)}</option>`)}</select></label>`;
  return html`<h4>${pack.program}</h4>${programRow(program, fault, c, pack.programNone, pack.programAdd)}
<details class="settings"><summary>${pack.settings}</summary><div class="fields">
${select('gameLanguage', pack.gameLanguage, GAME_LANGUAGES, languageName)}
${select('menuLanguage', pack.menuLanguage, MENU_LANGUAGES, languageName)}
${select('layout', pack.layout, LAYOUTS, (id) => layouts[id as keyof typeof layouts])}
<label class="tick"><input type="checkbox" data-choice="skipIntro" ${c.choices.skipIntro ? html`checked` : ''}>${pack.skipIntro}</label></div></details>`;
}

const places = ({ texts: { pack }, can, language }: ViewContext, bytes: number): Markup => html`<div class="places">
<div>${button('zip', pack.toZip, 'main')}<p>${fill(pack.toZipText, { size: formatBytes(bytes, language) })}</p></div>
${can.card && html`<div>${button('card', pack.toCard)}<p>${pack.toCardText}</p></div>`}</div>`;

const update = (state: Extract<State, { at: 'update' }>, c: ViewContext): Markup => {
  const { pack } = c.texts;
  return slip(html`${heading(pack.updateTitle)}<p>${pack.updateText}</p>
${programRow(state.program, state.programFault, c, '', pack.updatePick)}
${state.program && places(c, state.program.size)}<p class="foot">${link('reset', pack.back)}</p>`);
};

const packing = (state: Extract<State, { at: 'packing' }>, { texts: { pack } }: ViewContext): Markup => {
  const title = state.place === 'card' ? pack.workingCard : pack.working;
  return slip(html`${heading(title)}
<div class="bar" role="progressbar" aria-label="${title}" aria-valuemin="0" aria-valuemax="100" aria-valuenow="0"><i></i></div>
<p class="amount"><strong data-live="percent">0 %</strong> <span data-live="amount"></span> <span data-live="left"></span></p>
<p class="now" data-live="file" aria-hidden="true"></p>
<p class="foot">${pack.keepOpen} ${link('stop', pack.stop)}</p>`);
};

const done = (state: Extract<State, { at: 'done' }>, c: ViewContext): Markup => {
  const { pack } = c.texts;
  const card = state.place === 'card';
  return slip(html`${heading(card ? pack.doneCard : pack.doneZip)}<p>${card ? pack.doneCardText : pack.doneZipText}</p>
${state.download && c.downloadUrl && html`<p><a class="button main" data-download href="${c.downloadUrl}" download="${ZIP_NAMES[state.scope]}">${pack.download}</a></p>
<p class="hint">${fill(pack.downloadText, { size: formatBytes(state.download.size, c.language) })}</p>`}
${!state.hasProgram && html`<p class="warning">${pack.missing} <a href="#program">${pack.missingLink}</a></p>`}
<p class="foot"><a href="#copy">${pack.next}</a> ${link('reset', pack.again)}</p>`, 'good');
};

const failed = (state: Extract<State, { at: 'failed' }>, { texts: { pack, check, faults } }: ViewContext): Markup => slip(html`${heading(faults.title)}
<p>${faults[state.code]}</p>${state.detail && html`<p class="now">${state.detail}</p>`}
<div class="actions">${state.from && button('retry', pack.retry, 'main')}${button('reset', check.another, state.from ? '' : 'main')}</div>`, 'warn');

// SPDX-License-Identifier: GPL-3.0-or-later
// Writes index.html and one page per language next to this folder, for Vite to build. They are git-ignored.

import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { LANGUAGES } from '../src/content/languages.ts';
import { renderPage } from '../src/content/page.ts';

const site = new URL('../', import.meta.url);
const { version, repository } = JSON.parse(readFileSync(new URL('src/repo-data.json', site), 'utf8')) as {
  version: string;
  repository: string;
};
/** Where the page is published. Only used for absolute links in the head. */
const address = process.env['SITE_ADDRESS'] ?? 'https://0x424a.github.io/ngb-switch/';

for (const language of LANGUAGES) {
  const file = new URL(language.page, site);
  mkdirSync(new URL('./', file), { recursive: true });
  writeFileSync(file, renderPage(language.code, { version, repository, address }));
}

// The fonts are served with the page, so their licences are too.
const fonts = ['@fontsource-variable/sofia-sans', '@fontsource-variable/sofia-sans-extra-condensed', '@fontsource/dela-gothic-one', '@fontsource/vt323'];
const licences = fonts.map((name) => `${name}\n\n${readFileSync(new URL(`node_modules/${name}/LICENSE`, site), 'utf8')}`);
writeFileSync(new URL('public/font-licences.txt', site), licences.join('\n\n----\n\n'));

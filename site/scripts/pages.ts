// SPDX-License-Identifier: GPL-3.0-or-later
// Writes every page in every language next to this folder, for Vite to build. They are git-ignored.

import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { LANGUAGES } from '../src/content/languages.ts';
import { renderPage } from '../src/content/page.ts';
import { PAGES, pathOf } from '../src/content/pages.ts';
import { SITE_ADDRESS } from './repository.ts';

const site = new URL('../', import.meta.url);
const { version, repository } = JSON.parse(readFileSync(new URL('src/repo-data.json', site), 'utf8')) as {
  version: string;
  repository: string;
};
for (const language of LANGUAGES) {
  for (const page of PAGES) {
    const file = new URL(`${pathOf(language, page)}index.html`, site);
    mkdirSync(new URL('./', file), { recursive: true });
    writeFileSync(file, renderPage(language.code, page.id, { version, repository, address: SITE_ADDRESS }));
  }
}

// The fonts are served with the page, so their licences are too.
const fonts = ['@fontsource-variable/sofia-sans', '@fontsource-variable/sofia-sans-extra-condensed', '@fontsource/dela-gothic-one', '@fontsource/vt323'];
const licences = fonts.map((name) => `${name}\n\n${readFileSync(new URL(`node_modules/${name}/LICENSE`, site), 'utf8')}`);
writeFileSync(new URL('public/font-licences.txt', site), licences.join('\n\n----\n\n'));

// SPDX-License-Identifier: GPL-3.0-or-later
// The pages of the site, the same in every language, and the addresses between them.

import type { Language } from './languages.ts';

export const PAGES = [
  { id: 'home', folder: '' },
  { id: 'install', folder: 'install/' },
  { id: 'menu', folder: 'menu/' },
  { id: 'status', folder: 'status/' },
] as const;

export type Page = (typeof PAGES)[number];
export type PageId = Page['id'];
export const pageOf = (id: PageId): Page => PAGES.find((p) => p.id === id)!;

/** Where a page lives below the site's address, such as `es/install/`. */
export const pathOf = (language: Pick<Language, 'folder'>, page: Pick<Page, 'folder'>): string => language.folder + page.folder;

/** From a page back up to the site's address: `./` for the first page, `../../` for `es/install/`. */
export const upFrom = (path: string): string => '../'.repeat(path.split('/').length - 1) || './';

/** The site was one long page once. Links to its sections still have to arrive. */
export const OLD_SECTIONS: Readonly<Record<string, string>> = {
  install: 'install/', program: 'install/#program', copy: 'install/#copy', menu: 'menu/', controls: 'menu/#controls',
  status: 'status/', help: 'status/#help',
};

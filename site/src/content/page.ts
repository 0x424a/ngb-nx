// SPDX-License-Identifier: GPL-3.0-or-later
// Every page as HTML, one file per page and language. Everything a visitor should read is here, so the guide works
// without scripts. src/ui brings the installer, the menu and the pad to life.

import { DICTIONARIES } from './dictionary.ts';
import { home } from './home.ts';
import { install } from './install.ts';
import { languageOf, type LanguageCode } from './languages.ts';
import { menuPage } from './menu-page.ts';
import { pageOf, type PageId } from './pages.ts';
import { contextOf, shell, type PageContext, type PageParts, type SiteFacts } from './shell.ts';
import { status } from './status.ts';

const TEMPLATES: Readonly<Record<PageId, (c: PageContext) => PageParts>> = { home, install, menu: menuPage, status };

export function renderPage(code: LanguageCode, id: PageId, facts: SiteFacts): string {
  const context = contextOf(DICTIONARIES[code], languageOf(code), pageOf(id), facts);
  return shell(context, TEMPLATES[id](context));
}

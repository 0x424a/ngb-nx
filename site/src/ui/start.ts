// SPDX-License-Identifier: GPL-3.0-or-later
// What the script of every page does first.

import { betterPage, startLanguageMenu } from './language.ts';

export const find = <T extends HTMLElement>(selector: string): T => document.querySelector<T>(selector)!;
export const pageData = <T>(): T => JSON.parse(find('#data').textContent!) as T;

export function start(): void {
  document.documentElement.classList.add('js');
  startLanguageMenu();
  const better = betterPage();
  if (!better) return;
  const section = document.getElementById(location.hash.slice(1))?.id;
  location.replace(section ? `${better}#${section}` : better);
}

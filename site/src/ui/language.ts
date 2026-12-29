// SPDX-License-Identifier: GPL-3.0-or-later
// The language menu, and the one time the site picks a language by itself.

import { LANGUAGES, type Language } from '../content/languages.ts';

const KEY = 'ngb-switch-language';

/** The first visit follows the browser's language. After that the player's own choice counts. */
export function pickLanguage(wanted: readonly string[], stored: string | null): Language | null {
  const chosen = LANGUAGES.find((l) => l.code === stored);
  if (chosen) return chosen;
  for (const tag of wanted) {
    const base = tag.toLowerCase().split('-')[0];
    const match = LANGUAGES.find((l) => l.code.toLowerCase().split('-')[0] === base);
    if (match) return match;
  }
  return null;
}

const remember = (code: string) => {
  try {
    localStorage.setItem(KEY, code);
  } catch {
    // storage can be off; the links still work
  }
};

export function startLanguageMenu(): void {
  const menu = document.querySelector<HTMLDetailsElement>('.languages')!;
  menu.addEventListener('click', (e) => {
    const code = (e.target as Element).closest<HTMLElement>('[data-language]')?.dataset['language'];
    if (code) remember(code);
  });
  menu.addEventListener('keydown', (e) => {
    if (e.key !== 'Escape' || !menu.open) return;
    menu.open = false;
    menu.querySelector('summary')!.focus();
  });
  document.addEventListener('click', (e) => {
    if (!menu.contains(e.target as Node)) menu.open = false;
  });
}

/** This page in the visitor's language, or null to stay. Only the English pages, the default ones, send people on. */
export function betterPage(): string | null {
  if (document.documentElement.lang !== 'en') return null;
  let stored: string | null;
  try {
    stored = localStorage.getItem(KEY);
  } catch {
    return null; // it could not remember a choice either, and would send people on every time
  }
  const target = pickLanguage(navigator.languages, stored);
  if (!target || target.code === 'en') return null;
  remember(target.code);
  return document.querySelector<HTMLAnchorElement>(`[data-language="${target.code}"]`)!.href;
}

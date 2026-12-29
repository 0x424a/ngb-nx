// SPDX-License-Identifier: GPL-3.0-or-later
// Small helpers for the guide: the button map, the commands, and the language choice.

import { CONTROLS, type LayoutId } from '../content/controls.ts';
import { fill } from '../content/dictionary-fill.ts';
import { LANGUAGES } from '../content/languages.ts';

export function startControls(section: HTMLElement): void {
  const show = (layout: LayoutId) => {
    section.dataset['layout'] = layout;
    for (const control of CONTROLS) {
      const spot = section.querySelector(`[data-control="${control.id}"]`)!;
      spot.querySelector('.sends')!.textContent = control.sends[layout];
      spot.classList.toggle('moved', control.sends[layout] !== control.sends.xbox);
    }
  };
  section.addEventListener('change', (e) => show((e.target as HTMLInputElement).value as LayoutId));
  show(section.querySelector<HTMLInputElement>('[name="layout"]:checked')!.value as LayoutId);
}

/** Quotes a path for a POSIX shell, and leaves a leading ~/ outside so it still means the home folder. */
export function shellPath(path: string): string {
  const [, home, rest] = /^(~\/)?(.*)$/s.exec(path.trim())!;
  return (home ?? '') + (/^[\w./:@%+=,-]*$/.test(rest!) ? rest! : `'${rest!.replace(/'/g, `'\\''`)}'`);
}

export function startCommands(section: HTMLElement, commands: Readonly<Record<string, string>>, initial: string): void {
  const input = section.querySelector<HTMLInputElement>('#disc-path')!;
  input.closest<HTMLElement>('.field')!.hidden = false;
  input.addEventListener('input', () => {
    const disc = shellPath(input.value || initial);
    for (const [id, text] of Object.entries(commands)) section.querySelector(`#cmd-${id}`)!.textContent = fill(text, { disc });
  });
}

/** Balanced lines leave a wide empty box. The cut across the title should end where the words do. */
export function fitTitle(title: HTMLElement): void {
  const words = title.querySelector('.whole')!;
  const fit = () => {
    title.style.width = '';
    title.style.width = `${Math.ceil(words.getBoundingClientRect().width) + 1}px`;
  };
  void document.fonts.ready.then(fit);
  window.addEventListener('resize', fit);
}

export function startCopyButtons(copied: string): void {
  for (const button of document.querySelectorAll<HTMLButtonElement>('[data-copy]')) {
    const label = button.textContent;
    let timer = 0;
    button.hidden = !navigator.clipboard;
    button.addEventListener('click', async () => {
      await navigator.clipboard.writeText(document.getElementById(button.dataset['copy']!)!.textContent!);
      button.textContent = copied;
      clearTimeout(timer);
      timer = window.setTimeout(() => (button.textContent = label), 1800);
    });
  }
}

const SECTIONS = ['install', 'program', 'copy', 'menu', 'controls', 'status', 'help'] as const;
const LANGUAGE_KEY = 'ngb-switch-language';

/** The first page visited follows the browser's language, once. After that the player's own choice counts. */
export function pickLanguage(wanted: readonly string[], stored: string | null): (typeof LANGUAGES)[number] | null {
  const chosen = LANGUAGES.find((l) => l.code === stored);
  if (chosen) return chosen;
  for (const tag of wanted) {
    const base = tag.toLowerCase().split('-')[0];
    const match = LANGUAGES.find((l) => l.code.toLowerCase().split('-')[0] === base);
    if (match) return match;
  }
  return null;
}

export function startLanguages(): void {
  const remember = (code: string) => {
    try {
      localStorage.setItem(LANGUAGE_KEY, code);
    } catch {
      // storage can be off; the links still work
    }
  };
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
  if (document.documentElement.lang !== 'en') return;
  let stored: string | null = null;
  try {
    stored = localStorage.getItem(LANGUAGE_KEY);
  } catch {
    return;
  }
  const target = pickLanguage(navigator.languages, stored);
  if (!target || target.code === 'en') return;
  remember(target.code);
  const section = SECTIONS.find((id) => `#${id}` === location.hash);
  location.replace(target.page.replace('index.html', '') + (section ? `#${section}` : ''));
}

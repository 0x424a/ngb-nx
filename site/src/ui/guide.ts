// SPDX-License-Identifier: GPL-3.0-or-later
// Small helpers for the guide: the button map, the commands and the copy buttons.

import { CONTROLS, type LayoutId } from '../content/controls.ts';
import { fill } from '../content/dictionary-fill.ts';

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

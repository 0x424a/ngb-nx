// SPDX-License-Identifier: GPL-3.0-or-later
// Writes the player's first choices into the port's own default settings file (src/settings/default_settings.toml).

export const MENU_LANGUAGES = ['auto', 'en', 'es'] as const;
export const GAME_LANGUAGES = [
  'auto', 'english', 'japanese', 'german', 'french', 'spanish', 'italian', 'korean', 'chinese_trad', 'portuguese',
] as const;
export const LAYOUTS = ['xbox', 'switch', 'classic'] as const;

export interface Choices {
  readonly menuLanguage: (typeof MENU_LANGUAGES)[number];
  readonly gameLanguage: (typeof GAME_LANGUAGES)[number];
  readonly layout: (typeof LAYOUTS)[number];
  readonly skipIntro: boolean;
}

export const DEFAULT_CHOICES: Choices = { menuLanguage: 'auto', gameLanguage: 'auto', layout: 'xbox', skipIntro: false };

export function applyChoices(template: string, choices: Choices): string {
  return [
    ['general', 'language', quote(choices.menuLanguage)],
    ['general', 'game_language', quote(choices.gameLanguage)],
    ['general', 'skip_intro', String(choices.skipIntro)],
    ['input', 'layout_preset', quote(choices.layout)],
  ].reduce((text, [section, key, value]) => setValue(text, section!, key!, value!), template);
}

const quote = (value: string) => `"${value}"`;

/** Replaces one value and leaves every comment and other line alone. Throws if the port's template has changed. */
function setValue(text: string, section: string, key: string, value: string): string {
  const lines = text.split('\n');
  let current = '';
  for (let i = 0; i < lines.length; i++) {
    const header = /^\[([\w.]+)\]/.exec(lines[i]!);
    if (header) current = header[1]!;
    else if (current === section && lines[i]!.startsWith(`${key} = `)) {
      lines[i] = `${key} = ${value}`;
      return lines.join('\n');
    }
  }
  throw new Error(`the default settings file has no [${section}] ${key}`);
}

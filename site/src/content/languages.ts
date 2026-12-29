// SPDX-License-Identifier: GPL-3.0-or-later
export const LANGUAGES = [
  { code: 'en', name: 'English', folder: '' },
  { code: 'es', name: 'Español', folder: 'es/' },
  { code: 'ja', name: '日本語', folder: 'ja/' },
  { code: 'pt-BR', name: 'Português', folder: 'pt-br/' },
  { code: 'fr', name: 'Français', folder: 'fr/' },
  { code: 'de', name: 'Deutsch', folder: 'de/' },
] as const;

export type Language = (typeof LANGUAGES)[number];
export type LanguageCode = Language['code'];
export const languageOf = (code: LanguageCode): Language => LANGUAGES.find((l) => l.code === code)!;

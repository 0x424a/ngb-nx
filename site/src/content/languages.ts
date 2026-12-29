// SPDX-License-Identifier: GPL-3.0-or-later
export const LANGUAGES = [
  { code: 'en', name: 'English', page: 'index.html' },
  { code: 'es', name: 'Español', page: 'es/index.html' },
  { code: 'ja', name: '日本語', page: 'ja/index.html' },
  { code: 'pt-BR', name: 'Português', page: 'pt-br/index.html' },
  { code: 'fr', name: 'Français', page: 'fr/index.html' },
  { code: 'de', name: 'Deutsch', page: 'de/index.html' },
] as const;

export type LanguageCode = (typeof LANGUAGES)[number]['code'];

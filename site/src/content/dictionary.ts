// SPDX-License-Identifier: GPL-3.0-or-later
// All words the page shows live in src/texts, one file per language. English sets the shape: the compiler refuses a
// language with a missing text, and tests/page.test.ts one with an extra text or a lost {placeholder}.
// Statements about the port come from this repository's code and docs. Change them together.

import de from '../texts/de.json' with { type: 'json' };
import en from '../texts/en.json' with { type: 'json' };
import es from '../texts/es.json' with { type: 'json' };
import fr from '../texts/fr.json' with { type: 'json' };
import ja from '../texts/ja.json' with { type: 'json' };
import ptBR from '../texts/pt-br.json' with { type: 'json' };
import type { LanguageCode } from './languages.ts';

export type Dictionary = typeof en;

export const DICTIONARIES: Readonly<Record<LanguageCode, Dictionary>> = { en, es, ja, 'pt-BR': ptBR, fr, de };

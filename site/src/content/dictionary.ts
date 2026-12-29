// SPDX-License-Identifier: GPL-3.0-or-later
// The compiler holds every language to the shape of English: a missing or extra text does not build.

import type { LanguageCode } from './languages.ts';
import { de } from './de.ts';
import { en } from './en.ts';
import { es } from './es.ts';
import { fr } from './fr.ts';
import { ja } from './ja.ts';
import { ptBR } from './pt-br.ts';

type Widen<T> = T extends string ? string : { readonly [K in keyof T]: Widen<T[K]> };
export type Dictionary = Widen<typeof en>;

export const DICTIONARIES: Readonly<Record<LanguageCode, Dictionary>> = { en, es, ja, 'pt-BR': ptBR, fr, de };

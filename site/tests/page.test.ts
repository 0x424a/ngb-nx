// SPDX-License-Identifier: GPL-3.0-or-later
import { readFileSync } from 'node:fs';
import { describe, expect, it } from 'vitest';
import { DICTIONARIES } from '../src/content/dictionary.ts';
import { LANGUAGES } from '../src/content/languages.ts';
import { MENU } from '../src/content/menu.ts';
import { renderPage } from '../src/content/page.ts';
import { OLD_SECTIONS, PAGES, pathOf, upFrom } from '../src/content/pages.ts';
import { formatBytes, formatTime, TimeLeft } from '../src/ui/format.ts';
import { shellPath } from '../src/ui/guide.ts';
import { pickLanguage } from '../src/ui/language.ts';
import { next, type State } from '../src/ui/state.ts';

const facts = { version: '1.2.3', repository: 'https://github.com/0x424a/ngb-nx', address: 'https://example.org/' };

/** Every text of a dictionary with its path. */
function texts(value: unknown, path = ''): [string, string][] {
  if (typeof value === 'string') return [[path, value]];
  return Object.entries(value as object).flatMap(([key, v]) => texts(v, `${path}.${key}`));
}
const holes = (text: string) => (text.match(/\{\w+\}/g) ?? []).sort().join();

describe('languages', () => {
  const english = texts(DICTIONARIES.en);
  for (const { code } of LANGUAGES) {
    it(`${code} has every text, with the same placeholders`, () => {
      const own = texts(DICTIONARIES[code]);
      expect(own.map(([path]) => path)).toEqual(english.map(([path]) => path));
      own.forEach(([path, text], i) => {
        expect(text.trim() !== '' || path.startsWith('.install.lines'), path).toBe(true);
        expect(holes(text), path).toBe(holes(english[i]![1]));
      });
    });
    it(`${code} renders every page without holes or unescaped text`, () => {
      for (const { id } of PAGES) {
        const page = renderPage(code, id, facts);
        expect(page).toContain(`<html lang="${code}" data-page="${id}">`);
        expect(page.replace(/<script type="application\/json".*?<\/script>/s, '')).not.toMatch(/undefined|\[object|\{\w+\}/);
        expect(page).toContain('connect-src &#39;none&#39;');
        for (const tag of [/<title>(.*?)<\/title>/, /name="description" content="(.*?)"/]) {
          const text = tag.exec(page)![1]!;
          expect(text).toContain('Ninja Gaiden Black');
          expect(text).toContain('Nintendo Switch');
        }
      }
    });
  }
  it('follows the browser once, then the choice', () => {
    expect(pickLanguage(['es-MX', 'en'], null)?.code).toBe('es');
    expect(pickLanguage(['pt-PT'], null)?.code).toBe('pt-BR');
    expect(pickLanguage(['ko', 'fr-CA'], null)?.code).toBe('fr');
    expect(pickLanguage(['es'], 'en')?.code).toBe('en');
    expect(pickLanguage(['ko'], null)).toBeNull();
  });
});

describe('addresses', () => {
  const everywhere = LANGUAGES.flatMap((l) => PAGES.map((p) => [l.code, p.id, pathOf(l, p)] as const));
  it('links only to pages and sections that exist', () => {
    const pages = new Map(everywhere.map(([code, id, path]) => [path, renderPage(code, id, facts)]));
    for (const [path, page] of pages) {
      for (const [, href] of page.matchAll(/href="([.#][^"]*)"/g)) {
        const to = new URL(href!, `https://site/${path}`);
        const target = pages.get(to.pathname.slice(1));
        expect(target, `${path} -> ${href}`).toBeDefined();
        if (to.hash) expect(target, `${path} -> ${href}`).toContain(`id="${to.hash.slice(1)}"`);
      }
    }
    for (const address of Object.values(OLD_SECTIONS)) {
      const [path, id] = address.split('#');
      if (id) expect(pages.get(path!)).toContain(`id="${id}"`);
      else expect(pages.has(path!)).toBe(true);
    }
  });
  it('climbs back to the root', () => {
    expect(['', 'es/', 'es/install/'].map(upFrom)).toEqual(['./', '../', '../../']);
  });
});

describe('the menu copy', () => {
  // The labels come from the port itself, so a renamed or removed setting must show up here.
  const source = ['menu.cpp', 'loc.hpp', 'loc.cpp'].map((name) => {
    try {
      return readFileSync(new URL(`../../src/overlay/${name}`, import.meta.url), 'utf8');
    } catch {
      return '';
    }
  }).join('\n');
  it('uses the labels of src/overlay in both of its languages', () => {
    const missing = MENU.flatMap((p) => [p.name, ...p.rows.map((r) => r.label)]).flat()
      .filter((label) => !source.includes(`"${label}`));
    expect(missing).toEqual([]);
  });
});

describe('installer states', () => {
  const report = { verdict: 'match', titleName: '', regions: [], version: 5, sha256: '', files: 1, bytes: 1, imageBytes: 1 } as const;
  const walk = (...moves: Parameters<typeof next>[1][]) => moves.reduce<State>((s, m) => next(s, m, 'x.nro'), { at: 'idle' });
  const game = { do: 'reply', reply: { type: 'game', report } } as const;
  const fault = { do: 'reply', reply: { type: 'fault', code: 'noRoom', detail: '' } } as const;

  it('goes from disc to package', () => {
    const checked = walk({ do: 'read' }, game);
    expect(checked).toMatchObject({ at: 'checked', accepted: true });
    expect(walk({ do: 'read' }, game, { do: 'pack', place: 'zip' }, { do: 'reply', reply: { type: 'packed', download: null } }))
      .toMatchObject({ at: 'done', scope: 'first-install', hasProgram: false });
  });
  it('asks before it packs an unsupported copy', () => {
    const other = { do: 'reply', reply: { type: 'game', report: { ...report, verdict: 'other' } } } as const;
    expect(walk({ do: 'read' }, other)).toMatchObject({ accepted: false });
    expect(walk({ do: 'read' }, other, { do: 'accept' })).toMatchObject({ accepted: true });
  });
  it('keeps the disc when packing fails, and when the program file is wrong', () => {
    const failed = walk({ do: 'read' }, game, { do: 'pack', place: 'card' }, fault);
    expect(failed).toMatchObject({ at: 'failed', code: 'noRoom' });
    expect(next(failed, { do: 'retry' })).toMatchObject({ at: 'checked' });
    expect(walk({ do: 'read' }, game, fault)).toMatchObject({ at: 'checked', programFault: 'noRoom' });
  });
  it('ignores answers that come too late', () => {
    expect(walk(game)).toEqual({ at: 'idle' });
    expect(walk({ do: 'read' }, { do: 'reset' }, game)).toEqual({ at: 'idle' });
  });
});

it('writes sizes, times and paths a person can use', () => {
  expect(formatBytes(6_340_000_000, 'en')).toBe('6.34 GB');
  expect(formatBytes(6_340_000_000, 'es')).toBe('6,34 GB');
  expect(formatTime(61, { minutes: '{n} min', seconds: '{n} s' })).toBe('65 s');
  expect(formatTime(150, { minutes: '{n} min', seconds: '{n} s' })).toBe('3 min');
  const left = new TimeLeft();
  left.add(0, 0);
  expect(left.seconds(100)).toBeNull();
  left.add(4000, 20);
  expect(left.seconds(100)).toBeCloseTo(16);
  expect(shellPath('~/a b.iso')).toBe("~/'a b.iso'");
  expect(shellPath("$(rm -rf /)'")).toBe("'$(rm -rf /)'\\'''");
});

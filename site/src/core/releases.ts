// SPDX-License-Identifier: GPL-3.0-or-later
// Which release is this? Same verdicts as `tools/ngb verify-input`, from the same list (docs/known-hashes.md).

import { sha256 } from './bytes.ts';
import { readXbe, type XbeFacts } from './xbe.ts';

export interface KnownRelease {
  readonly region: string;
  readonly titleId: string;
  readonly version: number;
  readonly sha256: string;
  readonly sectionsSha256: string;
}

/**
 * match: exactly the release the port is written for.
 * sections: same code and data under a different header (a re-packed image). Also fine.
 * other: the game, but another region or version, or changed bytes.
 * unknown: some other Xbox program.
 */
export type Verdict = 'match' | 'sections' | 'other' | 'unknown';

export interface Identity {
  readonly verdict: Verdict;
  readonly sha256: string;
  readonly facts: XbeFacts;
}

export async function identify(xbe: Uint8Array, known: readonly KnownRelease[]): Promise<Identity> {
  const facts = await readXbe(xbe);
  const digest = await sha256(xbe);
  return { verdict: judge(digest, facts, known), sha256: digest, facts };
}

function judge(digest: string, facts: XbeFacts, known: readonly KnownRelease[]): Verdict {
  if (known.some((k) => k.sha256 === digest)) return 'match';
  if (known.some((k) => k.sectionsSha256 === facts.sectionsSha256)) return 'sections';
  return known.some((k) => k.titleId === facts.titleId) ? 'other' : 'unknown';
}

const HEX64 = /^[0-9a-f]{64}$/i;

/** Reads the populated rows of the table in docs/known-hashes.md. */
export function parseKnownReleases(markdown: string): KnownRelease[] {
  const cells = (line: string) => line.trim().replace(/^\||\|$/g, '').split('|').map((c) => c.trim());
  const lines = markdown.split(/\r?\n/);
  const head = lines.findIndex((l) => l.startsWith('|') && l.includes('Sections SHA-256') && l.includes('Title ID'));
  if (head < 0) throw new Error('docs/known-hashes.md has no table with the expected columns');
  const columns = cells(lines[head]!);
  const releases: KnownRelease[] = [];
  for (const line of lines.slice(head + 2)) {
    if (!line.startsWith('|')) break;
    const row = Object.fromEntries(cells(line).map((c, i) => [columns[i] ?? '', c]));
    const digest = row['SHA-256'] ?? '';
    const sections = row['Sections SHA-256'] ?? '';
    if (!HEX64.test(digest) || !HEX64.test(sections)) continue; // a "TODO" row never matches anything
    releases.push({
      region: row['Region'] ?? '',
      titleId: (row['Title ID'] ?? '').toUpperCase(),
      version: Number(row['Version']),
      sha256: digest.toLowerCase(),
      sectionsSha256: sections.toLowerCase(),
    });
  }
  return releases;
}

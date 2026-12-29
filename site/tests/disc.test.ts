// SPDX-License-Identifier: GPL-3.0-or-later
// The page's readers against the repository's Python readers, on the same synthetic files.
import { createHash } from 'node:crypto';
import { readFileSync } from 'node:fs';
import { describe, expect, it } from 'vitest';
import { MemorySource, sha256 } from '../src/core/bytes.ts';
import { copyFromFolder, copyFromImage, readGameProgram } from '../src/core/game-copy.ts';
import { identify, parseKnownReleases, type KnownRelease } from '../src/core/releases.ts';
import { readXbe } from '../src/core/xbe.ts';
import { Xdvdfs } from '../src/core/xdvdfs.ts';
import { DiskSource, fixtures } from './fixtures.ts';

const { expected, path } = fixtures();
const fault = (code: string) => expect.objectContaining({ code });

describe('disc images', () => {
  for (const name of ['trimmed.iso', 'full.iso']) {
    it(`lists and reads ${name} exactly as tools/ngbtool/xiso.py does`, async () => {
      const copy = await copyFromImage(name, new DiskSource(path(name)));
      const digests: Record<string, string> = {};
      for (const file of copy.files) digests[file.path] = await sha256(await file.open().read(0, file.size));
      expect(digests).toEqual(expected.files);
      expect([...copy.directories].sort()).toEqual(expected.folders);
    });
  }

  it('finds the game partition of a full disc image', async () => {
    expect((await Xdvdfs.list(new DiskSource(path('full.iso')))).partitionOffset).toBe(0x18300000);
  });

  it('says when an image was cut short, and never reads past its end', async () => {
    await expect(Xdvdfs.list(new DiskSource(path('truncated.iso')))).rejects.toEqual(fault('truncated'));
  });

  it('refuses files that are not Xbox discs', async () => {
    await expect(Xdvdfs.list(new DiskSource(path('not-a-disc.iso')))).rejects.toEqual(fault('notXbox'));
    await expect(Xdvdfs.list(new MemorySource(new Uint8Array(0)))).rejects.toEqual(fault('emptyFile'));
    await expect(copyFromImage('game.7z', new MemorySource(new Uint8Array(9)))).rejects.toEqual(fault('archive'));
  });

  it('survives damaged directory data without hanging', async () => {
    const image = new Uint8Array(readFileSync(path('trimmed.iso')));
    const view = new DataView(image.buffer);
    const table = view.getUint32(0x10014, true) * 2048;
    view.setUint16(table, 0, true);
    view.setUint16(table + 2, 1, true); // the first entry's right child points into the middle of itself
    const seeds = [3, 11, 97];
    await expect(Xdvdfs.list(new MemorySource(image))).rejects.toEqual(expect.objectContaining({ name: 'Fault' }));
    for (const seed of seeds) {
      const fuzzed = image.slice();
      for (let i = 0; i < 400; i++) fuzzed[table + ((i * seed * 31) % 2048)] = (i * seed) & 0xff;
      await expect(Xdvdfs.list(new MemorySource(fuzzed))).rejects.toEqual(expect.objectContaining({ name: 'Fault' }));
    }
  });
});

describe('extracted folders', () => {
  const entry = (p: string) => ({ path: p, source: new MemorySource(new Uint8Array(3)) });

  it('keeps the disc files and drops what the computer added', () => {
    const copy = copyFromFolder(['Default.XBE', 'media/a/b.dat', '.DS_Store', 'media/._b.dat', 'Thumbs.db'].map(entry));
    expect(copy.files.map((f) => f.path)).toEqual(['Default.XBE', 'media/a/b.dat']);
    expect(copy.directories).toEqual(['media', 'media/a']);
  });

  it('explains the two usual mistakes', () => {
    expect(() => copyFromFolder([entry('game.iso')])).toThrow(fault('imageInFolder'));
    expect(() => copyFromFolder([entry('NGB/default.xbe')])).toThrow(fault('noXbe'));
  });
});

describe('release check', () => {
  const release: KnownRelease = {
    region: 'TEST', titleId: '5443000D', version: 5, sha256: expected.xbe_sha256, sectionsSha256: expected.sections_sha256,
  };
  const program = async () => readGameProgram(await copyFromImage('x.iso', new DiskSource(path('trimmed.iso'))));

  it('agrees with tools/ngbtool/xbe.py', async () => {
    const facts = await readXbe(await program());
    expect(facts).toMatchObject({ titleId: '5443000D', titleName: 'SYNTHETIC GAME', version: 5, regionFlags: 1 });
    expect(facts.sectionsSha256).toBe(expected.sections_sha256);
  });

  it('tells the four cases apart', async () => {
    const xbe = await program();
    expect((await identify(xbe, [release])).verdict).toBe('match');
    const repacked = xbe.slice();
    repacked[0x340] = 0xff; // the certificate's reserved tail: header only
    expect((await identify(repacked, [release])).verdict).toBe('sections');
    const changed = xbe.slice();
    changed[0x400] = 0x90;
    expect((await identify(changed, [release])).verdict).toBe('other');
    expect((await identify(changed, [{ ...release, titleId: '00000001' }])).verdict).toBe('unknown');
    await expect(readXbe(xbe.slice(0, 900))).rejects.toEqual(fault('badXbe'));
  });

  it('reads the populated rows of docs/known-hashes.md and skips the TODO ones', () => {
    const list = parseKnownReleases(readFileSync(new URL('../../docs/known-hashes.md', import.meta.url), 'utf8'));
    expect(list.map((r) => r.region)).toEqual(['NTSC-U']);
    expect(list[0]!.sha256).toMatch(/^[0-9a-f]{64}$/);
  });
});

it('the fixtures really are what the test thinks they are', () => {
  const digest = createHash('sha256').update(readFileSync(path('extracted/default.xbe'))).digest('hex');
  expect(digest).toBe(expected.xbe_sha256);
});

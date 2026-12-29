// SPDX-License-Identifier: GPL-3.0-or-later
import { execFileSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { mkdtempSync, readFileSync, readdirSync, statSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, relative } from 'node:path';
import { crc32 as nodeCrc32 } from 'node:zlib';
import { describe, expect, it } from 'vitest';
import { MemorySink as KeptInMemory } from '../src/adapters/sinks.ts';
import { ZipTarget } from '../src/adapters/targets.ts';
import { chunksOf, MemorySource, textSource, type ByteSink, type ByteSource } from '../src/core/bytes.ts';
import { crc32 } from '../src/core/crc32.ts';
import { asFault } from '../src/core/errors.ts';
import { copyFromImage } from '../src/core/game-copy.ts';
import { inspectNro } from '../src/core/nro.ts';
import { carryOut, type Progress } from '../src/core/packager.ts';
import { planFirstInstall, planUpdate, type PackageTexts } from '../src/core/plan.ts';
import { firstBadPath } from '../src/core/sd-names.ts';
import { applyChoices, DEFAULT_CHOICES } from '../src/core/settings.ts';
import { ZipWriter } from '../src/core/zip.ts';
import repo from '../src/repo-data.json';
import { DiskSource, fixtures, MemorySink } from './fixtures.ts';

const { expected, path } = fixtures();
const texts: PackageTexts = { settings: 'a = 1\n', install: 'one\ntwo\n', notices: 'n\n', license: 'l\n' };
const never = new AbortController().signal;

/** Unpacks with Python's zipfile, which checks every CRC, and hashes what came out. */
function unzip(bytes: Uint8Array): { files: Record<string, string>; folders: string[]; root: string } {
  const root = mkdtempSync(join(tmpdir(), 'ngb-zip-'));
  writeFileSync(join(root, 'x.zip'), bytes);
  const script = 'import sys,zipfile; z=zipfile.ZipFile(sys.argv[1]); assert z.testzip() is None; z.extractall(sys.argv[2])';
  execFileSync('python3', ['-I', '-c', script, join(root, 'x.zip'), join(root, 'out')]);
  const files: Record<string, string> = {};
  const folders: string[] = [];
  for (const name of readdirSync(join(root, 'out'), { recursive: true, encoding: 'utf8' })) {
    const full = join(root, 'out', name);
    const key = relative(join(root, 'out'), full);
    if (statSync(full).isDirectory()) folders.push(key);
    else files[key] = createHash('sha256').update(readFileSync(full)).digest('hex');
  }
  return { files, folders, root: join(root, 'out') };
}

describe('CRC-32', () => {
  it('matches zlib at every length and across chunk borders', () => {
    const data = Uint8Array.from({ length: 1000 }, (_, i) => (i * 131 + 17) & 0xff);
    for (let n = 0; n < 70; n++) expect(crc32(data.subarray(3, 3 + n))).toBe(nodeCrc32(data.subarray(3, 3 + n)));
    expect(crc32(data.subarray(333), crc32(data.subarray(0, 333)))).toBe(nodeCrc32(data));
  });
});

describe('first install', () => {
  it('lays the card out like `ngb package`, with the disc files unchanged', async () => {
    const game = await copyFromImage('trimmed.iso', new DiskSource(path('trimmed.iso')));
    const sink = new MemorySink();
    const seen: Progress[] = [];
    const plan = planFirstInstall(game, new DiskSource(path('ngb-switch.nro')), texts);
    await carryOut(plan, new ZipTarget(sink), (p) => seen.push(p), never);

    const { files, folders, root } = unzip(sink.content());
    const inGame = Object.fromEntries(
      Object.entries(files).filter(([k]) => k.startsWith('switch/ngb-nx/game/')).map(([k, v]) => [k.slice(19), v]),
    );
    expect(inGame).toEqual(expected.files);
    expect(Object.keys(files).filter((k) => !k.includes('/game/')).sort()).toEqual([
      'switch/ngb-nx/INSTALL.txt',
      'switch/ngb-nx/licenses/LICENSE-GPL-3.0.txt',
      'switch/ngb-nx/licenses/NOTICES.txt',
      'switch/ngb-nx/ngb-switch.nro',
      'switch/ngb-nx/settings.toml',
    ]);
    expect(folders).toEqual(expect.arrayContaining(['saves', 'cache', 'logs', 'game/empty'].map((f) => `switch/ngb-nx/${f}`)));
    expect(readFileSync(join(root, 'switch/ngb-nx/INSTALL.txt'), 'utf8')).toBe('one\r\ntwo\r\n');
    expect(sink.state).toBe('closed');
    expect(seen.at(-1)).toMatchObject({ doneBytes: plan.totalBytes, totalBytes: plan.totalBytes });
    expect(seen.every((p, i) => i === 0 || p.doneBytes >= seen[i - 1]!.doneBytes)).toBe(true);
  });

  it('matches the folder the repository\'s own packager writes', async () => {
    // tools/ngbtool/package.py assembles the same inputs; the game tree, program and empty folders must be identical.
    const work = mkdtempSync(join(tmpdir(), 'ngb-dist-'));
    const tools = new URL('../../tools', import.meta.url).pathname;
    execFileSync('python3', ['-I', '-c',
      'import sys; sys.path.insert(0, sys.argv[1]); from ngbtool import package; ' +
      'package.assemble(sys.argv[2], nro=sys.argv[3], game_files=sys.argv[4])',
      tools, work, path('ngb-switch.nro'), path('extracted')]);
    const theirs = readdirSync(join(work, 'dist/sd'), { recursive: true, encoding: 'utf8' }).sort();
    const game = await copyFromImage('trimmed.iso', new DiskSource(path('trimmed.iso')));
    const ours = planFirstInstall(game, new DiskSource(path('ngb-switch.nro')), texts).items.map((i) => i.path);
    const added = ['INSTALL.txt', 'settings.toml', 'licenses', 'licenses/NOTICES.txt', 'licenses/LICENSE-GPL-3.0.txt'];
    expect(ours.filter((p) => !added.includes(p.replace('switch/ngb-nx/', ''))).sort()).toEqual(theirs);
  });

  it('works without the program, and refuses names a card cannot hold', async () => {
    const game = await copyFromImage('trimmed.iso', new DiskSource(path('trimmed.iso')));
    expect(planFirstInstall(game, null, texts).items.some((i) => i.path.endsWith('.nro'))).toBe(false);
    expect(firstBadPath(['a/b.dat', 'A/c.dat'])).toBe('A/c.dat');
    expect(firstBadPath(['a/b?.dat'])).toBe('a/b?.dat');
    expect(firstBadPath(['a/end.'])).toBe('a/end.');
    expect(firstBadPath(['a/b.dat', 'a/c.dat'])).toBeNull();
  });
});

it('an update holds the program and its notices, and nothing that would touch saves or settings', () => {
  const files = planUpdate(textSource('x'), texts).items.filter((i) => i.kind === 'file').map((i) => i.path);
  expect(files).toEqual([
    'switch/ngb-nx/ngb-switch.nro', 'switch/ngb-nx/licenses/NOTICES.txt', 'switch/ngb-nx/licenses/LICENSE-GPL-3.0.txt',
  ]);
});

describe('stopping and failing', () => {
  const big: ByteSource = { size: 40 << 20, read: async (_, n) => new Uint8Array(n) };

  it('stops inside a large file and drops the unfinished package', async () => {
    const stop = new AbortController();
    const sink = new MemorySink();
    const run = carryOut(planUpdate(big, texts), new ZipTarget(sink), (p) => p.doneBytes > 5e6 && stop.abort(), stop.signal);
    await expect(run).rejects.toMatchObject({ code: 'cancelled' });
    expect(sink.state).toBe('aborted');
  });

  it('reports a full disk, a refused folder and a card pulled out while reading', async () => {
    const full: ByteSink = {
      write: async () => { throw new DOMException('full', 'QuotaExceededError'); },
      close: async () => {},
      abort: async () => {},
    };
    const failure = await carryOut(planUpdate(big, texts), new ZipTarget(full), () => {}, never).catch(asFault);
    expect(failure).toMatchObject({ code: 'noRoom' });
    expect(asFault(new DOMException('no', 'NotAllowedError')).code).toBe('writeDenied');
    const short: ByteSource = { size: 10, read: async () => new Uint8Array(4) };
    const gone = await (async () => { for await (const _ of chunksOf(short)); })().catch(asFault);
    expect(gone).toMatchObject({ code: 'readFailed' });
  });
});

describe('ZIP64', () => {
  /** Keeps only the end of the archive, which is where the index is, so 9 GB can be "written" in a test. */
  class TailSink implements ByteSink {
    tail: { at: number; bytes: Uint8Array }[] = [];
    end = 0;
    async write(position: number, bytes: Uint8Array): Promise<void> {
      if (bytes.length < 4096) this.tail.push({ at: position, bytes: bytes.slice() });
      this.end = Math.max(this.end, position + bytes.length);
    }
    async close(): Promise<void> {}
    async abort(): Promise<void> {}
  }

  it('writes an index a standard reader accepts for a package over 4 GB', async () => {
    const zeros = new Uint8Array(64 << 20);
    const source: ByteSource = { size: 3 * 2 ** 30, read: async (_, n) => zeros.subarray(0, n) };
    const sink = new TailSink();
    const zip = new ZipWriter(sink);
    for (const name of ['a.dat', 'b.dat', 'c.dat']) await zip.addFile(name, source);
    await zip.addFile('last.txt', textSource('found me'));
    const size = await zip.finish();
    expect(size).toBeGreaterThan(9 * 2 ** 30);

    // Rebuild a sparse file from the small writes and let Python read the index and the last entry.
    const root = mkdtempSync(join(tmpdir(), 'ngb-zip64-'));
    writeFileSync(join(root, 'parts.json'), JSON.stringify(sink.tail.map((p) => [p.at, Buffer.from(p.bytes).toString('hex')])));
    const script = [
      'import json,os,sys,zipfile',
      'p=os.path.join(sys.argv[1],"big.zip"); f=open(p,"wb"); f.truncate(int(sys.argv[2]))',
      'for at,h in json.load(open(os.path.join(sys.argv[1],"parts.json"))): f.seek(at); f.write(bytes.fromhex(h))',
      'f.close(); z=zipfile.ZipFile(p); print(json.dumps([[i.filename,i.file_size,i.CRC] for i in z.infolist()])); print(z.read("last.txt").decode()); os.unlink(p)',
    ].join('\n');
    const [index, last] = execFileSync('python3', ['-I', '-c', script, root, String(size)], { encoding: 'utf8' }).trim().split('\n');
    const entries = JSON.parse(index!) as [string, number, number][];
    expect(entries.map((e) => e[0])).toEqual(['a.dat', 'b.dat', 'c.dat', 'last.txt']);
    expect(entries[2]![1]).toBe(3 * 2 ** 30);
    expect(last).toBe('found me');
  }, 180_000);
});

describe('the program file', () => {
  it('accepts a game build, flags a test program and refuses anything else', async () => {
    expect(await inspectNro(new DiskSource(path('ngb-switch.nro')))).toMatchObject({ isGameBuild: true });
    expect(await inspectNro(new DiskSource(path('test-program.nro')))).toMatchObject({ isGameBuild: false });
    await expect(inspectNro(textSource('hello, I am not a program at all'))).rejects.toMatchObject({ code: 'notNro' });
    const cut = new Uint8Array(readFileSync(path('ngb-switch.nro'))).slice(0, 0x1000);
    await expect(inspectNro(new MemorySource(cut))).rejects.toMatchObject({ code: 'shortNro' });
  });
});

describe('settings', () => {
  it('changes only the chosen lines of the port\'s own default file', () => {
    const next = applyChoices(repo.settings, { menuLanguage: 'es', gameLanguage: 'japanese', layout: 'classic', skipIntro: true });
    const before = repo.settings.split('\n');
    const changed = next.split('\n').filter((line, i) => line !== before[i]);
    expect(changed).toEqual(['language = "es"', 'game_language = "japanese"', 'skip_intro = true', 'layout_preset = "classic"']);
    expect(applyChoices(repo.settings, DEFAULT_CHOICES)).toBe(repo.settings);
  });

  it('fails loudly when the template no longer has a line it needs', () => {
    expect(() => applyChoices('[general]\n', DEFAULT_CHOICES)).toThrow(/language/);
  });
});

it('an update can be packed in memory when the browser offers no storage', async () => {
  const sink = new KeptInMemory();
  const program = new DiskSource(fixtures().path('ngb-switch.nro'));
  await carryOut(planUpdate(program, { notices: 'n', license: 'l' }), new ZipTarget(sink), () => undefined, never);
  const path = join(fixtures().folder, 'memory.zip');
  writeFileSync(path, new Uint8Array(await sink.toFile('memory.zip').arrayBuffer()));
  const script = 'import sys,zipfile\nz=zipfile.ZipFile(sys.argv[1])\nprint(z.testzip(), len(z.read("switch/ngb-nx/ngb-switch.nro")))';
  expect(execFileSync('python3', ['-I', '-c', script, path], { encoding: 'utf8' }).trim()).toBe(`None ${program.size}`);
});

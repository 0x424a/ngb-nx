// SPDX-License-Identifier: GPL-3.0-or-later
import { execFileSync } from 'node:child_process';
import { closeSync, fstatSync, mkdtempSync, openSync, readFileSync, readSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';
import type { ByteSink, ByteSource } from '../src/core/bytes.ts';

export interface Expected {
  readonly files: Record<string, string>;
  readonly folders: string[];
  readonly xbe_sha256: string;
  readonly sections_sha256: string;
}

export interface Fixtures {
  readonly folder: string;
  readonly expected: Expected;
  path(name: string): string;
}

/** A fixed path, so nothing earlier in PATH can stand in for it. */
export const PYTHON = process.env['PYTHON'] ?? '/usr/bin/python3';

let made: Fixtures | null = null;

/** Synthetic discs and programs, written once per run by tests/make_fixture.py. */
export function fixtures(): Fixtures {
  if (made) return made;
  const folder = mkdtempSync(join(tmpdir(), 'ngb-site-'));
  execFileSync(PYTHON, ['-I', fileURLToPath(new URL('make_fixture.py', import.meta.url)), folder]);
  const expected = JSON.parse(readFileSync(join(folder, 'expected.json'), 'utf8')) as Expected;
  made = { folder, expected, path: (name) => join(folder, name) };
  return made;
}

export class DiskSource implements ByteSource {
  readonly size: number;
  readonly #fd: number;
  constructor(path: string) {
    this.#fd = openSync(path, 'r');
    this.size = fstatSync(this.#fd).size;
  }
  async read(offset: number, length: number): Promise<Uint8Array> {
    const bytes = new Uint8Array(length);
    return bytes.subarray(0, readSync(this.#fd, bytes, 0, length, offset));
  }
  close(): void {
    closeSync(this.#fd);
  }
}

export class MemorySink implements ByteSink {
  bytes = new Uint8Array(1 << 20);
  length = 0;
  state: 'open' | 'closed' | 'aborted' = 'open';
  async write(position: number, data: Uint8Array): Promise<void> {
    const end = position + data.length;
    if (end > this.bytes.length) {
      const grown = new Uint8Array(Math.max(end, this.bytes.length * 2));
      grown.set(this.bytes);
      this.bytes = grown;
    }
    this.bytes.set(data, position);
    this.length = Math.max(this.length, end);
  }
  async close(): Promise<void> {
    this.state = 'closed';
  }
  async abort(): Promise<void> {
    this.state = 'aborted';
  }
  content(): Uint8Array {
    return this.bytes.subarray(0, this.length);
  }
}

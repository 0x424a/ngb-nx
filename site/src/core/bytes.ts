// SPDX-License-Identifier: GPL-3.0-or-later
// The two ports the rest of the core talks to: somewhere to read bytes from, somewhere to put them.

/** Random-access, read-only bytes. A disc image, one file inside it, or a file from a folder. */
export interface ByteSource {
  readonly size: number;
  read(offset: number, length: number): Promise<Uint8Array>;
}

/** Random-access, write-only bytes. `abort` must leave nothing that looks finished. */
export interface ByteSink {
  write(position: number, bytes: Uint8Array): Promise<void>;
  close(): Promise<void>;
  abort(): Promise<void>;
}

export class MemorySource implements ByteSource {
  readonly size: number;
  readonly #bytes: Uint8Array;

  constructor(bytes: Uint8Array) {
    this.#bytes = bytes;
    this.size = bytes.length;
  }

  async read(offset: number, length: number): Promise<Uint8Array> {
    return this.#bytes.subarray(offset, offset + length);
  }
}

/** A window onto another source, used for a file that lives inside a disc image. */
export class SliceSource implements ByteSource {
  readonly size: number;
  readonly #parent: ByteSource;
  readonly #start: number;

  constructor(parent: ByteSource, start: number, size: number) {
    this.#parent = parent;
    this.#start = start;
    this.size = size;
  }

  read(offset: number, length: number): Promise<Uint8Array> {
    return this.#parent.read(this.#start + offset, Math.min(length, this.size - offset));
  }
}

export const textSource = (text: string): ByteSource => new MemorySource(new TextEncoder().encode(text));

export const DEFAULT_CHUNK = 4 << 20;

/** Yields a source in order, reading one chunk ahead so the disk and the hashing overlap. */
export async function* chunksOf(source: ByteSource, chunk = DEFAULT_CHUNK): AsyncGenerator<Uint8Array> {
  const load = (offset: number) => {
    const wanted = Math.min(chunk, source.size - offset);
    const pending = source.read(offset, wanted).then((bytes) => {
      if (bytes.length !== wanted) throw new ShortReadError(offset, wanted, bytes.length);
      return bytes;
    });
    pending.catch(() => undefined); // reported when it is awaited, never as an unhandled rejection
    return pending;
  };
  let offset = 0;
  let next = source.size > 0 ? load(0) : null;
  while (next) {
    const bytes: Uint8Array = await next;
    offset += bytes.length;
    next = offset < source.size ? load(offset) : null;
    yield bytes;
  }
}

export class ShortReadError extends Error {
  constructor(offset: number, wanted: number, got: number) {
    super(`short read at byte ${offset}: wanted ${wanted}, got ${got}`);
    this.name = 'ShortReadError';
  }
}

export const toHex = (bytes: Uint8Array): string =>
  Array.from(bytes, (b) => b.toString(16).padStart(2, '0')).join('');

export async function sha256(bytes: Uint8Array): Promise<string> {
  return toHex(new Uint8Array(await crypto.subtle.digest('SHA-256', bytes as Uint8Array<ArrayBuffer>)));
}

export function indexOfBytes(haystack: Uint8Array, needle: Uint8Array): number {
  const first = needle[0];
  if (first === undefined) return 0;
  for (let at = haystack.indexOf(first); at !== -1; at = haystack.indexOf(first, at + 1)) {
    if (at + needle.length > haystack.length) return -1;
    let i = 1;
    while (i < needle.length && haystack[at + i] === needle[i]) i++;
    if (i === needle.length) return at;
  }
  return -1;
}

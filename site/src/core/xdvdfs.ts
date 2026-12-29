// SPDX-License-Identifier: GPL-3.0-or-later
// Read-only XDVDFS (Xbox disc filesystem) reader. A TypeScript port of this repository's tools/ngbtool/xiso.py, with
// the same rules: every read is bounds-checked and the tree walk is guarded against loops, because the image is
// untrusted input. tests/xdvdfs.test.ts reads the same synthetic images as the Python reader and compares the results.

import type { ByteSource } from './bytes.ts';
import { SliceSource } from './bytes.ts';
import { Fault } from './errors.ts';

export const SECTOR = 2048;
const MAGIC = new TextEncoder().encode('MICROSOFT*XBOX*MEDIA');
const DESCRIPTOR_SECTOR = 32;
const MAGIC_TAIL = 0x7ec;
/** Where the game partition can start: a trimmed image, then the known full-disc layouts. */
export const PARTITION_OFFSETS = [0, 0x18300000, 0x0fd90000, 0x02080000] as const;
const ATTR_DIRECTORY = 0x10;
const ENTRY_HEADER = 14;
const MAX_ENTRIES = 200_000;
const MAX_DEPTH = 64;
const MAX_TABLE = 64 << 20;

export interface DiscFile {
  readonly path: string;
  readonly size: number;
  /** Byte position in the image. The page draws the file there on the disc. */
  readonly offset: number;
}

export interface DiscListing {
  readonly partitionOffset: number;
  readonly files: DiscFile[];
  readonly directories: string[];
}

const startsWithMagic = (bytes: Uint8Array, at: number) => MAGIC.every((b, i) => bytes[at + i] === b);
const latin1 = (bytes: Uint8Array) => String.fromCharCode(...bytes);

export class Xdvdfs {
  readonly #image: ByteSource;
  readonly #tables = new Set<number>();
  readonly #files: DiscFile[] = [];
  readonly #directories: string[] = [];
  #partition = 0;
  #entries = 0;

  private constructor(image: ByteSource) {
    this.#image = image;
  }

  /** Lists the whole disc, or throws a Fault that says why it cannot. */
  static async list(image: ByteSource): Promise<DiscListing> {
    const reader = new Xdvdfs(image);
    const root = await reader.#findVolume();
    await reader.#readDirectory(root.sector, root.size, '', 0, new Set());
    const total = reader.#files.reduce((sum, f) => sum + f.size, 0);
    // File extents of a real image never overlap, so together they are smaller than the image.
    if (total > image.size) throw new Fault('damaged', 'overlapping files');
    return { partitionOffset: reader.#partition, files: reader.#files, directories: reader.#directories };
  }

  static open(image: ByteSource, file: DiscFile): ByteSource {
    return new SliceSource(image, file.offset, file.size);
  }

  async #read(offset: number, length: number, what: string): Promise<DataView<ArrayBufferLike>> {
    if (offset < 0 || offset + length > this.#image.size) throw new Fault('truncated', what);
    const bytes = await this.#image.read(offset, length);
    if (bytes.length !== length) throw new Fault('readFailed', what);
    return new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  }

  async #findVolume(): Promise<{ sector: number; size: number }> {
    const size = this.#image.size;
    if (size === 0) throw new Fault('emptyFile');
    let cutShort = size % SECTOR !== 0;
    for (const partition of PARTITION_OFFSETS) {
      const at = partition + DESCRIPTOR_SECTOR * SECTOR;
      if (at + SECTOR > size) {
        // Big enough to be part of a full disc image, too small to reach its game partition.
        if (partition === 0x18300000 && size >= 0x02080000) cutShort = true;
        continue;
      }
      const view = await this.#read(at, SECTOR, 'volume descriptor');
      const bytes = new Uint8Array(view.buffer, view.byteOffset, view.byteLength);
      if (!startsWithMagic(bytes, 0)) continue;
      if (!startsWithMagic(bytes, MAGIC_TAIL)) throw new Fault('damaged', 'volume descriptor');
      this.#partition = partition;
      return { sector: view.getUint32(20, true), size: view.getUint32(24, true) };
    }
    throw new Fault('notXbox', cutShort ? 'truncated' : '');
  }

  #position(sector: number): number {
    return this.#partition + sector * SECTOR;
  }

  async #readDirectory(sector: number, size: number, prefix: string, depth: number, above: ReadonlySet<number>) {
    const label = prefix || '/';
    if (depth > MAX_DEPTH) throw new Fault('damaged', label);
    if (size === 0) return;
    if (size > MAX_TABLE) throw new Fault('damaged', label);
    if (above.has(sector)) throw new Fault('damaged', `${label} (loop)`);
    // Some authoring tools point every empty folder at one shared sector of 0xFF, which is harmless.
    const first = await this.#read(this.#position(sector), 2, label);
    if (first.getUint16(0, true) === 0xffff) return;
    if (this.#tables.has(sector)) throw new Fault('damaged', `${label} (shared table)`);
    this.#tables.add(sector);
    const seen = new Set(above).add(sector);
    const table = await this.#read(this.#position(sector), size, label);
    const bytes = new Uint8Array(table.buffer, table.byteOffset, table.byteLength);

    const stack = [0];
    const visited = new Set<number>();
    const children: { path: string; sector: number; size: number }[] = [];
    while (stack.length > 0) {
      const at = stack.pop()!;
      if (visited.has(at)) throw new Fault('damaged', `${label} (loop)`);
      visited.add(at);
      if (at + ENTRY_HEADER > size) throw new Fault('damaged', label);
      const left = table.getUint16(at, true);
      const right = table.getUint16(at + 2, true);
      const start = table.getUint32(at + 4, true);
      const length = table.getUint32(at + 8, true);
      const attributes = table.getUint8(at + 12);
      const nameLength = table.getUint8(at + 13);
      if (left === 0xffff || nameLength === 0 || at + ENTRY_HEADER + nameLength > size) throw new Fault('damaged', label);
      const name = latin1(bytes.subarray(at + ENTRY_HEADER, at + ENTRY_HEADER + nameLength));
      if (name === '.' || name === '..' || /[/\\\0]/.test(name)) throw new Fault('badName', name);
      if (++this.#entries > MAX_ENTRIES) throw new Fault('damaged', 'too many files');

      const path = prefix ? `${prefix}/${name}` : name;
      if (attributes & ATTR_DIRECTORY) {
        this.#directories.push(path);
        children.push({ path, sector: start, size: length });
      } else {
        const offset = this.#position(start);
        // A zero-length file has no data, and trimming tools may leave any sector number in it.
        if (length > 0 && offset + length > this.#image.size) throw new Fault('truncated', path);
        this.#files.push({ path, size: length, offset: length > 0 ? offset : 0 });
      }
      for (const child of [right, left]) if (child) stack.push(child * 4);
    }
    for (const child of children) await this.#readDirectory(child.sector, child.size, child.path, depth + 1, seen);
  }
}

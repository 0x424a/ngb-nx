// SPDX-License-Identifier: GPL-3.0-or-later
// A ZIP writer for very large, uncompressed packages. Entries are stored, because game data barely shrinks and a
// stored entry copies at disk speed. ZIP64 records appear only when an offset or a count needs them. Checksums are
// patched into each local header after its data, so the archive has no data descriptors, which some unzip tools reject.

import { chunksOf, type ByteSink, type ByteSource } from './bytes.ts';
import { crc32 } from './crc32.ts';
import { Fault } from './errors.ts';

const LOCAL = 0x04034b50;
const CENTRAL = 0x02014b50;
const END = 0x06054b50;
const END64 = 0x06064b50;
const LOCATOR64 = 0x07064b50;
const MAX32 = 0xffffffff;
const MAX16 = 0xffff;
const UTF8_NAMES = 0x0800;
const LOCAL_SIZE = 30;
const CRC_IN_LOCAL = 14;

interface Entry {
  readonly name: Uint8Array;
  readonly crc: number;
  readonly size: number;
  readonly offset: number;
  readonly directory: boolean;
}

export type OnBytes = (count: number) => void;

export class ZipWriter {
  readonly #sink: ByteSink;
  readonly #time: number;
  readonly #date: number;
  readonly #entries: Entry[] = [];
  #position = 0;

  constructor(sink: ByteSink, now = new Date()) {
    this.#sink = sink;
    this.#time = (now.getHours() << 11) | (now.getMinutes() << 5) | (now.getSeconds() >> 1);
    this.#date = ((Math.max(1980, now.getFullYear()) - 1980) << 9) | ((now.getMonth() + 1) << 5) | now.getDate();
  }

  async addDirectory(path: string): Promise<void> {
    await this.#open(`${path.endsWith('/') ? path.slice(0, -1) : path}/`, 0, true);
  }

  async addFile(path: string, source: ByteSource, onBytes?: OnBytes): Promise<void> {
    if (source.size >= MAX32) throw new Fault('writeFailed', `${path} is over 4 GB`);
    const header = this.#position;
    const entry = await this.#open(path, source.size, false);
    let crc = 0;
    for await (const chunk of chunksOf(source)) {
      crc = crc32(chunk, crc);
      await this.#append(chunk);
      onBytes?.(chunk.length);
    }
    await this.#sink.write(header + CRC_IN_LOCAL, new Uint8Array(Uint32Array.of(crc).buffer));
    this.#entries[this.#entries.length - 1] = { ...entry, crc };
  }

  /** Writes the index and closes the sink. Returns the archive's size. */
  async finish(): Promise<number> {
    const start = this.#position;
    for (const entry of this.#entries) await this.#append(this.#centralRecord(entry));
    const size = this.#position - start;
    const count = this.#entries.length;
    if (count >= MAX16 || start >= MAX32 || size >= MAX32) await this.#append(end64(count, size, start, this.#position));
    await this.#append(end(count, size, start));
    await this.#sink.close();
    return this.#position;
  }

  async #open(path: string, size: number, directory: boolean): Promise<Entry> {
    const name = new TextEncoder().encode(path);
    const header = new DataView(new ArrayBuffer(LOCAL_SIZE + name.length));
    header.setUint32(0, LOCAL, true);
    header.setUint16(4, 20, true);
    header.setUint16(6, UTF8_NAMES, true);
    header.setUint16(10, this.#time, true);
    header.setUint16(12, this.#date, true);
    header.setUint32(18, size, true);
    header.setUint32(22, size, true);
    header.setUint16(26, name.length, true);
    const bytes = new Uint8Array(header.buffer);
    bytes.set(name, LOCAL_SIZE);
    const entry: Entry = { name, crc: 0, size, offset: this.#position, directory };
    this.#entries.push(entry);
    await this.#append(bytes);
    return entry;
  }

  #centralRecord(entry: Entry): Uint8Array {
    const far = entry.offset >= MAX32;
    const extra = far ? 12 : 0;
    const view = new DataView(new ArrayBuffer(46 + entry.name.length + extra));
    view.setUint32(0, CENTRAL, true);
    view.setUint16(4, far ? 45 : 20, true);
    view.setUint16(6, far ? 45 : 20, true);
    view.setUint16(8, UTF8_NAMES, true);
    view.setUint16(12, this.#time, true);
    view.setUint16(14, this.#date, true);
    view.setUint32(16, entry.crc, true);
    view.setUint32(20, entry.size, true);
    view.setUint32(24, entry.size, true);
    view.setUint16(28, entry.name.length, true);
    view.setUint16(30, extra, true);
    view.setUint32(38, entry.directory ? 0x10 : 0, true);
    view.setUint32(42, far ? MAX32 : entry.offset, true);
    const bytes = new Uint8Array(view.buffer);
    bytes.set(entry.name, 46);
    if (far) {
      view.setUint16(46 + entry.name.length, 0x0001, true);
      view.setUint16(48 + entry.name.length, 8, true);
      view.setBigUint64(50 + entry.name.length, BigInt(entry.offset), true);
    }
    return bytes;
  }

  async #append(bytes: Uint8Array): Promise<void> {
    await this.#sink.write(this.#position, bytes);
    this.#position += bytes.length;
  }
}

function end64(count: number, size: number, start: number, at: number): Uint8Array {
  const view = new DataView(new ArrayBuffer(56 + 20));
  view.setUint32(0, END64, true);
  view.setBigUint64(4, 44n, true);
  view.setUint16(12, 45, true);
  view.setUint16(14, 45, true);
  view.setBigUint64(24, BigInt(count), true);
  view.setBigUint64(32, BigInt(count), true);
  view.setBigUint64(40, BigInt(size), true);
  view.setBigUint64(48, BigInt(start), true);
  view.setUint32(56, LOCATOR64, true);
  view.setBigUint64(64, BigInt(at), true);
  view.setUint32(72, 1, true);
  return new Uint8Array(view.buffer);
}

function end(count: number, size: number, start: number): Uint8Array {
  const view = new DataView(new ArrayBuffer(22));
  view.setUint32(0, END, true);
  view.setUint16(8, Math.min(count, MAX16), true);
  view.setUint16(10, Math.min(count, MAX16), true);
  view.setUint32(12, Math.min(size, MAX32), true);
  view.setUint32(16, Math.min(start, MAX32), true);
  return new Uint8Array(view.buffer);
}

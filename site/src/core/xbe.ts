// SPDX-License-Identifier: GPL-3.0-or-later
// The few facts the page needs from default.xbe: who it says it is, and a hash of its code and data. A reduced port of
// tools/ngbtool/xbe.py. It never runs, changes or keeps the file.

import { sha256 } from './bytes.ts';
import { Fault } from './errors.ts';

const HEADER_MIN = 0x178;
const SECTION_HEADER = 56;
const MAX_SECTIONS = 4096;
/** The Xbox has 64 MB of memory, so a larger file is not a real default.xbe. */
export const MAX_XBE_BYTES = 128 << 20;

export interface XbeFacts {
  readonly titleId: string;
  readonly titleName: string;
  readonly regionFlags: number;
  readonly version: number;
  /** SHA-256 over each section's name, size and bytes. Ignores the header, which a re-packed image may change. */
  readonly sectionsSha256: string;
}

export async function readXbe(data: Uint8Array): Promise<XbeFacts> {
  if (data.length < HEADER_MIN || String.fromCharCode(...data.subarray(0, 4)) !== 'XBEH') throw new Fault('badXbe');
  const view = new DataView(data.buffer, data.byteOffset, data.byteLength);
  const u32 = (at: number) => {
    if (at < 0 || at + 4 > data.length) throw new Fault('badXbe');
    return view.getUint32(at, true);
  };
  const base = u32(0x104);
  const headersSize = u32(0x108);
  const sectionCount = u32(0x11c);
  if (headersSize > data.length || sectionCount === 0 || sectionCount > MAX_SECTIONS) throw new Fault('badXbe');
  const headerOffset = (address: number, size: number) => {
    const at = address - base;
    if (at < 0 || at + size > headersSize) throw new Fault('badXbe');
    return at;
  };

  const certificate = headerOffset(u32(0x118), 0xb0);
  const titleName = new TextDecoder('utf-16le')
    .decode(data.subarray(certificate + 0x0c, certificate + 0x0c + 80))
    .split('\0', 1)[0]!;

  const parts: Uint8Array[] = [];
  const table = headerOffset(u32(0x120), sectionCount * SECTION_HEADER);
  for (let i = 0; i < sectionCount; i++) {
    const at = table + i * SECTION_HEADER;
    const rawAddress = u32(at + 12);
    const rawSize = u32(at + 16);
    if (rawAddress + rawSize > data.length) throw new Fault('badXbe');
    const nameAddress = u32(at + 20);
    parts.push(nameAddress ? sectionName(data, headerOffset(nameAddress, 1)) : Uint8Array.of(0));
    parts.push(new Uint8Array(Uint32Array.of(rawSize).buffer));
    parts.push(data.subarray(rawAddress, rawAddress + rawSize));
  }

  return {
    titleId: u32(certificate + 0x08).toString(16).toUpperCase().padStart(8, '0'),
    titleName,
    regionFlags: u32(certificate + 0xa0),
    version: u32(certificate + 0xac),
    sectionsSha256: await sha256(concat(parts)),
  };
}

function sectionName(data: Uint8Array, at: number): Uint8Array {
  const limit = Math.min(at + 32, data.length);
  let end = at;
  while (end < limit && data[end] !== 0) end++;
  const name = new Uint8Array(end - at + 1); // the trailing zero is part of the hashed bytes
  name.set(data.subarray(at, end));
  return name;
}

function concat(parts: readonly Uint8Array[]): Uint8Array {
  const out = new Uint8Array(parts.reduce((sum, p) => sum + p.length, 0));
  let at = 0;
  for (const part of parts) {
    out.set(part, at);
    at += part.length;
  }
  return out;
}

const REGIONS: readonly [number, string][] = [
  [0x1, 'NA'],
  [0x2, 'JP'],
  [0x4, 'EU'],
];
export const regionNames = (flags: number): string[] => REGIONS.filter(([bit]) => flags & bit).map(([, name]) => name);

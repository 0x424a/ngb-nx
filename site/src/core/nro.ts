// SPDX-License-Identifier: GPL-3.0-or-later
// Checks that a file really is a Switch homebrew program, whole, and that it looks like this port's game build.

import { chunksOf, indexOfBytes, type ByteSource } from './bytes.ts';
import { Fault } from './errors.ts';

const HEADER = 0x20;
/** A string the game build carries (tools/ngbtool/package.py, ZPACK_MARKERS). Test programs do not have it. */
const GAME_MARKER = new TextEncoder().encode('NGB-ZPACK-READER v');

export interface NroFacts {
  readonly size: number;
  readonly isGameBuild: boolean;
}

export async function inspectNro(source: ByteSource): Promise<NroFacts> {
  if (source.size < HEADER) throw new Fault('notNro');
  const head = await source.read(0, HEADER);
  if (String.fromCharCode(...head.subarray(0x10, 0x14)) !== 'NRO0') throw new Fault('notNro');
  const declared = new DataView(head.buffer, head.byteOffset).getUint32(0x18, true);
  if (declared > source.size) throw new Fault('shortNro');
  return { size: source.size, isGameBuild: await contains(source, GAME_MARKER) };
}

async function contains(source: ByteSource, needle: Uint8Array): Promise<boolean> {
  let tail = new Uint8Array(0);
  for await (const chunk of chunksOf(source)) {
    const window = new Uint8Array(tail.length + chunk.length);
    window.set(tail);
    window.set(chunk, tail.length);
    if (indexOfBytes(window, needle) >= 0) return true;
    tail = window.slice(-(needle.length - 1));
  }
  return false;
}

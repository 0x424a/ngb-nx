// SPDX-License-Identifier: GPL-3.0-or-later
import type { ByteSource } from '../core/bytes.ts';

/** Reads a File piece by piece, so a disc image never has to fit in memory. */
export class BlobSource implements ByteSource {
  readonly size: number;
  readonly #blob: Blob;

  constructor(blob: Blob) {
    this.#blob = blob;
    this.size = blob.size;
  }

  async read(offset: number, length: number): Promise<Uint8Array> {
    return new Uint8Array(await this.#blob.slice(offset, offset + length).arrayBuffer());
  }
}

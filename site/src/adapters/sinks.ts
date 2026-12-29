// SPDX-License-Identifier: GPL-3.0-or-later
// Places a ZIP can be written to without holding it in memory.

import type { ByteSink } from '../core/bytes.ts';
import { Fault } from '../core/errors.ts';

/** The file the player chose in the browser's own save dialog (Chrome, Edge, Opera on a computer). */
export class SavedFileSink implements ByteSink {
  readonly #stream: FileSystemWritableFileStream;

  private constructor(stream: FileSystemWritableFileStream) {
    this.#stream = stream;
  }

  static async open(handle: FileSystemFileHandle): Promise<SavedFileSink> {
    return new SavedFileSink(await handle.createWritable());
  }

  async write(position: number, bytes: Uint8Array): Promise<void> {
    await this.#stream.write({ type: 'write', position, data: bytes as Uint8Array<ArrayBuffer> });
  }
  close(): Promise<void> {
    return this.#stream.close();
  }
  abort(): Promise<void> {
    return this.#stream.abort();
  }
}

/**
 * The browser's private storage for this page (Firefox, Safari, phones). The finished ZIP is then offered as a normal
 * download, and removed from here the next time the page opens or a new package starts.
 */
export class PrivateStorageSink implements ByteSink {
  static readonly #folder = 'packages';
  readonly #access: FileSystemSyncAccessHandle;
  readonly #discard: () => Promise<void>;

  private constructor(access: FileSystemSyncAccessHandle, discard: () => Promise<void>) {
    this.#access = access;
    this.#discard = discard;
  }

  static async open(name: string, bytesNeeded: number): Promise<{ sink: PrivateStorageSink; handle: FileSystemFileHandle }> {
    if (!navigator.storage?.getDirectory) throw new Fault('noStorage');
    await PrivateStorageSink.clear();
    const { quota = 0, usage = 0 } = await navigator.storage.estimate();
    if (quota > 0 && quota - usage < bytesNeeded) throw new Fault('noRoom');
    const folder = await PrivateStorageSink.#open(true);
    const handle = await folder.getFileHandle(name, { create: true });
    const access = await handle.createSyncAccessHandle().catch(() => { throw new Fault('noStorage'); });
    access.truncate(0);
    return { sink: new PrivateStorageSink(access, () => folder.removeEntry(name)), handle };
  }

  static async clear(): Promise<void> {
    try {
      const root = await navigator.storage.getDirectory();
      await root.removeEntry(PrivateStorageSink.#folder, { recursive: true });
    } catch {
      // Nothing was left from last time, or another tab is still using it.
    }
  }

  static async #open(create: boolean): Promise<FileSystemDirectoryHandle> {
    try {
      const root = await navigator.storage.getDirectory();
      return await root.getDirectoryHandle(PrivateStorageSink.#folder, { create });
    } catch {
      throw new Fault('noStorage'); // private windows in some browsers
    }
  }

  async write(position: number, bytes: Uint8Array): Promise<void> {
    let done = 0;
    while (done < bytes.length) {
      const wrote = this.#access.write(bytes.subarray(done) as Uint8Array<ArrayBuffer>, { at: position + done });
      if (wrote <= 0) throw new Fault('noRoom');
      done += wrote;
    }
  }
  async close(): Promise<void> {
    this.#access.flush();
    this.#access.close();
  }
  async abort(): Promise<void> {
    this.#access.close();
    await this.#discard();
  }
}

/** For small packages, such as an update, where the browser offers no storage (private windows in some browsers). */
export class MemorySink implements ByteSink {
  static readonly limit = 300 * 1024 * 1024;
  readonly #parts: { readonly at: number; readonly bytes: Uint8Array<ArrayBuffer> }[] = [];
  #size = 0;

  async write(position: number, bytes: Uint8Array): Promise<void> {
    if (position === this.#size) {
      this.#parts.push({ at: position, bytes: new Uint8Array(bytes) });
      this.#size += bytes.length;
      return;
    }
    // Only a checksum is ever written backwards, and it always lies inside one earlier part: its file's header.
    const part = this.#parts.findLast((p) => p.at <= position);
    if (!part || position + bytes.length > part.at + part.bytes.length) throw new Fault('writeFailed');
    part.bytes.set(bytes, position - part.at);
  }
  async close(): Promise<void> {}
  async abort(): Promise<void> {
    this.#parts.length = 0;
  }
  toFile(name: string): File {
    return new File(this.#parts.map((p) => p.bytes), name, { type: 'application/zip' });
  }
}

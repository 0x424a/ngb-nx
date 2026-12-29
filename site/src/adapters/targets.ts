// SPDX-License-Identifier: GPL-3.0-or-later
// The two package targets: a ZIP file, and a real folder such as the SD card.

import { chunksOf, type ByteSink, type ByteSource } from '../core/bytes.ts';
import { Fault } from '../core/errors.ts';
import type { PackageTarget } from '../core/packager.ts';
import { ZipWriter, type OnBytes } from '../core/zip.ts';

export class ZipTarget implements PackageTarget {
  readonly #sink: ByteSink;
  readonly #zip: ZipWriter;

  constructor(sink: ByteSink) {
    this.#sink = sink;
    this.#zip = new ZipWriter(sink);
  }

  folder(path: string): Promise<void> {
    return this.#zip.addDirectory(path);
  }
  file(path: string, source: ByteSource, _options: { keepExisting: boolean }, onBytes: OnBytes): Promise<void> {
    return this.#zip.addFile(path, source, onBytes);
  }
  async finish(): Promise<void> {
    await this.#zip.finish();
  }
  abort(): Promise<void> {
    return this.#sink.abort();
  }
}

/** Merges the package into the chosen folder. It adds and replaces files, and never deletes one. */
export class FolderTarget implements PackageTarget {
  readonly #root: FileSystemDirectoryHandle;
  readonly #known = new Map<string, Promise<FileSystemDirectoryHandle>>();

  constructor(root: FileSystemDirectoryHandle) {
    this.#root = root;
  }

  async folder(path: string): Promise<void> {
    await this.#directory(path);
  }

  async file(path: string, source: ByteSource, options: { keepExisting: boolean }, onBytes: OnBytes): Promise<void> {
    const cut = path.lastIndexOf('/');
    const parent = await this.#directory(path.slice(0, cut));
    const name = path.slice(cut + 1);
    if (options.keepExisting && (await exists(parent, name))) return;
    const handle = await parent.getFileHandle(name, { create: true });
    const stream = await handle.createWritable();
    try {
      for await (const chunk of chunksOf(source)) {
        await stream.write(chunk as Uint8Array<ArrayBuffer>);
        onBytes(chunk.length);
      }
      await stream.close();
    } catch (error) {
      await stream.abort().catch(() => undefined); // the unfinished copy is dropped, so no half file is left
      throw error;
    }
    if ((await handle.getFile()).size !== source.size) throw new Fault('writeFailed', path);
  }

  async finish(): Promise<void> {}
  async abort(): Promise<void> {}

  #directory(path: string): Promise<FileSystemDirectoryHandle> {
    let handle = this.#known.get(path);
    if (!handle) {
      const cut = path.lastIndexOf('/');
      const parent = cut < 0 ? Promise.resolve(this.#root) : this.#directory(path.slice(0, cut));
      handle = parent.then((p) => p.getDirectoryHandle(path.slice(cut + 1), { create: true }));
      this.#known.set(path, handle);
    }
    return handle;
  }
}

async function exists(folder: FileSystemDirectoryHandle, name: string): Promise<boolean> {
  try {
    await folder.getFileHandle(name);
    return true;
  } catch {
    return false;
  }
}

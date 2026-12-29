// SPDX-License-Identifier: GPL-3.0-or-later
// Carries a plan to a target. It knows nothing about ZIP files, folders or the page.

import type { ByteSource } from './bytes.ts';
import { Fault } from './errors.ts';
import type { Plan } from './plan.ts';
import type { OnBytes } from './zip.ts';

/** Somewhere a package can go: a ZIP file, or a folder on the SD card. */
export interface PackageTarget {
  folder(path: string): Promise<void>;
  file(path: string, source: ByteSource, options: { keepExisting: boolean }, onBytes: OnBytes): Promise<void>;
  finish(): Promise<void>;
  abort(): Promise<void>;
}

export interface Progress {
  readonly doneBytes: number;
  readonly totalBytes: number;
  readonly path: string;
  /** Where on the disc the reader is, or null when the current file is not on it. */
  readonly discOffset: number | null;
}

export async function carryOut(
  plan: Plan,
  target: PackageTarget,
  onProgress: (progress: Progress) => void,
  signal: AbortSignal,
): Promise<void> {
  let doneBytes = 0;
  const stopIfAsked = () => {
    if (signal.aborted) throw new Fault('cancelled');
  };
  try {
    for (const item of plan.items) {
      stopIfAsked();
      if (item.kind === 'folder') {
        await target.folder(item.path);
        continue;
      }
      let readInFile = 0;
      const report = () =>
        onProgress({
          doneBytes,
          totalBytes: plan.totalBytes,
          path: item.path,
          discOffset: item.discOffset === null ? null : item.discOffset + readInFile,
        });
      report();
      const before = doneBytes;
      await target.file(item.path, item.source, { keepExisting: item.keepExisting }, (count) => {
        stopIfAsked();
        doneBytes += count;
        readInFile += count;
        report();
      });
      doneBytes = before + item.source.size; // also right when an existing file was kept
    }
    stopIfAsked();
    await target.finish();
  } catch (error) {
    await target.abort().catch(() => undefined);
    throw error;
  }
}

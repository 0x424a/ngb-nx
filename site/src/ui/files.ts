// SPDX-License-Identifier: GPL-3.0-or-later
// Turns what a player picks or drops into one GameInput.

import type { GameInput } from '../app/protocol.ts';

/** A folder picker gives paths that start with the folder's own name. The game's paths start below it. */
export const fromFolderPicker = (files: Iterable<File>): GameInput => ({
  kind: 'folder',
  files: Array.from(files, (file) => ({ path: file.webkitRelativePath.split('/').slice(1).join('/'), file })),
});

export const fromImagePicker = (file: File): GameInput => ({ kind: 'image', file });

/** Must be called inside the drop event: the browser empties the list right after it. */
export async function fromDrop(data: DataTransfer): Promise<GameInput | null> {
  const entries = Array.from(data.items, (item) => item.webkitGetAsEntry?.() ?? null).filter((e) => e !== null);
  const folder = entries.find((e): e is FileSystemDirectoryEntry => e.isDirectory);
  if (folder) return { kind: 'folder', files: await walk(folder, '') };
  const file = data.files[0];
  return file ? fromImagePicker(file) : null;
}

async function walk(folder: FileSystemDirectoryEntry, prefix: string): Promise<{ path: string; file: File }[]> {
  const found: { path: string; file: File }[] = [];
  const reader = folder.createReader();
  // Browsers hand entries out in batches and mark the end with an empty one.
  for (;;) {
    const batch = await new Promise<FileSystemEntry[]>((done, fail) => reader.readEntries(done, fail));
    if (batch.length === 0) return found;
    for (const entry of batch) {
      const path = prefix + entry.name;
      if (entry.isDirectory) found.push(...(await walk(entry as FileSystemDirectoryEntry, `${path}/`)));
      else found.push({ path, file: await new Promise<File>((done, fail) => (entry as FileSystemFileEntry).file(done, fail)) });
    }
  }
}

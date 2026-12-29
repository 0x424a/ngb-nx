// SPDX-License-Identifier: GPL-3.0-or-later
// Asks the player where the package goes. Which ways exist depends on the browser.

import type { Destination } from '../app/protocol.ts';

interface PickerWindow {
  showSaveFilePicker?(options: { suggestedName: string; types: unknown[] }): Promise<FileSystemFileHandle>;
  showDirectoryPicker?(options: { id: string; mode: 'readwrite' }): Promise<FileSystemDirectoryHandle>;
}
const pickers = window as unknown as PickerWindow;

export const canWriteToCard = (): boolean => typeof pickers.showDirectoryPicker === 'function';

/** Null when the player closes the picker. */
export async function askForZip(name: string): Promise<Destination | null> {
  if (!pickers.showSaveFilePicker) return { kind: 'download', name };
  const types = [{ description: 'ZIP', accept: { 'application/zip': ['.zip'] } }];
  const handle = await unlessClosed(pickers.showSaveFilePicker({ suggestedName: name, types }));
  return handle && { kind: 'saved-file', handle };
}

export async function askForCard(): Promise<Destination | null> {
  const handle = await unlessClosed(pickers.showDirectoryPicker!({ id: 'sd-card', mode: 'readwrite' }));
  return handle && { kind: 'folder', handle };
}

async function unlessClosed<T>(picking: Promise<T>): Promise<T | null> {
  try {
    return await picking;
  } catch (error) {
    if (error instanceof DOMException && error.name === 'AbortError') return null;
    throw error;
  }
}

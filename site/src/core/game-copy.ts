// SPDX-License-Identifier: GPL-3.0-or-later
// The two shapes a player's copy can have, turned into one GameCopy.

import { type ByteSource } from './bytes.ts';
import { Fault } from './errors.ts';
import type { GameCopy, GameFile } from './plan.ts';
import { MAX_XBE_BYTES } from './xbe.ts';
import { Xdvdfs } from './xdvdfs.ts';

const ARCHIVE = /\.(7z|zip|rar|gz|xz|bz2|tar|cso|chd|zst)$/i;
const IMAGE = /\.(iso|xiso|img)$/i;
/** Files an operating system leaves in folders. They are not on the disc. */
const LITTER = /(^|\/)(\.DS_Store|Thumbs\.db|desktop\.ini|\._[^/]*|\.Trashes|\.Spotlight-V100|__MACOSX)(\/|$)/i;

export async function copyFromImage(name: string, image: ByteSource): Promise<GameCopy> {
  if (ARCHIVE.test(name)) throw new Fault('archive', name);
  const listing = await Xdvdfs.list(image);
  const files = listing.files.map((f): GameFile => ({ ...f, open: () => Xdvdfs.open(image, f) }));
  return { files, directories: listing.directories };
}

export interface FolderEntry {
  /** Path below the chosen folder, with "/" between parts. */
  readonly path: string;
  readonly source: ByteSource;
}

export function copyFromFolder(entries: readonly FolderEntry[]): GameCopy {
  const kept = entries.filter((e) => !LITTER.test(e.path));
  if (!kept.some((e) => e.path.toLowerCase() === 'default.xbe')) {
    const image = kept.find((e) => !e.path.includes('/') && IMAGE.test(e.path));
    throw image ? new Fault('imageInFolder', image.path) : new Fault('noXbe');
  }
  const directories = new Set<string>();
  for (const { path } of kept) {
    const parts = path.split('/').slice(0, -1);
    parts.forEach((_, i) => directories.add(parts.slice(0, i + 1).join('/')));
  }
  const files = kept.map((e): GameFile => ({ path: e.path, size: e.source.size, offset: null, open: () => e.source }));
  return { files, directories: [...directories] };
}

export async function readGameProgram(game: GameCopy): Promise<Uint8Array> {
  const entry = game.files.find((f) => f.path.toLowerCase() === 'default.xbe');
  if (!entry) throw new Fault('noXbe');
  if (entry.size > MAX_XBE_BYTES) throw new Fault('badXbe');
  return entry.open().read(0, entry.size);
}

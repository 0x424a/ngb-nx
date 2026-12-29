// SPDX-License-Identifier: GPL-3.0-or-later
// What goes on the SD card, and where. The layout is the one `ngb package` writes and the port reads
// (docs/architecture/PLATFORM_LAYER.md section 4, tools/ngbtool/package.py).

import { textSource, type ByteSource } from './bytes.ts';
import { Fault } from './errors.ts';
import { firstBadPath } from './sd-names.ts';

export const APP_FOLDER = 'switch/ngb-nx';
export const PROGRAM_NAME = 'ngb-switch.nro';
const EMPTY_FOLDERS = ['saves', 'cache', 'logs'] as const;

export interface GameFile {
  readonly path: string;
  readonly size: number;
  /** Byte position on the disc, or null for a file from a folder. */
  readonly offset: number | null;
  open(): ByteSource;
}

export interface GameCopy {
  readonly files: readonly GameFile[];
  readonly directories: readonly string[];
}

/** Small texts that travel with the program. */
export interface PackageTexts {
  readonly settings: string;
  readonly install: string;
  readonly notices: string;
  readonly license: string;
}

export interface PlannedFile {
  readonly kind: 'file';
  readonly path: string;
  readonly source: ByteSource;
  /** Set for game files read from a disc image, so progress can be shown on the disc. */
  readonly discOffset: number | null;
  /** Never replace this file when it is already on the card. */
  readonly keepExisting: boolean;
}
export interface PlannedFolder {
  readonly kind: 'folder';
  readonly path: string;
}
export type PlannedItem = PlannedFile | PlannedFolder;

export interface Plan {
  readonly items: readonly PlannedItem[];
  readonly totalBytes: number;
}

export function planFirstInstall(game: GameCopy, program: ByteSource | null, texts: PackageTexts): Plan {
  if (!game.files.some((f) => f.path.toLowerCase() === 'default.xbe')) throw new Fault('noXbe');
  const bad = firstBadPath([...game.directories, ...game.files.map((f) => f.path)]);
  if (bad !== null) throw new Fault('badName', bad);
  return toPlan([
    ...(program ? [file(PROGRAM_NAME, program)] : []),
    file('settings.toml', textSource(texts.settings), { keepExisting: true }),
    ...paperwork(texts),
    ...EMPTY_FOLDERS.map(folder),
    folder('game'),
    ...game.directories.map((d) => folder(`game/${d}`)),
    ...game.files.map((f) => file(`game/${f.path}`, f.open(), { discOffset: f.offset })),
  ]);
}

/** Only the program and its notices. Settings, saves and game files on the card stay as they are. */
export function planUpdate(program: ByteSource, texts: Pick<PackageTexts, 'notices' | 'license'>): Plan {
  return toPlan([file(PROGRAM_NAME, program), ...licenses(texts)]);
}

function paperwork(texts: PackageTexts): PlannedItem[] {
  return [file('INSTALL.txt', textSource(crlf(texts.install))), ...licenses(texts)];
}

function licenses(texts: Pick<PackageTexts, 'notices' | 'license'>): PlannedItem[] {
  return [
    folder('licenses'),
    file('licenses/NOTICES.txt', textSource(crlf(texts.notices))),
    file('licenses/LICENSE-GPL-3.0.txt', textSource(crlf(texts.license))),
  ];
}

const crlf = (text: string) => text.replace(/\r?\n/g, '\r\n');

const folder = (path: string): PlannedFolder => ({ kind: 'folder', path: `${APP_FOLDER}/${path}` });

const file = (path: string, source: ByteSource, extra: Partial<PlannedFile> = {}): PlannedFile => ({
  kind: 'file',
  path: `${APP_FOLDER}/${path}`,
  source,
  discOffset: null,
  keepExisting: false,
  ...extra,
});

const toPlan = (items: PlannedItem[]): Plan => ({
  items: [folderAt('switch'), folderAt(APP_FOLDER), ...items],
  totalBytes: items.reduce((sum, item) => sum + (item.kind === 'file' ? item.source.size : 0), 0),
});
const folderAt = (path: string): PlannedFolder => ({ kind: 'folder', path });

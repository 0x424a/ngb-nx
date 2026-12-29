// SPDX-License-Identifier: GPL-3.0-or-later
// Messages between the page and its worker. Files and handles travel by reference, never by content.

import type { FaultCode } from '../core/errors.ts';
import type { Progress } from '../core/packager.ts';
import type { Verdict } from '../core/releases.ts';
import type { Choices } from '../core/settings.ts';

export type GameInput =
  | { readonly kind: 'image'; readonly file: File }
  | { readonly kind: 'folder'; readonly files: readonly { readonly path: string; readonly file: File }[] };

export type Destination =
  | { readonly kind: 'saved-file'; readonly handle: FileSystemFileHandle }
  | { readonly kind: 'download'; readonly name: string }
  | { readonly kind: 'folder'; readonly handle: FileSystemDirectoryHandle };

/** One file's place on the disc, for the drawing. */
export type DiscMark = readonly [offset: number, size: number];

export interface GameReport {
  readonly verdict: Verdict;
  readonly titleName: string;
  readonly regions: readonly string[];
  readonly version: number;
  readonly sha256: string;
  readonly files: number;
  readonly bytes: number;
  readonly marks: readonly DiscMark[];
  readonly imageBytes: number;
}

export type Request =
  | { readonly type: 'inspect-game'; readonly input: GameInput }
  | { readonly type: 'inspect-program'; readonly file: File }
  | {
      readonly type: 'pack';
      readonly scope: 'first-install' | 'update';
      readonly program: File | null;
      readonly choices: Choices;
      /** INSTALL.txt, in the page's language. */
      readonly installText: string;
      readonly destination: Destination;
    }
  | { readonly type: 'cancel' };

export type Reply =
  | { readonly type: 'game'; readonly report: GameReport }
  | { readonly type: 'program'; readonly size: number; readonly isGameBuild: boolean }
  | { readonly type: 'progress'; readonly progress: Progress }
  | { readonly type: 'packed'; readonly download: File | null }
  | { readonly type: 'fault'; readonly code: FaultCode; readonly detail: string };

// SPDX-License-Identifier: GPL-3.0-or-later
// The installer's states and the moves between them. No browser here, so tests can walk through it.

import type { GameReport, Reply } from '../app/protocol.ts';
import type { FaultCode } from '../core/errors.ts';
import type { Progress } from '../core/packager.ts';

export interface Program {
  readonly name: string;
  readonly size: number;
  readonly isGameBuild: boolean;
}
export type Scope = 'first-install' | 'update';
export type Place = 'zip' | 'card';

export type State =
  | { readonly at: 'idle' }
  | { readonly at: 'reading' }
  | { readonly at: 'checked'; readonly report: GameReport; readonly accepted: boolean; readonly program: Program | null; readonly programFault: FaultCode | null }
  | { readonly at: 'update'; readonly program: Program | null; readonly programFault: FaultCode | null }
  | { readonly at: 'packing'; readonly scope: Scope; readonly place: Place; readonly progress: Progress | null; readonly from: Ready }
  | { readonly at: 'done'; readonly scope: Scope; readonly place: Place; readonly download: File | null; readonly hasProgram: boolean }
  | { readonly at: 'failed'; readonly code: FaultCode; readonly detail: string; readonly from: Ready | null };
/** A state a failed or stopped job can go back to. */
export type Ready = Extract<State, { at: 'checked' | 'update' }>;

export type Move =
  | { readonly do: 'read' }
  | { readonly do: 'accept' }
  | { readonly do: 'drop-program' }
  | { readonly do: 'update' }
  | { readonly do: 'pack'; readonly place: Place }
  | { readonly do: 'retry' }
  | { readonly do: 'reset' }
  | { readonly do: 'reply'; readonly reply: Reply };

const IDLE: State = { at: 'idle' };
const isReady = (s: State): s is Ready => s.at === 'checked' || s.at === 'update';

export function next(state: State, move: Move, programName = ''): State {
  switch (move.do) {
    case 'read':
      return { at: 'reading' };
    case 'accept':
      return state.at === 'checked' ? { ...state, accepted: true } : state;
    case 'drop-program':
      return isReady(state) ? { ...state, program: null, programFault: null } : state;
    case 'update':
      return { at: 'update', program: null, programFault: null };
    case 'pack':
      return isReady(state)
        ? { at: 'packing', scope: state.at === 'update' ? 'update' : 'first-install', place: move.place, progress: null, from: state }
        : state;
    case 'retry':
      return state.at === 'failed' && state.from ? state.from : IDLE;
    case 'reset':
      return IDLE;
    case 'reply':
      return onReply(state, move.reply, programName);
  }
}

function onReply(state: State, reply: Reply, programName: string): State {
  switch (reply.type) {
    case 'game': {
      if (state.at !== 'reading') return state;
      const { verdict } = reply.report;
      return { at: 'checked', report: reply.report, accepted: verdict === 'match' || verdict === 'sections', program: null, programFault: null };
    }
    case 'program':
      return isReady(state)
        ? { ...state, program: { name: programName, size: reply.size, isGameBuild: reply.isGameBuild }, programFault: null }
        : state;
    case 'progress':
      return state.at === 'packing' ? { ...state, progress: reply.progress } : state;
    case 'packed':
      return state.at === 'packing'
        ? { at: 'done', scope: state.scope, place: state.place, download: reply.download, hasProgram: state.from.program !== null }
        : state;
    case 'fault':
      // A bad program file is a small matter: say so next to its button and keep the disc.
      if (isReady(state)) return { ...state, program: null, programFault: reply.code };
      return { at: 'failed', code: reply.code, detail: reply.detail, from: state.at === 'packing' ? state.from : null };
  }
}

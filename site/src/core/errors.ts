// SPDX-License-Identifier: GPL-3.0-or-later
// Every failure a player can meet has a code. The words live in the dictionaries (src/content), never here.

export type FaultCode =
  | 'archive'
  | 'emptyFile'
  | 'notXbox'
  | 'truncated'
  | 'damaged'
  | 'noXbe'
  | 'imageInFolder'
  | 'badXbe'
  | 'badName'
  | 'notNro'
  | 'shortNro'
  | 'noRoom'
  | 'noStorage'
  | 'writeDenied'
  | 'writeFailed'
  | 'readFailed'
  | 'cancelled';

export class Fault extends Error {
  readonly code: FaultCode;
  /** A file name or number to show next to the message. Shown as text, never as markup. */
  readonly detail: string;

  constructor(code: FaultCode, detail = '') {
    super(detail ? `${code}: ${detail}` : code);
    this.name = 'Fault';
    this.code = code;
    this.detail = detail;
  }
}

/** Turns whatever a browser API threw into a Fault, so the page never shows a raw exception. */
export function asFault(error: unknown, fallback: FaultCode = 'writeFailed'): Fault {
  if (error instanceof Fault) return error;
  const name = error instanceof Error ? error.name : '';
  const detail = error instanceof Error ? error.message : String(error);
  switch (name) {
    case 'AbortError':
      return new Fault('cancelled');
    case 'QuotaExceededError':
      return new Fault('noRoom');
    case 'NotAllowedError':
    case 'SecurityError':
    case 'NoModificationAllowedError':
      return new Fault('writeDenied', detail);
    case 'NotReadableError':
    case 'NotFoundError':
    case 'ShortReadError':
      return new Fault('readFailed', detail);
    default:
      return new Fault(fallback, detail);
  }
}

// SPDX-License-Identifier: GPL-3.0-or-later
import { fill } from '../content/dictionary-fill.ts';

const UNITS = ['B', 'KB', 'MB', 'GB'] as const;

/** Sizes in decimal units, as shops and card labels count them. */
export function formatBytes(bytes: number, language: string): string {
  let unit = 0;
  let value = bytes;
  while (value >= 1000 && unit < UNITS.length - 1) {
    value /= 1000;
    unit++;
  }
  const digits = unit < 2 || value >= 100 ? 0 : value >= 10 ? 1 : 2;
  return `${new Intl.NumberFormat(language, { maximumFractionDigits: digits }).format(value)} ${UNITS[unit]}`;
}

export function formatTime(seconds: number, texts: { readonly minutes: string; readonly seconds: string }): string {
  return seconds >= 90
    ? fill(texts.minutes, { n: Math.round(seconds / 60) })
    : fill(texts.seconds, { n: Math.max(5, Math.ceil(seconds / 5) * 5) });
}

/** Remaining time from the last few seconds of progress. Says nothing until it has a fair sample. */
export class TimeLeft {
  readonly #samples: { at: number; done: number }[] = [];

  add(at: number, done: number): void {
    this.#samples.push({ at, done });
    while (this.#samples.length > 2 && at - this.#samples[0]!.at > 12_000) this.#samples.shift();
  }
  seconds(total: number): number | null {
    const first = this.#samples[0];
    const last = this.#samples.at(-1);
    if (!first || !last || last.at - first.at < 3000 || last.done <= first.done) return null;
    return ((total - last.done) * (last.at - first.at)) / (last.done - first.done) / 1000;
  }
}

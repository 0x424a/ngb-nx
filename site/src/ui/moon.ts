// SPDX-License-Identifier: GPL-3.0-or-later
// The moon that is also the disc. Once a disc is read, every file is drawn where it lies on it, and the part already
// packed lights up.

import type { DiscMark } from '../app/protocol.ts';
import type { RuntimeTexts } from '../content/page.ts';
import type { Progress } from '../core/packager.ts';
import type { State } from './state.ts';

const TRACKS = 34;
const INNER = 0.36;
const OUTER = 0.965;
const TURN = Math.PI * 2;
const START = -Math.PI / 2;
const COLOURS = { paper: '#fff3d0', shade: '#f0dcae', groove: 'rgb(94 84 58 / .13)', file: 'rgb(47 95 127 / .42)', lit: '#e2452c' };

export class Moon {
  readonly #box: HTMLElement;
  readonly #canvas: HTMLCanvasElement;
  readonly #hub: HTMLElement;
  readonly #texts: RuntimeTexts;
  readonly #base = document.createElement('canvas');
  #marks: readonly DiscMark[] = [];
  #end = 1;
  /** Files finished so far, in packing order, and how far the current one is. */
  #finished = 0;
  #head = 0;

  constructor(box: HTMLElement, texts: RuntimeTexts) {
    this.#box = box;
    this.#canvas = box.querySelector('canvas')!;
    this.#hub = box.querySelector('.hub')!;
    this.#texts = texts;
    new ResizeObserver(() => this.#resize()).observe(this.#canvas);
  }

  show(state: State): void {
    this.#box.dataset['state'] = state.at;
    if (state.at === 'checked') {
      const { marks, bytes } = state.report;
      // A folder has no places on a disc, so it becomes one long groove.
      this.#marks = marks.length ? marks : [[0, Math.max(1, bytes)]];
      this.#end = this.#marks.reduce((end, [offset, size]) => Math.max(end, offset + size), 1);
    } else if (state.at === 'idle' || state.at === 'reading' || state.at === 'update') {
      this.#marks = [];
    }
    if (state.at === 'done') this.#finished = this.#marks.length;
    else if (state.at !== 'failed') this.#finished = this.#head = 0;
    this.#hub.textContent = state.at === 'idle' ? this.#texts.hero.drop : state.at === 'packing' ? '0 %' : '';
    this.#hub.dataset['over'] = this.#texts.hero.dropNow;
    this.#paintBase();
    this.#paint();
  }

  progress({ discOffset, doneBytes, totalBytes }: Progress): void {
    this.#hub.textContent = `${Math.floor((doneBytes / Math.max(1, totalBytes)) * 100)} %`;
    if (discOffset === null) {
      if (this.#marks.length === 1) this.#head = Math.min(doneBytes, this.#end);
    } else {
      const at = this.#marks.findIndex(([offset, size]) => discOffset >= offset && discOffset <= offset + size);
      if (at >= 0) this.#finished = Math.max(this.#finished, at);
      this.#head = discOffset;
    }
    this.#paint();
  }

  #resize(): void {
    const size = Math.round(Math.min(1400, this.#canvas.clientWidth * Math.min(2, devicePixelRatio)));
    if (size === 0 || size === this.#canvas.width) return;
    for (const canvas of [this.#canvas, this.#base]) canvas.width = canvas.height = size;
    this.#paintBase();
    this.#paint();
  }

  #paintBase(): void {
    const g = this.#base.getContext('2d')!;
    const r = this.#base.width / 2;
    g.setTransform(1, 0, 0, 1, 0, 0);
    g.clearRect(0, 0, r * 2, r * 2);
    g.translate(r, r);
    const fill = g.createLinearGradient(0, -r, 0, r);
    fill.addColorStop(0.2, COLOURS.paper);
    fill.addColorStop(1, COLOURS.shade);
    g.fillStyle = fill;
    circle(g, r * 0.995);
    g.fill();
    g.strokeStyle = COLOURS.groove;
    g.lineWidth = Math.max(1, r * 0.0022);
    for (let t = 0; t <= TRACKS; t++) {
      circle(g, r * radius(t / TRACKS));
      g.stroke();
    }
    circle(g, r * (INNER - 0.035));
    g.stroke();
    this.#files(g, COLOURS.file, this.#marks, 0.62);
  }

  #paint(): void {
    const g = this.#canvas.getContext('2d')!;
    const r = this.#canvas.width / 2;
    g.setTransform(1, 0, 0, 1, 0, 0);
    g.clearRect(0, 0, r * 2, r * 2);
    g.drawImage(this.#base, 0, 0);
    g.translate(r, r);
    const lit = this.#marks.slice(0, this.#finished);
    const current = this.#marks[this.#finished];
    if (current && this.#head > current[0]) lit.push([current[0], this.#head - current[0]]);
    this.#files(g, COLOURS.lit, lit, 0.62);
  }

  /** Draws byte ranges as arcs, one groove per TRACKS-th of the disc, from the inside out as real discs are read. */
  #files(g: CanvasRenderingContext2D, colour: string, marks: readonly DiscMark[], width: number): void {
    const r = this.#canvas.width / 2;
    g.strokeStyle = colour;
    g.lineWidth = Math.max(1, ((r * (OUTER - INNER)) / TRACKS) * width);
    g.beginPath();
    for (const [offset, size] of marks) {
      const from = (offset / this.#end) * TRACKS;
      const to = Math.max(from + 0.004, ((offset + size) / this.#end) * TRACKS);
      for (let track = Math.floor(from); track < to && track < TRACKS; track++) {
        const a = START + Math.max(0, from - track) * TURN;
        const b = START + Math.min(1, to - track) * TURN;
        const at = r * radius((track + 0.5) / TRACKS);
        g.moveTo(at * Math.cos(a), at * Math.sin(a));
        g.arc(0, 0, at, a, b);
      }
    }
    g.stroke();
  }
}

const radius = (share: number) => INNER + share * (OUTER - INNER);
function circle(g: CanvasRenderingContext2D, r: number): void {
  g.beginPath();
  g.arc(0, 0, r, 0, TURN);
}

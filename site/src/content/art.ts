// SPDX-License-Identifier: GPL-3.0-or-later
// Small drawings made in code. The large pictures are in src/art; site/README.md says where each one comes from.

import { html, raw, type Markup } from './html.ts';

/** The mark: a moon with a cut through it. */
export const mark = (): Markup =>
  raw('<svg class="mark" viewBox="0 0 32 32" aria-hidden="true" focusable="false"><path d="M4.1 18.2A12 12 0 0 1 27 11.2Z"/><path class="low" d="M5.6 21.4L28.4 14.4A12 12 0 0 1 5.6 21.4Z"/></svg>');

interface PadSpot {
  readonly id: string;
  readonly x: number;
  readonly y: number;
  readonly shape: 'round' | 'small' | 'stick' | 'shoulder';
}
const PAD: readonly PadSpot[] = [
  { id: 'zl', x: 128, y: 30, shape: 'shoulder' }, { id: 'l', x: 128, y: 78, shape: 'shoulder' },
  { id: 'zr', x: 832, y: 30, shape: 'shoulder' }, { id: 'r', x: 832, y: 78, shape: 'shoulder' },
  { id: 'minus', x: 196, y: 142, shape: 'small' }, { id: 'plus', x: 764, y: 142, shape: 'small' },
  { id: 'ls', x: 112, y: 214, shape: 'stick' }, { id: 'rs', x: 848, y: 368, shape: 'stick' },
  { id: 'x', x: 848, y: 164, shape: 'round' }, { id: 'b', x: 848, y: 264, shape: 'round' },
  { id: 'y', x: 798, y: 214, shape: 'round' }, { id: 'a', x: 898, y: 214, shape: 'round' },
];

/** A plain handheld outline of our own, with a label on every control. */
export function pad(labels: ReadonlyMap<string, { button: string; sends: string }>, alt: string): Markup {
  const spot = (s: PadSpot) => {
    const { button, sends } = labels.get(s.id)!;
    const shoulder = s.shape === 'shoulder';
    const r = s.shape === 'stick' ? 42 : s.shape === 'small' ? 15 : 25;
    return html`<g class="spot ${s.shape}" data-control="${s.id}">
${shoulder ? html`<rect x="${s.x - 78}" y="${s.y - 20}" width="156" height="40" rx="12"/>` : html`<circle cx="${s.x}" cy="${s.y}" r="${r}"/>`}
<text class="sends" x="${shoulder ? s.x + 18 : s.x}" y="${s.shape === 'small' ? s.y + 38 : s.y + 7}">${sends}</text>
${shoulder ? html`<text class="own" x="${s.x - 50}" y="${s.y + 6}">${button}</text>` : s.shape === 'small' ? html`<text class="own" x="${s.x}" y="${s.y + 6}">${button}</text>` : ''}</g>`;
  };
  return html`<svg class="pad" viewBox="0 0 960 460" role="img" aria-label="${alt}">
<path class="body" d="M150 104H810C900 104 944 150 944 226V336C944 404 900 444 832 444H128C60 444 16 404 16 336V226C16 150 60 104 150 104Z"/>
<rect class="glass" x="232" y="128" width="496" height="292" rx="14"/>
<path class="cross" d="M94 306h36v36h36v36h-36v36H94v-36H58v-36h36Z"/>
${PAD.map(spot)}</svg>`;
}

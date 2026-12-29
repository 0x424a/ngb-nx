// SPDX-License-Identifier: GPL-3.0-or-later
// The page's landscape: original art, drawn here in code. Flat layers and graded skies, after woodblock prints. It
// shows no character, place, logo or screen from any game.

import { html, raw, type Markup } from './html.ts';

const W = 1600;
const H = 460;

/** Small repeatable noise, so every build draws the same hills. */
function noise(seed: number): (x: number) => number {
  const at = (n: number) => {
    const s = Math.sin(n * 127.1 + seed * 311.7) * 43758.5453;
    return s - Math.floor(s);
  };
  return (x) => {
    const i = Math.floor(x);
    const f = x - i;
    const t = f * f * (3 - 2 * f);
    return at(i) * (1 - t) + at(i + 1) * t;
  };
}

function ridge(seed: number, base: number, height: number, scale: number, jag: number): string {
  const broad = noise(seed);
  const fine = noise(seed + 9);
  const points: string[] = [];
  for (let x = 0; x <= W; x += 10) {
    const y = base - height * broad(x / scale) - jag * fine(x / 26) - jag * 0.5 * fine(x / 11);
    points.push(`${x} ${y.toFixed(1)}`);
  }
  return `M0 ${H}L${points.join('L')}L${W} ${H}Z`;
}

/** One storey with upturned eaves, centred on cx, its walls standing on y. */
function storey(cx: number, y: number, half: number, wall: number, roof: number): string {
  const top = y - wall;
  const lip = half * 1.34;
  return (
    `M${cx - half} ${y}V${top}H${cx + half}V${y}Z` +
    `M${cx - lip} ${top - 5}Q${cx - half} ${top + 5} ${cx - half * 0.5} ${top - roof}H${cx + half * 0.5}` +
    `Q${cx + half} ${top + 5} ${cx + lip} ${top - 5}Q${cx + half} ${top + 13} ${cx} ${top + 11}Q${cx - half} ${top + 13} ${cx - lip} ${top - 5}Z`
  );
}

function keep(cx: number, ground: number): string {
  const levels: [number, number, number][] = [[74, 36, 26], [58, 28, 23], [44, 24, 20], [30, 20, 26]];
  let y = ground;
  let path = `M${cx - 110} ${ground + 70}Q${cx - 92} ${ground + 20} ${cx - 84} ${ground}H${cx + 84}Q${cx + 92} ${ground + 20} ${cx + 110} ${ground + 70}Z`;
  for (const [half, wall, roof] of levels) {
    path += storey(cx, y, half, wall, roof);
    y -= wall + roof - 6;
  }
  return `${path}M${cx - 2} ${y + 4}V${y - 24}H${cx + 2}V${y + 4}Z`;
}

function pine(x: number, y: number, s: number): Markup {
  const pads: [number, number, number, number][] = [[-34, -78, 42, 11], [26, -104, 46, 12], [-16, -134, 38, 10], [18, -160, 26, 8], [-52, -48, 26, 8]];
  return html`<g transform="translate(${x} ${y}) scale(${s})">
<path d="M-7 24C-3 -22 -20 -52 -8 -92C-2 -114 4 -132 4 -160L9 -160C10 -128 6 -110 2 -90C-6 -54 12 -20 9 24Z"/>
${pads.map(([px, py, rx, ry]) => html`<ellipse cx="${px}" cy="${py}" rx="${rx}" ry="${ry}"/>`)}</g>`;
}

const WINDOWS: readonly [number, number][] = [[1218, 232], [1254, 232], [1290, 232], [1236, 180], [1272, 180], [1254, 134]];

/** The hero's foreground. The moon is a canvas behind it. */
export const landscape = (): Markup => html`<svg class="land" viewBox="0 0 ${W} ${H}" preserveAspectRatio="xMidYMax slice" aria-hidden="true" focusable="false">
<defs>
<linearGradient id="far" x1="0" y1="0" x2="0" y2="1"><stop offset=".3" stop-color="#2d617d"/><stop offset="1" stop-color="#7fa9b4"/></linearGradient>
<linearGradient id="mid" x1="0" y1="0" x2="0" y2="1"><stop offset=".35" stop-color="#16415c"/><stop offset="1" stop-color="#4c8194"/></linearGradient>
<linearGradient id="near" x1="0" y1="0" x2="0" y2="1"><stop offset=".45" stop-color="#0c2538"/><stop offset="1" stop-color="#1d4a61"/></linearGradient>
</defs>
<path fill="url(#far)" d="${ridge(3, 300, 170, 240, 16)}"/>
<path fill="url(#mid)" d="${ridge(8, 350, 140, 310, 20)}"/>
<g fill="#0c2538"><path d="${keep(1254, 268)}"/></g>
<g fill="#ffb648">${WINDOWS.map(([x, y]) => html`<rect x="${x - 4}" y="${y}" width="8" height="12"/>`)}</g>
<path fill="url(#near)" d="${ridge(21, 392, 104, 380, 9)}"/>
<g fill="#07131d">
<path d="${ridge(34, 452, 62, 430, 4)}"/>
${pine(118, 424, 1.5)}${pine(286, 440, 0.95)}${pine(1494, 430, 1.7)}
</g></svg>`;

/** Low hills for the foot of the page. */
export const horizon = (): Markup => html`<svg class="horizon" viewBox="0 0 ${W} 200" preserveAspectRatio="xMidYMax slice" aria-hidden="true" focusable="false">
<g transform="translate(0 -${H - 200})"><path fill="#16415c" d="${ridge(5, 400, 120, 330, 12)}"/><path fill="#07131d" d="${ridge(13, 440, 80, 420, 6)}"/></g></svg>`;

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

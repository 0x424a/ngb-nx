// SPDX-License-Identifier: GPL-3.0-or-later
// What each Switch button sends in the three ready-made layouts (src/platform/input_map.cpp, docs/adr/0029).

export type LayoutId = 'xbox' | 'switch' | 'classic';
export const LAYOUT_IDS: readonly LayoutId[] = ['xbox', 'switch', 'classic'];

export interface Control {
  readonly id: string;
  readonly button: string;
  readonly sends: Readonly<Record<LayoutId, string>>;
}

const always = (text: string) => ({ xbox: text, switch: text, classic: text });
const byPlace = (place: string, label: string) => ({ xbox: place, switch: label, classic: place });

export const CONTROLS: readonly Control[] = [
  { id: 'a', button: 'A', sends: byPlace('B', 'A') },
  { id: 'b', button: 'B', sends: byPlace('A', 'B') },
  { id: 'x', button: 'X', sends: byPlace('Y', 'X') },
  { id: 'y', button: 'Y', sends: byPlace('X', 'Y') },
  { id: 'l', button: 'L', sends: { xbox: 'Black', switch: 'Black', classic: 'LT' } },
  { id: 'r', button: 'R', sends: { xbox: 'White', switch: 'White', classic: 'RT' } },
  { id: 'zl', button: 'ZL', sends: { xbox: 'LT', switch: 'LT', classic: 'Black' } },
  { id: 'zr', button: 'ZR', sends: { xbox: 'RT', switch: 'RT', classic: 'White' } },
  { id: 'plus', button: '+', sends: always('Start') },
  { id: 'minus', button: '−', sends: always('Back') },
  { id: 'ls', button: 'L3', sends: always('L3') },
  { id: 'rs', button: 'R3', sends: always('R3') },
];

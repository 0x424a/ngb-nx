// SPDX-License-Identifier: GPL-3.0-or-later
// Sparks carried by the wind. They stop when nobody can see them, and never start for people who asked for less motion.

import { whileVisible } from './visible.ts';

interface Spark { x: number; y: number; size: number; rise: number; drift: number; phase: number; life: number }

const DENSITY = 15000; // square pixels per spark
const MOST = 110;

export function startEmbers(canvas: HTMLCanvasElement): void {
  const g = canvas.getContext('2d');
  if (!g) return;
  const glow = sprite();
  let sparks: Spark[] = [];

  const spark = (anywhere: boolean): Spark => {
    const near = Math.random() ** 4;
    return {
      x: Math.random() * 1.15 - 0.15, y: anywhere ? Math.random() : 1.04, size: 1.1 + Math.random() * 1.6 + near * 5,
      rise: 0.03 + Math.random() * 0.05 + near * 0.07, drift: 0.012 + Math.random() * 0.03, phase: Math.random() * 7, life: 0.35 + Math.random() * 0.75,
    };
  };
  const resize = () => {
    canvas.width = canvas.clientWidth;
    canvas.height = canvas.clientHeight;
    sparks = Array.from({ length: Math.min(MOST, Math.round((canvas.width * canvas.height) / DENSITY)) }, () => spark(true));
    draw(0, 0);
  };
  const draw = (dt: number, now: number) => {
    const { width, height } = canvas;
    g.clearRect(0, 0, width, height);
    g.globalCompositeOperation = 'lighter';
    sparks.forEach((s, i) => {
      s.y -= s.rise * dt;
      s.x += (s.drift + Math.sin(now * 0.9 + s.phase) * 0.012) * dt;
      const climbed = (1.04 - s.y) / s.life;
      if (climbed > 1) sparks[i] = spark(false);
      const flicker = 0.7 + 0.3 * Math.sin(now * 7 + s.phase * 5);
      g.globalAlpha = Math.max(0, 1 - climbed) * flicker;
      const long = s.size * 9;
      g.save();
      g.translate(s.x * width, s.y * height);
      g.rotate(-1.1 + Math.sin(now * 0.9 + s.phase) * 0.35);
      g.drawImage(glow, -long / 2, -s.size * 3, long, s.size * 6);
      g.restore();
    });
  };

  new ResizeObserver(resize).observe(canvas);
  whileVisible(canvas, draw);
}

function sprite(): HTMLCanvasElement {
  const size = 64;
  const canvas = document.createElement('canvas');
  canvas.width = canvas.height = size;
  const g = canvas.getContext('2d')!;
  const light = g.createRadialGradient(size / 2, size / 2, 0, size / 2, size / 2, size / 2);
  light.addColorStop(0, 'rgb(255 236 190)');
  light.addColorStop(0.16, 'rgb(255 170 74 / .95)');
  light.addColorStop(0.42, 'rgb(255 84 24 / .30)');
  light.addColorStop(1, 'rgb(255 60 10 / 0)');
  g.fillStyle = light;
  g.fillRect(0, 0, size, size);
  return canvas;
}

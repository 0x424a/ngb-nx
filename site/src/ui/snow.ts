// SPDX-License-Identifier: GPL-3.0-or-later
// Slow snow over the hills. It stops when nobody can see it, and never starts for people who asked for less motion.

interface Flake { x: number; y: number; r: number; speed: number; sway: number }

export function startSnow(canvas: HTMLCanvasElement): void {
  const g = canvas.getContext('2d')!;
  const calm = matchMedia('(prefers-reduced-motion: reduce)');
  let flakes: Flake[] = [];
  let visible = false;
  let frame = 0;
  let last = 0;

  const resize = () => {
    canvas.width = canvas.clientWidth;
    canvas.height = canvas.clientHeight;
    const count = Math.min(150, Math.round((canvas.width * canvas.height) / 9000));
    flakes = Array.from({ length: count }, () => ({
      x: Math.random() * canvas.width, y: Math.random() * canvas.height,
      r: 0.7 + Math.random() ** 3 * 2.6, speed: 12 + Math.random() * 26, sway: Math.random() * 6.3,
    }));
    draw(0, performance.now());
  };
  const draw = (dt: number, now: number) => {
    g.clearRect(0, 0, canvas.width, canvas.height);
    g.fillStyle = '#eef1ea';
    for (const f of flakes) {
      f.y += f.speed * dt * (0.6 + f.r / 3);
      f.x += (Math.sin(now / 2600 + f.sway) * 9 - 5) * dt;
      if (f.y > canvas.height) f.y = -4;
      if (f.x < -4) f.x = canvas.width + 3;
      g.globalAlpha = 0.35 + f.r / 6;
      g.beginPath();
      g.arc(f.x, f.y, f.r, 0, 6.3);
      g.fill();
    }
  };
  const tick = (now: number) => {
    draw(Math.min(0.05, (now - last) / 1000), now);
    last = now;
    frame = requestAnimationFrame(tick);
  };
  const update = () => {
    cancelAnimationFrame(frame);
    if (!visible || calm.matches || document.hidden) return;
    last = performance.now();
    frame = requestAnimationFrame(tick);
  };

  new ResizeObserver(resize).observe(canvas);
  new IntersectionObserver(([entry]) => {
    visible = entry!.isIntersecting;
    update();
  }).observe(canvas);
  document.addEventListener('visibilitychange', update);
  calm.addEventListener('change', update);
}

// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * Calls `draw` for every frame while the element is on screen, the tab is in front and motion is welcome.
 * `dt` and `now` are in seconds.
 */
export function whileVisible(element: HTMLElement, draw: (dt: number, now: number) => void): void {
  const calm = matchMedia('(prefers-reduced-motion: reduce)');
  let visible = false;
  let frame = 0;
  let last = 0;
  const tick = (now: number) => {
    draw(Math.min(0.05, (now - last) / 1000), now / 1000);
    last = now;
    frame = requestAnimationFrame(tick);
  };
  const update = () => {
    cancelAnimationFrame(frame);
    if (!visible || calm.matches || document.hidden) return;
    last = performance.now();
    frame = requestAnimationFrame(tick);
  };
  new IntersectionObserver(([entry]) => {
    visible = entry!.isIntersecting;
    update();
  }).observe(element);
  document.addEventListener('visibilitychange', update);
  calm.addEventListener('change', update);
}

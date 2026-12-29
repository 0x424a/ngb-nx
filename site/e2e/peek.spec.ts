import { test } from '@playwright/test';
import { fixtures, trustTheSyntheticDisc } from './support.ts';
const jobs: [string, string, number, number, string?][] = [
  ['d-1024', '/fr/', 1024, 768], ['w-hero', '/', 3440, 1440], ['d-1240', '/de/', 1240, 800], ['d-menu', '/', 1440, 1000, '#menu .console'],
];
for (const [name, path, width, height, to] of jobs) test(name, async ({ page }) => {
  await page.setViewportSize({ width, height });
  await page.goto(path);
  if (to) await page.evaluate((s) => { document.documentElement.style.scrollBehavior = 'auto'; document.querySelector(s)!.scrollIntoView(); window.scrollBy(0, 72); }, to);
  await page.waitForTimeout(1900);
  await page.screenshot({ path: `peek/${name}.jpg`, quality: 42 });
});
for (const [w, h] of [[1440, 900], [390, 844]] as const) test(`steps-${w}`, async ({ page }) => {
  await trustTheSyntheticDisc(page);
  await page.addInitScript(() => delete (window as { showSaveFilePicker?: unknown }).showSaveFilePicker);
  await page.setViewportSize({ width: w, height: h });
  await page.goto('/');
  await page.locator('[data-pick="image"]').setInputFiles(fixtures().path('trimmed.iso'));
  await page.waitForTimeout(1500);
  await page.screenshot({ path: `peek/s-${w}-checked.jpg`, quality: 42 });
  await page.locator('[data-act="zip"]').click();
  await page.waitForTimeout(1500);
  await page.screenshot({ path: `peek/s-${w}-done.jpg`, quality: 42 });
});

test('preview', async ({ page }) => {
  await page.setViewportSize({ width: 1200, height: 630 });
  await page.goto('/');
  await page.evaluate(() => {
    for (const e of document.querySelectorAll<HTMLElement>('.top nav, .languages, #stage, .note, .hub')) e.style.visibility = 'hidden';
    document.querySelector<HTMLElement>('.front')!.style.paddingTop = '9rem';
  });
  await page.waitForTimeout(1800);
  await page.screenshot({ path: 'peek/preview.jpg', quality: 88 });
});

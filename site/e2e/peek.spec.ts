import { test } from '@playwright/test';
import { fixtures, trustTheSyntheticDisc } from './support.ts';
const heroes: [string, string, number, number][] = [['h-1440', '/', 1440, 900], ['h-390', '/', 390, 844], ['h-1920-ja', '/ja/', 1920, 1080], ['h-820-de', '/de/', 820, 1180], ['h-1024-fr', '/fr/', 1024, 768], ['h-844', '/es/', 844, 390], ['h-3440', '/', 3440, 1440]];
for (const [name, path, width, height] of heroes) test(name, async ({ page }) => {
  page.on('console', (m) => console.log('PAGE', m.text()));
  await page.setViewportSize({ width, height });
  await page.goto(path);
  await page.waitForTimeout(4000);
  console.log('LIVE', name, await page.locator('.live').getAttribute('class'));
  await page.screenshot({ path: `peek/${name}.jpg`, quality: 50 });
});
for (const [w, h] of [[1440, 900], [390, 844]] as const) test(`full-${w}`, async ({ page }) => {
  await page.setViewportSize({ width: w, height: h });
  await page.emulateMedia({ reducedMotion: 'reduce' });
  await page.goto('/');
  for (const e of await page.locator('img').all()) { await e.scrollIntoViewIfNeeded(); await page.waitForTimeout(150); }
  const height = await page.evaluate(() => { window.scrollTo(0, 0); return document.documentElement.scrollHeight; });
  const step = w === 1440 ? 2000 : 2600;
  for (let i = 0; i * step < height; i++) await page.screenshot({ path: `peek/f-${w}-${i}.jpg`, quality: 38, fullPage: true, clip: { x: 0, y: i * step, width: w, height: Math.min(step, height - i * step) } });
});
for (const [w, h] of [[1440, 900], [390, 844]] as const) test(`steps-${w}`, async ({ page }) => {
  await trustTheSyntheticDisc(page);
  await page.addInitScript(() => delete (window as { showSaveFilePicker?: unknown }).showSaveFilePicker);
  await page.setViewportSize({ width: w, height: h });
  await page.goto('/');
  await page.locator('[data-pick="image"]').setInputFiles(fixtures().path('trimmed.iso'));
  await page.waitForTimeout(2500);
  await page.screenshot({ path: `peek/s-${w}-checked.jpg`, quality: 42 });
});

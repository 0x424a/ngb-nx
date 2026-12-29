import { test } from '@playwright/test';
test('preview', async ({ page }) => {
  await page.setViewportSize({ width: 1200, height: 630 });
  await page.goto('/');
  await page.evaluate(() => { for (const e of document.querySelectorAll<HTMLElement>('.top nav, .languages, #stage, .lede, .note, .credit')) e.style.visibility = 'hidden'; });
  await page.waitForTimeout(4000);
  await page.screenshot({ path: 'peek/preview.jpg', quality: 86 });
});
for (const [w, h, path] of [[1440, 900, '/es/'], [390, 844, '/ja/'], [768, 1024, '/fr/'], [1920, 1080, '/']] as const) test(`about-${w}`, async ({ page }) => {
  await page.setViewportSize({ width: w, height: h });
  await page.goto(path);
  await page.evaluate(() => { document.documentElement.style.scrollBehavior = 'auto'; document.querySelector('.about')!.scrollIntoView(); });
  await page.waitForTimeout(3000);
  await page.screenshot({ path: `peek/a-${w}.jpg`, quality: 50 });
  await page.evaluate(() => document.querySelector('.banner')!.scrollIntoView());
  await page.waitForTimeout(1500);
  await page.screenshot({ path: `peek/b-${w}.jpg`, quality: 50 });
});

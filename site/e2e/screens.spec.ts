// SPDX-License-Identifier: GPL-3.0-or-later
// Every screen from a small phone to an ultrawide monitor: nothing may stick out sideways. Also takes the pictures a
// person looks at in the workflow's artifact.

import { expect, test, type Page } from '@playwright/test';
import { LANGUAGES } from '../src/content/languages.ts';
import { fixtures, trustTheSyntheticDisc } from './support.ts';

const SCREENS = [[320, 568], [360, 740], [390, 844], [600, 960], [768, 1024], [844, 390], [1024, 768], [1180, 820], [1366, 768], [1440, 900], [1920, 1080], [2560, 1440], [3440, 1440]] as const;

const stickingOut = (page: Page) =>
  page.evaluate(() => {
    const width = document.documentElement.clientWidth;
    const inScroller = (e: Element) => e.closest('pre, .scroll, .scene, .temple, .embers, .disc, .art, h1, .kicker, .skip') !== null;
    return [...document.querySelectorAll('body *')]
      .filter((e) => !inScroller(e) && e.getClientRects().length > 0)
      .filter((e) => { const r = e.getBoundingClientRect(); return r.right > width + 1 || r.left < -1; })
      .map((e) => `${e.tagName}.${e.className} ${Math.round(e.getBoundingClientRect().right)}/${width}`)
      .concat(document.documentElement.scrollWidth > width ? ['page scrolls sideways'] : [])
      .slice(0, 8);
  });

for (const [width, height] of SCREENS) {
  test(`fits ${width} x ${height} in every language`, async ({ page }) => {
    await page.setViewportSize({ width, height });
    await page.emulateMedia({ reducedMotion: 'reduce' });
    for (const { code, page: path } of LANGUAGES) {
      await page.goto(`/${path}`);
      await page.evaluate(() => document.fonts.ready);
      await page.screenshot({ path: `shots/${width}-${code}.png` });
      expect(await stickingOut(page), code).toEqual([]);
      if (code === 'en') await page.screenshot({ path: `shots/${width}-${code}-full.jpg`, fullPage: true, quality: 70 });
    }
  });
}

for (const [width, height] of [[390, 844], [1440, 900]] as const) {
  test(`the installer's steps at ${width}`, async ({ page }) => {
    await trustTheSyntheticDisc(page);
    await page.addInitScript(() => delete (window as { showSaveFilePicker?: unknown }).showSaveFilePicker);
    await page.setViewportSize({ width, height });
    await page.goto('/');
    await page.locator('[data-pick="image"]').setInputFiles(fixtures().path('trimmed.iso'));
    await expect(page.locator('.slip.good')).toBeVisible();
    await page.waitForTimeout(600);
    await page.screenshot({ path: `shots/${width}-step-checked.png` });
    expect(await stickingOut(page)).toEqual([]);
    await page.locator('[data-act="zip"]').click();
    await expect(page.locator('.slip')).toContainText('Your package is ready');
    await page.waitForTimeout(600);
    await page.screenshot({ path: `shots/${width}-step-done.png` });
  });
}

test('the capture stays in place when motion or WebGL is off', async ({ page }) => {
  await page.emulateMedia({ reducedMotion: 'reduce' });
  await page.goto('/');
  const capture = page.locator('.shot img');
  await expect(capture).toBeVisible();
  expect(await capture.evaluate((e: HTMLImageElement) => e.complete && e.naturalWidth)).toBe(1600);
  await expect(page.locator('.live')).toHaveCSS('opacity', '0');
});

test('the picture for link previews', async ({ page }) => {
  await page.setViewportSize({ width: 1200, height: 630 });
  await page.goto('/');
  // Styles set from a test, because the page's policy refuses added style sheets.
  await page.evaluate(() => {
    for (const e of document.querySelectorAll<HTMLElement>('.top nav, .languages, #stage, .lede, .note, .credit')) e.style.visibility = 'hidden';
  });
  await page.waitForTimeout(2500);
  await expect(page.locator('h1')).toBeVisible();
  await page.screenshot({ path: 'shots/preview.png', type: 'png' });
});

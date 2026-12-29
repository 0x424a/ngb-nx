// SPDX-License-Identifier: GPL-3.0-or-later
// Every screen from a small phone to an ultrawide monitor: nothing may stick out sideways. Also takes the pictures a
// person looks at in the workflow's artifact.

import { expect, test, type Page } from '@playwright/test';
import { LANGUAGES } from '../src/content/languages.ts';
import { PAGES, pathOf } from '../src/content/pages.ts';
import { fixtures, trustTheSyntheticDisc } from './support.ts';

const SCREENS = [[320, 568], [360, 740], [390, 844], [600, 960], [768, 1024], [844, 390], [1024, 768], [1180, 820], [1366, 768], [1440, 900], [1920, 1080], [2560, 1440], [3440, 1440]] as const;

const stickingOut = (page: Page) =>
  page.evaluate(() => {
    const width = document.documentElement.clientWidth;
    const inScroller = (e: Element) => e.closest('pre, .scroll, .shot, .cover-art, .skip') !== null;
    return [...document.querySelectorAll('body *')]
      .filter((e) => !inScroller(e) && e.getClientRects().length > 0)
      .filter((e) => { const r = e.getBoundingClientRect(); return r.right > width + 1 || r.left < -1; })
      .map((e) => `${e.tagName}.${e.className} ${Math.round(e.getBoundingClientRect().right)}/${width}`)
      .concat(document.documentElement.scrollWidth > width ? ['page scrolls sideways'] : [])
      .slice(0, 8);
  });

/** On the first page everything stands over the picture, so nothing may run into anything else or leave the screen. */
const overlaps = (page: Page) =>
  page.evaluate(() => {
    const boxes = ['.top', '.poster h1 span:nth-child(1)', '.poster h1 span:nth-child(2)', '.poster h1 span:nth-child(3)', '.enter', '.credit']
      .map((selector) => ({ selector, r: document.querySelector(selector)!.getBoundingClientRect() }));
    const meet = (a: DOMRect, b: DOMRect) => a.left < b.right - 1 && b.left < a.right - 1 && a.top < b.bottom - 1 && b.top < a.bottom - 1;
    return [
      ...boxes.flatMap((a, i) => boxes.slice(i + 1).filter((b) => meet(a.r, b.r)).map((b) => `${a.selector} meets ${b.selector}`)),
      ...boxes.filter(({ r }) => r.top < 0 || r.bottom > Math.max(innerHeight, document.documentElement.scrollHeight) + 1).map(({ selector }) => `${selector} leaves the screen`),
    ];
  });

for (const [width, height] of SCREENS) {
  test(`fits ${width} x ${height} in every language`, async ({ page }) => {
    test.setTimeout(120_000); // 24 pages with pictures of each; the widest take about half a minute on a busy runner
    await page.setViewportSize({ width, height });
    await page.emulateMedia({ reducedMotion: 'reduce' });
    for (const language of LANGUAGES) {
      for (const p of PAGES) {
        await page.goto(`/${pathOf(language, p)}`);
        await page.evaluate(() => document.fonts.ready);
        const name = `shots/${width}-${p.id}-${language.code}`;
        await page.screenshot({ path: `${name}.png` });
        expect(await stickingOut(page), `${p.id} ${language.code}`).toEqual([]);
        if (p.id === 'home') expect(await overlaps(page), language.code).toEqual([]);
        else if (language.code === 'en') await page.screenshot({ path: `${name}-full.jpg`, fullPage: true, quality: 70 });
      }
    }
  });
}

for (const [width, height] of [[390, 844], [1440, 900]] as const) {
  test(`the installer's steps at ${width}`, async ({ page }) => {
    await trustTheSyntheticDisc(page);
    await page.addInitScript(() => delete (window as { showSaveFilePicker?: unknown }).showSaveFilePicker);
    await page.setViewportSize({ width, height });
    await page.goto('/install/');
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

test('the picture for link previews', async ({ page }) => {
  await page.setViewportSize({ width: 1200, height: 630 });
  await page.emulateMedia({ reducedMotion: 'reduce' });
  await page.goto('/');
  // Styles set from a test, because the page's policy refuses added style sheets.
  await page.evaluate(() => {
    for (const e of document.querySelectorAll<HTMLElement>('.top nav, .languages, .enter, .credit')) e.style.visibility = 'hidden';
  });
  await expect(page.locator('h1')).toBeVisible();
  await page.screenshot({ path: 'shots/preview.png', type: 'png' });
});

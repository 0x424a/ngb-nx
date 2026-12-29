// SPDX-License-Identifier: GPL-3.0-or-later
// The pages around the installer: getting about, the menu copy, the button map, languages, and use without a mouse or
// scripts.

import AxeBuilder from '@axe-core/playwright';
import { expect, test } from '@playwright/test';
import { LANGUAGES } from '../src/content/languages.ts';
import { OLD_SECTIONS, PAGES, pathOf } from '../src/content/pages.ts';

test('the hidden menu works from the keyboard', async ({ page }) => {
  await page.goto('/menu/');
  await page.getByRole('tab', { name: 'Graphics' }).focus();
  await page.keyboard.press('ArrowRight');
  await expect(page.getByRole('tab', { name: 'Performance' })).toBeFocused();
  await page.keyboard.press('Tab');
  await page.keyboard.press('ArrowDown');
  const mode = page.getByRole('spinbutton', { name: 'Frame rate mode' });
  await expect(mode).toBeFocused();
  await page.keyboard.press('ArrowRight');
  await expect(mode).toContainText('30 (no CPU saving)');
});

test('holding − and R closes and opens the menu, a tap does not', async ({ page }) => {
  await page.goto('/menu/');
  const hold = page.locator('.hold');
  await hold.click();
  await expect(page.locator('.osd')).not.toHaveClass(/closed/);
  await hold.click({ delay: 650 });
  await expect(page.locator('.osd')).toHaveClass(/closed/);
  await hold.focus();
  await page.keyboard.down('Space');
  await page.waitForTimeout(650);
  await page.keyboard.up('Space');
  await expect(page.locator('.osd')).not.toHaveClass(/closed/);
});

test('the button map follows the layout', async ({ page }) => {
  await page.goto('/menu/');
  const sends = page.locator('[data-control="l"] .sends');
  await expect(sends).toHaveText('Black');
  await page.getByRole('radio', { name: /Classic/ }).check();
  await expect(sends).toHaveText('LT');
});

test('commands follow the typed path', async ({ page }) => {
  await page.goto('/install/');
  await page.getByLabel('Where is your disc image?').fill("~/My Games/Bob's disc.iso");
  await expect(page.locator('#cmd-build')).toContainText(`--input ~/'My Games/Bob'\\''s disc.iso'`);
});

test('the first visit follows the browser language, and a choice is remembered', async ({ browser }) => {
  const context = await browser.newContext({ locale: 'pt-PT', baseURL: 'http://localhost:4173/' });
  const page = await context.newPage();
  await page.goto('/');
  await expect(page).toHaveURL(/\/pt-br\/$/);
  await page.locator('.languages summary').click();
  await page.locator('[data-language="en"]').click();
  await expect(page.locator('html')).toHaveAttribute('lang', 'en');
  await page.goto('/');
  await expect(page.locator('html')).toHaveAttribute('lang', 'en');
  await context.close();
});

test('a page picks the language too, and the menu keeps the page', async ({ browser }) => {
  const context = await browser.newContext({ locale: 'de-DE', baseURL: 'http://localhost:4173/' });
  const page = await context.newPage();
  await page.goto('/status/#help');
  await expect(page).toHaveURL(/\/de\/status\/#help$/);
  await page.locator('.languages summary').click();
  await page.locator('[data-language="ja"]').click();
  await expect(page).toHaveURL(/\/ja\/status\/$/);
  await context.close();
});

test('the first page leads to every other one', async ({ page }) => {
  await page.setViewportSize({ width: 360, height: 740 });
  await page.goto('/es/');
  await page.getByRole('link', { name: 'Empezar la instalación' }).click();
  await expect(page).toHaveURL(/\/es\/install\/$/);
  await page.locator('.top nav a').nth(1).click();
  await expect(page).toHaveURL(/\/es\/menu\/$/);
  await page.locator('.top nav a').nth(2).click();
  await expect(page).toHaveURL(/\/es\/status\/$/);
  await page.locator('.brand').click();
  await expect(page).toHaveURL(/\/es\/$/);
});

test('links to the sections of the old single page still arrive', async ({ page }) => {
  for (const [section, address] of Object.entries(OLD_SECTIONS)) {
    await page.goto('/status/'); // so the next line loads the first page, and does not only change its hash
    await page.goto(`/#${section}`);
    await expect(page).toHaveURL(`http://localhost:4173/${address}`);
    const hash = new URL(page.url()).hash;
    if (hash) await expect(page.locator(hash)).toBeInViewport();
  }
});

for (const language of LANGUAGES) {
  test(`${language.code} has no accessibility violations`, async ({ page }) => {
    await page.emulateMedia({ reducedMotion: 'reduce' });
    for (const p of PAGES) {
      await page.goto(`/${pathOf(language, p)}`);
      const { violations } = await new AxeBuilder({ page }).withTags(['wcag2a', 'wcag2aa', 'wcag21aa', 'wcag22aa']).analyze();
      expect(violations.map((v) => `${p.id} ${v.id}: ${v.nodes.map((n) => n.target).join(' | ')}`)).toEqual([]);
    }
  });
}

test('every page can be read without scripts', async ({ browser }) => {
  const context = await browser.newContext({ javaScriptEnabled: false, baseURL: 'http://localhost:4173/' });
  const page = await context.newPage();
  await page.goto('/');
  await expect(page.locator('h1')).toBeVisible();
  await page.goto('/install/');
  await expect(page.locator('#cmd-build')).toBeVisible();
  await page.goto('/menu/');
  await expect(page.locator('#page-save')).toBeVisible();
  await context.close();
});

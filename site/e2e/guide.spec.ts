// SPDX-License-Identifier: GPL-3.0-or-later
// The guide around the installer: the menu copy, the button map, languages, and use without a mouse or scripts.

import AxeBuilder from '@axe-core/playwright';
import { expect, test } from '@playwright/test';
import { LANGUAGES } from '../src/content/languages.ts';

test('the hidden menu works from the keyboard', async ({ page }) => {
  await page.goto('/');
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
  await page.goto('/');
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
  await page.goto('/');
  const sends = page.locator('[data-control="l"] .sends');
  await expect(sends).toHaveText('Black');
  await page.getByRole('radio', { name: /Classic/ }).check();
  await expect(sends).toHaveText('LT');
});

test('commands follow the typed path', async ({ page }) => {
  await page.goto('/');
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

for (const { code, page: path } of LANGUAGES) {
  test(`${code} has no accessibility violations`, async ({ page }) => {
    await page.emulateMedia({ reducedMotion: 'reduce' });
    await page.goto(`/${path}`);
    const { violations } = await new AxeBuilder({ page }).withTags(['wcag2a', 'wcag2aa', 'wcag21aa', 'wcag22aa']).analyze();
    expect(violations.map((v) => `${v.id}: ${v.nodes.map((n) => n.target).join(' | ')}`)).toEqual([]);
  });
}

test('the guide can be read without scripts', async ({ browser }) => {
  const context = await browser.newContext({ javaScriptEnabled: false, baseURL: 'http://localhost:4173/' });
  const page = await context.newPage();
  await page.goto('/');
  await expect(page.locator('h1 .whole')).toBeVisible();
  await expect(page.locator('#stage')).toContainText('needs JavaScript');
  await expect(page.locator('#page-save')).toBeVisible();
  await context.close();
});

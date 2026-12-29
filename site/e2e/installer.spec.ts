// SPDX-License-Identifier: GPL-3.0-or-later
// The player's whole way through the installer, with synthetic discs, in three browser engines.

import { expect, test, type Page } from '@playwright/test';
import { fixtures, readZip, readZipText, trustTheSyntheticDisc, withoutSavePicker } from './support.ts';

const image = (page: Page) => page.locator('[data-pick="image"]');
const title = (page: Page) => page.locator('#stage h3');

test('from disc to zip, with the program and first settings', async ({ page }, info) => {
  await trustTheSyntheticDisc(page);
  await withoutSavePicker(page);
  await page.goto('/install/');
  await image(page).setInputFiles(fixtures().path('full.iso'));
  await expect(title(page)).toHaveText('This is the right disc');
  await page.locator('[data-pick="program"]').setInputFiles(fixtures().path('ngb-switch.nro'));
  await expect(page.locator('.program-row')).toContainText('ngb-switch.nro');
  await page.getByText('First settings').click();
  await page.locator('#stage').getByLabel('Game language').selectOption('spanish');
  await page.locator('#stage').getByLabel('Buttons').selectOption('classic');

  const downloading = page.waitForEvent('download');
  await page.getByRole('button', { name: 'Save as a zip' }).click();
  const zip = info.outputPath('ngb-nx-sd.zip');
  await (await downloading).saveAs(zip);
  await expect(title(page)).toHaveText('Your package is ready');

  const found = readZip(zip);
  for (const [path, hash] of Object.entries(fixtures().expected.files)) expect(found[`switch/ngb-nx/game/${path}`]).toBe(hash);
  expect(Object.keys(found)).toContain('switch/ngb-nx/ngb-switch.nro');
  const settings = readZipText(zip, 'switch/ngb-nx/settings.toml');
  expect(settings).toContain('game_language = "spanish"');
  expect(settings).toContain('layout_preset = "classic"');
});

test('an unpacked folder works too, and the page says the program is missing', async ({ page }) => {
  await trustTheSyntheticDisc(page);
  await withoutSavePicker(page);
  await page.goto('/es/install/');
  await page.locator('[data-pick="folder"]').setInputFiles(fixtures().path('extracted'));
  await expect(page.locator('.slip.good h3')).toBeVisible();
  await page.locator('[data-act="zip"]').click();
  await expect(page.locator('.slip .warning')).toContainText('ngb-switch.nro');
});

test('an unsupported copy is explained before anything is packed', async ({ page }) => {
  await page.goto('/install/');
  await image(page).setInputFiles(fixtures().path('trimmed.iso'));
  await expect(title(page)).toHaveText('This copy is not supported yet');
  await expect(page.locator('[data-act="zip"]')).toHaveCount(0);
  await page.getByRole('button', { name: 'Prepare it anyway' }).click();
  await expect(page.locator('[data-act="zip"]')).toBeVisible();
});

for (const [file, words] of [
  ['not-a-disc.iso', 'This is not an Xbox disc image'],
  ['truncated.iso', 'The disc image is cut short'],
] as const) {
  test(`${file} gets a plain answer and a way back`, async ({ page }) => {
    await page.goto('/install/');
    await image(page).setInputFiles(fixtures().path(file));
    await expect(page.locator('.slip.warn')).toContainText(words);
    await page.getByRole('button', { name: 'Choose another' }).click();
    await expect(image(page)).toBeAttached();
  });
}

test('an update holds the program and leaves saves and settings alone', async ({ page }, info) => {
  await withoutSavePicker(page);
  await page.goto('/install/');
  await page.getByRole('button', { name: /Update only the program/ }).click();
  await page.locator('[data-pick="program"]').setInputFiles(fixtures().path('not-a-disc.iso'));
  await expect(page.getByRole('alert')).toContainText('This is not a Switch program');
  await page.locator('[data-pick="program"]').setInputFiles(fixtures().path('ngb-switch.nro'));
  const downloading = page.waitForEvent('download');
  await page.locator('[data-act="zip"]').click();
  const zip = info.outputPath('update.zip');
  await (await downloading).saveAs(zip);
  const names = Object.keys(readZip(zip));
  expect(names).toContain('switch/ngb-nx/ngb-switch.nro');
  expect(names.filter((n) => /settings|saves|game\//.test(n))).toEqual([]);
});

test('nothing is requested after the page has loaded', async ({ page, context }) => {
  await withoutSavePicker(page);
  await page.goto('/install/', { waitUntil: 'networkidle' });
  const requests: string[] = [];
  page.on('request', (r) => r.url().startsWith('blob:') || requests.push(r.url()));
  await context.setOffline(true);
  await image(page).setInputFiles(fixtures().path('trimmed.iso'));
  await page.getByRole('button', { name: 'Prepare it anyway' }).click();
  await page.locator('[data-act="zip"]').click();
  await expect(title(page)).toHaveText('Your package is ready');
  expect(requests).toEqual([]);
});

test('writes straight to a card, keeps its settings and other files', async ({ page, browserName }) => {
  test.skip(browserName !== 'chromium', 'only Chromium browsers can open a folder for writing');
  // The browser's private storage stands in for the card: same interface, no system dialog.
  await page.addInitScript(() => {
    (window as unknown as { showDirectoryPicker: unknown }).showDirectoryPicker = () => navigator.storage.getDirectory();
  });
  await page.goto('/install/');
  await page.evaluate(async () => {
    const card = await navigator.storage.getDirectory();
    const folder = await (await card.getDirectoryHandle('switch', { create: true })).getDirectoryHandle('ngb-nx', { create: true });
    const stream = await (await folder.getFileHandle('settings.toml', { create: true })).createWritable();
    await stream.write('mine');
    await stream.close();
    await (await card.getDirectoryHandle('switch')).getFileHandle('other.nro', { create: true });
  });
  await image(page).setInputFiles(fixtures().path('trimmed.iso'));
  await page.getByRole('button', { name: 'Prepare it anyway' }).click();
  await page.getByRole('button', { name: 'Write to the SD card' }).click();
  await expect(title(page)).toHaveText('The card is ready');
  const after = await page.evaluate(async () => {
    const top = await (await navigator.storage.getDirectory()).getDirectoryHandle('switch');
    const folder = await top.getDirectoryHandle('ngb-nx');
    const xbe = await (await (await folder.getDirectoryHandle('game')).getFileHandle('default.xbe')).getFile();
    const hash = new Uint8Array(await crypto.subtle.digest('SHA-256', await xbe.arrayBuffer()));
    return {
      settings: await (await (await folder.getFileHandle('settings.toml')).getFile()).text(),
      other: (await top.getFileHandle('other.nro')).name,
      xbe: Array.from(hash, (b) => b.toString(16).padStart(2, '0')).join(''),
    };
  });
  expect(after).toEqual({ settings: 'mine', other: 'other.nro', xbe: fixtures().expected.xbe_sha256 });
});

test('a disc can be dropped anywhere on the page', async ({ page }) => {
  await page.goto('/install/');
  const data = await page.evaluateHandle(() => {
    const transfer = new DataTransfer();
    transfer.items.add(new File([new Uint8Array(4096)], 'game.iso'));
    return transfer;
  });
  await page.dispatchEvent('main', 'drop', { dataTransfer: data });
  await expect(page.locator('.slip.warn')).toContainText('This is not an Xbox disc image');
});

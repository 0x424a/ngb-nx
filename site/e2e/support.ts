// SPDX-License-Identifier: GPL-3.0-or-later
import { execFileSync } from 'node:child_process';
import type { Page } from '@playwright/test';
import { fixtures, PYTHON } from '../tests/fixtures.ts';
import repo from '../src/repo-data.json' with { type: 'json' };

export { fixtures };

/** Teaches the page's worker that the synthetic program is the supported release. The real one can never be here. */
export async function trustTheSyntheticDisc(page: Page): Promise<void> {
  await page.route('**/packer.worker-*.js', async (route) => {
    const response = await route.fetch();
    const body = (await response.text())
      .replaceAll(repo.releases[0]!.sha256, fixtures().expected.xbe_sha256)
      .replaceAll(repo.releases[0]!.sectionsSha256, fixtures().expected.sections_sha256);
    await route.fulfill({ response, body });
  });
}

/** Firefox and Safari have no save picker. This gives Chromium the same path, and the test a download to look at. */
export const withoutSavePicker = (page: Page) =>
  page.addInitScript(() => {
    delete (window as { showSaveFilePicker?: unknown }).showSaveFilePicker;
  });

/** Reads a zip with Python, so the check does not share code with the page. */
export function readZip(path: string): Record<string, string> {
  const script =
    'import sys,json,zipfile,hashlib\nz=zipfile.ZipFile(sys.argv[1])\nassert z.testzip() is None\n' +
    'print(json.dumps({n: hashlib.sha256(z.read(n)).hexdigest() for n in z.namelist()}))';
  return JSON.parse(execFileSync(PYTHON, ['-I', '-c', script, path], { encoding: 'utf8' })) as Record<string, string>;
}
export const readZipText = (path: string, name: string): string =>
  execFileSync(PYTHON, ['-I', '-c', 'import sys,zipfile\nsys.stdout.buffer.write(zipfile.ZipFile(sys.argv[1]).read(sys.argv[2]))', path, name], { encoding: 'utf8' });

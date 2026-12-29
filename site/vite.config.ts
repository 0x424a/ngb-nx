// SPDX-License-Identifier: GPL-3.0-or-later
import { fileURLToPath } from 'node:url';
import { defineConfig } from 'vitest/config';
import { LANGUAGES } from './src/content/languages.ts';
import { PAGES, pathOf } from './src/content/pages.ts';

const here = (path: string) => fileURLToPath(new URL(path, import.meta.url));

export default defineConfig({
  root: here('.'),
  base: './', // works in a folder on GitHub Pages and at the root of any other host
  build: {
    outDir: 'dist',
    target: 'es2022',
    assetsInlineLimit: 0, // the page's policy allows no fonts or pictures written into the styles
    modulePreload: { polyfill: false }, // it would fetch, and the page's policy allows no requests
    rollupOptions: { input: Object.fromEntries(LANGUAGES.flatMap((l) => PAGES.map((p) => [`${p.id}-${l.code}`, here(`${pathOf(l, p)}index.html`)]))) },
  },
  worker: { format: 'es' },
  test: { include: ['tests/**/*.test.ts'] },
});

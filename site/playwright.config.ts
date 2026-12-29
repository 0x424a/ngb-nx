// SPDX-License-Identifier: GPL-3.0-or-later
import { defineConfig, devices } from '@playwright/test';

const address = 'http://localhost:4173/';

export default defineConfig({
  testDir: 'e2e',
  fullyParallel: true,
  forbidOnly: !!process.env['CI'],
  workers: process.env['CI'] ? 3 : undefined,
  reporter: [['list'], ['html', { open: 'never' }]],
  use: { baseURL: address, locale: 'en-US', trace: 'retain-on-failure' },
  webServer: { command: 'npm run preview', url: address },
  projects: [
    { name: 'chromium', use: devices['Desktop Chrome'] },
    { name: 'firefox', use: devices['Desktop Firefox'], testMatch: 'installer.spec.ts' },
    { name: 'webkit', use: devices['Desktop Safari'], testMatch: 'installer.spec.ts' },
  ],
});

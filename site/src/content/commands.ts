// SPDX-License-Identifier: GPL-3.0-or-later
// The build commands the page shows (docs/USER_GUIDE.md). {disc} follows what the player types.

export const COMMANDS = {
  get: 'git clone {repository}\ncd ngb-switch',
  check: 'tools/ngb doctor\ntools/ngb verify-input {disc}',
  build: 'tools/ngb install \\\n  --input {disc} \\\n  --package-dir ~/ngb-switch-package',
} as const;
export const DEFAULT_DISC = '~/ngb-local/disc/NGB.iso';

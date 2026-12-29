// SPDX-License-Identifier: GPL-3.0-or-later
// Collects the few things the page takes from the rest of the repository, so there is one source for each: the known
// release hashes, the default settings, the notices and the licence. Output: src/repo-data.json (git-ignored).

import { readFileSync, writeFileSync } from 'node:fs';
import { parseKnownReleases } from '../src/core/releases.ts';
import { REPOSITORY } from './repository.ts';

const root = new URL('../../', import.meta.url);
const read = (path: string) => readFileSync(new URL(path, root), 'utf8').replace(/\r\n/g, '\n');

const data = {
  version: read('VERSION').trim(),
  repository: REPOSITORY,
  releases: parseKnownReleases(read('docs/known-hashes.md')),
  settings: read('src/settings/default_settings.toml'),
  // The notices may still name the repository as it was called before; they should point at its current address.
  notices: read('tools/ngbtool/templates/NOTICES.txt').replace(/https:\/\/github\.com\/[\w-]+\/ngb-(?:switch|nx)(?![\w-])/g, REPOSITORY),
  license: read('LICENSE'),
};
if (data.releases.length === 0) throw new Error('docs/known-hashes.md has no populated release');

writeFileSync(new URL('../src/repo-data.json', import.meta.url), `${JSON.stringify(data, null, 1)}\n`);

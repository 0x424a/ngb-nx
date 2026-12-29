// SPDX-License-Identifier: GPL-3.0-or-later
// Where the repository and its page live. A rename needs a change on this one line (GitHub forwards old repository links,
// but not old page links).
export const REPOSITORY_NAME = 'ngb-nx';

export const REPOSITORY = `https://github.com/0x424a/${REPOSITORY_NAME}`;
/** The page's own address, only for the absolute links in the head. The workflow may name another one. */
export const SITE_ADDRESS = process.env['SITE_ADDRESS'] ?? `https://0x424a.github.io/${REPOSITORY_NAME}/`;

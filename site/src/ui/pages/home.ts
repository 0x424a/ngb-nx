// SPDX-License-Identifier: GPL-3.0-or-later
import { OLD_SECTIONS } from '../../content/pages.ts';
import { start } from '../start.ts';

const section = OLD_SECTIONS[location.hash.slice(1)];
// The page it leads to picks the language, so there is one jump and not two.
if (section) location.replace(section);
else start();

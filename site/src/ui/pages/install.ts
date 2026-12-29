// SPDX-License-Identifier: GPL-3.0-or-later
import { COMMANDS, DEFAULT_DISC } from '../../content/commands.ts';
import type { InstallTexts } from '../../content/install.ts';
import { startCommands, startCopyButtons } from '../guide.ts';
import { Installer } from '../installer.ts';
import { find, pageData, start } from '../start.ts';

const texts = pageData<InstallTexts>();
start();
new Installer(find('#stage'), texts, document.documentElement.lang).start();
startCommands(find('#program'), { check: COMMANDS.check, build: COMMANDS.build }, DEFAULT_DISC);
startCopyButtons(texts.copied);

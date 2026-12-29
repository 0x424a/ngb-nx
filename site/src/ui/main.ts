// SPDX-License-Identifier: GPL-3.0-or-later
import type { RuntimeTexts } from '../content/page.ts';
import { COMMANDS, DEFAULT_DISC } from '../content/commands.ts';
import { fitTitle, startCommands, startControls, startCopyButtons, startLanguages } from './guide.ts';
import { Installer } from './installer.ts';
import { startMenu } from './menu.ts';
import { Moon } from './moon.ts';
import { startSnow } from './snow.ts';

const find = <T extends HTMLElement>(selector: string) => document.querySelector<T>(selector)!;
const language = document.documentElement.lang;
const texts = JSON.parse(find('#texts').textContent!) as RuntimeTexts;

startLanguages();
document.documentElement.classList.add('js');
new Installer(find('#stage'), new Moon(find('.disc'), texts), texts, language).start();
fitTitle(find('#title'));
startMenu(find('#menu'), texts.menuClosed);
startControls(find('#controls'));
startCommands(find('#program'), { check: COMMANDS.check, build: COMMANDS.build }, DEFAULT_DISC);
startCopyButtons(texts.copied);
startSnow(find<HTMLCanvasElement>('.snow'));

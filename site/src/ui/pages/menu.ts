// SPDX-License-Identifier: GPL-3.0-or-later
import { startControls } from '../guide.ts';
import { startMenu } from '../menu.ts';
import { find, pageData, start } from '../start.ts';

start();
startMenu(find('#screen'), pageData<{ closed: string }>().closed);
startControls(find('#controls'));

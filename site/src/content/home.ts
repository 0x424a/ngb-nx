// SPDX-License-Identifier: GPL-3.0-or-later
// The first page: one capture, the title, one button. The title stands between the cave and the figure, so the figure
// is drawn a second time, cut out, on top of it.

import { html } from './html.ts';
import type { PageContext, PageParts } from './shell.ts';

export const home = ({ d, to }: PageContext): PageParts => ({
  title: d.meta.title,
  description: d.meta.description,
  main: html`<section class="poster" aria-labelledby="title">
<div class="shot"><img src="/src/art/player.webp" width="1600" height="1080" alt="${d.hero.shotAlt}" fetchpriority="high"></div>
<h1 id="title"><span>Ninja</span> <span>Gaiden</span> <span>Black</span></h1>
<div class="shot front" aria-hidden="true"><img src="/src/art/player-figure.webp" width="346" height="888" alt="" fetchpriority="high"></div>
<div class="enter"><p>${d.hero.title}</p><a class="button main" href="${to('install')}">${d.hero.start}</a></div>
<p class="credit"><span>${d.hero.kicker}.</span> ${d.hero.shotCredit}</p>
</section>`,
});

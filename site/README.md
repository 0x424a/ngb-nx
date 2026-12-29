# Browser installer

The site at <https://0x424a.github.io/ngb-nx/>. It checks a player's own disc, prepares the SD card folder on their
device and explains the port. It contains no game data and sends nothing anywhere.

```sh
npm ci
npm run dev        # http://localhost:5173
npm test           # core, texts and states (needs Python; set PYTHON if it is not /usr/bin/python3)
npm run build      # dist/, ready for any static host
npx playwright install && npm run e2e
```

| Folder | Holds | May use |
|---|---|---|
| `src/core` | Disc and program readers, SD layout, zip writer | Nothing from the browser |
| `src/adapters` | Files, folders and storage of the browser | `core` |
| `src/app` | The worker and its messages | `core`, `adapters` |
| `src/content` | One template per page and the frame around them, menu and control data, small drawings | `texts` |
| `src/art` | The pictures (see below) | |
| `src/texts` | Every word, one JSON file per language | |
| `src/ui` | States, views and small behaviours; `pages/` has the script each page starts with | everything above |
| `scripts` | Takes hashes, settings and version from this repository and writes the pages | |

- **Pages:** home, install, hidden menu and status, listed in `src/content/pages.ts`, each written once per language. The
  site was one long page before 2026-12-29; `OLD_SECTIONS` there keeps links to its sections working.
- **Add a language:** copy `src/texts/en.json`, translate it, and add it to `src/content/languages.ts` and
  `dictionary.ts`. The compiler and `tests/page.test.ts` find missing texts.
- **Pictures:** `player.webp`, `waterfall.webp` and `sword.webp` are the author's own captures of the game, credited on the
  page and the only game pictures allowed here (`AGENTS.md`). `player-figure.webp` is the figure cut out of the first, so
  the title can stand between it and the cave. The `-small` files are for phones. `src/content/shell.ts` says which
  page opens on which capture. There are no other pictures and no animated scenes.
- **Logo:** `logo()` in `src/content/art.ts` is the name in blade cuts, drawn in code for this site; its first letter is
  `public/icon.svg` and `icon-180.png`. It is not based on the game's own logo or lettering.
- **Large files:** discs are read in 4 MB pieces in a worker and written straight to the card, a chosen file or the
  browser's private storage, never held in memory. Only an update may be packed in memory, up to 300 MB.
- **Same rules as `tools/ngb`:** the tests compare the readers and the layout with `tools/ngbtool`.
- **Address:** the repository's name is one line in `scripts/repository.ts`.
- **Publishing:** `.github/workflows/site.yml` tests every change and publishes `main` to GitHub Pages.

# Cheats (RC13)

The Cheats tab changes the running game only. It is a mechanism: the repository holds no address, no byte pattern and no
game data. Every patch in a real table is the player's own, found on their own copy of the game.

## Pieces

| Piece | Where | Role |
|---|---|---|
| Patch table | user-local `cheats.toml` next to `settings.toml`; format and an empty example in `docs/examples/cheats.example.toml` | rows keyed by the game image hash, each with one or more `ADDRESS=bytes` patches |
| Table in a private NSP | `make-title-nsp --cheats FILE` puts your own table at `romfs:/ngb/cheats.toml` | used only when the SD card has no `cheats.toml` |
| Parser, engine | `src/settings/cheats.{hpp,cpp}` | `cheats::parse` / `load_file`; `cheats::Engine` applies and reverts patches through an `IGuestPatcher` |
| Preferences | `[cheats]` in `settings.toml` (config v19): `block_saves` (default true) and `rows` (ids last switched on) | the master switch has no key: it is off at every launch |
| Menu | Cheats page after General (menu lane) | one-time notice, master row, one toggle per row, "Block game saves while cheats are on" |

## Which table is used

`cheats::choose_table`: the SD card's `cheats.toml` if that file exists, and only it, even when it is broken, empty or has no row for
this disc (an empty file turns the packed table off); else `romfs:/ngb/cheats.toml`; else none. Parser, engine and guards are the same.
Each launch logs one line to `boot-ui.log`: `CHEATS source=sd|romfs|none rows=<for this disc> warnings=<n> master=off`.

`--cheats` has no default and needs `--game-dir`, so a public build or CI never carries a table. A file named `cheats.toml` is
git-ignored and refused by `scripts/check-no-game-data.sh`.

## Rules the engine enforces

- Master off at construction; turning it off reverts every patch exactly (the original bytes are read just before a patch is
  written; overlapping rows are unwound newest first and the rest re-applied on the true originals).
- A row whose address is not mapped, or whose patches do not all apply, stays off and leaves no byte changed.
- `tainted()` becomes true at the first applied patch and never clears in the session. `save_blocked(block_saves)` is what the
  save gate reads.
- `kill()` (chord, crash, safe start) reverts everything and switches the master off; the wishes stay.

- A row is written once, when it goes on. With the optional `hold = true` it is also written again every frame, right before the
  guest's vblank, on the guest thread (`Engine::hold()`): for a value the game keeps changing. With no held row on, that hook is one
  atomic load. Switching off puts back the bytes found when the row went on, not what the value would have become. An address is
  fixed: there is no pointer chain. A row for data that might move can list `expect0 = "ADDRESS=bytes"` guards: unless all of them
  match, the row does not go on, is not re-applied and is not put back.
- The game's code is recompiled, so a patch over guest code changes nothing. Only guest data works.

## Blocking guest save writes: feasible

The guest writes saves through the kernel shim's file layer (`src/kshim/file_io.cpp`) on the writable drives (`Resolved::writable`).
A read-only decision already exists for every other drive: opening for write, creating, truncating, renaming and deleting
return `ACCESS_DENIED` / `CANNOT_DELETE` when the drive is not writable. A session flag "saves blocked" consulted where
`Resolved::writable` is decided turns every save write into the same status the game already handles for a full or removed
memory card (an error screen, no write). Reads stay allowed. This is a small change in the kshim lane; the menu and engine here
expose `save_blocked()` for it. Open point: the game's wording of the error when the save is refused.

## Wiring left to the front end

The engine needs an `IGuestPatcher` over guest memory and the flag read by the kshim file layer. Neither is in the settings
library on purpose: the library has no guest or game dependency.

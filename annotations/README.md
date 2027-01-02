# Annotation sets

Facts about addresses that the build needs, one folder per supported release of the game. The name is the region and
version of its row in [known-hashes.md](../docs/known-hashes.md): `ntsc-u-5` is the USA release.

| File | What it says |
|---|---|
| `target.json` | Which row of the known releases the set belongs to |
| `hooks.json` | Where a function starts, and which function of ours in `src/` runs in its place |
| `data.json` | Where a variable is, its type, and the name our code asks for |
| `icall_targets.json` | Function starts that the recompiler could not find by itself |

Every name in these files is ours. They hold no code, bytes, text or pictures from the game, and nothing can be rebuilt
from them without your own disc. The rules are in [RECOMP_PIPELINE.md](../docs/architecture/RECOMP_PIPELINE.md)
(sections 3 and 4). This is not legal advice.

## Adding or changing an entry

- One entry per function or variable. No instruction listings, no byte patterns, no text from the game, no logs or dumps.
- Say in the pull request how you found the address, in your own words.
- Run `tools/ngb lint-annotations` and `scripts/check-no-game-data.sh`. CI runs both.
- After a build, `tools/ngb lift-gaps --xbe <default.xbe> --build <work dir>` lists functions that a stored pointer names
  but the recompiler missed. Its output is game-derived: keep it local.
- To try an entry before you propose it, copy the set outside the repository and point `NGB_ANNOTATIONS_ROOT` at the
  folder that holds the copy ([FINAL_BUILD.md](../docs/FINAL_BUILD.md)).

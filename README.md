# Ninja Gaiden Black for Nintendo Switch (unofficial port)

**Ninja Gaiden Black**, Team Ninja's 2005 game for the original Xbox, running on the **Nintendo Switch**. This is an
unofficial, open-source native port, still in development. It is not an emulator: the game's code is translated ahead of
time from your own disc and built as a Switch program, with its own renderer, sound, saves, controls and a settings menu.

**[Open the browser installer](https://0x424a.github.io/ngb-nx/)** in English, Español, 日本語, Português, Français
or Deutsch. It checks your own disc image and prepares the SD card. Your files never leave your device.

> **You need your own copy of the game.** This repository, the installer and every release contain no game data and no
> game code, and this project will not link to any. See [Legal](#legal).

![The port's settings menu, Graphics page](docs/img/overlay/graphics-handheld-en.png)

*The hidden menu, drawn over a test background by the port's own menu code.*

[Current state](#current-state) · [Requirements](#requirements) · [Install](#install) · [Controls](#controls) ·
[Hidden menu](#the-hidden-menu) · [How it works](#how-it-works) · [Tools](#tools) · [Build](#build-and-test) ·
[Layout](#project-layout) · [Roadmap](#roadmap) · [Credits](#credits)

## Current state

The version is in [VERSION](VERSION), and the changes are in the [RC16 release notes](docs/RELEASE_NOTES_RC16.md). This is
a release candidate in active development, not a finished port.

**Works**

- Boots from your own disc files to the opening movie, title and menus, and plays into Chapter 2.
- Sound with resampling, reverb and drift correction, saves, rumble and three button layouts.
- Separate graphics settings for docked and handheld, 16:9, resolution, filtering, anti-aliasing and shadows.
- Two renderers. deko3d is the default. If it cannot start, the next start uses Vulkan by itself.
- Game speed follows real time when the frame rate drops, so slow scenes do not become slow motion.

**Known problems**

| Problem | Where it stands |
|---|---|
| Some textures are corrupted on a real console with deko3d | Being traced ([#597](https://github.com/0x424a/ngb-nx/pull/597), [#603](https://github.com/0x424a/ngb-nx/pull/603)). Vulkan is the fallback |
| Heavy scenes miss 30 fps, and frames can arrive unevenly | RC16.3 work ([#602](https://github.com/0x424a/ngb-nx/pull/602), [#604](https://github.com/0x424a/ngb-nx/pull/604)) |
| Long dark shapes cut across parts of Chapter 2 | A fix exists behind a test switch ([#561](https://github.com/0x424a/ngb-nx/pull/561)) |
| Only the USA release is supported | [Known releases](docs/known-hashes.md). Others are on the roadmap |
| No build by anyone else is confirmed yet | The list of addresses the build needs is now [in this repository](annotations/README.md). If you try a build, please [say how it went](https://github.com/0x424a/ngb-nx/issues) |

There are no performance figures here, because none have been measured on a console along a fixed route. That is a
[roadmap](#roadmap) goal.

## Requirements

| What | Notes |
|---|---|
| Your own *Ninja Gaiden Black* disc, USA release | As an `.iso` or `.xiso` you made, or a folder with `default.xbe` at its top |
| A Switch that already runs homebrew | How to get there is outside this project |
| An SD card with about 7 GB free | exFAT is best. The disc's files take a little over 6 GB |
| A browser | Chrome or Edge on a computer can write to the card directly. Firefox and Safari make a zip |
| A computer with macOS or Linux | Only to build the program. Windows through WSL2 is expected to work, not confirmed |
| git, Python 3.10+, and Docker or devkitPro | `tools/ngb doctor` says what is missing |
| About 20 GB of disk and 8 GB of memory | For the build. Both are estimates |

## Install

### 1. Prepare the card in your browser

Open the [installer](https://0x424a.github.io/ngb-nx/install/) and choose your disc image or folder. The page:

1. reads the disc and checks that its program is the supported release;
2. lets you pick the first settings: game language, menu language, button layout, skip the opening;
3. makes `switch/ngb-nx` with everything in place, as one zip or straight on the SD card.

It uploads nothing. Its security policy forbids every connection, and it keeps working when you go offline.

### 2. Build the program

`ngb-switch.nro` holds code translated from the game, so nobody can hand it out. You make it from the same disc:

```sh
git clone https://github.com/0x424a/ngb-nx
cd ngb-nx
tools/ngb doctor                                  # is this computer ready?
tools/ngb verify-input ~/ngb-local/disc/NGB.iso   # is this the supported release?
docker buildx build --platform linux/amd64 --load -t ngb-switch-toolchain:nxvk-c3abea1e docker/   # once, takes a while
tools/ngb install --input ~/ngb-local/disc/NGB.iso --package-dir ~/ngb-switch-package --vulkan
```

`install` also writes a complete SD card folder, so on the computer where you build you can use it in place of the page.
With the `prod.keys` of your own console, `tools/ngb nsp --package-dir ~/ngb-switch-package` makes one installable file (NSP)
from that folder instead. The list of addresses it needs is in [annotations](annotations/README.md) and is used by default. The full
recipe is in the [user guide](docs/USER_GUIDE.md) and [FINAL_BUILD.md](docs/FINAL_BUILD.md).

### 3. Start it

1. Unpack the zip at the root of the card and put your `ngb-switch.nro` in `switch/ngb-nx`. On a Mac, use
   `unzip -o`, because Finder replaces the whole `switch` folder.
2. On the HOME menu, hold **R** while you open any game, then choose **Ninja Gaiden Black**. Started from the Album it does not get
   enough memory.
3. The first start sets itself up, may restart once and prepares shaders. A few seconds of black are normal. Hold **Y** to
   see what it is doing.

To update, replace only `ngb-switch.nro`. The page has a button that packs just that. Back up `switch/ngb-nx/saves`.

## Controls

The game still thinks it has an Xbox pad. Choose the layout in the hidden menu, or make your own there.

| Switch | Xbox positions (default) | Nintendo labels | Classic triggers |
|---|---|---|---|
| A / B / X / Y | B / A / Y / X | A / B / X / Y | B / A / Y / X |
| L / R | Black / White | Black / White | LT / RT |
| ZL / ZR | LT / RT | LT / RT | Black / White |
| + / − | Start / Back | Start / Back | Start / Back |
| Stick clicks | L3 / R3 | L3 / R3 | L3 / R3 |

| Hold | For | What it does |
|---|---|---|
| **− and R** | 0.5 s | Opens or closes the hidden menu |
| **+ and −** | 3 s | Leaves the game. Let go to cancel |
| **ZL, ZR and −** | 1 s | Turns every cheat off, while cheats are enabled |
| **Y** | while it starts | Shows the start-up steps |
| **L and R** | while it starts | Uses Vulkan for this start only |
| **L, R and −** | while it starts | Skips a remembered overclock once |
| **+** | 2 s | Stops a start-up that is stuck, before the first picture |

## The hidden menu

Hold **−** and **R** for half a second anywhere in the game. The game pauses, and the port's own menu opens. The game never
sees the combination, and no layout can remove it. You can change it with `overlay_chord` in `settings.toml`.
[Try a copy of the menu in your browser](https://0x424a.github.io/ngb-nx/menu/).

The D-pad moves and changes values, **A** selects, **B** goes back, **ZL** and **ZR** change the page, **X** restores a default
and **Y** switches between the docked and handheld profile. A green **+** applies at once, a yellow **!** needs a scene
change or a restart. The menu is in English and Spanish.

<details>
<summary><b>Graphics</b>: resolution, filtering, shadows, renderer</summary>

| Option | Values | What it does |
|---|---|---|
| Editing profile | Docked, Handheld | Each has its own graphics settings |
| Quality preset | Performance, Balanced, Quality, Enhanced (experimental), Custom | Sets several rows together. Balanced is the default |
| Resolution | Auto, 480p, 720p, 1080p, Custom scale | Auto is 720p in handheld and 1080p docked |
| Resolution scale | 0.50x to 4.50x | 480 lines times this number, with Custom scale |
| Texture filtering | Off, 2x, 4x, 8x, 16x | Sharper textures at an angle |
| Shadows | On, Off | The game's own shadow maps |
| Widescreen 16:9 | On, Off | Read when the game starts |
| Anti-aliasing (MSAA) | Off, 2x, 4x | Smooth edges, heavy on the graphics chip |
| Upscaling (FSR 1) | On, Off | Renders smaller and sharpens. Performance preset only |
| Movie upscaling (FSR 1) | On, Off | Only for the cutscene movies |
| Stable 30 | On, Off | Lowers quality step by step when 30 fps slips. Experimental |
| Even 30 pacing | On, Off | Holds each 30 fps frame for two refreshes. Experimental |
| Renderer | deko3d, Vulkan | Needs a restart |

</details>
<details>
<summary><b>Performance</b>: frame rate, readouts, overclock</summary>

| Option | Values | What it does |
|---|---|---|
| Frame rate mode | 60, 30 | 30 shows every second frame |
| Performance overlay | On, Off | Frame rate and frame time on screen |
| Frame-time readout | On, Off | A graph with a warning when it runs over budget |
| Overclock | Off, Mild, Boosted, Max | Off by default. More heat, less battery, may be unstable |
| Remember my overclock choice | On, Off | Applies it at the next start, unless the last run crashed |

</details>
<details>
<summary><b>Input</b>: layouts, dead zones, camera</summary>

| Option | Values | What it does |
|---|---|---|
| Controller layout | Xbox, Switch, Classic, Custom | See [Controls](#controls). Custom maps every button |
| Stick dead zones | 0 to 90 %, left and right | Ignores small stick drift |
| Rumble strength | 0 to 100 % | |
| Camera sensitivity | 25 to 200 % | |
| Invert camera Y | On, Off | |

</details>
<details>
<summary><b>General</b>: languages, sound, readability</summary>

| Option | Values | What it does |
|---|---|---|
| Language | Automatic, English, Español | This menu's language |
| Game language | Automatic, or one of nine | Works if your disc has it. Needs a restart |
| Profile in use | Automatic, Handheld, Docked | Follow the dock or force one profile |
| Master volume | 0 to 100 % | |
| Room reverb | On, Off | The Xbox's room echo on 3D sounds |
| Large text, High contrast | On, Off | Easier to read |
| Profiler in logs | On, Off | Timing details for bug reports. Costs some speed |

</details>
<details>
<summary><b>Cheats</b>: your own patches</summary>

| Option | What it does |
|---|---|
| Enable cheats | Reads your own `cheats.toml`. None are included, and they are off at every start |
| Block game saves while cheats are on | Once a cheat was used, the game cannot save until you quit |

The format is in [CHEATS.md](docs/architecture/CHEATS.md).

</details>
<details>
<summary><b>Lab</b>: 29 test switches, captures and logs</summary>

These compare one way of doing something with another when a problem is being hunted. Each writes a line to `ngb-env.txt`,
nearly all need a restart, and **Default** removes the line again.

| Area | Rows |
|---|---|
| Picture | Shadow path, Bump mapping, Shadow PCF test, Movie upscaling, Ryu A/B |
| Renderer | Renderer (test override), deko3d forced fallback test, Render thread split, Wait for new shaders, Keep upload memory |
| Pacing | Even pacing, Pacing grace, Dyn-res cadence, 60 fps thresholds, Async at 30 fps |
| Loading | Scene read-ahead, Non-blocking disc reads, Load caches, Open hint |
| Threads | Pipeline, Pusher core, Pusher spin-then-park, Pusher timing, Device hold cap |
| Sound | Room reverb override, Audio resampler, Audio capture, Sound hold cap |
| Self-test | Run self-test chain |

**Capture next frame** saves one frame for debugging, so keep it private. **Export logs** makes one text file to attach to a
report. Every flag is listed in the [flag registry](docs/architecture/FLAG_REGISTRY.md).

</details>
<details>
<summary><b>Info</b> and <b>Save</b></summary>

**Info** shows what your choices became: render and output size, game speed, clocks, sound output and warnings from the
settings file. **Save** writes `settings.toml`, applies or discards pending changes, resets a page or everything, and exits to
the homebrew menu.

</details>

Pictures of every page are in [docs/img/overlay](docs/img/overlay/index.md), and all keys of `settings.toml` in
[SETTINGS.md](docs/architecture/SETTINGS.md).

## How it works

```mermaid
flowchart LR
  subgraph yours [On your computer, from your disc]
    disc[Your disc image] --> check[verify-input] --> lift[Static recompiler<br/>Xbox x86 to C]
    notes[Annotation set<br/>addresses only] --> lift
    lift --> nro[ngb-switch.nro]
  end
  subgraph repo [In this repository]
    shim[Xbox kernel and devices] --> nro
    gfx[NV2A renderer<br/>deko3d and Vulkan] --> nro
    sound[Sound processor] --> nro
    menu[Settings and hidden menu] --> nro
  end
  nro --> card[SD card]
  disc --> page[Browser installer] --> card
```

- **Translation.** A recompiler reads the game's x86 code once and writes C, which devkitA64 compiles for the Switch. The
  result stays on your computer. [Pipeline](docs/architecture/RECOMP_PIPELINE.md),
  [ADR 0001](docs/adr/0001-base-strategy.md)
- **The Xbox around it.** `src/kshim` answers the kernel calls the game makes, `src/devices` stands in for its hardware, and
  `src/sched` runs its threads. [Kernel shim](docs/architecture/KERNEL_SHIM.md),
  [scheduler](docs/architecture/SCHEDULER.md)
- **Graphics.** `src/pgraph` reads the commands meant for the Xbox graphics chip and draws them with deko3d or Vulkan
  (NXVK). [Renderer](docs/architecture/RENDERER.md), [deko3d](docs/research/DEKO3D.md)
- **Sound.** The Xbox sound processor runs in software and is mixed to the Switch's 48 kHz output.
  [ADR 0027](docs/adr/0027-apu-audio-output.md), [ADR 0047](docs/adr/0047-room-reverb.md)
- **Time.** The game's clock follows real time, so its speed stays right when frames drop.
  [ADR 0040](docs/adr/0040-game-speed-follows-real-time.md)

A longer tour is in the [technical overview](docs/TECH-OVERVIEW.md) and the
[architecture overview](docs/architecture/OVERVIEW.md).

## Tools

`tools/ngb` is the one command players need. It uses only Python's standard library.

| Command | What it does |
|---|---|
| `doctor` | Checks the computer and says what is missing |
| `verify-input` | Compares your `default.xbe` with the known releases |
| `xbe-info`, `extract` | Shows the program's header, lists or unpacks a disc image |
| `fetch-recompiler` | Downloads and verifies the pinned recompiler |
| `build` | Runs the stages in order and resumes where it stopped |
| `install`, `package` | Builds and writes the SD card folder, or only writes it |
| `nsp` | Makes one installable file from that folder, with your own console's keys |

For development:

| Tool | What it does |
|---|---|
| [`site/`](site/README.md) | The browser installer |
| [`tools/host-boot`](tools/host-boot) | Runs the port on a computer, without a console |
| [`tools/ngb-menu-preview`](tools/ngb-menu-preview) | Draws the hidden menu to pictures |
| [`tools/perf`](tools/perf), [`bench`](bench) | A/B runs, coverage and benchmarks |
| [`tools/stability`](tools/stability), [`tools/triage`](tools/triage) | Long scripted runs, and finding what is odd in a log |
| [`tools/remote`](tools/remote) | Control of a console on your own network, for debugging. Off unless you add `remote.txt` |
| [`tools/asset-audit`](tools/asset-audit) | Checks the textures and files of your own disc offline |
| [`scripts/check-no-game-data.sh`](scripts/check-no-game-data.sh) | Keeps game data out of this repository |

Built with devkitPro (devkitA64, libnx, deko3d, uam), NXVK, the xboxrecomp toolkit, capstone, glslang, zstd, AMD FSR 1,
CMake, Docker and Python. Versions and licences are in [ATTRIBUTION.md](docs/ATTRIBUTION.md).

## Build and test

The parts in this repository build and pass their tests without the game:

```sh
scripts/build-host.sh                # library and tests on macOS, Linux or WSL
scripts/build-switch-docker.sh       # the Switch test program, same as CI
(cd site && npm ci && npm test)      # the browser installer
```

CI runs the host tests with sanitizers, the Switch builds, the renderer checks, the tool tests and the guard against game
data on every pull request. See [BUILDING.md](docs/BUILDING.md) and the
[console checklist](docs/CONSOLE_TEST_CHECKLIST.md).

## Project layout

| Path | What is there |
|---|---|
| `src/kshim`, `src/sched`, `src/devices`, `src/recomp_rt` | Xbox kernel, threads, hardware and the runtime of the translated code |
| `src/pgraph`, `src/gfx`, `src/present` | Graphics commands, shaders and showing frames |
| `src/platform`, `src/switch` | Files, input, sound and everything specific to the Switch |
| `src/overlay`, `src/settings` | The hidden menu and `settings.toml` |
| `src/core`, `src/glue`, `src/perf`, `src/remote` | Shared parts, wiring, timing, remote control |
| `tools`, `scripts`, `deps`, `docker` | The build tool, helpers, pinned versions and the toolchain image |
| `site` | The browser installer |
| `tests`, `bench` | Tests and benchmarks, with synthetic data only |
| `docs` | [Architecture](docs/architecture/OVERVIEW.md), [decisions](docs/adr/README.md), research and guides |

## Roadmap

Planned means intended, not promised, and there are no dates. The exit criteria of each milestone are in
[ROADMAP.md](docs/ROADMAP.md).

| Milestone | Goal | State |
|---|---|---|
| M0 to M2 | Repository, toolchain, Switch platform layer | Done or in daily use |
| M3 | Translate the game from the player's own disc | Works for the developer. The annotation set is public, and a build by someone else is still to be confirmed |
| M4 | Boot to the title and into the game | Reached |
| M5 | Chapters 1 to 3 from start to finish, stable at stock clocks | In progress. RC16.3 works on textures and a steadier 30 fps |
| M6 | Every setting in the hidden menu, with measured presets | The menu is there. Tuning on a console is planned |
| M7 | Lighter anti-aliasing, a sharper docked picture, texture packs from the SD card, European and Japanese releases | Planned |

## Contributing

Read [CONTRIBUTING.md](CONTRIBUTING.md) and [AGENTS.md](AGENTS.md) first. Commits need a sign-off (`git commit -s`), and CI
refuses anything that comes from the game. For a [bug report](https://github.com/0x424a/ngb-nx/issues), attach the text
file from **Lab > Export logs**. Never attach the program, game files or saves.

## Credits

This port stands on public work: [ngbrecomp](https://github.com/gamboozino/ngbrecomp) by gamboozino,
[xboxrecomp](https://github.com/sp00nznet/xboxrecomp) by sp00nznet, [ngbrecomp-nx](https://github.com/aniikiki/ngbrecomp-nx),
[nfsmw-nx](https://github.com/StevensND/nfsmw-nx) by StevensND, whose browser installer inspired this one,
[xemu](https://github.com/xemu-project/xemu), [NXVK](https://github.com/PalindromicBreadLoaf/nxvk) by PalindromicBreadLoaf,
[devkitPro](https://github.com/devkitPro) and [switchbrew](https://github.com/switchbrew), and
[AMD FSR 1](https://github.com/GPUOpen-Effects/FidelityFX-FSR). What was read, reused or built on, with licences, is in
[ATTRIBUTION.md](docs/ATTRIBUTION.md).

## Legal

- Unofficial fan project, not affiliated with or endorsed by Koei Tecmo, Team Ninja, Microsoft or Nintendo. Names and
  trademarks belong to their owners.
- No disc image, `default.xbe`, assets, translated game code, shader caches, keys or firmware are in this repository. CI
  blocks them.
- Use only your own legally obtained copy. What you build from it holds the game's files, so keep it to yourself.
- This project does not explain how to modify a console. Running homebrew is your own responsibility.
- More in [LEGAL.md](docs/LEGAL.md) and [ADR 0008](docs/adr/0008-legal-stance.md). This is not legal advice.

## Licence

[GPL-3.0-or-later](LICENSE). Contributions are accepted under the same licence.

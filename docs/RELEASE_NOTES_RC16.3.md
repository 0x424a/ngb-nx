# 0.9.0-rc16.3: release notes

Build: @BUILD_ID@. Replaces RC16 and the RC16.2 test build (same title ID, install over it, saves and settings stay; the
data folder moves to sdmc:/switch/ngb-nx on the first start). deko3d stays the default renderer; RC16.2 (main 2bf82983)
ran deko3d on a console. Nothing here includes game data, keys or addresses. Result tags in the PRs say what is
[console] tested.

## In this build (merged into main since RC16, 6ffbd41b)

deko3d
- #589: renderer queue flushed after every fence signal (GPU hang after the first frame); hang probes, off by default
- #591: DK_STATUS every 5 s while the black-screen guard watches, and once at its verdict
- #592: the compositor gets the frame's seq (every deko3d frame was dropped: black screen)
- #593: compositor and presenter close before the device is destroyed (abort at every deko3d exit)
- #594: NGB_DK_PRESENT_FLIP=1 (flip the zero-copy game-frame blit), default off
- #595: Y flip in the vertex shaders (picture and compositor were upside down); host stand-in fence cap 30 s
- #581: any deko3d failure ends through the Vulkan fallback exit; healthy only after 300 presented game frames

SD card and start-up
- #584: data folder sdmc:/switch/ngb-nx, migrated once from ngb-switch, created at every level with a write probe
- #586: no std::thread::detach on the console (it throws: pthread_detach is ENOSYS)
- #596: a normal build never runs the DK-BISECT chain; a stale state file is moved aside

Test tools (not in the game)
- #582, #583: DK-BISECT vehicles (per-launch and Lab run-all)
- #585: NGB_TC=0 for emulators without the temperature service
- #587, #588: pinned Switch emulators and a deko3d smoke loop on Apple Silicon
- #590: INSTALL-NSP template without release-specific text

## RC16.3 fixes and defaults

deko3d
- #619: barrier after texture and movie uploads before they are sampled (the streaked textures on the fortress stairs,
  seen only on a console) [console confirmation pending]
- #600, #602, #604: 30 fps pacing defaults for deko3d with the Performance preset, each with a Settings > Lab off-switch:
  no fallback to the sync pusher at the 30 cadence (NGB_PUSHER_SLOW_CADENCE), a 33 ms flip timeout (NGB_FLIP_TIMEOUT_MS),
  and a dynamic-resolution budget of 29.2 ms with hysteresis (NGB_DYN_RES_CADENCE). Vulkan and the 60 fps presets are
  unchanged.
- #601: DK_PERF (NGB_DK_PERF=1, deko3d only, off by default): renderer GPU time per flip by draw class
- #603: NGB_DK_VP=lowmem, a vertex-program interpreter with less local memory; off by default (plain)

Clocks
- #598: the overclock stands down when another party keeps setting the clocks

Start-up
- #596: a normal build never runs the DK-BISECT chain; a stale state file from RC16.2 is moved aside

Menu, cheats and SD card (merged after the list above was written)
- #621: every Settings > Lab row now says what it does and when to use it; with no cheat rows for the disc, the Cheats
  page says to put cheats.toml next to settings.toml and restart
- #625: a row in your own cheats.toml may hold a value (written again every frame) and may check memory first (the row
  stays off unless the expected bytes match). Cheats are still off at every launch, and no cheat table ships with the game
- #622: the data-folder migration lists the new folder before removing it, and leaves a folder it cannot read alone
- #623, #624: roadmap status and tests only

Final build additions

Chapter 11 cave areas
- Three functions of the game were missing from the translation, so per-frame updates and drawing in those areas were
  skipped: 5,124 skipped calls in a 250 s test run before, 0 after. Checked on the Mac harness, not on a console. This may
  also explain a hang seen once in testing (not confirmed).
- #630: `ngb lift-gaps` finds this kind of gap. The new entries are not in the published annotation set, so if you build
  your own copy you need them in your own local set: run `lift-gaps` after a build, add what it lists to a copy of the set
  outside the repository ([FINAL_BUILD.md](FINAL_BUILD.md), section 4) and build again. Its output is game-derived: keep it
  local.

Other
- #627: a private package can carry your own cheat table (a cheats.toml on the SD card still comes first). Public builds
  never include one, and cheats are still off at every launch
- #628: package manifests record the repository commit the package was made from, and whether it had local changes
- #629: the game's folder removal checks that the folder is empty first
- #631: the same check for old pipeline cache folders

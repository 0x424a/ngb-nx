# Console logs

One folder holds everything to send after a test: `sdmc:/switch/ngb-nx/logs/`. Each run has a number `NNN`.

| File | What is in it | Written by |
|---|---|---|
| `events-NNN.txt` | timeline: session header, changes (settings, clocks, mode, cheats, renderer), first occurrences of problems, incidents, a summary line every 10 s | any thread through the ring, then the flusher |
| `diag-NNN.txt` | the periodic counter blocks (60 s), frame spikes, load timeline | main loop (memory), then the flusher |
| `boot-NNN.txt` | the runtime log; also `<root>/boot.log` as before, up to 1 MiB | any thread (memory), then the flusher |
| `ui-NNN.txt` | the lines of `<root>/boot-ui.log` of this run | the callers (memory), then the flusher |
| `crash-NNN.txt` | only after a crash: reason, registers, call chain as module offsets, stage and room, the newest 128 events | the exception handler or SIGABRT |

`boot-ui.log`, `boot-stage.txt` and `boot.log` stay where they were, so older tools keep working. Every file starts with
`RUN <n> <version> (<commit>) lift=<hash>`, again after a rotation. A file that reaches its limit moves to `.old.txt` once (diag 2 MiB,
events 1 MiB, boot 384 KiB, ui 256 KiB). At each start, runs older than the last 6 are deleted, then the oldest ones until the rest is
within 24 MiB.

On by default. `NGB_DIAG_EVENTS=0` in `ngb-env.txt` turns off the event log and its watches; the other files stay.

## Rules

- Logging observes. Nothing in the game or in a timing decision reads it back.
- `evlog::note` and `evlog::limited` (`src/platform/diag_event.hpp`) format into a fixed ring of 1,024 records: no lock, no allocation of
  ours, no system call. A full ring drops the new record; the file says how many (`EVENTS_DROPPED`).
- Things that can repeat use `limited`: occurrences 1, 2, 3, 10, 100, ... with the count; the totals come in `REPEATS` lines.
- `LogFlusher` (`src/platform/diag_session.hpp`) is the only thread that writes the folder while the game runs, every 3 s or within
  250 ms when asked. It has the lowest application priority (0x3B) and prefers the guest's core: core 1 carries the renderer and the
  pusher, core 2 the presenter, audio, I/O and compile threads. All cores stay allowed, so a guest that never yields cannot starve it.
  Its own cost is in the log: `LOG_IO flushes= failed= avg_ms= max_ms=`.
- The buffers it shares with the other threads are behind a sleeping lock with priority inheritance, held only for an append or a swap;
  nobody ever spins on it. A long gap in its own polls counts as a suspend (`RESUME`) only if the process did not run either; otherwise
  the line is `LOG_STARVED` and the time counts for the watchdog.
- The crash report uses a static buffer and the file system service directly: no heap, no lock of ours.
- Never in a log: keys, serial numbers, account or user names, EEPROM or save contents, game data. Settings go through
  `redacted_settings`; `ngb-env.txt` keys are named without their values.

## Reading the 10 s lines

- `SUM`: flips (game frames), presents and repeats, `SPIKE` count, render scale and the GPU time its governor aims at, then
  `p50/p95/max` in ms per new game frame for: the frame, CPU time of the game thread and of the render thread, GPU time,
  `present_wait` (the game thread held for the display clock) and `render_wait` (held for the render thread).
- `limited cpu= gpu= present= other=` counts game frames by what limited them, first match wins (`src/platform/frame_split.hpp`):
  present = `present_wait` is 10 % of the frame or more, so nothing was too slow; then the larger of the busiest of the two threads' CPU
  time and the GPU time, when it fills half the frame or more; else other (file reads, compiles, locks, the system).
  The CPU time of the game thread includes the pusher when it runs synchronously. A `SPIKE` line has the same values for one game
  frame of 50 ms or more, at most 8 per 10 s.
- `SUM_AUDIO`, `SUM_GFX`, `SUM_IO`, `SUM_CALL`: differences since the line before. `SUM_MEM`: free memory now and the lowest so far; the
  GPU's memory comes from the C heap, so `heap_free` is the number that runs out.
- `THREADS`: preferred core, allowed cores and priority of each main thread, at the start and when one changes.
- `DK_PERF` (in `diag-NNN.txt`, deko3d, off by default): GPU time per draw class with the scale and the governor's target. `NGB_DK_PERF=1` in
  `ngb-env.txt`: one frame in 8 carries the timestamps (five command words each, no wait, no flush), and `marked_ms - plain_ms` is their
  cost on the console's GPU; `=all`: every frame. That cost is in the GPU time the resolution governor sees, so near a threshold it can
  change the scale; this is why it is off. The GPU time per frame, the scale, the target and the `limited` counts in `SUM` do not need it.

## Loads and the watchdog

The log thread looks four times a second, from outside, and writes:

- `INCIDENT <kind> ms=` and, under `STATE for`, everything known at that moment; `INCIDENT_OVER` with the whole duration when it ends.
  Kinds: `no-present` 8 s, `no-game-frame` 15 s, `long-load` 45 s, `stuck-load` 20 s (a load request waits, its room is not in
  memory and nothing around it changes). One report per incident. Time does not count during start-up, in our menu, in the HOME
  menu or in sleep, and building pipelines holds the first two back for up to 120 s.
- With a load map: `STAGE`, `ROOM` (where the player is), `ROOM_IN`, `ROOM_OUT`, `ROOM_LOCK`, `ROOM_UNLOCK`, `LOAD_SLOW` (2 s or more),
  `LOAD_NO_SPACE`, and `SUM_LOAD` every 10 s with the free space of the title's room memory and its largest hole. The stage and room then
  also stand in every event (`st=`, `rm=`) and in the crash report.

The load map says where one title keeps this state (`src/platform/load_map.hpp` has the format). Like a cheat table it holds addresses in the
game, so it is the player's own file and never in this repository or a public build: `<root>/diagmap.toml` on the card, else
`romfs:/ngb/diagmap.toml` from `tools/ngbtool/titlensp.py --diag-map FILE` (private NSP). It is refused when its `title` is not the SHA-1 of the
loaded game image; `LOAD_MAP source= rows= use=` in the log says what happened. Without it everything else still works.

## What can still be lost

- A crash or a hang: nothing from the event ring (the report reads it from memory, and the flusher keeps running in a hang). Up to 3 s of
  `diag`, `boot` and `ui` lines are lost when the process dies by a crash.
- A power cut, a forced shutdown or a card error: up to 3 s of everything, and there is no crash report.
- A fault inside the system's own services, or the process killed by the system: no crash report; the files end up to 3 s earlier.

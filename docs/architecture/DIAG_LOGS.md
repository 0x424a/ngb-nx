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

## What can still be lost

- A crash or a hang: nothing from the event ring (the report reads it from memory, and the flusher keeps running in a hang). Up to 3 s of
  `diag`, `boot` and `ui` lines are lost when the process dies by a crash.
- A power cut, a forced shutdown or a card error: up to 3 s of everything, and there is no crash report.
- A fault inside the system's own services, or the process killed by the system: no crash report; the files end up to 3 s earlier.

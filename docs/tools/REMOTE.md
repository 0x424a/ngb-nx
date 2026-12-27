# ngb-remote: LAN remote control (test builds)

A small line protocol over TCP so a Mac on the same network can drive and inspect the game on a console: press
buttons, open the menu, flip Lab rows, read logs and take a screenshot. It exists for console debugging (RC16: the deko3d
black screen) and is **off by default**.

## Turning it on

Create `sdmc:/switch/ngb-switch/remote.txt` with a token of your choice on its first line. At the next launch the game
logs `REMOTE on port=7000` in `boot-ui.log`. Delete the file to turn it off again. Without the file nothing starts:
no socket service, no thread, no change to the game (identity-neutral).

On the Mac: put the same token in `~/ngb-local/switch-remote/token.txt` (or pass `--token-file`), then

    tools/remote/ngbctl --host <console-ip> status
    tools/remote/ngbctl --host <console-ip> screenshot -o shot.png
    tools/remote/ngbctl --host <console-ip> script steps.json --report report.json --out-dir out/

## Safety

- LAN only: peers outside 10/8, 172.16/12 and 192.168/16 are closed at once. One client at a time.
- Every session starts with `AUTH <token>`; three wrong tokens close it, each costing half a second.
- No file transfer: only the log tail (`LOGS`), the export bundle written on the SD card (`EXPORT_LOGS`), and the
  screenshot leave the console. Nothing reads game data, saves or keys.
- The thread runs at a low priority on core 2.

## Protocol

One command per line; replies are one line (`OK ...`, `ERR <why>`), except `LOGS` (`LOGS <bytes>` then the text) and
`SCREENSHOT` (`PNG <len>` then the bytes).

| Command | Does |
|---|---|
| `AUTH <token>` | first, always |
| `PING` | `PONG` |
| `STATUS` | `STATUS build=... renderer=<name>(<source>) scene=... fps=... uptime_s=... menu=... shot=...` |
| `PAD <A+B\|mask> <ms>` | holds buttons (A B X Y L R ZL ZR PLUS MINUS UP DOWN LEFT RIGHT LSTICK RSTICK), at most 10 s |
| `PAD_SEQ <A:100;wait:200;B:50>` | up to 64 steps |
| `STICK <L\|R> <x> <y> <ms>` | x, y in -1..1 |
| `MENU open\|close` | the overlay menu |
| `LAB <NGB_KEY> <value\|default>` | the same writes as picking the row in Settings > Lab (ngb-env.txt; most need a restart) |
| `SETTING get\|set <section.key> [value]` | settings.toml, checked by the settings loader before the write; applies at the next launch |
| `LOGS [n]` | the last n lines of boot-ui.log and the diag file |
| `EXPORT_LOGS` | writes the Export logs bundle on the SD card and returns its path |
| `SCREENSHOT` | the frame as the renderer drew it (no overlay) at the next flip, as PNG. The image the deko3d presenter queued comes with the presenter readback (`DisplayStack::read_presented`) |
| `WARP <chapter> [area]` \| `WARP off` \| `WARP status` | arms a one-shot chapter jump (1-based chapter, optional area). The runtime applier `ngb_warp_hook` (src/recomp_rt/rt_warp.cpp) runs where a LOCAL annotation set binds it (hooks.json), e.g. right after the title's new-game setup picked chapter 1, so the game then starts that chapter itself. Guest addresses come from a local config (`[warp] chapter_va`, `area_va`, `chapters`, `ret_va`; never in the repository); without one: `ERR warp not configured`. Host harness: `NGB_WARP_CONFIG`, `NGB_WARP_CHAPTER=<n>[:<area>]`. Release lifts do not bind the hook; wiring the remote verb to the applier on the console is pending |
| `QUIT` | exits the game |
| `RESTART` | NRO: restarts through the homebrew loader; installed title: exits (start it again from HOME) |
| `BYE` | closes the connection only |

The input goes through the same pad poll as a real controller, so the game and the overlay both see it.

Code: `src/remote/` (the protocol, the POSIX TCP server, settings text edit; host tests in `tests/remote/`),
`src/switch/remote/` (libnx sockets, the thread, the pad merge), wired in `src/switch/boot/main.cpp`. Client:
`tools/remote/ngbctl` (Python 3.9+, stdlib only; tests in `tools/tests/test_ngbctl.py`).

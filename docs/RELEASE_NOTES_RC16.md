# 0.9.0-rc16: release notes

Build: @BUILD_ID@. Replaces rc15 (same title ID, install over it, saves and settings stay). deko3d is now the default renderer (Vulkan is the fallback, with automatic fallback and L+R recovery). The delivered RC15 package is
unchanged; nothing here includes game data, keys or addresses. Result tags in the PRs say what is [console] tested; deko3d has not
run on a console yet unless a PR says so.

## In this build (merged into main)

Diagnostics
- #554: deko3d black-screen diag: open the presenter before its compositor; DK_STATUS, present check, presented-image readback
- #558: diag: ICALL line names the missed indirect-call targets, stray count, repeat log
- #566: loading: LOAD_TL per-window load timeline (console diag + host harness), Mac model report (RC16 B2)
- #568: diag: count unresolved-stub hits (ICALL stubs=, stub_targets=, report stub_hits=)

Graphics
- #556: RC16: deko3d is the default renderer, Vulkan the fallback (settings v20, recovery, black-screen guard)
- #557: Audio capture (test) and Sound hold cap (test): NGB_AUDIO_CAPTURE, NGB_APU_HOLD_MS, AUDIO_LEVEL (RC16)
- #560: ngb-remote: SCREENSHOT reads the image the deko3d presenter queued (DisplayStack::read_presented)
- #561: pgraph: honour SET_ZMIN_MAX_CONTROL near/far cull (chapter 2 planks)
- #562: RC16 B2 L2/L3: cadence band A/B + Lab row, present only on a new frame, shader-key miss log, deko3d sync audit (all opt-in or log-only)
- #574: gfx: decode NV2A SZ_R6G5B5 (0x27) textures to RGBA8; NGB_PGRAPH_TEX_R6G5B5=0 restores undecoded

Performance
- #580: NGB_PIPELINE R1/R3 + hold census + Lab row Pipeline (test) (opt-in, experimental)
- #552: NGB_PUSHER_CORE: opt-in core for the async pusher, Lab rows Pusher core / Pusher timing (RC16 D1)

Tools, CI and docs
- #559: release: 0.9.0-rc16.b1 internal test build (not delivered)
- #576: host-boot: --frames-from-ms keeps the decoder state from boot (draw_from), late start opt-in

Other changes
- #555: ngb-remote: LAN remote control for console debugging, off unless remote.txt exists (RC16 B1)
- #567: tools/triage: ngb-triage log anomaly triage (V4) + ngbctl triage
- #569: NGB_COVERAGE: opt-in lifted-function coverage for the host harness + tools/perf/coverage (V3)
- #572: io: opt-in write-behind for the cache-drive copies (NGB_IO_WRITE_BEHIND=1, default off) (RC16 B3 item D)
- #573: tools/asset-audit: offline asset audit (V1)
- #577: ngb recipes record: --no-build (harness only) and a hard refusal to re-lift without annotations or on a protected folder
- #578: render split: record-thread time by command kind and submit time in RENDER_PHASES

## RC16 = RC15 plus

- [on] deko3d is the default renderer; Vulkan (fallback) stays in Settings > Graphics > Renderer. Safety nets: start-up present
  check, 45 s no-game-frame guard, 3 s GPU fence cap, crash-loop guard, automatic fallback to Vulkan with a notice, and a
  one-launch recovery by holding L+R at start (or a force-vulkan file). [Mac model; deko3d not yet proven on a console]
- [on] Chapter 2 freeze fix: game functions that were missing from the translation (indirect-call target 0x0012A520 and
  others found by a full static scan) are now included; ICALL and stub-hit counters in the logs name any leftover.
- [on] Textures in format R6G5B5 (the Emperor character and weapon) now decode (NGB_PGRAPH_TEX_R6G5B5=0 turns it off).
- [on, logs only] deko3d DK_STATUS / DK_PRESENT_CHECK lines, load timeline (LOAD_TL), render-thread phase timings.
- [opt-in, OFF] Lab test rows: Even pacing (test), 60 fps thresholds (test), Pusher core (test), Pusher timing (test), Audio
  capture (test), Sound hold cap (test); env-only: write-behind (NGB_IO_WRITE_BEHIND), near/far cull (NGB_PGRAPH_ZCULL).
- [opt-in][experimental] "Pipeline (test)" Lab row (NGB_PIPELINE 1/2, #580): releases the guest while the pusher only waits
  for the render thread. Mac harness: wall pacing much better but not a same-content comparison; no console data yet.
- [opt-in, testing only] ngb-remote LAN remote control: off unless remote.txt exists.
- Saves: RC13-RC15 saves keep loading (save-signing key unchanged).
- Nothing else changes defaults. Not measured on a console yet.

## For testers

"What is new in RC16" in INSTALL.txt and TEST-CHECKLIST.txt (in the package). Send back Settings > Lab > Export logs.

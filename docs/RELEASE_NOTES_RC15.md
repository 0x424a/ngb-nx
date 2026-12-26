# 0.9.0-rc15: release notes

Build: @BUILD_ID@. Replaces rc14 (same title ID, install over it, saves and settings stay). Vulkan stays the default renderer. The delivered RC14 package is
unchanged; nothing here includes game data, keys or addresses. Result tags in the PRs say what is [console] tested; deko3d has not
run on a console yet unless a PR says so.

## In this build (merged into main)

Console load speed
- #547: kshim io: opt-in open hint (NGB_IO_OPEN_HINT); io-model prices the backend's own stats

Lab test rows (opt-in)
- #550: Lab: Open hint (test) row (Default / On) writes NGB_IO_OPEN_HINT=1

Performance
- #546: tests: scheduler property tests on seeded random programs (Lex audit R28)

Tools, CI and docs
- #544: docs: TECH-OVERVIEW at the RC14 state (load caches, kill switches, IO_CACHES boot line, Lab rows)
- #548: R27: remaining .reset(new T) in rt_boot.cpp and main.cpp become std::make_unique (class A)
- #549: R27: the multi-line Sampler site in main.cpp becomes std::make_unique

Other changes
- #543: overlay: accents and ñ in the Spanish strings of the Lab test rows
- #545: overclock planner: use the clock an external manager already holds as the floor (RC15)

## RC15 = RC14 plus

- Overclock planner: with an external clock manager (sys-clk) the profiles never go below the clock it already holds; the Info page shows a "Clock manager" row.
- Opt-in open hint (`NGB_IO_OPEN_HINT`, OFF by default) with the Lab row "Open hint (test)" (Default / On, restart needed). Open prefetch stays OFF.
- Clean-ups and tests: Spanish accents in the Lab rows, technical overview refresh, scheduler property tests, make_unique clean-ups.
- Nothing else changes defaults.

## For testers

"What is new in RC15" in INSTALL.txt and TEST-CHECKLIST.txt (in the package). Send back Settings > Lab > Export logs.

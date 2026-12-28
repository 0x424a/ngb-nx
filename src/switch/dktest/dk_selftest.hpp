// SPDX-License-Identifier: GPL-3.0-or-later
// In-game deko3d test actions (RC13 dkv1b: the console test runs inside the game, one NSP, no SD kit files). The same
// checks as the ngb-dkreplay and ngb-dkprobe NROs, as functions the front end's Lab rows call. Nothing here runs
// unless a caller asks: no static initialisation, no environment switch, no effect on the image the game draws.
//
// Both actions open their own offscreen sw::DkNvRenderer (no swapchain; its own device, queue and memory) and close it
// before returning, whichever backend the game runs on. Call them from the UI thread with the game paused (the Lab
// menu open); they block for the length of the run. [untested on a console: a second deko3d device next to the game's
// renderer, and its memory, are what the first run shows.]
//
// Log formats (unchanged from the NROs, for the visit kit's parsers):
//   dkreplay.log: DKREPLAY open=... / DKREPLAY combiner_programs=N / one capture_check_line per capture /
//                 DKREPLAY result=PASS|FAIL captures=N passed=N fatal=0|1
//   dkprobe.log:  DKPROBE open=... / DKPROBE check name=winding|depth_tex|no_vb|ts_unit ok=0|1 ... /
//                 DKPROBE result=PASS|FAIL checks=N/4 fatal=0|1
#pragma once
#include <cstddef>
#include <functional>
#include <string>

#include "../../gfx/nv_renderer.hpp"

namespace ngb::sw::dktest {

// One log line as it is written (for an on-screen progress list). May be empty.
using LineSink = std::function<void(const std::string&)>;

struct ReplaySummary {
    bool opened = false;              // the offscreen deko3d renderer opened
    std::size_t captures = 0;         // *.ngbcap files found in the directory
    std::size_t passed = 0;
    std::size_t combiner_programs = 0;
    bool fatal = false;               // the renderer hit a device error (the run stops there)
    bool pass = false;                // opened, at least one capture, every capture passed, no fatal
    std::string error;                // the renderer's error text, if any
};

// Replays every <captures_dir>/*.ngbcap (sorted by name) on deko3d and judges its first flip against
// <capture>.ngbcap.ref.pam (or <capture>.ref.pam) beside it, by the rule of src/gfx/capture_check.hpp (the Mac's
// ngb-dk-replay rule). captures_dir: "romfs:/ngb/test/captures", or "<sd root>/captures" when the caller prefers it.
// log_path: e.g. "sdmc:/switch/ngb-switch/logs/dkreplay.log" (its folder is created; the file is overwritten).
// pack_path: the deko3d combiner pack to load first (empty or missing: the uber shader for every combiner).
ReplaySummary run_replay(const std::string& captures_dir, const std::string& log_path, const std::string& pack_path = {},
                         const LineSink& on_line = {});

struct ProbeSummary {
    bool opened = false;
    bool winding = false, depth_tex = false, no_vb = false, ts_unit = false;
    bool fatal = false;
    bool pass = false;                // opened, all four checks ok, no fatal
    std::string error;
};

// The console-only checks of the deko3d probe (src/switch/dkprobe/probe_checks.hpp, handoff gap 8: front-face winding
// and origin, depth sampling of a zeta buffer, raw draws with no vertex-buffer bind, the timestamp unit) on synthetic
// scenes only. log_path: e.g. "sdmc:/switch/ngb-switch/logs/dkprobe.log".
ProbeSummary run_probe(const std::string& log_path, const LineSink& on_line = {});

// DK-BISECT run all (vehicle b1, RC16 deko3d hang; platform/dk_bisect.hpp): first the SURVIVE probe (a queue stalled on
// purpose, on a device of its own: does destroying it return? If not, the stall is released and the run goes on knowing
// that a real hang cannot be recovered in-process). Then every variant of dkbisect::variants() on a fresh offscreen
// DkNvRenderer at `quality`: its env set (and restored after), the captures of `captures_dir` replayed (their first flip
// read back), the result as DKB v=1 lines (relaunch=inproc, run=0) appended to `result_path` and synced. A fence timeout
// is outcome=hang: the renderer is closed on a helper thread; when that does not return in 5 s the run stops there
// (event=stop; the rest needs the per-launch chain). After any hang or error a health check (a fresh device, one clear
// waited for at 1000 ms; event=health) must pass before the next variant, else the run stops: a hung channel can starve
// every other one. Variants the replay never reaches are event=skip (dkbisect::inproc_skip). The captures are named
// first (event=captures). Best effort: the per-launch chain stays the reliable vehicle. Blocks for the length of the run
// (Lab menu open, game paused).
struct BisectAllSummary {
    bool survive = false;             // destroying a stalled queue returned
    bool survive_recovered = false;   // SURVIVE=no, and releasing the stall let the destroy return
    std::size_t variants = 0, ran = 0, ok = 0, hang = 0, error = 0, openfail = 0;
    std::size_t skipped = 0;          // not in the replay path (split, movies, presenter, overlay, FSR) or the same as one run
    bool stopped = false;             // a hung renderer could not be closed: the variants after it did not run
    std::string stop_why;
};
BisectAllSummary run_bisect_all(const std::string& captures_dir, const std::string& pack_path, const std::string& result_path,
                                const gfx::NvQuality& quality, const LineSink& on_line = {});

}  // namespace ngb::sw::dktest

// SPDX-License-Identifier: GPL-3.0-or-later
// LOAD_TL (RC16 B2, lane L6): a compact per-window timeline of where wall time goes during a load, next to LOAD_IO's
// per-scene totals. Pure logic: the caller samples cumulative counters about every 250 ms (cheap clock check first,
// due()), feeds them in, and gets log lines back. Diagnostics only: nothing here touches the guest, a file or a timer on
// the guest's path.
//
// A load starts at a scene-change marker (a boot stage change or a zpack scene switch, the markers LOAD_IO uses), or
// when a window shows file activity with no marker (trigger "io": 8+ opens or 8+ MiB read or any write burst). It ends
// after kQuietWindows windows (2 s) with no file activity, and the quiet tail is left out of its total. One line per
// window while loading:
//   LOAD_TL load=<n> t=<wall ms at window start> w=<window wall ms> g=<guest ms> cpu=<guest thread CPU ms> hold=<device
//   wait ms> gpu=<GPU ms, -1 none> fw=<flip wait ms> vw=<vblank wait ms> fl=<flips> op=<opens>/<open ms> q=<query ms>
//   rd=<reads>/<blocked ms>/<KiB> bk=<backend read ms> wr=<write ms>/<KiB> dec=<decode ms> oth=<unexplained ms>
// (the host harness adds mdl=<ms the slow-storage model slept>) and one LOAD_TL_SUM line when a load closes, with the same columns summed and as a share of its wall time.
// oth = w - cpu - hold - open - query - read - write - flip wait - vblank wait (clamped at 0): wall time the guest thread
// spent in none of the measured places. The columns can overlap a little (the CPU part of a call is also in cpu), so the
// shares may add up to a bit over 100 %.
// Host test: tests/platform/test_load_timeline.cpp.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace ngb::platform {

// Cumulative counters since boot (ms and bytes as doubles; a counter that goes back counts 0 for that window).
struct LoadTlCum {
    double wall_ms = 0;           // monotonic wall clock
    double guest_ms = 0;          // the guest clock
    double cpu_ms = -1;           // CPU time of the guest thread; < 0 unknown
    double hold_ms = 0;           // wall ms the idle dispatcher waited for a busy device (guest time standing still)
    double gpu_ms = -1;           // renderer GPU time; < 0 none (no GPU renderer)
    double flip_wait_ms = 0, vblank_wait_ms = 0;   // the guest's waits at flips and for the vblank anchor
    double flips = 0;             // guest flips
    double opens = 0, open_ms = 0, query_ms = 0;   // file opens, query-directory/info/attributes calls
    double reads = 0, read_ms = 0, read_bytes = 0; // guest reads; ms blocked in them
    double write_ms = 0, write_bytes = 0;
    double decode_ms = 0, backend_read_ms = 0;     // zpack decode (any thread), backend read time inside zpack
    double model_ms = -1;         // host harness only: wall ms the slow-storage model slept so far; < 0 no model
    double scene_switches = 0;    // zpack scene switches (a marker)
    bool io_ok = false;           // the io counters are valid (a kernel is up)
};

class LoadTimeline {
public:
    static constexpr double kWindowMs = 250.0;
    static constexpr int kQuietWindows = 8;            // 2 s without file activity ends a load
    static constexpr double kMaxLoadMs = 120000.0;     // a load that long is cut and a new one may start
    static constexpr std::size_t kMaxLines = 900;      // log cap per run (window lines; sums always print)

    void set_enabled(bool on) { enabled_ = on; }
    bool enabled() const { return enabled_; }
    // NGB_LOAD_TL: unset or anything but "0" is on.
    static bool enabled_from_env(const char* v) { return !(v && v[0] == '0' && v[1] == '\0'); }

    // True when a new window is due: the caller samples its counters only then.
    bool due(double wall_ms) const { return enabled_ && (!have_ || wall_ms - win_.wall_ms >= kWindowMs); }

    std::vector<std::string> feed(const LoadTlCum& c, const std::string& stage) {
        std::vector<std::string> out;
        if (!enabled_ || !c.io_ok) return out;
        if (!have_) {   // the first sample is the baseline: what was counted before it belongs to nobody
            have_ = true;
            win_ = c;
            stage_ = stage;
            d_prev_switches_ = c.scene_switches;
            start_load(c.wall_ms, "marker");
            return out;
        }
        if (c.wall_ms - win_.wall_ms < kWindowMs) return out;
        Win d = delta(win_, c);
        const double t0 = win_.wall_ms;
        win_ = c;
        const bool marker = stage != stage_ || c.scene_switches > d_prev_switches_;
        d_prev_switches_ = std::max(d_prev_switches_, c.scene_switches);
        stage_ = stage;
        const bool active = d.opens >= 8 || d.read_bytes >= 8.0 * 1048576 || d.write_bytes > 0;
        const bool any_io = d.opens > 0 || d.reads > 0 || d.write_bytes > 0 || d.query_ms > 0.5 || d.read_bytes > 0;
        if (loading_ && marker) close_load(out);
        if (!loading_ && (marker || active)) start_load(t0, marker ? "marker" : "io");
        if (!loading_) return out;
        if (!any_io) ++quiet_;
        else quiet_ = 0;
        add_window(d, t0, out);
        if (quiet_ >= kQuietWindows || sum_.w >= kMaxLoadMs) close_load(out);
        return out;
    }

    // Close a load still open (end of the run): its sum line.
    std::vector<std::string> finish() {
        std::vector<std::string> out;
        if (loading_) close_load(out);
        return out;
    }

    std::size_t loads() const { return load_no_; }

private:
    struct Win {
        double w = 0, g = 0, cpu = 0, hold = 0, gpu = 0, fw = 0, vw = 0, fl = 0, opens = 0, open_ms = 0, query_ms = 0, reads = 0,
               read_ms = 0, read_bytes = 0, write_ms = 0, write_bytes = 0, dec = 0, bk = 0, model = 0;
        bool gpu_ok = false, cpu_ok = false, model_ok = false;
    };
    static double dv(double n, double b) { return n > b ? n - b : 0.0; }
    static Win delta(const LoadTlCum& a, const LoadTlCum& b) {
        Win d;
        d.w = dv(b.wall_ms, a.wall_ms);
        d.g = dv(b.guest_ms, a.guest_ms);
        d.cpu_ok = a.cpu_ms >= 0 && b.cpu_ms >= 0;
        d.cpu = d.cpu_ok ? dv(b.cpu_ms, a.cpu_ms) : 0;
        d.hold = dv(b.hold_ms, a.hold_ms);
        d.gpu_ok = a.gpu_ms >= 0 && b.gpu_ms >= 0;
        d.gpu = d.gpu_ok ? dv(b.gpu_ms, a.gpu_ms) : 0;
        d.fw = dv(b.flip_wait_ms, a.flip_wait_ms);
        d.vw = dv(b.vblank_wait_ms, a.vblank_wait_ms);
        d.fl = dv(b.flips, a.flips);
        d.opens = dv(b.opens, a.opens);
        d.open_ms = dv(b.open_ms, a.open_ms);
        d.query_ms = dv(b.query_ms, a.query_ms);
        d.reads = dv(b.reads, a.reads);
        d.read_ms = dv(b.read_ms, a.read_ms);
        d.read_bytes = dv(b.read_bytes, a.read_bytes);
        d.write_ms = dv(b.write_ms, a.write_ms);
        d.write_bytes = dv(b.write_bytes, a.write_bytes);
        d.dec = dv(b.decode_ms, a.decode_ms);
        d.bk = dv(b.backend_read_ms, a.backend_read_ms);
        d.model_ok = a.model_ms >= 0 && b.model_ms >= 0;
        d.model = d.model_ok ? dv(b.model_ms, a.model_ms) : 0;
        return d;
    }
    static double other(const Win& d) {
        return std::max(0.0, d.w - d.cpu - d.hold - d.open_ms - d.query_ms - d.read_ms - d.write_ms - d.fw - d.vw);
    }
    static void accumulate(Win& s, const Win& d) {
        s.w += d.w; s.g += d.g; s.cpu += d.cpu; s.hold += d.hold; s.gpu += d.gpu; s.fw += d.fw; s.vw += d.vw; s.fl += d.fl;
        s.opens += d.opens; s.open_ms += d.open_ms; s.query_ms += d.query_ms; s.reads += d.reads; s.read_ms += d.read_ms;
        s.read_bytes += d.read_bytes; s.write_ms += d.write_ms; s.write_bytes += d.write_bytes; s.dec += d.dec; s.bk += d.bk; s.model += d.model;
        s.model_ok = s.model_ok || d.model_ok;
        s.gpu_ok = s.gpu_ok || d.gpu_ok;
        s.cpu_ok = s.cpu_ok || d.cpu_ok;
    }
    static void subtract(Win& s, const Win& d) {
        auto sub = [](double& a, double b) { a = a > b ? a - b : 0.0; };
        sub(s.w, d.w); sub(s.g, d.g); sub(s.cpu, d.cpu); sub(s.hold, d.hold); sub(s.gpu, d.gpu); sub(s.fw, d.fw);
        sub(s.vw, d.vw); sub(s.fl, d.fl); sub(s.opens, d.opens); sub(s.open_ms, d.open_ms); sub(s.query_ms, d.query_ms);
        sub(s.reads, d.reads); sub(s.read_ms, d.read_ms); sub(s.read_bytes, d.read_bytes); sub(s.write_ms, d.write_ms);
        sub(s.write_bytes, d.write_bytes); sub(s.dec, d.dec); sub(s.bk, d.bk); sub(s.model, d.model);
    }

    void start_load(double t0, const char* trig) {
        loading_ = true;
        ++load_no_;
        trig_ = trig;
        load_stage_ = stage_;
        t_start_ = t0;
        sum_ = Win{};
        tail_ = Win{};
        quiet_ = 0;
        windows_ = tail_windows_ = 0;
        truncated_ = false;
    }

    void add_window(const Win& d, double t0, std::vector<std::string>& out) {
        accumulate(sum_, d);
        ++windows_;
        if (quiet_ > 0) accumulate(tail_, d);
        else tail_ = Win{};
        tail_windows_ = static_cast<std::size_t>(quiet_);
        if (lines_ >= kMaxLines) {
            truncated_ = true;
            return;
        }
        ++lines_;
        char mb[32] = "";
        if (d.model_ok) std::snprintf(mb, sizeof mb, " mdl=%.0f", d.model);
        const char* mdl = mb;
        char b[440];
        std::snprintf(b, sizeof b,
                      "LOAD_TL load=%zu t=%.0f w=%.0f g=%.0f cpu=%.0f hold=%.0f gpu=%.0f fw=%.0f vw=%.0f fl=%.0f op=%.0f/%.0f q=%.0f "
                      "rd=%.0f/%.0f/%.0f bk=%.0f wr=%.0f/%.0f dec=%.0f oth=%.0f%s",
                      load_no_, t0, d.w, d.g, d.cpu_ok ? d.cpu : -1.0, d.hold, d.gpu_ok ? d.gpu : -1.0, d.fw, d.vw, d.fl, d.opens,
                      d.open_ms, d.query_ms, d.reads, d.read_ms, d.read_bytes / 1024.0, d.bk, d.write_ms, d.write_bytes / 1024.0,
                      d.dec, other(d), mdl);
        out.push_back(b);
    }

    void close_load(std::vector<std::string>& out) {
        loading_ = false;
        Win s = sum_;
        subtract(s, tail_);   // the quiet tail that ended the load is not part of it
        if (s.w <= 0) return;
        auto pct = [&](double v) { return 100.0 * v / s.w; };
        const double oth = std::max(0.0, s.w - s.cpu - s.hold - s.open_ms - s.query_ms - s.read_ms - s.write_ms - s.fw - s.vw);
        char mb[40] = "";
        if (s.model_ok) std::snprintf(mb, sizeof mb, " mdl=%.0f(%.0f%%)", s.model, pct(s.model));
        char b[760];
        std::snprintf(b, sizeof b,
                      "LOAD_TL_SUM load=%zu stage=%s trig=%s t=%.0f w=%.0f windows=%zu g=%.0f speed=%.0f%% cpu=%.0f(%.0f%%) "
                      "hold=%.0f(%.0f%%) gpu=%.0f fw=%.0f(%.0f%%) vw=%.0f(%.0f%%) fl=%.0f op=%.0f/%.0f(%.0f%%) q=%.0f(%.0f%%) "
                      "rd=%.0f/%.0f(%.0f%%)/%.0fKiB bk=%.0f wr=%.0f(%.0f%%)/%.0fKiB dec=%.0f oth=%.0f(%.0f%%)%s%s",
                      load_no_, load_stage_.c_str(), trig_, t_start_, s.w, windows_ - std::min(windows_, tail_windows_), s.g, pct(s.g), s.cpu_ok ? s.cpu : -1.0,
                      pct(s.cpu), s.hold, pct(s.hold), s.gpu_ok ? s.gpu : -1.0, s.fw, pct(s.fw), s.vw, pct(s.vw), s.fl, s.opens,
                      s.open_ms, pct(s.open_ms), s.query_ms, pct(s.query_ms), s.reads, s.read_ms, pct(s.read_ms),
                      s.read_bytes / 1024.0, s.bk, s.write_ms, pct(s.write_ms), s.write_bytes / 1024.0, s.dec, oth, pct(oth),
                      mb, truncated_ ? " truncated=1" : "");
        out.push_back(b);
    }

    bool enabled_ = true, have_ = false, loading_ = false, truncated_ = false;
    LoadTlCum win_;
    std::string stage_, load_stage_;
    double d_prev_switches_ = 0;
    int quiet_ = 0;
    std::size_t load_no_ = 0, windows_ = 0, tail_windows_ = 0, lines_ = 0;
    const char* trig_ = "marker";
    double t_start_ = 0;
    Win sum_, tail_;
};

}  // namespace ngb::platform

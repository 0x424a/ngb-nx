// SPDX-License-Identifier: GPL-3.0-or-later
// LoadTimeline (LOAD_TL): windows, load start/end, the quiet tail, markers and the cap. Synthetic counters only.
#include <cstdio>
#include <string>
#include <vector>

#include "load_timeline.hpp"

static int fails = 0;
#define CHECK(c)                                                     \
    do {                                                             \
        if (!(c)) {                                                  \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++fails;                                                 \
        }                                                            \
    } while (0)

using ngb::platform::LoadTimeline;
using ngb::platform::LoadTlCum;

static LoadTlCum at(double wall) {
    LoadTlCum c;
    c.wall_ms = wall;
    c.io_ok = true;
    c.cpu_ms = 0;
    return c;
}
static bool has(const std::string& s, const char* t) { return s.find(t) != std::string::npos; }

int main() {
    CHECK(LoadTimeline::enabled_from_env(nullptr) && LoadTimeline::enabled_from_env("1") && !LoadTimeline::enabled_from_env("0"));
    {
        LoadTimeline t;
        t.set_enabled(false);
        CHECK(!t.due(0) && t.feed(at(0), "Files").empty());
    }
    {
        LoadTimeline t;
        LoadTlCum c = at(1000);
        CHECK(t.due(1000));
        CHECK(t.feed(c, "Files").empty());   // baseline
        CHECK(!t.due(1100) && t.due(1250));
        CHECK(t.feed(at(1100), "Files").empty());   // not due: nothing
        // window 1: busy IO (opens + read + a write), CPU 40 ms of 250, hold 20
        c = at(1250);
        c.guest_ms = 50; c.cpu_ms = 40; c.hold_ms = 20; c.opens = 10; c.open_ms = 100; c.query_ms = 5; c.reads = 4; c.read_ms = 30;
        c.read_bytes = 4096; c.write_ms = 10; c.write_bytes = 2048; c.decode_ms = 7; c.backend_read_ms = 25; c.flips = 3;
        auto l = t.feed(c, "Files");
        CHECK(l.size() == 1 && l[0].find("LOAD_TL load=1 t=1000 w=250 g=50 cpu=40 hold=20 gpu=-1 ") == 0);
        CHECK(has(l[0], "op=10/100 q=5 rd=4/30/4 bk=25 wr=10/2 dec=7 oth=45"));   // 250-40-20-100-5-30-10
        // seven more busy windows then 8 quiet ones: the load closes after the quiet tail, which is not in its sum
        double w = 1250;
        std::vector<std::string> all;
        LoadTlCum cur = c;
        for (int i = 0; i < 7; ++i) {
            w += 250;
            cur.wall_ms = w; cur.guest_ms += 50; cur.cpu_ms += 40; cur.opens += 2; cur.open_ms += 50; cur.reads += 1;
            cur.read_bytes += 1024;
            auto o = t.feed(cur, "Files");
            CHECK(o.size() == 1);
        }
        std::vector<std::string> closing;
        for (int i = 0; i < 8; ++i) {
            w += 250;
            cur.wall_ms = w; cur.guest_ms += 250; cur.cpu_ms += 100;   // guest running, no file activity
            auto o = t.feed(cur, "Files");
            CHECK(!o.empty());
            for (auto& x : o) closing.push_back(x);
        }
        CHECK(closing.size() == 9);   // 8 window lines + the sum
        const std::string& sum = closing.back();
        CHECK(has(sum, "LOAD_TL_SUM load=1 stage=Files trig=marker t=1000 w=2000 windows=8 ") );   // 8 busy windows
        CHECK(has(sum, "op=24/450(") && has(sum, "cpu=320("));   // 10+14 opens, 100+350 ms; 40*8 cpu
        CHECK(t.loads() == 1);
        // no more lines while idle
        w += 250; cur.wall_ms = w; cur.guest_ms += 250;
        CHECK(t.feed(cur, "Files").empty());
    }
    {   // a zpack scene switch is a marker: it closes the running load and starts the next one with its window
        LoadTimeline t;
        LoadTlCum c = at(0);
        t.feed(c, "Files");
        c.wall_ms = 250; c.opens = 3; c.open_ms = 10;
        CHECK(t.feed(c, "Files").size() == 1);
        c.wall_ms = 500; c.opens = 5; c.scene_switches = 1;
        auto o = t.feed(c, "Files");
        CHECK(o.size() == 2 && has(o[0], "LOAD_TL_SUM load=1 ") && has(o[1], "LOAD_TL load=2 t=250 "));
        CHECK(t.loads() == 2);
        auto f = t.finish();
        CHECK(f.size() == 1 && has(f[0], "LOAD_TL_SUM load=2 ") && has(f[0], "trig=marker"));
    }
    {   // activity with no marker starts a load (trigger io); counters that go back count 0
        LoadTimeline t;
        LoadTlCum c = at(0);
        c.opens = 100;
        t.feed(c, "Run");
        for (int i = 1; i <= 8; ++i) {   // quiet start: scene 0's load ends with no window lines
            c.wall_ms = 250.0 * i;
            c.guest_ms += 250;
            t.feed(c, "Run");
        }
        LoadTlCum d = c;
        d.wall_ms += 250; d.opens += 20; d.open_ms = 5;
        auto o = t.feed(d, "Run");
        CHECK(o.size() == 1 && has(o[0], "LOAD_TL load=2 "));
        LoadTlCum e = d;
        e.wall_ms += 250; e.opens = 3;   // went back
        o = t.feed(e, "Run");
        CHECK(o.size() == 1 && has(o[0], "op=0/0 "));
        auto f = t.finish();
        CHECK(f.size() == 1 && has(f[0], "trig=io"));
    }
    {   // the line cap: window lines stop, the sum still prints, with truncated=1
        LoadTimeline t;
        LoadTlCum c = at(0);
        t.feed(c, "Run");
        std::size_t lines = 0;
        for (int i = 1; i <= 1200; ++i) {
            c.wall_ms = 250.0 * i; c.opens += 10; c.reads += 1; c.read_bytes += 100;
            for (auto& x : t.feed(c, "Run")) lines += has(x, "LOAD_TL load=") ? 1 : 0;
            if (t.loads() > 1) break;
        }
        CHECK(lines <= LoadTimeline::kMaxLines);
        auto f = t.finish();
        CHECK(!f.empty());
    }
    {   // the harness's storage model column: mdl= on window and sum lines, absent without a model
        LoadTimeline t;
        LoadTlCum c = at(0);
        c.model_ms = 0;
        t.feed(c, "Run");
        c.wall_ms = 250; c.opens = 20; c.model_ms = 120;
        auto o = t.feed(c, "Run");
        CHECK(o.size() == 1 && has(o[0], " mdl=120"));
        auto f = t.finish();
        CHECK(f.size() == 1 && has(f[0], " mdl=120(48%)"));
    }
    if (fails) return 1;
    std::printf("load_timeline: ok\n");
    return 0;
}

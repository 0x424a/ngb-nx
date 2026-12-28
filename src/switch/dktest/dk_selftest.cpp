// SPDX-License-Identifier: GPL-3.0-or-later
// In-game deko3d test actions (dk_selftest.hpp): the ngb-dkreplay and ngb-dkprobe checks as functions.
#include "dk_selftest.hpp"

#include "../../platform/background_thread.hpp"   // not std::thread::detach (ENOSYS on the console)

#include <switch.h>

#include <dirent.h>
#include <sys/stat.h>

#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <thread>
#include <vector>

#include "../../platform/dk_bisect.hpp"

#include "../../gfx/capture_check.hpp"
#include "../dkprobe/probe_checks.hpp"
#include "../gfx_dk/dk_renderer.hpp"

#ifndef NGB_VERSION_STR
#define NGB_VERSION_STR "unknown"
#endif
#ifndef NGB_GIT_HASH
#define NGB_GIT_HASH "unknown"
#endif

namespace ngb::sw::dktest {

namespace {

// Creates the folder of `path` (one level: the logs folder of an existing root).
void make_parent(const std::string& path) {
    const std::size_t slash = path.rfind('/');
    if (slash != std::string::npos && slash > 0) mkdir(path.substr(0, slash).c_str(), 0777);
}

std::vector<std::string> list_captures(const std::string& dir) {
    std::vector<std::string> out;
    if (DIR* d = opendir(dir.c_str())) {
        while (dirent* e = readdir(d)) {
            const std::string n = e->d_name;
            if (n.size() > 7 && n.compare(n.size() - 7, 7, ".ngbcap") == 0) out.push_back(n);
        }
        closedir(d);
    }
    std::sort(out.begin(), out.end());
    return out;
}

// Writes each line to the log (flushed: a crash keeps what came before) and the caller's sink.
class Log {
public:
    Log(const std::string& path, const LineSink& sink) : sink_(sink) {
        make_parent(path);
        f_ = std::fopen(path.c_str(), "w");
    }
    ~Log() {
        if (f_) std::fclose(f_);
    }
    Log(const Log&) = delete;
    Log& operator=(const Log&) = delete;
    void say(const std::string& line) {
        if (f_) {
            std::fprintf(f_, "%s\n", line.c_str());
            std::fflush(f_);
        }
        if (sink_) sink_(line);
    }
    std::FILE* file() const { return f_; }

private:
    std::FILE* f_ = nullptr;
    LineSink sink_;
};

std::string open_line(const char* tag, bool opened, const DkNvRenderer& dk, const std::string& extra) {
    return std::string(tag) + " open=" + (opened ? "ok" : "fail") + " error=\"" + dk.error() + "\" version=" +
           NGB_VERSION_STR + " build=" + NGB_GIT_HASH + " in_game=1" + extra;
}

}  // namespace

ReplaySummary run_replay(const std::string& captures_dir, const std::string& log_path, const std::string& pack_path,
                         const LineSink& on_line) {
    ReplaySummary out;
    Log log(log_path, on_line);
    auto dk = std::make_unique<DkNvRenderer>();
    out.opened = dk->open();
    log.say(open_line("DKREPLAY", out.opened, *dk, " captures_dir=" + captures_dir));
    if (out.opened) {
        if (!pack_path.empty()) out.combiner_programs = dk->load_combiner_pack(pack_path.c_str());
        log.say("DKREPLAY combiner_programs=" + std::to_string(out.combiner_programs));
        for (const std::string& name : list_captures(captures_dir)) {
            if (dk->fatal()) break;
            const std::string path = captures_dir + "/" + name;
            std::vector<std::uint8_t> bytes;
            gfx::NvCapture c;
            std::string err;
            ++out.captures;
            if (!gfx::read_file_bytes(path, &bytes) || !gfx::nv_capture_read(bytes.data(), bytes.size(), &c, &err)) {
                log.say("DKREPLAY capture=" + name + " read=fail error=\"" + err + "\" result=FAIL");
                continue;
            }
            bytes.clear();
            bytes.shrink_to_fit();
            gfx::Image ref;
            std::vector<std::uint8_t> rb;
            const bool have_ref = (gfx::read_file_bytes(path + ".ref.pam", &rb) ||
                                   gfx::read_file_bytes(path.substr(0, path.size() - 7) + ".ref.pam", &rb)) &&
                                  gfx::decode_pam(rb, &ref);
            const gfx::CaptureCheck k = gfx::check_capture(c, *dk, have_ref ? &ref : nullptr, gfx::CaptureCheckLimits{},
                                                           gfx::Kelvin::shadow_policy_from_env());
            out.passed += k.pass ? 1 : 0;
            log.say(gfx::capture_check_line(name, k));
        }
    }
    out.fatal = dk->fatal();
    out.error = dk->error();
    out.pass = out.opened && out.captures > 0 && out.passed == out.captures && !out.fatal;
    log.say(std::string("DKREPLAY result=") + (out.pass ? "PASS" : "FAIL") + " captures=" + std::to_string(out.captures) +
            " passed=" + std::to_string(out.passed) + " fatal=" + (out.fatal ? "1" : "0"));
    return out;
}

ProbeSummary run_probe(const std::string& log_path, const LineSink& on_line) {
    ProbeSummary out;
    Log log(log_path, on_line);
    auto dk = std::make_unique<DkNvRenderer>();
    out.opened = dk->open();
    log.say(open_line("DKPROBE", out.opened, *dk, ""));
    if (out.opened) {
        ProbeClock clock;
        clock.now_ns = [] { return armTicksToNs(armGetSystemTick()); };
        clock.sleep_ns = [](std::uint64_t ns) { svcSleepThread(static_cast<std::int64_t>(ns)); };
        const ProbeChecks c = run_probe_checks(*dk, log.file(), clock);   // writes the DKPROBE check lines
        out.winding = c.winding;
        out.depth_tex = c.depth_tex;
        out.no_vb = c.no_vb;
        out.ts_unit = c.ts_unit;
    }
    out.fatal = dk->fatal();
    out.error = dk->error();
    out.pass = out.opened && out.winding && out.depth_tex && out.no_vb && out.ts_unit && !out.fatal;
    const int n = int(out.winding) + int(out.depth_tex) + int(out.no_vb) + int(out.ts_unit);
    log.say(std::string("DKPROBE result=") + (out.pass ? "PASS" : "FAIL") + " checks=" + std::to_string(n) + "/4 fatal=" +
            (out.fatal ? "1" : "0"));
    return out;
}

namespace {

std::uint64_t ms_now() { return armTicksToNs(armGetSystemTick()) / 1000000; }

// Waits up to `ms` for `done`.
bool wait_flag(const std::atomic<bool>& done, std::uint64_t ms) {
    const std::uint64_t t0 = ms_now();
    while (!done.load() && ms_now() - t0 < ms) svcSleepThread(20'000'000ull);
    return done.load();
}

void survive_debug_cb(void*, const char*, DkResult, const char*) {}   // never abort: the probe expects a timeout

// Queue B waits for a fence that queue A signals, but A's signal is recorded and never flushed: B is stalled on the GPU,
// as a hung queue is. Destroying B (deko3d waits for it to go idle) tells whether a hung queue can be recovered from.
struct SurviveResult {
    bool made = false, stalled = false, survive = false, recovered = false;
    std::uint64_t destroy_ms = 0;
};
SurviveResult survive_probe() {
    SurviveResult r;
    DkDeviceMaker dm;
    dkDeviceMakerDefaults(&dm);
    dm.cbDebug = survive_debug_cb;
    DkDevice dev = dkDeviceCreate(&dm);
    if (!dev) return r;
    DkQueueMaker qm;
    dkQueueMakerDefaults(&qm, dev);
    qm.flags = DkQueueFlags_Graphics;
    DkQueue a = dkQueueCreate(&qm), b = dkQueueCreate(&qm);
    if (!a || !b) {
        if (b) dkQueueDestroy(b);
        if (a) dkQueueDestroy(a);
        dkDeviceDestroy(dev);
        return r;
    }
    r.made = true;
    static DkFence fx, fy;   // static: a helper thread left behind may still use them
    fx = DkFence{};
    fy = DkFence{};
    dkQueueSignalFence(a, &fx, false);   // recorded in A, not submitted
    dkQueueWaitFence(b, &fx);
    dkQueueSignalFence(b, &fy, true);
    r.stalled = dkFenceWait(&fy, 500'000'000) == DkResult_Timeout;
    static std::atomic<bool> done;
    done = false;
    const std::uint64_t t0 = ms_now();
    platform::start_background_thread([b] { dkQueueDestroy(b); done = true; });
    r.survive = wait_flag(done, 5000);
    r.destroy_ms = ms_now() - t0;
    if (!r.survive) {
        dkQueueFlush(a);   // release B: its wait completes and the destroy can return
        r.recovered = wait_flag(done, 5000);
    }
    if (done.load()) {
        dkQueueDestroy(a);
        dkDeviceDestroy(dev);
    }   // else leaked on purpose (its thread is still inside deko3d)
    return r;
}

// The variant's env for one offscreen run, put back afterwards (the game's own renderer read its env at open long ago).
class EnvScope {
public:
    explicit EnvScope(const std::vector<std::pair<std::string, std::string>>& env) {
        for (const auto& kv : env) {
            const char* old = std::getenv(kv.first.c_str());
            saved_.push_back({kv.first, old ? std::string(old) : std::string(), old != nullptr});
            setenv(kv.first.c_str(), kv.second.c_str(), 1);
        }
    }
    ~EnvScope() {
        for (auto it = saved_.rbegin(); it != saved_.rend(); ++it)
            if (it->had) setenv(it->key.c_str(), it->value.c_str(), 1);
            else unsetenv(it->key.c_str());
    }
    EnvScope(const EnvScope&) = delete;
    EnvScope& operator=(const EnvScope&) = delete;

private:
    struct Saved {
        std::string key, value;
        bool had;
    };
    std::vector<Saved> saved_;
};

// After a hang or device error: is the GPU free for the next variant? A hung channel GM20B cannot preempt can starve
// every channel, and the next variant would report a false hang. A fresh renderer with every op waited for at 1000 ms
// (BISECT), one clear and its read-back; leaked like a hung one when its close does not return.
struct Health {
    bool ok = false;
    std::uint64_t ms = 0;
};
Health health_check() {
    Health h;
    const std::uint64_t t0 = ms_now();
    EnvScope env({{"NGB_DK_BISECT", "1"}, {"NGB_DK_BISECT_MS", "1000"}, {"NGB_DK_HANG_PROBE_MS", "0"}});
    auto* dk = new DkNvRenderer();
    if (dk->open()) {
        gfx::NvSurface s;
        s.color_offset = 0x1000;
        s.w = s.h = 64;
        dk->clear(s, gfx::IRect{0, 0, 64, 64}, gfx::Vec4{0.25, 0.5, 0.75, 1.0}, 0xF);
        gfx::Image img;
        h.ok = dk->read(s, &img) && !dk->fatal() && img.w == 64;
    }
    h.ms = ms_now() - t0;
    static std::atomic<bool> closed;
    closed = false;
    platform::start_background_thread([dk] { delete dk; closed = true; });
    if (!wait_flag(closed, 3000)) h.ok = false;
    return h;
}

void append_synced(const std::string& path, const std::string& line) {
    if (std::FILE* f = std::fopen(path.c_str(), "ab")) {
        std::fprintf(f, "%s\n", line.c_str());
        std::fflush(f);
        ::fsync(fileno(f));
        std::fclose(f);
    }
}

}  // namespace

BisectAllSummary run_bisect_all(const std::string& captures_dir, const std::string& pack_path, const std::string& result_path,
                                const gfx::NvQuality& quality, const LineSink& on_line) {
    namespace kb = platform::dkbisect;
    BisectAllSummary out;
    auto say = [&](const std::string& l) {
        append_synced(result_path, l);
        if (on_line) on_line(l);
    };
    {
        const SurviveResult s = survive_probe();
        out.survive = s.survive;
        out.survive_recovered = s.recovered;
        char b[200];
        std::snprintf(b, sizeof b, "DKB v=1 event=survive run=0 result=%s made=%d stalled=%d destroy_ms=%llu recovered=%d", s.survive ? "yes" : "no",
                      s.made ? 1 : 0, s.stalled ? 1 : 0, (unsigned long long)s.destroy_ms, s.recovered ? 1 : 0);
        say(b);
        if (!s.survive && !s.recovered) {
            out.stopped = true;
            out.stop_why = "SURVIVE=no and the stalled probe queue could not be released";
            say("DKB v=1 event=stop run=0 reason=\"" + out.stop_why + "\"");
            return out;
        }
    }
    const std::vector<kb::Variant> list = kb::variants();
    const std::vector<std::string> skip = kb::inproc_skip(list);
    out.variants = list.size();
    const std::vector<std::string> caps = list_captures(captures_dir);
    {   // which frames the run replays (a reader knows whether the hanging draw class is in the set at all)
        std::string names;
        for (const std::string& c : caps) names += (names.empty() ? "" : ",") + c;
        say("DKB v=1 event=captures run=0 dir=\"" + kb::quote_safe(captures_dir) + "\" count=" + std::to_string(caps.size()) + " names=\"" +
            kb::quote_safe(names) + "\"");
    }
    for (std::size_t i = 0; i < list.size(); ++i) {
        const kb::Variant& v = list[i];
        if (!skip[i].empty()) {   // the replay never reaches what this variant changes (split, movies, presenter, overlay, FSR)
            say("DKB v=1 event=skip run=0 idx=" + std::to_string(i) + " id=" + v.id + " reason=" + skip[i]);
            ++out.skipped;
            continue;
        }
        EnvScope scope(v.env);
        say(kb::format_start(0, i, list.size(), v, "inproc"));
        const std::uint64_t t0 = ms_now();
        auto* dk = new DkNvRenderer();   // freed below, or leaked when its close does not return (a hung queue)
        std::string outcome, why;
        std::size_t replayed = 0;
        if (!dk->open()) {
            outcome = "openfail";
            why = dk->error();
        } else {
            dk->set_quality(quality);
            if (!pack_path.empty()) dk->load_combiner_pack(pack_path.c_str());
            for (const std::string& name : caps) {
                if (dk->fatal()) break;
                std::vector<std::uint8_t> bytes;
                gfx::NvCapture c;
                std::string err;
                if (!gfx::read_file_bytes(captures_dir + "/" + name, &bytes) || !gfx::nv_capture_read(bytes.data(), bytes.size(), &c, &err)) continue;
                bytes.clear();
                bytes.shrink_to_fit();
                gfx::check_capture(c, *dk, nullptr, gfx::CaptureCheckLimits{}, gfx::Kelvin::shadow_policy_from_env());
                ++replayed;
            }
            const std::string e = dk->error();
            outcome = !dk->fatal() ? (replayed ? "ok" : "noframe") : e.find("timed out") != std::string::npos ? "hang" : "error";
            why = dk->fatal() ? e : std::to_string(replayed) + " captures replayed";
        }
        kb::Snapshot s;
        s.draws = dk->work().draws;
        s.submits = dk->gpu_next() - 1;
        s.completed = dk->gpu_done();
        s.last_ok = dk->bisect_last_ok();
        s.hang_at = dk->bisect_hang();
        s.dk_err = dk->dk_last_message();
        s.queue_error = dk->queue_error() || dk->hang_probe_queue_error() == 1;
        for (const std::string& l : dk->take_log_lines())
            if (l.compare(0, 13, "DK_BISECT ok ") != 0) say(kb::format_note(0, i, v.id, l));
        say(kb::format_end(0, i, list.size(), v.id, outcome, why, 0, static_cast<std::int64_t>(ms_now() - t0), replayed, s));
        ++out.ran;
        if (outcome == "ok" || outcome == "noframe") ++out.ok;
        else if (outcome == "hang") ++out.hang;
        else if (outcome == "error") ++out.error;
        else ++out.openfail;
        if (outcome == "hang" || outcome == "error") {   // close on a helper thread: deko3d waits for the queue to go idle
            static std::atomic<bool> closed;
            closed = false;
            platform::start_background_thread([dk] { delete dk; closed = true; });
            if (!wait_flag(closed, 5000)) {
                out.stopped = true;
                out.stop_why = "the hung renderer of " + v.id + " did not close in 5 s (SURVIVE=" + (out.survive ? "yes" : "no") +
                               "): the rest needs the per-launch chain";
                say("DKB v=1 event=stop run=0 idx=" + std::to_string(i) + " reason=\"" + out.stop_why + "\"");
                return out;
            }
            const Health hc = health_check();   // even when the close returned: is the GPU free again?
            say("DKB v=1 event=health run=0 after=" + v.id + " result=" + (hc.ok ? "ok" : "fail") + " ms=" + std::to_string(hc.ms));
            if (!hc.ok) {
                out.stopped = true;
                out.stop_why = "gpu engine still busy after " + v.id + ": the rest needs the per-launch chain";
                say("DKB v=1 event=stop run=0 idx=" + std::to_string(i) + " reason=\"" + out.stop_why + "\"");
                return out;
            }
        } else {
            delete dk;
        }
    }
    say("DKB v=1 event=done run=0 of=" + std::to_string(list.size()) + " ran=" + std::to_string(out.ran) + " ok=" + std::to_string(out.ok) +
        " hang=" + std::to_string(out.hang) + " error=" + std::to_string(out.error) + " openfail=" + std::to_string(out.openfail) +
        " skipped=" + std::to_string(out.skipped));
    return out;
}

}  // namespace ngb::sw::dktest

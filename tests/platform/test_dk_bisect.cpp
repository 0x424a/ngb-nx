// SPDX-License-Identifier: GPL-3.0-or-later
// DK-BISECT chain (src/platform/dk_bisect.hpp) on an in-memory SD card: off without the state file, the build flag
// creating it, advance before the run, the start/end/done lines, outcomes (ok, error, noframe, openfail, hang by
// watchdog), one end line only, a hard hang moving on, the chain ending, and the variant list.
#define NGB_TEST_NAME "platform_dk_bisect"
#include "check.hpp"

#include <map>
#include <set>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

#include "../../src/platform/dk_bisect.hpp"

using namespace ngb::platform::dkbisect;

namespace {
struct Sd final : Io {
    std::map<std::string, std::string> files, env;
    bool exists(const std::string& p) override { return files.count(p) != 0; }
    bool read(const std::string& p, std::string* out) override {
        auto it = files.find(p);
        if (it == files.end()) return false;
        *out = it->second;
        return true;
    }
    bool write(const std::string& p, const std::string& t) override { return files[p] = t, true; }
    bool append(const std::string& p, const std::string& l) override { return files[p] += l + "\n", true; }
    void set_env(const std::string& n, const std::string& v) override { env[n] = v; }
    bool remove(const std::string& p) override { return files.erase(p) != 0; }
    const std::string& log() { return files["/sd/app/dk-bisect.txt"]; }
    int count(const std::string& what) {
        const std::string& l = log();
        int n = 0;
        for (std::size_t p = l.find(what); p != std::string::npos; p = l.find(what, p + 1)) ++n;
        return n;
    }
};
std::vector<Variant> three() {
    return {{"v0", {}}, {"v1", {{"NGB_DK_MSAA1", "1"}}}, {"v2", {{"NGB_DK_BISECT", "1"}}}};
}
const char* kRoot = "/sd/app";
}  // namespace

TEST(off_without_state_file_or_flag) {
    Sd sd;
    Chain c(sd, kRoot, three());
    CHECK(c.begin(false, Relaunch::Nro, 0) == Chain::Kind::Off);
    CHECK(!c.active() && sd.files.empty() && sd.env.empty());
    CHECK(c.check(100000, true, true).empty() && c.watchdog(100000).empty());
}

TEST(build_flag_creates_state_and_advances_first) {
    Sd sd;
    Chain c(sd, kRoot, three());
    CHECK(c.begin(true, Relaunch::Nro, 1000) == Chain::Kind::Run);
    CHECK(c.index() == 0 && c.variant().id == "v0" && c.run() == 1);
    State st;
    CHECK(State::parse(sd.files["/sd/app/dk-bisect-state.txt"], &st) && st.next == 1 && st.run == 1);   // advanced already
    CHECK(sd.log() == "DKB v=1 event=start run=1 idx=0 of=3 id=v0 relaunch=nro env=\"\"\n");
    CHECK(sd.env["NGB_GFX_BACKEND"] == "deko3d" && sd.env["NGB_DK_HANG_PROBE_MS"] == "2000");
}

TEST(normal_build_ignores_a_stale_state_file_and_moves_it_aside) {   // RC16.3 founder report: RC16.2 ran bisect launches
    Sd sd;
    sd.files["/sd/app/dk-bisect-state.txt"] = "ngb-dk-bisect 1\nnext=1\nrun=4\n";
    Chain c(sd, kRoot, three());
    CHECK(c.begin(false, Relaunch::Applet, 0) == Chain::Kind::Off && !c.active() && sd.env.empty());
    CHECK(!sd.files.count("/sd/app/dk-bisect-state.txt"));
    CHECK(sd.files["/sd/app/dk-bisect-state.ignored-4.txt"] == "ngb-dk-bisect 1\nnext=1\nrun=4\n");   // moved, not deleted
    CHECK(c.stale_ignored() == "/sd/app/dk-bisect-state.ignored-4.txt" && !sd.files.count("/sd/app/dk-bisect.txt"));
    sd.files["/sd/app/dk-bisect-state.txt"] = "ngb-dk-bisect 1\nnext=2\nrun=4\n";   // the same run again: a free name
    Chain d(sd, kRoot, three());
    CHECK(d.begin(false, Relaunch::Applet, 0) == Chain::Kind::Off && d.stale_ignored() == "/sd/app/dk-bisect-state.ignored-4-2.txt");
    CHECK(sd.files.count("/sd/app/dk-bisect-state.ignored-4.txt"));   // the first one kept
    Chain e(sd, kRoot, three());
    CHECK(e.begin(false, Relaunch::Applet, 0) == Chain::Kind::Off && e.stale_ignored().empty());   // nothing left to move
}

TEST(bisect_build_with_a_state_file_runs_it_and_sets_env) {
    Sd sd;
    sd.files["/sd/app/dk-bisect-state.txt"] = "ngb-dk-bisect 1\nnext=1\nrun=4\n";
    Chain c(sd, kRoot, three());
    CHECK(c.begin(true, Relaunch::Applet, 0) == Chain::Kind::Run && c.index() == 1 && c.run() == 5 && c.stale_ignored().empty());
    CHECK(sd.env["NGB_DK_MSAA1"] == "1");
    CHECK(sd.count("event=start run=5 idx=1 of=3 id=v1 relaunch=applet env=\"NGB_DK_MSAA1=1\"") == 1);
}

TEST(outcomes_from_the_main_loop) {
    Sd sd;
    Timing t;
    Chain c(sd, kRoot, three(), t);
    c.begin(true, Relaunch::Nro, 0);
    CHECK(c.check(1000, false, false).empty());
    CHECK(c.check(t.boot_ms + 1, false, false) == "noframe");   // never a first flip
    CHECK(c.check(5, true, false) == "openfail");
    CHECK(c.check(5, false, true) == "error");
    c.on_flip(2000);
    CHECK(c.check(2000 + t.ok_ms - 1, false, false).empty());
    CHECK(c.check(2000 + t.ok_ms, false, false) == "ok");
}

TEST(watchdog_hang_after_flips_stop_or_main_loop_stalls) {
    Sd sd;
    Timing t;
    Chain c(sd, kRoot, three(), t);
    c.begin(true, Relaunch::Nro, 0);
    CHECK(c.watchdog(t.boot_ms).empty());                // no main-loop pass yet: only the boot limit counts
    CHECK(c.watchdog(t.boot_ms + t.hang_ms + 1) == "hang");
    c.heartbeat(0);
    CHECK(c.watchdog(t.hang_ms).empty());              // boot: no flip yet, the main loop alive
    CHECK(c.watchdog(t.hang_ms + 1) == "hang");         // ... until the main loop stops beating
    c.heartbeat(10000);
    c.on_flip(10000);
    c.on_flip(10500);
    c.heartbeat(18000);
    CHECK(c.watchdog(18000).empty());
    CHECK(c.watchdog(10500 + t.hang_ms + 1) == "hang");   // flips stopped, the main loop still running
}

TEST(one_end_line_with_the_snapshot) {
    Sd sd;
    Chain c(sd, kRoot, three());
    c.begin(true, Relaunch::Nro, 100);
    c.on_flip(1100);
    Snapshot s;
    s.draws = 1500;
    s.submits = 9;
    s.completed = 8;
    s.last_ok = 1234;
    s.hang_at = "DK_BISECT hang op=1235 kind=draw vs=vp fs=uber";
    s.dk_err = "deko3d: GPU fence wait timed out (\"3000 ms\")";
    s.queue_error = false;
    CHECK(c.end("error", "renderer lost", s, 5100));
    CHECK(!c.end("hang", "watchdog", s, 9000));   // the watchdog came second: nothing more
    CHECK(c.ended() && c.check(9000, false, true).empty() && c.watchdog(99999).empty());
    CHECK(sd.count("event=end ") == 1);
    CHECK(sd.count("DKB v=1 event=end run=1 idx=0 of=3 id=v0 outcome=error why=\"renderer lost\" boot_ms=1000 run_ms=5000 frames=1 "
                   "draws=1500 submits=9 completed=8 last_ok=1234 hang_at=\"DK_BISECT hang op=1235 kind=draw vs=vp fs=uber\" "
                   "dk_err=\"deko3d: GPU fence wait timed out ('3000 ms')\" queue_error=0") == 1);
}

TEST(notes_before_the_end_line_and_retry_runs_again) {
    Sd sd;
    {
        Chain c(sd, kRoot, three());
        c.begin(true, Relaunch::Nro, 0);
        CHECK(c.end("hang", "watchdog", Snapshot{}, 9000, {"DK_BISECT hang op=7 kind=draw", "DK_BISECT prev op=6 kind=\"x\""}));
        CHECK(sd.count("DKB v=1 event=note run=1 idx=0 id=v0 text=\"DK_BISECT hang op=7 kind=draw\"") == 1);
        CHECK(sd.count("text=\"DK_BISECT prev op=6 kind='x'\"") == 1);
        CHECK(sd.log().rfind("event=end") > sd.log().rfind("event=note"));
    }
    {
        Chain c(sd, kRoot, three());
        CHECK(c.begin(true, Relaunch::Nro, 0) == Chain::Kind::Run && c.index() == 1);
        CHECK(c.retry("title restart", 500) && !c.retry("again", 600) && c.ended());
        CHECK(sd.count("id=v1 outcome=retry why=\"title restart\"") == 1);
    }
    Chain c(sd, kRoot, three());
    CHECK(c.begin(true, Relaunch::Nro, 0) == Chain::Kind::Run && c.index() == 1 && c.run() == 3);   // v1 again
}

TEST(hard_hang_moves_on_and_chain_ends) {
    Sd sd;
    for (int launch = 0; launch < 3; ++launch) {   // every launch dies without an end line (a hard hang, the watchdog lost too)
        Chain c(sd, kRoot, three());
        CHECK(c.begin(true, Relaunch::Nro, 0) == Chain::Kind::Run && c.index() == static_cast<std::size_t>(launch));
        CHECK(c.more() == (launch < 2));
    }
    // Each start reports the launch before it (dec28: died after the notice, no end line): crash-prev for v0 and v1 so far.
    CHECK(sd.count("event=start") == 3 && sd.count("event=end") == 2 && sd.count("outcome=crash-prev") == 2);
    CHECK(sd.count("DKB v=1 event=end run=1 idx=0 of=3 id=v0 outcome=crash-prev") == 1 &&
          sd.count("DKB v=1 event=end run=2 idx=1 of=3 id=v1 outcome=crash-prev") == 1);
    Chain d(sd, kRoot, three());
    CHECK(d.begin(true, Relaunch::Nro, 0) == Chain::Kind::Done && !d.active());
    CHECK(sd.count("DKB v=1 event=done run=4 of=3") == 1);
    Chain e(sd, kRoot, three());   // started again after the end: a normal start (the .done file keeps it from re-arming)
    CHECK(e.begin(true, Relaunch::Nro, 0) == Chain::Kind::Off && sd.count("event=done") == 1);
    sd.files.erase("/sd/app/dk-bisect-state.done.txt");   // deleted by hand: a new chain
    Chain f(sd, kRoot, three());
    CHECK(f.begin(true, Relaunch::Nro, 0) == Chain::Kind::Run && f.index() == 0);
}

TEST(state_file_only_chain_ends_into_a_normal_start) {
    Sd sd;
    sd.files["/sd/app/dk-bisect-state.txt"] = "ngb-dk-bisect 1\nnext=3\nrun=7\n";
    Chain c(sd, kRoot, three());
    CHECK(c.begin(true, Relaunch::Applet, 0) == Chain::Kind::Done);
    CHECK(!sd.files.count("/sd/app/dk-bisect-state.txt") && sd.files.count("/sd/app/dk-bisect-state.done.txt"));
    Chain d(sd, kRoot, three());
    CHECK(d.begin(false, Relaunch::Applet, 0) == Chain::Kind::Off && sd.count("event=done") == 1);
}

TEST(crash_markers_removed_at_each_start_and_at_done) {
    auto markers = [](Sd& sd) {
        for (const char* m : kCrashMarkers) sd.files[std::string(kRoot) + "/" + m] = "x";
    };
    auto none_left = [](Sd& sd) {
        for (const char* m : kCrashMarkers)
            if (sd.files.count(std::string(kRoot) + "/" + m)) return false;
        return true;
    };
    Sd sd;
    sd.files["/sd/app/settings.toml"] = "renderer = \"deko3d\"\n";
    markers(sd);
    Chain a(sd, kRoot, three());
    CHECK(a.begin(false, Relaunch::Nro, 0) == Chain::Kind::Off && !none_left(sd));   // off: nothing touched
    sd.files["/sd/app/dk-bisect-state.txt"] = "ngb-dk-bisect 1\nnext=2\nrun=2\n";
    Chain b(sd, kRoot, three());
    CHECK(b.begin(true, Relaunch::Nro, 0) == Chain::Kind::Run && none_left(sd));      // a variant start
    markers(sd);                                                                      // the last variant hung
    Chain c(sd, kRoot, three());
    CHECK(c.begin(true, Relaunch::Nro, 0) == Chain::Kind::Done && none_left(sd));     // the done start
    CHECK(sd.files["/sd/app/settings.toml"] == "renderer = \"deko3d\"\n");
}

TEST(failed_relaunch_turns_on_the_reopen_notice) {
    Sd sd;
    {
        Chain c(sd, kRoot, three());
        CHECK(c.begin(true, Relaunch::Applet, 0) == Chain::Kind::Run && !c.manual() && c.left_after() == 2);
        c.relaunch_failed();
        State st;
        CHECK(State::parse(sd.files["/sd/app/dk-bisect-state.txt"], &st) && st.manual && st.next == 1);   // still advanced
    }
    Chain d(sd, kRoot, three());
    CHECK(d.begin(true, Relaunch::Applet, 0) == Chain::Kind::Run && d.index() == 1 && d.manual() && d.left_after() == 1);
}

TEST(format_functions_for_the_in_process_run) {
    const Variant v{"b04-msaa1-scale1", {{"NGB_DK_MSAA1", "1"}, {"NGB_DK_SCALE1", "1"}}};
    CHECK(format_start(0, 4, 48, v, "inproc") ==
          "DKB v=1 event=start run=0 idx=4 of=48 id=b04-msaa1-scale1 relaunch=inproc env=\"NGB_DK_MSAA1=1;NGB_DK_SCALE1=1\"");
    Snapshot s;
    s.last_ok = 12;
    CHECK(format_end(0, 4, 48, v.id, "ok", "3 captures", 0, 900, 3, s) ==
          "DKB v=1 event=end run=0 idx=4 of=48 id=b04-msaa1-scale1 outcome=ok why=\"3 captures\" boot_ms=0 run_ms=900 frames=3 draws=0 "
          "submits=0 completed=0 last_ok=12 hang_at=\"\" dk_err=\"\" queue_error=0");
    CHECK(format_note(0, 4, v.id, "SURVIVE=yes") == "DKB v=1 event=note run=0 idx=4 id=b04-msaa1-scale1 text=\"SURVIVE=yes\"");
}

TEST(in_process_skips_variants_the_replay_never_touches) {
    const std::vector<Variant> l = {{"b00-msaa1", {{"NGB_DK_MSAA1", "1"}}},
                                    {"b01-split0", {{"NGB_RENDER_SPLIT", "0"}}},
                                    {"b02-msaa1+split", {{"NGB_RENDER_SPLIT", "0"}, {"NGB_DK_MSAA1", "1"}}},
                                    {"b03-readback", {{"NGB_DK_PRESENT", "readback"}, {"NGB_DK_NOFSR", "1"}}},
                                    {"b04-baseline", {}},
                                    {"b05-nodepth", {{"NGB_DK_NODEPTH", "1"}}}};
    const std::vector<std::string> s = inproc_skip(l);
    CHECK(s[0].empty() && s[1] == "not-in-replay" && s[2] == "same-as=b00-msaa1" && s[3] == "not-in-replay" && s[4].empty() &&
          s[5].empty());
    const std::vector<std::string> real = inproc_skip(variants());
    std::size_t run = 0;
    for (const std::string& r : real) run += r.empty() ? 1 : 0;
    CHECK(run >= 30 && run < real.size());   // the split / movie / present / overlay / FSR ones go
}

TEST(unwritable_state_is_an_error_not_a_silent_launch_1) {
    struct ReadOnly final : Io {
        bool exists(const std::string&) override { return false; }
        bool read(const std::string&, std::string*) override { return false; }
        bool write(const std::string&, const std::string&) override { return false; }
        bool append(const std::string&, const std::string&) override { return false; }
        void set_env(const std::string& n, const std::string&) override { set.push_back(n); }
        bool remove(const std::string&) override { return false; }
        std::vector<std::string> set;
    } ro;
    Chain c(ro, kRoot, three());
    CHECK(c.begin(true, Relaunch::None, 0) == Chain::Kind::Error && !c.active());
    CHECK(c.error_path() == "/sd/app/dk-bisect-state.txt" && ro.set.empty());   // no variant env set: nothing runs
}

TEST(empty_card_real_files) {   // StdioIo on a root whose parent does not exist: Error, then fine once the folder exists
    char tmpl[] = "/tmp/ngb-dkb-XXXXXX";
    const char* sd = mkdtemp(tmpl);
    CHECK(sd != nullptr);
    if (!sd) return;
    const std::string root = std::string(sd) + "/switch/ngb-switch";
    StdioIo io;
    Chain a(io, root, three());
    CHECK(a.begin(true, Relaunch::None, 0) == Chain::Kind::Error);
    mkdir((std::string(sd) + "/switch").c_str(), 0777);
    mkdir(root.c_str(), 0777);
    Chain b(io, root, three());
    CHECK(b.begin(true, Relaunch::None, 0) == Chain::Kind::Run && b.index() == 0);
    Chain c(io, root, three());
    CHECK(c.begin(true, Relaunch::None, 0) == Chain::Kind::Run && c.index() == 1);   // advanced: not launch 1 again
    for (const char* f : {"/dk-bisect-state.txt", "/dk-bisect.txt"}) std::remove((root + f).c_str());
    rmdir(root.c_str());
    rmdir((std::string(sd) + "/switch").c_str());
    rmdir(sd);
}

TEST(a_variant_that_ended_is_not_reported_again) {
    Sd sd;
    {
        Chain c(sd, kRoot, three());
        c.begin(true, Relaunch::None, 0);
        State st;
        CHECK(State::parse(sd.files["/sd/app/dk-bisect-state.txt"], &st) && st.in_progress == 0 && st.in_progress_run == 1);
        CHECK(c.end("ok", "ok", Snapshot{}, 100));
        CHECK(State::parse(sd.files["/sd/app/dk-bisect-state.txt"], &st) && st.in_progress == -1 && st.next == 1);
    }
    Chain d(sd, kRoot, three());
    CHECK(d.begin(true, Relaunch::None, 0) == Chain::Kind::Run && d.index() == 1 && sd.count("crash-prev") == 0);
    CHECK(d.retry("first boot", 10));   // retry: the same variant again, nothing left in progress
    Chain e(sd, kRoot, three());
    CHECK(e.begin(true, Relaunch::None, 0) == Chain::Kind::Run && e.index() == 1 && sd.count("crash-prev") == 0);
}

TEST(unreadable_state_restarts) {
    Sd sd;
    sd.files["/sd/app/dk-bisect-state.txt"] = "garbage";
    Chain c(sd, kRoot, three());
    CHECK(c.begin(true, Relaunch::None, 0) == Chain::Kind::Run && c.index() == 0);
    State st;
    CHECK(State::parse("ngb-dk-bisect 1\nnext=7\nrun=9\ndone=1\n", &st) && st.next == 7 && st.run == 9 && st.done_logged);
    CHECK(State::parse(st.serialize(), &st) && st.next == 7 && st.run == 9 && st.done_logged);
    CHECK(!State::parse("ngb-dk-bisect 2\nnext=1\n", &st));
}

TEST(variant_list) {
    const std::vector<Variant> v = variants();
    CHECK(v.size() >= 40);
    // Launches 1-5: bisect (names the op), E2, VP alone, FF alone, MSAA 1 + scale 1; the baseline last (re-confirm).
    CHECK(v[0].id == "b00-bisect" && v[1].id == "b01-e2" && v[1].env.size() == 4 && v[2].id == "b02-vp-cpu" &&
          v[3].id == "b03-ff-cpu" && v[4].id == "b04-msaa1-scale1");
    CHECK(v.back().id.find("-baseline") != std::string::npos && v.back().env.empty());
    std::set<std::string> ids;
    bool keys_ok = true;
    for (std::size_t i = 0; i < v.size(); ++i) {
        ids.insert(v[i].id);
        char want[8];
        std::snprintf(want, sizeof want, "b%02zu-", i);
        keys_ok = keys_ok && v[i].id.compare(0, 4, want) == 0;
        for (const auto& kv : v[i].env) keys_ok = keys_ok && kv.first.compare(0, 4, "NGB_") == 0 && !kv.second.empty();
    }
    CHECK(ids.size() == v.size() && keys_ok);   // unique ids, numbered in order, NGB_ keys only
}

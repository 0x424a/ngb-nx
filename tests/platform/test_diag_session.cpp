// SPDX-License-Identifier: GPL-3.0-or-later
// The run's log folder (diag_session.hpp), the event ring and its rate limit (diag_event.hpp) and the crash report
// (crash_file.hpp): rotation and size cap, overflow, repeats, suspend, redaction, and a real fault in a child process.
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <mutex>
#include <sstream>
#include <thread>

#include "check.hpp"
#include "crash_file.hpp"
#include "diag_event.hpp"
#include "diag_session.hpp"

using namespace ngb::platform;
namespace ev = ngb::evlog;

namespace {
struct Tmp {
    std::string d;
    Tmp() { char t[] = "/tmp/ngb-diagsession-XXXXXX"; d = mkdtemp(t); }
    ~Tmp() { std::system(("rm -rf " + d).c_str()); }
};
std::string slurp(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    std::stringstream s;
    s << f.rdbuf();
    return s.str();
}
std::size_t count(const std::string& s, const std::string& w) {
    std::size_t n = 0;
    for (std::size_t at = s.find(w); at != std::string::npos; at = s.find(w, at + w.size())) ++n;
    return n;
}
bool has(const std::string& s, const std::string& w) { return s.find(w) != std::string::npos; }
bool exists(const std::string& p) { struct stat sb; return ::stat(p.c_str(), &sb) == 0; }
}  // namespace

TEST(run_numbers_and_prune_plan) {
    CHECK(log_run_of("diag-007.txt") == 7);
    CHECK(log_run_of("events-012.old.txt") == 12);
    CHECK(log_run_of("crash-003.txt") == 3);
    CHECK(log_run_of("dkreplay.log") == -1);
    CHECK(log_run_of("diag-x.txt") == -1);
    CHECK(log_run_of("diag-001_copy.txt") == -1);
    std::vector<LogFile> f = {{"diag-001.txt", 10}, {"ui-001.txt", 10}, {"diag-002.txt", 10}, {"diag-003.txt", 500},
                              {"crash-003.txt", 10}, {"diag-004.txt", 10}, {"dkreplay.log", 9999}};
    CHECK(plan_log_prune(f, 5, 3, 1000) == (std::vector<std::string>{"diag-001.txt", "ui-001.txt", "diag-002.txt"}));
    CHECK(plan_log_prune(f, 5, 9, 400) ==   // over the cap: the oldest runs until the rest fits, other files never
          (std::vector<std::string>{"diag-001.txt", "ui-001.txt", "diag-002.txt", "diag-003.txt", "crash-003.txt"}));
    CHECK(plan_log_prune(f, 5, 9, 1000).empty());
}

TEST(folder_stays_within_the_cap_over_many_runs) {
    Tmp t;
    LogSessionOptions o;
    o.keep = 3;
    o.total_cap = 20000;
    o.events_max = o.boot_max = o.ui_max = 2000;
    for (int run = 1; run <= 8; ++run) {
        DiagLog diag(2000);
        LogSession s(diag, o);
        CHECK(!s.open(t.d).empty());
        CHECK(s.run() == run);
        s.set_header("RUN header");
        for (int i = 0; i < 300; ++i) {
            s.events.append("event line " + std::to_string(i));
            diag.append("diag line");
            s.boot.append("boot line");
            if (i % 10 == 0) s.flush_all();
        }
        s.flush_all();
        CHECK(slurp(s.dir() + "/events-00" + std::to_string(run) + ".txt").find("RUN header\n") == 0);   // after rotations too
        CHECK(slurp(s.dir() + "/events-00" + std::to_string(run) + ".old.txt").find("RUN header\n") == 0);
        CHECK(slurp(s.dir() + "/events-00" + std::to_string(run) + ".txt").size() <= 2100);
    }
    CHECK(!exists(t.d + "/logs/events-005.txt"));
    CHECK(exists(t.d + "/logs/events-006.txt"));
    std::uint64_t total = 0;
    for (const std::string& n : list_dir(t.d + "/logs")) total += slurp(t.d + "/logs/" + n).size();
    CHECK(total <= o.total_cap + 4 * 2 * 2100);   // the older runs within the cap, plus the newest one
    CHECK(has(slurp(t.d + "/boot.log"), "boot line"));   // the old path still has the runtime log
}

TEST(mirror_is_capped) {
    Tmp t;
    DiagLog l(10000);
    CHECK(l.open(t.d + "/boot-001.txt"));
    l.set_mirror(t.d + "/boot.log", 50);
    for (int i = 0; i < 20; ++i) l.append("0123456789"), l.flush();
    CHECK(slurp(t.d + "/boot-001.txt").size() == 220);
    CHECK(slurp(t.d + "/boot.log").size() < 120);
    CHECK(has(slurp(t.d + "/boot.log"), "size limit"));
}

TEST(off_records_nothing) {
    ev::reset_for_test();
    ev::note(ev::Area::Io, "x");
    ev::limited(ev::Area::Io, 1, "x");
    ev::Line l;
    CHECK(!ev::take(&l));
    CHECK(ev::state().head == 0);
}

TEST(rate_limit_counts) {
    Tmp t;
    ev::reset_for_test();
    ev::enable(true);
    DiagLog diag;
    LogSession s(diag);
    s.open(t.d);
    for (int i = 0; i < 2500; ++i) ev::limited(ev::Area::Call, 42, "bad target 0x%x", 0x42);
    ev::limited(ev::Area::Call, 43, "bad target 0x%x", 0x43);
    ev::limited(ev::Area::Io, 42, "same key, other area");
    s.drain();
    s.report_repeats();
    s.report_repeats();   // nothing new: no line
    s.flush_all();
    const std::string e = slurp(s.dir() + "/events-001.txt");
    CHECK(count(e, "CALL st=- rm=- bad target 0x42") == 6);   // 1, 2, 3, 10, 100, 1000
    CHECK(has(e, "bad target 0x42 n=1000\n"));
    CHECK(count(e, "bad target 0x43") == 1);
    CHECK(count(e, "other area") == 1);
    CHECK(count(e, "REPEATS") == 1);
    CHECK(has(e, "REPEATS n=2500 new=2500 of: bad target 0x42"));
}

TEST(rate_limit_table_full_is_counted) {
    ev::reset_for_test();
    ev::enable(true);
    for (std::uint64_t k = 1; k <= 2000; ++k) ev::limited(ev::Area::Io, k * 7919, "k%llu", (unsigned long long)k);
    CHECK(ev::state().limit_other > 0);
    CHECK(ev::state().limit_other < 2000);
}

TEST(overflow_drops_new_lines_and_says_so) {
    Tmp t;
    ev::reset_for_test();
    ev::enable(true);
    DiagLog diag;
    LogSession s(diag);
    s.open(t.d);
    for (std::uint32_t i = 0; i < ev::kSlots + 77; ++i) ev::note(ev::Area::Sys, "line %u", i);
    s.drain();
    ev::note(ev::Area::Sys, "after");
    s.drain();
    s.flush_all();
    const std::string e = slurp(s.dir() + "/events-001.txt");
    CHECK(has(e, "EVENTS_DROPPED n=77 total=77"));
    CHECK(has(e, " line 1023\n"));
    CHECK(!has(e, " line 1024\n"));
    CHECK(has(e, " after\n"));
}

TEST(many_threads_lose_nothing) {
    ev::reset_for_test();
    ev::enable(true);
    std::atomic<bool> stop{false};
    std::uint64_t got = 0;
    bool whole = true;
    std::thread reader([&] {
        ev::Line l;
        for (;;) {
            const bool last = stop.load();
            while (ev::take(&l)) {
                unsigned a = 0, b = 0;
                ++got;
                whole = whole && std::sscanf(l.text, "w%u %u", &a, &b) == 2 && a == b % 4;
            }
            if (last) break;
        }
    });
    std::vector<std::thread> w;
    for (unsigned k = 0; k < 4; ++k)
        w.emplace_back([k] { for (unsigned i = 0; i < 20000; ++i) ev::note(ev::Area::Sys, "w%u %u", k, i * 4 + k); });
    for (auto& x : w) x.join();
    stop = true;
    reader.join();
    CHECK(whole);
    CHECK(got + ev::state().dropped == 80000);
}

TEST(long_and_multiline_text_is_one_cut_line) {
    ev::reset_for_test();
    ev::enable(true);
    ev::set_where(0x18, 3);
    const std::string big(500, 'x');
    ev::note(ev::Area::Gfx, "a\nb%s", big.c_str());
    for (int i = 0; i < 3; ++i) ev::limited(ev::Area::Gfx, 9, "%s", big.c_str());
    ev::Line l;
    CHECK(ev::take(&l));
    CHECK(std::string(l.text).size() == ev::kTextBytes - 1);
    CHECK(std::string(l.text).compare(0, 3, "a b") == 0);
    CHECK(l.stage == 0x18 && l.room == 3);
    CHECK(ev::take(&l) && ev::take(&l) && ev::take(&l));
    CHECK(has(l.text, " n=3"));
}

TEST(flusher_writes_on_time_on_request_and_notes_a_suspend) {
    Tmp t;
    ev::reset_for_test();
    ev::enable(true);
    DiagLog diag;
    LogSession s(diag);
    s.open(t.d);
    LogFlusher f(s);
    static std::uint64_t now;
    now = 1000;
    std::uint64_t active = 0;
    LogFlusher::Hooks h;
    h.now_ms = [] { return now; };
    h.poll = [&](std::uint64_t a) { active = a; };
    f.configure(h, 3000);
    f.step();
    const std::string p = s.dir() + "/events-001.txt";
    ev::note(ev::Area::Sys, "one");
    for (int i = 0; i < 8; ++i) now += 250, f.step();
    CHECK(!has(slurp(p), "one"));   // still only in memory
    for (int i = 0; i < 4; ++i) now += 250, f.step();
    CHECK(has(slurp(p), "one"));
    ev::note(ev::Area::Sys, "two");
    f.request();
    now += 250;
    f.step();
    CHECK(has(slurp(p), "two"));
    CHECK(active == 3250);
    now += 600000;   // HOME menu for ten minutes
    f.step();
    CHECK(active == 3250);
    f.request();
    now += 250;
    f.step();
    CHECK(has(slurp(p), "RESUME after 600.0 s"));
    for (int i = 0; i < 300; ++i) now += 250, f.step();
    CHECK(has(slurp(p), "LOG_IO flushes="));
}

TEST(starved_log_thread_is_not_a_suspend) {
    Tmp t;
    ev::reset_for_test();
    ev::enable(true);
    DiagLog diag;
    LogSession s(diag);
    s.open(t.d);
    LogFlusher f(s);
    static std::uint64_t now, ran;
    now = 1000, ran = 0;
    std::uint64_t active = 0;
    LogFlusher::Hooks h;
    h.now_ms = [] { return now; };
    h.ran_ms = [] { return ran; };
    h.poll = [&](std::uint64_t a) { active = a; };
    f.configure(h, 3000);
    f.step();
    now += 20000, ran += 20000;   // the guest kept its core busy, this thread did not run
    f.step();
    CHECK(active == 20000);       // the watchdog sees the whole time
    now += 600000, ran += 500;    // ten minutes in HOME, then half a second of frames before this thread's turn
    f.step();
    CHECK(active == 20000);
    f.request();
    now += 250, ran += 250;
    f.step();
    const std::string e = slurp(s.dir() + "/events-001.txt");
    CHECK(count(e, "LOG_STARVED 20.0 s") == 1 && count(e, "RESUME after 600.0 s") == 1);
}

// The writer is taken off its core while it holds the buffer: a waiter must sleep (on the console that also lends the writer
// its priority), not spin. Spinning shows as CPU time of the waiting thread.
TEST(a_waiter_sleeps_while_the_holder_is_descheduled) {
    Tmp t;
    DiagLog l;
    CHECK(l.open(t.d + "/diag-001.txt"));
    l.append("before");
    std::atomic<bool> done{false};
    double cpu_ms = -1, wall_ms = -1;
    l.buffer_mutex_for_test().lock();
    std::thread waiter([&] {
        timespec a{}, b{};
        const auto w0 = std::chrono::steady_clock::now();
        clock_gettime(CLOCK_THREAD_CPUTIME_ID, &a);
        l.append("waited");
        clock_gettime(CLOCK_THREAD_CPUTIME_ID, &b);
        cpu_ms = (b.tv_sec - a.tv_sec) * 1e3 + (b.tv_nsec - a.tv_nsec) / 1e6;
        wall_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - w0).count();
        done = true;
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(400));
    CHECK(!done.load());
    std::thread fault([&] { l.crash("CRASH while the buffer is held"); });   // must not wait
    fault.join();
    CHECK(has(slurp(t.d + "/diag-001.txt"), "CRASH while the buffer is held\n"));
    l.buffer_mutex_for_test().unlock();
    waiter.join();
    CHECK(wall_ms >= 300 && cpu_ms < 50);
    CHECK(l.flush());
    CHECK(has(slurp(t.d + "/diag-001.txt"), "before\nwaited\n"));
}

TEST(a_failed_write_is_kept_in_order) {
    Tmp t;
    DiagLog l(4000);
    CHECK(::mkdir((t.d + "/x").c_str(), 0777) == 0 && l.open(t.d + "/x/d.txt"));
    std::system(("rm -rf " + t.d + "/x").c_str());
    l.append("one");
    CHECK(!l.flush());
    l.append("two");
    CHECK(!l.flush());
    CHECK(::mkdir((t.d + "/x").c_str(), 0777) == 0);
    l.append("three");
    CHECK(l.flush());
    CHECK(slurp(t.d + "/x/d.txt") == "one\ntwo\nthree\n");
}

TEST(flusher_thread_drains_at_stop) {
    Tmp t;
    ev::reset_for_test();
    ev::enable(true);
    DiagLog diag;
    LogSession s(diag);
    s.open(t.d);
    set_boot_log_target(&s.boot);
    {
        LogFlusher f(s);
        f.start({}, 5, 1000000);
        CHECK(boot_log_append("runtime line"));
        ev::note(ev::Area::Sys, "last words");
        set_boot_log_target(nullptr);
        f.stop();
    }
    CHECK(!boot_log_append("nobody"));
    CHECK(has(slurp(s.dir() + "/events-001.txt"), "last words"));
    CHECK(has(slurp(s.dir() + "/boot-001.txt"), "runtime line"));
}

TEST(settings_header_hides_private_values) {
    const std::string s = redacted_settings("version = 19\n# comment\n[general]\nlanguage = \"auto\"\nUserName = \"Somebody\"\n\n"
                                            "[remote]\ntoken = \"abc\"\nport = 5\nnote = \"0123456789abcdef0123456789abcdef\"\n");
    CHECK(has(s, "SETTINGS [] version=19\n"));
    CHECK(has(s, "SETTINGS [general] language=\"auto\" UserName=(hidden)\n"));
    CHECK(has(s, "SETTINGS [remote] token=(hidden) port=5 note=(hidden)\n"));
    CHECK(!has(s, "Somebody") && !has(s, "abc") && !has(s, "0123456789abcdef"));
}

namespace {
std::mutex g_held;   // stands for any lock another thread holds when the process faults
void on_fault(int sig, siginfo_t* si, void*) {
    const std::uint64_t regs[33] = {0x1111, 0x2222};
    CrashInfo c;
    c.reason = sig == SIGSEGV ? "data abort" : "abort";
    c.thread = "guest";
    c.regs = regs;
    c.nregs = 33;
    c.fault_addr = reinterpret_cast<std::uint64_t>(si->si_addr);
    c.module = 0x400000;
    c.module_size = 0x10000;
    c.pc = 0x401234;
    c.lr = 0x500000;
    static std::uint64_t frame[4];
    frame[0] = reinterpret_cast<std::uint64_t>(&frame[2]);
    frame[1] = 0x402222;
    frame[3] = 0x403333;
    c.fp = reinterpret_cast<std::uint64_t>(frame);
    c.readable = [](std::uint64_t) { return true; };
    crash_file_write(c);
    _exit(crash_file_write(c) ? 9 : 7);   // the second report of a process is refused
}
}  // namespace

TEST(fault_writes_the_report_without_heap_or_locks) {
    Tmp t;
    const std::string path = t.d + "/crash-001.txt";
    const pid_t pid = fork();
    if (pid == 0) {
        ev::reset_for_test();
        ev::enable(true);
        ev::set_where(0x2a, 7);
        crash_context_set_build("ngb-switch test");
        crash_context().guest_base = 0;
        crash_context().guest_size = 0;
        crash_file_arm(path.c_str());
        for (int i = 0; i < 2000; ++i) {
            ev::note(ev::Area::Io, "event %d", i);
            ev::Line l;
            if (i < 1990) ev::take(&l);   // drained records stay readable for the report
        }
        std::uint64_t pos = 0;
        ev::claim(&pos);   // a record another thread never finished
        ev::note(ev::Area::Io, "newest");
        struct sigaction sa = {};
        sa.sa_sigaction = on_fault;
        sa.sa_flags = SA_SIGINFO;
        sigaction(SIGSEGV, &sa, nullptr);
        sigaction(SIGBUS, &sa, nullptr);
        g_held.lock();
        raise(SIGSEGV);
        _exit(1);
    }
    int st = 0;
    CHECK(waitpid(pid, &st, 0) == pid);
    CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 7);
    const std::string r = slurp(path);
    CHECK(r.find("CRASH data abort\nBUILD ngb-switch test\n") == 0);
    CHECK(has(r, " stage=0x2a room=0x7 thread=guest module=0x400000\n"));
    CHECK(has(r, "x0=0x0000000000001111 x1=0x0000000000002222 "));
    CHECK(has(r, "#0 0x401234 (module+0x1234)\n#1 0x500000\n#2 0x402222 (module+0x2222)\n#3 0x403333 (module+0x3333)\n"));
    CHECK(has(r, " event 1999\n"));
    CHECK(has(r, " newest\n"));
    CHECK(!has(r, " event 1500\n"));   // only the newest records
    CHECK(has(r, "\nEND\n"));
}


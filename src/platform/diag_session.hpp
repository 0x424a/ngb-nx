// SPDX-License-Identifier: GPL-3.0-or-later
// One folder per console, one number per run (docs/architecture/DIAG_LOGS.md). <root>/logs/ holds, for run NNN:
//   diag-NNN.txt    the periodic counter blocks and frame lines (diag_log.hpp)
//   events-NNN.txt  the event ring: first occurrences, changes, incidents (diag_event.hpp)
//   boot-NNN.txt    the runtime log; also kept as <root>/boot.log for older readers
//   ui-NNN.txt      the milestones and boot stages; boot_progress.cpp keeps writing <root>/boot-ui.log
//   crash-NNN.txt   only after a crash (crash_file.hpp)
// Each has one ".old.txt" of the same size limit. Older runs are deleted beyond `keep` runs or `total_cap` bytes.
// LogFlusher is the one thread that writes them: every other thread only appends to memory.
#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "diag_log.hpp"

namespace ngb::platform {

struct LogFile {
    std::string name;
    std::uint64_t bytes = 0;
};
// The run number of a file this module owns ("diag|events|boot|ui|crash-NNN[.old].txt"), or -1.
int log_run_of(const std::string& name);
// Files to delete: runs at or below next - keep, then the oldest runs while the rest is over `cap` bytes.
std::vector<std::string> plan_log_prune(const std::vector<LogFile>& files, int next, int keep, std::uint64_t cap);

// Our settings as header text: one "SETTINGS [section] key=value ..." line per section. A key that could name a person,
// a place on a network or a secret is written as "(hidden)", and so is any value with 32 or more hex digits in a row.
std::string redacted_settings(const std::string& toml);

struct LogSessionOptions {
    int keep = 6;
    std::uint64_t total_cap = 24u << 20;
    std::size_t events_max = 1u << 20, boot_max = 384u << 10, ui_max = 256u << 10;
};

class LogSession {
public:
    using Options = LogSessionOptions;
    explicit LogSession(DiagLog& diag, Options o = Options())
        : events(o.events_max), boot(o.boot_max), ui(o.ui_max), diag_(diag), opt_(o) {}
    // Creates <root>/logs, prunes, opens the four files. Returns the run's diag file name ("" when the folder is not usable).
    std::string open(const std::string& root);
    const std::string& dir() const { return dir_; }
    int run() const { return run_; }
    std::string crash_path() const;
    // Repeated at the top of every file of the run, also after a rotation: a file alone says what it belongs to.
    void set_header(const std::string& text);
    // Ring -> events file buffer; also the dropped count. Flusher thread (or after it stopped).
    void drain();
    // REPEATS lines: limited() counts that moved since the last call.
    void report_repeats();
    bool flush_all();

    DiagLog events, boot, ui;
private:
    DiagLog& diag_;
    Options opt_;
    std::string dir_;
    int run_ = 0;
    std::uint64_t dropped_seen_ = 0, other_seen_ = 0;
};

// The thread. poll() runs every poll_ms with the time the process was really running: a gap between two polls longer
// than kSuspendGapMs is a suspend (HOME menu, sleep), not counted and logged as RESUME, unless the process ran meanwhile
// (ran_ms): then this thread was starved, by a guest in an endless loop for example. That time counts, so the watchdog fires.
class LogFlusher {
public:
    static constexpr std::uint64_t kSuspendGapMs = 3000;
    struct Hooks {
        std::function<void()> on_start;                       // thread priority and core
        std::function<void(std::uint64_t active_ms)> poll;    // may append to the session's files
        std::function<std::uint64_t()> now_ms;                // tests; default: steady clock
        std::function<std::uint64_t()> ran_ms;                // grows about as fast as time while the process runs, never in a suspend
    };
    explicit LogFlusher(LogSession& s) : s_(s) {}
    ~LogFlusher() { stop(); }
    void start(Hooks h, unsigned poll_ms = 250, unsigned flush_ms = 3000);
    void stop();                                              // drains and writes everything
    bool running() const { return running_.load(std::memory_order_acquire); }
    // Write at the next poll instead of at the next period. Any thread, no wait.
    void request() { want_.store(true, std::memory_order_release); }
    void step();                                              // one poll (the thread's body; tests call it directly)
    void configure(Hooks h, unsigned flush_ms) { h_ = std::move(h); flush_ms_ = flush_ms; }

    struct Stats { std::uint64_t flushes = 0, failed = 0, total_us = 0, max_us = 0; };
    const Stats& stats() const { return st_; }
private:
    void write();
    LogSession& s_;
    Hooks h_;
    unsigned poll_ms_ = 250, flush_ms_ = 3000;
    std::atomic<bool> want_{false}, running_{false};
    std::uint64_t last_ran_ = 0;
    std::uint64_t last_ms_ = 0, active_ms_ = 0, flushed_at_ = 0, report_at_ = 60000;
    Stats st_;
    std::thread th_;
    std::mutex mu_;
    std::condition_variable cv_;
    bool quit_ = false;
};

// The runtime log's target: set while a LogFlusher serves the session. Null: the caller writes its file itself.
void set_boot_log_target(DiagLog* log);
bool boot_log_append(const std::string& line);   // false: no target

}  // namespace ngb::platform

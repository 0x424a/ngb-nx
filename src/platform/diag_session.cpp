// SPDX-License-Identifier: GPL-3.0-or-later
#include "diag_session.hpp"

#include <sys/stat.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <map>

#include "diag_event.hpp"
#include "log_bundle.hpp"   // redact_log_text

namespace ngb::platform {

namespace {
std::string run_name(const char* kind, int n) {
    char b[48];
    std::snprintf(b, sizeof b, "%s-%03d.txt", kind, n);
    return b;
}
std::atomic<DiagLog*> g_boot_target{nullptr};
}  // namespace

int log_run_of(const std::string& name) {
    for (const char* k : {"diag-", "events-", "boot-", "ui-", "crash-"}) {
        const std::size_t n = std::string(k).size();
        if (name.compare(0, n, k) != 0) continue;
        std::size_t e = n;
        while (e < name.size() && name[e] >= '0' && name[e] <= '9') ++e;
        if (e == n || e - n > 6) return -1;
        const std::string rest = name.substr(e);
        return rest == ".txt" || rest == ".old.txt" ? std::atoi(name.substr(n, e - n).c_str()) : -1;
    }
    return -1;
}

std::vector<std::string> plan_log_prune(const std::vector<LogFile>& files, int next, int keep, std::uint64_t cap) {
    std::vector<std::string> out;
    std::map<int, std::uint64_t> runs;
    std::uint64_t total = 0;
    for (const LogFile& f : files)
        if (const int r = log_run_of(f.name); r >= 0) runs[r] += f.bytes, total += f.bytes;
    for (const auto& [run, bytes] : runs) {   // oldest first
        if (run > next - keep && total <= cap) break;
        for (const LogFile& f : files)
            if (log_run_of(f.name) == run) out.push_back(f.name);
        total -= bytes;
    }
    return out;
}

std::string redacted_settings(const std::string& toml) {
    std::string out, line, section;
    auto end = [&] {
        if (!line.empty()) out += "SETTINGS [" + section + "]" + line + "\n";
        line.clear();
    };
    std::size_t at = 0;
    while (at < toml.size()) {
        std::size_t nl = toml.find('\n', at);
        if (nl == std::string::npos) nl = toml.size();
        std::string l = toml.substr(at, nl - at);
        at = nl + 1;
        const std::size_t a = l.find_first_not_of(" \t\r");
        if (a == std::string::npos || l[a] == '#') continue;
        if (l[a] == '[') {
            end();
            section = l.substr(a + 1, l.find(']', a) - a - 1);
            continue;
        }
        const std::size_t eq = l.find('=', a);
        if (eq == std::string::npos) continue;
        const std::string key = l.substr(a, l.find_last_not_of(" \t", eq - 1) + 1 - a);
        std::size_t v = l.find_first_not_of(" \t", eq + 1);
        std::string val = v == std::string::npos ? std::string() : l.substr(v, l.find_last_not_of(" \t\r") + 1 - v);
        std::string low = key;
        for (char& c : low) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
        for (const char* bad : {"name", "user", "account", "serial", "token", "pass", "secret", "key", "host", "addr", "mail", "path", "pin"})
            if (low.find(bad) != std::string::npos) { val = "(hidden)"; break; }
        const std::string red = redact_log_text(val);
        line += " " + key + "=" + (red == val ? val : "(hidden)");
    }
    end();
    return out;
}

std::string LogSession::open(const std::string& root) {
    dir_ = root + "/logs";
    ::mkdir(dir_.c_str(), 0777);
    std::vector<LogFile> files;
    int top = 0;
    for (const std::string& n : list_dir(dir_)) {
        struct stat sb;
        files.push_back({n, ::stat((dir_ + "/" + n).c_str(), &sb) == 0 ? static_cast<std::uint64_t>(sb.st_size) : 0});
        top = std::max(top, log_run_of(n));
    }
    run_ = top + 1;
    for (const std::string& f : plan_log_prune(files, run_, opt_.keep, opt_.total_cap)) std::remove((dir_ + "/" + f).c_str());
    const std::string name = run_name("diag", run_);
    if (!diag_.open(dir_ + "/" + name)) return std::string();
    events.open(dir_ + "/" + run_name("events", run_));
    boot.open(dir_ + "/" + run_name("boot", run_));
    boot.set_mirror(root + "/boot.log", 1u << 20);
    ui.open(dir_ + "/" + run_name("ui", run_));
    return name;
}

std::string LogSession::crash_path() const { return dir_ + "/" + run_name("crash", run_); }

void LogSession::set_header(const std::string& text) {
    for (DiagLog* l : {&diag_, &events, &boot, &ui}) l->set_header(text);
}

void LogSession::drain() {
    evlog::Line l;
    // At most one ring per call: a producer that never stops cannot hold this thread here.
    for (std::uint32_t n = 0; n < evlog::kSlots && evlog::take(&l); ++n) {
        char b[evlog::kTextBytes + 64], st[16] = "-", rm[16] = "-";
        if (l.stage >= 0) std::snprintf(st, sizeof st, "0x%x", static_cast<unsigned>(l.stage));
        if (l.room >= 0) std::snprintf(rm, sizeof rm, "0x%x", static_cast<unsigned>(l.room));
        std::snprintf(b, sizeof b, "t=%u.%03u %s st=%s rm=%s %s", l.t_ms / 1000, l.t_ms % 1000, evlog::area_name(l.area), st, rm, l.text);
        events.append(b);
    }
    const std::uint64_t d = evlog::state().dropped.load(std::memory_order_relaxed);
    if (d != dropped_seen_) {
        events.append("EVENTS_DROPPED n=" + std::to_string(d - dropped_seen_) + " total=" + std::to_string(d) + " (the ring was full)");
        dropped_seen_ = d;
    }
}

void LogSession::report_repeats() {
    for (evlog::Limit& l : evlog::state().limit) {
        const std::uint64_t n = l.count.load(std::memory_order_relaxed), r = l.reported.load(std::memory_order_relaxed);
        if (n == r || !l.named.load(std::memory_order_acquire)) continue;
        if (n > 3) events.append("REPEATS n=" + std::to_string(n) + " new=" + std::to_string(n - r) + " of: " + l.text);
        l.reported.store(n, std::memory_order_relaxed);
    }
    const std::uint64_t o = evlog::state().limit_other.load(std::memory_order_relaxed);
    if (o != other_seen_) events.append("REPEATS n=" + std::to_string(o) + " of: (kinds beyond the table)");
    other_seen_ = o;
}

bool LogSession::flush_all() {
    bool ok = true;
    for (DiagLog* l : {&events, &diag_, &boot, &ui}) ok = l->flush() && ok;   // the small, most useful one first
    return ok;
}

void LogFlusher::start(Hooks h, unsigned poll_ms, unsigned flush_ms) {
    if (running()) return;
    configure(std::move(h), flush_ms);
    poll_ms_ = poll_ms;
    quit_ = false;
    running_.store(true, std::memory_order_release);
    th_ = std::thread([this] {
        if (h_.on_start) h_.on_start();
        std::unique_lock<std::mutex> l(mu_);
        while (!quit_) {
            cv_.wait_for(l, std::chrono::milliseconds(poll_ms_));
            if (quit_) break;
            l.unlock();
            step();
            l.lock();
        }
    });
}

void LogFlusher::stop() {
    if (!running()) return;
    {
        std::lock_guard<std::mutex> g(mu_);
        quit_ = true;
    }
    cv_.notify_all();
    if (th_.joinable()) th_.join();
    running_.store(false, std::memory_order_release);
    s_.drain();
    s_.report_repeats();
    write();
}

void LogFlusher::write() {
    const std::int64_t t0 = evlog::clock_ns();
    if (!s_.flush_all()) ++st_.failed;
    const auto us = static_cast<std::uint64_t>((evlog::clock_ns() - t0) / 1000);
    ++st_.flushes;
    st_.total_us += us;
    st_.max_us = std::max(st_.max_us, us);
}

void LogFlusher::step() {
    const std::uint64_t now = h_.now_ms ? h_.now_ms() : static_cast<std::uint64_t>(evlog::clock_ns() / 1000000);
    const std::uint64_t dt = last_ms_ && now > last_ms_ ? now - last_ms_ : 0;
    last_ms_ = now;
    const std::uint64_t ran = h_.ran_ms ? h_.ran_ms() : 0, d_ran = ran > last_ran_ ? ran - last_ran_ : 0;
    last_ran_ = ran;
    if (dt <= kSuspendGapMs) active_ms_ += dt;
    else if (d_ran >= dt / 4) {   // a quarter: a few frames right after a resume do not make a suspend look like running
        active_ms_ += dt;
        evlog::note(evlog::Area::Sys, "LOG_STARVED %.1f s: the process ran, the log thread did not", dt / 1e3);
    } else evlog::note(evlog::Area::Sys, "RESUME after %.1f s without running (HOME menu or sleep)", dt / 1e3);
    if (h_.poll) h_.poll(active_ms_);
    s_.drain();
    const bool want = want_.exchange(false, std::memory_order_acq_rel);
    if (active_ms_ >= report_at_) {
        report_at_ = active_ms_ + 60000;
        s_.report_repeats();
        char b[160];
        std::snprintf(b, sizeof b, "LOG_IO flushes=%llu failed=%llu avg_ms=%.1f max_ms=%.1f", (unsigned long long)st_.flushes,
                      (unsigned long long)st_.failed, st_.flushes ? st_.total_us / 1e3 / static_cast<double>(st_.flushes) : 0.0, st_.max_us / 1e3);
        s_.events.append(b);
    }
    if (want || active_ms_ - flushed_at_ >= flush_ms_) {
        flushed_at_ = active_ms_;
        write();
    }
}

void set_boot_log_target(DiagLog* log) { g_boot_target.store(log, std::memory_order_release); }
bool boot_log_append(const std::string& line) {
    DiagLog* l = g_boot_target.load(std::memory_order_acquire);
    if (!l) return false;
    l->append(line);
    return true;
}

}  // namespace ngb::platform

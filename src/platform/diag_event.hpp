// SPDX-License-Identifier: GPL-3.0-or-later
// Event log front end (docs/architecture/DIAG_LOGS.md): any thread records one short line in a fixed ring, without a lock,
// a system call or an allocation of its own. The flusher (diag_session.hpp) writes the ring to logs/events-NNN.txt from
// a lowest-priority thread, and the crash writer (crash_file.hpp) reads the newest records straight out of it.
//   note(area, fmt, ...)               one record
//   limited(area, key, fmt, ...)       the same, for things that can repeat: occurrence 1, 2, 3, then 10, 100, 1000, ...
//                                      with " n=<count>"; the counts in between reach the file in the REPEATS lines.
// A full ring drops the new record and counts it (the flusher reports the count). Off = one relaxed load per call.
// Logging only observes: nothing here is read back by the game or by any timing decision. Our own text and counters only:
// no game data, no names, no keys. Header-only (inline state) so every module can use it without a link change.
#pragma once
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace ngb::evlog {

enum class Area : std::uint8_t { Sys, Audio, Io, Mem, Load, Gfx, Present, Call, Kernel, Crash };
inline const char* area_name(Area a) {
    static const char* const k[] = {"SYS", "AUDIO", "IO", "MEM", "LOAD", "GFX", "PRESENT", "CALL", "KERNEL", "CRASH"};
    return k[static_cast<int>(a)];
}

constexpr std::uint32_t kSlots = 1024;      // power of two
constexpr std::size_t kTextBytes = 232;     // longer lines are cut
constexpr std::uint32_t kLimitSlots = 256;  // distinct repeating things; more of them share one "other" count

struct Record {
    std::atomic<std::uint64_t> seq{0};      // (bounded queue sequence) - slot index, so zero-filled memory is valid
    std::uint32_t t_ms = 0;
    std::int32_t stage = -1, room = -1;     // where the game was, as last seen by the load watch (-1 = unknown)
    Area area = Area::Sys;
    char text[kTextBytes] = {};
};
struct Limit {
    std::atomic<std::uint64_t> key{0}, count{0}, reported{0};
    char text[72] = {};                     // the start of the first occurrence, for REPEATS
    std::atomic<bool> named{false};
};
struct State {
    std::atomic<bool> on{false};
    std::atomic<std::uint64_t> head{0}, dropped{0}, limit_other{0};
    std::uint64_t tail = 0;                 // consumer only
    std::atomic<std::int64_t> t0_ns{0};
    std::atomic<std::int32_t> stage{-1}, room{-1};
    Record slot[kSlots];
    Limit limit[kLimitSlots];
};
inline State g_state;
inline State& state() { return g_state; }

inline std::int64_t clock_ns() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
inline bool on() { return g_state.on.load(std::memory_order_relaxed); }
inline std::uint32_t now_ms() {
    return static_cast<std::uint32_t>((clock_ns() - g_state.t0_ns.load(std::memory_order_relaxed)) / 1000000);
}
inline void enable(bool v) {
    std::int64_t none = 0;
    if (v) g_state.t0_ns.compare_exchange_strong(none, clock_ns());
    g_state.on.store(v, std::memory_order_release);
}
inline void set_where(int stage, int room) {
    g_state.stage.store(stage, std::memory_order_relaxed);
    g_state.room.store(room, std::memory_order_relaxed);
}

// Claims a slot (nullptr: full, counted). commit() publishes it.
inline Record* claim(std::uint64_t* pos_out) {
    State& s = g_state;
    std::uint64_t pos = s.head.load(std::memory_order_relaxed);
    for (;;) {
        const std::uint64_t i = pos & (kSlots - 1);
        const std::int64_t d = static_cast<std::int64_t>(s.slot[i].seq.load(std::memory_order_acquire) + i - pos);
        if (d == 0) {
            if (s.head.compare_exchange_weak(pos, pos + 1, std::memory_order_relaxed)) {
                *pos_out = pos;
                return &s.slot[i];
            }
        } else if (d < 0) {
            s.dropped.fetch_add(1, std::memory_order_relaxed);
            return nullptr;
        } else {
            pos = s.head.load(std::memory_order_relaxed);
        }
    }
}
inline void commit(Record* r, std::uint64_t pos) {
    r->seq.store(pos + 1 - (pos & (kSlots - 1)), std::memory_order_release);
}

inline void vnote(Area a, std::uint64_t n, const char* fmt, std::va_list ap) {
    std::uint64_t pos = 0;
    Record* r = claim(&pos);
    if (!r) return;
    r->t_ms = now_ms();
    r->stage = g_state.stage.load(std::memory_order_relaxed);
    r->room = g_state.room.load(std::memory_order_relaxed);
    r->area = a;
    int w = std::vsnprintf(r->text, sizeof r->text, fmt, ap);
    if (w < 0) r->text[0] = 0, w = 0;
    if (n > 1) {   // the count stays visible on a cut line
        std::size_t at = static_cast<std::size_t>(w) < sizeof r->text - 1 ? static_cast<std::size_t>(w) : sizeof r->text - 1;
        if (at > sizeof r->text - 26) at = sizeof r->text - 26;
        std::snprintf(r->text + at, sizeof r->text - at, " n=%llu", static_cast<unsigned long long>(n));
    }
    for (char* c = r->text; *c; ++c)
        if (static_cast<unsigned char>(*c) < 0x20) *c = ' ';   // one record = one line
    commit(r, pos);
}

__attribute__((format(printf, 2, 3))) inline void note(Area a, const char* fmt, ...) {
    if (!on()) return;
    std::va_list ap;
    va_start(ap, fmt);
    vnote(a, 1, fmt, ap);
    va_end(ap);
}

constexpr bool milestone_count(std::uint64_t n) {
    if (n <= 3) return true;
    while (n % 10 == 0) n /= 10;
    return n == 1;
}
inline std::uint64_t key_of(const char* s, std::uint64_t h = 1469598103934665603ull) {
    for (; *s; ++s) h = (h ^ static_cast<unsigned char>(*s)) * 1099511628211ull;
    return h;
}

// The occurrence number of (area, key): 0 when the table is full (counted together as "other").
inline std::uint64_t count_limited(Area a, std::uint64_t key, Limit** out) {
    std::uint64_t k = (key ^ (static_cast<std::uint64_t>(a) + 1) * 0x9E3779B97F4A7C15ull) * 0xBF58476D1CE4E5B9ull;
    k ^= k >> 29;
    if (!k) k = 1;
    for (std::uint32_t n = 0, i = static_cast<std::uint32_t>(k % kLimitSlots); n < 32; ++n, i = (i + 1) % kLimitSlots) {
        Limit& l = g_state.limit[i];
        std::uint64_t cur = l.key.load(std::memory_order_acquire);
        if (!cur && l.key.compare_exchange_strong(cur, k, std::memory_order_acq_rel)) cur = k;
        if (cur != k) continue;
        *out = &l;
        return l.count.fetch_add(1, std::memory_order_relaxed) + 1;
    }
    g_state.limit_other.fetch_add(1, std::memory_order_relaxed);
    return 0;
}

__attribute__((format(printf, 3, 4))) inline void limited(Area a, std::uint64_t key, const char* fmt, ...) {
    if (!on()) return;
    Limit* l = nullptr;
    const std::uint64_t n = count_limited(a, key, &l);
    if (!n || !milestone_count(n)) return;
    std::va_list ap;
    if (n == 1) {
        va_start(ap, fmt);
        std::vsnprintf(l->text, sizeof l->text, fmt, ap);
        va_end(ap);
        for (char* c = l->text; *c; ++c)
            if (static_cast<unsigned char>(*c) < 0x20) *c = ' ';
        l->named.store(true, std::memory_order_release);
    }
    va_start(ap, fmt);
    vnote(a, n, fmt, ap);
    va_end(ap);
}

// Consumer (one thread): the oldest unread record, copied out. False when there is none or it is still being written.
struct Line { std::uint32_t t_ms; std::int32_t stage, room; Area area; char text[kTextBytes]; };
inline bool take(Line* out) {
    State& s = g_state;
    const std::uint64_t i = s.tail & (kSlots - 1);
    Record& r = s.slot[i];
    if (r.seq.load(std::memory_order_acquire) + i != s.tail + 1) return false;
    *out = Line{r.t_ms, r.stage, r.room, r.area, {}};
    std::memcpy(out->text, r.text, sizeof r.text);
    r.seq.store(s.tail + kSlots - i, std::memory_order_release);   // free; the text stays for the crash writer
    ++s.tail;
    return true;
}
// Record number `pos` when it is complete and not yet overwritten (crash writer; no lock, never waits).
inline const Record* peek(std::uint64_t pos) {
    const std::uint64_t i = pos & (kSlots - 1);
    const std::uint64_t q = g_state.slot[i].seq.load(std::memory_order_acquire) + i;
    return q == pos + 1 || q == pos + kSlots ? &g_state.slot[i] : nullptr;
}

// Tests only: empty ring, no counts.
inline void reset_for_test() {
    State& s = g_state;
    s.on = false;
    s.head = s.dropped = s.limit_other = 0;
    s.tail = 0;
    s.t0_ns = 0;
    set_where(-1, -1);
    for (Record& r : s.slot) r.seq = 0, r.text[0] = 0;
    for (Limit& l : s.limit) l.key = l.count = l.reported = 0, l.named = false, l.text[0] = 0;
}

}  // namespace ngb::evlog

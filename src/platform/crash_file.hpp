// SPDX-License-Identifier: GPL-3.0-or-later
// The crash report file logs/crash-NNN.txt: written from the CPU exception handler or from SIGABRT, when the heap may be
// broken and any lock may be held by a stopped or the faulting thread. So: one static buffer, our own number formatting
// (snprintf may allocate in newlib), no lock, and a raw write (POSIX open/write, or the file system service on the
// console through the writer hook). The file exists only after a crash. Only the first crash of a process is written.
// Contents: the reason, registers, call chain as module offsets (for addr2line), where the game was, and the newest
// records of the event ring (diag_event.hpp). No memory contents.
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

#if !defined(__SWITCH__)
#include <fcntl.h>
#include <unistd.h>
#endif

#include "crash_context.hpp"
#include "diag_event.hpp"

namespace ngb::platform {

constexpr std::size_t kCrashBytes = 40 * 1024;
constexpr unsigned kCrashEvents = 128;

struct CrashFile {
    char path[256] = {};
    // Writes the whole text to `path` and makes it durable. Must not allocate or wait for a lock the process may hold.
    bool (*write)(const char* path, const char* data, std::size_t n) = nullptr;
    std::atomic<bool> used{false};
    std::size_t len = 0;
    char buf[kCrashBytes] = {};
};
inline CrashFile g_crash_file;

#if !defined(__SWITCH__)
inline bool crash_write_posix(const char* path, const char* data, std::size_t n) {
    const int fd = ::open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return false;
    std::size_t at = 0;
    while (at < n) {
        const auto w = ::write(fd, data + at, n - at);
        if (w <= 0) break;
        at += static_cast<std::size_t>(w);
    }
    ::fsync(fd);
    ::close(fd);
    return at == n;
}
#endif

inline void crash_file_arm(const char* path, bool (*write)(const char*, const char*, std::size_t) = nullptr) {
    CrashFile& c = g_crash_file;
    const std::size_t n = std::strlen(path);
    if (n >= sizeof c.path) return;
    std::memcpy(c.path, path, n + 1);
#if !defined(__SWITCH__)
    if (!write) write = &crash_write_posix;
#endif
    c.used.store(false);
    c.write = write;
}

// Formatting into the static buffer. Everything past the end is cut.
struct CrashText {
    CrashFile& c = g_crash_file;
    CrashText& s(const char* t, std::size_t max = ~std::size_t{0}) {
        for (std::size_t i = 0; t && i < max && t[i] && c.len < kCrashBytes; ++i) c.buf[c.len++] = t[i];
        return *this;
    }
    CrashText& x(std::uint64_t v, int digits = 0) {
        char t[16];
        int n = 0;
        do t[n++] = "0123456789abcdef"[v & 15], v >>= 4; while (v || n < digits);
        s("0x");
        while (n && c.len < kCrashBytes) c.buf[c.len++] = t[--n];
        return *this;
    }
    CrashText& d(std::uint64_t v, int digits = 1) {
        char t[20];
        int n = 0;
        do t[n++] = static_cast<char>('0' + v % 10), v /= 10; while (v || n < digits);
        while (n && c.len < kCrashBytes) c.buf[c.len++] = t[--n];
        return *this;
    }
    CrashText& where(std::int32_t v) { return v < 0 ? s("-") : x(static_cast<std::uint32_t>(v)); }
    // An address as "0x.." plus "(module+0x..)" when it lies in [base, base + size).
    CrashText& addr(std::uint64_t v, std::uint64_t base, std::uint64_t size) {
        x(v);
        if (base && v >= base && v - base < size) s(" (module+").x(v - base).s(")");
        return *this;
    }
};

struct CrashInfo {
    const char* reason = "";
    const char* thread = "unknown";
    std::uint64_t module = 0, module_size = 0;
    const std::uint64_t* regs = nullptr;      // x0..x28, fp, lr, sp, pc
    unsigned nregs = 0;
    std::uint64_t fault_addr = 0;
    std::uint32_t esr = 0;
    std::uint64_t pc = 0, lr = 0, fp = 0;
    // True when 16 bytes at `a` can be read (the frame chain is walked only through such addresses). Null: no walk.
    bool (*readable)(std::uint64_t a) = nullptr;
};

// Writes the report. Returns false when it was not armed, already used, or the write failed.
inline bool crash_file_write(const CrashInfo& in) {
    CrashFile& c = g_crash_file;
    if (!c.write || c.used.exchange(true)) return false;
    const auto& ev = evlog::state();
    c.len = 0;
    CrashText t;
    t.s("CRASH ").s(in.reason).s("\nBUILD ").s(crash_context().build[0] ? crash_context().build : "unknown");
    t.s("\nAT t_ms=").d(evlog::now_ms()).s(" stage=").where(ev.stage.load(std::memory_order_relaxed)).s(" room=");
    t.where(ev.room.load(std::memory_order_relaxed)).s(" thread=").s(in.thread).s(" module=").x(in.module).s("\n");
    if (in.nregs) {
        t.s("FAULT esr=").x(in.esr).s(" addr=").x(in.fault_addr);
        const std::uint64_t gb = crash_context().guest_base.load(std::memory_order_relaxed);
        const std::uint64_t gs = crash_context().guest_size.load(std::memory_order_relaxed);
        if (gb && in.fault_addr >= gb && in.fault_addr - gb < gs) t.s(" guest_va=").x(in.fault_addr - gb, 8);
        t.s("\n");
        for (unsigned i = 0; i < in.nregs; ++i) {
            static const char* const kLast[] = {"fp", "lr", "sp", "pc"};
            if (i < 29) t.s("x").d(i);
            else t.s(i - 29 < 4 ? kLast[i - 29] : "?");
            t.s("=").x(in.regs[i], 16).s(i % 4 == 3 || i + 1 == in.nregs ? "\n" : " ");
        }
    }
    t.s("BACKTRACE (symbolize module+ offsets with addr2line on this build's ELF)\n#0 ").addr(in.pc, in.module, in.module_size);
    t.s("\n#1 ").addr(in.lr, in.module, in.module_size).s("\n");
    std::uint64_t fp = in.fp;
    for (unsigned i = 2; i < 48 && in.readable && fp && !(fp & 7) && in.readable(fp); ++i) {
        std::uint64_t rec[2];
        std::memcpy(rec, reinterpret_cast<const void*>(fp), sizeof rec);
        if (!rec[1]) break;
        t.s("#").d(i).s(" ").addr(rec[1], in.module, in.module_size).s("\n");
        if (rec[0] <= fp) break;   // the chain only goes up the stack
        fp = rec[0];
    }
    const std::uint64_t head = ev.head.load(std::memory_order_acquire);
    t.s("EVENTS newest last, dropped=").d(ev.dropped.load(std::memory_order_relaxed)).s("\n");
    for (std::uint64_t p = head > kCrashEvents ? head - kCrashEvents : 0; p < head; ++p) {
        const evlog::Record* r = evlog::peek(p);
        if (!r) continue;   // still being written, or overwritten
        t.s("t_ms=").d(r->t_ms).s(" ").s(evlog::area_name(r->area)).s(" st=").where(r->stage).s(" rm=").where(r->room).s(" ");
        t.s(r->text, evlog::kTextBytes).s("\n");
    }
    t.s("END\n");
    return c.write(c.path, c.buf, c.len);
}

}  // namespace ngb::platform

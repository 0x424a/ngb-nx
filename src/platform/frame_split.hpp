// SPDX-License-Identifier: GPL-3.0-or-later
// What limited each game frame, as a summary over a period (docs/architecture/DIAG_LOGS.md). One sample per NEW game frame: the time
// since the previous one and, in it, the CPU time of the game and render threads, the GPU's time, and the game's two kinds of
// wait. Pure bookkeeping on one thread; nothing reads it back but the log.
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>

namespace ngb::platform {

struct FrameParts {
    double ms = 0;             // this game frame, from the previous new game frame
    double guest_cpu = -1;     // game thread on a core; -1: the system does not say
    double render_cpu = -1;    // render thread on a core
    double gpu = 0;            // the renderer's GPU time
    double present_wait = 0;   // game thread held for the display clock (its vblank): time to spare
    double render_wait = 0;    // game thread held for the render thread (flip queue or full ring)
};

enum class FrameLimit { Present, Cpu, Gpu, Other, Count };
inline const char* to_string(FrameLimit l) {
    static const char* const n[] = {"present", "cpu", "gpu", "other"};
    return n[static_cast<int>(l)];
}
// Present: the game waited for the display clock for 10 % of the frame or more, so nothing was too slow. Else the larger of the
// busiest thread's CPU time and the GPU time, when it fills at least half the frame. Else Other: the time went to file reads,
// compiles, a lock or the system (the SPIKE and HITCH lines name those).
inline FrameLimit frame_limit(const FrameParts& p) {
    if (p.ms > 0 && p.present_wait >= 0.1 * p.ms) return FrameLimit::Present;
    const double cpu = std::max(p.guest_cpu, p.render_cpu);
    if (std::max(cpu, p.gpu) < 0.5 * p.ms) return FrameLimit::Other;
    return cpu >= p.gpu ? FrameLimit::Cpu : FrameLimit::Gpu;
}

class FrameSplit {
public:
    static constexpr std::size_t kMax = 1024;   // 10 s hold at most 600 game frames; past it the counts go on
    FrameLimit add(const FrameParts& p) {
        const FrameLimit l = frame_limit(p);
        ++by_[static_cast<int>(l)];
        if (n_ < kMax) {
            const double v[kCols] = {p.ms, p.guest_cpu, p.render_cpu, p.gpu, p.present_wait, p.render_wait};
            for (int c = 0; c < kCols; ++c) v_[c][n_] = static_cast<float>(v[c]);
            ++n_;
        }
        ++frames_;
        return l;
    }
    std::uint64_t frames() const { return frames_; }
    // "frames=N ms=p50/p95/max guest_cpu=.. render_cpu=.. gpu=.. present_wait=.. render_wait=.. limited cpu=a gpu=b present=c other=d";
    // starts the next period.
    std::string take() {
        static const char* const names[kCols] = {"ms", "guest_cpu", "render_cpu", "gpu", "present_wait", "render_wait"};
        char b[96];
        std::snprintf(b, sizeof b, "frames=%llu", static_cast<unsigned long long>(frames_));
        std::string s = b;
        for (int c = 0; c < kCols && n_; ++c) {
            std::sort(v_[c], v_[c] + n_);
            if (v_[c][0] < 0) {
                s += std::string(" ") + names[c] + "=unknown";
                continue;
            }
            std::snprintf(b, sizeof b, " %s=%.1f/%.1f/%.1f", names[c], v_[c][rank(50)], v_[c][rank(95)], v_[c][n_ - 1]);
            s += b;
        }
        std::snprintf(b, sizeof b, " limited cpu=%u gpu=%u present=%u other=%u", by_[1], by_[2], by_[0], by_[3]);
        s += b;
        n_ = 0;
        frames_ = 0;
        for (unsigned& x : by_) x = 0;
        return s;
    }

private:
    static constexpr int kCols = 6;
    std::size_t rank(unsigned pct) const { return std::min(n_ - 1, n_ * pct / 100); }
    float v_[kCols][kMax];
    std::size_t n_ = 0;
    std::uint64_t frames_ = 0;
    unsigned by_[static_cast<int>(FrameLimit::Count)] = {};
};

}  // namespace ngb::platform

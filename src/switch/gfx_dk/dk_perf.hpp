// SPDX-License-Identifier: GPL-3.0-or-later
// DK_PERF (deko3d only): where the renderer queue's GPU time goes, per draw class. It rides
// on the per-pass timestamps of NGB_PGRAPH_GPU_PASSES (DkNvRenderer::gpu_mark, a report pair around every segment) and
// adds one segment boundary inside a pass wherever the draw class changes: the vertex program kind (pre-transformed
// "pass", fixed function "ff", the vertex-program interpreter "vp") times the fragment kind (plain, "bump" env-map,
// "shadow" map sampling). Transfers keep their own classes. Averaged per presented flip into one diag line:
//   DK_PERF v=1 flips=<n> gpu_ms=<per flip> segs=<per flip> overflow=<n> <class>=<ms per flip>/<draws per flip> ...
// Off by default. NGB_DK_PERF=1: one frame in kDkPerfSampleEvery carries the reports, and the line ends with sampled=1/N and the GPU
// time per flip (whole lists, from the two reports every list has anyway) of the frames with and without them: marked_ms -
// plain_ms is what the reports themselves cost on this GPU. That cost is part of the GPU time the resolution governor sees.
// NGB_DK_PERF=all: every frame.
// Only classes with time or draws are listed. The presenter's own queue (compositor, overlay) is not in it. Pure
// bookkeeping, host-tested (tests/pgraph/test_dksh_info.cpp).
#pragma once
#include <cstdint>
#include <cstdio>
#include <string>

namespace ngb::sw {

enum class DkPerfClass : std::uint8_t {
    Pass, PassBump, PassShadow, Ff, FfBump, FfShadow, Vp, VpBump, VpShadow,   // draws (vertex kind x fragment kind)
    Upload, Resolve, Copy, Fsr, Clear, Other,                                  // transfers and the rest
    Count
};

inline const char* dk_perf_name(DkPerfClass c) {
    static const char* const n[] = {"pass", "pass_bump", "pass_shadow", "ff", "ff_bump", "ff_shadow", "vp", "vp_bump", "vp_shadow",
                                    "upload", "resolve", "copy", "fsr", "clear", "other"};
    const auto i = static_cast<std::size_t>(c);
    return i < sizeof n / sizeof n[0] ? n[i] : "?";
}

// vertex: 0 pre-transformed, 1 fixed function, 2 vertex program; fragment: bump env-map / shadow-map sampling.
inline DkPerfClass dk_perf_draw_class(int vertex, bool bump, bool shadow) {
    const int base = vertex == 2 ? 6 : vertex == 1 ? 3 : 0;
    return static_cast<DkPerfClass>(base + (bump ? 1 : shadow ? 2 : 0));
}

constexpr std::uint32_t kDkPerfSampleEvery = 8;

class DkPerf {
public:
    static constexpr int kN = static_cast<int>(DkPerfClass::Count);
    void add(DkPerfClass c, double ms, std::uint64_t draws) {
        const int i = static_cast<int>(c);
        if (i < 0 || i >= kN) return;
        ms_[i] += ms;
        draws_[i] += draws;
        ++segs_;
    }
    void flip(bool marked = true) { ++(marked ? flips_ : plain_flips_); }
    void list(bool marked, double ms) { (marked ? marked_ms_ : plain_ms_) += ms; }
    void overflow() { ++overflow_; }
    std::uint64_t flips() const { return flips_; }
    // The line for the time since the last reset (per-flip averages); "" before the first flip.
    std::string line() const {
        if (!flips_) return std::string();
        const double f = static_cast<double>(flips_);
        double total = 0;
        for (double m : ms_) total += m;
        char b[160];
        std::snprintf(b, sizeof b, "DK_PERF v=1 flips=%llu gpu_ms=%.2f segs=%.1f overflow=%llu", static_cast<unsigned long long>(flips_),
                      total / f, static_cast<double>(segs_) / f, static_cast<unsigned long long>(overflow_));
        std::string s = b;
        for (int i = 0; i < kN; ++i) {
            if (ms_[i] <= 0.0 && draws_[i] == 0) continue;
            std::snprintf(b, sizeof b, " %s=%.3f/%.1f", dk_perf_name(static_cast<DkPerfClass>(i)), ms_[i] / f,
                          static_cast<double>(draws_[i]) / f);
            s += b;
        }
        if (plain_flips_) {
            std::snprintf(b, sizeof b, " sampled=1/%u marked_ms=%.2f plain_ms=%.2f", kDkPerfSampleEvery, marked_ms_ / f,
                          plain_ms_ / static_cast<double>(plain_flips_));
            s += b;
        }
        return s;
    }
    void reset() { *this = DkPerf(); }

private:
    double ms_[kN] = {};
    std::uint64_t draws_[kN] = {};
    std::uint64_t flips_ = 0, plain_flips_ = 0, segs_ = 0, overflow_ = 0;
    double marked_ms_ = 0, plain_ms_ = 0;
};

}  // namespace ngb::sw

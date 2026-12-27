// SPDX-License-Identifier: GPL-3.0-or-later
// Micro-benchmark of the consumer side of the ARRAY_ELEMENT16 (0x1800) path (L4; 91 % of the methods of the chapter 2
// console captures): items {method, param, class} as the pusher hands them (runs of at most 64, kRunMax), through
// Kelvin::method_span as host_frames / game_frames do, in BEGIN/END draws of NGB_BENCH_IDX indices (default 3000) on the
// GPU fixed-function path of a null renderer (Kelvin gathers, rebases and hands the index list; nothing is drawn).
//   rows: span only (BEGIN, the index words, BEGIN 0 with the draw discarded) and span + draw (END builds the draw).
// Prints ns per index. Synthetic data only; Mac numbers are relative, never console numbers.
#include "../../src/gfx/kelvin.hpp"
#include "nv_streams.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace ngb::gfx;

namespace {
struct Null final : NvRenderer {
    std::uint64_t ff = 0, idx = 0;
    bool gpu_ff() const override { return true; }
    void draw_ff(const NvSurface&, const NvDrawState&, const NvFfDraw& d) override { ++ff; idx += d.idx ? d.idx->size() : 0; }
    void clear(const NvSurface&, const IRect&, const Vec4&, unsigned) override {}
    void clear_zs(const NvSurface&, const IRect&, bool, float, bool, std::uint8_t) override {}
    void draw(const NvSurface&, const NvDrawState&, const std::vector<NvVertex>&) override {}
    void draw_indexed(const NvSurface&, const NvDrawState&, const std::vector<NvVertex>&, const std::vector<std::uint32_t>&) override {}
    bool read(const NvSurface&, Image*) override { return false; }
};
}  // namespace

int main() {
    const int nidx = std::getenv("NGB_BENCH_IDX") ? std::atoi(std::getenv("NGB_BENCH_IDX")) : 3000;
    const int draws = 150000 / (nidx / 2);   // about one chapter 2 frame of index words per pass
    std::vector<std::uint32_t> words;
    for (int i = 0; i < nidx / 2; ++i) words.insert(words.end(), {0x1800, static_cast<std::uint32_t>((i * 7 + 1) % 24) << 16 | (i * 5) % 24, 0x97});
    const std::size_t n = words.size() / 3;
    for (int draw = 0; draw < 2; ++draw) {
        Null r;
        ngbt_nv::Stream t = ngbt_nv::scene_ff_gpu_light();
        Kelvin k(r, &t.ram);
        for (const auto& mp : t.m) k.method(0x97, mp.first, mp.second);   // state, vertex arrays (24 vertices)
        double best = 1e30;
        for (int trial = 0; trial < 7; ++trial) {
            const auto t0 = std::chrono::steady_clock::now();
            for (int d = 0; d < draws; ++d) {
                k.method(0x97, 0x17FC, draw ? 5 : 0);   // triangles (span + draw) or no primitive (span only)
                for (std::size_t i = 0; i < n;) {
                    const std::size_t room = std::min<std::size_t>(n - i, 64);
                    const std::size_t got = k.method_span(&words[3 * i], room);
                    if (got) { i += got; continue; }
                    k.method(0x97, words[3 * i], words[3 * i + 1]);
                    ++i;
                }
                k.method(0x97, 0x17FC, 0);
            }
            const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count();
            best = std::min(best, ns / (static_cast<double>(draws) * nidx));
        }
        std::printf("bench_index_path %s: idx/draw=%d draws/pass=%d best_ns_per_index=%.3f ms_per_150k_words=%.3f gpu_draws=%llu\n",
                    draw ? "span+draw" : "span only", nidx, draws, best, best * 2 * 150000 / 1e6,
                    static_cast<unsigned long long>(r.ff));
    }
    return 0;
}

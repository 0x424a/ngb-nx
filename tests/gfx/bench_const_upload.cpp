// SPDX-License-Identifier: GPL-3.0-or-later
// Micro-benchmark of the transform-constant upload path (L4 B2, Kelvin::constant_span): a synthetic stream of constant
// loads shaped like a D3D draw's (SET_TRANSFORM_CONSTANT_LOAD, then N vec4s as consecutive 0x0B80 methods, in pusher
// runs of at most 32 words), fed through method_span as the pusher consumers do. Run it twice for an A/B:
//   NGB_PGRAPH_CONST_VEC4=0 src/gfx/build/bench/bench_const_upload   (per-word stores, the old path)
//   src/gfx/build/bench/bench_const_upload                            (one vec4 per store)
// Prints ns per constant word. Synthetic data only; Mac numbers are relative, never console numbers.
#include "../../src/gfx/kelvin.hpp"
#include "nv_streams.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace ngb::gfx;

int main(int argc, char** argv) {
    const int reps = argc > 1 ? std::atoi(argv[1]) : 20000;
    const int vec4s = argc > 2 ? std::atoi(argv[2]) : 96;   // constants per "draw" (a skinned mesh's palette is ~96)
    std::vector<std::uint32_t> words;
    words.insert(words.end(), {0x1EA4, 0, 0x97});
    for (int c = 0; c < vec4s; ++c)
        for (int j = 0; j < 4; ++j)
            words.insert(words.end(), {0x0B80 + 4u * ((4u * c + j) % 32u), 0x3F800000u + static_cast<std::uint32_t>(c * 4 + j), 0x97});
    const std::size_t n = words.size() / 3;
    NvCpuRenderer r;
    ngbt_nv::Stream t = ngbt_nv::scene_vp_ops();
    Kelvin k(r, &t.ram);
    double best = 1e30;
    for (int trial = 0; trial < 5; ++trial) {
        const auto t0 = std::chrono::steady_clock::now();
        for (int rep = 0; rep < reps; ++rep)
            for (std::size_t i = 0; i < n; ++i) {
                const std::uint32_t m = words[3 * i];
                if (Kelvin::may_span(0x97, m)) {
                    // A pusher run ends at 32 words of the same increasing method run (the window wraps).
                    const std::size_t room = std::min<std::size_t>(n - i, 32);
                    if (const std::size_t got = k.method_span(&words[3 * i], room)) { i += got - 1; continue; }
                }
                k.method(0x97, m, words[3 * i + 1]);
            }
        const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count();
        best = std::min(best, ns / (static_cast<double>(reps) * 4.0 * vec4s));
    }
    std::printf("bench_const_upload: vec4=%d reps=%d vec4s=%d best_ns_per_word=%.3f methods=%llu\n", Kelvin::const_vec4() ? 1 : 0,
                reps, vec4s, best, static_cast<unsigned long long>(k.stats().methods));
    return 0;
}

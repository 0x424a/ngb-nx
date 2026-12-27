// SPDX-License-Identifier: GPL-3.0-or-later
// Vertex-transform A/B switches for the Ryu broken-look console tests (RC13 plan-gfx section 7, R4). Opt-in
// diagnostics, both off by default; with neither set every draw transforms exactly as before.
//  - NGB_PGRAPH_CPU_SKIN=1: fixed-function draws with skinning on (SET_SKIN_MODE != 0) run the CPU transform; every
//    other draw keeps its GPU path. Narrower than NGB_PGRAPH_CPU_FF=1 (all FF draws on the CPU): it moves only the
//    characters, so a change seen with it points at the skinned GPU transform (fma contraction, denormal flush, w).
//  - NGB_PGRAPH_W_MIN=<eps>: the CPU transform keeps |w| >= eps instead of 1e-20 (eps in (1e-20, 1]; unset or invalid:
//    1e-20, the xemu epilogue). Applies to CPU-transformed vertices only, so pair it with NGB_PGRAPH_CPU_SKIN=1,
//    NGB_PGRAPH_CPU_FF=1 or NGB_PGRAPH_GPU_VP=0. Changes the image of tiny-w vertices when set.
// Backend-independent: Kelvin reads them, for every renderer.
//
// Near/far z cull (the "PLANK" fix, ~/ngb-local/notes/rc13 PLANK section): SET_ZMIN_MAX_CONTROL (0x1D78) tells the NV2A
// what to do with a vertex whose depth falls outside [clip min, clip max]. The title sets 1 (CULL_NEAR_FAR_EN = TRUE,
// ZCLAMP_EN = CULL): geometry in front of the near plane or past the far plane is culled. The epilogue used to clamp
// z / clip max to [0, 1] for every draw, so a triangle with a vertex just in front of the eye (w ~ 0.006, z far below
// 0) was kept, drawn at depth 0 over the scene and stretched across the screen by its tiny w. With the cull honoured,
// z / clip max is left unclamped and the renderer's own clip volume (0 <= z <= w: the CPU reference, Vulkan and
// deko3d alike) removes what the NV2A culls. Any other ZMIN_MAX_CONTROL value (clamp, or no cull) keeps the clamp.
//  - NGB_PGRAPH_ZCULL=0 is the kill switch (always clamp, the old epilogue; Lab "Z-cull (test)" Off), =1 on; unset or
//    anything else: kZCullDefault. On by default (supervisor, RC16 B1): it changes 6 of 840 frames of the fight
//    identity route (the near-plane geometry it culls, frames 12120-12240 and 20340); card and movie are unchanged.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>

namespace ngb::gfx {

// NGB_PGRAPH_ZCULL default (see above).
inline constexpr bool kZCullDefault = true;

// NGB_PGRAPH_ZCULL: '0' turns the near/far cull off, '1' on; unset, empty or anything else: kZCullDefault.
inline bool zcull_from_env() {
    const char* e = std::getenv("NGB_PGRAPH_ZCULL");
    if (!e || !*e) return kZCullDefault;
    return *e == '0' ? false : *e == '1' ? true : kZCullDefault;
}

// SET_ZMIN_MAX_CONTROL asks for the near/far cull: CULL_NEAR_FAR_EN (bits 0-3) TRUE and ZCLAMP_EN (bits 4-7) CULL.
// CULL_IGNORE_W (bits 8-11) is not modelled.
inline bool zminmax_culls(std::uint32_t ctl) { return (ctl & 0xFu) == 1u && ((ctl >> 4) & 0xFu) == 0u; }

// The epilogue's depth: z / clip max, clamped to [0, 1] unless the near/far cull is on (then the clip volume culls it).
inline float epilogue_z(float z_over_zr, bool cull) {
    return cull ? z_over_zr : std::min(std::max(z_over_zr, 0.0f), 1.0f);
}

// The xemu epilogue's floor on |w| (Kelvin::transform, pgraph_ff.vert, pgraph_vp.vert).
inline constexpr float kWMinDefault = 1e-20f;

// NGB_PGRAPH_CPU_SKIN: set and not starting with '0'.
inline bool cpu_skin_from_env() {
    const char* e = std::getenv("NGB_PGRAPH_CPU_SKIN");
    return e && *e && *e != '0';
}

// NGB_PGRAPH_W_MIN, or kWMinDefault when unset or not a finite number in (kWMinDefault, 1].
inline float w_min_from_env() {
    const char* e = std::getenv("NGB_PGRAPH_W_MIN");
    if (!e || !*e) return kWMinDefault;
    char* end = nullptr;
    const double v = std::strtod(e, &end);
    if (end == e || *end != '\0' || !std::isfinite(v) || v <= kWMinDefault || v > 1.0) return kWMinDefault;
    return static_cast<float>(v);
}

// The epilogue's w: |w| kept at or above `w_min` (sign kept; NaN and +-0 become +w_min), infinities pulled to +-3.4e38.
inline float clamp_w(float w, float w_min) {
    if (!(std::fabs(w) >= w_min)) w = w < 0 ? -w_min : w_min;
    if (std::isinf(w)) w = w < 0 ? -3.4e38f : 3.4e38f;
    return w;
}

}  // namespace ngb::gfx

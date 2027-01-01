// SPDX-License-Identifier: GPL-3.0-or-later
// deko3d experiment switches (RC16 console hang: the GPU queue stops right after the first real game frame). Each one is
// OFF by default and read once at DkNvRenderer::open() from the environment (ngb-env.txt on the console, ADR 0041; the
// DK-BISECT chain sets them per variant, platform/dk_bisect.hpp). With every switch off the renderer does exactly what it
// did before. Pure parsing, no deko3d types: host-tested (tests/pgraph/test_dksh_info.cpp).
//
//   NGB_DK_BISECT=N          for the first N GPU ops (draw, clear, clear_zs, resolve, copy, upload, read, fsr; 1 means
//                            4000) each op is submitted alone and waited for (NGB_DK_BISECT_MS, default 500 ms); open()'s
//                            submit is waited for at once. A timeout names the op and the 16 before it (DK_BISECT lines,
//                            docs: ~/ngb-local/notes/rc13/dk-hang-plan.md format; DkNvRenderer::take_log_lines).
//   NGB_DK_HANG_PROBE_MS=N   after a fence timeout, keep polling dkQueueIsInErrorState for N ms and report queue_error
//                            (default 5000 with BISECT, else off): 1 = the GPU faulted late, 0 = a true stall.
//   NGB_DK_SCRATCH_KB=N      the queue's per-warp scratch, KiB (rounded up to deko3d's 512-byte alignment), instead of the
//                            most a built-in program needs. Below that need the built-in programs do not load (open fails).
//   NGB_DK_QUEUE_CMD_KB=N    DkQueueMaker::commandMemorySize, KiB (flush threshold one eighth of it).
//   NGB_DK_MSAA1=1           MSAA 1 whatever the settings ask (deko3d only).
//   NGB_DK_SCALE1=1          internal resolution scale 1.0 whatever the settings ask (deko3d only).
//   NGB_DK_BARRIER=full      before every draw: dkCmdBufBarrier(Full) and invalidate image, shader, descriptor and L2
//                            caches (after the uploads and upload-ring writes the draw reads), and after every copy,
//                            upload and resolve.
//   NGB_DK_BARRIER=upload    the same, only after a texture or movie upload was recorded since the last draw.
//   NGB_DK_UBO_ALIGN=N       data-ring alignment of uniform and storage blocks (power of two, at least 256).
//   NGB_DK_DESC_FLAGS=gpu_uncached   the descriptor / timestamp block: CpuUncached | GpuUncached.
//   NGB_DK_DATA_FLAGS=gpu_uncached   the data ring and the upload ring: CpuUncached | GpuUncached.
//   NGB_DK_CODE_FLAGS=gpu_uncached   the shader code block: CpuUncached | GpuUncached | Code.
//   NGB_DK_CODE_ALIGN=N      shader code offset alignment (power of two, at least 256).
//   NGB_DK_CMD_SLICE_KB=N    command memory slice size, KiB (64 .. one context's region / 4, multiple of 4 KiB).
//   NGB_DK_NODEPTH=1         no depth/stencil target at all (draws without depth test).
//   NGB_DK_DRAW_LIMIT=N      only the first N draws of each frame are recorded (the rest are skipped).
//   NGB_DK_NOPACK=1          no combiner-pack programs: the uber combiner draws everything.
//   NGB_DK_NOFSR=1           no movie upscaling.
//   NGB_DK_VP=lowmem         the vertex-program interpreter rewritten for less local memory (glsl_vk_to_dk.py
//                            --vp-lowmem: 6144 B/warp instead of 22528, 72 GPRs instead of 38); default plain.
//   NGB_DK_PRESENT=readback  the framebuffer presenter (CPU readback) instead of the zero-copy deko3d presenter (main.cpp).
// Existing switches that the bisect matrix also uses: NGB_DK_WAIT_IDLE=1 (one submit context), NGB_DK_OVERLAY=cpu.
#pragma once
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>

namespace ngb::sw {

struct DkExperiments {
    enum Barrier { kBarrierOff = 0, kBarrierFull = 1, kBarrierUpload = 2 };
    enum Mem { kMemDefault = 0, kMemGpuUncached = 1 };
    std::uint32_t bisect = 0;          // ops waited for one by one from open (0: off)
    std::uint32_t bisect_ms = 500;     // fence timeout of those waits
    std::uint32_t hang_probe_ms = 0;   // after a fence timeout: how long to poll for a queue error
    std::uint32_t scratch_kb = 0, queue_kb = 0, cmd_slice_kb = 0;
    bool msaa1 = false, scale1 = false, nodepth = false, nopack = false, nofsr = false;
    int barrier = kBarrierOff;
    bool no_upload_barrier = false;   // NGB_DK_BARRIER=off: not even the default barrier after texture uploads (A/B only)
    std::uint32_t ubo_align = 0, code_align = 0;   // 0: deko3d's own
    int desc_mem = kMemDefault, data_mem = kMemDefault, code_mem = kMemDefault;
    std::uint32_t draw_limit = 0;      // 0: no limit
    bool present_readback = false;
    bool vp_lowmem = false;
    // RC16.2 open-time probes (dk-hang-plan.md, Ryubing: the renderer queue never completes its first list):
    bool open_probe = false;        // NGB_DK_OPEN_PROBE=1: p1 empty / p2 timestamp-only / p3 copy-only lists at open, each waited 500 ms
    bool scratch_force = false;     // NGB_DK_SCRATCH_FORCE=<KiB>: the queue scratch AND no per-shader scratch check (probe use)
    bool no_ts = false;             // NGB_DK_NO_TS=1: no timestamp reports at list start/end (gpu_ms reads 0)
    bool no_open_dummy = false;     // NGB_DK_OPEN_DUMMY=0: open() records no dummy-texture upload
    bool late_probe = false;        // NGB_DK_LATE_PROBE=1: after the present check, an empty list on a NEW queue and on the renderer queue
    std::uint32_t staging_align = 0;   // NGB_DK_STAGING_ALIGN=<pow2>: texture/movie staging alignment (0: 16)
    std::string error;                 // values that were ignored (named in line())

    bool any() const {
        return bisect || scratch_kb || queue_kb || cmd_slice_kb || msaa1 || scale1 || nodepth || nopack || hang_probe_ms || nofsr || barrier || no_upload_barrier || ubo_align ||
               code_align || desc_mem || data_mem || code_mem || draw_limit || present_readback || open_probe || scratch_force || no_ts ||
               no_open_dummy || staging_align || late_probe || vp_lowmem;
    }
    // " exp=bisect:1/500ms,msaa1,..." for the GFX_DEKO3D and DK_STATUS lines; "" when every switch is off.
    std::string line() const {
        if (!any() && error.empty()) return std::string();
        std::string s;
        auto add = [&s](const std::string& t) { s += (s.empty() ? "" : ",") + t; };
        if (bisect) add("bisect:" + std::to_string(bisect) + "/" + std::to_string(bisect_ms) + "ms");
        if (hang_probe_ms) add("hang_probe_ms:" + std::to_string(hang_probe_ms));
        if (scratch_kb) add("scratch_kb:" + std::to_string(scratch_kb));
        if (queue_kb) add("queue_kb:" + std::to_string(queue_kb));
        if (cmd_slice_kb) add("cmd_slice_kb:" + std::to_string(cmd_slice_kb));
        if (msaa1) add("msaa1");
        if (scale1) add("scale1");
        if (nodepth) add("nodepth");
        if (nopack) add("nopack");
        if (nofsr) add("nofsr");
        if (barrier) add(barrier == kBarrierFull ? "barrier:full" : "barrier:upload");
        if (no_upload_barrier) add("barrier:off");
        if (ubo_align) add("ubo_align:" + std::to_string(ubo_align));
        if (code_align) add("code_align:" + std::to_string(code_align));
        if (desc_mem) add("desc:gpu_uncached");
        if (data_mem) add("data:gpu_uncached");
        if (code_mem) add("code:gpu_uncached");
        if (draw_limit) add("draw_limit:" + std::to_string(draw_limit));
        if (present_readback) add("present:readback");
        if (vp_lowmem) add("vp:lowmem");
        if (open_probe) add("open_probe");
        if (scratch_force) add("scratch_force");
        if (no_ts) add("no_ts");
        if (no_open_dummy) add("no_open_dummy");
        if (late_probe) add("late_probe");
        if (staging_align) add("staging_align:" + std::to_string(staging_align));
        if (!error.empty()) add("ignored:" + error);
        return " exp=" + s;
    }
};

namespace dkexp {

inline bool parse_u32(const char* s, std::uint32_t* out) {
    if (!s || !*s) return false;
    char* end = nullptr;
    const unsigned long long v = std::strtoull(s, &end, 10);
    if (*end || v > 0xFFFFFFFFull) return false;
    *out = static_cast<std::uint32_t>(v);
    return true;
}
inline bool pow2(std::uint32_t v) { return v && !(v & (v - 1)); }

}  // namespace dkexp

// `get(name)`: the variable's value or null (getenv on the console and the host; a table in tests).
inline DkExperiments dk_experiments_from(const std::function<const char*(const char*)>& get) {
    using dkexp::parse_u32;
    DkExperiments e;
    auto bad = [&e](const char* name) { e.error += (e.error.empty() ? "" : "+") + std::string(name + 7); };   // drop "NGB_DK_"
    auto flag = [&get](const char* name) {
        const char* v = get(name);
        return v && !std::strcmp(v, "1");
    };
    auto num = [&](const char* name, std::uint32_t lo, std::uint32_t hi, std::uint32_t* out) {
        const char* v = get(name);
        if (!v || !*v) return;
        std::uint32_t n = 0;
        if (parse_u32(v, &n) && n >= lo && n <= hi) *out = n;
        else bad(name);
    };
    auto mem = [&](const char* name, int* out) {
        const char* v = get(name);
        if (!v || !*v || !std::strcmp(v, "default")) return;
        if (!std::strcmp(v, "gpu_uncached")) *out = DkExperiments::kMemGpuUncached;
        else bad(name);
    };
    num("NGB_DK_BISECT", 1, 1u << 24, &e.bisect);
    if (e.bisect == 1) e.bisect = 4000;
    num("NGB_DK_BISECT_MS", 50, 60000, &e.bisect_ms);
    if (e.bisect) e.hang_probe_ms = 5000;
    if (const char* v = get("NGB_DK_HANG_PROBE_MS"); v && *v) {
        std::uint32_t n = 0;
        if (parse_u32(v, &n) && n <= 60000) e.hang_probe_ms = n;
        else bad("NGB_DK_HANG_PROBE_MS");
    }
    num("NGB_DK_SCRATCH_KB", 1, 1u << 20, &e.scratch_kb);
    num("NGB_DK_QUEUE_CMD_KB", 64, 64u << 10, &e.queue_kb);
    num("NGB_DK_CMD_SLICE_KB", 64, 2048, &e.cmd_slice_kb);
    if (e.cmd_slice_kb % 4) {
        e.cmd_slice_kb = 0;
        bad("NGB_DK_CMD_SLICE_KB");
    }
    e.msaa1 = flag("NGB_DK_MSAA1");
    e.scale1 = flag("NGB_DK_SCALE1");
    e.nodepth = flag("NGB_DK_NODEPTH");
    e.nopack = flag("NGB_DK_NOPACK");
    e.nofsr = flag("NGB_DK_NOFSR");
    if (const char* b = get("NGB_DK_BARRIER"); b && *b) {
        if (!std::strcmp(b, "full")) e.barrier = DkExperiments::kBarrierFull;
        else if (!std::strcmp(b, "upload")) e.barrier = DkExperiments::kBarrierUpload;
        else if (!std::strcmp(b, "off")) e.no_upload_barrier = true;
        else bad("NGB_DK_BARRIER");
    }
    num("NGB_DK_UBO_ALIGN", 256, 65536, &e.ubo_align);
    if (e.ubo_align && !dkexp::pow2(e.ubo_align)) {
        e.ubo_align = 0;
        bad("NGB_DK_UBO_ALIGN");
    }
    num("NGB_DK_CODE_ALIGN", 256, 65536, &e.code_align);
    if (e.code_align && !dkexp::pow2(e.code_align)) {
        e.code_align = 0;
        bad("NGB_DK_CODE_ALIGN");
    }
    mem("NGB_DK_DESC_FLAGS", &e.desc_mem);
    mem("NGB_DK_DATA_FLAGS", &e.data_mem);
    mem("NGB_DK_CODE_FLAGS", &e.code_mem);
    num("NGB_DK_DRAW_LIMIT", 1, 1u << 24, &e.draw_limit);
    if (const char* v = get("NGB_DK_VP"); v && *v) {
        if (!std::strcmp(v, "lowmem")) e.vp_lowmem = true;
        else if (std::strcmp(v, "plain") != 0) bad("NGB_DK_VP");
    }
    if (const char* p = get("NGB_DK_PRESENT"); p && *p) {
        if (!std::strcmp(p, "readback")) e.present_readback = true;
        else if (std::strcmp(p, "zero-copy") != 0) bad("NGB_DK_PRESENT");
    }
    e.open_probe = flag("NGB_DK_OPEN_PROBE");
    if (const char* v = get("NGB_DK_SCRATCH_FORCE"); v && *v) {
        std::uint32_t n = 0;
        if (parse_u32(v, &n) && n >= 1 && n <= (1u << 20)) {
            e.scratch_kb = n;
            e.scratch_force = true;
        } else {
            bad("NGB_DK_SCRATCH_FORCE");
        }
    }
    e.no_ts = flag("NGB_DK_NO_TS");
    e.late_probe = flag("NGB_DK_LATE_PROBE");
    if (const char* v = get("NGB_DK_OPEN_DUMMY"); v && *v) {
        if (!std::strcmp(v, "0")) e.no_open_dummy = true;
        else if (std::strcmp(v, "1") != 0) bad("NGB_DK_OPEN_DUMMY");
    }
    num("NGB_DK_STAGING_ALIGN", 16, 4096, &e.staging_align);
    if (e.staging_align && !dkexp::pow2(e.staging_align)) {
        e.staging_align = 0;
        bad("NGB_DK_STAGING_ALIGN");
    }
    return e;
}

inline DkExperiments dk_experiments_from_env() {
    return dk_experiments_from([](const char* k) { return static_cast<const char*>(std::getenv(k)); });
}

}  // namespace ngb::sw

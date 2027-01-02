// SPDX-License-Identifier: GPL-3.0-or-later
// WARP hook (V6, src/remote/remote_warp.hpp): ngb_warp_hook is bound by a LOCAL annotation set's hooks.json
// ({"symbol": ..., "hook": "ngb_warp_hook", "fallback": true}) to the guest function the title calls right after it
// picked the chapter it starts. It never replaces the function: it applies an armed one-shot warp (rewrites the
// chapter byte) and returns 0, so the lifted body runs as always. Without the annotation the symbol is never called;
// without a config or an armed warp it does nothing. Nothing game-derived is here: every address comes from the
// local config file.
//
// Host harness: NGB_WARP_CONFIG=<local .toml with [warp] chapter_va, area_va, chapters, ret_va> and
// NGB_WARP_CHAPTER=<1-based chapter>[:<area>] arm it at the first call; NGB_WARP_TRACE=1 logs each matching call.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>

#include "kernel.hpp"
#include "ngb_rt.h"
#include "../remote/remote_warp.hpp"

static std::uint32_t g_warp_ret = 0;   // WarpConfig::ret_va, read by the hook
static std::uint32_t g_warp_skip = 0;  // WarpConfig::skip
static std::uint32_t g_warp_hits = 0;  // matching calls seen
static bool g_warp_trace = false;      // NGB_WARP_TRACE=1: log every matching call
static ngb::remote::WarpConfig g_warp_cfg;

namespace {

struct KernelBytes final : ngb::remote::IGuestBytes {
    ngb::kshim::Kernel& k;
    explicit KernelBytes(ngb::kshim::Kernel& kk) : k(kk) {}
    bool write8(std::uint32_t va, std::uint8_t v) override {
        k.mem.wr8(va, v);
        return true;
    }
};

std::once_flag g_once;
std::unique_ptr<ngb::remote::WarpState> g_warp;

void init_from_env() {
    const char* path = std::getenv("NGB_WARP_CONFIG");
    if (!path || !*path) return;
    std::ifstream f(path);
    std::stringstream ss;
    ss << f.rdbuf();
    ngb::remote::WarpConfig c;
    std::string why;
    if (!f || !ngb::remote::parse_warp_config(ss.str(), &c, &why)) {
        std::fprintf(stderr, "[ngb-rt] WARP config %s: %s\n", path, why.empty() ? "unreadable" : why.c_str());
        return;
    }
    g_warp = std::make_unique<ngb::remote::WarpState>(c);
    g_warp_ret = c.ret_va;
    g_warp_skip = c.skip;
    g_warp_cfg = c;
    if (const char* t = std::getenv("NGB_WARP_TRACE"); t && t[0] == '1') g_warp_trace = true;
    if (const char* ch = std::getenv("NGB_WARP_CHAPTER"); ch && *ch) {
        const int chapter = std::atoi(ch);
        const char* colon = std::strchr(ch, ':');
        const int area = colon ? std::atoi(colon + 1) : -1;
        if (!g_warp->arm(chapter, area, &why)) std::fprintf(stderr, "[ngb-rt] WARP %s: %s\n", ch, why.c_str());
        else std::fprintf(stderr, "[ngb-rt] WARP armed: %s\n", g_warp->status().c_str());
    }
}

}  // namespace

// Return-value variant: bound (local hooks.json, fallback: true) to the title's chapter lookup, a register-only
// function with no stack arguments that returns the chapter in al. While a warp is armed it answers chapter-1 for
// every call (optionally only for the caller returning to ret_va) and returns for the lifted body (al set, return
// address popped); when nothing is armed the lifted body runs. The warp stays armed for the whole session.
extern "C" int ngb_warp_ret_hook(void) {
    std::call_once(g_once, init_from_env);
    if (!g_warp) return 0;
    const int chapter = g_warp->peek_chapter();
    ngb::kshim::Kernel* k = ngb_rt_kernel();
    if (chapter <= 0 || !k) return 0;
    uint32_t gpr[8];
    ngb_rt_gpr_get(gpr);
    if (g_warp_ret && k->mem.rd32(gpr[3]) != g_warp_ret) return 0;
    const std::uint32_t hit = ++g_warp_hits;
    if (hit <= g_warp_skip) return 0;
    gpr[0] = (gpr[0] & ~0xFFu) | static_cast<std::uint32_t>(chapter - 1);
    gpr[3] += 4;  // ret
    ngb_rt_gpr_set(gpr);
    g_warp->note_applied();
    if (g_warp_trace || hit == g_warp_skip + 1)
        std::fprintf(stderr, "[ngb-rt] WARP lookup answered chapter %d (call %u)\n", chapter, hit);
    return 1;
}

extern "C" int ngb_warp_hook(void) {
    std::call_once(g_once, init_from_env);
    if (!g_warp) return 0;
    ngb::kshim::Kernel* k = ngb_rt_kernel();
    if (!k) return 0;
    if (g_warp_ret) {
        uint32_t gpr[8];
        ngb_rt_gpr_get(gpr);
        if (k->mem.rd32(gpr[3]) != g_warp_ret) return 0;  // another caller of the hooked function
    }
    const std::uint32_t hit = ++g_warp_hits;
    if (g_warp_trace)
        std::fprintf(stderr, "[ngb-rt] WARP hook call %u (skip %u) chapter byte now %u\n", hit, g_warp_skip,
                     static_cast<unsigned>(k->mem.rd8(g_warp_cfg.chapter_va)));
    if (hit <= g_warp_skip) return 0;
    KernelBytes mem(*k);
    if (g_warp->apply(mem)) std::fprintf(stderr, "[ngb-rt] WARP applied: %s\n", g_warp->status().c_str());
    return 0;  // the lifted body always runs
}

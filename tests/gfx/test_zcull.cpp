// SPDX-License-Identifier: GPL-3.0-or-later
// Near/far z cull (src/gfx/transform_ab.hpp, NGB_PGRAPH_ZCULL; the chapter 2 "PLANK" bug): the switch parses as
// documented, epilogue_z keeps the old clamp when the cull is off, and Kelvin hands both GPU vertex shaders the cull
// bit (viewport.w) only when SET_ZMIN_MAX_CONTROL asks for it and the switch is on. Synthetic data only, except the
// optional local-capture check: with NGB_PLANK_CAPTURES=<a.ngbcap>[:<b.ngbcap>...] every capture is replayed on the
// CPU reference with the cull off and on, and checked per draw (with the cull off no in-front vertex has z < 0; with
// it on, the capture's in-front triangles reaching in front of the near plane are counted and the image changes).
// With NGB_PLANK_HASHES=<file> the frame hashes (cull on) are compared with the file's lines "<capture file name>
// <hash>"; NGB_PLANK_BLESS=1 writes them instead. Captures and that file hold or derive from game data: they stay on
// the developer's machine (read at run time, never copied into the repo); CI has none and skips this part.
#include "../../src/gfx/hash.hpp"
#include "../../src/gfx/kelvin.hpp"
#include "../../src/gfx/nv_capture.hpp"
#include "../../src/gfx/transform_ab.hpp"
#include "draw_probe.hpp"
#include "nv_streams.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>
#include <map>
#include <sstream>
#include <string>

using namespace ngb::gfx;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}
bool same_bits(float a, float b) { return std::memcmp(&a, &b, sizeof a) == 0; }

struct Rec final : NvRenderer {   // the FF and VP state blocks' viewport.w (the cull bit)
    float ff_w = -1, vp_w = -1;
    int ff = 0, vp = 0;
    bool gpu_ff() const override { return true; }
    bool gpu_vp() const override { return true; }
    void draw_ff(const NvSurface&, const NvDrawState&, const NvFfDraw& d) override {
        ++ff;
        std::memcpy(&ff_w, &d.state[15], 4);
    }
    void draw_vp(const NvSurface&, const NvDrawState&, const NvVpDraw& d) override {
        ++vp;
        std::memcpy(&vp_w, &d.state[7], 4);
    }
    void clear(const NvSurface&, const IRect&, const Vec4&, unsigned) override {}
    void clear_zs(const NvSurface&, const IRect&, bool, float, bool, std::uint8_t) override {}
    void draw(const NvSurface&, const NvDrawState&, const std::vector<NvVertex>&) override {}
    void draw_indexed(const NvSurface&, const NvDrawState&, const std::vector<NvVertex>&, const std::vector<std::uint32_t>&) override {}
    bool read(const NvSurface&, Image*) override { return false; }
};

// One replay of a capture on the CPU reference through the probe: per-draw records and the last flip's image.
struct Run {
    std::vector<ngbt_probe::DrawRecord> recs;
    Image img;
    std::uint64_t flips = 0;
};
Run replay(const NvCapture& c, bool cull) {
    setenv("NGB_PGRAPH_ZCULL", cull ? "1" : "0", 1);
    Run run;
    NvCpuRenderer cpu;
    ngbt_probe::DrawProbe probe(&cpu, ngbt_probe::DrawProbe::Options{});
    run.flips = nv_capture_replay(c, probe, 1, Kelvin::ShadowPolicy::Map, [&](const NvSurface& s) { cpu.read(s, &run.img); });
    run.recs = probe.records();
    unsetenv("NGB_PGRAPH_ZCULL");
    return run;
}
std::string image_hash(const Image& img) {
    return std::to_string(img.w) + "x" + std::to_string(img.h) + ":" +
           [&] { const Sha256Digest d = sha256(img.rgba.data(), img.rgba.size()); return to_hex(d.data(), 8); }();
}
std::string base_name(const std::string& p) {
    const std::size_t s = p.find_last_of('/');
    return s == std::string::npos ? p : p.substr(s + 1);
}

void capture_check(const std::string& list) {
    std::map<std::string, std::string> want, got;
    const char* hf = std::getenv("NGB_PLANK_HASHES");
    const bool bless = hf && std::getenv("NGB_PLANK_BLESS");
    if (hf && !bless) {
        std::ifstream in(hf);
        std::string name, h;
        while (in >> name >> h) want[name] = h;
    }
    std::stringstream ss(list);
    std::string path;
    while (std::getline(ss, path, ':')) {
        if (path.empty()) continue;
        std::vector<std::uint8_t> bytes;
        NvCapture c;
        std::string err;
        if (!read_file_bytes(path.c_str(), &bytes) || !nv_capture_read(bytes.data(), bytes.size(), &c, &err)) {
            check(false, "local capture readable");
            continue;
        }
        bytes.clear();
        const Run off = replay(c, false), on = replay(c, true);
        check(off.flips > 0 && on.flips > 0, "capture replays a flip");
        check(off.recs.size() == on.recs.size(), "same draws with the cull on and off");
        std::uint64_t off_near = 0, on_near = 0, on_zout = 0, draws_near = 0;
        for (const auto& r : off.recs) off_near += r.near_tris + r.z_out;
        for (const auto& r : on.recs) {
            on_near += r.near_tris;
            on_zout += r.z_out;
            draws_near += r.near_tris > 0;
        }
        std::size_t differ = 0;
        if (off.img.w == on.img.w && off.img.h == on.img.h)
            for (std::size_t i = 0; i < on.img.rgba.size(); i += 4) differ += std::memcmp(&on.img.rgba[i], &off.img.rgba[i], 3) != 0;
        std::printf("zcull: %s draws=%zu near_tris=%llu (in %llu draws) z_out=%llu pixels_changed=%zu frame=%s\n",
                    base_name(path).c_str(), on.recs.size(), static_cast<unsigned long long>(on_near),
                    static_cast<unsigned long long>(draws_near), static_cast<unsigned long long>(on_zout), differ,
                    image_hash(on.img).c_str());
        check(off_near == 0, "cull off: every in-front vertex has 0 <= z <= w (the clamp)");
        check(on_near > 0 && differ > 0, "cull on: the capture's near-plane triangles are culled (the image changes)");
        got[base_name(path)] = image_hash(on.img);
        if (hf && !bless) {
            auto it = want.find(base_name(path));
            check(it != want.end() && it->second == got[base_name(path)], "frame hash (cull on) as recorded");
        }
    }
    if (bless) {
        std::ofstream out(hf);
        for (const auto& kv : got) out << kv.first << " " << kv.second << "\n";
        std::printf("zcull: wrote %zu hashes\n", got.size());
    }
}
}  // namespace

int main() {
    // Switch: unset or junk = the default; 0 off; 1 on.
    unsetenv("NGB_PGRAPH_ZCULL");
    check(zcull_from_env() == kZCullDefault, "unset: default");
    setenv("NGB_PGRAPH_ZCULL", "0", 1);
    check(!zcull_from_env(), "0: off");
    setenv("NGB_PGRAPH_ZCULL", "1", 1);
    check(zcull_from_env(), "1: on");
    setenv("NGB_PGRAPH_ZCULL", "x", 1);
    check(zcull_from_env() == kZCullDefault, "junk: default");
    unsetenv("NGB_PGRAPH_ZCULL");

    // SET_ZMIN_MAX_CONTROL: only CULL_NEAR_FAR_EN = TRUE with ZCLAMP_EN = CULL culls (CULL_IGNORE_W not modelled).
    check(zminmax_culls(0x1) && zminmax_culls(0x101), "1 and 0x101: cull");
    check(!zminmax_culls(0x0) && !zminmax_culls(0x11) && !zminmax_culls(0x10), "0, 0x10, 0x11: clamp");

    // epilogue_z: off is exactly the old clamp (NaN passes through either way); on leaves z / clip max as it is.
    const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
    for (float z : {-1e6f, -3.5f, -0.0f, 0.0f, 0.25f, 1.0f, 1.0001f, 7e3f, inf, -inf, nan}) {
        check(same_bits(epilogue_z(z, false), std::min(std::max(z, 0.0f), 1.0f)), "off: the old clamp");
        check(same_bits(epilogue_z(z, true), z), "on: unclamped");
    }

    // Kelvin: the cull bit reaches the FF and VP state blocks only with the switch on and ZMIN_MAX_CONTROL = cull.
    for (int sw = 0; sw < 2; ++sw)
        for (std::uint32_t ctl : {0u, 1u, 0x11u}) {
            setenv("NGB_PGRAPH_ZCULL", sw ? "1" : "0", 1);
            const float want = sw && ctl == 1 ? 1.0f : 0.0f;
            for (int vp = 0; vp < 2; ++vp) {
                Rec r;
                ngbt_nv::Stream s = vp ? ngbt_nv::scene_vp_ops() : ngbt_nv::scene_ff_gpu_light();
                {
                    Kelvin k(r, &s.ram);
                    k.method(0x97, 0x1D78, ctl);
                    for (const auto& mp : s.m) k.method(0x97, mp.first, mp.second);
                }
                if (vp) check(r.vp > 0 && r.vp_w == want, "VP state viewport.w = cull bit");
                else check(r.ff > 0 && r.ff_w == want, "FF state viewport.w = cull bit");
            }
        }
    unsetenv("NGB_PGRAPH_ZCULL");

    if (const char* caps = std::getenv("NGB_PLANK_CAPTURES")) capture_check(caps);
    else std::printf("zcull: local-capture check SKIP (NGB_PLANK_CAPTURES unset)\n");

    if (failures) return 1;
    std::printf("zcull: OK\n");
    return 0;
}

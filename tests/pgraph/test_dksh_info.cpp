// SPDX-License-Identifier: GPL-3.0-or-later
// DKSH header reading and the queue scratch size (src/switch/gfx_dk/dksh_info.hpp), on synthetic headers.
#include "../../src/switch/gfx_dk/dk_cmd_mem.hpp"
#include "../../src/switch/gfx_dk/dk_experiments.hpp"
#include "../../src/switch/gfx_dk/dk_perf.hpp"
#include "../../src/switch/gfx_dk/dk_present_slots.hpp"
#include "../../src/switch/gfx_dk/dk_timestamp.hpp"
#include "../../src/switch/gfx_dk/dksh_info.hpp"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}

// A DKSH as uam lays it out: 24-byte header, one program header at 24, control padded to 256, then the code.
std::vector<unsigned char> make(std::uint32_t type, std::uint32_t gprs, std::uint32_t scratch, std::uint32_t code = 256) {
    std::vector<unsigned char> f(256 + code, 0);
    const std::uint32_t h[6] = {ngb::sw::dksh::kMagic, 24, 256, code, 24, 1};
    const std::uint32_t p[6] = {type, 0x80, gprs, 0, 0, scratch};
    std::memcpy(f.data(), h, sizeof h);
    std::memcpy(f.data() + 24, p, sizeof p);
    return f;
}
void put(std::vector<unsigned char>* f, std::size_t at, std::uint32_t v) { std::memcpy(f->data() + at, &v, 4); }
}  // namespace

int main() {
    using namespace ngb::sw::dksh;
    {
        const auto f = make(1, 64, 905 * 1024);
        const Info i = parse(f.data(), f.size());
        check(i.ok && i.type == 1 && i.gprs == 64 && i.scratch == 905u * 1024 && i.control_bytes == 256 && i.code_bytes == 256,
              "fields of a well-formed fragment program");
    }
    {
        const auto f = make(0, 32, 0);
        const Info i = parse(f.data(), f.size());
        check(i.ok && i.type == 0 && i.scratch == 0, "vertex program without scratch");
    }
    check(!parse(nullptr, 0).ok, "null");
    {
        auto f = make(1, 32, 0);
        check(!parse(f.data(), 20).ok, "shorter than the header");
        check(!parse(f.data(), f.size() - 1).ok, "code runs past the file");
        auto g = f;
        put(&g, 0, 0x12345678);
        check(!parse(g.data(), g.size()).ok, "bad magic");
        g = f;
        put(&g, 4, 32);
        check(!parse(g.data(), g.size()).ok, "bad header size");
        g = f;
        put(&g, 20, 0);
        check(!parse(g.data(), g.size()).ok, "no program");
        g = f;
        put(&g, 16, 250);
        check(!parse(g.data(), g.size()).ok, "program header past the control section");
        g = f;
        put(&g, 24, 9);
        check(!parse(g.data(), g.size()).ok, "unknown program type");
        g = f;
        put(&g, 24 + 8, 0);
        check(!parse(g.data(), g.size()).ok, "zero GPRs");
    }
    check(queue_scratch(0) == kDefaultScratch, "nothing needed: deko3d's default");
    check(queue_scratch(kDefaultScratch) == kDefaultScratch, "exactly the default");
    check(queue_scratch(kDefaultScratch + 1) == kDefaultScratch + kScratchAlign, "rounded up to the alignment");
    check(queue_scratch(22 * 1024 + 512) == 22 * 1024 + 512, "an aligned need is kept");
    check(queue_scratch(905 * 1024 + 7) % kScratchAlign == 0 && queue_scratch(905 * 1024 + 7) >= 905 * 1024 + 7, "large need");
    check(queue_scratch(0xFFFFFFFFu) % kScratchAlign == 0, "no overflow at the top");
    {
        namespace ts = ngb::sw::dkts;
        const std::uint64_t r[2] = {7, 384000000};
        check(ts::stamp(r) == 384000000, "timestamp word of a report");
        check(ts::elapsed_ms(0, 384000) > 0.62 && ts::elapsed_ms(0, 384000) < 0.63, "ticks to ms (625/384 ns)");
        check(ts::elapsed_ms(5, 5) == 0.0 && ts::elapsed_ms(9, 3) == 0.0, "not written: 0");
    }
    {
        // Command memory as DkNvRenderer uses it, on a fake command buffer that records like deko3d: slice 0 per list,
        // the add-mem callback asks for the next slice, the renderer flushes past the high-water mark before a draw.
        ngb::sw::CmdMemSlices m(16u << 20, 256u << 10, 48);
        std::uint32_t off = 0;
        check(m.used_slices() == 1 && !m.should_flush(), "a new list uses slice 0");
        const std::uint32_t per_draw = 760;   // bytes one draw records (the shim's ~5.1 MB / ~6.9k draws)
        std::uint64_t space = m.slice_bytes(), used = 0, flushes = 0;
        bool failed = false;
        for (int d = 0; d < 20000 && !failed; ++d) {
            if (m.should_flush()) {   // the renderer submits, clears, adds slice 0 again
                m.reset();
                space = m.slice_bytes();
                used = 0;
                ++flushes;
            }
            if (used + per_draw > space) {   // deko3d's callback
                if (!m.next(per_draw, &off)) failed = true;
                else if (off != (m.used_slices() - 1) * m.slice_bytes()) failed = true;
                used = 0;
            }
            used += per_draw;
        }
        check(!failed, "20k draws never run out of command memory");
        check(flushes > 0 && m.forced_flushes() == flushes, "lists past the high-water mark were flushed");
        check(m.peak_bytes() == 48ull * (256u << 10), "peak per list is the high-water mark");
        ngb::sw::CmdMemSlices small(1u << 20, 256u << 10, 99);
        check(small.next(100, &off) && off == (256u << 10) && small.next(100, &off) && small.next(100, &off) && !small.next(100, &off),
              "no slice past the block");
        check(!small.next((256u << 10) + 1, &off), "a request larger than a slice");
    }
    {
        // Present slots: a presenter three frames behind never has a held image overwritten; frames are dropped instead.
        ngb::sw::PresentSlots ps;
        std::uint64_t seq = 0, got = 0;
        int held[3];
        for (int k = 0; k < 3; ++k) {
            const int i = ps.acquire();
            check(i >= 0, "a free slot");
            ps.publish(i, ++seq);
            held[k] = ps.take(got, &got);
            check(held[k] == i && got == seq, "the presenter takes the newest");
        }
        check(ps.acquire() == -1, "all held: the snapshot is dropped");
        ps.release(held[0]);
        const int i = ps.acquire();
        check(i == held[0], "only the released slot is written");
        ps.publish(i, ++seq);
        const int j = ps.acquire();
        check(j == i, "a published frame nobody took is replaced by a newer one");
        ps.publish(j, ++seq);
        std::uint64_t s2 = 0;
        check(ps.take(got, &s2) == j && s2 == seq, "the newest frame is taken");
        check(ps.take(s2, &s2) == -1, "nothing newer");
        ps.release(j);
        const int k = ps.acquire();
        ps.publish(k, ++seq);
        check(!ps.hold(k, seq - 1), "a stale handle is not held");
        check(ps.hold(k, seq) && ps.acquire() != k, "a held slot is not written");
        ps.reset();
        check(ps.acquire() >= 0, "reset frees every slot");
    }
    {   // RC16 hang experiments (dk_experiments.hpp): off by default; each switch parsed, bad values ignored and named.
        using ngb::sw::DkExperiments;
        auto from = [](std::map<std::string, std::string> m) {
            return ngb::sw::dk_experiments_from([m](const char* k) -> const char* {
                auto it = m.find(k);
                return it == m.end() ? nullptr : it->second.c_str();
            });
        };
        const DkExperiments off = from({});
        check(!off.any() && off.line().empty() && off.error.empty(), "experiments: all off without variables");
        const DkExperiments b = from({{"NGB_DK_BISECT", "1"}});
        check(b.bisect == 4000 && b.bisect_ms == 500 && b.hang_probe_ms == 5000, "experiments: BISECT=1 is 4000 ops, 500 ms, probe 5 s");
        const DkExperiments b2 = from({{"NGB_DK_BISECT", "64"}, {"NGB_DK_BISECT_MS", "200"}, {"NGB_DK_HANG_PROBE_MS", "0"}});
        check(b2.bisect == 64 && b2.bisect_ms == 200 && b2.hang_probe_ms == 0, "experiments: BISECT=N, its timeout, probe off");
        const DkExperiments all = from({{"NGB_DK_SCRATCH_KB", "64"}, {"NGB_DK_QUEUE_CMD_KB", "1024"}, {"NGB_DK_MSAA1", "1"},
                                        {"NGB_DK_SCALE1", "1"}, {"NGB_DK_BARRIER", "full"}, {"NGB_DK_UBO_ALIGN", "1024"},
                                        {"NGB_DK_DESC_FLAGS", "gpu_uncached"}, {"NGB_DK_CMD_SLICE_KB", "128"}, {"NGB_DK_NODEPTH", "1"},
                                        {"NGB_DK_NOPACK", "1"}, {"NGB_DK_DRAW_LIMIT", "8"}, {"NGB_DK_PRESENT", "readback"}});
        check(all.scratch_kb == 64 && all.queue_kb == 1024 && all.msaa1 && all.scale1 && all.barrier == DkExperiments::kBarrierFull &&
                  all.ubo_align == 1024 && all.desc_mem == DkExperiments::kMemGpuUncached && all.cmd_slice_kb == 128 && all.nodepth &&
                  all.nopack && all.draw_limit == 8 && all.present_readback && all.error.empty(),
              "experiments: every switch parsed");
        check(all.line().find(" exp=scratch_kb:64,queue_kb:1024,cmd_slice_kb:128,msaa1,scale1,nodepth,nopack,barrier:full") == 0,
              "experiments: the exp= field lists them");
        const DkExperiments bad = from({{"NGB_DK_UBO_ALIGN", "300"}, {"NGB_DK_BARRIER", "most"}, {"NGB_DK_MSAA1", "yes"},
                                        {"NGB_DK_CMD_SLICE_KB", "130"}, {"NGB_DK_SCRATCH_KB", "x"}});
        check(!bad.any() && bad.error == "SCRATCH_KB+CMD_SLICE_KB+BARRIER+UBO_ALIGN" && bad.line() == " exp=ignored:" + bad.error,
              "experiments: bad values are ignored and named");
        check(from({{"NGB_DK_BARRIER", "upload"}}).barrier == DkExperiments::kBarrierUpload, "experiments: BARRIER=upload");
        const DkExperiments vpl = from({{"NGB_DK_VP", "lowmem"}});
        check(vpl.vp_lowmem && vpl.line() == " exp=vp:lowmem" && !from({{"NGB_DK_VP", "plain"}}).any() &&
                  from({{"NGB_DK_VP", "mid"}}).error == "VP",
              "experiments: NGB_DK_VP=plain|lowmem");
    }
    {   // DK_PERF (dk_perf.hpp): classes, per-flip averages, only classes with data listed
        using ngb::sw::DkPerf;
        using ngb::sw::DkPerfClass;
        check(ngb::sw::dk_perf_draw_class(2, false, false) == DkPerfClass::Vp && ngb::sw::dk_perf_draw_class(1, true, false) == DkPerfClass::FfBump &&
                  ngb::sw::dk_perf_draw_class(0, false, true) == DkPerfClass::PassShadow && ngb::sw::dk_perf_draw_class(2, true, true) == DkPerfClass::VpBump,
              "dk_perf: draw classes");
        DkPerf p;
        check(p.line().empty(), "dk_perf: nothing before a flip");
        p.add(DkPerfClass::Vp, 3.0, 40);
        p.add(DkPerfClass::Ff, 1.0, 10);
        p.add(DkPerfClass::Upload, 0.5, 0);
        p.flip();
        p.add(DkPerfClass::Vp, 5.0, 60);
        p.flip();
        p.overflow();
        const std::string l = p.line();
        check(l == "DK_PERF v=1 flips=2 gpu_ms=4.75 segs=2.0 overflow=1 ff=0.500/5.0 vp=4.000/50.0 upload=0.250/0.0", ("dk_perf: line " + l).c_str());
        p.reset();
        check(p.line().empty() && p.flips() == 0, "dk_perf: reset");
    }
    if (failures) return 1;
    std::printf("dksh_info: OK\n");
    return 0;
}

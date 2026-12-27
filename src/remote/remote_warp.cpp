#include "remote_warp.hpp"

#include <cstdlib>

#include "remote_toml.hpp"

namespace ngb::remote {
namespace {

bool parse_u32(const std::string& s, std::uint32_t* out) {
    if (s.empty()) return false;
    char* end = nullptr;
    const unsigned long long v = std::strtoull(s.c_str(), &end, 0);
    if (!end || *end || v > 0xFFFFFFFFull) return false;
    *out = static_cast<std::uint32_t>(v);
    return true;
}

}  // namespace

bool parse_warp_config(const std::string& text, WarpConfig* out, std::string* why) {
    WarpConfig c;
    std::string v;
    if (!toml_get(text, "warp.chapter_va", &v) || !parse_u32(v, &c.chapter_va) || !c.chapter_va)
        return *why = "warp.chapter_va missing or invalid", false;
    if (toml_get(text, "warp.area_va", &v) && (!parse_u32(v, &c.area_va) || !c.area_va))
        return *why = "warp.area_va invalid", false;
    if (toml_get(text, "warp.ret_va", &v) && !parse_u32(v, &c.ret_va)) return *why = "warp.ret_va invalid", false;
    if (toml_get(text, "warp.skip", &v) && !parse_u32(v, &c.skip)) return *why = "warp.skip invalid", false;
    if (toml_get(text, "warp.chapters", &v)) {
        std::uint32_t n = 0;
        if (!parse_u32(v, &n) || n < 1 || n > 255) return *why = "warp.chapters must be 1..255", false;
        c.chapters = static_cast<int>(n);
    }
    *out = c;
    return true;
}

bool WarpState::arm(int chapter, int area, std::string* why) {
    if (chapter < 1 || chapter > cfg_.chapters) return *why = "chapter must be 1.." + std::to_string(cfg_.chapters), false;
    if (area > 255) return *why = "area must be 0..255", false;
    if (area >= 0 && !cfg_.area_va) return *why = "area not configured", false;
    std::uint32_t p = 0x80000000u | (static_cast<std::uint32_t>(chapter) << 8);
    if (area >= 0) p |= 0x10000u | static_cast<std::uint32_t>(area);
    armed_.store(p, std::memory_order_release);
    return true;
}

std::string WarpState::status() const {
    const std::uint32_t p = armed_.load(std::memory_order_acquire);
    std::string s = (p & 0x80000000u) ? "armed chapter=" + std::to_string((p >> 8) & 0xFF) +
                                            ((p & 0x10000u) ? " area=" + std::to_string(p & 0xFF) : std::string(" area=saved"))
                                      : std::string("off");
    return s + " applied=" + std::to_string(applied_.load(std::memory_order_relaxed));
}

int WarpState::peek_chapter() const {
    const std::uint32_t p = armed_.load(std::memory_order_acquire);
    return (p & 0x80000000u) ? static_cast<int>((p >> 8) & 0xFF) : 0;
}

bool WarpState::apply(IGuestBytes& mem) {
    const std::uint32_t p = armed_.exchange(0, std::memory_order_acq_rel);
    if (!(p & 0x80000000u)) return false;
    const auto chapter0 = static_cast<std::uint8_t>(((p >> 8) & 0xFF) - 1);
    if (!mem.write8(cfg_.chapter_va, chapter0)) return false;
    if ((p & 0x10000u) && !mem.write8(cfg_.area_va, static_cast<std::uint8_t>(p & 0xFF))) return false;
    applied_.fetch_add(1, std::memory_order_relaxed);
    return true;
}

}  // namespace ngb::remote

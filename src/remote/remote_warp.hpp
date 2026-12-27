// ngb-remote WARP <chapter> [area] (RC16 V6): arm a chapter jump that the game performs itself on its next save load.
// Generic and data-free: every guest address comes from a LOCAL annotations file (never the repository, ADR 0001 Q3),
// read with parse_warp_config. Without that file WARP answers "ERR warp not configured".
//
// How it works: the runtime calls WarpState::apply at the title's save-load commit point (an annotated hook). When a
// warp is armed, apply rewrites the chapter (and area) bytes of the loaded save image before the game copies them into
// its globals, so the chapter transition, loading and state setup are the game's own code path. A warp is one-shot:
// it disarms after it was applied. Pure (no I/O, no threads besides the atomics); host-testable.
#pragma once

#include <atomic>
#include <cstdint>
#include <string>

namespace ngb::remote {

// [warp] keys of the local annotations file (TOML, integers as 0x... or decimal):
//   chapter_va = <guest VA of the 0-based chapter byte in the loaded save image>
//   area_va    = <guest VA of the area/checkpoint byte>          (optional)
//   chapters   = <number of chapters>                             (optional, default 16)
struct WarpConfig {
    std::uint32_t chapter_va = 0;
    std::uint32_t area_va = 0;   // 0 = not configured: WARP with an area is refused
    int chapters = 16;
};

bool parse_warp_config(const std::string& toml_text, WarpConfig* out, std::string* why);

// Guest memory as the warp sees it (the runtime adapts its guest window).
class IGuestBytes {
  public:
    virtual ~IGuestBytes() = default;
    virtual bool write8(std::uint32_t va, std::uint8_t v) = 0;
};

class WarpState {
  public:
    explicit WarpState(WarpConfig c) : cfg_(c) {}
    // chapter is 1-based (as the game shows it); area < 0 = leave the area as saved.
    bool arm(int chapter, int area, std::string* why);
    void disarm() { armed_.store(0, std::memory_order_release); }
    // "off" or "armed chapter=N area=A"; "applied=K" counts the warps done this session.
    std::string status() const;
    // At the save-load commit point. True when a warp was applied (and is now disarmed).
    bool apply(IGuestBytes& mem);

  private:
    // packed: bit 31 armed, bits 8..15 chapter (1-based), bits 0..7 area, bit 16 area set
    WarpConfig cfg_;
    std::atomic<std::uint32_t> armed_{0};
    std::atomic<std::uint32_t> applied_{0};
};

}  // namespace ngb::remote

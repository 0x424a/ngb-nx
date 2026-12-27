// SPDX-License-Identifier: GPL-3.0-or-later
// C shim over the repo's own converters (src/gfx/nv_texture.cpp, src/platform/adpcm_xbox.cpp) for ngb_asset_audit.py
// (ctypes). Built by the tool itself: c++ -shared -std=c++17 nvtex_shim.cpp ../../src/gfx/nv_texture.cpp ... No game data.
#include <cstdint>
#include <vector>

#include "../../src/gfx/nv_texture.hpp"
#include "../../src/platform/adpcm_xbox.hpp"

extern "C" {

// Returns 1 when the format is known. Out: swizzled, linear, compressed, bytes per texel (or per 4x4 block).
int nvt_info(unsigned f, int* swz, int* lin, int* cmp, int* bpt) {
    const auto i = ngb::gfx::nv_tex_format_info(f);
    *swz = i.swizzled; *lin = i.linear; *cmp = i.compressed; *bpt = i.bytes_per_texel;
    return i.known;
}

std::uint64_t nvt_bytes(unsigned f, int w, int h, int pitch) { return ngb::gfx::nv_tex_bytes(f, w, h, pitch); }

// Decodes level 0 of the image at src through nv_tex_decode (palette: a synthetic 256-entry ramp for the indexed
// format). Returns 1 on success; *nonzero = number of non-zero RGBA bytes (0 = an all-transparent-black image).
int nvt_decode(unsigned f, const std::uint8_t* src, std::uint64_t len, int w, int h, int pitch, std::uint64_t* nonzero) {
    std::uint8_t pal[256 * 4];
    for (int i = 0; i < 256 * 4; ++i) pal[i] = static_cast<std::uint8_t>(i * 7 + 1);
    std::vector<std::uint8_t> out;
    if (!ngb::gfx::nv_tex_decode(f, src, len, w, h, pitch, &out, pal, 256)) return 0;
    std::uint64_t nz = 0;
    for (auto b : out) nz += b != 0;
    *nonzero = nz;
    return 1;
}

// Xbox ADPCM: whole blocks decoded through xadpcm_decode; returns frames (interleaved s16 pairs/frames per channel).
std::uint64_t nvt_xadpcm(const std::uint8_t* d, std::uint64_t len, int channels, int* clipped) {
    std::vector<std::int16_t> out;
    const auto n = ngb::platform::xadpcm_decode(d, len, channels, out);
    int c = 0;
    for (auto s : out) c += (s == 32767 || s == -32768);
    *clipped = c;
    return n;
}

}

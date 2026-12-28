// SPDX-License-Identifier: GPL-3.0-or-later
// Crash-loop guard for the deko3d renderer (RC13 Renderer row; RC16: deko3d is the default, Vulkan the fallback). A marker
// file lives from just before deko3d opens until the first game frame is on screen (or a clean exit). A launch that finds
// the marker still there knows the previous deko3d launch ended early (crash, kill, power loss) and must not choose it
// again. Pure file operations: the caller decides what to fall back to and rewrites its own settings. arm() only when deko3d
// is about to open (Vulkan, the fallback, is never guarded).
//
// RC16 one-launch recovery, no menu needed (docs/architecture/SETTINGS.md "Renderer recovery"):
//   - hold L+R (without Minus: L+R+Minus is the overclock skip) while the game starts, or
//   - put an empty file named "force-vulkan" next to the NRO or in sdmc:/switch/ngb-switch/.
// That launch uses Vulkan and changes no setting. The file is CONSUMED (deleted) when read, so the next launch is normal.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace ngb::platform {

class RendererGuard {
public:
    explicit RendererGuard(std::string marker_path) : path_(std::move(marker_path)) {}
    // True (once) when the marker of an earlier launch is still there; the marker is consumed.
    bool previous_launch_crashed();
    // Whether the marker is there, without touching it (the front end decides first, see decide_renderer).
    bool marker_present() const;
    // Writes the marker. Call right before the experimental backend opens. False when it cannot be written (the launch goes on
    // unguarded).
    bool arm();
    // Removes the marker: the first game frame was shown, or the launch ended by plan. Safe to call any time, any number of times.
    void disarm();
    bool armed() const { return armed_; }

private:
    std::string path_;
    bool armed_ = false;
};

// Which renderer this launch opens, from what asked for it and whether the last deko3d launch ended early. Pure: the front end
// applies it. `env` is NGB_GFX_BACKEND ("" or null: not set), `settings_deko3d` is Settings > Graphics > Renderer, `marker` is
// RendererGuard::marker_present().
//   - deko3d is wanted when env says "deko3d", or env is unset and the setting says deko3d; env "vulkan" (or anything else) wins.
//   - wanted and the marker is there: Vulkan this time (fell_back). If the env asked for it (env_ignored) the marker STAYS, so every
//     boot keeps ignoring the override until the line is removed (no crash on alternate boots); if the setting asked, the marker is
//     consumed and the front end rewrites the setting to Vulkan.
//   - wanted and no marker: open deko3d guarded (the front end arms the marker before it opens).
//   - not wanted: a stale marker is consumed.
struct RendererDecision {
    bool deko3d = false;         // open deko3d
    bool guarded = false;        // arm the marker before opening it
    bool fell_back = false;      // wanted deko3d but the last launch with it ended early: Vulkan this time
    bool env_ignored = false;    // ... and the env override asked for it: ignored for this boot
    bool consume_marker = false; // remove the marker now (RendererGuard::previous_launch_crashed())
};
// The force-vulkan file name (one launch, consumed).
constexpr const char* kForceVulkanFile = "force-vulkan";
// Looks for the file in each folder in turn; deletes every copy it finds and returns true when there was one.
bool consume_force_vulkan(const std::vector<std::string>& folders);
// L+R held at boot, without Minus (L+R+Minus skips the remembered overclock instead).
inline bool force_vulkan_chord(bool l, bool r, bool minus) { return l && r && !minus; }

// Where the renderer of this launch came from, for the boot line (renderer_boot_line).
enum class RendererSource { Default, Settings, Env, Fallback, ForceFile, ForceChord, NotBuilt };
// "renderer=deko3d(default)", "renderer=vulkan(settings)", ... Whole literals, so a package guard can find them in the NRO.
inline const char* renderer_boot_line(bool deko3d, RendererSource src) {
    switch (src) {
        case RendererSource::Default: return deko3d ? "renderer=deko3d(default)" : "renderer=vulkan(default)";
        case RendererSource::Settings: return deko3d ? "renderer=deko3d(settings)" : "renderer=vulkan(settings)";
        case RendererSource::Env: return deko3d ? "renderer=deko3d(env)" : "renderer=vulkan(env)";
        case RendererSource::Fallback: return "renderer=vulkan(fallback)";
        case RendererSource::ForceFile: return "renderer=vulkan(force-file)";
        case RendererSource::ForceChord: return "renderer=vulkan(L+R)";
        case RendererSource::NotBuilt: return "renderer=vulkan(not-built)";
    }
    return "renderer=vulkan(default)";
}

// The source of a launch's renderer from what decided it (pure; the front end passes what it knows).
//   forced_file / forced_chord: the one-launch recovery; fell_back: decide_renderer fell back, or deko3d did not open;
//   env_set: NGB_GFX_BACKEND chose; explicit: the settings file named the renderer; built: deko3d is in this build.
inline RendererSource renderer_source(bool deko3d_open, bool forced_file, bool forced_chord, bool fell_back, bool env_set,
                                      bool explicit_setting, bool wanted_deko3d, bool built) {
    if (forced_chord) return RendererSource::ForceChord;
    if (forced_file) return RendererSource::ForceFile;
    if (fell_back) return RendererSource::Fallback;
    if (env_set) return RendererSource::Env;
    if (wanted_deko3d && !built) return RendererSource::NotBuilt;
    (void)deko3d_open;
    return explicit_setting ? RendererSource::Settings : RendererSource::Default;
}

// RC16: a deko3d that starts but shows nothing (the RC15 console: an all-black screen) is a failure too. Fed once a second
// while deko3d presents; trips once, then the front end falls back as for a crash (settings to Vulkan, a notice).
//   - the boot present check (a known pattern presented and read back) failed: trips at once;
//   - no image presented at all for kNoPresentMs after the presenter opened;
//   - game frames are shown but every sampled presented image is black for kBlackMs after the first one.
// One sample that is not black clears it for good (the picture works; the crash guard's marker can go).
class BlackScreenGuard {
public:
    // kNoGameFrameMs: presents happen (the boot screen) but no game frame was shown at all (the RC15 console run: the GPU
    // never completed a flip). The Vulkan FirstDraw takes 11-13 s on the console (RC12/RC15 logs), so 45 s is a failure.
    static constexpr double kNoPresentMs = 20000, kBlackMs = 30000, kNoGameFrameMs = 45000;
    enum class Verdict { Watching, Clear, Tripped };
    // The boot present check: false trips (`why` is its reason).
    Verdict present_check(bool pass, const std::string& why) {
        if (v_ == Verdict::Watching && !pass) trip("present check: " + why);
        return v_;
    }
    // now_ms since the presenter opened; presents: images queued so far; game_frames: renderer frames shown so far;
    // sampled/black: whether a presented image was read back this time, and whether it was black (sampled false: the
    // readback is not available, nothing is concluded from the picture).
    Verdict feed(double now_ms, std::uint64_t presents, std::uint64_t game_frames, bool sampled, bool black) {
        if (v_ != Verdict::Watching) return v_;
        if (presents == 0) {
            if (now_ms >= kNoPresentMs) trip("no image presented");
            return v_;
        }
        if (game_frames == 0) {
            if (now_ms >= kNoGameFrameMs) trip("no game frame shown");
            return v_;
        }
        if (!sampled) return v_;
        if (!black) {
            v_ = Verdict::Clear;
            return v_;
        }
        if (first_black_ms_ < 0) first_black_ms_ = now_ms;
        if (now_ms - first_black_ms_ >= kBlackMs) trip("every presented game frame is black");
        return v_;
    }
    Verdict verdict() const { return v_; }
    const std::string& reason() const { return why_; }

private:
    void trip(const std::string& why) {
        v_ = Verdict::Tripped;
        why_ = why;
    }
    Verdict v_ = Verdict::Watching;
    double first_black_ms_ = -1;
    std::string why_;
};

// What a tripped black-screen guard does next. Always: the setting goes to Vulkan first. Then the notice is drawn through
// the framebuffer presenter (deko3d's picture is the thing that is broken) for kBlackNoticeMs, and the run exits; a homebrew
// launch (the loader can start this NRO again) chain-loads into Vulkan, an installed title (NSP: no chain-load) closes
// and the notice says to start it again.
enum class BlackFallbackExit { ChainLoad, CloseToHome };
inline BlackFallbackExit black_fallback_exit(bool can_chain_load) {
    return can_chain_load ? BlackFallbackExit::ChainLoad : BlackFallbackExit::CloseToHome;
}
constexpr double kBlackNoticeMs = 6000;
inline const char* black_fallback_notice(BlackFallbackExit e) {
    return e == BlackFallbackExit::ChainLoad ? "deko3d showed no picture. Restarting with Vulkan..."
                                             : "deko3d showed no picture. Vulkan is set: start the game again.";
}

// RC16.1: any deko3d failure ends like the black-screen guard (settings to Vulkan, a notice, a clean exit), not just a black picture:
// the RC16 console runs lost the GPU 3.3 s after the first game frame (fence timeout, queue hang) and ended black with no Vulkan
// fallback saved. And deko3d only counts as healthy after kDekoHealthyFrames presented game frames; until then the crash marker
// stays, so a crash or a kill before that makes the next start fall back to Vulkan.
constexpr std::uint64_t kDekoHealthyFrames = 300;
inline bool deko_healthy(std::uint64_t presented_game_frames) { return presented_game_frames >= kDekoHealthyFrames; }
enum class DekoFailKind { NoPicture, GpuLost };
// Whether a failure of the running renderer is deko3d's (and so ends through the fallback exit). `deko3d_running`: the deko3d
// renderer is the one in use this launch; `already_exiting`: the fallback exit was already taken; `bisect_chain`: the DK-BISECT
// chain runs (platform/dk_bisect.hpp): it records the failure and relaunches itself, and never writes the settings.
inline bool deko_failure_exits(bool deko3d_running, bool already_exiting, bool bisect_chain = false) {
    return deko3d_running && !already_exiting && !bisect_chain;
}
inline const char* deko_fail_notice(DekoFailKind k, BlackFallbackExit e) {
    if (k == DekoFailKind::NoPicture) return black_fallback_notice(e);
    return e == BlackFallbackExit::ChainLoad ? "deko3d stopped (GPU hang). Restarting with Vulkan..."
                                             : "deko3d stopped (GPU hang). Vulkan is set: start the game again.";
}
inline std::string deko_fail_why(DekoFailKind k, const std::string& reason) {
    return std::string(k == DekoFailKind::NoPicture ? "deko3d shows no picture: " : "deko3d stopped: ") + reason;
}

// A presented image is black when no sampled pixel (a sparse grid) has a channel above `level`. rgba: tightly packed.
inline bool image_is_black(const std::uint8_t* rgba, int w, int h, int level = 8) {
    if (!rgba || w <= 0 || h <= 0) return true;
    for (int gy = 1; gy < 16; ++gy)
        for (int gx = 1; gx < 16; ++gx) {
            const std::size_t i = (static_cast<std::size_t>(h * gy / 16) * static_cast<std::size_t>(w) + static_cast<std::size_t>(w * gx / 16)) * 4;
            if (rgba[i] > level || rgba[i + 1] > level || rgba[i + 2] > level) return false;
        }
    return true;
}

inline RendererDecision decide_renderer(const char* env, bool settings_deko3d, bool marker) {
    RendererDecision d;
    const bool env_set = env && *env;
    const bool env_dk = env_set && std::string(env) == "deko3d";
    const bool wanted = env_set ? env_dk : settings_deko3d;
    if (!wanted) {
        d.consume_marker = marker;
        return d;
    }
    if (marker) {
        d.fell_back = true;
        d.env_ignored = env_dk;
        d.consume_marker = !env_dk;
        return d;
    }
    d.deko3d = true;
    d.guarded = true;
    return d;
}

}  // namespace ngb::platform

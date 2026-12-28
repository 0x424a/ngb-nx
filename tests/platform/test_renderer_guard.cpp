// SPDX-License-Identifier: GPL-3.0-or-later
// The crash-loop guard for an experimental renderer (src/platform/renderer_guard.hpp).
#define NGB_TEST_NAME "platform_renderer_guard"
#include "check.hpp"

#include <cstdio>
#include <string>
#include <vector>
#include <sys/stat.h>
#include <unistd.h>

#include "../../src/platform/renderer_guard.hpp"

using ngb::platform::RendererGuard;
using ngb::platform::RendererDecision;
using ngb::platform::decide_renderer;

static bool exists(const std::string& p) { return access(p.c_str(), F_OK) == 0; }

TEST(a_launch_that_reaches_the_first_frame_leaves_nothing_behind) {
    const std::string path = "renderer_guard_test.marker";
    std::remove(path.c_str());
    {
        RendererGuard g(path);
        CHECK(!g.previous_launch_crashed());
        CHECK(g.arm() && g.armed() && exists(path));
        g.disarm();   // first game frame
        CHECK(!g.armed() && !exists(path));
        g.disarm();   // idempotent
    }
    RendererGuard next(path);
    CHECK(!next.previous_launch_crashed());
}

TEST(a_launch_that_ends_early_is_seen_once_by_the_next_one) {
    const std::string path = "renderer_guard_test.marker";
    std::remove(path.c_str());
    {
        RendererGuard g(path);
        CHECK(g.arm());
        // crash: no disarm, no destructor work
    }
    RendererGuard next(path);
    CHECK(next.previous_launch_crashed());     // fall back this time
    CHECK(!exists(path));                       // consumed: the launch after that may try again
    CHECK(!next.previous_launch_crashed());
    std::remove(path.c_str());
}

TEST(disarm_without_arm_does_not_touch_another_launchs_marker) {
    const std::string path = "renderer_guard_test.marker";
    std::remove(path.c_str());
    RendererGuard owner(path);
    CHECK(owner.arm());
    RendererGuard bystander(path);   // a Vulkan launch never armed: its disarm must not delete the marker
    bystander.disarm();
    CHECK(exists(path));
    owner.disarm();
    CHECK(!exists(path));
}

TEST(an_unwritable_marker_path_runs_unguarded) {
    RendererGuard g("/nonexistent-dir-ngb/marker");
    CHECK(!g.arm() && !g.armed());
    g.disarm();
    CHECK(!g.previous_launch_crashed());
}

// decide_renderer: the guard covers deko3d however it was asked for, and an env override cannot cause a crash loop.
TEST(decide_renderer_default_is_vulkan_and_unguarded) {
    const RendererDecision d = decide_renderer(nullptr, false, false);
    CHECK(!d.deko3d && !d.guarded && !d.fell_back && !d.consume_marker);
    CHECK(!decide_renderer("", false, false).deko3d);
    const RendererDecision v = decide_renderer("vulkan", true, false);   // the env wins over the setting
    CHECK(!v.deko3d && !v.guarded && !v.fell_back);
}

TEST(decide_renderer_deko3d_from_the_setting_or_the_env_is_guarded) {
    const RendererDecision s = decide_renderer(nullptr, true, false);
    CHECK(s.deko3d && s.guarded && !s.fell_back);
    const RendererDecision e = decide_renderer("deko3d", false, false);
    CHECK(e.deko3d && e.guarded && !e.fell_back);   // the env asks: the same marker protects the boot
}

TEST(decide_renderer_after_a_crash_goes_back_to_vulkan_for_setting_and_env) {
    const RendererDecision s = decide_renderer(nullptr, true, true);   // setting asked, last launch ended early
    CHECK(!s.deko3d && !s.guarded && s.fell_back && !s.env_ignored && s.consume_marker);   // consumed: the settings are rewritten
    const RendererDecision e = decide_renderer("deko3d", false, true);   // env asked
    CHECK(!e.deko3d && !e.guarded && e.fell_back && e.env_ignored);
    CHECK(!e.consume_marker);   // kept: the next boot ignores the env again instead of crashing on alternate boots
    const RendererDecision both = decide_renderer("deko3d", true, true);
    CHECK(both.fell_back && both.env_ignored && !both.consume_marker && !both.deko3d);
}

TEST(decide_renderer_a_stale_marker_is_cleaned_when_deko3d_is_no_longer_wanted) {
    const RendererDecision a = decide_renderer("vulkan", true, true);
    CHECK(!a.deko3d && !a.fell_back && a.consume_marker);
    const RendererDecision b = decide_renderer(nullptr, false, true);
    CHECK(!b.deko3d && !b.fell_back && b.consume_marker);
}

TEST(marker_present_does_not_consume_it) {
    const std::string path = "renderer_guard_test.marker";
    std::remove(path.c_str());
    RendererGuard g(path);
    CHECK(!g.marker_present());
    CHECK(g.arm() && g.marker_present() && g.marker_present() && exists(path));
    RendererGuard next(path);
    CHECK(next.marker_present() && next.previous_launch_crashed() && !next.marker_present());
}

// RC16: deko3d is the default; the one-launch recovery and the boot line.
TEST(force_vulkan_file_is_consumed_after_one_launch) {
    using ngb::platform::consume_force_vulkan;
    const std::string a = "rg_force_a", b = "rg_force_b";
    for (const std::string& d : {a, b}) {
        std::remove((d + "/force-vulkan").c_str());
        mkdir(d.c_str(), 0777);
    }
    CHECK(!consume_force_vulkan({a, b}));           // nothing there: a normal launch
    std::fclose(std::fopen((b + "/force-vulkan").c_str(), "wb"));
    CHECK(consume_force_vulkan({a, b}));            // found next to the NRO or in the root
    CHECK(!exists(b + "/force-vulkan"));            // consumed
    CHECK(!consume_force_vulkan({a, b}));           // the next launch is normal again
    std::fclose(std::fopen((a + "/force-vulkan").c_str(), "wb"));
    std::fclose(std::fopen((b + "/force-vulkan").c_str(), "wb"));
    CHECK(consume_force_vulkan({a, "", b}));        // every copy goes
    CHECK(!exists(a + "/force-vulkan") && !exists(b + "/force-vulkan"));
    for (const std::string& d : {a, b}) rmdir(d.c_str());
}

TEST(force_vulkan_chord_is_l_plus_r_without_minus) {
    using ngb::platform::force_vulkan_chord;
    CHECK(force_vulkan_chord(true, true, false));
    CHECK(!force_vulkan_chord(true, true, true));    // L+R+Minus: the overclock skip
    CHECK(!force_vulkan_chord(true, false, false));
    CHECK(!force_vulkan_chord(false, true, false));
}

TEST(boot_line_names_the_renderer_and_its_source) {
    using ngb::platform::RendererSource;
    using ngb::platform::renderer_boot_line;
    using ngb::platform::renderer_source;
    // A fresh install: deko3d by default (the RC16 package guard looks for this literal).
    CHECK(std::string(renderer_boot_line(true, renderer_source(true, false, false, false, false, false, true, true))) ==
          "renderer=deko3d(default)");
    CHECK(std::string(renderer_boot_line(true, renderer_source(true, false, false, false, false, true, true, true))) ==
          "renderer=deko3d(settings)");
    CHECK(std::string(renderer_boot_line(false, renderer_source(false, false, false, false, false, true, false, true))) ==
          "renderer=vulkan(settings)");
    CHECK(std::string(renderer_boot_line(false, renderer_source(false, false, false, true, false, false, true, true))) ==
          "renderer=vulkan(fallback)");
    CHECK(std::string(renderer_boot_line(false, renderer_source(false, true, false, false, false, false, true, true))) ==
          "renderer=vulkan(force-file)");
    CHECK(std::string(renderer_boot_line(false, renderer_source(false, false, true, false, false, false, true, true))) ==
          "renderer=vulkan(L+R)");
    CHECK(std::string(renderer_boot_line(false, renderer_source(false, false, false, false, true, false, false, true))) ==
          "renderer=vulkan(env)");
    CHECK(std::string(renderer_boot_line(false, renderer_source(false, false, false, false, false, false, true, false))) ==
          "renderer=vulkan(not-built)");
    // The recovery wins over everything else, a fallback over the env.
    CHECK(renderer_source(false, true, true, true, true, true, true, true) == RendererSource::ForceChord);
    CHECK(renderer_source(false, false, false, true, true, true, true, true) == RendererSource::Fallback);
}

TEST(default_deko3d_from_settings_is_guarded_and_crash_loop_falls_back) {
    // RC16: no env, the settings default says deko3d: guarded.
    RendererDecision d = decide_renderer(nullptr, true, false);
    CHECK(d.deko3d && d.guarded && !d.fell_back);
    // The last deko3d launch ended before the first frame (marker left): Vulkan, the marker consumed, settings rewritten
    // by the caller; the launch after that one finds no marker and stays on Vulkan through the rewritten setting.
    d = decide_renderer(nullptr, true, true);
    CHECK(!d.deko3d && d.fell_back && d.consume_marker && !d.env_ignored);
    d = decide_renderer(nullptr, false, false);
    CHECK(!d.deko3d && !d.fell_back && !d.consume_marker);
}

// RC16: the black-screen guard.
TEST(black_screen_guard_trips_on_a_failed_present_check) {
    ngb::platform::BlackScreenGuard g;
    CHECK(g.present_check(false, "the presented image reads all black") == ngb::platform::BlackScreenGuard::Verdict::Tripped);
    CHECK(g.reason().find("all black") != std::string::npos);
    ngb::platform::BlackScreenGuard ok;
    CHECK(ok.present_check(true, "") == ngb::platform::BlackScreenGuard::Verdict::Watching);
}

TEST(black_screen_guard_no_present_and_black_frames) {
    using V = ngb::platform::BlackScreenGuard::Verdict;
    ngb::platform::BlackScreenGuard np;
    CHECK(np.feed(5000, 0, 0, false, false) == V::Watching);
    CHECK(np.feed(20000, 0, 0, false, false) == V::Tripped && np.reason() == "no image presented");
    // Black game frames for 30 s after the first sample: tripped; boot-screen presents before game frames do not count.
    ngb::platform::BlackScreenGuard bk;
    CHECK(bk.feed(1000, 50, 0, true, true) == V::Watching);
    for (int t = 2000; t < 31000; t += 1000) CHECK(bk.feed(t, 100, 10, true, true) == V::Watching);
    CHECK(bk.feed(32000, 200, 900, true, true) == V::Tripped);
    // One picture that is not black clears it for good.
    ngb::platform::BlackScreenGuard cl;
    CHECK(cl.feed(1000, 50, 10, true, true) == V::Watching);
    CHECK(cl.feed(2000, 60, 20, true, false) == V::Clear);
    CHECK(cl.feed(90000, 60, 20, true, true) == V::Clear);
    // No readback (framebuffer presenter): nothing concluded from the picture.
    ngb::platform::BlackScreenGuard nr;
    CHECK(nr.feed(90000, 500, 500, false, true) == V::Watching);
}

TEST(image_is_black_samples_a_grid) {
    using ngb::platform::image_is_black;
    std::vector<std::uint8_t> img(64 * 48 * 4, 0);
    CHECK(image_is_black(img.data(), 64, 48));
    for (std::size_t i = 0; i < img.size(); i += 4) img[i + 1] = 6;   // near black (dark noise) still counts as black
    CHECK(image_is_black(img.data(), 64, 48));
    const std::size_t at = (static_cast<std::size_t>(48 / 2) * 64 + 64 / 2) * 4;   // a lit pixel on the grid
    img[at] = 200;
    CHECK(!image_is_black(img.data(), 64, 48));
    CHECK(image_is_black(nullptr, 0, 0));
}

TEST(black_screen_fallback_exit_nro_chain_loads_nsp_closes_with_a_notice) {
    using ngb::platform::BlackFallbackExit;
    using ngb::platform::black_fallback_exit;
    using ngb::platform::black_fallback_notice;
    // Homebrew loader (next load available): restart straight into Vulkan.
    CHECK(black_fallback_exit(true) == BlackFallbackExit::ChainLoad);
    CHECK(std::string(black_fallback_notice(BlackFallbackExit::ChainLoad)).find("Restarting with Vulkan") != std::string::npos);
    // Installed title (NSP: no chain-load): the setting is already Vulkan, the run closes, the notice says to start again.
    CHECK(black_fallback_exit(false) == BlackFallbackExit::CloseToHome);
    CHECK(std::string(black_fallback_notice(BlackFallbackExit::CloseToHome)).find("start the game again") != std::string::npos);
    CHECK(ngb::platform::kBlackNoticeMs >= 3000);   // long enough to read
}

TEST(black_screen_guard_trips_when_no_game_frame_ever_shows) {
    // The RC15 console run: the boot screen presented, the GPU never completed a flip (no game frame in 60 s).
    using V = ngb::platform::BlackScreenGuard::Verdict;
    ngb::platform::BlackScreenGuard g;
    CHECK(g.feed(12000, 700, 0, false, false) == V::Watching);   // a normal FirstDraw takes 11-13 s
    CHECK(g.feed(44000, 2600, 0, false, false) == V::Watching);
    CHECK(g.feed(45000, 2700, 0, false, false) == V::Tripped && g.reason() == "no game frame shown");
}

// RC16.1: deko3d is healthy only after kDekoHealthyFrames presented game frames; any deko3d failure ends through the fallback exit.
TEST(rc16_1_deko3d_is_healthy_only_after_300_presented_game_frames) {
    using ngb::platform::deko_healthy;
    using ngb::platform::kDekoHealthyFrames;
    CHECK(kDekoHealthyFrames == 300);
    CHECK(!deko_healthy(0) && !deko_healthy(1) && !deko_healthy(299));
    CHECK(deko_healthy(300) && deko_healthy(301) && deko_healthy(100000));
}

TEST(rc16_1_a_fence_timeout_after_frame_1_keeps_the_marker_and_falls_back) {
    // The RC16 console run: marker armed, game frame 1 shown, the GPU stops 3.3 s later. The marker is still there (not healthy), so even a
    // kill at that point makes the next start choose Vulkan; and the failure itself ends through the fallback exit.
    const std::string path = "rg_frame1_marker";
    std::remove(path.c_str());
    RendererGuard g(path);
    CHECK(g.arm() && g.armed());
    std::uint64_t shown = 1;   // frame 1 presented
    if (ngb::platform::deko_healthy(shown)) g.disarm();   // what the front end does each half second
    CHECK(g.armed() && exists(path));
    CHECK(ngb::platform::deko_failure_exits(true, false));   // GPU lost while deko3d runs: the fallback exit acts
    const RendererDecision next = decide_renderer(nullptr, true, RendererGuard(path).marker_present());
    CHECK(!next.deko3d && next.fell_back && next.consume_marker);   // the next start is Vulkan even if the exit never completed
    std::remove(path.c_str());
}

TEST(rc16_1_a_hang_at_frame_299_still_counts_as_failed_and_300_is_healthy) {
    const std::string path = "rg_frame299_marker";
    std::remove(path.c_str());
    {
        RendererGuard g(path);
        CHECK(g.arm());
        for (std::uint64_t shown : {1ull, 150ull, 299ull})
            if (ngb::platform::deko_healthy(shown)) g.disarm();
        CHECK(g.armed() && exists(path));   // hung at 299: still guarded
    }
    {
        RendererGuard g(path);   // a healthy launch: 300 frames clears it
        CHECK(g.arm());
        for (std::uint64_t shown : {1ull, 299ull, 300ull})
            if (ngb::platform::deko_healthy(shown)) g.disarm();
        CHECK(!g.armed() && !exists(path));
        const RendererDecision next = decide_renderer(nullptr, true, RendererGuard(path).marker_present());
        CHECK(next.deko3d && next.guarded && !next.fell_back);   // stays on deko3d
    }
    std::remove(path.c_str());
}

TEST(rc16_1_failure_exit_is_taken_once_and_only_for_deko3d) {
    using namespace ngb::platform;
    CHECK(deko_failure_exits(true, false) && !deko_failure_exits(true, true) && !deko_failure_exits(false, false));   // Vulkan failures keep their own recovery
    CHECK(!deko_failure_exits(true, false, true));   // DK-BISECT chain: no fallback exit, no settings write (the chain records it)
    const std::string why = deko_fail_why(DekoFailKind::GpuLost, "GPU fence wait timed out (3000 ms)");
    CHECK(why == "deko3d stopped: GPU fence wait timed out (3000 ms)");
    CHECK(deko_fail_why(DekoFailKind::NoPicture, "x") == "deko3d shows no picture: x");
    CHECK(std::string(deko_fail_notice(DekoFailKind::GpuLost, BlackFallbackExit::ChainLoad)).find("Restarting with Vulkan") != std::string::npos);
    CHECK(std::string(deko_fail_notice(DekoFailKind::GpuLost, BlackFallbackExit::CloseToHome)).find("start the game again") != std::string::npos);
    CHECK(std::string(deko_fail_notice(DekoFailKind::NoPicture, BlackFallbackExit::CloseToHome)) == black_fallback_notice(BlackFallbackExit::CloseToHome));
}

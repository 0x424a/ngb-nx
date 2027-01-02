// SPDX-License-Identifier: GPL-3.0-or-later
// What limited a game frame, and the period summary (frame_split.hpp).
#include "check.hpp"
#include "frame_split.hpp"

using namespace ngb::platform;

namespace {
FrameParts parts(double ms, double guest, double render, double gpu, double wait) {
    FrameParts p;
    p.ms = ms, p.guest_cpu = guest, p.render_cpu = render, p.gpu = gpu, p.present_wait = wait;
    return p;
}
}  // namespace

TEST(limit_rule) {
    CHECK(frame_limit(parts(33.3, 20, 10, 25, 8)) == FrameLimit::Present);    // time to spare: nothing was too slow
    CHECK(frame_limit(parts(40, 38, 10, 25, 0)) == FrameLimit::Cpu);
    CHECK(frame_limit(parts(40, 10, 39, 25, 1)) == FrameLimit::Cpu);          // the render thread is CPU too
    CHECK(frame_limit(parts(40, 15, 10, 39, 0)) == FrameLimit::Gpu);
    CHECK(frame_limit(parts(400, 15, 10, 30, 0)) == FrameLimit::Other);       // a file read, for example
    CHECK(frame_limit(parts(40, -1, -1, 39, 0)) == FrameLimit::Gpu);          // no CPU times from the system
}

TEST(summary_and_reset) {
    FrameSplit s;
    for (int i = 1; i <= 100; ++i) s.add(parts(i, i * 0.9, 1, 2, 0));
    CHECK(s.take() == "frames=100 ms=51.0/96.0/100.0 guest_cpu=45.9/86.4/90.0 render_cpu=1.0/1.0/1.0 gpu=2.0/2.0/2.0 "
                      "present_wait=0.0/0.0/0.0 render_wait=0.0/0.0/0.0 limited cpu=98 gpu=2 present=0 other=0");
    CHECK(s.take() == "frames=0 limited cpu=0 gpu=0 present=0 other=0");
    s.add(parts(20, -1, -1, 15, 0));
    CHECK(s.take().find("guest_cpu=unknown render_cpu=unknown gpu=15.0/15.0/15.0") != std::string::npos);
}

TEST(more_frames_than_the_table_are_counted) {
    FrameSplit s;
    for (int i = 0; i < 3000; ++i) s.add(parts(10, 9, 1, 1, 0));
    CHECK(s.take().find("limited cpu=3000 ") != std::string::npos);
}

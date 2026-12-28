// SPDX-License-Identifier: GPL-3.0-or-later
// Zero-copy present on deko3d (RC13 plan C, L7): the factories the display stack calls when the deko3d renderer is
// active (NGB_GFX_BACKEND=deko3d). They hand out the backend-neutral interfaces only: present::Backend
// (src/present/presenter.hpp) and pgraph::Compositor (src/pgraph/compositor.hpp); no deko3d type crosses this header, so
// nothing in src/present or src/pgraph includes deko3d.
//
// Contract:
//   - make_dk_backend: a display backend on `nwindow` (libnx NWindow*) with its own queue and command buffer on the
//     renderer's device, used only from the presenter thread. submit_gpu() hands a GpuTarget whose `cmd` is that
//     command buffer and `image` the swapchain image (deko3d handles as integers); `generation` changes when the
//     swapchain is made again.
//   - make_dk_compositor: records the renderer's kept frame (GpuFrameHandle with kind == GpuBackendKind::Deko3d) into
//     such a target: scaled, linear or FSR1, then the overlay draw list.
//   - set_dk_consumer_active(r, true) after both are open turns the renderer's snapshot_frame() on (snapshots() true);
//     false, before the backend or compositor is torn down (swapchain recreation, switch back to Vulkan, exit), stops it
//     and waits until no presented image is still being read. Until then snapshots() is false and the owner presents
//     through read() (the framebuffer presenter), as today.
// Null / false: not available (not built yet, or the device refused); the caller keeps the framebuffer presenter.
#pragma once
#include <cstdint>
#include <memory>
#include <string>

#include "../../pgraph/compositor.hpp"
#include "../../present/presenter.hpp"

namespace ngb::sw {

class DkNvRenderer;

std::unique_ptr<present::Backend> make_dk_backend(DkNvRenderer& r, void* nwindow);
std::unique_ptr<pgraph::Compositor> make_dk_compositor(DkNvRenderer& r);
bool set_dk_consumer_active(DkNvRenderer& r, bool on);

// RC16 black-screen diagnostics (diagnostic only; nothing here changes what is drawn).
struct DkPresentStatus {
    bool backend_open = false, compositor_open = false, consumer = false, queue_error = false;
    int w = 0, h = 0;                      // swapchain size (RGBA8_Unorm, two images)
    std::uint64_t presents = 0;            // images queued for display (game frames, boot screen, clears)
    std::uint64_t gpu_frames = 0;          // presents that carried a renderer frame (zero-copy)
    std::uint64_t acquire_fail = 0;        // dkQueueAcquireImage refusals
    double first_frame_ms = -1;            // from the swapchain opening to the first renderer frame shown (-1: none yet)
};
// The deko3d presenter of `r` (all zero / false when none is open: the framebuffer presenter is in use).
DkPresentStatus dk_present_status(DkNvRenderer& r);
// A copy of the last image the deko3d presenter queued for display: RGBA8, tightly packed. Any thread (it serialises with
// the presenter's submit). False with `err` ("deko3d presenter not active ...", "nothing presented yet", "present queue
// in error state", "readback alloc failed").
bool dk_read_presented(DkNvRenderer& r, overlay::Image* out, std::string* err);
// One diag line, "DK_STATUS path=... presents=... draws=... fatal=... error=\"...\" ...": the renderer (error, draws,
// submits, programs, work-buffer sizes) and the presenter (dk_present_status). For boot and every diag block.
std::string dk_status_line(DkNvRenderer& r);
// RC16.2: whether NGB_DK_PRESENT_FLIP=1 flips the zero-copy game-frame blit (for the boot log).
bool dk_present_flip();
// RC16 M0 present check: presents a known pattern through `p` (the presenter in use) and reads it back with
// dk_read_presented; "DK_PRESENT_CHECK result=PASS|FAIL ..." in `line`. Needs the deko3d presenter (FAIL otherwise,
// with the reason). Call from the presenter's thread, before game frames are shown (it presents one frame).
bool dk_present_check(DkNvRenderer& r, present::Presenter& p, std::string* line);

}  // namespace ngb::sw

// SPDX-License-Identifier: GPL-3.0-or-later
#include "display_stack.hpp"

#include <stdarg.h>
#include <stdio.h>

#include "hello_scene.hpp"
#if NGB_HAVE_DEKO3D
#include "../gfx_dk/dk_present.hpp"
#endif
#if NGB_HAVE_VULKAN
#include "vk_caps.hpp"
#endif

namespace ngb::sw {
#if NGB_HAVE_VULKAN
namespace {
std::string fmt(const char* f, ...) __attribute__((format(printf, 1, 2)));
std::string fmt(const char* f, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, f);
    vsnprintf(buf, sizeof buf, f, ap);
    va_end(ap);
    return buf;
}
}  // namespace
#endif

void MilestoneLog::open(const char* path) {
    close();
    f_ = fopen(path, "w");
}

void MilestoneLog::close() {
    if (f_) fclose(f_);
    f_ = nullptr;
}

void MilestoneLog::emit(const char* name, const std::string& detail) {
    const std::string line = present::milestone_line(name, detail);
    fputs(line.c_str(), stdout);
    fflush(stdout);
    svcOutputDebugString(line.c_str(), line.size() - 1);
    if (f_) {
        fputs(line.c_str(), f_);
        fflush(f_);
    }
}

int DisplayStack::backend_rc() const {
#if NGB_HAVE_VULKAN
    if (active_ == &vk_p_) return static_cast<int>(vk_.last_result());
#endif
    return static_cast<int>(fb_.last_result());
}

present::Presenter* DisplayStack::open(present::OutputMode mode, const Sink& sink, bool framebuffer_only) {
    namespace ms = present::milestone;
    active_ = &fb_p_;
    if (framebuffer_only) {
        gpu_status_ = "deko3d renderer, framebuffer presenter (NGB_GFX_BACKEND=deko3d)";
        sink(ms::kVkDeviceSkipped, "reason=deko3d-backend");
        if (!fb_p_.open(mode)) {
            active_ = nullptr;
            return nullptr;
        }
        return active_;
    }
#if NGB_HAVE_VULKAN
    if (vk_p_.open(mode)) {
        active_ = &vk_p_;
        const present::VkDeviceInfo& di = vk_.device_info();
        const std::uint32_t api = di.api_version;
        sink(ms::kVkDeviceOk,
             fmt("name=\"%s\" api=%u.%u.%u queue_family=%u swapchain=%dx%d images=%u", di.device_name.c_str(),
                 (api >> 22) & 0x7fu, (api >> 12) & 0x3ffu, api & 0xfffu, vk_.queue_family(), vk_p_.extent().w,
                 vk_p_.extent().h, vk_.image_count()));
        sink(ms::kVkCaps, present::summarize_vk_caps(present::evaluate_vk_caps(di)));
        sink(ms::kVkFeatures, present::summarize_vk_features(di));
        gpu_status_ = "Vulkan: NXVK " + di.device_name + " (ADR 0024)";
        return active_;
    }
    sink(ms::kVkDeviceFail,
         fmt("step=%s vkresult=%d fallback=nwindow-fb", vk_.fail_step(), static_cast<int>(vk_.last_result())));
    gpu_status_ = std::string("Vulkan: failed at ") + vk_.fail_step() + ", framebuffer fallback (ADR 0024)";
#else
    gpu_status_ = "Vulkan: not in this build (make NGB_VULKAN=1, ADR 0024)";
    sink(ms::kVkDeviceSkipped, "reason=built-without-nxvk adr=0024");
#endif
    if (!fb_p_.open(mode)) {
        active_ = nullptr;
        return nullptr;
    }
    return active_;
}

present::Presenter* DisplayStack::open_deko3d(DkNvRenderer& r, void* nwindow, present::OutputMode mode, const Sink& sink) {
#if NGB_HAVE_DEKO3D
    if (active_ != &fb_p_ || dk_p_) return active_;   // only from the framebuffer presenter, once
    std::unique_ptr<present::Backend> b = make_dk_backend(r, nwindow);
    if (!b) {
        sink("PRESENT_DK", "factory=unavailable keeping=framebuffer");
        return active_;   // nothing was touched
    }
    // RC16 fix: the presenter (backend queue + swapchain) opens first; the compositor needs the backend's queue. Until
    // RC15 the compositor was asked for before the backend was open, always refused, and deko3d never presented
    // zero-copy (PRESENT_DK factory=unavailable, the readback path instead).
    fb_p_.close();   // the NWindow goes to the deko3d swapchain
    dk_b_ = std::move(b);
    dk_p_ = std::make_unique<present::Presenter>(*dk_b_);
    std::unique_ptr<pgraph::Compositor> c;
    const bool p_ok = dk_p_->open(mode);
    if (p_ok) c = make_dk_compositor(r);
    if (p_ok && c && set_dk_consumer_active(r, true)) {
        dk_comp_ = std::move(c);
        dk_r_ = &r;
        active_ = dk_p_.get();
        gpu_status_ = "deko3d renderer and presenter (NGB_GFX_BACKEND=deko3d)";
        sink("PRESENT_DK", "presenter=deko3d zero-copy=1");
        sink("PRESENT_FLIP", dk_present_flip() ? "1" : "0");   // RC16.2: NGB_DK_PRESENT_FLIP in force (founder logs)
        return active_;
    }
    sink("PRESENT_DK", std::string("open=fail step=") + (!p_ok ? "swapchain" : !c ? "compositor" : "consumer") + " keeping=framebuffer");
    c.reset();
    dk_p_.reset();
    dk_b_.reset();
    if (!fb_p_.open(mode)) {
        active_ = nullptr;
        return nullptr;
    }
    return active_;
#else
    (void)r; (void)nwindow; (void)mode; (void)sink;
    return active_;
#endif
}

bool DisplayStack::read_presented(present::Image* out, std::string* err) {
#if NGB_HAVE_DEKO3D
    if (dk_r_ && active_ == dk_p_.get()) return dk_read_presented(*dk_r_, out, err);
#endif
    (void)out;
    if (err) *err = "deko3d presenter not active (framebuffer or Vulkan presenter in use)";
    return false;
}

present::Presenter* DisplayStack::notice_on_framebuffer(present::OutputMode mode) {
#if NGB_HAVE_DEKO3D
    if (dk_p_ && active_ == dk_p_.get()) {
        release_deko3d();   // no presented image is read any more
        dk_p_->close();     // the NWindow goes back to the framebuffer
    }
#endif
    if (active_ == &fb_p_) return active_;   // already the framebuffer (the readback path)
    active_ = &fb_p_;
    if (!fb_p_.open(mode)) {
        active_ = nullptr;
        return nullptr;
    }
    return active_;
}

void DisplayStack::release_deko3d() {
#if NGB_HAVE_DEKO3D
    // Only the consumer stops here; the presenter object stays (the exit path still reads its stats and closes it, after the
    // renderer is down) and goes with the stack.
    if (dk_r_) set_dk_consumer_active(*dk_r_, false);   // waits until no presented image is still being read
    dk_comp_.reset();
    dk_r_ = nullptr;
#endif
}

void DisplayStack::close_deko3d() {
#if NGB_HAVE_DEKO3D
    release_deko3d();
    if (dk_p_) dk_p_->close();   // backend close: waits its queue idle and frees the swapchain, on the still-live device
#endif
}

present::Presenter* DisplayStack::fallback_to_framebuffer(present::OutputMode mode, const Sink& sink) {
    namespace ms = present::milestone;
#if NGB_HAVE_VULKAN
    if (active_ == &vk_p_) {
        sink(ms::kVkDeviceFail, fmt("step=%s vkresult=%d mid-run=1 fallback=nwindow-fb", vk_.fail_step(),
                                    static_cast<int>(vk_.last_result())));
        vk_.drop_display();
        gpu_status_ = std::string("Vulkan: lost at ") + vk_.fail_step() + ", framebuffer fallback (R-06)";
    }
#else
    (void)sink;
#endif
    active_ = &fb_p_;
    if (!fb_p_.open(mode)) {
        active_ = nullptr;
        return nullptr;
    }
    return active_;
}

void DisplayStack::release_vulkan() {
#if NGB_HAVE_VULKAN
    if (active_ != &vk_p_) vk_.close();
#endif
}

}  // namespace ngb::sw

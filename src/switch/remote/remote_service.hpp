// ngb-remote on the Switch (RC16 B1): starts the LAN remote control only when sdmc:/switch/ngb-switch/remote.txt exists
// (first line = the token the client sends as AUTH <token>). Off otherwise: no socket service, no thread, nothing
// changes (identity-neutral). When on: libnx BSD sockets (socketInitializeDefault), TCP 0.0.0.0:7000, LAN peers only,
// one client at a time, on its own low-priority thread on core 2 (src/remote/remote_server.hpp holds the protocol).
// Work that must happen on the game's main thread (menu, Lab rows, export, quit) is queued and run by run_main_tasks()
// from the main loop; pad and stick state is merged into the polled pad, so the game and the overlay both see it.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "../../platform/input_map.hpp"

namespace ngb::sw {

// What main.cpp provides. Each runs on the main thread (through run_main_tasks) unless noted.
struct RemoteHooks {
    std::function<std::string()> status;                                                // one line of k=v
    std::function<bool(bool open, std::string* why)> menu;
    std::function<bool(const std::string& key, const std::string& value, std::string* why)> lab;
    std::function<bool(const std::string& key, std::string* value, std::string* why)> setting_get;
    std::function<bool(const std::string& key, const std::string& value, std::string* why)> setting_set;
    std::function<bool(std::string* where, std::string* why)> export_logs;
    std::function<void()> quit;
    std::function<std::string()> restart;
    // Remote thread (it waits): the presented frame as PNG bytes, or why not.
    std::function<bool(std::vector<std::uint8_t>* png, std::string* why)> screenshot;
    std::vector<std::string> log_files;   // tailed by LOGS, newest last (boot-ui.log, the diag file)
    std::function<void(const std::string&)> note;   // a diag line (remote thread; must be thread-safe or a no-op)
};

class RemoteService {
  public:
    // nullptr when remote.txt is missing or empty (the normal case) or the socket service would not start; `why`
    // then says which (empty for "not enabled").
    static std::unique_ptr<RemoteService> start_if_enabled(const std::string& root, RemoteHooks hooks, std::string* why);
    ~RemoteService();
    RemoteService(const RemoteService&) = delete;
    RemoteService& operator=(const RemoteService&) = delete;

    // Pad poll (input pump thread): ORs the remote buttons into `s` and overrides a held stick.
    void merge_pad(platform::SwitchPadState& s) const;
    // Main loop, once per frame: runs the queued main-thread work.
    void run_main_tasks();
    int port() const;

    struct Impl;

  private:
    explicit RemoteService(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

// Our remote button bits (remote::Button, src/remote/remote_proto.hpp) to the Switch pad bits (platform::SwBtn). Pure;
// host-testable (tests/remote/test_remote_pad.cpp).
inline std::uint64_t remote_to_switch_buttons(std::uint32_t m) {
    using namespace platform;
    static constexpr std::uint64_t kMap[16] = {SW_A, SW_B, SW_X, SW_Y, SW_L, SW_R, SW_ZL, SW_ZR, SW_PLUS, SW_MINUS,
                                               SW_UP, SW_DOWN, SW_LEFT, SW_RIGHT, SW_STICK_L, SW_STICK_R};
    std::uint64_t out = 0;
    for (int i = 0; i < 16; ++i)
        if (m & (1u << i)) out |= kMap[i];
    return out;
}

// SCREENSHOT source order (RC16 B1): the image the deko3d presenter queued (DisplayStack::read_presented); when the deko3d
// presenter is not the one in use (Vulkan or framebuffer presenter) the renderer's surface instead. Any other read_presented
// failure is the answer itself (it is what the black-screen debug needs to know), so no fallback hides it.
inline bool screenshot_falls_back(const std::string& presented_err) {
    return presented_err.rfind("deko3d presenter not active", 0) == 0;
}

}  // namespace ngb::sw

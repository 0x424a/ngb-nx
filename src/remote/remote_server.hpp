// ngb-remote server: a session (command -> reply, no I/O) and a TCP listener (POSIX sockets: the host's, or libnx's BSD
// sockets on the Switch after socketInitializeDefault). The game side implements IHost; src/switch/remote wires it.
// Off by default: nothing here runs unless the platform glue starts it (sdmc:/switch/ngb-switch/remote.txt).
#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

#include "remote_proto.hpp"

namespace ngb::remote {

// What the game offers the remote. Every call comes from the remote thread; implementations hand work to the game
// thread themselves (pad state is read by the frame loop, settings writes go through the Lab writers). Calls may block
// for the duration they were given (pad holds) but never longer than kMaxHoldMs plus a frame or two.
class IHost {
  public:
    virtual ~IHost() = default;
    virtual std::string status() = 0;                       // one line: build=... renderer=... scene=... fps=... uptime_s=...
    virtual void pad(std::uint32_t mask, int ms) = 0;       // hold `mask` for `ms`, then release (0: release now)
    virtual void stick(const Stick& s) = 0;                 // hold, then centre
    virtual bool menu(bool open, std::string* why) = 0;
    virtual bool lab(const std::string& row, const std::string& value, std::string* why) = 0;
    virtual bool setting_get(const std::string& key, std::string* value, std::string* why) = 0;
    virtual bool setting_set(const std::string& key, const std::string& value, std::string* why) = 0;
    virtual std::string logs(int lines) = 0;                // the tail of the boot/diag logs (text only)
    virtual bool export_logs(std::string* where, std::string* why) = 0;
    virtual bool screenshot(std::vector<std::uint8_t>* png, std::string* why) = 0;  // the PRESENTED frame
    virtual void quit() = 0;
    virtual std::string restart() = 0;                      // what happens ("restarting (nro)", "exiting (title)")
    // WARP (remote_warp.hpp): arm a chapter jump for the next save load; chapter 1-based, area < 0 = as saved.
    // Hosts without a local warp annotations file keep these defaults.
    virtual bool warp(int chapter, int area, std::string* why) {
        (void)chapter; (void)area;
        return *why = "warp not configured", false;
    }
    virtual bool warp_off(std::string* why) { return *why = "warp not configured", false; }
    virtual std::string warp_status() { return "unavailable"; }
};

// One client: AUTH first, then commands. Replies end with "\n"; SCREENSHOT puts its PNG bytes in `binary`.
class Session {
  public:
    Session(IHost& host, std::string token) : host_(host), token_(std::move(token)) {}
    // Handles one line. Sets *close when the connection should end (QUIT, too many failed AUTH).
    std::string handle_line(const std::string& line, bool* close, std::vector<std::uint8_t>* binary);
    bool authed() const { return authed_; }

    static constexpr int kMaxAuthFailures = 3;
    static constexpr int kMaxLogLines = 2000;

  private:
    std::string dispatch(const Command& c, bool* close, std::vector<std::uint8_t>* binary);
    IHost& host_;
    std::string token_;
    bool authed_ = false;
    int auth_failures_ = 0;
};

struct ServerOptions {
    int port = 7000;
    bool allow_loopback = false;   // host tests only; the console accepts RFC 1918 peers only
    int poll_ms = 200;             // how often run() looks at `stop`
};

// Listens on 0.0.0.0:<port>; one client at a time (a second one gets "ERR busy" and is closed), LAN peers only.
class TcpServer {
  public:
    TcpServer(IHost& host, std::string token, ServerOptions opt) : host_(host), token_(std::move(token)), opt_(opt) {}
    ~TcpServer();
    bool listen(std::string* why);           // binds; the port is port() (0 in options = any free port, for tests)
    int port() const { return bound_port_; }
    void run(const std::atomic<bool>& stop); // until stop is set
    // Counters (relaxed; for STATUS and tests).
    std::atomic<std::uint32_t> accepted{0}, rejected_non_lan{0}, rejected_busy{0}, commands{0};

  private:
    void serve(int fd);
    const std::atomic<bool>* stop_ = nullptr;   // run()'s: serve() leaves a connected client when it is set
    IHost& host_;
    std::string token_;
    ServerOptions opt_;
    int listen_fd_ = -1;
    int bound_port_ = 0;
};

}  // namespace ngb::remote

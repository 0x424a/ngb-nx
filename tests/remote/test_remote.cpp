// ngb-remote host tests: protocol parsing, auth, LAN-only check, PAD mapping, framing, and a loopback TCP server.
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "../platform/check.hpp"
#include "remote_proto.hpp"
#include "remote_server.hpp"
#include "remote_warp.hpp"

using namespace ngb::remote;

namespace {

struct FakeHost : IHost {
    std::mutex m;
    std::vector<std::string> calls;
    bool quit_called = false;
    std::vector<std::uint8_t> png = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n', 0, 1, 2};
    bool shot_ok = true;
    void log(const std::string& s) {
        std::lock_guard<std::mutex> lk(m);
        calls.push_back(s);
    }
    std::string status() override { return "build=test renderer=vulkan(default) scene=menu fps=60 uptime_s=1"; }
    void pad(std::uint32_t mask, int ms) override { log("pad " + std::to_string(mask) + " " + std::to_string(ms)); }
    void stick(const Stick& s) override { log(std::string("stick ") + (s.right ? "R" : "L") + " " + std::to_string(s.ms)); }
    bool menu(bool open, std::string*) override { log(open ? "menu open" : "menu close"); return true; }
    bool lab(const std::string& row, const std::string& v, std::string* why) override {
        if (row == "nope") return *why = "unknown row", false;
        log("lab " + row + "=" + v);
        return true;
    }
    bool setting_get(const std::string& k, std::string* v, std::string*) override { *v = "x"; log("get " + k); return true; }
    bool setting_set(const std::string& k, const std::string& v, std::string*) override { log("set " + k + "=" + v); return true; }
    std::string logs(int n) override { return "line1\nline2 n=" + std::to_string(n); }
    bool export_logs(std::string* where, std::string*) override { *where = "/switch/ngb-switch/x.txt"; return true; }
    bool screenshot(std::vector<std::uint8_t>* out, std::string* why) override {
        if (!shot_ok) return *why = "deko3d: no readback of the presented image", false;
        *out = png;
        return true;
    }
    void quit() override { quit_called = true; }
    std::string restart() override { return "restarting (test)"; }
};

std::string run(Session& s, const std::string& line, bool* close = nullptr, std::vector<std::uint8_t>* bin = nullptr) {
    bool c = false;
    std::vector<std::uint8_t> b;
    std::string r = s.handle_line(line, &c, &b);
    if (close) *close = c;
    if (bin) *bin = b;
    return r;
}

std::uint32_t ip(int a, int b, int c, int d) { return (std::uint32_t(a) << 24) | (b << 16) | (c << 8) | d; }

}  // namespace

TEST(parse_line_and_buttons) {
    Command c;
    CHECK(parse_line("pad  A+B  100\r\n", &c) && c.verb == "PAD" && c.args.size() == 2 && c.args[0] == "A+B");
    CHECK(!parse_line("   ", &c));
    CHECK(!parse_line(std::string(kMaxLine + 1, 'x'), &c));
    std::uint32_t m = 0;
    CHECK(parse_buttons("A+B+UP", &m) && m == (kA | kB | kUp));
    CHECK(parse_buttons("zl|zr", &m) && m == (kZL | kZR));
    CHECK(parse_buttons("0x5", &m) && m == (kA | kX));
    CHECK(!parse_buttons("A+HOME", &m));      // HOME is never sent (system button)
    CHECK(!parse_buttons("0x10000", &m));     // outside our bits
    CHECK(!parse_buttons("A++B", &m));
    CHECK(button_names(kA | kPlus) == "A+PLUS" && button_names(0) == "NONE");
    int ms = 0;
    CHECK(parse_ms("10000", &ms) && ms == 10000 && !parse_ms("10001", &ms) && !parse_ms("-1", &ms) && !parse_ms("1s", &ms));
}

TEST(seq_and_stick) {
    std::vector<Step> st;
    std::string why;
    CHECK(parse_seq("A:100;wait:200;B+UP:50", &st, &why) && st.size() == 3 && st[1].mask == 0 && st[1].ms == 200 &&
          st[2].mask == (kB | kUp));
    CHECK(!parse_seq("A", &st, &why) && !why.empty());
    CHECK(!parse_seq("Q:10", &st, &why));
    std::string big;
    for (std::size_t i = 0; i <= kMaxSteps; ++i) big += "A:1;";
    CHECK(!parse_seq(big, &st, &why));
    Stick s;
    CHECK(parse_stick({"R", "0.5", "-1", "300"}, &s, &why) && s.right && s.x == 0.5f && s.y == -1.0f && s.ms == 300);
    CHECK(!parse_stick({"L", "1.5", "0", "10"}, &s, &why));
    CHECK(!parse_stick({"C", "0", "0", "10"}, &s, &why));
}

TEST(lan_only) {
    CHECK(lan_peer(ip(192, 168, 1, 20), false));
    CHECK(lan_peer(ip(10, 0, 0, 5), false));
    CHECK(lan_peer(ip(172, 16, 0, 1), false) && lan_peer(ip(172, 31, 255, 255), false));
    CHECK(!lan_peer(ip(172, 32, 0, 1), false) && !lan_peer(ip(172, 15, 0, 1), false));
    CHECK(!lan_peer(ip(8, 8, 8, 8), false) && !lan_peer(ip(100, 64, 0, 1), false));
    CHECK(!lan_peer(ip(127, 0, 0, 1), false) && lan_peer(ip(127, 0, 0, 1), true));
}

TEST(token_rules) {
    CHECK(token_from_file_text("  s3cret \r\nsecond line\n") == "s3cret");
    CHECK(token_from_file_text("\n").empty());
    CHECK(token_equal("abc", "abc") && !token_equal("abc", "abd") && !token_equal("abc", "ab") && !token_equal("", ""));
}

TEST(session_auth_and_commands) {
    FakeHost h;
    Session s(h, "tok");
    CHECK(run(s, "PING").rfind("ERR auth first", 0) == 0);
    bool close = false;
    CHECK(run(s, "AUTH bad", &close) == "ERR auth\n" && !close);
    CHECK(run(s, "AUTH tok") == "OK auth\n" && s.authed());
    CHECK(run(s, "PING") == "PONG\n");
    CHECK(run(s, "STATUS").rfind("STATUS build=test renderer=vulkan(default)", 0) == 0);
    CHECK(run(s, "PAD A+B 100") == "OK pad A+B 100\n");
    CHECK(run(s, "PAD A") .rfind("ERR", 0) == 0);
    CHECK(run(s, "PAD_SEQ A:10;wait:5;X:20") == "OK pad_seq 3\n");
    CHECK(run(s, "STICK L 0 1 50") == "OK stick\n");
    CHECK(run(s, "MENU open") == "OK menu open\n" && run(s, "MENU sideways").rfind("ERR", 0) == 0);
    CHECK(run(s, "LAB nope 1") == "ERR unknown row\n" && run(s, "LAB Renderer deko3d") == "OK lab Renderer=deko3d\n");
    CHECK(run(s, "SETTING get graphics.preset") == "SETTING graphics.preset=x\n");
    CHECK(run(s, "SETTING set graphics.preset balanced") == "OK setting graphics.preset=balanced\n");
    const std::string lg = run(s, "LOGS 5");
    CHECK(lg == "LOGS 16\nline1\nline2 n=5\n");
    CHECK(run(s, "LOGS 99999").find("n=2000") != std::string::npos || run(s, "LOGS 99999").rfind("ERR", 0) == 0);
    CHECK(run(s, "EXPORT_LOGS") == "OK export_logs /switch/ngb-switch/x.txt\n");
    std::vector<std::uint8_t> bin;
    CHECK(run(s, "SCREENSHOT", &close, &bin) == "PNG 11\n" && bin == h.png);
    h.shot_ok = false;
    CHECK(run(s, "SCREENSHOT", &close, &bin) == "ERR deko3d: no readback of the presented image\n" && bin.empty());
    CHECK(run(s, "FROB").rfind("ERR unknown command FROB", 0) == 0);
    CHECK(run(s, "RESTART", &close) == "OK restarting (test)\n" && close);
    std::lock_guard<std::mutex> lk(h.m);
    CHECK(h.calls.size() == 8 && h.calls[0] == "pad " + std::to_string(kA | kB) + " 100" && h.calls[1] == "pad 1 10");
}

TEST(session_closes_after_three_bad_tokens) {
    FakeHost h;
    Session s(h, "tok");
    bool close = false;
    run(s, "AUTH a", &close);
    CHECK(!close);
    run(s, "AUTH b", &close);
    CHECK(!close);
    run(s, "AUTH c", &close);
    CHECK(close && !s.authed());
}

namespace {
int connect_to(int port) {
    const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in sa{};
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    sa.sin_port = htons(static_cast<std::uint16_t>(port));
    if (::connect(fd, reinterpret_cast<sockaddr*>(&sa), sizeof sa) != 0) {
        ::close(fd);
        return -1;
    }
    timeval tv{5, 0};
    ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    return fd;
}
void send_line(int fd, const std::string& l) { const std::string s = l + "\n"; ::send(fd, s.data(), s.size(), 0); }
std::string read_line(int fd) {
    std::string out;
    char c;
    while (::recv(fd, &c, 1, 0) == 1) {
        if (c == '\n') return out;
        out += c;
    }
    return out;
}
std::vector<std::uint8_t> read_n(int fd, std::size_t n) {
    std::vector<std::uint8_t> v(n);
    std::size_t got = 0;
    while (got < n) {
        const ssize_t r = ::recv(fd, v.data() + got, n - got, 0);
        if (r <= 0) break;
        got += static_cast<std::size_t>(r);
    }
    v.resize(got);
    return v;
}
}  // namespace

TEST(loopback_server) {
    FakeHost h;
    ServerOptions o;
    o.port = 0;
    o.allow_loopback = true;
    o.poll_ms = 20;
    TcpServer srv(h, "tok", o);
    std::string why;
    CHECK(srv.listen(&why));
    std::atomic<bool> stop{false};
    std::thread t([&] { srv.run(stop); });
    const int fd = connect_to(srv.port());
    CHECK(fd >= 0);
    send_line(fd, "AUTH tok");
    CHECK(read_line(fd) == "OK auth");
    // A second client while the first is served: told it is busy and closed.
    const int fd2 = connect_to(srv.port());
    CHECK(fd2 >= 0);
    CHECK(read_line(fd2) == "ERR busy");
    ::close(fd2);
    send_line(fd, "PING");
    CHECK(read_line(fd) == "PONG");
    send_line(fd, "SCREENSHOT");
    const std::string hdr = read_line(fd);
    CHECK(hdr == "PNG 11");
    CHECK(read_n(fd, 11) == h.png);
    send_line(fd, "LOGS 3");
    CHECK(read_line(fd) == "LOGS 16");
    CHECK(read_n(fd, 16).size() == 16);
    send_line(fd, "BYE");
    CHECK(read_line(fd) == "OK bye");
    ::close(fd);
    // The server takes the next client after the first left.
    const int fd3 = connect_to(srv.port());
    send_line(fd3, "AUTH tok");
    CHECK(read_line(fd3) == "OK auth");
    send_line(fd3, "QUIT");
    CHECK(read_line(fd3) == "OK quit");
    ::close(fd3);
    stop.store(true);
    t.join();
    CHECK(h.quit_called && srv.accepted.load() == 2 && srv.rejected_busy.load() == 1);
}

TEST(server_refuses_non_lan_peers) {
    // Without allow_loopback a loopback peer is not LAN: accepted at TCP level, then closed without a reply.
    FakeHost h;
    ServerOptions o;
    o.port = 0;
    o.poll_ms = 20;
    TcpServer srv(h, "tok", o);
    std::string why;
    CHECK(srv.listen(&why));
    std::atomic<bool> stop{false};
    std::thread t([&] { srv.run(stop); });
    const int fd = connect_to(srv.port());
    CHECK(fd >= 0);
    send_line(fd, "AUTH tok");
    CHECK(read_line(fd).empty());
    ::close(fd);
    for (int i = 0; i < 50 && srv.rejected_non_lan.load() == 0; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    stop.store(true);
    t.join();
    CHECK(srv.rejected_non_lan.load() == 1 && srv.accepted.load() == 0);
}

TEST(stop_ends_a_connected_session) {
    // The game quits while a client is connected: run() returns without the client leaving.
    FakeHost h;
    ServerOptions o;
    o.port = 0;
    o.allow_loopback = true;
    o.poll_ms = 20;
    TcpServer srv(h, "tok", o);
    std::string why;
    CHECK(srv.listen(&why));
    std::atomic<bool> stop{false};
    std::atomic<bool> returned{false};
    std::thread t([&] { srv.run(stop); returned.store(true); });
    const int fd = connect_to(srv.port());
    send_line(fd, "AUTH tok");
    CHECK(read_line(fd) == "OK auth");
    stop.store(true);
    for (int i = 0; i < 100 && !returned.load(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    CHECK(returned.load());
    t.join();
    ::close(fd);
}

#include "../../src/switch/remote/remote_service.hpp"

TEST(remote_buttons_map_to_switch_bits) {
    using namespace ngb::platform;
    CHECK(ngb::sw::remote_to_switch_buttons(kA | kB) == (SW_A | SW_B));
    CHECK(ngb::sw::remote_to_switch_buttons(kL | kR | kZL | kZR) == (SW_L | SW_R | SW_ZL | SW_ZR));
    CHECK(ngb::sw::remote_to_switch_buttons(kUp | kDown | kLeft | kRight) == (SW_UP | SW_DOWN | SW_LEFT | SW_RIGHT));
    CHECK(ngb::sw::remote_to_switch_buttons(kPlus | kMinus | kLStick | kRStick) == (SW_PLUS | SW_MINUS | SW_STICK_L | SW_STICK_R));
    CHECK(ngb::sw::remote_to_switch_buttons(0) == 0);
}

#include "remote_toml.hpp"

TEST(toml_get_and_set) {
    const std::string t = "# settings\n[general]\nrenderer = \"vulkan\"   # comment\nlanguage = \"en\"\n\n[graphics]\npreset = \"balanced\"\nscale = 1.0\n";
    std::string v;
    CHECK(toml_get(t, "general.renderer", &v) && v == "\"vulkan\"");
    CHECK(toml_get(t, "graphics.scale", &v) && v == "1.0");
    CHECK(!toml_get(t, "graphics.missing", &v) && !toml_get(t, "nodot", &v));
    std::string out;
    CHECK(toml_set(t, "general.renderer", toml_value_literal("deko3d"), &out));
    CHECK(toml_get(out, "general.renderer", &v) && v == "\"deko3d\"");
    CHECK(toml_get(out, "general.language", &v) && v == "\"en\"");          // the rest untouched
    CHECK(out.find("[graphics]\npreset = \"balanced\"") != std::string::npos);
    CHECK(toml_set(t, "graphics.fsr", "true", &out) && toml_get(out, "graphics.fsr", &v) && v == "true");
    CHECK(out.find("scale = 1.0\nfsr = true\n") != std::string::npos);    // appended inside its section
    CHECK(toml_set(t, "audio.volume", "80", &out) && out.find("[audio]\nvolume = 80\n") != std::string::npos);
    CHECK(!toml_set(t, "general.renderer", "a\nb", &out) && !toml_set(t, "bad key.x", "1", &out));
    CHECK(toml_value_literal("1.5") == "1.5" && toml_value_literal("true") == "true" &&
          toml_value_literal("a\"b") == "\"a\\\"b\"" && toml_value_literal("\"q\"") == "\"q\"");
}

TEST(screenshot_source_order) {
    // Not the deko3d presenter: the renderer's surface is the fallback. Any other presented-image failure is the reply.
    CHECK(ngb::sw::screenshot_falls_back("deko3d presenter not active (framebuffer or Vulkan presenter in use)"));
    CHECK(!ngb::sw::screenshot_falls_back("nothing presented yet"));
    CHECK(!ngb::sw::screenshot_falls_back("queue in error state: DkResult 4"));
    CHECK(!ngb::sw::screenshot_falls_back(""));
}

namespace {
struct FakeMem : IGuestBytes {
    std::vector<std::pair<std::uint32_t, std::uint8_t>> w;
    bool ok = true;
    bool write8(std::uint32_t va, std::uint8_t v) override {
        if (!ok) return false;
        w.emplace_back(va, v);
        return true;
    }
};
struct WarpHost : FakeHost {
    WarpState st;
    explicit WarpHost(WarpConfig c) : st(c) {}
    bool warp(int ch, int area, std::string* why) override { return st.arm(ch, area, why); }
    bool warp_off(std::string*) override { st.disarm(); return true; }
    std::string warp_status() override { return st.status(); }
};
}  // namespace

TEST(warp_config_parse) {
    // Synthetic addresses only: the real ones live in a local annotations file.
    WarpConfig c;
    std::string why;
    CHECK(parse_warp_config("[warp]\nchapter_va = 0x1000\narea_va = 4097\nchapters = 16\n", &c, &why));
    CHECK(c.chapter_va == 0x1000 && c.area_va == 0x1001 && c.chapters == 16);
    CHECK(parse_warp_config("[warp]\nchapter_va = 0x2000\n", &c, &why) && c.area_va == 0 && c.chapters == 16);
    CHECK(!parse_warp_config("[other]\nchapter_va = 0x2000\n", &c, &why) && why.find("chapter_va") != std::string::npos);
    CHECK(!parse_warp_config("[warp]\nchapter_va = zz\n", &c, &why));
    CHECK(!parse_warp_config("[warp]\nchapter_va = 0x10\nchapters = 0\n", &c, &why));
    CHECK(parse_warp_config("[warp]\nchapter_va = 0x10\nret_va = 0x2000\n", &c, &why) && c.ret_va == 0x2000);
    CHECK(!parse_warp_config("[warp]\nchapter_va = 0x10\nret_va = q\n", &c, &why));
    CHECK(parse_warp_config("[warp]\nchapter_va = 0x10\nskip = 3\n", &c, &why) && c.skip == 3);
}

TEST(warp_arm_apply_one_shot) {
    WarpConfig c;
    c.chapter_va = 0x1000;
    c.area_va = 0x1001;
    WarpState w(c);
    FakeMem m;
    std::string why;
    CHECK(!w.apply(m) && m.w.empty());                  // nothing armed: the load is untouched
    CHECK(!w.arm(0, -1, &why) && !w.arm(17, -1, &why) && !w.arm(3, 256, &why));
    CHECK(w.arm(5, -1, &why) && w.status() == "armed chapter=5 area=saved applied=0");
    CHECK(w.apply(m) && m.w.size() == 1 && m.w[0].first == 0x1000 && m.w[0].second == 4);  // 0-based in the save
    CHECK(!w.apply(m) && w.status() == "off applied=1");  // one-shot
    CHECK(w.peek_chapter() == 0 && w.arm(7, -1, &why) && w.peek_chapter() == 7 && w.peek_chapter() == 7);
    w.disarm();
    CHECK(w.arm(16, 2, &why) && w.apply(m) && m.w.size() == 3 && m.w[1].second == 15 && m.w[2] == std::make_pair(0x1001u, std::uint8_t(2)));
    WarpConfig no_area;
    no_area.chapter_va = 0x1000;
    WarpState w2(no_area);
    CHECK(!w2.arm(2, 1, &why) && why == "area not configured" && w2.arm(2, -1, &why));
    w2.disarm();
    CHECK(!w2.apply(m));
}

TEST(warp_command) {
    FakeHost plain;
    Session s0(plain, "tok");
    run(s0, "AUTH tok");
    CHECK(run(s0, "WARP 3") == "ERR warp not configured\n");
    CHECK(run(s0, "WARP status") == "WARP unavailable\n");
    WarpConfig c;
    c.chapter_va = 0x1000;
    c.area_va = 0x1001;
    WarpHost h(c);
    Session s(h, "tok");
    CHECK(run(s, "WARP 3").rfind("ERR auth first", 0) == 0);
    run(s, "AUTH tok");
    CHECK(run(s, "WARP 3") == "OK warp chapter=3 (applies where the warp hook runs)\n");
    CHECK(run(s, "WARP status") == "WARP armed chapter=3 area=saved applied=0\n");
    CHECK(run(s, "WARP 4 1") == "OK warp chapter=4 area=1 (applies where the warp hook runs)\n");
    CHECK(run(s, "WARP 99") == "ERR chapter must be 1..16\n");
    CHECK(run(s, "WARP").rfind("ERR WARP <chapter>", 0) == 0 && run(s, "WARP x").rfind("ERR WARP", 0) == 0);
    CHECK(run(s, "WARP off") == "OK warp off\n" && run(s, "WARP status") == "WARP off applied=0\n");
}

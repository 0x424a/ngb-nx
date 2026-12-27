#include "remote_server.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <cstring>
#include <thread>

namespace ngb::remote {
namespace {

std::string err(const std::string& why) { return "ERR " + why + "\n"; }

bool send_all(int fd, const void* p, std::size_t n) {
    const char* c = static_cast<const char*>(p);
    while (n) {
        const ssize_t w = ::send(fd, c, n, 0);
        if (w <= 0) return false;
        c += w;
        n -= static_cast<std::size_t>(w);
    }
    return true;
}

}  // namespace

std::string Session::handle_line(const std::string& line, bool* close, std::vector<std::uint8_t>* binary) {
    *close = false;
    binary->clear();
    Command c;
    if (!parse_line(line, &c)) return line.size() > kMaxLine ? err("line too long") : std::string();
    if (!authed_) {
        if (c.verb != "AUTH") return err("auth first: AUTH <token>");
        if (c.args.size() == 1 && token_equal(c.args[0], token_)) {
            authed_ = true;
            return "OK auth\n";
        }
        if (++auth_failures_ >= kMaxAuthFailures) *close = true;
        std::this_thread::sleep_for(std::chrono::milliseconds(500));   // slows guessing down
        return err("auth");
    }
    return dispatch(c, close, binary);
}

std::string Session::dispatch(const Command& c, bool* close, std::vector<std::uint8_t>* binary) {
    const auto& a = c.args;
    std::string why;
    if (c.verb == "PING") return "PONG\n";
    if (c.verb == "AUTH") return "OK auth\n";
    if (c.verb == "STATUS") return "STATUS " + host_.status() + "\n";
    if (c.verb == "PAD") {
        std::uint32_t m = 0;
        int ms = 0;
        if (a.size() != 2 || !parse_buttons(a[0], &m) || !parse_ms(a[1], &ms)) return err("PAD <A+B|mask> <ms>");
        host_.pad(m, ms);
        return "OK pad " + button_names(m) + " " + std::to_string(ms) + "\n";
    }
    if (c.verb == "PAD_SEQ") {
        std::vector<Step> steps;
        if (a.size() != 1) return err("PAD_SEQ <buttons:ms;wait:ms;...>");
        if (!parse_seq(a[0], &steps, &why)) return err(why);
        for (const Step& s : steps) {
            if (s.mask) host_.pad(s.mask, s.ms);
            else std::this_thread::sleep_for(std::chrono::milliseconds(s.ms));
        }
        return "OK pad_seq " + std::to_string(steps.size()) + "\n";
    }
    if (c.verb == "STICK") {
        Stick s;
        if (!parse_stick(a, &s, &why)) return err(why);
        host_.stick(s);
        return "OK stick\n";
    }
    if (c.verb == "MENU") {
        if (a.size() != 1 || (a[0] != "open" && a[0] != "close")) return err("MENU open|close");
        return host_.menu(a[0] == "open", &why) ? "OK menu " + a[0] + "\n" : err(why);
    }
    if (c.verb == "LAB") {
        if (a.size() != 2) return err("LAB <row> <value>");
        return host_.lab(a[0], a[1], &why) ? "OK lab " + a[0] + "=" + a[1] + "\n" : err(why);
    }
    if (c.verb == "SETTING") {
        if (a.size() == 2 && a[0] == "get") {
            std::string v;
            return host_.setting_get(a[1], &v, &why) ? "SETTING " + a[1] + "=" + v + "\n" : err(why);
        }
        if (a.size() == 3 && a[0] == "set")
            return host_.setting_set(a[1], a[2], &why) ? "OK setting " + a[1] + "=" + a[2] + "\n" : err(why);
        return err("SETTING get <key> | SETTING set <key> <value>");
    }
    if (c.verb == "LOGS") {
        int n = 100;
        if (a.size() == 1) {
            if (!parse_ms(a[0], &n) || n < 1) return err("LOGS [lines]");
        }
        if (n > kMaxLogLines) n = kMaxLogLines;
        std::string text = host_.logs(n);
        if (!text.empty() && text.back() != '\n') text += '\n';
        return "LOGS " + std::to_string(text.size()) + "\n" + text;   // byte count, then the text
    }
    if (c.verb == "EXPORT_LOGS") {
        std::string where;
        return host_.export_logs(&where, &why) ? "OK export_logs " + where + "\n" : err(why);
    }
    if (c.verb == "SCREENSHOT") {
        if (!host_.screenshot(binary, &why)) {
            binary->clear();
            return err(why.empty() ? "screenshot unavailable" : why);
        }
        return png_frame_header(binary->size());
    }
    if (c.verb == "WARP") {
        const char* usage = "WARP <chapter> [area] | WARP off | WARP status";
        if (a.size() == 1 && a[0] == "status") return "WARP " + host_.warp_status() + "\n";
        if (a.size() == 1 && a[0] == "off") return host_.warp_off(&why) ? "OK warp off\n" : err(why);
        int ch = 0, area = -1;
        if (a.empty() || a.size() > 2 || !parse_ms(a[0], &ch) || (a.size() == 2 && !parse_ms(a[1], &area)))
            return err(usage);
        if (!host_.warp(ch, area, &why)) return err(why);
        return "OK warp chapter=" + std::to_string(ch) + (area >= 0 ? " area=" + std::to_string(area) : std::string()) +
               " (applies where the warp hook runs)\n";
    }
    if (c.verb == "QUIT") {
        *close = true;
        host_.quit();
        return "OK quit\n";
    }
    if (c.verb == "RESTART") {
        *close = true;
        return "OK " + host_.restart() + "\n";
    }
    if (c.verb == "BYE") {
        *close = true;
        return "OK bye\n";
    }
    return err("unknown command " + c.verb);
}

TcpServer::~TcpServer() {
    if (listen_fd_ >= 0) ::close(listen_fd_);
}

bool TcpServer::listen(std::string* why) {
    listen_fd_ = ::socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd_ < 0) return *why = "socket() failed", false;
    int one = 1;
    ::setsockopt(listen_fd_, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    sockaddr_in sa{};
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl(opt_.allow_loopback ? INADDR_LOOPBACK : INADDR_ANY);
    sa.sin_port = htons(static_cast<std::uint16_t>(opt_.port));
    if (::bind(listen_fd_, reinterpret_cast<sockaddr*>(&sa), sizeof sa) != 0) return *why = "bind failed", false;
    if (::listen(listen_fd_, 2) != 0) return *why = "listen failed", false;
    socklen_t len = sizeof sa;
    ::getsockname(listen_fd_, reinterpret_cast<sockaddr*>(&sa), &len);
    bound_port_ = ntohs(sa.sin_port);
    return true;
}

void TcpServer::run(const std::atomic<bool>& stop) {
    stop_ = &stop;
    while (!stop.load(std::memory_order_acquire)) {
        pollfd p{listen_fd_, POLLIN, 0};
        if (::poll(&p, 1, opt_.poll_ms) <= 0) continue;
        sockaddr_in peer{};
        socklen_t len = sizeof peer;
        const int fd = ::accept(listen_fd_, reinterpret_cast<sockaddr*>(&peer), &len);
        if (fd < 0) continue;
        if (!lan_peer(ntohl(peer.sin_addr.s_addr), opt_.allow_loopback)) {
            rejected_non_lan.fetch_add(1, std::memory_order_relaxed);
            ::close(fd);
            continue;
        }
        accepted.fetch_add(1, std::memory_order_relaxed);
        serve(fd);
        ::close(fd);
    }
}

void TcpServer::serve(int fd) {
    Session s(host_, token_);
    std::string buf;
    char chunk[512];
    for (;;) {
        if (stop_ && stop_->load(std::memory_order_acquire)) return;   // the game is quitting
        // A second client while this one is served: told and closed (one client at a time).
        pollfd p[2] = {{fd, POLLIN, 0}, {listen_fd_, POLLIN, 0}};
        if (::poll(p, 2, opt_.poll_ms) < 0) return;
        if (p[1].revents & POLLIN) {
            const int other = ::accept(listen_fd_, nullptr, nullptr);
            if (other >= 0) {
                rejected_busy.fetch_add(1, std::memory_order_relaxed);
                const char msg[] = "ERR busy\n";
                send_all(other, msg, sizeof msg - 1);
                ::close(other);
            }
        }
        if (!(p[0].revents & (POLLIN | POLLHUP | POLLERR))) continue;
        const ssize_t r = ::recv(fd, chunk, sizeof chunk, 0);
        if (r <= 0) return;
        buf.append(chunk, static_cast<std::size_t>(r));
        std::size_t nl;
        while ((nl = buf.find('\n')) != std::string::npos) {
            const std::string line = buf.substr(0, nl);
            buf.erase(0, nl + 1);
            bool close = false;
            std::vector<std::uint8_t> bin;
            const std::string reply = s.handle_line(line, &close, &bin);
            commands.fetch_add(1, std::memory_order_relaxed);
            if (!reply.empty() && !send_all(fd, reply.data(), reply.size())) return;
            if (!bin.empty() && !send_all(fd, bin.data(), bin.size())) return;
            if (close) return;
        }
        if (buf.size() > kMaxLine) {
            const char msg[] = "ERR line too long\n";
            send_all(fd, msg, sizeof msg - 1);
            return;
        }
    }
}

}  // namespace ngb::remote

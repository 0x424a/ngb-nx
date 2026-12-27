// ngb-remote: the line protocol of the LAN remote control (RC16 B1), platform-free so it is host-testable.
// One command per line (LF or CRLF), words separated by spaces; replies are text lines ("OK ...", "ERR <why>", "<KEY>
// ...") except SCREENSHOT, which sends "PNG <len>\n" followed by <len> bytes. The first command must be AUTH <token>.
// No file transfer exists apart from log text and the screenshot; nothing reads game data, saves or keys.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ngb::remote {

// Buttons, as the protocol names them (PAD A+B, PAD_SEQ ...). Our own bits: the platform glue maps them onto its pad
// (src/switch/remote). Mask values are stable: "PAD 0x5 100" means A+X.
enum Button : std::uint32_t {
    kA = 1u << 0, kB = 1u << 1, kX = 1u << 2, kY = 1u << 3,
    kL = 1u << 4, kR = 1u << 5, kZL = 1u << 6, kZR = 1u << 7,
    kPlus = 1u << 8, kMinus = 1u << 9,
    kUp = 1u << 10, kDown = 1u << 11, kLeft = 1u << 12, kRight = 1u << 13,
    kLStick = 1u << 14, kRStick = 1u << 15,
    kAllButtons = (1u << 16) - 1,
};

struct Command {
    std::string verb;               // upper-cased
    std::vector<std::string> args;  // as sent
};

// Splits a line into a command; false for an empty or over-long line (kMaxLine).
constexpr std::size_t kMaxLine = 4096;
bool parse_line(const std::string& line, Command* out);

// "A+B+UP", "a|b", "0x5" or "5": the button mask; false on an unknown name or bits outside kAllButtons.
bool parse_buttons(const std::string& s, std::uint32_t* mask);
std::string button_names(std::uint32_t mask);   // "A+B+UP" ("NONE" for 0)

// Durations: 0..kMaxHoldMs milliseconds.
constexpr int kMaxHoldMs = 10000;
bool parse_ms(const std::string& s, int* ms);

// PAD_SEQ "A:100;wait:200;B+UP:50": a press or a pause per step, at most kMaxSteps.
struct Step {
    std::uint32_t mask = 0;   // 0 = wait
    int ms = 0;
};
constexpr std::size_t kMaxSteps = 64;
bool parse_seq(const std::string& s, std::vector<Step>* out, std::string* why);

// STICK L|R x y ms, x and y in -1.0..1.0.
struct Stick {
    bool right = false;
    float x = 0, y = 0;
    int ms = 0;
};
bool parse_stick(const std::vector<std::string>& args, Stick* out, std::string* why);

// LAN only: RFC 1918 private ranges (10/8, 172.16/12, 192.168/16); loopback (127/8) only when allow_loopback (host
// tests). `ipv4` in host byte order.
bool lan_peer(std::uint32_t ipv4, bool allow_loopback);

// The token is the first line of remote.txt, trimmed; empty = remote stays off. Compared in constant time.
std::string token_from_file_text(const std::string& text);
bool token_equal(const std::string& a, const std::string& b);

// "PNG <len>\n" + bytes.
std::string png_frame_header(std::size_t len);

}  // namespace ngb::remote

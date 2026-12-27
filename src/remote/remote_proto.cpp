#include "remote_proto.hpp"

#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <cstring>

namespace ngb::remote {
namespace {

struct Name {
    const char* name;
    std::uint32_t bit;
};
constexpr Name kNames[] = {
    {"A", kA}, {"B", kB}, {"X", kX}, {"Y", kY}, {"L", kL}, {"R", kR}, {"ZL", kZL}, {"ZR", kZR},
    {"PLUS", kPlus}, {"MINUS", kMinus}, {"UP", kUp}, {"DOWN", kDown}, {"LEFT", kLeft}, {"RIGHT", kRight},
    {"LSTICK", kLStick}, {"RSTICK", kRStick},
};

std::string upper(std::string s) {
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

bool parse_uint(const std::string& s, unsigned long* v) {
    if (s.empty()) return false;
    char* end = nullptr;
    errno = 0;
    const unsigned long r = std::strtoul(s.c_str(), &end, 0);
    if (errno != 0 || !end || *end != '\0' || s[0] == '-' || s[0] == '+') return false;
    *v = r;
    return true;
}

bool parse_unit(const std::string& s, float* v) {
    if (s.empty()) return false;
    char* end = nullptr;
    const float r = std::strtof(s.c_str(), &end);
    if (!end || *end != '\0' || !(r >= -1.0f && r <= 1.0f)) return false;
    *v = r;
    return true;
}

}  // namespace

bool parse_line(const std::string& line, Command* out) {
    if (line.size() > kMaxLine) return false;
    std::string l = line;
    while (!l.empty() && (l.back() == '\r' || l.back() == '\n')) l.pop_back();
    std::vector<std::string> words;
    std::string cur;
    for (char c : l) {
        if (c == ' ' || c == '\t') {
            if (!cur.empty()) words.push_back(cur), cur.clear();
        } else {
            cur += c;
        }
    }
    if (!cur.empty()) words.push_back(cur);
    if (words.empty()) return false;
    out->verb = upper(words[0]);
    out->args.assign(words.begin() + 1, words.end());
    return true;
}

bool parse_buttons(const std::string& s, std::uint32_t* mask) {
    if (s.empty()) return false;
    if (std::isdigit(static_cast<unsigned char>(s[0]))) {
        unsigned long v = 0;
        if (!parse_uint(s, &v) || (v & ~static_cast<unsigned long>(kAllButtons))) return false;
        *mask = static_cast<std::uint32_t>(v);
        return true;
    }
    std::uint32_t m = 0;
    std::string cur;
    auto flush = [&]() {
        if (cur.empty()) return false;
        const std::string u = upper(cur);
        cur.clear();
        for (const Name& n : kNames)
            if (u == n.name) {
                m |= n.bit;
                return true;
            }
        return false;
    };
    for (char c : s) {
        if (c == '+' || c == '|') {
            if (!flush()) return false;
        } else {
            cur += c;
        }
    }
    if (!flush()) return false;
    *mask = m;
    return true;
}

std::string button_names(std::uint32_t mask) {
    std::string out;
    for (const Name& n : kNames)
        if (mask & n.bit) out += (out.empty() ? "" : "+") + std::string(n.name);
    return out.empty() ? "NONE" : out;
}

bool parse_ms(const std::string& s, int* ms) {
    unsigned long v = 0;
    if (!parse_uint(s, &v) || v > static_cast<unsigned long>(kMaxHoldMs)) return false;
    *ms = static_cast<int>(v);
    return true;
}

bool parse_seq(const std::string& s, std::vector<Step>* out, std::string* why) {
    out->clear();
    std::size_t at = 0;
    while (at <= s.size()) {
        const std::size_t semi = s.find(';', at);
        const std::string step = s.substr(at, semi == std::string::npos ? std::string::npos : semi - at);
        at = semi == std::string::npos ? s.size() + 1 : semi + 1;
        if (step.empty()) continue;
        const std::size_t colon = step.find(':');
        if (colon == std::string::npos) return *why = "step '" + step + "' needs <buttons|wait>:<ms>", false;
        Step st;
        const std::string what = step.substr(0, colon);
        if (upper(what) != "WAIT" && !parse_buttons(what, &st.mask)) return *why = "unknown buttons '" + what + "'", false;
        if (!parse_ms(step.substr(colon + 1), &st.ms)) return *why = "bad duration in '" + step + "'", false;
        out->push_back(st);
        if (out->size() > kMaxSteps) return *why = "more than " + std::to_string(kMaxSteps) + " steps", false;
    }
    if (out->empty()) return *why = "no steps", false;
    return true;
}

bool parse_stick(const std::vector<std::string>& args, Stick* out, std::string* why) {
    if (args.size() != 4) return *why = "STICK <L|R> <x> <y> <ms>", false;
    const std::string side = upper(args[0]);
    if (side != "L" && side != "R") return *why = "stick is L or R", false;
    out->right = side == "R";
    if (!parse_unit(args[1], &out->x) || !parse_unit(args[2], &out->y)) return *why = "x and y are -1..1", false;
    if (!parse_ms(args[3], &out->ms)) return *why = "bad duration", false;
    return true;
}

bool lan_peer(std::uint32_t ip, bool allow_loopback) {
    if ((ip >> 24) == 10) return true;                       // 10.0.0.0/8
    if ((ip >> 20) == ((172u << 4) | 1u)) return true;       // 172.16.0.0/12
    if ((ip >> 16) == ((192u << 8) | 168u)) return true;     // 192.168.0.0/16
    return allow_loopback && (ip >> 24) == 127;              // 127.0.0.0/8, host tests only
}

std::string token_from_file_text(const std::string& text) {
    std::string first = text.substr(0, text.find('\n'));
    while (!first.empty() && (first.back() == '\r' || first.back() == ' ' || first.back() == '\t')) first.pop_back();
    std::size_t b = 0;
    while (b < first.size() && (first[b] == ' ' || first[b] == '\t')) ++b;
    return first.substr(b);
}

bool token_equal(const std::string& a, const std::string& b) {
    unsigned char diff = static_cast<unsigned char>(a.size() != b.size());
    const std::size_t n = a.size() < b.size() ? a.size() : b.size();
    for (std::size_t i = 0; i < n; ++i) diff |= static_cast<unsigned char>(a[i] ^ b[i]);
    return diff == 0 && !a.empty();
}

std::string png_frame_header(std::size_t len) { return "PNG " + std::to_string(len) + "\n"; }

}  // namespace ngb::remote

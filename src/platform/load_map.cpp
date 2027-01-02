// SPDX-License-Identifier: GPL-3.0-or-later
#include "load_map.hpp"

#include <sys/stat.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <sstream>

namespace ngb::platform {
namespace {
constexpr std::uint32_t kMaxCount = 4096, kMaxStride = 1u << 20;
std::string trim(const std::string& s) {
    const std::size_t a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}
bool number(const std::string& s, std::uint32_t* out) {
    if (s.empty() || s[0] == '-') return false;
    char* end = nullptr;
    const unsigned long long v = std::strtoull(s.c_str(), &end, 0);
    if (*end || v > 0xFFFFFFFFull) return false;
    *out = static_cast<std::uint32_t>(v);
    return true;
}
std::string hex(std::uint32_t v) {
    char b[16];
    std::snprintf(b, sizeof b, "0x%x", v);
    return b;
}
}  // namespace

LoadMap parse_load_map(const std::string& text) {
    LoadMap m;
    std::istringstream in(text);
    std::string raw;
    for (int n = 1; std::getline(in, raw); ++n) {
        auto bad = [&](const char* why) {
            m.error = "line " + std::to_string(n) + ": " + why;
            return m;
        };
        const std::string line = trim(raw);
        if (line.empty() || line[0] == '#') continue;
        const std::size_t eq = line.find('='), q1 = line.find('"'), q2 = q1 == std::string::npos ? q1 : line.find('"', q1 + 1);
        if (eq == std::string::npos || q1 == std::string::npos || q2 == std::string::npos || q1 < eq || !trim(line.substr(eq + 1, q1 - eq - 1)).empty())
            return bad("expected name = \"...\"");
        const std::string rest = trim(line.substr(q2 + 1));
        if (!rest.empty() && rest[0] != '#') return bad("text after the value");
        const std::string name = trim(line.substr(0, eq)), val = line.substr(q1 + 1, q2 - q1 - 1);
        if (name == "title") {
            if (val.size() != 40 || val.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) return bad("title needs 40 hex digits");
            m.title = val;
            std::transform(m.title.begin(), m.title.end(), m.title.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            continue;
        }
        if (name.empty() || m.entries.count(name)) return bad("missing or repeated name");
        LoadMap::Entry e;
        std::istringstream words(val);
        std::string w;
        while (words >> w) {
            if (w == "unsure") {
                e.unsure = true;
                continue;
            }
            const std::size_t at = w.find('=');
            std::uint32_t v = 0;
            if (at == std::string::npos || !at || !number(w.substr(at + 1), &v)) return bad("expected word=number");
            e.v[w.substr(0, at)] = v;
        }
        if (e.get("count") > kMaxCount || e.get("stride") > kMaxStride) return bad("count or stride too large");
        m.entries[name] = e;
    }
    if (m.title.empty()) m.error = "no title";
    return m;
}

LoadMapChoice choose_load_map(const std::string& sd_path, const std::string& romfs_path) {
    LoadMapChoice c;
    for (const bool sd : {true, false}) {
        const std::string& p = sd ? sd_path : romfs_path;
        struct stat st {};
        if (p.empty() || ::stat(p.c_str(), &st) != 0) continue;
        c.source = sd ? "sd" : "romfs";
        std::ifstream f(p, std::ios::binary);
        if (!S_ISREG(st.st_mode) || st.st_size > 65536 || !f) c.map.error = "could not be read";
        else c.map = parse_load_map(std::string(std::istreambuf_iterator<char>(f), {}));
        break;
    }
    return c;
}

bool LoadWatch::rd(std::uint32_t va, std::uint32_t width, std::uint32_t* out) const {
    if (!va || (width != 1 && width != 2 && width != 4)) return false;
    const std::uint8_t* p = read_(va, width);
    if (!p) return false;
    std::uint32_t v = 0;
    for (std::uint32_t i = 0; i < width; ++i) v |= static_cast<std::uint32_t>(static_cast<const volatile std::uint8_t*>(p)[i]) << (8 * i);
    *out = v;
    return true;
}
bool LoadWatch::value(const char* name, std::uint32_t* out) const {
    const LoadMap::Entry* e = m_.find(name);
    return e && rd(e->get("at"), e->get("width", 4), out);
}
std::vector<std::uint32_t> LoadWatch::list(const char* name) const {
    std::vector<std::uint32_t> r;
    const LoadMap::Entry* e = m_.find(name);
    for (std::uint32_t i = 0; e && i < e->get("count"); ++i) {
        std::uint32_t v = 0;
        if (!rd(e->get("at") + 2 * i, 2, &v) || v == e->get("none", 0xFFFF)) break;
        r.push_back(v);
    }
    return r;
}

// At most 40 change lines per 10 s: a room that is loaded and dropped every frame must not fill the log.
void LoadWatch::say(std::uint64_t t, const std::string& s) {
    if (t - window_ >= 10000) {
        if (unsaid_) line_("LOAD_LINES_SKIPPED n=" + std::to_string(unsaid_));
        window_ = t;
        in_window_ = unsaid_ = 0;
    }
    if (++in_window_ > 40) ++unsaid_;
    else line_(s);
}

void LoadWatch::sample(std::uint64_t t) {
    std::uint32_t v = 0;
    const int stage0 = stage_, room0 = room_, key0 = key_;
    if (value("stage", &v)) stage_ = static_cast<int>(v);
    if (value("room", &v)) room_ = static_cast<int>(v);
    if (value("story_key", &v)) key_ = static_cast<int>(v);
    if (stage_ != stage0 || key_ != key0) {
        std::uint32_t ch = 0;
        const bool has = value("chapter", &ch);
        say(t, "STAGE " + hex(static_cast<std::uint32_t>(stage_)) + q("stage") + " from=" + (stage0 < 0 ? std::string("-") : hex(static_cast<std::uint32_t>(stage0))) +
                   " story_key=" + (key_ < 0 ? std::string("-") : hex(static_cast<std::uint32_t>(key_))) + q("story_key") +
                   (has ? " chapter=" + hex(ch) + q("chapter") : std::string()));
    }
    if (room_ != room0) say(t, "ROOM " + hex(static_cast<std::uint32_t>(room_)) + q("room") + " from=" + (room0 < 0 ? std::string("-") : hex(static_cast<std::uint32_t>(room0))));

    // Blocks: which rooms are in memory, what is locked, and the arena's free space and largest hole.
    std::uint64_t print = 1469598103934665603ull;
    auto mix = [&print](std::uint64_t x) { print = (print ^ x) * 1099511628211ull; };
    std::map<std::uint32_t, Room> now;
    const LoadMap::Entry* b = m_.find("blocks");
    const LoadMap::Entry* a = m_.find("arena");
    std::uint32_t lo = 0, hi = 0;
    bool arena = a && rd(a->get("low"), 4, &lo) && rd(a->get("high"), 4, &hi);
    const std::uint32_t mask = a ? a->get("mask", 0xFFFFFFFFu) : 0xFFFFFFFFu;
    lo &= mask;
    hi &= mask;
    arena = arena && lo && hi > lo;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> used;
    for (std::uint32_t i = 0; b && i < b->get("count"); ++i) {
        const std::uint32_t at = b->get("at") + i * b->get("stride");
        std::uint32_t on = 0, rm = 0, start = 0, size = 0, lock = 0;
        if (!rd(at + b->get("used"), 1, &on) || !on) continue;
        if (!rd(at + b->get("room"), 2, &rm) || !rd(at + b->get("start"), 4, &start) || !rd(at + b->get("size"), 4, &size)) continue;
        rd(at + b->get("locked"), 1, &lock);
        start &= mask;
        mix(i), mix(rm), mix(start), mix(size), mix(lock);
        if (rm != b->get("none", 0xFFFF)) {
            Room& r = now[rm];
            ++r.blocks;
            r.bytes += size;
            r.locked += lock ? 1 : 0;
        }
        if (arena && start >= lo && start < hi) used.emplace_back(start, std::min(size, hi - start));
    }
    if ((arena_ok_ = arena && b)) {
        std::sort(used.begin(), used.end());
        std::uint32_t at = lo, sum = 0, hole = 0;
        for (const auto& u : used) {
            if (u.first > at) sum += u.first - at, hole = std::max(hole, u.first - at);
            at = std::max(at, u.first + u.second);
        }
        if (hi > at) sum += hi - at, hole = std::max(hole, hi - at);
        free_ = sum;
        hole_ = hole;
        free_low_ = std::min(free_low_, sum);
        hole_low_ = std::min(hole_low_, hole);
    }
    auto space = [&] { return arena_ok_ ? " arena_free_kib=" + std::to_string(free_ >> 10) + " largest_hole_kib=" + std::to_string(hole_ >> 10) : std::string(); };
    for (const auto& kv : now) {
        const auto was = rooms_.find(kv.first);
        const std::string id = hex(kv.first);
        const Room& r = kv.second;
        if (was == rooms_.end() || !was->second.blocks)
            say(t, "ROOM_IN " + id + " blocks=" + std::to_string(r.blocks) + " kib=" + std::to_string(r.bytes >> 10) + " locked=" + std::to_string(r.locked) + space());
        else if (!r.locked != !was->second.locked) say(t, std::string(r.locked ? "ROOM_LOCK " : "ROOM_UNLOCK ") + id);
    }
    for (const auto& kv : rooms_)
        if (!now.count(kv.first)) say(t, "ROOM_OUT " + hex(kv.first) + " kib=" + std::to_string(kv.second.bytes >> 10) + space());
    rooms_ = std::move(now);
    for (const std::uint32_t w : list("wanted")) mix(w);
    if (print != print_) print_ = print, still_since_ = t;

    // Requests: how long each one waits. Logged when it ends slowly; a fast load shows as ROOM_IN.
    const LoadMap::Entry* e = m_.find("queue");
    std::uint64_t stuck = 0;
    if (e) req_.resize(e->get("count"));
    for (std::uint32_t i = 0; e && i < e->get("count"); ++i) {
        const std::uint32_t at = e->get("at") + i * e->get("stride");
        std::uint32_t st = 0, cmd = 0, rm = 0;
        if (!rd(at + e->get("state"), 1, &st) || !rd(at + e->get("command"), 1, &cmd) || !rd(at + e->get("room"), 2, &rm)) continue;
        const bool busy = st != e->get("idle") && (cmd == e->get("load", ~0u) || cmd == e->get("load2", ~0u));
        Request& r = req_[i];
        if (r.busy && (!busy || r.room != rm)) {
            const std::uint64_t ms = t - r.since;
            if (ms >= 2000) say(t, "LOAD_SLOW room=" + hex(r.room) + " command=" + std::to_string(r.command) + " ms=" + std::to_string(ms) + space());
            r.busy = false;
        }
        if (busy && !r.busy) r = Request{true, rm, cmd, t};
        if (busy && !rooms_.count(rm)) {
            const std::uint64_t since = std::max(r.since, still_since_);
            if (!stuck || since < stuck) stuck = since;
        }
    }
    stuck_since_ = seen_ ? stuck : 0;

    const LoadMap::Entry* d = m_.find("load_dest");
    if (d && rd(d->get("at"), 4, &v)) {
        const bool full = v == d->get("full", 0xFFFFFFFFu) && load_ms(t) > 0;
        if (full && !dest_full_) {
            std::string rq;
            for (const Request& r : req_)
                if (r.busy) rq += " " + hex(r.room);
            say(t, std::string("LOAD_NO_SPACE") + q("load_dest") + " waiting:" + rq + space());
        }
        dest_full_ = full;
    }
    seen_ = true;
}

std::uint64_t LoadWatch::load_ms(std::uint64_t t) const {
    std::uint64_t ms = 0;
    for (const Request& r : req_)
        if (r.busy) ms = std::max(ms, t - r.since + 1);
    return ms;
}

std::string LoadWatch::summary() {
    std::string s = "SUM_LOAD stage=" + (stage_ < 0 ? std::string("-") : hex(static_cast<std::uint32_t>(stage_))) + " room=" +
                    (room_ < 0 ? std::string("-") : hex(static_cast<std::uint32_t>(room_))) + " resident=";
    bool any = false;
    for (const auto& kv : rooms_) s += std::string(any ? "," : "") + hex(kv.first) + (kv.second.locked ? "L" : ""), any = true;
    if (!any) s += "none";
    if (arena_ok_)
        s += " arena_free_kib=" + std::to_string(free_ >> 10) + " largest_hole_kib=" + std::to_string(hole_ >> 10) + " lowest=" +
             std::to_string(free_low_ >> 10) + "/" + std::to_string(hole_low_ >> 10);
    unsigned busy = 0;
    for (const Request& r : req_) busy += r.busy;
    return s + " waiting=" + std::to_string(busy);
}

std::string LoadWatch::dump() {
    std::string s = summary() + "\n";
    for (const auto& kv : rooms_)
        s += "  room " + hex(kv.first) + " blocks=" + std::to_string(kv.second.blocks) + " kib=" + std::to_string(kv.second.bytes >> 10) +
             " locked=" + std::to_string(kv.second.locked) + "\n";
    for (const char* n : {"wanted", "working", "scripted"}) {
        if (!m_.find(n)) continue;
        s += std::string("  ") + n + q(n) + ":";
        for (const std::uint32_t v : list(n)) s += " " + hex(v);
        s += "\n";
    }
    if (const LoadMap::Entry* e = m_.find("rooms"))
        for (std::uint32_t i = 0; i < e->get("count"); ++i) {
            const std::uint32_t at = e->get("at") + i * e->get("stride");
            std::uint32_t rm = 0, on = 0, keep = 0;
            if (!rd(at + e->get("room"), 2, &rm) || !rd(at + e->get("active"), 1, &on)) continue;
            rd(at + e->get("persistent"), 1, &keep);
            s += "  slot " + std::to_string(i) + " room=" + hex(rm) + " active=" + std::to_string(on) + " persistent=" + std::to_string(keep) + "\n";
        }
    if (const LoadMap::Entry* e = m_.find("queue")) {
        std::uint32_t h = 0, tl = 0;
        if (e->get("head") && rd(e->get("head"), 1, &h) && rd(e->get("tail"), 1, &tl)) s += "  queue head=" + std::to_string(h) + " tail=" + std::to_string(tl) + "\n";
        for (std::uint32_t i = 0; i < e->get("count"); ++i) {
            const std::uint32_t at = e->get("at") + i * e->get("stride");
            std::uint32_t st = 0, cmd = 0, rm = 0;
            if (!rd(at + e->get("state"), 1, &st) || !rd(at + e->get("command"), 1, &cmd) || !rd(at + e->get("room"), 2, &rm) || st == e->get("idle")) continue;
            s += "  request " + std::to_string(i) + " state=" + std::to_string(st) + " command=" + std::to_string(cmd) + " room=" + hex(rm) +
                 " in_memory=" + (rooms_.count(rm) ? "yes" : "no") + "\n";
        }
    }
    return s;
}

}  // namespace ngb::platform

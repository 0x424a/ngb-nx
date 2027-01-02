// SPDX-License-Identifier: GPL-3.0-or-later
// The load map's parser and watch (load_map.hpp) on a made-up title, and the progress watchdog (progress_watch.hpp).
#include <unistd.h>

#include <cstdlib>
#include <cstring>
#include <fstream>

#include "check.hpp"
#include "log_watch.hpp"

using namespace ngb::platform;

namespace {
bool has(const std::string& s, const std::string& w) { return s.find(w) != std::string::npos; }
const char* const kTitle = "title = \"0123456789abcdef0123456789ABCDEF01234567\"\n";
const char* const kMap =
    "# a made-up title\n"
    "title = \"0123456789abcdef0123456789ABCDEF01234567\"\n"
    "stage = \"at=0x10 width=2\"\n"
    "room = \"at=0x12 width=2\"   # comment\n"
    "story_key = \"at=0x14 width=1 unsure\"\n"
    "blocks = \"at=0x100 stride=0x10 count=4 start=0 size=4 room=8 used=10 locked=11 none=0xFFFF\"\n"
    "arena = \"low=0x20 high=0x24 mask=0x0FFFFFFF\"\n"
    "wanted = \"at=0x30 count=4 none=0xFFFF\"\n"
    "queue = \"at=0x200 stride=8 count=3 state=0 command=1 room=2 idle=3 load=7 load2=8 head=0x28 tail=0x29\"\n"
    "load_dest = \"at=0x2C full=0xFFFFFFFF unsure\"\n";

struct Title {
    std::uint8_t ram[0x400] = {};
    std::vector<std::string> lines;
    LoadWatch w{parse_load_map(kMap),
                [this](std::uint32_t va, std::uint32_t n) { return va + n <= sizeof ram ? ram + va : nullptr; },
                [this](const std::string& s) { lines.push_back(s); }};
    void p(std::uint32_t at, std::uint32_t v, int n) { for (int i = 0; i < n; ++i) ram[at + i] = static_cast<std::uint8_t>(v >> (8 * i)); }
    Title() {
        p(0x20, 0x80001000, 4), p(0x24, 0x80011000, 4);   // 64 KiB arena, stored as an alias
        for (int i = 0; i < 4; ++i) p(0x30 + 2 * i, 0xFFFF, 2);
        for (int i = 0; i < 3; ++i) p(0x200 + 8 * i, 3, 1);
    }
    void block(int i, std::uint32_t start, std::uint32_t size, std::uint32_t room, bool used, bool lock) {
        const std::uint32_t at = 0x100 + 0x10 * i;
        p(at, 0x80000000 | start, 4), p(at + 4, size, 4), p(at + 8, room, 2), p(at + 10, used, 1), p(at + 11, lock, 1);
    }
    void request(int i, int state, int cmd, int room) { p(0x200 + 8 * i, state, 1), p(0x201 + 8 * i, cmd, 1), p(0x202 + 8 * i, room, 2); }
    std::string all() const { std::string s; for (const auto& l : lines) s += l + "\n"; return s; }
};
}  // namespace

TEST(parser) {
    const LoadMap m = parse_load_map(kMap);
    CHECK(m.ok() && m.title == "0123456789abcdef0123456789abcdef01234567" && m.entries.size() == 8);
    CHECK(m.find("story_key")->unsure && !m.find("stage")->unsure && m.find("blocks")->get("stride") == 0x10);
    CHECK(!parse_load_map("stage = \"at=1\"\n").ok());   // no title
    CHECK(parse_load_map(std::string(kTitle) + "stage = \"at=zz\"\n").error == "line 2: expected word=number");
    CHECK(parse_load_map(std::string(kTitle) + "stage = at\n").error == "line 2: expected name = \"...\"");
    CHECK(parse_load_map(std::string(kTitle) + "q = \"count=999999\"\n").error == "line 2: count or stride too large");
    CHECK(!parse_load_map("title = \"12\"\n").ok());
}

TEST(sd_file_wins_over_the_packed_one) {
    char t[] = "/tmp/ngb-loadmap-XXXXXX";
    const std::string d = mkdtemp(t);
    CHECK(std::string(choose_load_map(d + "/a", d + "/b").source) == "none");
    std::ofstream(d + "/b") << kMap;
    CHECK(std::string(choose_load_map(d + "/a", d + "/b").source) == "romfs" && choose_load_map(d + "/a", d + "/b").map.ok());
    std::ofstream(d + "/a") << "broken";
    CHECK(std::string(choose_load_map(d + "/a", d + "/b").source) == "sd" && !choose_load_map(d + "/a", d + "/b").map.ok());
    std::system(("rm -rf " + d).c_str());
}

TEST(rooms_locks_and_the_largest_hole) {
    Title t;
    t.p(0x10, 5, 2), t.p(0x12, 0x21, 2);
    t.block(0, 0x1000, 0x4000, 0x21, true, true);
    t.w.sample(1000);
    CHECK(has(t.all(), "STAGE 0x5 from=- story_key=0x0?"));
    CHECK(has(t.all(), "ROOM 0x21 from=-"));
    CHECK(has(t.all(), "ROOM_IN 0x21 blocks=1 kib=16 locked=1 arena_free_kib=48 largest_hole_kib=48"));
    t.lines.clear();
    t.block(1, 0x9000, 0x2000, 0x22, true, false);   // splits the free space: 16 + 24 KiB
    t.w.sample(1250);
    CHECK(has(t.all(), "ROOM_IN 0x22 blocks=1 kib=8 locked=0 arena_free_kib=40 largest_hole_kib=24"));
    t.block(0, 0x1000, 0x4000, 0x21, true, false);
    t.block(1, 0, 0, 0xFFFF, false, false);
    t.w.sample(1500);
    CHECK(has(t.all(), "ROOM_UNLOCK 0x21") && has(t.all(), "ROOM_OUT 0x22 kib=8"));
    CHECK(has(t.w.summary(), "resident=0x21 arena_free_kib=48 largest_hole_kib=48 lowest=40/24 waiting=0"));
    t.lines.clear();
    t.w.sample(1750);
    CHECK(t.lines.empty());   // nothing changed, nothing said
}

TEST(a_load_that_cannot_finish) {
    Title t;
    t.block(0, 0x1000, 0x8000, 0x21, true, true);
    t.w.sample(1000);
    t.request(1, 0, 7, 0x30);
    t.p(0x2C, 0xFFFFFFFF, 4);
    for (std::uint64_t ms = 1250; ms <= 30000; ms += 250) t.w.sample(ms);
    CHECK(has(t.all(), "LOAD_NO_SPACE? waiting: 0x30 arena_free_kib=32"));
    CHECK(t.w.stuck_ms(30000) == 28750);
    CHECK(t.w.load_ms(30000) >= 28750);
    CHECK(has(t.w.dump(), "request 1 state=0 command=7 room=0x30 in_memory=no"));
    t.block(1, 0x9000, 0x1000, 0x22, true, false);   // something moved: not stuck from here
    t.w.sample(30250);
    CHECK(t.w.stuck_ms(30250) == 0);
    t.request(1, 3, 7, 0x30);
    t.w.sample(31250);
    CHECK(has(t.all(), "LOAD_SLOW room=0x30 command=7 ms=30000"));
    CHECK(t.w.load_ms(31250) == 0 && t.w.stuck_ms(31250) == 0);
}

TEST(bad_guest_pointers_and_floods_are_harmless) {
    Title t;
    std::memset(t.ram, 0xFF, sizeof t.ram);
    t.w.sample(1000);
    std::memset(t.ram, 0, sizeof t.ram);
    for (int i = 0; i < 400; ++i) t.p(0x12, i, 2), t.w.sample(1250 + 20 * i);
    CHECK(t.lines.size() < 60);
    t.p(0x12, 999, 2);
    t.w.sample(20000);
    CHECK(has(t.all(), "LOAD_LINES_SKIPPED n="));
    CHECK(!t.w.dump().empty());
    LoadWatch none(parse_load_map(kMap), [](std::uint32_t, std::uint32_t) -> const std::uint8_t* { return nullptr; }, [](const std::string&) {});
    none.sample(1);
    none.sample(300);
    CHECK(none.stage() == -1 && none.stuck_ms(300) == 0);
}

namespace {
struct Run {
    ProgressWatch w;
    ProgressIn in;
    std::string log;
    // `ms` of time in 250 ms polls; each poll adds to the counters
    void go(std::uint64_t ms, unsigned presents, unsigned flips, unsigned builds = 0, std::uint64_t load = 0, std::uint64_t stuck = 0) {
        for (std::uint64_t i = 0; i < ms; i += 250) {
            in.t_ms += 250, in.presents += presents, in.flips += flips, in.builds += builds;
            in.load_ms = load ? load + i : 0, in.stuck_ms = stuck ? stuck + i : 0;
            for (const auto& r : w.feed(in)) log += std::string(ProgressWatch::name(r.kind)) + (r.over ? " over " : " at ") + std::to_string(r.ms) + "\n";
        }
    }
};
}  // namespace

TEST(no_game_frame_is_reported_once_and_its_end_too) {
    Run r;
    r.in.playing = true;
    r.go(5000, 15, 7);
    r.go(60000, 15, 0);
    CHECK(r.log == "no-game-frame at 15000\n");
    r.go(1000, 15, 7);
    CHECK(r.log == "no-game-frame at 15000\nno-game-frame over 60250\n");
}

TEST(no_present) {
    Run r;
    r.in.playing = true;
    r.go(1000, 15, 7);
    r.go(9000, 0, 7);
    r.go(1000, 15, 7);
    CHECK(r.log == "no-present at 8000\nno-present over 9250\n");
}

TEST(no_false_alarm_in_menu_start_or_first_run) {
    Run r;
    r.go(200000, 0, 0);           // start-up
    r.in.playing = true;
    r.go(1000, 15, 7);
    r.in.playing = false;
    r.go(200000, 15, 0);          // our menu or HOME
    r.in.playing = true;
    r.go(14000, 15, 0);
    r.go(250, 15, 1);
    CHECK(r.log.empty());
    r.go(100000, 15, 0, 1);       // pipelines being built
    CHECK(r.log.empty());
    r.go(60000, 15, 0, 1);        // but not for ever
    CHECK(r.log == "no-game-frame at 135000\n" || has(r.log, "no-game-frame at 13"));
}

TEST(loads) {
    Run r;
    r.in.playing = true;
    r.go(60000, 15, 7, 0, 1);
    r.go(1000, 15, 7);
    CHECK(has(r.log, "long-load at 45001\nlong-load over "));
    r.log.clear();
    r.go(30000, 15, 7, 0, 0, 1);
    r.go(1000, 15, 7);
    CHECK(has(r.log, "stuck-load at 20001\nstuck-load over "));
}

TEST(incident_writes_the_state_once_and_a_wrong_title_is_refused) {
    char tmp[] = "/tmp/ngb-logwatch-XXXXXX";
    const std::string d = mkdtemp(tmp);
    for (const bool right : {true, false}) {
        ngb::evlog::reset_for_test();
        ngb::evlog::enable(true);
        DiagLog diag;
        LogSession s(diag);
        CHECK(!s.open(d).empty());
        Title t;
        t.p(0x10, 5, 2), t.p(0x12, 0x21, 2);
        int probes = 0;
        LogWatch::Hooks h;
        h.title = [&] { return std::string(right ? "0123456789abcdef0123456789abcdef01234567" : "ffffffffffffffffffffffffffffffffffffffff"); };
        h.guest = [&](std::uint32_t va, std::uint32_t n) -> const std::uint8_t* { return va + n <= sizeof t.ram ? t.ram + va : nullptr; };
        h.parked = [] { return false; };
        h.progress = [](ProgressIn* in) { in->presents = in->flips = 7, in->playing = true; };   // nothing moves
        h.probe = [&] { ++probes; return std::string("scheduler state\n"); };
        LoadMapChoice c;
        c.map = parse_load_map(kMap);
        c.source = "sd";
        LogWatch w(s, std::move(h), c);
        for (std::uint64_t ms = 250; ms < 40000; ms += 250) w.poll(ms);
        std::ifstream f(s.dir() + "/events-00" + std::to_string(s.run()) + ".txt");   // written by the incident itself
        const std::string e((std::istreambuf_iterator<char>(f)), {});
        CHECK(probes == 2);   // no-present and no-game-frame, once each
        CHECK(has(e, "INCIDENT no-present ms=8000") && has(e, "STATE for no-game-frame\n") && has(e, "scheduler state\n"));
        CHECK(has(e, "LOAD_MAP source=sd rows=8 use=yes") == right);
        CHECK(has(e, "refused: made for another title") == !right);
        CHECK(has(e, "st=0x5 rm=0x21") == right);
    }
    std::system(("rm -rf " + d).c_str());
}

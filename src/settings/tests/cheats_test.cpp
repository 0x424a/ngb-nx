// SPDX-License-Identifier: GPL-3.0-or-later
// The cheats mechanism (src/settings/cheats.hpp): table parsing and the engine, over a fake guest memory. Synthetic
// addresses and bytes only.
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <thread>
#include <vector>

#include "../cheats.hpp"

static int g_checks = 0, g_failed = 0;
#define CHECK(c) do { ++g_checks; if (!(c)) { ++g_failed; std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

using namespace ngb::cheats;

namespace {
struct FakeGuest : IGuestPatcher {
    std::map<std::uint32_t, std::uint8_t> mem;   // only these addresses are mapped
    int writes = 0;
    FakeGuest() { for (std::uint32_t a = 0x1000; a < 0x1100; ++a) mem[a] = static_cast<std::uint8_t>(a & 0xFF); }
    bool read(std::uint32_t addr, std::uint8_t* out, std::size_t n) override {
        for (std::size_t i = 0; i < n; ++i) { auto it = mem.find(addr + i); if (it == mem.end()) return false; out[i] = it->second; }
        return true;
    }
    bool write(std::uint32_t addr, const std::uint8_t* in, std::size_t n) override {
        for (std::size_t i = 0; i < n; ++i) if (!mem.count(addr + i)) return false;
        for (std::size_t i = 0; i < n; ++i) mem[addr + i] = in[i];
        ++writes;
        return true;
    }
    std::uint8_t at(std::uint32_t a) { return mem[a]; }
};

Row row(const char* id, std::uint32_t addr, std::vector<std::uint8_t> b) {
    Row r;
    r.id = id;
    r.label = id;
    r.patches.push_back({addr, std::move(b)});
    return r;
}
}  // namespace

static void test_parse() {
    const char* text =
        "[cheat_ABCDEF01_b-row]\nlabel = \"Second\"\norder = 2\npatch0 = \"0x1000=90 90\"\n"
        "[cheat_abcdef01_a_row]\nlabel = \"First\"\nhelp = \"One line.\"\norder = 1\npatch0 = \"00001010=01\"\npatch1 = \"0x1020 = de ad be ef\"\n"
        "[cheat_abcdef01_nolabel]\npatch0 = \"0x1000=00\"\n"
        "[cheat_abcdef01_badbytes]\nlabel = \"x\"\npatch0 = \"0x1000=0\"\n"
        "[cheat_abcdef01_badaddr]\nlabel = \"x\"\npatch0 = \"zz=00\"\n"
        "[cheat_nothex_row]\nlabel = \"x\"\npatch0 = \"0x1000=00\"\n"
        "[other]\nx = 1\n";
    const Table t = parse(text);
    const std::string disc = "ABCDEF01";   // hash case does not matter
    const std::vector<Row>& rows = rows_for(t, disc);
    CHECK(rows.size() == 2);
    CHECK(rows.size() == 2 && rows[0].id == "a_row" && rows[0].label == "First" && rows[0].help == "One line.");
    CHECK(rows.size() == 2 && rows[0].patches.size() == 2 && rows[0].patches[0].addr == 0x1010 && rows[0].patches[1].bytes.size() == 4);
    CHECK(rows.size() == 2 && rows[1].id == "b-row" && rows[1].patches[0].bytes == std::vector<std::uint8_t>({0x90, 0x90}));
    CHECK(t.warnings.size() == 5);   // nolabel, badbytes, badaddr, nothex, other
    CHECK(rows_for(t, "ffff").empty());
    CHECK(parse("[cheat_abc_r]\nlabel = \"unterminated\n").warnings.size() == 1 && parse("not toml at all").by_disc.empty());
    // limits: too long a label, too many rows
    std::string many;
    for (int i = 0; i < 14; ++i) many += "[cheat_aa_r" + std::to_string(i) + "]\nlabel = \"r\"\npatch0 = \"0x1000=00\"\n";
    CHECK(parse(many).by_disc["aa"].size() == kMaxRows && parse(many).warnings.size() == 2);
    CHECK(parse("[cheat_aa_r]\nlabel = \"" + std::string(41, 'x') + "\"\npatch0 = \"0x1000=00\"\n").by_disc.empty());
}

static void test_example_file_is_empty() {
    std::ifstream f("../../../docs/examples/cheats.example.toml");
    CHECK(static_cast<bool>(f));
    std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    const Table t = parse(text);
    CHECK(t.by_disc.empty() && t.warnings.empty());
    CHECK(load_file("/nonexistent/cheats.toml").by_disc.empty() && load_file("/nonexistent/cheats.toml").warnings.empty());
}

static void test_engine() {
    FakeGuest g;
    Engine e(g, {row("a", 0x1000, {1, 2, 3}), row("b", 0x1002, {9, 9}), row("bad", 0x5000, {1})});
    CHECK(!e.master() && e.active_count() == 0 && !e.tainted());   // off at construction
    CHECK(e.set_row(0, true) && e.row_wanted(0) && !e.row_on(0) && g.writes == 0);   // wish only, master off
    CHECK(e.set_master(true) && e.master() && e.row_on(0) && g.at(0x1000) == 1 && g.at(0x1002) == 3 && e.tainted());
    CHECK(e.set_row(1, true) && g.at(0x1002) == 9);   // overlapping row
    CHECK(!e.set_row(2, true) && !e.row_wanted(2));   // unmapped: refused, nothing written for it
    CHECK(e.active_count() == 2);
    CHECK(e.set_row(0, false) && g.at(0x1000) == 0x00 && g.at(0x1001) == 0x01 && g.at(0x1002) == 9);   // only a's non-overlapped bytes
    CHECK(e.set_master(false) && e.active_count() == 0);
    for (std::uint32_t a = 0x1000; a < 0x1100; ++a) CHECK(g.at(a) == (a & 0xFF));   // every byte back
    CHECK(e.tainted());                                   // never cleared in the session
    CHECK(e.save_blocked(true) && !e.save_blocked(false));
    // wishes survive the master going off and on
    CHECK(e.row_wanted(1) && e.set_master(true) && e.row_on(1) && g.at(0x1003) == 9);
    e.kill();                                             // the chord / crash path
    CHECK(!e.master() && e.active_count() == 0 && g.at(0x1003) == 0x03 && e.row_wanted(1));
    // a row that cannot apply while the master goes on stays off, the others apply
    FakeGuest g2;
    Engine e2(g2, {row("ok", 0x1000, {7}), row("bad", 0x5000, {1})});
    e2.set_row(0, true);
    e2.set_row(1, true);
    CHECK(!e2.set_master(true) && e2.row_on(0) && !e2.row_on(1) && !e2.row_wanted(1));
    // a half-failing multi-patch row is rolled back whole
    FakeGuest g3;
    Row two = row("two", 0x1000, {5});
    two.patches.push_back({0x1050, {6}});
    two.patches.push_back({0x1100, {1, 1}});   // 0x1100 and 0x1101 are unmapped
    Engine e3(g3, {two});
    e3.set_master(true);
    CHECK(!e3.set_row(0, true) && g3.at(0x1000) == 0x00 && g3.at(0x1050) == 0x50 && !e3.tainted());
}

static void test_hold() {
    const Table t = parse(
        "[cheat_aa_held]\nlabel = \"h\"\norder = 1\nhold = true\npatch0 = \"0x1000=64 00\"\n"
        "[cheat_aa_once]\nlabel = \"o\"\norder = 2\npatch0 = \"0x1010=07\"\n"
        "[cheat_aa_off]\nlabel = \"f\"\norder = 3\nhold = false\npatch0 = \"0x1020=07\"\n"
        "[cheat_aa_bad]\nlabel = \"b\"\nhold = \"yes\"\npatch0 = \"0x1030=07\"\n");
    const std::vector<Row> rows = rows_for(t, "aa");
    CHECK(rows.size() == 3 && t.warnings.size() == 1);   // a hold that is not a boolean drops the row
    if (rows.size() != 3) return;
    CHECK(rows[0].hold && !rows[1].hold && !rows[2].hold);   // off unless asked for
    FakeGuest g;
    Engine e(g, rows);
    e.hold();
    CHECK(!e.holding() && g.writes == 0 && !e.tainted());   // master off: no work
    e.set_row(0, true);
    e.hold();
    CHECK(!e.holding() && g.writes == 0);                   // a wish is not a cheat that is on
    e.set_row(0, false);
    CHECK(e.set_master(true) && e.set_row(1, true) && !e.holding());
    g.mem[0x1010] = 0x55;
    const int w = g.writes;
    e.hold();
    CHECK(g.at(0x1010) == 0x55 && g.writes == w);           // a plain row is written once only
    CHECK(e.set_row(0, true) && e.holding() && g.at(0x1000) == 0x64);
    g.mem[0x1000] = 0x10;                                   // the game lowers the value
    e.hold();
    CHECK(g.at(0x1000) == 0x64 && g.at(0x1001) == 0x00 && g.at(0x1010) == 0x55);
    g.mem[0x1000] = 0x10;
    CHECK(e.set_row(0, false) && !e.holding() && g.at(0x1000) == 0x00 && g.at(0x1001) == 0x01);   // the bytes found when it went on
    e.hold();
    CHECK(g.at(0x1000) == 0x00);
    CHECK(e.set_row(0, true) && e.holding());
    e.set_master(false);
    e.hold();
    CHECK(!e.holding() && g.at(0x1000) == 0x00 && g.at(0x1010) == 0x10);
    CHECK(e.set_master(true) && e.holding());               // the wish comes back with the master
    e.kill();
    e.hold();
    CHECK(!e.holding() && g.at(0x1000) == 0x00);
    // overlapping held rows: the newest wins on every frame, and taking it out leaves the older one in force
    FakeGuest g2;
    Row a = row("a", 0x1000, {1, 1}), b = row("b", 0x1001, {2});
    a.hold = b.hold = true;
    Engine e2(g2, {a, b});
    e2.set_master(true);
    e2.set_row(0, true);
    e2.set_row(1, true);
    g2.mem[0x1000] = g2.mem[0x1001] = 0;
    e2.hold();
    CHECK(g2.at(0x1000) == 1 && g2.at(0x1001) == 2);
    e2.set_row(1, false);
    e2.hold();
    CHECK(e2.holding() && g2.at(0x1001) == 1);
}

static void test_expect() {
    const Table t = parse(
        "[cheat_aa_g]\nlabel = \"g\"\nhold = true\nexpect0 = \"0x1040=40 41\"\nexpect1 = \"0x1050=50\"\npatch0 = \"0x1000=64\"\n"
        "[cheat_aa_bad]\nlabel = \"b\"\nexpect0 = \"zz=1\"\npatch0 = \"0x1000=64\"\n"
        "[cheat_aa_only]\nlabel = \"o\"\nexpect0 = \"0x1000=00\"\n");
    const std::vector<Row> rows = rows_for(t, "aa");
    CHECK(rows.size() == 1 && t.warnings.size() == 2 && rows[0].expect.size() == 2 && rows[0].patches.size() == 1);
    if (rows.size() != 1) return;
    FakeGuest g;
    Engine e(g, rows);
    e.set_master(true);
    g.mem[0x1041] = 0;                                      // something else is there
    CHECK(!e.set_row(0, true) && !e.row_wanted(0) && g.writes == 0 && !e.tainted());
    g.mem[0x1041] = 0x41;
    CHECK(e.set_row(0, true) && g.at(0x1000) == 0x64);
    g.mem[0x1000] = 7;
    e.hold();
    CHECK(g.at(0x1000) == 0x64);
    g.mem[0x1000] = 7;
    g.mem[0x1050] = 0;                                      // the data moved away while the row is on
    e.hold();
    CHECK(g.at(0x1000) == 7);
    CHECK(e.set_row(0, false) && g.at(0x1000) == 7 && !e.holding());   // and is not "restored" over the new owner
    Row u = row("u", 0x1000, {1});
    u.expect.push_back({0x5000, {0}});                      // unmapped guard
    Engine e2(g, {u});
    e2.set_master(true);
    CHECK(!e2.set_row(0, true) && g.at(0x1000) == 7);
}

// The guest thread holds while the front end switches the row: after the last "off" the guest's bytes are the originals.
static void test_hold_threads() {
    std::vector<std::uint8_t> ram(0x100, 0xAA);
    FnPatcher p([&](std::uint32_t va, std::uint32_t len) -> std::uint8_t* {
        return va >= 0x1000 && va + len <= 0x1000 + ram.size() ? ram.data() + (va - 0x1000) : nullptr;
    });
    Row r = row("a", 0x1010, {1, 2});
    r.hold = true;
    Engine e(p, {r});
    std::atomic<bool> stop{false};
    std::thread guest([&] { while (!stop.load()) e.hold(); });
    e.set_master(true);
    int bad = 0;
    for (int i = 0; i < 2000; ++i) {
        e.set_row(0, true);
        e.set_row(0, false);
        bad += ram[0x10] != 0xAA || ram[0x11] != 0xAA;
    }
    stop = true;
    guest.join();
    CHECK(bad == 0);
}

static void test_choose_table() {
    const std::string sd = "choose_sd.tmp", rom = "choose_romfs.tmp";
    auto put = [](const std::string& p, const char* text) { std::ofstream(p, std::ios::binary) << text; };
    auto line = [](const Chosen& c) { return boot_summary(c, rows_for(c.table, "aa").size()); };
    const char* one = "[cheat_aa_s]\nlabel = \"s\"\npatch0 = \"0x1000=01\"\n";
    const char* two = "[cheat_aa_r1]\nlabel = \"r\"\npatch0 = \"0x1000=01\"\n[cheat_aa_r2]\nlabel = \"r\"\npatch0 = \"0x1000=01\"\n";
    std::remove(sd.c_str());
    std::remove(rom.c_str());
    CHECK(line(choose_table(sd, rom)) == "source=none rows=0 warnings=0 master=off");
    CHECK(line(choose_table(sd, "")) == "source=none rows=0 warnings=0 master=off");   // no RomFS mounted
    put(rom, two);
    CHECK(line(choose_table(sd, rom)) == "source=romfs rows=2 warnings=0 master=off");
    put(sd, one);
    const Chosen both = choose_table(sd, rom);
    CHECK(line(both) == "source=sd rows=1 warnings=0 master=off" && rows_for(both.table, "aa")[0].id == "s");   // never merged
    put(sd, "[cheat_bb_x]\nlabel = \"x\"\npatch0 = \"0x1000=01\"\n");
    CHECK(line(choose_table(sd, rom)) == "source=sd rows=0 warnings=0 master=off");    // no row for this disc: still the SD's
    put(sd, "not toml at all");
    CHECK(line(choose_table(sd, rom)) == "source=sd rows=0 warnings=1 master=off");
    put(sd, "");
    CHECK(line(choose_table(sd, rom)) == "source=sd rows=0 warnings=0 master=off");    // an empty file turns the packed table off
    CHECK(line(choose_table(".", rom)) == "source=sd rows=0 warnings=1 master=off");   // there, but not a readable file
    std::remove(rom.c_str());
    put(sd, one);
    CHECK(line(choose_table(sd, rom)) == "source=sd rows=1 warnings=0 master=off");
    std::remove(sd.c_str());
}

static void test_fn_patcher() {
    std::vector<std::uint8_t> ram(0x100, 0xAA);
    FnPatcher p([&](std::uint32_t va, std::uint32_t len) -> std::uint8_t* {
        return va >= 0x1000 && va + len <= 0x1000 + ram.size() ? ram.data() + (va - 0x1000) : nullptr;
    });
    Engine e(p, {row("a", 0x1010, {1, 2})});
    CHECK(e.set_master(true) && e.set_row(0, true) && ram[0x10] == 1 && ram[0x11] == 2);
    e.set_master(false);
    CHECK(ram[0x10] == 0xAA && ram[0x11] == 0xAA);
    std::uint8_t b[4];
    CHECK(!p.read(0x2000, b, 4) && !p.write(0x0FFF, b, 2) && !p.read(0x1000, b, 0));
}

int main() {
    test_fn_patcher();
    test_parse();
    test_example_file_is_empty();
    test_choose_table();
    test_engine();
    test_hold();
    test_expect();
    test_hold_threads();
    std::printf("cheats: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}

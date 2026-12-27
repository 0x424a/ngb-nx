// SPDX-License-Identifier: GPL-3.0-or-later
// src/gfx/shader_miss_log.hpp (RC16 L3): each distinct key once, counts kept, lines bounded per call, bounded keys.
#include "../../src/gfx/shader_miss_log.hpp"
#include "test_util.hpp"

#include <thread>

using namespace ngb::gfx;

TEST(each_key_once_with_its_count) {
    ShaderMissLog l;
    CHECK(l.new_lines("vulkan").empty());   // nothing yet: no lines at all
    l.record(0xabc, "spec");
    l.record(0xabc, "spec");
    l.record(0x123, "late");
    const std::vector<std::string> a = l.new_lines("vulkan");
    CHECK_EQ(a.size(), std::size_t(3));
    CHECK(a[0] == "SHADER_MISS backend=vulkan kind=spec key=0000000000000abc nth=1 count=2");
    CHECK(a[1] == "SHADER_MISS backend=vulkan kind=late key=0000000000000123 nth=3 count=1");
    CHECK(a[2] == "SHADER_MISS backend=vulkan total=3 keys=2 overflow=0");
    l.record(0xabc, "spec");
    CHECK(l.new_lines("vulkan").empty());   // an old key again: nothing new to report
    CHECK_EQ(l.total(), std::uint64_t(4));
}

TEST(lines_and_keys_are_bounded) {
    ShaderMissLog l;
    for (std::uint64_t k = 0; k < ShaderMissLog::kMaxKeys + 10; ++k) l.record(k, "pack");
    CHECK_EQ(l.keys(), ShaderMissLog::kMaxKeys);
    std::size_t lines = 0;
    for (int call = 0; call < 100; ++call) {
        const std::vector<std::string> v = l.new_lines("deko3d");
        if (v.empty()) break;
        CHECK(v.size() <= ShaderMissLog::kLinesPerCall + 1);
        lines += v.size() - 1;   // the summary line
    }
    CHECK_EQ(lines, ShaderMissLog::kMaxKeys);
}

TEST(record_and_read_from_two_threads) {
    ShaderMissLog l;
    std::thread t([&] { for (std::uint64_t k = 0; k < 20000; ++k) l.record(k % 300, "spec"); });
    std::size_t seen = 0;
    for (int i = 0; i < 200; ++i)
        for (const std::string& s : l.new_lines("vulkan")) seen += s.find("key=") != std::string::npos;
    t.join();
    for (std::vector<std::string> v; !(v = l.new_lines("vulkan")).empty();)   // the rest, 16 per call
        for (const std::string& s : v) seen += s.find("key=") != std::string::npos;
    CHECK_EQ(seen, std::size_t(300));
}

TEST_MAIN("shader_miss_log")

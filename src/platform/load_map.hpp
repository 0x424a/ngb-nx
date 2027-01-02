// SPDX-License-Identifier: GPL-3.0-or-later
// Load map (docs/architecture/DIAG_LOGS.md): a local file that says where one title keeps its loading state, and a watch that reads
// it from outside and writes what changed to the event log. The file is the player's own, like cheats.toml: never in the
// repository, never in a public build; without it the game runs the same and the log has no load lines.
//
// Format, one value per line, text in quotes, '#' comments:
//   title = "<SHA-1 of the title's image, 40 hex digits>"      the map is refused for any other title
//   <name> = "<word>=<number> <word>=<number> ... [unsure]"     where one thing is (hex or decimal numbers)
// Names and words: stage/room/story_key/chapter: at, width (1, 2 or 4); rooms: at, stride, count, room, active, persistent;
// blocks: at, stride, count, start, size, room, used, locked, and unit-less none (the "no room" id); arena: low, high (addresses of two
// pointers), mask (of the pointers the title stores); wanted/working/scripted: at, count, none; queue: at, stride, count, state, command,
// room, idle (the finished state), load, load2 (commands that load a room), head, tail; load_dest: at, full (the value for "no room").
// "unsure" marks a place nobody has proven: its values carry a '?' in the log.
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace ngb::platform {

struct LoadMap {
    struct Entry {
        std::map<std::string, std::uint32_t> v;
        bool unsure = false;
        std::uint32_t get(const char* k, std::uint32_t def = 0) const {
            const auto it = v.find(k);
            return it == v.end() ? def : it->second;
        }
    };
    std::string title;
    std::map<std::string, Entry> entries;
    std::string error;                     // the first wrong line ("line N: why", never its text); empty: usable
    const Entry* find(const char* name) const {
        const auto it = entries.find(name);
        return it == entries.end() ? nullptr : &it->second;
    }
    bool ok() const { return error.empty() && !entries.empty(); }
};
LoadMap parse_load_map(const std::string& text);

struct LoadMapChoice {
    LoadMap map;
    const char* source = "none";           // sd, romfs or none
};
// The SD card's file when there is one, else the packed one.
LoadMapChoice choose_load_map(const std::string& sd_path, const std::string& romfs_path);

// One reader thread. sample() a few times a second; every guest address goes through `read` (null: not there, the value is skipped).
class LoadWatch {
public:
    using Read = std::function<const std::uint8_t*(std::uint32_t va, std::uint32_t len)>;
    using Line = std::function<void(const std::string&)>;
    LoadWatch(LoadMap m, Read read, Line line) : m_(std::move(m)), read_(std::move(read)), line_(std::move(line)) {}

    void sample(std::uint64_t active_ms);
    // "SUM_LOAD stage=.. room=.. resident=.. arena_free=.. largest_hole=.. low=../.. wanted=.. queue=.."
    std::string summary();
    // Everything the map names, several lines: rooms with their blocks, lists, queue, arena holes.
    std::string dump();

    int stage() const { return stage_; }
    int room() const { return room_; }
    // The longest-waiting load request, ms (0: none).
    std::uint64_t load_ms(std::uint64_t active_ms) const;
    // For how long a load request has waited while its room holds no block and neither blocks nor wishes changed (0: no such).
    std::uint64_t stuck_ms(std::uint64_t active_ms) const { return stuck_since_ ? active_ms - stuck_since_ : 0; }

private:
    struct Room { std::uint32_t blocks = 0, bytes = 0, locked = 0; };
    struct Request { bool busy = false; std::uint32_t room = 0, command = 0; std::uint64_t since = 0; };
    bool rd(std::uint32_t va, std::uint32_t width, std::uint32_t* out) const;
    bool value(const char* name, std::uint32_t* out) const;
    std::vector<std::uint32_t> list(const char* name) const;
    void say(std::uint64_t t, const std::string& s);
    const char* q(const char* name) const { const LoadMap::Entry* e = m_.find(name); return e && e->unsure ? "?" : ""; }

    LoadMap m_;
    Read read_;
    Line line_;
    bool seen_ = false;
    int stage_ = -1, room_ = -1, key_ = -1;
    std::map<std::uint32_t, Room> rooms_;
    std::vector<Request> req_;
    std::uint64_t print_ = 0, still_since_ = 0, stuck_since_ = 0;
    std::uint32_t free_ = 0, hole_ = 0, free_low_ = UINT32_MAX, hole_low_ = UINT32_MAX;
    bool arena_ok_ = false, dest_full_ = false;
    std::uint64_t window_ = 0;
    unsigned in_window_ = 0, unsaid_ = 0;
};

}  // namespace ngb::platform

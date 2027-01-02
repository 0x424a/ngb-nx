// SPDX-License-Identifier: GPL-3.0-or-later
// What the log thread looks at four times a second (docs/architecture/DIAG_LOGS.md): the load map's state (load_map.hpp) and whether
// the game still makes progress (progress_watch.hpp). It reads the game's memory and our counters from outside; nothing reads it back.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>

#include "diag_event.hpp"
#include "diag_session.hpp"
#include "load_map.hpp"
#include "progress_watch.hpp"

namespace ngb::platform {

class LogWatch {
public:
    struct Hooks {
        std::function<std::string()> title;            // the loaded image's SHA-1; "" until the boot has it
        LoadWatch::Read guest;
        std::function<bool()> parked;                  // our menu or HOME
        std::function<void(ProgressIn*)> progress;     // presents, flips, builds, playing
        std::function<std::string()> probe;            // the full state with the guest scheduler (racy: only when it looks stuck)
    };
    LogWatch(LogSession& logs, Hooks h, LoadMapChoice c) : logs_(logs), h_(std::move(h)), map_(std::move(c)) {}

    void poll(std::uint64_t t) {   // running time, ms (LogFlusher::Hooks::poll)
        if (!known_) {
            const std::string id = h_.title();
            if (id.empty()) return;
            known_ = true;
            choose(id);
        }
        const bool parked = h_.parked();
        if (loads_ && !parked) {
            loads_->sample(t);
            evlog::set_where(loads_->stage(), loads_->room());
            if (t >= next_sum_) {
                next_sum_ = t + 10000;
                logs_.events.append(loads_->summary());
            }
        }
        ProgressIn in;
        h_.progress(&in);
        in.t_ms = t;
        in.playing = in.playing && !parked;
        in.load_ms = loads_ ? loads_->load_ms(t) : 0;
        in.stuck_ms = loads_ ? loads_->stuck_ms(t) : 0;
        for (const ProgressWatch::Report& r : progress_.feed(in)) report(r);
    }

private:
    void choose(const std::string& id) {
        const LoadMap& m = map_.map;
        const bool none = map_.source[0] == 'n', match = m.ok() && m.title == id;
        logs_.events.append(std::string("LOAD_MAP source=") + map_.source + " rows=" + std::to_string(m.entries.size()) + " use=" + (match ? "yes" : "no") +
                            (none || match ? "" : m.ok() ? " refused: made for another title" : " refused: " + m.error));
        if (match)
            loads_ = std::make_unique<LoadWatch>(m, h_.guest, [](const std::string& s) { evlog::note(evlog::Area::Load, "%s", s.c_str()); });
    }
    void report(const ProgressWatch::Report& r) {
        evlog::note(evlog::Area::Load, "%s %s ms=%llu", r.over ? "INCIDENT_OVER" : "INCIDENT", ProgressWatch::name(r.kind), (unsigned long long)r.ms);
        if (r.over) return;
        logs_.drain();
        logs_.flush_all();   // the line is on the card before the state is read
        std::string s = std::string("STATE for ") + ProgressWatch::name(r.kind) + "\n";
        if (loads_) s += loads_->dump();
        // A load that only takes long has a running game: its scheduler is not read then.
        if (r.kind != ProgressWatch::LongLoad) s += h_.probe();
        logs_.events.append(s + "STATE_END");
        logs_.flush_all();
    }

    LogSession& logs_;
    Hooks h_;
    LoadMapChoice map_;
    std::unique_ptr<LoadWatch> loads_;
    ProgressWatch progress_;
    bool known_ = false;
    std::uint64_t next_sum_ = 10000;
};

}  // namespace ngb::platform

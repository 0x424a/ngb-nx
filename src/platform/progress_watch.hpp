// SPDX-License-Identifier: GPL-3.0-or-later
// When to write the full state down (docs/architecture/DIAG_LOGS.md): no frame presented, no frame from the game, a load that takes
// too long, a load that cannot finish. Pure logic on the log thread's own clock, which stands still while the process is
// suspended. One report when an incident starts and one when it ends.
#pragma once
#include <cstdint>
#include <vector>

namespace ngb::platform {

struct ProgressIn {
    std::uint64_t t_ms = 0;          // running time only
    std::uint64_t presents = 0;      // cumulative
    std::uint64_t flips = 0;         // the game's frames, cumulative
    std::uint64_t builds = 0;        // pipelines built, cumulative
    bool playing = false;            // start-up done, not in our menu, not parked for HOME
    std::uint64_t load_ms = 0;       // longest waiting load request
    std::uint64_t stuck_ms = 0;      // a load request without any change around it
};

struct ProgressLimits {
    std::uint64_t ms[4] = {8000, 15000, 45000, 20000};   // ProgressWatch::Kind order
    std::uint64_t build_grace_ms = 120000;
};

class ProgressWatch {
public:
    enum Kind { NoPresent, NoFlip, LongLoad, StuckLoad, Kinds };
    using Limits = ProgressLimits;
    struct Report { Kind kind; bool over; std::uint64_t ms; };   // over: it ended after ms in all
    static const char* name(Kind k) {
        static const char* const n[] = {"no-present", "no-game-frame", "long-load", "stuck-load"};
        return n[k];
    }
    explicit ProgressWatch(Limits l = Limits()) : l_(l) {}

    std::vector<Report> feed(const ProgressIn& in) {
        std::vector<Report> out;
        if (!in.playing) {   // a pause starts every clock again; what was open is not called ended
            armed_ = false;
            for (Inc& i : inc_) i.open = false;
            return out;
        }
        const std::uint64_t now[2] = {in.presents, in.flips};
        for (int k = 0; k < 2; ++k) {
            Inc& i = inc_[k];
            if (!armed_ || now[k] != i.seen) {
                if (i.open) out.push_back({static_cast<Kind>(k), true, in.t_ms - i.since});
                i = Inc{};
                i.seen = now[k];
                i.since = i.quiet = in.t_ms;
            } else if (in.builds != builds_ && in.t_ms - i.since < l_.build_grace_ms) {
                i.quiet = in.t_ms;   // the first run builds pipelines: slow, but moving
            }
            if (!i.open && in.t_ms - i.quiet >= l_.ms[k]) {
                i.open = true;
                out.push_back({static_cast<Kind>(k), false, in.t_ms - i.since});
            }
        }
        const std::uint64_t len[2] = {in.load_ms, in.stuck_ms};
        for (int k = 0; k < 2; ++k) {
            Inc& i = inc_[k + 2];
            const Kind kind = static_cast<Kind>(k + 2);
            if (i.open && len[k] < l_.ms[kind]) {
                out.push_back({kind, true, in.t_ms - i.since});
                i.open = false;
            } else if (!i.open && len[k] >= l_.ms[kind]) {
                i.open = true;
                i.since = in.t_ms - len[k];
                out.push_back({kind, false, len[k]});
            }
        }
        builds_ = in.builds;
        armed_ = true;
        return out;
    }

private:
    struct Inc { bool open = false; std::uint64_t seen = 0, since = 0, quiet = 0; };
    Limits l_;
    Inc inc_[Kinds];
    std::uint64_t builds_ = 0;
    bool armed_ = false;
};

}  // namespace ngb::platform

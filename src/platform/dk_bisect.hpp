// SPDX-License-Identifier: GPL-3.0-or-later
// DK-BISECT (RC16 console hang): a self-running chain of deko3d launches. Each launch runs one variant (a set of NGB_*
// switches, dk_experiments.hpp and the existing pgraph ones), records how it ended in <root>/dk-bisect.txt, and starts
// the program again for the next one. The person only launches it once, waits, and sends that file.
//
// On by: the state file <root>/dk-bisect-state.txt existing, or a build with NGB_DK_BISECT_BUILD=1, or the NRO file named
// ngb-dkbisect.nro (the last two create the state file).
// Without any of them, begin() returns Off and nothing here runs: the normal NRO/NSP and the Vulkan path are untouched.
//
// Per launch (Chain):
//   begin()      before the renderer is chosen. Reads the state, ADVANCES IT FIRST (next = this + 1, written and synced),
//                appends the start line (synced), sets the variant's env. So a hard hang still moves the chain on.
//   on_flip()    each presented guest flip (render thread); heartbeat() each main-loop pass (main thread).
//   check()      polled by the main loop: "" while the variant runs, else the outcome (ok, error, noframe, openfail).
//   watchdog()   polled by an independent thread: "hang" when flips (after the first) or main-loop passes (after the
//                first) stop for hang_ms (8 s), or nothing reached a first flip within boot_ms + hang_ms.
//   end()        appends the end line once (whoever is first: main loop or watchdog), synced. The front end then
//                relaunches (NRO: envSetNextLoad; NSP: appletRestartProgram) and leaves at once (_exit).
// Done (every variant ran): begin() returns Done and appends the done line; the front end shows kDoneMessage. The state
// file is renamed dk-bisect-state.done.txt, so the next start is a normal one (the bisect build and ngb-dkbisect.nro arm
// a new chain only when neither file exists: delete the .done file to run it again).
//
// Line format (v=1; D-infra's ~/ngb-local/switch-remote/dkb-parse.py reads it). Quoted values never hold '"':
//   DKB v=1 event=start run=<R> idx=<i> of=<N> id=<id> relaunch=<nro|applet|none> env="K=V;K=V"
//   DKB v=1 event=end run=<R> idx=<i> of=<N> id=<id> outcome=<ok|hang|error|openfail|noframe> why="..." boot_ms=<n|-1>
//       run_ms=<n> frames=<n> draws=<n> submits=<n> completed=<n> last_ok=<n|-1> hang_at="..." dk_err="..." queue_error=<0|1>
//   DKB v=1 event=note run=<R> idx=<i> id=<id> text="<a DK_BISECT line: on, first_submit, hang, prev, done>"
//   DKB v=1 event=done run=<R> of=<N>
// outcome=retry: the title restarted itself (first boot); the same variant runs again at the next start.
// outcome=crash-prev: written by the NEXT start for a variant whose process died before its end line (why="no end line").
// Pure logic and an Io interface: host-tested (tests/platform/test_dk_bisect.cpp).
#pragma once
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace ngb::platform::dkbisect {

constexpr const char kStateFile[] = "dk-bisect-state.txt";
constexpr const char kResultFile[] = "dk-bisect.txt";
constexpr const char kStateDoneFile[] = "dk-bisect-state.done.txt";
// The crash-loop markers next to settings.toml that a hung launch leaves behind. begin() removes them whenever the chain
// is on (each variant start and the done start), so neither the renderer guard nor the safe-boot reset rewrites
// settings.toml during the chain or at the first normal start after it (the NSP shares the folder).
constexpr const char* kCrashMarkers[] = {"settings.toml.renderer-active", "settings.toml.renderer-fallback", "settings.toml.boot-active",
                                         "settings.toml.boot-crashes"};
constexpr const char kDoneMessage[] = "DK-BISECT done: send dk-bisect.txt";
constexpr const char kRelaunchMeMessage[] = "DK-BISECT: this start cannot relaunch itself. After each run, start the game again.";

struct Variant {
    std::string id;
    std::vector<std::pair<std::string, std::string>> env;
};
// The matrix, cheapest and most informative first (dk-hang-plan.md): baseline, the minimal run, its parts one at a time,
// then the deko3d switches, the draw-count limits, depth, overlay, FSR, present path.
std::vector<Variant> variants();
// Set for every variant on top of its own env: deko3d, and a 2 s hang probe so a fence timeout (3 s) ends before the
// 8 s watchdog.
std::vector<std::pair<std::string, std::string>> common_env();
// The in-process run (Lab "DK-BISECT run all") replays captures offscreen: no render split, upload ring, movie stream,
// presenter, overlay or movie FSR. A variant whose env differs from the baseline only in those keys, or only in them from
// a variant already run, tells nothing there: inproc_skip() gives the reason ("not-in-replay", "same-as=<id>"), else "".
bool replay_irrelevant_key(const std::string& key);
std::vector<std::string> inproc_skip(const std::vector<Variant>& list);

// "ngb-dk-bisect 1", "next=<i>", "run=<r>".
struct State {
    std::size_t next = 0;   // the variant the next launch runs
    std::uint64_t run = 0;  // launches so far
    bool done_logged = false;
    bool manual = false;    // a relaunch failed: the person reopens the game after each run (the start notice says so)
    // The variant a launch started and has not ended yet (-1: none). A start that finds it set writes that variant's end
    // line, outcome=crash-prev, first: every started variant ends with a result even when its process died (dec28).
    long long in_progress = -1;
    std::uint64_t in_progress_run = 0;
    std::string serialize() const;
    static bool parse(const std::string& text, State* out);
};

class Io {
public:
    virtual ~Io() = default;
    virtual bool exists(const std::string& path) = 0;
    virtual bool read(const std::string& path, std::string* out) = 0;
    virtual bool write(const std::string& path, const std::string& text) = 0;    // whole file, replaced, synced
    virtual bool append(const std::string& path, const std::string& line) = 0;   // one line + '\n', synced
    virtual void set_env(const std::string& name, const std::string& value) = 0;
    virtual bool remove(const std::string& path) = 0;
};

// The real files (console SD, host): stdio, fsync after each write so a hang right after loses nothing; setenv.
class StdioIo final : public Io {
public:
    bool exists(const std::string& path) override;
    bool read(const std::string& path, std::string* out) override;
    bool write(const std::string& path, const std::string& text) override;
    bool append(const std::string& path, const std::string& line) override;
    void set_env(const std::string& name, const std::string& value) override;
    bool remove(const std::string& path) override;
};

struct Timing {
    std::int64_t hang_ms = 8000;     // no flip (after the first) or no main-loop pass for this long: hang
    std::int64_t boot_ms = 60000;    // no first flip by then: noframe (boot from the SD card can be slow)
    std::int64_t ok_ms = 20000;      // this long after the first flip with no renderer error: ok
};

// What the renderer and presenter say at the end (the DK_STATUS numbers).
struct Snapshot {
    std::uint64_t frames = 0, draws = 0, submits = 0, completed = 0;
    std::int64_t last_ok = -1;
    std::string hang_at, dk_err;
    bool queue_error = false;
};

enum class Relaunch { Nro, Applet, None };
const char* relaunch_name(Relaunch r);

// The result lines (the format above), for the chain and the in-process run (relaunch=inproc, run 0).
std::string format_start(std::uint64_t run, std::size_t idx, std::size_t of, const Variant& v, const std::string& relaunch);
std::string format_end(std::uint64_t run, std::size_t idx, std::size_t of, const std::string& id, const std::string& outcome,
                       const std::string& why, std::int64_t boot_ms, std::int64_t run_ms, std::uint64_t frames, const Snapshot& s);
std::string format_note(std::uint64_t run, std::size_t idx, const std::string& id, const std::string& text);

class Chain {
public:
    Chain(Io& io, std::string root, std::vector<Variant> list, Timing t = Timing{});
    // Error: the state file could not be written (the front end says so and stops: a chain that cannot advance would run
    // launch 1 for ever, RC16.1 founder report). error_path() names the file.
    enum class Kind { Off, Run, Done, Error };
    // `build_flag`: NGB_DK_BISECT_BUILD or the ngb-dkbisect.nro name (creates the state file when missing). `how`: how this
    // start can relaunch. RC16.3: without the flag the chain NEVER runs. A state file left by a bisect build (the founder
    // ran RC16.2 after the dbg NSP) is moved aside to dk-bisect-state.ignored-<run>.txt and begin() returns Off;
    // stale_ignored() names where it went (the front end logs it once).
    Kind begin(bool build_flag, Relaunch how, std::int64_t now_ms);
    bool active() const { return kind_ == Kind::Run; }
    const std::string& error_path() const { return error_path_; }
    const std::string& stale_ignored() const { return stale_ignored_; }
    Kind kind() const { return kind_; }
    const Variant& variant() const { return list_[idx_]; }
    std::size_t index() const { return idx_; }
    std::size_t count() const { return list_.size(); }
    std::uint64_t run() const { return state_.run; }
    bool more() const { return idx_ + 1 < list_.size(); }
    // Launches still to come after this one (the per-launch notice), and whether the last relaunch failed.
    std::size_t left_after() const { return list_.size() - idx_ - 1; }
    bool manual() const { return state_.manual; }
    // This start could not relaunch itself: the next starts show the reopen notice (state manual=1).
    void relaunch_failed();

    void on_flip(std::int64_t now_ms);
    void heartbeat(std::int64_t now_ms) { beat_.store(now_ms, std::memory_order_relaxed); }
    // Main loop: `open_failed` deko3d did not open; `fatal` the renderer lost the GPU (fence timeout, device error).
    std::string check(std::int64_t now_ms, bool open_failed, bool fatal) const;
    // Watchdog thread: "hang" or "".
    std::string watchdog(std::int64_t now_ms) const;
    // Appends `notes` (one "event=note" line each: the renderer's DK_BISECT lines) and the end line; false when the end
    // was already written (only the first caller writes: main loop or watchdog).
    bool end(const std::string& outcome, const std::string& why, const Snapshot& s, std::int64_t now_ms,
             const std::vector<std::string>& notes = {});
    // The title asked to restart itself (first boot on a fresh folder): not this variant's result. The state goes back to
    // this variant (the next start runs it again) and an end line with outcome=retry is written.
    bool retry(const std::string& why, std::int64_t now_ms);
    bool ended() const { return ended_.load(); }
    std::string start_line(Relaunch how) const;
    std::string end_line(const std::string& outcome, const std::string& why, const Snapshot& s, std::int64_t now_ms) const;

private:
    std::string path(const char* name) const { return root_ + "/" + name; }
    Io& io_;
    std::string root_;
    std::vector<Variant> list_;
    Timing t_;
    State state_, adv_;
    Kind kind_ = Kind::Off;
    std::size_t idx_ = 0;
    std::int64_t start_ms_ = 0;
    std::string error_path_;
    std::string stale_ignored_;
    std::atomic<std::int64_t> first_flip_{-1}, last_flip_{-1}, beat_{-1};
    std::atomic<std::uint64_t> flips_{0};
    std::atomic<bool> ended_{false};
    std::mutex end_mu_;
};

// A value for a quoted field: '"' and line breaks become '\''.
std::string quote_safe(std::string s);

}  // namespace ngb::platform::dkbisect

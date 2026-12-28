// SPDX-License-Identifier: GPL-3.0-or-later
#include "dk_bisect.hpp"

#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <cstring>
#include <sys/stat.h>
#include <unistd.h>

namespace ngb::platform::dkbisect {

namespace {

using Env = std::vector<std::pair<std::string, std::string>>;

Env operator+(Env a, const Env& b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

}  // namespace

std::vector<std::pair<std::string, std::string>> common_env() {
    return {{"NGB_GFX_BACKEND", "deko3d"}, {"NGB_DK_HANG_PROBE_MS", "2000"}};
}

std::vector<Variant> variants() {
    // Launches 1-5 answer the main question (each per-launch variant costs a manual relaunch, and three baseline hangs are
    // already on record, dec27): the op-by-op bisect first (one launch names the op); E2 (dk-hang-plan.md: CPU vertex
    // programs and fixed function, no render split, MSAA 1); the VP and the FF parts alone; MSAA 1 with scale 1. Then the
    // full minimal run, each part alone, E2 with one part back, the deko3d switches, the draw limits, depth, overlay, FSR,
    // present path, and the baseline last (a re-confirm). Ids are numbered in this order (b00, b01, ...).
    const Env vp0 = {{"NGB_PGRAPH_GPU_VP", "0"}}, ff_cpu = {{"NGB_PGRAPH_CPU_FF", "1"}}, split0 = {{"NGB_RENDER_SPLIT", "0"}},
              lit = {{"NGB_PGRAPH_SHADOWS", "lit"}}, movie0 = {{"NGB_PGRAPH_MOVIE", "0"}}, msaa1 = {{"NGB_DK_MSAA1", "1"}},
              scale1 = {{"NGB_DK_SCALE1", "1"}};
    const Env e2 = vp0 + ff_cpu + split0 + msaa1;
    const Env minimal = e2 + lit + movie0;
    std::vector<std::pair<std::string, Env>> l = {
        {"bisect", {{"NGB_DK_BISECT", "1"}}},   // names the first op that never completes (DK_BISECT hang)
        {"e2", e2},
        {"vp-cpu", vp0},
        {"ff-cpu", ff_cpu},
        {"msaa1-scale1", msaa1 + scale1},
        {"vp-lowmem", {{"NGB_DK_VP", "lowmem"}}},   // the VP interpreter with less local memory (glsl_vk_to_dk.py --vp-lowmem)
        {"minimal", minimal},
        {"vp-ff-cpu", vp0 + ff_cpu},
        {"split0", split0},
        {"msaa1", msaa1},
        {"scale1", scale1},
        {"shadows-lit", lit},
        {"movie0", movie0},
        {"e2+gpu-vp", ff_cpu + split0 + msaa1},
        {"e2+gpu-ff", vp0 + split0 + msaa1},
        {"e2+split", vp0 + ff_cpu + msaa1},
        {"e2+msaa", vp0 + ff_cpu + split0},
        {"nopack", {{"NGB_DK_NOPACK", "1"}}},
        {"barrier-full", {{"NGB_DK_BARRIER", "full"}}},
        {"barrier-upload", {{"NGB_DK_BARRIER", "upload"}}},
        {"scratch24k", {{"NGB_DK_SCRATCH_KB", "24"}}},
        {"scratch64k", {{"NGB_DK_SCRATCH_KB", "64"}}},
        {"queuecmd1m", {{"NGB_DK_QUEUE_CMD_KB", "1024"}}},
        {"queuecmd4m", {{"NGB_DK_QUEUE_CMD_KB", "4096"}}},
        {"code-uncached", {{"NGB_DK_CODE_FLAGS", "gpu_uncached"}}},
        {"code-align4k", {{"NGB_DK_CODE_ALIGN", "4096"}}},
        {"cmdslice64k", {{"NGB_DK_CMD_SLICE_KB", "64"}}},
        {"cmdslice1m", {{"NGB_DK_CMD_SLICE_KB", "1024"}}},
        {"desc-uncached", {{"NGB_DK_DESC_FLAGS", "gpu_uncached"}}},
        {"data-uncached", {{"NGB_DK_DATA_FLAGS", "gpu_uncached"}}},
        {"ubo-align1k", {{"NGB_DK_UBO_ALIGN", "1024"}}},
        {"wait-idle", {{"NGB_DK_WAIT_IDLE", "1"}}},   // one submit context: every flush waits (a fence per submit)
    };
    // Draw-count limit: only the first N draws of each frame (dk_experiments.hpp NGB_DK_DRAW_LIMIT).
    for (int n = 1; n <= 1024; n *= 2) l.push_back({"draws" + std::to_string(n), {{"NGB_DK_DRAW_LIMIT", std::to_string(n)}}});
    l.push_back({"nodepth", {{"NGB_DK_NODEPTH", "1"}}});
    l.push_back({"overlay-cpu", {{"NGB_DK_OVERLAY", "cpu"}}});
    l.push_back({"nofsr", {{"NGB_DK_NOFSR", "1"}}});
    l.push_back({"present-readback", {{"NGB_DK_PRESENT", "readback"}}});
    l.push_back({"minimal-readback", minimal + Env{{"NGB_DK_PRESENT", "readback"}, {"NGB_DK_NOFSR", "1"}, {"NGB_DK_OVERLAY", "cpu"}}});
    l.push_back({"baseline", {}});   // re-confirm, last
    std::vector<Variant> v;
    for (std::size_t i = 0; i < l.size(); ++i) {
        char id[48];
        std::snprintf(id, sizeof id, "b%02zu-%s", i, l[i].first.c_str());
        v.push_back({id, l[i].second});
    }
    return v;
}

bool StdioIo::exists(const std::string& path) {
    struct stat sb;
    return ::stat(path.c_str(), &sb) == 0;
}

bool StdioIo::read(const std::string& path, std::string* out) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    out->clear();
    char buf[4096];
    for (std::size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) out->append(buf, n);
    std::fclose(f);
    return true;
}

namespace {
bool put(std::FILE* f, const std::string& text) {
    const bool ok = std::fwrite(text.data(), 1, text.size(), f) == text.size() && std::fflush(f) == 0;
    const bool synced = ::fsync(fileno(f)) == 0;
    return std::fclose(f) == 0 && ok && synced;
}
}  // namespace

bool StdioIo::write(const std::string& path, const std::string& text) {
    const std::string tmp = path + ".tmp";   // replaced whole: a power cut never leaves half a state file
    std::FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f || !put(f, text)) return false;
    std::remove(path.c_str());
    return std::rename(tmp.c_str(), path.c_str()) == 0;
}

bool StdioIo::append(const std::string& path, const std::string& line) {
    std::FILE* f = std::fopen(path.c_str(), "ab");
    return f && put(f, line + "\n");
}

bool StdioIo::remove(const std::string& path) { return std::remove(path.c_str()) == 0; }

void StdioIo::set_env(const std::string& name, const std::string& value) { setenv(name.c_str(), value.c_str(), 1); }

bool replay_irrelevant_key(const std::string& k) {
    for (const char* x : {"NGB_RENDER_SPLIT", "NGB_PGRAPH_MOVIE", "NGB_DK_PRESENT", "NGB_DK_OVERLAY", "NGB_DK_NOFSR"})
        if (k == x) return true;
    return false;
}

std::vector<std::string> inproc_skip(const std::vector<Variant>& list) {
    std::vector<std::string> out(list.size());
    std::vector<std::pair<Env, std::string>> seen;   // the reduced env of each variant that runs
    for (std::size_t i = 0; i < list.size(); ++i) {
        Env r;
        for (const auto& kv : list[i].env)
            if (!replay_irrelevant_key(kv.first)) r.push_back(kv);
        std::sort(r.begin(), r.end());
        const bool reduced = r.size() != list[i].env.size();
        if (reduced && r.empty()) {
            out[i] = "not-in-replay";
            continue;
        }
        for (const auto& s : seen)
            if (s.first == r) {
                out[i] = "same-as=" + s.second;
                break;
            }
        if (out[i].empty()) seen.push_back({r, list[i].id});
    }
    return out;
}

const char* relaunch_name(Relaunch r) { return r == Relaunch::Nro ? "nro" : r == Relaunch::Applet ? "applet" : "none"; }

std::string quote_safe(std::string s) {
    for (char& c : s)
        if (c == '"' || c == '\n' || c == '\r') c = '\'';
    return s;
}

std::string State::serialize() const {
    return "ngb-dk-bisect 1\nnext=" + std::to_string(next) + "\nrun=" + std::to_string(run) + "\n" + (done_logged ? "done=1\n" : "") +
           (manual ? "manual=1\n" : "") +
           (in_progress >= 0 ? "in_progress=" + std::to_string(in_progress) + "\nin_progress_run=" + std::to_string(in_progress_run) + "\n" : "");
}

bool State::parse(const std::string& text, State* out) {
    State s;
    if (text.compare(0, 15, "ngb-dk-bisect 1") != 0) return false;
    std::size_t pos = 0;
    while (pos < text.size()) {
        std::size_t e = text.find('\n', pos);
        if (e == std::string::npos) e = text.size();
        const std::string line = text.substr(pos, e - pos);
        pos = e + 1;
        auto num = [&line](const char* key, std::uint64_t* v) {
            const std::size_t n = std::strlen(key);
            if (line.compare(0, n, key) != 0) return false;
            char* end = nullptr;
            const unsigned long long x = std::strtoull(line.c_str() + n, &end, 10);
            if (end == line.c_str() + n || *end) return false;
            *v = x;
            return true;
        };
        std::uint64_t v = 0;
        if (num("next=", &v)) s.next = static_cast<std::size_t>(v);
        else if (num("run=", &v)) s.run = v;
        else if (line == "done=1") s.done_logged = true;
        else if (line == "manual=1") s.manual = true;
        else if (num("in_progress=", &v)) s.in_progress = static_cast<long long>(v);
        else if (num("in_progress_run=", &v)) s.in_progress_run = v;
    }
    *out = s;
    return true;
}

Chain::Chain(Io& io, std::string root, std::vector<Variant> list, Timing t)
    : io_(io), root_(std::move(root)), list_(std::move(list)), t_(t) {}

std::string format_start(std::uint64_t run, std::size_t idx, std::size_t of, const Variant& v, const std::string& relaunch) {
    std::string env;
    for (const auto& kv : v.env) env += (env.empty() ? "" : ";") + kv.first + "=" + kv.second;
    return "DKB v=1 event=start run=" + std::to_string(run) + " idx=" + std::to_string(idx) + " of=" + std::to_string(of) + " id=" + v.id +
           " relaunch=" + relaunch + " env=\"" + quote_safe(env) + "\"";
}

std::string format_end(std::uint64_t run, std::size_t idx, std::size_t of, const std::string& id, const std::string& outcome,
                       const std::string& why, std::int64_t boot_ms, std::int64_t run_ms, std::uint64_t frames, const Snapshot& s) {
    auto n = [](auto v) { return std::to_string(v); };
    return "DKB v=1 event=end run=" + n(run) + " idx=" + n(idx) + " of=" + n(of) + " id=" + id + " outcome=" + outcome + " why=\"" +
           quote_safe(why) + "\" boot_ms=" + n(boot_ms) + " run_ms=" + n(run_ms) + " frames=" + n(frames) + " draws=" + n(s.draws) +
           " submits=" + n(s.submits) + " completed=" + n(s.completed) + " last_ok=" + n(s.last_ok) + " hang_at=\"" + quote_safe(s.hang_at) +
           "\" dk_err=\"" + quote_safe(s.dk_err) + "\" queue_error=" + (s.queue_error ? "1" : "0");
}

std::string format_note(std::uint64_t run, std::size_t idx, const std::string& id, const std::string& text) {
    return "DKB v=1 event=note run=" + std::to_string(run) + " idx=" + std::to_string(idx) + " id=" + id + " text=\"" + quote_safe(text) + "\"";
}

std::string Chain::start_line(Relaunch how) const { return format_start(state_.run, idx_, list_.size(), list_[idx_], relaunch_name(how)); }

void Chain::relaunch_failed() {
    if (kind_ != Kind::Run || adv_.manual) return;
    adv_.manual = true;
    io_.write(path(kStateFile), adv_.serialize());
}

Chain::Kind Chain::begin(bool build_flag, Relaunch how, std::int64_t now_ms) {
    kind_ = Kind::Off;
    const std::string sp = path(kStateFile);
    const bool have = io_.exists(sp);
    stale_ignored_.clear();
    if (!build_flag) {
        // RC16.3: a normal build never runs the chain (until RC16.2 a state file alone turned it on in any build). A state
        // file a bisect build left behind is moved aside, never deleted: dk-bisect-state.ignored-<run>[-n].txt.
        if (have) {
            std::string text;
            State st;
            io_.read(sp, &text);
            const std::string run = State::parse(text, &st) ? std::to_string(st.run) : std::string("x");
            std::string dst = path(("dk-bisect-state.ignored-" + run + ".txt").c_str());
            for (int n = 2; io_.exists(dst) && n < 100; ++n) dst = path(("dk-bisect-state.ignored-" + run + "-" + std::to_string(n) + ".txt").c_str());
            if (io_.write(dst, text)) io_.remove(sp);   // a copy that failed leaves the file where it was (still ignored)
            stale_ignored_ = dst;
        }
        return kind_;
    }
    // The bisect build arms the chain by itself on a first start (no state file and no finished chain: dk-bisect-state.done.txt).
    if (!have && io_.exists(path(kStateDoneFile))) return kind_;
    std::string text;
    if (!have || !io_.read(sp, &text) || !State::parse(text, &state_)) state_ = State{};   // new, or unreadable: from the start
    ++state_.run;
    for (const char* m : kCrashMarkers) io_.remove(path(m));
    if (state_.in_progress >= 0) {   // the last launch died before its end line: its result, before anything else
        const std::size_t p = static_cast<std::size_t>(state_.in_progress);
        if (p < list_.size())
            io_.append(path(kResultFile), format_end(state_.in_progress_run, p, list_.size(), list_[p].id, "crash-prev",
                                                     "no end line: the process died or was closed during the run", -1, -1, 0,
                                                     Snapshot{}));
        state_.in_progress = -1;
        state_.in_progress_run = 0;
    }
    if (state_.next >= list_.size()) {
        kind_ = Kind::Done;
        if (!state_.done_logged) {
            state_.done_logged = true;
            io_.append(path(kResultFile), "DKB v=1 event=done run=" + std::to_string(state_.run) + " of=" + std::to_string(list_.size()));
        }
        // The next start is a normal one (the bisect build too: the .done file keeps it from arming again).
        io_.write(path(kStateDoneFile), state_.serialize());
        io_.remove(sp);
        return kind_;
    }
    idx_ = state_.next;
    // Advance before the variant runs: a launch that never comes back (hard hang, crash) is not retried for ever.
    adv_ = state_;
    adv_.next = idx_ + 1;
    adv_.in_progress = static_cast<long long>(idx_);
    adv_.in_progress_run = state_.run;
    if (!io_.write(sp, adv_.serialize())) {   // never run a variant the chain cannot move past
        error_path_ = sp;
        kind_ = Kind::Error;
        return kind_;
    }
    io_.append(path(kResultFile), start_line(how));
    for (const auto& kv : common_env()) io_.set_env(kv.first, kv.second);
    for (const auto& kv : list_[idx_].env) io_.set_env(kv.first, kv.second);
    start_ms_ = now_ms;
    beat_.store(-1);   // the main loop's beat counts from its first pass (display and renderer start before it)
    kind_ = Kind::Run;
    return kind_;
}

void Chain::on_flip(std::int64_t now_ms) {
    if (kind_ != Kind::Run) return;
    std::int64_t none = -1;
    first_flip_.compare_exchange_strong(none, now_ms);
    last_flip_.store(now_ms, std::memory_order_relaxed);
    flips_.fetch_add(1, std::memory_order_relaxed);
}

std::string Chain::check(std::int64_t now_ms, bool open_failed, bool fatal) const {
    if (kind_ != Kind::Run || ended_.load()) return "";
    if (open_failed) return "openfail";
    if (fatal) return "error";
    const std::int64_t ff = first_flip_.load();
    if (ff < 0) return now_ms - start_ms_ > t_.boot_ms ? "noframe" : "";
    return now_ms - ff >= t_.ok_ms ? "ok" : "";
}

std::string Chain::watchdog(std::int64_t now_ms) const {
    if (kind_ != Kind::Run || ended_.load()) return "";
    const std::int64_t lf = last_flip_.load(), b = beat_.load();
    if (lf >= 0 && now_ms - lf > t_.hang_ms) return "hang";
    if (b >= 0 && now_ms - b > t_.hang_ms) return "hang";
    if (first_flip_.load() < 0 && now_ms - start_ms_ > t_.boot_ms + t_.hang_ms) return "hang";   // stuck before the main loop
    return "";
}

std::string Chain::end_line(const std::string& outcome, const std::string& why, const Snapshot& s, std::int64_t now_ms) const {
    const std::int64_t ff = first_flip_.load();
    return format_end(state_.run, idx_, list_.size(), list_[idx_].id, outcome, why, ff < 0 ? std::int64_t(-1) : ff - start_ms_,
                      now_ms - start_ms_, s.frames ? s.frames : flips_.load(), s);
}

bool Chain::end(const std::string& outcome, const std::string& why, const Snapshot& s, std::int64_t now_ms,
                const std::vector<std::string>& notes) {
    if (kind_ != Kind::Run) return false;
    std::lock_guard<std::mutex> g(end_mu_);
    if (ended_.load()) return false;
    ended_.store(true);
    for (const std::string& n : notes) io_.append(path(kResultFile), format_note(state_.run, idx_, list_[idx_].id, n));
    io_.append(path(kResultFile), end_line(outcome, why, s, now_ms));
    adv_.in_progress = -1;   // ended: nothing for the next start to report
    adv_.in_progress_run = 0;
    io_.write(path(kStateFile), adv_.serialize());
    return true;
}

bool Chain::retry(const std::string& why, std::int64_t now_ms) {
    if (kind_ != Kind::Run) return false;
    std::lock_guard<std::mutex> g(end_mu_);
    if (ended_.load()) return false;
    ended_.store(true);
    State back = state_;
    back.next = idx_;
    back.in_progress = -1;
    back.in_progress_run = 0;
    back.manual = adv_.manual;
    io_.write(path(kStateFile), back.serialize());
    io_.append(path(kResultFile), end_line("retry", why, Snapshot{}, now_ms));
    return true;
}

}  // namespace ngb::platform::dkbisect

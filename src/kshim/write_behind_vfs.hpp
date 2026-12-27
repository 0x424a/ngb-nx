// SPDX-License-Identifier: GPL-3.0-or-later
// WriteBehindVfs (RC16 B3 item D, opt-in NGB_IO_WRITE_BEHIND=1, default off): an IVfs decorator for the cache drives
// (paths under `prefix`, e.g. <root>/cache/). The game copies its level files into Z: with thousands of small
// NtWriteFile calls; on the slow-storage model that is 35-60 % of the first level load. Here a write is copied into a
// bounded queue and returns; one worker applies the writes in order.
//
// Contract:
// - A create or truncate open of a managed path opens "<path>.ngbwb" instead; the real name appears (rename over the old
//   file, atomic on POSIX) only after the final close and every queued write of that file succeeded. A crash or abort
//   leaves temp files, never a partial file under its real name. At construction, stale "*.ngbwb" files are swept.
// - The guest sees the logical state: stat, open, size, read, truncate, flush, remove, rename and listings of a pending
//   path drain that file's queued writes first (per-file order is the queue's FIFO order). Listings show the real name of
//   a pending file and hide temp names.
// - Memory is bounded: at most `max_bytes` queued; a writer over the bound waits for the worker.
// - A queued write that fails (full card) marks the file failed (its temp file is removed, close reports Io when the error
//   is already known) and switches the whole layer to write-through for the rest of the session; `on_event` is told once.
// - flush_all() (exit, suspend) drains the queue and commits every pending file, open ones included (a clean exit).
// - Every call into the inner backend is serialised by one mutex: the host backends are not thread-safe.
// Pass-through for everything else (other paths, existing files opened for write without truncate).
#pragma once
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "vfs.hpp"

namespace ngb::kshim {

class WriteBehindVfs final : public IVfs {
public:
    struct Options {
        std::string prefix;                 // managed paths start with this (a folder, with or without trailing '/')
        size_t max_bytes = 32u << 20;       // queued bytes bound
        std::function<void(const std::string&)> on_event;   // one-line notices (sweep count, switch to write-through)
    };
    struct Stats {
        uint64_t writes_queued = 0, bytes_queued = 0, max_queued_bytes = 0, full_waits = 0, commits = 0, failures = 0,
                 drains = 0, swept = 0;
        bool write_through = false;
    };
    static constexpr const char* kTempSuffix = ".ngbwb";

    WriteBehindVfs(IVfs& inner, Options o) : in_(inner), o_(std::move(o)) {
        while (o_.prefix.size() > 1 && o_.prefix.back() == '/') o_.prefix.pop_back();
        sweep(o_.prefix, 0);
        if (o_.on_event) o_.on_event("io: write-behind on " + o_.prefix + ", swept " + std::to_string(st_.swept) + " stale temp files");
        worker_ = std::thread([this] { run(); });
    }
    ~WriteBehindVfs() override {
        flush_all();
        {
            std::lock_guard<std::mutex> g(m_);
            stop_ = true;
        }
        cv_work_.notify_all();
        if (worker_.joinable()) worker_.join();
    }

    Stats stats() const {
        std::lock_guard<std::mutex> g(m_);
        Stats s = st_;
        s.write_through = write_through_;
        return s;
    }

    // Suspend: apply every queued write; files stay pending (their handles may keep writing after the resume).
    void drain_all() {
        std::unique_lock<std::mutex> g(m_);
        if (aborted_) return;
        ++st_.drains;
        cv_done_.wait(g, [&] { return queue_.empty() && !busy_; });
    }
    // Exit: drain the queue and commit every pending file, including ones still open.
    void flush_all() {
        std::unique_lock<std::mutex> g(m_);
        if (aborted_) return;
        ++st_.drains;
        cv_done_.wait(g, [&] { return queue_.empty() && !busy_; });
        std::vector<std::shared_ptr<File>> open;
        for (auto& kv : by_real_) open.push_back(kv.second);
        for (auto& f : open) {
            if (f->closed || f->committed) continue;
            f->closed = true;   // commit as if closed; the guest handle (if any) keeps working on the real name
            queue_.push_back(Op{Op::Commit, f, 0, {}});
            ++f->pending;
        }
        cv_work_.notify_all();
        cv_done_.wait(g, [&] { return queue_.empty() && !busy_; });
    }

    // Test: simulate an abort. The queue is dropped without applying it and nothing is committed; temp files stay.
    void abort_for_test() {
        std::unique_lock<std::mutex> g(m_);
        cv_done_.wait(g, [&] { return !busy_; });
        queue_.clear();
        queued_bytes_ = 0;
        stop_ = true;
        aborted_ = true;
        g.unlock();
        cv_work_.notify_all();
        cv_space_.notify_all();
        if (worker_.joinable()) worker_.join();
    }

    // ---- IVfs ----
    VfsError stat(const std::string& path, VfsStat& out) override {
        std::shared_ptr<File> f = logical(path);
        if (f) return with_in([&] { return in_.stat(f->temp_or_real(), out); });
        return with_in([&] { return in_.stat(path, out); });
    }

    VfsError open(const std::string& path, bool write, bool create, bool truncate, Fd& fd) override {
        if (!managed(path)) return with_in([&] { return in_.open(path, write, create, truncate, fd); });
        std::shared_ptr<File> f = logical(path);
        if (f) {   // a pending file: a second handle works on the temp file (logical state), after the drain
            const std::string target = f->temp_or_real();
            return with_in([&] { return in_.open(target, write, false, truncate, fd); });
        }
        const bool wants_new = write && (create || truncate);
        bool wb = wants_new;
        {
            std::lock_guard<std::mutex> g(m_);
            if (write_through_) wb = false;
        }
        if (wb) {
            VfsStat s;
            const VfsError e = with_in([&] { return in_.stat(path, s); });
            if (e == VfsError::Ok && (s.is_dir || !truncate)) wb = false;   // existing and not truncated: sync
            else if (e != VfsError::Ok && e != VfsError::NotFound) wb = false;   // let the real call report it
        }
        if (!wb) return with_in([&] { return in_.open(path, write, create, truncate, fd); });
        auto nf = std::make_shared<File>();
        nf->real = path;
        nf->temp = path + kTempSuffix;
        const VfsError e = with_in([&] { return in_.open(nf->temp, true, true, true, nf->ifd); });
        if (e != VfsError::Ok) return e;
        std::lock_guard<std::mutex> g(m_);
        by_real_[path] = nf;
        fd = next_fd_++;
        by_fd_[fd] = nf;
        return VfsError::Ok;
    }

    VfsError close(Fd fd) override {
        std::shared_ptr<File> f;
        {
            std::lock_guard<std::mutex> g(m_);
            auto it = by_fd_.find(fd);
            if (it == by_fd_.end()) return with_in([&] { return in_.close(fd); });
            f = it->second;
            by_fd_.erase(it);
            if (!f->closed) {
                f->closed = true;
                queue_.push_back(Op{Op::Commit, f, 0, {}});
                ++f->pending;
            }
            cv_work_.notify_one();
            return f->failed ? VfsError::Io : VfsError::Ok;
        }
    }

    VfsError read(Fd fd, uint64_t off, void* dst, uint32_t len, uint32_t& got) override {
        std::shared_ptr<File> f = by_fd(fd);
        if (!f) return with_in([&] { return in_.read(fd, off, dst, len, got); });
        drain(f);
        return with_in([&] { return in_.read(f->ifd, off, dst, len, got); });
    }

    VfsError write(Fd fd, uint64_t off, const void* src, uint32_t len, uint32_t& put) override {
        std::shared_ptr<File> f = by_fd(fd);
        if (!f) return with_in([&] { return in_.write(fd, off, src, len, put); });
        std::unique_lock<std::mutex> g(m_);
        if (f->failed) return VfsError::Io;
        cv_space_.wait(g, [&] { return queued_bytes_ == 0 || queued_bytes_ + len <= o_.max_bytes || aborted_; });
        if (queued_bytes_ + len > o_.max_bytes) ++st_.full_waits;
        Op op{Op::Write, f, off, std::string(static_cast<const char*>(src), len)};
        queue_.push_back(std::move(op));
        queued_bytes_ += len;
        ++f->pending;
        ++st_.writes_queued;
        st_.bytes_queued += len;
        st_.max_queued_bytes = std::max<uint64_t>(st_.max_queued_bytes, queued_bytes_);
        put = len;
        cv_work_.notify_one();
        return VfsError::Ok;
    }

    VfsError size(Fd fd, uint64_t& out) override {
        std::shared_ptr<File> f = by_fd(fd);
        if (!f) return with_in([&] { return in_.size(fd, out); });
        drain(f);
        return with_in([&] { return in_.size(f->ifd, out); });
    }
    VfsError truncate(Fd fd, uint64_t n) override {
        std::shared_ptr<File> f = by_fd(fd);
        if (!f) return with_in([&] { return in_.truncate(fd, n); });
        drain(f);
        return with_in([&] { return in_.truncate(f->ifd, n); });
    }
    VfsError flush(Fd fd) override {
        std::shared_ptr<File> f = by_fd(fd);
        if (!f) return with_in([&] { return in_.flush(fd); });
        drain(f);
        return with_in([&] { return in_.flush(f->ifd); });
    }
    VfsError mkdir(const std::string& p) override { return with_in([&] { return in_.mkdir(p); }); }

    VfsError remove(const std::string& path) override {
        std::shared_ptr<File> f = logical(path);
        if (f) {
            std::unique_lock<std::mutex> g(m_);
            if (f->closed) {
                g.unlock();
                wait_committed(f, path);
            } else {   // an open writer: its queued writes are applied first, then the file is dropped at its close
                g.unlock();
                drain(f);
                g.lock();
                f->dead = true;
                by_real_.erase(path);
                g.unlock();
                VfsError e = with_in([&] { return in_.remove(path); });   // the old file under the real name, if any
                return e == VfsError::NotFound ? VfsError::Ok : e;
            }
        }
        return with_in([&] { return in_.remove(path); });
    }

    VfsError rename(const std::string& from, const std::string& to) override {
        std::shared_ptr<File> f = logical(from);
        std::shared_ptr<File> t = logical(to);
        if (t) wait_committed(t, to);
        if (f) {
            bool closed;
            {
                std::lock_guard<std::mutex> g(m_);
                closed = f->closed;
            }
            if (closed) wait_committed(f, from);
            else {   // an open writer: drain, then it commits under the new name
                drain(f);
                std::lock_guard<std::mutex> g(m_);
                by_real_.erase(from);
                f->real = to;
                by_real_[to] = f;
                return VfsError::Ok;
            }
        }
        return with_in([&] { return in_.rename(from, to); });
    }

    VfsError list_dir(const std::string& path, std::vector<VfsEntry>& out) override {
        const VfsError e = with_in([&] { return in_.list_dir(path, out); });
        if (e != VfsError::Ok || !managed(path + "/")) return e;
        hide_temps(out, [](const VfsEntry& v) -> const std::string& { return v.name; });
        for (const std::shared_ptr<File>& f : pending_in(path)) {
            drain(f);
            VfsEntry v;
            v.name = f->real.substr(path.size() + 1);
            if (with_in([&] { return in_.stat(f->temp_or_real(), v.st); }) != VfsError::Ok) continue;
            auto it = std::find_if(out.begin(), out.end(), [&](const VfsEntry& x) { return x.name == v.name; });
            if (it != out.end()) *it = v;
            else out.push_back(v);
        }
        return e;
    }
    VfsError list_names(const std::string& path, std::vector<std::string>& out) override {
        const VfsError e = with_in([&] { return in_.list_names(path, out); });
        if (e != VfsError::Ok || !managed(path + "/")) return e;
        hide_temps(out, [](const std::string& s) -> const std::string& { return s; });
        for (const std::shared_ptr<File>& f : pending_in(path)) {
            const std::string n = f->real.substr(path.size() + 1);
            if (std::find(out.begin(), out.end(), n) == out.end()) out.push_back(n);
        }
        return e;
    }
    uint64_t free_bytes(const std::string& p) override { return with_in([&] { return in_.free_bytes(p); }); }
    uint64_t total_bytes(const std::string& p) override { return with_in([&] { return in_.total_bytes(p); }); }

private:
    struct File {
        std::string real, temp;
        Fd ifd = 0;
        size_t pending = 0;        // queued ops (writes and the commit) not yet applied
        bool closed = false, committed = false, failed = false, dead = false;
        const std::string& temp_or_real() const { return committed ? real : temp; }
    };
    struct Op {
        enum Kind { Write, Commit } kind;
        std::shared_ptr<File> f;
        uint64_t off;
        std::string data;
    };

    template <class F>
    auto with_in(F fn) -> decltype(fn()) {
        std::lock_guard<std::mutex> g(im_);
        return fn();
    }

    bool managed(const std::string& p) const {
        return p.size() > o_.prefix.size() && p.compare(0, o_.prefix.size(), o_.prefix) == 0 && p[o_.prefix.size()] == '/';
    }
    std::shared_ptr<File> by_fd(Fd fd) {
        std::lock_guard<std::mutex> g(m_);
        auto it = by_fd_.find(fd);
        return it == by_fd_.end() ? nullptr : it->second;
    }
    // The pending entry for a managed path, with its queued writes drained (a closed one is waited out to its commit,
    // then the result is "no entry": the real file is the logical file).
    std::shared_ptr<File> logical(const std::string& path) {
        if (!managed(path)) return nullptr;
        std::shared_ptr<File> f;
        {
            std::lock_guard<std::mutex> g(m_);
            auto it = by_real_.find(path);
            if (it == by_real_.end()) return nullptr;
            f = it->second;
        }
        bool closed;
        {
            std::lock_guard<std::mutex> g(m_);
            closed = f->closed;
        }
        if (closed) {
            wait_committed(f, path);
            return nullptr;
        }
        drain(f);
        return f;
    }
    void drain(const std::shared_ptr<File>& f) {
        std::unique_lock<std::mutex> g(m_);
        cv_done_.wait(g, [&] { return f->pending == 0 || aborted_; });
    }
    void wait_committed(const std::shared_ptr<File>& f, const std::string&) {
        std::unique_lock<std::mutex> g(m_);
        cv_done_.wait(g, [&] { return f->committed || f->dead || aborted_; });
    }
    std::vector<std::shared_ptr<File>> pending_in(const std::string& dir) {
        std::vector<std::shared_ptr<File>> v;
        std::lock_guard<std::mutex> g(m_);
        for (auto& kv : by_real_) {
            const std::string& r = kv.first;
            if (r.size() > dir.size() + 1 && r.compare(0, dir.size(), dir) == 0 && r[dir.size()] == '/' &&
                r.find('/', dir.size() + 1) == std::string::npos && !kv.second->closed && !kv.second->dead)
                v.push_back(kv.second);
        }
        return v;
    }
    template <class T, class G>
    static void hide_temps(std::vector<T>& v, G name) {
        const std::string suf = kTempSuffix;
        v.erase(std::remove_if(v.begin(), v.end(),
                               [&](const T& x) {
                                   const std::string& n = name(x);
                                   return n.size() > suf.size() && n.compare(n.size() - suf.size(), suf.size(), suf) == 0;
                               }),
                v.end());
    }
    void sweep(const std::string& dir, int depth) {
        std::vector<VfsEntry> es;
        if (in_.list_dir(dir, es) != VfsError::Ok) return;
        const std::string suf = kTempSuffix;
        for (const VfsEntry& e : es) {
            const std::string p = dir + "/" + e.name;
            if (e.st.is_dir) {
                if (depth < 3) sweep(p, depth + 1);
            } else if (e.name.size() > suf.size() && e.name.compare(e.name.size() - suf.size(), suf.size(), suf) == 0) {
                if (in_.remove(p) == VfsError::Ok) ++st_.swept;
            }
        }
    }

    void run() {
        std::unique_lock<std::mutex> g(m_);
        for (;;) {
            cv_work_.wait(g, [&] { return stop_ || !queue_.empty(); });
            if (queue_.empty()) {
                if (stop_) return;
                continue;
            }
            if (aborted_) return;
            Op op = std::move(queue_.front());
            queue_.pop_front();
            busy_ = true;
            g.unlock();
            VfsError e = VfsError::Ok;
            bool commit_ok = false;
            File& f = *op.f;
            if (op.kind == Op::Write) {
                if (!f.failed) {
                    uint32_t put = 0;
                    e = with_in([&] { return in_.write(f.ifd, op.off, op.data.data(), static_cast<uint32_t>(op.data.size()), put); });
                    if (e == VfsError::Ok && put != op.data.size()) e = VfsError::NoSpace;
                }
            } else {
                with_in([&] { return in_.close(f.ifd); });
                if (f.failed || f.dead) {
                    with_in([&] { return in_.remove(f.temp); });
                } else {
                    VfsError r = with_in([&] { return in_.rename(f.temp, f.real); });
                    if (r == VfsError::Exists) {
                        with_in([&] { return in_.remove(f.real); });
                        r = with_in([&] { return in_.rename(f.temp, f.real); });
                    }
                    commit_ok = r == VfsError::Ok;
                    if (!commit_ok) with_in([&] { return in_.remove(f.temp); });
                }
            }
            g.lock();
            if (op.kind == Op::Write) {
                queued_bytes_ -= op.data.size();
                if (e != VfsError::Ok && !f.failed) {
                    f.failed = true;
                    ++st_.failures;
                    if (!write_through_) {
                        write_through_ = true;
                        if (o_.on_event) {
                            auto cb = o_.on_event;
                            g.unlock();
                            cb(std::string("io: write-behind: a queued write failed (") + to_string(e) + "), write-through from now on");
                            g.lock();
                        }
                    }
                }
            } else {
                if (commit_ok) ++st_.commits;
                else f.failed = true;
                f.committed = commit_ok;
                f.dead = f.dead || !commit_ok;
                auto it = by_real_.find(f.real);
                if (it != by_real_.end() && it->second.get() == &f) by_real_.erase(it);
            }
            --f.pending;
            busy_ = false;
            cv_done_.notify_all();
            cv_space_.notify_all();
        }
    }

    IVfs& in_;
    Options o_;
    mutable std::mutex m_;       // queue, tables, flags
    std::mutex im_;              // every call into in_
    std::condition_variable cv_work_, cv_done_, cv_space_;
    std::deque<Op> queue_;
    std::map<std::string, std::shared_ptr<File>> by_real_;
    std::map<Fd, std::shared_ptr<File>> by_fd_;
    size_t queued_bytes_ = 0;
    Fd next_fd_ = 0x40000000;    // wrapper handles; inner handles are small
    bool stop_ = false, aborted_ = false, busy_ = false, write_through_ = false;
    Stats st_;
    std::thread worker_;
};

}  // namespace ngb::kshim

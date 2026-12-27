// SPDX-License-Identifier: GPL-3.0-or-later
// RC16 L3: shader-key misses, for recipe / pack coverage. A miss is a draw whose pipeline (Vulkan: a specialised pipeline
// that was not prewarmed from the recipes) or combiner program (deko3d: not in the combiner pack) was not ready, so it drew
// on the uber shader while it was built (or for good, on deko3d). Each distinct key is logged once, with how often it was
// seen, so the next console log names exactly the recipes the shipped list lacks. Bounded (kMaxKeys distinct keys), thread
// safe (the render thread records, the diag thread reads). No game data: the key is a hash of the pipeline recipe.
#pragma once
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace ngb::gfx {

class ShaderMissLog {
public:
    static constexpr std::size_t kMaxKeys = 512;
    static constexpr std::size_t kLinesPerCall = 16;

    // One miss of `key` (a recipe hash); `kind`: a short literal ("spec", "late", "pack").
    void record(std::uint64_t key, const char* kind) {
        std::lock_guard<std::mutex> g(mu_);
        ++total_;
        auto it = at_.find(key);
        if (it != at_.end()) {
            ++keys_[it->second].count;
            return;
        }
        if (keys_.size() >= kMaxKeys) {
            ++overflow_;
            return;
        }
        at_.emplace(key, keys_.size());
        keys_.push_back({key, kind, 1, total_});
    }
    // Lines for keys not reported yet (at most kLinesPerCall per call; the rest follow on the next call):
    //   "SHADER_MISS backend=<b> kind=<k> key=<16 hex> nth=<order of first sight> count=<so far>"
    // plus one summary "SHADER_MISS backend=<b> total=<misses> keys=<distinct> overflow=<keys not kept>" when anything was new.
    std::vector<std::string> new_lines(const char* backend) {
        std::lock_guard<std::mutex> g(mu_);
        std::vector<std::string> out;
        char b[192];
        for (; reported_ < keys_.size() && out.size() < kLinesPerCall; ++reported_) {
            const Key& k = keys_[reported_];
            std::snprintf(b, sizeof b, "SHADER_MISS backend=%s kind=%s key=%016llx nth=%llu count=%llu", backend, k.kind,
                          (unsigned long long)k.key, (unsigned long long)k.first, (unsigned long long)k.count);
            out.emplace_back(b);
        }
        if (!out.empty() || overflow_ != overflow_reported_) {
            std::snprintf(b, sizeof b, "SHADER_MISS backend=%s total=%llu keys=%zu overflow=%llu", backend,
                          (unsigned long long)total_, keys_.size(), (unsigned long long)overflow_);
            out.emplace_back(b);
            overflow_reported_ = overflow_;
        }
        return out;
    }
    std::uint64_t total() const {
        std::lock_guard<std::mutex> g(mu_);
        return total_;
    }
    std::size_t keys() const {
        std::lock_guard<std::mutex> g(mu_);
        return keys_.size();
    }

private:
    struct Key {
        std::uint64_t key;
        const char* kind;
        std::uint64_t count, first;
    };
    mutable std::mutex mu_;
    std::vector<Key> keys_;
    std::unordered_map<std::uint64_t, std::size_t> at_;
    std::size_t reported_ = 0;
    std::uint64_t total_ = 0, overflow_ = 0, overflow_reported_ = 0;
};

}  // namespace ngb::gfx

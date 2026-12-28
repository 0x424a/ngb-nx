// SPDX-License-Identifier: GPL-3.0-or-later
// Saves a few pointer slots and puts them back when it goes out of scope. RC16.1 (dec28 console logs): the DK-BISECT
// launch notice ran libnx's console (consoleInit / consoleExit), and consoleExit left newlib's stdout and stderr
// (devoptab_list[STD_OUT], [STD_ERR]) pointing at the freed console; the next milestone (MilestoneLog::emit writes to
// stdout) wrote into it and the process died. The front end wraps every console screen that is followed by more of
// the boot in a SlotRestore over those two slots. Header only, host-tested (tests/platform/test_save.cpp).
#pragma once
#include <cstddef>

namespace ngb::platform {

template <typename T, std::size_t N>
class SlotRestore {
public:
    explicit SlotRestore(T* const (&slots)[N]) {
        for (std::size_t i = 0; i < N; ++i) {
            slot_[i] = slots[i];
            saved_[i] = *slots[i];
        }
    }
    ~SlotRestore() {
        for (std::size_t i = 0; i < N; ++i) *slot_[i] = saved_[i];
    }
    SlotRestore(const SlotRestore&) = delete;
    SlotRestore& operator=(const SlotRestore&) = delete;

private:
    T* slot_[N];
    T saved_[N];
};

}  // namespace ngb::platform

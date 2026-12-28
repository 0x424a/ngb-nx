// SPDX-License-Identifier: GPL-3.0-or-later
// A thread that runs to its end with no owner, WITHOUT std::thread::detach. On the console (devkitA64 newlib + libnx)
// pthread_detach always returns ENOSYS: the weak __syscall_thread_detach hook is not provided, so std::thread::detach
// throws std::system_error, std::terminate runs, abort() ends the process through a normal-looking libnx exit (RC16.1:
// every DK-BISECT launch died right after its notice, Ryubing gdb trace; the Lab run-all closes and SURVIVE probe the same).
// The thread object is created on the heap and never destroyed instead: no detach, no joinable-destructor terminate; the
// process exit ends the thread. Use only for threads meant to live until they return or the process ends.
#pragma once
#include <thread>
#include <utility>

namespace ngb::platform {

template <typename F>
void start_background_thread(F&& fn) {
    (void)new std::thread(std::forward<F>(fn));   // never joined, never deleted (see above)
}

}  // namespace ngb::platform

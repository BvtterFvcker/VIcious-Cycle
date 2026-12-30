// A step on a file that another program may hold for a moment (a virus scanner,
// a backup, a search index): tried again until it lets go.
#pragma once

#include <windows.h>

#include <algorithm>
#include <cstdint>

namespace vicious::core {

// `step` (true: no error; its error as GetLastError says it) is tried again for
// at most `most_ms`. How long it waited goes to `waited`. False: it failed, and
// GetLastError says why.
template <class Step>
bool patiently(uint32_t most_ms, uint32_t& waited, Step&& step) {
    waited = 0;
    for (uint32_t pause = 5;; waited += pause, pause = std::min<uint32_t>(pause * 2, waited < 3000 ? 100 : 500)) {
        if (step()) return true;
        const DWORD e = GetLastError();
        const bool held = e == ERROR_SHARING_VIOLATION || e == ERROR_LOCK_VIOLATION || e == ERROR_ACCESS_DENIED ||
                          e == ERROR_DELETE_PENDING;
        if (!held || waited >= most_ms) {
            SetLastError(e);
            return false;
        }
        Sleep(pause);
    }
}

}  // namespace vicious::core

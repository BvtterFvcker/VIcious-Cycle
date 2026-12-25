#include "hle/readagain.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <string>

#include "hle/common.h"

namespace vicious::hle {

namespace {

constexpr uint32_t kTries = 20;
constexpr uint32_t kStepMs = 5;
constexpr uint32_t kLeast = 64u << 10;

}  // namespace

bool ReadAgain::after(uint32_t error, uint32_t asked) {
    const bool short_of = error == ERROR_NOT_ENOUGH_MEMORY || error == ERROR_NO_SYSTEM_RESOURCES ||
                          error == ERROR_WORKING_SET_QUOTA || error == ERROR_COMMITMENT_LIMIT;
    if (!short_of) return false;
    static std::atomic<uint64_t> refused{0};
    const uint64_t n = refused.fetch_add(1, std::memory_order_relaxed) + 1;
    const bool last = tries_ >= kTries;
    if (last || std::has_single_bit(n))
        log(Level::Warn, "dstorage",
            "a file read was refused for lack of resources, " + std::string(last ? "given up" : "asked again") +
                " bytes=" + std::to_string(asked) + " tries=" + std::to_string(tries_) +
                " refused_this_run=" + std::to_string(n) + " error=" + os_error_text(error));
    if (last) return false;
    if (error == ERROR_NO_SYSTEM_RESOURCES && asked > kLeast) {
        most_ = std::max(asked / 2, kLeast);
        return true;
    }
    ++tries_;
    const uint32_t ms = kStepMs * tries_;
    if (pause_)
        pause_(ms);
    else
        Sleep(ms);
    return true;
}

}  // namespace vicious::hle

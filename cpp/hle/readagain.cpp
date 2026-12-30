#include "hle/readagain.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <initializer_list>
#include <iterator>
#include <string>

#include "hle/common.h"

namespace vicious::hle {

namespace {

constexpr uint32_t kTries = 20;
constexpr uint32_t kStepMs = 5;
constexpr uint32_t kLeast = 64u << 10;

// The waits after a drive's errors: the first four for one that hiccups, all
// for one that is gone.
constexpr uint32_t kDriveMs[] = {20, 100, 400, 1500, 3000, 5000};
constexpr uint32_t kHiccups = 4;
constexpr uint32_t kReopenFrom = 3;

bool one_of(uint32_t error, std::initializer_list<uint32_t> list) {
    return std::find(list.begin(), list.end(), error) != list.end();
}
bool hiccup(uint32_t e) {
    return one_of(e, {ERROR_CRC, ERROR_GEN_FAILURE, ERROR_SEM_TIMEOUT, ERROR_IO_DEVICE});
}
bool gone(uint32_t e) {
    return one_of(e, {ERROR_INVALID_HANDLE, ERROR_NOT_READY, ERROR_BAD_NETPATH, ERROR_DEV_NOT_EXIST, ERROR_UNEXP_NET_ERR,
                      ERROR_NETNAME_DELETED, ERROR_NO_SUCH_DEVICE, ERROR_DEVICE_HARDWARE_ERROR, ERROR_FILE_INVALID,
                      ERROR_MEDIA_CHANGED, ERROR_NO_MEDIA_IN_DRIVE, ERROR_DEVICE_REINITIALIZATION_NEEDED,
                      ERROR_DEVICE_NOT_CONNECTED});
}

}  // namespace

void ReadAgain::wait(uint32_t ms) const {
    if (pause_)
        pause_(ms);
    else
        Sleep(ms);
}

bool ReadAgain::drive_failed(uint32_t error, uint32_t asked) {
    const bool away = gone(error);
    if (!drive_ || (!away && !hiccup(error))) return false;
    const uint32_t most = away ? uint32_t(std::size(kDriveMs)) : kHiccups;
    const bool last = drive_tries_ >= most;
    if (last || drive_tries_ == 0)
        log(Level::Warn, "dstorage",
            "a file's drive did not answer a read, " + std::string(last ? "given up" : "asked again") +
                " bytes=" + std::to_string(asked) + " tries=" + std::to_string(drive_tries_) +
                " waited_ms=" + std::to_string(waited_) + " error=" + os_error_text(error));
    if (last) return false;
    const uint32_t ms = kDriveMs[drive_tries_++];
    wait(ms);
    waited_ += ms;
    reopen_ = away && drive_tries_ >= kReopenFrom;
    return true;
}

void ReadAgain::done() const {
    if (drive_tries_ == 0) return;
    log(Level::Warn, "dstorage",
        "a file's drive answers again, the read is whole tries=" + std::to_string(drive_tries_) +
            " waited_ms=" + std::to_string(waited_));
}

bool ReadAgain::after(uint32_t error, uint32_t asked) {
    const bool short_of = error == ERROR_NOT_ENOUGH_MEMORY || error == ERROR_NO_SYSTEM_RESOURCES ||
                          error == ERROR_WORKING_SET_QUOTA || error == ERROR_COMMITMENT_LIMIT;
    reopen_ = false;
    if (!short_of) return drive_failed(error, asked);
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
    wait(kStepMs * tries_);
    return true;
}

}  // namespace vicious::hle

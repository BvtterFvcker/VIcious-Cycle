// The host's side modules in C++: the present queue (presentq.cpp), the
// frame CSV and the frame-time line (framelog.cpp), the timed card waits
// (cardwait.cpp). The host and the other modules call their C names
// (bridge/gpuqueue.h).
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "bridge/gpuqueue.h"
#include "gpu/common.h"

namespace vicious::gpu::host {

// A text quoted and escaped, as the lines' fields show one.
inline std::string debug_str(std::string_view text) {
    std::string out = "\"";
    for (char c : text) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            case '\0': out += "\\0"; break;
            default: out += c;
        }
    }
    out += '"';
    return out;
}

// Ends the run with a host failure (`host::fail`).
[[noreturn]] void fail(const std::string& text);

// The text of HRESULT `code` as the lines show it: its message and code.
std::string error_text(long code);

// The text of system error `code` as the lines show it.
std::string os_error_text(unsigned long code);

namespace presentq {
inline constexpr const char* TARGET = "vicious_gpu::host::presentq";
}

namespace frame_log {
inline constexpr const char* TARGET = "vicious_gpu::host::frame_log";

// With the CSV on: the frame-rate figures once more, under the target and in
// the form the bench scorer reads.
void scorer_frame_line(double fps, double ms, double draws);

// What `VICIOUS_EXIT_AFTER` asks: seconds above 0, whole or not.
std::optional<double> exit_after_seconds(std::string_view text);
}  // namespace frame_log

namespace cardwait {
inline constexpr const char* TARGET = "vicious_gpu::host::cardwait";

// The switch's value: 0 off, 1 `report`, 2 `1`.
uint8_t mode();

// How a wait ended.
enum class Ended {
    // The event was set.
    Set,
    // The host device was removed while waiting (under `1` only).
    Removed,
};

// Waits for `event` (set by the card at a fence value) as the switch says;
// `what` names the wait in lines. Only called with the switch on.
Ended wait(void* event, std::string_view what);
}  // namespace cardwait

}  // namespace vicious::gpu::host

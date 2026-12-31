// The host's side modules in C++: the card's times at the present (presentq.cpp), the
// frame CSV and the frame-time line (framelog.cpp), the timed card waits
// (cardwait.cpp). The host and the other modules call their C names
// (bridge/gpuqueue.h).
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "bridge/gpuqueue.h"
#include "core/text.h"
#include "gpu/cardfence.h"
#include "gpu/common.h"

namespace vicious::gpu::host {

// D3D12 hide telling as smoke scroll patch points at it.
inline std::string desc_text(const D3D12_RESOURCE_DESC& d) {
    return std::format(
        "D3D12_RESOURCE_DESC {{ Dimension: D3D12_RESOURCE_DIMENSION({}), Alignment: {}, Width: {}, Height: {}, "
        "DepthOrArraySize: {}, MipLevels: {}, Format: DXGI_FORMAT({}), SampleDesc: DXGI_SAMPLE_DESC {{ Count: {}, "
        "Quality: {} }}, Layout: D3D12_TEXTURE_LAYOUT({}), Flags: D3D12_RESOURCE_FLAGS({}) }}",
        int32_t(d.Dimension), d.Alignment, d.Width, d.Height, d.DepthOrArraySize, d.MipLevels, int32_t(d.Format),
        d.SampleDesc.Count, d.SampleDesc.Quality, int32_t(d.Layout), int32_t(d.Flags));
}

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

// Error texts as the lines show them.
using core::error_text;
using core::os_error_text;

namespace presentq {
inline constexpr const char* TARGET = "vicious_gpu::host::presentq";
}

namespace frame_log {
inline constexpr const char* TARGET = "vicious_gpu::host::frame_log";

// What `VICIOUS_EXIT_AFTER` asks: seconds above 0, whole or not.
std::optional<double> exit_after_seconds(std::string_view text);
}  // namespace frame_log

namespace cardwait {
inline constexpr const char* TARGET = "vicious_gpu::host::cardwait";

// Waits until the card has come to `value` on `fence`, on `event` (its own to
// this wait); `what` names the wait in the log. Said once, by `slow`, what the
// card stands in where it has not come there after SLOW. False: the card is
// lost. A wait past its bound ends the run.
bool wait(ID3D12Fence* fence, uint64_t value, void* event, std::string_view what, const std::function<void()>& slow);
}  // namespace cardwait

}  // namespace vicious::gpu::host

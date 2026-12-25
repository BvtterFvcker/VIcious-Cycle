// The record side's own processors: on a host with slow cores beside its
// fast ones, the title's render, recording and submitting threads and the
// layer's relay and lander run on the top ten of the fast processors, the
// title's job pools on every other one, and the layer's frame helpers on the
// fast ones left. So no job stands in the way of the threads a frame waits
// for. On a host whose cores are alike (placement.cpp binds nothing there)
// none of this runs. placement.cpp, which creates and binds the threads,
// asks here where each belongs.
//
// How a thread is told apart: every title thread of the frame is made by one
// function that hands CreateThread the same start (a trampoline) and a block
// of {entry, argument, handle}; the entry names the thread (render,
// recording, submit, job worker). The layer's threads are told by name.
#include <windows.h>

#include <intrin.h>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "bridge/hle.h"
#include "hle/common.h"
#include "hle/guards/guards.h"

namespace vicious::hle::record_side {
namespace {

// The fast processors kept for the record side.
constexpr int kReserved = 10;

struct Sets {
    uint64_t record, helpers, pools;
};

const std::optional<Sets>& sets() {
    static const std::optional<Sets> s = []() -> std::optional<Sets> {
        size_t fast = 0;
        if (!vicious_hle_placement_bound_to(&fast)) return std::nullopt;
        if (int(__popcnt64(fast)) < kReserved + 2) {
            log(Level::Info, "recordside", "record side: too few fast processors to keep " + std::to_string(kReserved) + " for it");
            return std::nullopt;
        }
        // From the top down.
        uint64_t rest = fast;
        for (int k = 0; k < kReserved; ++k) rest &= ~(uint64_t(1) << (63 - __lzcnt64(rest)));
        size_t slow = 0;
        if (!vicious_hle_placement_slow_cores(&slow)) slow = 0;
        const Sets out{fast & ~rest, rest, rest | slow};
        const auto text = [](uint64_t mask) {
            char t[256];
            return std::string(t, std::min(vicious_hle_placement_listed(mask, t, sizeof t), sizeof t));
        };
        log(Level::Info, "recordside",
            "record side: the render, recording and submitting threads run on [" + text(out.record) +
                "], the title's job pools on [" + text(out.pools) + "], the layer's helpers on [" + text(out.helpers) + "]");
        return out;
    }();
    return s;
}

int32_t give(uint64_t mask, size_t* out) {
    *out = size_t(mask);
    return 1;
}

// The title's addresses, as offsets from its image.
constexpr size_t TRAMPOLINE = 0x2215ea0;
constexpr size_t RENDER = 0x23cefb0, RECORDER = 0x43c4140, SUBMIT = 0x2481e90, JOB_WORKER = 0x221c1f0;

}  // namespace
}  // namespace vicious::hle::record_side

using namespace vicious::hle::record_side;

extern "C" int32_t vicious_hle_record_mask(size_t* mask) {
    const auto& s = sets();
    return s ? give(s->record, mask) : 0;
}

extern "C" int32_t vicious_hle_record_title_kind(uintptr_t start, uintptr_t parameter) {
    const uintptr_t base = vicious_hle_main_image();
    uint64_t entry = 0;
    if (base == 0 || start != base + TRAMPOLINE || !vicious::hle::guards::safe_read(parameter, &entry, 8)) return 0;
    switch (size_t(entry - base)) {
        case RENDER: return VICIOUS_HLE_THREAD_RENDER;
        case RECORDER: return VICIOUS_HLE_THREAD_RECORDER;
        case SUBMIT: return VICIOUS_HLE_THREAD_SUBMIT;
        case JOB_WORKER: return VICIOUS_HLE_THREAD_JOBS;
        default: return 0;
    }
}

extern "C" int32_t vicious_hle_record_title_mask(int32_t kind, size_t* mask) {
    const auto& s = sets();
    if (!s || kind == 0) return 0;
    return give(kind == VICIOUS_HLE_THREAD_JOBS ? s->pools : s->record, mask);
}

extern "C" int32_t vicious_hle_record_frame_mask(size_t* mask) {
    const auto& s = sets();
    PWSTR described = nullptr;
    if (!s || FAILED(GetThreadDescription(GetCurrentThread(), &described)) || !described) return 0;
    const std::wstring_view name = described;
    int32_t given = 0;
    if (name == L"vicious-relay" || name == L"vicious-land") {
        given = give(s->record, mask);
    } else if (name == L"vicious-late-wait" || name == L"vicious-value-wait" || name == L"vicious-textures" ||
               name == L"vicious-frame-pacer" || name.starts_with(L"vicious-wide-") ||
               name.starts_with(L"vicious-pipelines-urgent-")) {
        given = give(s->helpers, mask);
    }
    LocalFree(described);
    return given;
}

// The Tracy profiler client behind cpp\bridge\tracy.h: Tracy's own C++
// client (third_party\tracy, BSD-3-Clause), compiled in by the profiling
// build with the options CMakeLists.txt gives it.
#include "bridge/tracy.h"

#include <windows.h>

#include <atomic>
#include <cstring>
#include <string>

#include "tracy/TracyC.h"

static_assert(sizeof(vicious_tracy_location_t) == sizeof(___tracy_source_location_data));
static_assert(sizeof(vicious_tracy_zone_t) == sizeof(TracyCZoneCtx), "built without TRACY_ON_DEMAND");

namespace {

TracyCZoneCtx raw(vicious_tracy_zone_t z) {
    TracyCZoneCtx c;
    std::memcpy(&c, &z, sizeof c);
    return c;
}

vicious_tracy_zone_t ours(TracyCZoneCtx c) {
    vicious_tracy_zone_t z;
    std::memcpy(&z, &c, sizeof z);
    return z;
}

// Tracy's GPU contexts are numbered 0 to 254, handed out once.
std::atomic<unsigned> next_row{0};

// GPU context type Direct3D 12 (Tracy's GpuContextType).
constexpr uint8_t kDirect3D12 = 4;

}  // namespace

extern "C" {

int vicious_tracy_connected(void) { return ___tracy_connected() != 0; }

vicious_tracy_zone_t vicious_tracy_zone_begin(const vicious_tracy_location_t* location) {
    return ours(___tracy_emit_zone_begin(reinterpret_cast<const ___tracy_source_location_data*>(location), 1));
}

vicious_tracy_zone_t vicious_tracy_zone_begin_named(const char* name, size_t len) {
    const uint64_t at = ___tracy_alloc_srcloc_name(0, "", 0, "", 0, name, len, 0);
    return ours(___tracy_emit_zone_begin_alloc(at, 1));
}

void vicious_tracy_zone_end(vicious_tracy_zone_t zone) { ___tracy_emit_zone_end(raw(zone)); }

void vicious_tracy_zone_text(vicious_tracy_zone_t zone, const char* text, size_t len) {
    ___tracy_emit_zone_text(raw(zone), text, len);
}

void vicious_tracy_frame_mark(const char* name) { ___tracy_emit_frame_mark(name); }

void vicious_tracy_plot(const char* name, double value) { ___tracy_emit_plot(name, value); }

void vicious_tracy_thread_name(const char* name, size_t len) {
    // Tracy keeps its own copy.
    const std::string z(name, len);
    ___tracy_set_thread_name(z.c_str());
}

int vicious_tracy_thread_described(void) {
    PWSTR text = nullptr;
    if (FAILED(GetThreadDescription(GetCurrentThread(), &text)) || !text) return 0;
    const bool named = text[0] != 0;
    LocalFree(text);
    return named ? 1 : 0;
}

int vicious_tracy_card_row_new(const char* name, size_t len, int64_t now, float tick_ns, uint8_t* row) {
    const unsigned n = next_row.fetch_add(1, std::memory_order_relaxed);
    if (n >= 255) return 0;
    const auto ctx = static_cast<uint8_t>(n);
    ___tracy_emit_gpu_new_context_serial({now, tick_ns, ctx, 0, kDirect3D12});
    // Tracy copies the name.
    if (name && len) ___tracy_emit_gpu_context_name_serial({ctx, name, static_cast<uint16_t>(len > 0xFFFF ? 0xFFFF : len)});
    *row = ctx;
    return 1;
}

void vicious_tracy_card_sync(uint8_t row, int64_t now) { ___tracy_emit_gpu_time_sync_serial({now, row}); }

void vicious_tracy_card_begin(uint8_t row, uint16_t id, const char* name, size_t len, int64_t at) {
    const uint64_t loc = ___tracy_alloc_srcloc_name(0, "", 0, "", 0, name, len, 0);
    ___tracy_emit_gpu_zone_begin_alloc_serial({loc, id, row});
    ___tracy_emit_gpu_time_serial({at, id, row});
}

void vicious_tracy_card_end(uint8_t row, uint16_t id, int64_t at) {
    ___tracy_emit_gpu_zone_end_serial({id, row});
    ___tracy_emit_gpu_time_serial({at, id, row});
}

}  // extern "C"

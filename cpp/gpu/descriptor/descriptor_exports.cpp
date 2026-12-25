// The descriptor modules' C exports (bridge/gpudescriptor.h): the title's
// heaps and records, the host heaps and views, and names other modules call
// (`vicious_gpu_heap_*`, `vicious_gpu_stage_*`, ...; declared where their
// callers include them).

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <utility>

#include "bridge/gpudescriptor.h"
#include "bridge/gpumirror.h"
#include "bridge/gpupipeline.h"
#include "bridge/gpuresource.h"
#include "core/calltimes.h"
#include "bridge/gputexevents.h"
#include "gpu/descriptor/descriptor.h"
#include "gpu/descriptor/host.h"
#include "gpu/descriptor/stage.h"

using namespace vicious::gpu::descriptor;

namespace {

HostHeap& host_of(const void* host) { return *static_cast<HostHeap*>(const_cast<void*>(host)); }

static_assert(sizeof(vicious_gpu_host_heap_head) == 72);
static_assert(sizeof(vicious_gpu_texture_side) == 32);

}  // namespace

extern "C" {

// ---- the device's descriptor methods ----

// Into the device's table (room for `n`), after the other modules' slots
// (vicious_gpu_device_methods): the title calls them straight.
void vicious_gpu_descriptor_device_methods(const void** table, size_t n) {
    const std::pair<size_t, const void*> slots[] = {
        {14, reinterpret_cast<const void*>(vicious::core::calltimes::method<&descriptor_create_heap, vicious::core::calltimes::Group::Views>())},       // 0x70
        {15, reinterpret_cast<const void*>(&descriptor_increment_size)},    // 0x78
        {17, reinterpret_cast<const void*>(vicious::core::calltimes::method<&descriptor_create_cbv, vicious::core::calltimes::Group::Views>())},        // 0x88
        {18, reinterpret_cast<const void*>(vicious::core::calltimes::method<&descriptor_create_srv, vicious::core::calltimes::Group::Views>())},        // 0x90
        {19, reinterpret_cast<const void*>(vicious::core::calltimes::method<&descriptor_create_uav, vicious::core::calltimes::Group::Views>())},        // 0x98
        {20, reinterpret_cast<const void*>(vicious::core::calltimes::method<&descriptor_create_rtv, vicious::core::calltimes::Group::Views>())},        // 0xa0
        {21, reinterpret_cast<const void*>(vicious::core::calltimes::method<&descriptor_create_dsv, vicious::core::calltimes::Group::Views>())},        // 0xa8
        {22, reinterpret_cast<const void*>(vicious::core::calltimes::method<&descriptor_create_sampler, vicious::core::calltimes::Group::Views>())},    // 0xb0
        {23, reinterpret_cast<const void*>(vicious::core::calltimes::method<&descriptor_copy, vicious::core::calltimes::Group::Views>())},              // 0xb8
        {24, reinterpret_cast<const void*>(vicious::core::calltimes::method<&descriptor_copy_simple, vicious::core::calltimes::Group::Views>())},       // 0xc0
        {61, reinterpret_cast<const void*>(vicious::core::calltimes::method<&descriptor_create_sampler_x, vicious::core::calltimes::Group::Views>())},  // 0x1e8
        {70, reinterpret_cast<const void*>(vicious::core::calltimes::method<&descriptor_create_placed_srv, vicious::core::calltimes::Group::Views>())}, // 0x230
        {71, reinterpret_cast<const void*>(vicious::core::calltimes::method<&descriptor_create_placed_uav, vicious::core::calltimes::Group::Views>())}, // 0x238
    };
    for (const auto& [at, f] : slots)
        if (at < n) table[at] = f;
}

// ---- the title's heaps and records ----

void vicious_gpu_descriptor_remake(uint64_t handle) { descriptor_remake(handle, By::Write); }

int32_t vicious_gpu_descriptor_structure_view_at(uint64_t handle, uint64_t* out) {
    auto at = descriptor_structure_view_at(handle);
    if (!at) return 0;
    *out = *at;
    return 1;
}

void vicious_gpu_descriptor_view_slot_freeing(uint64_t handle) { descriptor_view_slot_freeing(handle); }

#ifdef VICIOUS_DIAGNOSTICS
void vicious_gpu_descriptor_makings_line(void) { descriptor_makings_line(); }

void vicious_gpu_descriptor_views_kept(uint64_t out[8]) {
    auto kept = descriptor_views_kept();
    std::memcpy(out, kept.data(), sizeof(uint64_t) * 8);
}
#endif

// ---- the host heaps ----

// ---- the host views ----

int32_t vicious_gpu_host_placed_texture(const vicious_gpu_descriptor_view* view, vicious_gpu_descriptor_view* out) {
    auto placed = host_placed_texture(view_of(*view));
    if (!placed) return 0;
    *out = c_view(*placed);
    return 1;
}

// ---- names the other modules call ----

// byaddress: the dynamic slots and raw views of a host heap.
int32_t vicious_gpu_heap_dynamic(const void* heap, uint32_t n, uint32_t* base) {
    const auto first = host_of(heap).take_dynamic(n);
    if (!first) return 0;
    *base = *first;
    return 1;
}

void vicious_gpu_heap_null_raw_uav_at(const void* heap, uint32_t slot) { host_of(heap).null_raw_uav_at(slot); }

void vicious_gpu_heap_raw_uav_at(const void* heap, uint32_t slot, void* buffer, uint64_t at, uint64_t len) {
    if (!buffer) return;
    host_of(heap).raw_uav_at(slot, static_cast<ID3D12Resource*>(buffer), at, len);
}

// The copies, the pieces, buffer objects and the texture events: what lies at
// an address changed or left.
void vicious_gpu_stage_changed(uint64_t start, uint64_t end) { stage_changed(start, end); }
void vicious_gpu_stage_texture_changed(uint64_t start, uint64_t end) { stage_texture_changed(start, end); }

void vicious_gpu_stage_left(uint64_t start, uint64_t end) { stage_left(start, end); }

// The resource module's: the texture object at an address.
void vicious_gpu_resource_stage_changed(uint64_t start, uint64_t end) { stage_texture_changed(start, end); }

void vicious_gpu_resource_descriptor_forget(size_t resource) { descriptor_forget(resource); }

void vicious_gpu_resource_released(void* texture) {
    descriptor_released(static_cast<ID3D12Resource*>(texture));
}

void vicious_gpu_resource_texture_made(size_t resource) { descriptor_texture_made(resource); }

int32_t vicious_gpu_resource_waits(size_t resource) { return descriptor_waits(resource) ? 1 : 0; }

// The pipelines and the shader cache: the view heap's size on this host.
void vicious_gpu_descriptor_probe_view_limit(void) { host_probe_view_limit(); }

// The texture events.
void vicious_gpu_descriptor_mirror_now(uint64_t handle) { descriptor_mirror_now(handle); }

#ifdef VICIOUS_DIAGNOSTICS
void vicious_gpu_descriptor_copy_at_statement(void) {
    MAKINGS[COPY_AT_STATEMENT].fetch_add(1, std::memory_order_relaxed);
}
#endif

}  // extern "C"

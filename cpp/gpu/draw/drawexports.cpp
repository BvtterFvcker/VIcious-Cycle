// The draw state's C exports (gpudraw.h).
#include "gpu/draw/draw.h"

using namespace vicious::gpu;
using namespace vicious::gpu::draw;

namespace {
State& of(void* s) { return *static_cast<State*>(s); }
HostList on(const vicious_gpu_host_list* list) { return HostList::of(list); }

}  // namespace

extern "C" {

void vicious_gpu_draw_host_compute_lost(void* state) { of(state).host_compute_lost(); }

void vicious_gpu_draw_after_foreign(void* state, const vicious_gpu_host_list* list) {
    of(state).after_foreign(on(list));
}

uint64_t vicious_gpu_draw_drawn(void) { return drawn(); }
uint64_t vicious_gpu_draw_dispatched(void) { return dispatched(); }
uint64_t vicious_gpu_draw_take_dropped(void) { return take_dropped(); }
uint64_t vicious_gpu_draw_dropped_now(void) { return dropped_now(); }

#ifdef VICIOUS_DIAGNOSTICS
void vicious_gpu_draw_window_report(double frames) { window_report(frames); }
void vicious_gpu_draw_input_report(double frames) { input_report(frames); }

void vicious_gpu_draw_take_frame(vicious_gpu_text_sink sink, void* ctx) {
    for (const std::string& line : take_frame()) sink(ctx, reinterpret_cast<const uint8_t*>(line.data()), line.size());
}

void vicious_gpu_draw_quad_variant_translated(int32_t first, int32_t stores) {
    quad_variant_translated(first != 0, stores != 0);
}

void vicious_gpu_draw_quad_variant_made(int32_t stage) { quad_variant_made(stage != 0); }
#endif

}  // extern "C"

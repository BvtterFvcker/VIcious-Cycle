// The draw state's C exports (gpudraw.h).
#include "gpu/draw/draw.h"

using namespace vicious::gpu;
using namespace vicious::gpu::draw;

namespace {
State& of(void* s) { return *static_cast<State*>(s); }
HostList on(const vicious_gpu_host_list* list) { return HostList::of(list); }

// Other pixel shaders the title draws with once and then reads the result of
// for the rest of the run, so their draws wait for their pipelines as the
// bake's do (Pending::lasting): a draw dropped once leaves its target as it
// was for good. The character decoration blend passes (the title:
// `PS_DecorationBlend_*`), then the integration of the environment BRDF, area
// light and hair phase tables, whose targets otherwise stay zero (black skin,
// crushed interiors). By the first 16 hex digits of their hash, as
// BAKE_PIXEL_SHADERS.
constexpr const char* ONE_TIME_PIXEL_SHADERS[8] = {
    "fcee612943c008e0", "d126bcae5d5d8d26",                                          // decoration blend
    "a467d848ace5810d", "8992ac65c3b6b5eb", "f9b6e2728e0628b0", "1b86ffadd1d70850",  // tables
    "8919e24c5ce2816a", "2a0d503ba0532798",
};

// Whether the one-time pixel shaders count as the bake's do.
bool one_time_wait_on() {
    static const bool on = [] {
        const bool v = env("VICIOUS_ONE_TIME_SHADERS_WAIT") != "0";
        logf(Level::Info, TARGET,
             "pipelines: draws of the one-time decoration blend and lighting-table shaders wait for their "
             "pipelines (VICIOUS_ONE_TIME_SHADERS_WAIT) on={}",
             v);
        return v;
    }();
    return on;
}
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

int32_t vicious_gpu_draw_is_bake_pixel_shader(const uint8_t* hash, size_t len) {
    const std::string_view h(reinterpret_cast<const char*>(hash), hash ? len : 0);
    for (const char* b : BAKE_PIXEL_SHADERS)
        if (h == b) return 1;
    if (one_time_wait_on())
        for (const char* b : ONE_TIME_PIXEL_SHADERS)
            if (h == b) return 1;
    return 0;
}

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

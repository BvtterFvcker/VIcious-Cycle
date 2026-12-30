// The run's hooks the rest of the layer calls: the lists' saves, the cache
// folder, the watchdog, the warm, `vicious prepare` and the load before the
// title starts.

#include "gpu/pipeline/shared.h"

using namespace vicious::gpu::pipeline;

extern "C" {

void vicious_gpu_pipeline_save_lists_soon(void) { blobs_save_soon(); }

void vicious_gpu_pipeline_removal_note(vicious_gpu_bytes_sink sink, void* ctx) {
    const std::string note = blobs_removal_note();
    sink(ctx, reinterpret_cast<const uint8_t*>(note.data()), note.size());
}

void vicious_gpu_pipeline_use_pipeline_cache(const uint16_t* dir, size_t len) {
    blobs_use_pipeline_cache(std::filesystem::path(std::wstring(reinterpret_cast<const wchar_t*>(dir), len)));
}

void vicious_gpu_pipeline_feed_watchdog_at(size_t at) { make_feed_watchdog_at(at); }

void vicious_gpu_pipeline_render_phases_built(void) { make_render_phases_built(); }

int32_t vicious_gpu_pipeline_warm_over(void) { return BULK_WARM_OVER.load(std::memory_order_relaxed) ? 1 : 0; }

static void counts_of(const Prepared& p, uint64_t out[4]) {
    out[0] = p.listed;
    out[1] = p.made;
    out[2] = p.not_made;
    out[3] = p.no_variant;
}

void vicious_gpu_pipeline_renew_store(void) { windows_store_renew(prepare_stamp()); }

void vicious_gpu_pipeline_prepare(vicious_gpu_pipeline_progress progress, void* ctx, uint64_t out[4]) {
    const Prepared p = make_prepare([&](uint64_t done, uint64_t of) { progress(ctx, done, of); });
    blobs_drain();
    blobs_end();
    counts_of(p, out);
}

void vicious_gpu_pipeline_fill_lists(const wchar_t* folder, const wchar_t* game) { created_fill(folder, game); }

void vicious_gpu_pipeline_load_drawn(vicious_gpu_pipeline_progress progress, void* ctx, uint64_t out[4]) {
    counts_of(make_load_drawn([&](uint64_t done, uint64_t of) { progress(ctx, done, of); }), out);
}

void vicious_gpu_pipeline_prepare_host(void) { blobs_prepare_host(); }

int32_t vicious_gpu_pipeline_prepare_only(void) { return prepare_only() ? 1 : 0; }

void vicious_gpu_pipeline_end(uint32_t most_ms) { make_end(most_ms); }

void vicious_gpu_pipeline_save_pipeline_cache(void) {
    blobs_end();
    blobs_save_created();
}

#ifdef VICIOUS_DIAGNOSTICS
// The blobs' line, then the pixel stages with UAVs their console programs
// do not have, when there were any.
void vicious_gpu_pipeline_blobs_report(void) {
    blobs_report();
    if (const uint64_t n = host_ps_uav_programs()) {
        logf(vicious::gpu::Level::Info, "vicious_gpu::pipeline::host",
             "pixel stage UAVs: programs whose translation binds root UAVs their console program does not have, "
             "early depth off for each programs={}",
             n);
    }
}
#endif

}  // extern "C"

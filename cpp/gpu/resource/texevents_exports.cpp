// The texture events' C exports (bridge/gputexevents.h), which the other
// C++ modules call. The
// mip handles (cpp\gpu\mips) hold the registry's textures as C++ objects
// and call the registry directly.
#include "bridge/gputexevents.h"
#include "gpu/resource/texevents.h"

using namespace vicious::gpu::resource;

namespace {

const Object* object_of(const void* resource) { return static_cast<const Object*>(resource); }

}  // namespace

extern "C" {

// ---- the other C++ modules ----

void vicious_gpu_texevents_unmapped(size_t at, size_t len) { texevents_unmapped(at, len); }

void vicious_gpu_texevents_placed_in(uint64_t base, uint64_t len, uint64_t out[3]) {
    const std::array<uint64_t, 3> r = texevents_placed_in(base, len);
    out[0] = r[0];
    out[1] = r[1];
    out[2] = r[2];
}

void vicious_gpu_texevents_released(size_t at, size_t len) { texevents_released(at, len); }

void vicious_gpu_texevents_ours(size_t at, size_t len) { texevents_ours(at, len); }

// ---- texture objects and the video write-back ----

void vicious_gpu_texevents_unlocking(uint8_t mode) { texevents_unlocking(mode); }

void vicious_gpu_texevents_video_written(const vicious_gpu_streamed_windows* windows, size_t player, uint32_t set,
                                         const vicious_gpu_texevents_plane* planes, size_t n) {
    texevents_video_written(*windows, player, set, std::span<const vicious_gpu_texevents_plane>(planes, n));
}

void vicious_gpu_texevents_video_skipped(uint32_t why) { texevents_video_skipped(why); }

#ifdef VICIOUS_DIAGNOSTICS
// ---- diagnostics ----

void vicious_gpu_texevents_picked(const vicious_gpu_view_words* view) { texevents_picked(*view); }

void vicious_gpu_texevents_drawn_object(const void* resource) { texevents_drawn_object(object_of(resource)); }

void vicious_gpu_texevents_report(double frames) { texevents_report(frames); }

void vicious_gpu_texevents_mips_hooked(const vicious_gpu_texevents_mip_globals* at) { texevents_mips_hooked(*at); }

void vicious_gpu_texevents_mips_asked(size_t texinfo, uint8_t target, uint8_t queued, uint32_t outcome) {
    texevents_mips_asked(texinfo, target, queued, outcome);
}

uint8_t vicious_gpu_texevents_mips_queued(size_t texinfo) { return texevents_mips_queued(texinfo); }

void vicious_gpu_texevents_mips_eligible(uint32_t cls, uint16_t index, size_t job, uint8_t target, int32_t force,
                                         int32_t passed) {
    texevents_mips_eligible(cls, index, job, target, force != 0, passed != 0);
}

void vicious_gpu_texevents_mips_swapped(size_t texinfo, uint8_t wanted) { texevents_mips_swapped(texinfo, wanted); }

void vicious_gpu_texevents_mips_lowered(int64_t shortfall, int64_t delta) { texevents_mips_lowered(shortfall, delta); }

void vicious_gpu_texevents_mips_expiring(int32_t entering) { texevents_mips_expiring(entering != 0); }

void vicious_gpu_texevents_mips_released(void) { texevents_mips_released(); }

void vicious_gpu_texevents_mips_record_made(void) { texevents_mips_record_made(); }

void vicious_gpu_texevents_mips_band_set(uint8_t old, uint8_t band) { texevents_mips_band_set(old, band); }
#endif

}  // extern "C"

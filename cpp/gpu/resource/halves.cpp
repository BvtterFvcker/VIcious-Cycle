// Buffer views a translated program moves 16-bit halves through as unsigned
// integers (the translator's HostShader::half_views). The translation reads
// and writes such a view through an unsigned handle, which an unsigned
// 16-bit view (the title's R16G16B16A16_UINT and R16_UINT buffers) carries
// as it is. A 16-bit float or signed buffer view at such a place is shown to
// the program as the unsigned format of the same layout (halves_looked's
// twin, made in a single slot of the stage's list by draw's table_lists);
// the title's own slot keeps the title's format for the programs that read
// it as floats.
#include "gpu/resource/views.h"

#include <algorithm>

namespace vicious::gpu::resource {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::halves";

// The 16-bit unsigned formats, which carry the integers as they are.
constexpr std::array<uint32_t, 3> UNSIGNED = {12, 36, 57};

#ifdef VICIOUS_DIAGNOSTICS
constexpr auto RELAXED = std::memory_order_relaxed;
std::atomic<uint64_t> g_count[HALVES_COUNTS];
// Half places looked at, by the format of their view (0: none, or not a
// typed buffer view; 255: 255 and above), since the start.
std::atomic<uint64_t> g_formats[256];
#endif

// Said once: a program moves halves through a view the integers do not serve
// as the console's conversion would (`format` 0: not a typed buffer view).
void once(uint32_t format) {
    static std::once_flag said;
    std::call_once(said, [&] {
        logf(Level::Warn, TARGET,
             "16-bit halves: a program moves them as unsigned integers through a view that is no 16-bit float, "
             "signed or unsigned buffer view (format 0: not a typed buffer view): they are read and written "
             "unconverted, where the console converts them by the view's format format={}",
             format);
    });
}

}  // namespace

void halves_add([[maybe_unused]] HalvesN n, [[maybe_unused]] uint64_t by) {
#ifdef VICIOUS_DIAGNOSTICS
    g_count[size_t(n)].fetch_add(by, RELAXED);
#endif
}

uint32_t halves_looked(const vicious_gpu_view_words* view) {
    halves_add(HalvesN::Looked, 1);
    uint32_t format = view ? halves_buffer_format(*view) : 0;
#ifdef VICIOUS_DIAGNOSTICS
    g_formats[std::min<uint32_t>(format, 255)].fetch_add(1, RELAXED);
#endif
    if (format != 0) {
        if (std::find(UNSIGNED.begin(), UNSIGNED.end(), format) != UNSIGNED.end()) return 0;
        uint32_t twin = halves_unsigned_twin(format);
        if (twin == 0) {
            halves_add(HalvesN::Unhandled, 1);
            once(format);
        }
        return twin;
    }
    if (view) {
        halves_add(HalvesN::Unhandled, 1);
        once(0);
    }
    return 0;
}

void halves_translated(std::string_view hash, std::string_view stage,
                       std::span<const std::pair<uint8_t, uint32_t>> half_views, uint32_t half_accesses) {
    if (half_views.empty()) return;
    halves_add(HalvesN::Programs, 1);
    halves_add(HalvesN::Places, half_views.size());
    halves_add(HalvesN::Accesses, half_accesses);
    if (!enabled(Level::Debug, TARGET)) return;
    std::string places = "[";
    for (size_t i = 0; i < half_views.size(); i++) {
        if (i) places += ", ";
        places += std::format("({}, {})", half_views[i].first, half_views[i].second);
    }
    places += "]";
    logf(Level::Debug, TARGET,
         "16-bit halves: the shader moves them through table views as unsigned integers (places: root parameter, "
         "dword) stage={} hash={} places={} accesses={}",
         views_quoted(stage), views_quoted(hash), places, half_accesses);
}

#ifdef VICIOUS_DIAGNOSTICS
void halves_report(double frames) {
    auto at = [](HalvesN n) { return g_count[size_t(n)].load(RELAXED); };
    auto per_frame = [&](HalvesN n) { return double(g_count[size_t(n)].exchange(0, RELAXED)) / std::max(frames, 1.0); };
    std::string formats;
    for (size_t f = 0; f < 256; f++) {
        uint64_t n = g_formats[f].load(RELAXED);
        if (n == 0) continue;
        if (!formats.empty()) formats += ", ";
        formats += std::format("{}: {}", f, n);
    }
    uint64_t programs = at(HalvesN::Programs), places = at(HalvesN::Places), accesses = at(HalvesN::Accesses);
    double binds = per_frame(HalvesN::Binds), looked = per_frame(HalvesN::Looked), twins = per_frame(HalvesN::Twins),
           fresh = per_frame(HalvesN::Fresh);
    logf(Level::Debug, TARGET,
         "  halves through 16-bit views: programs naming half places {} ({} places, {} accesses as unsigned "
         "integers); per frame: binds {:.1f}, places looked at {:.1f}, unsigned twins made {:.1f}, lists made afresh "
         "{:.1f}; views at half places by format since the start (0: none or not a typed buffer view): {}; not served "
         "exactly {}",
         programs, places, accesses, binds, looked, twins, fresh, formats.empty() ? std::string("none") : formats,
         at(HalvesN::Unhandled));
}
#endif

}  // namespace vicious::gpu::resource

using namespace vicious::gpu::resource;

extern "C" {

void vicious_gpu_halves_report(double frames) {
#ifdef VICIOUS_DIAGNOSTICS
    halves_report(frames);
#else
    (void)frames;
#endif
}

}  // extern "C"

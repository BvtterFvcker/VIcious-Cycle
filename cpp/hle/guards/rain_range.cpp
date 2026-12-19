// The rain collision volume's height range, taken with the view it belongs
// to.
//
// In rain the title draws a top-down depth map of the scene around the
// camera (the rain collision phase), and pass_weathering_heightmap_build
// turns it into the map of world heights that the fog march and the
// weathering read: height = top + depth * (bottom - top). The phase's update,
// in the game tick, writes the view and the top and bottom together. At the
// update/render sync the phase's prepare copies the view for the depth draws,
// but not the top and bottom: the build reads those from the phase when the
// render thread records it, and by then the next frame's tick may have
// written the next frame's. A frame's depth is then read with the next
// frame's range and every height of the map is wrong for that frame: the
// ground fog jumps for a frame whenever the range changes. Nothing in the
// title orders the two.
//
// So the pair is copied where the view is, right after the prepare
// (prepared), and the build's two reads are pointed at the copy (read). The
// hooks are placed by the hook list (rain_height_range); their
// table is the game tables' rain_height_range.
#include <atomic>

#include "hle/guards/guards.h"
#include "bridge/gpuhost.h"

namespace vicious::hle::guards {
namespace {

constexpr std::string_view kTarget = "rainrange";

// The table's range offset in the phase object (0 until hooked).
std::atomic<size_t> range_at{0};
std::atomic<bool> hooked_once{false};
// The top and the bottom as the phase had them at its last prepare (the
// floats' bits), laid out as the phase has them: the title's two loads read
// them here.
std::atomic<uint32_t> range[2];

// Diagnostics: how often the copy differed from the phase's own range at the
// build's reads, which is how often the title would have read a range that
// was not its depth's.
namespace count {

// The phase object, from its prepare.
std::atomic<uintptr_t> phase{0};
// The build's reads (two a frame), and those at which the phase's own range
// was not the copy's.
std::atomic<uint64_t> reads{0}, moved{0};

void read(size_t at) {
    reads.fetch_add(1, std::memory_order_relaxed);
    const uintptr_t p = phase.load(std::memory_order_relaxed);
    if (p == 0) return;
    // Two floats of the phase object, which lives as long as the title's
    // render phases; the tick may be writing them, and either value is a
    // range it had.
    const volatile uint32_t* live = reinterpret_cast<const volatile uint32_t*>(p + at);
    const uint32_t l0 = live[0], l1 = live[1];
    const bool differs = l0 != range[0].load(std::memory_order_relaxed) || l1 != range[1].load(std::memory_order_relaxed);
    moved.fetch_add(differs ? 1 : 0, std::memory_order_relaxed);
}

// The report's line, once the build has run.
void report() {
    const uint64_t r = reads.exchange(0, std::memory_order_relaxed);
    const uint64_t m = moved.exchange(0, std::memory_order_relaxed);
    if (r == 0) return;
    log(Level::Debug, kTarget,
        "rain height range since the last report: read " + std::to_string(r) +
            " times by the height map's build from the copy taken at the phase's prepare, " + std::to_string(m) +
            " of them after the phase's own range had moved on");
}

}  // namespace count

bool diagnostics() { return vicious_hle_diagnostics() != 0; }

}  // namespace
}  // namespace vicious::hle::guards

using namespace vicious::hle::guards;

// The hooks are about to be placed for this build (the table's range
// offset). Called before them.
extern "C" void vicious_hle_rain_hooked(size_t at) {
    bool was = false;
    if (!hooked_once.compare_exchange_strong(was, true)) return;
    range_at.store(at, std::memory_order_relaxed);
    if (diagnostics()) vicious_gpu_hostdev_on_report(count::report);
}

// The phase's prepare has copied its view for the draws: the range that goes
// with that view is copied too. `phase` is the rain collision phase object,
// whose prepare just ran.
extern "C" void vicious_hle_rain_prepared(uintptr_t phase) {
    if (!hooked_once.load(std::memory_order_relaxed)) return;
    const size_t at = range_at.load(std::memory_order_relaxed);
    // Two floats of the phase object; read as bits.
    uint32_t pair[2];
    std::memcpy(pair, reinterpret_cast<const void*>(phase + at), sizeof pair);
    range[0].store(pair[0], std::memory_order_relaxed);
    range[1].store(pair[1], std::memory_order_relaxed);
    if (diagnostics()) count::phase.store(phase, std::memory_order_relaxed);
}

// What the build's two calls of the phase's getter get: an address whose
// range offset is the copy, so the load after each call reads the top or the
// bottom of the last prepare.
extern "C" uintptr_t vicious_hle_rain_read(void) {
    const size_t at = range_at.load(std::memory_order_relaxed);
    if (diagnostics()) count::read(at);
    return reinterpret_cast<uintptr_t>(&range[0]) - at;
}

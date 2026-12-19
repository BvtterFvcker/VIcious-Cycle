// The sizes of root views, as the engine has them, and the use of them.
//
// The title binds a root view by address alone, so a view is taken as all
// that is left of its buffer (the draw module's root views), and all of
// that is brought up to date for every draw. The engine knows the size: its
// setters store it beside the address before the bind. The front end
// replaces those setters and passes on what each stores (learned): the
// address as it will be bound, the size, and whether it is the compute
// setter or the graphics one.
//
// Carried, not looked up. What a setter stored is kept for the thread that
// ran it and for its kind (compute or graphics), and the next root shader
// resource view bind of that kind on that thread takes it if it binds that
// very address, in the same frame or the next (bound); it is then used up.
// The size travels with the bound root to every draw or dispatch that uses
// it. An address-to-size map, as this module first kept, gave sizes to
// binds the setters never saw: the structure builder's compute binds
// matched an address some other view of some other size once had. The
// binds are counted both ways in the report (diagnostics). What is left to
// chance: code of the title other than the engine's view setup binding, on
// the same thread, the same address between the setter and the engine's
// own bind; it would take the engine's size.
//
// What it is used for. A root shader resource view with a size is brought
// up to date for exactly that many bytes, copied whole from title memory
// with nothing asked of the guards or the write watch; the view itself
// still runs to the copy's end. Without a size the view is brought up to
// date as before, all that is left of its buffer, and counted as a
// fallback (diagnostics).
//
// What it assumes: a shader reads no further than the engine's size. A
// console root view has no bound, and the size is the engine's own
// bookkeeping. If a shader reads past it, the bytes there stay what they
// were at an earlier refresh. Cutting root views at 1 MiB once left mesh
// streams stale ("meshes without bodies, exploded triangles"); the sizes
// seen so far reach 0.58 MB.
#include "gpu/common.h"

#include <algorithm>
#include <map>
#include <mutex>
#include <optional>
#include <tuple>
#include <unordered_map>

namespace {

using namespace vicious::gpu;

std::atomic<bool> g_hooked{false};

struct Set {
    uint64_t address = 0, size = 0, frame = 0;
};
// What the setters of each kind (graphics, compute) last stored on this
// thread and no bind has taken yet; address 0 for none.
thread_local Set t_set[2];

uint64_t frame_now() {
    return std::atomic_ref<uint64_t>(vicious_gpu_frame_count).load(std::memory_order_relaxed);
}

#ifdef VICIOUS_DIAGNOSTICS
// Sizes by address, the last one stored for each: only to count the binds
// the old rule would have given a size and the carried one does not.
std::mutex g_sizes_lock;
std::unordered_map<uint64_t, uint64_t> g_sizes;
std::atomic<uint64_t> g_learned{0};
// Sizes stored by a setter and never taken by a bind (another stored over
// them first).
std::atomic<uint64_t> g_unconsumed{0};

struct Binds {
    uint64_t sized = 0, unknown = 0, null = 0;
    // Of `unknown`, those the old rule (any size ever stored for the
    // address) would have given a size.
    uint64_t by_address = 0;
};
// Views made ready for a draw or a dispatch.
struct Uses {
    uint64_t sized = 0;
    // Bytes of the sized ones by the engine's sizes, and as taken.
    uint64_t engine = 0, taken = 0, smallest = 0, largest = 0, unknown = 0, unknown_taken = 0;
};
struct Tally {
    // By (compute, unordered access, root parameter).
    std::map<std::tuple<bool, bool, uint32_t>, Binds> binds;
    // Shader resource views, then unordered access views.
    Uses uses[2];
    uint64_t past = 0;
    // The view reaching furthest past its buffer's end: address, size and
    // the bytes left there.
    std::optional<std::tuple<uint64_t, uint64_t, uint64_t>> worst;
    // Ranges brought up to date by size, their bytes, the bytes of them
    // left alone under shader writes, the time.
    uint64_t exact = 0, exact_bytes = 0, exact_busy = 0, exact_us = 0;
};
std::mutex g_tally_lock;
Tally g_tally;

std::optional<uint64_t> size_of_view(uint64_t address) {
    std::lock_guard hold(g_sizes_lock);
    auto it = g_sizes.find(address);
    if (it == g_sizes.end()) return std::nullopt;
    return it->second;
}

// A bind as bound answered it, counted.
void tally_bind(bool compute, bool uav, uint32_t slot, uint64_t address, std::optional<uint64_t> size) {
    bool by_address = address != 0 && !size && size_of_view(address).has_value();
    std::lock_guard hold(g_tally_lock);
    Binds& b = g_tally.binds[{compute, uav, slot}];
    if (address == 0) {
        b.null += 1;
    } else if (size) {
        b.sized += 1;
    } else {
        b.unknown += 1;
        b.by_address += by_address ? 1 : 0;
    }
}
#endif

}  // namespace

extern "C" {

// The setters are replaced: binds take the sizes they store from here on
// (and binds and uses are counted, diagnostics).
void vicious_gpu_rootsize_hooked(void) {
    g_hooked.store(true, std::memory_order_relaxed);
}

int32_t vicious_gpu_rootsize_is_hooked(void) {
    return g_hooked.load(std::memory_order_relaxed) ? 1 : 0;
}

// A setter of the compute kind (`compute`) or the graphics one stored
// `address` for a bind to come on this thread, with the view's `size`.
void vicious_gpu_rootsize_learned(int32_t compute, uint64_t address, uint64_t size) {
    if (address == 0) return;
    Set before = t_set[compute ? 1 : 0];
    t_set[compute ? 1 : 0] = Set{address, size, frame_now()};
#ifdef VICIOUS_DIAGNOSTICS
    g_learned.fetch_add(1, std::memory_order_relaxed);
    if (before.address != 0) g_unconsumed.fetch_add(1, std::memory_order_relaxed);
    std::lock_guard hold(g_sizes_lock);
    g_sizes[address] = size;
#else
    (void)before;
#endif
}

// The title bound a root shader resource view (or, with `uav`, an
// unordered access view) at `address` at root parameter `slot`, on this
// thread: the size the engine's setter of that kind stored on this thread
// for this address in this frame or the last, if one did and no bind took
// it yet (it is used up now); never for an unordered access view. Nothing
// without the hooks.
int32_t vicious_gpu_rootsize_bound(int32_t compute, int32_t uav, uint32_t slot, uint64_t address, uint64_t* size) {
    if (!g_hooked.load(std::memory_order_relaxed)) return 0;
    std::optional<uint64_t> found;
    if (!uav && address != 0) {
        Set& entry = t_set[compute ? 1 : 0];
        uint64_t now = frame_now();
        uint64_t age = now > entry.frame ? now - entry.frame : 0;
        if (entry.address == address && age <= 1) {
            uint64_t s = entry.size;
            entry = Set{};
            if (s > 0) found = s;
        }
    }
#ifdef VICIOUS_DIAGNOSTICS
    tally_bind(compute != 0, uav != 0, slot, address, found);
#else
    (void)slot;
#endif
    if (!found) return 0;
    *size = *found;
    return 1;
}

// A draw or a dispatch reads (or, with `uav`, writes) the root view at
// `address`, bound with the engine's `size` (0: none): `taken` bytes are
// brought up to date for it, of the `left` that our copy of its buffer
// holds from there on (diagnostics).
void vicious_gpu_rootsize_used(int32_t uav, uint64_t address, uint64_t size, uint64_t taken, uint64_t left) {
#ifdef VICIOUS_DIAGNOSTICS
    if (!g_hooked.load(std::memory_order_relaxed)) return;
    std::lock_guard hold(g_tally_lock);
    Uses& u = g_tally.uses[uav ? 1 : 0];
    if (size == 0) {
        u.unknown += 1;
        u.unknown_taken += taken;
        return;
    }
    if (u.sized == 0) u.smallest = size;
    u.sized += 1;
    u.engine += size;
    u.taken += taken;
    u.smallest = std::min(u.smallest, size);
    u.largest = std::max(u.largest, size);
    if (size > left) {
        g_tally.past += 1;
        if (!g_tally.worst || size - left > std::get<1>(*g_tally.worst) - std::get<2>(*g_tally.worst))
            g_tally.worst = std::make_tuple(address, size, left);
    }
#else
    (void)uav, (void)address, (void)size, (void)taken, (void)left;
#endif
}

// Diagnostics: a submission brought `ranges` ranges of a copy up to date by
// size, `bytes` of them copied and `busy` left alone under shader writes,
// in `us`.
void vicious_gpu_rootsize_taken_exact(size_t ranges, uint64_t bytes, uint64_t busy, uint64_t us) {
#ifdef VICIOUS_DIAGNOSTICS
    std::lock_guard hold(g_tally_lock);
    g_tally.exact += ranges;
    g_tally.exact_bytes += bytes;
    g_tally.exact_busy += busy;
    g_tally.exact_us += us;
#else
    (void)ranges, (void)bytes, (void)busy, (void)us;
#endif
}

// Logs what was counted since the last report, per frame, and starts over.
// Nothing without the hooks (diagnostics).
void vicious_gpu_rootsize_report(double frames) {
#ifdef VICIOUS_DIAGNOSTICS
    if (!g_hooked.load(std::memory_order_relaxed)) return;
    constexpr std::string_view T = "vicious_gpu::rootsize";
    size_t held;
    {
        std::lock_guard hold(g_sizes_lock);
        held = g_sizes.size();
    }
    Tally tally;
    {
        std::lock_guard hold(g_tally_lock);
        std::swap(tally, g_tally);
    }
    logf(Level::Debug, T,
         "  root view sizes: used, sized views by size; {:.0f} a frame stored by the engine's setters, {:.1f} a frame "
         "stored over before a bind took them; {} addresses seen",
         double(g_learned.exchange(0, std::memory_order_relaxed)) / frames,
         double(g_unconsumed.exchange(0, std::memory_order_relaxed)) / frames, held);
    for (const auto& [key, b] : tally.binds) {
        auto [compute, uav, slot] = key;
        logf(Level::Debug, T,
             "  root view binds, {} {} slot {}: {:.1f} a frame with a size carried from the setter on the bind's "
             "thread, {:.1f} without ({:.1f} of them with a size by address alone), {:.1f} null",
             compute ? "compute" : "graphics", uav ? "UAV" : "SRV", slot, double(b.sized) / frames,
             double(b.unknown) / frames, double(b.by_address) / frames, double(b.null) / frames);
    }
    auto mb = [&](uint64_t bytes) { return double(bytes) / 1e6 / frames; };
    const char* kinds[2] = {"SRV", "UAV"};
    for (int i = 0; i < 2; i++) {
        const Uses& u = tally.uses[i];
        logf(Level::Debug, T,
             "  root view uses, {}: {:.1f} a frame with a size, {:.3f} MB a frame by the engine's sizes ({}..={} "
             "bytes) and {:.3f} MB as taken; {:.1f} without (fallbacks: all that is left of the buffer), {:.3f} MB as "
             "taken",
             kinds[i], double(u.sized) / frames, mb(u.engine), u.smallest, u.largest, mb(u.taken),
             double(u.unknown) / frames, mb(u.unknown_taken));
    }
    logf(Level::Debug, T,
         "  root view sizes used: per frame {:.1f} ranges brought up to date by size after joining, {:.3f} MB copied "
         "whole from title memory in {:.2f} ms, {:.3f} MB left alone under shader writes",
         double(tally.exact) / frames, mb(tally.exact_bytes), double(tally.exact_us) / 1e3 / frames,
         mb(tally.exact_busy));
    if (tally.worst) {
        auto [address, size, left] = *tally.worst;
        logf(Level::Debug, T,
             "  root view sizes past the end of our copy of the buffer: {} uses; the furthest {:#x} bytes at {:#x}, "
             "where {:#x} are left",
             tally.past, size, address, left);
    } else {
        log(Level::Debug, T, "  root view sizes past the end of our copy of the buffer: none");
    }
#else
    (void)frames;
#endif
}

}  // extern "C"

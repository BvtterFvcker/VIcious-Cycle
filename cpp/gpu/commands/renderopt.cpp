// Render-side lock relief. Every switch is off when unset, and then each
// hook is one cached load and the plain path runs.
//
// - VICIOUS_VIEW_STRIPES=1|verify: the view table's record keys (the host
//   view heap's `made`) as atomics behind 64 cache-line-apart locks chosen
//   by slot index, instead of one lock over the whole vector. Every path
//   that took the one lock takes the stripe of the one slot it reads or
//   writes; no path takes two stripes of one heap. `verify`: the old vector
//   kept beside, written with every key under its own lock; 1 in 1,024
//   stripe releases compares the slot's key with it, and at most once a
//   second the whole table is compared with every stripe held (taken in
//   ascending order, from a thread holding none). Must be zero: keys that
//   differed, a second stripe of one heap taken by a thread that held one,
//   a key read or written under another slot's stripe.
// - VICIOUS_OPT_VIEW_MIRROR=1|verify (separate): a RAM copy of the stride
//   table, so an unchanged stride is not written again into the card-mapped
//   table, and a bitmap of the title slots that hold buffer views, so a
//   making of a non-buffer view into a slot that held none skips the buffer
//   set's lock. `verify`: 1 in 1,024 skips checked (the card-mapped dword
//   read back; the buffer set looked at under its lock); must be zero:
//   strides that differed, bits that differed.
// - VICIOUS_OPT_RELEASE_HELD=1|verify: (a) the queue's release of held
//   resources from a title queue call, the helper or the value watcher
//   returns at once when another pass holds the release lock and leaves a
//   flag; the holder runs one more pass (not forced) when it finds the flag
//   after letting the lock go. Fence signals and the present still wait for
//   the lock. (b) Host resources retired are let go by a reaper thread, in
//   slices of at most SLICE, instead of on the thread that buries them:
//   only once their submission has finished, as before. The backlog is
//   bounded (MOST_OBJECTS objects, MOST_BYTES bytes named by last
//   references): a hand-over that would pass the bound is dropped where it
//   is. Must be zero (verify and live): resources handed over before their
//   submission finished, a backlog past its bound.
//
// The view table's two switches are kept by the C++ view heap
// (descriptor\host.cpp), which reads their modes and adds its counts here.
#include <windows.h>
#include <d3d12.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include "bridge/gpu.h"
#include "bridge/gpudescriptor.h"
#include "bridge/gpumem.h"
#include "bridge/gpurender.h"
#include "gpu/commands/hoststall.h"
#include "gpu/common.h"

namespace vicious::gpu::commands {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::renderopt";
constexpr auto RELAXED = std::memory_order_relaxed;

// The reaper's backlog bound: objects (about six frames of the measured
// 2,634 drops a frame) and bytes named by last references (an estimate).
constexpr size_t MOST_OBJECTS = 16384;
constexpr uint64_t MOST_BYTES = 64ull << 20;
// Objects the reaper lets go between looks at its backlog.
constexpr size_t SLICE = 256;

// Counts, zeroed at each line (their numbers are the C exports' and the
// view heap's).
enum C : size_t {
    // -- stripes
    // Must be zero: keys that differed from the old vector kept beside.
    MADE_DIFFERS,
    // Keys compared (sampled and whole-table).
    MADE_COMPARED,
    // Whole-table compares, and their time in ns.
    SWEEPS,
    SWEEP_NS,
    // Must be zero: a stripe of a heap taken by a thread holding one of it.
    TWO_STRIPES,
    // Must be zero: a key read or written under another slot's stripe.
    WRONG_STRIPE,
    // -- mirror
    STRIDE_WRITES,
    STRIDE_SKIPPED,
    BUFFER_LOCK_SKIPPED,
    // Must be zero.
    STRIDE_DIFFERS,
    BUFFER_BIT_DIFFERS,
    MIRROR_CHECKED,
    // -- release
    // Speculative passes that found the lock held and left it to the holder.
    LEFT,
    // Extra passes a holder ran for a flag it found.
    RERUNS,
    // Flags found with the lock taken by another (that one reruns).
    HANDED_ON,
    // Resources handed to the reaper; of them at once (no submission ran).
    QUEUED,
    QUEUED_AT_ONCE,
    // Resources dropped where they were because the backlog was full.
    INLINE_OVER_BOUND,
    // Resources the reaper let go; its slices; their ns.
    REAPED,
    SLICES,
    SLICE_NS,
    // Must be zero.
    REAPED_UNFINISHED,
    BACKLOG_OVER_BOUND,
    N
};
std::atomic<uint64_t> COUNTS[N];
std::atomic<uint64_t> LONGEST_SLICE_NS{0};

void add(C c, uint64_t n) { COUNTS[c].fetch_add(n, RELAXED); }

void raise_to(std::atomic<uint64_t>& a, uint64_t v) {
    uint64_t now = a.load(RELAXED);
    while (v > now && !a.compare_exchange_weak(now, v, RELAXED, RELAXED)) {
    }
}

std::string_view trimmed(std::string_view s) {
    const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v'; };
    while (!s.empty() && space(s.front())) s.remove_prefix(1);
    while (!s.empty() && space(s.back())) s.remove_suffix(1);
    return s;
}

void at_exit();

// 0 off, 1 on, 2 verify (read once).
uint8_t mode(const char* var, const char* what, bool on_when_unset = false) {
    const std::string raw = env(var);
    const std::string_view v = trimmed(raw);
    uint8_t m = 0;
    if (v.empty() && on_when_unset) {
        m = 1;
    } else if (v.empty() || v == "0" || v == "off") {
        m = 0;
    } else if (v == "1" || v == "on" || v == "live") {
        m = 1;
    } else if (v == "verify") {
        m = 2;
    } else {
        logf(Level::Warn, TARGET, "{}: 1 or verify; anything else is off value={}", var, v);
    }
    if (m != 0) {
        logf(Level::Info, TARGET, "{} ({}={}); a line every 5 s and at exit", what, var, m == 2 ? "verify" : "1");
        static std::atomic<bool> once{false};
        if (!once.exchange(true, RELAXED)) vicious_gpu_on_exit([] { at_exit(); });
    }
    return m;
}

uint8_t view_stripes() {
    // On unless 0: a burst of views is made on several threads at once
    // (the heap pass helpers).
    static const uint8_t M = mode("VICIOUS_VIEW_STRIPES", "view table: striped locks", true);
    return M;
}

uint8_t view_mirror() {
    static const uint8_t M = mode("VICIOUS_OPT_VIEW_MIRROR", "view table: stride copy and buffer-slot bitmap");
    return M;
}

uint8_t release_held() {
    static const uint8_t M =
        mode("VICIOUS_OPT_RELEASE_HELD", "release lock: passes that do not wait, retired resources reaped");
    return M;
}

// ---- release: the reaper ----

// A host resource to let go (its reference, held here), and the bytes its
// release frees if it is the last reference. D3D12 objects are
// free-threaded: their last release may run on any thread.
struct Reaped {
    ID3D12Resource* resource;
    uint64_t bytes;
};

std::mutex BACKLOG_LOCK;
std::condition_variable WAKE;
std::vector<Reaped> BACKLOG;
uint64_t BACKLOG_BYTES = 0;
std::atomic<uint64_t> PEAK_OBJECTS{0};
std::atomic<uint64_t> PEAK_BYTES{0};

// The references `r` has (a reference taken and given back: the count is
// as it was, and the release returns it).
ULONG references(ID3D12Resource* r) {
    r->AddRef();
    return r->Release();
}

// Bytes the release of `r` frees if it is the last reference (an estimate
// for textures: 4 bytes a texel, a third more with levels).
uint64_t last_bytes(ID3D12Resource* r) {
    if (references(r) != 1) return 0;
    const D3D12_RESOURCE_DESC d = r->GetDesc();
    if (d.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER) return d.Width;
    const uint64_t texels = d.Width * uint64_t(d.Height) * uint64_t(d.DepthOrArraySize);
    return texels * 4 * (d.MipLevels > 1 ? 4 : 3) / 3;
}

void maybe_line();

void reaper() {
    // Below the title's threads and ours that it waits for.
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    SetThreadDescription(GetCurrentThread(), L"vicious-reaper");
    for (;;) {
        std::vector<Reaped> slice;
        {
            std::unique_lock g(BACKLOG_LOCK);
            WAKE.wait(g, [] { return !BACKLOG.empty(); });
            const size_t at = BACKLOG.size() > SLICE ? BACKLOG.size() - SLICE : 0;
            slice.assign(BACKLOG.begin() + ptrdiff_t(at), BACKLOG.end());
            BACKLOG.erase(BACKLOG.begin() + ptrdiff_t(at), BACKLOG.end());
            uint64_t bytes = 0;
            for (const Reaped& r : slice) bytes += r.bytes;
            BACKLOG_BYTES -= std::min(BACKLOG_BYTES, bytes);
        }
        const uint64_t n = slice.size();
        const auto began = std::chrono::steady_clock::now();
        if (hoststall_on()) {
            // VICIOUS_HOST_STALL: each release of the slice timed.
            hoststall_set_role(C_REAPER);
            hoststall_reaper_slice();
            for (const Reaped& r : slice) {
                HostStallTimed timed = hoststall_begin(Kind::ReaperRelease, r.bytes);
                r.resource->Release();
            }
        } else {
            for (const Reaped& r : slice) r.resource->Release();
        }
        const uint64_t ns = uint64_t(
            std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - began).count());
        add(REAPED, n);
        add(SLICES, 1);
        add(SLICE_NS, ns);
        raise_to(LONGEST_SLICE_NS, ns);
        maybe_line();
        std::this_thread::yield();
    }
}

bool reaper_started() {
    static const bool STARTED = [] {
        try {
            std::thread(reaper).detach();
            return true;
        } catch (const std::system_error& e) {
            logf(Level::Warn, TARGET,
                 "VICIOUS_OPT_RELEASE_HELD: no reaper thread; retired resources go as before error={}", e.what());
            return false;
        }
    }();
    return STARTED;
}

// ---- the line ----

uint64_t elapsed_ms() {
    static const auto AT = std::chrono::steady_clock::now();
    return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - AT).count());
}

std::atomic<uint64_t> LINE_MS{0};
std::atomic<uint64_t> LINE_FRAME{0};

bool any() { return view_stripes() != 0 || view_mirror() != 0 || release_held() != 0; }

void line(const char* when) {
    const uint64_t frame = std::atomic_ref<uint64_t>(vicious_gpu_frame_count).load(RELAXED);
    const uint64_t before = LINE_FRAME.exchange(frame, RELAXED);
    const double frames = double(std::max<uint64_t>(frame > before ? frame - before : 0, 1));
    uint64_t c[N];
    for (size_t i = 0; i < N; ++i) c[i] = COUNTS[i].exchange(0, RELAXED);
    const auto per = [&](C x) { return double(c[x]) / frames; };
    const uint64_t longest = LONGEST_SLICE_NS.exchange(0, RELAXED);
    size_t now_n = 0;
    uint64_t now_b = 0;
    {
        std::lock_guard g(BACKLOG_LOCK);
        now_n = BACKLOG.size();
        now_b = BACKLOG_BYTES;
    }
    const uint64_t must = c[MADE_DIFFERS] + c[TWO_STRIPES] + c[WRONG_STRIPE] + c[STRIDE_DIFFERS] +
                          c[BUFFER_BIT_DIFFERS] + c[REAPED_UNFINISHED] + c[BACKLOG_OVER_BOUND];
    logf(Level::Info, TARGET,
         "render opt per frame, {} ({:.0f} frames): STRIPES {} keys compared, differed {} (must be 0), second stripe "
         "taken {} (must be 0), wrong stripe {} (must be 0), {} whole-table compares {:.3f} ms; MIRROR stride writes "
         "{:.1f}, unchanged skipped {:.1f}, buffer-set locks skipped {:.1f}, checked {}, strides differed {} (must be "
         "0), bits differed {} (must be 0); RELEASE passes left to the holder {:.2f}, reruns {:.2f}, flags handed on "
         "{:.2f}; reaper queued {:.1f} ({:.1f} at once), dropped inline over the bound {:.1f}, reaped {:.1f} in {:.2f} "
         "slices ({:.3f} ms, longest slice {:.3f} ms), backlog now {} objects {:.1f} MB, peak {} objects {:.1f} MB "
         "(bounds {} / {} MB); handed over unfinished {} (must be 0), backlog over bound {} (must be 0); must-be-zero "
         "total {}",
         when, frames, c[MADE_COMPARED], c[MADE_DIFFERS], c[TWO_STRIPES], c[WRONG_STRIPE], c[SWEEPS],
         double(c[SWEEP_NS]) / 1e6, per(STRIDE_WRITES), per(STRIDE_SKIPPED), per(BUFFER_LOCK_SKIPPED),
         c[MIRROR_CHECKED], c[STRIDE_DIFFERS], c[BUFFER_BIT_DIFFERS], per(LEFT), per(RERUNS), per(HANDED_ON),
         per(QUEUED), per(QUEUED_AT_ONCE), per(INLINE_OVER_BOUND), per(REAPED), per(SLICES),
         double(c[SLICE_NS]) / 1e6 / frames, double(longest) / 1e6, now_n, double(now_b) / 1048576.0,
         PEAK_OBJECTS.load(RELAXED), double(PEAK_BYTES.load(RELAXED)) / 1048576.0, MOST_OBJECTS, MOST_BYTES >> 20,
         c[REAPED_UNFINISHED], c[BACKLOG_OVER_BOUND], must);
}

// A line if 5 s have passed (any hook may call it).
void maybe_line() {
    const uint64_t now = elapsed_ms();
    uint64_t last = LINE_MS.load(RELAXED);
    if (now - std::min(now, last) >= 5000 && LINE_MS.compare_exchange_strong(last, now, RELAXED, RELAXED))
        line("the last 5 s");
}

void at_exit() {
    line("at exit, since the last line");
    logf(Level::Info, TARGET,
         "render opt: at exit: reaper backlog peak {} objects, {:.1f} MB named by last references (bounds {} and {} "
         "MB)",
         PEAK_OBJECTS.load(RELAXED), double(PEAK_BYTES.load(RELAXED)) / 1048576.0, MOST_OBJECTS, MOST_BYTES >> 20);
}

}  // namespace

}  // namespace vicious::gpu::commands

using namespace vicious::gpu::commands;
using vicious::gpu::Level;
using vicious::gpu::logf;

extern "C" {

// ---- the names the view heap calls (gpudescriptor.h) ----

// A switch's mode (0 VICIOUS_VIEW_STRIPES, 1 VICIOUS_OPT_VIEW_MIRROR, 2
// VICIOUS_OPT_RELEASE_HELD; 0 off, 1 on, 2 verify).
uint32_t vicious_gpu_renderopt_mode(uint32_t which) {
    switch (which) {
    case 0: return view_stripes();
    case 1: return view_mirror();
    case 2: return release_held();
    default: return 0;
    }
}

// A count added to, by its number.
void vicious_gpu_renderopt_add(uint32_t count, uint64_t n) {
    if (count < N) COUNTS[count].fetch_add(n, RELAXED);
}

// ---- the C exports (renderopt) ----

int32_t vicious_gpu_renderopt_any(void) { return any() ? 1 : 0; }

void vicious_gpu_renderopt_maybe_line(void) { maybe_line(); }

// Hands `n` host resources (a reference each, `resources`) whose
// submissions, the highest `waited`, have finished, to the reaper. 1: the
// reaper took them and their references; 0: refused (the bound, no
// reaper, or not yet finished), the caller keeps them and drops them where
// they are. `at_once`: retired with nothing running.
int32_t vicious_gpu_renderopt_reap(void* const* resources, size_t n, uint64_t waited, int32_t at_once) {
    if (n == 0 || !reaper_started()) return 0;
    // The fence rule: nothing goes before the card has finished with it.
    if (waited > vicious_gpu_finished()) {
        add(REAPED_UNFINISHED, n);
        logf(Level::Error, TARGET,
             "VICIOUS_OPT_RELEASE_HELD: resources handed over before their submission finished (must be zero); "
             "dropped where they are, as without the switch waited={}",
             waited);
        return 0;
    }
    std::vector<Reaped> items;
    items.reserve(n);
    uint64_t bytes = 0;
    for (size_t i = 0; i < n; ++i) {
        ID3D12Resource* r = static_cast<ID3D12Resource*>(resources[i]);
        const uint64_t b = last_bytes(r);
        items.push_back({r, b});
        bytes += b;
    }
    size_t now_n = 0;
    uint64_t now_b = 0;
    {
        std::lock_guard g(BACKLOG_LOCK);
        if (BACKLOG.size() + n > MOST_OBJECTS || BACKLOG_BYTES + bytes > MOST_BYTES) {
            add(INLINE_OVER_BOUND, n);
            return 0;
        }
        BACKLOG.insert(BACKLOG.end(), items.begin(), items.end());
        BACKLOG_BYTES += bytes;
        now_n = BACKLOG.size();
        now_b = BACKLOG_BYTES;
    }
    WAKE.notify_one();
    raise_to(PEAK_OBJECTS, now_n);
    raise_to(PEAK_BYTES, now_b);
    if (now_n > MOST_OBJECTS || now_b > MOST_BYTES) add(BACKLOG_OVER_BOUND, 1);
    add(QUEUED, n);
    if (at_once) add(QUEUED_AT_ONCE, n);
    return 1;
}

}  // extern "C"

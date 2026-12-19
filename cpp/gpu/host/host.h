// The host GPU: one D3D12 device, two queues (the title's
// graphics queue and the layer's own work on one, the title's compute queues
// on the other), and a window to present on. Submissions are sent ahead and
// land on a thread of their own (late); in the timing run every submission
// is waited for, so CPU and GPU never overlap there.
//
// This header is what the host's files share: the host and its lists, the
// line of submissions sent ahead, the copies done on the card, the counts of
// the frame lines, and the helpers the files use. hostbase.cpp,
// hostpass.cpp, hostline.cpp and hostland.cpp hold what comes before the
// host's methods; the methods are declared here and defined with the rest.
#pragma once

#include <windows.h>

#include <d3d12.h>
#include <dxgi1_4.h>

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <format>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <source_location>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

#include "bridge/gpu.h"
#include "bridge/gpucommands.h"
#include "bridge/gpudescriptor.h"
#include "bridge/gpuhost.h"
#include "bridge/gpupresent.h"
#include "bridge/gpulist.h"
#include "bridge/gpumem.h"
#include "bridge/gpumirror.h"
#include "bridge/gpupipeline.h"
#include "bridge/gpurt.h"
#include "bridge/gpustall.h"
#include "bridge/gputitlelist.h"
#include "bridge/gpuviews.h"
#include "bridge/translator.h"
#include "gpu/commands/barriers.h"
#include "gpu/commands/commands.h"
#include "gpu/commands/hoststall.h"
#include "gpu/common.h"
#include "gpu/descriptor/stage.h"
#include "gpu/host/sidecar.h"
#include "gpu/list/list.h"
#include "gpu/memory/shared.h"
#include "gpu/mirror/shadow.h"
#include "gpu/queue/queue.h"
#include "gpu/resource/resource.h"
#include "gpu/resource/views.h"

namespace vicious::gpu::resource {
struct TexDrained;
}

namespace vicious::gpu::draw {
// VICIOUS_HEAP_PASS_THREAD: waits for the heap buffer views pass of `list`
// (null: any) if it runs now (drawbind.cpp).
void heap_pass_join(const void* list);
}

namespace vicious::gpu::host {

inline constexpr std::string_view TARGET = "vicious_gpu::host";

using memory::Pool;
using mirror::Ask;
using mirror::Range;
using mirror::ShadowRef;
using mirror::Who;
using mirror::atomic_raise;
using resource::Com;

class Host;
class HostList;
// The Batch piece's (its refreshes spread over threads, its card copies).
class Batch;

// ---- holders ----

// A value and the lock it is taken under: taken through a const owner too.
template <typename T>
class Locked {
public:
    class Guard {
    public:
        Guard(std::unique_lock<std::mutex> lock, T* value) : lock_(std::move(lock)), value_(value) {}
        T& operator*() const { return *value_; }
        T* operator->() const { return value_; }
        // The lock, for a condition variable's wait.
        std::unique_lock<std::mutex>& unique() { return lock_; }
        void unlock() { lock_.unlock(); }

    private:
        std::unique_lock<std::mutex> lock_;
        T* value_;
    };

    Locked() = default;
    explicit Locked(T value) : value_(std::move(value)) {}
    Locked(const Locked&) = delete;
    Locked& operator=(const Locked&) = delete;

    Guard lock() const { return Guard(std::unique_lock<std::mutex>(mutex_), &value_); }
    // None if another thread holds it.
    std::optional<Guard> try_lock() const {
        std::unique_lock<std::mutex> lock(mutex_, std::try_to_lock);
        if (!lock.owns_lock()) return std::nullopt;
        return Guard(std::move(lock), &value_);
    }

private:
    mutable std::mutex mutex_;
    mutable T value_{};
};

// A value set once, the first time it is asked for.
template <typename T>
class Once {
public:
    Once() = default;
    Once(const Once&) = delete;
    Once& operator=(const Once&) = delete;

    template <typename F>
    const T& get_or_init(F&& make) const {
        std::call_once(flag_, [&] {
            value_.emplace(make());
            set_.store(true, std::memory_order_release);
        });
        return *value_;
    }
    // The value if it was set.
    const T* get() const { return set_.load(std::memory_order_acquire) ? &*value_ : nullptr; }

private:
    mutable std::once_flag flag_;
    mutable std::optional<T> value_;
    mutable std::atomic<bool> set_{false};
};

// The frame now (the frame counter).
inline uint64_t frame_now() { return mirror::frame_current(); }

// ---- texts as the log lines show them ----

// A list of numbers as the lines show one: `[1, 2]`.
template <typename T>
std::string debug_list(const std::vector<T>& items) {
    std::string out = "[";
    for (size_t i = 0; i < items.size(); i++) {
        if (i) out += ", ";
        out += std::format("{}", items[i]);
    }
    return out + "]";
}

// A list of texts as the lines show one: `["a", "b"]`.
inline std::string debug_str_list(const std::vector<std::string>& items) {
    std::string out = "[";
    for (size_t i = 0; i < items.size(); i++) {
        if (i) out += ", ";
        out += debug_str(items[i]);
    }
    return out + "]";
}

// A text that may be missing, as the lines show it: `Some("a")` or `None`.
inline std::string debug_opt_str(const std::optional<std::string>& text) {
    return text ? std::format("Some({})", debug_str(*text)) : std::string("None");
}

// A range as the lines show one: `(start, end)` in hex.
inline std::string hex_range(const Range& range) { return std::format("({:x}, {:x})", range.first, range.second); }

// ---- maps keyed by addresses ----

// The hash of FastMap and FastSet: each word of the key mixed in turn
// (keys are addresses and small tuples of them).
struct KeyHash {
    static uint64_t mix(uint64_t s, uint64_t x) {
        const uint64_t h = (s ^ x ^ (x >> 32)) * 0x9E3779B97F4A7C15ull;
        return h ^ (h >> 29);
    }
    template <typename T>
    static uint64_t feed(uint64_t s, const T& v) {
        if constexpr (std::is_integral_v<T> || std::is_enum_v<T>) {
            return mix(s, uint64_t(v));
        } else if constexpr (std::is_pointer_v<T>) {
            return mix(s, uint64_t(reinterpret_cast<uintptr_t>(v)));
        } else {
            return std::apply(
                [&](const auto&... e) {
                    uint64_t t = s;
                    ((t = feed(t, e)), ...);
                    return t;
                },
                v);
        }
    }
    template <typename T>
    size_t operator()(const T& v) const {
        return size_t(feed(0, v));
    }
};
using PairHash = KeyHash;

template <typename K, typename V>
using FastMap = std::unordered_map<K, V, KeyHash>;
template <typename K>
using FastSet = std::unordered_set<K, KeyHash>;

// What a collection keeps of its memory when it is emptied for reuse: up to
// this much, else it gives it back. VICIOUS_LIST_KEEP_KB KiB (64 by default;
// 256 as before): some 50 containers a list and many host lists alive put a
// large bound at gigabytes held for the run.
size_t keep_bytes();

template <typename T, typename A>
void reuse(std::vector<T, A>& v) {
    if (v.capacity() * sizeof(T) > keep_bytes()) {
        v = std::vector<T, A>();
    } else {
        v.clear();
    }
}
template <typename K, typename V, typename H, typename E, typename A>
void reuse(std::unordered_map<K, V, H, E, A>& m) {
    if (m.bucket_count() * sizeof(std::pair<K, V>) > keep_bytes()) {
        m = std::unordered_map<K, V, H, E, A>();
    } else {
        m.clear();
    }
}
template <typename K, typename H, typename E, typename A>
void reuse(std::unordered_set<K, H, E, A>& s) {
    if (s.bucket_count() * sizeof(K) > keep_bytes()) {
        s = std::unordered_set<K, H, E, A>();
    } else {
        s.clear();
    }
}

// ---- errors ----

// A host call that failed: its HRESULT and what failed, if more than the
// code says.
struct HostError {
    HRESULT code = E_FAIL;
    std::string message;

    // As the lines show it: its message and code.
    std::string text() const;
};

// A value, or the host call that failed.
template <typename T>
using Result = std::variant<T, HostError>;

// What the runtime does when the host GPU fails for good: report it like a
// crash and end the run (the text, its bytes).
using FailureReport = void (*)(const char*, size_t);

// ---- allocators (cpp\gpu\memory\allocators.cpp) ----

inline constexpr size_t ALLOCATORS_DIRECT = 0;
inline constexpr size_t ALLOCATORS_COPY = 1;
inline constexpr size_t ALLOCATORS_COMPUTE = 2;

// A list's lease of an allocator, given back when it goes.
class Lease {
public:
    Lease() = default;
    explicit Lease(void* at) : at_(at) {}
    Lease(Lease&& o) noexcept : at_(std::exchange(o.at_, nullptr)) {}
    Lease& operator=(Lease&& o) noexcept {
        if (this != &o) {
            drop();
            at_ = std::exchange(o.at_, nullptr);
        }
        return *this;
    }
    Lease(const Lease&) = delete;
    Lease& operator=(const Lease&) = delete;
    ~Lease() { drop(); }

    explicit operator bool() const { return at_ != nullptr; }
    // The list on it was closed.
    void closed() const {
        if (at_) vicious_gpu_allocators_lease_closed(at_);
    }

private:
    void drop() {
        if (at_) vicious_gpu_allocators_lease_drop(std::exchange(at_, nullptr));
    }
    void* at_ = nullptr;
};

// `list` opened on an allocator of `kind`.
inline HRESULT allocators_open(size_t kind, ID3D12GraphicsCommandList* list, Lease& out) {
    void* at = nullptr;
    const HRESULT hr = vicious_gpu_allocators_open(kind, list, &at);
    if (SUCCEEDED(hr)) out = Lease(at);
    return hr;
}

// A new list, open on an allocator of `kind`.
inline HRESULT allocators_create(size_t kind, ID3D12Device* device, Lease& lease,
                                 Com<ID3D12GraphicsCommandList>& list) {
    void* at = nullptr;
    void* made = nullptr;
    const HRESULT hr = vicious_gpu_allocators_create(kind, device, &at, &made);
    if (SUCCEEDED(hr)) {
        lease = Lease(at);
        list = Com<ID3D12GraphicsCommandList>(static_cast<ID3D12GraphicsCommandList*>(made));
    }
    return hr;
}

// A new list of `kind`, closed and on no allocator.
inline HRESULT allocators_closed_list(size_t kind, ID3D12Device* device, Com<ID3D12GraphicsCommandList>& list) {
    void* made = nullptr;
    const HRESULT hr = vicious_gpu_allocators_closed_list(kind, device, &made);
    if (SUCCEEDED(hr)) list = Com<ID3D12GraphicsCommandList>(static_cast<ID3D12GraphicsCommandList*>(made));
    return hr;
}

// ---- the host queues (cpp\gpu\queues.cpp) ----

namespace queues {
inline constexpr size_t GRAPHICS = 0;
inline constexpr size_t COMPUTE = 1;

// Counted places (queues.cpp's).
inline constexpr size_t WRONG_TYPE = 8, ILLEGAL_LAYOUT = 9, DRAW_ON_COMPUTE = 10, EARLY_USE = 11, WIDENED = 12;
// Why a host queue waited for the other.
inline constexpr size_t WHY_TITLE = 0, WHY_SHARED = 1, WHY_SEND = 2, WHY_UNTOLD = 3, WHY_SETUP = 4, WHY_FETCH = 5;
// What the layer sent on its own.
inline constexpr size_t SEND_READBACK = 0, SEND_EVENT_TEXTURES = 1, SEND_MIP_HANDLES = 2, SEND_OBJECT_TEXTURES = 3,
                        SEND_COPIES = 4, SEND_TILES = 5;
// The bottom-of-pipe writes.
inline constexpr size_t WRITE_VALUE32 = 0, WRITE_VALUE64 = 1, WRITE_GPU_CLOCK = 2, WRITE_SYSTEM_CLOCK = 3,
                        WRITE_WAITED = 4, WRITE_ENDED = 5, WRITE_JOINED = 6, WRITE_NO_LIST = 7;

// The other host queue.
constexpr size_t other(size_t queue) { return 1 - queue; }
// A host queue's name.
inline const char* name(size_t queue) { return queue == COMPUTE ? "compute" : "graphics"; }
// Whether the title's compute queues run on a host compute queue
// (VICIOUS_COMPUTE_QUEUE=compute).
inline bool compute_queue() { return vicious_gpu_queues_compute_queue() != 0; }
// The list type of the title's compute lists on the host.
inline D3D12_COMMAND_LIST_TYPE compute_type() {
    return compute_queue() ? D3D12_COMMAND_LIST_TYPE_COMPUTE : D3D12_COMMAND_LIST_TYPE_DIRECT;
}
}  // namespace queues

// ---- the submit path's profiler zones (submitzones.cpp; profiling builds) ----

enum class ZonePlace : uint32_t {
    Lock = 0,
    Plan,
    Blocked,
    Sweep,
    Begin,
    AskOnce,
    Steps,
    Preludes,
    Flush,
    Snapshots,
    PiecesSend,
    TextureSend,
    SmallSend,
    CardBefore,
    Execute,
    After,
    Sync,
    Queue,
    Join,
    Most,
    Land,
    Release,
    Present,
    Signal,
    Wait,
    FrameWait,
};

enum class ZoneKind : uint32_t { Landings = 0, Lock = 1, Host = 2 };

// Parts of a place that the submit times' line splits off, numbered past
// ZonePlace's own. They have no zone of their own (the zones'
// table, VICIOUS_GPU_ZONE_PLACES, keeps its count):
// a profile shows their time in the place they split.
enum class ClockPart : uint32_t {
    // Of "textures sent": the lists' buffer objects used under an open write
    // lock, and the lists' uses of textures against the title's barriers.
    BufObjects = uint32_t(ZonePlace::FrameWait) + 1,
    // The buffer objects' check, when the submission sweeps it itself.
    Check,
};

// A place's zone and the stage it interrupts, while it lives; with the
// submit times (VICIOUS_SUBMIT_TIMES), its time.
class ZoneOpened {
public:
    explicit ZoneOpened(ZonePlace place) { vicious_gpu_zones_enter(uint32_t(place), &opened_); }
    // Host::submit while it lives: its first stage is the lock.
    struct Submission {};
    explicit ZoneOpened(Submission) { vicious_gpu_zones_submission(&opened_); }
    ZoneOpened(const ZoneOpened&) = delete;
    ZoneOpened& operator=(const ZoneOpened&) = delete;
    ~ZoneOpened() { vicious_gpu_zones_leave(&opened_); }

private:
    vicious_gpu_zones_opened opened_{};
};

// The next stage of a submission (or the next part of a place).
inline void zone_to(ZonePlace place) { vicious_gpu_zones_to(uint32_t(place)); }

// The next part of a place, for the submit times only (ClockPart).
inline void clock_to(ClockPart part) { vicious_gpu_place_to(uint32_t(part)); }

// A wait or host call's zone, while it lives.
class ZoneWithin {
public:
    explicit ZoneWithin(ZoneKind kind) {
#ifdef VICIOUS_TRACY
        zone_ = vicious_gpu_zones_within(uint32_t(kind));
        on_ = true;
#else
        (void)kind;
#endif
    }
    ZoneWithin(const ZoneWithin&) = delete;
    ZoneWithin& operator=(const ZoneWithin&) = delete;
    ~ZoneWithin() {
        if (on_) vicious_gpu_zones_within_end(&zone_);
    }

private:
    vicious_gpu_zone zone_{};
    bool on_ = false;
};

// ---- small helpers of the other modules ----

// Resource states without the console's own bits (compression hints from
// bit 25 up), which the host rejects.
constexpr uint32_t pc_state(uint32_t state) { return state & 0x01ffffffu; }

// A console state as a host texture state: PC bits only, and none of the
// buffer-only ones the console allows on textures (vertex, constant and
// index buffer, stream out, indirect arguments, as in "generic read").
constexpr uint32_t texture_state(uint32_t state) {
    constexpr uint32_t BUFFER_ONLY = 0x1 | 0x2 | 0x100 | 0x200;
    return pc_state(state) & ~BUFFER_ONLY;
}

// Counts a host object made here, by the caller's place (made.cpp).
inline void made_at(std::string_view what, uint64_t bytes, std::source_location at = std::source_location::current()) {
    const std::string_view file = at.file_name();
    vicious_gpu_made_at(what.data(), what.size(), file.data(), file.size(), at.line(), bytes);
}

// The descriptor at `at` was written by `by`: a view of `object`, or one of
// no host object (diagnostics: shows).
inline void shows_wrote(size_t at, ID3D12Resource* object, std::string_view by) {
#ifdef VICIOUS_DIAGNOSTICS
    vicious_gpu_shows_wrote(at, object, reinterpret_cast<const uint8_t*>(by.data()), by.size());
#else
    (void)at;
    (void)object;
    (void)by;
#endif
}

// A barrier range that names the whole texture.
inline const commands::Sub& barriers_whole() { return commands::WHOLE; }

// A transition barrier of `resource` (borrowed) from `before` to `after`.
D3D12_RESOURCE_BARRIER transition(ID3D12Resource* resource, D3D12_RESOURCE_STATES before,
                                  D3D12_RESOURCE_STATES after);

// Texture states a shader reads in.
inline constexpr uint32_t TEXTURE_READ = 0x20 | 0x40 | 0x80;
// The class of uses a state is in, and the state with what `flags` forbid
// taken out.
uint32_t use_class(uint32_t state);
uint32_t legal_for(uint32_t flags, uint32_t state);

// ---- the copy queue ----

// Small lists of ours: a lease and its list.
struct Small {
    Lease lease;
    Com<ID3D12GraphicsCommandList> list;
};

// A small list sent and kept until its submission count has finished:
// the count, the lease, the list, and the host copies it keeps alive.
struct SmallList {
    uint64_t number = 0;
    std::optional<Lease> lease;
    Com<ID3D12GraphicsCommandList> list;
    std::vector<ShadowRef> held;
};

// A copy queue list sent and kept until its copies are done.
struct CopyList {
    uint64_t number = 0;
    std::optional<Lease> lease;
    Com<ID3D12GraphicsCommandList> list;
};

// What a copy on the copy queue sends up.
enum class CopyClass : size_t {
    Heap = 0,
    Object = 1,
    Taken = 2,
    Pieces = 3,
};
inline constexpr size_t COPY_CLASSES = 4;
inline constexpr size_t COPY_LIST_COUNT = 2 * COPY_CLASSES;
inline constexpr size_t COPY_SIGNAL_COUNT = 2 * COPY_CLASSES + 1;

// A copy for the copy queue: `len` bytes from `from` at `offset` into `to`
// at `at`.
struct CopyUp {
    CopyClass copy_class = CopyClass::Heap;
    Com<ID3D12Resource> to;
    Com<ID3D12Resource> from;
    uint64_t offset = 0;
    uint64_t at = 0;
    uint64_t len = 0;
};

// ---- retired objects ----

// An object let go once the submissions started by then have finished
// (D3D12 objects and what holds them).
class Retired {
public:
    Retired() = default;
    Retired(Retired&&) noexcept = default;
    Retired& operator=(Retired&&) noexcept = default;

    template <typename T>
    static Retired of(T object) {
        Retired r;
        r.held_ = std::make_unique<Held<std::decay_t<T>>>(std::move(object));
        return r;
    }

    explicit operator bool() const { return held_ != nullptr; }
    // The host resource it holds, if it is one (the reaper takes only those).
    ID3D12Resource* resource() const { return held_ ? held_->resource() : nullptr; }
    Com<ID3D12Resource> take_resource() { return held_ ? held_->take_resource() : Com<ID3D12Resource>(); }
    // The host copy it holds, if it is one (the sweep looks at those).
    ShadowRef* shadow() const { return held_ ? held_->shadow() : nullptr; }

private:
    struct Base {
        virtual ~Base() = default;
        virtual ID3D12Resource* resource() { return nullptr; }
        virtual Com<ID3D12Resource> take_resource() { return {}; }
        virtual ShadowRef* shadow() { return nullptr; }
    };
    template <typename T>
    struct Held final : Base {
        explicit Held(T v) : value(std::move(v)) {}
        ID3D12Resource* resource() override {
            if constexpr (std::is_same_v<T, Com<ID3D12Resource>>) {
                return value.get();
            } else {
                return nullptr;
            }
        }
        Com<ID3D12Resource> take_resource() override {
            if constexpr (std::is_same_v<T, Com<ID3D12Resource>>) {
                return std::move(value);
            } else {
                return {};
            }
        }
        ShadowRef* shadow() override {
            if constexpr (std::is_same_v<T, ShadowRef>) {
                return &value;
            } else {
                return nullptr;
            }
        }
        T value;
    };
    std::unique_ptr<Base> held_;
};

// Lets `object` go once the submissions started now have finished
// (VICIOUS_SWEEP may keep it; VICIOUS_OPT_RELEASE_HELD gives host resources
// to the reaper).
void retire_held(Retired object);
template <typename T>
void retire(T object) {
    retire_held(Retired::of(std::move(object)));
}

// VICIOUS_RENDER_LOCKS=report: `n` objects dropped while it lives, counted.
class Dropping {
public:
    explicit Dropping(size_t n);
    Dropping(const Dropping&) = delete;
    Dropping& operator=(const Dropping&) = delete;
    ~Dropping();

private:
    uint64_t began_ = 0;
    uint64_t n_ = 0;
};

// ---- target views and the card's clock ----

// The render target slots of a thread's own view heap (Host::rtv): as many
// as a list binds at once.
inline constexpr uint32_t TARGET_SLOTS = D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT;

// A thread's own heaps of target views.
struct TargetViews {
    Com<ID3D12DescriptorHeap> rtvs;
    Com<ID3D12DescriptorHeap> dsvs;
};
extern thread_local std::optional<TargetViews> TARGET_VIEWS;

// What the card's clock was told and saw: per host queue the last value
// sent, since when the queue had nothing of ours, since when both had
// nothing (with the work counted then), the waits for the other queue it
// stands at, since when it stands at one, and since when both ran.
struct ClockState {
    uint64_t sent[2] = {0, 0};
    std::optional<std::chrono::steady_clock::time_point> idle[2];
    std::optional<std::pair<std::chrono::steady_clock::time_point, uint64_t>> none;
    std::deque<std::pair<uint64_t, uint64_t>> waits[2];
    std::optional<std::chrono::steady_clock::time_point> held[2];
    std::optional<std::chrono::steady_clock::time_point> both;
};

// The card's clock: fences of its own signalled behind each host queue's
// work, the host's fences, and threads that watch them.
struct CardClock {
    Com<ID3D12Fence> fences[2];
    Com<ID3D12Fence> host[2];
    Locked<ClockState> state;
    std::condition_variable sent[2];
    std::condition_variable waits[2];
};

// ---- a host list's parts ----

// The most recent use places a list keeps.
inline constexpr size_t HELD_LATELY = 8;

// An allocator and a list of its own.
struct Prelude {
    Com<ID3D12CommandAllocator> allocator;
    Com<ID3D12GraphicsCommandList> list;
};

// A list's leases: its own, its prelude's, the list behind it.
inline constexpr size_t LEASE_LIST = 0;
inline constexpr size_t LEASE_PRELUDE = 1;
inline constexpr size_t LEASE_BEHIND = 2;

#ifdef VICIOUS_DIAGNOSTICS
// Timestamps a list's stamps heap holds.
inline constexpr uint32_t STAMPS = 4096;
#endif

// A note of what a list recorded and the title range it read, if any.
using Note = std::pair<std::string, std::optional<std::pair<uint64_t, uint64_t>>>;

// What a list did that the next submission repeats.
struct Repeat {
    bool syncs = false;
    bool again = false;
    bool worked = false;
};

// A host texture a list names: kept alive, its last use, the uses seen, and
// whether the list writes it.
struct Named {
    resource::HostRef copy;
    uint32_t last = 0;
    uint32_t seen = 0;
    bool write = false;

    static Named of(const resource::HostRef& copy) { return Named{copy, 0, 0, false}; }
};

// The texture states that write it.
inline constexpr uint32_t WRITE_STATES =
    0x4 | 0x8 | 0x10 | 0x100 | 0x400 | 0x1000 | 0x2'0000 | 0x8'0000 | 0x40'0000 | 0x80'0000;

// ---- the pass that draws a depth plane's twin into the plane ----

// A vertex shader of the corners of a triangle over the target.
inline constexpr std::string_view PLANE_CORNERS = R"hlsl(
float4 corner(uint i : SV_VertexID) : SV_Position {
    return float4(float(i & 1) * 4.0 - 1.0, float(i >> 1) * 4.0 - 1.0, 0.0, 1.0);
}
)hlsl";
// A pixel shader that writes a twin of 16-bit steps as depth.
inline constexpr std::string_view PLANE_STEPS = R"hlsl(
Texture2DArray<uint> twin : register(t0);
float plane(float4 p : SV_Position) : SV_Depth {
    return float(twin.Load(int4(int2(p.xy), 0, 0))) * asfloat(0x37800080);
}
)hlsl";
// A pixel shader that writes a twin of floats as depth.
inline constexpr std::string_view PLANE_FLOATS = R"hlsl(
Texture2DArray<float> twin : register(t0);
float plane(float4 p : SV_Position) : SV_Depth {
    return twin.Load(int4(int2(p.xy), 0, 0));
}
)hlsl";

// Views of twins the pass reads, in a heap of ours used as a ring.
// shortcut: a view must last until its list has run; with a pass for each
// command that writes a twin of a depth plane (a handful a frame) the ring is
// far from coming round.
inline constexpr uint32_t PLANE_VIEWS = 256;

// ---- a list's scratch memory ----

// A host list alive (ALIVE[0]), and fresh until first used (LISTS[3]).
struct Counted {
    std::atomic<bool> fresh{true};

    Counted();
    Counted(const Counted&) = delete;
    Counted& operator=(const Counted&) = delete;
    ~Counted();
    void used();
};

// A scratch buffer and its persistent mapping.
struct Chunk {
    Com<ID3D12Resource> buffer;
    size_t data = 0;
    uint64_t gpu = 0;
    // In the card's memory (GPU upload heap).
    bool card = false;
};

// A list's scratch chunks (and their sizes), the one it takes from, and the
// bytes taken of it.
struct Scratch {
    std::vector<std::pair<Chunk, uint64_t>> chunks;
    size_t current = 0;
    uint64_t used = 0;

    Scratch() = default;
    Scratch(const Scratch&) = delete;
    Scratch& operator=(const Scratch&) = delete;
    ~Scratch();
};

inline constexpr uint64_t SCRATCH_CHUNK = 4 << 20;
inline constexpr uint64_t SCRATCH_FIRST = 256 << 10;
inline constexpr uint64_t SPARE_MOST = 128 << 20;

// Things kept for the next taker by their size, up to a total, each with
// when it was given (ms since the start).
template <typename T>
struct Spare {
    std::vector<std::pair<T, uint64_t>> kept;
    std::vector<uint64_t> given_ms;
    uint64_t bytes = 0;

    std::optional<T> take(uint64_t size) {
        for (size_t i = kept.size(); i-- > 0;) {
            if (kept[i].second == size) {
                bytes -= size;
                T out = std::move(kept[i].first);
                kept.erase(kept.begin() + ptrdiff_t(i));
                given_ms.erase(given_ms.begin() + ptrdiff_t(i));
                return out;
            }
        }
        return std::nullopt;
    }
    // The thing back if the total would pass `most`.
    std::optional<T> give(T thing, uint64_t size, uint64_t most, uint64_t now_ms = 0) {
        if (bytes + size > most) return std::optional<T>(std::move(thing));
        bytes += size;
        kept.emplace_back(std::move(thing), size);
        given_ms.push_back(now_ms);
        return std::nullopt;
    }
    // The things given before `before` (ms) and their sizes, taken out to be
    // let go.
    std::vector<std::pair<T, uint64_t>> cold(uint64_t before) {
        std::vector<std::pair<T, uint64_t>> out;
        for (size_t i = kept.size(); i-- > 0;) {
            if (given_ms[i] >= before) continue;
            bytes -= kept[i].second;
            out.push_back(std::move(kept[i]));
            kept.erase(kept.begin() + ptrdiff_t(i));
            given_ms.erase(given_ms.begin() + ptrdiff_t(i));
        }
        return out;
    }
};

// ---- cards Windows gives under 10 GiB: bind scratch trimmed (hostpass.cpp) ----

// Whether the card is one (VICIOUS_BIND_TRIM, on unless 0; step 8.7s).
bool bind_tight();
// The most a spare stock keeps: `usual`, or 32 MiB on such a card.
uint64_t bind_spare_most(uint64_t usual);
// Spares or buffers unused this long are let go on such a card (two of the
// 5-second lines).
inline constexpr uint64_t BIND_COLD_MS = 10'000;
// What was let go for it since the start: list scratch, list constants,
// indirect arguments (counts and bytes).
extern std::atomic<uint64_t> BIND_TRIMMED[6];

// ---- copies in the card's memory: the compare and the fetch ----

// The card's own work for copies in its memory: lists for the syncs and the
// compares, the fetch's list, the compare's root signature and pipeline, the
// buffer of piece flags (buffer, mapping, bytes), the fetched pieces', the
// flags taken and given out, and the fetch inside flights.
struct CardInflight {
    Com<ID3D12RootSignature> root;
    Com<ID3D12PipelineState> pso;
    std::tuple<Com<ID3D12Resource>, size_t, uint64_t> table;
    std::tuple<Com<ID3D12Resource>, size_t, uint32_t> fetched;
    uint32_t landed = 0;
    std::vector<std::tuple<ShadowRef, size_t, size_t, uint64_t>> brought;
};

struct CardWork {
    std::vector<Prelude> sync;
    std::vector<Prelude> check;
    Prelude fetch;
    Com<ID3D12RootSignature> root;
    Com<ID3D12PipelineState> pso;
    std::tuple<Com<ID3D12Resource>, size_t, uint64_t> differs;
    std::optional<std::tuple<Com<ID3D12Resource>, size_t, uint64_t>> fetched;
    uint32_t taken = 0;
    uint32_t out = 0;
    std::optional<CardInflight> inflight;
};

// The compare of copies in the card's memory: per 64 KiB piece a hash of its
// bytes now against the one kept, the pieces that differ flagged.
inline constexpr std::string_view CARD_COMPARE_WIDE = R"hlsl(
cbuffer Span : register(b0) {
    uint first;
    uint skew;
    uint size;
    uint pieces;
    uint out_at;
    uint compare;
};
StructuredBuffer<uint> now : register(t0);
RWStructuredBuffer<uint> hashes : register(u0);
RWStructuredBuffer<uint> differs : register(u1);
groupshared uint4 part[64];
[numthreads(64, 1, 1)]
void main(uint3 group : SV_GroupID, uint t : SV_GroupIndex) {
    uint piece = first + group.x;
    uint lo = piece * 65536u;
    lo = lo > skew ? lo - skew : 0u;
    uint hi = min((piece + 1u) * 65536u - skew, size);
    lo = lo & ~15u;
    hi = (hi + 15u) & ~15u;
    uint4 h = uint4(0x9E3779B9u, 0x85EBCA6Bu, 0xC2B2AE35u, 0x27D4EB2Fu) ^ ((t + 1u) * 0x9E3779B1u);
    [loop]
    for (uint at = lo + t * 16u; at < hi; at += 1024u) {
        uint w = at / 4u;
        uint4 v = uint4(now[w], now[w + 1u], now[w + 2u], now[w + 3u]);
        h = (h ^ v) * uint4(0x01000193u, 0x9E3779B1u, 0x85EBCA77u, 0xC2B2AE3Du);
        h = h.yzwx ^ (h >> 15);
    }
    // Two rounds in which every word goes into every other.
    h = (h ^ (h >> 16)) * 0x85EBCA6Bu;
    h += h.yzwx;
    h = (h ^ (h >> 13)) * 0xC2B2AE35u;
    h += h.zwxy;
    h ^= h >> 16;
    part[t] = h;
    GroupMemoryBarrierWithGroupSync();
    if (t != 0u || group.x >= pieces) return;
    uint4 all = uint4(0u, 0u, 0u, 0u);
    [loop]
    for (uint i = 0u; i < 64u; i++) {
        all += part[i];
    }
    uint hw = piece * 4u;
    if (compare != 0u) {
        uint4 old = uint4(hashes[hw], hashes[hw + 1u], hashes[hw + 2u], hashes[hw + 3u]);
        differs[(out_at / 4u) + group.x] = any(all != old) ? 1u : 0u;
        if (compare == 2u) {
            hashes[hw] = all.x;
            hashes[hw + 1u] = all.y;
            hashes[hw + 2u] = all.z;
            hashes[hw + 3u] = all.w;
        }
    } else {
        hashes[hw] = all.x;
        hashes[hw + 1u] = all.y;
        hashes[hw + 2u] = all.z;
        hashes[hw + 3u] = all.w;
    }
}
)hlsl";

// The fetched pieces' buffer inside flights, at most.
inline constexpr uint64_t INFLIGHT_FETCH_BYTES = 64 << 20;
// A slot of it: a piece and its 16 bytes of room.
inline constexpr uint64_t INFLIGHT_SLOT = (64 << 10) + 16;
// A piece the fetch gave no ticket.
inline constexpr uint32_t INFLIGHT_NONE = 0xffffffffu;

// The fetch of the flagged pieces inside their flight: a ticket each, and the
// piece copied into its ticket's slot while the slots last.
inline constexpr std::string_view CARD_FETCH = R"hlsl(
#define SLOT 65552u
#define NONE 0xffffffffu
cbuffer Span : register(b0) {
    uint first;    // the first piece
    uint skew;     // where the copy starts in its piece 0
    uint size;     // the copy's buffer, in bytes (a multiple of 64 KiB)
    uint pieces;
    uint out_at;   // the first piece's dword in `differs`, in bytes
    uint landed;   // every ticket below it is landed
    uint slots;    // slots of `fetched`
    uint groups;   // groups dispatched
};
StructuredBuffer<uint> now : register(t0);
RWStructuredBuffer<uint> differs : register(u0);
RWStructuredBuffer<uint> table : register(u1);
RWStructuredBuffer<uint> fetched : register(u2);
groupshared uint ticket;
[numthreads(64, 1, 1)]
void main(uint3 group : SV_GroupID, uint t : SV_GroupIndex) {
    [loop]
    for (uint i = group.x; i < pieces; i += groups) {
        if (t == 0u) {
            uint entry = NONE;
            if (differs[(out_at / 4u) + i] != 0u) {
                uint k;
                InterlockedAdd(table[0], 1u, k);
                entry = k;
            }
            table[1u + (out_at / 4u) + i] = entry;
            ticket = entry;
        }
        GroupMemoryBarrierWithGroupSync();
        uint k = ticket;
        GroupMemoryBarrierWithGroupSync();
        if (k != NONE && (k - landed) < slots) {
            uint piece = first + i;
            uint lo = piece * 65536u;
            lo = lo > skew ? lo - skew : 0u;
            uint hi = min((piece + 1u) * 65536u - skew, size);
            lo = lo & ~15u;
            hi = (hi + 15u) & ~15u;
            uint into = (k % slots) * (SLOT / 4u);
            [loop]
            for (uint at = lo + t * 16u; at < hi; at += 1024u) {
                uint w = at / 4u;
                uint d = into + (at - lo) / 4u;
                fetched[d] = now[w];
                fetched[d + 1u] = now[w + 1u];
                fetched[d + 2u] = now[w + 2u];
                fetched[d + 3u] = now[w + 3u];
            }
        }
    }
}
)hlsl";

// A declared range of a copy in the card's memory in a submission: the copy,
// the range (address, end), as the compare takes it, its first flag's
// dword, and whether it is compared.
struct CardRange {
    ShadowRef shadow;
    Range declared;
    mirror::CardSpan span;
    uint32_t at = 0;
    bool compared = false;
};

// What a submission does on the card for its copies in the card's memory:
// the ranges, the compare's list, the copies synced (kept alive), the lists
// (whether a sync), the submission it went as, and whether its pieces come
// down inside the flight (with the tickets landed before it).
struct CardPlan {
    std::vector<CardRange> ranges;
    Com<ID3D12CommandList> check;
    std::vector<ShadowRef> synced;
    std::vector<std::pair<bool, Prelude>> lists;
    uint64_t sent_as = 0;
    bool inflight = false;
    uint32_t inflight_landed = 0;
};

// ---- a list's deferred steps ----

// Which title call a copy or fill step comes from.
enum class StepFrom : uint32_t {
    CopyRegion = 0,
    CopyResource,
    FillTable,
    FillRoot,
    FillUpload,
    FillFootprint,
};

// A title buffer copy, or a fill of upload memory: `len` bytes from `src` to
// `dst`.
struct StepCopy {
    size_t dst = 0, src = 0, len = 0;
    StepFrom from = StepFrom::CopyRegion;
};
struct StepFill {
    size_t dst = 0, src = 0, len = 0;
    StepFrom from = StepFrom::CopyRegion;
};
// A refresh of a host copy over [address, address + len), and one of exactly
// that range.
struct StepRefresh {
    ShadowRef shadow;
    size_t address = 0, len = 0;
    Ask ask;
};
struct StepExact {
    ShadowRef shadow;
    size_t address = 0, len = 0;
    Ask ask;
};
// A step of ours that may read or write title memory anywhere, and one that
// touches only memory of ours.
struct StepRun {
    std::function<void()> work;
};
struct StepHost {
    std::function<void()> work;
};
// A step of ours that reads title memory [address, address + len).
struct StepHostRead {
    size_t address = 0, len = 0;
    std::function<void()> work;
};
// Shaders of the list may write [address, address + len) of a host copy.
struct StepGpuWrite {
    ShadowRef shadow;
    size_t address = 0, len = 0;
};
using Step = std::variant<StepCopy, StepFill, StepRefresh, StepRun, StepHost, StepHostRead, StepGpuWrite, StepExact>;

// A launch of compute lists the ray-tracing builds queued (rt::buildq's
// Pending, gpu/rt/buildq.cpp), counted.
class PendingRef {
public:
    PendingRef() = default;
    // Takes over a count.
    explicit PendingRef(const void* raw) : raw_(raw) {}
    PendingRef(const PendingRef& o) : raw_(o.raw_) {
        if (raw_) vicious_gpu_buildq_pending_retain(raw_);
    }
    PendingRef(PendingRef&& o) noexcept : raw_(std::exchange(o.raw_, nullptr)) {}
    PendingRef& operator=(PendingRef o) noexcept {
        std::swap(raw_, o.raw_);
        return *this;
    }
    ~PendingRef() {
        if (raw_) vicious_gpu_buildq_pending_release(raw_);
    }
    const void* get() const { return raw_; }
    explicit operator bool() const { return raw_ != nullptr; }
    // Gives the count up with the pointer.
    const void* take() { return std::exchange(raw_, nullptr); }

private:
    const void* raw_ = nullptr;
};

// What stands before a host list of a title list: compute lists to launch
// once the title's queue has run everything before it, then (`wait`) a wait
// for the compute queue's newest launch; `own`: the moved calls of the same
// title list recorded before the wait.
struct Boundary {
    std::vector<PendingRef> launches;
    bool wait = false;
    std::vector<PendingRef> own;

    bool is_empty() const { return launches.empty() && !wait; }
    void clear() {
        launches.clear();
        wait = false;
        own.clear();
    }
};

// A texture's copy back behind a submission (copyback.cpp), owned.
class CopyBack {
public:
    CopyBack() = default;
    explicit CopyBack(void* raw) : raw_(raw) {}
    CopyBack(CopyBack&& o) noexcept : raw_(std::exchange(o.raw_, nullptr)) {}
    CopyBack& operator=(CopyBack&& o) noexcept {
        std::swap(raw_, o.raw_);
        return *this;
    }
    CopyBack(const CopyBack&) = delete;
    CopyBack& operator=(const CopyBack&) = delete;
    ~CopyBack() {
        if (raw_) vicious_gpu_copyback_back_drop(raw_);
    }
    void* release() { return std::exchange(raw_, nullptr); }

private:
    void* raw_ = nullptr;
};

// A readback object's copy back behind a submission (readbacks.cpp), owned.
class ReadbackBack {
public:
    ReadbackBack() = default;
    explicit ReadbackBack(void* raw) : raw_(raw) {}
    ReadbackBack(ReadbackBack&& o) noexcept : raw_(std::exchange(o.raw_, nullptr)) {}
    ReadbackBack& operator=(ReadbackBack&& o) noexcept {
        std::swap(raw_, o.raw_);
        return *this;
    }
    ReadbackBack(const ReadbackBack&) = delete;
    ReadbackBack& operator=(const ReadbackBack&) = delete;
    ~ReadbackBack() {
        if (raw_) vicious_gpu_readbacks_back_drop(raw_);
    }
    void* release() { return std::exchange(raw_, nullptr); }

private:
    void* raw_ = nullptr;
};

// A list's fills held for its close (fillclose.cpp).
class AtClose {
public:
    AtClose() : raw_(vicious_gpu_fillclose_new()) {}
    AtClose(const AtClose&) = delete;
    AtClose& operator=(const AtClose&) = delete;
    ~AtClose() {
        if (raw_) vicious_gpu_fillclose_drop(raw_);
    }
    bool hold(size_t dst, size_t src, size_t len, StepFrom from) {
        return vicious_gpu_fillclose_hold(raw_, dst, src, len, uint32_t(from)) != 0;
    }
    void run(bool closed) { vicious_gpu_fillclose_run(raw_, closed ? 1 : 0); }
    bool is_empty() const { return vicious_gpu_fillclose_is_empty(raw_) != 0; }
    void reuse() { vicious_gpu_fillclose_reuse(raw_); }
#ifdef VICIOUS_DIAGNOSTICS
    void check() { vicious_gpu_fillclose_check(raw_); }
#endif

private:
    void* raw_;
};

#ifdef VICIOUS_DIAGNOSTICS
// Diagnostics: a list's ranges of constants read in the heap view
// (constcheck.cpp), made at the first note.
class ConstHeld {
public:
    ConstHeld() = default;
    ConstHeld(const ConstHeld&) = delete;
    ConstHeld& operator=(const ConstHeld&) = delete;
    ~ConstHeld() {
        if (raw_) vicious_gpu_constcheck_held_drop(raw_);
    }
    void note(uint64_t address, uint32_t size, size_t pipeline) {
        vicious_gpu_constcheck_held_note(&raw_, address, size, pipeline);
    }
    void take() {
        if (raw_) vicious_gpu_constcheck_held_take(raw_);
    }
    void compare() {
        if (raw_) vicious_gpu_constcheck_held_compare(raw_);
    }
    void reuse() {
        if (raw_) vicious_gpu_constcheck_held_reuse(raw_);
    }

private:
    void* raw_ = nullptr;
};

// Diagnostics: a list's reads of the fed heap (heapfeed.cpp).
class FedReads {
public:
    FedReads() : raw_(vicious_gpu_heapfeed_reads_new()) {}
    FedReads(const FedReads&) = delete;
    FedReads& operator=(const FedReads&) = delete;
    ~FedReads() {
        if (raw_) vicious_gpu_heapfeed_reads_drop(raw_);
    }
    void note(uint64_t address, uint64_t len, Ask ask) {
        vicious_gpu_heapfeed_reads_note(raw_, address, len, uint32_t(ask.who), ask.declared);
    }
    void check() { vicious_gpu_heapfeed_reads_check(raw_); }
    void reuse() { vicious_gpu_heapfeed_reads_reuse(raw_); }

private:
    void* raw_;
};
#endif

// A list's queries (query.cpp).
class QueriesOnList {
public:
    QueriesOnList() : raw_(commands::query_on_list_new()) {}
    QueriesOnList(const QueriesOnList&) = delete;
    QueriesOnList& operator=(const QueriesOnList&) = delete;
    ~QueriesOnList() {
        if (raw_) commands::query_on_list_drop(raw_);
    }
    commands::OnList* get() const { return raw_; }

private:
    commands::OnList* raw_;
};

// A list's zones of the card's time (cardzones.cpp).
class ZonesOnList {
public:
    ZonesOnList() : raw_(vicious_gpu_cardzones_onlist_new()) {}
    ZonesOnList(const ZonesOnList&) = delete;
    ZonesOnList& operator=(const ZonesOnList&) = delete;
    ~ZonesOnList() {
        if (raw_) vicious_gpu_cardzones_onlist_drop(raw_);
    }
    void* get() const { return raw_; }

private:
    void* raw_;
};

#ifdef VICIOUS_DIAGNOSTICS
// Diagnostics: a list's barrier marks (barriers.cpp).
class BarrierMarks {
public:
    BarrierMarks() : raw_(commands::barriers_marks_new()) {}
    BarrierMarks(const BarrierMarks&) = delete;
    BarrierMarks& operator=(const BarrierMarks&) = delete;
    ~BarrierMarks() {
        if (raw_) commands::barriers_marks_drop(raw_);
    }
    commands::Marks* get() const { return raw_; }

private:
    commands::Marks* raw_;
};
#endif

// A layer of the card's zones a submission sent (cardzones.cpp), owned.
class CardLayer {
public:
    CardLayer() = default;
    explicit CardLayer(void* raw) : raw_(raw) {}
    CardLayer(CardLayer&& o) noexcept : raw_(std::exchange(o.raw_, nullptr)) {}
    CardLayer& operator=(CardLayer&& o) noexcept {
        std::swap(raw_, o.raw_);
        return *this;
    }
    CardLayer(const CardLayer&) = delete;
    CardLayer& operator=(const CardLayer&) = delete;
    ~CardLayer() {
        if (raw_) vicious_gpu_cardzones_layer_drop(raw_);
    }
    void* get() const { return raw_; }

private:
    void* raw_ = nullptr;
};

// What a list does once its submission is prepared and after it has run:
// its steps, the upload memory and objects it keeps, the copies and
// textures it names, its bottom-of-pipe writes, its read-backs, and the
// work of its close.
struct Deferred {
    std::vector<Step> copies;
    std::vector<Com<ID3D12Resource>> uploads;
    uint64_t upload_bytes = 0;
    std::vector<Com<IUnknown>> kept;
    FastSet<size_t> kept_ids;
    FastMap<size_t, ShadowRef> copies_held;
    std::vector<Retired> held;
    FastSet<std::tuple<size_t, size_t, size_t>> refreshed;
    FastSet<size_t> textures;
    std::vector<std::tuple<size_t, commands::Written, size_t>> writes;
    // Read-back buffer, the title's destination, [row, rows, pitch].
    std::vector<std::tuple<Com<ID3D12Resource>, size_t, std::array<size_t, 3>>> backs;
    FastMap<size_t, resource::HostRef> wrote;
    std::vector<CopyBack> texture_backs;
    std::vector<std::tuple<ShadowRef, size_t, size_t, std::vector<Range>>> readbacks;
    std::vector<ReadbackBack> readback_backs;
    bool budget_zeroed = false;
    uint64_t indirect_used = 0;
    std::vector<resource::BufRef> open_uses;
    // The title's descriptors of table constant views that held no address
    // and no bytes at their draws (`note_empty_constants`).
    std::vector<uint64_t> empty_constants;
    AtClose at_close;
#ifdef VICIOUS_DIAGNOSTICS
    ConstHeld heap_constants;
    FedReads fed_reads;
#endif
    bool ends_at_write = false;
    Boundary rt_boundary;

    Deferred() = default;
    Deferred(const Deferred&) = delete;
    Deferred& operator=(const Deferred&) = delete;
    ~Deferred();

    void hold_upload(Com<ID3D12Resource> buffer, uint64_t size);
    // Emptied for the list's reuse.
    void clear();
};

// ---- the line of submissions sent ahead ----

// The relay's last fetch of card copies' pieces on the graphics queue: its
// fence, the value signalled behind it, and the value the compute queue was
// last told to wait for. Set and read with QUEUE_ORDER held.
struct FetchMark {
    Com<ID3D12Fence> fence;
    uint64_t value = 0;
    uint64_t told = 0;
};

// The most host lists in the air at once.
inline constexpr size_t LATE_MOST = 512;

// The ranges (address, end) of a host copy a flight's shaders may write.
struct Declared {
    ShadowRef copy;
    std::vector<Range> ranges;
};
// The ranges of a host copy a flight's card copies close, and the copy they
// come from.
struct Closed {
    ShadowRef copy;
    std::vector<Range> ranges;
    ShadowRef from;
};

using Sending = vicious_gpu_sending;

struct Touch;

// A submission sent: its count, host queue and fence value, its card plan,
// the ranges it declared and closed, its read-back ranges, its
// bottom-of-pipe writes (with their marks), what its lists touch, and its
// layers of the card's zones.
struct Sent {
    uint64_t number = 0;
    size_t queue = 0;
    uint64_t fence = 0;
    std::optional<CardPlan> card;
    std::vector<Declared> back;
    std::vector<Closed> closed;
    std::vector<Range> backs;
    std::vector<std::tuple<size_t, commands::Written, size_t, uint64_t>> writes;
    std::unique_ptr<Touch> touch;
    std::vector<CardLayer> layers;
    Sending sent_at{};
};

// A submission in the air: as Sent, with its lists and their order, and
// whether its landing writes title memory.
struct Flight {
    uint64_t number = 0;
    size_t queue = 0;
    uint64_t fence = 0;
    std::vector<list::Detached> lists;
    std::vector<size_t> order;
    std::optional<CardPlan> card;
    std::vector<Declared> back;
    std::vector<Closed> closed;
    std::vector<Range> backs;
    std::unique_ptr<Touch> touch;
    std::vector<CardLayer> layers;
    Sending sent_at{};
    bool effects = false;
};

// What a submission's preludes noted: textures they move and copies they
// read.
struct PreludeNotes {
    std::vector<size_t> moves;
    std::vector<size_t> read;
};

// How lists use a texture: written by a title command, moved in a bracket.
struct TexUse {
    bool write = false;
    bool bracket = false;
};

// What a submission's lists touch, for the order between the host queues.
struct Touch {
    FastMap<size_t, TexUse> textures;
    FastMap<size_t, std::vector<Range>> reads;
    FastMap<size_t, std::vector<Range>> writes;
    FastMap<size_t, std::vector<Range>> steps;
    FastSet<size_t> held;
    FastSet<size_t> card;
    FastSet<size_t> fills;
    uint64_t from = 0;

    static Touch of(std::span<const HostList* const> runs, const CardPlan* card, const PreludeNotes& noted,
                    uint64_t from);
    // Whether it names host copy `shadow` at all.
    bool names(size_t shadow) const;
};

// What a submission and a flight of the other host queue share.
struct Shared {
    bool order = false;
    bool textures = false;
    bool ranges = false;
    bool held = false;
};

// A bottom-of-pipe write behind the flights: where, what, its bytes, and the
// fence value of its list's mark (0: the flight's).
struct LateWrite {
    size_t at = 0;
    commands::Written what;
    size_t bytes = 0;
    uint64_t mark = 0;
};
// A fence signal behind the flights, with a reference on the fence until it
// is set (the title may release it as soon as its Signal returns).
struct LateSignal {
    size_t fence = 0;
    uint64_t value = 0;
    FenceRef keep;
};
using Late = std::variant<Flight, LateWrite, LateSignal>;

// The line of what was sent ahead: flights, writes and signals in order;
// what the flights' shaders write (joined, and per copy); the lists in the
// air; whether the relay is landing; the helper's poke; the landed lists
// for the lander; the writes the relay holds now.
struct Line {
    std::vector<Late> line;
    std::vector<Range> written;
    std::vector<std::tuple<size_t, size_t, size_t>> by_copy;
    size_t lists = 0;
    bool settling = false;
    bool poke = false;
    std::vector<std::tuple<std::chrono::steady_clock::time_point, std::vector<list::Detached>, std::vector<size_t>>>
        landed;
    std::vector<std::tuple<size_t, commands::Written, size_t>> in_hand;
};

// Why flights were settled (LATE_STATS and LATE_WAITED places).
inline constexpr size_t WHY_SYNC = 2;
inline constexpr size_t WHY_VALUE = 4;
inline constexpr size_t WHY_STALE = 5;
inline constexpr size_t WHY_READ = 6;
inline constexpr size_t WHY_RUN = 7;
inline constexpr size_t WHY_MOST = 8;
inline constexpr size_t WHY_FENCE = 10;

// The forced settle for the sweep, at least this far apart.
inline constexpr uint64_t SWEEP_SETTLE_MS = 5000;

#ifdef VICIOUS_DIAGNOSTICS
// Diagnostics: a settle for title memory read under way (READ_SETTLES).
struct ReadSettle {
    std::chrono::steady_clock::time_point started;
    uint64_t fetching = 0;

    static uint64_t flying();
    static ReadSettle begin(std::span<const HostList* const> runs);
    void end() const;
};
#endif

// A card copy of a submission: `len` bytes from `src` at `from` into `dst`
// at `to`.
struct CardCopy {
    ShadowRef src;
    uint64_t from = 0;
    ShadowRef dst;
    uint64_t to = 0;
    uint64_t len = 0;
};

// What a submission does on the card for a step instead of settling, by the
// step's address. A title buffer copy: from this copy into that one, its
// source (address, bytes), and other copies over its destination the
// submission refreshes (with the bytes each holds).
struct PlannedCopy {
    ShadowRef source;
    ShadowRef dest;
    size_t src = 0;
    size_t len = 0;
    std::vector<std::tuple<ShadowRef, size_t, size_t>> extra;
};
// A refresh: these ranges (address, end) from these copies after it.
struct PlannedRefresh {
    std::vector<std::tuple<ShadowRef, size_t, size_t>> pieces;
};
// A fill of upload memory: from this copy (at `from`) into this scratch
// chunk (at `at`); its list in the submission and the title bytes it reads.
struct PlannedFill {
    ShadowRef shadow;
    Com<ID3D12Resource> chunk;
    uint64_t at = 0;
    uint64_t from = 0;
    size_t list = 0;
    size_t src_from = 0;
    size_t src_to = 0;
};
// A fill done on the CPU once the flights that write [from, to) have landed,
// before the steps of its list.
struct PlannedWait {
    size_t list = 0;
    size_t from = 0;
    size_t to = 0;
};
using Planned = std::variant<PlannedCopy, PlannedRefresh, PlannedFill, PlannedWait>;

// What the thread that lands flights fetches card copies' pieces with: a
// list, a fence and an event of its own, the last value signalled, and the
// memory the pieces come down to (buffer, mapping, bytes).
struct RelayFetch {
    Prelude list;
    Com<ID3D12Fence> fence;
    HANDLE event = nullptr;
    uint64_t sent = 0;
    std::optional<std::tuple<Com<ID3D12Resource>, size_t, uint64_t>> buffer;
};

// ---- the host ----

// The host GPU: its device, the two host queues and their fences, the copy
// queue, the fence of tile mappings, and what presents.
class Host {
public:
    Host() = default;
    Host(const Host&) = delete;
    Host& operator=(const Host&) = delete;

    Com<ID3D12Device> device;
    Com<ID3D12CommandQueue> queues[2];
    Com<ID3D12Fence> fences[2];
    Locked<std::array<uint64_t, 2>> submitted;
    mutable std::atomic<uint64_t> signalled[2] = {};
    Locked<std::array<uint64_t, 2>> waited;
    mutable std::atomic<uint64_t> ordered[2] = {};
    mutable std::atomic<bool> sends_made{false};
    mutable std::atomic<uint64_t> sends_at{0};
    Com<ID3D12CommandQueue> copy_queue;
    Com<ID3D12Fence> copy_fence;
    mutable std::atomic<uint64_t> copy_sent{0};
    Locked<std::array<uint64_t, 2>> copy_waited;
    // VICIOUS_COPY_ON_GRAPHICS: the buffer copies run on the graphics queue;
    // its fence for them, signalled behind them where the compute queue goes
    // behind them, the value signalled and the value the compute queue waited
    // for.
    Com<ID3D12Fence> gcopy_fence;
    mutable std::atomic<uint64_t> gcopy_sent{0};
    mutable std::atomic<uint64_t> gcopy_waited{0};
    mutable std::atomic<bool> gcopy_unsignalled{false};
    Com<ID3D12Fence> tiles_fence;
    mutable std::atomic<uint64_t> tiles_sent{0};
    mutable std::atomic<uint64_t> tiles_waited{0};
    HANDLE event = nullptr;
    uint32_t rtv_size = 0;
    Com<ID3D12InfoQueue> messages;
    Com<IDXGIAdapter3> adapter;

    using Submitted = Locked<std::array<uint64_t, 2>>::Guard;
    using Here = std::source_location;

    // ---- the device's features
    bool mesh_shaders() const;
    std::tuple<ID3D12Device10*, bool, bool> format_casting() const;
    ID3D12Device10* device10() const;
    bool depth_bounds() const;

    // ---- lists
    Result<std::unique_ptr<HostList>> new_list(Here at = Here::current()) const;
    Result<std::unique_ptr<HostList>> new_list_of(size_t kind, Here at = Here::current()) const;
    Result<std::unique_ptr<HostList>> new_closed_list_of(size_t kind, Here at = Here::current()) const;
    Result<std::unique_ptr<HostList>> new_closed_list(Here at = Here::current()) const;
    Result<std::unique_ptr<HostList>> counted_list(bool open, size_t kind, Here at = Here::current()) const;
    std::optional<Prelude> own_pair(Here at = Here::current()) const;
    Com<ID3D12GraphicsCommandList> closed_list(size_t kind, Here at = Here::current()) const;
    Com<ID3D12GraphicsCommandList> prelude_list(Here at = Here::current()) const;
    Result<std::unique_ptr<HostList>> make_list(bool open, size_t alloc_kind) const;
    CardClock* card_clock() const;
    std::optional<Small> small_list() const;
    Com<ID3D12CommandList> sync_list(uint64_t number) const;
    void small_send(uint64_t number) const;
    void zeros_send(uint64_t number) const;
    std::optional<Small> copy_list() const;
    void copy_send(uint64_t number, std::span<const CopyUp> copies) const;
    void behind_copies(size_t queue) const;
    void pieces_send(uint64_t number) const;
    void texture_send(uint64_t number) const;
    void texture_drain(uint64_t number, resource::TexDrained drained) const;
    // VICIOUS_TEX_BATCH: the texture send's lists in one call.
    void tex_batch_flush() const;
    // VICIOUS_SENDS_JOINED: the layer's lists of a submission sent ahead to
    // the graphics queue are kept from here (`on`) for the call that sends
    // the title's lists: held_lists gives them, held_sent runs what follows
    // each one's send.
    void sends_hold(bool on) const;
    std::vector<ID3D12CommandList*> held_lists() const;
    void held_sent() const;
    HRESULT tex_send_graphics(ID3D12GraphicsCommandList* list, std::function<void()> after) const;
    void mips_send(uint64_t number) const;
    void object_send(uint64_t number) const;

    // ---- copies in the card's memory
    void card_sent(size_t queue) const;
    bool card_ready() const;
    Result<CardWork> make_card_work() const;
    std::optional<CardInflight> make_card_inflight(uint64_t results) const;
    std::optional<CardPlan> card_before(std::span<const HostList* const> runs, bool flown) const;
    bool card_results_low() const;
    void card_done(CardPlan plan) const;
    std::optional<RelayFetch> make_relay_fetch() const;
    std::optional<std::vector<uint8_t>> read_now(
        ID3D12Resource* texture, std::span<const std::pair<uint32_t, D3D12_PLACED_SUBRESOURCE_FOOTPRINT>> parts,
        uint64_t total) const;
    void relay_card_back(std::span<const CardPlan* const> plans, std::optional<RelayFetch>& fetch) const;
    bool relay_card_inflight(std::span<const CardPlan* const> plans) const;
    void relay_land(std::vector<Late> items, std::optional<RelayFetch>& fetch) const;
    void card_back(const CardPlan& plan, std::array<uint64_t, 2>& submitted,
                   FastSet<std::tuple<size_t, size_t, size_t>>& seen) const;

    // ---- submissions
    void execute(std::span<const HostList* const> runs) const;
    bool order(size_t queue, uint64_t value, size_t why) const;
    std::optional<std::pair<uint64_t, uint64_t>> queue_clock(size_t queue) const;
    Result<uint64_t> signal(std::array<uint64_t, 2>& submitted, size_t queue) const;
    Result<uint64_t> send_lists(std::array<uint64_t, 2>& submitted, size_t queue,
                                std::span<const Com<ID3D12CommandList>> lists) const;
    HRESULT execute_split(std::array<uint64_t, 2>& submitted, size_t queue,
                          std::span<const Com<ID3D12CommandList>> lists) const;
    Result<std::pair<std::vector<uint64_t>, uint64_t>> send_groups(std::array<uint64_t, 2>& submitted, size_t queue,
                                                                   std::span<const Com<ID3D12CommandList>> lists,
                                                                   std::span<const size_t> ends) const;
    Result<std::pair<std::vector<uint64_t>, uint64_t>> send_groups_rt(
        std::array<uint64_t, 2>& submitted, size_t queue, std::span<const Com<ID3D12CommandList>> lists,
        std::span<const size_t> ends, std::span<const std::pair<size_t, Boundary>> rt) const;
    // `f` with the flights of host queue `of` in the air above `floor` (fence
    // value, what they touch) and the value it last waited for; whether it
    // was called.
    bool flights(size_t of, uint64_t floor,
                 const std::function<void(std::span<const std::pair<uint64_t, const Touch*>>, uint64_t)>& f) const;
    void graphics_send(size_t kind, const std::function<bool(const Touch&)>& touches) const;
    void sends_signal(std::array<uint64_t, 2>& submitted, bool late) const;
    void tiles_send(bool unmaps, const std::function<void(ID3D12CommandQueue*)>& send) const;
    void geometry_tiles_sent() const;
    void copies_behind_tiles() const;
    uint64_t title_ordered(size_t queue, std::array<uint64_t, 2> after) const;
    void graphics_lists(const Touch& g, uint64_t floor) const;
    void compute_lists(const Touch& c, uint64_t title, uint64_t floor, bool setup) const;
    void behind_fetch() const;
    void execute_late(std::vector<list::Detached> lists, std::vector<size_t> order, size_t queue,
                      std::array<uint64_t, 2> after) const;
    HRESULT run_own(ID3D12GraphicsCommandList* list, ID3D12Fence* fence, uint64_t value) const;
    uint64_t execute_own(const HostList& list) const;
    void settle(Submitted& submitted, size_t why) const;
    std::optional<std::pair<Submitted, Sent>> submit(std::span<const HostList* const> runs, bool late, bool own,
                                                     size_t queue, std::array<uint64_t, 2> after) const;
    std::string removal_data(std::span<const HostList* const> runs) const;
    std::optional<std::string> log_messages() const;

    // ---- views and buffers
    std::pair<D3D12_CPU_DESCRIPTOR_HANDLE, D3D12_CPU_DESCRIPTOR_HANDLE> target_views() const;
    D3D12_CPU_DESCRIPTOR_HANDLE rtv(uint32_t slot, ID3D12Resource* resource,
                                    const D3D12_RENDER_TARGET_VIEW_DESC* desc) const;
    D3D12_CPU_DESCRIPTOR_HANDLE dsv(ID3D12Resource* resource, const D3D12_DEPTH_STENCIL_VIEW_DESC* desc) const;
    Com<ID3D12Resource> read_back_buffer(Pool pool, uint64_t size, Here at = Here::current()) const;
    std::optional<std::pair<Com<ID3D12Resource>, uint8_t*>> upload_buffer(Pool pool, uint64_t size,
                                                                         Here at = Here::current()) const;

    // ---- the card's memory
    std::optional<std::array<uint64_t, 4>> video_memory() const;
    std::optional<std::array<std::array<uint64_t, 4>, 2>> video_memory_groups() const;
    void log_video_memory(std::string_view when) const;
    std::optional<std::pair<Com<ID3D12Resource>, uint8_t*>> shared_scratch(Pool pool, uint64_t size,
                                                                          Here at = Here::current()) const;
    std::optional<std::pair<Com<ID3D12Resource>, uint8_t*>> shared_buffer(Pool pool, uint64_t size,
                                                                         Here at = Here::current()) const;
    std::optional<std::pair<Com<ID3D12Resource>, uint8_t*>> card_mapped_buffer(Pool pool, uint64_t size) const;
    std::optional<std::pair<Com<ID3D12Resource>, uint8_t*>> card_mapped_buffer_as(Pool pool, uint64_t size,
                                                                                 bool uav) const;
    Com<ID3D12Resource> uav_buffer(Pool pool, uint64_t size, Here at = Here::current()) const;
    // A buffer as uav_buffer's, but a piece of a heap that stays (heaps)
    // where there is room for one: for buffers made and let go in play, where
    // an allocation of their own now and then holds the calling thread for
    // tens of milliseconds. Not zeroed as a committed one is: the caller
    // writes every byte that is read. VICIOUS_SMALL_BUFFERS_PLACED=0: always
    // committed, as before.
    Com<ID3D12Resource> uav_piece(Pool pool, uint64_t size, Here at = Here::current()) const;
    // `lead` (a multiple of 64 KiB) is room in the heap ahead of the buffer:
    // the heap is `lead + size` bytes and the buffer begins `lead` into it.
    std::optional<std::pair<Com<ID3D12Resource>, Com<ID3D12Heap>>> uav_buffer_in_heap(
        Pool pool, uint64_t size, uint64_t lead = 0, Here at = Here::current()) const;
    // tight: made with D3D12_RESOURCE_FLAG_USE_TIGHT_ALIGNMENT (a buffer under
    // 64 KiB placed on 4 KiB, where the device takes the flag).
    Com<ID3D12Resource> uav_buffer_from(ID3D12Heap* heap, uint64_t from, uint64_t size, bool tight = false) const;
    // As uav_buffer_in_heap, but the heap is a GPU upload heap (card memory
    // the CPU writes straight into) and the buffer stays mapped: the buffer,
    // its heap and its first byte for the CPU. None where the device has no
    // GPU upload heaps (gpu_upload_heaps) or they could not be made.
    struct MappedInHeap {
        Com<ID3D12Resource> buffer;
        Com<ID3D12Heap> heap;
        uint8_t* data = nullptr;
    };
    std::optional<MappedInHeap> mapped_buffer_in_heap(Pool pool, uint64_t size, uint64_t lead = 0,
                                                      Here at = Here::current()) const;
};

// Whether the host device has GPU upload heaps (D3D12_OPTIONS16, asked when
// the device is made): -1 before, else 0 or 1.
extern std::atomic<int32_t> gpu_upload_heaps_;

// ---- a host list ----

// A host command list of the title's list (or of ours) and what goes with
// it until it is reset.
// Hydrogen phase 8.4b (listwork.cpp): whether a host list did work on the
// card since it was last cleared, seen at the host list's method table.
// listwork_watch gives a list's slot (SIZE_MAX: never counted as empty).
size_t listwork_watch(void* list, void* newest);
void listwork_forget(size_t slot);
void listwork_clear(size_t slot);
bool listwork_did(size_t slot);
void listwork_quiet(int by);
// The layer's own card-time stamps recorded while one lives are not work
// (the submission forgets a dropped list's marks).
struct QuietWork {
    QuietWork() { listwork_quiet(1); }
    ~QuietWork() { listwork_quiet(-1); }
    QuietWork(const QuietWork&) = delete;
    QuietWork& operator=(const QuietWork&) = delete;
};

// VICIOUS_CARD_CONSTANT_POOL: a list's copies read by its constant buffer
// views, in slabs on the card: the first 256 KiB, then 1 MiB, up to 1 MiB
// in all for a list. Once every submission of the list has run the slabs go
// to a spare pool (VICIOUS_CARD_CONSTANT_SPARE_MB: unset, every slab kept)
// that any list takes from, on either queue, instead of each list keeping a
// 1 MiB buffer of its own for its life.
struct CardConstants {
    std::vector<std::pair<Com<ID3D12Resource>, uint64_t>> slabs;
    // Bytes taken in all the list's slabs, and the next free byte of the last.
    uint64_t used = 0;
    uint64_t end = 0;
    // VICIOUS_CARD_CONSTANT_POOL=0: the one buffer of the list's own, kept for
    // its life, and whether it was read since the list's last reset.
    bool readable = false;
};

class HostList {
public:
    HostList(Com<ID3D12GraphicsCommandList> list, Com<ID3D12GraphicsCommandList7> list7, size_t alloc_kind);
    HostList(const HostList&) = delete;
    HostList& operator=(const HostList&) = delete;
    ~HostList();

    Com<ID3D12GraphicsCommandList> list;
    Com<ID3D12GraphicsCommandList7> list7;
    size_t alloc_kind_ = 0;
    Locked<Deferred> deferred_;
    mutable std::atomic<size_t> held_lately[HELD_LATELY] = {};
    Locked<Scratch> scratch_;
    Locked<FastMap<size_t, Named>> named;
    Locked<std::vector<std::tuple<resource::HostRef, std::array<uint32_t, 6>, uint32_t>>> entries;
    Locked<std::vector<std::pair<resource::HostRef, uint32_t>>> away;
    Locked<FastMap<size_t, resource::TwinRef>> twins;
    mutable std::atomic<bool> pass_state{false};
    mutable std::atomic<uint64_t> uses_changed{0};
    mutable std::atomic<uint64_t> texture_writes_{0};
    size_t work_slot_ = SIZE_MAX;
    // The prelude list and the list behind (null: none could be made).
    Once<Com<ID3D12GraphicsCommandList>> prelude_;
    Once<Com<ID3D12GraphicsCommandList>> behind;
    Locked<std::array<std::optional<Lease>, 3>> leases;
    Locked<std::set<std::string>> pipelines;
    Once<std::optional<std::pair<Com<ID3D12Resource>, size_t>>> budget_;
    Once<Com<ID3D12Resource>> card_budget;
    Locked<std::optional<std::pair<Com<ID3D12Resource>, uint64_t>>> indirect_args;
    // When the indirect arguments were last asked for (ms since the start).
    mutable std::atomic<uint64_t> indirect_seen_ms{0};
    Locked<CardConstants> card_constants_;
    Locked<std::vector<std::tuple<size_t, size_t, size_t>>> card_reads;
    mutable std::atomic<uint8_t> repeat_{0};
    Locked<std::vector<std::tuple<Com<ID3D12Resource>, uint64_t, ShadowRef, uint64_t, uint64_t>>> card_fills;
    Locked<std::vector<std::tuple<ShadowRef, size_t, size_t>>> card_declared;
    Locked<std::vector<std::tuple<ShadowRef, size_t, size_t, ShadowRef>>> card_closed;
    mutable std::atomic<uint64_t> id_{0};
    mutable std::atomic<uint64_t> refresh_epoch{0};
    mutable Counted alive_;
    QueriesOnList queries_;
    ZonesOnList zones;
    Locked<std::vector<Note>> notes;
#ifdef VICIOUS_DIAGNOSTICS
    Once<std::optional<std::pair<Com<ID3D12QueryHeap>, Com<ID3D12Resource>>>> stamps_;
    BarrierMarks barrier_marks_;
#endif
    // The parts as the C++ modules take a host list (`host`: this list).
    commands::HostList view_;

    using Here = std::source_location;
    using Text = std::function<std::string()>;

    // The parts as the C++ modules take a host list; `host` is this list.
    const commands::HostList& view() const { return view_; }

#ifdef VICIOUS_DIAGNOSTICS
    const std::pair<Com<ID3D12QueryHeap>, Com<ID3D12Resource>>* stamps() const;
    std::vector<std::pair<double, std::string>> slowest(uint64_t frequency, size_t n) const;
#endif
    void close() const;
    void reset() const;
    void open() const;
    void release() const;
    size_t alloc_kind() const;
    bool released() const;
    HRESULT open_side(size_t side, ID3D12GraphicsCommandList* list) const;
    void closed_side(size_t side) const;
    void clear() const;

    // ---- textures
    bool uses(const void* resource, const resource::HostRef& copy, uint32_t wanted, Here at = Here::current()) const;
    uint64_t texture_writes() const;
#ifdef VICIOUS_DIAGNOSTICS
    std::optional<uint32_t> last_use(const resource::HostRef& copy) const;
#endif
    std::pair<uint64_t, uint64_t> uses_key() const;
    void stated(const resource::HostRef& copy, const std::array<uint32_t, 6>& sub, uint32_t layout,
                bool written) const;
    void layouts_submitted() const;
    void own_use(const resource::HostRef& copy, uint32_t wanted) const;
    void own_back() const;
    void holds_twin(const resource::TwinRef& twin) const;
    bool twin_copy(const resource::HostRef& depth, const resource::TwinRef& twin, const std::array<uint32_t, 6>& sub,
                   bool colour) const;
    void twin_in(const resource::HostRef& depth, const resource::TwinRef& twin,
                 const std::array<uint32_t, 6>& sub) const;
    void twin_out(const resource::HostRef& depth, const resource::TwinRef& twin,
                  const std::array<uint32_t, 6>& sub) const;
    bool pass_state_left() const;
    // The prelude of the list's submission (null: none).
    Com<ID3D12CommandList> prelude(PreludeNotes& noted) const;

    // ---- notes and marks
#ifdef VICIOUS_DIAGNOSTICS
    void note_op(const Text& what) const;
    void note_read(const Text& what, std::pair<uint64_t, uint64_t> range) const;
    void note(const Text& what, std::optional<std::pair<uint64_t, uint64_t>> range) const;
#else
    void note_program(const Text& what) const;
#endif
    void marker(std::string what, std::optional<std::pair<uint64_t, uint64_t>> range) const;
    void mark(Repeat repeat) const;
    Repeat repeat() const;
    bool untouched() const;
    // Hydrogen phase 8.4b: nothing to run -- no command that does work on
    // the card was recorded since the reset (listwork.cpp) and nothing
    // untouched() looks for is held. VICIOUS_DROP_EMPTY=0: never.
    bool holds_no_work() const { return !listwork_did(work_slot_) && untouched(); }
    // Whether work was recorded since its reset, QuietWork's left out.
    bool did_work() const { return listwork_did(work_slot_); }
    void used_pipeline(std::string_view name) const;

    // ---- deferred steps
    Locked<Deferred>::Guard deferred() const { return deferred_.lock(); }
    void defer_copy(uint8_t* dst, const uint8_t* src, size_t len, StepFrom from) const;
    std::optional<uint64_t> card_constants(mirror::Shadow& shadow, uint64_t address, uint64_t len) const;
    std::optional<std::pair<Com<ID3D12Resource>, uint64_t>> card_constants_at(mirror::Shadow& shadow,
                                                                              uint64_t address, uint64_t len) const;
    void copy_on_card(const ShadowRef& source, const ShadowRef& dest, size_t dst, size_t src, size_t len,
                      Batch& batch) const;
    std::optional<std::pair<Com<ID3D12Resource>, uint64_t>> fill_chunk(size_t dst, size_t len) const;
    void defer_fill(uint8_t* dst, const uint8_t* src, size_t len, StepFrom from) const;
    // A table's constant view that held no address and no bytes at a draw:
    // its descriptor `handle` is read again at the submission, and counted
    // if the title has written a view with bytes there since.
    void note_empty_constants(uint64_t handle) const;
#ifdef VICIOUS_DIAGNOSTICS
    void heap_constants(uint64_t address, uint32_t size, size_t pipeline) const;
    void fed_read(uint64_t address, uint64_t len, Ask ask) const;
#endif
    void defer_refresh(const ShadowRef& shadow, size_t address, size_t len, Ask ask) const;
    void defer_refresh_many(std::span<const std::tuple<ShadowRef, size_t, size_t, Ask>> items) const;
    void defer_exact(const ShadowRef& shadow, size_t address, size_t len, Ask ask) const;
    void defer_gpu_write(const ShadowRef& shadow, size_t address, size_t len) const;
    void defer_read_back(Com<ID3D12Resource> buffer, uint8_t* dst, std::array<size_t, 3> shape) const;
    std::vector<std::pair<size_t, resource::HostRef>> wrote() const;
    // Records behind the list; the list (null: none).
    Com<ID3D12CommandList> record_behind(const std::function<void(ID3D12GraphicsCommandList*)>& record) const;
    void defer_texture_backs(std::vector<CopyBack> backs) const;
    void note_readback(const ShadowRef& shadow, size_t address, size_t len) const;
    std::vector<std::tuple<ShadowRef, size_t, size_t, std::vector<Range>>> readback_writes() const;
    void defer_readback_backs(std::vector<ReadbackBack> backs) const;
    void defer_write(uint8_t* dst, commands::Written what, size_t bytes) const;
    void end_at_write() const;
    bool ends_at_write() const;
    void rt_launch_before(PendingRef pending) const;
    PendingRef rt_last_launch() const;
    std::vector<PendingRef> rt_launches() const;
    void rt_wait_before(std::vector<PendingRef> own) const;
    bool rt_waits_before() const;
    std::optional<Boundary> rt_boundary_now() const;

    // ---- memory
    std::optional<std::pair<Com<ID3D12Resource>, uint8_t*>> upload(const Host& host, uint64_t size) const;
    std::optional<std::pair<uint64_t, uint8_t*>> scratch(uint64_t len) const;
    // (buffer, borrowed; offset; GPU address; mapping)
    std::optional<std::tuple<ID3D12Resource*, uint64_t, uint64_t, uint8_t*>> scratch_view(uint64_t len) const;
    std::optional<std::tuple<std::optional<std::pair<ID3D12Resource*, uint64_t>>, uint64_t, uint8_t*>> scratch_at(
        uint64_t len, bool place) const;
    uint64_t scratch_kept() const;
    std::optional<uint64_t> budget() const;
    Com<ID3D12Resource> make_card_budget() const;
    void zero_card_budget(ID3D12Resource* card) const;
    void card_budget_out() const;
    Com<ID3D12Resource> indirect_scratch(uint64_t size) const;
    std::optional<std::pair<Com<ID3D12Resource>, uint64_t>> indirect_slot(uint64_t size) const;
    bool note_open_use(const resource::BufRef& object) const;
#ifdef VICIOUS_DIAGNOSTICS
    bool noted_open_use(const void* object) const;
#endif
    std::vector<resource::BufRef> take_open_uses() const;
    std::pair<uint64_t, uint64_t> refresh_key() const;
#ifdef VICIOUS_DIAGNOSTICS
    bool refresh_asked(const ShadowRef& shadow, size_t address, size_t len) const;
#endif
    bool hold_copy(const ShadowRef& shadow) const;
#ifdef VICIOUS_DIAGNOSTICS
    bool holds_copy(const ShadowRef& shadow) const;
#endif
    void keep(IUnknown* object) const;
    bool first(size_t id) const;
    void hold(Retired thing) const;
    commands::OnList* queries() const { return queries_.get(); }
    uint64_t id() const;
#ifdef VICIOUS_DIAGNOSTICS
    commands::Marks* barrier_marks() const { return barrier_marks_.get(); }
#endif
    bool first_use(size_t key) const;
    void defer(std::function<void()> work) const;
    void defer_host(std::function<void()> work) const;
    void defer_host_read(const uint8_t* src, size_t len, std::function<void()> work) const;
    void run_deferred(Batch& batch) const;
};

// The host list a detached list holds.
inline const HostList* host_of(const list::Detached& d) { return static_cast<const HostList*>(d.host.get()); }

// ---- the device and the runtime's hooks (hostbase.cpp) ----

// The host device, made at the first call; none if the host has no D3D12
// device fit for the layer.
const Host* host();

void on_failure(FailureReport report);
void on_report(void (*report)());
void on_every_report(void (*report)());
void on_frame_thread(void (*start)());
// Called first by each of the layer's frame threads.
void frame_thread();
// What the failure report calls once it has written the report.
extern Locked<std::vector<void (*)()>> ON_REPORT;
extern std::atomic<void (*)()> ON_EVERY_REPORT;

// ---- retired objects and the submission counts ----

extern Locked<std::vector<std::pair<uint64_t, Retired>>> RETIRED;
extern std::atomic<uint64_t> STARTED;
extern std::atomic<uint64_t> FINISHED;
extern std::atomic<uint64_t> RETIREMENTS[2];
uint64_t finished();
uint64_t started();
// Lets go of what was retired by submissions up to `finished`.
void bury(uint64_t finished);
size_t retired_waiting();

extern Locked<std::vector<SmallList>> SMALL_LISTS;
extern Locked<std::vector<CopyList>> COPY_LISTS;
void keep_small(uint64_t number, Small sent, std::vector<ShadowRef> held);
void keep_copy(uint64_t number, Small copy);
extern std::atomic<bool> COPIES_UNSIGNALLED;
extern std::atomic<uint64_t> COPY_WAITS[2];
extern std::atomic<uint64_t> COPY_COUNTS[2 * COPY_CLASSES + 2];
// The copy queue's runs of `copies` (buffer, offset, bytes): copies a later
// one covers left out, a run ended before a copy that meets one in it.
std::vector<std::vector<size_t>> copy_runs(std::span<const std::tuple<size_t, uint64_t, uint64_t>> copies);
void copy_line(double frames);

// ---- clocks ----

uint64_t now_ms();
extern std::atomic<uint64_t> COARSE_MS;
void tick();
uint64_t moment();
uint64_t fresh_id();
std::optional<uint64_t> available_physical_ram();
uint64_t ram_idle_ms(std::optional<uint64_t> avail_phys);
uint32_t references(IUnknown* object);
void sweep();
uint64_t now_us();
uint32_t thread_id();

// ---- noted host objects ----

void note_buffer(std::string_view what, ID3D12Resource* buffer, uint64_t size);
void note_texture(std::string_view what, ID3D12Resource* texture);
#ifdef VICIOUS_DIAGNOSTICS
void watch_shown(ID3D12Resource* object, std::string shape);
void let_go_at_null(ID3D12Resource* texture, uint32_t slot, uint64_t handle, std::string_view showed,
                    const std::function<std::pair<size_t, std::vector<uint32_t>>()>& others);
void shown_after_let_go(ID3D12Resource* texture, uint32_t slot, std::string_view by);
#endif

// ---- the trail said at a device removal ----

void trail_text(std::string what);
template <typename F>
void trail(F&& what) {
    trail_text(what());
}
extern std::atomic<uint64_t> SUBMITTING[3];
void submitting(uint64_t phase, size_t lists);
std::string submitting_now();
std::string removal_context();
void log_removal_context();

// ---- time spent, the card's clock, presents sent ahead ----

extern std::atomic<uint64_t> SUBMISSION_US[2];
extern std::atomic<uint64_t> COPY_BACK[2];
extern std::atomic<uint64_t> CARD_CLOCK_US[6];
extern std::atomic<uint64_t> WORKING[2];
bool working(bool on);
uint64_t worked();
void stood(std::chrono::steady_clock::time_point since);
void clock_both(ClockState& state);
void card_clock_held(CardClock* clock, size_t queue);
void card_clock_watch(CardClock* clock, size_t queue);
void present_ahead(uint64_t flown, uint64_t air, std::chrono::microseconds call);
void presents_landed(uint64_t last);
void presents_ahead_line();
double card_clock_line(double frames, double ms);
// VICIOUS_LIMIT_LINE: what held the frames back over the last 5 s.
void limit_line();
// VICIOUS_CARD_CONSTANT_POOL: the pool's slabs made, taken and let go.
void card_constant_pool_line();

// ---- counts for the memory line ----

extern std::atomic<uint64_t> PREPARING[2];
extern std::atomic<uint64_t> MADE[6];
extern std::atomic<uint64_t> ALIVE[8];
extern std::atomic<uint64_t> LISTS[4];
#ifdef VICIOUS_DIAGNOSTICS
uint64_t private_bytes();
#endif
uint64_t private_resident();

// VICIOUS_MEMORY_LINE=1: the once-a-minute memory line's thread, started at
// the first present (memline.cpp).
namespace memline {
void start();
}

// ---- passes, names and shaders of ours (hostpass.cpp) ----

std::variant<std::vector<uint8_t>, HostError> compile(std::string_view source, const char* entry, const char* target);
void record_plane_pass(ID3D12GraphicsCommandList* list, ID3D12Resource* depth, ID3D12Resource* plane);
void record_twin_copy(ID3D12GraphicsCommandList* list, const resource::HostTexture& depth_texture,
                      const resource::Twin& twin, const std::array<uint32_t, 6>& sub, bool colour);
bool dred_on();
// A lost card's mark for the next session (DRED on there once).
void leave_dred_mark();
extern std::atomic<uint64_t> MESH_GROUPS[2];
extern std::atomic<uint64_t> BUDGET_SPENT[2];
extern std::atomic<uint64_t> CLAMP_NOTES[2];
#ifdef VICIOUS_DIAGNOSTICS
bool timing();
bool timing_run();
std::string heap_kind(ID3D12Resource* resource);
#endif
bool names_on();
void name_text(IUnknown* object, const std::string& text);
// Names a host object with `text()` where names are on.
template <typename F>
void name(IUnknown* object, F&& text) {
    if (names_on()) name_text(object, text());
}

extern std::atomic<uint64_t> SCRATCH_ON_CARD[2];
std::optional<std::pair<Com<ID3D12Resource>, uint8_t*>> scratch_buffer(
    const Host& host, uint64_t size, std::source_location at = std::source_location::current());
std::optional<Chunk> take_chunk(const Host& host, uint64_t size,
                                std::source_location at = std::source_location::current());
void give_chunks(std::vector<std::pair<Chunk, uint64_t>> chunks);

extern Locked<std::optional<CardWork>> CARD_WORK;
D3D12_ROOT_PARAMETER root_param_constants(uint32_t shader_register, uint32_t num_32bit_values);
D3D12_ROOT_PARAMETER root_param_descriptor(D3D12_ROOT_PARAMETER_TYPE parameter_type, uint32_t shader_register);
std::variant<Com<ID3D12RootSignature>, HostError> root_signature_from_params(
    ID3D12Device* device, std::span<const D3D12_ROOT_PARAMETER> params);
std::variant<Com<ID3D12RootSignature>, HostError> card_compare_root_signature(ID3D12Device* device);
std::variant<Com<ID3D12RootSignature>, HostError> card_fetch_root_signature(ID3D12Device* device);
bool inflight_fetch();
uint32_t inflight_slots(uint64_t bytes);
size_t inflight_piece_from(const mirror::CardSpan& span, uint32_t i);
bool inflight_gets_slot(uint32_t k, uint32_t floor, uint32_t slots);
extern std::atomic<uint64_t> CARD_PASSES[3];

// ---- the line (hostline.cpp, hostland.cpp) ----

// Whether submissions are sent ahead (all but the timing run).
bool late();
extern std::condition_variable RELAY_MOVED;
extern std::condition_variable LINE_LANDED;
extern Locked<uint64_t> QUEUE_ORDER;
extern Locked<std::optional<FetchMark>> RELAY_FETCH;
extern std::atomic<uint64_t> RELAY_STATS[5];
extern std::atomic<uint64_t> INFLIGHT_STATS[4];
uint64_t fallback_fetched_mark(bool inflight, uint64_t after, std::optional<uint64_t> landed);
uint32_t inflight_raise(uint32_t landed, uint32_t k);
void inflight_tickets_landed(std::span<const CardPlan* const> plans);
size_t landable(std::span<const std::optional<std::pair<size_t, uint64_t>>> line, std::array<uint64_t, 2> completed);
std::unordered_set<std::pair<size_t, uint32_t>, PairHash> flagged_pieces(
    std::span<const std::tuple<size_t, uint32_t, bool>> flags);
std::vector<Closed> closed_ranges(std::span<const HostList* const> runs);
std::vector<std::tuple<size_t, size_t, size_t>> closed_in_line(std::span<const Closed> closed);
// What a landed flight declared and closed is done with.
void release(const Flight& flight);
bool flight_effects(const Sent& sent, std::span<const list::Detached> lists, std::span<const size_t> order);
Shared meet(const Touch& a, const Touch& b);
uint32_t untold(const Touch& t, const Touch& newest);
uint32_t bracketed(const Touch& t, const Touch& f, uint64_t floor);
std::pair<uint64_t, std::optional<std::pair<uint64_t, std::array<uint32_t, 2>>>> across(
    size_t queue, const Touch& t, std::span<const std::pair<uint64_t, const Touch*>> flights, uint64_t waited,
    uint64_t floor);
bool ranges_meet(std::span<const Range> ranges, std::span<const Range> other);

extern Locked<Line> LINE;
extern std::condition_variable LINE_MOVED;
Locked<Line>::Guard line();
extern std::atomic<uint64_t> LATE_STATS[18];
extern std::atomic<uint64_t> LATE_WAITED[11];
#ifdef VICIOUS_DIAGNOSTICS
extern std::atomic<uint64_t> READ_SETTLES[10];
extern std::atomic<uint64_t> READ_FIRST[8];
void read_first(const Step& step, std::span<const Range> written,
                std::span<const std::tuple<size_t, size_t, size_t>> by_copy);
#endif
void in_air_changed(std::span<const Range> written, std::span<const std::tuple<size_t, size_t, size_t>> by_copy);
bool flights_write(size_t from, size_t to);
bool flights_write_only(const mirror::Shadow* copy, size_t from, size_t to);
bool fill_late();
extern std::atomic<uint64_t> FILL_LATE[6];
extern std::atomic<uint64_t> CONSTANTS_IN_PLACE;
extern std::atomic<uint64_t> CARD_CONSTANTS[12];
bool copy_late();
bool refresh_late();
extern thread_local std::vector<CardCopy> CARD_COPIES;
extern thread_local std::unordered_map<size_t, Planned> PLANNED;
bool planned(const Step& step);
extern std::atomic<uint64_t> CARD_ORDER[10];
extern std::atomic<uint64_t> RECHECK[9];
#ifdef VICIOUS_DIAGNOSTICS
void say_blocked_copy(const HostList& list, size_t dst, size_t src, size_t len,
                      std::span<const std::tuple<size_t, size_t, size_t>> by_copy, const char* why);
void say_blocked_refresh(const mirror::Shadow& copy, size_t from, size_t to,
                         std::span<const std::tuple<size_t, size_t, size_t>> by_copy, const char* why);
#endif
void plan_card_order(std::span<const HostList* const> runs);
bool recheck_plan();
bool touches(std::span<const Range> ranges, size_t from, size_t to);
bool touches_other(std::span<const Range> written, std::span<const std::tuple<size_t, size_t, size_t>> by_copy,
                   size_t copy, size_t from, size_t to);
void join_ranges(std::vector<Range>& ranges, std::span<const Range> more);
void join_copy_ranges(std::vector<std::tuple<size_t, size_t, size_t>>& ranges,
                      std::span<const std::tuple<size_t, size_t, size_t>> more);
bool flying();
std::optional<size_t> late_blocked(std::span<const HostList* const> runs);
std::optional<std::pair<size_t, std::optional<size_t>>> blocked_by_steps(
    std::span<const Range> written, std::span<const std::tuple<size_t, size_t, size_t>> by_copy,
    std::span<const Step> steps);
std::optional<size_t> blocked_by(std::span<const Range> written,
                                 std::span<const std::tuple<size_t, size_t, size_t>> by_copy,
                                 std::span<const HostList* const> runs, bool count);
bool stale_under_flights(std::span<const HostList* const> runs);

bool late_signal(size_t fence, uint64_t value);
std::optional<bool> ahead_strict(size_t fence, uint64_t value);
std::array<uint64_t, 2> ahead_completed();
std::optional<std::array<uint64_t, 2>> late_met(const list::ValueWait& wait);
void settle_now(size_t why);
void settle_for_fence();
extern std::atomic<uint64_t> LAND_STATS[2];
void late_threads();
void relay_wait(size_t why, const std::function<bool(const Line&)>& done);
void relay_worker();
void relay_hand_back(std::span<const Declared> back);
// For each (copy, address, end): the 64 KiB pieces that differ.
std::vector<std::vector<Range>> find_all(std::span<const std::tuple<ShadowRef, size_t, size_t>> work);
void late_line(double frames);
std::vector<Declared> declared_writes(std::span<const HostList* const> runs);
void read_backs(const HostList& list);
void hand_back(std::span<const Declared> back);

// ---- the buffers and the device-removal notes (hostbuffers.cpp) ----

// The last commands each list of a failed submission noted (adapters
// without device-removed data, with VICIOUS_D3D12_DRED).
std::string last_notes(std::span<const HostList* const> runs);
// Where the faulting address `va` lies against a range (start, bytes) a
// command reads.
std::string fault_in(uint64_t va, std::pair<uint64_t, uint64_t> range);
// The commands that may have been running where a list stopped at command
// `done`: those between the barriers around it, and the markers before them.
std::string in_flight(std::span<const D3D12_AUTO_BREADCRUMB_OP> history,
                      std::span<const std::pair<uint32_t, std::string>> markers, size_t done);

// ---- what the later pieces define ----

// The Batch piece: the refreshes spread over threads, counted since the last
// frame line, and the work below which they are not spread.
extern std::atomic<uint64_t> WIDE_REFRESH[6];
inline constexpr size_t WIDE_FROM = 4;

// Title memory and the system: copies that read or write it safely.
void copy_mapped(uint8_t* dst, const uint8_t* src, size_t len, bool title_dst);
bool read_into(const uint8_t* src, std::span<uint8_t> dst);
bool read_title(const uint8_t* src, std::span<uint8_t> dst);
bool on_wine();

// The flights in a line, and said in the log with their lists' pipelines.
std::vector<const Flight*> flights_of(const Line& line);
void say_flights(std::span<const Flight* const> flights, std::string_view what, size_t noted, bool error);
#ifdef VICIOUS_DIAGNOSTICS
void unfinished_flights();
void wait_long(HANDLE event, std::string_view what);
#endif
// Waits for `event`, set by the card (VICIOUS_CARD_WAIT may time or bound it).
void wait_card(HANDLE event, const char* what);

// VICIOUS_SWEEP (host/sweepfree.cpp, to be moved with the host): the forced
// settle for the sweep timed, checked against a sweep behind the flights, or
// replaced by it.
namespace sweepfree {
inline constexpr uint8_t OFF = 0;
inline constexpr uint8_t REPORT = 1;
inline constexpr uint8_t VERIFY = 2;
inline constexpr uint8_t LIVE = 3;
uint8_t mode();
// From retire: `object` back if it is to be retired as usual.
std::optional<Retired> taken(Retired object);
struct Forced;
Forced* forced_begins(uint8_t mode);
void forced_settled(Forced* forced, std::chrono::nanoseconds settled);
void live_sweep();
void bury(uint64_t finished);
void line_due();
}  // namespace sweepfree

// VICIOUS_SEND_AS_PREPARED (host/sendprep.cpp, to be moved with the host): a
// submission's lists go to the queue in groups, each once prepared.
namespace sendprep {
bool execute(const Host& host, std::span<const void* const> lists, size_t queue, size_t title_queue);
void begin();
void prepared();
void blocked();
void sent(size_t queue, uint64_t fence, std::span<const HostList* const> runs);
void title_signal(size_t title_queue);
}  // namespace sendprep

// ---- the submission engine's pieces (hostsend.cpp, hostsendcard.cpp,
// hostsendqueue.cpp, hostsendsubmit.cpp, hostbatch.cpp, sendprep.cpp,
// sweepfree.cpp) ----

// A submission's refreshes not done yet, merged per buffer copy into the
// range that covers them: done before a step that writes title memory or
// gives a range to shaders, and before the lists run.
class Batch {
public:
    // What a batch has gathered for one copy: the span that covers its plain
    // refreshes (StepRefresh; `from > to`: none), the ranges to bring up to
    // date exactly (StepExact), and with VICIOUS_ASK_WHY=1 the plain
    // refreshes (address, bytes, who asked) and the exact ones, in order.
    struct Gathered {
        ShadowRef shadow;
        size_t from = SIZE_MAX;
        size_t to = 0;
        std::vector<Range> exact;
#ifdef VICIOUS_DIAGNOSTICS
        std::vector<std::tuple<size_t, size_t, Ask>> members;
        std::vector<std::tuple<size_t, size_t, Ask>> exact_members;
#endif
    };

    void add(const ShadowRef& shadow, size_t address, size_t len, Ask ask);
    void add_exact(const ShadowRef& shadow, size_t address, size_t len, Ask ask);
    bool has(const ShadowRef& shadow) const;
    void flush_one(const ShadowRef& shadow);
    void title_written();
    void flush();

private:
    Gathered& entry(const ShadowRef& shadow);
    static void update(Gathered gathered);

    std::vector<Gathered> refreshes_;
    // Where each copy (by address) is in `refreshes_`: the list that makes
    // the heap's buffers ready adds some 4,100 copies, and searching them for
    // every refresh of a submission was tens of millions of comparisons a
    // frame.
    FastMap<size_t, size_t> index_;
};

// A phase of the memory-map calls (vmcalls), entered while it lives.
class VmEntered {
public:
    explicit VmEntered(mirror::Phase p);
    VmEntered(const VmEntered&) = delete;
    VmEntered& operator=(const VmEntered&) = delete;
    ~VmEntered();

private:
    uint8_t was_;
};
// vmcalls' set: the phase from here on.
void vm_set(mirror::Phase p);

// VICIOUS_STALL_STACKS: a wait for the card timed while it lives
// (card_wait_*_ms).
class CardWaitTimed {
public:
    CardWaitTimed() {
        static const bool on = vicious_gpu_stallstacks_on() != 0;
        if (on) at_ = vicious_gpu_stallstacks_timed_begin(1);
    }
    CardWaitTimed(const CardWaitTimed&) = delete;
    CardWaitTimed& operator=(const CardWaitTimed&) = delete;
    ~CardWaitTimed() {
        if (at_ != 0) vicious_gpu_stallstacks_timed_end(1, at_);
    }

private:
    uint64_t at_ = 0;
};

// The card's zones (cardzones.cpp) as the sends mark their lists.
namespace cardzones {
inline bool on() {
    static const bool v = vicious_gpu_cardzones_on() != 0;
    return v;
}
inline bool times() {
    static const bool v = vicious_gpu_cardzones_times() != 0;
    return v;
}
// A list of the layer's own: what it records from here is the layer `name`
// (`ahead`: ahead of the submission's lists).
inline void layer(ID3D12GraphicsCommandList* list, bool ahead, std::string_view name) {
    if (on()) vicious_gpu_cardzones_layer(list, ahead ? 1 : 0, name.data(), name.size());
}
// The close of a list `layer` marked.
inline void layer_close(ID3D12GraphicsCommandList* list) {
    if (on()) vicious_gpu_cardzones_layer_close(list);
}
// The waits put on a queue ahead of a submission (for the report).
inline constexpr uint8_t WAIT_COPY = 1;
inline constexpr uint8_t WAIT_OTHER = 2;
inline constexpr uint8_t WAIT_FETCH = 4;
inline void behind(size_t queue, uint8_t what) {
    if (times()) vicious_gpu_cardzones_behind(queue, what);
}
// A submission is sent on `queue`: its first send on this thread is noted.
inline void sending(size_t queue) {
    if (times()) vicious_gpu_cardzones_sending(queue);
}
// What `sending` noted on this thread, taken.
inline Sending sent_at() { return vicious_gpu_cardzones_sent_at(); }
// This thread's layers not yet placed run before run `run` on `queue`.
inline void layers_before(size_t run, size_t queue) {
    if (on()) vicious_gpu_cardzones_layers_before(run, queue);
}
// This thread's layers, for a submission of `runs` runs on `queue`, in the
// order the queues run them.
std::vector<CardLayer> layers_sent(size_t runs, size_t queue);
// A submission that will not land: this thread's layers are kept as spares.
inline void layers_unread() {
    if (on()) vicious_gpu_cardzones_layers_unread();
}
// The layers of `layers` that ran by run `run` landed: read, and kept as
// spares.
void layers_landed(std::vector<CardLayer>& layers, size_t run, Sending sent);
// `list`'s flight landed on `queue`: its marks are read.
inline void landed(size_t queue, const HostList& list, Sending sent) {
    if (on()) vicious_gpu_cardzones_landed(queue, list.zones.get(), sent);
}
}  // namespace cardzones

// VICIOUS_PRESENT_QUEUE (presentq.cpp): the host as its C side takes it, and
// the parts of the layer's own work it times.
namespace presentq {
inline vicious_gpu_presentq_host parts_of(const Host& host) {
    return vicious_gpu_presentq_host{host.device.get(),
                                     {host.queues[queues::GRAPHICS].get(), host.queues[queues::COMPUTE].get()}};
}
inline constexpr uint32_t OWN_MIPS = 0;
inline constexpr uint32_t OWN_TEXTURES_FRESH = 1;
inline constexpr uint32_t OWN_TEXTURES_REFILL = 2;
inline constexpr uint32_t OWN_OBJECTS = 3;
inline constexpr uint32_t OWN_TEXTURES_MOVED = 4;
}  // namespace presentq

// VICIOUS_BUS_ACCOUNT (busacct): the bytes the sends move, by column.
namespace bus {
// A big copy's changed range sent up from its PC side.
inline void sent_up(uint64_t bytes) {
    if (mirror::busacct_on()) vicious_gpu_busacct_add(5, bytes);
}
// Other uploads from upload memory: read-back objects' bytes, list upload
// buffers.
inline void other_up(uint64_t bytes) {
    if (mirror::busacct_on()) vicious_gpu_busacct_add(6, bytes);
}
// Bytes queued for the copy queue, by class.
inline void queued(size_t cls, uint64_t bytes) {
    if (mirror::busacct_on()) vicious_gpu_busacct_queued(cls, bytes);
}
// A texture upload of one placed footprint.
inline void texture(int32_t format, uint32_t row_pitch, uint32_t height, uint32_t depth) {
    if (mirror::busacct_on()) vicious_gpu_busacct_texture(format, row_pitch, height, depth);
}
// Big copies' pieces fetched from the card after a submission.
inline void fetched(uint64_t bytes) {
    if (mirror::busacct_on()) vicious_gpu_busacct_add(15, bytes);
}
// A refresh of `shadow` copied `bytes` of title memory into it.
inline void refreshed(const mirror::Shadow& shadow, size_t bytes) {
    if (mirror::busacct_on() && bytes > 0) vicious_gpu_busacct_add(shadow.bus_place() == 1 ? 7 : 19, bytes);
}
// A copy the card makes out of `shadow` into card memory: over the bus if
// the copy is in the PC's memory, else on the card.
inline void card_copy_from(const mirror::Shadow& shadow, uint64_t bytes) {
    if (mirror::busacct_on()) vicious_gpu_busacct_add(shadow.bus_place() >= 2 ? 14 : 18, bytes);
}
}  // namespace bus

// VICIOUS_RT_BUILD_QUEUE=compute (gpu/rt/buildq.cpp): the structure builds'
// launches at a place in a submission's lists on `queue` (behind `mark` on
// its fence, if signalled), and behind a submission run and waited for.
void buildq_boundary(ID3D12CommandQueue* queue, ID3D12Fence* fence, std::optional<uint64_t> mark, const Boundary& b);
void buildq_sync_sent(ID3D12Fence* fence, uint64_t value, std::span<const std::pair<size_t, Boundary>> boundaries);

// A set of texts, sorted, as the lines show one: `{"a", "b"}`.
inline std::string debug_str_set(const std::set<std::string>& items) {
    std::string out = "{";
    bool first = true;
    for (const std::string& item : items) {
        if (!first) out += ", ";
        first = false;
        out += debug_str(item);
    }
    return out + "}";
}

// The first `n` characters (code points) of UTF-8 `text`.
inline std::string first_chars(std::string_view text, size_t n) {
    size_t at = 0;
    size_t chars = 0;
    while (at < text.size()) {
        if ((uint8_t(text[at]) & 0xC0) != 0x80) {
            if (chars == n) break;
            chars++;
        }
        at++;
    }
    return std::string(text.substr(0, at));
}

// `bytes` as UTF-8, an invalid sequence as U+FFFD.
inline std::string lossy_utf8(std::string_view bytes) {
    std::string out;
    out.reserve(bytes.size());
    size_t i = 0;
    while (i < bytes.size()) {
        const uint8_t c = uint8_t(bytes[i]);
        size_t len = c < 0x80 ? 1 : (c >= 0xC2 && c < 0xE0) ? 2 : (c >= 0xE0 && c < 0xF0) ? 3 : (c >= 0xF0 && c < 0xF5) ? 4 : 0;
        bool ok = len != 0 && i + len <= bytes.size();
        for (size_t k = 1; ok && k < len; k++) ok = (uint8_t(bytes[i + k]) & 0xC0) == 0x80;
        if (ok && len == 3) {
            const uint8_t d = uint8_t(bytes[i + 1]);
            ok = !(c == 0xE0 && d < 0xA0) && !(c == 0xED && d >= 0xA0);
        } else if (ok && len == 4) {
            const uint8_t d = uint8_t(bytes[i + 1]);
            ok = !(c == 0xF0 && d < 0x90) && !(c == 0xF4 && d >= 0x90);
        }
        if (ok) {
            out.append(bytes.substr(i, len));
            i += len;
        } else {
            out += "\xEF\xBF\xBD";
            i += 1;
        }
    }
    return out;
}

// Saturating sums and products of sizes.
inline size_t sat_add(size_t a, size_t b) { return a > SIZE_MAX - b ? SIZE_MAX : a + b; }
inline size_t sat_mul(size_t a, size_t b) { return (a != 0 && b > SIZE_MAX / a) ? SIZE_MAX : a * b; }

}  // namespace vicious::gpu::host

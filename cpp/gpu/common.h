// What the graphics layer's C++ modules share: the console object header,
// interface ids, results, the log, the profiler's zones.
#pragma once

#include <atomic>
#include <cstdint>
#include <cstring>
#include <format>
#include <string>
#include <string_view>
#include <utility>

#include <windows.h>
#include <unknwn.h>

#include "bridge/gpu.h"
#include "core/log.h"

#ifdef VICIOUS_TRACY
#include "bridge/tracy.h"
#endif

namespace vicious::gpu {

// HRESULT, S_OK, S_FALSE and the E_ codes are Windows' own (winerror.h);
// DXGI's two here.
constexpr HRESULT NOT_FOUND = int32_t(0x887A0002u);
constexpr HRESULT MORE_DATA = int32_t(0x887A0003u);

// Export `name` of big tribe's d3d12.dll in System32 (root.cpp).
FARPROC host_export(const char* name);

#ifndef CINTERFACE
// QueryInterface of a thing that is no more than IUnknown.
inline HRESULT only_unknown(IUnknown* self, REFIID iid, void** out) {
    if (!out) return E_POINTER;
    if (iid == __uuidof(IUnknown)) {
        self->AddRef();
        *out = self;
        return S_OK;
    }
    *out = nullptr;
    return E_NOINTERFACE;
}
#endif

// Picture mood `state` without seeds hide's own feathers `flags` forbid: old cave waves on big beast call sound moods
// own hides allow (unordered access on farness throw mark, whose big tribe twin no can both).
inline uint32_t legal_for(uint32_t flags, uint32_t state) {
    // (feather, lay or sweep forbids, mood seeds): paint throw mark, unordered access, farness, denied spell hide.
    struct Forbidden {
        uint32_t flag;
        bool deny;
        uint32_t bits;
    };
    constexpr Forbidden FORBIDDEN[4] = {
        {0x1, false, 0x4}, {0x4, false, 0x8}, {0x2, false, 0x10 | 0x20}, {0x8, true, 0x40 | 0x80}};
    for (const auto& f : FORBIDDEN)
        if (((flags & f.flag) != 0) == f.deny) state &= ~f.bits;
    return state;
}

// The object kinds (the layer's object module numbers them).
constexpr size_t DEVICE = 0, DXGI_DEVICE = 1, ADAPTER = 2, FACTORY = 3, OUTPUT = 4, FENCE = 7,
                 ROOT_SIGNATURE = 12, COMMAND_SIGNATURE = 14;

// An interface id, in memory order.
struct Iid {
    uint8_t b[16];
};
constexpr Iid guid(uint32_t a, uint16_t b, uint16_t c, const uint8_t (&d)[8]) {
    return Iid{{uint8_t(a), uint8_t(a >> 8), uint8_t(a >> 16), uint8_t(a >> 24), uint8_t(b), uint8_t(b >> 8),
                uint8_t(c), uint8_t(c >> 8), d[0], d[1], d[2], d[3], d[4], d[5], d[6], d[7]}};
}

// Whether `iid` (null tolerated) is one of `known`.
template <size_t N>
bool is(const uint8_t* iid, const Iid (&known)[N]) {
    if (!iid) return false;
    for (const Iid& k : known)
        if (std::memcmp(iid, k.b, 16) == 0) return true;
    return false;
}

// The pageable interfaces every device child answers to.
inline constexpr Iid PAGEABLE_IIDS[3] = {
    guid(0x63ee58fb, 0x1268, 0x4835, {0x86, 0xda, 0xf0, 0x08, 0xce, 0x62, 0xf0, 0xd6}),
    guid(0x905db94b, 0xa00c, 0x4140, {0x9d, 0xf5, 0x2b, 0x64, 0xca, 0x9e, 0xa3, 0x57}),
    guid(0xc4fec28f, 0x7966, 0x4e95, {0x9f, 0x94, 0xf4, 0x31, 0xcb, 0x56, 0xc3, 0xb8}),
};

// The header every console graphics object starts with (the layout the
// title's inlined code reads): its function table, bits, references.
struct Object {
    const void* const* functions = nullptr;
    uint32_t bits = 0;
    std::atomic<uint32_t> refs{0};
};
static_assert(sizeof(Object) == 16);

// A reference of the layer's own on a title fence, taken while a signal or a
// wait of it is held, handed to the submit thread, or left behind submissions
// sent to the card: the title may release the fence as soon as its call
// returns, and the last release frees it.
// A fence whose count is already 0 is not counted (nothing to keep).
class FenceRef {
public:
    FenceRef() = default;
    explicit FenceRef(const void* fence) {
        if (!fence) return;
        auto& refs = reinterpret_cast<Object*>(const_cast<void*>(fence))->refs;
        uint32_t n = refs.load(std::memory_order_acquire);
        while (n != 0 && !refs.compare_exchange_weak(n, n + 1, std::memory_order_acq_rel, std::memory_order_acquire)) {
        }
        if (n != 0) fence_ = fence;
    }
    FenceRef(FenceRef&& other) noexcept : fence_(std::exchange(other.fence_, nullptr)) {}
    FenceRef& operator=(FenceRef&& other) noexcept {
        if (this != &other) {
            let_go();
            fence_ = std::exchange(other.fence_, nullptr);
        }
        return *this;
    }
    FenceRef(const FenceRef&) = delete;
    FenceRef& operator=(const FenceRef&) = delete;
    ~FenceRef() { let_go(); }

private:
    // Through the fence's own Release (slot 2), which frees it at the last.
    void let_go() {
        if (!fence_) return;
        const auto* object = static_cast<const Object*>(fence_);
        reinterpret_cast<uint32_t (*)(const void*)>(object->functions[2])(fence_);
        fence_ = nullptr;
    }
    const void* fence_ = nullptr;
};

inline HRESULT answer(size_t kind, const uint8_t* iid, const void* found, const void** out) {
    return vicious_gpu_answer(kind, iid, found, out);
}

// Hands a new object to the title as one of `known`, or frees it. `T`
// starts with its Object.
template <typename T, size_t N>
HRESULT hand_out(size_t kind, T* object, const uint8_t* iid, const Iid (&known)[N], const void** out) {
    if (!is(iid, known)) {
        delete object;
        return answer(kind, iid, nullptr, out);
    }
    if (!out) {
        delete object;
        return S_FALSE;
    }
    return answer(kind, iid, object, out);
}

// Frees an object made by hand_out.
struct Freed {
    template <typename T>
    void operator()(T* object) const {
        delete object;
    }
};

// Release for objects made by hand_out: the last reference lets it go, by
// `gone`.
template <typename T, typename Gone = Freed>
uint32_t release_boxed(const void* self, Gone gone = {}) {
    auto* object = static_cast<T*>(const_cast<void*>(self));
    auto& refs = reinterpret_cast<Object*>(object)->refs;
    uint32_t n = refs.load(std::memory_order_acquire);
    while (n != 0 && !refs.compare_exchange_weak(n, n - 1, std::memory_order_acq_rel, std::memory_order_acquire)) {
    }
    if (n == 0) return 0;
    if (n == 1) {
        vicious_gpu_object_gone(self);
        gone(object);
        return 0;
    }
    return n - 1;
}

// A function table filled with the defaults (see vicious_gpu_table); the
// module fills its own slots after.
template <size_t N>
struct Table {
    const void* slots[N] = {};
    Table(size_t kind, bool d3d12) { vicious_gpu_table(kind, d3d12 ? 1 : 0, slots, N); }
    template <typename F>
    void set(size_t at, F f) {
        slots[at] = reinterpret_cast<const void*>(f);
    }
};

// ---- the log: lines go out under the module path they always had ----

enum class Level : int32_t { Error = 1, Warn = 2, Info = 3, Debug = 4, Trace = 5 };

inline bool enabled(Level level, std::string_view target) {
    return vicious::core::log_on(vicious::core::Area::Gpu, int32_t(level), target);
}
inline void log(Level level, std::string_view target, std::string_view text) {
    vicious::core::log_line(vicious::core::Area::Gpu, int32_t(level), target, text);
}
template <typename... A>
void logf(Level level, std::string_view target, std::format_string<A...> f, A&&... a) {
    if (!enabled(level, target)) return;
    log(level, target, std::format(f, std::forward<A>(a)...));
}

// ---- the profiler's zones (the tracy build only) ----

struct Zone {
#ifdef VICIOUS_TRACY
    vicious_tracy_zone_t zone{};
    bool open = false;
    explicit Zone(const vicious_tracy_location_t* at) {
        if (at && vicious_tracy_connected()) {
            zone = vicious_tracy_zone_begin(at);
            open = true;
        }
    }
    ~Zone() {
        if (open) vicious_tracy_zone_end(zone);
    }
#else
    explicit Zone(const void*) {}
#endif
    Zone(const Zone&) = delete;
    Zone& operator=(const Zone&) = delete;
};

#ifdef VICIOUS_TRACY
// `VICIOUS_TRACY_FINE=1`: the zones of paths that run thousands of times a frame.
bool tracy_fine();
#define VICIOUS_GPU_ZONE(name)                                                                         \
    static const vicious_tracy_location_t vicious_zone_at_{name, __func__, __FILE__, __LINE__, 0};     \
    ::vicious::gpu::Zone vicious_zone_(&vicious_zone_at_)
#define VICIOUS_GPU_ZONE_FINE(name)                                                                    \
    static const vicious_tracy_location_t vicious_zone_at_{name, __func__, __FILE__, __LINE__, 0};     \
    ::vicious::gpu::Zone vicious_zone_(::vicious::gpu::tracy_fine() ? &vicious_zone_at_ : nullptr)
#else
#define VICIOUS_GPU_ZONE(name) ((void)0)
#define VICIOUS_GPU_ZONE_FINE(name) ((void)0)
#endif

// Sleeps `ns` nanoseconds: a high-resolution waitable timer, or Sleep for zero or where
// there is none.
void precise_sleep(uint64_t ns);

// An environment variable's value ("" when unset).
std::string env(const char* name);
// Whether it is set at all.
bool env_set(const char* name);

// (Asked for: named, and not named "0".)
bool env_wanted(const char* name);
// Whether a switch's value is 0 (spaces left out).
bool says_zero(std::string_view v);

}  // namespace vicious::gpu

// Placed textures: host textures cut from D3D12 Memory Allocator's heaps
// of 64 MB in the layer's pools, a heap made while the card's budget allows.
//
// `VICIOUS_TEX_MAKE=report`: host texture makes timed by thread class and
// part, a line every 5 s and at exit with the card account, frame CSV
// columns; `=recycle`: a mip handle's texture let go is parked by shape (at
// most `VICIOUS_TEX_RECYCLE_MB`, 256) and taken by the next make of its
// shape; `=ahead`: recycle, and a mip handle's texture made by a worker as
// its change opens without a kept texture. On by default as `ahead` with
// `VICIOUS_TEX_RECYCLE_MB=0` (the switch defaults): made ahead, none parked.
// At most AHEAD_MOST wait for the worker; past that the drain makes the
// texture as before (a burst while the city streams in cannot make
// thousands at once ahead of their drains).

#include <dxgi1_4.h>

#include <algorithm>
#include <charconv>
#include <condition_variable>
#include <deque>
#include <map>
#include <unordered_map>

#include "bridge/gpumips.h"
#include "bridge/gpupresent.h"
#include "gpu/memory/shared.h"

extern "C" {
HRESULT vicious_d3d12ma_create_ranked(ID3D12Device* device, IDXGIAdapter* adapter, UINT64 block, BOOL textures_low,
                                      void** heaps);
HRESULT vicious_d3d12ma_texture(void* heaps, ID3D12Device* device, const D3D12_RESOURCE_DESC* asked, int32_t state,
                                int32_t grow, ID3D12Resource** texture, uint64_t* bytes, uint32_t* how, uint64_t* saved);
HRESULT vicious_d3d12ma_texture_timed(void* heaps, ID3D12Device* device, const D3D12_RESOURCE_DESC* asked,
                                      int32_t state, int32_t grow, ID3D12Resource** texture, uint64_t* bytes,
                                      uint32_t* how, uint64_t* saved, uint64_t* timed);
void vicious_d3d12ma_bytes(void* heaps, uint64_t* all, uint64_t* taken);
void vicious_d3d12ma_blocks(void* heaps, uint64_t* count, uint64_t* bytes);
void vicious_d3d12ma_small_apart(void* heaps, BOOL apart);
void vicious_d3d12ma_medium(void* heaps, UINT64 bytes);
void vicious_d3d12ma_stock_on(void* heaps, int32_t (*may)(uint64_t));
int32_t vicious_d3d12ma_stock_empty(void);
int32_t vicious_d3d12ma_stock_make(ID3D12Device* device, BOOL low);
void vicious_d3d12ma_stock_counts(uint64_t out[3]);
}

namespace vicious::gpu::memory {

std::atomic<uint64_t> texheap_past_target_all{0}, texheap_refused{0};

namespace {

constexpr std::string_view TARGET = "vicious_gpu::texheap";
constexpr std::string_view MAKE_TARGET = "vicious_gpu::texheap::make";
using Clock = std::chrono::steady_clock;

uint64_t ns_since(Clock::time_point t) {
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - t).count());
}

void fetch_max(std::atomic<uint64_t>& a, uint64_t v) {
    uint64_t was = a.load(std::memory_order_relaxed);
    while (v > was && !a.compare_exchange_weak(was, v, std::memory_order_relaxed)) {
    }
}

// ---- the switches ----

// A switch's value without the spaces around it.
std::string switch_text(const char* name) {
    const std::string v = env(name);
    const size_t a = v.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return std::string();
    return v.substr(a, v.find_last_not_of(" \t\r\n") - a + 1);
}

// VICIOUS_TEX_SMALL_APART=0: small textures (placed on 4 KiB) go to the other
// textures' pool instead of their own (the default), to compare the two.
bool small_apart_off() {
    const std::string v = switch_text("VICIOUS_TEX_SMALL_APART");
    return v == "0" || v == "off";
}

// VICIOUS_TEX_MEDIUM_KB (2048 unless set; 0 or off: none): textures that are
// no targets, up to this many KB (2 MB: 1024 x 1024 at 16 bits a texel and
// under), not placed on 4 KiB, go to a pool of heaps of their own. Mixed
// with the large ones, their coming and going leaves free room between
// large textures that no large one fits in, counted as in use all the same.
uint64_t medium_bytes() {
    const std::string v = switch_text("VICIOUS_TEX_MEDIUM_KB");
    if (v.empty()) return 2048ull << 10;
    if (v == "off") return 0;
    char* end = nullptr;
    const unsigned long long kb = std::strtoull(v.c_str(), &end, 10);
    if (end == v.c_str()) return 2048ull << 10;
    return uint64_t(std::min<unsigned long long>(kb, TEXHEAP_BLOCK >> 10)) << 10;
}

// VICIOUS_TEXTURE_RESIDENCY: `low` (the default) puts the heaps of textures
// that are no targets, and committed title textures that are no targets, at
// the low residency priority, so when the desktop's share of the card grows
// the system moves textures out before render targets and depth; `normal`
// (or 0, off) leaves every priority at the system's default. Read once: the
// pools' priority is set when they are made.
bool textures_low() {
    static const bool low = [] {
        const std::string v = switch_text("VICIOUS_TEXTURE_RESIDENCY");
        return !(v == "normal" || v == "0" || v == "off");
    }();
    return low;
}

// The most of the heaps' free bytes the kept-texture trim counts as room for
// new textures: VICIOUS_TEX_ROOM_MB, 192 by default; 0 counts them all (as
// before). Free bytes spread over part-used heaps do not hold the next
// texture: counting them all kept too much while the card neared its budget.
uint64_t room_cap() {
    static const uint64_t cap = [] {
        const std::string v = switch_text("VICIOUS_TEX_ROOM_MB");
        uint64_t room_mb = 192;
        if (!v.empty()) {
            uint64_t got = 0;
            const auto [end, ec] = std::from_chars(v.data(), v.data() + v.size(), got);
            if (ec == std::errc() && end == v.data() + v.size() && got <= (1ull << 20))
                room_mb = got;
            else
                logf(Level::Warn, TARGET, "VICIOUS_TEX_ROOM_MB: a count of MB (0 counts every free byte); 192 used value={}",
                     v);
        }
        if (room_mb)
            logf(Level::Info, TARGET,
                 "VICIOUS_TEX_ROOM_MB={}: the kept-texture trim counts at most {} MB of the free bytes in the streamed "
                 "textures' heaps as room for new textures",
                 room_mb, room_mb);
        else
            logf(Level::Info, TARGET,
                 "VICIOUS_TEX_ROOM_MB=0: the kept-texture trim counts every free byte in the streamed textures' heaps "
                 "as room for new textures");
        return room_mb << 20;
    }();
    return cap;
}

// ---- a texture heap kept ready ----

// VICIOUS_TEX_HEAP_READY (on unless `0`): one 64 MB heap of the textures'
// pools is kept ready, made on a thread of its own, so a texture that finds
// no room in the heaps takes it in place of waiting for the device to make
// one. Over Windows' figure for the card each making took 30 to 60 ms, on
// the thread that sends the frame's work, every few seconds while textures
// stream. None is made while the card has no room for it (may_grow).
constexpr uint64_t READY_WAIT_MS = 250;
std::atomic<bool> g_ready_on{false};
std::atomic<uint64_t> g_ready_made{0}, g_ready_ns{0}, g_ready_long{0}, g_ready_tried{0};
std::mutex g_ready_lock;
std::condition_variable g_ready_cv;
bool g_ready_asked = false;

void ready_worker() {
    SetThreadDescription(GetCurrentThread(), L"vicious-texture-heap");
    for (;;) {
        {
            std::unique_lock hold(g_ready_lock);
            g_ready_cv.wait(hold, [] { return g_ready_asked; });
            g_ready_asked = false;
        }
        ID3D12Device* device = host_device();
        if (!device || !may_grow(TEXHEAP_BLOCK)) continue;
        const auto from = Clock::now();
        if (!vicious_d3d12ma_stock_make(device, textures_low() ? TRUE : FALSE)) continue;
        const uint64_t ns = ns_since(from);
        g_ready_made.fetch_add(1, std::memory_order_relaxed);
        g_ready_ns.fetch_add(ns, std::memory_order_relaxed);
        fetch_max(g_ready_long, ns);
    }
}

void ready_start(void* heaps) {
    const std::string v = switch_text("VICIOUS_TEX_HEAP_READY");
    const bool on = !(v == "0" || v == "off");
    logf(Level::Info, TARGET,
         "texture heaps: one kept ready, made on a thread of its own (VICIOUS_TEX_HEAP_READY) on={}", on);
    if (!on) return;
    try {
        std::thread(ready_worker).detach();
    } catch (const std::system_error&) {
        log(Level::Warn, TARGET, "texture heaps: no thread to make one ahead; they are made where they are needed");
        return;
    }
    vicious_d3d12ma_stock_on(heaps, [](uint64_t bytes) { return may_grow(bytes) ? 1 : 0; });
    g_ready_on.store(true, std::memory_order_release);
}

// After a texture was placed: the next heap is asked for where none is
// ready, at most every READY_WAIT_MS.
void ready_ask() {
    if (!g_ready_on.load(std::memory_order_acquire)) return;
    const uint64_t now = GetTickCount64();
    uint64_t was = g_ready_tried.load(std::memory_order_relaxed);
    if (now - was < READY_WAIT_MS || !vicious_d3d12ma_stock_empty()) return;
    if (!g_ready_tried.compare_exchange_strong(was, now, std::memory_order_relaxed)) return;
    {
        std::lock_guard hold(g_ready_lock);
        g_ready_asked = true;
    }
    g_ready_cv.notify_one();
}

std::string ready_part() {
    if (!g_ready_on.load(std::memory_order_acquire)) return std::string();
    uint64_t n[3] = {};
    vicious_d3d12ma_stock_counts(n);
    return std::format("; heap kept ready (VICIOUS_TEX_HEAP_READY), since the start: made ahead {} ({:.1f} ms, longest "
                       "{:.1f}), taken by a pool {}, filled again by a heap let go {}, pools that found none ready {}",
                       g_ready_made.load(std::memory_order_relaxed),
                       double(g_ready_ns.load(std::memory_order_relaxed)) / 1e6,
                       double(g_ready_long.load(std::memory_order_relaxed)) / 1e6, n[0], n[1], n[2]);
}

// ---- the allocator ----

std::once_flag g_allocator_once;
void* g_allocator = nullptr;

void* allocator() {
    std::call_once(g_allocator_once, [] {
        ID3D12Device* device = host_device();
        if (!device) return;
        IDXGIFactory4* factory = nullptr;
        IDXGIAdapter* adapter = nullptr;
        HRESULT hr = CreateDXGIFactory2(0, IID_PPV_ARGS(&factory));
        if (SUCCEEDED(hr)) hr = factory->EnumAdapterByLuid(device->GetAdapterLuid(), IID_PPV_ARGS(&adapter));
        void* made = nullptr;
        if (SUCCEEDED(hr))
            hr = vicious_d3d12ma_create_ranked(device, adapter, TEXHEAP_BLOCK, textures_low() ? TRUE : FALSE, &made);
        release(adapter);
        release(factory);
        if (SUCCEEDED(hr) && made) {
            logf(Level::Info, TARGET,
                 "placed textures: host textures cut from D3D12 Memory Allocator's heaps of {} MB in the layer's "
                 "pools, a heap made while the card's budget allows",
                 TEXHEAP_BLOCK >> 20);
            logf(Level::Info, TARGET, "texture residency (VICIOUS_TEXTURE_RESIDENCY={}): {}",
                 textures_low() ? "low" : "normal",
                 textures_low() ? "the heaps of textures that are no targets, and committed title textures that are "
                                  "no targets, at the low residency priority: under memory pressure they leave the "
                                  "card before render targets and depth"
                                : "every heap and texture at the system's default priority");
            {
                const uint64_t medium = medium_bytes();
                vicious_d3d12ma_medium(made, medium);
                if (medium)
                    logf(Level::Info, TARGET,
                         "medium textures (VICIOUS_TEX_MEDIUM_KB={}): textures that are no targets, up to {} KB, in "
                         "heaps of their own, apart from the large ones",
                         medium >> 10, medium >> 10);
                else
                    logf(Level::Info, TARGET,
                         "medium textures (VICIOUS_TEX_MEDIUM_KB=0): in the heaps of the large textures");
            }
            if (small_apart_off()) {
                vicious_d3d12ma_small_apart(made, FALSE);
                logf(Level::Info, TARGET,
                     "VICIOUS_TEX_SMALL_APART=0: small textures (placed on 4 KiB) share the other textures' heaps "
                     "instead of a pool of their own");
            }
            g_allocator = made;
            ready_start(made);
        } else {
            logf(Level::Error, TARGET, "placed textures: no allocator for their host textures: none is made error={:#x}",
                 uint32_t(hr));
        }
    });
    return g_allocator;
}

// ---- make timings ----

uint64_t recycle_cap();
void report_line(bool exit);
void report_every();
void report_exit() { report_line(true); }

std::optional<Clock::time_point> g_start;

uint8_t mode() {
    static const uint8_t m = [] {
        std::string text = env("VICIOUS_TEX_MAKE");
        while (!text.empty() && isspace(uint8_t(text.back()))) text.pop_back();
        while (!text.empty() && isspace(uint8_t(text.front()))) text.erase(text.begin());
        for (auto& ch : text) ch = char(tolower(uint8_t(ch)));
        uint8_t v;
        if (text.empty() || text == "0" || text == "off") return uint8_t(0);
        if (text == "report")
            v = 1;
        else if (text == "recycle")
            v = 2;
        else if (text == "ahead")
            v = 3;
        else {
            logf(Level::Warn, MAKE_TARGET, "VICIOUS_TEX_MAKE: \"{}\" is none of report, recycle and ahead; off", text);
            return uint8_t(0);
        }
        std::string tail =
            v == 2   ? std::format("; recycle: a mip handle's texture let go is parked by shape (at most {} MB) and "
                                   "taken by the next make of its shape",
                                   recycle_cap() >> 20)
            : v == 3 ? std::format("; recycle (at most {} MB parked) and ahead: a mip handle's texture is made by a "
                                   "worker as its change opens without a kept texture",
                                   recycle_cap() >> 20)
                     : std::string("; no change of behaviour");
        logf(Level::Info, MAKE_TARGET,
             "VICIOUS_TEX_MAKE={}: host texture makes timed by thread class and part, an INFO line every 5 s and at exit "
             "with the card account, frame CSV columns after the last ones{}",
             text, tail);
        g_start = Clock::now();
        on_exit(report_exit);
        if (!spawn("vicious-texmake-report", report_every))
            log(Level::Warn, MAKE_TARGET, "VICIOUS_TEX_MAKE: the report thread was not started (line at exit only)");
        return v;
    }();
    return m;
}

bool report_on() { return mode() != 0; }
bool recycle_on() { return mode() >= 2; }
bool ahead_on() { return mode() >= 3; }

uint64_t recycle_cap() {
    static const uint64_t cap = [] {
        uint64_t mb = 256;
        std::string v = env("VICIOUS_TEX_RECYCLE_MB");
        try {
            if (!v.empty()) {
                uint64_t n = std::stoull(v);
                if (n < (1ull << 20)) mb = n;
            }
        } catch (...) {
        }
        return mb << 20;
    }();
    return cap;
}

constexpr uint64_t DROP_WINDOW = 90;
constexpr size_t RENDER = 0, RECORDING = 1, SUBMIT = 2, OTHER = 3, OFF = 4;
const char* const CLASS_NAMES[5] = {"render", "recording", "submit", "other", "off frame threads"};
enum : size_t {
    N = 0, NS = 5, BYTES_FRAME = 10, BYTES_OFF = 11, NS_INFO = 12, NS_ALLOC = 13, NS_CREATE = 14, N_HEAP = 15,
    NS_HEAP = 16, NS_REST = 17, NS_INFO_ALL = 18, NS_ALLOC_ALL = 19, NS_CREATE_ALL = 20, N_HEAP_ALL = 21,
    NS_HEAP_ALL = 22, NS_REST_ALL = 23, N_RECYCLABLE = 24, N_RECYCLABLE_OTHER = 25, N_MISS = 26, N_FROM_MISS = 27,
    N_BY = 28, N_SRC = 32, N_PAST_TARGET = 36, N_OWN_HEAP = 37, N_REFUSED = 38, N_KIND = 39, N_TAKEN = 43,
    NS_TAKEN = 44, N_PARKED = 45, N_EVICT_CAP = 46, N_EVICT_BUDGET = 47, N_STILL_REFERENCED = 48,
    N_DESC_DIFFERS = 49, N_STATE_MISMATCH = 50, N_PARK_UNSURE = 51, N_AHEAD_SENT = 52, N_AHEAD_MADE = 53,
    N_AHEAD_BEATEN = 54, N_AHEAD_WASTED = 55, N_AHEAD_GONE = 56, N_HIST = 57, N_AHEAD_FULL = 62, COUNTS = 63
};
std::atomic<uint64_t> g_frame[COUNTS], g_window[COUNTS], g_total[COUNTS], g_long[3];

void add(size_t i, uint64_t n) {
    if (n == 0) return;
    g_frame[i].fetch_add(n, std::memory_order_relaxed);
    g_window[i].fetch_add(n, std::memory_order_relaxed);
    g_total[i].fetch_add(n, std::memory_order_relaxed);
}

struct Cur {
    Clock::time_point from;
    uint8_t maker, kind;
    uint64_t timed[5];
    uint64_t bytes;
    uint32_t how;
    bool placed;
};
thread_local std::optional<Cur> t_cur;
thread_local bool t_worker = false;

constexpr uint8_t BY_NONE = 3, KIND_MIP = 0, KIND_OUTSIDE = 3;

std::pair<size_t, size_t> class_now(uint8_t maker) {
    if (t_worker || maker == 0) return {OFF, 2};
    switch (vicious_gpu_split_this_class()) {
    case 4: return {RENDER, 0};
    case 3: return {RECORDING, 0};
    case 5: return {SUBMIT, 0};
    case 1:
    case 2: return {OTHER, 0};
    default: break;
    }
    switch (vicious_gpu_wcdemand_thread_class()) {
    case 1: return {RENDER, 1};
    case 2: return {RECORDING, 1};
    case 3: return {SUBMIT, 1};
    case 0:
    case 4:
    case 5: return {OTHER, 1};
    default: break;
    }
    if (maker == 1) return {SUBMIT, 2};
    if (maker == 2) return {OTHER, 2};
    return {OTHER, 3};
}

struct Key {
    int32_t dimension;
    uint64_t width;
    uint32_t height;
    uint16_t depth, mips;
    int32_t format;
    uint32_t samples;
    int32_t layout, flags;
    bool operator==(const Key&) const = default;
};
struct KeyHash {
    size_t operator()(const Key& k) const {
        uint64_t h = 1469598103934665603ull;
        auto mix = [&](uint64_t v) { h = (h ^ v) * 1099511628211ull; };
        mix(uint64_t(k.dimension));
        mix(k.width);
        mix(k.height);
        mix(k.depth);
        mix(k.mips);
        mix(uint64_t(k.format));
        mix(k.samples);
        mix(uint64_t(k.layout));
        mix(uint64_t(k.flags));
        return size_t(h);
    }
};

Key key(const D3D12_RESOURCE_DESC& d) {
    return Key{int32_t(d.Dimension), d.Width,          d.Height,         d.DepthOrArraySize, d.MipLevels,
               int32_t(d.Format),    d.SampleDesc.Count, int32_t(d.Layout), int32_t(d.Flags)};
}

std::mutex g_drops_lock;
std::unordered_map<Key, std::deque<uint64_t>, KeyHash> g_drops;

void prune(std::deque<uint64_t>& at, uint64_t frame) {
    while (!at.empty() && at.front() + DROP_WINDOW < frame) at.pop_front();
}

bool dropped_lately(const Key& k) {
    uint64_t frame = frame_now();
    std::lock_guard hold(g_drops_lock);
    auto it = g_drops.find(k);
    if (it == g_drops.end()) return false;
    prune(it->second, frame);
    if (it->second.empty()) return false;
    it->second.pop_front();
    return true;
}

void note_drop(const D3D12_RESOURCE_DESC& desc) {
    uint64_t frame = frame_now();
    std::lock_guard hold(g_drops_lock);
    auto& at = g_drops[key(desc)];
    prune(at, frame);
    at.push_back(frame);
}

void prune_drops() {
    uint64_t frame = frame_now();
    std::lock_guard hold(g_drops_lock);
    for (auto it = g_drops.begin(); it != g_drops.end();) {
        prune(it->second, frame);
        it = it->second.empty() ? g_drops.erase(it) : std::next(it);
    }
}

void record(const Cur& cur, uint64_t ns, bool ok, const D3D12_RESOURCE_DESC* desc) {
    if (!ok) {
        add(N_REFUSED, 1);
        return;
    }
    auto [cls, source] = class_now(cur.maker);
    add(N + cls, 1);
    add(NS + cls, ns);
    add(N_SRC + source, 1);
    add(N_BY + std::min(cur.maker, BY_NONE), 1);
    add(N_KIND + std::min(cur.kind, KIND_OUTSIDE), 1);
    uint64_t info = cur.timed[0], alloc = cur.timed[1], create = cur.timed[2], heaps = cur.timed[3],
             heap_ns = cur.timed[4];
    uint64_t parts = info + alloc + create;
    uint64_t rest = ns > parts ? ns - parts : 0;
    add(NS_INFO_ALL, info);
    add(NS_ALLOC_ALL, alloc);
    add(NS_CREATE_ALL, create);
    add(N_HEAP_ALL, heaps);
    add(NS_HEAP_ALL, heap_ns);
    add(NS_REST_ALL, rest);
    if ((cur.how & 3) == 1) add(N_PAST_TARGET, 1);
    if ((cur.how & 3) == 2) add(N_OWN_HEAP, 1);
    if (cls == OFF) {
        add(BYTES_OFF, cur.bytes);
    } else {
        add(BYTES_FRAME, cur.bytes);
        add(NS_INFO, info);
        add(NS_ALLOC, alloc);
        add(NS_CREATE, create);
        add(N_HEAP, heaps);
        add(NS_HEAP, heap_ns);
        add(NS_REST, rest);
        size_t bucket = ns < 500'000 ? 0 : ns < 2'000'000 ? 1 : ns < 8'000'000 ? 2 : ns < 30'000'000 ? 3 : 4;
        add(N_HIST + bucket, 1);
        for (auto& l : g_long) fetch_max(l, ns);
    }
    if (cur.kind == KIND_MIP) add(N_FROM_MISS, 1);
    if (desc && dropped_lately(key(*desc))) add(cur.kind == KIND_MIP ? N_RECYCLABLE : N_RECYCLABLE_OTHER, 1);
}

void placed(Clock::time_point from, const uint64_t timed[5], uint64_t bytes, uint32_t how, bool ok) {
    if (t_cur) {
        std::copy(timed, timed + 5, t_cur->timed);
        t_cur->bytes = bytes;
        t_cur->how = how;
        t_cur->placed = ok;
        return;
    }
    Cur cur{from, BY_NONE, KIND_OUTSIDE, {}, bytes, how, ok};
    std::copy(timed, timed + 5, cur.timed);
    record(cur, ns_since(from), ok, nullptr);
}

// ---- the park ----

struct Parked {
    uint64_t seq;
    ID3D12Resource* texture;  // owned
    uint64_t bytes, started;
    int32_t state;
};

struct Park {
    std::unordered_map<Key, std::deque<Parked>, KeyHash> by;
    std::map<uint64_t, Key> order;
    uint64_t seq = 0, bytes = 0;

    std::optional<Parked> pop_oldest() {
        if (order.empty()) return std::nullopt;
        auto [s, k] = *order.begin();
        order.erase(order.begin());
        auto q = by.find(k);
        if (q == by.end()) return std::nullopt;
        auto i = std::find_if(q->second.begin(), q->second.end(), [&](const Parked& p) { return p.seq == s; });
        if (i == q->second.end()) return std::nullopt;
        Parked p = *i;
        q->second.erase(i);
        if (q->second.empty()) by.erase(q);
        bytes -= p.bytes;
        return p;
    }
};

std::mutex g_park_lock;
Park g_park;
std::atomic<uint64_t> g_parked_bytes{0}, g_parked_peak{0}, g_parked_count{0};

void publish(const Park& p) {
    g_parked_bytes.store(p.bytes, std::memory_order_relaxed);
    fetch_max(g_parked_peak, p.bytes);
    g_parked_count.store(p.order.size(), std::memory_order_relaxed);
}

void retire(ID3D12Resource* texture) { vicious_gpu_retire_resource(texture); }

// ---- the ahead worker ----

std::mutex g_ahead_lock;
std::condition_variable g_ahead_cv;
std::deque<void*> g_ahead;
bool g_ahead_started = false, g_ahead_ok = false;
// The most textures waiting for the worker at once.
constexpr size_t AHEAD_MOST = 256;

void ahead_worker() {
    t_worker = true;
    for (;;) {
        void* weak;
        {
            std::unique_lock hold(g_ahead_lock);
            g_ahead_cv.wait(hold, [] { return !g_ahead.empty(); });
            weak = g_ahead.front();
            g_ahead.pop_front();
        }
        // 0 gone, 1 made or let go by another first, 2 made here.
        int32_t done = vicious_gpu_mips_ahead_run(weak);
        if (done == 0) add(N_AHEAD_GONE, 1);
        if (done == 1) add(N_AHEAD_BEATEN, 1);
    }
}

// ---- the lines ----

std::string recycle_part(const uint64_t* c) {
    return std::format(
        "; recycle: taken from the park {} ({:.2f} ms), parked {}, evicted for the cap {} and for the card's budget {}, "
        "not parked (copies still queued into it) {}; parked now {} textures, {:.1f} MB, peak {:.1f} MB (cap {} MB); "
        "must be zero: a parked texture still referenced at its take {}, a taken texture of another description {}, a "
        "state not one a parked texture can be in {}",
        c[N_TAKEN], double(c[NS_TAKEN]) / 1e6, c[N_PARKED], c[N_EVICT_CAP], c[N_EVICT_BUDGET], c[N_PARK_UNSURE],
        g_parked_count.load(std::memory_order_relaxed), double(g_parked_bytes.load(std::memory_order_relaxed)) / 1048576.0,
        double(g_parked_peak.load(std::memory_order_relaxed)) / 1048576.0, recycle_cap() >> 20, c[N_STILL_REFERENCED],
        c[N_DESC_DIFFERS], c[N_STATE_MISMATCH]);
}

void account_line(bool exit) {
    auto mb = [](uint64_t b) { return b >> 20; };
    vicious_gpu_account a = account_now();
    auto card = [&](Pool p) { return a.pools[size_t(p)][size_t(Place::Card)]; };
    auto pc = [&](Pool p) { return a.pools[size_t(p)][size_t(Place::Pc)]; };
    uint64_t kept = 0;
    bool have_kept = vicious_gpu_mips_kept(exit ? 1 : 0, &kept) != 0;
    uint64_t streamed = card(Pool::Streamed);
    uint64_t parked = g_parked_bytes.load(std::memory_order_relaxed);
    auto less = [](uint64_t x, uint64_t y) { return x > y ? x - y : 0; };
    std::string kept_text = have_kept ? std::to_string(mb(kept)) : std::string("not read (store busy)");
    uint64_t in_use = have_kept ? less(streamed, kept + parked) : less(streamed, parked);
    uint64_t total_card = total(a, Place::Card);
    std::string system = "the system reports no figures";
    if (auto f = figures()) {
        uint64_t t = f->target();
        system = std::format(
            "in use on the card {} (by the system's count), not in any pool of the layer's {} (the runtime's and the "
            "driver's: pipelines, descriptor heaps, the swap chain, DLSS; pipelines are not counted apart); budget {} "
            "(the system's {}), target {} (margin {}), reserve {} (the texture heaps' free space asked for near the "
            "target), the use {} the target by {}",
            mb(f->used), (int64_t(f->used) - int64_t(total_card)) / (1 << 20), mb(f->budget), mb(f->system), mb(t),
            mb(less(f->budget, t)), mb(f->reserve()), f->used > t ? "over" : "under",
            mb(f->used > t ? f->used - t : t - f->used));
    }
    std::string heaps;
    uint64_t blocks, pooled, all;
    if (texheap_blocks(blocks, pooled, all))
        heaps = std::format("; texture heaps: {} of {} MB, {} MB in heaps of one texture", blocks, mb(TEXHEAP_BLOCK),
                            mb(less(all, pooled)));
    logf(Level::Info, MAKE_TARGET,
         "card account (VICIOUS_TEX_MAKE), MB on the card: title texture objects' host copies {}, title memory copies "
         "{}, alias pool {}, streamed textures in use {}, kept textures {}, parked for recycling {}, texture heaps' free "
         "space {}, other layer heaps' free space {}, upload and staging {} (in the PC's memory {}), geometry {}, fed "
         "graphics heap {}, ray tracing {}, bind scratch and tables {}, frame generation {}, sharpening {}, read-backs {} "
         "(in the PC's memory {}), diagnostics {}; the layer's total {}; {}{}",
         mb(card(Pool::Textures)), mb(card(Pool::Copies)), mb(card(Pool::AliasPool)), mb(in_use), kept_text, mb(parked),
         mb(a.streamed_free), mb(less(a.free[size_t(Place::Card)], a.streamed_free)), mb(card(Pool::Upload)),
         mb(pc(Pool::Upload)), mb(card(Pool::Geometry)), mb(card(Pool::FedHeap)), mb(card(Pool::RayTracing)),
         mb(card(Pool::Bind)), mb(card(Pool::FrameGen)), mb(card(Pool::Sharpen)), mb(card(Pool::ReadBack)),
         mb(pc(Pool::ReadBack)), mb(card(Pool::Diagnostics)), mb(total_card), system, heaps);
}

std::mutex g_line_lock;
std::optional<Clock::time_point> g_line_last;

void report_line(bool exit) {
    Clock::time_point start = g_start.value_or(Clock::now());
    Clock::time_point now = Clock::now(), since;
    {
        std::lock_guard hold(g_line_lock);
        since = exit ? start : g_line_last.value_or(start);
        g_line_last = now;
    }
    double seconds = std::max(std::chrono::duration<double>(now - since).count(), 0.001);
    uint64_t c[COUNTS];
    for (size_t i = 0; i < COUNTS; i++)
        c[i] = exit ? g_total[i].load(std::memory_order_relaxed) : g_window[i].exchange(0, std::memory_order_relaxed);
    uint64_t long_ns = exit ? g_long[2].load(std::memory_order_relaxed) : g_long[1].exchange(0, std::memory_order_relaxed);
    if (!exit) prune_drops();
    auto ms = [](uint64_t ns) { return double(ns) / 1e6; };
    auto mb = [](uint64_t b) { return double(b) / 1048576.0; };
    uint64_t n = 0, ns = 0;
    for (size_t k = 0; k < OFF; k++) {
        n += c[N + k];
        ns += c[NS + k];
    }
    std::string by_n, by_ms;
    for (size_t k = 0; k < OFF; k++) {
        if (k) {
            by_n += ", ";
            by_ms += ", ";
        }
        by_n += std::format("{} {}", CLASS_NAMES[k], c[N + k]);
        by_ms += std::format("{} {:.2f}", CLASS_NAMES[k], ms(c[NS + k]));
    }
    std::string recycle = recycle_on() ? recycle_part(c) : std::string();
    std::string ahead =
        ahead_on() ? std::format("; ahead: handed to the worker {}, made by it {} (made by another first {}, gone before "
                                 "it came {}), its makes let go before any drain {}, left to the drain with {} waiting "
                                 "{}",
                                 c[N_AHEAD_SENT], c[N_AHEAD_MADE], c[N_AHEAD_BEATEN], c[N_AHEAD_GONE], c[N_AHEAD_WASTED],
                                 AHEAD_MOST, c[N_AHEAD_FULL])
                   : std::string();
    logf(Level::Info, MAKE_TARGET,
         "host texture makes (VICIOUS_TEX_MAKE){}: {:.1f} s; on frame threads {} ({}), {:.1f} MB, {:.2f} ms ({}), "
         "longest {:.2f} ms, by length under 0.5 ms {}, 0.5-2 {}, 2-8 {}, 8-30 {}, 30+ {}; off frame threads (texture "
         "thread, ahead worker) {}, {:.1f} MB, {:.2f} ms; where the frame threads' ms went: device size answers {:.2f}, "
         "piece allocation {:.2f} (of it {} allocations that made a heap, {:.2f} ms), placed resource creation {:.2f}, "
         "the rest of the make (queries, naming) {:.2f}; all makes: size answers {:.2f}, allocation {:.2f} ({} heaps "
         "made, {:.2f} ms), creation {:.2f}, rest {:.2f}; placed in a heap made past the target {}, given a heap of "
         "their own {}, refused {}; by who needed it: texture thread {}, drain {}, bind or copy {}, outside the registry "
         "{}; thread class from the submit split {}, from the title's thread sort {}, inferred from who needed it {}, "
         "none {}; of kind: mip handle {}, loaded handle {}, placed view {}, outside the registry {}; kept-store misses "
         "{}, mip handle textures made (each described at a miss) {}; makes of a shape let go in the last {} frames: mip "
         "handle {}, other {}{}{}{}",
         exit ? " at exit, since the start" : ", the last", seconds, n, by_n, mb(c[BYTES_FRAME]), ms(ns), by_ms,
         ms(long_ns), c[N_HIST], c[N_HIST + 1], c[N_HIST + 2], c[N_HIST + 3], c[N_HIST + 4], c[N + OFF],
         mb(c[BYTES_OFF]), ms(c[NS + OFF]), ms(c[NS_INFO]), ms(c[NS_ALLOC]), c[N_HEAP], ms(c[NS_HEAP]),
         ms(c[NS_CREATE]), ms(c[NS_REST]), ms(c[NS_INFO_ALL]), ms(c[NS_ALLOC_ALL]), c[N_HEAP_ALL], ms(c[NS_HEAP_ALL]),
         ms(c[NS_CREATE_ALL]), ms(c[NS_REST_ALL]), c[N_PAST_TARGET], c[N_OWN_HEAP], c[N_REFUSED], c[N_BY],
         c[N_BY + 1], c[N_BY + 2], c[N_BY + 3], c[N_SRC], c[N_SRC + 1], c[N_SRC + 2], c[N_SRC + 3], c[N_KIND],
         c[N_KIND + 1], c[N_KIND + 2], c[N_KIND + 3], c[N_MISS], c[N_FROM_MISS], DROP_WINDOW, c[N_RECYCLABLE],
         c[N_RECYCLABLE_OTHER], recycle, ahead, ready_part());
    account_line(exit);
}

void report_every() {
    for (;;) {
        Sleep(5000);
        report_line(false);
    }
}

}  // namespace

bool texheap_bytes(uint64_t& heaps, uint64_t& taken) {
    if (!g_allocator) return false;
    vicious_d3d12ma_bytes(g_allocator, &heaps, &taken);
    return true;
}

bool texheap_blocks(uint64_t& blocks, uint64_t& pooled, uint64_t& all) {
    if (!g_allocator) return false;
    uint64_t taken = 0;
    vicious_d3d12ma_blocks(g_allocator, &blocks, &pooled);
    vicious_d3d12ma_bytes(g_allocator, &all, &taken);
    return true;
}

bool texheap_room(uint64_t& spare, uint64_t& room) {
    uint64_t heaps = 0, taken = 0;
    if (!texheap_bytes(heaps, taken)) return false;
    spare = heaps > taken ? heaps - taken : 0;
    const uint64_t cap = room_cap();
    room = cap ? std::min(spare, cap) : spare;
    return true;
}

}  // namespace vicious::gpu::memory

using namespace vicious::gpu::memory;

extern "C" {

// A host texture placed in a heap (referenced), or NULL; `file`/`line`
// name the caller for the made account.
void* vicious_gpu_texheap_texture(const void* desc_, int32_t state, const char* file, size_t file_len,
                                  uint32_t line) {
    auto* desc = static_cast<const D3D12_RESOURCE_DESC*>(desc_);
    ID3D12Device* device = host_device();
    void* heaps = device ? allocator() : nullptr;
    if (!heaps) return nullptr;
    ID3D12Resource* texture = nullptr;
    uint64_t bytes = 0, saved = 0;
    uint32_t how = 0;
    bool timing = report_on();
    auto from = Clock::now();
    int32_t grow = may_grow(TEXHEAP_BLOCK) ? 1 : 0;
    uint64_t timed[5] = {};
    HRESULT made =
        timing ? vicious_d3d12ma_texture_timed(heaps, device, desc, state, grow, &texture, &bytes, &how, &saved, timed)
               : vicious_d3d12ma_texture(heaps, device, desc, state, grow, &texture, &bytes, &how, &saved);
    if (timing) placed(from, timed, bytes, how, SUCCEEDED(made) && texture);
    ready_ask();
    if (FAILED(made) || !texture) {
        texheap_refused.fetch_add(1, std::memory_order_relaxed);
        static std::once_flag said;
        std::call_once(said, [&] {
            logf(Level::Error, TARGET,
                 "placed textures: a host texture could not be placed in a heap: none is made (said once) error={:#x} "
                 "bytes={}",
                 uint32_t(made), bytes);
        });
        release(texture);
        return nullptr;
    }
    constexpr size_t PAST_TARGET = 4, OWN_HEAP = 5, PLACED = 6, PLACED_SMALL = 7, PLACED_SMALL_SAVED = 8;
    if ((how & 3) == 1) {
        vicious_gpu_cardmem_add(PAST_TARGET, 1);
        texheap_past_target_all.fetch_add(1, std::memory_order_relaxed);
    } else if ((how & 3) == 2) {
        vicious_gpu_cardmem_add(OWN_HEAP, 1);
    }
    vicious_gpu_cardmem_add(PLACED, 1);
    if (how & 4) {
        vicious_gpu_cardmem_add(PLACED_SMALL, 1);
        vicious_gpu_cardmem_add(PLACED_SMALL_SAVED, saved);
    }
    static constexpr std::string_view WHAT = "texture placed in a heap";
    vicious_gpu_made_at(WHAT.data(), WHAT.size(), file, file_len, line, bytes);
    return texture;
}

int32_t vicious_gpu_texheap_bytes(uint64_t out[2]) { return texheap_bytes(out[0], out[1]) ? 1 : 0; }

int32_t vicious_gpu_texheap_room(uint64_t out[2]) { return texheap_room(out[0], out[1]) ? 1 : 0; }

int32_t vicious_gpu_texheap_textures_low(void) { return textures_low() ? 1 : 0; }

// ---- make ----

int32_t vicious_gpu_texmake_report_on(void) { return report_on() ? 1 : 0; }

void vicious_gpu_texmake_begin(uint8_t maker, uint8_t kind) {
    if (!report_on()) return;
    t_cur = Cur{Clock::now(), maker, kind, {}, 0, 0, false};
}

void vicious_gpu_texmake_end(int32_t made, const void* desc_) {
    auto* desc = static_cast<const D3D12_RESOURCE_DESC*>(desc_);
    if (!t_cur) return;
    Cur cur = *t_cur;
    t_cur.reset();
    record(cur, ns_since(cur.from), made && cur.placed, desc);
}

// Makes and their ns on frame threads since the start, if on.
int32_t vicious_gpu_texmake_frame_makes(uint64_t* n, uint64_t* ns) {
    if (!report_on()) return 0;
    *n = 0;
    *ns = 0;
    for (size_t c = RENDER; c <= OTHER; c++) {
        *n += g_total[N + c].load(std::memory_order_relaxed);
        *ns += g_total[NS + c].load(std::memory_order_relaxed);
    }
    return 1;
}

void vicious_gpu_texmake_kept_miss(void) {
    if (report_on()) add(N_MISS, 1);
}

void vicious_gpu_texmake_let_go(const void* desc_) {
    auto* desc = static_cast<const D3D12_RESOURCE_DESC*>(desc_);
    if (report_on()) note_drop(*desc);
}

const char* vicious_gpu_texmake_header(void) {
    return ",tex_make_n,tex_make_mb,tex_make_ms,tex_make_long_ms,tex_make_render_n,tex_make_rec_n,tex_make_submit_n,"
           "tex_make_other_n,tex_make_render_ms,tex_make_rec_ms,tex_make_submit_ms,tex_make_other_ms,tex_make_off_n,"
           "tex_make_off_ms,tex_make_alloc_ms,tex_make_heap_n,tex_make_heap_ms,tex_make_create_ms,tex_make_rest_ms,"
           "tex_make_recyclable_n,tex_kept_miss_n,tex_make_from_miss_n,tex_park_taken_n,tex_parked_mb";
}

int32_t vicious_gpu_texmake_frame_columns(float out[24]) {
    if (!report_on()) return 0;
    uint64_t c[COUNTS];
    for (size_t i = 0; i < COUNTS; i++) c[i] = g_frame[i].exchange(0, std::memory_order_relaxed);
    uint64_t long_ns = g_long[0].exchange(0, std::memory_order_relaxed);
    auto ms = [](uint64_t ns) { return float(double(ns) / 1e6); };
    uint64_t n = 0, ns = 0;
    for (size_t k = 0; k < OFF; k++) {
        n += c[N + k];
        ns += c[NS + k];
    }
    const float mb = float(1 << 20);
    float v[24] = {float(n),
                   float(c[BYTES_FRAME]) / mb,
                   ms(ns),
                   ms(long_ns),
                   float(c[N + RENDER]),
                   float(c[N + RECORDING]),
                   float(c[N + SUBMIT]),
                   float(c[N + OTHER]),
                   ms(c[NS + RENDER]),
                   ms(c[NS + RECORDING]),
                   ms(c[NS + SUBMIT]),
                   ms(c[NS + OTHER]),
                   float(c[N + OFF]),
                   ms(c[NS + OFF]),
                   ms(c[NS_ALLOC]),
                   float(c[N_HEAP]),
                   ms(c[NS_HEAP]),
                   ms(c[NS_CREATE]),
                   ms(c[NS_REST] + c[NS_INFO]),
                   float(c[N_RECYCLABLE]),
                   float(c[N_MISS]),
                   float(c[N_FROM_MISS]),
                   float(c[N_TAKEN]),
                   float(g_parked_bytes.load(std::memory_order_relaxed)) / mb};
    std::copy(v, v + 24, out);
    return 1;
}

// Hands `weak` (the mip handles' job, cpp\gpu\mips: its own) to the ahead worker.
void vicious_gpu_texmake_ahead(void* weak) {
    if (!ahead_on()) {
        vicious_gpu_mips_ahead_drop(weak);
        return;
    }
    {
        std::lock_guard hold(g_ahead_lock);
        if (!g_ahead_started) {
            g_ahead_started = true;
            try {
                std::thread(ahead_worker).detach();
                g_ahead_ok = true;
            } catch (...) {
                log(Level::Warn, MAKE_TARGET,
                    "VICIOUS_TEX_MAKE=ahead: the worker was not started; makes stay where they are");
            }
        }
        if (!g_ahead_ok) {
            vicious_gpu_mips_ahead_drop(weak);
            return;
        }
        if (g_ahead.size() >= AHEAD_MOST) {
            vicious_gpu_mips_ahead_drop(weak);
            add(N_AHEAD_FULL, 1);
            return;
        }
        g_ahead.push_back(weak);
    }
    g_ahead_cv.notify_one();
    add(N_AHEAD_SENT, 1);
}

int32_t vicious_gpu_texmake_on_worker(void) { return t_worker ? 1 : 0; }
void vicious_gpu_texmake_ahead_made(void) { add(N_AHEAD_MADE, 1); }
void vicious_gpu_texmake_ahead_wasted(void) { add(N_AHEAD_WASTED, 1); }

// Parks `texture` (owned): 1 when parked (taken over), 0 when the caller
// keeps it.
int32_t vicious_gpu_texmake_park(uint8_t kind, const void* desc_, void* texture, uint64_t bytes,
                                 int32_t state, uint32_t queued) {
    auto* desc = static_cast<const D3D12_RESOURCE_DESC*>(desc_);
    if (!recycle_on() || kind != KIND_MIP) return 0;
    if (queued > 0) {
        add(N_PARK_UNSURE, 1);
        return 0;
    }
    uint64_t cap = recycle_cap();
    if (bytes == 0 || bytes > cap) return 0;
    Key k = key(*desc);
    std::vector<ID3D12Resource*> evicted;
    {
        std::lock_guard hold(g_park_lock);
        uint64_t s = ++g_park.seq;
        g_park.by[k].push_back(Parked{s, static_cast<ID3D12Resource*>(texture), bytes, vicious_gpu_started(), state});
        g_park.order.emplace(s, k);
        g_park.bytes += bytes;
        while (g_park.bytes > cap) {
            auto p = g_park.pop_oldest();
            if (!p) break;
            evicted.push_back(p->texture);
        }
        publish(g_park);
    }
    add(N_PARKED, 1);
    add(N_EVICT_CAP, evicted.size());
    for (auto* t : evicted) retire(t);
    return 1;
}

// A parked texture of `desc`'s shape the card is done with (owned by the
// caller), its bytes and state; NULL for none.
void* vicious_gpu_texmake_take(uint8_t kind, const void* desc_, uint64_t* bytes, int32_t* state) {
    auto* desc = static_cast<const D3D12_RESOURCE_DESC*>(desc_);
    if (!recycle_on() || kind != KIND_MIP) return nullptr;
    auto from = Clock::now();
    Key k = key(*desc);
    uint64_t done = finished();
    Parked p;
    {
        std::lock_guard hold(g_park_lock);
        auto q = g_park.by.find(k);
        if (q == g_park.by.end()) return nullptr;
        auto i = std::find_if(q->second.begin(), q->second.end(), [&](const Parked& x) { return x.started <= done; });
        if (i == q->second.end()) return nullptr;
        p = *i;
        q->second.erase(i);
        if (q->second.empty()) g_park.by.erase(q);
        g_park.order.erase(p.seq);
        g_park.bytes -= p.bytes;
        publish(g_park);
    }
    p.texture->AddRef();
    ULONG refs = p.texture->Release();
    D3D12_RESOURCE_DESC made = p.texture->GetDesc();
    constexpr int32_t REST = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    size_t failed = refs != 1                                                 ? N_STILL_REFERENCED
                    : !(key(made) == k)                                       ? N_DESC_DIFFERS
                    : p.state != D3D12_RESOURCE_STATE_COPY_DEST && p.state != REST ? N_STATE_MISMATCH
                                                                              : 0;
    if (failed) {
        add(failed, 1);
        static std::once_flag said;
        std::call_once(said, [&] {
            logf(Level::Error, MAKE_TARGET,
                 "VICIOUS_TEX_MAKE=recycle: a parked texture failed a check at its take (still referenced, another "
                 "description, or a state not its own): retired, a new one made (said once; counted) refs={} state={}",
                 refs, p.state);
        });
        retire(p.texture);
        return nullptr;
    }
    t_cur.reset();
    add(N_TAKEN, 1);
    add(NS_TAKEN, ns_since(from));
    *bytes = p.bytes;
    *state = p.state;
    return p.texture;
}

// Retires the oldest parked texture for the card's budget: its bytes, or 0.
uint64_t vicious_gpu_texmake_evict_for_budget(void) {
    if (!recycle_on()) return 0;
    std::optional<Parked> p;
    {
        std::lock_guard hold(g_park_lock);
        p = g_park.pop_oldest();
        if (!p) return 0;
        publish(g_park);
    }
    add(N_EVICT_BUDGET, 1);
    retire(p->texture);
    return p->bytes;
}

}  // extern "C"

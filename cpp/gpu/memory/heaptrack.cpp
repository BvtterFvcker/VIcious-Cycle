// `VICIOUS_HEAP_TRACK=report` (or 1): the tracked blocks' live bytes by
// size class, and sampled call sites: one sample per 4 MB a thread
// allocates, and every allocation of that size or more. A line every 60 s
// and at exit. The tracked blocks are resource.cpp's zeroed, aligned ones
// (`zeroed_block`, `free_block` call `made` and `freed`); nothing here
// allocates on that path.

#include <algorithm>
#include <chrono>
#include <thread>

#include "gpu/memory/shared.h"

namespace vicious::gpu::memory {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::heaptrack";
constexpr uint64_t STEP = 4ull << 20;
constexpr size_t DEPTH = 10, SITES = 4096, SLOTS = size_t(1) << 17, FILTER = size_t(1) << 18, SHARDS = 16,
                 CLASSES = 12, PROBE = 64;

constexpr uint8_t UNKNOWN = 0, OFF = 1, ON = 2;
std::atomic<uint8_t> g_mode{UNKNOWN};

bool init() {
    wchar_t v[16] = {};
    DWORD n = GetEnvironmentVariableW(L"VICIOUS_HEAP_TRACK", v, 16);
    bool on = (n == 6 && std::wstring_view(v, 6) == L"report") || (n == 1 && v[0] == L'1');
    g_mode.store(on ? ON : OFF, std::memory_order_relaxed);
    return on;
}

inline bool on() {
    switch (g_mode.load(std::memory_order_relaxed)) {
    case ON:
        return true;
    case OFF:
        return false;
    default:
        return init();
    }
}

struct alignas(64) Shard {
    std::atomic<int64_t> bytes[CLASSES];
    std::atomic<int64_t> blocks[CLASSES];
};
Shard g_shard[SHARDS];
std::atomic<size_t> g_next_shard{0};

size_t size_class(size_t size) {
    size_t c = 0, bound = 64;
    while (c < CLASSES - 1 && size >= bound) {
        bound <<= 2;
        c++;
    }
    return c;
}

const char* const CLASS_NAMES[CLASSES] = {"<64", "<256", "<1K", "<4K", "<16K", "<64K",
                                          "<256K", "<1M", "<4M", "<16M", "<64M", "64M+"};

struct Site {
    std::atomic<uint32_t> hash;
    std::atomic<size_t> frames[DEPTH];
    std::atomic<int64_t> live;
    std::atomic<int64_t> samples;
};
Site g_site[SITES];

struct Slot {
    std::atomic<size_t> at;
    std::atomic<uint32_t> site;
    std::atomic<uint64_t> weight;
};
Slot g_slot[SLOTS];
std::atomic<uint8_t> g_filtered[FILTER];
std::atomic<uint64_t> g_counts[3];

thread_local size_t t_shard = SIZE_MAX;
thread_local uint64_t t_since = 0;
thread_local bool t_busy = false;

size_t hash(size_t at) { return size_t((uint64_t(at) >> 4) * 0x9E3779B97F4A7C15ull >> 20); }

Shard& shard() {
    if (t_shard == SIZE_MAX) t_shard = g_next_shard.fetch_add(1, std::memory_order_relaxed) % SHARDS;
    return g_shard[t_shard];
}

void sample(size_t at, uint64_t weight) {
    auto t = std::chrono::steady_clock::now();
    void* frames[DEPTH] = {};
    ULONG h = 0;
    size_t n = RtlCaptureStackBackTrace(3, DEPTH, frames, &h);
    g_counts[0].fetch_add(1, std::memory_order_relaxed);
    g_counts[1].fetch_add(uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t).count()),
                          std::memory_order_relaxed);
    uint32_t key = uint32_t(h) | 1;
    size_t site = SIZE_MAX, start = key % SITES;
    for (size_t k = 0; k < PROBE && site == SIZE_MAX; k++) {
        size_t i = (start + k) % SITES;
        Site& s = g_site[i];
        uint32_t v = s.hash.load(std::memory_order_relaxed);
        if (v == 0) {
            uint32_t zero = 0;
            if (s.hash.compare_exchange_strong(zero, key, std::memory_order_relaxed)) {
                for (size_t d = 0; d < n; d++) s.frames[d].store(size_t(frames[d]), std::memory_order_relaxed);
                site = i;
            } else if (s.hash.load(std::memory_order_relaxed) == key) {
                site = i;
            }
        } else if (v == key) {
            site = i;
        }
    }
    if (site == SIZE_MAX) {
        g_counts[2].fetch_add(1, std::memory_order_relaxed);
        return;
    }
    size_t first = hash(at) % SLOTS;
    for (size_t k = 0; k < PROBE; k++) {
        Slot& slot = g_slot[(first + k) % SLOTS];
        size_t was = slot.at.load(std::memory_order_relaxed);
        if ((was == 0 || was == 1) && slot.at.compare_exchange_strong(was, at, std::memory_order_relaxed)) {
            slot.site.store(uint32_t(site), std::memory_order_relaxed);
            slot.weight.store(weight, std::memory_order_relaxed);
            g_site[site].live.fetch_add(int64_t(weight), std::memory_order_relaxed);
            g_site[site].samples.fetch_add(1, std::memory_order_relaxed);
            g_filtered[hash(at) % FILTER].fetch_add(1, std::memory_order_relaxed);
            return;
        }
    }
    g_counts[2].fetch_add(1, std::memory_order_relaxed);
}

void made(void* at, size_t size) {
    size_t c = size_class(size);
    Shard& s = shard();
    s.bytes[c].fetch_add(int64_t(size), std::memory_order_relaxed);
    s.blocks[c].fetch_add(1, std::memory_order_relaxed);
    uint64_t weight;
    if (size >= STEP) {
        weight = size;
    } else {
        uint64_t n = t_since + size;
        if (n < STEP) {
            t_since = n;
            return;
        }
        t_since = n - STEP;
        weight = STEP;
    }
    if (t_busy) return;
    t_busy = true;
    sample(size_t(at), weight);
    t_busy = false;
}

void freed(void* p, size_t size) {
    size_t c = size_class(size);
    Shard& s = shard();
    s.bytes[c].fetch_sub(int64_t(size), std::memory_order_relaxed);
    s.blocks[c].fetch_sub(1, std::memory_order_relaxed);
    size_t at = size_t(p);
    auto& f = g_filtered[hash(at) % FILTER];
    if (f.load(std::memory_order_relaxed) == 0) return;
    size_t first = hash(at) % SLOTS;
    for (size_t k = 0; k < PROBE; k++) {
        Slot& slot = g_slot[(first + k) % SLOTS];
        size_t v = slot.at.load(std::memory_order_relaxed);
        if (v == 0) return;
        if (v == at) {
            size_t expect = at;
            if (slot.at.compare_exchange_strong(expect, 1, std::memory_order_relaxed)) {
                size_t site = slot.site.load(std::memory_order_relaxed);
                g_site[site].live.fetch_sub(int64_t(slot.weight.load(std::memory_order_relaxed)),
                                            std::memory_order_relaxed);
                uint8_t n = f.load(std::memory_order_relaxed);
                while (n > 0 && !f.compare_exchange_weak(n, uint8_t(n - 1), std::memory_order_relaxed)) {
                }
            }
            return;
        }
    }
}

std::string place(size_t at) {
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(at), &module))
        return std::format("{:#x}", at);
    wchar_t name[260];
    DWORD n = GetModuleFileNameW(module, name, 260);
    std::wstring full(name, n);
    size_t cut = full.find_last_of(L"\\/");
    std::wstring short_name = cut == std::wstring::npos ? full : full.substr(cut + 1);
    std::string narrow;
    for (wchar_t ch : short_name) narrow += ch < 128 ? char(ch) : '?';
    return std::format("{}+{:#x}", narrow, at - size_t(module));
}

std::string chain(size_t i) {
    std::string text;
    for (auto& f : g_site[i].frames) {
        size_t at = f.load(std::memory_order_relaxed);
        if (at == 0) break;
        if (!text.empty()) text += " < ";
        text += place(at);
    }
    return text;
}

void line(std::vector<int64_t>& before, const char* when) {
    auto mb = [](int64_t b) { return double(b) / double(1 << 20); };
    int64_t bytes[CLASSES] = {}, blocks[CLASSES] = {};
    for (auto& s : g_shard)
        for (size_t c = 0; c < CLASSES; c++) {
            bytes[c] += s.bytes[c].load(std::memory_order_relaxed);
            blocks[c] += s.blocks[c].load(std::memory_order_relaxed);
        }
    std::string classes;
    int64_t all_bytes = 0, all_blocks = 0;
    for (size_t c = 0; c < CLASSES; c++) {
        all_bytes += bytes[c];
        all_blocks += blocks[c];
        if (blocks[c] == 0) continue;
        if (!classes.empty()) classes += ", ";
        classes += std::format("{} {:.0f} MB in {}", CLASS_NAMES[c], mb(bytes[c]), blocks[c]);
    }
    struct Live {
        size_t i;
        int64_t live, grew;
    };
    std::vector<Live> live;
    for (size_t i = 0; i < SITES; i++)
        if (g_site[i].hash.load(std::memory_order_relaxed) != 0) {
            int64_t l = g_site[i].live.load(std::memory_order_relaxed);
            live.push_back({i, l, l - before[i]});
        }
    auto show = [&](std::vector<Live> v, bool by_growth) {
        std::stable_sort(v.begin(), v.end(),
                         [&](const Live& a, const Live& b) { return by_growth ? a.grew > b.grew : a.live > b.live; });
        std::string text;
        for (size_t k = 0; k < v.size() && k < 15; k++) {
            if (!text.empty()) text += " | ";
            text += std::format("[{}] live {:.0f} MB grew {:+.0f} MB: {}", k + 1, mb(v[k].live), mb(v[k].grew),
                                chain(v[k].i));
        }
        return text;
    };
    uint64_t samples = g_counts[0].load(std::memory_order_relaxed), ns = g_counts[1].load(std::memory_order_relaxed),
             dropped = g_counts[2].load(std::memory_order_relaxed);
    logf(Level::Info, TARGET,
         "heap track (VICIOUS_HEAP_TRACK){}: the tracked blocks' live bytes {:.0f} MB in {} blocks ({}); samples {} "
         "(mean capture {:.1f} us), dropped {}; sites {}; top 15 by live sampled bytes: {}",
         when, mb(all_bytes), all_blocks, classes, samples, double(ns) / double(std::max<uint64_t>(samples, 1)) / 1e3,
         dropped, live.size(), show(live, false));
    logf(Level::Info, TARGET, "heap track (VICIOUS_HEAP_TRACK){}: top 15 by growth since the last line: {}", when,
         show(live, true));
    for (auto& l : live) before[l.i] = l.live;
}

void at_exit() {
    std::vector<int64_t> before(SITES, 0);
    line(before, " (at exit; growth = since the start)");
}

void every_minute() {
    std::vector<int64_t> before(SITES, 0);
    for (;;) {
        Sleep(60'000);
        line(before, "");
    }
}

}  // namespace

}  // namespace vicious::gpu::memory

using namespace vicious::gpu::memory;

extern "C" {

int32_t vicious_gpu_heaptrack_on(void) { return on() ? 1 : 0; }
void vicious_gpu_heaptrack_made(void* at, size_t size) { made(at, size); }
void vicious_gpu_heaptrack_freed(void* at, size_t size) { freed(at, size); }

void vicious_gpu_heaptrack_start(void) {
    if (!on()) return;
    logf(Level::Info, TARGET,
         "VICIOUS_HEAP_TRACK=report: the tracked blocks' live bytes by size class, and sampled call sites (one sample "
         "per {} MB a thread allocates, every allocation of that size or more), a line every 60 s and at exit",
         STEP >> 20);
    on_exit(at_exit);
    spawn("vicious heap track", every_minute);
}

}  // extern "C"

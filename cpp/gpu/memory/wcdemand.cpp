// The title's write-combined heap committed on demand: the heap's range is
// reserved, each allocation's pages committed when the title's allocator
// hands it out and decommitted when it is freed (pages another live
// allocation shares stay). An access outside a live allocation commits its
// page from a vectored handler, counted.

#include <map>

#include "bridge/gpupresent.h"
#include "gpu/memory/shared.h"
#include "bridge/gpumirror.h"

namespace vicious::gpu::memory {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::wcdemand";
constexpr size_t PAGE = 4096;
constexpr size_t COMMITS = 4, COMMIT_NS = 5, DECOMMITS = 6, DECOMMIT_NS = 7;

std::atomic<size_t> g_allocator{0};
std::atomic<size_t> g_range[2];
std::atomic<size_t> g_protect{0};
std::mutex g_live_lock;
std::map<size_t, size_t> g_live;
std::atomic<uint64_t> g_counts[8];
std::atomic<uint64_t> g_figures_frame{0};

size_t up(size_t v) { return (v + PAGE - 1) & ~(PAGE - 1); }

bool in_range(size_t at) {
    size_t base = g_range[0].load(std::memory_order_relaxed);
    return base != 0 && base <= at && at < g_range[1].load(std::memory_order_relaxed);
}

uint64_t ns_since(std::chrono::steady_clock::time_point t) {
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t).count());
}

LONG CALLBACK outside(EXCEPTION_POINTERS* info) {
    const EXCEPTION_RECORD& r = *info->ExceptionRecord;
    if (r.ExceptionCode != EXCEPTION_ACCESS_VIOLATION || r.NumberParameters < 2) return EXCEPTION_CONTINUE_SEARCH;
    size_t what = r.ExceptionInformation[0], at = r.ExceptionInformation[1];
    if (what > 1 || !in_range(at)) return EXCEPTION_CONTINUE_SEARCH;
    size_t page = at & ~(PAGE - 1);
    if (!VirtualAlloc(reinterpret_cast<void*>(page), PAGE, MEM_COMMIT, DWORD(g_protect.load(std::memory_order_relaxed))))
        return EXCEPTION_CONTINUE_SEARCH;
    if (g_counts[2].fetch_add(1, std::memory_order_relaxed) < 8)
        logf(Level::Warn, TARGET,
             "write-combined heap: an access outside a live allocation, its page committed at={:#x} code={:#x} write={}",
             at, size_t(r.ExceptionAddress), what == 1);
    return EXCEPTION_CONTINUE_EXECUTION;
}

void install() {
    static std::once_flag once;
    std::call_once(once, [] { AddVectoredExceptionHandler(1, outside); });
}

// The submit split's measure of a host memory call while it lives.
struct Vm {
    uint64_t began = vicious_gpu_split_vm_begin();
    ~Vm() {
        if (began) vicious_gpu_split_vm_end(began);
    }
};

}  // namespace

bool wcdemand_figures(uint64_t counts[4], double rates[4]) {
    if (g_range[0].load(std::memory_order_relaxed) == 0) return false;
    uint64_t now = presented();
    uint64_t was = g_figures_frame.exchange(now, std::memory_order_relaxed);
    double frames = double(std::max<uint64_t>(now > was ? now - was : 0, 1));
    const size_t at[4] = {COMMITS, COMMIT_NS, DECOMMITS, DECOMMIT_NS};
    for (size_t i = 0; i < 4; i++) {
        double n = double(g_counts[at[i]].exchange(0, std::memory_order_relaxed)) / frames;
        rates[i] = (at[i] == COMMIT_NS || at[i] == DECOMMIT_NS) ? n / 1e6 : n;
    }
    for (size_t i = 0; i < 4; i++) counts[i] = g_counts[i].load(std::memory_order_relaxed);
    return true;
}

}  // namespace vicious::gpu::memory

using namespace vicious::gpu::memory;

extern "C" {

void vicious_gpu_wcdemand_arm(size_t allocator) { g_allocator.store(allocator, std::memory_order_relaxed); }

int32_t vicious_gpu_wcdemand_on_demand(uint32_t kind, uint64_t flags, uint32_t protect) {
    return g_allocator.load(std::memory_order_relaxed) != 0 && vicious_gpu_regions_is_wc_heap(kind, flags, protect) ? 1 : 0;
}

void vicious_gpu_wcdemand_reserved(size_t base, size_t len, uint32_t protect) {
    g_protect.store(protect, std::memory_order_relaxed);
    g_range[1].store(base + len, std::memory_order_relaxed);
    g_range[0].store(base, std::memory_order_relaxed);
    install();
}

void vicious_gpu_wcdemand_allocated(size_t allocator, size_t at, size_t len) {
    if (at == 0 || allocator != g_allocator.load(std::memory_order_relaxed) || !in_range(at)) return;
    Vm vm;
    len = std::max<size_t>(len, 1);
    size_t from = at & ~(PAGE - 1), to = up(at + len);
    std::lock_guard hold(g_live_lock);
    g_live[at] = len;
    auto started = std::chrono::steady_clock::now();
    void* done = VirtualAlloc(reinterpret_cast<void*>(from), to - from, MEM_COMMIT,
                              DWORD(g_protect.load(std::memory_order_relaxed)));
    uint64_t ns = ns_since(started);
    g_counts[COMMIT_NS].fetch_add(ns, std::memory_order_relaxed);
    g_counts[COMMITS].fetch_add(1, std::memory_order_relaxed);
    if (!done) {
        DWORD error = GetLastError();
        g_counts[3].fetch_add(1, std::memory_order_relaxed);
        logf(Level::Error, TARGET, "write-combined heap: an allocation's pages could not be committed at={:#x} len={} error={}",
             at, len, error);
        return;
    }
    uint64_t now = g_counts[0].fetch_add(to - from, std::memory_order_relaxed) + (to - from);
    fetch_max(g_counts[1], now);
}

void vicious_gpu_wcdemand_freeing(size_t allocator, size_t at) {
    if (at == 0 || allocator != g_allocator.load(std::memory_order_relaxed) || !in_range(at)) return;
    Vm vm;
    std::lock_guard hold(g_live_lock);
    auto found = g_live.find(at);
    if (found == g_live.end()) return;
    size_t len = found->second;
    g_live.erase(found);
    auto above_it = g_live.lower_bound(at);
    size_t below = 0;
    if (above_it != g_live.begin()) {
        auto b = std::prev(above_it);
        below = b->first + b->second;
    }
    size_t above = above_it == g_live.end() ? SIZE_MAX : above_it->first;
    size_t from = std::max(at & ~(PAGE - 1), up(below));
    size_t to = std::min(up(at + len), above & ~(PAGE - 1));
    g_counts[0].fetch_sub(up(at + len) - (at & ~(PAGE - 1)), std::memory_order_relaxed);
    if (from >= to) return;
    auto started = std::chrono::steady_clock::now();
    VirtualFree(reinterpret_cast<void*>(from), to - from, MEM_DECOMMIT);
    uint64_t ns = ns_since(started);
    g_counts[DECOMMIT_NS].fetch_add(ns, std::memory_order_relaxed);
    g_counts[DECOMMITS].fetch_add(1, std::memory_order_relaxed);
}

}  // extern "C"

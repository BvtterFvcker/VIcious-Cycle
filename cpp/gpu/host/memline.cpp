// "memory, last minute" (VICIOUS_MEMORY_LINE=1, off by default: its walk of
// the address space once a minute can hold the game for a moment on a large
// process): where the process's memory is and what of it changed since the
// line before, so a long run's log names what grows.
//
// The process: private bytes (what the system charges it), working set and of
// it private, the PC's available memory, and the PC's commit (used and limit:
// a commit limit reached ends the process while RAM is still free). Then the
// address space by kind, committed bytes (a walk of VirtualQuery): the title's
// heaps (private at console addresses), the title's pages (mapped at console
// addresses), the process heaps (HeapSummary), write-combined (the driver's
// buffers the CPU writes), the rest of the private memory at host addresses,
// mappings at host addresses (the driver's shader cache, files, sections).
// Last, the layer's own pools by place (hostmem.cpp).
#include <windows.h>

#include <psapi.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <format>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "bridge/gpumem.h"
#include "bridge/gpuresource.h"
#include "gpu/host/host.h"

namespace vicious::gpu::host::memline {

namespace {

constexpr std::string_view LINE_TARGET = "vicious_gpu::memline";

// Console addresses lie below this.
constexpr uintptr_t HOST = uintptr_t(1) << 40;

constexpr size_t FIGURES = 14;
using Figures = std::array<uint64_t, FIGURES>;
constexpr const char* NAMES[FIGURES] = {
    "private",
    "working set",
    "of it private",
    "PC available",
    "PC commit used",
    "PC commit limit",
    "title heaps (private, console addresses)",
    "title pages (mapped, console addresses)",
    "host private: process heaps",
    "write-combined",
    "other",
    "host mappings (driver shader cache, files, sections)",
    "the layer's pools in the PC's memory",
    "on the card",
};

// The sum a committed region counts in: title private, title mapped, host
// private (write-combined left out), write-combined, host mapped; none for
// programs and libraries.
std::optional<size_t> kind(uintptr_t allocation, DWORD type, DWORD protect) {
    const bool console = allocation < HOST;
    if (type == MEM_PRIVATE) return console ? 0 : (protect & PAGE_WRITECOMBINE) ? 3 : 2;
    if (type == MEM_MAPPED) return console ? 1 : 4;
    return std::nullopt;
}

std::array<uint64_t, 5> walk() {
    std::array<uint64_t, 5> sums{};
    uintptr_t at = 0;
    for (;;) {
        MEMORY_BASIC_INFORMATION m{};
        if (VirtualQuery(reinterpret_cast<const void*>(at), &m, sizeof m) == 0) break;
        if (m.State == MEM_COMMIT)
            if (const auto i = kind(reinterpret_cast<uintptr_t>(m.AllocationBase), m.Type, m.Protect))
                sums[*i] += m.RegionSize;
        const uintptr_t next = reinterpret_cast<uintptr_t>(m.BaseAddress) + m.RegionSize;
        if (next <= at) break;
        at = next;
    }
    return sums;
}

// Bytes committed by the process's heaps.
uint64_t heaps() {
    std::vector<HANDLE> handles(256);
    const DWORD n = GetProcessHeaps(DWORD(handles.size()), handles.data());
    handles.resize(std::min<size_t>(n, handles.size()));
    uint64_t sum = 0;
    for (const HANDLE h : handles) {
        HEAP_SUMMARY s{};
        s.cb = sizeof s;
        if (HeapSummary(h, 0, &s)) sum += s.cbCommitted;
    }
    return sum;
}

Figures figures() {
    PROCESS_MEMORY_COUNTERS c{};
    c.cb = sizeof c;
    K32GetProcessMemoryInfo(GetCurrentProcess(), &c, c.cb);
    PERFORMANCE_INFORMATION perf{};
    perf.cb = sizeof perf;
    const bool have_perf = K32GetPerformanceInfo(&perf, perf.cb) != 0;
    const auto [title_private, title_mapped, host_private, write_combined, host_mapped] = walk();
    const uint64_t process_heaps = std::min(heaps(), host_private);
    vicious_gpu_account a{};
    vicious_gpu_hostmem_now(&a);
    return Figures{
        uint64_t(c.PagefileUsage),
        uint64_t(c.WorkingSetSize),
        private_resident(),
        available_physical_ram().value_or(0),
        have_perf ? uint64_t(perf.CommitTotal) * perf.PageSize : 0,
        have_perf ? uint64_t(perf.CommitLimit) * perf.PageSize : 0,
        title_private,
        title_mapped,
        process_heaps,
        write_combined,
        host_private - process_heaps,
        host_mapped,
        vicious_gpu_hostmem_total(&a, 1),
        vicious_gpu_hostmem_total(&a, 0),
    };
}

// Each figure and its change.
std::string text(const Figures& now, const Figures& last) {
    const auto mb = [](uint64_t b) { return int64_t(b >> 20); };
    bool first = true;
    for (const uint64_t b : last) first = first && b == 0;
    std::array<std::string, FIGURES> p;
    for (size_t i = 0; i < FIGURES; ++i)
        p[i] = first ? std::format("{} {}", NAMES[i], mb(now[i]))
                     : std::format("{} {} ({:+})", NAMES[i], mb(now[i]), mb(now[i]) - mb(last[i]));
    return std::format("process: {}, {}, {}; {}, {}, {}; committed: {}, {}, {}, {}, {}, {}; {}, {}", p[0], p[1], p[2],
                       p[3], p[4], p[5], p[6], p[7], p[8], p[9], p[10], p[11], p[12], p[13]);
}

// The card's memory, in MB: the layer's pools, largest first, and the room
// that stands free in the layer's heaps, by the kind of heap.
std::string card_text() {
    const auto mb = [](uint64_t b) { return b >> 20; };
    vicious_gpu_account a{};
    vicious_gpu_hostmem_now(&a);
    vicious_gpu_figures f{};
    vicious_gpu_cardmem_figures(&f);
    size_t pools[13] = {};
    uint64_t bytes[13] = {}, kinds[7][3] = {};
    std::string named;
    const size_t n = vicious_gpu_hostmem_largest(&a, 0, pools, bytes);
    for (size_t i = 0; i < n; ++i) {
        size_t len = 0;
        const char* name = vicious_gpu_hostmem_pool_name(pools[i], &len);
        named += std::format("{}{} {}", i ? ", " : "", std::string_view(name, len), mb(bytes[i]));
    }
    vicious_gpu_heaps_kinds(kinds);
    const auto heaps = [&](const char* name, size_t k) {
        return std::format("{} {} of {} in {}", name, mb(kinds[k][2]), mb(kinds[k][1]), kinds[k][0]);
    };
    uint64_t twins[2];
    vicious_gpu_resource_twins(twins);
    return std::format(
        "the card, MB: {} in use of {}; {}; free in the layer's heaps {}: textures' {}, {}, {}, {}; {}; {} depth twins {}",
        mb(f.used), mb(f.budget), named, mb(a.free[0]), mb(a.streamed_free), heaps("buffers'", 0),
        heaps("ray tracing's", 4), heaps("streamed geometry's", 5),
        heaps("of it in the PC's memory", 6), twins[0], mb(twins[1]));
}

void run() {
    SetThreadDescription(GetCurrentThread(), L"vicious-memory-line");
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    Figures last{};
    for (;;) {
        Sleep(60'000);
        const Figures now = figures();
        logf(Level::Info, LINE_TARGET, "memory, last minute (MB, change since the line before): {}", text(now, last));
        last = now;
        logf(Level::Info, LINE_TARGET, "{}", card_text());
    }
}

}  // namespace

// At a present: the line's thread started once, when it is on.
void start() {
    static std::once_flag once;
    std::call_once(once, [] {
        std::string v = env("VICIOUS_MEMORY_LINE");
        std::erase_if(v, [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; });
        if (v != "1") return;
        try {
            std::thread(run).detach();
            logf(Level::Info, LINE_TARGET, "memory line: once a minute (VICIOUS_MEMORY_LINE=1)");
        } catch (...) {
            logf(Level::Warn, LINE_TARGET, "memory line: its thread was not made");
        }
    });
}

}  // namespace vicious::gpu::host::memline

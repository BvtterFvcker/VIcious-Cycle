// The graphics driver's shader cache, a file (or two) the driver maps whole
// into the process (under ...\NVIDIA\DXCache\, 16 GB here).
//
// At the start a thread makes one small compute pipeline nothing uses, with a number in its code that is new
// at each start, so that the driver cannot answer from its cache. The driver
// maps and reads the file (gigabytes) at the first pipeline it does not know;
// made here that is paid while the game starts, not at the first new pipeline
// met in play (a stop of seconds).
//
// The pages it has read stay in the process's working set, 8 to 10 GB of them
// after the start. The driver reads most of the file then, and later only the
// entries of the pipelines it makes. So each view is taken out of the working
// set once (VirtualUnlock on memory that is not locked does that): clean pages
// of a file go to the standby list, still in RAM and counted as free, and a
// later read is a soft fault. That begins while the driver still reads
// (give_back_while): left until it is done, its gigabytes, the game's own and
// the files read ahead fill a PC of 24 GB to the last page, Windows takes the
// game's own pages out, and the title stands for seconds. The first look
// after it takes out the rest. Then the thread looks again once a minute, only while
// the PC is short of memory (under 8 GB of RAM or of commit free): with room
// enough, taking pages out frees nothing anyone needs. What a look released is
// told by the process's working set around each call: asking which of the
// views' 4 million pages are in it would hold its lock, which every page fault
// of the process takes, for a second in all.
#include "gpu/pipeline/shared.h"
#include "core/pc.h"

#include <d3d12.h>
#include <d3dcompiler.h>
#include <psapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <system_error>
#include <thread>

namespace vicious::gpu::pipeline {

namespace {

constexpr const char* TARGET = "vicious_gpu::drivercache";
using Clock = std::chrono::steady_clock;
using View = std::pair<size_t, size_t>;

// Between two looks, and between two while the driver reads.
constexpr uint64_t EVERY_MS = 60'000, READING_MS = 200;
// Taken out in one call, which holds the working set's lock: every page fault
// of the process waits for it.
constexpr size_t TAKEN_LOADING = size_t(64) << 20, TAKEN_PLAYING = size_t(8) << 20;
// The pages of a piece asked about before it is taken out: none of them in
// the working set, and the piece is passed over.
constexpr size_t ASKED = 16;
constexpr size_t PAGE = 4096;

uint64_t ms_since(Clock::time_point t) {
    return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t).count());
}

void sleep_ms(uint64_t ms) { precise_sleep(ms * 1'000'000ull); }

// Whether the PC is short of RAM or commit (unknown counts as short).
bool short_of_memory() {
    constexpr uint64_t AMPLE = uint64_t(8) << 30;
    MEMORYSTATUSEX s{};
    s.dwLength = sizeof s;
    if (!core::memory_status(&s)) return true;
    return s.ullAvailPhys < AMPLE || s.ullAvailPageFile < AMPLE;
}

uint64_t working_set() {
    uint64_t p[5];
    vicious_gpu_ramacct_process(p);
    return p[1];
}

std::optional<MEMORY_BASIC_INFORMATION> query(size_t at) {
    MEMORY_BASIC_INFORMATION m{};
    if (VirtualQuery(reinterpret_cast<const void*>(at), &m, sizeof m) == 0) return std::nullopt;
    return m;
}

// The end of the allocation `at` lies in, in one question to the system; 0
// where it does not say.
size_t allocation_end(size_t at) {
    using Ask = BOOL(WINAPI*)(HANDLE, const VOID*, WIN32_MEMORY_INFORMATION_CLASS, PVOID, SIZE_T, PSIZE_T);
    static const auto ask = [] {
        const HMODULE base = GetModuleHandleW(L"kernelbase.dll");
        return base ? reinterpret_cast<Ask>(GetProcAddress(base, "QueryVirtualMemoryInformation")) : nullptr;
    }();
    WIN32_MEMORY_REGION_INFORMATION r{};
    SIZE_T got = 0;
    if (!ask || !ask(GetCurrentProcess(), reinterpret_cast<const void*>(at), MemoryRegionInfo, &r, sizeof r, &got)) return 0;
    return reinterpret_cast<size_t>(r.AllocationBase) + r.RegionSize;
}

// The length of the view at `base`.
size_t view_len(size_t base) {
    if (const size_t end = allocation_end(base); end > base) return end - base;
    // Its regions while they share it as their allocation base.
    size_t at = base;
    while (const auto m = query(at)) {
        if (reinterpret_cast<size_t>(m->AllocationBase) != base) break;
        at = reinterpret_cast<size_t>(m->BaseAddress) + m->RegionSize;
    }
    return at - base;
}

// The views of the driver's shader cache in the process, by a walk of its
// address space: a question for each allocation, and one more to step over
// those of many regions.
std::vector<View> find() {
    std::vector<View> views;
    wchar_t name[1024];
    size_t at = 0;
    while (const auto m = query(at)) {
        const size_t base = reinterpret_cast<size_t>(m->BaseAddress);
        size_t next = base + m->RegionSize;
        if (m->State != MEM_FREE) {
            if (reinterpret_cast<size_t>(m->AllocationBase) != base) {
                next = std::max(next, allocation_end(at));
            } else if (m->Type == MEM_MAPPED) {
                const DWORD n = K32GetMappedFileNameW(GetCurrentProcess(), reinterpret_cast<void*>(base), name,
                                                      DWORD(std::size(name)));
                if (n > 0 && drivercache_is_driver_cache(std::wstring_view(name, n))) {
                    views.emplace_back(base, view_len(base));
                    next = std::max(next, base + views.back().second);
                }
            }
        }
        if (next <= at) break;
        at = next;
    }
    return views;
}

uint64_t bytes_of(const std::vector<View>& views) {
    uint64_t sum = 0;
    for (const auto& v : views) sum += v.second;
    return sum;
}

// What was taken out: the calls, about the bytes released (the set's size
// around each call, as the process grows between them), the longest call, and
// the pieces left as the range was no longer that view.
struct Taken {
    uint64_t calls = 0, released = 0, longest_us = 0, skipped = 0;
};

bool any_in(size_t at, size_t len) {
    PSAPI_WORKING_SET_EX_INFORMATION pages[ASKED]{};
    for (size_t i = 0; i < ASKED; ++i) pages[i].VirtualAddress = reinterpret_cast<void*>(at + len / ASKED * i / PAGE * PAGE);
    if (!K32QueryWorkingSetEx(GetCurrentProcess(), pages, DWORD(sizeof pages))) return true;
    return std::any_of(std::begin(pages), std::end(pages), [](const auto& p) { return p.VirtualAttributes.Valid != 0; });
}

// Takes the view out of the working set, `piece` bytes a call.
void take_out(const View& view, size_t piece, Taken& taken) {
    for (size_t at = 0; at < view.second; at += piece) {
        const auto m = query(view.first + at);
        if (!m || m->Type != MEM_MAPPED || reinterpret_cast<size_t>(m->AllocationBase) != view.first) {
            // The driver let it go meanwhile: nothing of it is touched.
            taken.skipped += (view.second - at + piece - 1) / piece;
            break;
        }
        const size_t len = std::min(piece, view.second - at);
        if (!any_in(view.first + at, len)) continue;
        const uint64_t before = working_set();
        const auto began = Clock::now();
        // (fails with ERROR_NOT_LOCKED, the pages taken out)
        VirtualUnlock(reinterpret_cast<void*>(view.first + at), len);
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - began).count();
        const uint64_t after = working_set();
        ++taken.calls;
        taken.longest_us = std::max(taken.longest_us, uint64_t(us));
        if (before > after) taken.released += before - after;
        sleep_ms(1);
    }
}

// Takes out what the driver has read of its cache, again and again until it
// is `done` with it.
void give_back_while(const std::atomic<bool>& done) {
    Taken taken;
    std::vector<View> views;
    for (uint32_t look = 0; !done.load(std::memory_order_acquire); ++look) {
        if (views.empty() || look % 16 == 0) views = find();
        for (const auto& v : views) take_out(v, TAKEN_LOADING, taken);
        sleep_ms(READING_MS);
    }
    logf(Level::Info, TARGET,
         "driver shader cache: taken out of the working set while the driver read it: about {} MB in {} calls, the longest "
         "{:.1f} ms",
         taken.released >> 20, taken.calls, double(taken.longest_us) / 1000);
}

// Makes the pipeline that has the driver map its cache. What came of it.
std::string warm() {
    using Microsoft::WRL::ComPtr;
    auto* device = static_cast<ID3D12Device*>(vicious_gpu_host_device());
    if (!device) return "no device";
    const uint64_t now = uint64_t(std::chrono::system_clock::now().time_since_epoch().count());
    const std::string source = "RWByteAddressBuffer u : register(u0); [numthreads(1, 1, 1)] void main() { u.Store2(0, uint2(" +
                               std::to_string(uint32_t(now)) + "u, " + std::to_string(uint32_t(now >> 32)) + "u)); }";
    ComPtr<ID3DBlob> code, errors;
    if (FAILED(D3DCompile(source.data(), source.size(), "warm", nullptr, nullptr, "main", "cs_5_1", 0, 0, &code, &errors)))
        return "the shader did not compile";
    D3D12_ROOT_PARAMETER parameter{};
    parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    D3D12_ROOT_SIGNATURE_DESC layout{};
    layout.NumParameters = 1;
    layout.pParameters = &parameter;
    ComPtr<ID3DBlob> bytes;
    ComPtr<ID3D12RootSignature> root;
    if (FAILED(D3D12SerializeRootSignature(&layout, D3D_ROOT_SIGNATURE_VERSION_1, &bytes, &errors)) ||
        FAILED(device->CreateRootSignature(0, bytes->GetBufferPointer(), bytes->GetBufferSize(), IID_PPV_ARGS(&root))))
        return "no root signature";
    D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
    desc.pRootSignature = root.Get();
    desc.CS = {code->GetBufferPointer(), code->GetBufferSize()};
    ComPtr<ID3D12PipelineState> pipeline;
    return FAILED(device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&pipeline))) ? "refused" : "made";
}

void trim_views() {
    std::vector<View> done;
    for (bool first = true;; first = false) {
        if (!first) {
            sleep_ms(EVERY_MS);
            if (!short_of_memory()) continue;
        }
        const auto began = Clock::now();
        const auto mapped = find();
        // (one the driver let go may come back at the same place)
        std::erase_if(done, [&](const View& v) { return std::find(mapped.begin(), mapped.end(), v) == mapped.end(); });
        std::vector<View> fresh;
        for (const auto& v : mapped)
            if (std::find(done.begin(), done.end(), v) == done.end()) fresh.push_back(v);
        Taken taken;
        for (const auto& v : fresh) take_out(v, first ? TAKEN_LOADING : TAKEN_PLAYING, taken);
        done.insert(done.end(), fresh.begin(), fresh.end());
        if (first || !fresh.empty())
            logf(Level::Info, TARGET,
                 "driver shader cache: {} views of {} MB mapped, {} of them taken out of the working set now, about {} MB "
                 "released in {} calls, the longest {:.1f} ms; pieces skipped {} (must be 0); {} ms",
                 mapped.size(), bytes_of(mapped) >> 20, fresh.size(), taken.released >> 20, taken.calls,
                 double(taken.longest_us) / 1000, taken.skipped, ms_since(began));
        // From here on only where nobody else wants the processor.
        if (first) SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_IDLE);
    }
}

void run() {
    const auto began = Clock::now();
    std::atomic<bool> done{false};
    std::thread back;
    try {
        back = std::thread([&] {
            try {
                give_back_while(done);
            } catch (const std::bad_alloc&) {
                // (the first look takes out what is left)
            }
        });
    } catch (const std::system_error&) {
        // (no thread to be had: the first look takes it all out)
    }
    const std::string what = warm();
    done.store(true, std::memory_order_release);
    if (back.joinable()) back.join();
    logf(Level::Info, TARGET, "driver shader cache: a pipeline the driver does not know {} in {} ms", what, ms_since(began));
    trim_views();
}

}  // namespace

void drivercache_start() { spawn("vicious driver cache", run); }

}  // namespace vicious::gpu::pipeline

using namespace vicious::gpu::pipeline;

extern "C" {

void vicious_gpu_drivercache_start(void) { drivercache_start(); }

}  // extern "C"

// VICIOUS_DRIVER_CACHE_TRIM=report|1|<seconds>|0 (unset: 1): the graphics driver's
// shader cache files, mapped into the process, kept out of its working set
// (R2 of RESEARCH-RAM-28GB-6DEC.md, with a report mode, counters and a
// re-check of each view before each piece).
//
// The driver maps its disk cache of compiled shaders whole into the process
// (a file under ...\NVIDIA\DXCache\), and the pages it has read stay in the
// process's working set: in one measured run, views of 8 and 2 GB with
// 6.9 GB of them in memory of a working set of 17.5 GB, while the PC had
// under 1 GB available. They are pages of a file, shared, so no private
// column shows them. The driver reads most of its file at the start and
// afterwards only the entries of the pipelines it makes.
//
// So each view is taken out of the working set once, at the first look that
// finds it. A thread of its own looks LOOKS times, the switch's seconds apart
// (60 for report and 1), then ends. VirtualUnlock on memory that is not
// locked takes the pages out of the working set: clean file pages go to the
// standby list, still in RAM and counted available; a later read is a soft
// fault (or a read of the file if the system reused the page). Pieces of
// PIECE bytes with a 2 ms pause between, so other threads' page faults do
// not wait on the working set's lock for long.
//
// - report: each look finds the views and measures how much of them is in
//   the working set (QueryWorkingSetEx in pieces); nothing is taken out.
// - 1 (or a number of seconds of 2 and up): as report, and each new view is
//   taken out; the next looks measure what came back. Unset (or set to
//   nothing) is 1.
// - 0: off, nothing looked at (as unset was before).
//
// Counters (a line a look and one at exit): views, mapped MB, resident MB
// before and after, MB taken out (released), MB of released views back in
// the working set at the next look (the driver reading entries again:
// expected small, not zero); MUST BE ZERO: pieces not taken out because the
// range was no longer that view when its turn came (a view the driver let go
// between the look and the trim: nothing of it is touched then).
//
// Cost: none with the switch at 0. On: a thread that wakes LOOKS times;
// each look one VirtualQuery walk of the address space and one
// QueryWorkingSetEx per 64 MiB of the views (printed in ms).
//
// VICIOUS_DRIVER_CACHE_WARM (on unless 0): before the first look the thread
// makes one small compute pipeline nothing uses, with a number in its code
// that is new at each start, so the driver cannot answer from its cache. The
// driver maps and reads its cache file (gigabytes) at the first pipeline it
// does not know; made here that is paid while the game starts, not at the
// first new pipeline met in play (a stop of seconds). The views it maps are
// looked at, and taken out, at once.
#include "gpu/pipeline/shared.h"

#include <d3d12.h>
#include <d3dcompiler.h>
#include <psapi.h>
#include <wrl/client.h>

#include <algorithm>

namespace vicious::gpu::pipeline {

namespace {

constexpr const char* TARGET = "vicious_gpu::drivercache";
constexpr auto RELAXED = std::memory_order_relaxed;
using Clock = std::chrono::steady_clock;
using View = std::pair<size_t, size_t>;

// Looks for views, then the thread ends.
constexpr uint32_t LOOKS = 5;
constexpr size_t PIECE = size_t(64) << 20;
constexpr size_t PAGE = 4096;

// Seconds between looks and whether views are taken out; nullopt off.
std::optional<std::pair<uint64_t, bool>> switch_value() {
    const std::string v = env("VICIOUS_DRIVER_CACHE_TRIM");
    const std::string_view s = trim(v);
    if (s == "report") return std::pair<uint64_t, bool>{60, false};
    if (s.empty() || s == "1") return std::pair<uint64_t, bool>{60, true};
    const auto n = parse_u64(s);
    if (n && *n >= 2) return std::pair<uint64_t, bool>{*n, true};
    return std::nullopt;
}

// Views at the last look, their mapped bytes, their resident bytes at the
// last look (after any trim), bytes taken out since the start, bytes of
// released views back in the working set at later looks, pieces skipped as
// the range was no longer that view (must be 0).
std::atomic<uint64_t> fig_[6];
std::atomic<uint64_t> looked_{0};

// Sleeps whole seconds.
void sleep_s(uint64_t s) {
    constexpr uint64_t CHUNK = 3600;
    while (s > 0) {
        const uint64_t n = std::min(s, CHUNK);
        precise_sleep(n * 1'000'000'000ull);
        s -= n;
    }
}

void sleep_ms(uint64_t ms) { precise_sleep(ms * 1'000'000ull); }

std::optional<MEMORY_BASIC_INFORMATION> query(size_t at) {
    MEMORY_BASIC_INFORMATION m{};
    if (VirtualQuery(reinterpret_cast<const void*>(at), &m, sizeof m) == 0) return std::nullopt;
    return m;
}

// The length of the view at `base`: its regions while they share it as
// their allocation base.
size_t view_len(size_t base) {
    size_t at = base;
    while (const auto m = query(at)) {
        if (reinterpret_cast<size_t>(m->AllocationBase) != base) break;
        at = reinterpret_cast<size_t>(m->BaseAddress) + m->RegionSize;
    }
    return at - base;
}

// Whether `at` still lies in a mapped view whose allocation base is `base`.
bool still_view(size_t base, size_t at) {
    const auto m = query(at);
    return m && m->Type == MEM_MAPPED && reinterpret_cast<size_t>(m->AllocationBase) == base;
}

void at_exit() {
    if (looked_.load(RELAXED) == 0) return;
    uint64_t f[6];
    for (size_t i = 0; i < 6; ++i) f[i] = fig_[i].load(RELAXED);
    logf(Level::Info, TARGET,
         "driver shader cache (VICIOUS_DRIVER_CACHE_TRIM) at exit: {} looks; {} views of {} MB mapped at the last; "
         "released since the start {} MB; back in the working set at later looks {} MB; pieces skipped as the range "
         "was no longer that view {} (must be 0)",
         looked_.load(RELAXED), f[0], f[1] >> 20, f[3] >> 20, f[4] >> 20, f[5]);
}

uint64_t every_s = 60;
bool trim_on = false;
bool warm_on = false;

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

void warm_up() {
    const auto t0 = Clock::now();
    const std::string what = warm();
    uint64_t mapped = 0;
    for (const auto& v : drivercache_find()) mapped += v.second;
    logf(Level::Info, TARGET, "VICIOUS_DRIVER_CACHE_WARM: a pipeline the driver does not know {} in {} ms, {} MB of its cache mapped",
         what, std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count(), mapped >> 20);
}

void run() {
    const uint64_t every = every_s;
    const bool trim = trim_on;
    std::vector<View> done;
    if (warm_on) warm_up();
    for (uint32_t look = 1; look <= LOOKS; ++look) {
        if (look > 1 || !warm_on) sleep_s(every);
        const auto t0 = Clock::now();
        const auto views = drivercache_find();
        uint64_t mapped = 0;
        for (const auto& v : views) mapped += v.second;
        // What came back in views taken out at earlier looks (still mapped).
        uint64_t back = 0;
        for (const auto& d : done) {
            if (std::find(views.begin(), views.end(), d) != views.end()) back += drivercache_resident(d.first, d.second);
        }
        fig_[4].fetch_add(back, RELAXED);
        std::vector<View> fresh;
        for (const auto& v : views) {
            if (std::none_of(done.begin(), done.end(), [&](const View& d) { return d.first == v.first; })) {
                fresh.push_back(v);
            }
        }
        uint64_t before = 0;
        for (const auto& [b, l] : fresh) before += drivercache_resident(b, l);
        uint64_t p[5];
        vicious_gpu_ramacct_process(p);
        const uint64_t ws_before = p[1];
        uint64_t after = before;
        uint64_t skipped = 0;
        if (trim && !fresh.empty()) {
            for (const auto& [base, len] : fresh) skipped += drivercache_take_out(base, len);
            after = 0;
            for (const auto& [b, l] : fresh) after += drivercache_resident(b, l);
            done.insert(done.end(), fresh.begin(), fresh.end());
            fig_[3].fetch_add(before > after ? before - after : 0, RELAXED);
            fig_[5].fetch_add(skipped, RELAXED);
        }
        vicious_gpu_ramacct_process(p);
        const uint64_t ws_after = p[1];
        // Every view is either new at this look or taken out earlier.
        const uint64_t all_resident = back + after;
        fig_[0].store(views.size(), RELAXED);
        fig_[1].store(mapped, RELAXED);
        fig_[2].store(all_resident, RELAXED);
        looked_.store(look, RELAXED);
        const auto mb = [](uint64_t b) { return b >> 20; };
        std::string taken;
        if (trim && !fresh.empty()) {
            taken = std::format(", {} MB after taking them out ({} MB released)", mb(after),
                                mb(before > after ? before - after : 0));
        } else if (!trim) {
            taken = " (report: left in)";
        }
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count();
        logf(Level::Info, TARGET,
             "driver shader cache (VICIOUS_DRIVER_CACHE_TRIM), look {} of {}: {} views of {} MB mapped; new views {} "
             "with {} MB in the working set{}; views taken out earlier back in the working set {} MB; working set {} "
             "-> {} MB; pieces skipped as the range was no longer that view {} (must be 0); {} ms",
             look, LOOKS, views.size(), mb(mapped), fresh.size(), mb(before), taken, mb(back), mb(ws_before),
             mb(ws_after), skipped, ms);
    }
}

}  // namespace

std::optional<std::array<uint64_t, 5>> drivercache_figures() {
    if (looked_.load(RELAXED) == 0) return std::nullopt;
    std::array<uint64_t, 5> out{};
    for (size_t i = 0; i < 5; ++i) out[i] = fig_[i].load(RELAXED);
    return out;
}

void drivercache_start() {
    const std::string w = env("VICIOUS_DRIVER_CACHE_WARM");
    warm_on = trim(w) != "0";
    const auto s = switch_value();
    if (!s) {
        if (warm_on) spawn("vicious driver cache", warm_up);
        logf(Level::Info, TARGET,
             "VICIOUS_DRIVER_CACHE_TRIM: off, the driver's shader cache views are left in the working set value={}",
             env("VICIOUS_DRIVER_CACHE_TRIM"));
        return;
    }
    const auto [every, trim] = *s;
    logf(Level::Info, TARGET, "VICIOUS_DRIVER_CACHE_TRIM: the driver's shader cache views {} ({} looks {} s apart)",
         trim ? "taken out of the working set once each" : "measured, not taken out (report)", LOOKS, every);
    on_exit(at_exit);
    every_s = every;
    trim_on = trim;
    spawn("vicious driver cache", run);
}

std::vector<std::pair<size_t, size_t>> drivercache_find() {
    std::vector<View> views;
    size_t at = 0;
    wchar_t name[1024];
    while (const auto m = query(at)) {
        const size_t base = reinterpret_cast<size_t>(m->BaseAddress);
        // One entry per view: its first region (a view's regions share its
        // allocation base).
        if (m->Type == MEM_MAPPED && reinterpret_cast<size_t>(m->AllocationBase) == base) {
            const DWORD n = K32GetMappedFileNameW(GetCurrentProcess(), reinterpret_cast<void*>(base), name,
                                                  DWORD(std::size(name)));
            if (n > 0 && drivercache_is_driver_cache(std::wstring_view(name, n))) {
                views.emplace_back(base, view_len(base));
            }
        }
        if (m->RegionSize > SIZE_MAX - base) break;
        const size_t next = base + m->RegionSize;
        if (next <= at) break;
        at = next;
    }
    return views;
}

uint64_t drivercache_resident(size_t base, size_t len) {
    std::vector<PSAPI_WORKING_SET_EX_INFORMATION> q;
    q.reserve(PIECE / PAGE);
    uint64_t pages = 0;
    size_t at = base;
    while (at < base + len) {
        const size_t n = std::min(PIECE, base + len - at);
        q.clear();
        for (size_t i = 0; i < n / PAGE; ++i) {
            PSAPI_WORKING_SET_EX_INFORMATION e{};
            e.VirtualAddress = reinterpret_cast<void*>(at + i * PAGE);
            q.push_back(e);
        }
        if (K32QueryWorkingSetEx(GetCurrentProcess(), q.data(), DWORD(q.size() * sizeof(q[0]))) != 0) {
            for (const auto& e : q) {
                if (e.VirtualAttributes.Flags & 1) pages++;
            }
        }
        at += n;
        sleep_ms(1);
    }
    return pages * PAGE;
}

uint64_t drivercache_take_out(size_t base, size_t len) {
    size_t at = base;
    uint64_t skipped = 0;
    while (at < base + len) {
        const size_t n = std::min(PIECE, base + len - at);
        if (!still_view(base, at)) {
            skipped += (base + len - at + PIECE - 1) / PIECE;
            break;
        }
        // A view of the process's own, checked just above; on memory that is
        // not locked the call fails with ERROR_NOT_LOCKED and has taken the
        // pages out of the working set.
        VirtualUnlock(reinterpret_cast<void*>(at), n);
        at += n;
        sleep_ms(2);
    }
    return skipped;
}

}  // namespace vicious::gpu::pipeline

using namespace vicious::gpu::pipeline;

extern "C" {

int32_t vicious_gpu_drivercache_figures(uint64_t out[5]) {
    const auto f = drivercache_figures();
    if (!f) {
        std::fill(out, out + 5, uint64_t(0));
        return 0;
    }
    std::copy(f->begin(), f->end(), out);
    return 1;
}

int32_t vicious_gpu_drivercache_is_driver_cache(const uint16_t* name, size_t len) {
    if (!name) return 0;
    return drivercache_is_driver_cache(std::wstring_view(reinterpret_cast<const wchar_t*>(name), len)) ? 1 : 0;
}

void vicious_gpu_drivercache_start(void) { drivercache_start(); }

}  // extern "C"

// The pipeline modules' plain rules (cpp\gpu\pipeline\): the driver's
// shader cache named by its mapped file's path, the shader compiler whose
// faults are taken, what the page files can grow by. Header only: no pipeline
// library is linked for it.
#include <cstdio>
#include <cstring>
#include <cwchar>

#include "gpu/pipeline/bigfirst.h"
#include "gpu/pipeline/commitroom.h"
#include "gpu/pipeline/depthoffset.h"
#include "gpu/pipeline/faults.h"
#include "gpu/pipeline/likely.h"
#include "gpu/pipeline/shared.h"

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAILED: %s\n", what);
        failures++;
    }
}

}  // namespace

void test_drivercache() {
    using vicious::gpu::pipeline::drivercache_is_driver_cache;
    check(drivercache_is_driver_cache(
              LR"(\Device\HarddiskVolume3\Users\x\AppData\Local\NVIDIA\DXCache\408da91c99a368bd.nvph)"),
          "the driver's shader cache");
    check(drivercache_is_driver_cache(LR"(\Device\HarddiskVolume3\Users\x\AppData\Local\NVIDIA\DxCache\0002a91c.nvph)"),
          "the driver's shader cache, its folder in another case");
    check(!drivercache_is_driver_cache(
              LR"(\Device\HarddiskVolume3\Users\x\AppData\Local\D3DSCache\31ef\a.dxcache-shm)"),
          "another cache is not the driver's");

    using vicious::gpu::pipeline::compiler_module;
    const auto is = [](const wchar_t* got, const wchar_t* want) {
        return want ? got && std::wcscmp(got, want) == 0 : got == nullptr;
    };
    constexpr uint32_t kAmd = 0x1002, kNvidia = 0x10DE, kIntel = 0x8086;
    check(is(compiler_module(kAmd, ""), L"amdxc64.dll") && is(compiler_module(kNvidia, ""), L"nvgpucomp64.dll"),
          "the compiler watched on AMD and NVIDIA cards");
    check(is(compiler_module(kAmd, "amd"), L"amdxc64.dll") && is(compiler_module(kNvidia, "amd"), nullptr),
          "VICIOUS_COMPILER_GUARD=amd: on AMD cards alone");
    check(is(compiler_module(kAmd, "0"), nullptr) && is(compiler_module(kNvidia, "0"), nullptr),
          "VICIOUS_COMPILER_GUARD=0: on none");
    check(is(compiler_module(kIntel, ""), nullptr), "no compiler watched on another card");

    using namespace vicious::gpu::pipeline;
    constexpr uint64_t GB = 1ull << 30;
    const auto rules = page_file_rules({L"c:\\pagefile.sys 1024 8192", L"D:\\pagefile.sys", L"e:\\page file.sys 0 0", L"", L"x"});
    check(rules.size() == 3 && rules[0].drive == L'C' && rules[0].most_mb == 8192 && rules[1].drive == L'D' &&
              rules[1].most_mb == 0 && rules[2].drive == L'E' && rules[2].most_mb == 0,
          "the page file settings read");
    const auto any = page_file_rules({L"?:\\pagefile.sys"});
    check(any.size() == 1 && any[0].drive == L'?' && any[0].most_mb == 0, "the setting for any drive read");
    check(page_file_growth(any, {{L'C', 24 * GB, 1000 * GB, 200 * GB}}, 24 * GB) == 48 * GB,
          "sized by Windows: up to three times the RAM");
    check(page_file_growth(any, {{L'C', 24 * GB, 240 * GB, 200 * GB}}, 24 * GB) == 6 * GB,
          "sized by Windows: up to an eighth of the drive");
    check(page_file_growth(any, {{L'C', 24 * GB, 1000 * GB, 15 * GB}}, 24 * GB) == 10 * GB,
          "the drive's free room less what is left of it");
    check(page_file_growth(any, {{L'C', 24 * GB, 1000 * GB, 4 * GB}}, 24 * GB) == 0, "a nearly full drive is no room");
    check(page_file_growth(rules, {{L'C', 1 * GB, 500 * GB, 100 * GB}}, 24 * GB) == 7 * GB, "a set size is the most");
    check(page_file_growth(rules, {{L'C', 9 * GB, 500 * GB, 100 * GB}, {L'F', GB, 500 * GB, 100 * GB}}, 24 * GB) == 0,
          "at its most, or a drive without a setting: none");
}

// A long Prepare's order: the ones that bring a program first, largest first.
void test_big_first() {
    using vicious::gpu::pipeline::big_first;
    // The programs of each pipeline, and its largest one's size.
    const std::vector<std::vector<uintptr_t>> programs = {{1, 2}, {1, 3}, {1, 2}, {4}, {4, 2}, {5, 3}};
    const std::vector<uint64_t> sizes = {20, 30, 20, 90, 90, 30};
    const auto each = [&](uint32_t i, auto&& f) {
        for (const uintptr_t p : programs[i]) f(p);
    };
    // By size: 3 (4), 4 (4 2), 1 (1 3), 5 (5 3), 0 (1 2), 2 (1 2).
    check(big_first(sizes, each) == std::vector<uint32_t>({3, 4, 1, 5, 0, 2}), "each brings one, largest first");
    const std::vector<uint64_t> even = {7, 7, 7, 7, 7, 7};
    check(big_first(even, each) == std::vector<uint32_t>({0, 1, 3, 5, 2, 4}),
          "equal ones as they stood, those with nothing new after the rest");
    check(big_first({}, each).empty(), "none");
}

// How near a pipeline is to those earlier runs drew.
void test_likely() {
    using vicious::gpu::pipeline::DrawnPrograms;
    DrawnPrograms drawn;
    drawn.add({100, 10, 1});
    drawn.add({200, 20, 2});
    drawn.add({300, 30, 0});
    const auto rank = [&](uint64_t full, uint64_t geometry, uint64_t pixel) {
        return drawn.rank({full, geometry, pixel}, false, false);
    };
    check(drawn.rank({100, 10, 1}, true, true) == 0, "the variant of a drawn one");
    check(rank(100, 10, 1) == 1 && rank(300, 30, 0) == 1, "the same programs with another state");
    check(rank(120, 10, 2) == 2, "drawn pixel and geometry programs that were not drawn together");
    check(rank(150, 50, 1) == 3, "a drawn pixel program");
    check(rank(310, 30, 9) == 4 && rank(110, 10, 0) == 4, "drawn geometry");
    check(drawn.rank({100, 10, 1}, true, false) == 5, "the variant of one with drawn programs");
    check(rank(900, 90, 9) == DrawnPrograms::UNLIKELY && rank(900, 90, 0) == DrawnPrograms::UNLIKELY &&
              drawn.rank({900, 90, 9}, true, false) == DrawnPrograms::UNLIKELY,
          "nothing drawn is like it");
}

namespace {
// `make` guarded with `own` as the program's module; what it gave back, 1 when
// the fault was left to who is outside.
long guarded_outside(HRESULT (*make)(void*), HMODULE own, vicious::gpu::pipeline::Fault* fault) {
    __try {
        return vicious::gpu::pipeline::fault_guarded(make, nullptr, own, fault);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 1;
    }
}
volatile int g_zero = 0;
int* volatile g_nowhere = nullptr;
}  // namespace

// Faults in another module's code are a refusal, those of our own are not.
void test_faults() {
    using vicious::gpu::pipeline::Fault;
    const HMODULE own = GetModuleHandleW(nullptr);
    const auto writes = [](void*) -> HRESULT { return *g_nowhere = 1; };
    const auto divides = [](void*) -> HRESULT { return 7 / g_zero; };
    const auto throws = [](void*) -> HRESULT { throw 7; };
    for (HRESULT (*const make)(void*) : {+writes, +divides, +throws}) {
        // (this program's own module stands for the driver's: none is `own`)
        Fault fault{};
        check(guarded_outside(make, nullptr, &fault) == E_FAIL && fault.code != 0 && fault.in == own, "a fault taken");
        fault = {};
        check(guarded_outside(make, own, &fault) == 1 && fault.code == 0, "a fault of our own is not taken");
    }
    Fault none{};
    check(guarded_outside([](void*) -> HRESULT { return S_OK; }, own, &none) == S_OK && none.code == 0, "no fault");
}

// The title's twins of a sun shadow pipeline, which differ in their depth offset alone, come to one
// pipeline, and each keeps its own offset; every other pipeline keeps it made in.
void test_depth_offset() {
    using namespace vicious::gpu::pipeline;
    const auto of = [](int constant, float clamp, float slope) {
        D3D12_RASTERIZER_DESC r{};
        r.DepthBias = constant;
        r.DepthBiasClamp = clamp;
        r.SlopeScaledDepthBias = slope;
        return r;
    };
    auto a = of(0, 0.0024f, 1.45f), b = of(0, 0.0018f, 1.67f);
    const auto from_a = take_offset(a, DXGI_FORMAT_D16_UNORM), from_b = take_offset(b, DXGI_FORMAT_D16_UNORM);
    check(from_a && from_b && *from_a != *from_b, "each twin keeps its offset");
    check(std::bit_cast<float>(from_a->clamp) == 0.0024f && std::bit_cast<float>(from_a->slope) == 1.45f,
          "the offset is the title's");
    check(std::memcmp(&a, &b, sizeof a) == 0 && a.DepthBiasClamp == 0 && a.SlopeScaledDepthBias == 0,
          "twins have one state to be made with");
    auto deeper = of(0, 0.0024f, 1.45f), constant = of(4, 0.0024f, 1.45f), unclamped = of(0, 0, 1.45f);
    check(!take_offset(deeper, DXGI_FORMAT_D32_FLOAT) && !take_offset(constant, DXGI_FORMAT_D16_UNORM) &&
              !take_offset(unclamped, DXGI_FORMAT_D16_UNORM) && deeper.SlopeScaledDepthBias == 1.45f,
          "any other offset stays in its pipeline");
}

// The driver's own shader cache emptied by a cleaner or by Windows is noticed at the next Prepare, one
// that was closed halfway goes on, and a slow PC's own time is not taken for it.
void test_driver_cache_gone() {
    using vicious::gpu::pipeline::cache_gone_after;
    check(!cache_gone_after("", 0, 4'700), "the first start: eight that load are no emptied cache");
    check(cache_gone_after("", 0, 85'000), "the first start: eight that compile are one");
    check(!cache_gone_after("4700", 4'700, 9'500), "a load twice as long is not a compile");
    check(cache_gone_after("4700", 4'700, 85'000), "eight that compile where they loaded before");
    check(cache_gone_after("remaking", 0, 4'700), "closed halfway: the rest is still to do, whatever the eight say");
    check(!cache_gone_after("remade", 0, 45'000), "right after everything was made again the time is this PC's own");
    check(!cache_gone_after("45000", 45'000, 60'000), "a slow PC's usual time is not an emptied cache");
    check(cache_gone_after("45000", 45'000, 95'000), "over twice a slow PC's time is");
}

// The failures of this file's checks, for main().
int test_gpu_pipeline_failures() { return failures; }

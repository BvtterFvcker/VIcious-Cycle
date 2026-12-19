// The structure builder's boundary (bvh.h): the hooks in place of its calls,
// the title's structure arena, and (diagnostics builds) the lines of the
// programs that walk structures.
#include "gpu/rt/bvh.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <format>
#include <mutex>
#include <span>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "gpu/common.h"
#include "gpu/host/host.h"
#include "gpu/mirror/shadow.h"
#include "gpu/mirror/shared.h"
#include "gpu/rt/rt.h"

namespace vicious::gpu::rt::bvh {

namespace {

// Set once the four are in place (`hooked`).
std::atomic<bool> HOOKED{false};
// The builder's prebuild, as the title's import was bound.
std::atomic<size_t> CONSOLE_PREBUILD{0};
// The title's global that holds its structure arena, in the image (0: not
// known for this build).
std::atomic<size_t> ARENA{0};
// The title's two qwords of allocation-failure counts of structure memory,
// in the image (0: not known for this build).
std::atomic<size_t> FAILURES{0};

// A `T` of title memory at `at` (any title address); none if it is not
// readable.
template <typename T>
std::optional<T> read(uint64_t at) {
    if (at == 0) return std::nullopt;
    T v{};
    const std::span<uint8_t> bytes(reinterpret_cast<uint8_t*>(&v), sizeof(T));
    if (!host::read_into(reinterpret_cast<const uint8_t*>(at), bytes)) return std::nullopt;
    return v;
}

// The title's arena object and its table's entry at `slot`; none without one
// (not known for this build, none made yet, or after the device's end).
std::optional<std::pair<uint64_t, uint64_t>> arena_entry(uint64_t slot) {
    const uint64_t global = ARENA.load(std::memory_order_acquire);
    const std::optional<uint64_t> arena = read<uint64_t>(global);
    if (!arena || *arena == 0) return std::nullopt;
    const std::optional<uint64_t> table = read<uint64_t>(*arena);
    if (!table) return std::nullopt;
    const std::optional<uint64_t> entry = read<uint64_t>(*table + slot);
    if (!entry || *entry == 0) return std::nullopt;
    return std::pair{*arena, *entry};
}

#ifdef VICIOUS_DIAGNOSTICS
// Binds since the last report of each program that walks structures.
std::mutex WALKS_LOCK;
// (never destroyed: the process's end lets nothing go)
std::vector<std::pair<std::string, uint64_t>>& WALKS = *new std::vector<std::pair<std::string, uint64_t>>();

// The title's programs that walk structures: our hash, name.
constexpr std::pair<std::string_view, std::string_view> WALKERS[13] = {
    {"0873f80dd84a3c5c", "RaytraceShadows_Mixed"},
    {"17829ac71aab4e8d", "RTDistantShadowTraceTemporalUpsample4X32_Tiled"},
    {"32ed072b9f845048", "LaserLightShadowRaytracing"},
    {"3592426e3e9142d8", "Primary_GatherVBuffer_WithFar"},
    {"36f04a4ed0ad1d9b", "GatherAlphaVBuffer_WithFar"},
    {"559d9f0184e15fe3", "TraceShadowRays_Checkerboard"},
    {"6d7fe7745ab9c6d8", "RaytraceVBuffer_RayBinning_ShaderBinning_Mixed_WithFar"},
    {"a1b20bc47e3c9597", "RTDistantShadowTrace32_Tiled"},
    {"afeea48bbb9913ad", "RTDistantShadowTraceLeakPlugTemporalUpsample4X32_Tiled"},
    {"b58eb3ca6ee46427", "IrradianceCache_GatherVBuffer_WithFar"},
    {"e8c962358d862e3f", "RTDistantShadowTraceLeakPlug32_Tiled"},
    {"f22a76fcb967ee59", "ScreenProbes_TraceRays_RayBinning_BVH_Mixed_ShaderBinning_WithFar"},
    {"f607780aa8e502d0", "IrradianceCache_ShadowTrace_WithFar"},
};

const std::pair<std::string_view, std::string_view>* walker(std::string_view hash) {
    for (const auto& w : WALKERS)
        if (w.first == hash) return &w;
    return nullptr;
}
#endif

}  // namespace

bool hooked() { return HOOKED.load(std::memory_order_relaxed); }

uint64_t packed_indices(uint64_t ib) {
    // A piece's address is not memory: its system copy is read.
    ib = mirror::pieces_readable(ib, 12, mirror::PieceReader::PackedIndices);
    const std::optional<uint32_t> d0 = read<uint32_t>(ib);
    const std::optional<uint32_t> d1 = read<uint32_t>(ib + 4);
    if (!d0 || !d1) return 0;
    const uint64_t blocks = uint64_t(*d0 & 0x1FFFF);
    const uint64_t triangles = 12 + 16 * blocks;
    const uint64_t indices = triangles + 4 * uint64_t(*d1);
    uint64_t furthest = 0;
    // Every block record is read: one past the 4096th can place indices
    // furthest, and a shorter end under-sizes the host copy
    // (VICIOUS_RT_PACKED_FULL_SCAN=0: the first 4096 only).
    static const bool full = env("VICIOUS_RT_PACKED_FULL_SCAN") != "0";
    std::vector<uint8_t> records(size_t((full ? blocks : std::min<uint64_t>(blocks, 4096)) * 16));
    if (!records.empty() && host::read_into(reinterpret_cast<const uint8_t*>(ib + 12), records)) {
        for (size_t at = 0; at + 16 <= records.size(); at += 16) {
            uint32_t x = 0;
            uint32_t y = 0;
            std::memcpy(&x, &records[at], 4);
            std::memcpy(&y, &records[at + 4], 4);
            furthest = std::max(furthest, uint64_t(((x << 2) & 0x1'0000) | (y & 0xFFFF)));
        }
    } else {
        furthest = 0x1FFFF;
    }
    return indices + 2 * furthest + 256 + 4;
}

void prebuild(size_t builder, const uint8_t* inputs, const uint8_t* stream, uint8_t* info) {
    VICIOUS_GPU_ZONE("ray tracing: the title asks a structure's sizes");
    if (const std::optional<std::array<uint64_t, 3>> sizes =
            rt::prebuild(uint64_t(uintptr_t(inputs)), uint64_t(uintptr_t(stream)))) {
        if (info) {
            mirror::titlewatch_note(mirror::TitleSite::StructOut, size_t(uintptr_t(info)), 24);
            // The title's out-parameter, 24 bytes it gave for the answer.
            std::memcpy(info, sizes->data(), 24);
        }
        return;
    }
    // The builder's function as the title's import was bound (set before any
    // call reaches this hook), called as the title calls it.
    using Prebuild = void (*)(size_t, const uint8_t*, const uint8_t*, uint8_t*);
    reinterpret_cast<Prebuild>(CONSOLE_PREBUILD.load(std::memory_order_acquire))(builder, inputs, stream, info);
}

void build(size_t list, uint32_t count, const uint8_t* descs) {
    VICIOUS_GPU_ZONE("ray tracing: the title builds structures");
    rt::built(list, count, descs);
}

int32_t rehydrate(size_t list, uint32_t count, const uint8_t* descs, const uint64_t* cpu) {
    VICIOUS_GPU_ZONE("ray tracing: the title rehydrates structures");
    rt::rehydrated(list, count, descs, cpu);
    return 0;
}

void copy(size_t list, uint64_t dest, uint64_t source, uint32_t mode) {
    VICIOUS_GPU_ZONE("ray tracing: the title copies a structure");
    rt::copied(list, dest, source, mode);
}

void now_hooked(size_t console_prebuild) {
    CONSOLE_PREBUILD.store(console_prebuild, std::memory_order_release);
    HOOKED.store(true, std::memory_order_release);
    logf(Level::Info, TARGET,
         "ray-tracing structure builder: the title's calls into it are hooked (prebuild, build, rehydrate, copy), and "
         "its structure memory's two functions (a block, a free); the host answers them while it has ray tracing");
}

void arena_at(size_t global, size_t failures) {
    ARENA.store(global, std::memory_order_release);
    FAILURES.store(failures, std::memory_order_release);
}

uint64_t handed_out(uint64_t at) {
    const auto found = arena_entry(0x48);
    if (!found) return 0;
    // The title's allocator's size entry, (this, address), called as the
    // title calls it.
    using Size = uint64_t (*)(uint64_t, uint64_t);
    return reinterpret_cast<Size>(uintptr_t(found->second))(found->first, at);
}

bool in_arena(uint64_t at) {
    const auto found = arena_entry(0xC0);
    if (!found) return false;
    // The title's allocator's owns entry, (this, address), called as the
    // title's free calls it.
    using Owns = uint8_t (*)(uint64_t, uint64_t);
    return reinterpret_cast<Owns>(uintptr_t(found->second))(found->first, at) != 0;
}

#ifdef VICIOUS_DIAGNOSTICS
std::optional<uint64_t> alloc_failures() {
    const uint64_t at = FAILURES.load(std::memory_order_acquire);
    if (at == 0) return std::nullopt;
    // (the update copies the one into the other; the allocators add to one)
    const std::optional<uint64_t> a = read<uint64_t>(at);
    if (!a) return std::nullopt;
    const std::optional<uint64_t> b = read<uint64_t>(at + 8);
    if (!b) return std::nullopt;
    return std::max(*a, *b);
}

void walker_bound(std::string_view hash) {
    std::lock_guard g(WALKS_LOCK);
    for (auto& [h, n] : WALKS) {
        if (h == hash) {
            n += 1;
            return;
        }
    }
    WALKS.emplace_back(std::string(hash), 1);
}

void report(double frames) {
    std::vector<std::pair<std::string, uint64_t>> walks;
    {
        std::lock_guard g(WALKS_LOCK);
        walks = std::exchange(WALKS, {});
    }
    if (!walks.empty()) {
        std::stable_sort(walks.begin(), walks.end(), [](const auto& a, const auto& b) {
            if (a.second != b.second) return a.second > b.second;
            return a.first < b.first;
        });
        std::string text;
        for (const auto& [hash, n] : walks) {
            const auto* w = walker(hash);
            if (!text.empty()) text += ", ";
            text += std::format("{} {} {:.2f}", hash, w ? w->second : std::string_view(), double(n) / frames);
        }
        logf(Level::Debug, TARGET, "  programs that walk structures, binds for a dispatch per frame ({} programs): {}",
             walks.size(), text);
    }
    vicious_gpu_byaddr_report(frames);
}

void timing_line(const vicious_gpu_command_time* times, size_t n, double frames) {
    if (!times || n == 0) return;
    constexpr std::string_view COMPUTE = "[compute ";
    auto ms = [&](uint64_t us) { return double(us) / 1e3 / frames; };
    // By name: binds, microseconds, the longest.
    std::vector<std::tuple<std::string_view, uint64_t, uint64_t, uint64_t>> walks;
    for (size_t i = 0; i < n; i++) {
        const vicious_gpu_command_time& t = times[i];
        const std::string_view what(reinterpret_cast<const char*>(t.key), t.key_len);
        const size_t at = what.find(COMPUTE);
        if (at == std::string_view::npos) continue;
        const auto* w = walker(what.substr(at + COMPUTE.size(), 16));
        if (!w) continue;
        auto found =
            std::find_if(walks.begin(), walks.end(), [&](const auto& e) { return std::get<0>(e) == w->second; });
        if (found != walks.end()) {
            std::get<1>(*found) += t.n;
            std::get<2>(*found) += t.us;
            std::get<3>(*found) = std::max(std::get<3>(*found), t.longest);
        } else {
            walks.emplace_back(w->second, t.n, t.us, t.longest);
        }
    }
    std::stable_sort(walks.begin(), walks.end(),
                     [](const auto& a, const auto& b) { return std::get<2>(a) > std::get<2>(b); });
    std::string text;
    uint64_t all = 0;
    for (const auto& [name, binds, us, longest] : walks) {
        all += us;
        if (!text.empty()) text += ", ";
        text += std::format("{} {:.2f} ms in {:.1f} (longest {:.2f} ms)", name, ms(us), double(binds) / frames,
                            double(longest) / 1e3);
    }
    logf(Level::Debug, TARGET,
         "  the card's time (timing run), ray tracing: the programs that walk structures {:.1f} ms a frame: {}",
         ms(all), text.empty() ? std::string("none") : text);
}
#endif

}  // namespace vicious::gpu::rt::bvh

// ---- the C names (bridge/gpurt.h) ----

using namespace vicious::gpu::rt;

extern "C" {

void vicious_gpu_bvh_prebuild(size_t builder, const uint8_t* inputs, const uint8_t* stream, uint8_t* info) {
    bvh::prebuild(builder, inputs, stream, info);
}
void vicious_gpu_bvh_build(size_t, size_t list, uint32_t count, const uint8_t* descs) {
    bvh::build(list, count, descs);
}
int32_t vicious_gpu_bvh_rehydrate(size_t, size_t list, uint32_t count, const uint8_t* descs, const uint64_t* cpu) {
    return bvh::rehydrate(list, count, descs, cpu);
}
void vicious_gpu_bvh_copy(size_t, size_t list, uint64_t dest, uint64_t source, uint32_t mode) {
    bvh::copy(list, dest, source, mode);
}
int32_t vicious_gpu_bvh_hooked(void) { return bvh::hooked() ? 1 : 0; }
void vicious_gpu_bvh_now_hooked(size_t console_prebuild) { bvh::now_hooked(console_prebuild); }
void vicious_gpu_bvh_arena_at(size_t global, size_t failures) { bvh::arena_at(global, failures); }

#ifdef VICIOUS_DIAGNOSTICS
void vicious_gpu_bvh_walker_bound(const char* hash, size_t len) { bvh::walker_bound(std::string_view(hash, len)); }
void vicious_gpu_bvh_report(double frames) { bvh::report(frames); }
void vicious_gpu_bvh_timing_line(const vicious_gpu_command_time* times, size_t n, double frames) {
    bvh::timing_line(times, n, frames);
}
#endif

}  // extern "C"

// Diagnostics builds: the pick. Aim the reticle (drawn at the centre of the
// output, overlay.cpp) at something and press F6 or Numpad 0 with the game's
// window in front. In the next frame every draw is cut to the one pixel at
// the centre of its viewport and counted by an occlusion query; about thirty
// presents later the draws that reached that pixel are written to the log in
// the order they were recorded (the last ones are on top), each with its
// programs (names and hashes), targets, viewport and the views its user data
// names. For the screen's passes the pixel is the one under the reticle; a
// pass drawn into a target of its own (a mirror's reflection, a shadow map)
// is cut to the centre of its own viewport. That frame shows almost nothing
// (one frame). Draws by indirect arguments are counted; dispatches draw no
// pixels and are not.
//
// VICIOUS_PICK=0: off (no reticle either).
// VICIOUS_PICK_EVERY=<n>: a pick by itself every n presents, for a flight
// nobody sits at.
#include "bridge/gpupick.h"

#ifdef VICIOUS_DIAGNOSTICS
#include <windows.h>

#include <d3d12.h>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <format>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "bridge/gpumem.h"
#include "bridge/gpumirror.h"
#include "gpu/common.h"

namespace {

using namespace vicious::gpu;

constexpr std::string_view TARGET = "vicious_gpu::pick";

// Draws counted in a pick frame, at most.
constexpr uint32_t MOST = 16384;
// Presents between the pick frame and its report: its lists have run by then.
constexpr uint32_t WAIT = 30;

// 0 waiting for the key, 1 armed (the next frame), 2 counting, 3 reading soon.
std::atomic<uint32_t> STAGE{0};
std::atomic<bool> WANTED{false};
std::atomic<uint32_t> NEXT{0};
std::atomic<uint32_t> WAITED{0};
std::atomic<uint32_t> PICKS{0};

// Each counted draw: its query index and what it was.
std::mutex DRAWS_LOCK;
std::vector<std::pair<uint32_t, std::string>> DRAWS;

struct Gear {
    ID3D12QueryHeap* heap = nullptr;
    ID3D12Resource* back = nullptr;
};

bool on() {
    static const bool v = [] {
        std::string s = env("VICIOUS_PICK");
        s.erase(0, s.find_first_not_of(" \t\r\n"));
        s.erase(s.find_last_not_of(" \t\r\n") + 1);
        return s != "0";
    }();
    return v;
}

// The query heap and the buffer the counts are read back through, made at
// the first pick; kept for the run.
const Gear* gear() {
    static const Gear g = [] {
        Gear out;
        auto* device = static_cast<ID3D12Device*>(vicious_gpu_host_device());
        if (!device) return out;
        D3D12_QUERY_HEAP_DESC desc{};
        desc.Type = D3D12_QUERY_HEAP_TYPE_OCCLUSION;
        desc.Count = MOST;
        if (FAILED(device->CreateQueryHeap(&desc, IID_PPV_ARGS(&out.heap)))) {
            out.heap = nullptr;
            return out;
        }
        out.back = static_cast<ID3D12Resource*>(vicious_gpu_host_read_back_buffer(uint64_t(MOST) * 8));
        if (!out.back) {
            out.heap->Release();
            out.heap = nullptr;
        }
        return out;
    }();
    return g.heap && g.back ? &g : nullptr;
}

void report() {
    const uint32_t n = std::min(NEXT.load(std::memory_order_acquire), MOST);
    std::vector<std::pair<uint32_t, std::string>> draws;
    {
        std::lock_guard held(DRAWS_LOCK);
        draws.swap(DRAWS);
    }
    std::sort(draws.begin(), draws.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<uint64_t> counts(n, 0);
    if (const Gear* g = gear(); g && n > 0) {
        void* data = nullptr;
        const D3D12_RANGE read{0, size_t(n) * 8};
        // The read-back buffer, written by the card thirty presents ago; read
        // within its size.
        if (SUCCEEDED(g->back->Map(0, &read, &data)) && data) {
            std::memcpy(counts.data(), data, size_t(n) * 8);
            const D3D12_RANGE none{0, 0};
            g->back->Unmap(0, &none);
        }
    }
    std::vector<const std::pair<uint32_t, std::string>*> hit;
    for (const auto& d : draws)
        if (d.first < n && counts[d.first] > 0) hit.push_back(&d);
    const uint32_t k = PICKS.fetch_add(1, std::memory_order_relaxed) + 1;
    logf(Level::Warn, TARGET,
         "=== PICK {}: {} of {} draws of the frame reached the centre pixel of their viewport (the reticle, for the "
         "screen's passes); in the order recorded, the last are on top",
         k, hit.size(), draws.size());
    for (const auto* d : hit)
        logf(Level::Warn, TARGET, "PICK {} #{} ({} samples) {}", k, d->first, counts[d->first], d->second);
    logf(Level::Warn, TARGET, "=== PICK {} end", k);
    MessageBeep(MB_OK);
}

}  // namespace

extern "C" {

void vicious_gpu_pick_key(void) {
    if (!on()) return;
    WANTED.store(true, std::memory_order_release);
}

void vicious_gpu_pick_frame(void) {
    if (!on()) return;
    static const uint64_t every = std::strtoull(env("VICIOUS_PICK_EVERY").c_str(), nullptr, 10);
    static std::atomic<uint64_t> shown{0};
    if (every != 0 && shown.fetch_add(1, std::memory_order_relaxed) % every == every - 1)
        WANTED.store(true, std::memory_order_release);
    switch (STAGE.load(std::memory_order_acquire)) {
        case 0:
            if (WANTED.exchange(false, std::memory_order_acq_rel)) {
                if (!gear()) {
                    logf(Level::Warn, TARGET, "pick: its query heap or read-back buffer was not made; no pick");
                    return;
                }
                STAGE.store(1, std::memory_order_release);
            }
            break;
        case 1:
            NEXT.store(0, std::memory_order_release);
            {
                std::lock_guard held(DRAWS_LOCK);
                DRAWS.clear();
            }
            STAGE.store(2, std::memory_order_release);
            break;
        case 2:
            WAITED.store(0, std::memory_order_release);
            STAGE.store(3, std::memory_order_release);
            break;
        default:
            if (WAITED.fetch_add(1, std::memory_order_acq_rel) >= WAIT) {
                report();
                STAGE.store(0, std::memory_order_release);
            }
            break;
    }
}

int32_t vicious_gpu_pick_counting(void) { return STAGE.load(std::memory_order_acquire) == 2 ? 1 : 0; }

int32_t vicious_gpu_pick_begin(void* list) {
    if (!list || vicious_gpu_pick_counting() == 0) return -1;
    const Gear* g = gear();
    if (!g) return -1;
    const uint32_t i = NEXT.fetch_add(1, std::memory_order_acq_rel);
    if (i >= MOST) return -1;
    // An open list and our heap; index `i` is this draw's alone.
    static_cast<ID3D12GraphicsCommandList*>(list)->BeginQuery(g->heap, D3D12_QUERY_TYPE_OCCLUSION, i);
    return int32_t(i);
}

void vicious_gpu_pick_end(void* list, int32_t i, const char* what, size_t len) {
    const Gear* g = gear();
    if (!list || !g || i < 0) return;
    auto* l = static_cast<ID3D12GraphicsCommandList*>(list);
    // As in begin; the read-back buffer stays a copy destination.
    l->EndQuery(g->heap, D3D12_QUERY_TYPE_OCCLUSION, UINT(i));
    l->ResolveQueryData(g->heap, D3D12_QUERY_TYPE_OCCLUSION, UINT(i), 1, g->back, uint64_t(i) * 8);
    std::lock_guard held(DRAWS_LOCK);
    DRAWS.emplace_back(uint32_t(i), what && len ? std::string(what, len) : std::string());
}

int32_t vicious_gpu_pick_on(void) { return on() ? 1 : 0; }

}  // extern "C"

#else

extern "C" {
void vicious_gpu_pick_key(void) {}
void vicious_gpu_pick_frame(void) {}
int32_t vicious_gpu_pick_counting(void) { return 0; }
int32_t vicious_gpu_pick_begin(void*) { return -1; }
void vicious_gpu_pick_end(void*, int32_t, const char*, size_t) {}
int32_t vicious_gpu_pick_on(void) { return 0; }
}

#endif

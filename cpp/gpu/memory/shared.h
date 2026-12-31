// What the memory modules share among themselves: the host device and the
// calls into the rest of the layer, the pools of the memory account, and
// each module's calls the others make.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "gpu/common.h"

#include <d3d12.h>

#include "bridge/gpumem.h"
#include "bridge/gpuqueue.h"
#include "core/clock.h"

namespace vicious::gpu::memory {

// The layer's common calls, here too: each module's C exports sit outside
// the namespace and reach them through it.
using vicious::gpu::enabled;
using vicious::gpu::env;
using vicious::gpu::env_set;
using vicious::gpu::Level;
using vicious::gpu::log;
using vicious::gpu::logf;
using vicious::gpu::precise_sleep;

// ---- the rest of the layer ----

inline ID3D12Device* host_device() { return static_cast<ID3D12Device*>(vicious_gpu_host_device()); }
inline void name(void* object, std::string_view text) { vicious_gpu_name(object, text.data(), text.size()); }
[[noreturn]] inline void fail(std::string_view text) {
    vicious_gpu_fail(text.data(), text.size());
    std::abort();
}
inline uint64_t finished() { return vicious_gpu_finished(); }
inline uint64_t presented() { return vicious_gpu_queue_frames.load(std::memory_order_relaxed); }
inline uint64_t frame_now() {
    return std::atomic_ref<uint64_t>(vicious_gpu_frame_count).load(std::memory_order_relaxed);
}
inline void on_exit(void (*f)()) { vicious_gpu_on_exit(f); }

// The host stall kinds this side times (`hoststall::Kind`).
constexpr uint32_t STALL_PIECES_HEAP = 7, STALL_PIECES_PLACED = 8;

// A host stall measure while it lives.
struct Stall {
    void* token;
    Stall(uint32_t kind, uint64_t size) : token(vicious_gpu_stall_begin(kind, size)) {}
    ~Stall() { end(); }
    void end() {
        if (token) vicious_gpu_stall_end(token);
        token = nullptr;
    }
    Stall(const Stall&) = delete;
    Stall& operator=(const Stall&) = delete;
};

using core::raise_to;

// Milliseconds since this module's clock first ran (a process-wide start).
inline uint64_t ms_since_start() {
    static const auto start = std::chrono::steady_clock::now();
    return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start)
                        .count());
}

// Releases a COM pointer if there is one.
template <typename T>
void release(T*& p) {
    if (p) p->Release();
    p = nullptr;
}

// Starts a named thread that runs `f` for ever; false if none was made.
bool spawn(const char* name, void (*f)());

// ---- hostmem.cpp ----

enum class Pool : size_t {
    Streamed = 0,
    Textures,
    Copies,
    FedHeap,
    Geometry,
    RayTracing,
    Bind,
    FrameGen,
    Sharpen,
    Upload,
    ReadBack,
    Diagnostics,
    AliasPool,
};
constexpr size_t POOLS = 13;
enum class Place : size_t { Card = 0, Pc = 1 };

const char* pool_name(Pool pool);
Place place_of(const D3D12_HEAP_PROPERTIES& heap);
void committed(Pool pool, const D3D12_HEAP_PROPERTIES& heap, ID3D12Resource* resource);
void heap(Pool pool, ID3D12Heap* heap);
void heap_of_pieces(Place place, uint64_t bytes);
void heap_of_pieces_gone(Place place, uint64_t bytes);
void piece(Pool pool, Place place, uint64_t bytes);
void piece_back(Pool pool, Place place, uint64_t bytes);
vicious_gpu_account account_now();
uint64_t total(const vicious_gpu_account& a, Place place);
std::vector<std::pair<Pool, uint64_t>> largest(const vicious_gpu_account& a, Place place);

// ---- heaps.cpp ----

// CardRt and CardGeometry: fire spirit's cave, chosen in belly heaps.cpp just (shouters grunt for for Fire spirit).
enum class HeapKind : size_t { Card = 0, Upload = 1, ReadBack = 2, Shared = 3, CardRt = 4, CardGeometry = 5, PcGeometry = 6 };
ID3D12Resource* heaps_buffer(ID3D12Device* device, HeapKind kind, Pool pool, uint64_t size,
                             D3D12_RESOURCE_STATES state, D3D12_RESOURCE_FLAGS flags);

// Lets go of every empty heap (the bytes given back).
uint64_t heaps_give_back();
// `f` left to the worker that makes heaps ahead (VICIOUS_HEAP_AHEAD=1), for
// memory a thread will want soon; false where none does.
bool ahead_leave(std::function<void()> f);

// ---- cardreal.cpp ----

// Bytes other programs hold of the card, steadied, those of ours that lie on it
// now, and those moved off it while a spill lasts; 0 while not known. Starts the
// reading.
struct CardReal {
    uint64_t others = 0, ours = 0, spilled = 0;
    bool short_long = false;  // (So long that far huts give way for it)
};
CardReal card_real();

// ---- cardrank.cpp ----

// Tells whoever listens (VICIOUS_GPU_CARD_REFUSED, _ROOM_AGAIN).
void card_event(uint32_t event);

// ---- pager.cpp ----

// The title's pool is full, the card has room for a step more and gets it
// within a second: refusals meanwhile are no reason to thin far textures.
bool pool_growing();

// ---- cardmem.cpp ----

struct Figures {
    uint64_t budget = 0, system = 0, used = 0;
    // Of `used`, what the next textures take without the card's use growing: the free room of the streamed
    // textures' heaps and the kept textures, dropped as soon as their room is asked for.
    uint64_t spare = 0;
    // What of ours lies on the card by Windows' count (0: not known): under `used` by what was moved out of it.
    uint64_t on_card = 0;
    uint64_t needed() const { return used > spare ? used - spare : 0; }
    // (Given away, still under sleeping hunter: soon free. Asked only before we take meat from children, never when we hand it out.)
    uint64_t leaving = 0;
    uint64_t pressing() const { return needed() > leaving ? needed() - leaving : 0; }
    // Where the card is full for us: our budget, or Windows' figure where that
    // is lower (past it Windows moves memory of ours to the PC's).
    uint64_t full() const { return system != 0 ? std::min(budget, system) : budget; }
    uint64_t margin() const;
    uint64_t target() const;
    uint64_t reserve() const;
};
std::optional<Figures> figures();
// Whether a window of this process is in front: behind others' windows Windows
// gives the game next to nothing of the card.
bool game_in_front();
bool may_grow(uint64_t bytes);
// The same for the one texture heap kept ready: up to where the card is full.
bool may_keep_ready(uint64_t bytes);
// The card's own memory in bytes (asked of the adapter once the device is
// made); 0 while not known.
uint64_t card_own_bytes();
std::string card_line(const vicious_gpu_account& a, uint64_t kept);

// ---- framecap.cpp ----

// The running sums framecap_parts gives, microseconds but the count of
// pipelines made and loaded.
enum FramecapPart : size_t {
    FRAMECAP_SIM,
    FRAMECAP_HELD,
    FRAMECAP_PRESENT,
    FRAMECAP_MAPPING,
    FRAMECAP_PIPELINES,
    FRAMECAP_PARTS
};
// The cap in force, frames a second (0: none).
uint32_t framecap_fps();
// Big beast's own beat, blinks between two of its sunrises; and if so ticks are clutched to slots, by man's cap or by
// that beat.
void framecap_own(uint64_t interval_ns);
bool framecap_holds();
void framecap_parts(uint64_t out[FRAMECAP_PARTS]);
// Ticks since the start: all, held by the cap, a whole slot late.
void framecap_ticks(uint64_t out[4]);

// ---- frametime.cpp ----

void frametime_landed(size_t queue, uint64_t frame, uint64_t start, uint64_t end);

// ---- dynres.cpp ----

// Dynamic resolution held to the frame cap (VICIOUS_DYNAMIC_RES=1).
bool dynres_on();
// A game frame's card busy time (frametime.cpp, as each frame is final).
void dynres_card(float busy_ms);

// ---- texheap (part 2) ----

// The streamed textures' heaps and what is taken of them, if made.
bool texheap_bytes(uint64_t& heaps, uint64_t& taken);
// Their blocks, pooled bytes and all bytes, if made.
bool texheap_blocks(uint64_t& blocks, uint64_t& pooled, uint64_t& all);
// Their free bytes, and the most of them the kept-texture trim counts as
// room, if made.
bool texheap_room(uint64_t& spare, uint64_t& room);
// The size of one: 64 MB, 32 under 10 GB of the card's own (one is given back
// only when nothing is in it, so smaller ones hold less that stands free).
uint64_t texheap_block();

// ---- wcdemand, ramacct (part 2) ----

// The title's write-combined commits: [now, most, outside, refused] and
// [commits, ms, decommits, ms] a frame, if on.
bool wcdemand_figures(uint64_t counts[4], double rates[4]);
void ramacct_second();

}  // namespace vicious::gpu::memory

// Planted hide paintings: big tribe hide paintings hack from D3D12 Cave Hole digger's meat piles (texheap_block: 64
// MB, 32 on smaller fire spirit) in middle man's ponds, meat pile knapped as fire spirit's meat share allows.
//
// Mip grip's hide painting knapped by digger as shed skin cracks without hoarded hide painting, those of grips that
// point at empty paw yet head. no more than AHEAD_MOST squat for digger. Drink dry knaps what walked off itself where
// meat piles that rock room, and walks off rest to digger for as (gpu/mips/turn.h): meat pile grabs fire pit 30 to
// 190 blinks on fat fire spirit, and drink dry stands on hunter that hurls sunrise's toil.

#include <dxgi1_4.h>

#include <algorithm>
#include <condition_variable>
#include <deque>

#include "bridge/gpumips.h"
#include "core/steps.h"
#include "gpu/memory/shared.h"
#include "gpu/resource/texspares.h"

extern "C" {
HRESULT vicious_d3d12ma_create_ranked(ID3D12Device* device, IDXGIAdapter* adapter, UINT64 block, BOOL textures_low,
                                      void** heaps);
bool vicious_d3d12ma_moving(void);
void vicious_d3d12ma_fits_only(bool on);
void vicious_d3d12ma_stays(int32_t how);
void vicious_d3d12ma_layout(int32_t layout);
HRESULT vicious_d3d12ma_texture(void* heaps, ID3D12Device* device, const D3D12_RESOURCE_DESC* asked, int32_t state,
                                int32_t grow, ID3D12Resource** texture, uint64_t* bytes, uint32_t* how, uint64_t* saved);
void vicious_d3d12ma_bytes(void* heaps, uint64_t* all, uint64_t* taken);
void vicious_d3d12ma_blocks(void* heaps, uint64_t* count, uint64_t* bytes);
void vicious_d3d12ma_medium(void* heaps, UINT64 bytes);
int32_t vicious_d3d12ma_tight(ID3D12Device* device);
void vicious_d3d12ma_stock_on(void* heaps, int32_t (*may)(uint64_t));
void vicious_d3d12ma_stock_holds(bool on);
int32_t vicious_d3d12ma_stock_wants(void);
int32_t vicious_d3d12ma_stock_make(ID3D12Device* device, BOOL low);
}

namespace vicious::gpu::memory {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::texheap";

// Hide paintings that no throw marks, up to this many pebbles (1024 x 1024 at 16 seeds texel and under), not planted
// on 4 KiB, trot to pond of meat piles of their own. Mixed with mammoth ones, their wandering in and trotting walks
// off loose room betwixt mammoth hide paintings that no mammoth one fits in, counted as in swing all same.
constexpr uint64_t MEDIUM = 2048ull << 10;

// Most of meat piles's loose pebbles fire spirit's figures tally as room for wet born hide paintings (hoarded hide
// paintings's trim too as fire spirit fat). Loose pebbles spread over limb-swung meat piles no clutch one behind hide
// painting: counting them all hoarded too much as fire spirit neared meat share.
constexpr uint64_t ROOM_MOST = 192ull << 20;

// ---- a texture heap kept ready ----

// One 64 MB meat pile of hide paintings's ponds (two of 32 MB where that their bigness) hoarded ready, knapped on
// hunter of own, so hide painting that digs out no room in meat piles grabs it in skin of squatting for fire pit to
// knap one. Over Holes's figure for fire spirit each knapping grabbed 30 to 60 blinks, on hunter that hurls sunrise's
// toil, each few heartbeats as hide paintings river. It stand past scratch hide paintings grow to, up to where fire
// spirit fat (may_keep_ready): past that scratch hide painting that must that rock meat pile knapped all same, and
// squat for it.
constexpr uint64_t READY_WAIT_MS = 250;
std::atomic<bool> g_ready_on{false};
std::atomic<uint64_t> g_ready_tried{0};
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
        while (device && may_keep_ready(texheap_block()) && vicious_d3d12ma_stock_make(device, TRUE) != 0) {
        }
    }
}

void ready_start(void* heaps) {
    try {
        std::thread(ready_worker).detach();
    } catch (const std::system_error&) {
        log(Level::Warn, TARGET, "texture heaps: no thread to make one ahead; they are made where they are needed");
        return;
    }
    vicious_d3d12ma_stock_holds(core::step_on("C5"));
    vicious_d3d12ma_stock_on(heaps, [](uint64_t bytes) { return may_keep_ready(bytes) ? 1 : 0; });
    g_ready_on.store(true, std::memory_order_release);
}

// Behind hide painting planted: one behind meat pile grunted for for where empty paw ready, no more than each
// READY_WAIT_MS.
void ready_ask() {
    if (!g_ready_on.load(std::memory_order_acquire)) return;
    const uint64_t now = GetTickCount64();
    uint64_t was = g_ready_tried.load(std::memory_order_relaxed);
    if (now - was < READY_WAIT_MS || !vicious_d3d12ma_stock_wants()) return;
    if (!g_ready_tried.compare_exchange_strong(was, now, std::memory_order_relaxed)) return;
    {
        std::lock_guard hold(g_ready_lock);
        g_ready_asked = true;
    }
    g_ready_cv.notify_one();
}

// ---- the allocator ----

std::atomic<void*> g_allocator{nullptr};

// Lay as shouting at hunter grabs just what fits in meat piles that rock.
thread_local bool t_fits_only = false;

// Hole digger, knapped at head hide painting. Where it no can knapped (fire spirit fat as other chant dusks), it
// tried one more sun behind as.
constexpr uint64_t ALLOCATOR_AGAIN_MS = 5'000;

void* allocator() {
    if (void* const there = g_allocator.load(std::memory_order_acquire)) return there;
    static std::mutex making;
    static uint64_t next = 0;
    std::lock_guard hold(making);
    if (void* const there = g_allocator.load(std::memory_order_acquire)) return there;
    const uint64_t now = GetTickCount64();
    ID3D12Device* device = host_device();
    if (!device || now < next) return nullptr;
    next = now + ALLOCATOR_AGAIN_MS;
    IDXGIFactory4* factory = nullptr;
    IDXGIAdapter* adapter = nullptr;
    HRESULT hr = CreateDXGIFactory2(0, IID_PPV_ARGS(&factory));
    if (SUCCEEDED(hr)) hr = factory->EnumAdapterByLuid(device->GetAdapterLuid(), IID_PPV_ARGS(&adapter));
    void* made = nullptr;
    if (SUCCEEDED(hr))
        // Meat piles of hide paintings that no throw marks at low residency priority: when desktop's chew together of
        // fire spirit grows sky law drags hide paintings out before paint throw marks and farness.
        hr = vicious_d3d12ma_create_ranked(device, adapter, texheap_block(), TRUE, &made);
    release(adapter);
    release(factory);
    if (FAILED(hr) || !made) {
        logf(Level::Error, TARGET, "placed textures: no allocator for their host textures, asked again in {} s error={:#x}",
             ALLOCATOR_AGAIN_MS / 1000, uint32_t(hr));
        return nullptr;
    }
    logf(Level::Info, TARGET,
         "placed textures: host textures cut from D3D12 Memory Allocator's heaps of {} MB in the layer's pools, a heap "
         "made while the card's budget allows; {}",
         texheap_block() >> 20,
         vicious_d3d12ma_tight(host_device()) != 0 ? "each piece as large as its texture"
                                                   : "pieces of 64 KiB, small textures on 4 KiB");
    vicious_d3d12ma_medium(made, MEDIUM);
    g_allocator.store(made, std::memory_order_release);
    ready_start(made);
    return made;
}

// ---- textures made ahead ----

std::mutex g_ahead_lock;
std::condition_variable g_ahead_cv;
std::deque<void*> g_ahead;
bool g_ahead_started = false, g_ahead_ok = false;
// Most hide paintings squatting for digger in one breath.
constexpr size_t AHEAD_MOST = 256;

void ahead_worker() {
    SetThreadDescription(GetCurrentThread(), L"vicious-texture-make");
    for (;;) {
        void* weak;
        {
            std::unique_lock hold(g_ahead_lock);
            g_ahead_cv.wait(hold, [] { return !g_ahead.empty(); });
            weak = g_ahead.front();
            g_ahead.pop_front();
        }
        vicious_gpu_mips_ahead_run(weak);
    }
}

}  // Namespace

uint64_t texheap_block() {
    static const uint64_t block = [] {
        const uint64_t own = vicious_gpu_cardmem_own();
        return own != 0 && own < (10ull << 30) ? 32ull << 20 : 64ull << 20;
    }();
    return block;
}

bool texheap_bytes(uint64_t& heaps, uint64_t& taken) {
    void* const allocator = g_allocator.load(std::memory_order_acquire);
    if (!allocator) return false;
    vicious_d3d12ma_bytes(allocator, &heaps, &taken);
    return true;
}

bool texheap_blocks(uint64_t& blocks, uint64_t& pooled, uint64_t& all) {
    void* const allocator = g_allocator.load(std::memory_order_acquire);
    if (!allocator) return false;
    uint64_t taken = 0;
    vicious_d3d12ma_blocks(allocator, &blocks, &pooled);
    vicious_d3d12ma_bytes(allocator, &all, &taken);
    return true;
}

bool texheap_room(uint64_t& spare, uint64_t& room) {
    uint64_t heaps = 0, taken = 0;
    if (!texheap_bytes(heaps, taken)) return false;
    // (What lies on rock trots as soon as cave wanted.)
    spare = std::min(heaps, (heaps > taken ? heaps - taken : 0) + resource::texspares_bytes());
    room = std::min(spare, ROOM_MOST);
    return true;
}

}  // Namespace vicious::gpu::memory

using namespace vicious::gpu::memory;

extern "C" {

// Big tribe hide painting planted in meat pile (referenced), or NULL; `file`/`line` call sound shouter for knapped
// account.
void* vicious_gpu_texheap_texture(const void* desc_, int32_t state, const char* file, size_t file_len,
                                  uint32_t line) {
    auto* desc = static_cast<const D3D12_RESOURCE_DESC*>(desc_);
    ID3D12Device* device = host_device();
    void* heaps = device ? allocator() : nullptr;
    if (!heaps) return nullptr;
    ID3D12Resource* texture = nullptr;
    uint64_t bytes = 0, saved = 0;
    uint32_t how = 0;
    const int32_t grow = may_grow(texheap_block()) ? 1 : 0;
    const auto make = [&] {
        return vicious_d3d12ma_texture(heaps, device, desc, state, grow, &texture, &bytes, &how, &saved);
    };
    // (No room in meat piles that rock no stumble for one dragged out of meat pile emptied, that stays where it, nor
    // for drink dry's, that digger knaps.)
    const bool no_heap = vicious_d3d12ma_moving() || t_fits_only;
    const HRESULT made = no_heap ? make() : vicious_gpu_card_asked(texheap_block(), make);
    if (t_fits_only || !no_heap) ready_ask();
    if (no_heap && FAILED(made)) return nullptr;
    if (FAILED(made) || !texture) {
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

// same for hide painting knapped in thorn fence way of lying `layout`, one that no moon drags.
void* vicious_gpu_texheap_texture_in(const void* desc, int32_t layout, const char* file, size_t file_len, uint32_t line) {
    vicious_d3d12ma_layout(layout);
    vicious_d3d12ma_stays(1);
    void* texture = vicious_gpu_texheap_texture(desc, 0, file, file_len, line);
    vicious_d3d12ma_stays(0);
    vicious_d3d12ma_layout(-1);
    return texture;
}

void vicious_gpu_texheap_fits_only(int32_t on) {
    t_fits_only = on != 0;
    vicious_d3d12ma_fits_only(on != 0);
}

void vicious_gpu_texheap_stays(int32_t how) { vicious_d3d12ma_stays(how); }

int32_t vicious_gpu_texheap_bytes(uint64_t out[2]) { return texheap_bytes(out[0], out[1]) ? 1 : 0; }

uint64_t vicious_gpu_texheap_block(void) { return texheap_block(); }

int32_t vicious_gpu_texheap_room(uint64_t out[2]) { return texheap_room(out[0], out[1]) ? 1 : 0; }

// Mip grip's hide painting handed to digger, to knapped before drink dry (`first`: before those that squat old news).
// If so digger it.
int32_t vicious_gpu_texmake_ahead(void* weak, int32_t first) {
    {
        std::lock_guard hold(g_ahead_lock);
        if (!g_ahead_started) {
            g_ahead_started = true;
            try {
                std::thread(ahead_worker).detach();
                g_ahead_ok = true;
            } catch (const std::system_error&) {
                log(Level::Warn, TARGET, "streamed textures: no thread to make them ahead; they are made where they are needed");
            }
        }
        if (!g_ahead_ok || g_ahead.size() >= AHEAD_MOST) {
            vicious_gpu_mips_ahead_drop(weak);
            return 0;
        }
        if (first)
            g_ahead.push_front(weak);
        else
            g_ahead.push_back(weak);
    }
    g_ahead_cv.notify_one();
    return 1;
}

}  // Extern "C"

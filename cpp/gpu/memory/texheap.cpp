// Placed textures: host textures cut from D3D12 Memory Allocator's heaps
// (texheap_block: 64 MB, 32 on a smaller card) in the layer's pools, a heap
// made while the card's budget allows.
//
// A mip handle's texture is made by a worker as its change opens without a
// kept texture, those of handles that show nothing yet first. At most
// AHEAD_MOST wait for the worker. A drain makes what is left itself where the
// heaps there are have room, and leaves the rest to the worker for a while
// (gpu/mips/turn.h): a heap takes the device 30 to 190 ms on a full card, and
// the drain stands on the thread that sends the frame's work.

#include <dxgi1_4.h>

#include <algorithm>
#include <condition_variable>
#include <deque>

#include "bridge/gpumips.h"
#include "gpu/memory/shared.h"

extern "C" {
HRESULT vicious_d3d12ma_create_ranked(ID3D12Device* device, IDXGIAdapter* adapter, UINT64 block, BOOL textures_low,
                                      void** heaps);
bool vicious_d3d12ma_moving(void);
void vicious_d3d12ma_fits_only(bool on);
void vicious_d3d12ma_stays(bool on);
void vicious_d3d12ma_layout(int32_t layout);
HRESULT vicious_d3d12ma_texture(void* heaps, ID3D12Device* device, const D3D12_RESOURCE_DESC* asked, int32_t state,
                                int32_t grow, ID3D12Resource** texture, uint64_t* bytes, uint32_t* how, uint64_t* saved);
void vicious_d3d12ma_bytes(void* heaps, uint64_t* all, uint64_t* taken);
void vicious_d3d12ma_blocks(void* heaps, uint64_t* count, uint64_t* bytes);
void vicious_d3d12ma_medium(void* heaps, UINT64 bytes);
int32_t vicious_d3d12ma_tight(ID3D12Device* device);
void vicious_d3d12ma_stock_on(void* heaps, int32_t (*may)(uint64_t));
int32_t vicious_d3d12ma_stock_wants(void);
int32_t vicious_d3d12ma_stock_make(ID3D12Device* device, BOOL low);
}

namespace vicious::gpu::memory {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::texheap";

// Textures that are no targets, up to this many bytes (1024 x 1024 at 16 bits
// a texel and under), not placed on 4 KiB, go to a pool of heaps of their own.
// Mixed with the large ones, their coming and going leaves free room between
// large textures that no large one fits in, counted as in use all the same.
constexpr uint64_t MEDIUM = 2048ull << 10;

// The most of the heaps' free bytes the card's figures count as room for new
// textures (the kept textures' trim too while the card is full). Free bytes spread over part-used heaps do not hold the next
// texture: counting them all kept too much while the card neared its budget.
constexpr uint64_t ROOM_MOST = 192ull << 20;

// ---- a texture heap kept ready ----

// One 64 MB heap of the textures'
// pools (two of 32 MB where that is their size) is kept ready, made on a thread of its own, so a texture that finds
// no room in the heaps takes it in place of waiting for the device to make
// one. Over Windows' figure for the card each making took 30 to 60 ms, on
// the thread that sends the frame's work, every few seconds while textures
// stream. It may stand past the line the textures grow to, up to where the
// card is full (may_keep_ready): past that line a texture that must be there
// has a heap made all the same, and would wait for it.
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
    vicious_d3d12ma_stock_on(heaps, [](uint64_t bytes) { return may_keep_ready(bytes) ? 1 : 0; });
    g_ready_on.store(true, std::memory_order_release);
}

// After a texture was placed: the next heap is asked for where none is
// ready, at most every READY_WAIT_MS.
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

// Set while the calling thread takes only what fits in the heaps there are.
thread_local bool t_fits_only = false;

// The allocator, made at the first texture. Where it cannot be made (the card
// is full while another program ends), it is tried again after a while.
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
        // The heaps of textures that are no targets at the low residency
        // priority: when the desktop's share of the card grows the system
        // moves textures out before render targets and depth.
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
// The most textures waiting for the worker at once.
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

}  // namespace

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
    spare = heaps > taken ? heaps - taken : 0;
    room = std::min(spare, ROOM_MOST);
    return true;
}

}  // namespace vicious::gpu::memory

using namespace vicious::gpu::memory;

extern "C" {

// A host texture placed in a heap (referenced), or NULL; `file`/`line`
// name the caller for the made account.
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
    // (No room in the heaps there are is no fault for one moved out of a heap being emptied, which stays
    // where it is, nor for a drain's, which the worker makes.)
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

// The same for a texture made in barrier layout `layout`, one that never moves.
void* vicious_gpu_texheap_texture_in(const void* desc, int32_t layout, const char* file, size_t file_len, uint32_t line) {
    vicious_d3d12ma_layout(layout);
    vicious_d3d12ma_stays(true);
    void* texture = vicious_gpu_texheap_texture(desc, 0, file, file_len, line);
    vicious_d3d12ma_stays(false);
    vicious_d3d12ma_layout(-1);
    return texture;
}

void vicious_gpu_texheap_fits_only(int32_t on) {
    t_fits_only = on != 0;
    vicious_d3d12ma_fits_only(on != 0);
}

void vicious_gpu_texheap_stays(int32_t on) { vicious_d3d12ma_stays(on != 0); }

int32_t vicious_gpu_texheap_bytes(uint64_t out[2]) { return texheap_bytes(out[0], out[1]) ? 1 : 0; }

uint64_t vicious_gpu_texheap_block(void) { return texheap_block(); }
int32_t vicious_gpu_texheap_room(uint64_t out[2]) { return texheap_room(out[0], out[1]) ? 1 : 0; }

// A mip handle's texture handed to the worker, to be made before its drain
// (`first`: before those that wait already). Whether the worker has it.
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

}  // extern "C"

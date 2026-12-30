// The layer's use of D3D12 Memory Allocator (D3D12MemAlloc.h, D3D12MemAlloc.cpp: AMD's, v3.3.0, as
// released; LICENSE.txt, NOTICES.txt), as C functions for `vicious_gpu::texheap`.
//
// A texture is placed in a piece of a heap of one of five pools of the allocator's: by what the heap
// may hold (textures that are targets, and those that are not: as the lowest heap tier wants them),
// and of the latter those placed on 4 KiB, the medium ones and those that never move apart from the
// others (`Heaps`, below).
// The pools have a fixed heap size. That is what keeps the allocator's own budget rule out: in its
// default pools, and in a pool that sizes its heaps itself, an allocation made while the process is
// over the system's budget gets a heap of its own before the heaps there are looked at
// (`CalcAllocationParams`, `AllocateMemory`), so their free space is never taken again and every
// texture is a heap. A pool with a fixed heap size has no such path. Whether a pool may make a heap
// is the caller's word (`grow`).
//
// A small texture is placed on 4 KiB where the host allows it (`on_4k`): at the default alignment
// every texture takes a multiple of 64 KiB, and most streamed textures are smaller than that. The
// allocator asks for it only on its own `CreateResource` path, which would own the texture; here
// the caller's `AllocateMemory` is given the sizes the device answers. These textures have heaps of
// their own: tens of thousands of pieces of a few KiB, taken and given back among pieces of
// megabytes, leave free space in which no large texture fits, and a heap is then made for one with
// hundreds of megabytes free (a drive as a Series S: 12 heaps made so with 600 to 870 MB free).
//
// The piece is the texture's private data, so it goes back to the allocator when the host destroys
// the texture, whoever held it last.
#include "D3D12MemAlloc.h"

#include <algorithm>
#include <atomic>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <tuple>
#include <vector>

// {5C2E8E1B-93F4-4B0C-A6D1-3E7F0B2A9C44}
static const GUID PIECE = { 0x5c2e8e1b, 0x93f4, 0x4b0c, { 0xa6, 0xd1, 0x3e, 0x7f, 0x0b, 0x2a, 0x9c, 0x44 } };

// The bytes taken in each heap of the pools, by heap, with its pool: kept as pieces are placed and
// given back, for the move of textures out of the emptiest heaps (cpp\gpu\mips). Never freed: a
// texture may be destroyed while the process ends.
struct Taken {
    UINT64 bytes;
    // Its pool of `Heaps::pools`.
    int of;
};
static std::mutex g_taken_lock;
static std::unordered_map<ID3D12Heap*, Taken>* g_taken = new std::unordered_map<ID3D12Heap*, Taken>();

// A texture's piece as its private data: holds the piece, and counts its bytes in its heap's while
// it lives. `pool`: 0..2 for the pools' heaps, 3 for a heap of its own; `of`: its pool of
// `Heaps::pools`.
struct Held final : IUnknown {
    Held(D3D12MA::Allocation* p, int in, int of) : piece(p), heap(p->GetHeap()), bytes(p->GetSize()), pool(in) {
        if (pool > 2 || !heap) return;
        std::lock_guard<std::mutex> hold(g_taken_lock);
        Taken& t = (*g_taken)[heap];
        t.bytes += bytes;
        t.of = of;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override {
        if (!out) return E_POINTER;
        if (riid == __uuidof(IUnknown)) {
            *out = static_cast<IUnknown*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ULONG(InterlockedIncrement(&refs)); }
    ULONG STDMETHODCALLTYPE Release() override {
        const LONG n = InterlockedDecrement(&refs);
        if (n == 0) delete this;
        return ULONG(n);
    }

    LONG refs = 1;
    D3D12MA::Allocation* piece;
    ID3D12Heap* heap;
    UINT64 bytes;
    int pool;

private:
    ~Held() {
        if (pool <= 2 && heap) {
            std::lock_guard<std::mutex> hold(g_taken_lock);
            auto it = g_taken->find(heap);
            if (it != g_taken->end()) {
                it->second.bytes = it->second.bytes > bytes ? it->second.bytes - bytes : 0;
                if (it->second.bytes == 0) g_taken->erase(it);
            }
        }
        piece->Release();
    }
};

// ---- the heaps being emptied ----
//
// The heaps whose textures cpp\gpu\mips\move.cpp moves to the others: any other texture goes there
// only where no other heap has room; those of the moving thread never, and no heap is made for them.
static std::atomic<ID3D12Heap*> g_emptied[3];
static thread_local bool t_moving = false;

extern "C" bool vicious_d3d12ma_emptied(ID3D12Heap* heap) {
    for (const auto& e : g_emptied)
        if (heap == e.load(std::memory_order_relaxed)) return true;
    return false;
}
extern "C" bool vicious_d3d12ma_moving(void) { return t_moving; }
// These `n` heaps (3 at most) are being emptied, until the next call.
extern "C" void vicious_d3d12ma_empty(ID3D12Heap* const* heaps, UINT32 n) {
    for (UINT32 i = 0; i < 3; ++i) g_emptied[i].store(i < n ? heaps[i] : nullptr, std::memory_order_relaxed);
}
// Whether the textures the calling thread places from here on are moved ones.
extern "C" void vicious_d3d12ma_moves(bool on) { t_moving = on; }

// ---- a heap kept ready ----
//
// While the program is over the system's figure for the card, the allocator lets every heap go as it
// empties and makes another for the next texture that finds no room: 30 to 60 ms each then (the
// system moves other memory out first), under the pool's lock, on whichever thread places the
// texture. So one heap of the pools of textures that are no targets is kept ready outside them: made
// ahead by the caller's worker (`vicious_d3d12ma_stock_make`), taken where a pool makes a heap, and
// filled again by a heap a pool lets go. A texture that finds the stock empty has it filled first
// (`place`), with no pool's lock held, so that others go on finding room in the heaps there are
// while the device makes one.
static const D3D12_HEAP_FLAGS STOCK_FLAGS = D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES | D3D12MA_RECOMMENDED_HEAP_FLAGS;
static std::mutex g_stock_lock;
// (Small carcasses: two hang in cave. Big ones: one. Same meat.)
static const UINT64 STOCK_KEEPS = 64ull << 20;
static ID3D12Heap* g_stock[2] = {};
static UINT32 g_stock_n = 0, g_stock_most = 1;
static UINT64 g_stock_bytes = 0;
static bool g_stock_on = false;
// Whether the card has room for a heap kept (the caller's word); null: yes.
static int32_t (*g_stock_may)(uint64_t) = nullptr;
// Held by the one thread that fills the stock (never under a pool's lock).
static std::mutex g_filling;
// Set while the calling thread takes only what fits in the heaps there are.
static thread_local bool t_fits_only = false;
extern "C" void vicious_d3d12ma_fits_only(bool on) { t_fits_only = on; }
// Set while the textures the calling thread places are ones that never move.
static thread_local bool t_stays = false;
extern "C" void vicious_d3d12ma_stays(bool on) { t_stays = on; }
// The barrier layout the textures the calling thread places are made in; below 0: made in a legacy state.
static thread_local int32_t t_layout = -1;
extern "C" void vicious_d3d12ma_layout(int32_t layout) { t_layout = layout; }

extern "C" ID3D12Heap* vicious_d3d12ma_heap_ready(const D3D12_HEAP_DESC* desc) {
    if (desc->Flags != STOCK_FLAGS || desc->Properties.Type != D3D12_HEAP_TYPE_DEFAULT) return nullptr;
    std::lock_guard<std::mutex> hold(g_stock_lock);
    if (!g_stock_on) return nullptr;
    if (g_stock_n == 0 || g_stock_bytes != desc->SizeInBytes) return nullptr;
    return std::exchange(g_stock[--g_stock_n], nullptr);
}

extern "C" bool vicious_d3d12ma_heap_keep(ID3D12Heap* heap, UINT64 bytes, D3D12_HEAP_FLAGS flags, D3D12_HEAP_TYPE type) {
    if (flags != STOCK_FLAGS || type != D3D12_HEAP_TYPE_DEFAULT) return false;
    if (g_stock_may && !g_stock_may(0)) return false;
    std::lock_guard<std::mutex> hold(g_stock_lock);
    if (!g_stock_on || g_stock_n >= g_stock_most || bytes != g_stock_bytes) return false;
    g_stock[g_stock_n++] = heap;
    return true;
}

// The heaps kept ready let go: their bytes (0: none was there).
extern "C" uint64_t vicious_d3d12ma_stock_drop(void) {
    ID3D12Heap* heaps[2] = {};
    UINT64 bytes = 0;
    {
        std::lock_guard<std::mutex> hold(g_stock_lock);
        std::swap(heaps, g_stock);
        bytes = g_stock_bytes * std::exchange(g_stock_n, 0u);
    }
    for (ID3D12Heap* heap : heaps)
        if (heap) heap->Release();
    return bytes;
}

// (How often hunter stood and waited for new cave, and how long: since last asked.)
static std::atomic<UINT64> g_stood{0}, g_stood_ticks{0};
extern "C" void vicious_d3d12ma_waited(uint64_t* times, uint64_t* us) {
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    *times = g_stood.exchange(0, std::memory_order_relaxed);
    *us = g_stood_ticks.exchange(0, std::memory_order_relaxed) * 1000000 / UINT64(f.QuadPart);
}

static bool stock_fill(ID3D12Device* device, bool low, bool all);
static bool stock_none();

struct Heaps {
    D3D12MA::Allocator* allocator;
    // [0] textures that are no targets, [1] targets, [2] textures placed on 4 KiB (no targets),
    // [3] medium textures (no targets, up to `medium` bytes, not on 4 KiB): heaps of their own, so
    // that their coming and going leaves no free room between large textures that no large one fits
    // in. They count as [0]'s (the pool a placed texture reports).
    // [4] textures that never move (no targets, any size): among the others each would keep a heap
    // cpp\gpu\mips\move.cpp empties. They count as [0]'s or [2]'s.
    D3D12MA::Pool* pools[5];
    UINT64 block;
    // The largest medium texture's bytes (0: none, they go to [0]).
    UINT64 medium;
    // The heaps of textures that are no targets are at the low residency priority.
    bool low;
};

static D3D12_HEAP_FLAGS holds(int target) {
    return target ? D3D12_HEAP_FLAG_ALLOW_ONLY_RT_DS_TEXTURES : D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES;
}

// The allocator and its pools of heaps of `block` bytes; `textures_low`: the
// heaps of the pools of textures that are no targets (all but [1]) get the low
// residency priority, so under memory pressure the system moves them out
// before the targets' heaps (else the system's default for every heap).
extern "C" HRESULT vicious_d3d12ma_create_ranked(ID3D12Device* device, IDXGIAdapter* adapter, UINT64 block,
                                                 BOOL textures_low, Heaps** heaps) {
    *heaps = nullptr;
    D3D12MA::ALLOCATOR_DESC desc = {};
    desc.pDevice = device;
    desc.pAdapter = adapter;
    // A heap is not zeroed at its making: a piece holds what the texture before it held anyway.
    desc.Flags = D3D12MA::ALLOCATOR_FLAG_DEFAULT_POOLS_NOT_ZEROED;
    Heaps made = {};
    made.block = block;
    made.medium = 2048ull << 10;
    made.low = textures_low != FALSE;
    HRESULT hr = D3D12MA::CreateAllocator(&desc, &made.allocator);
    for (int i = 0; SUCCEEDED(hr) && i < 5; ++i) {
        D3D12MA::POOL_DESC pool = {};
        pool.HeapProperties.Type = D3D12_HEAP_TYPE_DEFAULT;
        pool.HeapFlags = holds(i == 1) | D3D12MA_RECOMMENDED_HEAP_FLAGS;
        pool.BlockSize = block;
        if (textures_low && i != 1) pool.ResidencyPriority = D3D12_RESIDENCY_PRIORITY_LOW;
        hr = made.allocator->CreatePool(&pool, &made.pools[i]);
    }
    if (FAILED(hr)) {
        for (D3D12MA::Pool* pool : made.pools)
            if (pool) pool->Release();
        if (made.allocator) made.allocator->Release();
        return hr;
    }
    *heaps = new Heaps(made);
    return S_OK;
}

// The most a texture takes at the default alignment for the small alignment to be asked for it.
// The host allows 4 KiB for a texture whose most detailed level is 64 KiB at most, and such a
// texture with all its levels takes under 128 KiB; the device says whether one asked is allowed.
static const UINT64 SMALL_MOST = 128 << 10;

// What `desc` takes placed on 4 KiB, where that is allowed and is less than `whole` (what it takes
// at the default alignment): `desc` then names that alignment, as the placed texture's description
// must. Not for a target (the host allows those only the default) nor a texture of several samples.
// A host that cannot place on 4 KiB answers with the default alignment, with a size made larger so
// that it can align the texture itself (vkd3d-proton, where the driver wants more), or with no
// size: each leaves `desc` as it was.
static bool on_4k(ID3D12Device* device, D3D12_RESOURCE_DESC* desc, D3D12_RESOURCE_ALLOCATION_INFO* whole) {
    if (whole->SizeInBytes > SMALL_MOST || desc->Alignment != 0 || desc->SampleDesc.Count != 1 ||
        desc->Layout != D3D12_TEXTURE_LAYOUT_UNKNOWN || desc->Dimension == D3D12_RESOURCE_DIMENSION_BUFFER ||
        (desc->Flags & (D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)))
        return false;
    desc->Alignment = D3D12_SMALL_RESOURCE_PLACEMENT_ALIGNMENT;
    const D3D12_RESOURCE_ALLOCATION_INFO on = device->GetResourceAllocationInfo(0, 1, desc);
    if (on.SizeInBytes != UINT64_MAX && on.Alignment == D3D12_SMALL_RESOURCE_PLACEMENT_ALIGNMENT &&
        on.SizeInBytes < whole->SizeInBytes) {
        *whole = on;
        return true;
    }
    desc->Alignment = 0;
    return false;
}

// Whether textures are placed at the alignment the device needs for them (`vicious_d3d12ma_tight`).
static bool g_tight = false;

// The tier of D3D12_FEATURE_D3D12_TIGHT_ALIGNMENT and D3D12_RESOURCE_FLAG_USE_TIGHT_ALIGNMENT: newer
// than the Windows SDK's header.
static const D3D12_FEATURE FEATURE_TIGHT = D3D12_FEATURE(54);
static const D3D12_RESOURCE_FLAGS USE_TIGHT = D3D12_RESOURCE_FLAGS(0x400);

// Textures placed tightly from here on, where the device takes that: whether it does.
extern "C" int32_t vicious_d3d12ma_tight(ID3D12Device* device) {
    UINT tier = 0;
    g_tight = SUCCEEDED(device->CheckFeatureSupport(FEATURE_TIGHT, &tier, sizeof tier)) && tier >= 1;
    return g_tight ? 1 : 0;
}

// What `desc` takes placed tightly, where that is less than `whole`: `desc` then has the flag for it.
// (A texture's levels fill its last 64 KiB by a third on average, and a piece of 64 KiB is cut for all
// of it.) Not for a target nor a texture of several samples: those keep to the default.
static bool on_tight(ID3D12Device* device, D3D12_RESOURCE_DESC* desc, D3D12_RESOURCE_ALLOCATION_INFO* whole) {
    if (!g_tight || desc->Alignment != 0 || desc->SampleDesc.Count != 1 || desc->Layout != D3D12_TEXTURE_LAYOUT_UNKNOWN ||
        desc->Dimension == D3D12_RESOURCE_DIMENSION_BUFFER ||
        (desc->Flags & (D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)))
        return false;
    desc->Flags |= USE_TIGHT;
    const D3D12_RESOURCE_ALLOCATION_INFO on = device->GetResourceAllocationInfo(0, 1, desc);
    if (on.SizeInBytes != UINT64_MAX && on.Alignment != 0 && on.SizeInBytes < whole->SizeInBytes) {
        *whole = on;
        return true;
    }
    desc->Flags &= ~USE_TIGHT;
    return false;
}

// A texture of `desc` in `state`, placed in a piece of `info`'s size and alignment (what the device
// answered for `desc`) of a heap, of the pool of the textures on 4 KiB with `on_small`; `how` as
// `vicious_d3d12ma_texture`'s, without the 4.
static HRESULT place(Heaps* heaps, ID3D12Device* device, const D3D12_RESOURCE_DESC* desc,
                     const D3D12_RESOURCE_ALLOCATION_INFO* info, bool on_small, D3D12_RESOURCE_STATES state, BOOL grow,
                     ID3D12Resource** texture, UINT32* how) {
    *texture = nullptr;
    *how = 0;
    const int target = (desc->Flags & (D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)) != 0;
    D3D12MA::Allocation* piece = nullptr;
    int pool = 3;
    int of = 0;
    HRESULT hr;
    if (info->SizeInBytes > heaps->block) {
        if (t_fits_only) return E_OUTOFMEMORY;
        D3D12MA::ALLOCATION_DESC own = {};
        own.HeapType = D3D12_HEAP_TYPE_DEFAULT;
        own.ExtraHeapFlags = holds(target);
        own.Flags = D3D12MA::ALLOCATION_FLAG_COMMITTED;
        hr = heaps->allocator->AllocateMemory(&own, info, &piece);
        *how = 2;
    } else {
        D3D12MA::ALLOCATION_DESC in = {};
        pool = on_small ? 2 : target;
        const bool medium = pool == 0 && !on_small && heaps->medium && info->SizeInBytes <= heaps->medium;
        of = t_stays && !target ? 4 : medium ? 3 : pool;
        in.CustomPool = heaps->pools[of];
        // (The smallest free piece that holds it: the large ones stay whole for the large textures.)
        const D3D12MA::ALLOCATION_FLAGS fit = D3D12MA::ALLOCATION_FLAG_STRATEGY_MIN_MEMORY;
        const auto fits = [&] {
            in.Flags = fit | D3D12MA::ALLOCATION_FLAG_NEVER_ALLOCATE;
            return heaps->allocator->AllocateMemory(&in, info, &piece);
        };
        hr = fits();
        if (FAILED(hr) && !t_moving && !t_fits_only) {
            struct Stood {
                LARGE_INTEGER from;
                Stood() { QueryPerformanceCounter(&from); }
                ~Stood() {
                    LARGE_INTEGER to;
                    QueryPerformanceCounter(&to);
                    g_stood.fetch_add(1, std::memory_order_relaxed);
                    g_stood_ticks.fetch_add(UINT64(to.QuadPart - from.QuadPart), std::memory_order_relaxed);
                }
            } const stood;
            std::unique_lock<std::mutex> one(g_filling, std::defer_lock);
            // (Carcass hangs there: take it. Do not wait for man who brings second one.)
            if (!target && stock_none()) {
                one.lock();
                // (The thread before this one may have made the heap both wanted.)
                hr = fits();
                if (FAILED(hr)) stock_fill(device, heaps->low, false);
            }
            if (FAILED(hr)) {
                if (!grow) *how = 1;
                in.Flags = fit;
                hr = heaps->allocator->AllocateMemory(&in, info, &piece);
            }
        }
    }
    if (FAILED(hr)) return hr;
    if (t_layout < 0) {
        hr = device->CreatePlacedResource(piece->GetHeap(), piece->GetOffset(), desc, state, nullptr, IID_PPV_ARGS(texture));
    } else {
        ID3D12Device10* device10 = nullptr;
        hr = device->QueryInterface(IID_PPV_ARGS(&device10));
        if (SUCCEEDED(hr)) {
            const D3D12_RESOURCE_DESC1 in_layout = {desc->Dimension, desc->Alignment, desc->Width, desc->Height,
                                                    desc->DepthOrArraySize, desc->MipLevels, desc->Format,
                                                    desc->SampleDesc, desc->Layout, desc->Flags, {}};
            hr = device10->CreatePlacedResource2(piece->GetHeap(), piece->GetOffset(), &in_layout,
                                                 D3D12_BARRIER_LAYOUT(t_layout), nullptr, 0, nullptr,
                                                 IID_PPV_ARGS(texture));
            device10->Release();
        }
    }
    // The holder takes the piece's reference.
    Held* held = new Held(piece, pool, of);
    if (SUCCEEDED(hr)) hr = (*texture)->SetPrivateDataInterface(PIECE, held);
    // The texture holds the piece now; where it does not, this gives the piece back.
    held->Release();
    if (FAILED(hr) && *texture) {
        (*texture)->Release();
        *texture = nullptr;
    }
    return hr;
}

// A texture of `asked` in `state`, placed in a piece of a heap; `bytes` is the piece's size. With
// `grow` its pool may make a heap for it; without, it is placed in the heaps there are, and only
// where none has room is a heap made all the same (`how` 1: the texture is needed). A texture
// larger than a heap gets a heap of its own (`how` 2). `how` has 4 added for a texture placed
// tightly or on 4 KiB, and `saved` is what that took less than the default alignment would have. A
// texture the device said it places so and then does not is placed at the default alignment (by a
// thread that takes only what fits, not at all).
extern "C" HRESULT vicious_d3d12ma_texture(Heaps* heaps, ID3D12Device* device, const D3D12_RESOURCE_DESC* asked,
                                           D3D12_RESOURCE_STATES state, BOOL grow, ID3D12Resource** texture,
                                           UINT64* bytes, UINT32* how, UINT64* saved) {
    *texture = nullptr;
    *how = 0;
    *saved = 0;
    D3D12_RESOURCE_DESC desc = *asked;
    const D3D12_RESOURCE_ALLOCATION_INFO whole = device->GetResourceAllocationInfo(0, 1, &desc);
    if (whole.SizeInBytes == UINT64_MAX) return E_INVALIDARG;
    D3D12_RESOURCE_ALLOCATION_INFO info = whole;
    const bool tight = on_tight(device, &desc, &info);
    if (tight || on_4k(device, &desc, &info)) {
        *bytes = info.SizeInBytes;
        // (The small ones have a pool of their own either way.)
        if (SUCCEEDED(place(heaps, device, &desc, &info, info.SizeInBytes <= SMALL_MOST, state, grow, texture, how))) {
            *how += 4;
            *saved = whole.SizeInBytes - info.SizeInBytes;
            return S_OK;
        }
        if (t_fits_only) return E_OUTOFMEMORY;
        desc.Alignment = 0;
        desc.Flags &= ~USE_TIGHT;
    }
    *bytes = whole.SizeInBytes;
    return place(heaps, device, &desc, &whole, false, state, grow, texture, how);
}

// The bytes of the allocator's heaps of the card's own memory (the heaps kept ready among them), and
// those of them in pieces taken (the allocator's own counts; no pass over its heaps, and the system
// is not asked: `GetBudget` does that on the caller's thread after every 30 pieces taken or given).
extern "C" void vicious_d3d12ma_bytes(Heaps* heaps, UINT64* all, UINT64* taken) {
    D3D12MA::Statistics own = {};
    heaps->allocator->GetLocalStatistics(&own);
    *all = own.BlockBytes;
    *taken = own.AllocationBytes;
    std::lock_guard<std::mutex> hold(g_stock_lock);
    *all += g_stock_bytes * g_stock_n;
}

// A heap kept ready from here on; `may`: whether the card has room for the bytes asked.
extern "C" void vicious_d3d12ma_stock_on(Heaps* heaps, int32_t (*may)(uint64_t)) {
    std::lock_guard<std::mutex> hold(g_stock_lock);
    g_stock_bytes = heaps->block;
    g_stock_most = heaps->block * 2 <= STOCK_KEEPS ? 2 : 1;
    g_stock_may = may;
    g_stock_on = true;
}

// Whether the stock is on and not full.
extern "C" int32_t vicious_d3d12ma_stock_wants(void) {
    std::lock_guard<std::mutex> hold(g_stock_lock);
    return g_stock_on && g_stock_n < g_stock_most ? 1 : 0;
}

static bool stock_none() {
    std::lock_guard<std::mutex> hold(g_stock_lock);
    return g_stock_n == 0;
}

// Puts a heap into the stock where it is on and empty (`all`: or not full), with neither the stock's lock nor a pool's held while
// the device makes the heap; `low`: at the low residency priority. Whether one was made (a heap a
// pool let go meanwhile stays, this one goes). Under `g_filling`.
static bool stock_fill(ID3D12Device* device, bool low, bool all) {
    if (!vicious_d3d12ma_stock_wants() || (!all && !stock_none())) return false;
    D3D12_HEAP_DESC desc = {};
    desc.SizeInBytes = g_stock_bytes;
    desc.Properties.Type = D3D12_HEAP_TYPE_DEFAULT;
    // (the allocator's alignment for a heap that may hold any texture)
    desc.Alignment = D3D12_DEFAULT_MSAA_RESOURCE_PLACEMENT_ALIGNMENT;
    desc.Flags = STOCK_FLAGS;
    ID3D12Heap* heap = nullptr;
    if (FAILED(device->CreateHeap(&desc, IID_PPV_ARGS(&heap))) || !heap) return false;
    ID3D12Device1* device1 = nullptr;
    if (low && SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&device1))) && device1) {
        ID3D12Pageable* pageable = heap;
        const D3D12_RESIDENCY_PRIORITY priority = D3D12_RESIDENCY_PRIORITY_LOW;
        device1->SetResidencyPriority(1, &pageable, &priority);
        device1->Release();
    }
    {
        std::lock_guard<std::mutex> hold(g_stock_lock);
        if (g_stock_on && g_stock_n < g_stock_most) {
            g_stock[g_stock_n++] = heap;
            heap = nullptr;
        }
    }
    if (heap) heap->Release();
    return true;
}

// A heap made ahead, where the stock is not full.
extern "C" int32_t vicious_d3d12ma_stock_make(ID3D12Device* device, BOOL low) {
    std::lock_guard<std::mutex> one(g_filling);
    return stock_fill(device, low != FALSE, true) ? 1 : 0;
}

// The pools' heaps: their count and bytes (a pass over them, for a line said now and then). What
// `vicious_d3d12ma_bytes` counts beyond these bytes is in heaps of one texture.
extern "C" void vicious_d3d12ma_blocks(Heaps* heaps, UINT64* count, UINT64* bytes) {
    *count = 0;
    *bytes = 0;
    for (D3D12MA::Pool* pool : heaps->pools) {
        D3D12MA::Statistics s = {};
        pool->GetStatistics(&s);
        *count += s.BlockCount;
        *bytes += s.BlockBytes;
    }
}

// Medium textures (no targets, up to `bytes`, not placed on 4 KiB) in a pool of their own; 0: with the
// other textures.
extern "C" void vicious_d3d12ma_medium(Heaps* heaps, UINT64 bytes) { heaps->medium = bytes; }

// The heap a texture placed here is in, its piece's bytes and its pool (0..2; 3: a heap of its own);
// -1 for a texture not placed here.
extern "C" int vicious_d3d12ma_heap_of(ID3D12Resource* texture, ID3D12Heap** heap, UINT64* bytes) {
    *heap = nullptr;
    *bytes = 0;
    IUnknown* known = nullptr;
    UINT size = sizeof(known);
    if (!texture || FAILED(texture->GetPrivateData(PIECE, &size, &known)) || !known) return -1;
    // Only a `Held` is set under PIECE (`place`).
    Held* held = static_cast<Held*>(known);
    *heap = held->heap;
    *bytes = held->bytes;
    const int pool = held->pool;
    known->Release();
    return pool;
}

// The heaps of the pools of textures that move ([0], [2], [3]) with the fewest bytes taken
// (none with none): up to `n`, fewest first, with each one's pool; the count written.
extern "C" UINT32 vicious_d3d12ma_emptiest(ID3D12Heap** heap, UINT64* taken, UINT32* pool, UINT32 n) {
    std::vector<std::tuple<UINT64, ID3D12Heap*, UINT32>> all;
    {
        std::lock_guard<std::mutex> hold(g_taken_lock);
        all.reserve(g_taken->size());
        for (const auto& [h, t] : *g_taken)
            if (t.of != 1 && t.of != 4 && t.bytes > 0) all.emplace_back(t.bytes, h, UINT32(t.of));
    }
    const size_t k = std::min<size_t>(n, all.size());
    std::partial_sort(all.begin(), all.begin() + k, all.end());
    for (size_t i = 0; i < k; ++i) {
        std::tie(taken[i], heap[i], pool[i]) = all[i];
    }
    return UINT32(k);
}

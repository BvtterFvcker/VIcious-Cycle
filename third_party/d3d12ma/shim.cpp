// The layer's use of D3D12 Memory Allocator (D3D12MemAlloc.h, D3D12MemAlloc.cpp: AMD's, v3.3.0, as
// released; LICENSE.txt, NOTICES.txt), as C functions for `vicious_gpu::texheap`.
//
// A texture is placed in a piece of a heap of one of three pools of the allocator's: by what the heap
// may hold (textures that are targets, and those that are not: as the lowest heap tier wants them),
// and the textures placed on 4 KiB apart from the others (below).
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
#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>

// {5C2E8E1B-93F4-4B0C-A6D1-3E7F0B2A9C44}
static const GUID PIECE = { 0x5c2e8e1b, 0x93f4, 0x4b0c, { 0xa6, 0xd1, 0x3e, 0x7f, 0x0b, 0x2a, 0x9c, 0x44 } };

// The bytes taken in each heap of the pools, by heap, with its pool: kept as pieces are placed and
// given back, for the move of textures out of the emptiest heaps (cpp\gpu\mips). Never freed: a
// texture may be destroyed while the process ends.
struct Taken {
    UINT64 bytes;
    int pool;
};
static std::mutex g_taken_lock;
static std::unordered_map<ID3D12Heap*, Taken>* g_taken = new std::unordered_map<ID3D12Heap*, Taken>();

// A texture's piece as its private data: holds the piece, and counts its bytes in its heap's while
// it lives. `pool`: 0..2 for the pools' heaps, 3 for a heap of its own.
struct Held final : IUnknown {
    Held(D3D12MA::Allocation* p, int in) : piece(p), heap(p->GetHeap()), bytes(p->GetSize()), pool(in) {
        if (pool > 2 || !heap) return;
        std::lock_guard<std::mutex> hold(g_taken_lock);
        Taken& t = (*g_taken)[heap];
        t.bytes += bytes;
        t.pool = pool;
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

// ---- a heap kept ready ----
//
// While the program is over the system's figure for the card, the allocator lets every heap go as it
// empties and makes another for the next texture that finds no room: 30 to 60 ms each then (the
// system moves other memory out first), under the pool's lock, on whichever thread places the
// texture. So one heap of the pools of textures that are no targets is kept ready outside them: made
// ahead by the caller's worker (`vicious_d3d12ma_stock_make`), taken where a pool makes a heap, and
// filled again by a heap a pool lets go.
static const D3D12_HEAP_FLAGS STOCK_FLAGS = D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES | D3D12MA_RECOMMENDED_HEAP_FLAGS;
static std::mutex g_stock_lock;
static ID3D12Heap* g_stock = nullptr;
static UINT64 g_stock_bytes = 0;
static bool g_stock_on = false;
// Whether the card has room for a heap kept (the caller's word); null: yes.
static int32_t (*g_stock_may)(uint64_t) = nullptr;
// Heaps taken from the stock, given to it, and made by a pool with the stock empty.
static LONG64 g_stock_taken = 0, g_stock_given = 0, g_stock_missed = 0;

extern "C" ID3D12Heap* vicious_d3d12ma_heap_ready(const D3D12_HEAP_DESC* desc) {
    if (desc->Flags != STOCK_FLAGS || desc->Properties.Type != D3D12_HEAP_TYPE_DEFAULT) return nullptr;
    std::lock_guard<std::mutex> hold(g_stock_lock);
    if (!g_stock_on) return nullptr;
    if (!g_stock || g_stock_bytes != desc->SizeInBytes) {
        InterlockedIncrement64(&g_stock_missed);
        return nullptr;
    }
    ID3D12Heap* heap = g_stock;
    g_stock = nullptr;
    InterlockedIncrement64(&g_stock_taken);
    return heap;
}

extern "C" bool vicious_d3d12ma_heap_keep(ID3D12Heap* heap, UINT64 bytes, D3D12_HEAP_FLAGS flags, D3D12_HEAP_TYPE type) {
    if (flags != STOCK_FLAGS || type != D3D12_HEAP_TYPE_DEFAULT) return false;
    if (g_stock_may && !g_stock_may(0)) return false;
    std::lock_guard<std::mutex> hold(g_stock_lock);
    if (!g_stock_on || g_stock || bytes != g_stock_bytes) return false;
    g_stock = heap;
    InterlockedIncrement64(&g_stock_given);
    return true;
}

struct Heaps {
    D3D12MA::Allocator* allocator;
    // [0] textures that are no targets, [1] targets, [2] textures placed on 4 KiB (no targets),
    // [3] medium textures (no targets, up to `medium` bytes, not on 4 KiB): heaps of their own, so
    // that their coming and going leaves no free room between large textures that no large one fits
    // in. They count as [0]'s (the pool a placed texture reports).
    D3D12MA::Pool* pools[4];
    UINT64 block;
    // The largest medium texture's bytes (0: none, they go to [0]).
    UINT64 medium;
    // Small textures in [2] (the default), or with the others in [0].
    BOOL apart;
};

static D3D12_HEAP_FLAGS holds(int target) {
    return target ? D3D12_HEAP_FLAG_ALLOW_ONLY_RT_DS_TEXTURES : D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES;
}

// The allocator and its pools of heaps of `block` bytes; `textures_low`: the
// heaps of the pools of textures that are no targets ([0], [2]) get the low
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
    made.apart = TRUE;
    made.medium = 2048ull << 10;
    HRESULT hr = D3D12MA::CreateAllocator(&desc, &made.allocator);
    for (int i = 0; SUCCEEDED(hr) && i < 4; ++i) {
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

// The allocator with every pool at the system's default priority.
extern "C" HRESULT vicious_d3d12ma_create(ID3D12Device* device, IDXGIAdapter* adapter, UINT64 block, Heaps** heaps) {
    return vicious_d3d12ma_create_ranked(device, adapter, block, FALSE, heaps);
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

// A texture of `desc` in `state`, placed in a piece of `info`'s size and alignment (what the device
// answered for `desc`) of a heap, of the pool of the textures on 4 KiB with `on_small`; `how` as
// `vicious_d3d12ma_texture`'s, without the 4.
// `VICIOUS_TEX_MAKE` (`vicious_d3d12ma_texture_timed`): nanoseconds of the parts of a texture's making, added
// up over its tries: [0] the device's size answers, [1] the piece's allocation (a heap made in it
// among them), [2] the placed resource's creation; [3] the allocations that made a heap (the
// allocator's heap bytes grew across the call; another thread's at the same moment counts too),
// [4] their nanoseconds. Null: not timed (today's path).
static UINT64 now_ns() {
    static LARGE_INTEGER hz = {};
    if (hz.QuadPart == 0) QueryPerformanceFrequency(&hz);
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return (UINT64)((double)t.QuadPart * 1e9 / (double)hz.QuadPart);
}

static UINT64 heap_bytes(Heaps* heaps) {
    D3D12MA::Budget own = {};
    heaps->allocator->GetBudget(&own, nullptr);
    return own.Stats.BlockBytes;
}

static HRESULT place(Heaps* heaps, ID3D12Device* device, const D3D12_RESOURCE_DESC* desc,
                     const D3D12_RESOURCE_ALLOCATION_INFO* info, bool on_small, D3D12_RESOURCE_STATES state, BOOL grow,
                     ID3D12Resource** texture, UINT32* how, UINT64* timed = nullptr) {
    *texture = nullptr;
    *how = 0;
    const int target = (desc->Flags & (D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)) != 0;
    D3D12MA::Allocation* piece = nullptr;
    int pool = 3;
    HRESULT hr;
    const UINT64 blocks_before = timed ? heap_bytes(heaps) : 0;
    const UINT64 alloc_from = timed ? now_ns() : 0;
    if (info->SizeInBytes > heaps->block) {
        D3D12MA::ALLOCATION_DESC own = {};
        own.HeapType = D3D12_HEAP_TYPE_DEFAULT;
        own.ExtraHeapFlags = holds(target);
        own.Flags = D3D12MA::ALLOCATION_FLAG_COMMITTED;
        hr = heaps->allocator->AllocateMemory(&own, info, &piece);
        *how = 2;
    } else {
        D3D12MA::ALLOCATION_DESC in = {};
        pool = on_small ? (heaps->apart ? 2 : 0) : target;
        const bool medium = pool == 0 && !on_small && heaps->medium && info->SizeInBytes <= heaps->medium;
        in.CustomPool = heaps->pools[medium ? 3 : pool];
        in.Flags = grow ? D3D12MA::ALLOCATION_FLAG_NONE : D3D12MA::ALLOCATION_FLAG_NEVER_ALLOCATE;
        hr = heaps->allocator->AllocateMemory(&in, info, &piece);
        if (FAILED(hr) && !grow) {
            in.Flags = D3D12MA::ALLOCATION_FLAG_NONE;
            hr = heaps->allocator->AllocateMemory(&in, info, &piece);
            *how = 1;
        }
    }
    UINT64 create_from = 0;
    if (timed) {
        create_from = now_ns();
        timed[1] += create_from - alloc_from;
        if (heap_bytes(heaps) > blocks_before) {
            timed[3] += 1;
            timed[4] += create_from - alloc_from;
        }
    }
    if (FAILED(hr)) return hr;
    hr = device->CreatePlacedResource(piece->GetHeap(), piece->GetOffset(), desc, state, nullptr, IID_PPV_ARGS(texture));
    // The holder takes the piece's reference.
    Held* held = new Held(piece, pool);
    if (SUCCEEDED(hr)) hr = (*texture)->SetPrivateDataInterface(PIECE, held);
    if (timed) timed[2] += now_ns() - create_from;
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
// larger than a heap gets a heap of its own (`how` 2). `how` has 4 added for a texture placed on
// 4 KiB, and `saved` is what that took less than the default alignment would have. A texture the
// device said it places on 4 KiB and then does not is placed at the default alignment.
static HRESULT texture_of(Heaps* heaps, ID3D12Device* device, const D3D12_RESOURCE_DESC* asked,
                          D3D12_RESOURCE_STATES state, BOOL grow, ID3D12Resource** texture, UINT64* bytes, UINT32* how,
                          UINT64* saved, UINT64* timed) {
    *texture = nullptr;
    *how = 0;
    *saved = 0;
    D3D12_RESOURCE_DESC desc = *asked;
    UINT64 info_from = timed ? now_ns() : 0;
    const D3D12_RESOURCE_ALLOCATION_INFO whole = device->GetResourceAllocationInfo(0, 1, &desc);
    if (whole.SizeInBytes == UINT64_MAX) return E_INVALIDARG;
    D3D12_RESOURCE_ALLOCATION_INFO info = whole;
    const bool on_small = on_4k(device, &desc, &info);
    if (timed) timed[0] += now_ns() - info_from;
    if (on_small) {
        *bytes = info.SizeInBytes;
        if (SUCCEEDED(place(heaps, device, &desc, &info, true, state, grow, texture, how, timed))) {
            *how += 4;
            *saved = whole.SizeInBytes - info.SizeInBytes;
            return S_OK;
        }
        desc.Alignment = 0;
    }
    *bytes = whole.SizeInBytes;
    return place(heaps, device, &desc, &whole, false, state, grow, texture, how, timed);
}

extern "C" HRESULT vicious_d3d12ma_texture(Heaps* heaps, ID3D12Device* device, const D3D12_RESOURCE_DESC* asked,
                                           D3D12_RESOURCE_STATES state, BOOL grow, ID3D12Resource** texture,
                                           UINT64* bytes, UINT32* how, UINT64* saved) {
    return texture_of(heaps, device, asked, state, grow, texture, bytes, how, saved, nullptr);
}

// As `vicious_d3d12ma_texture`, with `timed` (5 values, zeroed by the caller) as `place` describes.
extern "C" HRESULT vicious_d3d12ma_texture_timed(Heaps* heaps, ID3D12Device* device, const D3D12_RESOURCE_DESC* asked,
                                                 D3D12_RESOURCE_STATES state, BOOL grow, ID3D12Resource** texture,
                                                 UINT64* bytes, UINT32* how, UINT64* saved, UINT64* timed) {
    return texture_of(heaps, device, asked, state, grow, texture, bytes, how, saved, timed);
}

// The bytes of the allocator's heaps of the card's own memory (the heap kept ready among them), and
// those of them in pieces taken (the allocator's own counts; no pass over its heaps).
extern "C" void vicious_d3d12ma_bytes(Heaps* heaps, UINT64* all, UINT64* taken) {
    D3D12MA::Budget own = {};
    heaps->allocator->GetBudget(&own, nullptr);
    *all = own.Stats.BlockBytes;
    *taken = own.Stats.AllocationBytes;
    std::lock_guard<std::mutex> hold(g_stock_lock);
    if (g_stock) *all += g_stock_bytes;
}

// A heap kept ready from here on; `may`: whether the card has room for the bytes asked.
extern "C" void vicious_d3d12ma_stock_on(Heaps* heaps, int32_t (*may)(uint64_t)) {
    std::lock_guard<std::mutex> hold(g_stock_lock);
    g_stock_bytes = heaps->block;
    g_stock_may = may;
    g_stock_on = true;
}

// Whether the stock is on and empty.
extern "C" int32_t vicious_d3d12ma_stock_empty(void) {
    std::lock_guard<std::mutex> hold(g_stock_lock);
    return g_stock_on && !g_stock ? 1 : 0;
}

// Makes the heap kept ready, with no lock held while the device makes it; `low`: at the low
// residency priority. Whether one was made (a heap a pool let go meanwhile stays, this one goes).
extern "C" int32_t vicious_d3d12ma_stock_make(ID3D12Device* device, BOOL low) {
    if (!vicious_d3d12ma_stock_empty()) return 0;
    D3D12_HEAP_DESC desc = {};
    desc.SizeInBytes = g_stock_bytes;
    desc.Properties.Type = D3D12_HEAP_TYPE_DEFAULT;
    // (the allocator's alignment for a heap that may hold any texture)
    desc.Alignment = D3D12_DEFAULT_MSAA_RESOURCE_PLACEMENT_ALIGNMENT;
    desc.Flags = STOCK_FLAGS;
    ID3D12Heap* heap = nullptr;
    if (FAILED(device->CreateHeap(&desc, IID_PPV_ARGS(&heap))) || !heap) return 0;
    ID3D12Device1* device1 = nullptr;
    if (low && SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&device1))) && device1) {
        ID3D12Pageable* pageable = heap;
        const D3D12_RESIDENCY_PRIORITY priority = D3D12_RESIDENCY_PRIORITY_LOW;
        device1->SetResidencyPriority(1, &pageable, &priority);
        device1->Release();
    }
    {
        std::lock_guard<std::mutex> hold(g_stock_lock);
        if (g_stock_on && !g_stock) {
            g_stock = heap;
            heap = nullptr;
        }
    }
    if (heap) heap->Release();
    return 1;
}

// Since the start: heaps taken from the stock, given back to it by a pool, and made by a pool with
// the stock empty.
extern "C" void vicious_d3d12ma_stock_counts(uint64_t out[3]) {
    out[0] = uint64_t(InterlockedOr64(&g_stock_taken, 0));
    out[1] = uint64_t(InterlockedOr64(&g_stock_given, 0));
    out[2] = uint64_t(InterlockedOr64(&g_stock_missed, 0));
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

// Small textures (placed on 4 KiB) in a pool of their own (TRUE, the default) or with the other textures.
extern "C" void vicious_d3d12ma_small_apart(Heaps* heaps, BOOL apart) { heaps->apart = apart; }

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

// The heaps of the pools of textures that are no targets ([0], [2]) with the fewest bytes taken
// (none with none): up to `n`, fewest first; the count written.
extern "C" UINT32 vicious_d3d12ma_emptiest(ID3D12Heap** heap, UINT64* taken, UINT32 n) {
    std::vector<std::pair<UINT64, ID3D12Heap*>> all;
    {
        std::lock_guard<std::mutex> hold(g_taken_lock);
        all.reserve(g_taken->size());
        for (const auto& [h, t] : *g_taken)
            if (t.pool != 1 && t.bytes > 0) all.emplace_back(t.bytes, h);
    }
    const size_t k = std::min<size_t>(n, all.size());
    std::partial_sort(all.begin(), all.begin() + k, all.end());
    for (size_t i = 0; i < k; ++i) {
        heap[i] = all[i].second;
        taken[i] = all[i].first;
    }
    return UINT32(k);
}

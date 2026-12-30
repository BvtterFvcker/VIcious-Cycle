// Hydrogen phase 8.4b: which host lists did work on the card.
//
// A title list the title closes with nothing in it still went to the queue
// as a host list (100 to 200 a frame in a run, each one more list for the
// host to turn into a command buffer and submit). A list with no work is
// not sent: the submission asks
// HostList::holds_no_work, which takes this module's answer and the
// list's own (no deferred step, no texture named).
//
// "Work" is seen where it is recorded, at the host list's method table
// (one table for every host list): each method that does something on the
// card -- draws, dispatches, indirect executions, copies, resolves, clears,
// discards, barriers, queries and their resolves, immediate writes, the
// ray-tracing builds, copies and post-build writes, render passes, meta
// commands, bundles, atomic copies -- marks the list it was called on,
// whoever called it (the layer, the title's calls through it, DLSS,
// anything else). State calls (pipelines, root arguments, targets,
// viewports, markers) do not: a list's state does not outlive it. The
// host's runtime may keep the list's newer interfaces (List1-7) on another
// object with its own table: both tables mark, each list has a slot for
// both pointers, and work recorded through either counts. A list whose
// tables are others, an interface that is neither pointer, or a table that
// cannot be written: never dropped.
//
// The lists are kept in a fixed table by their address (no lock on the
// method path): a list the table has no room for is never dropped.
// QuietWork (host.h) leaves out the layer's own card-time stamps, whose
// marks the submission forgets for a list it does not send.
#define CINTERFACE
#define COBJMACROS
#include <windows.h>
#include <d3d12.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <format>
#include <string>

#include "gpu/common.h"

namespace {

using vicious::gpu::Level;
using vicious::gpu::logf;

constexpr std::string_view TARGET = "vicious_gpu::commandlists";

using Table = ID3D12GraphicsCommandList7Vtbl;
using List = ID3D12GraphicsCommandList7;

const GUID LIST7 = {0xdd171223, 0x8b61, 0x4769, {0x90, 0xe3, 0x16, 0x0c, 0xcd, 0xe4, 0xe2, 0xe7}};

// The tables watched: the list's own (0) and its newest interface's (1),
// when that is another object; each with the host's own methods.
Table ORIGINAL[2]{};
std::atomic<uintptr_t> TABLES[2]{};
std::atomic<bool> INSTALLED{false};
// Lists are never dropped (no table could be watched).
std::atomic<bool> OFF{false};

// The lists: an address and whether work was recorded since the list was
// last cleared. Empty slots hold 0, slots of lists gone hold GONE (a later
// list takes them; a search goes past them).
constexpr size_t SLOTS = 8192;
constexpr uintptr_t GONE = 1;
struct Slot {
    std::atomic<uintptr_t> key{0};
    std::atomic<uint32_t> work{0};
};
Slot TABLE_OF[SLOTS];

size_t home(uintptr_t key) { return size_t((uint64_t(key >> 4) * 0x9E3779B97F4A7C15ull) >> 51) & (SLOTS - 1); }

inline void seen(const void* self, [[maybe_unused]] uint32_t what = 1) {
    const uintptr_t key = reinterpret_cast<uintptr_t>(self);
    for (size_t i = home(key), n = 0; n < SLOTS; i = (i + 1) & (SLOTS - 1), ++n) {
        const uintptr_t k = TABLE_OF[i].key.load(std::memory_order_acquire);
        if (k == key) {
#ifdef VICIOUS_DIAGNOSTICS
            TABLE_OF[i].work.fetch_or(what, std::memory_order_relaxed);
#else
            TABLE_OF[i].work.store(1, std::memory_order_relaxed);
#endif
            return;
        }
        if (k == 0) return;
    }
}

// ---- the methods that do work: mark, then the host's own ----

template <int T>
void STDMETHODCALLTYPE clear_depth(List* self, D3D12_CPU_DESCRIPTOR_HANDLE view, D3D12_CLEAR_FLAGS flags, FLOAT depth,
                                   UINT8 stencil, UINT rects, const D3D12_RECT* rect) {
    seen(self);
    ORIGINAL[T].ClearDepthStencilView(self, view, flags, depth, stencil, rects, rect);
}
template <int T>
void STDMETHODCALLTYPE clear_colour(List* self, D3D12_CPU_DESCRIPTOR_HANDLE view, const FLOAT colour[4], UINT rects,
                                    const D3D12_RECT* rect) {
    seen(self);
    ORIGINAL[T].ClearRenderTargetView(self, view, colour, rects, rect);
}
template <int T>
void STDMETHODCALLTYPE clear_uint(List* self, D3D12_GPU_DESCRIPTOR_HANDLE table, D3D12_CPU_DESCRIPTOR_HANDLE view,
                                  ID3D12Resource* resource, const UINT values[4], UINT rects, const D3D12_RECT* rect) {
    seen(self);
    ORIGINAL[T].ClearUnorderedAccessViewUint(self, table, view, resource, values, rects, rect);
}
template <int T>
void STDMETHODCALLTYPE clear_float(List* self, D3D12_GPU_DESCRIPTOR_HANDLE table, D3D12_CPU_DESCRIPTOR_HANDLE view,
                                   ID3D12Resource* resource, const FLOAT values[4], UINT rects, const D3D12_RECT* rect) {
    seen(self);
    ORIGINAL[T].ClearUnorderedAccessViewFloat(self, table, view, resource, values, rects, rect);
}
template <int T>
void STDMETHODCALLTYPE draw_instanced(List* self, UINT a, UINT b, UINT c, UINT d) {
    seen(self);
    ORIGINAL[T].DrawInstanced(self, a, b, c, d);
}
template <int T>
void STDMETHODCALLTYPE draw_indexed(List* self, UINT a, UINT b, UINT c, INT d, UINT e) {
    seen(self);
    ORIGINAL[T].DrawIndexedInstanced(self, a, b, c, d, e);
}
template <int T>
void STDMETHODCALLTYPE dispatch(List* self, UINT a, UINT b, UINT c) {
    seen(self);
    ORIGINAL[T].Dispatch(self, a, b, c);
}
template <int T>
void STDMETHODCALLTYPE dispatch_mesh(List* self, UINT a, UINT b, UINT c) {
    seen(self);
    ORIGINAL[T].DispatchMesh(self, a, b, c);
}
template <int T>
void STDMETHODCALLTYPE dispatch_rays(List* self, const D3D12_DISPATCH_RAYS_DESC* desc) {
    seen(self);
    ORIGINAL[T].DispatchRays(self, desc);
}
template <int T>
void STDMETHODCALLTYPE execute_indirect(List* self, ID3D12CommandSignature* signature, UINT count,
                                        ID3D12Resource* arguments, UINT64 at, ID3D12Resource* counts, UINT64 counts_at) {
    seen(self);
    ORIGINAL[T].ExecuteIndirect(self, signature, count, arguments, at, counts, counts_at);
}
template <int T>
void STDMETHODCALLTYPE execute_bundle(List* self, ID3D12GraphicsCommandList* bundle) {
    seen(self);
    ORIGINAL[T].ExecuteBundle(self, bundle);
}
template <int T>
void STDMETHODCALLTYPE copy_buffer(List* self, ID3D12Resource* to, UINT64 to_at, ID3D12Resource* from, UINT64 from_at,
                                   UINT64 bytes) {
    seen(self);
    ORIGINAL[T].CopyBufferRegion(self, to, to_at, from, from_at, bytes);
}
template <int T>
void STDMETHODCALLTYPE copy_texture(List* self, const D3D12_TEXTURE_COPY_LOCATION* to, UINT x, UINT y, UINT z,
                                    const D3D12_TEXTURE_COPY_LOCATION* from, const D3D12_BOX* part) {
    seen(self);
    ORIGINAL[T].CopyTextureRegion(self, to, x, y, z, from, part);
}
template <int T>
void STDMETHODCALLTYPE copy_resource(List* self, ID3D12Resource* to, ID3D12Resource* from) {
    seen(self);
    ORIGINAL[T].CopyResource(self, to, from);
}
template <int T>
void STDMETHODCALLTYPE copy_tiles(List* self, ID3D12Resource* tiled, const D3D12_TILED_RESOURCE_COORDINATE* start,
                                  const D3D12_TILE_REGION_SIZE* size, ID3D12Resource* buffer, UINT64 at,
                                  D3D12_TILE_COPY_FLAGS flags) {
    seen(self);
    ORIGINAL[T].CopyTiles(self, tiled, start, size, buffer, at, flags);
}
template <int T>
void STDMETHODCALLTYPE resolve(List* self, ID3D12Resource* to, UINT to_part, ID3D12Resource* from, UINT from_part,
                               DXGI_FORMAT format) {
    seen(self);
    ORIGINAL[T].ResolveSubresource(self, to, to_part, from, from_part, format);
}
template <int T>
void STDMETHODCALLTYPE resolve_region(List* self, ID3D12Resource* to, UINT to_part, UINT x, UINT y,
                                      ID3D12Resource* from, UINT from_part, D3D12_RECT* rect, DXGI_FORMAT format,
                                      D3D12_RESOLVE_MODE mode) {
    seen(self);
    ORIGINAL[T].ResolveSubresourceRegion(self, to, to_part, x, y, from, from_part, rect, format, mode);
}
template <int T>
void STDMETHODCALLTYPE discard(List* self, ID3D12Resource* resource, const D3D12_DISCARD_REGION* region) {
    seen(self);
    ORIGINAL[T].DiscardResource(self, resource, region);
}
template <int T>
void STDMETHODCALLTYPE resource_barrier(List* self, UINT count, const D3D12_RESOURCE_BARRIER* barriers) {
    seen(self, 2);
    ORIGINAL[T].ResourceBarrier(self, count, barriers);
}
template <int T>
void STDMETHODCALLTYPE barrier(List* self, UINT count, const D3D12_BARRIER_GROUP* groups) {
    seen(self);
    ORIGINAL[T].Barrier(self, count, groups);
}
template <int T>
void STDMETHODCALLTYPE begin_query(List* self, ID3D12QueryHeap* heap, D3D12_QUERY_TYPE kind, UINT index) {
    seen(self);
    ORIGINAL[T].BeginQuery(self, heap, kind, index);
}
template <int T>
void STDMETHODCALLTYPE end_query(List* self, ID3D12QueryHeap* heap, D3D12_QUERY_TYPE kind, UINT index) {
    seen(self);
    ORIGINAL[T].EndQuery(self, heap, kind, index);
}
template <int T>
void STDMETHODCALLTYPE resolve_query(List* self, ID3D12QueryHeap* heap, D3D12_QUERY_TYPE kind, UINT first, UINT count,
                                     ID3D12Resource* to, UINT64 at) {
    seen(self);
    ORIGINAL[T].ResolveQueryData(self, heap, kind, first, count, to, at);
}
template <int T>
void STDMETHODCALLTYPE predication(List* self, ID3D12Resource* buffer, UINT64 at, D3D12_PREDICATION_OP op) {
    // The draws after it read the buffer: counted as work so a list that
    // sets it is never dropped.
    seen(self);
    ORIGINAL[T].SetPredication(self, buffer, at, op);
}
template <int T>
void STDMETHODCALLTYPE atomic_copy(List* self, ID3D12Resource* to, UINT64 to_at, ID3D12Resource* from, UINT64 from_at,
                                   UINT deps, ID3D12Resource* const* dep, const D3D12_SUBRESOURCE_RANGE_UINT64* ranges) {
    seen(self);
    ORIGINAL[T].AtomicCopyBufferUINT(self, to, to_at, from, from_at, deps, dep, ranges);
}
template <int T>
void STDMETHODCALLTYPE atomic_copy64(List* self, ID3D12Resource* to, UINT64 to_at, ID3D12Resource* from,
                                     UINT64 from_at, UINT deps, ID3D12Resource* const* dep,
                                     const D3D12_SUBRESOURCE_RANGE_UINT64* ranges) {
    seen(self);
    ORIGINAL[T].AtomicCopyBufferUINT64(self, to, to_at, from, from_at, deps, dep, ranges);
}
template <int T>
void STDMETHODCALLTYPE write_immediate(List* self, UINT count, const D3D12_WRITEBUFFERIMMEDIATE_PARAMETER* writes,
                                       const D3D12_WRITEBUFFERIMMEDIATE_MODE* modes) {
    seen(self);
    ORIGINAL[T].WriteBufferImmediate(self, count, writes, modes);
}
template <int T>
void STDMETHODCALLTYPE begin_pass(List* self, UINT count, const D3D12_RENDER_PASS_RENDER_TARGET_DESC* targets,
                                  const D3D12_RENDER_PASS_DEPTH_STENCIL_DESC* depth, D3D12_RENDER_PASS_FLAGS flags) {
    seen(self);
    ORIGINAL[T].BeginRenderPass(self, count, targets, depth, flags);
}
template <int T>
void STDMETHODCALLTYPE end_pass(List* self) {
    seen(self);
    ORIGINAL[T].EndRenderPass(self);
}
template <int T>
void STDMETHODCALLTYPE meta_init(List* self, ID3D12MetaCommand* command, const void* data, SIZE_T bytes) {
    seen(self);
    ORIGINAL[T].InitializeMetaCommand(self, command, data, bytes);
}
template <int T>
void STDMETHODCALLTYPE meta_run(List* self, ID3D12MetaCommand* command, const void* data, SIZE_T bytes) {
    seen(self);
    ORIGINAL[T].ExecuteMetaCommand(self, command, data, bytes);
}
template <int T>
void STDMETHODCALLTYPE build(List* self, const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC* desc, UINT infos,
                             const D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC* info) {
    seen(self);
    ORIGINAL[T].BuildRaytracingAccelerationStructure(self, desc, infos, info);
}
template <int T>
void STDMETHODCALLTYPE postbuild(List* self, const D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC* desc,
                                 UINT count, const D3D12_GPU_VIRTUAL_ADDRESS* sources) {
    seen(self);
    ORIGINAL[T].EmitRaytracingAccelerationStructurePostbuildInfo(self, desc, count, sources);
}
template <int T>
void STDMETHODCALLTYPE copy_structure(List* self, D3D12_GPU_VIRTUAL_ADDRESS to, D3D12_GPU_VIRTUAL_ADDRESS from,
                                      D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE mode) {
    seen(self);
    ORIGINAL[T].CopyRaytracingAccelerationStructure(self, to, from, mode);
}

// The interfaces of the list the layer or anyone else may call it through:
// the list's own pointer and newest's (the List7 the host list holds). True
// if every interface from List1 to List7 is one of the two (a list whose
// interfaces lie elsewhere is never dropped: work recorded there would not be
// seen).
bool faces_known(void* list, void* newest) {
    static const GUID FACES[] = {
        {0x553103fb, 0x1fe7, 0x4557, {0xbb, 0x38, 0x94, 0x6d, 0x7d, 0x0e, 0x7c, 0xa7}},
        {0x38c3e585, 0xff17, 0x412c, {0x91, 0x50, 0x4f, 0xc6, 0xf9, 0xd7, 0x2a, 0x28}},
        {0x6fda83a7, 0xb84c, 0x4e38, {0x9a, 0xc8, 0xc7, 0xbd, 0x22, 0x01, 0x6b, 0x3d}},
        {0x8754318e, 0xd3a9, 0x4541, {0x98, 0xcf, 0x64, 0x5b, 0x50, 0xdc, 0x48, 0x74}},
        {0x55050859, 0x4024, 0x474c, {0x87, 0xf5, 0x64, 0x72, 0xea, 0xee, 0x44, 0xea}},
        {0xc3827890, 0xe548, 0x4cfa, {0x96, 0xcf, 0x56, 0x89, 0xa9, 0x37, 0x0f, 0x80}},
        LIST7,
    };
    IUnknown* unknown = static_cast<IUnknown*>(list);
    for (const GUID& face : FACES) {
        void* got = nullptr;
        if (FAILED(unknown->lpVtbl->QueryInterface(unknown, face, &got)) || !got) continue;
        static_cast<IUnknown*>(got)->lpVtbl->Release(static_cast<IUnknown*>(got));
        if (got != list && got != newest) return false;
    }
    return true;
}

// Table `t` made to mark: every method that does work, or (`base_only`) those
// of the first list interface alone (a table of the list's own pointer when
// its newer interfaces are another object: the entries past the first
// interface may not be there).
template <int T>
bool patch(uintptr_t table, bool base_only) {
    const size_t bytes = base_only ? offsetof(Table, AtomicCopyBufferUINT) : sizeof(Table);
    std::memcpy(&ORIGINAL[T], reinterpret_cast<const void*>(table), bytes);
    DWORD old = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(table), bytes, PAGE_READWRITE, &old)) return false;
    Table* t = reinterpret_cast<Table*>(table);
    t->ClearDepthStencilView = clear_depth<T>;
    t->ClearRenderTargetView = clear_colour<T>;
    t->ClearUnorderedAccessViewUint = clear_uint<T>;
    t->ClearUnorderedAccessViewFloat = clear_float<T>;
    t->DrawInstanced = draw_instanced<T>;
    t->DrawIndexedInstanced = draw_indexed<T>;
    t->Dispatch = dispatch<T>;
    t->ExecuteIndirect = execute_indirect<T>;
    t->ExecuteBundle = execute_bundle<T>;
    t->CopyBufferRegion = copy_buffer<T>;
    t->CopyTextureRegion = copy_texture<T>;
    t->CopyResource = copy_resource<T>;
    t->CopyTiles = copy_tiles<T>;
    t->ResolveSubresource = resolve<T>;
    t->DiscardResource = discard<T>;
    t->ResourceBarrier = resource_barrier<T>;
    t->BeginQuery = begin_query<T>;
    t->EndQuery = end_query<T>;
    t->ResolveQueryData = resolve_query<T>;
    t->SetPredication = predication<T>;
    if (!base_only) {
        t->DispatchMesh = dispatch_mesh<T>;
        t->DispatchRays = dispatch_rays<T>;
        t->ResolveSubresourceRegion = resolve_region<T>;
        t->Barrier = barrier<T>;
        t->AtomicCopyBufferUINT = atomic_copy<T>;
        t->AtomicCopyBufferUINT64 = atomic_copy64<T>;
        t->WriteBufferImmediate = write_immediate<T>;
        t->BeginRenderPass = begin_pass<T>;
        t->EndRenderPass = end_pass<T>;
        t->InitializeMetaCommand = meta_init<T>;
        t->ExecuteMetaCommand = meta_run<T>;
        t->BuildRaytracingAccelerationStructure = build<T>;
        t->EmitRaytracingAccelerationStructurePostbuildInfo = postbuild<T>;
        t->CopyRaytracingAccelerationStructure = copy_structure<T>;
    }
    VirtualProtect(reinterpret_cast<void*>(table), bytes, old, &old);
    return true;
}

void off(const char* why) {
    logf(Level::Info, TARGET, "command lists: {}; lists with no work are sent", why);
    OFF.store(true, std::memory_order_relaxed);
}

// The host list's method tables made to mark, the first time: its own
// pointer's, and newest's when that is another object (the host's runtime
// keeps the newer interfaces on another table, and the work recorded through
// them is marked there). False if this list cannot be watched (the first
// list's failure leaves every list sent).
bool install(void* list, void* newest) {
    static std::mutex once;
    if (!newest) newest = list;
    const uintptr_t own = *static_cast<const uintptr_t*>(list);
    const uintptr_t other = newest != list ? *static_cast<const uintptr_t*>(newest) : 0;
    std::lock_guard hold(once);
    if (INSTALLED.load(std::memory_order_relaxed)) {
        const uintptr_t had[2] = {TABLES[0].load(std::memory_order_relaxed), TABLES[1].load(std::memory_order_relaxed)};
        // Both pointers on one table: it was patched whole once.
        const uintptr_t want = other == own ? 0 : other;
        if (had[0] == own && had[1] == want) return true;
        static std::once_flag said;
        std::call_once(said, [&] {
            logf(Level::Debug, TARGET,
                 "command lists: a host list with other method tables, never dropped as empty tables={:#x},{:#x} "
                 "watched={:#x},{:#x}",
                 own, other, had[0], had[1]);
        });
        return false;
    }
    if (OFF.load(std::memory_order_relaxed)) return false;
    if (!faces_known(list, newest)) {
        off("an interface of the host list is neither its own nor its newest");
        return false;
    }
    const bool apart = other != 0 && other != own;
    if (!patch<0>(own, apart)) {
        off("the host list's method table cannot be written");
        return false;
    }
    if (apart && !patch<1>(other, false)) {
        // The first table marks already; with the second unwatched lists are
        // sent as before (the marks of the first only make lists sent).
        off("the host list's newest interface's method table cannot be written");
        return false;
    }
    TABLES[0].store(own, std::memory_order_relaxed);
    TABLES[1].store(apart ? other : 0, std::memory_order_relaxed);
    INSTALLED.store(true, std::memory_order_relaxed);
    logf(Level::Info, TARGET,
         "command lists: host lists that did no work are not sent (method tables {:#x}{})",
         own, apart ? std::format(" and {:#x} (the newest interface is another object)", other) : std::string());
    return true;
}

}  // namespace

namespace vicious::gpu::host {

// The list's slot, or SIZE_MAX: never dropped (switch off, no table, no
// room).
namespace {

// A slot for the address `key`, or SIZE_MAX: none free.
size_t take_slot(uintptr_t key) {
    for (size_t i = home(key), n = 0; n < SLOTS; i = (i + 1) & (SLOTS - 1), ++n) {
        uintptr_t k = TABLE_OF[i].key.load(std::memory_order_relaxed);
        if (k != 0 && k != GONE) continue;
        // Nothing is recorded into a list before it is watched (its
        // HostList is made right after it).
        if (TABLE_OF[i].key.compare_exchange_strong(k, key, std::memory_order_acq_rel)) {
            TABLE_OF[i].work.store(0, std::memory_order_relaxed);
            return i;
        }
    }
    return SIZE_MAX;
}

// Per slot: the slot of the same list's newest interface when that is
// another object (its slot + 1; 0: none). Work recorded through either marks
// the list.
std::atomic<uint32_t> ALIAS_OF[SLOTS];

void free_slot(size_t slot) {
    TABLE_OF[slot].work.store(1, std::memory_order_relaxed);
    TABLE_OF[slot].key.store(GONE, std::memory_order_release);
}

}  // namespace

// The list's slot, or SIZE_MAX: never dropped (switch off, no table, no
// room). newest is the list's newest interface (List7), which may be another
// object: work recorded through it counts for the list too.
size_t listwork_watch(void* list, void* newest) {
    if (!list || OFF.load(std::memory_order_relaxed)) return SIZE_MAX;
    if (!install(list, newest)) return SIZE_MAX;
    const size_t slot = take_slot(reinterpret_cast<uintptr_t>(list));
    size_t alias = SIZE_MAX;
    if (slot != SIZE_MAX && newest && newest != list) {
        alias = take_slot(reinterpret_cast<uintptr_t>(newest));
        if (alias == SIZE_MAX) {
            free_slot(slot);
            return SIZE_MAX;
        }
    }
    if (slot == SIZE_MAX) {
        static std::once_flag said;
        std::call_once(said, [] {
            logf(Level::Debug, TARGET,
                 "command lists: {} host lists watched; more are never dropped as empty (said once)", SLOTS);
        });
        return SIZE_MAX;
    }
    ALIAS_OF[slot].store(alias == SIZE_MAX ? 0 : uint32_t(alias + 1), std::memory_order_relaxed);
    return slot;
}

void listwork_forget(size_t slot) {
    if (slot >= SLOTS) return;
    if (const uint32_t a = ALIAS_OF[slot].exchange(0, std::memory_order_relaxed)) free_slot(a - 1);
    free_slot(slot);
}

void listwork_clear(size_t slot) {
    if (slot >= SLOTS) return;
    TABLE_OF[slot].work.store(0, std::memory_order_relaxed);
    if (const uint32_t a = ALIAS_OF[slot].load(std::memory_order_relaxed))
        TABLE_OF[a - 1].work.store(0, std::memory_order_relaxed);
}

bool listwork_did(size_t slot) {
    if (slot >= SLOTS) return true;
    if (TABLE_OF[slot].work.load(std::memory_order_relaxed) != 0) return true;
    const uint32_t a = ALIAS_OF[slot].load(std::memory_order_relaxed);
    return a != 0 && TABLE_OF[a - 1].work.load(std::memory_order_relaxed) != 0;
}

#ifdef VICIOUS_DIAGNOSTICS
bool listwork_only_barriers(size_t slot) {
    if (slot >= SLOTS) return false;
    const uint32_t a = ALIAS_OF[slot].load(std::memory_order_relaxed);
    return (TABLE_OF[slot].work.load(std::memory_order_relaxed) |
            (a != 0 ? TABLE_OF[a - 1].work.load(std::memory_order_relaxed) : 0u)) == 2;
}
#endif

// (As host.h has it, which this file cannot read.)
struct ListWorkWas {
    uint32_t own = 0, other = 0;
};

ListWorkWas listwork_was(size_t slot) {
    if (slot >= SLOTS) return {};
    const uint32_t a = ALIAS_OF[slot].load(std::memory_order_relaxed);
    return {TABLE_OF[slot].work.load(std::memory_order_relaxed), a != 0 ? TABLE_OF[a - 1].work.load(std::memory_order_relaxed) : 0u};
}

void listwork_back(size_t slot, const ListWorkWas& was) {
    if (slot >= SLOTS) return;
    TABLE_OF[slot].work.store(was.own, std::memory_order_relaxed);
    if (const uint32_t a = ALIAS_OF[slot].load(std::memory_order_relaxed)) TABLE_OF[a - 1].work.store(was.other, std::memory_order_relaxed);
}

}  // namespace vicious::gpu::host

// What ends the host's render passes, counted (diagnostics).
//
// vkd3d-proton records a list's draws into a Vulkan render pass that it
// opens at the first draw and ends when a later call needs it ended: a
// barrier, a compute dispatch, a change of targets, a copy. An ended pass
// is begun again at the next draw. This module watches every call the
// process makes on a host command list (it replaces entries of the host
// list's method table, so no call site is missed, the layer's or anyone
// else's), keeps the state vkd3d-proton keeps (a pass open, suspended or
// not) by its rules, and counts per frame what ended the passes.
//
// The rules are the ones read in vkd3d-proton's `command.c`
// (`d3d12_command_list_end_current_render_pass`; its argument says whether
// the pass is ended or only suspended):
//
// - ended: `Barrier` (unless every entry's SyncBefore is NONE and no
//   texture group is in it), `ResourceBarrier`, `OMSetRenderTargets` with
//   other targets than the bound ones, every compute dispatch and ray
//   dispatch, `CopyResource`, `ResolveSubresource`, a clear of a bound
//   target, a clear of an unordered access view, `Close`;
// - suspended (ended and begun again with no change of the attachments'
//   layouts): `CopyBufferRegion`, `CopyTextureRegion`, `BeginQuery` /
//   `EndQuery` (for some query kinds), `ResolveQueryData`,
//   `WriteBufferImmediate`, an acceleration structure build.
//
// Not modelled: a pipeline whose depth layout differs from the open pass's
// ends it too (`d3d12_command_list_update_graphics_pipeline`); targets are
// compared by descriptor handle, vkd3d-proton compares the views behind
// them; a clear through another descriptor of a bound image.
//
// The method table is reached through D3D12's C declarations (CINTERFACE),
// whose table has every method by name in one flat struct.
#define CINTERFACE
#define COBJMACROS
#include <windows.h>
#include <d3d12.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "bridge/gpucommands.h"
#include "gpu/common.h"

namespace {

using vicious::gpu::Level;
using vicious::gpu::logf;

constexpr std::string_view TARGET = "vicious_gpu::passes";

// The barrier sites (the barrier stats' SITE_* counters, barriers.h; that
// header is not included here, it declares D3D12 in its C++ form).
constexpr size_t SITE_TITLE = 15;
constexpr size_t SITE_COPY_BEFORE = 16;
constexpr size_t SITE_COPY_BETWEEN = 17;
constexpr size_t SITE_COPY_AFTER = 18;
constexpr size_t SITE_DUMP = 19;
constexpr size_t SITE_SYNC = 20;
constexpr size_t SITE_CLAMP_AFTER = 24;

// The calls that end a pass.
enum Cause : size_t {
    TITLE,
    SYNC,
    WAIT_CLAMP_AFTER,
    WAIT_COPY_BEFORE,
    WAIT_COPY_BETWEEN,
    WAIT_COPY_AFTER,
    WAIT_DUMP,
    BARRIER_OTHER,
    RESOURCE_BARRIER,
    TARGETS,
    DISPATCH,
    DISPATCH_INDIRECT,
    RAYS,
    COPY_RESOURCE,
    RESOLVE,
    CLEAR_BOUND,
    CLEAR_UAV,
    CLOSE,
    CAUSES
};
constexpr const char* CAUSE[CAUSES] = {
    "the title's barrier groups",
    "the title's wait for earlier work (0x420)",
    "our wait after the clamp",
    "our wait before a copy",
    "our wait between copies",
    "our wait after a copy",
    "our wait for a dump",
    "Barrier calls of no site",
    "ResourceBarrier calls (ours)",
    "other targets set",
    "compute dispatches",
    "indirect compute dispatches",
    "ray dispatches",
    "CopyResource",
    "ResolveSubresource",
    "clears of a bound target",
    "clears of an unordered access view",
    "the list's end",
};

// The calls that suspend a pass.
enum Suspension : size_t { COPY_BUFFER, COPY_TEXTURE, QUERY, RESOLVE_QUERY, WRITE_IMMEDIATE, BUILD, SUSPENSIONS };
constexpr const char* SUSPENSION[SUSPENSIONS] = {
    "CopyBufferRegion", "CopyTextureRegion", "BeginQuery / EndQuery", "ResolveQueryData", "WriteBufferImmediate",
    "acceleration structure builds",
};

using Count = std::atomic<uint64_t>;

// Passes ended by each call, and the calls of each made with no pass open.
Count ENDED[CAUSES];
Count IDLE[CAUSES];
// Passes suspended by each call.
Count SUSPENDED[SUSPENSIONS];
// Draws, passes opened, passes begun again after a suspension, target sets
// naming the bound targets (no end), indirect executions of a signature the
// layer did not make, Barrier calls that are no-ops.
Count DRAWS, OPENED, RESUMED, SAME_TARGETS, UNKNOWN_SIGNATURES, NOOP_BARRIERS;
// Ended passes by their draws: 1, 2 to 3, 4 to 15, 16 to 63, 64 and more.
Count BY_DRAWS[5];

void add(Count& c, uint64_t n = 1) { c.fetch_add(n, std::memory_order_relaxed); }

// The `ResourceBarrier` calls of no site, by their first entry (its type,
// the states before and after of a transition, whether it names a buffer):
// the calls, and those that ended a pass.
using TransitionKey = std::tuple<int32_t, int32_t, int32_t, bool>;
std::mutex TRANSITIONS_LOCK;
std::map<TransitionKey, std::pair<uint64_t, uint64_t>> TRANSITIONS;
// Direct compute dispatches by their group counts.
std::mutex GROUPS_LOCK;
std::map<std::tuple<uint32_t, uint32_t, uint32_t>, uint64_t> GROUPS;

// A list's pass, as vkd3d-proton holds it.
struct Pass {
    uintptr_t list = 0;
    bool open = false;
    bool suspended = false;
    uint32_t draws = 0;
    // What was recorded into the list since its reset: draws, compute and
    // ray dispatches, other counted calls (barriers that are not empty,
    // copies, clears, queries).
    std::array<uint32_t, 3> said{};
    // The bound targets' descriptor handles: the colour targets, then the
    // depth target in the last place (0: none).
    std::array<uintptr_t, 9> targets{};
};

// The lists' passes, by the list's address (a list is recorded by one
// thread at a time, not always the same one).
struct Stripe {
    std::mutex lock;
    std::vector<Pass> passes;
};
Stripe PASSES[16];

template <class F>
auto with(const void* list_ptr, F&& f) {
    const uintptr_t list = reinterpret_cast<uintptr_t>(list_ptr);
    Stripe& s = PASSES[(list >> 6) % 16];
    std::lock_guard g(s.lock);
    auto it = std::find_if(s.passes.begin(), s.passes.end(), [&](const Pass& p) { return p.list == list; });
    if (it == s.passes.end()) {
        Pass fresh;
        fresh.list = list;
        s.passes.push_back(fresh);
        it = s.passes.end() - 1;
    }
    return f(*it);
}

void draw(const void* list) {
    add(DRAWS);
    with(list, [](Pass& pass) {
        pass.said[0] += 1;
        if (!pass.open) {
            pass.open = true;
            pass.draws = 0;
            add(OPENED);
        } else if (pass.suspended) {
            add(RESUMED);
        }
        pass.suspended = false;
        pass.draws += 1;
    });
}

void end_of(Pass& pass, size_t cause) {
    if (!pass.open) {
        add(IDLE[cause]);
        return;
    }
    add(ENDED[cause]);
    const size_t bucket = pass.draws <= 1 ? 0 : pass.draws <= 3 ? 1 : pass.draws <= 15 ? 2 : pass.draws <= 63 ? 3 : 4;
    add(BY_DRAWS[bucket]);
    pass.open = false;
    pass.suspended = false;
}

void end(const void* list, size_t cause) {
    with(list, [&](Pass& pass) {
        if (cause == DISPATCH || cause == DISPATCH_INDIRECT || cause == RAYS) {
            pass.said[1] += 1;
        } else if (cause != CLOSE) {
            pass.said[2] += 1;
        }
        end_of(pass, cause);
    });
}

void suspend(const void* list, size_t kind) {
    with(list, [&](Pass& pass) {
        pass.said[2] += 1;
        if (pass.open && !pass.suspended) {
            pass.suspended = true;
            add(SUSPENDED[kind]);
        }
    });
}

// The list at `list` is reset: nothing is bound in it, nothing recorded.
void forget(const void* list) {
    with(list, [&](Pass& pass) {
        pass = Pass{};
        pass.list = reinterpret_cast<uintptr_t>(list);
    });
}

// A clear through the descriptor at `view`: of a bound target, it ends the
// pass; of another, it is held until that target is drawn to.
void clear(const void* list, uintptr_t view) {
    with(list, [&](Pass& pass) {
        pass.said[2] += 1;
        if (std::find(pass.targets.begin(), pass.targets.end(), view) != pass.targets.end()) end_of(pass, CLEAR_BOUND);
    });
}

// The cause of the barrier call this thread records next, plus one.
thread_local size_t BY = 0;

size_t take_by(size_t otherwise) {
    const size_t by = BY;
    BY = 0;
    return by == 0 ? otherwise : by - 1;
}

// The command signatures the layer made, with their argument's kind.
std::shared_mutex SIGNATURES_LOCK;
std::vector<std::pair<uintptr_t, int32_t>> SIGNATURES;

// vkd3d-proton's `d3d12_command_list_barrier_is_noop`: every global and
// buffer entry's SyncBefore is NONE, and there is no texture group.
bool no_op(UINT count, const D3D12_BARRIER_GROUP* groups) {
    if (count == 0 || !groups) return true;
    for (UINT i = 0; i < count; ++i) {
        const D3D12_BARRIER_GROUP& group = groups[i];
        const UINT n = group.NumBarriers;
        if (group.Type == D3D12_BARRIER_TYPE_TEXTURE) return false;
        if (n == 0) continue;
        bool waits = false;
        if (group.Type == D3D12_BARRIER_TYPE_GLOBAL) {
            for (UINT k = 0; k < n; ++k) waits |= group.pGlobalBarriers[k].SyncBefore != D3D12_BARRIER_SYNC_NONE;
        } else if (group.Type == D3D12_BARRIER_TYPE_BUFFER) {
            for (UINT k = 0; k < n; ++k) waits |= group.pBufferBarriers[k].SyncBefore != D3D12_BARRIER_SYNC_NONE;
        }
        if (waits) return false;
    }
    return true;
}

// What the title's submissions held, by the title's queue and its kind:
// submissions, host lists, of them with nothing counted recorded, with no
// draw or dispatch but other counted calls, then their draws and their
// dispatches.
std::mutex SUBMITTED_LOCK;
std::vector<std::pair<std::pair<uintptr_t, uint32_t>, std::array<uint64_t, 6>>> SUBMITTED;

// The host's method table as it was, and where it is (~0: not watched).
using Table = ID3D12GraphicsCommandList7Vtbl;
Table ORIGINAL;
std::atomic<uintptr_t> TABLE{0};

using List = ID3D12GraphicsCommandList7;

// ---- the replaced methods: what each counts, then the host's own ----

HRESULT STDMETHODCALLTYPE close(List* self) {
    end(self, CLOSE);
    // What was recorded stays until the reset: the submission reads it.
    with(self, [&](Pass& pass) {
        const auto said = pass.said;
        pass = Pass{};
        pass.list = reinterpret_cast<uintptr_t>(self);
        pass.said = said;
    });
    return ORIGINAL.Close(self);
}
HRESULT STDMETHODCALLTYPE reset(List* self, ID3D12CommandAllocator* allocator, ID3D12PipelineState* pipeline) {
    forget(self);
    return ORIGINAL.Reset(self, allocator, pipeline);
}
void STDMETHODCALLTYPE draw_instanced(List* self, UINT a, UINT b, UINT c, UINT d) {
    draw(self);
    ORIGINAL.DrawInstanced(self, a, b, c, d);
}
void STDMETHODCALLTYPE draw_indexed(List* self, UINT a, UINT b, UINT c, INT d, UINT e) {
    draw(self);
    ORIGINAL.DrawIndexedInstanced(self, a, b, c, d, e);
}
void STDMETHODCALLTYPE dispatch_mesh(List* self, UINT a, UINT b, UINT c) {
    draw(self);
    ORIGINAL.DispatchMesh(self, a, b, c);
}
void STDMETHODCALLTYPE dispatch(List* self, UINT a, UINT b, UINT c) {
    end(self, DISPATCH);
    {
        std::lock_guard g(GROUPS_LOCK);
        GROUPS[{a, b, c}] += 1;
    }
    ORIGINAL.Dispatch(self, a, b, c);
}
void STDMETHODCALLTYPE dispatch_rays(List* self, const D3D12_DISPATCH_RAYS_DESC* desc) {
    end(self, RAYS);
    ORIGINAL.DispatchRays(self, desc);
}
void STDMETHODCALLTYPE execute_indirect(List* self, ID3D12CommandSignature* signature, UINT count,
                                        ID3D12Resource* arguments, UINT64 at, ID3D12Resource* counts, UINT64 counts_at) {
    int32_t kind = -1;
    {
        std::shared_lock g(SIGNATURES_LOCK);
        for (const auto& [s, k] : SIGNATURES) {
            if (s == reinterpret_cast<uintptr_t>(signature)) {
                kind = k;
                break;
            }
        }
    }
    if (kind == D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH) {
        end(self, DISPATCH_INDIRECT);
    } else if (kind == D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH_RAYS) {
        end(self, RAYS);
    } else if (kind >= 0) {
        draw(self);
    } else {
        add(UNKNOWN_SIGNATURES);
    }
    ORIGINAL.ExecuteIndirect(self, signature, count, arguments, at, counts, counts_at);
}
void STDMETHODCALLTYPE copy_buffer(List* self, ID3D12Resource* to, UINT64 to_at, ID3D12Resource* from, UINT64 from_at,
                                   UINT64 bytes) {
    suspend(self, COPY_BUFFER);
    ORIGINAL.CopyBufferRegion(self, to, to_at, from, from_at, bytes);
}
void STDMETHODCALLTYPE copy_texture(List* self, const D3D12_TEXTURE_COPY_LOCATION* to, UINT x, UINT y, UINT z,
                                    const D3D12_TEXTURE_COPY_LOCATION* from, const D3D12_BOX* part) {
    suspend(self, COPY_TEXTURE);
    ORIGINAL.CopyTextureRegion(self, to, x, y, z, from, part);
}
void STDMETHODCALLTYPE copy_resource(List* self, ID3D12Resource* to, ID3D12Resource* from) {
    end(self, COPY_RESOURCE);
    ORIGINAL.CopyResource(self, to, from);
}
void STDMETHODCALLTYPE resolve(List* self, ID3D12Resource* to, UINT to_part, ID3D12Resource* from, UINT from_part,
                               DXGI_FORMAT format) {
    end(self, RESOLVE);
    ORIGINAL.ResolveSubresource(self, to, to_part, from, from_part, format);
}
void STDMETHODCALLTYPE resource_barrier(List* self, UINT count, const D3D12_RESOURCE_BARRIER* barriers) {
    const size_t cause = take_by(RESOURCE_BARRIER);
    const bool ended = with(self, [&](Pass& pass) {
        const bool open = pass.open;
        end_of(pass, cause);
        return open;
    });
    if (cause == RESOURCE_BARRIER && count != 0 && barriers) {
        const D3D12_RESOURCE_BARRIER& first = barriers[0];
        TransitionKey key{int32_t(first.Type), 0, 0, false};
        if (first.Type == D3D12_RESOURCE_BARRIER_TYPE_TRANSITION) {
            const D3D12_RESOURCE_TRANSITION_BARRIER& entry = first.Transition;
            bool buffer = false;
            if (entry.pResource) {
                D3D12_RESOURCE_DESC desc{};
                ID3D12Resource_GetDesc(entry.pResource, &desc);
                buffer = desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER;
            }
            key = TransitionKey{int32_t(first.Type), int32_t(entry.StateBefore), int32_t(entry.StateAfter), buffer};
        }
        std::lock_guard g(TRANSITIONS_LOCK);
        auto& n = TRANSITIONS[key];
        n.first += 1;
        n.second += ended ? 1 : 0;
    }
    ORIGINAL.ResourceBarrier(self, count, barriers);
}
void STDMETHODCALLTYPE barrier(List* self, UINT count, const D3D12_BARRIER_GROUP* groups) {
    const size_t cause = take_by(BARRIER_OTHER);
    if (no_op(count, groups)) {
        add(NOOP_BARRIERS);
    } else {
        end(self, cause);
    }
    ORIGINAL.Barrier(self, count, groups);
}
void STDMETHODCALLTYPE set_targets(List* self, UINT count, const D3D12_CPU_DESCRIPTOR_HANDLE* colour, BOOL one_range,
                                   const D3D12_CPU_DESCRIPTOR_HANDLE* depth) {
    std::array<uintptr_t, 9> targets{};
    if (colour) {
        for (UINT i = 0; i < std::min<UINT>(count, 8); ++i) targets[i] = one_range ? colour->ptr + i : colour[i].ptr;
    }
    if (depth) targets[8] = depth->ptr;
    with(self, [&](Pass& pass) {
        if (pass.targets == targets) {
            add(SAME_TARGETS);
        } else {
            pass.targets = targets;
            end_of(pass, TARGETS);
        }
    });
    ORIGINAL.OMSetRenderTargets(self, count, colour, one_range, depth);
}
void STDMETHODCALLTYPE clear_depth(List* self, D3D12_CPU_DESCRIPTOR_HANDLE view, D3D12_CLEAR_FLAGS flags, FLOAT depth,
                                   UINT8 stencil, UINT rects, const D3D12_RECT* rect) {
    clear(self, view.ptr);
    ORIGINAL.ClearDepthStencilView(self, view, flags, depth, stencil, rects, rect);
}
void STDMETHODCALLTYPE clear_colour(List* self, D3D12_CPU_DESCRIPTOR_HANDLE view, const FLOAT colour[4], UINT rects,
                                    const D3D12_RECT* rect) {
    clear(self, view.ptr);
    ORIGINAL.ClearRenderTargetView(self, view, colour, rects, rect);
}
void STDMETHODCALLTYPE clear_uint(List* self, D3D12_GPU_DESCRIPTOR_HANDLE table, D3D12_CPU_DESCRIPTOR_HANDLE view,
                                  ID3D12Resource* resource, const UINT values[4], UINT rects, const D3D12_RECT* rect) {
    end(self, CLEAR_UAV);
    ORIGINAL.ClearUnorderedAccessViewUint(self, table, view, resource, values, rects, rect);
}
void STDMETHODCALLTYPE clear_float(List* self, D3D12_GPU_DESCRIPTOR_HANDLE table, D3D12_CPU_DESCRIPTOR_HANDLE view,
                                   ID3D12Resource* resource, const FLOAT values[4], UINT rects, const D3D12_RECT* rect) {
    end(self, CLEAR_UAV);
    ORIGINAL.ClearUnorderedAccessViewFloat(self, table, view, resource, values, rects, rect);
}
void STDMETHODCALLTYPE begin_query(List* self, ID3D12QueryHeap* heap, D3D12_QUERY_TYPE kind, UINT index) {
    suspend(self, QUERY);
    ORIGINAL.BeginQuery(self, heap, kind, index);
}
void STDMETHODCALLTYPE end_query(List* self, ID3D12QueryHeap* heap, D3D12_QUERY_TYPE kind, UINT index) {
    suspend(self, QUERY);
    ORIGINAL.EndQuery(self, heap, kind, index);
}
void STDMETHODCALLTYPE resolve_query(List* self, ID3D12QueryHeap* heap, D3D12_QUERY_TYPE kind, UINT first, UINT count,
                                     ID3D12Resource* to, UINT64 at) {
    suspend(self, RESOLVE_QUERY);
    ORIGINAL.ResolveQueryData(self, heap, kind, first, count, to, at);
}
void STDMETHODCALLTYPE write_immediate(List* self, UINT count, const D3D12_WRITEBUFFERIMMEDIATE_PARAMETER* writes,
                                       const D3D12_WRITEBUFFERIMMEDIATE_MODE* modes) {
    suspend(self, WRITE_IMMEDIATE);
    ORIGINAL.WriteBufferImmediate(self, count, writes, modes);
}
void STDMETHODCALLTYPE build(List* self, const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC* desc, UINT infos,
                             const D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC* info) {
    suspend(self, BUILD);
    ORIGINAL.BuildRaytracingAccelerationStructure(self, desc, infos, info);
}

// ID3D12GraphicsCommandList7's id.
constexpr IID LIST7 = {0xdd171223, 0x8b61, 0x4769, {0x90, 0xe3, 0x16, 0x0c, 0xcd, 0xe4, 0xe2, 0xc1}};

}  // namespace

extern "C" {

// The barrier call this thread records next is of site `site` (barriers'
// stats).
void vicious_gpu_passes_by(size_t site) {
    size_t cause = BARRIER_OTHER;
    switch (site) {
    case SITE_TITLE: cause = TITLE; break;
    case SITE_SYNC: cause = SYNC; break;
    case SITE_CLAMP_AFTER: cause = WAIT_CLAMP_AFTER; break;
    case SITE_COPY_BEFORE: cause = WAIT_COPY_BEFORE; break;
    case SITE_COPY_BETWEEN: cause = WAIT_COPY_BETWEEN; break;
    case SITE_COPY_AFTER: cause = WAIT_COPY_AFTER; break;
    case SITE_DUMP: cause = WAIT_DUMP; break;
    default: break;
    }
    BY = cause + 1;
}

void vicious_gpu_passes_signature(const void* signature, uint32_t kind) {
    std::unique_lock g(SIGNATURES_LOCK);
    SIGNATURES.emplace_back(reinterpret_cast<uintptr_t>(signature), int32_t(kind));
}

void vicious_gpu_passes_submitted(size_t queue, uint32_t kind, const size_t* lists, size_t n) {
    std::array<uint64_t, 6> sum = {1, 0, 0, 0, 0, 0};
    for (size_t i = 0; i < n; ++i) {
        const auto said = with(reinterpret_cast<const void*>(lists[i]), [](Pass& pass) { return pass.said; });
        sum[1] += 1;
        if (said[0] == 0 && said[1] == 0) sum[said[2] == 0 ? 2 : 3] += 1;
        sum[4] += said[0];
        sum[5] += said[1];
    }
    std::lock_guard g(SUBMITTED_LOCK);
    auto it = std::find_if(SUBMITTED.begin(), SUBMITTED.end(),
                           [&](const auto& e) { return e.first == std::make_pair(uintptr_t(queue), kind); });
    if (it == SUBMITTED.end()) {
        SUBMITTED.push_back({{uintptr_t(queue), kind}, {}});
        it = SUBMITTED.end() - 1;
    }
    for (size_t k = 0; k < 6; ++k) it->second[k] += sum[k];
}

void vicious_gpu_passes_watch(void* list) {
    static std::mutex install;
    if (!list) return;
    const uintptr_t table = *static_cast<const uintptr_t*>(list);
    std::lock_guard one(install);
    const uintptr_t watched = TABLE.load(std::memory_order_relaxed);
    if (watched == table || watched == UINTPTR_MAX) return;
    if (watched != 0) {
        static std::once_flag once;
        std::call_once(once, [&] {
            logf(Level::Debug, TARGET,
                 "render passes: a host list with another method table, its calls are not counted table={} watched={}",
                 table, watched);
        });
        return;
    }
    // The table must be the newest interface's too (it is one table in
    // vkd3d-proton), or the entries past the first interface are not there.
    IUnknown* unknown = static_cast<IUnknown*>(list);
    void* newest = nullptr;
    const HRESULT got = unknown->lpVtbl->QueryInterface(unknown, LIST7, &newest);
    if (SUCCEEDED(got) && newest) static_cast<IUnknown*>(newest)->lpVtbl->Release(static_cast<IUnknown*>(newest));
    if (FAILED(got) || newest != list) {
        logf(Level::Debug, TARGET, "render passes: the host list's newest interface is another object, they are not counted");
        TABLE.store(UINTPTR_MAX, std::memory_order_relaxed);
        return;
    }
    std::memcpy(&ORIGINAL, reinterpret_cast<const void*>(table), sizeof(Table));
    DWORD old = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(table), sizeof(Table), PAGE_READWRITE, &old)) {
        logf(Level::Debug, TARGET, "render passes: the host list's method table cannot be written, they are not counted");
        TABLE.store(UINTPTR_MAX, std::memory_order_relaxed);
        return;
    }
    // Each entry replaced one pointer at a time, each a function of the
    // entry's own type.
    Table* t = reinterpret_cast<Table*>(table);
    t->Barrier = barrier;
    t->DispatchMesh = dispatch_mesh;
    t->BuildRaytracingAccelerationStructure = build;
    t->DispatchRays = dispatch_rays;
    t->WriteBufferImmediate = write_immediate;
    t->Close = close;
    t->Reset = reset;
    t->DrawInstanced = draw_instanced;
    t->DrawIndexedInstanced = draw_indexed;
    t->Dispatch = dispatch;
    t->CopyBufferRegion = copy_buffer;
    t->CopyTextureRegion = copy_texture;
    t->CopyResource = copy_resource;
    t->ResolveSubresource = resolve;
    t->ResourceBarrier = resource_barrier;
    t->OMSetRenderTargets = set_targets;
    t->ClearDepthStencilView = clear_depth;
    t->ClearRenderTargetView = clear_colour;
    t->ClearUnorderedAccessViewUint = clear_uint;
    t->ClearUnorderedAccessViewFloat = clear_float;
    t->BeginQuery = begin_query;
    t->EndQuery = end_query;
    t->ResolveQueryData = resolve_query;
    t->ExecuteIndirect = execute_indirect;
    VirtualProtect(reinterpret_cast<void*>(table), sizeof(Table), old, &old);
    TABLE.store(table, std::memory_order_relaxed);
    logf(Level::Debug, TARGET, "render passes: the host lists' calls are counted for the passes they end (method table {:#x})",
         table);
}

// The render pass lines of the diagnostics report, per frame.
void vicious_gpu_passes_report(double frames) {
    const auto take = [&](Count& c) { return double(c.exchange(0, std::memory_order_relaxed)) / frames; };
    const double draws = take(DRAWS), opened = take(OPENED), resumed = take(RESUMED);
    double by_draws[5];
    for (size_t i = 0; i < 5; ++i) by_draws[i] = take(BY_DRAWS[i]);
    const double same = take(SAME_TARGETS), noop = take(NOOP_BARRIERS), unknown = take(UNKNOWN_SIGNATURES);
    logf(Level::Debug, TARGET,
         "  render passes on the host (vkd3d-proton's rules, from every call on a host list): {:.0f} draws in {:.0f} "
         "passes a frame, {:.1f} draws a pass; passes of 1 draw {:.0f}, of 2 to 3 {:.0f}, of 4 to 15 {:.0f}, of 16 to "
         "63 {:.0f}, of 64 and more {:.0f}; begun again after a suspension {:.0f}; target sets naming the bound targets "
         "(no end) {:.0f}; no-op Barrier calls {:.0f}; indirect executions of a signature not ours {:.0f}",
         draws, opened, draws / std::max(opened, 1e-9), by_draws[0], by_draws[1], by_draws[2], by_draws[3], by_draws[4],
         resumed, same, noop, unknown);
    std::string ended;
    for (size_t cause = 0; cause < CAUSES; ++cause) {
        const double e = take(ENDED[cause]), idle = take(IDLE[cause]);
        if (e + idle > 0.0) ended += std::format("; {} {:.0f} of {:.0f}", CAUSE[cause], e, e + idle);
    }
    logf(Level::Debug, TARGET,
         "  passes ended a frame, by the call that ended them (of that many such calls, the others made with no pass "
         "open){}",
         ended);
    std::string suspended;
    for (size_t kind = 0; kind < SUSPENSIONS; ++kind) {
        const double n = take(SUSPENDED[kind]);
        if (n > 0.0) suspended += std::format("; {} {:.0f}", SUSPENSION[kind], n);
    }
    logf(Level::Debug, TARGET, "  passes suspended a frame, by the call{}", suspended);

    std::vector<std::pair<TransitionKey, std::pair<uint64_t, uint64_t>>> transitions;
    {
        std::lock_guard g(TRANSITIONS_LOCK);
        transitions.assign(TRANSITIONS.begin(), TRANSITIONS.end());
        TRANSITIONS.clear();
    }
    std::stable_sort(transitions.begin(), transitions.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    std::string text;
    for (size_t i = 0; i < transitions.size() && i < 16; ++i) {
        const auto& [key, n] = transitions[i];
        const auto [kind, before, after, buffer] = key;
        std::string what;
        switch (kind) {
        case 0: what = std::format("{} {:#x} to {:#x}", buffer ? "buffer" : "texture", before, after); break;
        case 1: what = "aliasing"; break;
        case 2: what = "unordered access"; break;
        default: what = std::format("type {}", kind); break;
        }
        text += std::format("; {} {:.1f} ({:.1f})", what, double(n.first) / frames, double(n.second) / frames);
    }
    if (!text.empty())
        logf(Level::Debug, TARGET,
             "  the ResourceBarrier calls of ours a frame, by their first entry (of them ending a pass), most first{}", text);

    std::vector<std::pair<std::tuple<uint32_t, uint32_t, uint32_t>, uint64_t>> groups;
    {
        std::lock_guard g(GROUPS_LOCK);
        groups.assign(GROUPS.begin(), GROUPS.end());
        GROUPS.clear();
    }
    std::stable_sort(groups.begin(), groups.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    text.clear();
    for (size_t i = 0; i < groups.size() && i < 16; ++i) {
        const auto [x, y, z] = groups[i].first;
        text += std::format("; {}x{}x{} {:.1f}", x, y, z, double(groups[i].second) / frames);
    }
    if (!text.empty())
        logf(Level::Debug, TARGET, "  direct compute dispatches a frame, by their groups ({} sizes), most first{}",
             groups.size(), text);

    std::vector<std::pair<std::pair<uintptr_t, uint32_t>, std::array<uint64_t, 6>>> queues;
    {
        std::lock_guard g(SUBMITTED_LOCK);
        queues.swap(SUBMITTED);
    }
    std::stable_sort(queues.begin(), queues.end(), [](const auto& a, const auto& b) {
        return std::make_pair(a.first.second, a.first.first) < std::make_pair(b.first.second, b.first.first);
    });
    text.clear();
    for (const auto& [key, n] : queues) {
        const auto [queue, kind] = key;
        std::string name;
        switch (kind) {
        case 0: name = "graphics"; break;
        case 2: name = "compute"; break;
        case 3: name = "copy"; break;
        case UINT32_MAX: name = "no queue"; break;
        default: name = std::format("kind {}", kind); break;
        }
        double f[6];
        for (size_t k = 0; k < 6; ++k) f[k] = double(n[k]) / frames;
        text += std::format(
            "; {} {:#x}: {:.1f} submissions of {:.1f} host lists ({:.1f} with nothing counted recorded, {:.1f} with no "
            "draw or dispatch), {:.1f} draws, {:.1f} dispatches",
            name, queue, f[0], f[1], f[2], f[3], f[4], f[5]);
    }
    if (!text.empty())
        logf(Level::Debug, TARGET,
             "  the title's submissions a frame, by its queue (the graphics queue's run on the host's graphics queue, "
             "the compute queues' on its compute queue, but in a timing run, where every submission runs on the "
             "graphics queue and is waited for; a host list is a title list or its part between two waits; dispatches "
             "are compute and rays, direct and indirect){}",
             text);
}

}  // extern "C"

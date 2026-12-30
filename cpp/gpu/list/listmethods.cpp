// The title list's draw state calls (decision 0007, step 3), kept for its
// draws or set on the host list at once, its dispatches and indirect
// executions, and the function tables of older and newer titles' lists.
// Without a host GPU the state calls do nothing.

#include "gpu/list/titlelist.h"

#include <algorithm>
#include <format>
#include <map>

#include "bridge/gpu.h"
#include "bridge/gpumem.h"
#include "core/calltimes.h"
#include "gpu/diag/indirectdrops.h"
#include "gpu/mirror/shared.h"
#include "gpu/pipeline/shared.h"
#include "gpu/resource/resource.h"

namespace vicious::gpu::list {

namespace {

// `count` items at `items`, or none.
template <typename T>
size_t counted(const T* items, uint32_t count) {
    return items && count > 0 ? count : 0;
}

// The host card's variable rate shading tier (0: none, or VICIOUS_VRS=0).
uint32_t vrs_tier() {
    static const uint32_t tier = [] {
        if (env("VICIOUS_VRS") == "0") return 0u;
        auto* device = static_cast<ID3D12Device*>(vicious_gpu_host_device());
        D3D12_FEATURE_DATA_D3D12_OPTIONS6 options{};
        if (!device || FAILED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS6, &options, sizeof(options))))
            return 0u;
        return uint32_t(options.VariableShadingRateTier);
    }();
    return tier;
}

// The coarse shading rates D3D12 names (1x1 to 4x4).
bool shading_rate_known(uint32_t rate) {
    switch (rate) {
        case 0x0: case 0x1: case 0x4: case 0x5: case 0x6: case 0x9: case 0xa: return true;
        default: return false;
    }
}

// The title's shading rate for the draws that follow (RSSetShadingRate):
// passed to the host list where the host card shades at coarse rates (its
// combiners where it takes them, tier 2). A rate D3D12 does not name is
// dropped, as every rate was before. Not replayed on the host list that
// continues this one after a cut: that one shades every pixel.
void __stdcall shading_rate(const void* self, uint32_t rate, const uint32_t* combiners) {
    const uint32_t tier = vrs_tier();
    if (tier == 0 || !shading_rate_known(rate)) return;
    StateLock s(self);
    if (!s) return;
    const bool combine = tier >= 2 && combiners && combiners[0] <= 4 && combiners[1] <= 4;
    s.host().list7->RSSetShadingRate(D3D12_SHADING_RATE(rate),
                                     combine ? reinterpret_cast<const D3D12_SHADING_RATE_COMBINER*>(combiners) : nullptr);
}

void __stdcall topology(const void* self, uint32_t topology) {
    StateLock s(self);
    if (s) s.state().set_topology(s.host(), topology);
}
void __stdcall viewports(const void* self, uint32_t count, const D3D12_VIEWPORT* viewports) {
    // (Through the draw state, which keeps them for the host list that
    // continues this one after a cut: State::replay.)
    StateLock s(self);
    if (s) s.state().set_viewports(s.host(), viewports, counted(viewports, count));
}
void __stdcall scissors(const void* self, uint32_t count, const D3D12_RECT* rects) {
    StateLock s(self);
    if (s) s.state().set_scissors(s.host(), rects, counted(rects, count));
}
void __stdcall blend_factor(const void* self, const float* factor) {
    // The title passes four floats or null.
    StateLock s(self);
    if (s) s.state().set_blend_factor(s.host(), factor);
}
void __stdcall stencil_ref(const void* self, uint32_t reference) {
    StateLock s(self);
    if (s) s.state().set_stencil_ref(s.host(), reference);
}
void __stdcall depth_bounds(const void* self, float min, float max) {
    StateLock s(self);
    if (s) s.state().set_depth_bounds(s.host(), min, max);
}
void __stdcall quad_mask(const void* self, uint64_t mask) {
    StateLock s(self);
    if (s) s.state().set_quad_mask(mask);
}
void __stdcall heaps(const void* self, uint32_t count, const void* const* heaps) {
    StateLock s(self);
    if (s) s.state().set_heaps(reinterpret_cast<const size_t*>(heaps), counted(heaps, count));
}
void __stdcall compute_table(const void* self, uint32_t slot, uint64_t handle) {
    VICIOUS_GPU_ZONE_FINE("list: table");
    StateLock s(self);
    if (s) s.state().set_table(true, slot, handle);
}
void __stdcall graphics_table(const void* self, uint32_t slot, uint64_t handle) {
    VICIOUS_GPU_ZONE_FINE("list: table");
    StateLock s(self);
    if (s) s.state().set_table(false, slot, handle);
}
void __stdcall compute_constant(const void* self, uint32_t slot, uint32_t value, uint32_t offset) {
    StateLock s(self);
    if (s) s.state().set_constants(true, slot, &value, 1, offset);
}
void __stdcall graphics_constant(const void* self, uint32_t slot, uint32_t value, uint32_t offset) {
    StateLock s(self);
    if (s) s.state().set_constants(false, slot, &value, 1, offset);
}
void __stdcall compute_constants(const void* self, uint32_t slot, uint32_t count, const uint32_t* values,
                                 uint32_t offset) {
    VICIOUS_GPU_ZONE_FINE("list: constants");
    StateLock s(self);
    if (s) s.state().set_constants(true, slot, values, counted(values, count), offset);
}
void __stdcall graphics_constants(const void* self, uint32_t slot, uint32_t count, const uint32_t* values,
                                  uint32_t offset) {
    VICIOUS_GPU_ZONE_FINE("list: constants");
    StateLock s(self);
    if (s) s.state().set_constants(false, slot, values, counted(values, count), offset);
}
// Root constant buffer, shader resource and unordered access views.
void __stdcall compute_view(const void* self, uint32_t slot, uint64_t address) {
    VICIOUS_GPU_ZONE_FINE("list: root view");
#ifdef VICIOUS_DIAGNOSTICS
    mirror::writers_view(true, slot, address, false);
#endif
    StateLock s(self);
    if (s) s.state().set_view(true, slot, address, 0);
}
void __stdcall graphics_view(const void* self, uint32_t slot, uint64_t address) {
    VICIOUS_GPU_ZONE_FINE("list: root view");
#ifdef VICIOUS_DIAGNOSTICS
    mirror::writers_view(false, slot, address, false);
#endif
    StateLock s(self);
    if (s) s.state().set_view(false, slot, address, 0);
}
// The size the engine's setter stored for a root view bound now on this
// thread (rootsize's bound; 0: none, and always 0 on a build without the
// hooks): it goes with the view to the draws that use it. Diagnostics: the
// bind is counted, and with `VICIOUS_WRITERS=1` its binder noted, apart if
// the hooks are in and gave no size.
uint64_t root_size(bool compute, bool uav, uint32_t slot, uint64_t address) {
    uint64_t size = 0;
    const bool sized = vicious_gpu_rootsize_bound(compute ? 1 : 0, uav ? 1 : 0, slot, address, &size) != 0;
#ifdef VICIOUS_DIAGNOSTICS
    const bool sizeless = vicious_gpu_rootsize_is_hooked() != 0 && address != 0 && !sized;
    mirror::writers_view(compute, slot, address, sizeless);
#endif
    return sized ? size : 0;
}
// Root shader resource and unordered access views have entries of their
// own: bound as the views above, with the size the engine has for a shader
// resource view (rootsize).
void __stdcall compute_srv(const void* self, uint32_t slot, uint64_t address) {
    VICIOUS_GPU_ZONE_FINE("list: root view");
    const uint64_t size = root_size(true, false, slot, address);
    StateLock s(self);
    if (s) s.state().set_view(true, slot, address, size);
}
void __stdcall graphics_srv(const void* self, uint32_t slot, uint64_t address) {
    VICIOUS_GPU_ZONE_FINE("list: root view");
    const uint64_t size = root_size(false, false, slot, address);
    StateLock s(self);
    if (s) s.state().set_view(false, slot, address, size);
}
void __stdcall compute_uav(const void* self, uint32_t slot, uint64_t address) {
    VICIOUS_GPU_ZONE_FINE("list: root view");
    const uint64_t size = root_size(true, true, slot, address);
    StateLock s(self);
    if (s) s.state().set_view(true, slot, address, size);
}
void __stdcall graphics_uav(const void* self, uint32_t slot, uint64_t address) {
    VICIOUS_GPU_ZONE_FINE("list: root view");
    const uint64_t size = root_size(false, true, slot, address);
    StateLock s(self);
    if (s) s.state().set_view(false, slot, address, size);
}
// What a state flush of the title's found changed (cpp\app\stateflush.cpp),
// taken together: the calls it stands for lock the state each.
void __stdcall state_flush(const void* self, const vicious_gpu_flush* flush) {
    VICIOUS_GPU_ZONE_FINE("list: state flush");
    const vicious_gpu_flush& f = *flush;
    const bool c = f.compute != 0;
    if (f.pipeline) pipeline::pipeline_bound(f.pipeline);
    StateLock s(self);
    if (!s) return;
    draw::State& state = s.state();
    if (f.pipeline) state.set_pipeline(reinterpret_cast<size_t>(f.pipeline));
    for (const vicious_gpu_flush_table& table : std::span(f.tables, f.tables_n)) {
        if (table.address != 0)
            state.set_table(c, table.parameter, table.address);
        else
            state.bind_table(c, table);
    }
    for (uint32_t i = 0; i < f.shader_n; i++) {
        const uint32_t slot = f.shader_first + i;
        state.set_view(c, slot, f.shader_views[i], root_size(c, false, slot, f.shader_views[i]));
    }
    for (uint32_t i = 0; i < f.storing_n; i++) {
        const uint32_t slot = f.storing_first + i;
        state.set_view(c, slot, f.storing_views[i], root_size(c, true, slot, f.storing_views[i]));
    }
    if (f.constants_n != 0) state.set_constants(c, f.constants_parameter, f.constants, f.constants_n, 0);
}
void __stdcall index_buffer(const void* self, const draw::IndexView* view) {
    VICIOUS_GPU_ZONE_FINE("list: index buffer");
    // The title passes a view or null.
    StateLock s(self);
    if (s) s.state().set_index_buffer(view);
}
void __stdcall vertex_buffers(const void* self, uint32_t start, uint32_t count, const draw::VertexView* views) {
    VICIOUS_GPU_ZONE_FINE("list: vertex buffers");
    StateLock s(self);
    if (!s) return;
    if (!views)
        s.state().clear_vertex_buffers(start, count);
    else
        s.state().set_vertex_buffers(start, views, counted(views, count));
}
// `(count, handles, one range, depth)`: with one range, the handles follow
// the first at the render target view size (128 bytes).
void __stdcall targets(const void* self, uint32_t count, const uint64_t* handles, int32_t one_range,
                       const uint64_t* depth) {
    VICIOUS_GPU_ZONE_FINE("list: targets");
    // A copy of the handles, on the stack up to the eight targets a list
    // sets at most.
    uint64_t fixed[8] = {};
    std::vector<uint64_t> more;
    const uint64_t* given = fixed;
    size_t n = 0;
    if (one_range != 0 && handles) {
        // The title passes the first handle.
        const uint64_t first = *handles;
        n = count;
        uint64_t* into = fixed;
        if (count > 8) {
            more.resize(count);
            into = more.data();
        }
        for (size_t i = 0; i < count; i++) into[i] = first + 128 * i;
        given = into;
    } else {
        n = counted(handles, count);
        if (n > 8) {
            more.assign(handles, handles + n);
            given = more.data();
        } else if (n > 0) {
            std::copy(handles, handles + n, fixed);
        }
    }
    // The title passes a handle or null.
    const uint64_t depth_handle = depth ? *depth : 0;
    StateLock s(self);
    if (s) s.state().set_targets(s.host(), given, n, depth_handle);
}
void __stdcall draw(const void* self, uint32_t vertices, uint32_t instances, uint32_t first, uint32_t first_instance) {
    VICIOUS_GPU_ZONE_FINE("list: draw");
    count_draw();
    draw_on_compute(self);
    StateLock s(self);
    if (s) s.state().draw(s.host(), vertices, instances, first, first_instance);
}
void __stdcall dispatch(const void* self, uint32_t x, uint32_t y, uint32_t z) {
    VICIOUS_GPU_ZONE_FINE("list: dispatch");
    count_dispatch();
    vicious_gpu_queues_title_dispatch(title_kind(self));
    StateLock s(self);
    if (s) s.state().dispatch(s.host(), x, y, z, false);
}
// `DispatchX`; `threads`: x, y and z count threads.
void state_dispatch_x(const void* self, uint32_t x, uint32_t y, uint32_t z, bool threads) {
    count_dispatch();
    vicious_gpu_queues_title_dispatch(title_kind(self));
    StateLock s(self);
    if (s) s.state().dispatch(s.host(), x, y, z, threads);
}
// `DispatchMesh(x, y, z)` (the PC method of List6).
void __stdcall dispatch_mesh(const void* self, uint32_t x, uint32_t y, uint32_t z) {
    VICIOUS_GPU_ZONE_FINE("list: mesh dispatch");
    count_draw();
    draw_on_compute(self);
    StateLock s(self);
    if (s) s.state().dispatch_mesh(s.host(), x, y, z);
}
// `DispatchMeshX(x, flags, indirect arguments, payload)`. One whose group
// counts are in GPU memory (`indirect`, the address of three counts) runs
// as one mesh dispatch through the host's indirect execution
// (State::execute_indirect, the signature of ExecuteIndirect's mesh
// dispatch: kind 10, stride 12); one it cannot run (its counts outside the
// title's buffers, say) is counted with the dropped indirect executions and
// said once.
void __stdcall dispatch_mesh_x(const void* self, uint32_t x, uint64_t, uint64_t indirect, uint64_t) {
    VICIOUS_GPU_ZONE_FINE("list: mesh dispatch");
    count_draw();
    draw_on_compute(self);
    StateLock s(self);
    if (!s) return;
    if (indirect != 0) {
        constexpr uint32_t MESH = 10, STRIDE = 12;
        const bool ran = s.state().execute_indirect(s.host(), MESH, STRIDE, 1, indirect, 0);
        s.state().queried(s.host(), ran);
        VICIOUS_DRAW_ONCE(logf(Level::Info, TARGET, "mesh dispatches: the first indirect one ran={} at={:#x}", ran, indirect));
        if (!ran) {
            indirect_dropped().fetch_add(1, std::memory_order_relaxed);
            VICIOUS_DRAW_ONCE(log(Level::Warn, TARGET, "mesh dispatches: an indirect one could not run (said once)"));
        }
        return;
    }
    s.state().dispatch_mesh(s.host(), x, 1, 1);
}
void __stdcall draw_indexed(const void* self, uint32_t indices, uint32_t instances, uint32_t first, int32_t base,
                            uint32_t first_instance) {
    VICIOUS_GPU_ZONE_FINE("list: draw");
    count_draw();
    draw_on_compute(self);
    StateLock s(self);
    if (s) s.state().draw_indexed(s.host(), indices, instances, first, base, first_instance);
}

void __stdcall set_pipeline(const void* self, const void* pipeline) {
    VICIOUS_GPU_ZONE_FINE("list: set pipeline");
    pipeline::pipeline_bound(pipeline);
    StateLock s(self);
    if (s) s.state().set_pipeline(reinterpret_cast<size_t>(pipeline));
}

// Pipeline syncs `(flags, control, address, size)`: the cache write-back or
// invalidate (vt+0x418 on newer lists) and the wait for earlier work
// (vt+0x420) of the title's setup lists, and one cache action a list after a
// texture is created. The title orders no shader write before a read with a
// sync (it uses barriers). The cache action records nothing (the host's
// barriers make memory visible).
void __stdcall sync_cache(const void* self, uint32_t flags, uint32_t control, uint64_t, uint64_t) {
#ifdef VICIOUS_DIAGNOSTICS
    if (const OwnedHost* h = host_of(self)) commands::barriers_sync_seen(h->view(), true, flags, control, "nothing recorded");
#else
    (void)self;
    (void)flags;
    (void)control;
#endif
}

// The wait for earlier work of the pipeline syncs (sync_cache): a global
// barrier ALL / COMMON to ALL / COMMON (barriers_sync_wait).
void __stdcall sync_wait(const void* self, uint32_t flags, uint32_t control, uint64_t, uint64_t) {
    if (self) list_of(self)->syncs.fetch_add(1, std::memory_order_relaxed);
    if (const OwnedHost* h = host_of(self)) {
#ifdef VICIOUS_DIAGNOSTICS
        commands::barriers_sync_seen(h->view(), false, flags, control, "a global barrier ALL>ALL access COMMON>COMMON");
#endif
        commands::barriers_sync_wait(h->view());
        vicious_gpu_hostlist_six_forget(h->view().host);
#ifdef VICIOUS_DIAGNOSTICS
        commands::barriers_title_ordered_indirect(h->view());
#endif
    }
#ifndef VICIOUS_DIAGNOSTICS
    (void)flags;
    (void)control;
#endif
}

// Newer lists' 0x4a0 `(size, alignment) -> pointer`: memory the list owns
// until it is reset, which the CPU writes and the GPU reads at the same
// address; null on failure. The title's BVH builder puts its instance
// descriptions and its per-geometry records there and binds them as root
// views (and wrote through our old E_NOTIMPL as a pointer). The block is
// ours, from our heap: the list's state is told its range, and a root view
// bound inside it takes the block's bytes (State::upload_block).
uint8_t* __stdcall allocate_upload(const void* self, uint32_t size, uint32_t alignment) {
    VICIOUS_GPU_ZONE_FINE("list: allocate upload");
    // (both 32 bits wide: the upper halves of their registers are not the
    // title's)
    const uint64_t bytes = size;
    const size_t align = std::max<size_t>(alignment, 16);
    const size_t len = size_t(bytes) + align;
    if (!self || (align & (align - 1)) != 0) return nullptr;
    std::vector<uint8_t> block(len, 0);
    uint8_t* const start = block.data();
    const size_t skew = reinterpret_cast<uintptr_t>(start) & (align - 1);
    // The offset is below `align`, so `size` bytes fit after it.
    uint8_t* const at = start + (skew ? align - skew : 0);
    List& list = *list_of(self);
    {
        // Moving the vector keeps its heap block where it is.
        std::lock_guard<std::mutex> lock(list.uploads_lock);
        list.uploads.push_back(std::move(block));
    }
    StateLock s(self);
    if (s) s.state().upload_block(reinterpret_cast<uint64_t>(at), bytes);
    return at;
}

// Draw state the host has no use for (root signatures: ours come with the
// pipeline; depth order hints): any arguments, nothing
// returned.
void __stdcall ignored_state(const void*) {}

// `DriverHintX(feature, value)`: no hints for the host.
uint64_t __stdcall driver_hint(const void*, uint64_t, uint64_t) { return 0; }

#ifdef VICIOUS_DIAGNOSTICS
// `DispatchX` calls since the last report line, by the value of their flags.
struct DispatchXCalls {
    std::mutex lock;
    std::map<uint32_t, uint64_t> by;
};
DispatchXCalls& dispatch_x_calls() {
    static DispatchXCalls* const it = new DispatchXCalls();
    return *it;
}
// Of the `DispatchX` calls with USE_THREAD_DIMENSIONS that reached the host
// since the last report line: the threads they asked for and the groups
// dispatched for them.
std::atomic<uint64_t> DISPATCH_X_RUN[2] = {};
#endif

// `COMPUTE_DISPATCH_INITIATOR.USE_THREAD_DIMENSIONS` in `DispatchX`'s flags:
// x, y and z count threads, not thread groups; such a dispatch runs the
// groups that hold the threads it counts.
constexpr uint32_t USE_THREAD_DIMENSIONS = 1u << 5;

// `DispatchX(x, y, z, flags)`: a dispatch with the hardware's
// `COMPUTE_DISPATCH_INITIATOR` bits in `flags` (the ray-tracing builder
// dispatches this way). Of them USE_THREAD_DIMENSIONS is followed; bit 15,
// waves of 32 lanes, is the program's own.
void __stdcall dispatch_x(const void* self, uint32_t x, uint32_t y, uint32_t z, uint32_t flags) {
    VICIOUS_GPU_ZONE_FINE("list: dispatch");
#ifdef VICIOUS_DIAGNOSTICS
    {
        auto& c = dispatch_x_calls();
        std::lock_guard<std::mutex> lock(c.lock);
        c.by[flags] += 1;
    }
#endif
    state_dispatch_x(self, x, y, z, (flags & USE_THREAD_DIMENSIONS) != 0);
}

// Where the title called from, the nearest first: the return addresses
// outside this program.
__declspec(noinline) std::string called_from() {
    void* frames[24];
    const USHORT n = RtlCaptureStackBackTrace(1, ULONG(std::size(frames)), frames, nullptr);
    HMODULE ours = GetModuleHandleW(nullptr);
    std::string out;
    for (USHORT i = 0; i < n; i++) {
        HMODULE module = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           static_cast<LPCWSTR>(frames[i]), &module);
        if (module == ours) continue;
        std::format_to(std::back_inserter(out), "{}{:#x}", out.empty() ? "" : " < ", reinterpret_cast<uintptr_t>(frames[i]));
    }
    return out;
}

// `ExecuteIndirect(signature, max count, arguments, offset, count buffer,
// offset)`. The title's signatures (title+0x2479466) hold one argument each:
// draw (stride 16), indexed draw (20), dispatch (12), mesh dispatch (12), and
// the console's single-pass dispatch, type 105 (stride 12: the three group
// counts; its flags live in the signature, the title passes none), run as a
// plain dispatch. They run through the host's indirect execution
// (State::execute_indirect).
// shortcut: signatures that change root arguments are dropped (logged once
// per signature).
void __stdcall execute_indirect(const void* self, const void* signature, uint32_t max, const void* arguments,
                                uint64_t offset, const void* count, uint64_t count_offset) {
    VICIOUS_GPU_ZONE_FINE("list: ExecuteIndirect");
    count_draw();
    uint32_t stride = 0;
    size_t n = 0;
    const uint32_t* args = vicious_gpu_signature_layout(signature, &stride, &n);
    if (!args) return;
    auto bytes_of = [](const void* r) { return resource::resource_buffer_bytes(static_cast<const Object*>(r)); };
    std::optional<uint64_t> address, counter;
    if (auto b = bytes_of(arguments)) address = reinterpret_cast<uint64_t>(b->first) + offset;
    if (auto b = bytes_of(count)) counter = reinterpret_cast<uint64_t>(b->first) + count_offset;
    bool ran = false;
    if (n == 1 && address && (!count || counter)) {
        constexpr uint32_t DISPATCH = 2;
        constexpr uint32_t DISPATCH_SINGLE = 105;
        const uint32_t kind = args[0] == DISPATCH_SINGLE ? DISPATCH : args[0];
        StateLock s(self);
        if (s) {
            ran = s.state().execute_indirect(s.host(), kind, stride, max, *address, counter.value_or(0));
            if (kind != DISPATCH) s.state().queried(s.host(), ran);
        }
    }
    auto args_text = [&] {
        std::string text = "[";
        for (size_t i = 0; i < n; i++)
            text += std::format("{}[{}, {}, {}, {}]", i ? ", " : "", args[4 * i], args[4 * i + 1], args[4 * i + 2],
                                args[4 * i + 3]);
        return text + "]";
    };
#ifdef VICIOUS_DIAGNOSTICS
    if (!(n == 1 && address && (!count || counter)))
        pipeline::pipeline_note_why_of(nullptr, std::format("indirect signature {}: arguments in a buffer {}, count in "
                                                            "a buffer {}",
                                                            args_text(), address.has_value(), !count || counter));
    if (n != 1 || !address || (count && !counter))
        diag::indirect_left_out(args[0], "signature " + args_text(), n != 1 ? "a signature of more than one argument" : !address ? "arguments in no buffer" : "count in no buffer");
#endif
    if (ran) return;
    indirect_dropped().fetch_add(1, std::memory_order_relaxed);
    static std::mutex seen_lock;
    static std::vector<const void*> seen;
    std::lock_guard<std::mutex> lock(seen_lock);
    if (std::find(seen.begin(), seen.end(), signature) == seen.end()) {
        seen.push_back(signature);
        logf(Level::Warn, TARGET,
             "indirect execution: dropped (said once per signature) stride={} args={} max={} address={} counted={} "
             "called from {}",
             stride, args_text(), max, address ? std::format("Some(\"{:#x}\")", *address) : std::string("None"),
             count != nullptr, called_from());
    }
}

// The 32-bit form is handed a mask behind its reference: the value's bits in it
// are compared. One that is not all ones is said.
void __stdcall wait_value(const void* self, uint64_t address, uint32_t comparison, uint32_t reference, uint32_t mask) {
    static std::atomic<uint32_t> said{0};
    if (mask != UINT32_MAX && said.fetch_add(1, std::memory_order_relaxed) < 8)
        logf(Level::Warn, TARGET,
             "command lists: a 32-bit wait with a mask that is not all ones (the first 8 said) address={:#x} "
             "comparison={} reference={:#x} mask={:#x} called from {}",
             address, comparison, reference, mask, called_from());
    wait_for(self, address, comparison, reference, false, mask);
}
void __stdcall wait_value64(const void* self, uint64_t address, uint32_t comparison, uint64_t reference) {
    wait_for(self, address, comparison, reference, true);
}

// The list methods by their slot in older titles' lists (the 2020-era
// layout): IUnknown 3, object 4, device child 1, list 1, graphics list 96
// (59 as on PC, then console ones), then versions 1-6 (6 + 1 + 1 + 11 + 3 +
// 13): 140 slots. Then the rest, kept apart only to stay readable.
struct Slot {
    size_t at;
    const void* method;
};
template <typename F>
constexpr Slot slot(size_t at, F f) {
    return Slot{at, reinterpret_cast<const void*>(f)};
}

// Newer titles' lists have two more methods in the console part of the base
// list, after the clears (0x198/0x1a0 as before) and before ExecuteIndirect,
// which moved from 0x1d8 to 0x1e8: every slot from 0x1d8 on is two later
// (taken here as starting exactly at 0x1d8). Inferred from the title's call
// shapes: ExecuteIndirect 0x1e8, bottom-of-pipe writes 0x238/0x240, waits
// 0x248/0x250, depth bounds 0x230, shading rate 0x3f0/0x400, syncs
// 0x418/0x420, ResetX 0x458 (asserts on failure).
constexpr size_t newer_slot(size_t at) { return at >= 59 ? at + 2 : at; }

// Each method timed by its group for the call times (VICIOUS_CALL_TIMES).
namespace ct = core::calltimes;

struct ListTable {
    const void* slots[160];
    explicit ListTable(bool newer) {
        Table<160> base(resource::LIST, true);
        std::copy(std::begin(base.slots), std::end(base.slots), slots);
        const Slot methods[] = {
            slot(0, &list_query),
            slot(2, &list_release),
            slot(8, &list_type),                // 0x40
            slot(9, ct::method<&close, ct::Group::ListOther>()),                    // 0x48
            slot(10, ct::method<&reset, ct::Group::ListOther>()),                   // 0x50
            slot(12, ct::method<&draw, ct::Group::Record>()),                    // 0x60 instanced
            slot(13, ct::method<&draw_indexed, ct::Group::Record>()),            // 0x68 indexed
            slot(14, ct::method<&dispatch, ct::Group::Record>()),                // 0x70
            slot(15, ct::method<&copy_buffer_region, ct::Group::ListOther>()),      // 0x78
            slot(16, ct::method<&copy_texture_region, ct::Group::ListOther>()),     // 0x80
            slot(17, ct::method<&copy_resource, ct::Group::ListOther>()),           // 0x88
            slot(19, ct::method<&resolve, ct::Group::ListOther>()),                 // 0x98
            slot(20, ct::method<&topology, ct::Group::Record>()),                // 0xa0
            slot(21, ct::method<&viewports, ct::Group::Record>()),               // 0xa8
            slot(22, ct::method<&scissors, ct::Group::Record>()),                // 0xb0
            slot(23, ct::method<&blend_factor, ct::Group::Record>()),            // 0xb8
            slot(24, ct::method<&stencil_ref, ct::Group::Record>()),             // 0xc0
            slot(25, ct::method<&set_pipeline, ct::Group::Record>()),            // 0xc8
            slot(26, ct::method<&barrier, ct::Group::ListOther>()),                 // 0xd0
            slot(32, ct::method<&heaps, ct::Group::Record>()),                   // 0x100
            slot(33, ct::method<&ignored_state, ct::Group::Record>()),           // 0x108 compute root signature
            slot(34, ct::method<&ignored_state, ct::Group::Record>()),           // 0x110 graphics root signature
            slot(35, ct::method<&compute_table, ct::Group::Record>()),           // 0x118
            slot(36, ct::method<&graphics_table, ct::Group::Record>()),          // 0x120
            slot(37, ct::method<&compute_constant, ct::Group::Record>()),        // 0x128
            slot(38, ct::method<&graphics_constant, ct::Group::Record>()),       // 0x130
            slot(39, ct::method<&compute_constants, ct::Group::Record>()),       // 0x138
            slot(40, ct::method<&graphics_constants, ct::Group::Record>()),      // 0x140
            slot(41, ct::method<&compute_view, ct::Group::Record>()),            // 0x148 CBV
            slot(42, ct::method<&graphics_view, ct::Group::Record>()),           // 0x150 CBV
            slot(43, ct::method<&compute_srv, ct::Group::Record>()),             // 0x158 SRV
            slot(44, ct::method<&graphics_srv, ct::Group::Record>()),            // 0x160 SRV
            slot(45, ct::method<&compute_uav, ct::Group::Record>()),             // 0x168 UAV
            slot(46, ct::method<&graphics_uav, ct::Group::Record>()),            // 0x170 UAV
            slot(47, ct::method<&index_buffer, ct::Group::Record>()),            // 0x178
            slot(48, ct::method<&vertex_buffers, ct::Group::Record>()),          // 0x180
            slot(50, ct::method<&targets, ct::Group::Record>()),                 // 0x190
            slot(51, ct::method<&clear_dsv, ct::Group::ListOther>()),               // 0x198
            slot(52, ct::method<&clear_rtv, ct::Group::ListOther>()),               // 0x1a0
            slot(59, ct::method<&execute_indirect, ct::Group::Record>()),        // 0x1d8 indirect
            slot(60, ct::method<&copy_memory, ct::Group::ListOther>()),             // 0x1e0
            slot(68, ct::method<&depth_bounds, ct::Group::Record>()),            // 0x220 depth bounds
            slot(69, ct::method<&write32, ct::Group::ListOther>()),                 // 0x228
            slot(70, ct::method<&write64, ct::Group::ListOther>()),                 // 0x230
            slot(71, ct::method<&wait_value, ct::Group::ListOther>()),              // 0x238, 32 bits
            slot(72, ct::method<&wait_value64, ct::Group::ListOther>()),            // 0x240, 64 bits
            slot(73, ct::method<&ignored_state, ct::Group::Record>()),           // 0x248 pixel shader depth order
            slot(83, ct::method<&copy_texture_region_x, ct::Group::ListOther>()),   // 0x298
            slot(84, ct::method<&copy_resource_x, ct::Group::ListOther>()),         // 0x2a0
            slot(124, ct::method<&shading_rate, ct::Group::Record>()),           // 0x3e0 shading rate
            slot(127, ct::method<&dispatch_mesh, ct::Group::Record>()),          // 0x3f8 mesh dispatch
            slot(28, ct::method<&begin_query, ct::Group::ListOther>()),             // 0xe0 BeginQuery
            slot(29, ct::method<&end_query, ct::Group::ListOther>()),               // 0xe8 EndQuery
            slot(30, ct::method<&resolve_queries, ct::Group::ListOther>()),         // 0xf0
            slot(78, ct::method<&dispatch_x, ct::Group::Record>()),              // 0x270
            slot(98, ct::method<&dispatch_mesh_x, ct::Group::Record>()),         // 0x310
            slot(99, ct::method<&driver_hint, ct::Group::Record>()),             // 0x318
            // Pipeline syncs, 0x408 and 0x410 (0x418 and 0x420 on newer
            // lists): a cache action, a wait for earlier work.
            slot(129, ct::method<&sync_cache, ct::Group::ListOther>()),
            slot(130, ct::method<&sync_wait, ct::Group::ListOther>()),
            slot(137, ct::method<&reset_x, ct::Group::ListOther>()),                // 0x448
        };
        for (const Slot& m : methods) slots[newer ? newer_slot(m.at) : m.at] = m.method;
        if (!newer) return;
        // Methods only newer titles' lists have. 0x490: the enhanced barrier
        // `(group count, groups)`, with 16-byte groups `(type, count,
        // barriers)` and 40-byte buffer barriers (title+0x95e0 builds them).
        // 0x470 `(u64)`: the quad sample mask, sixteen bits of sample enables
        // for each pixel of a 2 x 2 quad, in place of the pipeline's sample
        // mask until the next pipeline set; the title sends it from its state
        // flush before a draw, and fades entities and cross-fades levels of
        // detail with it. Kept by the draw state (State::set_quad_mask), which
        // draws with a pipeline's variant that kills the pixels it leaves out.
        slots[142] = reinterpret_cast<const void*>(ct::method<&quad_mask, ct::Group::Record>());
        slots[146] = reinterpret_cast<const void*>(ct::method<&barrier_groups, ct::Group::ListOther>());
        slots[148] = reinterpret_cast<const void*>(ct::method<&allocate_upload, ct::Group::Record>());
    }
};

}  // namespace

// Every slot up to the limit exists and logs, for the methods newer titles
// add.
const void* const* list_table(bool newer) {
    static const ListTable older(false), newer_table(true);
    return newer ? newer_table.slots : older.slots;
}

}  // namespace vicious::gpu::list

extern "C" {

void vicious_gpu_list_flush(const void* list, const vicious_gpu_flush* flush) {
    using namespace vicious;
    static const auto run = core::calltimes::method<&gpu::list::state_flush, core::calltimes::Group::Record>();
    run(list, flush);
}

void vicious_gpu_list_note_dispatch_x(uint64_t threads, uint64_t groups) {
#ifdef VICIOUS_DIAGNOSTICS
    vicious::gpu::list::DISPATCH_X_RUN[0].fetch_add(threads, std::memory_order_relaxed);
    vicious::gpu::list::DISPATCH_X_RUN[1].fetch_add(groups, std::memory_order_relaxed);
#else
    (void)threads;
    (void)groups;
#endif
}

// The report's line of `DispatchX` calls by flags.
void vicious_gpu_list_dispatch_x_line(double frames) {
#ifdef VICIOUS_DIAGNOSTICS
    using namespace vicious::gpu;
    using namespace vicious::gpu::list;
    std::map<uint32_t, uint64_t> by;
    {
        auto& c = dispatch_x_calls();
        std::lock_guard<std::mutex> lock(c.lock);
        by.swap(c.by);
    }
    std::string text;
    for (const auto& [flags, n] : by) text += std::format("{}{:#x}: {:.1f}", text.empty() ? "" : ", ", flags, double(n) / frames);
    const double threads = double(DISPATCH_X_RUN[0].exchange(0, std::memory_order_relaxed)) / frames;
    const double groups = double(DISPATCH_X_RUN[1].exchange(0, std::memory_order_relaxed)) / frames;
    logf(Level::Debug, TARGET,
         "  DispatchX calls per frame by their flags: [{}]; those with bit 5 (x y z count threads) that ran asked for "
         "{:.1f} threads and {:.1f} groups were dispatched (each count divided by the program's group size, rounded up)",
         text, threads, groups);
#else
    (void)frames;
#endif
}

}  // extern "C"

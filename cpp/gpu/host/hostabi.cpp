// The host's C face: the C names the rest of cpp\ calls the host by
// (`vicious_gpu_hostdev_*` for the device, `vicious_gpu_hostlist_*` for its
// lists, and older `vicious_gpu_*` names). A host list crosses as the C++
// object's address.
#include "gpu/host/host.h"

#include <algorithm>
#include <memory>

#include "bridge/gpu.h"
#include "bridge/gpudescriptor.h"
#include "bridge/gpudraw.h"
#include "bridge/gpudrawtables.h"
#include "bridge/gpuhost.h"
#include "bridge/gpulist.h"
#include "bridge/gpumem.h"
#include "bridge/gpumirror.h"
#include "bridge/gpupipeline.h"
#include "bridge/gpuqueue.h"
#include "bridge/gpurender.h"
#include "bridge/gpuresource.h"
#include "bridge/gpustall.h"
#include "bridge/gputitlelist.h"
#include "gpu/host/sendcut.h"
#include "gpu/host/sidecar.h"
#include "gpu/list/list.h"

using namespace vicious::gpu;
using namespace vicious::gpu::host;

namespace {

const HostList* hl(const void* list) { return static_cast<const HostList*>(list); }

const Host* the_host() { return vicious::gpu::host::host(); }

Pool pool_at(size_t pool) { return Pool(pool); }

// A COM pointer handed over with its count (the caller's to release).
template <typename T>
void* out(Com<T> c) {
    return c.detach();
}

// A COM pointer borrowed from the caller, counted again for keeping.
template <typename T>
Com<T> counted(void* p) {
    return Com<T>::share(static_cast<T*>(p));
}

void* mapped_out(std::optional<std::pair<Com<ID3D12Resource>, uint8_t*>> made, uint8_t** data) {
    if (!made) return nullptr;
    *data = made->second;
    return made->first.detach();
}

std::string text_of(const void* text, size_t len) {
    return std::string(static_cast<const char*>(text), len);
}

// The text a C maker gives, as a host list's note takes it.
std::string text_from(vicious_gpu_text_maker make, void* ctx) {
    std::string text;
    make(
        ctx,
        [](void* c, const uint8_t* t, size_t n) { static_cast<std::string*>(c)->append(reinterpret_cast<const char*>(t), n); },
        &text);
    return text;
}

// A C callback pair as a host object: `f(ctx)` at its drop.
struct CallAtDrop {
    void (*f)(void*) = nullptr;
    void* ctx = nullptr;
    CallAtDrop(void (*f_)(void*), void* c) : f(f_), ctx(c) {}
    CallAtDrop(CallAtDrop&& o) noexcept : f(std::exchange(o.f, nullptr)), ctx(o.ctx) {}
    CallAtDrop& operator=(CallAtDrop&&) = delete;
    ~CallAtDrop() {
        if (f) f(ctx);
    }
};

// C work with its context, run as often as asked, its context let go
// (`drop`) with the last copy of the closure.
std::function<void()> c_work(void (*work)(void*), void* ctx, void (*drop)(void*)) {
    std::shared_ptr<void> held(ctx, [drop](void* c) {
        if (drop) drop(c);
    });
    return [work, held] { work(held.get()); };
}

StepFrom step_from(uint32_t from) { return StepFrom(std::min<uint32_t>(from, uint32_t(StepFrom::CopyMemory))); }

}  // namespace

// ---- the host device ----

int32_t vicious_gpu_host_late(void) { return late() ? 1 : 0; }
void vicious_gpu_host_settle_for_fence(void) { settle_for_fence(); }
void* vicious_gpu_host_device(void) {
    const Host* h = the_host();
    return h ? h->device.get() : nullptr;
}
int32_t vicious_gpu_host_present(void) { return the_host() ? 1 : 0; }
int32_t vicious_gpu_host_card_ready(void) {
    const Host* h = the_host();
    return h && h->card_ready() ? 1 : 0;
}
int32_t vicious_gpu_host_mesh_shaders(void) {
    const Host* h = the_host();
    return h && h->mesh_shaders() ? 1 : 0;
}
int32_t vicious_gpu_host_depth_bounds(void) {
    const Host* h = the_host();
    return h && h->depth_bounds() ? 1 : 0;
}
int32_t vicious_gpu_host_depth_offset_on_list(void) {
    const Host* h = the_host();
    return h && h->depth_offset_on_list() ? 1 : 0;
}
void vicious_gpu_host_log_messages(void) {
    if (const Host* h = the_host()) (void)h->log_messages();
}
int32_t vicious_gpu_formatviews_casting(void** device, int32_t* relaxed, int32_t* device10) {
    const Host* h = the_host();
    if (!h) return 0;
    const auto [d, r, d10] = h->format_casting();
    *device = d;
    *relaxed = r ? 1 : 0;
    *device10 = d10 ? 1 : 0;
    return 1;
}
int32_t vicious_gpu_queue_clock(size_t queue, uint64_t* now, uint64_t* hz) {
    const Host* h = the_host();
    if (!h) return 0;
    const auto clock = h->queue_clock(queue);
    if (!clock) return 0;
    *now = clock->first;
    *hz = clock->second;
    return 1;
}
int32_t vicious_gpu_queue_clocks(size_t queue, uint64_t* now, uint64_t* pc, uint64_t* hz) {
    const Host* h = the_host();
    if (!h) return 0;
    const auto clock = h->queue_clock(queue, pc);
    if (!clock) return 0;
    *now = clock->first;
    *hz = clock->second;
    return 1;
}
void vicious_gpu_tiles_send(int32_t unmap, void (*f)(void* queue, void* ctx), void* ctx) {
    if (const Host* h = the_host()) h->tiles_send(unmap != 0, f, ctx);
}
void vicious_gpu_host_copy_up(uint64_t number, const vicious_gpu_copy_up* copies, size_t n) {
    const Host* h = the_host();
    if (!h) return;
    std::vector<CopyUp> ups;
    if (copies) {
        ups.reserve(n);
        for (size_t i = 0; i < n; i++) {
            const vicious_gpu_copy_up& c = copies[i];
            if (!c.to || !c.from) continue;
            ups.push_back(CopyUp{CopyClass(std::min<size_t>(c.cls, size_t(CopyClass::Pieces))),
                                 static_cast<ID3D12Resource*>(c.to), static_cast<ID3D12Resource*>(c.from), c.offset,
                                 c.at, c.len});
        }
    }
    if (!ups.empty() && !h->fresh_up(number, std::move(ups))) fail("no list for the graphics heap's bytes");
}
int32_t vicious_gpu_host_tiles_home(uint64_t number, const vicious_gpu_copy_up* copies, size_t n) {
    const Host* h = the_host();
    if (!h || !copies || n == 0) return 0;
    std::vector<CopyUp> all;
    all.reserve(n);
    for (size_t i = 0; i < n; i++) {
        const vicious_gpu_copy_up& c = copies[i];
        all.push_back(CopyUp{CopyClass::Pieces, static_cast<ID3D12Resource*>(c.to), static_cast<ID3D12Resource*>(c.from), c.offset, c.at, c.len});
    }
    return h->tiles_home(number, all) ? 1 : 0;
}
uint64_t vicious_gpu_host_rtv(uint32_t slot, void* resource, const void* desc, uint64_t list) {
    const Host* h = the_host();
    if (!h) return 0;
    return h->rtv(slot, static_cast<ID3D12Resource*>(resource), static_cast<const D3D12_RENDER_TARGET_VIEW_DESC*>(desc),
                  list)
        .ptr;
}
uint64_t vicious_gpu_host_dsv(void* resource, const void* desc, uint64_t list) {
    const Host* h = the_host();
    if (!h || !resource) return 0;
    return h->dsv(static_cast<ID3D12Resource*>(resource), static_cast<const D3D12_DEPTH_STENCIL_VIEW_DESC*>(desc), list)
        .ptr;
}
size_t vicious_gpu_planes_target(const void* h, void* back) {
    return static_cast<const Host*>(h)->rtv(0, static_cast<ID3D12Resource*>(back), nullptr).ptr;
}

// ---- buffers ----

int32_t vicious_gpu_upload_buffer(size_t pool, uint64_t size, void** buffer, uint8_t** data) {
    const Host* h = the_host();
    if (!h) return 0;
    auto made = h->upload_buffer(pool_at(pool), size);
    if (!made) return 0;
    *buffer = made->first.detach();
    *data = made->second;
    return 1;
}
void* vicious_gpu_host_uav_buffer(uint32_t pool, uint64_t size) {
    const Host* h = the_host();
    return h ? out(h->uav_buffer(pool_at(pool), size)) : nullptr;
}
void* vicious_gpu_host_uav_piece(uint32_t pool, uint64_t size) {
    const Host* h = the_host();
    return h ? out(h->uav_piece(pool_at(pool), size)) : nullptr;
}
void* vicious_gpu_host_uav_buffer_from(void* heap, uint64_t offset, uint64_t size) {
    const Host* h = the_host();
    if (!h || !heap) return nullptr;
    return out(h->uav_buffer_from(static_cast<ID3D12Heap*>(heap), offset, size));
}
void* vicious_gpu_host_uav_buffer_from_tight(void* heap, uint64_t offset, uint64_t size) {
    const Host* h = the_host();
    if (!h || !heap) return nullptr;
    return out(h->uav_buffer_from(static_cast<ID3D12Heap*>(heap), offset, size, true));
}
void* vicious_gpu_host_uav_buffer_in_heap(uint32_t pool, uint64_t size, uint64_t lead, void** heap) {
    const Host* h = the_host();
    if (!h) return nullptr;
    auto made = h->uav_buffer_in_heap(pool_at(pool), size, lead);
    if (!made) return nullptr;
    *heap = made->second.detach();
    return made->first.detach();
}
void* vicious_gpu_host_mapped_buffer_in_heap(uint32_t pool, uint64_t size, uint64_t lead, void** heap,
                                                  uint8_t** data) {
    const Host* h = the_host();
    if (!h) return nullptr;
    auto made = h->mapped_buffer_in_heap(pool_at(pool), size, lead);
    if (!made) return nullptr;
    *heap = made->heap.detach();
    *data = made->data;
    return made->buffer.detach();
}
int32_t vicious_gpu_host_gpu_upload_heaps(void) {
    return std::min(gpu_upload_heaps_.load(std::memory_order_acquire), 1);
}
void* vicious_gpu_host_shared_buffer(uint32_t pool, uint64_t size, uint8_t** data) {
    const Host* h = the_host();
    return h ? mapped_out(h->shared_buffer(pool_at(pool), size), data) : nullptr;
}
void* vicious_gpu_host_card_mapped_buffer(uint32_t pool, uint64_t size, int32_t uav, uint8_t** data) {
    const Host* h = the_host();
    return h ? mapped_out(h->card_mapped_buffer_as(pool_at(pool), size, uav != 0), data) : nullptr;
}
void* vicious_gpu_host_table_buffer(uint32_t pool, uint64_t size, uint8_t** data) {
    if (void* made = vicious_gpu_host_card_mapped_buffer(pool, size, 0, data)) return made;
    const Host* h = the_host();
    return h ? window_buffer(h->device.get(), size, data).detach() : nullptr;
}
void* vicious_gpu_host_upload_buffer(uint32_t pool, uint64_t size, uint8_t** data) {
    const Host* h = the_host();
    return h ? mapped_out(h->upload_buffer(pool_at(pool), size), data) : nullptr;
}
void* vicious_gpu_host_read_back_buffer(uint64_t len) {
    const Host* h = the_host();
    return h ? out(h->read_back_buffer(Pool::ReadBack, len)) : nullptr;
}
void vicious_gpu_host_note_buffer(const char* text, size_t len, void* resource, uint64_t size) {
    if (!resource) return;
    note_buffer(std::string_view(text, len), static_cast<ID3D12Resource*>(resource), size);
}
void vicious_gpu_host_heap_kind(void* resource, vicious_gpu_text_sink sink, void* ctx) {
#ifdef VICIOUS_DIAGNOSTICS
    if (!resource) return;
    const std::string text = heap_kind(static_cast<ID3D12Resource*>(resource));
    sink(ctx, reinterpret_cast<const uint8_t*>(text.data()), text.size());
#else
    (void)resource, (void)sink, (void)ctx;
#endif
}

// ---- the card's memory ----

int32_t vicious_gpu_video_memory(uint64_t o[4]) {
    const Host* h = the_host();
    const auto v = h ? h->video_memory() : std::nullopt;
    if (!v) return 0;
    std::copy(v->begin(), v->end(), o);
    return 1;
}
int32_t vicious_gpu_video_memory_groups(uint64_t o[8]) {
    const Host* h = the_host();
    const auto v = h ? h->video_memory_groups() : std::nullopt;
    if (!v) return 0;
    std::copy((*v)[0].begin(), (*v)[0].end(), o);
    std::copy((*v)[1].begin(), (*v)[1].end(), o + 4);
    return 1;
}
void vicious_gpu_log_video_memory(void) {
    if (const Host* h = the_host()) h->log_video_memory("with the memory line");
}
void vicious_gpu_log_video_memory_at(const uint8_t* what, size_t len) {
    if (const Host* h = the_host()) h->log_video_memory(std::string_view(reinterpret_cast<const char*>(what), len));
}

// ---- retiring, names, failure, the clock ----

void vicious_gpu_retire_with(void (*f)(void* ctx), void* ctx) { retire(CallAtDrop(f, ctx)); }
void vicious_gpu_retire_resource(void* resource) {
    retire_resource(static_cast<ID3D12Resource*>(resource));
}
void vicious_gpu_retire_with_as(uint32_t kind, uint64_t bytes, void (*f)(void* ctx), void* ctx) {
    retire_as(kind <= 4 ? Retiring(kind) : Retiring::Other, bytes, CallAtDrop(f, ctx));
}
void vicious_gpu_retire_resource_as(uint64_t bytes, void* resource) {
    if (!resource) return;
    retire_as(Retiring::PlacedTexture, bytes, Com<ID3D12Resource>(static_cast<ID3D12Resource*>(resource)));
}
void vicious_gpu_name(void* object, const char* text, size_t len) {
    if (!object) return;
    name(static_cast<IUnknown*>(object), [&] { return text_of(text, len); });
}
void vicious_gpu_fail(const char* text, size_t len) { fail(text_of(text, len)); }
uint64_t vicious_gpu_finished(void) { return finished(); }
uint64_t vicious_gpu_started(void) { return started(); }
void vicious_gpu_host_trail(const uint8_t* text, size_t len) {
    std::string t = text_of(text, len);
    trail([&] { return std::move(t); });
}
uint64_t vicious_gpu_host_now_ms(void) { return now_ms(); }
uint64_t vicious_gpu_host_ram_idle_ms(void) { return ram_idle_ms(available_physical_ram()); }
uint64_t vicious_gpu_host_retired_waiting(void) { return retired_waiting(); }
uint64_t vicious_gpu_host_textures_leaving(void) { return textures_leaving(); }
void vicious_gpu_host_held_for_lists(uint64_t out[5]) {
    const HeldForLists h = held_for_lists();
    out[0] = h.now;
    out[1] = h.bytes;
    out[2] = h.peak;
    out[3] = h.total;
    out[4] = h.total_bytes;
}
uint64_t vicious_gpu_host_private_resident(void) { return private_resident(); }
uint64_t vicious_gpu_moment(void) { return moment(); }
void vicious_gpu_layer_thread_starts(void) { frame_thread(); }
uint32_t vicious_gpu_host_stamps(void) {
#ifdef VICIOUS_DIAGNOSTICS
    return STAMPS;
#else
    return 0;
#endif
}
void vicious_gpu_host_tick(void) {
    try {
        tick();
    } catch (...) {
    }
}
int32_t vicious_gpu_host_markers(void) { return dred_on() ? 1 : 0; }
void vicious_gpu_host_log_removal_context(void) { log_removal_context(); }
void vicious_gpu_host_submitting_now(vicious_gpu_bytes_sink sink, void* ctx) {
    const std::string text = submitting_now();
    sink(ctx, reinterpret_cast<const uint8_t*>(text.data()), text.size());
}
void vicious_gpu_card_constants_add(size_t which) {
#ifdef VICIOUS_DIAGNOSTICS
    if (which < std::size(CARD_CONSTANTS)) CARD_CONSTANTS[which].fetch_add(1, std::memory_order_relaxed);
#else
    (void)which;
#endif
}
void vicious_gpu_constants_in_place_add(void) {
#ifdef VICIOUS_DIAGNOSTICS
    CONSTANTS_IN_PLACE.fetch_add(1, std::memory_order_relaxed);
#endif
}
int32_t vicious_gpu_flights_write(size_t from, size_t to) { return flights_write(from, to) ? 1 : 0; }

// ---- textures ----

void vicious_gpu_resource_note_texture(uint32_t what, void* texture) {
    static constexpr std::string_view WHAT[3] = {"texture", "placed texture", "depth twin"};
    if (!texture) return;
    note_texture(what < 3 ? WHAT[what] : WHAT[0], static_cast<ID3D12Resource*>(texture));
}
uint32_t vicious_gpu_resource_texture_state(uint32_t flags, uint32_t state) {
    return legal_for(flags, texture_state(state));
}
int32_t vicious_gpu_texture_timing_run(void) {
#ifdef VICIOUS_DIAGNOSTICS
    return timing_run() ? 1 : 0;
#else
    return 0;
#endif
}
int32_t vicious_gpu_object_names_on(void) { return names_on() ? 1 : 0; }
int32_t vicious_gpu_planes_compile(const char* source, size_t len, const char* entry, const char* target,
                                        void (*sink)(void* ctx, const uint8_t* bytes, size_t len), void* ctx,
                                        int32_t* error) {
    auto made = compile(std::string_view(source, len), entry, target);
    if (auto* code = std::get_if<std::vector<uint8_t>>(&made)) {
        sink(ctx, code->data(), code->size());
        return 1;
    }
    *error = std::get<HostError>(made).code;
    return 0;
}
void vicious_gpu_shown_after_let_go(void* texture, uint32_t slot, const uint8_t* by, size_t by_len) {
#ifdef VICIOUS_DIAGNOSTICS
    if (!texture) return;
    shown_after_let_go(static_cast<ID3D12Resource*>(texture), slot,
                       std::string_view(reinterpret_cast<const char*>(by), by_len));
#else
    (void)texture, (void)slot, (void)by, (void)by_len;
#endif
}
void vicious_gpu_let_go_at_null(void* texture, uint32_t slot, uint64_t handle, const uint8_t* showed,
                                     size_t showed_len,
                                     void (*others)(void* ctx, size_t* n, uint32_t* first, size_t* first_n),
                                     void* ctx) {
#ifdef VICIOUS_DIAGNOSTICS
    if (!texture) return;
    let_go_at_null(static_cast<ID3D12Resource*>(texture), slot, handle,
                   std::string_view(reinterpret_cast<const char*>(showed), showed_len), [&] {
                       size_t n = 0, first_n = 0;
                       uint32_t first[8] = {};
                       others(ctx, &n, first, &first_n);
                       return std::make_pair(n, std::vector<uint32_t>(first, first + std::min<size_t>(first_n, 8)));
                   });
#else
    (void)texture, (void)slot, (void)handle, (void)showed, (void)showed_len, (void)others, (void)ctx;
#endif
}

// ---- host lists ----

void* vicious_gpu_host_new_list(size_t kind, int32_t closed, vicious_gpu_text_sink sink, void* ctx) {
    const Host* h = the_host();
    if (!h) return nullptr;
    auto made = closed != 0 ? h->new_closed_list_of(kind) : h->new_list_of(kind);
    if (auto* list = std::get_if<0>(&made)) return list->release();
    const std::string text = std::get<HostError>(made).text();
    if (sink) sink(ctx, reinterpret_cast<const uint8_t*>(text.data()), text.size());
    return nullptr;
}
void vicious_gpu_hostlist_drop(void* list) {
    vicious::gpu::draw::heap_pass_join(list);
    delete static_cast<HostList*>(list);
}
void vicious_gpu_hostlist_parts(const void* list, vicious_gpu_host_list* o) {
    const commands::HostList& v = hl(list)->view();
    o->host = v.host;
    o->list = v.list;
    o->list7 = v.list7;
    o->queries = v.queries;
    o->marks = v.marks;
}
uint64_t vicious_gpu_hostlist_op(const void* list, uint32_t op) {
    const HostList* l = hl(list);
    switch (op) {
        case 0: l->open(); return 0;
        case 1: l->close(); return 0;
        case 2: l->reset(); return 0;
        case 3: l->release(); return 0;
        case 4: return l->scratch_kept();
        case 5: return l->alloc_kind();
        case 6: return l->untouched() ? 1 : 0;
        case 7: l->end_at_write(); return 0;
        case 8: return l->ends_at_write() ? 1 : 0;
        default: return 0;
    }
}
uint64_t vicious_gpu_hostlist_stamp(const void* list, uint32_t* queue) {
    *queue = uint32_t(hl(list)->alloc_kind() == ALLOCATORS_DIRECT ? queues::GRAPHICS : queues::COMPUTE);
    return hl(list)->stamp();
}
uint64_t vicious_gpu_hostlist_id(const void* list) { return hl(list)->id(); }
void vicious_gpu_hostlist_mark(const void* list, int32_t syncs, int32_t again, int32_t worked) {
    hl(list)->mark(Repeat{syncs != 0, again != 0, worked != 0});
}
void vicious_gpu_hostlist_defer_write(const void* list, uint64_t at, const vicious_gpu_written* what,
                                           size_t bytes) {
    commands::Written w;
    w.kind = commands::WrittenKind(std::min<uint32_t>(what->kind, uint32_t(commands::WrittenKind::CardStamp)));
    w.queue = what->pad;
    w.value = what->value;
    hl(list)->defer_write(reinterpret_cast<uint8_t*>(size_t(at)), w, bytes);
}
int32_t vicious_gpu_hostlist_check_words(const void* list, uint64_t* address) {
#ifdef VICIOUS_DIAGNOSTICS
    const auto words = hl(list)->check_words();
    if (!words) return 0;
    *address = *words;
    return 1;
#else
    (void)list, (void)address;
    return 0;
#endif
}
int32_t vicious_gpu_hostlist_indirect_slot(const void* list, uint64_t size, void** buffer, uint64_t* at) {
    auto slot = hl(list)->indirect_slot(size);
    if (!slot) return 0;
    *buffer = slot->first.detach();
    *at = slot->second;
    return 1;
}
int32_t vicious_gpu_hostlist_six_at(const void* list, const void* src, uint64_t offset, uint32_t stride, void** buffer,
                                    uint64_t* at) {
    auto d = hl(list)->deferred();
    for (const Deferred::Six& s : d->six) {
        if (s.src != src || s.stride != stride || offset < s.from) continue;
        const uint64_t in = offset - s.from;
        if (in >= s.bytes || in % stride != 0) continue;
        *at = s.at + in;
        Com<ID3D12Resource> made = s.made;
        *buffer = made.detach();
        return 1;
    }
    return 0;
}
void vicious_gpu_hostlist_six_made(const void* list, const void* src, uint64_t from, uint64_t bytes, uint32_t stride,
                                   void* buffer, uint64_t at) {
    hl(list)->deferred()->six.push_back(
        Deferred::Six{src, from, bytes, stride, Com<ID3D12Resource>::share(static_cast<ID3D12Resource*>(buffer)), at});
}
void vicious_gpu_hostlist_six_forget(const void* list) { hl(list)->deferred()->six.clear(); }
void vicious_gpu_list_fed_read(const void* list, uint64_t address, uint64_t len, uint32_t who,
                                    uint64_t declared) {
#ifdef VICIOUS_DIAGNOSTICS
    hl(list)->fed_read(address, len, mirror::Ask{mirror::Who(who), declared});
#else
    (void)list, (void)address, (void)len, (void)who, (void)declared;
#endif
}
int32_t vicious_gpu_list_first_use(const void* list, size_t key) { return hl(list)->first_use(key) ? 1 : 0; }
void vicious_gpu_list_keep(const void* list, void* resource) {
    if (resource) hl(list)->keep(static_cast<IUnknown*>(resource));
}
void vicious_gpu_hostlist_note_program(const void* list, vicious_gpu_text_maker make, void* ctx) {
#ifndef VICIOUS_DIAGNOSTICS
    hl(list)->note_program([&] { return text_from(make, ctx); });
#else
    (void)list, (void)make, (void)ctx;
#endif
}
void vicious_gpu_texture_note_op(const void* list, const char* text, size_t len) {
#ifdef VICIOUS_DIAGNOSTICS
    hl(list)->note_op([&] { return text_of(text, len); });
#else
    (void)list, (void)text, (void)len;
#endif
}
int32_t vicious_gpu_hostlist_scratch(const void* list, uint64_t len, int32_t view, vicious_gpu_draw_scratch* o) {
    if (view == 0) {
        const auto got = hl(list)->scratch(len);
        if (!got) return 0;
        *o = vicious_gpu_draw_scratch{nullptr, 0, got->first, got->second};
        return 1;
    }
    const auto got = hl(list)->scratch_view(len);
    if (!got) return 0;
    const auto& [buffer, offset, gpu, data] = *got;
    *o = vicious_gpu_draw_scratch{buffer, offset, gpu, data};
    return 1;
}
void vicious_gpu_hostlist_keys(const void* list, uint64_t* o) {
    const auto [a, b] = hl(list)->refresh_key();
    const auto [c, d] = hl(list)->uses_key();
    o[0] = a;
    o[1] = b;
    o[2] = c;
    o[3] = d;
}
void vicious_gpu_hostlist_defer_fill(const void* list, uint8_t* dst, const uint8_t* src, size_t len,
                                          uint32_t from) {
    hl(list)->defer_fill(dst, src, len, step_from(from));
}
void vicious_gpu_hostlist_defer_copy(const void* list, uint8_t* dst, const uint8_t* src, size_t len,
                                          uint32_t from) {
    hl(list)->defer_copy(dst, src, len, step_from(from));
}
uint64_t vicious_gpu_hostlist_texture_writes(const void* list) { return hl(list)->texture_writes(); }
void vicious_gpu_hostlist_drew_with(const void* list, const char* name, size_t len, void* pso, void* root) {
    hl(list)->drew_with(std::string_view(name, len), static_cast<ID3D12PipelineState*>(pso),
                        static_cast<ID3D12RootSignature*>(root));
}
void vicious_gpu_hostlist_card_step(const void* list, const char* name, size_t len) {
    hl(list)->card_step(std::string_view(name, len));
}
int32_t vicious_gpu_hostlist_pass_state_left(const void* list) { return hl(list)->pass_state_left() ? 1 : 0; }
int32_t vicious_gpu_hostlist_noted_open_use(const void* list, const void* object) {
#ifdef VICIOUS_DIAGNOSTICS
    return hl(list)->noted_open_use(object) ? 1 : 0;
#else
    (void)list, (void)object;
    return 0;
#endif
}
void vicious_gpu_hostlist_heap_constants(const void* list, uint64_t address, uint32_t size, size_t pipeline) {
#ifdef VICIOUS_DIAGNOSTICS
    hl(list)->heap_constants(address, size, pipeline);
#else
    (void)list, (void)address, (void)size, (void)pipeline;
#endif
}
void vicious_gpu_hostlist_defer_host_read(const void* list, const uint8_t* src, size_t len,
                                               void (*work)(void* ctx), void* ctx, void (*drop)(void* ctx)) {
    hl(list)->defer_host_read(src, len, c_work(work, ctx, drop));
}
// cardzones::own at a list's start: the work recorded from here is the
// layer's own (the name's address is the key, as each call passes the same).
void vicious_gpu_draw_zone_own(const void* list, uint32_t which) {
    static constexpr std::string_view START = "list start, before a draw or dispatch";
    if (which != VICIOUS_DRAW_ZONE_START || vicious_gpu_cardzones_on() == 0) return;
    const HostList& l = *hl(list);
    const uint64_t key = vicious_gpu_cardzones_mark_key(l.zones.get(), uint64_t(reinterpret_cast<uintptr_t>(START.data())));
    QuietWork stamp(l.work_slot());
    if (key != 0) vicious_gpu_cardzones_marked(l.list.get(), l.zones.get(), key, START.data(), START.size(), 1);
}
void* vicious_gpu_hostlist_zones(const void* list) { return hl(list)->zones.get(); }
void vicious_gpu_hostlist_wrote(const void* list, void (*sink)(void* ctx, size_t resource, const void* texture),
                                     void* ctx) {
    for (auto& [resource, texture] : hl(list)->wrote()) sink(ctx, resource, resource::host_arc(texture.get()));
}
void vicious_gpu_hostlist_readback_writes(const void* list,
                                               void (*sink)(void* ctx, const void* shadow, size_t a, size_t b),
                                               void* ctx) {
    for (const auto& [shadow, a, b] : hl(list)->readback_writes()) sink(ctx, shadow.get(), a, b);
}
void* vicious_gpu_hostlist_record_behind(const void* list, void (*record)(void* ctx, void* list), void* ctx) {
    return out(hl(list)->record_behind([&](ID3D12GraphicsCommandList* l) { record(ctx, l); }));
}
void vicious_gpu_hostlist_defer_texture_backs(const void* list, void* const* backs, size_t n) {
    if (!backs || n == 0) return;
    std::vector<CopyBack> all;
    all.reserve(n);
    for (size_t i = 0; i < n; i++) all.emplace_back(backs[i]);
    hl(list)->defer_texture_backs(std::move(all));
}
void vicious_gpu_hostlist_defer_readback_backs(const void* list, void* const* backs, size_t n) {
    if (!backs || n == 0) return;
    std::vector<ReadbackBack> all;
    all.reserve(n);
    for (size_t i = 0; i < n; i++) all.emplace_back(backs[i]);
    hl(list)->defer_readback_backs(std::move(all));
}
int32_t vicious_gpu_hostlist_upload(const void* list, uint64_t size, void** buffer, uint8_t** data) {
    const Host* h = the_host();
    if (!h) return 0;
    auto made = hl(list)->upload(*h, size);
    if (!made) return 0;
    *buffer = made->first.detach();
    *data = made->second;
    return 1;
}
void vicious_gpu_hostlist_defer_read_back(const void* list, void* buffer, uint8_t* dst, size_t row, size_t rows,
                                               size_t pitch) {
    if (!buffer) return;
    hl(list)->defer_read_back(counted<ID3D12Resource>(buffer), dst, {row, rows, pitch});
}
void vicious_gpu_rt_trace_wait(const void* after, const void* const* lists, size_t n) {
    std::vector<PendingRef> own;
    for (size_t i = 0; i < n; i++)
        for (PendingRef& p : hl(lists[i])->rt_launches()) own.push_back(std::move(p));
    hl(after)->rt_wait_before(std::move(own));
    vicious_gpu_buildq_trace_cut();
}

// The pass recorder's saves: one closed list of its own, reset, recorded,
// closed and run each time (waited for by the caller's read-back).
int32_t vicious_gpu_passrec_run(void (*record)(void* ctx, void* list), void* ctx) {
    static auto* SAVER = new Locked<std::unique_ptr<HostList>>();
    const Host* h = the_host();
    if (!h) return 0;
    auto saver = SAVER->lock();
    if (!*saver) {
        auto made = h->new_closed_list();
        if (auto* list = std::get_if<0>(&made)) *saver = std::move(*list);
    }
    if (!*saver) return 0;
    const HostList& s = **saver;
    s.reset();
    record(ctx, s.view().list);
    s.close();
    const HostList* runs[1] = {&s};
    h->execute(runs);
    return 1;
}

// ---- submissions ----

int32_t vicious_gpu_host_execute(const void* const* lists, size_t n) {
    const Host* h = the_host();
    if (!h) return 0;
    std::vector<const HostList*> runs(n);
    for (size_t i = 0; i < n; i++) runs[i] = hl(lists[i]);
    try {
        h->execute(runs);
    } catch (...) {
    }
    return 1;
}
void vicious_gpu_host_execute_late(void* const* lists, size_t n, const size_t* order, size_t n_order,
                                        size_t queue, const uint64_t after[2]) {
    std::vector<list::Detached> taken;
    taken.reserve(n);
    for (size_t i = 0; i < n; i++) taken.push_back(list::detached_from_raw(lists[i]));
    std::vector<size_t> ord(order, order + n_order);
    const Host* h = the_host();
    if (!h) return;
    try {
        // Great throw may go in two: front half first, so fire spirit burns while back half is packed.
        SendCut front(taken, ord, queue);
        if (front.cut()) h->execute_late(std::move(front.lists), std::move(front.order), queue, {after[0], after[1]});
        h->execute_late(std::move(taken), std::move(ord), queue, {after[0], after[1]});
    } catch (...) {
    }
}
int32_t vicious_gpu_host_late_signal(size_t fence, uint64_t value) {
    try {
        return late_signal(fence, value) ? 1 : 0;
    } catch (...) {
        return 0;
    }
}
int32_t vicious_gpu_host_late_met(const void* wait, uint64_t o[2]) {
    std::optional<std::array<uint64_t, 2>> values;
    try {
        values = late_met(*static_cast<const list::ValueWait*>(wait));
    } catch (...) {
    }
    if (!values) return 0;
    o[0] = (*values)[0];
    o[1] = (*values)[1];
    return 1;
}
int32_t vicious_gpu_host_late_signal_met(size_t fence, uint64_t value, uint64_t o[2]) {
    std::optional<std::array<uint64_t, 2>> values;
    try {
        values = late_signal_met(fence, value);
    } catch (...) {
    }
    if (!values) return 0;
    o[0] = (*values)[0];
    o[1] = (*values)[1];
    return 1;
}

// ---- what the other modules reach the host through ----

const void* vicious_gpu_hostdev_get(void) { return the_host(); }

int32_t vicious_gpu_hostdev_run_own(void* list, void* fence, uint64_t value) {
    const Host* h = the_host();
    if (!h) return E_FAIL;
    return h->run_own(static_cast<ID3D12GraphicsCommandList*>(list), static_cast<ID3D12Fence*>(fence), value);
}

int32_t vicious_gpu_hostdev_read_now(void* texture, const uint32_t* subs, const void* footprints,
                                     size_t n, uint64_t total, void (*sink)(void* ctx, const uint8_t* bytes, size_t len),
                                     void* ctx) {
    const Host* h = the_host();
    if (!h || !texture) return 0;
    const auto* rows = static_cast<const D3D12_PLACED_SUBRESOURCE_FOOTPRINT*>(footprints);
    std::vector<std::pair<uint32_t, D3D12_PLACED_SUBRESOURCE_FOOTPRINT>> parts(n);
    for (size_t i = 0; i < n; i++) parts[i] = {subs[i], rows[i]};
    const auto bytes = h->read_now(static_cast<ID3D12Resource*>(texture), parts, total);
    if (!bytes) return 0;
    sink(ctx, bytes->data(), bytes->size());
    return 1;
}

void vicious_gpu_hostdev_counts(uint64_t made[6], uint64_t alive[8], uint64_t lists[4]) {
    for (size_t i = 0; i < 6; i++) made[i] = MADE[i].load(std::memory_order_relaxed);
    for (size_t i = 0; i < 8; i++) alive[i] = ALIVE[i].load(std::memory_order_relaxed);
    for (size_t i = 0; i < 4; i++) lists[i] = LISTS[i].load(std::memory_order_relaxed);
}

void vicious_gpu_hostdev_on_failure(void (*report)(const char* text, size_t len)) { on_failure(report); }
void vicious_gpu_hostdev_on_report(void (*report)(void)) { on_report(report); }
void vicious_gpu_hostdev_on_every_report(void (*report)(void)) { on_every_report(report); }
void vicious_gpu_hostdev_on_frame_thread(void (*start)(void)) { on_frame_thread(start); }

int32_t vicious_gpu_hostdev_on_wine(void) { return on_wine() ? 1 : 0; }

void vicious_gpu_hostlist_hold_with(const void* list, void (*f)(void* ctx), void* ctx) {
    hl(list)->hold(Retired::of(CallAtDrop(f, ctx)));
}

// ---- what a list is told of a host copy, a texture or a twin (the C++
// objects, borrowed) ----

namespace {
ShadowRef shadow_ref(const void* s) { return ShadowRef(static_cast<mirror::Shadow*>(const_cast<void*>(s))); }
// The same of a texture or a twin.
template <class T>
class Lent {
public:
    explicit Lent(const void* t) : ref_(static_cast<T*>(const_cast<void*>(t))) {}
    ~Lent() { (void)ref_.take(); }
    Lent(const Lent&) = delete;
    Lent& operator=(const Lent&) = delete;
    operator const resource::Ref<T>&() const { return ref_; }

private:
    resource::Ref<T> ref_;
};
using host_ref = Lent<resource::HostTexture>;
using twin_ref = Lent<resource::Twin>;
std::array<uint32_t, 6> sub_of(const uint32_t* sub) { return {sub[0], sub[1], sub[2], sub[3], sub[4], sub[5]}; }
}  // namespace

int32_t vicious_gpu_hostlist_hold_copy(const void* list, const void* shadow) {
    return hl(list)->hold_copy(shadow_ref(shadow)) ? 1 : 0;
}
void vicious_gpu_hostlist_hold_copies(const void* list, const void* copies) {
    hl(list)->hold_copies(*static_cast<const std::shared_ptr<const mirror::HeldCopies>*>(copies));
}
int32_t vicious_gpu_hostlist_holds_copy(const void* list, const void* shadow) {
#ifdef VICIOUS_DIAGNOSTICS
    return hl(list)->holds_copy(shadow_ref(shadow)) ? 1 : 0;
#else
    (void)list, (void)shadow;
    return 0;
#endif
}
int32_t vicious_gpu_hostlist_refresh_asked(const void* list, const void* shadow, size_t address, size_t len) {
#ifdef VICIOUS_DIAGNOSTICS
    return hl(list)->refresh_asked(shadow_ref(shadow), address, len) ? 1 : 0;
#else
    (void)list, (void)shadow, (void)address, (void)len;
    return 0;
#endif
}
void vicious_gpu_hostlist_defer_refresh(const void* list, const void* shadow, size_t address, size_t len, uint32_t who,
                                        uint64_t declared) {
    hl(list)->defer_refresh(shadow_ref(shadow), address, len, mirror::Ask{mirror::Who(who), declared});
}
void vicious_gpu_hostlist_sum_if_closed(const void* list) { hl(list)->sum_if_closed(); }
void vicious_gpu_hostlist_defer_refresh_many(const void* list, const vicious_gpu_list_refresh* items, size_t n) {
    if (n != 0) hl(list)->defer_refresh_many({items, n});
}
void vicious_gpu_hostlist_defer_exact(const void* list, const void* shadow, size_t address, size_t len, uint32_t who,
                                      uint64_t declared) {
    hl(list)->defer_exact(shadow_ref(shadow), address, len, mirror::Ask{mirror::Who(who), declared});
}
void vicious_gpu_hostlist_defer_gpu_write(const void* list, const void* shadow, size_t address, size_t len) {
    hl(list)->defer_gpu_write(shadow_ref(shadow), address, len);
}
void vicious_gpu_hostlist_note_readback(const void* list, const void* shadow, size_t address, size_t len) {
    hl(list)->note_readback(shadow_ref(shadow), address, len);
}
int32_t vicious_gpu_hostlist_note_open_use(const void* list, const void* object) {
    if (!object) return 0;
    return hl(list)->note_open_use(resource::BufRef(static_cast<const resource::BufObject*>(object), false)) ? 1 : 0;
}
int32_t vicious_gpu_hostlist_card_constants(const void* list, const void* shadow, uint64_t address, uint64_t len,
                                            void** buffer, uint64_t* at) {
    if (!shadow) return 0;
    auto* s = static_cast<mirror::Shadow*>(const_cast<void*>(shadow));
    auto got = hl(list)->card_constants_at(*s, address, len);
    if (!got) return 0;
    *buffer = got->first.detach();
    *at = got->second;
    return 1;
}
int32_t vicious_gpu_hostlist_uses(const void* list, const void* resource, const void* copy, uint32_t wanted) {
    if (!copy) return 0;
    return hl(list)->uses(resource, host_ref(copy), wanted) ? 1 : 0;
}
int32_t vicious_gpu_hostlist_source_written(const void* list, const void* view, const void* source) {
    if (!view || !source) return 0;
    return hl(list)->source_written(host_ref(view), host_ref(source)) ? 1 : 0;
}
int32_t vicious_gpu_hostlist_last_use(const void* list, const void* copy, uint32_t* state) {
#ifdef VICIOUS_DIAGNOSTICS
    if (!copy) return 0;
    const auto last = hl(list)->last_use(host_ref(copy));
    if (!last) return 0;
    *state = *last;
    return 1;
#else
    (void)list, (void)copy, (void)state;
    return 0;
#endif
}
void vicious_gpu_hostlist_holds_twin(const void* list, const void* twin) {
    if (twin) hl(list)->holds_twin(twin_ref(twin));
}
void vicious_gpu_hostlist_stated(const void* list, const vicious_gpu_stated* said, size_t n) {
    hl(list)->stated({said, n});
}
void vicious_gpu_hostlist_twin_turn(const void* list, const void* twin, const uint32_t* sub, int32_t into) {
    if (!twin || !sub) return;
    const auto* t = static_cast<const resource::Twin*>(twin);
    if (!t->room) return;
    hl(list)->holds_twin(twin_ref(twin));
    hl(list)->turns.lock()->push_back({t->room, sub_of(sub), into != 0});
}
void vicious_gpu_hostlist_twin(const void* list, const void* depth, const void* twin, const uint32_t* sub,
                               int32_t into) {
    if (!depth || !twin || !sub) return;
    if (into != 0)
        hl(list)->twin_in(host_ref(depth), twin_ref(twin), sub_of(sub));
    else
        hl(list)->twin_out(host_ref(depth), twin_ref(twin), sub_of(sub));
}
int32_t vicious_gpu_hostlist_twins_held(const void* list) { return hl(list)->twins_wait() ? 1 : 0; }
void vicious_gpu_hostlist_twin_held(const void* list, const void* twin, int32_t does) {
    hl(list)->twin_held(static_cast<const resource::Twin*>(twin), does);
}
int32_t vicious_gpu_hostdev_flights_write_only(const void* shadow, size_t from, size_t to) {
    return flights_write_only(static_cast<const mirror::Shadow*>(shadow), from, to) ? 1 : 0;
}
void vicious_gpu_hostdev_retire_shadow(const void* shadow) {
    if (!shadow) return;
    // Counted at its bytes only where this is its last holder.
    const auto* s = static_cast<const mirror::Shadow*>(shadow);
    const uint64_t bytes = s->refs.load(std::memory_order_relaxed) == 1 ? s->len : 0;
    retire_as(Retiring::CopyHeap, bytes, shadow_ref(shadow));
}

// ---- the root signatures and barriers of the passes of rt and sharpen ----

void vicious_gpu_hostdev_root_param_constants(uint32_t shader_register, uint32_t values, void* out) {
    *static_cast<D3D12_ROOT_PARAMETER*>(out) = root_param_constants(shader_register, values);
}
void vicious_gpu_hostdev_watch_shown(void* object, const uint8_t* shape, size_t len) {
#ifdef VICIOUS_DIAGNOSTICS
    if (object) watch_shown(static_cast<ID3D12Resource*>(object), std::string(reinterpret_cast<const char*>(shape), len));
#else
    (void)object, (void)shape, (void)len;
#endif
}
void vicious_gpu_hostlist_note_made(const void* list, vicious_gpu_text_maker make, void* ctx, uint64_t address,
                                    uint64_t bytes) {
#ifdef VICIOUS_DIAGNOSTICS
    if (bytes > 0)
        hl(list)->note_read([&] { return text_from(make, ctx); }, {address, bytes});
    else
        hl(list)->note_op([&] { return text_from(make, ctx); });
#else
    (void)list, (void)make, (void)ctx, (void)address, (void)bytes;
#endif
}

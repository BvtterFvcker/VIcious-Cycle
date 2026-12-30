// The C names of the resource modules (resource, texture, formatviews): the
// handles of host copies and twins (the objects themselves, each handle a
// reference), and the calls the other modules make.
#include "gpu/resource/resource.h"

#include <algorithm>
#include <cstring>

namespace vicious::gpu::resource {

// A host copy's handle: the copy itself, with a reference of its own that
// the holder lets go with `vicious_gpu_host_texture_release`. One copy's
// handles are all the same pointer.
const void* host_arc(HostTexture* h) {
    if (!h) return nullptr;
    h->retain();
    return h;
}

// As `host_arc`, for a twin (let go with `vicious_gpu_twin_release`); the
// twin holds its textures itself.
const void* twin_arc(Twin* t) {
    if (!t) return nullptr;
    t->retain();
    return t;
}

namespace {

HostTexture* host_of(const void* raw) { return static_cast<HostTexture*>(const_cast<void*>(raw)); }
const Object* object_of(const void* self) { return static_cast<const Object*>(self); }

void sink_text(vicious_gpu_text_sink sink, void* ctx, std::string_view text) {
    sink(ctx, reinterpret_cast<const uint8_t*>(text.data()), text.size());
}

}  // namespace

}  // namespace vicious::gpu::resource

using namespace vicious::gpu::resource;

extern "C" {

// ---- the handles (`host_arc`, `twin_arc`) ----

const void* vicious_gpu_host_texture_retain(const void* texture) {
    host_of(texture)->retain();
    return texture;
}
void vicious_gpu_host_texture_release(const void* texture) { host_of(texture)->release(); }
void* vicious_gpu_host_texture_resource(const void* texture) { return host_of(texture)->texture.get(); }
void vicious_gpu_twin_release(const void* twin) { static_cast<Twin*>(const_cast<void*>(twin))->release(); }

// `HostTexture::layouts`: each range and its layout to `each`.
void vicious_gpu_resource_host_layouts(const void* raw, void (*each)(void* ctx, const uint32_t* sub, uint32_t layout),
                                       void* ctx) {
    for (const auto& [sub, layout] : host_of(raw)->layouts()) each(ctx, sub.data(), layout);
}

uint64_t vicious_gpu_resource_placed_filler_twins(void) { return resource_placed_filler_twins(); }
void vicious_gpu_resource_twins(uint64_t out[2]) {
    out[0] = TWINS[0].load(std::memory_order_relaxed);
    out[1] = twin_bytes();
}

// ---- device methods (the device's table names these) ----

void vicious_gpu_resource_copyable_footprints(const void* self, const void* desc, uint32_t first, uint32_t count,
                                              uint64_t base, void* layouts, uint32_t* rows, uint64_t* row_sizes,
                                              uint64_t* total) {
    resource_copyable_footprints(object_of(self), static_cast<const ResourceDesc*>(desc), first, count, base,
                                 static_cast<PlacedFootprint*>(layouts), rows, row_sizes, total);
}
void* vicious_gpu_resource_allocation_info(void* out, const void* self, uint32_t visible, uint32_t count,
                                           const void* descs) {
    return resource_allocation_info(static_cast<AllocationInfo*>(out), object_of(self), visible, count,
                                    static_cast<const ResourceDesc*>(descs));
}
void* vicious_gpu_resource_allocation_info2(void* out, const void* self, uint32_t visible, uint32_t count,
                                            const void* descs, void* each) {
    return resource_allocation_info2(static_cast<AllocationInfo*>(out), object_of(self), visible, count,
                                     static_cast<const ResourceDesc1*>(descs), static_cast<AllocationInfo1*>(each));
}
void* vicious_gpu_resource_custom_heap_properties(void* out, const void* self, uint32_t nodes, uint32_t kind) {
    return resource_custom_heap_properties(static_cast<HeapProperties*>(out), object_of(self), nodes, kind);
}
int32_t vicious_gpu_resource_create_heap(const void* self, const void* desc, const uint8_t* iid, const void** out) {
    return resource_create_heap(object_of(self), static_cast<const HeapDesc*>(desc), iid, out);
}
int32_t vicious_gpu_resource_create_committed(const void* self, const void* heap, uint32_t heap_flags,
                                              const void* desc, uint32_t state, const void* clear, const uint8_t* iid,
                                              const void** out) {
    return resource_create_committed(object_of(self), static_cast<const HeapProperties*>(heap), heap_flags,
                                     static_cast<const ResourceDesc*>(desc), state, clear, iid, out);
}
int32_t vicious_gpu_resource_create_committed3(const void* self, const void* heap, uint32_t heap_flags,
                                               const void* desc, uint32_t layout, const void* clear,
                                               const void* protected_session, uint32_t castable_count,
                                               const uint32_t* castable, const uint8_t* iid, const void** out) {
    return resource_create_committed3(object_of(self), static_cast<const HeapProperties*>(heap), heap_flags,
                                      static_cast<const ResourceDesc*>(desc), layout, clear,
                                      object_of(protected_session), castable_count, castable, iid, out);
}
int32_t vicious_gpu_resource_create_at_address(const void* self, uint64_t address, const void* desc, uint32_t layout,
                                               const void* clear, const uint8_t* iid, const void** out) {
    return resource_create_at_address(object_of(self), address, static_cast<const ResourceDesc*>(desc), layout, clear,
                                      iid, out);
}
int32_t vicious_gpu_resource_create_placed(const void* self, const void* heap, uint64_t offset, const void* desc,
                                           uint32_t state, const void* clear, const uint8_t* iid, const void** out) {
    return resource_create_placed(object_of(self), object_of(heap), offset, static_cast<const ResourceDesc*>(desc),
                                  state, clear, iid, out);
}

// ---- the allocator and the counters ----

void vicious_gpu_resource_use_allocator(void* (*alloc)(size_t size, uint64_t attributes),
                                        void (*give_back)(void* at, uint64_t attributes)) {
    resource_use_allocator(alloc, give_back);
}

const void* vicious_gpu_resource_alias_of(const void* self) { return resource_alias_of(object_of(self)); }
// The host copy's pointer, made now if this is the texture's first use,
// borrowed for as long as the title holds the texture; null for none.
void* const* vicious_gpu_resource_host_resource(const void* self) {
    return reinterpret_cast<void* const*>(resource_host_resource(object_of(self)));
}
// The host copy and twin (counts of the caller's; the twin null for none).
int32_t vicious_gpu_resource_host_side(const void* self, const void** host, const void** twin) {
    auto made = resource_host_side(object_of(self));
    if (!made) return 0;
    *host = host_arc(made->host.get());
    *twin = twin_arc(made->twin.get());
    return 1;
}

// ---- what the other C++ modules ask of this one ----

int32_t vicious_gpu_resource_is_resource(void* t) { return resource_is_resource(t) ? 1 : 0; }

// The texture's flags and samples: 0 for no texture, or one at a handle.
int32_t vicious_gpu_resource_texture_desc(void* t, uint32_t* flags, uint32_t* samples) {
    auto memory = resource_texture_memory(object_of(t));
    if (!memory) return 0;
    *flags = memory->second.flags;
    *samples = memory->second.sample_count;
    return 1;
}

// The console's layout of level 0: plain (not swizzled) and its row pitch in
// bytes; 0 when the layout is unknown.
int32_t vicious_gpu_resource_console_row(void* t, int32_t* plain, uint64_t* pitch) {
    auto memory = resource_texture_memory(object_of(t));
    if (!memory) return 0;
    auto texture = resource_texture_layout(memory->second);
    if (!texture || texture->planes == 0 || texture->layout[0].mip_count == 0) return 0;
    const vicious_tex_layout_t& layout = texture->layout[0];
    *plain = layout.desc.swizzle == 0 ? 1 : 0;
    *pitch = uint64_t(layout.mips[0].pitch) * uint64_t(layout.desc.element_bytes);
    return 1;
}

// The texture's description in words ("" for none).
void vicious_gpu_resource_desc_text(void* t, vicious_gpu_text_sink sink, void* ctx) {
    auto memory = resource_texture_memory(object_of(t));
    sink_text(sink, ctx, memory ? resource_desc_text(memory->second) : std::string());
}

int32_t vicious_gpu_resource_title_fills(void* t) { return resource_title_fills(object_of(t)) ? 1 : 0; }
int32_t vicious_gpu_resource_host_wrote(void* t) { return resource_host_wrote(object_of(t)) ? 1 : 0; }

// The texture's host copy (a count of the caller's), made if need be; null
// for none.
const void* vicious_gpu_resource_host_copy(void* t) {
    HostRef copy = resource_host_copy(object_of(t));
    return host_arc(copy.get());
}

// The texture's host copy if already made (a count of the caller's).
const void* vicious_gpu_resource_host_copy_made(void* t) {
    HostRef copy = resource_host_copy_made(object_of(t));
    return host_arc(copy.get());
}

uint64_t vicious_gpu_resource_placed_textures(void) { return resource_placed_textures(); }

// The resource table's word for a kind (diagnostics).
void vicious_gpu_resource_kind_name(uint32_t kind, vicious_gpu_text_sink sink, void* ctx) {
#ifdef VICIOUS_DIAGNOSTICS
    sink_text(sink, ctx, kind < 4 ? RESOURCE_KINDS[kind] : "");
#else
    (void)kind;
    (void)sink;
    (void)ctx;
#endif
}

int32_t vicious_gpu_texture_committed(size_t at, size_t len) {
    return texture_committed(reinterpret_cast<const uint8_t*>(at), len) ? 1 : 0;
}

// ---- texture ----

int32_t vicious_gpu_texture_alias(const void* list, void* command_list, const void* placed, const void* source) {
    return texture_alias(list, static_cast<ID3D12GraphicsCommandList*>(command_list), object_of(placed),
                         object_of(source))
               ? 1
               : 0;
}
void vicious_gpu_texture_used(const void* resource) { texture_used(object_of(resource)); }
void vicious_gpu_texture_unfed_line(double frames) { texture_unfed_line(frames); }
int32_t vicious_gpu_texture_title_written(void* texture) {
    return texture_title_written(static_cast<ID3D12Resource*>(texture)) ? 1 : 0;
}

// ---- formatviews ----

void vicious_gpu_formatviews_report(double frames) { formatviews_report(frames); }

}  // extern "C"

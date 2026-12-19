/* The graphics layer's resources (cpp\gpu\resource\: resource, texture,
 * formatviews, object, planes, texlevels): the C structs the layer's
 * libraries share, the resource modules' exports, and what they ask of the
 * rest of the layer. Objects cross as their COM pointers, handles as
 * counted references. */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "bridge/formats.h"
#include "bridge/gpu.h"
#include "bridge/gpumirror.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- shared shapes ---- */

/* ---- what resource, texture and formatviews ask of the rest of the layer ---- */

/* host: note_texture (`what` 0 a title's texture object, 1 one made
   for a texture the title placed, 2 a depth twin); legal_for(flags,
   texture_state(state)). */
void vicious_gpu_resource_note_texture(uint32_t what, void* texture);
uint32_t vicious_gpu_resource_texture_state(uint32_t flags, uint32_t state);
/* barriers: made_in, state_layout. */
uint32_t vicious_gpu_resource_made_in(uint32_t layout, int32_t depth_unordered);
uint32_t vicious_gpu_resource_state_layout(uint32_t state);

/* poolheap: the pool's heap and offset for a texture at `at` (a
   reference of the caller's), 0 for none; hold; refused; member (a texture's
   host description, or a buffer's of `size` bytes); gone. */
int32_t vicious_gpu_resource_pool_texture(size_t at, const void* desc, void** heap, uint64_t* offset);
/* VICIOUS_ALIAS_CLEARABLE: gives a pool texture's description `desc` (a
   D3D12_RESOURCE_DESC) the render-target flag where a clear can then zero
   it (unordered access, no render-target or depth flag, one sample, a
   format drawn to as it is); whether the host draws to `format` (a
   DXGI_FORMAT, not typeless). */
void vicious_gpu_resource_pool_clearable(void* desc);
int32_t vicious_gpu_resource_format_renders(uint32_t format);
int32_t vicious_gpu_resource_pool_hold(void* texture, void* heap);
void vicious_gpu_resource_pool_refused(void);
void vicious_gpu_resource_pool_member(size_t object, size_t start, size_t end, const void* desc,
                                           const uint32_t* casts, size_t n);
void vicious_gpu_resource_pool_member_buffer(size_t object, size_t start, size_t end, uint64_t size);
void vicious_gpu_resource_pool_gone(size_t object, size_t at);

/* descriptor: texture_made, waits, forget; stage::changed. */
void vicious_gpu_resource_texture_made(size_t resource);
int32_t vicious_gpu_resource_waits(size_t resource);
void vicious_gpu_resource_descriptor_forget(size_t resource);
/* VICIOUS_RELEASED_SLOTS: a released title texture's host copy (an
   ID3D12Resource), for the slots that still show it to be made null. */
void vicious_gpu_resource_released(void* texture);
void vicious_gpu_resource_stage_changed(uint64_t start, uint64_t end);

/* HostList::uses of a title texture (`copy` its host copy's handle, a count
   the callee takes over); diagnostics: HostList::note_op,
   host::timing_run. */
int32_t vicious_gpu_texture_list_uses(const void* list, const void* resource, const void* copy, uint32_t wanted);
void vicious_gpu_texture_note_op(const void* list, const char* text, size_t len);
int32_t vicious_gpu_texture_timing_run(void);

/* Host::format_casting: the device to make castable textures with
   (borrowed, null for none), the answer and whether the device has
   ID3D12Device10; 0 with no host. */
int32_t vicious_gpu_formatviews_casting(void** device, int32_t* relaxed, int32_t* device10);

/* ---- resource ---- */

void vicious_gpu_resource_host_layouts(const void* raw, void (*each)(void* ctx, const uint32_t* sub, uint32_t layout),
                                       void* ctx);

int32_t vicious_gpu_resource_element(uint32_t format, uint64_t* element, uint64_t* block);
int32_t vicious_gpu_resource_texture_desc_of(const void* desc, vicious_tex_texture_desc_t* out);
int32_t vicious_gpu_resource_footprint_bytes(const void* footprint, uint64_t* out);
void vicious_gpu_resource_placed_desc_key(const uint32_t* desc, uint32_t* out);
uint32_t vicious_gpu_resource_first_mip(const uint32_t* view, size_t len);
uint64_t vicious_gpu_resource_placed_filler_twins(void);

/* Device methods (slots of the device's table). */
void vicious_gpu_resource_copyable_footprints(const void* self, const void* desc, uint32_t first, uint32_t count,
                                              uint64_t base, void* layouts, uint32_t* rows, uint64_t* row_sizes,
                                              uint64_t* total);
void* vicious_gpu_resource_allocation_info(void* out, const void* self, uint32_t visible, uint32_t count,
                                           const void* descs);
void* vicious_gpu_resource_allocation_info2(void* out, const void* self, uint32_t visible, uint32_t count,
                                            const void* descs, void* each);
void* vicious_gpu_resource_custom_heap_properties(void* out, const void* self, uint32_t nodes, uint32_t kind);
vicious_gpu_hresult vicious_gpu_resource_create_heap(const void* self, const void* desc, const uint8_t* iid,
                                                     const void** out);
vicious_gpu_hresult vicious_gpu_resource_create_committed(const void* self, const void* heap, uint32_t heap_flags,
                                                          const void* desc, uint32_t state, const void* clear,
                                                          const uint8_t* iid, const void** out);
vicious_gpu_hresult vicious_gpu_resource_create_committed3(const void* self, const void* heap, uint32_t heap_flags,
                                                           const void* desc, uint32_t layout, const void* clear,
                                                           const void* protected_session, uint32_t castable_count,
                                                           const uint32_t* castable, const uint8_t* iid,
                                                           const void** out);
vicious_gpu_hresult vicious_gpu_resource_create_at_address(const void* self, uint64_t address, const void* desc,
                                                           uint32_t layout, const void* clear, const uint8_t* iid,
                                                           const void** out);
vicious_gpu_hresult vicious_gpu_resource_create_placed(const void* self, const void* heap, uint64_t offset,
                                                       const void* desc, uint32_t state, const void* clear,
                                                       const uint8_t* iid, const void** out);

void vicious_gpu_resource_use_allocator(void* (*alloc)(size_t size, uint64_t attributes),
                                        void (*give_back)(void* at, uint64_t attributes));
/* `which`: 0 depth textures with unordered access, 1 twins, 2 depth planes,
   3 host textures, 4 host copies made; `op`: 0 load, 1 swap, 2 add, 3
   subtract. The value before. */
uint64_t vicious_gpu_resource_counter(uint32_t which, uint32_t slot, uint32_t op, uint64_t n);

const void* vicious_gpu_resource_alias_of(const void* self);
/* The host copy's pointer, made now if this is the texture's first use,
   borrowed while the title holds the texture; null for none. */
void* const* vicious_gpu_resource_host_resource(const void* self);
int32_t vicious_gpu_resource_host_side(const void* self, const void** host, const void** twin);

/* ---- texture ---- */

int32_t vicious_gpu_texture_alias(const void* list, void* command_list, const void* placed, const void* source);
void vicious_gpu_texture_used(const void* resource);
void vicious_gpu_texture_unfed_line(double frames);
int32_t vicious_gpu_texture_title_written(void* texture);

/* ---- formatviews ---- */

void vicious_gpu_formatviews_add(size_t n, uint64_t by);
void vicious_gpu_formatviews_report(double frames);

/* (vicious_gpu_resource_is_resource, _texture_desc, _console_row,
   _desc_text, _title_fills, _host_wrote, _host_copy, _host_copy_made,
   _placed_textures, _kind_name, vicious_gpu_texture_committed and
   vicious_gpu_resource_census, declared in bridge/gpumirror.h, are this
   library's exports now.) */

/* ---- object.cpp: the methods every table shares ---- */
uint32_t vicious_gpu_object_add_ref(const void* self);
uint32_t vicious_gpu_object_release(const void* self);
/* One reference let go: the count before (0 none held; 1 the caller frees). */
uint32_t vicious_gpu_object_let_go(const void* self);
vicious_gpu_hresult vicious_gpu_object_get_private_data(const void* self, const uint8_t* id, uint32_t* size,
                                                        uint8_t* data);
/* Null data removes the entry. */
vicious_gpu_hresult vicious_gpu_object_set_private_data(const void* self, const uint8_t* id, uint32_t size,
                                                        const uint8_t* data);
vicious_gpu_hresult vicious_gpu_object_set_name(const void* self, const uint16_t* name);
vicious_gpu_hresult vicious_gpu_object_parent_device(const void* self, const uint8_t* iid, const void** out);
vicious_gpu_hresult vicious_gpu_object_ignore(void);
/* A table's slot no module fills was called: said once, E_NOTIMPL. */
vicious_gpu_hresult vicious_gpu_object_missing(size_t kind, size_t slot);
/* (vicious_gpu_table, vicious_gpu_answer and
   vicious_gpu_object_gone, declared in bridge/gpu.h, are object.cpp's
   too now.) */

/* ---- planes.cpp ---- */
int32_t vicious_gpu_planes_record(const void* host, void* device, void* list, void* back, uint32_t width,
                                  uint32_t height, int32_t format, void* plane, int32_t viewed, int32_t blend);

/* ---- texlevels.cpp (diagnostics) ---- */
/* texlevels' Tex layout. */
typedef struct vicious_gpu_texlevels_tex {
    uint64_t address, bytes, width;
    uint32_t height, slices, mips, format;
    uint8_t registry;
} vicious_gpu_texlevels_tex;
void vicious_gpu_texlevels_bind(size_t list, uint64_t handle);
void vicious_gpu_texlevels_reset(size_t list);
void vicious_gpu_texlevels_submitted(size_t list, uint64_t number);

/* ---- what object.cpp and planes.cpp ask of the rest of the layer ---- */
/* Whether host objects are named (host::names_on). */
int32_t vicious_gpu_object_names_on(void);
/* One of our shaders compiled (host::compile, which says a refusal):
   1 and its code handed to `sink`, or 0 and the error's code in `*error`. */
int32_t vicious_gpu_planes_compile(const char* source, size_t len, const char* entry, const char* target,
                                        void (*sink)(void* ctx, const uint8_t* bytes, size_t len), void* ctx,
                                        int32_t* error);
/* The calling thread's render target view of `back` (Host::rtv, slot 0) for
   the host `host` the draw was given. */
size_t vicious_gpu_planes_target(const void* host, void* back);

#ifdef __cplusplus
}
#endif

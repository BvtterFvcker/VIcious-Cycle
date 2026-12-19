/* The graphics layer's title-memory mirror (cpp/gpu/mirror/, roadmap 6.4 +
 * 6.5): the C structs the layer's libraries share, the mirror's exports,
 * and what it asks of the rest of the layer. */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- shared shapes ---- */

/* writers.cpp DEPTH: the frames of a writer's chain kept. */
#define VICIOUS_GPU_WRITERS_DEPTH 6

/* A text handed over for the call (UTF-8, not NUL-terminated). */
typedef void (*vicious_gpu_text_sink)(void* ctx, const uint8_t* text, size_t len);
/* A counted object handed over: its count is the receiver's. */
typedef void (*vicious_gpu_object_sink)(void* ctx, const void* object);

/* bufobj::seen::Desc, flattened (flags_read 0: bind/mem/ring not read). */
typedef struct vicious_gpu_seen_desc {
    size_t start, len;
    int32_t borrowed;
    uint32_t verdict_kind;
    uint64_t verdict_arg;
    int32_t flags_read;
    uint16_t bind, mem;
    int32_t ring;
    uint64_t chain[VICIOUS_GPU_WRITERS_DEPTH];
} vicious_gpu_seen_desc;

/* finals' figures of one class (Ended and Reader by value). */
typedef struct vicious_gpu_finals_figures {
    uint64_t now, now_bytes, made, made_bytes, ended[8], remaps, ever_copied_back, skips[2], skip_bytes[2],
        skipped_whole[2], uploads[2], upload_bytes[2], views[3], read_inside[5];
    int32_t check_on;
    uint64_t checks, check_bytes, ever_changed, ever_unreadable;
} vicious_gpu_finals_figures;

/* A copy up into a buffer (class: Heap 0, Object 1, Taken 2, Pieces 3;
 * to/from ID3D12Resource*, borrowed). */
typedef struct vicious_gpu_copy_up {
    uint8_t cls;
    void* to;
    void* from;
    uint64_t offset, at, len;
} vicious_gpu_copy_up;

/* copystat (diagnostics). */
typedef struct vicious_gpu_census {
    uint64_t counts[10];
    uint64_t by[2][4][5][2];
    uint64_t unmade[2][2];
    uint64_t twins[12];
} vicious_gpu_census;

typedef struct vicious_gpu_memory_figures {
    uint64_t host_textures[2], made[6], alive[8], lists[4], copies_made, card[4], kept[4], views[8],
        heap_views_elsewhere, placed_textures, placed_filler_twins;
} vicious_gpu_memory_figures;

typedef struct vicious_gpu_command_time {
    const uint8_t* key;
    size_t key_len;
    uint64_t n, us, longest;
} vicious_gpu_command_time;

/* wcheap (the hooks' Resource and Lock, flattened). */
typedef struct vicious_gpu_wcheap_resource {
    uint16_t mem_flags, bind;
    size_t memory, len;
} vicious_gpu_wcheap_resource;

typedef struct vicious_gpu_wcheap_lock {
    size_t ptr, size;
    uint8_t mode, has_resource;
    vicious_gpu_wcheap_resource resource;
} vicious_gpu_wcheap_lock;

typedef struct vicious_gpu_wcheap_buf {
    size_t memory, len;
    uint16_t bind;
    bool initial_data;
    uint64_t write_locks;
    bool taken;
    uint64_t lock_uploads;
    bool ring;
    uint64_t chain[VICIOUS_GPU_WRITERS_DEPTH];
} vicious_gpu_wcheap_buf;

/* heapfeed (the hooks' names are 'static, kept by pointer). */
typedef struct vicious_gpu_heapfeed_region {
    const uint8_t* name;
    size_t name_len;
    size_t from, to;
} vicious_gpu_heapfeed_region;

typedef struct vicious_gpu_heapfeed_program {
    int32_t present;
    const uint8_t* stage;
    size_t stage_len;
    uint64_t hash;
} vicious_gpu_heapfeed_program;

/* streamed: a mapping's two windows. */
typedef struct vicious_gpu_streamed_windows {
    size_t cpu, size, gpu;
} vicious_gpu_streamed_windows;

/* memory (by address): what a list's draw needs. */
typedef struct vicious_gpu_byaddr_ready_out {
    uint64_t directory, faults;
    uint32_t base;
} vicious_gpu_byaddr_ready_out;

/* ---- what the mirror asks of the rest of the layer ---- */
/* COM pointers returned carry a reference for the caller; objects are
 * counted handles (a count of the caller's unless said). */

/* barriers */
void* vicious_gpu_barriers_bracket_copy_source(const void* const* textures, size_t n, uint8_t* taken);
void vicious_gpu_barriers_brackets_record(void* brackets, void* list, uint32_t which);
void vicious_gpu_barriers_brackets_drop(void* brackets);

/* bufobj (objects: counted bufobj::Object handles) */
int32_t vicious_gpu_bufobj_any(void);
const void* vicious_gpu_bufobj_at(size_t start);
const void* vicious_gpu_bufobj_holding(size_t address);
const void* vicious_gpu_bufobj_new(size_t start, size_t len, uint16_t bind, uint16_t mem, uint8_t heap, bool by_api,
                                        bool borrowed);
const void* vicious_gpu_bufobj_released(size_t start);
const void* vicious_gpu_bufobj_released_borrowed(size_t start);
void vicious_gpu_bufobj_clone(const void* object);
void vicious_gpu_bufobj_release(const void* object);
int32_t vicious_gpu_bufobj_in_class(const void* object);
int32_t vicious_gpu_bufobj_lock_open(const void* object);
size_t vicious_gpu_bufobj_start(const void* object);
size_t vicious_gpu_bufobj_len(const void* object);
int32_t vicious_gpu_bufobj_decide(uint16_t bind, uint16_t mem, size_t start, size_t len, uint8_t* value);
void vicious_gpu_bufobj_left_out(uint8_t why);
void vicious_gpu_bufobj_borrowed_out(uint8_t why);
void vicious_gpu_bufobj_created(const void* object, vicious_gpu_object_sink stale, void* ctx);
void vicious_gpu_bufobj_allocated_over(size_t start, size_t len, vicious_gpu_object_sink stale, void* ctx);
int32_t vicious_gpu_bufobj_created_borrowed(const void* object);
int32_t vicious_gpu_bufobj_meets(size_t start, size_t len);
void vicious_gpu_bufobj_leave(const void* object, uint8_t why);
void vicious_gpu_bufobj_leave_shader_writes(const void* object);
void vicious_gpu_bufobj_lock_opened(const void* object);
int32_t vicious_gpu_bufobj_lock_closing(const void* object);
void vicious_gpu_bufobj_closed(const void* object, uint8_t how);
void vicious_gpu_bufobj_registered_over(size_t start, size_t len);
int32_t vicious_gpu_bufobj_counts_miss(size_t address);
void vicious_gpu_bufobj_missed(size_t address, size_t len, const uint8_t* file, size_t file_len, uint32_t line,
                                    uint32_t what);
void vicious_gpu_bufobj_no_upload(void);
void vicious_gpu_bufobj_sent(const void* object, uint32_t why, const uint8_t* bytes, size_t len);
void vicious_gpu_bufobj_first_use(const void* object);
void vicious_gpu_bufobj_upload_memory(int32_t arena, uint64_t bytes);
void vicious_gpu_bufobj_directory_declared(void);
void vicious_gpu_bufobj_layer_writes(size_t at, size_t len);
/* (diagnostics) */
void vicious_gpu_bufobj_chain(const void* object, uint64_t* out);
void vicious_gpu_bufobj_rings_used(const void* object, uint64_t address, uint64_t asked, uint64_t len, uint32_t who);
void vicious_gpu_bufobj_seen(size_t start, size_t len, int32_t borrowed, uint32_t kind, uint64_t arg,
                                  const void* object);
void vicious_gpu_bufobj_seen_gone(size_t memory, int32_t borrowed);
void vicious_gpu_bufobj_report(double frames);
uint64_t vicious_gpu_bufobj_check_hash(const uint8_t* bytes, size_t len);
int32_t vicious_gpu_seen_holding(size_t start, vicious_gpu_seen_desc* out);
size_t vicious_gpu_seen_meeting(size_t from, size_t to);
void vicious_gpu_seen_words(const vicious_gpu_seen_desc* desc, int32_t kind_only, vicious_gpu_text_sink sink, void* ctx);
int32_t vicious_gpu_object_state(size_t at, int32_t* in_class, int32_t* lock_open, const uint8_t** left,
                                      size_t* left_len);
int32_t vicious_gpu_rings_in_title(uint64_t frame);

/* copystat (diagnostics) */
void vicious_gpu_resource_census(vicious_gpu_census* out,
                             void (*largest)(void* ctx, uint64_t bytes, const uint8_t* what, size_t len),
                             void (*pool)(void* ctx, size_t start, size_t end, uint64_t host, uint32_t kind), void* ctx);
void vicious_gpu_log_video_memory(void);
uint32_t vicious_gpu_host_stamps(void);

/* finals (Held: an object the caller owns) */
void* vicious_gpu_held_new(void);
void vicious_gpu_held_drop(const void* held);
void vicious_gpu_finals_make(uint8_t cls, size_t start, size_t end, size_t origin, const uint8_t* what, size_t len);
void vicious_gpu_finals_end(size_t start, size_t end, uint8_t ended);
void vicious_gpu_finals_end_origin(uint8_t cls, size_t origin, uint8_t ended);
void vicious_gpu_finals_written(size_t at, size_t len, int32_t copy_back);
void vicious_gpu_finals_remapped(size_t at, size_t len);
void vicious_gpu_finals_reading(uint32_t reader);
void vicious_gpu_finals_read(size_t from, size_t len);
void vicious_gpu_finals_class_figures(uint8_t cls, vicious_gpu_finals_figures* out);
void vicious_gpu_finals_meeting(const void* held, size_t from, size_t to,
                                     void (*cb)(void* ctx, size_t start, size_t end, uint8_t cls, size_t held_bytes),
                                     void* ctx);

/* descriptor heaps and stage */
int32_t vicious_gpu_heap_dynamic(const void* heap, uint32_t n, uint32_t* base);
void vicious_gpu_heap_null_raw_uav_at(const void* heap, uint32_t slot);
void vicious_gpu_heap_raw_uav_at(const void* heap, uint32_t slot, void* buffer, uint64_t at, uint64_t len);
void vicious_gpu_stage_changed(uint64_t start, uint64_t end);
void vicious_gpu_stage_left(uint64_t start, uint64_t end);

/* host (pools by value: hostmem::Pool) */
int32_t vicious_gpu_host_present(void);
int32_t vicious_gpu_host_card_ready(void);
void* vicious_gpu_host_uav_buffer(uint32_t pool, uint64_t size);
/* As vicious_gpu_host_uav_buffer, a piece of a standing heap where one
   fits (VICIOUS_SMALL_BUFFERS_PLACED); not zeroed. */
void* vicious_gpu_host_uav_piece(uint32_t pool, uint64_t size);
void* vicious_gpu_host_uav_buffer_from(void* heap, uint64_t offset, uint64_t size);
/* As vicious_gpu_host_uav_buffer_from, made with tight alignment (a buffer
   under 64 KiB on a 4 KiB place of its heap). */
void* vicious_gpu_host_uav_buffer_from_tight(void* heap, uint64_t offset, uint64_t size);
/* `lead` bytes of the heap ahead of the buffer (a multiple of 64 KiB). */
void* vicious_gpu_host_uav_buffer_in_heap(uint32_t pool, uint64_t size, uint64_t lead, void** heap);
/* As vicious_gpu_host_uav_buffer_in_heap, over a GPU upload heap, the
   buffer mapped (its first byte in `data`); null where the device has none. */
void* vicious_gpu_host_mapped_buffer_in_heap(uint32_t pool, uint64_t size, uint64_t lead, void** heap,
                                                  uint8_t** data);
/* Whether the host device has GPU upload heaps: -1 before the device, 0, 1. */
int32_t vicious_gpu_host_gpu_upload_heaps(void);
void* vicious_gpu_host_shared_buffer(uint32_t pool, uint64_t size, uint8_t** data);
void* vicious_gpu_host_card_mapped_buffer(uint32_t pool, uint64_t size, int32_t uav, uint8_t** data);
void* vicious_gpu_host_upload_buffer(uint32_t pool, uint64_t size, uint8_t** data);
void* vicious_gpu_host_read_back_buffer(uint64_t len);
void vicious_gpu_host_note_buffer(const char* text, size_t len, void* resource, uint64_t size);
void vicious_gpu_host_copy_send(uint64_t number, const vicious_gpu_copy_up* copies, size_t n);
void vicious_gpu_host_heap_kind(void* resource, vicious_gpu_text_sink sink, void* ctx);
void vicious_gpu_host_trail(const uint8_t* text, size_t len);
uint64_t vicious_gpu_host_now_ms(void);
uint64_t vicious_gpu_host_ram_idle_ms(void);
uint64_t vicious_gpu_host_retired_waiting(void);
uint64_t vicious_gpu_host_private_resident(void);
uint64_t vicious_gpu_moment(void);
void vicious_gpu_layer_thread_starts(void);
/* A host texture's handle (the HostTexture itself, holding a reference of
   it): one more reference (the same handle back), one let go, its texture
   (borrowed: alive while the handle is). */
const void* vicious_gpu_host_texture_retain(const void* texture);
void vicious_gpu_host_texture_release(const void* texture);
void* vicious_gpu_host_texture_resource(const void* texture);

/* One range of a batch of refreshes for a host list (shadow: the copy,
 * mirror::Shadow*, borrowed; vicious_gpu_hostlist_defer_refresh_many). */
typedef struct vicious_gpu_list_refresh {
    const void* shadow;
    size_t address;
    size_t len;
    uint64_t declared;
    uint32_t who;
    uint32_t pad;
} vicious_gpu_list_refresh;
void vicious_gpu_list_fed_read(const void* list, uint64_t address, uint64_t len, uint32_t who, uint64_t declared);
int32_t vicious_gpu_list_first_use(const void* list, size_t key);
void vicious_gpu_list_keep(const void* list, void* resource);
void vicious_gpu_hostlist_wrote(const void* list, void (*sink)(void* ctx, size_t resource, const void* texture),
                                     void* ctx);
void vicious_gpu_hostlist_readback_writes(const void* list,
                                               void (*sink)(void* ctx, const void* shadow, size_t a, size_t b,
                                                            const size_t* declared, size_t n_declared),
                                               void* ctx);
void* vicious_gpu_hostlist_record_behind(const void* list, void (*record)(void* ctx, void* list), void* ctx);
void vicious_gpu_hostlist_defer_texture_backs(const void* list, void* const* backs, size_t n);
void vicious_gpu_hostlist_defer_readback_backs(const void* list, void* const* backs, size_t n);

/* hoststall */
uint64_t vicious_gpu_hoststall_begin(uint32_t kind, uint64_t size);
void vicious_gpu_hoststall_end(uint64_t began);
void vicious_gpu_hoststall_copy_lost(void);
void vicious_gpu_hoststall_set_role(uint8_t role);
int32_t vicious_gpu_hoststall_frame_thread(void);
int32_t vicious_gpu_hoststall_ahead_worker(void);

/* memory layout, texevents, titleviews, textures */
void vicious_gpu_texevents_ours(size_t at, size_t len);
void vicious_gpu_texevents_released(size_t at, size_t len);
void vicious_gpu_titleviews_aliases(size_t address, void (*cb)(void* ctx, size_t alias), void* ctx);
void vicious_gpu_titleviews_gone(size_t at, size_t len);
int32_t vicious_gpu_titleviews_shown(size_t at, size_t len);
int32_t vicious_gpu_texture_committed(size_t at, size_t len);
void vicious_gpu_passrec_flip(void);

/* poolheap */
int32_t vicious_gpu_poolheap_buffer(size_t start, uint64_t size, void** heap, uint64_t* offset);
int32_t vicious_gpu_poolheap_hold(void* buffer, void* heap);
/* VICIOUS_ALIAS_LET_GO: the alias pool heap `resource` is placed in (no
   reference taken), or null; the heaps of layouts the title replaced that
   are due for a look at `now` (ms), up to `most` (how many); and the look's
   end: how many view slots let go of a resource in each. */
void* vicious_gpu_poolheap_heap_of(void* resource);
size_t vicious_gpu_poolheap_replaced_due(uint64_t now, void** heaps, size_t most);
void vicious_gpu_poolheap_replaced_looked(uint64_t now, void* const* heaps, const uint64_t* let_go, size_t n);
void vicious_gpu_poolheap_refused(void);
void vicious_gpu_poolheap_line(void);
void* vicious_gpu_poolheap_bytes_behind(const void* const* runs, size_t n);
void vicious_gpu_poolheap_bytes_record(void* bytes, void* list);
void vicious_gpu_poolheap_bytes_not_recorded(void* bytes);
void vicious_gpu_poolheap_bytes_recorded(const void* last, void* bytes);

/* resource table (t: the title's resource object) */
int32_t vicious_gpu_resource_is_resource(void* t);
int32_t vicious_gpu_resource_texture_desc(void* t, uint32_t* flags, uint32_t* samples);
int32_t vicious_gpu_resource_console_row(void* t, int32_t* plain, uint64_t* pitch);
void vicious_gpu_resource_desc_text(void* t, vicious_gpu_text_sink sink, void* ctx);
int32_t vicious_gpu_resource_title_fills(void* t);
int32_t vicious_gpu_resource_host_wrote(void* t);
const void* vicious_gpu_resource_host_copy(void* t);
const void* vicious_gpu_resource_host_copy_made(void* t);
uint64_t vicious_gpu_resource_placed_textures(void);

/* viewhold */
int32_t vicious_gpu_viewhold_holding(void);
void vicious_gpu_viewhold_subs_on(int32_t on);
void vicious_gpu_viewhold_subs_take(uint64_t* out, size_t n);
int32_t vicious_gpu_viewhold_table_timed(void);
void vicious_gpu_viewhold_table_let_go(const uint8_t* file, size_t file_len, uint32_t line, int32_t write,
                                            uint64_t ns);

/* ---- bridges under mirror/shared.h's helpers ---- */
/* stall: a wait the calling thread took (vicious_gpu_stall_doing and _undo
 * are in gpustall.h). */
void vicious_gpu_stall_took(uint32_t which);
/* viewhold's sub-hold timing (0: not timed); cycles: the thread's at the start (0: not counted). */
uint64_t vicious_gpu_viewhold_sub_begin(uint32_t sub, uint64_t* cycles);
void vicious_gpu_viewhold_sub_end(uint32_t sub, uint64_t began, uint64_t cycles);
/* finals: whether final ranges meet [from, to); a copy's refresh of them (1: some met;
   copy is called for each part to take, plain for each part outside final ranges). */
int32_t vicious_gpu_finals_touches(size_t from, size_t to);
int32_t vicious_gpu_finals_refresh(const void* held, size_t from, size_t to, uint8_t path,
                                        size_t (*copy)(void* ctx, size_t a, size_t b), void* copy_ctx,
                                        void (*plain)(void* ctx, size_t a, size_t b), void* plain_ctx,
                                        size_t* copied);
/* the resource table's word for a kind (diagnostics). */
void vicious_gpu_resource_kind_name(uint32_t kind, vicious_gpu_text_sink sink, void* ctx);

/* ---- the C++'s exports (cpp/gpu/mirror/) ---- */

/* ---- bufahead.cpp ---- */
int32_t vicious_gpu_bufahead_on(void);
int32_t vicious_gpu_bufahead_drawing(void);
void vicious_gpu_bufahead_drawing_end(void);
void vicious_gpu_bufahead_written(uint64_t address, uint64_t len);
uint64_t vicious_gpu_bufahead_fetch_begin(void);
void vicious_gpu_bufahead_fetch_end(uint64_t began, uint64_t address, uint64_t len, const void* copy);

/* ---- byaddress.cpp ---- */
int32_t vicious_gpu_byaddr_ready(const void* list, const void* heap, const uint64_t* addresses, size_t n_addresses, const uint32_t* constants, size_t n_constants, int32_t writes, vicious_gpu_byaddr_ready_out* out);
void vicious_gpu_byaddr_report(double frames);

/* ---- copyback.cpp ---- */
void* vicious_gpu_copyback_behind(const void* const* runs, size_t n, uint64_t number, void (*moved)(void*, size_t), void* moved_ctx);
void vicious_gpu_copyback_back_drop(void* back);
void vicious_gpu_copyback_ran(void* const* backs, size_t n);
void* vicious_gpu_copyback_mapped(void* resource, const void* read, void* out);
int32_t vicious_gpu_copyback_texture_buffer(size_t resource, uint8_t case_value, size_t* out, const char** why);
void vicious_gpu_copyback_forget(size_t resource);
int32_t vicious_gpu_copyback_card_written(size_t resource);
int32_t vicious_gpu_copyback_item_block(size_t resource, uint32_t level, uint32_t slice, uint32_t pitch, uint32_t size, size_t* out, const char** why);
int32_t vicious_gpu_copyback_item_copy(size_t list, size_t block);
int32_t vicious_gpu_copyback_item_free(size_t block);
void vicious_gpu_copyback_check_read_buffer(size_t address);
void vicious_gpu_copyback_check_read_views(size_t query);
void vicious_gpu_copyback_check_read_water(uint8_t set, const size_t* cpus, size_t n, int32_t written);

/* ---- copyslab.cpp ---- */
void vicious_gpu_copyslab_frame(void);
void vicious_gpu_copyslab_report(void);
int32_t vicious_gpu_copyslab_card_counting(void);

/* ---- copystat.cpp ---- */
void vicious_gpu_copystat_add(uint32_t c, uint64_t n);
uint64_t vicious_gpu_copystat_count(uint32_t c);
void vicious_gpu_copystat_compared(size_t src, size_t len, size_t written);
void vicious_gpu_copystat_range(size_t src, size_t len, uint64_t us, uint32_t kind);
size_t vicious_gpu_copystat_where_wanted(const uint8_t* op, size_t op_len, uint8_t* out, size_t cap);
void vicious_gpu_copystat_where_note(const uint8_t* key, size_t key_len, const uint8_t* text, size_t text_len);
void vicious_gpu_copystat_command_took(const uint8_t* op, size_t op_len, double ms);
void vicious_gpu_copystat_card_waited(uint64_t us, const uint8_t* what, size_t what_len);
void vicious_gpu_copystat_recorded(uint64_t ns);
void vicious_gpu_copystat_submission_begins(void);
void vicious_gpu_copystat_submission_ends(uint64_t lock, uint64_t before);
void vicious_gpu_copystat_present_begins(void);
void vicious_gpu_copystat_presented(void);
void vicious_gpu_copystat_own_thread(void);
void vicious_gpu_copystat_fence_asked(size_t event);
void vicious_gpu_copystat_fence_set(size_t event);
void vicious_gpu_copystat_log(double frames);

/* ---- heapfeed.cpp ---- */
void vicious_gpu_heapfeed_hooked(void);
int32_t vicious_gpu_heapfeed_on(void);
void vicious_gpu_heapfeed_written(size_t address, size_t len, uint8_t event);
void vicious_gpu_heapfeed_cards_own(const size_t* ranges, size_t n);
void vicious_gpu_heapfeed_regions(const vicious_gpu_heapfeed_region* named, size_t n);
void vicious_gpu_heapfeed_transient_pool(size_t from, size_t to);
void vicious_gpu_heapfeed_flipped(void);
void vicious_gpu_heapfeed_layer_wrote(size_t at, size_t len);
int32_t vicious_gpu_heapfeed_queued(void);
void vicious_gpu_heapfeed_send(uint64_t number);
void vicious_gpu_heapfeed_line(double frames);
int32_t vicious_gpu_heapfeed_binding_stage(const uint8_t* stage, size_t stage_len, const uint8_t* hash, size_t hash_len, vicious_gpu_heapfeed_program* before);
void vicious_gpu_heapfeed_binding_end(const vicious_gpu_heapfeed_program* before);
int32_t vicious_gpu_heapfeed_submitting(size_t queue, size_t* before);
void vicious_gpu_heapfeed_submitting_end(size_t before);
int32_t vicious_gpu_heapfeed_released(int32_t* before);
void vicious_gpu_heapfeed_released_end(int32_t before);
void* vicious_gpu_heapfeed_reads_new(void);
void vicious_gpu_heapfeed_reads_drop(void* reads);
void vicious_gpu_heapfeed_reads_note(void* reads, uint64_t address, uint64_t len, uint32_t who, uint64_t declared);
void vicious_gpu_heapfeed_reads_check(void* reads);
void vicious_gpu_heapfeed_reads_reuse(void* reads);

/* ---- pieces.cpp ---- */
void vicious_gpu_pieces_open(size_t base, size_t len);
void vicious_gpu_pieces_not_reserved(size_t len);
int32_t vicious_gpu_pieces_holds(uint64_t at, uint64_t len);
void vicious_gpu_pieces_classes(size_t placed, size_t vertex);
int32_t vicious_gpu_pieces_make(size_t object, size_t vtable, size_t system, size_t len, uint16_t bind, uint64_t* out);
void vicious_gpu_pieces_unmade(uint64_t address);
void vicious_gpu_pieces_ended(size_t object, size_t system);
void vicious_gpu_pieces_released(size_t system, size_t len);
int32_t vicious_gpu_pieces_system(uint64_t address, uint64_t* out);
uint64_t vicious_gpu_pieces_readable(uint64_t at, uint64_t len, uint8_t reader);
void vicious_gpu_pieces_ours(size_t at, size_t len, uint8_t kind);
int32_t vicious_gpu_pieces_alias_source(size_t object, uint64_t size, uint64_t* out);

/* ---- placeline.cpp ---- */
uint64_t vicious_gpu_place_line_for(uint64_t budget);
void vicious_gpu_place_looked(uint64_t budget, uint64_t system, uint64_t used);
int32_t vicious_gpu_place_on(void);
const char* vicious_gpu_place_header(size_t* len);
int32_t vicious_gpu_place_columns(float out[4]);

/* ---- readbacks.cpp ---- */
void vicious_gpu_readbacks_back_drop(void* back);
void vicious_gpu_readbacks_land(void* const* backs, size_t n);

/* ---- regions.cpp ---- */
void vicious_gpu_regions_reserved(size_t base, size_t len, uint32_t kind, uint64_t flags, uint32_t protect, int32_t title_placed);
int32_t vicious_gpu_regions_is_wc_heap(uint32_t kind, uint64_t flags, uint32_t protect);
int32_t vicious_gpu_regions_touches_owned(size_t at, size_t len);
uint64_t vicious_gpu_regions_pool_placements(void);
int32_t vicious_gpu_regions_pool_range_of(size_t address, size_t* start, size_t* end);
void vicious_gpu_regions_pool_ranges(void (*f)(void*, size_t, size_t), void* ctx);
void vicious_gpu_regions_reservation_ranges(void (*f)(void*, size_t, size_t), void* ctx);
void vicious_gpu_regions_graphics_heap(void (*f)(void*, size_t, size_t), void* ctx);
int32_t vicious_gpu_regions_in_execute_read(size_t at, size_t len);
uint64_t vicious_gpu_regions_told(void);
/* The runtime's mapped pages (vicious_hle_xmem_mapped_pages): every 64 KiB
   page of [from, to) a view shows, as its address, its section and its
   place there; 0 with nothing pushed while a mapping call holds the
   table. Given once, at the runtime's start; the first given stays. */
typedef int32_t (*vicious_gpu_mapped_pages_ask)(uintptr_t from, uintptr_t to,
                                                void (*push)(void* context, uintptr_t at, uintptr_t section,
                                                             size_t index),
                                                void* context);
void vicious_gpu_regions_mapped_pages_from(vicious_gpu_mapped_pages_ask ask);
void vicious_gpu_regions_refused(uint32_t kind, size_t at, size_t len);
void vicious_gpu_regions_on_card(size_t dst, size_t src, size_t len);

/* ---- safecopy.cpp ---- */
void vicious_gpu_safecopy_not_in_place_take(uint64_t* out);
void vicious_gpu_safecopy_steps_line(double frames);

/* ---- shadow_exports.cpp ---- */
void vicious_gpu_shadow_used_by(const void* shadow, const void* self_arc, const void* list, uint64_t address, uint64_t len, uint32_t who, uint64_t declared);
void vicious_gpu_shadow_refresh(const void* shadow, const void* self_arc, const void* list, uint64_t address, uint64_t len, uint32_t who, uint64_t declared);
int32_t vicious_gpu_shadow_refresh_asked(const void* shadow, const void* self_arc, const void* list, uint64_t address, uint64_t len);
int32_t vicious_gpu_shadow_owned_use(const void* shadow, const void* self_arc, const void* list, uint64_t address, uint64_t asked, uint32_t who, uint64_t declared);
void vicious_gpu_shadow_refresh_exact(const void* shadow, const void* self_arc, const void* list, uint64_t address, uint64_t len, uint32_t who, uint64_t declared);
void vicious_gpu_shadow_gpu_writes(const void* shadow, const void* self_arc, const void* list, uint64_t address, uint64_t len);
/* One refresh of a batch (shadow: the C++ copy; arc: its handle, borrowed). */
typedef struct vicious_gpu_shadow_refresh_item {
    const void* shadow;
    const void* arc;
    uint64_t address;
    uint64_t len;
    uint64_t declared;
    uint32_t who;
    uint32_t pad;
} vicious_gpu_shadow_refresh_item;
void vicious_gpu_shadow_refresh_many(const void* list, const vicious_gpu_shadow_refresh_item* items, size_t n);
uint64_t vicious_gpu_shadow_counter(uint32_t which, size_t slot, uint32_t op, uint64_t n);
void vicious_gpu_shadow_card_stats(uint64_t out[10]);
void vicious_gpu_shadow_ram_figures(uint64_t out[10]);
uint64_t vicious_gpu_shadow_ram_trim_pool(void);
void vicious_gpu_shadow_back_line(double frames);
void vicious_gpu_shadow_register(size_t resource, uint64_t start, uint64_t len);
void vicious_gpu_shadow_unregister(size_t resource, uint64_t start);
int32_t vicious_gpu_shadow_object_written(const void* object);
void vicious_gpu_shadow_memory_line(void);

/* ---- streamed.cpp ---- */
void vicious_gpu_streamed_placed(const vicious_gpu_streamed_windows* windows, const size_t* chunks, size_t n);
void vicious_gpu_streamed_filled(const vicious_gpu_streamed_windows* windows, size_t memory, size_t len);
void vicious_gpu_streamed_released(const vicious_gpu_streamed_windows* windows, size_t title, size_t size, uint8_t how);
int32_t vicious_gpu_streamed_alias(size_t at, size_t* out);
void vicious_gpu_streamed_report(double frames);

/* ---- titlemem.cpp ---- */
int32_t vicious_gpu_titlemem_on_wine(void);
int32_t vicious_gpu_titlemem_read_title(const uint8_t* src, uint8_t* dst, size_t len);
int32_t vicious_gpu_titlemem_read_into(const uint8_t* src, uint8_t* dst, size_t len, const uint8_t* file, size_t file_len, uint32_t line);
void vicious_gpu_titlemem_copy_mapped(uint8_t* dst, const uint8_t* src, size_t len, int32_t title_dst, const uint8_t* file, size_t file_len, uint32_t line);

/* ---- titlewatch.cpp ---- */
int32_t vicious_gpu_titlewatch_on(void);
void vicious_gpu_titlewatch_record(uint8_t site, size_t at, size_t len, const uint8_t* file, size_t file_len, uint32_t line);
void vicious_gpu_titlewatch_frame(void);
void vicious_gpu_titlewatch_canary_install(size_t base, int32_t known);

/* ---- vmcalls.cpp ---- */
void vicious_gpu_vmcalls_count(uint32_t kind, uint64_t us);
void vicious_gpu_vmcalls_mapping_note(size_t what, uint64_t n);
void vicious_gpu_vmcalls_mapping_change(int32_t scatter, size_t at, size_t image, int32_t map, uint64_t pages);
void vicious_gpu_vmcalls_report(double frames);

/* ---- watch.cpp ---- */
void vicious_gpu_watch_ask_once_end(void);
void vicious_gpu_watch_wrote(size_t at, size_t len);
void vicious_gpu_watch_kernel_write_begins(size_t at, size_t len, const uint8_t* file, size_t file_len, uint32_t line);
void vicious_gpu_watch_kernel_wrote(size_t at, size_t len);
void vicious_gpu_watch_remapping_begin(size_t at, size_t len, uint64_t* id, int64_t* since);
void vicious_gpu_watch_remapping_end(uint64_t id, int64_t since);
uint64_t vicious_gpu_watch_reading_begin(size_t at, size_t len);
void vicious_gpu_watch_reading_end(uint64_t id);
void vicious_gpu_watch_remapped(size_t at, size_t len);
void vicious_gpu_watch_view_again(size_t at, size_t len);
void vicious_gpu_watch_view_short(uint32_t why, size_t n);
void vicious_gpu_watch_view_call(int32_t map, size_t pages, size_t alive);
void vicious_gpu_watch_view_cut(size_t again);
void vicious_gpu_watch_locks_state(int32_t* guards_held, int32_t* journal_held, vicious_gpu_text_sink sink, void* ctx);
void vicious_gpu_watch_lock_waits_take(uint64_t* out);
void vicious_gpu_watch_remaps_take(uint64_t* out);
void vicious_gpu_watch_view_calls_take(uint64_t* out);
uint64_t vicious_gpu_watch_views_alive(void);
void vicious_gpu_watch_slow_asks(uint64_t* out);

/* ---- wcheap.cpp ---- */
void vicious_gpu_wcheap_ring_filling(int32_t entering);
void vicious_gpu_wcheap_taken_rings_making(int32_t entering);
void vicious_gpu_wcheap_object_rings_making(int32_t entering);
void vicious_gpu_wcheap_creating(uint16_t bind, uint16_t mem_flags, int32_t allocates, int32_t initial_data);
void vicious_gpu_wcheap_create_ended(int32_t ok);
void vicious_gpu_wcheap_created_borrowed(const vicious_gpu_wcheap_resource* r);
void vicious_gpu_wcheap_borrowed_releases_seen(void);
void vicious_gpu_wcheap_buffer_releasing(const vicious_gpu_wcheap_resource* r);
void vicious_gpu_wcheap_locked(const vicious_gpu_wcheap_lock* lock);
void vicious_gpu_wcheap_unlocking(const vicious_gpu_wcheap_lock* lock);
void vicious_gpu_wcheap_created(const vicious_gpu_wcheap_resource* r, int32_t initial_data);
void vicious_gpu_wcheap_released(size_t memory, uint8_t cpu_kind);
void vicious_gpu_wcheap_ended_by_us(size_t start, size_t end, size_t origin);
void vicious_gpu_wcheap_report(double frames);

/* ---- writers.cpp ---- */
void vicious_gpu_writers_title_chain(uint64_t* out, size_t frames);
void vicious_gpu_writers_chain_text(const uint64_t* chain, vicious_gpu_text_sink sink, void* ctx);

#ifdef __cplusplus
}  /* extern "C" */
#endif

/* The graphics layer's memory modules (cpp\gpu\memory\): their exports,
   and the calls they make into the rest of the layer. Objects cross as their
   COM pointers. */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- the rest of the layer, for the memory modules ---- */

/* The host device (borrowed), or NULL before it is made. */
void* vicious_gpu_host_device(void);
/* Names a host object (when names are on). */
void vicious_gpu_name(void* object, const char* text, size_t len);
/* Ends the run with a host failure. */
void vicious_gpu_fail(const char* text, size_t len);
/* The number of the last host submission finished. */
uint64_t vicious_gpu_finished(void);
/* The frames presented so far. */
/* Runs `f` with the end-of-run summaries. */
void vicious_gpu_on_exit(void (*f)(void));
/* A host stall measure (`VICIOUS_HOST_STALL`) of kind `kind`, or NULL when off. */
void* vicious_gpu_stall_begin(uint32_t kind, uint64_t size);
void vicious_gpu_stall_end(void* token);
/* Whether this thread records, renders or submits frames. */
int32_t vicious_gpu_frame_thread(void);
/* A mapped upload buffer of the host's (referenced: the caller releases it). */
int32_t vicious_gpu_upload_buffer(size_t pool, uint64_t size, void** buffer, uint8_t** data);
/* The card's memory: budget, in use, and the PC's shared budget, in use. */
int32_t vicious_gpu_video_memory(uint64_t out[4]);
/* The card's own and the shared group: budget, in use, reservation, available. */
int32_t vicious_gpu_video_memory_groups(uint64_t out[8]);
/* A host queue's clock now and its frequency. */
int32_t vicious_gpu_queue_clock(size_t queue, uint64_t* now, uint64_t* hz);

/* ---- hostmem.cpp ---- */

typedef struct vicious_gpu_account {
    uint64_t pools[13][2];
    uint64_t free[2];
    uint64_t streamed_free;
} vicious_gpu_account;

const char* vicious_gpu_hostmem_pool_name(size_t pool, size_t* len);
void vicious_gpu_hostmem_committed(size_t pool, const void* heap_properties, void* resource);
/* The read-back pool's number (memory::Pool::ReadBack). */
#define VICIOUS_GPU_POOL_READ_BACK ((size_t)10)
void vicious_gpu_hostmem_heap(size_t pool, void* heap);
void vicious_gpu_hostmem_now(vicious_gpu_account* out);
uint64_t vicious_gpu_hostmem_total(const vicious_gpu_account* a, size_t place);
/* The pools on `place` that hold bytes, largest first: their number. */
size_t vicious_gpu_hostmem_largest(const vicious_gpu_account* a, size_t place, size_t pools[13], uint64_t bytes[13]);
void vicious_gpu_hostmem_title_wc_heap(size_t allocator);
/* 1 when it wrote a line after the title's frame reset (the caller adds the alias pool's). */
int32_t vicious_gpu_hostmem_second(void);
/* The title's frame reset: the memory now and 3, 15, 45 s after (every build). */
void vicious_gpu_hostmem_frame_reset(void);
/* The alias pool's counts, at and after a frame reset (every build). */
void vicious_gpu_poolheap_reset_line(void);

/* ---- staging.cpp ---- */

typedef struct vicious_gpu_piece {
    void* buffer; /* referenced: the taker releases it */
    uint64_t offset;
    uint8_t* data;
    int64_t arena; /* -1: a buffer of its own */
} vicious_gpu_piece;

typedef void (*vicious_gpu_staging_made)(void* ctx, int32_t arena, uint64_t bytes);
void* vicious_gpu_staging_new(const char* name, size_t len, vicious_gpu_staging_made made, void* ctx);
/* 1: cut; 0: `want` filled (length, own). */
int32_t vicious_gpu_staging_cut(void* staging, uint64_t len, vicious_gpu_piece* out, uint64_t want[2]);
/* With what `vicious_gpu_staging_make` made (taken): 1 cut; 0 not fit, `made` kept. */
int32_t vicious_gpu_staging_cut_with(void* staging, uint64_t len, void** made, vicious_gpu_piece* out);
void vicious_gpu_staging_taken(void* staging, int64_t arena, uint64_t number);
/* Makes what a want asked: an opaque made, or NULL. */
void* vicious_gpu_staging_make(void* staging, uint64_t len, int32_t own);
void vicious_gpu_staging_made_drop(void* made);

/* `VICIOUS_UPLOAD_QUEUE` (on unless 0): textures filled for the first time
   go up on the copy queue, and the texture events' and the pieces' full
   upload buffers are kept and cut from again once every copy out of them
   has finished. Read once. */
int32_t vicious_gpu_upload_queue_on(void);
/* 1 when the caller's reference is the only one `buffer` has (every piece
   cut from it was let go, the copies out of it among them). */
int32_t vicious_gpu_upload_unshared(void* buffer);
/* Counts for the upload queue's line, by VICIOUS_GPU_UPLOAD_*. */
enum {
    VICIOUS_GPU_UPLOAD_TEXTURES = 0,       /* textures sent up on the copy queue */
    VICIOUS_GPU_UPLOAD_COPIES = 1,         /* their copies */
    VICIOUS_GPU_UPLOAD_BYTES = 2,          /* their bytes */
    VICIOUS_GPU_UPLOAD_LISTS = 3,          /* copy queue lists of theirs */
    VICIOUS_GPU_UPLOAD_TEXTURE_AGAIN = 4,  /* texture events' upload buffers cut from again */
    VICIOUS_GPU_UPLOAD_TEXTURE_NEW = 5,    /* texture events' upload buffers made */
    VICIOUS_GPU_UPLOAD_PIECES_AGAIN = 6,   /* pieces' upload buffers cut from again */
    VICIOUS_GPU_UPLOAD_PIECES_NEW = 7,     /* pieces' upload buffers made */
    VICIOUS_GPU_UPLOAD_COUNTS = 8
};
void vicious_gpu_upload_queue_count(uint32_t what, uint64_t n);
/* The counts since the last line, per frame over `frames` frames (Debug). */
void vicious_gpu_upload_queue_line(double frames);

/* ---- allocators.cpp ---- */

int32_t vicious_gpu_allocators_open(size_t kind, void* list, void** lease);
int32_t vicious_gpu_allocators_create(size_t kind, void* device, void** lease, void** list);
int32_t vicious_gpu_allocators_closed_list(size_t kind, void* device, void** list);
void vicious_gpu_allocators_lease_closed(void* lease);
void vicious_gpu_allocators_lease_drop(void* lease);
void vicious_gpu_allocators_ram_figures(uint64_t out[3]);
uint64_t vicious_gpu_allocators_ram_trim_free(size_t keep);
void vicious_gpu_allocators_skipped(void);
// Hydrogen phase 8.4b: a host list not sent as it did no work.
void vicious_gpu_allocators_dropped(void);
// Host lists with no work not sent since the last call (the fps line's count).
uint64_t vicious_gpu_allocators_dropped_take(void);
void vicious_gpu_allocators_sent_untouched(void);
void vicious_gpu_allocators_log(double frames);

/* ---- heaptrack.cpp ---- */

int32_t vicious_gpu_heaptrack_on(void);
void vicious_gpu_heaptrack_made(void* at, size_t size);
void vicious_gpu_heaptrack_freed(void* at, size_t size);
void vicious_gpu_heaptrack_start(void);

/* A run of 64 KiB tiles; NULL for none. */
void* vicious_gpu_heaps_tiles(void* device, size_t kind, size_t pool, uint64_t len);
void* vicious_gpu_heaps_tiles_heap(const void* tiles);
// Dynamic resolution (cpp\gpu\memory\dynres.cpp): the scale the render is
// held to (1: no limit); whether a step can be taken and the scale the
// settings ask for (the DLSS side, every frame of the title's render thread).
float vicious_gpu_dynres_held(void);
void vicious_gpu_dynres_state(int32_t allowed, float asked);
// The tiles hold ray-tracing structures: their heap asked of the host's
// residency at high (once a heap).
void vicious_gpu_heaps_tiles_structures(void* device, const void* tiles);
uint64_t vicious_gpu_heaps_tiles_at(const void* tiles);
void vicious_gpu_heaps_tiles_drop(void* tiles);
void vicious_gpu_heaps_counts(uint64_t out[5]);
void vicious_gpu_heaps_ram_pc_made(uint64_t out[2]);
int32_t vicious_gpu_heaps_ram_spare_pc(uint64_t* bytes);
int32_t vicious_gpu_heaps_ram_release_spare_pc(uint64_t out[2]);
void vicious_gpu_heaps_ahead_report(void);

/* ---- cardmem.cpp ---- */

typedef struct vicious_gpu_figures {
    uint64_t budget, system, used;
} vicious_gpu_figures;

void vicious_gpu_cardmem_ask(uint64_t budget);
int32_t vicious_gpu_cardmem_figures(vicious_gpu_figures* out);
/* The card's own memory in bytes (0 before the host device is made). */
uint64_t vicious_gpu_cardmem_own(void);
uint64_t vicious_gpu_cardmem_target(const vicious_gpu_figures* f);
uint64_t vicious_gpu_cardmem_reserve(const vicious_gpu_figures* f);
void vicious_gpu_cardmem_ask_texture_drop(uint32_t levels);
uint32_t vicious_gpu_cardmem_texture_drop(void);
/* VICIOUS_STREAM_PRESSURE: the levels below the title's choice for a
   streamed texture in `band` (0 the coarsest, 3 the nearest): the texture
   detail's, or the streaming pressure's where that asks for more; and the
   pressure's step, once a presented frame. */
uint32_t vicious_gpu_cardmem_band_drop(uint32_t band);
void vicious_gpu_cardmem_pressure_tick(void);
void vicious_gpu_cardmem_texture_drop_placed(void);
/* The texture detail's menu line (static): empty when it takes effect. */
const char* vicious_gpu_cardmem_texture_drop_status(void);
int32_t vicious_gpu_cardmem_may_grow(uint64_t bytes);
int32_t vicious_gpu_cardmem_may_place(uint64_t bytes);
int32_t vicious_gpu_cardmem_share_pool(void);
/* VICIOUS_ALIAS_SHARE_BY_NEED: whether a placement of the alias pool may
   still share by its need, and whether one of `own` bytes (members with
   memory of their own each) does (`own` 0: whether one did). */
int32_t vicious_gpu_cardmem_may_share_by_need(void);
int32_t vicious_gpu_cardmem_share_by_need(uint64_t own);
/* 0 auto, 1 on, 2 off, 3 report, 4 verify, 5 textures. */
int32_t vicious_gpu_cardmem_alias_mode(void);
uint64_t vicious_gpu_cardmem_placed_since(void);
void vicious_gpu_cardmem_add(size_t what, uint64_t n);
/* `VICIOUS_CARD_LINE`: the idle time of loose copies, `ms` as asked. */
uint64_t vicious_gpu_cardmem_card_line_idle_ms(uint64_t ms);

/* ---- frametime.cpp ---- */

int32_t vicious_gpu_frametime_on(void);
/* The frame CSV's columns it adds (static). */
const char* vicious_gpu_frametime_header(void);
int32_t vicious_gpu_frametime_columns(float out[7]);
/* Each present: the slow-frame lines (VICIOUS_LONG_FRAMES). */
void vicious_gpu_frametime_present(uint64_t interval_us, const uint64_t sums[4]);

/* ---- framecap.cpp ---- */

/* At each game tick's start (before the driver's Reflex sleep): held to its
   slot while VICIOUS_FRAME_CAP is set; at its end: the simulation's time. */
void vicious_gpu_framecap_tick_begin(void);
// The frames generated to each of the title's now (0: none), told by frame
// generation at each change, for the cap at the screen's refresh.
void vicious_gpu_framecap_generated(uint32_t each);
// Whether frame generation made frames for the title's frame just presented
// (0: shown as it is): the cap gives the title the whole cap while none are
// made (VICIOUS_FRAME_CAP_FOLLOWS_GENERATION).
void vicious_gpu_framecap_frame_generated(int made);
/* What the frame cap counts: 1 every frame shown (frame generation's too),
   0 the title's frames. */
void vicious_gpu_framecap_tick_end(void);
/* Each swap chain Present call: its time. */
void vicious_gpu_framecap_presented(uint64_t us);

/* ---- cardzones.cpp ---- */

typedef struct vicious_gpu_sending {
    uint64_t submission;
    uint64_t clock;
    uint8_t behind;
} vicious_gpu_sending;

typedef struct vicious_gpu_targets {
    uint64_t width;
    uint32_t height;
    uint8_t count;
    int32_t formats[8];
    int32_t has_depth;
    int32_t depth;
} vicious_gpu_targets;

int32_t vicious_gpu_cardzones_times(void);
int32_t vicious_gpu_cardzones_all_kinds(void);
int32_t vicious_gpu_cardzones_on(void);
void vicious_gpu_cardzones_frame(void);
void vicious_gpu_cardzones_title_records(const char* what, size_t len, const char** was, size_t* was_len);
void* vicious_gpu_cardzones_onlist_new(void);
void vicious_gpu_cardzones_onlist_drop(void* zones);
void vicious_gpu_cardzones_onlist_reset(void* zones);
uint64_t vicious_gpu_cardzones_mark_key(void* zones, uint64_t what);
void vicious_gpu_cardzones_marked(void* list, void* zones, uint64_t key, const char* name, size_t len, int32_t is_static);
uint64_t vicious_gpu_cardzones_draw_key(uint64_t pso, int32_t compute, uint64_t targets_key);
void vicious_gpu_cardzones_triangle(void* zones, uint32_t vertices, uint32_t instances);
void vicious_gpu_cardzones_close(void* list, void* zones);
void vicious_gpu_cardzones_landed(size_t queue, void* zones, vicious_gpu_sending sent);
void vicious_gpu_cardzones_layer(void* list, int32_t ahead, const char* name, size_t len);
void vicious_gpu_cardzones_layer_close(void* list);
void vicious_gpu_cardzones_behind(size_t queue, uint8_t what);
void vicious_gpu_cardzones_sending(size_t queue);
vicious_gpu_sending vicious_gpu_cardzones_sent_at(void);
void vicious_gpu_cardzones_layers_before(size_t run, size_t queue);
size_t vicious_gpu_cardzones_layers_sent(size_t runs, size_t queue);
void* vicious_gpu_cardzones_layers_take(void);
void vicious_gpu_cardzones_layers_unread(void);
size_t vicious_gpu_cardzones_layers_landed(void* const* layers, size_t len, size_t run, vicious_gpu_sending sent);
void vicious_gpu_cardzones_layer_drop(void* layer);
void vicious_gpu_cardzones_report(void);
const char* vicious_gpu_cardzones_pipeline_name(int32_t compute, const char* const* stages, const size_t* stage_lens,
                                                const char* const* hashes, const size_t* hash_lens, size_t count);
const char* vicious_gpu_cardzones_pipeline_at(const char* programs, size_t programs_len, int32_t compute, int32_t mesh,
                                              int32_t traces, const vicious_gpu_targets* t);

/* ---- 6.3: sparse buffers and the memory saver (cpp\gpu\memory\sparse.cpp) ---- */
/* The rule for `kib` of installed RAM (1 on); `warn`: the low-RAM warning's. */
int32_t vicious_gpu_memory_saver_policy(uint64_t kib, int32_t warn);
/* -1 automatic, 0 off, 1 on. */
void vicious_gpu_memory_saver_set(int32_t choice);
int32_t vicious_gpu_memory_saver_enabled(void);
/* Classes: 0 positions, 1 structures, 2 geometry. */
void vicious_gpu_sparse_whole(size_t cls);
/* 1 and `id`, the resource (referenced: the caller releases it) and the
   chunk count; 0 where none could be made. */
int32_t vicious_gpu_sparse_new(uint64_t size, uint64_t chunk, int32_t state, size_t cls, uint64_t* id, void** resource,
                               uint64_t* width);
void vicious_gpu_sparse_drop(uint64_t id);
int32_t vicious_gpu_sparse_span(uint64_t id, uint64_t at, uint64_t len, uint32_t* first, uint32_t* last);
void vicious_gpu_sparse_release(uint64_t id, uint32_t first, uint32_t last);
void vicious_gpu_sparse_send(void);
/* tier, buffers, reserved, held, mapped, whole, refused, maps, unmaps. */
void vicious_gpu_sparse_counts(size_t cls, uint64_t out[9]);
/* Runs `f(ctx)` once the submissions sent so far have finished. */
void vicious_gpu_retire_with(void (*f)(void* ctx), void* ctx);
/* As host::retire of a resource: its reference is let go once the
   submissions sent so far have finished. */
void vicious_gpu_retire_resource(void* resource);
/* Calls `f(queue, ctx)` with the queue tile mappings go on (`unmap`: the
   unmapping pass), under the lock that orders them against submissions. */
void vicious_gpu_tiles_send(int32_t unmap, void (*f)(void* queue, void* ctx), void* ctx);
void vicious_gpu_geometry_tiles_sent(void);

/* ---- 6.3: the title's write-combined memory on demand, thread classes
   (cpp\gpu\memory\wcdemand.cpp) ---- */
void vicious_gpu_wcdemand_arm(size_t allocator);
int32_t vicious_gpu_wcdemand_on_demand(uint32_t kind, uint64_t flags, uint32_t protect);
void vicious_gpu_wcdemand_reserved(size_t base, size_t len, uint32_t protect);
void vicious_gpu_wcdemand_allocated(size_t allocator, size_t at, size_t len);
void vicious_gpu_wcdemand_freeing(size_t allocator, size_t at);
int32_t vicious_gpu_wcdemand_ram_figures(uint64_t out[6]);
void vicious_gpu_wcdemand_title_image(size_t base);
void vicious_gpu_wcdemand_set_thread_class(size_t cls);
size_t vicious_gpu_wcdemand_thread_class(void);

/* ---- 6.3: bytes over the bus (cpp\gpu\memory\busacct.cpp) ---- */
int32_t vicious_gpu_busacct_on(void);
/* The frame CSV's columns it adds (static). */
const char* vicious_gpu_busacct_header(void);
void vicious_gpu_busacct_add(size_t at, uint64_t bytes);
void vicious_gpu_busacct_queued(size_t cls, uint64_t bytes);
void vicious_gpu_busacct_texture(int32_t format, uint32_t row_pitch, uint32_t height, uint32_t depth);
/* `cls`: -1 none, 0 geometry, 1 constants, 2 shader. */
void vicious_gpu_busacct_asked(uint64_t id, uint64_t len, uint8_t place, int32_t cls);
void vicious_gpu_busacct_frame(void);
int32_t vicious_gpu_busacct_columns(float out[8]);
void vicious_gpu_busacct_report(void);

/* ---- 6.3: the process's RAM by owner (cpp\gpu\memory\ramacct.cpp) ---- */
void vicious_gpu_ramacct_title_default(intptr_t bytes);
void vicious_gpu_ramacct_process(uint64_t out[5]);
void vicious_gpu_ramacct_system(uint64_t out[3]);
/* The figures the account takes from the other modules: the pipelines
   kept, the driver's cache (drivercache.cpp), the texture pages given up,
   the copies' memory and the regions told of. */
typedef struct vicious_gpu_ram_others {
    uint64_t kept[4];
    int32_t has_driver;
    uint64_t driver[5];
    uint64_t given_up;
    uint64_t shadow[10];
    uint64_t told;
} vicious_gpu_ram_others;

/* ---- 6.3: the streamed textures' heaps and makes (cpp\gpu\memory\texheap.cpp);
   `desc` is a D3D12_RESOURCE_DESC. ---- */
/* A texture (referenced: the caller releases it), or NULL. */
void* vicious_gpu_texheap_texture(const void* desc, int32_t state, const char* file, size_t file_len,
                                  uint32_t line);
int32_t vicious_gpu_texheap_bytes(uint64_t out[2]);
/* The heaps' free bytes, and the most of them the trim counts as room. */
int32_t vicious_gpu_texheap_room(uint64_t out[2]);
/* VICIOUS_TEXTURE_RESIDENCY: 1 when textures the card only reads get the low
   residency priority (the default), 0 for the system's default. */
int32_t vicious_gpu_texheap_textures_low(void);
int32_t vicious_gpu_texmake_report_on(void);
void vicious_gpu_texmake_begin(uint8_t maker, uint8_t kind);
void vicious_gpu_texmake_end(int32_t made, const void* desc);
int32_t vicious_gpu_texmake_frame_makes(uint64_t* n, uint64_t* ns);
void vicious_gpu_texmake_kept_miss(void);
void vicious_gpu_texmake_let_go(const void* desc);
const char* vicious_gpu_texmake_header(void);
int32_t vicious_gpu_texmake_frame_columns(float out[24]);
void vicious_gpu_texmake_ahead(void* weak);
int32_t vicious_gpu_texmake_on_worker(void);
void vicious_gpu_texmake_ahead_made(void);
void vicious_gpu_texmake_ahead_wasted(void);
/* 1: the parked texture was taken over (the caller lets its reference go). */
int32_t vicious_gpu_texmake_park(uint8_t kind, const void* desc, void* texture, uint64_t bytes,
                                 int32_t state, uint32_t queued);
/* A parked texture (the caller owns the reference), or NULL. */
void* vicious_gpu_texmake_take(uint8_t kind, const void* desc, uint64_t* bytes, int32_t* state);
uint64_t vicious_gpu_texmake_evict_for_budget(void);
/* Submissions started so far. */
uint64_t vicious_gpu_started(void);

/* ---- 6.3: the title's paged memory (cpp\gpu\memory\pager.cpp) ---- */
typedef struct vicious_gpu_pager_title {
    size_t lock, lock_fn, unlock_fn, used, budget, starved, peak, categories;
    /* The title's pause reasons byte (VICIOUS_STREAM_LOAN); 0: not known. */
    size_t pause;
} vicious_gpu_pager_title;
int32_t vicious_gpu_pager_meets_window(uint64_t at, uint64_t len);
int32_t vicious_gpu_pager_in_arena(size_t at, size_t len);
void vicious_gpu_pager_install(const vicious_gpu_pager_title* title, int32_t (*in_flight)(size_t, size_t),
                               uint64_t budget);
void vicious_gpu_pager_open(size_t base, size_t len);
void vicious_gpu_pager_not_reserved(size_t len);
int32_t vicious_gpu_pager_alloc_map(uint8_t* map);
void vicious_gpu_pager_free_map(uint8_t* map);
int32_t vicious_gpu_pager_ram_figures(uint64_t out[5]);
/* The streamed pool for the streaming pressure: hand-outs refused since the
   start, the pool's use and its budget in bytes; 0 before the pool is open. */
int32_t vicious_gpu_pager_pressure_sample(uint64_t out[3]);
void vicious_gpu_pager_line(double frames);
/* The ray tracing (cpp\gpu\rt\): the structures named in the arena's memory
 * at [at, at + len) end (after the pieces' release); the arena's window opened. */
void vicious_gpu_rt_released(size_t at, size_t len);
void vicious_gpu_rt_window_opened(uint64_t base, uint64_t len);
void vicious_gpu_texevents_unmapped(size_t at, size_t len);
void vicious_gpu_texevents_placed_in(uint64_t base, uint64_t len, uint64_t out[3]);

#ifdef __cplusplus
}
#endif

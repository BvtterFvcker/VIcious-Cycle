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
/* The same with the PC's performance counter at that moment. */
int32_t vicious_gpu_queue_clocks(size_t queue, uint64_t* now, uint64_t* pc, uint64_t* hz);

/* ---- hostmem.cpp ---- */

typedef struct vicious_gpu_account {
    uint64_t pools[13][2];
    uint64_t free[2];
    uint64_t streamed_free;
} vicious_gpu_account;

const char* vicious_gpu_hostmem_pool_name(size_t pool, size_t* len);
void vicious_gpu_hostmem_committed(size_t pool, const void* heap_properties, void* resource);
/* What the host says a resource of `desc` (a D3D12_RESOURCE_DESC, or the same
   fields at the start of a D3D12_RESOURCE_DESC1), castable to the `count`
   formats at `casts`, takes: its bytes and its alignment. The answer is kept;
   0, and both 0, where the host gives none. Any thread. */
int32_t vicious_gpu_host_room(const void* desc, const uint32_t* casts, size_t count, uint64_t out[2]);
/* The read-back pool's number (memory::Pool::ReadBack). */
#define VICIOUS_GPU_POOL_READ_BACK ((size_t)10)
void vicious_gpu_hostmem_heap(size_t pool, void* heap);
/* The same for a heap in the card's memory whatever its description says. */
void vicious_gpu_hostmem_card_heap(size_t pool, void* heap);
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
/* The buffer of an arena nothing uses any more, to be let go once the caller's
   lock is; NULL where one spare arena or none is left. */
void* vicious_gpu_staging_give_back(void* staging);
/* Makes what a want asked: an opaque made, or NULL. */
void* vicious_gpu_staging_make(void* staging, uint64_t len, int32_t own);
void vicious_gpu_staging_made_drop(void* made);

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
int32_t vicious_gpu_allocators_pair(void* device, void** allocator, void** list);
void vicious_gpu_allocators_lease_closed(void* lease);
void vicious_gpu_allocators_lease_drop(void* lease);
void vicious_gpu_allocators_ram_figures(uint64_t out[3]);
void vicious_gpu_allocators_skipped(void);
/* The spare draw states kept now, their bytes, and how many were let go since the last call. */
void vicious_gpu_spare_states_now(size_t count, uint64_t bytes, uint64_t let_go);
/* What is kept spare, a line. */
void vicious_gpu_spares_line(void);
void vicious_gpu_allocators_sent_untouched(void);
void vicious_gpu_allocators_log(double frames);

/* A run of 64 KiB tiles; NULL for none. */
void* vicious_gpu_heaps_tiles(void* device, size_t pool, uint64_t len);
/* The heaps of placed buffers by kind (memory::HeapKind): how many, their
   bytes, and those free. */
void vicious_gpu_heaps_kinds(uint64_t out[7][3]);
void* vicious_gpu_heaps_tiles_heap(const void* tiles);
/* 1 where these tiles lie in the PC's memory (streamed geometry on a full card). */
int32_t vicious_gpu_heaps_tiles_far(const void* tiles);
/* Tiles on the card for a piece of streamed geometry that lies in the PC's memory; NULL while the card has no room. */
void* vicious_gpu_heaps_tiles_home(void* device, uint64_t len);
void vicious_gpu_heaps_far_home(uint64_t pieces, uint64_t bytes);
/* Bytes of streamed geometry in the PC's memory that go back to the card when it has room; what of them kept textures
   make room for. */
uint64_t vicious_gpu_heaps_far_waiting(void);
uint64_t vicious_gpu_heaps_far_asks(void);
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
void vicious_gpu_heaps_ahead_report(void);

/* ---- cardmem.cpp ---- */

typedef struct vicious_gpu_figures {
    uint64_t budget, system, used;
    /* Where the card is full for us; what of ours lies on it (0: not known). */
    uint64_t full, on_card;
} vicious_gpu_figures;

void vicious_gpu_cardmem_ask(uint64_t budget);
int32_t vicious_gpu_cardmem_figures(vicious_gpu_figures* out);
/* The card's own memory in bytes (0 before the host device is made). */
uint64_t vicious_gpu_cardmem_own(void);
uint64_t vicious_gpu_cardmem_target(const vicious_gpu_figures* f);
uint64_t vicious_gpu_cardmem_reserve(const vicious_gpu_figures* f);
/* Whether the card is full for us, or memory of ours was moved off it. */
int32_t vicious_gpu_cardmem_full(const vicious_gpu_figures* f);
void vicious_gpu_cardmem_ask_texture_drop(uint32_t levels);
/* The kept textures' bytes, told once a frame before their trim. */
void vicious_gpu_cardmem_kept(uint64_t bytes);
/* The streaming pressure's level (0: none) with the texture detail's drop at
   `drop`, for a choice of bands that moves the far ones nearer. */
uint32_t vicious_gpu_cardmem_band_level(uint32_t* drop);
/* The step-down ladder's level now (0: nothing given up; cpp/gpu/memory/cardmem.cpp). */
uint32_t vicious_gpu_cardmem_ladder_level(void);
/* The pressure's step, once a presented frame. */
void vicious_gpu_cardmem_pressure_tick(void);
int32_t vicious_gpu_cardmem_may_grow(uint64_t bytes);
int32_t vicious_gpu_cardmem_may_place(uint64_t bytes);
/* A title buffer's copy was refused by it and lies in the PC's memory: the textures make room for a while. */
void vicious_gpu_cardmem_copy_refused(uint64_t bytes);

/* What a full card keeps longest (cpp\gpu\memory\cardrank.cpp), for a heap or
   a resource with memory of its own. */
enum vicious_gpu_card_rank_of {
    VICIOUS_GPU_CARD_READ = 0,
    VICIOUS_GPU_CARD_DRAWN = 1
};
void vicious_gpu_card_rank(void* object, uint32_t rank);
void vicious_gpu_card_ranks(void* const* objects, size_t n, uint32_t rank);
/* Told on whichever thread meets it, with no lock of the memory modules held:
   memory was refused (let go of what stands unused); the card is under the
   system's figure again after it was over it (rank anew what must stay). */
enum vicious_gpu_card_event { VICIOUS_GPU_CARD_REFUSED = 0, VICIOUS_GPU_CARD_ROOM_AGAIN = 1 };
void vicious_gpu_card_listen(void (*f)(uint32_t event));
/* Whether `hr` says there was no memory (E_OUTOFMEMORY, ERROR_NOT_ENOUGH_MEMORY,
   ERROR_COMMITMENT_LIMIT): a refusal of the moment, not of the kind. */
int32_t vicious_gpu_card_no_memory(int32_t hr);
/* The same for `bytes` just refused: what stands unused was given back then,
   and the maker asks once more. */
int32_t vicious_gpu_card_refused(int32_t hr, uint64_t bytes);
/* A library says the card is nearly full: the same give-back, at most once a
   second. */
void vicious_gpu_card_warned(void);
int32_t vicious_gpu_cardmem_share_pool(void);
/* Whether a placement of the alias pool may
   still share by its need, and whether one of `own` bytes (members with
   memory of their own each) does (`own` 0: whether one did). */
int32_t vicious_gpu_cardmem_may_share_by_need(void);
int32_t vicious_gpu_cardmem_share_by_need(uint64_t own);
/* 0 auto, 1 on, 2 off, 3 report, 4 verify, 5 textures. */
int32_t vicious_gpu_cardmem_alias_mode(void);
void vicious_gpu_cardmem_add(size_t what, uint64_t n);

/* ---- frametime.cpp ---- */

/* Each present: the slow-frame lines (VICIOUS_LONG_FRAMES). */
void vicious_gpu_frametime_present(uint64_t interval_us, const uint64_t sums[4]);

/* ---- framecap.cpp ---- */

/* At each game tick's start (before the driver's Reflex sleep): held to its
   slot while VICIOUS_FRAME_CAP is set; at its end: the simulation's time. */
void vicious_gpu_framecap_tick_begin(void);
void vicious_gpu_framecap_tick_end(void);
/* A function called at each game tick's start, before the cap's hold, on
   the update thread (the 60 fps check, app/sixty.cpp); null: none. */
void vicious_gpu_framecap_watch(void (*each_tick)(void));
/* The frames generated to each of the title's now (0: none), told by frame
   generation at each change: the cap counts them too. */
void vicious_gpu_framecap_generated(uint32_t each);
/* Whether frame generation made frames for the title's frame just presented
   (0: shown as it is): the cap gives the title the whole cap while none are
   made. */
void vicious_gpu_framecap_frame_generated(int made);
/* The cap's slot, nanoseconds (0: no cap), and the slot to hold the ticks to
   in its place, a whole number of the screen's refreshes (0: the cap's own;
   cpp\gpu\host\screenbeat.cpp). */
uint64_t vicious_gpu_framecap_slot(void);
void vicious_gpu_framecap_screen(uint64_t slot_ns);
/* Each swap chain Present call: its time. */
void vicious_gpu_framecap_presented(uint64_t us);
/* 1 where the player wants no frame rate limit at all (VICIOUS_FRAME_RATE=1000,
   the launcher's pick; VICIOUS_STEP_G9=0: never). */
int32_t vicious_gpu_framecap_free(void);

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
/* The rule for `kib` of installed RAM (1 on). */
int32_t vicious_gpu_memory_saver_policy(uint64_t kib);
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
int32_t vicious_gpu_sparse_settled(uint64_t id, uint32_t first, uint32_t last);
void vicious_gpu_sparse_release(uint64_t id, uint32_t first, uint32_t last);
void vicious_gpu_sparse_send(void);
/* Streamed geometry that lies in the PC's memory goes back to the card as it has room, ahead of submission `number`; and
   whether bytes of a reserved buffer are on that way (their mapping not changed on the card yet). */
void vicious_gpu_sparse_home(uint64_t number);
int32_t vicious_gpu_sparse_on_the_way(const void* resource, uint64_t at, uint64_t len);
/* tier, buffers, reserved, held, mapped, whole, refused, maps, unmaps. */
void vicious_gpu_sparse_counts(size_t cls, uint64_t out[9]);
/* Runs `f(ctx)` once the submissions sent so far have finished. */
void vicious_gpu_retire_with(void (*f)(void* ctx), void* ctx);
/* As host::retire of a resource: its reference is let go once the
   submissions sent so far have finished. */
void vicious_gpu_retire_resource(void* resource);
/* As the two above for what the hold of heaps holds (host::Retiring: 1 a
 * placed texture, 2 a host copy of title memory, 3 ray tracing's structure
 * memory, 4 a slab of prebuilt structures), counted at `bytes` while it waits
 * for the lists live now (0 where another holder keeps it anyway). */
void vicious_gpu_retire_with_as(uint32_t kind, uint64_t bytes, void (*f)(void* ctx), void* ctx);
/* A placed texture. */
void vicious_gpu_retire_resource_as(uint64_t bytes, void* resource);
/* Calls `f(queue, ctx)` with the queue tile mappings go on (`unmap`: the
   unmapping pass), under the lock that orders them against submissions. */
void vicious_gpu_tiles_send(int32_t unmap, void (*f)(void* queue, void* ctx), void* ctx);

/* ---- 6.3: the title's write-combined memory on demand
   (cpp\gpu\memory\wcdemand.cpp) ---- */
void vicious_gpu_wcdemand_arm(size_t allocator);
int32_t vicious_gpu_wcdemand_on_demand(uint32_t kind, uint64_t flags, uint32_t protect);
void vicious_gpu_wcdemand_reserved(size_t base, size_t len, uint32_t protect);
void vicious_gpu_wcdemand_allocated(size_t allocator, size_t at, size_t len);
void vicious_gpu_wcdemand_freeing(size_t allocator, size_t at);

/* ---- 6.3: the process's memory (cpp\gpu\memory\ramacct.cpp) ---- */
void vicious_gpu_ramacct_process(uint64_t out[5]);
/* The memory Windows has promised the process (RAM and page file together),
   now and the most of the run, in bytes. */
void vicious_gpu_ramacct_promised(uint64_t out[2]);
/* 1 while the PC is short of memory: under 1 GiB of RAM free or 2 GiB left to
   promise, until there are twice both. */
int32_t vicious_gpu_ram_short(void);
/* 1 when `bytes` more fit into the PC's memory and 512 MB stay free behind them. */
int32_t vicious_gpu_ram_left(uint64_t bytes);

/* ---- 6.3: the streamed textures' heaps and makes (cpp\gpu\memory\texheap.cpp);
   `desc` is a D3D12_RESOURCE_DESC. ---- */
/* A texture (referenced: the caller releases it), or NULL. */
void* vicious_gpu_texheap_texture(const void* desc, int32_t state, const char* file, size_t file_len,
                                  uint32_t line);
/* The same for a texture made in barrier layout `layout`, one that never
   moves: it goes to the heaps of those. */
void* vicious_gpu_texheap_texture_in(const void* desc, int32_t layout, const char* file, size_t file_len,
                                     uint32_t line);
int32_t vicious_gpu_texheap_bytes(uint64_t out[2]);
/* The heaps' free bytes, and the most of them the trim counts as room. */
int32_t vicious_gpu_texheap_room(uint64_t out[2]);
/* The size of one heap of placed textures. */
uint64_t vicious_gpu_texheap_block(void);
/* From here on (`on`) the calling thread's textures are placed only where the
   heaps there are have room: NULL else, which is no fault. */
void vicious_gpu_texheap_fits_only(int32_t on);
/* Whether the textures the calling thread has placed from here on never move
   (mips/move.cpp): they get heaps of their own. */
void vicious_gpu_texheap_stays(int32_t how);
/* A mip handle's texture handed to the worker that makes them ahead (the
   job is taken over; vicious_gpu_mips_ahead_run), `first` before those that
   wait there. 0: the worker has too many, or there is none. */
int32_t vicious_gpu_texmake_ahead(void* job, int32_t first);
/* Submissions started so far. */
uint64_t vicious_gpu_started(void);

/* ---- 6.3: the title's paged memory (cpp\gpu\memory\pager.cpp) ---- */
typedef struct vicious_gpu_pager_title {
    size_t lock, lock_fn, unlock_fn, used, budget, starved, peak, categories;
    /* The title's pause reasons byte, and the byte that is not 0 in its pause
       menu (the pager's loans); 0: not known. */
    size_t pause, menu;
} vicious_gpu_pager_title;
int32_t vicious_gpu_pager_meets_window(uint64_t at, uint64_t len);
int32_t vicious_gpu_pager_in_arena(size_t at, size_t len);
void vicious_gpu_pager_install(const vicious_gpu_pager_title* title, int32_t (*in_flight)(size_t, size_t),
                               uint64_t budget);
void vicious_gpu_pager_open(size_t base, size_t len);
void vicious_gpu_pager_not_reserved(size_t len);
int32_t vicious_gpu_pager_alloc_map(uint8_t* map);
void vicious_gpu_pager_free_map(uint8_t* map);
/* The title asks its streaming for `bytes` to build a save or a load in. */
void vicious_gpu_pager_save_asked(uint64_t bytes);
/* A thread of the title's stands waiting for a load to end: told at each of
   its looks, a millisecond apart. */
void vicious_gpu_pager_load_waits(void);
/* The title's loader asks for the chunks of one load, one after another: before the first (`map` as in
   `vicious_gpu_pager_alloc_map`, all chunks in it; the resource; its number in the queue) and after the last. */
void vicious_gpu_pager_load_begins(const uint8_t* map, uint32_t resource, uint64_t queued);
void vicious_gpu_pager_load_ends(uint8_t* map, int32_t got);
/* A turn of that loader begins. */
void vicious_gpu_pager_turn_begins(void);
/* Whether the pool may lend past its budget now: a load is waited for, the streaming pause, the title holds the world. */
int32_t vicious_gpu_pager_lends(void);
/* A clock that stands still while the player is in the pause menu or the map,
   in milliseconds. */
uint64_t vicious_gpu_pager_played_ms(void);
/* Whether the player is there. */
int32_t vicious_gpu_pager_in_menu(void);
/* Whether the title's streamed pool is past the most it starts at: its textures then take the room the kept ones have. */
int32_t vicious_gpu_pager_past_start(void);
/* The streamed pool for the streaming pressure: hand-outs refused since the
   start, the pool's use and its budget in bytes, and of the use the blocks for
   the processor and for the card; 0 before the pool is open. */
int32_t vicious_gpu_pager_pressure_sample(uint64_t out[5]);
void vicious_gpu_pager_line(double frames);
/* The ray tracing (cpp\gpu\rt\): the structures named in the arena's memory
 * at [at, at + len) end (after the pieces' release); the arena's window opened. */
void vicious_gpu_rt_released(size_t at, size_t len);
void vicious_gpu_rt_window_opened(uint64_t base, uint64_t len);

#ifdef __cplusplus
}

/* `make`'s answer, asked once more where memory was refused. */
template <typename F>
auto vicious_gpu_card_asked(uint64_t bytes, F&& make) {
    auto hr = make();
    if (hr < 0 && vicious_gpu_card_refused(int32_t(hr), bytes) != 0) hr = make();
    return hr;
}
#endif

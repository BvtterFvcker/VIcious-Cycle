/* The title-specific part (cpp\game\), called by our C++. Plain C. */
#pragma once

#include <stddef.h>
#include <stdint.h>
#ifndef __cplusplus
#include <stdbool.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* ---- sgd5.cpp: the engine's shader file ---- */

typedef struct {
    size_t offset;        /* the marker's offset in the file */
    int32_t has_name;     /* the bytes before the record read as a name */
    size_t name_at, name_len;
    uint8_t kind;         /* 0x32 most shaders, 0x41 mesh, 0x3c compute, 0x40, 0x42 */
    size_t packed_at, packed_len;
    size_t unpacked_size;
} vicious_game_sgd5_record;

int32_t vicious_game_is_sgd5(const uint8_t* file, size_t len);
void vicious_game_sgd5_records(const uint8_t* file, size_t len,
                               void (*each)(void* context, const vicious_game_sgd5_record* record), void* context);
int32_t vicious_game_sgd5_unpack(const uint8_t* packed, size_t len, size_t unpacked_size,
                                 uint8_t* (*grow)(void* context, size_t size), void* context);

/* ---- tables.cpp: the title's tables (hooks, mips, subrender, settings) ----
   One exact build's offsets and bytes. Slices are a pointer and a count (a
   null pointer when empty); an optional part has `some`; an optional
   pointer is null when absent. */

typedef struct {
    const char* ptr;
    size_t len;
} vicious_game_str;
typedef struct {
    const uint8_t* ptr;
    size_t len;
} vicious_game_slice_u8;
typedef struct {
    const size_t* ptr;
    size_t len;
} vicious_game_slice_usize;
typedef struct {
    size_t rva;
    vicious_game_slice_u8 entry;
    vicious_game_slice_usize rip_relative;
} vicious_game_hooks_function;
typedef struct {
    size_t rva;
    vicious_game_slice_u8 old;
    vicious_game_slice_u8 new_;
} vicious_game_hooks_load;
typedef struct {
    const vicious_game_hooks_load* ptr;
    size_t len;
} vicious_game_slice_hooks_load;
typedef struct {
    size_t alloc_gpu_memory;
    size_t free_gpu_memory;
    size_t wants_d3d_resource;
    size_t check_hresult;
    size_t view_pool_alloc;
    size_t transient_page_release;
    size_t plane_layout;
    size_t bits_per_element;
    size_t new_rw;
    size_t alias_make_views;
    size_t alias_views_release;
    size_t buffer_release;
} vicious_game_hooks_pieces_calls;
typedef struct {
    size_t device;
    size_t device_main;
    size_t resource_iid;
    size_t buffer_desc;
    size_t placed_vtable;
    size_t vertex_vtable;
} vicious_game_hooks_pieces_globals;
typedef struct {
    vicious_game_hooks_function create;
    vicious_game_hooks_function lock;
    vicious_game_hooks_function graphics_root_view;
    vicious_game_hooks_function compute_root_view;
    vicious_game_hooks_function bvh_geometry;
    vicious_game_hooks_function uav_alias;
    vicious_game_slice_hooks_load loads;
    vicious_game_hooks_pieces_calls calls;
    vicious_game_hooks_pieces_globals globals;
    size_t graphics_address_at;
    size_t graphics_size_at;
    size_t graphics_dirty_at;
    size_t graphics_page_at;
    size_t compute_address_at;
    size_t compute_size_at;
    size_t compute_dirty_at;
} vicious_game_hooks_pieces;
typedef struct {
    bool some;
    vicious_game_hooks_pieces value;
} vicious_game_opt_hooks_pieces;
typedef struct {
    vicious_game_hooks_function place;
    vicious_game_hooks_function release;
    vicious_game_hooks_function release_map;
    vicious_game_hooks_function vertex_copy_fills[3];
} vicious_game_hooks_streamed_chunks;
typedef struct {
    bool some;
    vicious_game_hooks_streamed_chunks value;
} vicious_game_opt_hooks_streamed_chunks;
typedef struct {
    size_t substitute;
    size_t blocks;
    size_t bits;
    size_t getter;
    size_t set_getter;
    size_t copy_wanted;
    size_t new16;
    size_t plain_size;
} vicious_game_hooks_readback_calls;
typedef struct {
    vicious_game_hooks_function init;
    vicious_game_hooks_function alloc_map;
    vicious_game_hooks_function free_map;
    vicious_game_hooks_function span_encode;
    vicious_game_hooks_function readback_dest;
    vicious_game_hooks_readback_calls readback_calls;
    size_t lock;
    size_t lock_fn;
    size_t unlock_fn;
    size_t used;
    size_t budget;
    size_t starved;
    size_t peak;
    size_t categories;
    size_t prereserved;
    size_t prereserved_size;
    size_t window_a;
    size_t window_size;
    size_t window_b;
    /* The title's pause reasons (a byte), of which bit 1 is held while it
       holds the game until the streaming around a point is in; 0: not
       known. */
    size_t pause;
    /* Not 0 while the title stands in its pause menu or map, or loads a
       world (a byte); 0: not known. */
    size_t menu;
} vicious_game_hooks_stream_pager;
typedef struct {
    bool some;
    vicious_game_hooks_stream_pager value;
} vicious_game_opt_hooks_stream_pager;
typedef struct {
    uint32_t v0;
    vicious_game_str v1;
} vicious_game_u32_str;
typedef struct {
    const vicious_game_u32_str* ptr;
    size_t len;
} vicious_game_slice_u32_str;
typedef struct {
    vicious_game_hooks_function invoke;
    size_t id;
    vicious_game_slice_u32_str names;
} vicious_game_hooks_render_phases;
typedef struct {
    bool some;
    vicious_game_hooks_render_phases value;
} vicious_game_opt_hooks_render_phases;
typedef struct {
    bool some;
    vicious_game_hooks_function value;
} vicious_game_opt_hooks_function;
typedef struct {
    vicious_game_hooks_function binds[2];
    size_t written;
    size_t blocks;
} vicious_game_hooks_global_tables;
typedef struct {
    bool some;
    vicious_game_hooks_global_tables value;
} vicious_game_opt_hooks_global_tables;
typedef struct {
    vicious_game_hooks_function fills[2];
    size_t objects;
    size_t count;
    size_t made;
    size_t layout_at;
    size_t table_at;
} vicious_game_hooks_descriptor_tables;
typedef struct {
    bool some;
    vicious_game_hooks_descriptor_tables value;
} vicious_game_opt_hooks_descriptor_tables;
typedef struct {
    vicious_game_slice_usize rings;
    size_t thread_flags;
    uint8_t thread_mask;
    size_t live_counter;
    size_t snapshot_counter;
} vicious_game_hooks_watched_rings;
typedef struct {
    vicious_game_hooks_function ring_lock;
    vicious_game_hooks_function unlock;
    vicious_game_hooks_function release;
    vicious_game_hooks_function ring_fill;
    vicious_game_hooks_function taken_rings[4];
    vicious_game_hooks_function object_rings[1];
    vicious_game_hooks_function buffer_release;
    vicious_game_hooks_watched_rings watched_rings;
} vicious_game_hooks_wc_heap_writes;
typedef struct {
    bool some;
    vicious_game_hooks_wc_heap_writes value;
} vicious_game_opt_hooks_wc_heap_writes;
typedef struct {
    vicious_game_hooks_function pick;
    size_t caps;
    vicious_game_hooks_function render_size;
    vicious_game_hooks_function reset_sizes;
    size_t reset_request;
} vicious_game_hooks_upscaler_mode;
typedef struct {
    bool some;
    vicious_game_hooks_upscaler_mode value;
} vicious_game_opt_hooks_upscaler_mode;
typedef struct {
    size_t v0;
    uint64_t v1;
} vicious_game_usize_u64;
typedef struct {
    size_t v0;
    uint8_t v1;
    uint32_t v2;
} vicious_game_usize_u8_u32;
typedef struct {
    size_t v0;
    uint8_t v1[3];
} vicious_game_usize_u8x3;
typedef struct {
    vicious_game_usize_u64 wc_heap[2];
    size_t wc_heap_allocator;
    vicious_game_hooks_function wc_heap_alloc;
    vicious_game_hooks_function wc_heap_free;
    vicious_game_usize_u8_u32 alias_pages[2];
    size_t alias_page_table;
    vicious_game_usize_u8x3 alias_page_table_uses[4];
    vicious_game_usize_u8_u32 backbuffer_budget[2];
} vicious_game_hooks_capacities;
typedef struct {
    bool some;
    vicious_game_hooks_capacities value;
} vicious_game_opt_hooks_capacities;
typedef int32_t vicious_game_subrender_by;
enum {
    VICIOUS_GAME_SUBRENDER_BY_SLOT = 0,
    VICIOUS_GAME_SUBRENDER_BY_WORKER = 1,
    VICIOUS_GAME_SUBRENDER_BY_THREAD = 2,
    VICIOUS_GAME_SUBRENDER_BY_RANK = 3,
};
typedef int32_t vicious_game_subrender_fill;
enum {
    VICIOUS_GAME_SUBRENDER_FILL_ZERO = 0,
    VICIOUS_GAME_SUBRENDER_FILL_ONES = 1,
    VICIOUS_GAME_SUBRENDER_FILL_COPY = 2,
};
typedef struct {
    const uint32_t* ptr;
    size_t len;
} vicious_game_slice_u32;
typedef struct {
    uint32_t v0;
    int32_t v1;
} vicious_game_u32_i32;
typedef struct {
    const vicious_game_u32_i32* ptr;
    size_t len;
} vicious_game_slice_u32_i32;
typedef struct {
    size_t rva;
    size_t len;
    size_t stride;
    vicious_game_slice_usize rows;
    vicious_game_subrender_by by;
    vicious_game_subrender_fill fill;
    uint32_t sites;
    vicious_game_slice_u32 extra;
    vicious_game_slice_u32_i32 fields;
    vicious_game_slice_usize fix;
} vicious_game_subrender_table;
typedef struct {
    const vicious_game_subrender_table* ptr;
    size_t len;
} vicious_game_slice_subrender_table;
typedef struct {
    size_t v0;
    uint32_t v1;
} vicious_game_usize_u32;
typedef struct {
    const vicious_game_usize_u32* ptr;
    size_t len;
} vicious_game_slice_usize_u32;
typedef struct {
    size_t rva;
    vicious_game_slice_u8 old;
} vicious_game_subrender_site;
typedef struct {
    size_t rva;
    uint8_t bytes[5];
} vicious_game_mips_call_site;
typedef struct {
    vicious_game_subrender_site alloc;
    vicious_game_subrender_site free;
    size_t size;
    vicious_game_mips_call_site construct;
    size_t events_at;
    size_t event_create;
} vicious_game_subrender_async_queue;
typedef int32_t vicious_game_subrender_act;
enum {
    VICIOUS_GAME_SUBRENDER_ACT_CALL = 0,
    VICIOUS_GAME_SUBRENDER_ACT_COPY = 1,
};
typedef struct {
    const ptrdiff_t* ptr;
    size_t len;
} vicious_game_slice_isize;
typedef struct {
    bool some;
    size_t value;
} vicious_game_opt_usize;
typedef struct {
    vicious_game_mips_call_site call;
    size_t stride;
    vicious_game_subrender_by by;
    vicious_game_subrender_act act;
    vicious_game_slice_isize rows;
    vicious_game_opt_usize into;
} vicious_game_subrender_built;
typedef struct {
    const vicious_game_subrender_built* ptr;
    size_t len;
} vicious_game_slice_subrender_built;
typedef struct {
    size_t table;
    size_t create;
    size_t refresh;
    size_t allocate;
    size_t size;
} vicious_game_subrender_slot_viewports;
typedef struct {
    vicious_game_subrender_site v0;
    uint32_t v1;
} vicious_game_subrender_site_u32;
typedef struct {
    const vicious_game_subrender_site_u32* ptr;
    size_t len;
} vicious_game_slice_subrender_site_u32;
typedef struct {
    size_t v0;
    size_t v1;
} vicious_game_usize_usize;
typedef struct {
    size_t v0;
    size_t v1;
    uint8_t v2;
} vicious_game_usize_usize_u8;
typedef struct {
    const vicious_game_usize_usize* ptr;
    size_t len;
} vicious_game_slice_usize_usize;
typedef struct {
    vicious_game_subrender_site alloc;
    vicious_game_subrender_site free;
    size_t size;
    size_t constructor;
    vicious_game_usize_usize_u8 arrays[3];
    vicious_game_slice_usize_usize uses;
} vicious_game_subrender_particles;
typedef struct {
    vicious_game_slice_subrender_table tables;
    size_t wait_semaphores;
    size_t semaphore_create;
    vicious_game_slice_usize_u32 replay;
    size_t dirty_words;
    size_t run_phases;
    vicious_game_subrender_site count;
    vicious_game_subrender_site index_store;
    vicious_game_subrender_site tag_index;
    vicious_game_subrender_site rank_bounds[3];
    vicious_game_subrender_site async_compute;
    vicious_game_subrender_async_queue async_queue;
    vicious_game_subrender_site context_slots;
    vicious_game_subrender_site track_slots[6];
    vicious_game_subrender_site shadow_views[2];
    vicious_game_mips_call_site track_made;
    vicious_game_slice_subrender_built built;
    vicious_game_subrender_slot_viewports slot_viewports;
    vicious_game_slice_subrender_site_u32 grown;
    vicious_game_usize_usize reset;
    vicious_game_subrender_particles particles;
    size_t flag_at;
    size_t index_at;
    vicious_game_slice_u8 added;
} vicious_game_subrender_subrender;
typedef struct {
    size_t table;
    size_t record;
    size_t index[2];
    size_t thread_flags;
    uint32_t thread_mask;
    size_t camera;
    size_t perspective;
} vicious_game_hooks_viewports;
typedef struct {
    bool some;
    vicious_game_hooks_viewports value;
} vicious_game_opt_hooks_viewports;
typedef struct {
    vicious_game_hooks_function apply;
    vicious_game_hooks_function update;
    vicious_game_hooks_function needs_update;
    size_t current_at;
    size_t pending_flag_at;
    size_t restart_flag_at;
    size_t set_slot;
} vicious_game_hooks_settings_manager;
typedef struct {
    bool some;
    vicious_game_hooks_settings_manager value;
} vicious_game_opt_hooks_settings_manager;
typedef struct {
    size_t bits_per_element;
    size_t thread_id;
    size_t uav_target_create;
    size_t uav_target_create_square;
    size_t query_item_buffer;
    size_t fill_watersystemheightmap;
    size_t fill_heightmap_bc7;
    size_t fill_rgba8_256x128;
    size_t gpu_address;
    size_t cmdlist_begin;
    size_t free;
} vicious_game_hooks_copy_back_calls;
typedef struct {
    size_t region_map_layout;
    size_t views[3];
    size_t query_sampler;
    size_t query_scale;
    size_t context_list;
    size_t context_begin;
    size_t tls_thread_id;
    size_t tls_thread_id_set;
} vicious_game_hooks_copy_back_globals;
typedef struct {
    size_t v0;
    size_t v1;
    size_t v2;
} vicious_game_usize_usize_usize;
typedef struct {
    size_t slot;
    vicious_game_usize_usize_usize kinds[3];
    size_t record;
    size_t pointers[2];
    size_t written;
} vicious_game_hooks_water_set_b;
typedef struct {
    vicious_game_hooks_function view_init;
    vicious_game_hooks_function views_setup;
    vicious_game_hooks_function target_create;
    vicious_game_hooks_function targets_a_clear;
    vicious_game_hooks_function copy_from_texture;
    vicious_game_hooks_function free_copy_dest;
    vicious_game_hooks_function query_item_create;
    vicious_game_mips_call_site query_read;
    vicious_game_hooks_copy_back_calls calls;
    vicious_game_hooks_copy_back_globals globals;
    vicious_game_hooks_function region_sample;
    vicious_game_hooks_function set_b_sample;
    vicious_game_hooks_water_set_b set_b;
    vicious_game_hooks_function set_a_sample;
    vicious_game_slice_usize set_a_pointers;
} vicious_game_hooks_copy_back;
typedef struct {
    bool some;
    vicious_game_hooks_copy_back value;
} vicious_game_opt_hooks_copy_back;
typedef struct {
    vicious_game_hooks_function add_entry;
    vicious_game_hooks_function eligible;
    vicious_game_hooks_function lower_caps;
    vicious_game_hooks_function expire;
    vicious_game_hooks_function release;
    vicious_game_hooks_function record_init;
    vicious_game_hooks_function set_band;
    size_t slots;
    size_t classes;
    size_t limits;
    size_t starved;
    size_t pressure;
    size_t reserve;
    size_t used;
    size_t budget;
    size_t step;
    size_t view;
    size_t scales;
    size_t mip_bias;
    size_t motion;
} vicious_game_hooks_mip_counts;
typedef struct {
    bool some;
    vicious_game_hooks_mip_counts value;
} vicious_game_opt_hooks_mip_counts;
typedef struct {
    vicious_game_hooks_function writeback;
    size_t no_textures_at;
    size_t state_at;
    uint8_t playing;
    size_t set_at;
    size_t sets_at;
    size_t set_stride;
    size_t plane_stride;
    uint32_t sets;
    uint32_t planes;
} vicious_game_hooks_video_planes;
typedef struct {
    bool some;
    vicious_game_hooks_video_planes value;
} vicious_game_opt_hooks_video_planes;
typedef struct {
    size_t view_at;
    size_t lists;
    size_t list_stride;
    size_t count_at;
    size_t entries_at;
    size_t entry;
    size_t entry_entity_at;
    size_t skip_at;
    uint8_t skip_bit;
    size_t item_count_at;
    size_t items_at;
    size_t items_most;
    size_t item_key_at;
    uint32_t view_shift;
    uint32_t sub_shift;
    uint32_t sub_mask;
    size_t lod_lists_at;
    size_t lods;
    size_t list_entry;
    size_t record_count_at;
} vicious_game_hooks_view_items;
typedef struct {
    size_t base;
    size_t state;
    size_t buffers;
    size_t buffer_stride;
    size_t buffer_slots;
    size_t sizes;
    size_t counts;
    size_t written_back[3];
    size_t cards[1];
    size_t gpupool;
    size_t gpupool_size;
    size_t frame_count;
} vicious_game_hooks_frame_heap_globals;
typedef struct {
    size_t pool_base;
    size_t pool_size;
    size_t page_count;
    size_t page_size;
    size_t batch_entries_at;
    size_t entry_next_at;
    size_t entry_freed_at;
    size_t page_next_at;
    size_t page_memory_at;
    size_t entry_taken_at;
    size_t page_next_taken_at;
    size_t page_at;
    size_t cursor_at;
    size_t left_at;
    size_t trim;
    size_t context_cmdbuf_at;
    size_t submit_flag_at;
    uint8_t submit_flag;
} vicious_game_hooks_transient_pages;
typedef struct {
    size_t handles_at;
    size_t handle;
    size_t stamp_at;
    size_t block_count_at;
    size_t block_sizes_at;
    size_t params_at;
    size_t param_stride;
    size_t param_block_at;
    size_t param_kind_at;
    uint8_t param_constant;
    size_t table_slots_at;
    size_t table_slot;
    size_t view_index_base;
    size_t bind_root_at;
    size_t bind_view_at;
    size_t bind_textures_at;
    uint8_t no_root_constant;
} vicious_game_hooks_material_instances;
typedef struct {
    size_t rebuild_at;
    uint64_t index_mask;
    size_t pool;
    size_t records_at;
    size_t stride_at;
    size_t record;
} vicious_game_hooks_record_pool;
typedef struct {
    vicious_game_hooks_function writeback;
    vicious_game_hooks_function flip;
    vicious_game_hooks_function enqueue_lists;
    vicious_game_hooks_function enqueue_batch;
    vicious_game_hooks_function discard_batch;
    vicious_game_hooks_function kick;
    vicious_game_hooks_function kick_async;
    vicious_game_hooks_function end_phase_submit;
    vicious_game_hooks_function material_create;
    vicious_game_hooks_function material_set_param;
    vicious_game_hooks_function material_copy_param;
    vicious_game_hooks_function material_set_texture;
    vicious_game_hooks_function material_rebuild_textures;
    vicious_game_hooks_function material_bind;
    vicious_game_hooks_function hit_record;
    size_t hit_table_at;
    vicious_game_hooks_function record_rebuild;
    vicious_game_hooks_function drawpacket_build;
    vicious_game_hooks_function view_finish;
    vicious_game_hooks_view_items view_items;
    vicious_game_hooks_frame_heap_globals frame_heaps;
    vicious_game_hooks_transient_pages transient;
    vicious_game_hooks_material_instances materials;
    vicious_game_hooks_record_pool record_pool;
    size_t draw_record_at;
    size_t draw_record;
} vicious_game_hooks_heap_events;
typedef struct {
    bool some;
    vicious_game_hooks_heap_events value;
} vicious_game_opt_hooks_heap_events;
typedef struct {
    vicious_game_hooks_function prepare;
    vicious_game_mips_call_site reads[2];
    size_t range_at;
} vicious_game_hooks_rain_height_range;
typedef struct {
    bool some;
    vicious_game_hooks_rain_height_range value;
} vicious_game_opt_hooks_rain_height_range;
typedef struct {
    vicious_game_str blake3;
    vicious_game_opt_hooks_pieces pieces;
    vicious_game_opt_hooks_streamed_chunks streamed;
    vicious_game_opt_hooks_stream_pager stream_pager;
    vicious_game_opt_hooks_render_phases render_phases;
    vicious_game_opt_hooks_function render_phases_create;
    vicious_game_opt_hooks_function ingame_tick;
    vicious_game_opt_hooks_function post_frame_token;
    vicious_game_opt_hooks_global_tables global_tables;
    vicious_game_opt_hooks_descriptor_tables descriptor_tables;
    vicious_game_opt_hooks_wc_heap_writes wcheap;
    vicious_game_opt_hooks_upscaler_mode upscaler_mode;
    vicious_game_opt_hooks_capacities capacities;
    vicious_game_subrender_subrender const* subrender;
    vicious_game_opt_hooks_viewports viewports;
    vicious_game_opt_hooks_function bvh_alloc;
    vicious_game_opt_hooks_function bvh_free;
    vicious_game_opt_usize bvh_arena;
    vicious_game_opt_usize bvh_alloc_fail;
    vicious_game_opt_hooks_function view_pool_free;
    vicious_game_opt_hooks_function stream_band;
    // How far a streamed texture may rise at once (want, now, thing).
    vicious_game_opt_hooks_function stream_rise;
    // What the sun's shadows are drawn with at the quality set (settings, out): out + 0x1C is how far they reach.
    vicious_game_opt_hooks_function sun_shadow_quality;
    vicious_game_opt_hooks_settings_manager settings;
    vicious_game_opt_hooks_copy_back copy_back;
    vicious_game_opt_hooks_mip_counts mip_counts;
    vicious_game_opt_hooks_video_planes video_planes;
    vicious_game_opt_hooks_heap_events heap_events;
    vicious_game_opt_hooks_rain_height_range rain_height_range;
    // The title's wait for one of its fences to reach a value (obj, value,
    // desc{context, compare}, mode), and its default compare function.
    vicious_game_opt_hooks_function fence_wait;
    vicious_game_opt_usize fence_default_compare;
    vicious_game_slice_usize constant_alignments;
} vicious_game_hooks_hooks;
enum {
    VICIOUS_GAME_MIPS_VIEW_TEXTURE_GLOBAL = 0,
    VICIOUS_GAME_MIPS_VIEW_TEXTURE_GETTER = 1,
};
typedef struct {
    int32_t tag;
    size_t global;
    size_t getter_call;
    bool getter_thrice;
} vicious_game_mips_view_texture;
enum {
    VICIOUS_GAME_MIPS_VIEW_LAYOUT_FIXED = 0,
    VICIOUS_GAME_MIPS_VIEW_LAYOUT_BY_HEIGHT = 1,
};
typedef struct {
    int32_t tag;
    size_t fixed;
    uint16_t by_height_height;
    size_t by_height_at;
    size_t by_height_otherwise;
} vicious_game_mips_view_layout;
typedef struct {
    vicious_game_hooks_function function;
    size_t view;
    vicious_game_mips_view_texture texture;
    vicious_game_mips_view_layout layout;
} vicious_game_mips_view_fill;
typedef struct {
    size_t pool_release;
    size_t round_size;
    size_t file_offset;
    size_t file_object;
    size_t read;
    size_t issued_seq;
    size_t create_texture;
    size_t name_hash;
    size_t take_storage;
    size_t release_ref;
    size_t set_min_mip;
    size_t slot_set_min_mip;
    size_t level_bytes;
    size_t requested_bytes;
    size_t push_free;
    size_t d3d_desc;
    size_t view_alloc;
    size_t create_srv;
    size_t view_desc;
    size_t create_placed_srv;
    size_t publish_record;
    size_t dict_ready;
    size_t texture_by_hash;
    size_t readback_item;
    size_t item_free_dest;
    size_t item_free;
    size_t bits_per_element;
    size_t linear_offset;
    size_t tls_init;
    size_t place_base;
    size_t needs_state_track;
    size_t alloc_state_track;
    size_t plain_size;
    size_t create_resource;
    size_t view_init;
    size_t view_params_clamp;
    size_t cpu_address_of;
    size_t release_parts;
    size_t readback_sync_level;
    size_t new16;
    size_t item_free_source;
    size_t array_reserve;
    size_t row_pitch;
    size_t slice_pitch;
    size_t level_extent;
    size_t level_depth;
    size_t archetype_drawable;
    size_t alloc_aligned;
    size_t free;
} vicious_game_mips_calls;
typedef struct {
    size_t classes;
    size_t slots;
    size_t jobs_pending;
    size_t jobs_reading;
    size_t jobs_reading_tail;
    size_t tracked;
    size_t readback_done;
    size_t readback_dict;
    size_t readback_texture;
    size_t readback_item;
    size_t readback_table;
    uint64_t readback_hash;
    size_t tls_index;
    size_t loaded_vtable;
    size_t view_params_all;
    size_t virtual_free;
    size_t view_layouts;
    size_t layout_vtable;
    size_t default_view;
    size_t files;
} vicious_game_mips_globals;
typedef struct {
    vicious_game_str blake3;
    vicious_game_hooks_function residency_update;
    vicious_game_hooks_function release_levels;
    vicious_game_hooks_function release_ready;
    vicious_game_hooks_function drop_ready;
    vicious_game_hooks_function swap_in;
    vicious_game_hooks_function slot_free_memory;
    vicious_game_hooks_function gpu_address;
    vicious_game_hooks_function write_view;
    vicious_game_hooks_function rewrite_view;
    vicious_game_hooks_function readback_once;
    vicious_game_hooks_function init_loaded;
    vicious_game_hooks_function release;
    vicious_game_mips_view_fill fills[8];
    vicious_game_hooks_function bc_level0;
    vicious_game_hooks_function wind_levels;
    vicious_game_hooks_function rows_from_memory;
    vicious_game_mips_call_site ramp_address;
    vicious_game_mips_call_site ramp_layout;
    vicious_game_mips_calls calls;
    vicious_game_mips_globals globals;
} vicious_game_mips_mips;
typedef int32_t vicious_game_settings_page;
enum {
    VICIOUS_GAME_SETTINGS_PAGE_PICTURE = 0,
    VICIOUS_GAME_SETTINGS_PAGE_UNTESTED = 1,
};
typedef int32_t vicious_game_settings_kind;
enum {
    VICIOUS_GAME_SETTINGS_KIND_BOOL = 0,
    VICIOUS_GAME_SETTINGS_KIND_U32 = 1,
    VICIOUS_GAME_SETTINGS_KIND_I32 = 2,
    VICIOUS_GAME_SETTINGS_KIND_F32 = 3,
};
enum {
    VICIOUS_GAME_SETTINGS_TARGET_FIELD = 0,
    VICIOUS_GAME_SETTINGS_TARGET_UPSCALER_SCALE = 1,
    VICIOUS_GAME_SETTINGS_TARGET_REFLEX = 2,
    VICIOUS_GAME_SETTINGS_TARGET_UPSCALER = 3,
    VICIOUS_GAME_SETTINGS_TARGET_SHARPENING = 4,
    VICIOUS_GAME_SETTINGS_TARGET_FRAME_GENERATION = 5,
    VICIOUS_GAME_SETTINGS_TARGET_FRAME_GENERATOR = 6,
    VICIOUS_GAME_SETTINGS_TARGET_RAY_TRACING = 7,
    VICIOUS_GAME_SETTINGS_TARGET_GRAPHICS = 8,
    VICIOUS_GAME_SETTINGS_TARGET_FULLSCREEN = 9,
    VICIOUS_GAME_SETTINGS_TARGET_MFG_UNLOCK = 10,
    VICIOUS_GAME_SETTINGS_TARGET_MFG_UNLOCKER = 11,
    VICIOUS_GAME_SETTINGS_TARGET_MEMORY_SAVER = 12,
    VICIOUS_GAME_SETTINGS_TARGET_KEY_ICONS = 13,
    VICIOUS_GAME_SETTINGS_TARGET_TEXTURE_DETAIL = 14,
    VICIOUS_GAME_SETTINGS_TARGET_OUTPUT_SIZE = 15,
    VICIOUS_GAME_SETTINGS_TARGET_ANISOTROPY = 16,
    VICIOUS_GAME_SETTINGS_TARGET_SHARPENER = 17,
    VICIOUS_GAME_SETTINGS_TARGET_SCREEN_VIGNETTE = 19,
    VICIOUS_GAME_SETTINGS_TARGET_FILM_GRAIN = 20,
    VICIOUS_GAME_SETTINGS_TARGET_LENS_FLARE = 21,
    VICIOUS_GAME_SETTINGS_TARGET_CROWD_DENSITY = 22,
    VICIOUS_GAME_SETTINGS_TARGET_TRAFFIC_DENSITY = 23,
    VICIOUS_GAME_SETTINGS_TARGET_FIELD_OF_VIEW = 24,
    VICIOUS_GAME_SETTINGS_TARGET_HDR = 25,
    VICIOUS_GAME_SETTINGS_TARGET_PAD_TRIGGERS = 26,
    VICIOUS_GAME_SETTINGS_TARGET_HDR_PEAK = 27,
    VICIOUS_GAME_SETTINGS_TARGET_HDR_BLACK = 28,
    VICIOUS_GAME_SETTINGS_TARGET_HDR_MENU = 29,
    VICIOUS_GAME_SETTINGS_TARGET_CHROMATIC_ABERRATION = 30,
    VICIOUS_GAME_SETTINGS_TARGET_COLOUR_LOOK = 31,
    VICIOUS_GAME_SETTINGS_TARGET_HDR_WINDOWS = 32,
    VICIOUS_GAME_SETTINGS_TARGET_FIELD_OF_VIEW_DRIVING = 33,
    VICIOUS_GAME_SETTINGS_TARGET_CAMERA_SHAKE = 34,
    VICIOUS_GAME_SETTINGS_TARGET_TRAFFIC_DISTANCE = 35,
};
typedef struct {
    int32_t tag;
    size_t field_at;
    vicious_game_settings_kind field_kind;
    size_t output_size_width_at;
    size_t output_size_height_at;
} vicious_game_settings_target;
typedef struct {
    vicious_game_str text;
    double value;
} vicious_game_settings_choice;
typedef struct {
    const vicious_game_settings_choice* ptr;
    size_t len;
} vicious_game_slice_settings_choice;
enum {
    VICIOUS_GAME_SETTINGS_WHEN_NOW = 0,
    VICIOUS_GAME_SETTINGS_WHEN_RESET = 1,
    VICIOUS_GAME_SETTINGS_WHEN_START = 2,
};
typedef struct {
    int32_t tag;
    vicious_game_str start;
} vicious_game_settings_when;
typedef struct {
    bool some;
    vicious_game_str value;
} vicious_game_opt_str;
typedef struct {
    vicious_game_str key;
    vicious_game_settings_page page;
    vicious_game_str label;
    vicious_game_str about;
    vicious_game_settings_target target;
    vicious_game_slice_settings_choice choices;
    vicious_game_settings_when when;
    vicious_game_opt_str env;
} vicious_game_settings_setting;

const vicious_game_hooks_hooks* vicious_game_hooks_table(size_t* count);
const vicious_game_mips_mips* vicious_game_mips_table(size_t* count);
const vicious_game_settings_setting* vicious_game_settings_table(size_t* count);

/* ---- prompts: the button prompts (hook.cpp) ---- */

/* Keeps the title's movie address function (`build_address`) and string
   assignment (`assign_string`) for the hook; 0 when it was placed already. The caller then writes
   vicious_game_prompts_hook() into the title's pointer. */
int32_t vicious_game_prompts_place(uintptr_t build_address, uintptr_t assign_string);
uintptr_t vicious_game_prompts_hook(void);
/* Whether the redrawn icon movie is served from now on. */
void vicious_game_prompts_set_icons(int32_t on);
/* The symbols drawn into the icon movie: 1 PlayStation, else key caps. */
void vicious_game_prompts_set_style(int32_t how);
/* Whether those are the PlayStation symbols. */
int32_t vicious_game_prompts_playstation(void);
/* The keys bound to each control (its number as vicious-core orders them),
   first choice first, shown in place of the stand-in pad's; 0 when given
   already. */
typedef struct {
    uint8_t control;
    const uint8_t* keys;
    size_t count;
} vicious_game_prompts_bound;
void vicious_game_prompts_use_bound_keys(const vicious_game_prompts_bound* rows, size_t count);
/* The four controls after vicious-core's, for a moment of their own: the
   friendly answer to whoever the player faces (A), the phone's way back (B),
   and a vehicle's gas and brake (the triggers). */
#define VICIOUS_GAME_PROMPTS_FRIENDLY 24
#define VICIOUS_GAME_PROMPTS_PHONE_BACK 25
#define VICIOUS_GAME_PROMPTS_GAS 26
#define VICIOUS_GAME_PROMPTS_BRAKE 27
/* The moment now: while the player faces someone, has the phone up or drives,
   those buttons are pictured with that control's key. */
#define VICIOUS_GAME_PROMPTS_NONE 0
#define VICIOUS_GAME_PROMPTS_FACING 1
#define VICIOUS_GAME_PROMPTS_PHONE 2
#define VICIOUS_GAME_PROMPTS_DRIVING 3
void vicious_game_prompts_moment(int32_t moment);
/* fn(vicious_loader_regs_t*) for the entry of the title's lookup of a class
   by name: without it every button keeps its one picture. */
uintptr_t vicious_game_prompts_class_hook(void);

#ifdef __cplusplus
}
#endif

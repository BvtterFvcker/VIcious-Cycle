/* The console services (cpp\hle\): called by the program (cpp\app) and,
   through the export table, by the title. Plain C. */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- registry.cpp: the export table ---- */

/* One function under the name the title imports (`#n` for an ordinal). */
typedef struct {
    const char* name;
    size_t name_len;
    uintptr_t address;
} vicious_hle_export;

/* A group of implementations and the lower-case DLL names they serve (a
   trailing `*` matches a prefix). */
typedef struct {
    const char* name;
    size_t name_len;
    const char* const* dlls; /* NUL-terminated */
    size_t dll_count;
    const vicious_hle_export* exports;
    size_t export_count;
} vicious_hle_module;

/* The table, in lookup order (the first module serving a DLL that has the
   name wins); built on first use. */
const vicious_hle_module* vicious_hle_modules(size_t* count);
/* 1 and the address when a module serving `dll` has `name`. */
int32_t vicious_hle_lookup(const char* dll, size_t dll_len, const char* name, size_t name_len, uintptr_t* address);

/* A runtime object a title may query (QueryApiImpl): its provider and
   interface ids and our object (its first word points at its methods). */
typedef struct {
    uint32_t data1;
    uint16_t data2, data3;
    uint8_t data4[8];
} vicious_hle_guid;
typedef struct {
    vicious_hle_guid provider, iid;
    const void* object;
} vicious_hle_interface;

/* ---- host.cpp: the host's own functions ---- */

/* Whether `dll` matches one of `patterns` (lower-case, trailing `*` a
   prefix); with no patterns given, the default pass-through list. */
int32_t vicious_hle_host_allows(const char* const* patterns, const size_t* lens, size_t count, const char* dll,
                                size_t dll_len);
/* The default list: its count, each into `out` (room for `room`). */
size_t vicious_hle_host_default(const char** out, size_t* lens, size_t room);
/* A System32 DLL's export by name or, when `name` is null, by `ordinal`;
   0 when missing. */
uintptr_t vicious_hle_host_function(const char* dll, size_t dll_len, const char* name, size_t name_len,
                                    uint16_t ordinal);

/* ---- runtime.cpp: process-wide state ---- */

void vicious_hle_set_main_image(uintptr_t base);
uintptr_t vicious_hle_main_image(void); /* 0: not mapped yet */
/* Paths are UTF-16 without NUL. */
void vicious_hle_set_image_path(uintptr_t base, const uint16_t* path, size_t len);
void vicious_hle_forget_image(uintptr_t base);

typedef struct {
    uint32_t id;
    const char* store_id; /* UTF-8 */
    size_t store_id_len;
    const uint16_t* storage; /* UTF-16 */
    size_t storage_len;
    uint64_t storage_bytes;
} vicious_hle_title;
void vicious_hle_set_title(const vicious_hle_title* title);
/* The manifest's id, store id and storage quota (storage left empty). */
void vicious_hle_title_from_manifest(const char* text, size_t len,
                                     void (*each)(void* context, const vicious_hle_title* title), void* context);
void vicious_hle_use_console_timers(void);

/* ---- kernel.cpp ---- */

/* The title's executable and arguments (UTF-8 each), before it starts. */
void vicious_hle_set_title_args(const char* const* args, const size_t* lens, size_t count);
void vicious_hle_report_host_aborts(void);

/* ---- lifecycle.cpp ---- */

void vicious_hle_wait_for_previous(void);

/* ---- buildinfo.cpp: what the services ask of the build (alone in its
   file: the hle test stands in for the three) ---- */

/* The diagnostics build (placement, xmem and the rest read it). */
int32_t vicious_hle_diagnostics(void);
/* With the diagnostics build and debug lines on: QueryApiImpl's call sites. */
int32_t vicious_hle_debug_call_sites(void);
/* The float kernels the DSP's convolutions use (cpp/simd's choice): bit 0
   the vector ones, bit 1 with FMA, bit 2 each checked against the plain one. */
uint32_t vicious_hle_float_kernels(void);

/* ---- waits.cpp ---- */

/* The render thread's short rest of a loading, a tenth of a millisecond: ends at once when the main thread rests, and
   wakes it. 0: not now (the world is shown, or no timer), nobody rested. */
int32_t vicious_hle_loading_rest(void);

/* ---- xmem.cpp ---- */

/* Of the calling thread, for others to read: not 0 while it changes a mapping. Valid while the thread lives. */
const int32_t* vicious_hle_xmem_holding(void);

/* ---- placement.cpp ---- */

/* The layer's start: the frame threads' binding. */
void vicious_hle_placement_start(void);
/* A thread that runs title code, first thing: the console's float mode, then
   bound by the mode. */
void vicious_hle_placement_title_thread(void);
/* 1 and the mask when there is one. */
int32_t vicious_hle_placement_slow_cores(size_t* mask);
int32_t vicious_hle_placement_bound_to(size_t* mask);
/* A mask's processors as text (`0-3,8`): its length, written when it fits. */
size_t vicious_hle_placement_listed(uint64_t mask, char* out, size_t room);

/* ---- xmem.cpp ---- */

/* XMemVirtualAlloc, XMemAlloc and XMemFree for our own callers. */
/* Tells whether an address lies in our allocator's memory: a free of the
 * title that holds some is refused. */
void vicious_hle_xmem_own_memory(int32_t (*holds)(uintptr_t address));
void* vicious_hle_xmem_virtual_alloc(void* base, size_t size, uint32_t kind, uint64_t flags, uint32_t protect);
void* vicious_hle_xmem_alloc(size_t size, uint64_t attributes);
void vicious_hle_xmem_free(void* address, uint64_t attributes);
/* The alias pool's page count, before the title runs. */
void vicious_hle_xmem_alias_pool_pages(size_t count);
/* Every 64 KiB page of [from, to) a view shows, as its address, its section
   (an opaque number) and its place there; 0 with nothing pushed while a
   mapping call holds the table. */
int32_t vicious_hle_xmem_mapped_pages(uintptr_t from, uintptr_t to,
                                      void (*push)(void* context, uintptr_t at, uintptr_t section, size_t index),
                                      void* context);
/* Where [address, address + len) is shown from, when views back to back show
   all of it from one section committed whole (not the alias pool's), its
   pages in the section's order: the section's serial (a number no other
   section has had), its bytes, the range's offset in it, and with `handle`
   non-null a handle of the section the caller owns and closes. 1 then; -1
   while a mapping call holds the table (ask again); else why not: 0 no view
   at its start, -2 a gap, -3 several sections, -4 pages out of order, -5 the
   alias pool's or a section not committed whole. */
int32_t vicious_hle_xmem_shown_from(uintptr_t address, size_t len, uint64_t* serial, uint64_t* size, uint64_t* offset,
                                    void** handle);
/* Microseconds spent in the system's map, unmap and split calls for the
   title's changes of mapping since the start. */
uint64_t vicious_hle_xmem_mapping_us(void);

/* The record side's own processors on a host with slow cores beside its fast
   ones (cpp/hle/record_side.cpp); 0 where the host has none to keep apart,
   or the thread is none of those. */
int32_t vicious_hle_record_mask(size_t* mask);
/* What a title thread about to start at `start` with `parameter` is for; 0
   none of these. */
enum {
    VICIOUS_HLE_THREAD_RENDER = 1,
    VICIOUS_HLE_THREAD_RECORDER = 2,
    VICIOUS_HLE_THREAD_SUBMIT = 3,
    VICIOUS_HLE_THREAD_JOBS = 4 /* a job worker */
};
int32_t vicious_hle_record_title_kind(uintptr_t start, uintptr_t parameter);
/* Of a title thread of that kind. */
int32_t vicious_hle_record_title_mask(int32_t kind, size_t* mask);
/* Of the calling thread, one of the layer's frame threads. */
int32_t vicious_hle_record_frame_mask(size_t* mask);
/* The title's threads made so far (placement.cpp, the first 256): up to
   `most` ids into `ids`; the count put. */
size_t vicious_hle_title_threads(uint32_t* ids, size_t most);

/* Files, storage, packages and saves (4.3). */

/* Our virtual drives: a console drive letter given a host folder. */
void vicious_hle_files_mount_at(uint16_t letter, const uint16_t* root, size_t len);

/* DirectStorage (4.5): dstorage.cpp and its store dstore.cpp. */

/* Whether a read not yet finished writes title memory
   in [at, at + len) (the streaming pager asks before it hands a block out
   again); the folder of the decoded-result store (UTF-16, its length). */
int32_t vicious_hle_dstorage_destination_in_flight(uintptr_t at, size_t len);
void vicious_hle_dstorage_use_cache(const uint16_t* dir, size_t len);
/* A crash report's line naming the game's file reads that would not unpack
   (damaged or incomplete files), given to `each`; nothing when there were
   none. */
void vicious_hle_dstorage_crash_lines(void (*each)(void* context, const char* text, size_t len), void* context);

/* Audio (4.6): cpp/hle/audio. */

/* VICIOUS_AUDIO_REPORT=gaps's frames.csv columns (cpp/gpu/diag/audiocsv.cpp):
   adds `by` to `column`, keeps the largest, the smallest. */
void vicious_gpu_audiocsv_add(size_t column, uint64_t by);
void vicious_gpu_audiocsv_max(size_t column, uint64_t value);
void vicious_gpu_audiocsv_min(size_t column, uint64_t value);
/* (diagnostics) The scheduled XMA timing probe. */
void vicious_hle_audio_timing_probe(void);

/* Input (4.8): cpp/hle/input. */

/* Whether the pass recorder is on (0 in the release build); the
   diagnostics keys: F7 the frame capture (cpp/gpu/diag/capture.cpp), F8 the
   pass recorder (cpp/gpu/commands/passrec.cpp). */
int32_t vicious_gpu_passrec_on(void);
void vicious_gpu_capture_key(void);
/* The picture of a frame shortly after now saved as `<name>.png` in the
   capture folder, without its targets (the settings sweep's). */
void vicious_gpu_capture_picture(const char* name, size_t len);
/* F9 in builds with diagnostics: the settings sweep starts or stops
   (cpp/hle/options/options_sweep.cpp). */
void vicious_hle_options_sweep_key(void);
void vicious_gpu_passrec_key(void);
/* The achievements' page's actions held now; 1 while it takes the input
   (cpp/hle/options). */
int32_t vicious_hle_options_input(uint32_t held, int32_t anything);
/* A message of the game's window (`hwnd`): 1 if the achievements' page, open,
   took it (the mouse on it), `result` what the window procedure returns. */
int32_t vicious_hle_options_mouse(void* hwnd, uint32_t message, size_t wparam, intptr_t lparam, intptr_t* result);

/* The native look on the supported build (the
   executable's BLAKE3 in hex). */
void vicious_hle_look_install_for(const char* blake3_hex, size_t len, uintptr_t base);
/* The keys bindings.ini binds to pad control `control` (core::pad::Control's
   order, then VICIOUS_GAME_PROMPTS_FRIENDLY to _BRAKE), at most `cap`
   in `keys`: their count; -1 while mouse and keyboard
   is off (cpp/hle/input/bindings.cpp). */
int32_t vicious_hle_mnk_bound_keys(uint32_t control, uint8_t* keys, size_t cap);

/* The guards and the settings (4.9): cpp/hle/guards, cpp/hle/options. */

/* Every end-of-run summary line of the guards and the GPU side, once. */
void vicious_hle_exit_summary(void);
void vicious_hle_hook_catch_start(void);
void vicious_hle_hook_crash_lines(void (*each)(void* context, const char* text, size_t len), void* context);
void vicious_hle_guards_install(uintptr_t base, size_t size, int32_t known_build);
/* The title's watchdog heartbeat at `heartbeat` fed through long waits of
   ours; `ours_open`: nonzero while one is open. */
void vicious_hle_stall_feed_start(uintptr_t heartbeat, int32_t (*ours_open)(void));
void vicious_hle_rain_hooked(size_t range_at);
void vicious_hle_rain_prepared(uintptr_t phase);
uintptr_t vicious_hle_rain_read(void);
void vicious_hle_options_load(const uint16_t* path, size_t len);
/* The settings as the launcher lists them, for the settings file at `path`,
   on standard output (cpp/hle/options/options_list.cpp). `console`: the
   console whose own values are the rows' defaults (1 Series S, 0 Series X,
   -1 the console the game last ran as). */
void vicious_hle_options_list(const uint16_t* path, size_t len, int32_t console);
int32_t vicious_hle_options_output_size(uint32_t* width, uint32_t* height);
/* 1 when the title's asynchronous compute runs from the start (the settings
   file's async_compute_enabled, or the title's own value, on). */
int32_t vicious_hle_options_async_at_start(void);
/* The title's recording threads this run: past its five, a change of
   asynchronous compute in the game waits for the next start. */
void vicious_hle_options_recorders(size_t n);
void vicious_hle_options_on_output(void (*f)(uint32_t width, uint32_t height));
/* `f` is called with the global illumination level (0 low .. 3 ultra) each
   time the title is given one: at every settings apply and at a live change,
   before the title's frame reset makes its targets for it. */
void vicious_hle_options_on_gi(void (*f)(double level));
/* The object distance last given to the title (1: its own). */
float vicious_hle_options_object_distance(void);
/* The global illumination level last given to the title (0 low .. 3 ultra),
 * -1 before the first. */
int32_t vicious_hle_options_gi_level(void);
/* The UI plane's size for a `width` x `height` output; 0x0 for none. */
void vicious_hle_options_ui_plane(uint32_t width, uint32_t height, uint32_t out[2]);
void vicious_hle_options_hooked(size_t current_at, size_t pending_flag_at, size_t restart_flag_at, size_t set_slot,
                                int32_t live);
void vicious_hle_options_applying(uint8_t* block);
void vicious_hle_options_updating(uintptr_t manager);
void vicious_hle_options_asking(uintptr_t manager);
/* Where the player is (x, y, z, heading in degrees) and the game's clock (hour, minute), read only:
 * bit 0 the place, bit 1 the clock were read. */
uint32_t vicious_hle_player_place(float place[4], int32_t clock[2]);
/* Whether the player wears one of these things (2; the game's hashes) or has it in another of their outfits
 * (1), else 0; -1 without a player. worn: how many things they wear. */
int32_t vicious_hle_player_has(const uint32_t* things, uint32_t count, uint32_t* worn);
/* Whether the player is in no vehicle: 1 or 0, -1 without a player. */
int32_t vicious_hle_player_on_foot(void);
/* The view is in first person now (1), or no longer (0). */
void vicious_hle_first_person(int32_t on);

#ifdef __cplusplus
}
#endif

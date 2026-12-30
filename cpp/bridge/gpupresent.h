/* What the layer shows over the frames it presents, and what it keeps beside
 * them (cpp\gpu\present\): the panels drawn over the frame (overlay.cpp),
 * the settings menu's panel (menu.cpp), the performance panel (perf.cpp),
 * the descriptor watch of the diagnostics builds (shows.cpp), the NVIDIA
 * driver profile (nvprofile.cpp), the sharpening of DLSS's picture
 * (sharpen.cpp), NVIDIA Streamline (streamline.cpp), the frame generation
 * unlocks (mfgunlock.cpp, mfgunlocker.cpp), Reflex with its latency report
 * (reflex.cpp, reflexlatency.cpp), the submit split (submitsplit.cpp), DLSS
 * in place of the title's upscaler (dlss.cpp) and DLSS frame generation
 * through Streamline (dlssfg.cpp). Called by the host, the queue, the title
 * lists, the heap flips, the memory, mirror, descriptor and view modules,
 * the host stall, the settings menu, the copy statistics and the input hub,
 * the frame waits, the console services, the settings, the title's hooks and
 * start and the command line. */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- overlay.cpp ---- */

/* Whether a panel shows: the one thing a present reads while none does. */
int32_t vicious_gpu_overlay_shown(void);

/* earned.cpp: an achievement earned, in a box in the bottom right corner for
   a few seconds; several wait their turn. Its name, how it was earned and how
   many are earned so far (UTF-8, empty where there is none), and two picture
   files: its icon, and the one behind the text. */
void vicious_gpu_note_earned(const char* name, const char* how, const char* count, const wchar_t* icon, const wchar_t* mark);
/* The same box for a warning, before the ones that wait: what is wrong, and
   what to do about it. */
void vicious_gpu_note_warning(const char* what, const char* todo);
/* The same box for a word of ours, behind the ones that wait. */
void vicious_gpu_note_said(const char* heading, const char* what, const char* more);
/* A picture of the next frame shown, saved into the screenshots folder
   (shot.cpp). The present asks `wanted` once a frame, and hands over the
   read-back buffer (its reference with it), its placed footprint, and the
   number of the submission that fills it (0: it has run). */
void vicious_gpu_shot_ask(void);
int32_t vicious_gpu_shot_wanted(void);
void vicious_gpu_shot_save(void* buffer, const void* footprint, uint64_t flown);
/* The copies of the panels shown recorded into `list` (an
 * ID3D12GraphicsCommandList) over `back` (in the copy-destination state,
 * `width` x `height` of DXGI format `format`), both borrowed: 1 if it
 * recorded, each buffer copied from handed to `each` (a new reference),
 * which the caller keeps until the list has run. */
int32_t vicious_gpu_overlay_record(void* list, void* back, int32_t format, uint32_t width, uint32_t height,
                                   void (*each)(void* ctx, void* buffer), void* ctx);

/* ---- menu.cpp ---- */

/* A text of the achievements' page: UTF-8, `len` bytes. */
typedef struct {
    const char* text;
    size_t len;
} vicious_gpu_menu_text_t;
/* A hint along the bottom: a key or button (`style` 0 a key, 1 to 4 the
 * pad's A, B, X, Y, 5 another of its buttons) and what it does; `action`, not
 * 0, is what a click on it does. */
typedef struct {
    uint8_t action;
    uint8_t style;
    vicious_gpu_menu_text_t glyph;
    vicious_gpu_menu_text_t text;
} vicious_gpu_menu_prompt_t;
/* An achievement on the page of them: its name, what it is for, what stands at
 * its right (a date, how many of how many), its picture's file (null: a
 * question mark), and how far it is (0 to 1; below 0: no bar). */
#define VICIOUS_GPU_MENU_CARD_EARNED 1
#define VICIOUS_GPU_MENU_CARD_SELECTED 2
typedef struct {
    vicious_gpu_menu_text_t name;
    vicious_gpu_menu_text_t line;
    vicious_gpu_menu_text_t right;
    const wchar_t* icon;
    float part;
    uint8_t flags;
} vicious_gpu_menu_card_t;
/* The page as it stands: its name, its tabs and the one shown, how many are
 * earned, the achievements in VICIOUS_GPU_MENU_CARDS columns with the cursor
 * and the first line of them shown, what it says with none, the hints, and
 * whether the pad drives it (its buttons in the hints). */
#define VICIOUS_GPU_MENU_CARDS 2
typedef struct {
    vicious_gpu_menu_text_t heading;
    const vicious_gpu_menu_text_t* tabs;
    size_t tab_count;
    size_t tab;
    size_t cursor;
    size_t top;
    vicious_gpu_menu_text_t note;
    vicious_gpu_menu_text_t count;
    const vicious_gpu_menu_card_t* cards;
    size_t card_count;
    const vicious_gpu_menu_prompt_t* prompts;
    size_t prompt_count;
    uint8_t pad;
} vicious_gpu_menu_t;
/* The menu shown from the next present on, drawn again (everything copied),
 * or hidden. */
void vicious_gpu_menu_show(const vicious_gpu_menu_t* menu);
void vicious_gpu_menu_hide(void);
int32_t vicious_gpu_menu_shown(void);
/* The lines of cards the page has room for as last drawn (0: not drawn yet). */
uint32_t vicious_gpu_menu_rows_fit(void);
/* What is under the point (`x`, `y`) of the window's client area, in parts
 * of its size: a VICIOUS_GPU_MENU_HIT_ kind, and its index (a tab's, a
 * card's, a hint's action) at `index`. */
#define VICIOUS_GPU_MENU_HIT_NONE 0
#define VICIOUS_GPU_MENU_HIT_PANEL 1
#define VICIOUS_GPU_MENU_HIT_TAB 2
#define VICIOUS_GPU_MENU_HIT_ROW 3
#define VICIOUS_GPU_MENU_HIT_PROMPT 6
int32_t vicious_gpu_menu_hit(float x, float y, int32_t* index);
/* The menu drawn into `list` (an ID3D12GraphicsCommandList) over `back` (in
 * the render-target state, `width` x `height` of DXGI format `format`) on
 * host `host` (`device` its ID3D12Device), all borrowed: 1 if it was, each
 * resource the list reads handed to `each` (a new reference), which the
 * caller keeps until the list has run. 0 while its picture for this size is
 * still being drawn. */
int32_t vicious_gpu_menu_record(const void* host, void* device, void* list, void* back, int32_t format, uint32_t width,
                                uint32_t height, void (*each)(void* ctx, void* resource), void* ctx);

/* ---- perf.cpp ---- */

/* F1: shows or hides the performance panel. */
void vicious_gpu_perf_toggle(void);
/* The settings menu's pick: the panel hidden (0), the frame rate alone (1),
 * with the card's part (2) or the processors' (3), or all of it (4); and the
 * pick as it stands. */
void vicious_gpu_perf_set(int32_t mode);
int32_t vicious_gpu_perf_mode(void);
/* One of the title's frames reached the host's present (on either path). */
void vicious_gpu_perf_frame(void);
/* The title's frames that reached the present so far. */
uint64_t vicious_gpu_perf_frames(void);
/* The card's busy share of the last second counted, in percent (NaN before
 * the first). */
double vicious_gpu_perf_busy(void);
/* The card's busy share of the second just counted, in percent. */
void vicious_gpu_perf_second(double busy_percent);
/* A swap chain present was made; and the frames a present showed beyond the
 * one it was given (those frame generation added). */
void vicious_gpu_perf_presented(void);
void vicious_gpu_perf_presented_more(uint64_t n);

/* ---- shows.cpp ---- */

/* The descriptor at `at` was written by `by` (static text, `by_len` bytes):
 * a view of `object` (an ID3D12Resource, borrowed), or of no host object
 * (null). Empty in a build without diagnostics. */
void vicious_gpu_shows_wrote(size_t at, void* object, const uint8_t* by, size_t by_len);
#ifdef VICIOUS_DIAGNOSTICS
/* A host view heap was made: its first handle, the handles' step, and the
 * ends of its title slots, single slots and staged views. */
void vicious_gpu_shows_heap(uint64_t cpu, uint32_t step, const uint32_t* bounds);
/* The `n` descriptors from `at`, `step` bytes apart, were given back: no
 * list uses them until they are written again. */
void vicious_gpu_shows_given(size_t at, uint32_t step, uint32_t n);
/* The host destroyed `object`, which a descriptor showed; `shape` (`len`
 * bytes) is what was said of it. */
void vicious_gpu_shows_gone(size_t object, const char* shape, size_t len);
/* Whether any descriptor shows a destroyed object now. */
int32_t vicious_gpu_shows_stale_any(void);
/* A bind reads the list of slots of `n` words at `words` (slot k's handle
 * `cpu + k * step`); `program` makes the program's name when it is said. */
void vicious_gpu_shows_listed(const uint32_t* words, size_t n, uint64_t cpu, uint32_t step,
                              void (*program)(void* ctx, void (*sink)(void* sink_ctx, const uint8_t* text, size_t len),
                                              void* sink_ctx),
                              void* ctx);
/* The frame meter's line of the counts so far. */
void vicious_gpu_shows_line(void);
#endif

/* ---- nvprofile.cpp ---- */

/* Before the host device is made: the shader heap setting in this
 * program's NVIDIA driver profile (VICIOUS_NVPROFILE). */
void vicious_gpu_nvprofile_apply(void);
/* The bytes NVIDIA's driver has for the code of the pipelines in use, as its
 * profile was at the start; 0: no such driver. */
uint64_t vicious_gpu_nvprofile_code_room(void);
/* Whether the driver's profile lets this program have ray tracing (read only):
   0 switched off there, 1 on, -1 not known or another card's driver. */
int32_t vicious_gpu_nvprofile_ray_tracing(void);
/* `vicious nvprofile`: the same, said on standard output; the exit code (0
 * set, 1 failed, 2 needs administrator rights, 3 nothing to do here). */
int32_t vicious_gpu_nvprofile_command(void);

/* ---- sharpen.cpp ---- */

/* Asks for a sharpening strength, 0 (off) to 1; taken at the next DLSS
 * evaluation. */
void vicious_gpu_sharpen_ask(double strength);
/* The sharpener: 1 contrast adaptive sharpening (CAS), 0 NVIDIA Image
 * Scaling; taken at the next DLSS evaluation. */
void vicious_gpu_sharpen_mode_set(int32_t cas);
/* A DLSS evaluation is about to be recorded into `list` (a host list,
 * borrowed), its picture `size` pixels, for `output` (the host texture of the
 * title's output, borrowed) in linear HDR (`hdr` 1) or not. The texture it is
 * to write in the output's place, in the unordered access layout: the
 * sharpening behind it reads that and writes the output, with no copy
 * between. Null: it writes the output. A texture handed out is taken up by
 * vicious_gpu_sharpen_record on the same thread, or, where the evaluation
 * failed, by vicious_gpu_sharpen_back. */
void* vicious_gpu_sharpen_take(const void* list, void* output, const uint32_t* size, int32_t hdr);
void vicious_gpu_sharpen_back(void);
/* A DLSS evaluation was recorded into `list`, writing `output` or the texture
 * vicious_gpu_sharpen_take handed out for it: where a strength is asked (and
 * always behind such a texture), the sharpening pass is recorded behind it. 1
 * if it was: the caller sets the title's state again at its next draw or
 * dispatch. */
int32_t vicious_gpu_sharpen_record(const void* list, void* output, int32_t hdr);
/* For the settings menu: which sharpener runs, or why none, `upscaler` being
 * the one that answers (0 the title's own, 1 DLSS); the text to `sink`. */
void vicious_gpu_sharpen_status(uint32_t upscaler, void (*sink)(void* ctx, const uint8_t* text, size_t len),
                                void* ctx);
#ifdef VICIOUS_DIAGNOSTICS
/* The report's line, once DLSS has evaluated. */
void vicious_gpu_sharpen_report(double frames);
#endif

/* ---- streamline.cpp ---- */

/* Sets NVIDIA Streamline up for `device` (an ID3D12Device, borrowed): right
 * after the host device is made, before any swap chain. */
void vicious_gpu_streamline_init(void* device);
/* `factory` (an IDXGIFactory2, borrowed) as Streamline's proxy, through
 * which the swap chain is made (a new reference); null without Streamline or
 * if it refused. */
void* vicious_gpu_streamline_upgrade_factory(void* factory);
/* Whether Streamline is set up: the swap chain is its proxy, Reflex goes
 * through it and DLSS frame generation is there. */
int32_t vicious_gpu_streamline_active(void);
/* Why Streamline is not set up, to `sink`: 1 if it is not, 0 if it is or is
 * not tried yet (nothing given). */
int32_t vicious_gpu_streamline_status(void (*sink)(void* ctx, const uint8_t* text, size_t len), void* ctx);
/* Reflex's mode through Streamline: 0 off, 1 low latency, 2 with boost; with
 * `markers` the driver plans its sleep from the markers, without from what it
 * sees presented. 0 if Streamline refused it. */
int32_t vicious_gpu_streamline_reflex_mode(uint32_t mode, int32_t markers);
/* Reflex's sleep before the simulation of frame `frame`; 1 if made. */
int32_t vicious_gpu_streamline_reflex_sleep(uint64_t frame);
/* A latency marker (PCLMarker: 0 simulation start .. 5 present end) for
 * frame `frame`; 1 if given. */
int32_t vicious_gpu_streamline_marker(uint32_t kind, uint64_t frame);
/* The camera of a frame, as Streamline's constants take it (matrices
 * row-major, without jitter; the jitter in render pixels; the field of view
 * vertical, in radians). */
typedef struct {
    float view_to_clip[4][4];
    float clip_to_view[4][4];
    float clip_to_lens_clip[4][4];
    float clip_to_prev_clip[4][4];
    float prev_clip_to_clip[4][4];
    float jitter[2];
    float mvec_scale[2];
    float pinhole_offset[2];
    float position[3];
    float up[3];
    float right[3];
    float forward[3];
    float near_plane;
    float far_plane;
    float fov;
    float aspect;
    uint8_t depth_inverted;
    uint8_t camera_motion_included;
    uint8_t motion_vectors_3d;
    uint8_t reset;
    uint8_t orthographic;
    uint8_t motion_vectors_dilated;
    uint8_t motion_vectors_jittered;
} vicious_gpu_streamline_camera_t;
/* Streamline's defaults into `out` (identities, no jitter, the axes, the
 * distances and angles not given, camera motion included). */
void vicious_gpu_streamline_camera_default(vicious_gpu_streamline_camera_t* out);
/* The camera of frame `frame`; 1 if Streamline took it. */
int32_t vicious_gpu_streamline_set_constants(uint64_t frame, const vicious_gpu_streamline_camera_t* camera);
/* One of a frame's inputs: a texture (an ID3D12Resource, borrowed) in legacy
 * state `state`, and the part of it the frame uses. */
typedef struct {
    void* texture;
    uint32_t state;
    uint32_t top;
    uint32_t left;
    uint32_t width;
    uint32_t height;
} vicious_gpu_streamline_tag_t;
/* Tags frame `frame`'s depth, motion vectors and (not null) its HUD-less
 * picture and its interface alone (colour with its alpha) on `list` (an open ID3D12GraphicsCommandList, borrowed), which runs
 * before its present: Streamline copies each there. `part` (not null): the rectangle of the window's buffers that holds the
 * picture (left, top, width, height); what is around it is shown as it is. 1 if it took them. */
int32_t vicious_gpu_streamline_tag(uint64_t frame, void* list, const vicious_gpu_streamline_tag_t* depth,
                                   const vicious_gpu_streamline_tag_t* vectors,
                                   const vicious_gpu_streamline_tag_t* hudless,
                                   const vicious_gpu_streamline_tag_t* interface_alone, const uint32_t* part);
/* DLSS-G on (`count` frames generated to each of the title's) or off, for the
 * presents after this; given only where it changes. Off with a `count` is a
 * pause: its resources are kept for the next frame it is on; off with 0 lets
 * them go. 1 if given (or already so). */
int32_t vicious_gpu_streamline_dlssg(int32_t on, uint32_t count);
/* infront.cpp: Streamline is set up (its question which window is in front is
 * answered from here on), and a present to window `hwnd` is about to be made. */
void vicious_gpu_infront_streamline(void);
void vicious_gpu_infront_present(void* hwnd);
/* DLSS-G's state into `out`: its status bits (DLSSGStatus, 0 fine), the
 * frames it presented to each of the title's since the last ask, the most it
 * can generate to one, and 1 where it can hold its presents to the screen's
 * refresh (V-sync). 1 if Streamline gave it. */
int32_t vicious_gpu_streamline_dlssg_state(uint32_t out[4]);
/* One frame of the driver's latency report (times in the driver's
 * microseconds: sim start, sim end, render submit start, render submit end,
 * present start, present end, driver start, driver end, OS render queue
 * start, OS render queue end, GPU render start, GPU render end). */
typedef struct {
    uint64_t id;
    uint64_t times[12];
    uint32_t gpu_active_us;
    uint32_t gpu_frame_us;
} vicious_gpu_streamline_report_frame_t;
typedef struct {
    int32_t result;
    uint8_t low_latency_available;
    uint8_t report_available;
    uint32_t count;
    vicious_gpu_streamline_report_frame_t frames[64];
} vicious_gpu_streamline_report_t;
/* (VICIOUS_REFLEX_LATENCY=report) Streamline's Reflex state with the
 * driver's per-frame latency report, the frames with a number oldest first:
 * 1 given; 2 the call failed (its result in `out`); 0 without Streamline or
 * without slReflexGetState in its plugin. Made on the presenting thread only
 * (Streamline says the call is not thread-safe). */
int32_t vicious_gpu_streamline_reflex_report(vicious_gpu_streamline_report_t* out);

/* ---- mfgunlock.cpp ---- */

/* The settings menu's option: multi frame generation unlocked on RTX 40 (1) or not; off
 * puts the model's own bytes back. */
void vicious_gpu_mfg_unlock_set(int32_t on);
/* A line for the menu, to `sink` (empty with nothing to say). */
void vicious_gpu_mfg_unlock_status(void (*sink)(void* ctx, const uint8_t* text, size_t len), void* ctx);
/* `count` frames to generate, or 1 while the unlock is on and the model is
 * not patched yet (it is patched here once loaded). */
uint32_t vicious_gpu_mfg_unlock_allowed(uint32_t count);
/* Between slInit and slSetD3DDevice, and after slSetD3DDevice: Streamline's
 * maximum lifted where the unlock is on, then the model. */
void vicious_gpu_mfg_unlock_before_streamline_start(void);
void vicious_gpu_mfg_unlock_after_streamline_start(void);
/* Whether DLSS can be asked for more than one frame through the unlock: on,
 * with Streamline's maximum lifted at its start. */
int32_t vicious_gpu_mfg_unlock_unlocked_now(void);

/* ---- mfgunlocker.cpp ---- */

/* At the start (the settings file read, before the title runs): MFG Unlocker
 * loaded unless `on` is 0. Only the
 * first call loads; a later one (the settings menu) is the next start's. */
void vicious_gpu_mfg_unlocker_start(int32_t on);
/* Before Streamline probes DLSS-G support, which is before the settings file is
 * read: the start above, as VICIOUS_MFG_UNLOCKER says (on; else not loaded). */
void vicious_gpu_mfg_unlocker_ensure_started(void);
/* Whether it is loaded in this run. */
int32_t vicious_gpu_mfg_unlocker_loaded(void);
/* A line for the menu, to `sink`. */
void vicious_gpu_mfg_unlocker_status(void (*sink)(void* ctx, const uint8_t* text, size_t len), void* ctx);

/* ---- reflex.cpp ---- */

/* The low latency mode asked for, from any thread at any time: 0 off, 1 on,
 * 2 on with boost. Given to the driver by the title's thread that next
 * comes to a tick, an origin event or a present. */
void vicious_gpu_reflex_set(uint8_t mode);
/* For the settings menu: how the mode stands now, to `sink` (empty with
 * nothing to say). */
void vicious_gpu_reflex_status(void (*sink)(void* ctx, const uint8_t* text, size_t len), void* ctx);
/* The title's update thread is about to run a game tick: the driver's sleep,
 * then the simulation of a new frame begins; and the tick has returned. */
void vicious_gpu_reflex_tick_begin(void);
/* Frame generation is about to change: the driver's sleep is taken with care
   for some seconds. */
void vicious_gpu_reflex_changed(void);
void vicious_gpu_reflex_tick_end(void);
/* The update thread flips the frame heaps: the tick it is in has a frame for
 * the render thread. Outside a tick and at a tick's second flip, nothing. */
void vicious_gpu_reflex_frame_built(void);
/* The render thread posts a frame's token item, with the token the frame's
 * record has: 0 for a new frame, whose item the submit thread runs as the
 * origin event. */
void vicious_gpu_reflex_frame_posted(uint64_t token);
/* The title's submit thread begins a frame at the origin event. */
void vicious_gpu_reflex_submit_begin(void);
/* The same thread has sent the frame's work and is about to sleep for its
 * flip: the submission ends here and not at the present. */
void vicious_gpu_reflex_sent(void);
/* A present handed to another thread: its frame taken as the title makes the
 * call (0 without the mode), and given to the present that thread makes next
 * (0: to none). */
uint64_t vicious_gpu_reflex_present_take(void);
void vicious_gpu_reflex_present_carries(uint64_t taken);
/* The title presents: the frame number the present carries (0 without the
 * mode), for vicious_gpu_reflex_present_end once it is made. */
uint64_t vicious_gpu_reflex_present_begin(void);
void vicious_gpu_reflex_present_end(uint64_t frame);
/* The frame the present being made carries (0: none), for its constants. */
uint64_t vicious_gpu_reflex_presenting_frame(void);
/* NVAPI's nvapi_QueryInterface, NVAPI initialised (for the driver profile
 * and the latency report); null where it is not there, why given to
 * `sink`. */
void* vicious_gpu_reflex_interface(void (*sink)(void* ctx, const uint8_t* text, size_t len), void* ctx);
/* Whether the frame stages are taken (VICIOUS_REFLEX_SLEEP=report or
 * VICIOUS_SUBMIT_SPLIT=report): the frame CSV then has their columns. */
int32_t vicious_gpu_reflex_stages_on(void);
/* The stages of the present made `age_ns` ago: 1 and the row (its values,
 * then the columns after them, into `out` of `room` floats; their counts;
 * `wait_at` -1 for none), or 0 without stages. Also feeds the 5 s summary. */
int32_t vicious_gpu_reflex_stages(uint64_t age_ns, float* out, size_t room, size_t* n_values, size_t* n_extras,
                                  int64_t* wait_at);
/* Nanoseconds in the stage stamps' time (the submit split's stamps). */
uint64_t vicious_gpu_reflex_now_ns(void);
/* The log's line of what was counted since the last, while the mode is on. */
void vicious_gpu_reflex_line(void);
/* A message the game's window got: 1 if it was a latency tool's ping, which
 * the next tick answers with a marker. */
int32_t vicious_gpu_reflex_ping(uint32_t message);

/* ---- reflexlatency.cpp ---- */

/* VICIOUS_REFLEX_LATENCY=report: whether it is on (read once); the frame
 * CSV header of its columns; at each present's end, the report asked for
 * once a second; and a row's columns, to `sink`: 1, or 0 (nothing given)
 * when off. */
int32_t vicious_gpu_reflex_latency_on(void);
const char* vicious_gpu_reflex_latency_header(void);
void vicious_gpu_reflex_latency_poll(void);
int32_t vicious_gpu_reflex_latency_columns(void (*sink)(void* ctx, const uint8_t* text, size_t len), void* ctx);

/* ---- submitsplit.cpp ---- */

/* VICIOUS_SUBMIT_SPLIT (report or sample): whether it is on (read once); the
 * frame CSV header of its columns after title_wait_at; the calling thread's
 * class as the split has seen it (1 other title, 2 layer, 3 recording, 4
 * render, 5 submit; 0: not seen, or off; registers nothing); one of the
 * layer's frame threads starts; a draw or dispatch recorded. */
int32_t vicious_gpu_split_on(void);
const char* vicious_gpu_split_extra_header(void);
int32_t vicious_gpu_split_this_class(void);
void vicious_gpu_split_layer_thread(void);
void vicious_gpu_split_drawn(void);

/* A timed call of the layer's: when it began, the frame it is placed in, its
 * list, the thread's entry, its kind. */
typedef struct vicious_gpu_split_timed_t {
    uint64_t began;
    uint64_t frame;
    const void* list;
    void* thread;
    uint32_t kind;
} vicious_gpu_split_timed_t;

/* A title list's call on `list` (kinds: 0 state/draw, 1 Reset, 2 Close, 3
 * barrier, 4 ExecuteCommandLists, 5 ray-tracing record) and the title's
 * ExecuteCommandLists: 1 and `out` filled when timed (then ended by its end
 * call, on its thread, once), 0 when not. Both note the host stall's class
 * first, timed or not. */
int32_t vicious_gpu_split_rec(const void* list, uint32_t kind, vicious_gpu_split_timed_t* out);
void vicious_gpu_split_rec_end(const vicious_gpu_split_timed_t* timed);
int32_t vicious_gpu_split_execute(vicious_gpu_split_timed_t* out);
void vicious_gpu_split_execute_end(const vicious_gpu_split_timed_t* timed);

/* The title's memory call (mapping physical pages, the write-combined heap's
 * commit and decommit): its start, 0 when not timed; its end. */
uint64_t vicious_gpu_split_vm_begin(void);
void vicious_gpu_split_vm_end(uint64_t began);
/* A VirtualQuery at `site` (0 XMemVirtualQuery, 1 the watch's is_view, 2
 * uncommitted_end, 3 accessible, 4 writable, 5 the host's read_sparse, 6 the
 * xmem fault handler): its start, 0 when off; its end with the region
 * answered (the title's site; else 0, 0). */
uint64_t vicious_gpu_split_vq_begin(void);
void vicious_gpu_split_vq_end(uint32_t site, uint64_t began, uint64_t base, uint64_t size);
/* The loader's console-instruction handler asked Windows about memory
 * (`why`: 0 a writable region not remembered, 1 one whose uses ran out, 2 the
 * next page's readability) for `ns`; the answer's region. Fit for an
 * exception handler (atomics and a try-lock only). */
void vicious_gpu_split_loader_query(uint8_t why, uint64_t ns, uint64_t base, uint64_t size);
/* A thread of the title's called a hooked wait or Sleep. */
void vicious_gpu_split_title_thread_seen(void);
/* The title's wait (only with the split on): its start; its end, from `at`
 * (the return address's offset in its image, 0 below it), `kind` 0
 * WaitForSingleObject, 1 WaitForSingleObjectEx, 2 WaitForMultipleObjects, 3
 * EnterCriticalSection, 4 AcquireSRWLockExclusive. */
uint64_t vicious_gpu_split_title_wait_begin(void);
void vicious_gpu_split_title_wait_end(size_t at, uint32_t kind, uint64_t began);

/* A frame of the stages' 5 s window, for the submit split's line: its split
 * columns (`count` floats at `values`), whether it was late and its
 * interval's excess over the running median then, its interval (ms), the
 * place of its longest wait. */
typedef struct vicious_gpu_split_seen_t {
    const float* values;
    size_t count;
    int32_t late_some;
    float late;
    float interval;
    uint32_t wait_at;
} vicious_gpu_split_seen_t;

/* Reflex's calls (reflex.cpp), from the stage stamps: the frame's 26 columns
 * against its origin event at `origin` (stamps' ns, 0: none) into `out`, NaN
 * where there is nothing, and its longest wait's place; the verdict of its
 * row (late 1); the 5 s line over `n` frames; the update thread's flip at
 * `at`; the render thread posted `frame`; the submit thread begins it; its
 * present begins. */
void vicious_gpu_split_columns(uint64_t frame, uint64_t origin, float* out, uint32_t* wait_at);
void vicious_gpu_split_verdict(uint64_t frame, int32_t late);
void vicious_gpu_split_line(const vicious_gpu_split_seen_t* frames, size_t n);
void vicious_gpu_split_flipped(uint64_t at);
void vicious_gpu_split_frame_posted(uint64_t frame);
void vicious_gpu_split_submit_begin(uint64_t frame);
void vicious_gpu_split_present_begin(uint64_t frame);

/* ---- dlss.cpp ---- */

/* DLSS is to answer the title's upscaler (1): VICIOUS_UPSCALER=dlss. */
int32_t vicious_gpu_dlss_wanted(void);
/* Ray Reconstruction is to make the picture (1): asked for with
 * VICIOUS_RAY_RECONSTRUCTION=1, DLSS is the upscaler and the library has it. */
int32_t vicious_gpu_dlss_rays_wanted(void);
/* Milliseconds since it made a picture last (all ones: it has not). */
uint64_t vicious_gpu_dlss_rays_age_ms(void);
/* What the layer's settings ask, from any thread, taken at the title's frame
 * reset: the upscaler (1 DLSS, any other number the title's own) and the
 * render size as a part of the output size. */
void vicious_gpu_dlss_ask_upscaler(uint32_t which);
void vicious_gpu_dlss_ask_scale(double scale);
/* Why DLSS cannot answer in this run, for the status (the first kept):
 * `missing` DLSS is not there, `not_used` the title is left as it is. */
void vicious_gpu_dlss_missing(const uint8_t* why, size_t len);
void vicious_gpu_dlss_not_used(const uint8_t* why, size_t len);
/* DLSS was asked for but cannot answer in this run (not_used was said): the
 * title would be left to its own pick of upscaler (1). */
int32_t vicious_gpu_dlss_unused(void);
/* The title's frame reset is hooked, its request the byte at `request`; the
 * begins of the render thread's frames are hooked. */
void vicious_gpu_dlss_reset_hooked(size_t request);
void vicious_gpu_dlss_render_thread_hooked(void);
/* The settings menu's text of the upscaler, to `sink` (empty with nothing to
 * say). */
void vicious_gpu_dlss_status(void (*sink)(void* ctx, const uint8_t* text, size_t len), void* ctx);
/* The title's hooks: its render thread begins a frame; its frame reset is
 * about to set its sizes; its mode pick went through the detour (`picked`
 * the title's, `answered` what it is told). */
void vicious_gpu_dlss_render_frame_begins(void);
void vicious_gpu_dlss_resetting(void);
void vicious_gpu_dlss_mode_picked(uint32_t picked, uint32_t answered);
/* The upscaler that answers as the title was last told (0 the title's own,
 * 1 DLSS); DLSS does (1); DLSS answers the title's pick (1; the first
 * question fixes what the title is told). */
uint32_t vicious_gpu_dlss_upscaler(void);
int32_t vicious_gpu_dlss_on(void);
int32_t vicious_gpu_dlss_answers(void);
/* The render size for an output of `width` x `height`: out[0], out[1]. */
void vicious_gpu_dlss_render_size(int32_t width, int32_t height, int32_t out[2]);
/* Makes NGX ready on the host device before the title runs: 1 and the line
 * to print, or 0 and why DLSS is not used, to `sink`. */
int32_t vicious_gpu_dlss_prepare(void (*sink)(void* ctx, const uint8_t* text, size_t len), void* ctx);
/* FidelityFX's four calls the title imports (ffx_api.h). */
uint32_t vicious_gpu_dlss_create_context(void** context, const uint8_t* desc, const void* allocator);
uint32_t vicious_gpu_dlss_destroy_context(void** context, const void* allocator);
uint32_t vicious_gpu_dlss_query(void** context, uint8_t* desc);
uint32_t vicious_gpu_dlss_dispatch(void** context, const uint8_t* desc);
#ifdef VICIOUS_DIAGNOSTICS
/* The report's line (copystat.cpp). */
void vicious_gpu_dlss_report(double frames);
#endif

/* ---- dlssfg.cpp ---- */

/* What DLSS's answer to the title's upscaler dispatch knows of the frame:
 * the title's depth and motion vector textures, the render and output size,
 * the motion vectors' scale, the jitter in render pixels, the description's
 * two plane distances and vertical field of view (radians), and its flags
 * (1 or 0). */
typedef struct {
    const void* depth;
    const void* vectors;
    uint32_t render[2];
    uint32_t upscale[2];
    float vectors_scale[2];
    float jitter[2];
    float planes[2];
    float fov;
    uint8_t reset;
    uint8_t depth_inverted;
    uint8_t vectors_jittered;
    uint8_t vectors_at_output;
} vicious_gpu_dlss_dispatched_t;

/* The title's camera for the frame it is drawing: its camera matrix (rows
 * right, up, back and position in the world; a point of the camera's space
 * times the matrix is the point in the world) and its projection's near and
 * far distance, vertical field of view in degrees and aspect. */
typedef struct {
    float matrix[4][4];
    float near_plane;
    float far_plane;
    float fov_degrees;
    float aspect;
} vicious_gpu_dlssfg_camera_t;
/* The panel's position part: what reads the title's camera on the thread
 * that records its upscaler dispatch, and the call made there each frame;
 * what reads the player's place (x, y, z, heading in degrees) and the game's
 * clock (hour, minute): bit 0 the place, bit 1 the clock are there. Set once,
 * before the title runs; without them the panel shows dashes. */
void vicious_gpu_perf_set_camera_source(int32_t (*source)(vicious_gpu_dlssfg_camera_t* out));
void vicious_gpu_perf_camera(void);
void vicious_gpu_perf_set_player_source(uint32_t (*source)(float place[4], int32_t clock[2]));
/* The same as one line of a crash report. */
void vicious_gpu_perf_place_line(void (*line)(void* ctx, const char* text, size_t len), void* ctx);
struct vicious_gpu_host_list;
/* Asks for `count` frames generated to each of the title's (0: off), from any
 * thread at any time; taken at the title's next present. What will be
 * generated: `count` within what DLSS offers, 0 where it offers none. */
uint32_t vicious_gpu_dlssfg_ask(uint32_t count);
/* For the settings menu: how frame generation stands against what was asked
 * for (empty while none is asked for), to `sink`. */
void vicious_gpu_dlssfg_status(void (*sink)(void* ctx, const uint8_t* text, size_t len), void* ctx);
/* The frames generated to each of the title's now (0: off). */
uint32_t vicious_gpu_dlssfg_generated_each(void);
/* V-sync asked for (1) or not (0), from any thread at any time; VICIOUS_VSYNC=on
 * asks for it at the start. And whether it is asked for. */
void vicious_gpu_vsync_set(int32_t on);
int32_t vicious_gpu_vsync_wanted(void);
/* The swap chain's next Present interval: 1 (wait for the screen's refresh,
 * no tearing) where V-sync is asked for and frame generation is off or says
 * it can sync; else 0 (at once, tearing allowed). */
uint32_t vicious_gpu_vsync_interval(void);
/* AMD's Anti-Lag 2 at the start of a game tick, where asked for
 * (antilag.cpp); the title's update thread. */
void vicious_gpu_antilag_tick(void);
/* DLSS frame generation runs or is asked for (1: it needs Reflex on). */
int32_t vicious_gpu_dlssfg_needs_reflex(void);
/* Sets what reads the title's camera on the thread that records its upscaler
 * dispatch (1 and the camera at `out`; 0 none): the first one set stays.
 * Without one no frame is generated. */
void vicious_gpu_dlssfg_set_camera_source(int32_t (*source)(vicious_gpu_dlssfg_camera_t* out));
/* Asks Streamline, set up when the host device was made, whether DLSS frame
 * generation is there and keeps the answer; each line to print (its answer,
 * and what frame generation starts with) to `sink`. */
void vicious_gpu_dlssfg_prepare(void (*sink)(void* ctx, const uint8_t* text, size_t len), void* ctx);
/* DLSS evaluated on host list `list` (its parts `parts`), the host side of
 * title list `title_list`: the frame's depth and motion vectors are copied
 * there and its camera read. */
void vicious_gpu_dlssfg_dispatched(const void* list, const struct vicious_gpu_host_list* parts, const void* title_list,
                                   const vicious_gpu_dlss_dispatched_t* d);
/* The title submits `lists` (title lists), in this order. */
void vicious_gpu_dlssfg_submitted(const void* const* lists, size_t n);
/* Title list `title_list` begins a new recording, or goes: what it recorded
 * for frame generation and never submitted is forgotten. */
void vicious_gpu_dlssfg_thrown_away(const void* title_list);
/* The title presents `shown` (the C++ host texture, `texture` its
 * ID3D12Resource) of `size` in a window of `window` (two numbers each) on
 * host `host`; `format` is the swap chain's (`plain`: the frame is read back
 * at once). The caller presents after it, which Streamline turns into the
 * generated frames and this one where DLSS generates. */
void vicious_gpu_dlssfg_present(const void* host, const void* shown, void* texture, const uint32_t* size,
                                const uint32_t* window,
                                /* the picture's rectangle in the window's buffers: left, top, width, height */
                                const uint32_t* place, int32_t format, int32_t plain,
                                /* draws the frame's interface planes alone on `list` into `target`, a cleared render
                                   target of the rectangle's size and `format`; null: nothing is told of the interface */
                                void (*interface_alone)(void* ctx, void* list, void* target), void* ctx);
/* The swap chain's buffers are about to be made again: no list of ours that
 * names a buffer still runs. */
int32_t vicious_gpu_dlssfg_before_resize(void);
#ifdef VICIOUS_DIAGNOSTICS
/* The report's line (copystat.cpp). */
void vicious_gpu_dlssfg_report(double frames);
#endif

/* ---- hdr.cpp ---- */

/* The `hdr` setting: HDR10 asked for at the start (1) or not (0). */
void vicious_gpu_hdr_want(int32_t on);
/* The `hdr_windows` setting: with `hdr` on and no screen in HDR mode, Windows'
   HDR mode is switched on for the main screen at the start (1) and off again
   at the end, or not (0). */
void vicious_gpu_hdr_windows(int32_t on);
/* The `hdr_peak` (0), `hdr_black` (1) and `hdr_menu` (2) settings, in nits;
   0: the screen's own (the menus: 203). */
void vicious_gpu_hdr_levels(int32_t which, double nits);
/* What white is in the menus and the panel on an HDR screen, in nits (before
   the planes' shaders are made). */
void vicious_gpu_planes_white(double nits);
/* With HDR asked for and a screen in HDR mode in Windows: 1 and its least,
   most and whole-screen luminance (nits) at `out`, and the title is told HDR
   from then on; else 0. */
int32_t vicious_gpu_hdr_display(float out[3]);
/* Whether the title was told the screen is in HDR mode. */
int32_t vicious_gpu_hdr_told(void);
/* Whether the swap chain presents HDR10 (PQ, BT.2020); the planes' draws
   are told the same (planes.cpp). */
void vicious_gpu_planes_hdr10(int32_t on);
/* The colour look laid over the picture (the colour_look setting): 0 none,
   1 vivid, 2 warm, 3 cool, 4 film, 5 black and white; from the next present
   (planes.cpp). Whether one is on and the picture is SDR (the present then
   draws the picture through the planes' pass instead of copying it). */
void vicious_gpu_planes_look(int32_t look);
int32_t vicious_gpu_planes_look_on(void);
/* vicious_gpu_planes_record over `place` alone, a rectangle of `back`: its
 * left, top, width and height. */
int32_t vicious_gpu_planes_record_in(const void* host, void* device, void* list, void* back, const uint32_t* place,
                                     int32_t format, void* plane, int32_t viewed, int32_t blend);
/* ---- throttle.cpp ---- */
/* The throttle bar: 1 the gas, 2 the brake, at `level` of 1; 0 none. */
void vicious_gpu_throttle(int32_t which, float level);
/* Whether it shows or still fades out; and drawn over `back`, a render target
 * of `list`, where the picture (`picture`: left, top, width and height)
 * stands in it: 1 if it was, each resource the list reads handed to `each` (a
 * new reference), kept until the list has run. */
int32_t vicious_gpu_throttle_shown(void);
int32_t vicious_gpu_throttle_record(const void* host, void* device, void* list, void* back, int32_t format,
                                    const uint32_t* picture, void (*each)(void* ctx, void* resource), void* ctx);

/* All of the render target `back` made black. */
void vicious_gpu_planes_black(const void* host, void* list, void* back);
/* Where the picture stands in its window (hostshow.cpp): left, top, width
 * and height, as parts of the window's client area. 0, 0, 1, 1 but in a
 * window of another shape than the picture's. */
void vicious_gpu_hostdev_picture_place(float* place);
/* Whether the swap chain presents HDR10 (PQ, BT.2020). */
int32_t vicious_gpu_hdr_active(void);
/* An SDR colour as a ten-bit PQ word (alpha 3) for the HDR10 swap chain. */
uint32_t vicious_gpu_hdr_word(uint8_t r, uint8_t g, uint8_t b);
/* The swap chain (IDXGISwapChain3) just made or resized with buffers of
   `format`: HDR10 where the title was told HDR and the picture is ten bits. */
void vicious_gpu_hdr_swap_chain(void* swap_chain, int32_t format);

/* ---- dlss.cpp: the field of view ---- */

/* The game camera's field of view (vertical degrees) as the title gave it
   and as the field of view setting widened it (cpp\hle\guards\fov.cpp): the
   upscaler and frame generation are handed the one drawn. */
void vicious_gpu_dlss_fov_widened(float given, float used);

#ifdef __cplusplus
}
#endif

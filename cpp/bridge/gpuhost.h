/* The host's C side (cpp\gpu\host\host.h): what the host's C++ asks of the
 * rest of the layer, and the C++ exports of other modules it calls that have
 * no header of their own. */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ==== Aftermath (aftermath.cpp) ==== */

/* cpp\gpu\host\aftermath.cpp (called in builds with the aftermath feature,
 * VICIOUS_AFTERMATH): enabled before the device is made, initialized with it
 * (ID3D12Device*, borrowed), the dump of a fault waited for, and whether it
 * wants objects named. */
void vicious_gpu_aftermath_enable(void);
void vicious_gpu_aftermath_initialize(void* device);
void vicious_gpu_aftermath_wait_dump(void);
int32_t vicious_gpu_aftermath_wanted(void);

/* ==== the host's exports (hostabi.cpp) ====
 * A host is `vicious_gpu_hostdev_get`'s pointer; a host list the C++ object's
 * address. A `_slot` is the address where the object keeps that COM pointer
 * (for the life of the host or list), so a caller can borrow it. */
const void* vicious_gpu_hostdev_get(void);
int32_t vicious_gpu_hostdev_run_own(void* list, void* fence, uint64_t value);
/* Host::read_now: n parts (subresource, footprint) of `texture` read back now;
 * the bytes to `sink`; 0 if none came. */
int32_t vicious_gpu_hostdev_read_now(void* texture, const uint32_t* subs, const void* rows, size_t n, uint64_t total,
                                     void (*sink)(void* ctx, const uint8_t* bytes, size_t len), void* ctx);
void vicious_gpu_hostdev_counts(uint64_t made[6], uint64_t alive[8], uint64_t lists[4]);
void vicious_gpu_hostdev_on_failure(void (*report)(const char* text, size_t len));
void vicious_gpu_hostdev_on_report(void (*report)(void));
void vicious_gpu_hostdev_on_every_report(void (*report)(void));
void vicious_gpu_hostdev_on_frame_thread(void (*start)(void));
int32_t vicious_gpu_hostdev_on_wine(void);
/* A note of the list (diagnostics builds): of a read of `bytes` at
 * `address`, or of a command where `bytes` is 0; `make` gives the text to
 * its sink when the note is kept. */
void vicious_gpu_hostlist_note_made(const void* list,
                                    void (*make)(void* ctx, void (*sink)(void* sink_ctx, const uint8_t* text, size_t len),
                                                 void* sink_ctx),
                                    void* ctx, uint64_t address, uint64_t bytes);
/* host::watch_shown (diagnostics builds): a host object a descriptor shows. */
void vicious_gpu_hostdev_watch_shown(void* object, const uint8_t* shape, size_t len);
/* The list holds an object until it is reset: `f(ctx)` drops it. */
void vicious_gpu_hostlist_hold_with(const void* list, void (*f)(void* ctx), void* ctx);

/* What a host list is told of a host copy (mirror::Shadow*), a host
 * texture (resource::HostTexture*) or a twin (resource::Twin*): the C++
 * objects, borrowed (the list takes counts of its own). `sub`: six numbers,
 * as a texture barrier's subresources. */
int32_t vicious_gpu_hostlist_hold_copy(const void* list, const void* shadow);
/* Many at once: `copies` is a std::shared_ptr<const mirror::HeldCopies>. */
void vicious_gpu_hostlist_hold_copies(const void* list, const void* copies);
int32_t vicious_gpu_hostlist_holds_copy(const void* list, const void* shadow);
int32_t vicious_gpu_hostlist_refresh_asked(const void* list, const void* shadow, size_t address, size_t len);
void vicious_gpu_hostlist_defer_refresh(const void* list, const void* shadow, size_t address, size_t len, uint32_t who,
                                        uint64_t declared);
// What the list's steps and textures come to, worked out now if the list is
// closed (its heap pass was the last to add to it).
void vicious_gpu_hostlist_sum_if_closed(const void* list);
struct vicious_gpu_list_refresh;
void vicious_gpu_hostlist_defer_refresh_many(const void* list, const struct vicious_gpu_list_refresh* items, size_t n);
void vicious_gpu_hostlist_defer_exact(const void* list, const void* shadow, size_t address, size_t len, uint32_t who,
                                      uint64_t declared);
void vicious_gpu_hostlist_defer_gpu_write(const void* list, const void* shadow, size_t address, size_t len);
void vicious_gpu_hostlist_note_readback(const void* list, const void* shadow, size_t address, size_t len);
int32_t vicious_gpu_hostlist_note_open_use(const void* list, const void* object);
int32_t vicious_gpu_hostlist_card_constants(const void* list, const void* shadow, uint64_t address, uint64_t len,
                                            void** buffer, uint64_t* at);
int32_t vicious_gpu_hostlist_uses(const void* list, const void* resource, const void* copy, uint32_t wanted);
/* Whether the list wrote `source` since it was last asked this for `view`,
   a texture that is brought up to date from it by copies. */
int32_t vicious_gpu_hostlist_source_written(const void* list, const void* view, const void* source);
int32_t vicious_gpu_hostlist_last_use(const void* list, const void* copy, uint32_t* state);
void vicious_gpu_hostlist_holds_twin(const void* list, const void* twin);
/* What a barrier of the title's says of a host texture: it leaves `sub` in
 * `layout`; whether it takes it to one the title writes it in. */
typedef struct vicious_gpu_stated {
    const void* copy;
    uint32_t sub[6];
    uint32_t layout;
    int32_t written;
    /* 1: nothing of its submission may use it after this (SyncAfter NONE);
       2: nothing of its submission used it before (SyncBefore NONE). */
    uint32_t scope;
} vicious_gpu_stated;
void vicious_gpu_hostlist_stated(const void* list, const vicious_gpu_stated* said, size_t n);
/* A barrier recorded into `list` takes `sub` of the twin's depth texture
   into the unordered access layout, or out of it (memory/twinroom.cpp). */
void vicious_gpu_hostlist_twin_turn(const void* list, const void* twin, const uint32_t* sub, int32_t into);
void vicious_gpu_hostlist_twin(const void* list, const void* depth, const void* twin, const uint32_t* sub,
                               int32_t into);
/* Baskets into twins that wait for who comes next (draw/depthhands.cpp): any
   there; and of `twin`: 0 carried now, 1 falls once next spell ran, 2 waits
   past next spell (no twin: 0 next spell came to naught, 1 it ran, 2 all
   wait past it). */
int32_t vicious_gpu_hostlist_twins_held(const void* list);
void vicious_gpu_hostlist_twin_held(const void* list, const void* twin, int32_t does);
int32_t vicious_gpu_hostdev_flights_write_only(const void* shadow, size_t from, size_t to);
/* Whether the card has run submission `flown` of the host's direct queue. */
int32_t vicious_gpu_hostdev_has_run(uint64_t flown);
/* host::retire of a host copy: it goes once no running submission can read it. */
void vicious_gpu_hostdev_retire_shadow(const void* shadow);

/* The root signatures of the passes of rt and sharpen and a barrier of
 * theirs, as the host makes them: a D3D12_ROOT_PARAMETER or a
 * D3D12_RESOURCE_BARRIER written to `out`; `resource` is borrowed (the
 * barrier holds it without a count). The root signature from `n`
 * D3D12_ROOT_PARAMETERs: a new reference, or null with the HRESULT in
 * `error`. */
void vicious_gpu_hostdev_root_param_constants(uint32_t shader_register, uint32_t values, void* out);

/* ==== the picture and its window (hostshow.cpp, hostwindow.cpp) ==== */

/* The title presents host texture `texture` as frame `frame`, with `over`
 * laid over it (host textures' handles, borrowed for the call):
 * -1 if nothing was shown (or there is no host), else 1 if what was shown
 * is black (diagnostics builds) and 0 if not. */
int32_t vicious_gpu_hostdev_show(const void* texture, const void* const* over, size_t n, uint64_t frame);
/* For a window's procedure: 1 if the message is one the layer takes in the
 * picture's window (F2, the full-screen wish, Alt+Enter). */
int32_t vicious_gpu_hostdev_alt_enter(void* hwnd, uint32_t message, size_t wparam, intptr_t lparam);
/* The input side's handler of window messages (the first one given stays):
 * 1 and the procedure's result in `result` when it took the message. */
void vicious_gpu_hostdev_on_window_input(int32_t (*handler)(void* hwnd, uint32_t message, size_t wparam,
                                                            intptr_t lparam, intptr_t* result));
int32_t vicious_gpu_hostdev_window_input(void* hwnd, uint32_t message, size_t wparam, intptr_t lparam,
                                         intptr_t* result);
/* 1 while F2 has freed the mouse pointer. */
int32_t vicious_gpu_hostdev_cursor_free(void);
/* The settings' full-screen wish for the picture's window: 0 a window, 1
 * borderless over its monitor, 2 the screen to itself. */
void vicious_gpu_hostdev_ask_fullscreen(int32_t mode);
/* 1 while the swap chain has the screen to itself (no other window shows). */
int32_t vicious_gpu_hostdev_exclusive(void);
/* The DPI of the picture window's monitor and the window's client height in
 * its pixels; 0 when not known. */
int32_t vicious_gpu_hostdev_shown_dpi(uint32_t* dpi, uint32_t* height);
/* 1 while the frame shown last had the world in it; 0 for a menu, a loading or a black screen, and before the first frame. */
int32_t vicious_gpu_hostdev_world_shown(void);
/* `vicious prepare`, after the last pipeline: waits for the driver's own background compiles (VICIOUS_PREPARE_FINISH: at most
   so many seconds, 0 none), or until `stop` returns non-zero. */
void vicious_gpu_host_background_finish(int32_t (*stop)(void* ctx), void* ctx);
/* 1: a draw stands still for a pipeline, so the driver's own shader threads run first; 0: it goes on. Calls nest. */
void vicious_gpu_host_driver_first(int32_t on);

/* What the picture asks of the rest of the layer. Device,
 * lists, resources, swap chain and factory are COM pointers borrowed for the
 * call; a pointer handed back carries a reference of its own. */
/* cpp\gpu\diag\capture.cpp: whether frame `frame` is to be saved; a read-back buffer
 * of `texture` recorded into `list` (its D3D12_PLACED_SUBRESOURCE_FOOTPRINT
 * to `footprint`), or null; the buffer saved once the list has run. */
int32_t vicious_gpu_capture_wanted(uint64_t frame);
void* vicious_gpu_capture_read_back(void* device, void* list, void* texture, void* footprint);
void vicious_gpu_capture_save_read_back(uint64_t frame, void* buffer, const void* footprint);
/* Diagnostics builds: a probe of `texture` recorded into `list` (a buffer,
 * or null), and whether the probe found the frame black. */
void* vicious_gpu_capture_probe(void* device, void* list, void* texture);
int32_t vicious_gpu_capture_black(void* buffer);
/* The frame meter's lines of the ray tracing (cpp\gpu\rt\rtpool.cpp). */
void vicious_gpu_rt_log_switches(double frames);

#ifdef __cplusplus
}
#endif

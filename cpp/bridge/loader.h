/* The title image's loading (cpp/loader), called by the program (cpp/app)
   and the console services. Plain C: nothing thrown crosses it. */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- prepare.cpp: the copy the Windows loader maps and does not run ---- */

/* What the parsed original says (vicious-pe's ImageInfo). The sections are
   read in place: `count` records `stride` bytes apart, each u32 rva,
   virtual size, file offset, file size in a row from `sections`. */
typedef struct {
    uint16_t characteristics;
    uint16_t dll_characteristics;
    uint32_t import_count;
    uint32_t has_tls;
    uint32_t tls_directory_rva;
    uint64_t tls_callbacks_va;
    const void* sections;
    size_t section_count;
    size_t section_stride;
} vicious_loader_image_t;

/* Errors of vicious_loader_prepare: 0 is success. */
enum {
    VICIOUS_LOADER_PREPARE_OK = 0,
    VICIOUS_LOADER_NO_FILE_HEADER,       /* "no file header" */
    VICIOUS_LOADER_NO_OPTIONAL_HEADER,   /* "no optional header" */
    VICIOUS_LOADER_NO_IMPORT_RVA,        /* "no import RVA" */
    VICIOUS_LOADER_IMPORT_OVERFLOW,      /* "import terminator RVA overflow" */
    VICIOUS_LOADER_TLS_NOT_FILE_BACKED,  /* "TLS directory is not file-backed" */
    VICIOUS_LOADER_FIELD_OUTSIDE,        /* "header field outside of file" */
};

/* Writes the patched copy of `original` (`len` bytes) to `out` (`len`
   bytes) and the BLAKE3 of the original to `hash`. */
int vicious_loader_prepare(const uint8_t* original, size_t len, const vicious_loader_image_t* image, uint8_t* out,
                           uint8_t hash[32]);

/* ---- thunks.cpp: stubs for imports nobody implements ---- */

typedef struct vicious_loader_thunks vicious_loader_thunks_t;
/* Policies: 0 trap (log, break into a debugger, abort), 1 log once and return 0. */
enum { VICIOUS_LOADER_TRAP = 0, VICIOUS_LOADER_RETURN_ZERO = 1 };
/* Room for `count` stubs; NULL with the Windows error in `error`. */
vicious_loader_thunks_t* vicious_loader_thunks_new(size_t count, uint32_t* error);
/* A stub for `dll!symbol` (texts not NUL-terminated, copied); 0 when the
   block is full. */
int vicious_loader_thunks_emit(vicious_loader_thunks_t* block, const char* dll, size_t dll_len, const char* symbol,
                               size_t symbol_len, uint32_t policy, uintptr_t* out);
/* Makes the block read+execute and gives back the handle (the stubs stay
   for the process's life). 0, or the Windows error. */
uint32_t vicious_loader_thunks_seal(vicious_loader_thunks_t* block);
/* Gives back an unsealed block's handle (an error path); the memory stays. */
void vicious_loader_thunks_drop(vicious_loader_thunks_t* block);

/* ---- tls.cpp: static TLS of an exe mapped as a DLL ---- */

/* The TLS index of the title's image, 0 once it is in our own block;
   0xFFFFFFFF before. */
uint32_t vicious_loader_title_tls_index(void);
/* Makes the thread-locals of an exe mapped as a DLL reachable by its code,
   which takes its index for 0: in our own block (vicious_loader_tls_home).
   `tls_index_at`: where the image's `_tls_index` lies. 1 when done; 0 with
   the reason in `why`. */
int32_t vicious_loader_tls_redirect(uintptr_t base, uint32_t* tls_index_at, const char** why);

/* ---- detour.cpp: room for code of ours beside an image's ---- */

/* `len` writable, zeroed bytes within rel32 reach of [base, base + size),
   leaked; 0 when there is none (or the image is 1 GiB or more). */
uintptr_t vicious_loader_near_block(uintptr_t base, size_t size, size_t len);

/* ---- tls_home.cpp: the title's thread-locals in our own block ---- */

/* The bytes at the start of our exe's static TLS block that no thread-local
   of ours uses. */
size_t vicious_loader_tls_room(void);
/* Puts an exe's thread-locals there, on every thread there is and every one
   to come: `raw_len` bytes at `raw`, then `zero` bytes of zeros, aligned to
   `align`. 1 when done (`threads`: how many others ran already), before any
   of its code has run; 0 with the reason in `why` when not, nothing changed. */
int32_t vicious_loader_tls_home(const void* raw, size_t raw_len, size_t zero, size_t align, size_t* threads,
                                const char** why);
/* The calling thread's own, as it starts (from our TLS callback). */
void vicious_loader_tls_home_thread(void);

/* ---- after.cpp and after.asm: something done after one call returns ---- */

/* Takes a site for the call at `target` (bytes `old`, E8 rel32) and makes
   its stub, for a C routine `after(first, cookie)` of ours: the caller then
   aims the call at `stub` (vicious_loader_call_site). What the routine
   throws is caught, counted and named; the title goes on as if it had not
   run. 0, or 1 when the sites (256) or a page for the stub run out. */
int32_t vicious_loader_after_stub_c(uintptr_t target, const uint8_t old[5],
                                    void (*after)(uintptr_t first, uintptr_t cookie), uintptr_t cookie,
                                    uintptr_t* stub);
/* Returns met with no call entered on their thread (must be 0). */
uint64_t vicious_loader_after_unpaired(void);
/* Routines that threw, caught (the hook guard's line; must be 0). */
uint64_t vicious_loader_after_routine_panics(void);

/* ---- tls_watch.cpp: the diagnostics build's watch on three TLS words ---- */

void vicious_loader_tls_watch_install(void);
void vicious_loader_tls_watch_arm(void);
/* The crash report's line for this thread's `block`, into `out`; its length. */
size_t vicious_loader_tls_watch_at_assertion(uintptr_t block, char* out, size_t room);

/* ---- crash.cpp: naming the faulting code when title code crashes ---- */

/* Sets the crash log file (UTF-16, `len` units); 1 when set now, 0 when it
   was set already. */
int32_t vicious_loader_crash_log_to(const uint16_t* path, size_t len);
/* A failure that is not an exception (the host GPU's): printed and into the
   crash log, with the title's last debug output. */
void vicious_loader_log_crash(const char* text, size_t len);
/* Keeps a line of the title's debug output for the next crash report. */
void vicious_loader_note_title_output(const char* text, size_t len);
/* Installs the vectored handler and the unhandled-exception filter; with
   the diagnostics build's TLS watch when `with_tls_watch`. */
void vicious_loader_report_crashes(int32_t with_tls_watch);
/* For an unhandled-exception filter: reports the exception (an
   EXCEPTION_POINTERS) about to end the process, into the crash log too. */
void vicious_loader_report_unhandled(const void* info);
/* `pc` as `module+rva` (or the bare address), into `out`; its length. */
size_t vicious_loader_locate(uintptr_t pc, char* out, size_t room);
/* What is mapped at `address`, as an access violation's report says it. */
size_t vicious_loader_memory_at(uintptr_t address, char* out, size_t room);
/* The console CPU's instructions (pure, for the test): clwb's length or 0;
   a clwb loop (1, its registers and length, or 0); cmp's flags. */
size_t vicious_loader_clwb_len(const uint8_t code[15]);
int32_t vicious_loader_clwb_loop(const uint8_t* code, size_t len, uint8_t* base, uint8_t* limit, size_t* out_len);
uint32_t vicious_loader_cmp_flags(uint64_t a, uint64_t b);

/* ---- stacks.cpp: where every thread is ---- */

/* Every other thread's stack to stderr. */
void vicious_loader_dump_stacks(void);
/* VICIOUS_STACKS=<seconds>[,...]: the stacks at those times from now. */
void vicious_loader_dump_stacks_on_schedule(void);

/* ---- detour.cpp: our code in place of title code ---- */

/* Errors, each with a value: 0 is success. */
enum {
    VICIOUS_LOADER_DETOUR_LENGTH = 1,  /* the length */
    VICIOUS_LOADER_DETOUR_DISPLACEMENT, /* the offset */
    VICIOUS_LOADER_DETOUR_OTHER_CODE,   /* the address */
    VICIOUS_LOADER_DETOUR_NO_ROOM,      /* the address */
    VICIOUS_LOADER_DETOUR_REACH,        /* the address */
    VICIOUS_LOADER_DETOUR_PROTECT,      /* the address */
};
/* `original` is stored (release) before the hook can be reached. */
int32_t vicious_loader_detour(uintptr_t target, const uint8_t* displaced, size_t len, const size_t* rip_relative,
                              size_t rip_count, uintptr_t hook, uintptr_t* original, uintptr_t* value);
/* The detour's relay, copy and jump back for a relay at `relay` (pure):
   `out` has room for 64 bytes; the entry's jump in `jump`. */
int32_t vicious_loader_detour_code(uintptr_t target, const uint8_t* displaced, size_t len, const size_t* rip_relative,
                                   size_t rip_count, uintptr_t hook, uintptr_t relay, uint8_t* out, size_t* out_len,
                                   int32_t* jump, uintptr_t* value);
int32_t vicious_loader_replace(uintptr_t target, const uint8_t* entry, size_t len, uintptr_t hook, uintptr_t* value);
int32_t vicious_loader_call_site(uintptr_t target, const uint8_t old[5], uintptr_t hook, uintptr_t* value);
int32_t vicious_loader_patch(uintptr_t target, const uint8_t* old, size_t len, const uint8_t* now, size_t now_len,
                             uintptr_t* value);
int32_t vicious_loader_call_stub(uintptr_t target, const uint8_t* old, size_t len, const uint8_t* stub,
                                 size_t stub_len, uintptr_t* value);

/* ---- callhook.cpp: small hooks in the title's code ---- */

/* The general registers as a hook thunk saved them, lowest address first;
   `ret` is the return address on the stack (writable). */
typedef struct {
    uint64_t r11, r10, r9, r8, rdx, rcx, rax, flags, ret;
} vicious_loader_regs_t;
/* An error's text, and the Windows error that follows it (0: none). */
typedef struct {
    char text[512];
    size_t len;
    uint32_t os_error;
} vicious_loader_error_t;
/* `before` is a routine fn(*mut regs); `after` fn(u64 rax, *mut u64 ret).
   0, or 1 with `error` filled. */
int32_t vicious_loader_redirect_call(uintptr_t site, uintptr_t target, uintptr_t before, vicious_loader_error_t* error);
int32_t vicious_loader_hook_entry(uintptr_t entry, const uint8_t* prologue, size_t len, uintptr_t before,
                                  vicious_loader_error_t* error);
int32_t vicious_loader_patch_bytes(uintptr_t at, const uint8_t* expected, size_t len, const uint8_t* now,
                                   size_t now_len, vicious_loader_error_t* error);
int32_t vicious_loader_hook_after_stub(uintptr_t after, uintptr_t* stub, vicious_loader_error_t* error);
/* Pure, for the test: whether 5 bytes at `site` are `call target`; the
   thunk's and the after stub's code (their full length, at most `room`
   bytes written). */
int32_t vicious_loader_is_call_to(const uint8_t* code, size_t len, uintptr_t site, uintptr_t target);
size_t vicious_loader_before_thunk(uintptr_t before, const uint8_t* replaced, size_t len, uintptr_t resume, uint8_t* out,
                                   size_t room);
size_t vicious_loader_after_code(uintptr_t after, uint8_t* out, size_t room);

/* ---- hooks.cpp: per-build addresses ---- */

/* The title's watchdog heartbeat in the image at `base` whose original
   BLAKE3 is `hash`; 0 for another build. */
uintptr_t vicious_loader_watchdog_heartbeat(uintptr_t base, const uint8_t hash[32]);

/* ---- windows.cpp and threads.cpp: a mapped image and its notices ---- */

/* What a mapped image needs of vicious-pe's parse. Sections as in
   vicious_loader_image_t, with the characteristics the fifth u32. */
typedef struct {
    uint32_t size_of_image;
    uint32_t entry_rva;
    uint32_t is_dll;
    uint32_t has_tls;
    const uint32_t* tls_callbacks;
    size_t tls_callback_count;
    const void* sections;
    size_t section_count;
    size_t section_stride;
} vicious_loader_info_t;
/* Slot errors: 0 is success. */
enum {
    VICIOUS_LOADER_SLOT_OUTSIDE_IMAGE = 1,
    VICIOUS_LOADER_SLOT_MISALIGNED,
    VICIOUS_LOADER_SLOT_NOT_DATA,
    VICIOUS_LOADER_SLOT_NOT_CODE,
    VICIOUS_LOADER_SLOT_UNWRITABLE,
};
/* `bytes` to `path` unless it holds them already, through `tmp`; 0, or the
   Windows error of the step in `step` (1 writing, 2 renaming). */
uint32_t vicious_loader_write_if_changed(const uint16_t* path, size_t path_len, const uint16_t* tmp, size_t tmp_len,
                                         const uint8_t* bytes, size_t len, uint32_t* step);
/* LoadLibraryExW; 0 with the module, or the Windows error. */
uint32_t vicious_loader_map(const uint16_t* path, size_t len, uintptr_t* module);
/* The image at `base` is a title image (threads.cpp's list). */
void vicious_loader_mapped(uintptr_t base, const vicious_loader_info_t* info);
int32_t vicious_loader_code_address(uintptr_t base, uint32_t rva, uintptr_t* out);
int32_t vicious_loader_read_pointer(uintptr_t base, uint32_t rva, uintptr_t* out);
int32_t vicious_loader_write_pointer(uintptr_t base, uint32_t rva, uintptr_t pointer, uint32_t* os_error);
/* 0, or the Windows error with the slot in `failed_rva`. */
uint32_t vicious_loader_write_slots(uintptr_t base, const uint32_t* rvas, const uintptr_t* values, size_t count,
                                    uint32_t* failed_rva);
uint64_t vicious_loader_read_slot(uintptr_t base, uint32_t rva);
/* An export by name (NUL-terminated), or by `ordinal` when `name` is NULL. */
uintptr_t vicious_loader_export(uintptr_t base, const char* name, uint16_t ordinal);
/* TLS callbacks and DllMain(DLL_PROCESS_ATTACH): 0, 1 DllMain returned
   FALSE, 2 not a mapped image. */
int32_t vicious_loader_attach(uintptr_t base);
void vicious_loader_detach(uintptr_t base);
/* On the title's main thread: attaches `dlls` in order, runs the image's
   TLS callbacks, then its entry point (its result in `exit_code`). 0, or
   vicious_loader_attach's error for `dlls[*failed]`. */
int32_t vicious_loader_start(uintptr_t base, const uintptr_t* dlls, size_t count, size_t* failed, uint32_t* exit_code);
void vicious_loader_unload(uintptr_t base);
/* -1 not a title image, 0 refused (static TLS), 1 done. */
int32_t vicious_loader_disable_thread_calls(uintptr_t base);

/* ---- console_insn.cpp: the console CPU's instructions done in software ---- */

/* Replaces the console's instructions this processor lacks in the title's code
   (VICIOUS_PATCH_CLZERO / VICIOUS_PATCH_WAITS / VICIOUS_PATCH_FIELDS). Once,
   before title code runs; `image` is the title exe's base. */
void vicious_loader_patches_start(uintptr_t image);
/* Told of each question to Windows about memory the console instructions'
   emulation asks: why (0 a region not remembered, 1 one whose uses ran out,
   2 the next page), ns, the answer's region base and size. It runs in the
   faulting thread's exception handler: it must not wait. */
typedef void (*vicious_loader_memory_query_t)(uint8_t why, uint64_t ns, uint64_t base, uint64_t size);
/* From now on each memory question is told to `tell` (the first call's;
   later calls are ignored). */
void vicious_loader_on_memory_query(vicious_loader_memory_query_t tell);

/* ---- relocate.cpp: static data of the title's moved out of its image ---- */

/* A range of the image's data to move: where it is and its length, the
   bytes it gets in our block (len or more), how many instructions of the
   build address it, the instructions that reach it from outside it (offsets
   of each one's instruction), and displacements that reach it from a
   register holding an address outside it (pairs: the field's offset, its
   value as a 32-bit integer). */
typedef struct {
    uint32_t rva, len, room, sites;
    const uint32_t* extra;
    size_t extra_count;
    const uint32_t* fields;
    size_t field_count;
    /* How many of the last `fields` hold the distance taken off (a pointer
       into the range less such a register's address): they move the other
       way. */
    size_t taken_count;
} vicious_loader_moved;
enum {
    VICIOUS_LOADER_MOVE_HEADERS = 1, /* the image's headers cannot be read */
    VICIOUS_LOADER_MOVE_SITES,       /* range `range` (at `at`) has `count` references, not `expected` */
    VICIOUS_LOADER_MOVE_POINTER,     /* an absolute pointer at `at` points into range `range` */
    VICIOUS_LOADER_MOVE_IMAGE_RELATIVE, /* the operand at `at` may address range `range` from the image base */
    VICIOUS_LOADER_MOVE_EXTRA,       /* the site at `at` named for range `range` is not as named */
    VICIOUS_LOADER_MOVE_NO_ROOM,     /* no room near the image for `bytes` */
    VICIOUS_LOADER_MOVE_REACH,       /* the block is out of reach of the field at `at` */
    VICIOUS_LOADER_MOVE_PROTECT,     /* the code at `at` cannot be made writable */
};
typedef struct {
    int32_t kind;
    uint32_t at;
    size_t range;
    uint32_t count, expected;
    size_t bytes;
} vicious_loader_move_error;
/* Moves each range to memory of ours near the image at `base` and aims the
   code that addresses it there; where each now is in `homes`. 0, or an
   error's kind (with `error` filled). */
int32_t vicious_loader_move_data(uintptr_t base, const vicious_loader_moved* moved, size_t count, uintptr_t* homes,
                                 vicious_loader_move_error* error);
/* The end of each function of `starts` (offsets in the image): the function
   table's, or a leaf function's first `ret`; found[i] 0 where neither. */
void vicious_loader_function_ends(uintptr_t base, const uint32_t* starts, size_t count, uint32_t* ends,
                                  uint8_t* found);

/* ---- replay.cpp and replay.asm: title functions run again for added slots ---- */

/* The most slots that can be added. */
#define VICIOUS_LOADER_MAX_ADDED 16
/* vicious_loader_detour with the displaced instructions found by decoding
   [target, end): a detour error (OTHER_CODE, `value` the target, when its
   first five bytes hold a branch or are branched into). */
int32_t vicious_loader_detour_found(uintptr_t target, uintptr_t end, uintptr_t hook, uintptr_t* original,
                                    uintptr_t* value);
/* What vicious_loader_detour_found would displace (pure): the length, or 0. */
size_t vicious_loader_displaced(uintptr_t target, uintptr_t end, uint8_t out[32], size_t* relative,
                                size_t* relative_count);
void vicious_loader_replay_bytes(uint32_t tls_index, size_t flag_at, size_t index_at);
void vicious_loader_replay_for(const uint8_t* index_bytes, size_t count);
void vicious_loader_replay_dirty(const uintptr_t rows[3]);
typedef struct {
    uintptr_t start, end;
    uint32_t dirty;
} vicious_loader_replay_function;
typedef struct {
    uintptr_t target;
    int32_t code;
    uintptr_t value;
} vicious_loader_replay_failure;
/* Detours each function to the replay thunk; the failures (room for
   `count`) and their number. */
size_t vicious_loader_replay_install(const vicious_loader_replay_function* functions, size_t count,
                                     vicious_loader_replay_failure* failed);

/* A module's lines for every crash report: `source(line, report)` gives each
   to `line(report, text, len)`. At most eight; the first eight stay. */
typedef void (*vicious_loader_crash_line_source)(void (*line)(void* report, const char* text, size_t len),
                                                 void* report);
void vicious_loader_crash_lines_add(vicious_loader_crash_line_source source);
/* Who counts the pictures shown so far (a script that stumbles over and over
   while none comes goes round in a loop). */
void vicious_loader_pictures_by(uint64_t (*count)(void));

#ifdef __cplusplus
}
#endif

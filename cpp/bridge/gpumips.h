/* The mip handles' C side (cpp\gpu\mips\): the C structs and the exports
 * the front end (cpp\app\mips.cpp) and the other C++ modules call (the
 * memory lines, the pager, the placed chunks, the storage queue, the
 * make-ahead worker). A handle is a number, an image or a byte run is
 * handed to the caller's sink for the call, a storage request's hold is an
 * address of ours the caller gives back once. */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The bit every handle has set and no address has. */
#define VICIOUS_GPU_MIPS_HANDLE (1ull << 62)

/* The kinds of a range: a level set read whole into a range of its own, a
 * texture's in-place memory. */
#define VICIOUS_GPU_MIPS_WHOLE 0u
#define VICIOUS_GPU_MIPS_IN_PLACE 1u

/* The kinds of a queued op (`vicious::gpu::mips::Op`). */
#define VICIOUS_GPU_MIPS_UPLOAD 0u
#define VICIOUS_GPU_MIPS_COPY 1u
#define VICIOUS_GPU_MIPS_SHOWS 2u

/* A range the title asks for: its texinfo (an address, a name for the
 * diagnostics), its class's key (the class entry's first qword), the bytes
 * it asked its allocator for, the console description of the class's full
 * texture (14 words), the kind, the first title level it holds once its
 * reads have landed, what names its content (`has_content`: the hash of its
 * mip file's path and the texinfo's index in that file), its mip slot
 * (`has_slot`: the index, the u16 at texinfo+6, and the class's level
 * entries), whether the title's CPU reads its finest level, and whether a
 * whole range's bytes are the image of the description shifted to start at
 * `first`. 112 bytes. */
typedef struct vicious_gpu_mips_range {
    size_t texinfo;
    uint64_t class_key;
    uint64_t size;
    uint32_t desc[14];
    uint32_t kind;
    uint32_t first;
    uint32_t content_path;
    uint32_t content_index;
    uint32_t slot_entries;
    uint16_t slot_index;
    uint8_t cpu_read;
    uint8_t shifted;
    uint8_t has_content;
    uint8_t has_slot;
    uint8_t pad[2];
} vicious_gpu_mips_range;

/* A loaded texture at its place: the title's texture object (its address),
 * its bytes in title memory and their size, and its console description as
 * it stands when the title creates the texture's resource. 80 bytes. */
typedef struct vicious_gpu_mips_loaded {
    size_t texture;
    size_t memory;
    uint64_t size;
    uint32_t desc[14];
} vicious_gpu_mips_loaded;

/* A plain image of a texture's level, handed to a sink for the call: tight
 * rows (of blocks for a block-compressed format), slices in order; the
 * level's width and height in texels and its depth (a volume's) or slices;
 * the bytes of one row and the rows of a slice. 40 bytes. */
typedef struct vicious_gpu_mips_image {
    const uint8_t* bytes;
    size_t len;
    uint32_t width;
    uint32_t height;
    uint32_t depth;
    uint32_t row_bytes;
    uint32_t rows;
    uint32_t pad;
} vicious_gpu_mips_image;

typedef void (*vicious_gpu_mips_image_sink)(void* ctx, const vicious_gpu_mips_image* image);
typedef void (*vicious_gpu_mips_bytes_sink)(void* ctx, const uint8_t* bytes, size_t len);

/* ---- the front end's calls ---- */

/* The install: the image at `base`, its mip slot pointer at `slots_rva` by
 * the mip table, and (`has_hooks`) the hook table's slot pointer, starved
 * flag and pressure byte for the same image. */
void vicious_gpu_mips_order_signals(size_t base, size_t slots_rva, int32_t has_hooks, size_t hook_slots,
                                    size_t starved, size_t pressure);
/* A handle for `range` (never 0). */
uint64_t vicious_gpu_mips_hand_out(const vicious_gpu_mips_range* range);
void vicious_gpu_mips_set_levels(uint64_t handle, uint32_t first);
int32_t vicious_gpu_mips_wants_reads(uint64_t handle);
void vicious_gpu_mips_not_read(uint64_t len);
/* Never null. */
uint8_t* vicious_gpu_mips_read_into(uint64_t handle, uint64_t offset, uint64_t len);
void vicious_gpu_mips_issued(uint64_t handle);
int32_t vicious_gpu_mips_reads_pending(uint64_t handle);
void vicious_gpu_mips_release(uint64_t handle);
/* The title's view write for a texture whose memory field is a handle
 * (`resource` 14 words, `desc` 16, either may be null), at `slot` (0 none). */
void vicious_gpu_mips_view(const uint32_t* resource, const uint32_t* desc, uint64_t slot);
/* 1: the image was handed to `sink`; 0: none. */
int32_t vicious_gpu_mips_cpu_image(uint64_t handle, vicious_gpu_mips_image_sink sink, void* ctx);
uint64_t vicious_gpu_mips_hand_out_loaded(const vicious_gpu_mips_loaded* loaded);
int32_t vicious_gpu_mips_is_loaded(uint64_t handle);
void vicious_gpu_mips_field_names(uint64_t handle, int32_t names);
int32_t vicious_gpu_mips_level_image(uint64_t handle, uint32_t level, vicious_gpu_mips_image_sink sink, void* ctx);
/* 1: the bytes were handed to `sink`; 0: none. */
int32_t vicious_gpu_mips_memory_start(uint64_t handle, size_t len, vicious_gpu_mips_bytes_sink sink, void* ctx);

/* ---- the other modules' calls ---- */

/* Bytes of loaded textures' pages given up since the start (the RAM
 * figures, the pager's line); the pages given up (discarded, reset,
 * refused bytes). */
uint64_t vicious_gpu_mips_given_up_bytes(void);
void vicious_gpu_mips_given_up(uint64_t discarded, uint64_t reset, uint64_t refused);
/* The kept textures' bytes; with `now_only`, 0 when the handles' lock is
 * held (a line at exit). */
int32_t vicious_gpu_mips_kept(int32_t now_only, uint64_t* bytes);
/* At the end of a place on this thread, with its n chunks (pairs: title
 * address, bytes): the 4 KiB pages lying wholly in the loaded textures
 * handed out on this thread since its last place, each (start, end) to
 * `sink`; the arena textures noted on this thread checked against them. */
void vicious_gpu_mips_placed_pages(const size_t* chunks, size_t n, void (*sink)(void* ctx, size_t a, size_t b),
                                   void* ctx);
void vicious_gpu_mips_placed_arena_textures(const size_t* chunks, size_t n);
/* Where a storage read's destination lies, asked at its enqueue: 0 title
 * memory, 1 inside a mip handle's transient buffer (then `hold` is set:
 * give it to vicious_gpu_mips_landed once the read has run, or to
 * vicious_gpu_mips_drop if it never runs), 2 refused (a handle, or past
 * such a buffer). */
int32_t vicious_gpu_mips_destination(uintptr_t at, size_t len, void** hold);
void vicious_gpu_mips_landed(void* hold, int32_t ok);
void vicious_gpu_mips_drop(void* hold);
/* `VICIOUS_TEX_MAKE=ahead`: a job handed to the worker (vicious_gpu_texmake_ahead,
 * taken over): run (0 its texture is no handle's any more, 1 made or let go
 * by another first, 2 made here), or dropped unrun. */
int32_t vicious_gpu_mips_ahead_run(void* job);
void vicious_gpu_mips_ahead_drop(void* job);
/* The resource objects (resource_object.cpp, texevents.cpp): an object of
 * description `words` (14) in initial layout `layout` asked for at `handle`
 * (0 a mip handle or one not known: no object; 1 refused; 2 a loaded
 * handle's: its texture, a reference the caller takes over, and the state it
 * rests in); the object at a loaded handle gone, or mapped; a texture view
 * (`view`) or object of description `desc` (14) at `address` in the
 * streaming arena. */
int32_t vicious_gpu_mips_object_asked(uint64_t handle, const uint32_t* words, uint32_t layout, void** texture,
                                      uint32_t* rest);
void vicious_gpu_mips_object_gone(uint64_t handle);
void vicious_gpu_mips_object_mapped(uint64_t handle);
void vicious_gpu_mips_arena_texture(uint64_t address, int32_t view, const uint32_t* desc);
/* The descriptors (descriptor.cpp): a placed view of a mip handle
 * (`resource` 14 words, `desc` 16) written at `slot` (0 none), by the
 * device's placed view method (`via_device`). */
void vicious_gpu_mips_view_of(const uint32_t* resource, const uint32_t* desc, uint64_t slot, int32_t via_device);

#ifdef __cplusplus
}
#endif

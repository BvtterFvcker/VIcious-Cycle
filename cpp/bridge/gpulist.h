/* What the title's command lists record beside their draws
 * (cpp\gpu\commands\: barriers, query, indirect, poolheap): these modules'
 * exports, and what they ask of the host lists. */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "bridge/gpumirror.h"

#ifdef __cplusplus
#include <atomic>
extern "C" {
#endif

/* A host list as the C++ records into it, filled from a host list with no
 * lock or count: the host list (borrowed), its ID3D12GraphicsCommandList
 * and ID3D12GraphicsCommandList7 (borrowed), its occlusion queries (an
 * OnList of query.cpp) and, in diagnostics builds, its barrier marks (a
 * Marks of barriers.cpp; null otherwise). */
typedef struct vicious_gpu_host_list {
    const void* host;
    void* list;
    void* list7;
    void* queries;
    void* marks;
} vicious_gpu_host_list;

/* `queue::Written`: kind 0 Value, 1 GpuTimestamp, 2 SystemTimestamp,
 * 3 Mapped, 4 Answer, 5 Own, 6 Add, 7 CardStamp (`pad`: the host queue the
 * list is for); with its value. */
typedef struct vicious_gpu_written {
    uint32_t kind;
    uint32_t pad;
    uint64_t value;
} vicious_gpu_written;

/* A text made when it is wanted: given to `sink`. */
typedef void (*vicious_gpu_text_maker)(void* ctx, vicious_gpu_text_sink sink, void* sink_ctx);

/* ==== what these modules ask of the rest of the layer ==== */

/* ---- the host list (`host::HostList`), borrowed ---- */
void vicious_gpu_hostlist_parts(const void* list, vicious_gpu_host_list* out);
void vicious_gpu_hostlist_defer_write(const void* list, uint64_t at, const vicious_gpu_written* what, size_t bytes);
/* The card's clock where the list stands now: the place of a qword that holds
 * it once the list has run (UINT64_MAX until then), and the host queue the
 * list is for; 0 when the list has no more places. */
uint64_t vicious_gpu_hostlist_stamp(const void* list, uint32_t* queue);
uint64_t vicious_gpu_hostlist_id(const void* list);
/* Diagnostics: the three words the check of records executed as made notes
 * what it finds in (their GPU address); 0 when the list has none. */
int32_t vicious_gpu_hostlist_check_words(const void* list, uint64_t* address);
/* A place of `size` bytes in the list's indirect scratch: the buffer (a
 * reference of the caller's) and the offset; 0 when there is none. */
int32_t vicious_gpu_hostlist_indirect_slot(const void* list, uint64_t size, void** buffer, uint64_t* at);
/* The draw records of rectangles made six vertices each in this recording
 * (indirect.cpp), until the title orders records again: where the one made
 * of the record at `offset` of `src` is (a reference of the caller's), 0 if
 * none is; `bytes` of them from `from` on were made at `at` of `buffer`;
 * none holds any more. */
int32_t vicious_gpu_hostlist_six_at(const void* list, const void* src, uint64_t offset, uint32_t stride, void** buffer,
                                    uint64_t* at);
void vicious_gpu_hostlist_six_made(const void* list, const void* src, uint64_t from, uint64_t bytes, uint32_t stride,
                                   void* buffer, uint64_t at);
void vicious_gpu_hostlist_six_forget(const void* list);

/* ---- the pass recorder ---- */
/* Diagnostics: a host barrier call of site `site` (the pass recorder's
 * cause; passes.cpp). */

/* ==== these modules' exports ==== */

/* ---- query.cpp (`query`) ---- */
/* A device method (an HRESULT). */
int32_t vicious_gpu_query_create(const void* device, const void* desc, const uint8_t* iid, const void** out);
void* vicious_gpu_query_hand_over(const vicious_gpu_host_list* list);
void vicious_gpu_query_take_over(const vicious_gpu_host_list* list, void* open);
void vicious_gpu_query_handed_drop(void* open);
uint64_t vicious_gpu_query_landed(size_t at);
void vicious_gpu_query_report(double frames);

/* ---- barriers.cpp (`barriers`) ---- */
/* A barrier there and back, each D3D12_TEXTURE_BARRIER (64 bytes), of a host
 * texture (the C++ object). */
void vicious_gpu_barriers_bracket(const void* texture, uint32_t access,
                                  void (*each)(void* ctx, const void* there, const void* back), void* ctx);
void vicious_gpu_barriers_around(void* texture, const uint32_t* sub, uint32_t layout, uint32_t access, void* out);
void vicious_gpu_barriers_record_textures(void* list, const void* textures, size_t n);
void vicious_gpu_barriers_report(double frames);

/* ---- poolheap.cpp, poolheap_bytes.cpp (`poolheap`) ---- */
int32_t vicious_gpu_poolheap_checking(void);
void vicious_gpu_poolheap_list_cleared(uint64_t list);
void vicious_gpu_poolheap_submitted(uint64_t list, uint8_t queue);
void vicious_gpu_poolheap_report(void);
void vicious_gpu_poolheap_bytes_landed(uint64_t list);

/* ---- indirect.cpp (`indirect`) ---- */
/* The parts a dispatch over the host's 65,535 groups is executed in, by the
   title's output size; for a program whose count does not follow that size
   (place: vicious_gpu_indirect_place) enough for every record. */
uint32_t vicious_gpu_indirect_parts(uint32_t place);
int32_t vicious_gpu_indirect_bound_split(const vicious_gpu_host_list* list, void* src, uint64_t offset, uint32_t parts,
                                         void** dst, uint64_t* at);
/* 0: not made; 1: made here, by a compute pipeline of the layer's (the
   caller's is no longer bound); 2: made earlier, nothing recorded. */
int32_t vicious_gpu_indirect_six_rects(const vicious_gpu_host_list* list, void* src, uint64_t offset, uint32_t stride,
                                       uint32_t records, void* count, uint64_t count_offset, void** dst, uint64_t* at);
/* The place of program `hash` among those whose records may ask for more groups than the host runs in one
   dimension, below 256; 0: none of them. */
uint32_t vicious_gpu_indirect_place(const char* hash, size_t len);
/* Whether the program at that place is executed in parts now (1). */
int32_t vicious_gpu_indirect_in_parts(uint32_t place);
/* The title's renderer is made anew: for a while every record that may be too wide is bounded again. */
void vicious_gpu_indirect_reset(void);
/* A dispatch was not run: what it would have written, group counts too, may be old. `doubted`: whether that was in the
   last frames, when every record of a program that can run in parts is bounded. */
void vicious_gpu_indirect_left_out(void);
int32_t vicious_gpu_indirect_doubted(void);
/* Diagnostics: why a program's record cannot ask for more, 0 Cpu, 1 Writer, 2 Screen, 3 Unread. */
int32_t vicious_gpu_indirect_bounded(const char* hash, size_t len);
int32_t vicious_gpu_indirect_record_check(const vicious_gpu_host_list* list, void* src, uint64_t offset, uint32_t tag);
/* The module's own programs, made at the start. */
void vicious_gpu_indirect_programs(void);
#ifdef __cplusplus
/* Diagnostics, read with no call: what the check found. */
extern std::atomic<uint64_t> vicious_gpu_indirect_exempt_asked[3];
#endif

#ifdef __cplusplus
}
#endif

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
 * 3 Mapped, 4 Answer, 5 Own, 6 Add; with its value. */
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
uint64_t vicious_gpu_hostlist_id(const void* list);
/* The list's budget words (their GPU address); 0 when it has none. */
int32_t vicious_gpu_hostlist_budget(const void* list, uint64_t* address);
/* A place of `size` bytes in the list's indirect scratch: the buffer (a
 * reference of the caller's) and the offset; 0 when there is none. */
int32_t vicious_gpu_hostlist_indirect_slot(const void* list, uint64_t size, void** buffer, uint64_t* at);

/* ---- the pass recorder ---- */
/* Diagnostics: a host barrier call of site `site` (the pass recorder's
 * cause; passes.cpp). */
void vicious_gpu_passes_by(size_t site);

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
int32_t vicious_gpu_indirect_bound_split(const vicious_gpu_host_list* list, void* src, uint64_t offset, void** dst,
                                         uint64_t* at);
int32_t vicious_gpu_indirect_six_rects(const vicious_gpu_host_list* list, void* src, uint64_t offset, uint32_t stride,
                                       uint32_t records, void* count, uint64_t count_offset, void** dst, uint64_t* at);
/* -1: not exempt (split); else the bound, 0 Cpu, 1 Writer, 2 Screen, 3 Unread. */
int32_t vicious_gpu_indirect_bounded(const char* hash, size_t len);
int32_t vicious_gpu_indirect_record_check(const vicious_gpu_host_list* list, void* src, uint64_t offset, uint32_t tag);
void vicious_gpu_indirect_guard_line(double frames);
#ifdef __cplusplus
/* Read with no call: the guard's records found, and the check's words. */
extern std::atomic<uint64_t> vicious_gpu_indirect_guard_seen[2];
extern std::atomic<uint64_t> vicious_gpu_indirect_exempt_asked[3];
#endif

#ifdef __cplusplus
}
#endif

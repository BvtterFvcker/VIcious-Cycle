/* The resource layer's view modules (cpp/gpu/resource/, roadmap 6.6: bufobj
 * with its seen, rings and check parts, viewhold, nullviews, byteviews,
 * titleviews, halves): their exports, and what they ask of the rest of the
 * layer. Some of their names (`vicious_gpu_bufobj_*`, `vicious_gpu_seen_*`,
 * `vicious_gpu_object_state`, `vicious_gpu_rings_in_title`,
 * `vicious_gpu_viewhold_*`, `vicious_gpu_titleviews_*`) are declared in
 * gpumirror.h, which this header includes. */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "bridge/gpumirror.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- shared shapes ---- */

/* descriptor.cpp `View`, as the view modules read it, borrowed for the call:
 * kind 0 another view, 1 Shader, 2 Unordered, 3 Placed. Shader and
 * Unordered: `desc` its 10 words or null (no description). Placed:
 * `unordered` its first field, `resource` its 14 words, `desc` its 16. */
typedef struct vicious_gpu_view_words {
    uint32_t kind;
    int32_t unordered;
    const uint32_t* resource;
    const uint32_t* desc;
} vicious_gpu_view_words;

#define VICIOUS_GPU_VIEW_OTHER 0u
#define VICIOUS_GPU_VIEW_SHADER 1u
#define VICIOUS_GPU_VIEW_UNORDERED 2u
#define VICIOUS_GPU_VIEW_PLACED 3u

/* wcheap.cpp `RingWatch` (has_tls 0: tls_index is none). */
typedef struct vicious_gpu_ring_watch {
    int32_t has_tls;
    uint32_t tls_index;
    size_t flags_at;
    uint8_t flags_mask;
    size_t live_counter;
    size_t snapshot_counter;
} vicious_gpu_ring_watch;

/* viewhold.cpp `ViewMade`. */
typedef struct vicious_gpu_view_made {
    uint8_t kind;
    uint8_t source;
    int32_t format;
    uint64_t width;
    uint32_t height;
    uint16_t depth;
    int32_t dimension;
} vicious_gpu_view_made;

/* A hold of the view lock (viewhold `Held`): its start (ns past the
 * module's base plus one; 0 not timed), site, lock and the ns its take
 * waited. */
typedef struct vicious_gpu_viewhold_guard {
    uint64_t start;
    uint32_t site;
    uint32_t lock;
    uint64_t waited;
} vicious_gpu_viewhold_guard;

/* One fetch's timer (viewhold `FetchT`): its start
 * (as above; 0 not timed) and the outer state it put aside. */
typedef struct vicious_gpu_viewhold_fetch {
    uint64_t start;
    int32_t outer_on;
    int32_t outer_created;
    uint64_t outer[8];
} vicious_gpu_viewhold_fetch;

/* ---- bufobj (objects: the C++ BufObject, one count each where given) ---- */

void vicious_gpu_bufobj_destination(size_t at, size_t len);
/* (diagnostics) */
void vicious_gpu_bufobj_used_open(const void* object);
void vicious_gpu_bufobj_rings_watch(const vicious_gpu_ring_watch* watch);
/* member -1: not one of `members`. */
void vicious_gpu_bufobj_rings_opened(size_t name, size_t ring, int32_t member, const size_t* members, uint8_t count,
                                     uint64_t counter);

void vicious_gpu_nullviews_line(double frames);

/* ---- byteviews ---- */

/* device: ID3D12Device*, buffer: ID3D12Resource*, desc: a
 * D3D12_SHADER_RESOURCE_VIEW_DESC of dimension BUFFER, at: the slot. */
void vicious_gpu_byteviews_srv(void* device, void* buffer, const void* desc, uint64_t element, size_t at);

/* ---- titleviews ---- */

void vicious_gpu_titleviews_view(size_t at, size_t len, size_t section, uint64_t offset);

void vicious_gpu_halves_report(double frames);

#ifdef __cplusplus
}
#endif

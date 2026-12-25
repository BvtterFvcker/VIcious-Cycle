/* The console's data formats (cpp/formats), called by our C++: the GPU's
   texture layouts and tiled copies, and the BCPack texture unpacker.
   Plain C: nothing thrown crosses it. */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- texture layouts (texture.cpp) ---------------------------------------------- */

enum {
    VICIOUS_TEX_OK = 0,
    VICIOUS_TEX_INVALID = 1,
    VICIOUS_TEX_UNSUPPORTED = 2,
    VICIOUS_TEX_TOO_SMALL = 3,
};

enum { VICIOUS_TEX_1D = 0, VICIOUS_TEX_2D = 1, VICIOUS_TEX_3D = 2 };
enum { VICIOUS_TEX_MAX_MIPS = 16 };
/* Pattern entries per axis at most: x, y, z. */
enum { VICIOUS_TEX_PATTERN_X = 256, VICIOUS_TEX_PATTERN_Y = 256, VICIOUS_TEX_PATTERN_Z = 64 };

typedef struct {
    uint32_t dimension; /* VICIOUS_TEX_1D/2D/3D */
    uint32_t width, height, depth, mips, element_bytes, block, samples, swizzle;
} vicious_tex_desc_t;

typedef struct {
    uint32_t width, height, depth, pitch, rows, depth_pitch;
    uint64_t offset;
    uint32_t tail; /* in the mip tail: the three below are set */
    uint32_t tail_offset, tail_x, tail_y;
} vicious_tex_mip_t;

typedef struct {
    vicious_tex_desc_t desc;
    uint32_t block[3];
    uint32_t thick;
    uint32_t slices;
    uint32_t first_tail_mip;
    uint64_t slice_size, size, alignment;
    uint32_t mip_count;
    vicious_tex_mip_t mips[VICIOUS_TEX_MAX_MIPS];
} vicious_tex_layout_t;

/* The per-axis byte offsets inside a block (empty: linear or not addressable). */
typedef struct {
    uint32_t x[VICIOUS_TEX_PATTERN_X], y[VICIOUS_TEX_PATTERN_Y], z[VICIOUS_TEX_PATTERN_Z];
    uint32_t len[3];
} vicious_tex_pattern_t;

/* A layout as its owner holds it now (the owner may have moved mips). */
typedef struct {
    const vicious_tex_layout_t* layout;
    const uint32_t* pattern[3];
    size_t pattern_len[3];
} vicious_tex_view_t;

int vicious_tex_layout_new(const vicious_tex_desc_t* desc, vicious_tex_layout_t* out, vicious_tex_pattern_t* pattern);
int vicious_tex_offset(const vicious_tex_view_t* v, uint32_t mip, uint32_t x, uint32_t y, uint32_t z, uint64_t* out);
uint64_t vicious_tex_bytes_from(const vicious_tex_view_t* v, uint32_t first);
/* detile != 0: src tiled, dst linear; else src linear, dst tiled. */
int vicious_tex_walk(const vicious_tex_view_t* v, const uint8_t* src, size_t src_len, uint8_t* dst, size_t dst_len,
                     uint32_t mip, uint32_t slice, size_t row_pitch, size_t depth_pitch, int detile);

/* Element bytes, texels per element side, stencil plane; 0 when unknown. */
int vicious_tex_format(uint32_t dxgi, uint32_t* bytes, uint32_t* block, uint32_t* stencil);

typedef struct {
    uint32_t dimension, width, height, depth_or_array, mips, format, samples, swizzle;
} vicious_tex_texture_desc_t;

typedef struct {
    uint32_t planes;
    uint64_t offset[2];
    uint32_t stencil[2];
    vicious_tex_layout_t layout[2];
    vicious_tex_pattern_t pattern[2];
    uint64_t size, alignment;
} vicious_tex_texture_t;

int vicious_tex_texture_new(const vicious_tex_texture_desc_t* desc, vicious_tex_texture_t* out);

/* ---- BCPack (bcpack.cpp) ------------------------------------------------------------- */

typedef struct vicious_bcpack_tables vicious_bcpack_tables_t;

/* Errors: an index into these, each with its message. 0 is success. */
enum {
    VICIOUS_BCPACK_OK = 0,
    VICIOUS_BCPACK_WRONG_SIZE,       /* "table file has the wrong size" */
    VICIOUS_BCPACK_EMPTY_BUCKET,     /* "a model has an empty bucket" */
    VICIOUS_BCPACK_NOT_TILED,        /* "a model does not tile 65536" */
    VICIOUS_BCPACK_UNSUPPORTED,      /* "unsupported BC format" */
    VICIOUS_BCPACK_NOT_WHOLE,        /* "destination is not a whole number of blocks" */
    VICIOUS_BCPACK_ENDS_EARLY,       /* "the stream ends early or is corrupt" */
    VICIOUS_BCPACK_BC7_CONTROL,      /* "unused BC7 control code" */
    VICIOUS_BCPACK_BC6_MODE,         /* "BC6H mode out of range" */
    VICIOUS_BCPACK_ENDS_WRONG,       /* "a lane does not end where its run began: the stream is damaged" */
};

/* The table file (`fixed`: BC7 dictionary indices read the console's way). */
int vicious_bcpack_tables_new(const uint8_t* bytes, size_t len, int fixed, vicious_bcpack_tables_t** out);
/* The tables the decoder ships with (bcpack-tables.bin, built in by
   bcpack-tables.cmake). */
void vicious_bcpack_builtin(const uint8_t** tables, size_t* tables_len);
void vicious_bcpack_tables_free(vicious_bcpack_tables_t* t);
/* BC7 dictionary entries the two readings give differently, and of how many. */
void vicious_bcpack_bc7_differing(const vicious_bcpack_tables_t* t, size_t* differing, size_t* all);

/* `src` as BC `bc` into `dst`. With `counts` (not NULL), the BC7 blocks
   decoded, those on a dictionary entry, and those on an entry the
   readings differ in, added on success. */
int vicious_bcpack_decode(uint8_t bc, const uint8_t* src, size_t src_len, uint8_t* dst, size_t dst_len,
                          const vicious_bcpack_tables_t* t, uint64_t counts[3]);
/* Whether decoding runs its lanes on AVX2 (the default where the CPU has it,
   unless VICIOUS_BCPACK_SCALAR=1): `on` 1 or 0 sets it (1 only takes on such
   a CPU), -1 only asks. The answer: 1 for AVX2. */
int vicious_bcpack_avx2(int on);

/* ---- results of variable size ---------------------------------------------------------- */

/* Bytes made by a call below; free them with vicious_formats_free. */
typedef struct {
    uint8_t* data;
    size_t len;
} vicious_formats_blob_t;
void vicious_formats_free(vicious_formats_blob_t blob);

/* ---- Scaleform GFx movies (gfx.cpp) ------------------------------------------------------ */

enum { VICIOUS_GFX_HEADER_BYTES = 8 };

/* A movie over bytes its caller keeps alive; NULL when they are no
   uncompressed movie, the header's length is not theirs, or a tag runs past
   the end. */
typedef struct vicious_gfx_movie vicious_gfx_movie_t;

int vicious_gfx_names_movie(const uint8_t header[VICIOUS_GFX_HEADER_BYTES], size_t len);
vicious_gfx_movie_t* vicious_gfx_movie_parse(const uint8_t* bytes, size_t len);
void vicious_gfx_movie_free(vicious_gfx_movie_t* m);

/* The shape ids the movie's DefineShape3 tags define and how many tags define
   each: returns how many ids there are; fills at most `room`. */
size_t vicious_gfx_shape_counts(const vicious_gfx_movie_t* m, uint16_t* ids, size_t* counts, size_t room);

typedef struct {
    int32_t low_x, low_y, high_x, high_y;
    uint32_t has_rgba;
    uint8_t rgba[4];
} vicious_gfx_look_t;
int vicious_gfx_shape_look(const vicious_gfx_movie_t* m, uint16_t id, vicious_gfx_look_t* out);
int vicious_gfx_defines_buttons(const vicious_gfx_movie_t* m);

/* Placement kinds: place, mask, replace (with `character`), modify, remove, unread. */
enum {
    VICIOUS_GFX_PLACE = 0,
    VICIOUS_GFX_MASK,
    VICIOUS_GFX_REPLACE,
    VICIOUS_GFX_MODIFY,
    VICIOUS_GFX_REMOVE,
    VICIOUS_GFX_UNREAD,
};
typedef struct {
    uint16_t frame, depth, character;
    uint16_t kind;
} vicious_gfx_placement_t;

/* Each returns 0 for none. timeline: placements. sprites: per
   sprite a u16 id, a u32 count, then its placements. classes: per class a
   u16 id, then a u64 offset into the movie's bytes and a u64 length of the
   name. All packed little-endian, placements as vicious_gfx_placement_t. */
int vicious_gfx_timeline(const vicious_gfx_movie_t* m, vicious_formats_blob_t* out);
int vicious_gfx_sprites(const vicious_gfx_movie_t* m, vicious_formats_blob_t* out);
int vicious_gfx_classes(const vicious_gfx_movie_t* m, vicious_formats_blob_t* out);

typedef struct {
    uint16_t id;
    const uint8_t* bytes;
    size_t len;
} vicious_gfx_body_t;
/* A copy of the movie with each body in place of the shape it names. */
int vicious_gfx_replace_shapes(const vicious_gfx_movie_t* m, const vicious_gfx_body_t* bodies, size_t count,
                               vicious_formats_blob_t* out);

typedef struct {
    uint32_t curve; /* 0: a line to (x, y); 1: a curve over (cx, cy) to (x, y) */
    int32_t cx, cy, x, y;
} vicious_gfx_edge_t;
typedef struct {
    int32_t x, y;
    const vicious_gfx_edge_t* edges;
    size_t count;
} vicious_gfx_contour_t;
/* A DefineShape3 body (the id first) filling the contours with one colour. */
int vicious_gfx_shape(uint16_t id, const uint8_t rgba[4], const vicious_gfx_contour_t* contours, size_t count,
                      vicious_formats_blob_t* out);

/* ---- XMA2 audio (xma.cpp) ------------------------------------------------------------------ */

enum { VICIOUS_XMA_PACKET_BYTES = 2048, VICIOUS_XMA_FRAME_SAMPLES = 512, VICIOUS_XMA_SUBFRAME_SAMPLES = 128 };

/* Errors: an index into these, each with its message. 0 is success. */
enum {
    VICIOUS_XMA_OK = 0,
    VICIOUS_XMA_FRAME_OVERREAD,      /* "frame overread" */
    VICIOUS_XMA_CHANNEL_TOO_LONG,    /* "channel longer than a frame" */
    VICIOUS_XMA_TILE_HEADER,         /* "tile header" */
    VICIOUS_XMA_TRANSFORM_BIT,       /* "channel transform bit" */
    VICIOUS_XMA_TRANSFORM_TYPE,      /* "channel transform type" */
    VICIOUS_XMA_VECTOR_COEFFICIENTS, /* "vector coefficients" */
    VICIOUS_XMA_RUN_LEVEL,           /* "run level coefficients" */
    VICIOUS_XMA_SCALE_FACTOR_RUN,    /* "scale factor run" */
    VICIOUS_XMA_NO_CHANNEL,          /* "no channel in subframe" */
    VICIOUS_XMA_RESERVED_BIT,        /* "reserved bit" */
    VICIOUS_XMA_VECTOR_COUNT,        /* "vector coefficient count" */
    VICIOUS_XMA_SUBFRAME_OVERREAD,   /* "subframe overread" */
};

typedef struct {
    uint32_t frames, first_frame_bit, skip;
} vicious_xma_packet_t;
/* Packet `index`'s header; 0 when the data has no such packet. */
int vicious_xma_packet(const uint8_t* data, size_t len, size_t index, vicious_xma_packet_t* out);
/* The bit the stream's first frame starts at: in its first packet, or past
   packets in which none begins. 0 where there is none. */
int vicious_xma_first_frame(const uint8_t* data, size_t len, size_t* out);

typedef struct {
    size_t bits, start, next;
    uint32_t has_next;
} vicious_xma_frame_t;
/* The frame starting at bit `start` of a buffer of whole packets of one
   stream; its bits, MSB first, in `bytes`. 0 when there is none. */
int vicious_xma_read_frame(const uint8_t* data, size_t len, size_t start, vicious_xma_frame_t* out,
                           vicious_formats_blob_t* bytes);

typedef struct vicious_xma_decoder vicious_xma_decoder_t;
vicious_xma_decoder_t* vicious_xma_decoder_new(size_t channels, uint32_t sample_rate);
void vicious_xma_decoder_free(vicious_xma_decoder_t* d);
size_t vicious_xma_decoder_channels(const vicious_xma_decoder_t* d);
void vicious_xma_decoder_reset(vicious_xma_decoder_t* d);
/* One frame: writes FRAME_SAMPLES samples per channel, interleaved, to `out`
   (written on failure too: the frame's share as silence). */
int vicious_xma_decode(vicious_xma_decoder_t* d, const uint8_t* data, size_t len, size_t bits, int16_t* out);
/* The overlap left after the last frame: FRAME_SAMPLES / 2 per channel. */
void vicious_xma_flush(vicious_xma_decoder_t* d, int16_t* out);
/* The same samples, the decoder left as it is: the next frame still joins on. */
void vicious_xma_tail(const vicious_xma_decoder_t* d, int16_t* out);

#ifdef __cplusplus
}
#endif


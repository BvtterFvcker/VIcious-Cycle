/* The shader translator (cpp\shader\) as our C++ calls it. Plain
 * C; nothing unwinds across it: every C++ failure comes back as a status and
 * a text.
 *
 * Bytes the translator hands out are its own: give each back with
 * vicious_translator_free. A translation (HostShader) crosses in the shader
 * cache's entry encoding ("VSH1": little-endian words and length-prefixed
 * lists), which both sides read and write. */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ViciousBytes {
    uint8_t* data;
    size_t len;
} ViciousBytes;

void vicious_translator_free(ViciousBytes bytes);

/* ---- translations: 1 with `out` the encoded HostShader (rect_list_gs: the
 * DXIL container), 0 with `out` the error text ---- */
int32_t vicious_translator_whole(const uint8_t* container, size_t len, ViciousBytes* out);
int32_t vicious_translator_quad_mask_ps(const uint8_t* first, size_t len, ViciousBytes* out);
int32_t vicious_translator_rect_list_gs(const uint8_t* vs, size_t vs_len, const uint8_t* ps, size_t ps_len,
                                        int32_t has_ps, ViciousBytes* out);

/* 1 with `text` the error when the last translation on this thread fell back
 * to killed lanes leaving at the kill (taken once). */
int32_t vicious_translator_live_quads_fell_back(ViciousBytes* text);
size_t vicious_translator_live_quad_kills(const uint8_t* container, size_t len);
void vicious_translator_lane_reads(const uint8_t* container, size_t len, size_t out[3]);

/* ---- what the layer reads of a container's console programs ---- */
typedef struct ViciousProgramFacts {
    int32_t stores;            /* can store to buffer memory (or code not all known) */
    int32_t stores_by_address; /* can store through a raw address */
    int32_t stores_images;     /* can store to a texture through unordered access */
    int32_t has_threads;       /* a compute program: its thread-group size */
    uint32_t threads[3];
} ViciousProgramFacts;
/* 1 with the facts and `used` the console resources the translated program
 * reads (8 words each: kind, root, table offset, lower bound, stride, dwords,
 * user data, slot; kind 0 Srv 1 Sampler 2 Cbv 3 Uav 4+n Other(n), root as the
 * cache encodes it); 0 with `used` the error text. No DXIL part: no
 * programs, every store fact set. */
int32_t vicious_translator_facts(const uint8_t* container, size_t len, ViciousProgramFacts* facts, ViciousBytes* used);
/* Whether the console depth-tests the container's pixel program before it runs. */
int32_t vicious_translator_depth_first(const uint8_t* container, size_t len);
/* Whether a program of the container has a spilled user-data table. */
int32_t vicious_translator_spilled(const uint8_t* container, size_t len);

/* ---- settings ---- */
void vicious_translator_set_view_heap_limit(uint32_t null_slot);
uint32_t vicious_translator_view_heap_limit(void);
void vicious_translator_set_view_title_limit(uint32_t null_slot);
uint32_t vicious_translator_view_title_limit(void);
uint32_t vicious_translator_heap_view_slot(void);
void vicious_translator_set_host_max_wave(uint32_t lanes);
void vicious_translator_set_host_min_wave(uint32_t lanes);
/* The host device (an ID3D12Device): its vendor, for nv_user_zero and amd_forms. */
void vicious_translator_set_host_device(void* device);
/* Its vendor (0x10DE NVIDIA, 0x1002 AMD), 0 before the device is known. */
uint32_t vicious_translator_host_vendor(void);
int32_t vicious_translator_amd_forms(void);
int32_t vicious_translator_nv_user_zero(void);

/* ---- the ray-query sites' table ---- */
int32_t vicious_translator_sites_listed(uint64_t hash);

/* ---- our own shaders in place of translations (shader/replace) ---- */
int32_t vicious_replace_open(ViciousBytes* error);
int32_t vicious_replace_rects_six(const char* hash, size_t hash_len);
void vicious_replace_report(void);

#ifdef __cplusplus
}
#endif

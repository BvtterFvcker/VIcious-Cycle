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
int32_t vicious_translator_translate(const uint8_t* container, size_t len, int32_t quad_masked, ViciousBytes* out);
int32_t vicious_translator_quad_mask_ps(const uint8_t* first, size_t len, ViciousBytes* out);
int32_t vicious_translator_rect_list_gs(const uint8_t* vs, size_t vs_len, const uint8_t* ps, size_t ps_len,
                                        int32_t has_ps, ViciousBytes* out);

int32_t vicious_translator_differs_by_diagnostics(const uint8_t* container, size_t len);
void vicious_translator_rules_for(const uint8_t* container, size_t len, uint8_t out[32]);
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
uint32_t vicious_translator_loop_limit(void);
uint32_t vicious_translator_default_loop_limit(void);
void vicious_translator_set_view_heap_limit(uint32_t null_slot);
uint32_t vicious_translator_view_heap_limit(void);
void vicious_translator_set_view_title_limit(uint32_t null_slot);
uint32_t vicious_translator_view_title_limit(void);
uint32_t vicious_translator_heap_view_slot(void);
uint32_t vicious_translator_loop_report_slot(void);
uint32_t vicious_translator_mesh_report_slot(void);
void vicious_translator_set_host_max_wave(uint32_t lanes);
int32_t vicious_translator_host_uses_wave32(void);
/* The host device (an ID3D12Device): its vendor, for nv_user_zero. */
void vicious_translator_set_host_device(void* device);
int32_t vicious_translator_nv_user_zero(void);
uint32_t vicious_translator_shader_opt(void);
int32_t vicious_translator_f16_native_live(void);
int32_t vicious_translator_no_vignette(void);
int32_t vicious_translator_loop_report(void);
/* A switch with modes (0 VICIOUS_INTERP_HIGH_HALF, 1 VICIOUS_F16_NATIVE, 2
 * VICIOUS_MESH_EXACT): its mode (0 off, then the switch's own order), and
 * `unknown` the value that named none (empty when none did). */
uint32_t vicious_translator_setting(uint32_t which, ViciousBytes* unknown);
/* The mesh-exact mode in force. */
uint32_t vicious_translator_mesh_exact(void);
/* A tally's line (0 interp high half, 1 f16 narrowing, 2 no vignette, 3 mesh
 * exact): 1 with `line`, 0 when the switch is off. */
int32_t vicious_translator_summary(uint32_t which, ViciousBytes* line);
int32_t vicious_translator_loop_report_read(const uint32_t d[4], uint64_t* hash, uint32_t* offset);
/* What identifies this translator: its sources, at build time. */
void vicious_translator_sources_key(uint8_t out[32]);
size_t vicious_translator_switch_count(void);
const char* vicious_translator_switch_name(size_t i);
/* The constants the parts mirror, in the order they list them. */
size_t vicious_translator_constants(uint64_t* out, size_t n);

/* ---- the ray-query sites' table ---- */
int32_t vicious_translator_sites_listed(uint64_t hash);
int32_t vicious_translator_sites_program(uint64_t hash, size_t* k);
int32_t vicious_translator_sites_program_hash(size_t k, uint64_t* hash);
size_t vicious_translator_sites_count(void);
int32_t vicious_translator_sites_counter(size_t n, uint64_t* hash, size_t* place, size_t* count, size_t* entry);
int32_t vicious_translator_sites_has_body(size_t n);
int32_t vicious_translator_sites_view_slot(uint32_t n, uint32_t* slot);

/* ---- our own shaders in place of translations (shader/replace) ---- */
int32_t vicious_replace_open(ViciousBytes* error);
void vicious_replace_fingerprint(uint8_t out[32]);
/* 1 when replaced: `host` in, `out` the replaced HostShader, `path` the file. */
int32_t vicious_replace_apply(const char* hash, size_t hash_len, const char* stage, size_t stage_len,
                              const uint8_t* host, size_t host_len, ViciousBytes* out, ViciousBytes* path);
void vicious_replace_untranslated(const char* hash, size_t hash_len, const char* stage, size_t stage_len);
/* 1 with `out` the interface made from the console layout of the container's
 * translated program and its replacement's .interface file. */
int32_t vicious_replace_without_translation(const uint8_t* container, size_t len, const char* hash, size_t hash_len,
                                            const char* stage, size_t stage_len, ViciousBytes* out);
int32_t vicious_replace_heap_structures(const char* hash, size_t hash_len);
int32_t vicious_replace_rects_six(const char* hash, size_t hash_len);
void vicious_replace_counts(uint64_t out[3]);
void vicious_replace_report(void);

#ifdef __cplusplus
}
#endif

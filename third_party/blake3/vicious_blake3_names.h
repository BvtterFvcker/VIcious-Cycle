/* BLAKE3's C code under names of our own.

   The Rust `blake3` crate links its own copy of the SIMD routines with the
   upstream names (blake3_compress_in_place_sse41, blake3_hash_many_avx2 ...)
   until the last Rust user goes. This build of the same C code gives every
   global name a `vicious_` prefix, so the two copies never meet at the link.

   Forced into every file of the library (/FI); C++ callers include it before
   blake3.h, so their calls take the same names. The types (blake3_hasher,
   blake3_chunk_state) keep theirs: they are not link symbols. */
#ifndef VICIOUS_BLAKE3_NAMES_H
#define VICIOUS_BLAKE3_NAMES_H

/* The public interface (blake3.h). */
#define blake3_version vicious_blake3_version
#define blake3_hasher_init vicious_blake3_hasher_init
#define blake3_hasher_init_keyed vicious_blake3_hasher_init_keyed
#define blake3_hasher_init_derive_key vicious_blake3_hasher_init_derive_key
#define blake3_hasher_init_derive_key_raw vicious_blake3_hasher_init_derive_key_raw
#define blake3_hasher_update vicious_blake3_hasher_update
#define blake3_hasher_update_tbb vicious_blake3_hasher_update_tbb
#define blake3_hasher_update_base vicious_blake3_hasher_update_base
#define blake3_hasher_finalize vicious_blake3_hasher_finalize
#define blake3_hasher_finalize_seek vicious_blake3_hasher_finalize_seek
#define blake3_hasher_reset vicious_blake3_hasher_reset

/* The dispatch (blake3_dispatch.c, blake3_impl.h). */
#define blake3_compress_in_place vicious_blake3_compress_in_place
#define blake3_compress_xof vicious_blake3_compress_xof
#define blake3_xof_many vicious_blake3_xof_many
#define blake3_hash_many vicious_blake3_hash_many
#define blake3_simd_degree vicious_blake3_simd_degree
#define blake3_compress_subtree_wide vicious_blake3_compress_subtree_wide
#define blake3_compress_subtree_wide_join_tbb vicious_blake3_compress_subtree_wide_join_tbb
#define g_cpu_features vicious_blake3_g_cpu_features
#define get_cpu_features vicious_blake3_get_cpu_features

/* Portable. */
#define blake3_compress_in_place_portable vicious_blake3_compress_in_place_portable
#define blake3_compress_xof_portable vicious_blake3_compress_xof_portable
#define blake3_hash_many_portable vicious_blake3_hash_many_portable

/* SSE2. */
#define blake3_compress_in_place_sse2 vicious_blake3_compress_in_place_sse2
#define blake3_compress_xof_sse2 vicious_blake3_compress_xof_sse2
#define blake3_hash4_sse2 vicious_blake3_hash4_sse2
#define blake3_hash_many_sse2 vicious_blake3_hash_many_sse2

/* SSE4.1. */
#define blake3_compress_in_place_sse41 vicious_blake3_compress_in_place_sse41
#define blake3_compress_xof_sse41 vicious_blake3_compress_xof_sse41
#define blake3_hash4_sse41 vicious_blake3_hash4_sse41
#define blake3_hash_many_sse41 vicious_blake3_hash_many_sse41

/* AVX2. */
#define blake3_hash8_avx2 vicious_blake3_hash8_avx2
#define blake3_hash_many_avx2 vicious_blake3_hash_many_avx2

/* AVX-512. */
#define blake3_compress_in_place_avx512 vicious_blake3_compress_in_place_avx512
#define blake3_compress_xof_avx512 vicious_blake3_compress_xof_avx512
#define blake3_hash4_avx512 vicious_blake3_hash4_avx512
#define blake3_hash8_avx512 vicious_blake3_hash8_avx512
#define blake3_hash16_avx512 vicious_blake3_hash16_avx512
#define blake3_hash_many_avx512 vicious_blake3_hash_many_avx512
#define blake3_xof4_avx512 vicious_blake3_xof4_avx512
#define blake3_xof8_avx512 vicious_blake3_xof8_avx512
#define blake3_xof16_avx512 vicious_blake3_xof16_avx512
#define blake3_xof_many_avx512 vicious_blake3_xof_many_avx512

/* NEON (not built on x64; named so the header stays whole). */
#define blake3_hash4_neon vicious_blake3_hash4_neon
#define blake3_hash_many_neon vicious_blake3_hash_many_neon

#endif /* VICIOUS_BLAKE3_NAMES_H */

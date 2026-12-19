/* The cache of converted results (cpp/pipeline), called by our C++.
   Plain C: nothing thrown crosses it. */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The 32-byte name of a converted result: the converter's id, a zero byte,
   its version (little-endian) and the input, hashed. */
void vicious_pipeline_cache_key(const uint8_t* id, size_t id_len, uint32_t version, const uint8_t* input,
                                size_t input_len, uint8_t out[32]);

/* `key` as 64 lowercase hex digits (no terminator). */
void vicious_pipeline_hex(const uint8_t key[32], char out[64]);

/* Writes `data` at `path` (UTF-16, `path_len` units, no terminator): its
   folder made, the bytes written under a temporary name beside it and
   renamed over `path` when whole. 0, or the Windows error code. */
uint32_t vicious_pipeline_publish(const uint16_t* path, size_t path_len, const uint8_t* data, size_t len);

#ifdef __cplusplus
}
#endif

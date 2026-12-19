/* The core's C ABI (cpp\core\): the log, the user's folders and the guard
 * that keeps game data out of the source tree, the pad's keyboard keys. */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* `tap` is shown every line handed to the log, before the filter, under its
 * module path (the tests read lines by it); null for none. */
typedef void (*vicious_core_log_tap_t)(int32_t level, const char* target, size_t target_len, const char* text,
                                       size_t len);
void vicious_core_log_tap(vicious_core_log_tap_t tap);

/* ---- the user's folders (cpp\core\paths.cpp) ---- */

/* A folder, as UTF-8, into `out` (`room` bytes): 0 the title's dump
 * (VICIOUS_GAME_DIR), 1 the cache (VICIOUS_CACHE_DIR, else
 * %LOCALAPPDATA%\VIcious\cache), 2 the data (VICIOUS_DATA_DIR, else saves
 * in the source tree, else %LOCALAPPDATA%\VIcious\data). Returns the
 * length (more than `room`: nothing written, call again with that much);
 * 0 where there is none (the dump not set, or no user folder:
 * vicious_core_dir_error says why). */
size_t vicious_core_dir(int32_t which, char* out, size_t room);
/* Why vicious_core_dir gave 0 for the cache or the data, into `out`;
 * returns its length. */
size_t vicious_core_dir_error(char* out, size_t room);
/* Whether `path` may hold game-derived data: 1 yes; 0 it is inside the
 * source tree (outside saves, logs and cache); -1 it cannot be resolved.
 * Not 1: why, into `why` (`room` bytes), its length in `why_len`. */
int32_t vicious_core_outside_repo(const char* path, size_t len, char* why, size_t room, size_t* why_len);
/* `<root>\<sub>`, made (with the folders above it) after the guard has
 * allowed it: 1 and its path in `out` (its length in `out_len`); 0 refused
 * or not made, why in `out`. */
int32_t vicious_core_subdir(const char* root, size_t root_len, const char* sub, size_t sub_len, char* out, size_t room,
                            size_t* out_len);

/* ---- the pad's keys (cpp\core\pad.h) ---- */

#ifdef __cplusplus
}
#endif

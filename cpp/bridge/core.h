/* The core's C ABI (cpp\core\): the log, the user's folders and the guard
 * that keeps game data out of the source tree. */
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

#ifdef __cplusplus
}
#endif

/* The Tracy profiler client (cpp\tracy\tracy.cpp over Tracy's own client in
   third_party\tracy). Built only in the profiling build (the `tracy`
   preset): elsewhere nothing calls these.

   On demand: nothing is gathered until a profiler connects. Listening on
   127.0.0.1 only (port 8086, TRACY_PORT to change it). No call stacks,
   sampling, system tracing or crash handler. */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* A zone's name, function, file and line, alive as long as the program
   (the layout of Tracy's ___tracy_source_location_data). */
typedef struct {
    const char* name;
    const char* function;
    const char* file;
    uint32_t line;
    uint32_t color;
} vicious_tracy_location_t;

/* An open zone (the layout of Tracy's on-demand zone context). */
typedef struct {
    uint32_t id;
    int32_t active;
    uint64_t connection;
} vicious_tracy_zone_t;

int vicious_tracy_connected(void);

vicious_tracy_zone_t vicious_tracy_zone_begin(const vicious_tracy_location_t* location);
/* A zone whose name (not NUL-terminated) is made at run time. */
vicious_tracy_zone_t vicious_tracy_zone_begin_named(const char* name, size_t len);
void vicious_tracy_zone_end(vicious_tracy_zone_t zone);
void vicious_tracy_zone_text(vicious_tracy_zone_t zone, const char* text, size_t len);

/* The end of a frame: the main one with `name` NULL, else a frame set
   named by a NUL-terminated string alive as long as the program. */
void vicious_tracy_frame_mark(const char* name);
/* `name`: NUL-terminated, alive as long as the program. */
void vicious_tracy_plot(const char* name, double value);

/* Names this thread (the profiler and the thread's description). */
void vicious_tracy_thread_name(const char* name, size_t len);
/* Whether this thread has a description already. */
int vicious_tracy_thread_described(void);

/* A row of zones timed by a graphics queue's clock. 0 when the profiler's
   rows are used up (255). */
int vicious_tracy_card_row_new(const char* name, size_t len, int64_t now, float tick_ns, uint8_t* row);
void vicious_tracy_card_sync(uint8_t row, int64_t now);
/* One end of a zone: `id` names it, `at` is the card's clock. */
void vicious_tracy_card_begin(uint8_t row, uint16_t id, const char* name, size_t len, int64_t at);
void vicious_tracy_card_end(uint8_t row, uint16_t id, int64_t at);

#ifdef __cplusplus
}
#endif

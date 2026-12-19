// The title's statements that a range of its graphics heap is written, heard
// for the heap as a card buffer (heapevents.cpp), and the view finish guard
// (viewguard.cpp).
#pragma once

#include <cstddef>
#include <string_view>

namespace vicious::app::heap_events {

// Detours the statements in the image at `base`, if it is a build we have
// them for, and tells the feed when all are in. Call before the title runs.
void heap_events(std::string_view blake3_hex, size_t base);

}  // namespace vicious::app::heap_events

namespace vicious::app::view_guard {

// Places the guard if VICIOUS_VIEW_FINISH_GUARD is `report` or `1`; nothing
// otherwise. Only for the known build. `base` is the mapped title image and
// no title code runs yet.
void install(std::string_view blake3_hex, size_t base);

// At every flip (the update thread): counts the frame and every 5 s writes
// the line. Nothing when the guard is off.
void flipped();

}  // namespace vicious::app::view_guard

namespace vicious::app::table_hooks {

// The descriptor tables' hooks (tablehooks.cpp), in the image at `base`, if
// it is a build we have them for. Call before the title runs.
void global_tables(std::string_view blake3_hex, size_t base);
void descriptor_tables(std::string_view blake3_hex, size_t base);

}  // namespace vicious::app::table_hooks

extern "C" {
// For the run (cpp\app\run.cpp).
void vicious_app_heap_events(const char* blake3_hex, size_t hex_len, size_t base);
// Both table hooks: the global tables' binds, then the fills.
void vicious_app_table_hooks(const char* blake3_hex, size_t hex_len, size_t base);
}

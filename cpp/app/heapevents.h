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

// Places the guard (viewguard.cpp), only for the known build. `base` is the
// mapped title image and no title code runs yet.
void install(std::string_view blake3_hex, size_t base);

}  // namespace vicious::app::view_guard

namespace vicious::app::table_hooks {

// The descriptor tables' hooks (tablehooks.cpp), in the image at `base`, if
// it is a build we have them for. Call before the title runs.
void install(std::string_view blake3_hex, size_t base);

}  // namespace vicious::app::table_hooks

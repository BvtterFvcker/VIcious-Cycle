// Diagnostics: draws and views that are away for one frame (flicker.cpp).
#pragma once

#ifdef VICIOUS_DIAGNOSTICS
#include <cstdint>
#include <string>
#include <string_view>

namespace vicious::gpu::diag {

// The command this thread is binding has an empty view at `slot`, table offset
// `offset`, of `program`.
void flicker_empty(std::string_view program, uint8_t slot, uint32_t offset);
// That command is bound: a draw or dispatch in list `list` (HostList::id) with
// `pipeline`, whose name is `name`.
void flicker_draw(uint64_t list, const void* pipeline, const std::string& name);
// `list` is submitted, in the title's order.
void flicker_submitted(uint64_t list);
// A frame of the title's is presented.
void flicker_frame();

}  // namespace vicious::gpu::diag
#endif

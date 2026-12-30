// Diagnostics: indirect draws and dispatches that did not run (indirectdrops.cpp).
#pragma once

#ifdef VICIOUS_DIAGNOSTICS
#include <cstdint>
#include <string>
#include <string_view>

namespace vicious::gpu::diag {

// One of `kind` (0 draw, 1 indexed draw, 2 dispatch, 10 mesh dispatch) by `program` did not run, for `reason`.
void indirect_left_out(uint32_t kind, std::string program, std::string_view reason);

}  // namespace vicious::gpu::diag
#endif

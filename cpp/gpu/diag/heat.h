// Diagnostics: the PC's heat, clocks and power in the log (heat.cpp).
#pragma once

#ifdef VICIOUS_DIAGNOSTICS
namespace vicious::gpu::diag {

// Starts the reading, once; later calls do nothing.
void heat_watch();

}  // namespace vicious::gpu::diag
#endif

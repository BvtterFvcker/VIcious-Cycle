#pragma once

#include <cstdint>

namespace vicious::app::recordpool {

// Raises the title's draw record pool and catches its end (VICIOUS_RECORD_POOL:
// how many records, 40,000 unless set; 0 leaves the title's). Before the title runs.
void install(uintptr_t base);

}  // namespace vicious::app::recordpool

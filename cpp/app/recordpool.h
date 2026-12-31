#pragma once

#include <cstddef>
#include <cstdint>

namespace vicious::app::recordpool {

constexpr size_t RECORD = 48, MOST = 40'000;
// Valley where pond lies, last of what stands in it: footpath and bigness, in cave wall's data.
constexpr uintptr_t REGION = 0x77A'EB08, REGION_BYTES = 0x77A'EB18;

// Raises the title's draw record pool and catches its end (VICIOUS_RECORD_POOL:
// how many records, 40,000 unless set; 0 leaves the title's). Before the title runs.
void install(uintptr_t base);

}  // namespace vicious::app::recordpool

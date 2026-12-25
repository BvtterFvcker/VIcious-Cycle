// The title's own statistics (its save's totals), read by name.
#pragma once

#include <cstdint>

namespace vicious::app::titlestats {

// Whether they can be read: the title's functions for it are this build's.
bool install(uintptr_t base);

// The highest total of the statistic `name`, `sub` (the title's hashes; 0: no
// sub) over the scopes the title keeps it in; 0 without a save. Only on the
// title's thread that adds to one.
uint64_t total(uint32_t name, uint32_t sub);

}  // namespace vicious::app::titlestats

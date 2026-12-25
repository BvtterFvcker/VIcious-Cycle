// Memory asked of Windows, and asked again where it has none just now.
#pragma once

#include <cstddef>
#include <cstdint>

namespace vicious::core {

// Commits [at, at + len) (VirtualAlloc) with `protect`. Refused for lack of
// memory (a page file that is still growing, another program letting go), it
// has what nothing uses given back and asks again after 20 ms, then twice as
// long each time up to 500, `patience_ms` in all. Null if it stays refused:
// the last error says why. `waited_ms`: how long it stood.
void* commit(void* at, size_t len, uint32_t protect, uint32_t patience_ms, uint32_t* waited_ms = nullptr);

// Whether a call's last error `error` is a lack of memory.
bool lacks_memory(uint32_t error);

// `give_back` lets go of what nothing uses, or tells of it; called on a thread
// of its own when Windows has no memory left, so it may take locks a waiting
// thread holds.
void on_no_memory(void (*give_back)());

}  // namespace vicious::core

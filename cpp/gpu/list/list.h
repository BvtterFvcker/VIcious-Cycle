// The title's command lists (cpp\gpu\list\): the console list object the
// title records into, its host lists (cpp\gpu\host\, `HostList`) and its
// draw state (cpp\gpu\draw), cut at its waits for memory values and
// bottom-of-pipe writes, and taken by a submission. This header is what the
// queue (cpp\gpu\queue) and the list's C exports use.
#pragma once

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "bridge/gpulist.h"
#include "gpu/commands/commands.h"
#include "gpu/common.h"
#include "gpu/draw/draw.h"

namespace vicious::gpu::list {

// A host list (cpp\gpu\host\, `HostList`), owned: made by
// the host (`Host::new_list_of`, `new_closed_list_of`) and dropped with
// `vicious_gpu_hostlist_drop`. `view` is its parts as the C++ modules take them (the command
// lists, queries and marks; fixed for the host list's life).
class OwnedHost {
public:
    OwnedHost() = default;
    // Takes over `owned` (a host list, or null).
    explicit OwnedHost(void* owned);
    OwnedHost(OwnedHost&& o) noexcept;
    OwnedHost& operator=(OwnedHost&& o) noexcept;
    OwnedHost(const OwnedHost&) = delete;
    OwnedHost& operator=(const OwnedHost&) = delete;
    ~OwnedHost();

    explicit operator bool() const { return host_ != nullptr; }
    // The host list, borrowed (what `vicious_gpu_hostlist_*` take).
    const void* get() const { return host_; }
    // The parts, as the C++ modules take a host list.
    const commands::HostList& view() const { return view_; }
    const vicious_gpu_host_list* c() const { return &parts_; }

private:
    void* host_ = nullptr;
    vicious_gpu_host_list parts_{};
    commands::HostList view_{};
};

// A GPU wait for a memory value: the list's commands after it run when the 32
// or 64 bits at `address` compare as asked with `reference`.
struct ValueWait {
    uint64_t address = 0;
    uint32_t comparison = 0;
    uint64_t reference = 0;
    bool wide = false;
    // The bits of the value a 32-bit wait looks at.
    uint32_t mask = UINT32_MAX;

    // Whether the memory holds what is waited for now. The comparison codes
    // are the comparison functions' (1 never .. 8 always, value against
    // reference); one not known counts as met, and so does memory that is
    // not mapped. Read through the kernel (mirror::read_into).
    bool met() const;
    // The value at the address now (its low half for a 32-bit wait), if the
    // memory is there: for the stall report.
    std::optional<uint64_t> now() const;
    // Where the value waited for is: address and bytes.
    std::pair<size_t, size_t> place() const { return {size_t(address), wide ? size_t(8) : size_t(4)}; }
    // Whether the wait is met with `value` at its address.
    constexpr bool holds_for(uint64_t value) const {
        uint64_t r = reference;
        if (!wide) {
            value &= mask;
            r &= 0xFFFFFFFFull;
        }
        switch (comparison) {
        case 1: return false;
        case 2: return value < r;
        case 3: return value == r;
        case 4: return value <= r;
        case 5: return value > r;
        case 6: return value != r;
        case 7: return value >= r;
        default: return true;
        }
    }
};

// The host side of a submitted list, taken from it: a queue that waits for a
// fence runs it later, and the title may reset the list meanwhile. With it go
// the upload memory and the draw state (the dynamic descriptor slots its
// commands name), kept until it has run; none with an earlier part of a list
// cut at waits (the state goes with the list's last part).
struct Detached {
    OwnedHost host;
    std::vector<std::vector<uint8_t>> uploads;
    std::unique_ptr<draw::State> state;
};

// What a queue is given for submitted lists cut at their waits: the waits it
// stands at, the host lists it runs once they are met, and their order.
struct Part {
    std::vector<ValueWait> waits;
    std::vector<Detached> taken;
    std::vector<size_t> order;
};
using Parts = std::vector<Part>;

// A Detached handed over as a pointer (the host's late execution owns it
// until it gives it back: its recycle, or its drop); and taken back.
void* detached_into_raw(Detached d);
Detached detached_from_raw(void* raw);
static_assert(sizeof(ValueWait) == 32, "laid out as vicious_gpu_host_late_met reads it");

// ---- what the queue asks of the title's lists (list.cpp's pub fns)

// Whether title list `list` recorded a wait for a memory value.
bool cut_list(const void* list);
// The host lists of the submitted `lists` without waits, each taken once,
// and the order they run in; each list is left a closed host list for its
// next reset.
std::pair<std::vector<Detached>, std::vector<size_t>> detach(std::span<const void* const> lists);
// As `detach`, part by part for lists cut at their waits.
Parts detach_parts(std::span<const void* const> lists);
// The host list a title list records into (borrowed), or null.
const OwnedHost* host_list(const void* list);
// All the host lists a closed title list was recorded into, in order.
std::vector<const OwnedHost*> host_lists_of(const void* list);
#ifdef VICIOUS_DIAGNOSTICS
// The host lists of a title list as the host knows them (their command
// lists' addresses), in order.
std::vector<size_t> host_parts(const void* list);
#endif
// The host sides of lists whose submission has run (`ran`: the ones it ran,
// by their place in `lists`): given back and kept for reuse.
void recycle(std::vector<Detached> lists, std::span<const size_t> ran);
// The submission of `lists` has run: each gives its descriptor tables' slots
// back (a list cut at waits keeps them).
void tables_done(std::span<const void* const> lists);

}  // namespace vicious::gpu::list

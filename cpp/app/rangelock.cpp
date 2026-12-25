// The title's 16-bit range allocator (the vehicles' buffer pool among its
// users): a record's block grown under one lock, and its node check bounded.
//
// slot_ensure (title+0xbc0380, called from one place) grows a record's block
// in three steps, each taking the allocator's lock (title+0x76b8e70) on its
// own: a size check made without it, the free of the old block, and the alloc
// of the new one, which links the record's node in again without asking
// whether it still is. Two workers on one record can then free once and
// alloc twice, and the node is linked twice: the lists hold a loop from there
// and a later walk never ends (a hang minutes to hours into play at a busy
// place, then the title's watchdog). Here slot_ensure runs whole under that
// lock. The lock is the title's own and recursive (its enter
// and leave at title+0x4b40 and title+0x4d9dab0), so the free and the alloc
// inside take it again as they did.
//
// The allocator's "is a free-block node" check
// (title+0xad52d0) compares an index with the first free-block node, the head
// and the sentinel, the last two the table's last two nodes. Its jump on the
// head becomes a jump on the head or above (je to jbe, title+0xad52e2), so an
// index past the table (a link of 0xFFFF among them) is not a free block; for
// every index inside the table the answer is as before. Both the check's 31
// bytes and the code that places the head and sentinel last are compared
// first.
#include "app/rangelock.h"

#include <cstring>

#include "app/place.h"
#include "hle/common.h"

namespace vicious::app::rangelock {

namespace {

using hle::Level;

constexpr const char* TARGET = "vicious::rangelock";

constexpr uintptr_t SLOT_ENSURE = 0xBC'0380;
constexpr uint8_t SLOT_ENSURE_ENTRY[8] = {0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28};  // push rsi..rbx; sub rsp,28h
constexpr uintptr_t LOCK = 0x76B'8E70, LOCK_ENTER = 0x4B40, LOCK_LEAVE = 0x4D9'DAB0;

constexpr uintptr_t NODE_CHECK = 0xAD'52D0;
constexpr uint8_t NODE_CHECK_CODE[31] = {0x31, 0xC0, 0x66, 0x39, 0x0D, 0x55, 0x9D, 0x5B, 0x08, 0x77, 0x13,
                                         0x66, 0x39, 0x0D, 0x4E, 0x9D, 0x5B, 0x08, 0x74, 0x0A, 0x66, 0x39,
                                         0x0D, 0x47, 0x9D, 0x5B, 0x08, 0x0F, 0x95, 0xC0, 0xC3};
constexpr uintptr_t NODE_CHECK_JUMP = NODE_CHECK + 18;
// mov ecx,[count]; lea edx,[rcx-2]; dec ecx; mov [head],dx; mov [sentinel],cx
constexpr uintptr_t HEADS_PLACED = 0x5BA'929B;
constexpr uint8_t HEADS_PLACED_CODE[25] = {0x8B, 0x0D, 0x7B, 0x5D, 0x4E, 0x03, 0x8D, 0x51, 0xFE, 0xFF, 0xC9, 0x66, 0x89,
                                           0x15, 0x83, 0x5D, 0x4E, 0x03, 0x66, 0x89, 0x0D, 0x7E, 0x5D, 0x4E, 0x03};

using SlotEnsure = uint64_t (*)(uint64_t, uint64_t, uint64_t);
using LockFn = void (*)(uintptr_t);

uintptr_t ORIGINAL = 0;
uintptr_t BASE = 0;

// In place of slot_ensure(owner, size, slot): the function under the
// allocator's lock, from its size check to its last alloc.
uint64_t slot_ensuring(uint64_t owner, uint64_t size, uint64_t slot) {
    reinterpret_cast<LockFn>(BASE + LOCK_ENTER)(BASE + LOCK);
    const uint64_t r = reinterpret_cast<SlotEnsure>(ORIGINAL)(owner, size, slot);
    reinterpret_cast<LockFn>(BASE + LOCK_LEAVE)(BASE + LOCK);
    return r;
}

}  // namespace

void install(uintptr_t base) {
    BASE = base;
    if (const std::string error = place::detour(base + SLOT_ENSURE, SLOT_ENSURE_ENTRY, &slot_ensuring, ORIGINAL); !error.empty())
        hle::log(Level::Warn, TARGET, "range allocator: its block grows not under one lock (" + error + ")");
    else
        hle::log(Level::Info, TARGET, "range allocator: a record's block grows whole under the allocator's lock");
    constexpr uint8_t JE[2] = {0x74, 0x0A}, JBE[2] = {0x76, 0x0A};  // je/jbe +0x0a, the whole instruction
    if (!place::same(base + NODE_CHECK, NODE_CHECK_CODE) || !place::same(base + HEADS_PLACED, HEADS_PLACED_CODE))
        hle::log(Level::Warn, TARGET, "range allocator: its node check differs; left as it is");
    else if (const std::string error = place::patch(base + NODE_CHECK_JUMP, JE, JBE); !error.empty())
        hle::log(Level::Warn, TARGET, "range allocator: node check left as it is (" + error + ")");
    else
        hle::log(Level::Info, TARGET, "range allocator: an index past the node table is not a free block");
}

}  // namespace vicious::app::rangelock

// The vehicles' buffer pool and the walks of its lists.
//
// The title hands the vehicles' two-layer buffers out of one pool, kept as a
// table of 20-byte nodes in two doubly linked lists of 16-bit links: by
// address, and of the free blocks (from a head node to a sentinel node). Its
// first-fit alloc (title+0x2626830) walks the free list forward to a block
// large enough, its last-fit alloc (title+0x2626930) backward, and its free
// (title+0xad5100) walks the address list back to where the freed block is
// linked in. Each walk leaves only where it finds what it wants or reaches
// the end node: a list that holds a loop keeps a worker in it at full CPU,
// holding the title's lock, until the title's 30 s watchdog ends the process
// (seen on another build of this layer, a freeze of 22 s and then the end).
//
// How the lists get a loop: a record's buffer is grown in three steps, each
// under the lock on its own (a size check, the free, the alloc that links the
// owner node in again without asking whether it is still linked). Two workers
// on one record can free once and alloc twice: the owner is then linked twice
// and the lists go wrong from there.
//
// The guard: before the title's walk the same walk is made here, at most once
// over each node. Where it ends as the title's would, the title's function
// runs as it is. Where it comes back to a node or would read past the table,
// the function does not run: an alloc answers 0, the title's own "no room"
// (its callers leave the vehicle without that buffer, which the drawing takes
// as nothing to draw), and a free leaves the block taken. The links the title
// takes at the node its walk stops on must name nodes of the table too, and so
// must the free's spare node. An alloc for an owner node still in the lists
// frees it first (through the guarded free), so the double alloc above never
// links it twice.
//
// And the growing itself: the function that does it for a record's two kinds of
// buffer (title+0xbc0380) holds the title's lock from the free of the old one
// to the alloc of the new, so no other worker comes between the two steps. (The
// lock counts its owner's takes: the steps take it again inside.)
//
// Every caller of the three functions holds the title's lock, so the walks
// here read the lists as the title's own will.
#include "app/vehpool.h"

#include <atomic>
#include <bit>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <optional>
#include <string>

#include "app/place.h"
#include "hle/common.h"

namespace vicious::app::vehpool {

namespace {

using hle::Level;

constexpr const char* TARGET = "vicious::vehpool";

constexpr size_t NODE = 20;
constexpr uint16_t NONE = 0xFFFF;

// The functions (their first instructions) and the pool's globals.
struct Function {
    uintptr_t rva;
    uint8_t entry[6];
    size_t len;
};
constexpr Function FIRST_FIT{0x262'6830, {0x56, 0x48, 0x83, 0xEC, 0x20}, 5};  // push rsi; sub rsp,20h
constexpr Function LAST_FIT{0x262'6930, {0x56, 0x48, 0x83, 0xEC, 0x20}, 5};
constexpr Function FREE{0xAD'5100, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55}, 6};  // push r15; push r14; push r13
constexpr uintptr_t COUNT = 0x908'F01C, TABLE = 0x908'F020, FIRST_FREE = 0x908'F02E, HEAD = 0x908'F030,
                    SENTINEL = 0x908'F032;

struct Node {
    uint16_t addr_next, addr_prev, free_next, free_prev;
    uint32_t offset, size, tail;
    bool unlinked() const {
        return size == 0 && addr_next == NONE && addr_prev == NONE && free_next == NONE && free_prev == NONE;
    }
};
static_assert(sizeof(Node) == NODE);

struct Pool {
    const uint8_t* nodes;
    size_t count;
    uint16_t first_free, head, sentinel;
    std::optional<Node> node(uint16_t at) const {
        if (at >= count) return std::nullopt;
        Node n;
        std::memcpy(&n, nodes + size_t(at) * NODE, NODE);
        return n;
    }
    bool is_free(uint16_t at) const { return at >= first_free && at != head && at != sentinel; }
};

// How a walk the title is about to make goes: it ends, or why it would not.
struct Verdict {
    bool ends = true;
    std::string why;
};
Verdict ends() { return {}; }
Verdict off(uint16_t at, std::optional<uint16_t> after, size_t count) {
    return {false, "it would read node " + (at == NONE ? std::string("none") : std::to_string(at)) + " of " +
                       std::to_string(count) + (after ? " after node " + std::to_string(*after) : std::string(" first"))};
}

// The walk from `start` as `next` goes (nullopt: the title stops there), at
// most once over each node: the node it stops on, or the verdict.
template <class Next>
std::optional<std::pair<uint16_t, Node>> walk(const Pool& p, uint16_t start, Next next, Verdict& v) {
    uint16_t at = start;
    std::optional<uint16_t> prev;
    for (size_t step = 0; step <= p.count; ++step) {
        const auto n = p.node(at);
        if (!n) {
            v = off(at, prev, p.count);
            return std::nullopt;
        }
        const std::optional<uint16_t> to = next(*n);
        if (!to) return std::pair{at, *n};
        prev = at;
        at = *to;
    }
    v = {false, "it comes back to a node (more steps from node " + std::to_string(start) + " than the " +
                    std::to_string(p.count) + " nodes)"};
    return std::nullopt;
}

// The links the title takes at node `at`, where its walk stopped: each a node
// of the table. (It loads them sign-extended, so none lands far past it.)
Verdict links_in(const Pool& p, uint16_t at, std::initializer_list<uint16_t> links) {
    for (const uint16_t l : links)
        if (!p.node(l)) return off(l, at, p.count);
    return ends();
}

uint32_t widened(uint16_t link) { return uint32_t(int32_t(int16_t(link))); }

// The first-fit alloc's walk: from the head's next free block, the first of
// `size` or more, or the last before the sentinel. On an exact fit the block
// leaves both lists; else the owner goes in before it.
Verdict first_fit(const Pool& p, uint32_t size) {
    const auto head = p.node(p.head);
    if (!head) return off(p.head, std::nullopt, p.count);
    if (head->free_next == p.sentinel) return ends();
    Verdict v;
    const auto found = walk(p, head->free_next, [&](const Node& n) -> std::optional<uint16_t> {
        if (n.size >= size || widened(n.free_next) == p.sentinel) return std::nullopt;
        return n.free_next;
    }, v);
    if (!found) return v;
    const auto& [at, n] = *found;
    if (n.size == size) return links_in(p, at, {n.addr_prev, n.addr_next, n.free_prev, n.free_next});
    if (n.size > size) return links_in(p, at, {n.addr_prev});
    return ends();
}

// The last-fit alloc's walk: from the sentinel's previous free block back to
// the head, the last of `size` or more.
Verdict last_fit(const Pool& p, uint32_t size) {
    const auto sentinel = p.node(p.sentinel);
    if (!sentinel) return off(p.sentinel, std::nullopt, p.count);
    if (sentinel->free_prev == p.head) return ends();
    Verdict v;
    const auto found = walk(p, sentinel->free_prev, [&](const Node& n) -> std::optional<uint16_t> {
        if (n.size >= size || widened(n.free_prev) == p.head) return std::nullopt;
        return n.free_prev;
    }, v);
    if (!found) return v;
    const auto& [at, n] = *found;
    if (n.size == size) return links_in(p, at, {n.addr_next, n.addr_prev, n.free_prev, n.free_next});
    if (n.size > size) return links_in(p, at, {n.addr_next});
    return ends();
}

// The free's walk. Nothing for a node in neither list; a merge where an
// address neighbour is free (with both free, the second merge takes the next
// block's links); else an unused free-block node (the first of size 0 from the
// first free-block node on; the title stops on an int3 where the search ends
// on the head), then a walk from the owner's previous block back past owner
// nodes to the free block or the head the new block goes in after.
Verdict free_walk(const Pool& p, uint16_t owner) {
    const auto node = p.node(owner);
    if (!node) return off(owner, std::nullopt, p.count);
    if (node->unlinked()) return ends();
    for (const uint16_t nb : {node->addr_prev, node->addr_next})
        if (!p.node(nb)) return off(nb, owner, p.count);
    const bool prev_free = p.is_free(node->addr_prev), next_free = p.is_free(node->addr_next);
    if (prev_free && next_free) {
        const Node next = *p.node(node->addr_next);
        return links_in(p, node->addr_next, {next.addr_next, next.free_next});
    }
    if (prev_free || next_free) return ends();
    size_t spare = std::max<size_t>(p.count, p.first_free);
    for (size_t i = p.first_free; i < p.count; ++i)
        if (p.node(uint16_t(i))->size == 0) {
            spare = i;
            break;
        }
    if (spare >= p.count || spare == p.head || spare == p.sentinel)
        return {false, "no unused free-block node for the freed block (the search stops on node " +
                           std::to_string(spare) + " of " + std::to_string(p.count) + ")"};
    uint16_t at = node->addr_prev, after = owner;
    if (node->addr_prev < p.first_free) {
        Verdict v;
        const uint16_t first_free = p.first_free;
        const auto found = walk(p, node->addr_prev, [&](const Node& n) -> std::optional<uint16_t> {
            if (n.addr_prev >= first_free) return std::nullopt;
            return n.addr_prev;
        }, v);
        if (!found) return v;
        at = found->second.addr_prev;
        after = found->first;
    }
    const auto end = p.node(at);
    if (end && at != p.sentinel && p.node(end->free_next)) return ends();
    return off(at, after, p.count);
}

uintptr_t BASE = 0;
uintptr_t ORIGINAL_FIRST = 0, ORIGINAL_LAST = 0, ORIGINAL_FREE = 0;
std::atomic<uint64_t> REFUSED{0}, LINKED{0};

// The pool as the title's globals give it; none before the title made it.
std::optional<Pool> pool() {
    const auto at = [](uintptr_t rva) { return BASE + rva; };
    const uint32_t count = *reinterpret_cast<const uint32_t*>(at(COUNT));
    const uintptr_t table = *reinterpret_cast<const uintptr_t*>(at(TABLE));
    if (table == 0 || count == 0 || count > 0xFFFF) return std::nullopt;
    return Pool{reinterpret_cast<const uint8_t*>(table), count, *reinterpret_cast<const uint16_t*>(at(FIRST_FREE)),
                *reinterpret_cast<const uint16_t*>(at(HEAD)), *reinterpret_cast<const uint16_t*>(at(SENTINEL))};
}

void refused(const std::string& what, const Verdict& v) {
    const uint64_t n = REFUSED.fetch_add(1, std::memory_order_relaxed) + 1;
    if (std::has_single_bit(n))
        hle::log(Level::Warn, TARGET,
                 "vehicle pool: " + what + ": " + v.why + "; not run, the title gets its own \"no room\" (or the block "
                 "stays taken) (" + std::to_string(n) + " walks refused this run)");
}

using FreeFn = uint64_t (*)(uint64_t);
using AllocFn = uint64_t (*)(uint64_t, uint64_t);

// The guarded free: false where its walk would not end and it did not run.
bool free_checked(uint64_t owner, uint64_t& result) {
    if (const auto p = pool()) {
        const Verdict v = free_walk(*p, uint16_t(owner));
        if (!v.ends) {
            refused("the free of owner node " + std::to_string(uint16_t(owner)), v);
            return false;
        }
    }
    result = reinterpret_cast<FreeFn>(ORIGINAL_FREE)(owner);
    return true;
}

uint64_t freed(uint64_t owner) {
    uint64_t r = 0;
    return free_checked(owner, r) ? r : 0;
}

uint64_t alloc(uintptr_t original, const char* which, uint64_t owner, uint64_t size, Verdict (*walk_of)(const Pool&, uint32_t)) {
    const uint16_t index = uint16_t(owner);
    if (const auto p = pool()) {
        if (const auto n = p->node(index); n && !n->unlinked()) {
            const uint64_t count = LINKED.fetch_add(1, std::memory_order_relaxed) + 1;
            if (count <= 20 || std::has_single_bit(count))
                hle::log(Level::Warn, TARGET,
                         std::string("vehicle pool: an alloc (") + which + ") for owner node " + std::to_string(index) +
                             " that is still linked (" + std::to_string(count) + " this run): freed first");
            uint64_t r = 0;
            if (!free_checked(owner, r)) return 0;
        }
    }
    if (const auto p = pool()) {
        const Verdict v = walk_of(*p, uint32_t(size));
        if (!v.ends) {
            refused(std::string("the alloc (") + which + ") of " + std::to_string(uint32_t(size)) + " for owner node " +
                        std::to_string(index),
                    v);
            return 0;
        }
    }
    return reinterpret_cast<AllocFn>(original)(owner, size);
}

uint64_t first_fit_alloc(uint64_t owner, uint64_t size) { return alloc(ORIGINAL_FIRST, "first fit", owner, size, first_fit); }
uint64_t last_fit_alloc(uint64_t owner, uint64_t size) { return alloc(ORIGINAL_LAST, "last fit", owner, size, last_fit); }

// The growing's steps: the free of a buffer, then the alloc of a larger one.
constexpr uintptr_t LOCK = 0x76B'8E70, LOCK_TAKE = 0x4B40, LOCK_GIVE = 0x4D9'DAB0;
void lock_take() { reinterpret_cast<void (*)(uintptr_t)>(BASE + LOCK_TAKE)(BASE + LOCK); }
void lock_give() { reinterpret_cast<void (*)(uintptr_t)>(BASE + LOCK_GIVE)(BASE + LOCK); }
void grow_one_free(uint32_t node) {
    lock_take();
    reinterpret_cast<void (*)(uint32_t)>(BASE + 0xBC'04D0)(node);
}
void grow_one_alloc(uint32_t node, uint32_t size) {
    reinterpret_cast<void (*)(uint32_t, uint32_t)>(BASE + 0xBC'0530)(node, size);
    lock_give();
}
void grow_two_free(uint32_t node) {
    lock_take();
    reinterpret_cast<void (*)(uint32_t)>(BASE + 0xBC'05B0)(node);
}
void grow_two_alloc(uint32_t node, int32_t a, int32_t b, int32_t c) {
    reinterpret_cast<void (*)(uint32_t, int32_t, int32_t, int32_t)>(BASE + 0xBC'0670)(node, a, b, c);
    lock_give();
}

// All four or none: a taken lock must be given back.
bool grow_under_lock(uintptr_t base) {
    const struct {
        uintptr_t rva;
        uint8_t old[5];
        place::Hook hook;
    } calls[] = {
        {0xBC'03A6, {0xE8, 0x25, 0x01, 0x00, 0x00}, &grow_one_free},
        {0xBC'03B0, {0xE8, 0x7B, 0x01, 0x00, 0x00}, &grow_one_alloc},
        {0xBC'03D5, {0xE8, 0xD6, 0x01, 0x00, 0x00}, &grow_two_free},
        {0xBC'03F4, {0xE8, 0x77, 0x02, 0x00, 0x00}, &grow_two_alloc},
    };
    for (const auto& c : calls)
        if (!place::same(base + c.rva, c.old)) return false;
    // The allocs' sites first: a call placed alone would give a lock back that
    // was never taken, so where one fails the others go back. (Before the title
    // runs: none is called meanwhile.)
    size_t placed = 0;
    for (const auto& c : calls) {
        if (!place::call(base + c.rva, c.old, c.hook).empty()) break;
        ++placed;
    }
    if (placed == std::size(calls)) return true;
    for (size_t i = 0; i < placed; ++i) {
        uint8_t now[5];
        std::memcpy(now, reinterpret_cast<const void*>(base + calls[i].rva), sizeof now);
        if (!place::patch(base + calls[i].rva, now, calls[i].old).empty()) {
            hle::log(Level::Error, TARGET, "vehicle pool: a call of the growing could not be put back");
            std::abort();
        }
    }
    return false;
}

}  // namespace

void install(uintptr_t base) {
    BASE = base;
    int placed = 0;
    // The free first: the allocs call it.
    const struct {
        const Function* f;
        place::Hook hook;
        uintptr_t* original;
        const char* name;
    } detours[] = {
        {&FREE, &freed, &ORIGINAL_FREE, "free"},
        {&FIRST_FIT, &first_fit_alloc, &ORIGINAL_FIRST, "first fit"},
        {&LAST_FIT, &last_fit_alloc, &ORIGINAL_LAST, "last fit"},
    };
    for (const auto& d : detours) {
        const std::string error = place::detour(base + d.f->rva, {d.f->entry, d.f->len}, d.hook, *d.original);
        if (error.empty()) {
            ++placed;
            continue;
        }
        hle::log(Level::Warn, TARGET, std::string("vehicle pool: the ") + d.name + " not guarded (" + error + ")");
        // The allocs' free-first calls the title's free itself.
        if (d.f == &FREE) ORIGINAL_FREE = base + FREE.rva;
    }
    if (!grow_under_lock(base))
        hle::log(Level::Warn, TARGET, "vehicle pool: a buffer is grown as the title does it, its lock let go between the steps");
    hle::log(Level::Info, TARGET,
             "vehicle pool: walks of its lists checked at its node count, one that would not end is not run "
             "(" + std::to_string(placed) + " of 3 functions); allocs for a still-linked owner freed first");
}

}  // namespace vicious::app::vehpool

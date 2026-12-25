// Views of per-frame memory named for their frame, not by a shape kept for
// the run.
//
// A placed buffer view's record names it by its address and the number of
// its shape (`Views::shape`), and the shapes are kept for the run: the route
// makes 200-420 never-seen shapes a frame, nearly all of views of per-frame
// memory (memory the title hands out anew every frame), and the table would
// be full at about frame 16,000. So such a view, whose shape has no number
// and has not been seen in an earlier frame, is named instead by a slot of a
// ring of RING views and that slot's epoch: its record is of the placed kind
// with the reserved shape number FRAMED_SHAPE, and the 40 bits of the
// address hold the slot and the epoch. The slot holds the whole view. A slot
// is taken again only when no write, read or making of its view has used it
// for AGE frames (a view of per-frame memory is dead after its frame; its
// record's carried slot, `stage_carry`, serves its binds meanwhile), under a
// new epoch: a record of the old epoch names no view from then on, never
// another, and two records with the same words always name the same view
// (what the host keys its slots and kept views by). A shape seen again in
// later frames is numbered (`setnames_recurring`): only shapes of one frame
// are named so. Views outside the per-frame memory, textures, mip handles
// keep their shapes.
#include <algorithm>

#include "gpu/descriptor/descriptor.h"
#include "gpu/mirror/shared.h"

namespace vicious::gpu::descriptor {

namespace {

constexpr uint32_t RING_BITS = 20;
// Views the ring can hold (about 147 MB at most); it uses `g_limit` of
// them, from 262,144 (about 37 MB), doubled when no slot near the cursor is
// idle long enough (14 % of namings found none at 262,144).
constexpr size_t RING = size_t(1) << RING_BITS;
std::atomic<size_t> g_limit{size_t(1) << 18};
constexpr uint32_t EPOCH_BITS = PLACED_ADDRESS_BITS - RING_BITS;
constexpr size_t RING_PAGE = 1 << 10;
// Frames a slot must be unused before it is taken again.
constexpr uint64_t AGE = 300;
// A placed view as words: whether unordered, the resource description, the
// view's description.
constexpr size_t WORDS = 31;

struct Slot {
    // The epoch times two, plus one while its view is written.
    std::atomic<uint64_t> seq{0};
    // The frame of the last use plus one.
    std::atomic<uint64_t> used{0};
    std::atomic<uint32_t> words[WORDS] = {};
};

std::atomic<Slot*> g_pages[RING / RING_PAGE];
std::mutex g_pages_lock;

// The ring's cursor. Each thread takes RUN places of it at a time and goes
// through those alone: the recording threads name hundreds of views a frame
// each.
constexpr uint64_t RUN = 64;
std::atomic<uint64_t> g_cursor{0};
struct Places {
    uint64_t next = 0, end = 0;
};
thread_local Places t_places;

uint64_t next_place() {
    Places& p = t_places;
    if (p.next == p.end) {
        p.next = g_cursor.fetch_add(RUN, std::memory_order_relaxed);
        p.end = p.next + RUN;
    }
    return p.next++;
}

Slot* ring_page(size_t n) {
    Slot* page = g_pages[n].load(std::memory_order_acquire);
    if (page) return page;
    std::lock_guard g(g_pages_lock);
    page = g_pages[n].load(std::memory_order_acquire);
    if (!page) {
        page = new Slot[RING_PAGE];
        g_pages[n].store(page, std::memory_order_release);
    }
    return page;
}

View decode(const std::array<uint32_t, WORDS>& w) { return View::placed(w[0] != 0, w.data() + 1, w.data() + 15); }

uint64_t now() { return mirror::frame_current() + 1; }

// Distinct frames a shape of per-frame memory must be seen in before it is
// numbered. With 2, 15 shapes a frame were numbered, nearly all views of the
// fed heap whose width and element count vary, seen in two frames and never
// again.
constexpr uint64_t FRAMES_TO_NUMBER = 8;

// Of each shape hash's place, the top 32 bits of the hash, the number of
// distinct frames it was seen in (8 bits, saturating) and the low 24 bits of
// the frame it was last seen in, for `setnames_recurring`.
constexpr uint32_t SEEN_BITS = 20;
std::atomic<uint64_t> g_seen[size_t(1) << SEEN_BITS];

}  // namespace

// A ring name for placed view `view`: the 40 bits a record holds in the
// place of the address. None if no slot near the cursor is idle long enough.
std::optional<uint64_t> setnames_name(const View& view) {
    const uint64_t at = now();
    for (uint32_t tries = 0; tries < 192; ++tries) {
        // (No idle slot in 64 looks: the ring grows, while it can.)
        if (tries > 0 && tries % 64 == 0) {
            size_t limit = g_limit.load(std::memory_order_relaxed);
            if (limit >= RING) break;
            g_limit.compare_exchange_strong(limit, limit * 2, std::memory_order_relaxed);
        }
        const size_t idx = size_t(next_place() % g_limit.load(std::memory_order_relaxed));
        Slot& s = ring_page(idx / RING_PAGE)[idx % RING_PAGE];
        uint64_t seq = s.seq.load(std::memory_order_acquire);
        if (seq & 1) continue;
        const uint64_t used = s.used.load(std::memory_order_relaxed);
        if (used != 0 && used + AGE > at) continue;
        uint64_t epoch = ((seq >> 1) + 1) & ((uint64_t(1) << EPOCH_BITS) - 1);
        if (epoch == 0) epoch = 1;
        if (!s.seq.compare_exchange_strong(seq, epoch << 1 | 1, std::memory_order_acq_rel, std::memory_order_relaxed))
            continue;
        const uint32_t *resource = view.placed_resource(), *desc = view.placed_desc();
        s.words[0].store(view.placed_unordered() ? 1 : 0, std::memory_order_relaxed);
        for (size_t k = 0; k < 14; ++k) s.words[1 + k].store(resource[k], std::memory_order_relaxed);
        for (size_t k = 0; k < 16; ++k) s.words[15 + k].store(desc[k], std::memory_order_relaxed);
        s.used.store(at, std::memory_order_relaxed);
        s.seq.store(epoch << 1, std::memory_order_release);
        return epoch << RING_BITS | uint64_t(idx);
    }
    return std::nullopt;
}

// The view ring name `name` (40 bits) names; none if its slot was taken
// again since.
std::optional<View> setnames_view(uint64_t name) {
    size_t idx = size_t(name & (RING - 1));
    uint64_t epoch = name >> RING_BITS;
    Slot* page = g_pages[idx / RING_PAGE].load(std::memory_order_acquire);
    if (!page) return std::nullopt;
    Slot& s = page[idx % RING_PAGE];
    uint64_t seq = s.seq.load(std::memory_order_acquire);
    if (seq != epoch << 1) return std::nullopt;
    std::array<uint32_t, WORDS> w{};
    for (size_t k = 0; k < WORDS; ++k) w[k] = s.words[k].load(std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_acquire);
    if (s.seq.load(std::memory_order_relaxed) != seq) return std::nullopt;
    uint64_t at = now();
    if (s.used.load(std::memory_order_relaxed) != at) s.used.store(at, std::memory_order_relaxed);
    return decode(w);
}

// Whether the shape whose hash is `h` has been seen in FRAMES_TO_NUMBER
// distinct frames, this one included (and so is numbered); notes it seen in
// this one. A collision of hashes only numbers a shape, or names one more
// view by the ring.
bool setnames_recurring(uint64_t h) {
    std::atomic<uint64_t>& place = g_seen[size_t(h >> 8) & ((size_t(1) << SEEN_BITS) - 1)];
    uint64_t frame = mirror::frame_current() & 0xFFFFFF;
    uint64_t mine = h >> 32 << 32;
    uint64_t was = place.load(std::memory_order_relaxed);
    for (;;) {
        uint64_t count;
        if (was >> 32 << 32 != mine) {
            count = 1;
        } else if ((was & 0xFFFFFF) == frame) {
            count = (was >> 24) & 0xFF;
        } else {
            count = std::min<uint64_t>(((was >> 24) & 0xFF) + 1, 255);
        }
        const uint64_t next = mine | count << 24 | frame;
        // (Seen in this frame already: nothing to note.)
        if (next == was || place.compare_exchange_weak(was, next, std::memory_order_relaxed))
            return count >= FRAMES_TO_NUMBER;
    }
}

}  // namespace vicious::gpu::descriptor

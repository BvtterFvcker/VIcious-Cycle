// Hunt over: who waited on it. Big beast's toil is web of stages, stage is many pieces. Who waits on piece hangs in ring
// of knots, knots out of one heap whole tribe takes from and throws back on. Hunt over: each knot says which other
// piece waits on one less; who waits on none is made ready; knot goes back on heap.
//
// Big beast throws each knot back by itself: one split of numbers to find its name, one locked bite for how many are
// out, one more, chewed until nobody was quicker, for heap's head. Here knots are tied to each other while ring is
// walked and go back in one throw, one bite of each kind.
#include "app/titlesums.h"

#include <atomic>
#include <cstring>

namespace vicious::app::titlesums::stages {
namespace {

// Knot's number, and over it how often it came back.
constexpr uint32_t NUMBER = 0x1FFFF, ROUND = ~NUMBER, ONE_ROUND = NUMBER + 1;
constexpr uint32_t NO_RING = 0xFFFF;
constexpr uint64_t ONE_THROW = 1ull << 32;  // Heap's head counts its throws up here.
constexpr size_t STAGE = 0x48, PIECE = 0x20;

// Big beast's own.
constexpr uintptr_t HEAP = 0x7649c50, READY = 0x4e6a510, LAUNCH = 0x560b0, EMPTIED = 0x189080, FREE = 0x4d9c130;

uintptr_t g_base = 0;

struct Knot {
    int16_t stage, piece;
    uint32_t next;
};
struct Heap {
    uint8_t* knots;
    uint32_t size, room;
    uint32_t out, more;
    const uint8_t* pages;  // There: hides of thrown knots are given away.
    uint64_t head;
    uint32_t* links;  // Of each knot that is back: next, and its rounds.
};
static_assert(offsetof(Heap, out) == 0x10 && offsetof(Heap, pages) == 0x18 && offsetof(Heap, head) == 0x20 &&
              offsetof(Heap, links) == 0x28);

template <class T>
__forceinline T read(const uint8_t* at) {
    T t;
    memcpy(&t, at, sizeof t);
    return t;
}
template <class F>
__forceinline F title(uintptr_t rva) {
    return reinterpret_cast<F>(g_base + rva);
}

// Knots on way back, tied last to first.
class Back {
public:
    Heap& heap = **title<Heap**>(HEAP);

    __forceinline Knot* knot(uint32_t number) const {
        return reinterpret_cast<Knot*>(heap.knots + (number & NUMBER) * heap.size);
    }
    // Knot nobody holds.
    __forceinline void tie(uint32_t number) {
        const uint32_t had = heap.links[number] & ROUND;
        const uint32_t round = had == ROUND ? ONE_ROUND : had + ONE_ROUND;  // (After last round comes second.)
        if (many_++ == 0) {
            first_ = number;
            first_round_ = round;
        } else {
            std::atomic_ref(heap.links[number]).store(last_ | round, std::memory_order_relaxed);
        }
        last_ = number;
    }
    __forceinline void throw_back() {
        if (many_ == 0) return;
        std::atomic_ref(heap.out).fetch_sub(many_);
        std::atomic_ref head(heap.head);
        std::atomic_ref link(heap.links[first_]);
        uint64_t was = head.load(std::memory_order_acquire), now;
        do {
            link.store((uint32_t(was) & NUMBER) | first_round_, std::memory_order_release);
            now = ((was & ~(ONE_THROW - 1)) | last_) + ONE_THROW;
        } while (!head.compare_exchange_weak(was, now));
        many_ = 0;
    }

private:
    uint32_t many_ = 0, first_ = 0, first_round_ = 0, last_ = 0;
};

// Ring at `slot`; none hangs there then.
void walk(const uint8_t* web, uint32_t* slot, uint8_t* lists, uint8_t* any, Back& back) {
    const uint32_t first = back.knot(*slot)->next;
    *slot = NO_RING;
    const uint8_t* const stages = read<const uint8_t*>(web + 0x28);
    for (uint32_t number = first;;) {
        Knot* const k = back.knot(number);
        const int32_t piece = k->piece;
        const uint8_t* const stage = read<const uint8_t*>(stages + size_t(uint32_t(int32_t(k->stage))) * STAGE);
        // Pieces lie in two heaps, first as long as stage says.
        const int32_t in_first = read<uint16_t>(stage + 0x20);
        const bool there = in_first > piece;
        uint8_t* const pieces = read<uint8_t*>(stage + (there ? 0x18 : 0x30));
        auto* const waits = reinterpret_cast<uint16_t*>(
            pieces + size_t(uint32_t(there ? piece : piece - in_first)) * PIECE + 0x18);
        if (std::atomic_ref(*waits).fetch_sub(1) == 1 &&
            title<uint8_t (*)(const uint8_t*, int32_t, uint8_t*)>(READY)(stage, piece, lists))
            *any = 1;
        const uint32_t next = k->next;
        back.tie(number & NUMBER);
        if (back.heap.pages) {
            back.throw_back();
            title<void (*)(Heap*, Knot*)>(EMPTIED)(&back.heap, k);
        }
        if (next == first) return;
        number = next;
    }
}

// Heaps for who is ready, each with room of its own at first: where, for how many, that room.
struct List {
    size_t at;
    uint64_t room;
    size_t own;
};
constexpr List LISTS[] = {{0x000, 0x78, 0x010}, {0x3D0, 0x78, 0x3E0}, {0x458, 0x40, 0x468}, {0x668, 0x40, 0x678},
                          {0x878, 0x40, 0x888}};

}  // Namespace

void begin(uintptr_t base) { g_base = base; }

void release(const uint8_t* web, uint32_t* slot, uint8_t* lists, uint8_t* any) {
    Back back;
    walk(web, slot, lists, any, back);
    back.throw_back();
}

void done(const uint8_t* web, uint32_t stage_no, const uint16_t* which, int32_t count) {
    // (Big beast's lie eight pebbles past sixteen.)
    alignas(16) uint8_t room[8 + 0xA9C];
    uint8_t* const lists = room + 8;
    const auto put = [&](size_t at, auto value) { memcpy(lists + at, &value, sizeof value); };
    for (const List& l : LISTS) {
        put(l.at, l.room);
        put(l.at + 8, lists + l.own);
    }
    const uint8_t* const stage = read<const uint8_t*>(web + 0x28) + size_t(stage_no) * STAGE;
    const uint8_t* const owner =
        read<const uint8_t*>(read<const uint8_t*>(read<const uint8_t*>(stage) + 0xF0) + 0x80);
    put(0xA88, uint64_t(0));
    put(0xA90, read<uint64_t>(owner + 0xB8));
    put(0xA98, uint8_t(0));
    uint8_t any = 0;
    if (count > 0) {
        Back back;
        for (const uint16_t *at = which, *const end = which + count; at != end; ++at) {
            uint8_t* const slot = read<uint8_t*>(stage + 0x10) + size_t(*at) * 8;
            if (std::atomic_ref(slot[4]).fetch_sub(1) != 1) continue;
            std::atomic_ref(slot[5]).store(0, std::memory_order_release);
            auto* const ring = reinterpret_cast<uint32_t*>(slot);
            if (std::atomic_ref(*ring).load(std::memory_order_acquire) != NO_RING) walk(web, ring, lists, &any, back);
        }
        back.throw_back();
    }
    if (any & 1) title<void (*)(uint8_t*, uint32_t, uint32_t, uint32_t)>(LAUNCH)(lists, 0, 7, 4);
    // What outgrew its own room.
    for (size_t i = std::size(LISTS); i-- > 0;) {
        auto* const at = read<uint8_t*>(lists + LISTS[i].at + 8);
        if (at != lists + LISTS[i].own && at) title<void (*)(uint8_t*)>(FREE)(at);
    }
}

}  // Namespace vicious::app::titlesums::stages

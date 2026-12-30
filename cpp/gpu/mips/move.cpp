// While more than an eighth of the placed textures' heaps stands free (a
// sixteenth with less than PRESSED_ROOM left of the card's budget; always
// over Windows' figure for this program), the textures of the mip handles are
// moved out of the emptiest of those heaps, so the allocator gives them back.
//
// The placed textures' heaps are 32 or 64 MB each, and as textures come and go
// most of them are left partly empty: the free bytes in them are counted as in
// use all the same. A heap is given back only once its last texture goes. Over
// its figure Windows moves memory of ours out to system memory, which the card
// then reads over the bus.
//
// A thread of its own looks every NEXT_FRAMES frames, sooner with less than
// PRESSED_ROOM left, and takes the table's lock for a few textures at a time,
// so that no thread of the title's waits for a look over all of them. Of the heaps of the textures that are no targets
// those with the fewest bytes taken are looked at, fewest first. One is picked
// if every texture in it is one the handles show, a change's not complete yet
// or a kept one of the store, and the others of its pool have room for them:
// one heap, at most half full, while the card has room; up to AT_ONCE without.
//
// A picked heap takes a new texture only where no other has room. At each look
// new textures of the same shapes are made in the other heaps for those in it
// that no change is open on, up to MOVE_MOST and MOVE_BYTES. A texture's levels
// are copied on the card into the new one, which becomes its handles' texture
// as a change's does (the registry's entry waits for the copy; the old texture
// is held until the lists that read it have run), and the store's. The others
// follow at a later look: once a change is complete its handle shows another
// texture, or this one can move. The last texture leaving the heap gives it
// back: the allocator frees an empty heap at once while the program is over its
// budget. A heap not empty after GIVEN_MS, or one of whose textures has no room
// elsewhere, is left alone for REST_MS. What was found of a texture is looked
// at again as it is moved: it may have changed since.
#include "gpu/mips/table.h"

#include <algorithm>
#include <format>
#include <semaphore>
#include <span>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <vector>

#include "bridge/gpumem.h"

extern "C" {
int vicious_d3d12ma_heap_of(ID3D12Resource* texture, ID3D12Heap** heap, uint64_t* bytes);
void vicious_d3d12ma_empty(ID3D12Heap* const* heaps, uint32_t n);
void vicious_d3d12ma_moves(bool on);
uint32_t vicious_d3d12ma_emptiest(ID3D12Heap** heap, uint64_t* taken, uint32_t* pool, uint32_t n);
}

namespace vicious::gpu::mips {

namespace {

// Heaps looked at for a pick, fewest bytes taken first; heaps known at most.
constexpr uint32_t CANDIDATES = 64;
constexpr uint32_t KNOWN_MOST = 1024;
// Heaps emptied at a time at most (shim.cpp's g_emptied holds as many), and
// the room left of the budget under which that many are.
constexpr uint32_t AT_ONCE = 3;
constexpr uint64_t PRESSED_ROOM = 768ull << 20;
// Textures and bytes moved in one look at most: with that room, and without.
constexpr size_t MOVE_MOST[2] = {48, 128};
constexpr uint64_t MOVE_BYTES[2] = {8ull << 20, 24ull << 20};
// Frames between looks: none being emptied, and one or more; with that room,
// and without (VICIOUS_MOVE_SOONER=0: as with it). How long a heap is given to
// empty, and how long one that did not is left alone.
constexpr uint64_t NEXT_FRAMES[2][2] = {{30, 10}, {15, 4}};
// (Old hide lies beside new hide till all who read it are done: over so many bytes of old hides nothing more is carried.
// One nobody lets go of is not waited for for ever.)
constexpr uint64_t BEHIND_MOST = 48ull << 20, BEHIND_MS = 2'000;
constexpr uint64_t GIVEN_MS = 3'000, REST_MS = 20'000;
// Looks' worth of textures in a heap that is picked: one of more small ones
// does not empty in time.
constexpr size_t LOOKS_WORTH = 4;
// Under one hold of the table's lock: handles looked at, kept textures looked
// at, textures moved.
constexpr uint32_t LOOKED_AT_ONCE = 512, KEPT_AT_ONCE = 256, MOVED_AT_ONCE = 8;

// The counts: since the last line [0], the whole run [1].
enum : size_t {
    M_LOOKS = 0,
    M_PICKED,
    M_EMPTIED,
    M_MOVED,
    M_MOVED_BYTES,
    M_MOVED_KEPT,
    M_LEFT_TIME,
    M_LEFT_ROOM,
    M_NONE_FIXED,
    M_NONE_OTHERS,
    M_NONE_RESTS,
    M_NONE_ROOM,
    M_NONE_MANY,
    M_OPEN,
    M_CHANGED,
    M_LACKING,
    M_HELD,
    M_N
};
std::atomic<uint64_t> g_moves[2][M_N];
void move_add(size_t i, uint64_t n) {
    g_moves[0][i].fetch_add(n, RELAXED);
    g_moves[1][i].fetch_add(n, RELAXED);
}

// A texture of a heap being emptied: the handles that show it (none: a kept
// one, by its name), and its new texture.
struct Moving {
    MipTextureRef old;
    const TexShape* shape = nullptr;
    uint32_t first = 0;
    std::vector<uint64_t> handles;
    std::optional<Name> name;
    uint64_t bytes = 0;
    // A change of it, or into it, is not complete: it goes or can move after.
    bool open = false;
    MipTextureRef fresh;
};

// What was found in a heap.
struct Found {
    uint64_t bytes = 0;
    std::vector<Moving> textures;
    // A loaded handle's is among them, which stays where it is.
    bool fixed = false;
};

// The heaps of the textures that are no targets, fewest bytes taken first.
struct Heaps {
    ID3D12Heap* heap[KNOWN_MOST];
    uint64_t taken[KNOWN_MOST];
    uint32_t pool[KNOWN_MOST];
    uint32_t n = 0;
    void read() { n = vicious_d3d12ma_emptiest(heap, taken, pool, KNOWN_MOST); }
    bool has(const void* h) const { return std::find(heap, heap + n, h) != heap + n; }
};

// A heap until a moment: being emptied, or left alone. (The moving thread's
// own.)
struct Until {
    void* heap = nullptr;
    uint64_t ms = 0;
};
std::vector<Until> g_emptying, g_resting;

// The heap `t`'s texture is placed in (null: none, or not made), looked up
// once.
void* heap_of(const MipTexture& t, uint64_t& bytes) {
    if (!t.heap_known) {
        ID3D12Resource* texture = t.hosted ? t.hosted->made() : nullptr;
        if (!texture) {
            bytes = 0;
            return nullptr;
        }
        ID3D12Heap* heap = nullptr;
        uint64_t b = 0;
        if (vicious_d3d12ma_heap_of(texture, &heap, &b) >= 0) {
            t.heap = heap;
            t.heap_bytes = b;
        }
        t.heap_known = true;
    }
    bytes = t.heap_bytes;
    return t.heap;
}

// Old hides still lying about: who has it, how big, until when it counts.
struct Behind {
    std::weak_ptr<const MipTexture> old;
    uint64_t bytes, ms;
};
std::vector<Behind> g_behind;
uint64_t behind(uint64_t now) {
    std::erase_if(g_behind, [&](const Behind& b) { return b.ms <= now || b.old.expired(); });
    uint64_t sum = 0;
    for (const Behind& b : g_behind) sum += b.bytes;
    return sum;
}

// How many heaps are to be emptied: the card full for us, or too much of the
// heaps of the textures that are no targets standing free.
uint32_t wanted(const Heaps& heaps) {
    vicious_gpu_figures f{};
    if (vicious_gpu_cardmem_figures(&f) == 0) return 0;
    if (vicious_gpu_cardmem_full(&f) != 0) return AT_ONCE;
    const uint64_t heap = vicious_gpu_texheap_block();
    uint64_t free = 0;
    for (uint32_t i = 0; i < heaps.n; i++) free += heap - std::min(heaps.taken[i], heap);
    const bool pressed = f.used + PRESSED_ROOM > f.budget;
    if (free <= std::max(2 * heap, heaps.n * heap / (pressed ? 16 : 8))) return 0;
    return pressed ? AT_ONCE : 1;
}

// The mip textures placed in `heaps`, by heap.
std::unordered_map<void*, Found> survey(std::span<void* const> heaps) {
    std::unordered_map<void*, Found> found;
    for (void* h : heaps) found.try_emplace(h);
    // Each texture's place, however many show it.
    std::unordered_map<const MipTexture*, std::pair<Found*, size_t>> places;
    auto place = [&](const MipTextureRef& t) -> std::pair<Found*, Moving*> {
        uint64_t bytes = 0;
        const auto f = found.find(heap_of(*t, bytes));
        if (f == found.end()) return {nullptr, nullptr};
        const auto [at, added] = places.try_emplace(t.get(), &f->second, f->second.textures.size());
        if (added) {
            Moving v;
            v.old = t;
            v.bytes = bytes;
            f->second.bytes += bytes;
            f->second.textures.push_back(std::move(v));
        }
        return {at->second.first, &at->second.first->textures[at->second.second]};
    };
    auto look = [&](const Mips& m, uint32_t index) {
        const Slot& s = m.slots[index];
        if (!s.record) return;
        const Record& r = *s.record;
        if (r.shown && r.shown->hosted) {
            if (const auto [f, v] = place(r.shown->hosted); v) {
                v->shape = r.shown->shape;
                v->first = r.shown->first;
                v->name = r.shown_name;
                v->handles.push_back(handle_of(index, s.generation));
                v->open |= !r.changes.empty();
                f->fixed |= r.loaded || !r.shown->shape;
            }
        }
        for (const Change& ch : r.changes)
            if (ch.hosted)
                if (const auto [f, v] = place(ch.hosted); v) v->open = true;
    };
    for (uint32_t index = 0; with_mips([&](const Mips& m) {
             const uint32_t end = uint32_t(std::min<size_t>(m.slots.size(), size_t(index) + LOOKED_AT_ONCE));
             for (; index < end; index++) look(m, index);
             return index < m.slots.size();
         }, true);) {
    }
    // (Their places in the store only rise.)
    for (uint64_t next = 0; with_mips([&](const Mips& m) {
             auto it = m.store.kept.lower_bound(next);
             for (uint32_t i = 0; i < KEPT_AT_ONCE && it != m.store.kept.end(); i++, ++it) {
                 const auto& [since, name] = *it;
                 next = since + 1;
                 const auto s = m.store.by_name.find(name);
                 if (s == m.store.by_name.end() || !s->second.hosted) continue;
                 if (const auto [f, v] = place(s->second.hosted); v && v->handles.empty()) {
                     v->shape = resource::texevents_handle_shape(s->second.key.data(), name.first);
                     v->first = name.first;
                     v->name = name;
                     f->fixed |= !v->shape;
                 }
             }
             return it != m.store.kept.end();
         }, true);) {
    }
    return found;
}

bool among(const std::vector<Until>& all, const void* heap) {
    return std::any_of(all.begin(), all.end(), [&](const Until& u) { return u.heap == heap; });
}

// The free bytes of each pool's heaps that are not being emptied.
std::array<uint64_t, 4> rooms(const Heaps& heaps) {
    const uint64_t block = vicious_gpu_texheap_block();
    std::array<uint64_t, 4> room{};
    for (uint32_t i = 0; i < heaps.n; i++)
        if (!among(g_emptying, heaps.heap[i])) room[heaps.pool[i]] += block - std::min(heaps.taken[i], block);
    return room;
}

// (Cave seen from hill: tired, or no other cave has place. No need to go in and count hides. M_N: go in.)
size_t from_hill(const Heaps& heaps, uint32_t i, uint64_t others) {
    const uint64_t block = vicious_gpu_texheap_block(), taken = heaps.taken[i], own = block - std::min(taken, block);
    return among(g_resting, heaps.heap[i]) ? M_NONE_RESTS : others - own < taken + taken / 4 ? M_NONE_ROOM : M_N;
}

// More heaps to empty, up to `most` in all: those with the fewest bytes taken
// whose every texture can move, now or soon, into the others of their pool.
void pick(const Heaps& heaps, std::unordered_map<void*, Found>& found, uint32_t most, uint32_t candidates,
          uint64_t now) {
    const uint64_t block = vicious_gpu_texheap_block();
    const size_t at_most = MOVE_MOST[most == AT_ONCE] * LOOKS_WORTH;
    std::array<uint64_t, 4> room = rooms(heaps);
    for (uint32_t i = 0; i < candidates && g_emptying.size() < most; i++) {
        void* heap = heaps.heap[i];
        const uint64_t taken = heaps.taken[i];
        if (among(g_emptying, heap)) continue;
        // (With room on the card a heap over half full is not worth its copies.)
        if (most == 1 && taken > block / 2) return;
        const Found& f = found[heap];
        uint64_t& others = room[heaps.pool[i]];
        const uint64_t own = block - std::min(taken, block);
        size_t why = from_hill(heaps, i, others);
        if (why == M_N)
            why = f.fixed                       ? M_NONE_FIXED
                  : f.bytes < taken             ? M_NONE_OTHERS
                  : f.textures.size() > at_most ? M_NONE_MANY
                                                : M_N;
        if (why != M_N) {
            move_add(why, 1);
            continue;
        }
        others -= own + taken;
        g_emptying.push_back({heap, now + GIVEN_MS});
        move_add(M_PICKED, 1);
    }
}

// `v`'s levels copied into its new texture on the card, which its handles and
// the store have from now on, as a change's. False (nothing done): it is not
// as it was found, or one of the two lacks a piece of its levels.
bool move_one(Mips& m, const Moving& v) {
    std::vector<Record*> records;
    for (const uint64_t handle : v.handles) {
        size_t why = 0;
        Record* r = record_in(m.slots, handle, why);
        if (!r || r->loaded || !r->shown || r->shown->hosted != v.old || !r->changes.empty()) {
            move_add(M_CHANGED, 1);
            return false;
        }
        records.push_back(r);
    }
    Stored* stored = nullptr;
    if (v.name)
        if (const auto it = m.store.by_name.find(*v.name); it != m.store.by_name.end() && it->second.hosted == v.old)
            stored = &it->second;
    if (stored ? stored->users != records.size() : records.size() != 1) {
        move_add(M_CHANGED, 1);
        return false;
    }
    const vicious_tex_layout_t& layout = v.shape->layout.l();
    const uint32_t slices = layout.desc.dimension == 2 ? 1 : layout.slices;
    QueuedOp copy;
    copy.kind = OpKind::Copy;
    copy.from = v.old;
    copy.into = v.fresh;
    for (uint32_t level = v.first; level < layout.desc.mips; level++) {
        for (uint32_t slice = 0; slice < slices; slice++) {
            const auto from = subresource(*v.shape, *v.old, level, slice);
            const auto to = subresource(*v.shape, *v.fresh, level, slice);
            if (!from || !to) {
                move_add(M_LACKING, 1);
                return false;
            }
            copy.subresources.emplace_back(*from, *to);
        }
    }
    std::vector<QueuedOp> ops;
    ops.push_back(std::move(copy));
    if (records.empty()) {
        std::lock_guard g(ops_lock());
        ops_queue().push_back(std::move(ops.front()));
        move_add(M_MOVED_KEPT, 1);
    }
    for (size_t i = 0; i < records.size(); i++) {
        exchange(v.handles[i], *records[i], v.first, v.shape, v.fresh, std::exchange(ops, {}));
        records[i]->shown->hosted = v.fresh;
    }
    if (stored) stored->hosted = v.fresh;
    move_add(M_MOVED, 1);
    move_add(M_MOVED_BYTES, v.bytes);
    g_behind.push_back({v.old, v.bytes, GetTickCount64() + BEHIND_MS});
    return true;
}

// Textures moved out of a heap, as many as the look has left. False: one of
// them has no room in the other heaps.
bool move_out(Found& f, size_t& most, uint64_t& bytes) {
    // (Biggest hide first: finds no place, we know before one small hide was carried for nothing.)
    std::stable_sort(f.textures.begin(), f.textures.end(), [](const Moving& a, const Moving& b) { return a.bytes > b.bytes; });
    std::vector<Moving*> now;
    for (Moving& v : f.textures) {
        if (v.open || !v.shape) {
            move_add(M_OPEN, 1);
            continue;
        }
        if (most == 0 || bytes == 0) break;
        most--;
        bytes -= std::min(bytes, v.bytes);
        now.push_back(&v);
    }
    {
        // (Behind the others only while it makes textures.)
        struct Makes {
            Makes() {
                SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
                vicious_d3d12ma_moves(true);
            }
            ~Makes() {
                vicious_d3d12ma_moves(false);
                SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
            }
        } const makes;
        for (Moving* v : now) {
            resource::TexHosted* made = resource::TexHosted::make(*v->shape, resource::TEX_MIP_HANDLE, false);
            if (!made) return false;
            v->fresh = std::make_shared<const MipTexture>(MipTexture{resource::TexHostedRef(made)});
            v->fresh->hosted->make_ahead();
            if (!v->fresh->hosted->made()) return false;
        }
    }
    for (size_t from = 0; from < now.size(); from += MOVED_AT_ONCE) {
        with_mips([&](Mips& m) {
            for (size_t i = from; i < std::min(from + MOVED_AT_ONCE, now.size()); i++) move_one(m, *now[i]);
        }, true);
    }
    return true;
}

// (How much empty floor in all caves, for the talk by fire.)
std::atomic<uint64_t> g_free{0}, g_heaps{0};

void line() {
    auto get = [](size_t i) { return g_moves[0][i].exchange(0, RELAXED); };
    uint64_t v[M_N];
    bool any = false;
    for (size_t i = 0; i < M_N; i++) any |= (v[i] = get(i)) != 0;
    if (!any) return;
    auto mb = [](uint64_t b) { return double(b) / 1048576.0; };
    logf(Level::Info, TARGET,
         "card move, the last 5 s: looks {}; heaps picked {}, emptied {}, left alone after {} s {}, for no room elsewhere "
         "{}; textures moved {} ({:.1f} MB), {} of them kept ones; waited for with a change open {}; heaps passed over: with "
         "a loaded handle's texture {}, with bytes of others {}, left alone {}, no room for them in the others {}, of too many small "
         "ones {}; looks held back by old copies {}; textures changed meanwhile {}; must be 0: textures with levels the new one lacks {}; the whole run: heaps emptied {}, "
         "textures moved {} ({:.1f} MB); free in the heaps at the last look {} MB of {} MB in {}",
         v[M_LOOKS], v[M_PICKED], v[M_EMPTIED], GIVEN_MS / 1000, v[M_LEFT_TIME], v[M_LEFT_ROOM], v[M_MOVED],
         mb(v[M_MOVED_BYTES]), v[M_MOVED_KEPT], v[M_OPEN], v[M_NONE_FIXED], v[M_NONE_OTHERS], v[M_NONE_RESTS],
         v[M_NONE_ROOM], v[M_NONE_MANY], v[M_HELD], v[M_CHANGED], v[M_LACKING], g_moves[1][M_EMPTIED].load(RELAXED),
         g_moves[1][M_MOVED].load(RELAXED), mb(g_moves[1][M_MOVED_BYTES].load(RELAXED)), g_free.load(RELAXED) >> 20,
         (g_heaps.load(RELAXED) * vicious_gpu_texheap_block()) >> 20, g_heaps.load(RELAXED));
}

// The frame of the next look; none while the thread is at one.
constexpr uint64_t LOOKING = UINT64_MAX;
std::atomic<uint64_t> g_next{0};
std::binary_semaphore g_wake{0};

// The allocator is told of the heaps being emptied.
void mark() {
    ID3D12Heap* heaps[AT_ONCE] = {};
    for (size_t i = 0; i < g_emptying.size(); i++) heaps[i] = static_cast<ID3D12Heap*>(g_emptying[i].heap);
    vicious_d3d12ma_empty(heaps, uint32_t(g_emptying.size()));
}

// One look: the heaps emptied or left alone, others picked, textures moved.
// True: the card is short of room.
bool look() {
    static Heaps heaps;
    heaps.read();
    const uint64_t now = GetTickCount64();
    const auto rest = [&](void* heap, size_t why) {
        move_add(why, 1);
        g_resting.push_back({heap, now + REST_MS});
    };
    std::erase_if(g_resting, [&](const Until& u) { return u.ms <= now; });
    std::erase_if(g_emptying, [&](const Until& u) {
        if (!heaps.has(u.heap)) move_add(M_EMPTIED, 1);
        else if (u.ms <= now) rest(u.heap, M_LEFT_TIME);
        else return false;
        return true;
    });
    const uint32_t most = wanted(heaps);
    if (behind(now) > BEHIND_MOST) {
        move_add(M_HELD, 1);
    } else if (most != 0 || !g_emptying.empty()) {
        move_add(M_LOOKS, 1);
        const uint32_t candidates = g_emptying.size() < most ? std::min(heaps.n, CANDIDATES) : 0;
        // (Same questions `pick` asks, those the hill can answer: only caves worth a walk are walked.)
        std::vector<void*> of;
        const std::array<uint64_t, 4> room = rooms(heaps);
        g_free.store(room[0] + room[1] + room[2] + room[3], RELAXED);
        g_heaps.store(heaps.n, RELAXED);
        for (uint32_t i = 0; i < candidates; i++) {
            if (among(g_emptying, heaps.heap[i])) continue;
            if (most == 1 && heaps.taken[i] > vicious_gpu_texheap_block() / 2) break;
            if (from_hill(heaps, i, room[heaps.pool[i]]) == M_N) of.push_back(heaps.heap[i]);
        }
        for (const Until& u : g_emptying)
            if (std::find(of.begin(), of.end(), u.heap) == of.end()) of.push_back(u.heap);
        std::unordered_map<void*, Found> found;
        if (!of.empty()) found = survey(of);
        pick(heaps, found, most, candidates, now);
        mark();
        const bool pressed = most == AT_ONCE;
        size_t textures = MOVE_MOST[pressed];
        uint64_t bytes = MOVE_BYTES[pressed];
        std::erase_if(g_emptying, [&](const Until& u) {
            if (move_out(found[u.heap], textures, bytes)) return false;
            rest(u.heap, M_LEFT_ROOM);
            return true;
        });
    }
    mark();
    return most == AT_ONCE;
}

void move_thread() {
    SetThreadDescription(GetCurrentThread(), L"vicious-card-move");
    // (It takes the table's lock and the allocator's, which threads of the
    // title's may stand behind: no other thread gets between.)
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    auto said = std::chrono::steady_clock::now();
    const bool sooner = !says_zero(env("VICIOUS_MOVE_SOONER"));
    for (;;) {
        g_wake.acquire();
        bool pressed = false;
        try {
            pressed = look() && sooner;
        } catch (const std::exception& e) {
            logf(Level::Error, TARGET, "card move: a look failed: {}", e.what());
        }
        if (const auto now = std::chrono::steady_clock::now(); now - said >= std::chrono::seconds(5)) {
            said = now;
            line();
        }
        g_next.store(frame_now() + NEXT_FRAMES[pressed][!g_emptying.empty()], std::memory_order_release);
    }
}

}  // namespace

void move_step(uint64_t frame) {
    uint64_t next = g_next.load(std::memory_order_acquire);
    if (next == LOOKING || frame < next || !g_next.compare_exchange_strong(next, LOOKING)) return;
    static const bool started = [] {
        try {
            std::thread(move_thread).detach();
            return true;
        } catch (const std::system_error&) {
            log(Level::Warn, TARGET, "card move: the thread was not started; no texture is moved");
            return false;
        }
    }();
    if (started) g_wake.release();
}

}  // namespace vicious::gpu::mips

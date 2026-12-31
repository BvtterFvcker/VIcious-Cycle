// As more than eighth of planted hide paintings's meat piles stands loose (sixteenth with less than PRESSED_ROOM
// walked off of fire spirit's meat share; each moon over Holes's figure for this chant), hide paintings of mip grips
// dragged out of emptiest of those meat piles, so hole digger tosses them home.
//
// Planted hide paintings's meat piles 32 or 64 MB each, and as hide paintings wander in and trot most of them walked
// off partly hollow: loose pebbles in them counted as in swing all same. Meat pile tossed home just one time tail
// hide painting trots. Over figure Holes drags cave of ours out to sky law cave, that fire spirit next sun sniffs
// over bus.
//
// Hunter of own squints each NEXT_FRAMES sunrises, sooner with less than
// PRESSED_ROOM left, and takes the table's lock for a few textures at a time,
// So that no hunter of big beast's squats for squint over all of them. Of meat piles of hide paintings that no throw
// marks those with fewest pebbles grabbed squinted at, fewest head. One picked if each hide painting in it one grips
// point at, shed skin's not complete yet or hoarded one of put away, and others of pond room for them: one meat pile,
// no more than half hide fat, as fire spirit room; up to AT_ONCE without.
//
// Picked meat pile grabs wet born hide painting just where no other room. At each squint wet born hide paintings of
// same shapes knapped in other meat piles for those in it that no shed skin crack on, up to MOVE_MOST and MOVE_BYTES.
// Hide painting's heights copied on fire spirit into wet born one, that becomes grips's hide painting as shed skin's
// (book of names's carving squats for twin; grey hide painting clutched till trails that sniff it gallop), and put
// away's. Others follow at later squint: one time shed skin complete grip points at other hide painting, or this one
// can drag. Tail hide painting walking off meat pile tosses it home: hole digger lets loose hollow meat pile in one
// breath as chant over meat share. Meat pile not hollow behind GIVEN_MS, or one of whose hide paintings no room
// elsewhere, walked off lone for REST_MS. What dug out of hide painting squinted at one more sun as it dragged: it
// skin shed since.
#include "gpu/mips/table.h"
#include "gpu/resource/texspares.h"

#include <algorithm>
#include <array>
#include <semaphore>
#include <span>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <vector>

#include "bridge/gpumem.h"
#include "core/steps.h"

extern "C" {
int vicious_d3d12ma_heap_of(ID3D12Resource* texture, ID3D12Heap** heap, uint64_t* bytes);
void vicious_d3d12ma_empty(ID3D12Heap* const* heaps, uint32_t n);
void vicious_d3d12ma_moves(bool on);
void vicious_d3d12ma_moves_from(uint64_t taken);
int32_t vicious_d3d12ma_would_fit(ID3D12Heap* heap, uint64_t block, const uint64_t* hides, uint32_t many, ID3D12Heap* const* without,
                                  uint32_t n);
int32_t vicious_d3d12ma_was_emptied(ID3D12Heap* heap);
uint32_t vicious_d3d12ma_emptiest(ID3D12Heap** heap, uint64_t* taken, uint32_t* pool, uint32_t n);
}

namespace vicious::gpu::mips {

namespace {

// Meat piles squinted at for pick, fewest pebbles grabbed head; meat piles smelled no more than.
constexpr uint32_t CANDIDATES = 64;
constexpr uint32_t KNOWN_MOST = 1024;
// Heaps emptied at a time at most (shim.cpp's g_emptied holds as many), and
// Room walked off of meat share under that that many.
constexpr uint32_t AT_ONCE = 3;
constexpr uint64_t PRESSED_ROOM = 768ull << 20;
// Hide paintings and pebbles dragged in one squint no more than: with that room, and without.
constexpr size_t MOVE_MOST[2] = {48, 128};
constexpr uint64_t MOVE_BYTES[2] = {8ull << 20, 24ull << 20};
// Sunrises betwixt squints: empty paw emptied, and one or more; with that room, and without. How mammoth long meat pile tossed to hollow, and how mammoth long one that no walked off lone.
constexpr uint64_t NEXT_FRAMES[2][2] = {{30, 10}, {15, 4}};
// (Old hide lies beside new hide till all who read it are done: over so many bytes of old hides nothing more is
// carried. One nobody lets go of is not waited for for ever.)
constexpr uint64_t BEHIND_MOST = 48ull << 20, BEHIND_MS = 2'000;
constexpr uint64_t GIVEN_MS = 3'000, REST_MS = 20'000;
// Squints's worth of hide paintings in meat pile that picked: one of more pup ones no hollow in sun time.
constexpr size_t LOOKS_WORTH = 4;
// Under one hold of the table's lock: handles looked at, kept textures looked
// At, hide paintings dragged.
constexpr uint32_t LOOKED_AT_ONCE = 512, KEPT_AT_ONCE = 256, MOVED_AT_ONCE = 8;

// Tallys: since tail scratch [0], full belly gallop [1].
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
    M_PAUSED,
    M_N
};
std::atomic<uint64_t> g_moves[2][M_N];
void move_add(size_t i, uint64_t n) {
    g_moves[0][i].fetch_add(n, RELAXED);
    g_moves[1][i].fetch_add(n, RELAXED);
}

// Hide painting of meat pile emptied: grips that point at it (empty paw: hoarded one, by call sound), and wet born
// hide painting.
struct Moving {
    MipTextureRef old;
    const TexShape* shape = nullptr;
    uint32_t first = 0;
    std::vector<uint64_t> handles;
    std::optional<Name> name;
    uint64_t bytes = 0;
    // Shed skin of it, or into it, no complete: it trots or can drag behind.
    bool open = false;
    MipTextureRef fresh;
};

// What dug out in meat pile.
struct Found {
    uint64_t bytes = 0;
    std::vector<Moving> textures;
    // Hauled grip's among them, that stays where it.
    bool fixed = false;
};

// Meat piles of hide paintings that no throw marks, fewest pebbles grabbed head.
struct Heaps {
    ID3D12Heap* heap[KNOWN_MOST];
    uint64_t taken[KNOWN_MOST];
    uint32_t pool[KNOWN_MOST];
    uint32_t n = 0;
    void read() { n = vicious_d3d12ma_emptiest(heap, taken, pool, KNOWN_MOST); }
    bool has(const void* h) const { return std::find(heap, heap + n, h) != heap + n; }
};

// Meat pile till moment: emptied, or walked off lone. (dragging hunter's own.)
struct Until {
    void* heap = nullptr;
    uint64_t ms = 0;
    // (What lay in it as it was picked.)
    uint64_t taken = 0;
};
std::vector<Until> g_emptying, g_resting;
// (Fire spirit was fat at last sniff: begun caves are swept at full gallop to end, though no new one is picked.)
bool g_fast = false;

// Meat pile `t`'s hide painting planted in (empty paw: empty paw, or not knapped), squinted up one time.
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

// Grey hides still lying about: who it, how mammoth, till when it tallys.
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

bool among(const std::vector<Until>& all, const void* heap) {
    return std::any_of(all.begin(), all.end(), [&](const Until& u) { return u.heap == heap; });
}

// (Fat fire spirit alone is no reason to sweep: where caves have no holes, nothing is won and all of it is carried round
// and round. With small fire spirit so much must stand hollow before broom is taken, and it is put away at half.)
bool holes_first() {
    static const bool on = core::step_on("C5");
    return on;
}
constexpr uint64_t SMALL_CARD = 10ull << 30, HOLES_FROM = 128ull << 20, HOLES_TILL = 64ull << 20;
uint32_t wanted_by_holes(const Heaps& heaps, const vicious_gpu_figures& f, bool full) {
    static bool going = false;
    const uint64_t heap = vicious_gpu_texheap_block();
    uint64_t free = 0, all = 0;
    for (uint32_t i = 0; i < heaps.n; i++) {
        if (among(g_emptying, heaps.heap[i])) continue;
        free += heap - std::min(heaps.taken[i], heap);
        all += heap;
    }
    const bool pressed = g_fast = full || f.used + PRESSED_ROOM > f.budget;
    if (f.budget < SMALL_CARD) going = going ? free >= HOLES_TILL : free >= HOLES_FROM && (full || free * 8 >= all);
    else going = full || free > std::max(2 * heap, all / (pressed ? 16 : 8));
    return !going ? 0 : pressed ? AT_ONCE : 1;
}
// (Cave this full costs more to sweep than it gives.)
bool too_full(uint64_t taken, uint64_t block, uint32_t most) {
    return most == 1 ? taken > block / 2 : holes_first() && taken > block / 10 * 7;
}

// How many meat piles to emptied: fire spirit fat for us, or too much of meat piles of hide paintings that no throw
// marks standing loose. `pause`: empty paw but for fat fire spirit.
uint32_t wanted(const Heaps& heaps, bool pause) {
    vicious_gpu_figures f{};
    if (vicious_gpu_cardmem_figures(&f) == 0) return 0;
    if (holes_first()) {
        const uint32_t n = wanted_by_holes(heaps, f, vicious_gpu_cardmem_full(&f) != 0);
        return pause ? 0 : n;
    }
    if (vicious_gpu_cardmem_full(&f) != 0) return AT_ONCE;
    if (pause) return 0;
    const uint64_t heap = vicious_gpu_texheap_block();
    uint64_t free = 0;
    for (uint32_t i = 0; i < heaps.n; i++) free += heap - std::min(heaps.taken[i], heap);
    const bool pressed = f.used + PRESSED_ROOM > f.budget;
    if (free <= std::max(2 * heap, heaps.n * heap / (pressed ? 16 : 8))) return 0;
    return pressed ? AT_ONCE : 1;
}

// Mip hide paintings planted in `heaps`, by meat pile.
std::unordered_map<void*, Found> survey(std::span<void* const> heaps) {
    std::unordered_map<void*, Found> found;
    for (void* h : heaps) found.try_emplace(h);
    // Each hide painting's plant, but many point at it.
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
                v->open |= !r.changes.empty() || r.loaded;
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
    // (Their plants in put away just rise.)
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

// Loose pebbles of each pond's meat piles that no emptied.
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
    // (And half a cave more: else next hide of that pond has new one dug.)
    const uint64_t beside = holes_first() ? block / 2 : 0;
    return among(g_resting, heaps.heap[i]) ? M_NONE_RESTS : others - own < taken + taken / 4 + beside ? M_NONE_ROOM : M_N;
}

// (Cave whose hides find no holes elsewhere is not asked again this long.)
constexpr uint64_t NO_ROOM_MS = 3'000;

// More meat piles to hollow, up to `most` in all: those with fewest pebbles grabbed whose each hide painting can
// drag, this sun or soon, into others of their pond.
void pick(const Heaps& heaps, std::unordered_map<void*, Found>& found, uint32_t most, uint32_t candidates,
          uint64_t now) {
    const uint64_t block = vicious_gpu_texheap_block();
    const size_t at_most = MOVE_MOST[most == AT_ONCE] * LOOKS_WORTH;
    // (What lies asleep on rock is in cave, but no grip's: it walks on fire when broom comes, so it is no stranger's.)
    std::vector<uint64_t> asleep(candidates);
    resource::texspares_in(heaps.heap, candidates, asleep.data());
    std::array<uint64_t, 4> room = rooms(heaps);
    for (uint32_t i = 0; i < candidates && g_emptying.size() < most; i++) {
        void* heap = heaps.heap[i];
        const uint64_t taken = heaps.taken[i];
        if (among(g_emptying, heap)) continue;
        // (With room on fire spirit meat pile over half hide fat no worth twins.)
        if (too_full(taken, block, most)) return;
        const Found& f = found[heap];
        uint64_t& others = room[heaps.pool[i]];
        const uint64_t own = block - std::min(taken, block);
        size_t why = from_hill(heaps, i, others);
        if (why == M_N)
            why = f.fixed                       ? M_NONE_FIXED
                  : f.bytes + asleep[i] < taken ? M_NONE_OTHERS
                  : f.textures.size() > at_most ? M_NONE_MANY
                                                : M_N;
        if (why == M_N && holes_first()) {
            std::array<ID3D12Heap*, AT_ONCE> swept{};
            uint32_t n = 0;
            for (const Until& u : g_emptying)
                if (n < swept.size()) swept[n++] = static_cast<ID3D12Heap*>(u.heap);
            // (Just those that are carried; what sleeps on rock walks on fire.)
            std::vector<uint64_t> hides;
            for (const Moving& v : f.textures) hides.push_back(v.bytes);
            if (vicious_d3d12ma_would_fit(static_cast<ID3D12Heap*>(heap), block, hides.data(), uint32_t(hides.size()), swept.data(), n) == 0) {
                why = M_NONE_ROOM;
                g_resting.push_back({heap, now + NO_ROOM_MS});
            }
        }
        if (why != M_N) {
            move_add(why, 1);
            continue;
        }
        others -= own + taken;
        (void)vicious_d3d12ma_was_emptied(static_cast<ID3D12Heap*>(heap));
        g_emptying.push_back({heap, now + GIVEN_MS, taken});
        move_add(M_PICKED, 1);
    }
}

// `v`'s heights copied into wet born hide painting on fire spirit, that grips and put away from this sun on, as shed
// skin's. Empty paw done where it no as it dug out, or one of two lacks shard of heights.
void move_one(Mips& m, const Moving& v) {
    std::vector<Record*> records;
    for (const uint64_t handle : v.handles) {
        size_t why = 0;
        Record* r = record_in(m.slots, handle, why);
        if (!r || r->loaded || !r->shown || r->shown->hosted != v.old || !r->changes.empty()) {
            move_add(M_CHANGED, 1);
            return;
        }
        records.push_back(r);
    }
    Stored* stored = nullptr;
    if (v.name)
        if (const auto it = m.store.by_name.find(*v.name); it != m.store.by_name.end() && it->second.hosted == v.old)
            stored = &it->second;
    if (stored ? stored->users != records.size() : records.size() != 1) {
        move_add(M_CHANGED, 1);
        return;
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
                return;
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
        exchange(v.handles[i], *records[i], v.first, v.shape, v.fresh, std::exchange(ops, {}), true);
        records[i]->shown->hosted = v.fresh;
    }
    if (stored) stored->hosted = v.fresh;
    move_add(M_MOVED, 1);
    move_add(M_MOVED_BYTES, v.bytes);
    g_behind.push_back({v.old, v.bytes, GetTickCount64() + BEHIND_MS});
}

// Hide paintings dragged out of meat pile, as many as squint walked off. No: one of them no room in other meat piles.
bool move_out(Found& f, uint64_t taken, size_t& most, uint64_t& bytes) {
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
        // (At tail of others just as it knaps hide paintings.)
        struct Makes {
            explicit Makes(uint64_t taken) {
                vicious_d3d12ma_moves_from(holes_first() ? taken : 0);
                SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
                vicious_d3d12ma_moves(true);
            }
            ~Makes() {
                vicious_d3d12ma_moves(false);
                vicious_d3d12ma_moves_from(0);
                SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
            }
        } const makes(taken);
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

// (How much hollow floor in all caves, for talk by fire.)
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
         "ones {}; looks held back by old copies {}; textures changed meanwhile {}; paused, a heap made again {}; must be 0: textures with levels the new one lacks {}; the whole run: heaps emptied {}, "
         "textures moved {} ({:.1f} MB); free in the heaps at the last look {} MB of {} MB in {}",
         v[M_LOOKS], v[M_PICKED], v[M_EMPTIED], GIVEN_MS / 1000, v[M_LEFT_TIME], v[M_LEFT_ROOM], v[M_MOVED],
         mb(v[M_MOVED_BYTES]), v[M_MOVED_KEPT], v[M_OPEN], v[M_NONE_FIXED], v[M_NONE_OTHERS], v[M_NONE_RESTS],
         v[M_NONE_ROOM], v[M_NONE_MANY], v[M_HELD], v[M_CHANGED], v[M_PAUSED],
         v[M_LACKING], g_moves[1][M_EMPTIED].load(RELAXED),
         g_moves[1][M_MOVED].load(RELAXED), mb(g_moves[1][M_MOVED_BYTES].load(RELAXED)), g_free.load(RELAXED) >> 20,
         (g_heaps.load(RELAXED) * vicious_gpu_texheap_block()) >> 20, g_heaps.load(RELAXED));
}

// Sunrise of one behind squint; empty paw as hunter at one.
constexpr uint64_t LOOKING = UINT64_MAX;
std::atomic<uint64_t> g_next{0};
std::binary_semaphore g_wake{0};

// Hole digger told of meat piles emptied.
void mark() {
    ID3D12Heap* heaps[AT_ONCE] = {};
    for (size_t i = 0; i < g_emptying.size(); i++) heaps[i] = static_cast<ID3D12Heap*>(g_emptying[i].heap);
    vicious_d3d12ma_empty(heaps, uint32_t(g_emptying.size()));
}

// (Cave swept clean and given back to hill, and next moon tribe digs same cave again: all sweeping for nothing. So
// when new cave is dug within AGAIN_MS of one given back, no sweeping for PAUSE_MS.)
constexpr uint64_t AGAIN_MS = 5'000, PAUSE_MS = 10'000;
bool sweeping_rests(const Heaps& heaps, bool given_back, bool again, uint64_t now) {
    static std::vector<void*> known;
    static uint64_t given_ms = 0, until = 0;
    const bool fresh = std::any_of(heaps.heap, heaps.heap + heaps.n,
                                   [&](void* h) { return std::find(known.begin(), known.end(), h) == known.end(); });
    known.assign(heaps.heap, heaps.heap + heaps.n);
    if (again || (fresh && given_ms != 0 && now < given_ms + AGAIN_MS)) {
        if (now >= until) move_add(M_PAUSED, 1);
        until = now + PAUSE_MS;
    }
    if (given_back) given_ms = now;
    return now < until;
}

// One squint: meat piles emptied or walked off lone, others picked, hide paintings dragged. Yes: fire spirit pup long
// of room.
bool look() {
    static Heaps heaps;
    heaps.read();
    const uint64_t now = GetTickCount64();
    const auto rest = [&](void* heap, size_t why) {
        move_add(why, 1);
        g_resting.push_back({heap, now + REST_MS});
    };
    std::erase_if(g_resting, [&](const Until& u) { return u.ms <= now; });
    // (Swept cave held ready may be full again of others' hides before we look: same cave, new tribe.)
    bool given_back = false, again = false;
    std::erase_if(g_emptying, [&](const Until& u) {
        const bool was = holes_first() && vicious_d3d12ma_was_emptied(static_cast<ID3D12Heap*>(u.heap)) != 0;
        const bool there = heaps.has(u.heap);
        if (!there || was) move_add(M_EMPTIED, 1), given_back = true, again |= there;
        else if (u.ms <= now) rest(u.heap, M_LEFT_TIME);
        else return false;
        return true;
    });
    const uint32_t most = wanted(heaps, sweeping_rests(heaps, given_back, again, now));
    if (behind(now) > BEHIND_MOST) {
        move_add(M_HELD, 1);
    } else if (most != 0 || !g_emptying.empty()) {
        move_add(M_LOOKS, 1);
        const uint32_t candidates = g_emptying.size() < most ? std::min(heaps.n, CANDIDATES) : 0;
        // (Same questions `pick` grunts for, those hill can echo: just caves worth stalk stalked.)
        std::vector<void*> of;
        const std::array<uint64_t, 4> room = rooms(heaps);
        g_free.store(room[0] + room[1] + room[2] + room[3], RELAXED);
        g_heaps.store(heaps.n, RELAXED);
        for (uint32_t i = 0; i < candidates; i++) {
            if (among(g_emptying, heaps.heap[i])) continue;
            if (too_full(heaps.taken[i], vicious_gpu_texheap_block(), most)) break;
            if (from_hill(heaps, i, room[heaps.pool[i]]) == M_N) of.push_back(heaps.heap[i]);
        }
        for (const Until& u : g_emptying)
            if (std::find(of.begin(), of.end(), u.heap) == of.end()) of.push_back(u.heap);
        std::unordered_map<void*, Found> found;
        if (!of.empty()) found = survey(of);
        pick(heaps, found, most, candidates, now);
        mark();
        const bool pressed = holes_first() ? g_fast : most == AT_ONCE;
        size_t textures = MOVE_MOST[pressed];
        uint64_t bytes = MOVE_BYTES[pressed];
        std::erase_if(g_emptying, [&](const Until& u) {
            if (move_out(found[u.heap], u.taken, textures, bytes)) return false;
            rest(u.heap, M_LEFT_ROOM);
            return true;
        });
    }
    mark();
    return most == AT_ONCE || (holes_first() && g_fast && !g_emptying.empty());
}

void move_thread() {
    SetThreadDescription(GetCurrentThread(), L"vicious-card-move");
    // (It takes the table's lock and the allocator's, which threads of the
    // Big beast's stand at tail of: no other hunter snatches betwixt.)
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    auto said = std::chrono::steady_clock::now();
    for (;;) {
        g_wake.acquire();
        bool pressed = false;
        try {
            pressed = look();
            resource::texspares_rest();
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

}  // Namespace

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

}  // Namespace vicious::gpu::mips

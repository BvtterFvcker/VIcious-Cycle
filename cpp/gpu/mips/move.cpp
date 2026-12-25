// While the card's memory in use is over Windows' figure for this program, or
// over what the player lets it take with two heaps' worth of room or more
// standing free in the textures' heaps, the textures of the mip handles are
// moved out of the emptiest heap of the placed textures, so the allocator gives
// that heap back.
//
// Over that figure Windows moves memory of ours out to system memory, which
// the card then reads over the bus. The placed textures' heaps are 32 or 64 MB
// each, and as textures come and go most of them are left partly empty: the
// free bytes in them are counted as in use all the same. A heap is given
// back only once its last texture goes.
//
// A thread of its own looks every NEXT_FRAMES frames, and takes the table's
// lock for a few textures at a time, so that no thread of the title's waits
// for a look over all of them. While over: the heaps of the textures that are no targets
// with the fewest bytes taken are looked at, fewest first. One whose every
// texture is the shown texture of a single handle with no change open, or a
// kept texture of the store no handle shows, is picked, and for each handle
// a new texture of the same shape is made on a worker. Once they are made,
// each that lies in another heap that was there before is moved (for the
// others the allocator had no room elsewhere: they stay, and the heap is left
// alone for a while); with every one of them moved, the heap's kept textures
// are dropped. A handle's levels are copied on the card from its
// texture to the new one, and the new one becomes the handle's texture as
// a change's does (the registry's entry waits for the copy; the old
// texture is held until the lists that read it have run). The store's
// entry of the texture, if it has one, names the new texture. The last
// texture leaving the heap gives it back: the allocator frees an empty
// heap at once while the program is over its budget.
//
// A heap at a time, at most MOVE_MOST textures (a heap of more takes several
// moves), half a second apart at 60 frames a second. What was found of a
// texture is looked at again as it is moved: it may have changed since.
#include "gpu/mips/table.h"

#include <algorithm>
#include <format>
#include <semaphore>
#include <span>
#include <system_error>
#include <thread>

#include "bridge/gpumem.h"

extern "C" {
int vicious_d3d12ma_heap_of(ID3D12Resource* texture, ID3D12Heap** heap, uint64_t* bytes);
void vicious_d3d12ma_empty(ID3D12Heap* heap);
uint32_t vicious_d3d12ma_emptiest(ID3D12Heap** heap, uint64_t* taken, uint32_t n);
}

namespace vicious::gpu::mips {

namespace {

// Heaps looked at for a pick, fewest bytes taken first; heaps known at most.
constexpr uint32_t CANDIDATES = 16;
constexpr uint32_t KNOWN_MOST = 1024;
// Textures moved out of one heap at most.
constexpr size_t MOVE_MOST = 256;
// Frames between looks; frames a heap is left alone once a texture of it
// found no room elsewhere.
constexpr uint64_t NEXT_FRAMES = 30, COOL_FRAMES = 300;
// Under one hold of the table's lock: handles looked at, kept textures looked
// at, textures moved, kept textures dropped.
constexpr uint32_t LOOKED_AT_ONCE = 512, KEPT_AT_ONCE = 256, MOVED_AT_ONCE = 8, DROPPED_AT_ONCE = 16;

// The room that may stand free in all the heaps before one is emptied for the
// player's figure.
constexpr uint64_t FREE_MOST = 128ull << 20;

// The counts: since the last line [0], the whole run [1].
enum : size_t {
    M_OVER = 0,
    M_PICKED,
    M_EMPTIED,
    M_MOVED,
    M_MOVED_BYTES,
    M_KEPT_DROPPED,
    M_KEPT_DROPPED_BYTES,
    M_NONE_WHOLE,
    M_NONE_OPEN,
    M_NONE_OTHERS,
    M_NONE_PAUSED,
    M_ELSEWHERE,
    M_LATE,
    M_UNMADE,
    M_CHANGED,
    M_LACKING,
    M_N
};
std::atomic<uint64_t> g_moves[2][M_N];
void move_add(size_t i, uint64_t n) {
    g_moves[0][i].fetch_add(n, RELAXED);
    g_moves[1][i].fetch_add(n, RELAXED);
}

// A handle whose texture is moved: its texture then, and the new one.
struct Moving {
    uint64_t handle = 0;
    MipTextureRef old;
    const TexShape* shape = nullptr;
    MipTextureRef fresh;
};

// A heap to be emptied, as it was picked.
struct Move {
    void* heap = nullptr;
    // The heaps there were.
    std::vector<void*> known;
    std::vector<Moving> moving;
    // Whether `moving` is all of them that a handle shows.
    bool whole = true;
    // Its kept textures (their place in the store), dropped once the others
    // have left it; none while more than MOVE_MOST are in it.
    std::vector<uint64_t> kept;
};

// Heaps left alone until a frame: a texture of theirs found no room. (The
// moving thread's own.)
std::vector<std::pair<void*, uint64_t>> g_paused;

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

// The bytes free in the heaps of the textures that are no targets.
uint64_t standing_free() {
    static ID3D12Heap* heaps[KNOWN_MOST];
    static uint64_t taken[KNOWN_MOST];
    const uint32_t n = vicious_d3d12ma_emptiest(heaps, taken, KNOWN_MOST);
    const uint64_t heap = vicious_gpu_texheap_block();
    uint64_t bytes = 0;
    for (uint32_t i = 0; i < n; i++) bytes += heap - std::min(taken[i], heap);
    return bytes;
}

// Whether a heap is to be given back: the card full for us, or over the
// textures' line with FREE_MOST or more standing free.
bool wanted() {
    vicious_gpu_figures f{};
    if (vicious_gpu_cardmem_figures(&f) == 0) return false;
    if (vicious_gpu_cardmem_full(&f) != 0) return true;
    return f.used > vicious_gpu_cardmem_target(&f) && standing_free() > FREE_MOST;
}

bool paused(void* heap, uint64_t frame) {
    std::erase_if(g_paused, [&](const auto& p) { return p.second <= frame; });
    return std::any_of(g_paused.begin(), g_paused.end(), [&](const auto& p) { return p.first == heap; });
}

// The kept textures of `since` still in `heap` leave the store.
void drop_kept(void* heap, std::span<const uint64_t> since) {
    for (size_t from = 0; from < since.size(); from += DROPPED_AT_ONCE) {
        with_mips([&](Mips& m) {
            for (const uint64_t s : since.subspan(from, std::min<size_t>(DROPPED_AT_ONCE, since.size() - from))) {
                auto k = m.store.kept.find(s);
                if (k == m.store.kept.end()) continue;
                auto it = m.store.by_name.find(k->second);
                uint64_t in = 0;
                if (it == m.store.by_name.end() || !it->second.hosted || heap_of(*it->second.hosted, in) != heap) continue;
                if (auto bytes = m.store.drop_at(s, frame_now())) {
                    move_add(M_KEPT_DROPPED, 1);
                    move_add(M_KEPT_DROPPED_BYTES, *bytes);
                }
            }
        }, true);
    }
}

// Whether `r` (a mip handle's record) shows a texture only it holds, with
// no change open: its texture can be moved.
bool movable(const Store& store, const Record& r) {
    if (r.loaded || !r.shown || !r.shown->hosted || !r.shown->shape || !r.changes.empty()) return false;
    if (!r.shown_name) return true;
    auto it = store.by_name.find(*r.shown_name);
    if (it == store.by_name.end() || it->second.hosted != r.shown->hosted) return true;
    return it->second.users == 1;
}

// `handle`'s texture is `fresh` from now on: its levels copied into it on
// the card, then shown as a change's texture is. False (nothing done): a
// piece of its levels is not in one of the two.
bool move_shown(Store& store, uint64_t handle, Record& r, const MipTextureRef& fresh) {
    const Shown shown = *r.shown;
    const TexShape* shape = shown.shape;
    const vicious_tex_layout_t& layout = shape->layout.l();
    const uint32_t slices = layout.desc.dimension == 2 ? 1 : layout.slices;
    std::vector<std::pair<uint32_t, uint32_t>> subresources;
    for (uint32_t level = shown.first; level < layout.desc.mips; level++) {
        for (uint32_t slice = 0; slice < slices; slice++) {
            const auto from = subresource(*shape, *shown.hosted, level, slice);
            const auto to = subresource(*shape, *fresh, level, slice);
            if (!from || !to) return false;
            subresources.emplace_back(*from, *to);
        }
    }
    std::vector<QueuedOp> ops;
    if (!subresources.empty()) {
        QueuedOp op;
        op.kind = OpKind::Copy;
        op.from = shown.hosted;
        op.into = fresh;
        op.subresources = std::move(subresources);
        ops.push_back(std::move(op));
    }
    exchange(handle, r, shown.first, shape, fresh, std::move(ops));
    if (r.shown_name) {
        auto it = store.by_name.find(*r.shown_name);
        if (it != store.by_name.end() && it->second.hosted == shown.hosted) it->second.hosted = fresh;
    }
    r.shown->hosted = fresh;
    return true;
}

// Moves the textures of `move`, whose new ones were asked for.
void finish(const Move& move) {
    size_t moved = 0;
    for (size_t from = 0; from < move.moving.size(); from += MOVED_AT_ONCE) {
        with_mips([&](Mips& m) {
            for (size_t i = from; i < std::min(from + MOVED_AT_ONCE, move.moving.size()); i++) {
                const Moving& v = move.moving[i];
                if (v.fresh->hosted->unmade()) {
                    move_add(M_UNMADE, 1);
                    continue;
                }
                if (v.fresh->hosted->not_made_yet()) {
                    move_add(M_LATE, 1);
                    continue;
                }
                uint64_t bytes = 0;
                void* heap = heap_of(*v.fresh, bytes);
                if (!heap || heap == move.heap || std::find(move.known.begin(), move.known.end(), heap) == move.known.end()) {
                    move_add(M_ELSEWHERE, 1);
                    continue;
                }
                size_t why = 0;
                Record* r = record_in(m.slots, v.handle, why);
                if (!r || !r->shown || r->shown->hosted != v.old || !movable(m.store, *r)) {
                    move_add(M_CHANGED, 1);
                    continue;
                }
                if (!move_shown(m.store, v.handle, *r, v.fresh)) {
                    move_add(M_LACKING, 1);
                    continue;
                }
                moved++;
                move_add(M_MOVED, 1);
                move_add(M_MOVED_BYTES, v.old->heap_bytes);
            }
        }, true);
    }
    if (moved == move.moving.size()) {
        drop_kept(move.heap, move.kept);
        if (move.whole) move_add(M_EMPTIED, 1);
    } else {
        g_paused.emplace_back(move.heap, frame_now() + COOL_FRAMES);
    }
}

// A heap to empty, with the textures to move out of it and their new ones
// (described, not made yet); none if there is none whose textures can all go.
std::optional<Move> pick() {
    static ID3D12Heap* heaps[KNOWN_MOST];
    static uint64_t taken[KNOWN_MOST];
    const uint32_t n = vicious_d3d12ma_emptiest(heaps, taken, KNOWN_MOST);
    if (n == 0) return std::nullopt;
    const uint32_t c = std::min(n, CANDIDATES);
    // Per candidate: the bytes found, the textures that can move, the kept
    // textures that can go, whether all found can.
    struct Found {
        uint64_t bytes = 0;
        std::vector<Moving> moving;
        std::vector<uint64_t> kept;
        bool whole = true;
        // More of them than one move takes.
        bool more = false;
    };
    std::vector<Found> found(c);
    auto slot = [&](void* heap) -> Found* {
        for (uint32_t i = 0; i < c; i++)
            if (heaps[i] == heap) return &found[i];
        return nullptr;
    };
    auto look = [&](const Mips& m, uint32_t index) {
        const Slot& s = m.slots[index];
        if (!s.record) return;
        const Record& r = *s.record;
        if (r.shown && r.shown->hosted) {
            uint64_t bytes = 0;
            if (Found* f = slot(heap_of(*r.shown->hosted, bytes))) {
                f->bytes += bytes;
                if (!movable(m.store, r)) f->whole = false;
                else if (f->moving.size() < MOVE_MOST)
                    f->moving.push_back(Moving{handle_of(index, s.generation), r.shown->hosted, r.shown->shape, nullptr});
                else f->more = true;
            }
        }
        for (const Change& ch : r.changes) {
            uint64_t bytes = 0;
            if (ch.hosted && !ch.found)
                if (Found* f = slot(heap_of(*ch.hosted, bytes))) f->whole = false;
        }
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
                 uint64_t bytes = 0;
                 if (Found* f = slot(heap_of(*s->second.hosted, bytes))) {
                     f->bytes += bytes;
                     f->kept.push_back(since);
                 }
             }
             return it != m.store.kept.end();
         }, true);) {
    }
    // A texture shown by several handles was counted once per handle: such
    // a heap is not whole (`movable`), and its sum is not compared.
    for (uint32_t i = 0; i < c; i++) {
        Found& f = found[i];
        const size_t why = !f.whole                                                       ? M_NONE_OPEN
                           : f.bytes != taken[i] || (f.moving.empty() && f.kept.empty()) ? M_NONE_OTHERS
                           : paused(heaps[i], frame_now())                               ? M_NONE_PAUSED
                                                                                         : M_N;
        if (why != M_N) {
            move_add(why, 1);
            continue;
        }
        move_add(M_PICKED, 1);
        Move move;
        move.heap = heaps[i];
        move.known.assign(heaps, heaps + n);
        move.whole = !f.more;
        if (!f.more) move.kept = std::move(f.kept);
        move.moving = std::move(f.moving);
        for (Moving& v : move.moving) {
            resource::TexHosted* made = resource::TexHosted::make(*v.shape, resource::TEX_MIP_HANDLE, false);
            if (!made) return std::nullopt;
            v.fresh = std::make_shared<const MipTexture>(MipTexture{resource::TexHostedRef(made)});
        }
        return move;
    }
    move_add(M_NONE_WHOLE, 1);
    return std::nullopt;
}

void line() {
    auto get = [](size_t i) { return g_moves[0][i].exchange(0, RELAXED); };
    uint64_t v[M_N];
    bool any = false;
    for (size_t i = 0; i < M_N; i++) any |= (v[i] = get(i)) != 0;
    if (!any) return;
    auto mb = [](uint64_t b) { return double(b) / 1048576.0; };
    logf(Level::Info, TARGET,
         "card move, the last 5 s: looks for a heap to give back {}; heaps picked {}, emptied {}; "
         "textures moved {} ({:.1f} MB), kept textures dropped {} ({:.1f} MB); looks with no heap whose textures can "
         "all move {} (heaps passed over: with a change open or a texture of several handles {}, with bytes of others {}, "
         "left alone for a while {}); textures that stayed: the new one in the heap being emptied or a new heap {}, not made in time {}, "
         "not made {}; textures whose handle changed meanwhile {}; must be 0: textures with levels the new one lacks {}; "
         "the whole run: heaps emptied {}, textures moved {} ({:.1f} MB)",
         v[M_OVER], v[M_PICKED], v[M_EMPTIED], v[M_MOVED], mb(v[M_MOVED_BYTES]), v[M_KEPT_DROPPED],
         mb(v[M_KEPT_DROPPED_BYTES]), v[M_NONE_WHOLE], v[M_NONE_OPEN], v[M_NONE_OTHERS], v[M_NONE_PAUSED], v[M_ELSEWHERE], v[M_LATE], v[M_UNMADE], v[M_CHANGED],
         v[M_LACKING], g_moves[1][M_EMPTIED].load(RELAXED), g_moves[1][M_MOVED].load(RELAXED),
         mb(g_moves[1][M_MOVED_BYTES].load(RELAXED)));
}

}  // namespace

namespace {

// The frame of the next look; none while the thread is at one.
constexpr uint64_t LOOKING = UINT64_MAX;
std::atomic<uint64_t> g_next{0};
std::binary_semaphore g_wake{0};

// One look: a heap picked, its new textures made and shown.
void look() {
    if (!wanted()) return;
    move_add(M_OVER, 1);
    const std::optional<Move> move = pick();
    if (!move) return;
    // (Behind the others only while it makes textures.)
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    struct Emptying {
        explicit Emptying(void* heap) { vicious_d3d12ma_empty(static_cast<ID3D12Heap*>(heap)); }
        ~Emptying() { vicious_d3d12ma_empty(nullptr); }
    } const emptying(move->heap);
    for (const Moving& v : move->moving) v.fresh->hosted->make_ahead();
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    finish(*move);
}

void move_thread() {
    SetThreadDescription(GetCurrentThread(), L"vicious-card-move");
    // (It takes the table's lock and the allocator's, which threads of the
    // title's may stand behind: no other thread gets between.)
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    auto said = std::chrono::steady_clock::now();
    for (;;) {
        g_wake.acquire();
        try {
            look();
        } catch (const std::exception& e) {
            logf(Level::Error, TARGET, "card move: a look failed: {}", e.what());
        }
        if (const auto now = std::chrono::steady_clock::now(); now - said >= std::chrono::seconds(5)) {
            said = now;
            line();
        }
        g_next.store(frame_now() + NEXT_FRAMES, std::memory_order_release);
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

// VICIOUS_CARD_MOVE (on unless `0`): while the card's memory in use is over
// Windows' figure for this program, the textures of the mip handles are
// moved out of the emptiest heap of the placed textures, so the allocator
// gives that heap back.
//
// Over that figure Windows moves memory of ours out to system memory, which
// the card then reads over the bus. The placed textures' heaps are 64 MB
// each, and as textures come and go most of them are left partly empty: the
// free bytes in them are counted as in use all the same. A heap is given
// back only once its last texture goes.
//
// Once a frame, while over: the heaps of the textures that are no targets
// with the fewest bytes taken are looked at, fewest first. One whose every
// texture is the shown texture of a single handle with no change open, or a
// kept texture of the store no handle shows, is picked: its kept textures
// are dropped, and for each handle a new texture of the same shape is made
// on a worker. Once all are made, each must lie in another heap that was
// there before (else the allocator had no room elsewhere and the move is
// called off). Then each handle's levels are copied on the card from its
// texture to the new one, and the new one becomes the handle's texture as
// a change's does (the registry's entry waits for the copy; the old
// texture is held until the lists that read it have run). The store's
// entry of the texture, if it has one, names the new texture. The last
// texture leaving the heap gives it back: the allocator frees an empty
// heap at once while the program is over its budget.
//
// A heap at a time, at most MOVE_MOST textures, one second apart; ten
// seconds after a move called off.
#include "gpu/mips/table.h"

#include <algorithm>
#include <condition_variable>
#include <format>
#include <thread>

#include "bridge/gpumem.h"

extern "C" {
int vicious_d3d12ma_heap_of(ID3D12Resource* texture, ID3D12Heap** heap, uint64_t* bytes);
uint32_t vicious_d3d12ma_emptiest(ID3D12Heap** heap, uint64_t* taken, uint32_t n);
}

namespace vicious::gpu::mips {

namespace {

// Heaps looked at for a pick, fewest bytes taken first; heaps known at most.
constexpr uint32_t CANDIDATES = 8;
constexpr uint32_t KNOWN_MOST = 1024;
// Textures moved out of one heap at most.
constexpr size_t MOVE_MOST = 256;
// Frames a move waits for its new textures; frames between picks; frames
// after a move called off.
constexpr uint64_t WAIT_FRAMES = 90, NEXT_FRAMES = 30, COOL_FRAMES = 300;

bool move_on() {
    static const bool on = [] {
        const bool v = env("VICIOUS_CARD_MOVE") != "0";
        logf(Level::Info, TARGET,
             "card memory over Windows' figure (VICIOUS_CARD_MOVE): the textures of the emptiest heap of placed "
             "textures moved to the others, so the heap is given back; a line every 5 s on={}",
             v);
        return v;
    }();
    return on;
}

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
    MipTextureRef fresh;
};

// The move under way (under the table's lock).
struct MoveState {
    // The heap being emptied, and the heaps there were when it was picked.
    void* heap = nullptr;
    std::vector<void*> known;
    std::vector<Moving> moving;
    // The frame its textures were asked for; no pick before `next`.
    uint64_t began = 0;
    uint64_t next = 0;
    uint64_t frame = UINT64_MAX;
    std::chrono::steady_clock::time_point said{};
};
MoveState g_state;

// The new textures are made on a worker, not on the submitting thread.
std::mutex g_make_lock;
std::condition_variable g_make_cv;
std::vector<MipTextureRef> g_make_jobs;
bool g_make_started = false, g_make_ok = false;

void make_worker() {
    SetThreadDescription(GetCurrentThread(), L"vicious-card-move");
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    for (;;) {
        std::vector<MipTextureRef> jobs;
        {
            std::unique_lock hold(g_make_lock);
            g_make_cv.wait(hold, [] { return !g_make_jobs.empty(); });
            jobs.swap(g_make_jobs);
        }
        for (const MipTextureRef& j : jobs) j->hosted->make_ahead();
    }
}

bool make_on_worker(std::vector<MipTextureRef> jobs) {
    {
        std::lock_guard hold(g_make_lock);
        if (!g_make_started) {
            g_make_started = true;
            try {
                std::thread(make_worker).detach();
                g_make_ok = true;
            } catch (...) {
                log(Level::Warn, TARGET, "VICIOUS_CARD_MOVE: the worker was not started; no texture is moved");
            }
        }
        if (!g_make_ok) return false;
        for (MipTextureRef& j : jobs) g_make_jobs.push_back(std::move(j));
    }
    g_make_cv.notify_one();
    return true;
}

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

bool over_system() {
    vicious_gpu_figures f{};
    return vicious_gpu_cardmem_figures(&f) != 0 && f.system != 0 && f.used > f.system;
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

void call_off(uint64_t frame, size_t why) {
    move_add(why, 1);
    g_state.moving.clear();
    g_state.known.clear();
    g_state.heap = nullptr;
    g_state.next = frame + COOL_FRAMES;
}

// The move under way: on once every new texture is made.
void finish(Mips& m, uint64_t frame) {
    for (const Moving& v : g_state.moving) {
        if (v.fresh->hosted->unmade()) return call_off(frame, M_UNMADE);
        if (v.fresh->hosted->not_made_yet()) {
            if (frame - g_state.began > WAIT_FRAMES) call_off(frame, M_LATE);
            return;
        }
    }
    for (const Moving& v : g_state.moving) {
        uint64_t bytes = 0;
        void* heap = heap_of(*v.fresh, bytes);
        if (!heap || heap == g_state.heap ||
            std::find(g_state.known.begin(), g_state.known.end(), heap) == g_state.known.end())
            return call_off(frame, M_ELSEWHERE);
    }
    size_t moved = 0;
    for (const Moving& v : g_state.moving) {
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
    if (moved == g_state.moving.size()) move_add(M_EMPTIED, 1);
    g_state.moving.clear();
    g_state.known.clear();
    g_state.heap = nullptr;
    g_state.next = frame + NEXT_FRAMES;
}

// A heap to empty, and its textures' new textures asked for.
void pick(Mips& m, uint64_t frame) {
    static ID3D12Heap* heaps[KNOWN_MOST];
    static uint64_t taken[KNOWN_MOST];
    const uint32_t n = vicious_d3d12ma_emptiest(heaps, taken, KNOWN_MOST);
    g_state.next = frame + NEXT_FRAMES;
    if (n == 0) return;
    const uint32_t c = std::min(n, CANDIDATES);
    // Per candidate: the bytes found, the handles that can move, the kept
    // textures that can go, whether all found can.
    struct Found {
        uint64_t bytes = 0;
        std::vector<uint64_t> handles;
        std::vector<uint64_t> kept;
        bool whole = true;
    };
    std::vector<Found> found(c);
    auto slot = [&](void* heap) -> Found* {
        for (uint32_t i = 0; i < c; i++)
            if (heaps[i] == heap) return &found[i];
        return nullptr;
    };
    for (uint32_t index = 0; index < m.slots.size(); index++) {
        const Slot& s = m.slots[index];
        if (!s.record) continue;
        const Record& r = *s.record;
        if (r.shown && r.shown->hosted) {
            uint64_t bytes = 0;
            if (Found* f = slot(heap_of(*r.shown->hosted, bytes))) {
                f->bytes += bytes;
                if (movable(m.store, r) && f->handles.size() < MOVE_MOST)
                    f->handles.push_back(handle_of(index, s.generation));
                else
                    f->whole = false;
            }
        }
        for (const Change& ch : r.changes) {
            uint64_t bytes = 0;
            if (ch.hosted && !ch.found)
                if (Found* f = slot(heap_of(*ch.hosted, bytes))) f->whole = false;
        }
    }
    for (const auto& [since, name] : m.store.kept) {
        auto it = m.store.by_name.find(name);
        if (it == m.store.by_name.end() || !it->second.hosted) continue;
        uint64_t bytes = 0;
        if (Found* f = slot(heap_of(*it->second.hosted, bytes))) {
            f->bytes += bytes;
            f->kept.push_back(since);
        }
    }
    // A texture shown by several handles was counted once per handle: such
    // a heap is not whole (`movable`), and its sum is not compared.
    for (uint32_t i = 0; i < c; i++) {
        Found& f = found[i];
        if (!f.whole || f.bytes != taken[i] || (f.handles.empty() && f.kept.empty())) continue;
        move_add(M_PICKED, 1);
        for (uint64_t since : f.kept) {
            if (auto bytes = m.store.drop_at(since, frame, std::nullopt)) {
                move_add(M_KEPT_DROPPED, 1);
                move_add(M_KEPT_DROPPED_BYTES, *bytes);
            }
        }
        if (f.handles.empty()) {
            move_add(M_EMPTIED, 1);
            return;
        }
        std::vector<MipTextureRef> jobs;
        std::vector<Moving> moving;
        for (uint64_t handle : f.handles) {
            size_t why = 0;
            Record* r = record_in(m.slots, handle, why);
            if (!r || !r->shown) continue;
            resource::TexHosted* made = resource::TexHosted::make(*r->shown->shape, resource::TEX_MIP_HANDLE, false);
            if (!made) return;
            MipTextureRef fresh = std::make_shared<const MipTexture>(MipTexture{resource::TexHostedRef(made)});
            jobs.push_back(fresh);
            moving.push_back(Moving{handle, r->shown->hosted, std::move(fresh)});
        }
        if (!make_on_worker(std::move(jobs))) return;
        g_state.heap = heaps[i];
        g_state.known.assign(heaps, heaps + n);
        g_state.moving = std::move(moving);
        g_state.began = frame;
        return;
    }
    move_add(M_NONE_WHOLE, 1);
}

void line() {
    auto get = [](size_t i) { return g_moves[0][i].exchange(0, RELAXED); };
    uint64_t v[M_N];
    bool any = false;
    for (size_t i = 0; i < M_N; i++) any |= (v[i] = get(i)) != 0;
    if (!any) return;
    auto mb = [](uint64_t b) { return double(b) / 1048576.0; };
    logf(Level::Info, TARGET,
         "card move (VICIOUS_CARD_MOVE=1) the last 5 s: frames over Windows' figure {}; heaps picked {}, emptied {}; "
         "textures moved {} ({:.1f} MB), kept textures dropped {} ({:.1f} MB); looks with no heap whose textures can "
         "all move {}; moves called off: a new texture in the heap being emptied or a new heap {}, not made in time {}, "
         "not made {}; textures whose handle changed meanwhile {}; must be 0: textures with levels the new one lacks {}; "
         "the whole run: heaps emptied {}, textures moved {} ({:.1f} MB)",
         v[M_OVER], v[M_PICKED], v[M_EMPTIED], v[M_MOVED], mb(v[M_MOVED_BYTES]), v[M_KEPT_DROPPED],
         mb(v[M_KEPT_DROPPED_BYTES]), v[M_NONE_WHOLE], v[M_ELSEWHERE], v[M_LATE], v[M_UNMADE], v[M_CHANGED],
         v[M_LACKING], g_moves[1][M_EMPTIED].load(RELAXED), g_moves[1][M_MOVED].load(RELAXED),
         mb(g_moves[1][M_MOVED_BYTES].load(RELAXED)));
}

}  // namespace

void move_step(Mips& m) {
    if (!move_on()) return;
    const uint64_t frame = frame_now();
    if (frame == g_state.frame) return;
    g_state.frame = frame;
    const auto now = std::chrono::steady_clock::now();
    if (now - g_state.said >= std::chrono::seconds(5)) {
        g_state.said = now;
        line();
    }
    if (!g_state.moving.empty()) return finish(m, frame);
    if (!over_system()) return;
    move_add(M_OVER, 1);
    if (frame < g_state.next) return;
    pick(m, frame);
}

}  // namespace vicious::gpu::mips

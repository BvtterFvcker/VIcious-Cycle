// Upload memory for bytes the CPU sends to buffers in the card's memory. A
// user cuts a piece of `n` bytes, writes them into it and queues a copy out
// of it; the submission that takes the copy marks the piece taken by its
// number. Pieces are cut from arenas of 32 MiB, and an arena is cut from
// again once nothing waits in it and the highest submission that took a
// piece of it has finished. A piece of more than 16 MiB is an upload buffer
// of its own, which the caller retires once its copy is on a queue.
//
// Each user keeps its own staging behind its own lock; the arenas are
// written only under it. The host's call that makes upload memory is made
// with no lock held, so a cut never makes memory: it says what is wanted,
// the user lets its lock go, has it made, takes the lock again and cuts from
// what was made. A thread whose arena another overtook meanwhile keeps a
// spare. So that this seldom happens, the worker that makes heaps ahead makes
// the next arena once half of the current one is taken and no other is free
// (`make_ahead`). The arenas a burst of uploads made stay for the next; while
// the PC is short of memory the free ones go, but one
// (`vicious_gpu_staging_give_back`).
//
// Also here: whether an upload buffer is held by its keeper alone, and the
// counts of the upload copy queue's line. The texture events' and the pieces'
// upload buffers (texevents, pieces) keep their own memory: a full one is
// kept and cut from again once nothing holds a piece of it, rather than let
// go and a new one made.

#include "gpu/memory/shared.h"

#include "bridge/gpumirror.h"

namespace vicious::gpu::memory {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::staging";

constexpr uint64_t ARENA_BYTES = 32ull << 20;
constexpr uint64_t PIECE_MOST = 16ull << 20;

// The upload queue's counts since its last line (VICIOUS_GPU_UPLOAD_*).
std::atomic<uint64_t> g_upload_counts[VICIOUS_GPU_UPLOAD_COUNTS] = {};

// (One that went back keeps its place, with no buffer: a piece names its arena
// by number.)
struct Arena {
    ID3D12Resource* buffer = nullptr;
    uint8_t* data = nullptr;
    uint64_t used = 0;
    uint32_t waiting = 0;
    uint64_t sent_in = 0;
};

struct Made {
    ID3D12Resource* buffer;
    uint8_t* data;
    bool own;
    uint64_t len;
};

// (Lives until the process ends: the worker may be making its next arena.)
struct Staging {
    std::vector<Arena> arenas;
    int64_t current = -1;
    std::string name;
    vicious_gpu_staging_made made;
    void* ctx = nullptr;
    // The arena made ahead, for the next cut that finds none free; whether the
    // worker is making one. The one part of it used without its user's lock.
    std::atomic<Made*> ready{nullptr};
    std::atomic<bool> making{false};

    // Upload memory: an arena, or a buffer of `len` bytes of its own. Null: the
    // host has none.
    Made* make(uint64_t len, bool own) {
        const uint64_t bytes = own ? len : ARENA_BYTES;
        void* buffer = nullptr;
        uint8_t* data = nullptr;
        if (!vicious_gpu_upload_buffer(size_t(Pool::Upload), bytes, &buffer, &data) || !buffer) return nullptr;
        if (!own) vicious::gpu::memory::name(buffer, name);
        made(ctx, own ? 0 : 1, bytes);
        return new Made{static_cast<ID3D12Resource*>(buffer), data, own, bytes};
    }

    void make_ahead() {
        if (vicious_gpu_ram_short() != 0) return;
        if (making.exchange(true, std::memory_order_acquire)) return;
        if (ready.load(std::memory_order_relaxed)) {
            making.store(false, std::memory_order_release);
            return;
        }
        const bool left = ahead_leave([this] {
            Made* m = nullptr;
            try {
                m = make(0, false);
            } catch (const std::bad_alloc&) {
                // (the cut that finds none has it made)
            }
            ready.store(m, std::memory_order_release);
            making.store(false, std::memory_order_release);
        });
        if (!left) making.store(false, std::memory_order_release);
    }

    int64_t any_free() const {
        const uint64_t done = finished();
        for (size_t i = 0; i < arenas.size(); i++)
            if (free_arena(i, done)) return int64_t(i);
        return -1;
    }

    // `m`, an arena, among the others (taken), in the place of one that went
    // back if there is one: its number.
    int64_t add(Made* m) {
        size_t i = 0;
        while (i < arenas.size() && arenas[i].buffer) i++;
        if (i == arenas.size()) arenas.emplace_back();
        arenas[i] = Arena{m->buffer, m->data};
        delete m;
        return int64_t(i);
    }

    bool free_arena(size_t i, uint64_t done) const {
        const Arena& a = arenas[i];
        return a.buffer && int64_t(i) != current && a.waiting == 0 && a.sent_in <= done;
    }

    // The buffer of a free arena while there is another spare one (free, or
    // made ahead); null where there is not.
    ID3D12Resource* give_back() {
        const uint64_t done = finished();
        size_t spare = ready.load(std::memory_order_relaxed) ? 1 : 0;
        size_t last = 0;
        for (size_t i = 0; i < arenas.size(); i++) {
            if (!free_arena(i, done)) continue;
            spare++;
            last = i;
        }
        return spare < 2 ? nullptr : std::exchange(arenas[last], Arena{}).buffer;
    }

    // `piece` bytes of the arena being cut from.
    vicious_gpu_piece cut_current(uint64_t piece) {
        Arena& a = arenas[size_t(current)];
        uint64_t at = a.used;
        a.used += piece;
        a.waiting += 1;
        a.buffer->AddRef();
        if (at <= ARENA_BYTES / 2 && a.used > ARENA_BYTES / 2 && any_free() < 0) make_ahead();
        return {a.buffer, at, a.data + at, current};
    }

    bool cut(uint64_t len, vicious_gpu_piece* out, uint64_t want[2]) {
        if (len > PIECE_MOST) {
            want[0] = len;
            want[1] = 1;
            return false;
        }
        uint64_t piece = (std::max<uint64_t>(len, 1) + 15) & ~uint64_t(15);
        if (current < 0 || arenas[size_t(current)].used + piece > ARENA_BYTES) {
            int64_t found = any_free();
            if (found < 0)
                if (Made* m = ready.exchange(nullptr, std::memory_order_acquire)) found = add(m);
            if (found < 0) {
                want[0] = len;
                want[1] = 0;
                return false;
            }
            arenas[size_t(found)].used = 0;
            current = found;
        }
        *out = cut_current(piece);
        return true;
    }

    bool cut_with(uint64_t len, Made*& m, vicious_gpu_piece* out) {
        if (m->own) {
            if (m->len < len) return false;
            *out = {m->buffer, 0, m->data, -1};
            delete m;
            m = nullptr;
            return true;
        }
        if (len > PIECE_MOST) return false;
        const int64_t slot = add(std::exchange(m, nullptr));
        uint64_t piece = (std::max<uint64_t>(len, 1) + 15) & ~uint64_t(15);
        if (current < 0 || arenas[size_t(current)].used + piece > ARENA_BYTES) current = slot;
        *out = cut_current(piece);
        return true;
    }

    void taken(int64_t arena, uint64_t number) {
        if (arena < 0 || size_t(arena) >= arenas.size()) return;
        Arena& a = arenas[size_t(arena)];
        if (a.waiting) a.waiting -= 1;
        a.sent_in = std::max(a.sent_in, number);
    }
};

}  // namespace

}  // namespace vicious::gpu::memory

using namespace vicious::gpu::memory;

extern "C" {

void* vicious_gpu_staging_new(const char* name, size_t len, vicious_gpu_staging_made made, void* ctx) {
    auto* s = new Staging;
    s->name.assign(name, len);
    s->made = made;
    s->ctx = ctx;
    return s;
}

int32_t vicious_gpu_staging_cut(void* staging, uint64_t len, vicious_gpu_piece* out, uint64_t want[2]) {
    return static_cast<Staging*>(staging)->cut(len, out, want) ? 1 : 0;
}

int32_t vicious_gpu_staging_cut_with(void* staging, uint64_t len, void** made, vicious_gpu_piece* out) {
    auto* m = static_cast<Made*>(*made);
    bool cut = static_cast<Staging*>(staging)->cut_with(len, m, out);
    *made = m;
    return cut ? 1 : 0;
}

void vicious_gpu_staging_taken(void* staging, int64_t arena, uint64_t number) {
    static_cast<Staging*>(staging)->taken(arena, number);
}

void* vicious_gpu_staging_give_back(void* staging) { return static_cast<Staging*>(staging)->give_back(); }

void* vicious_gpu_staging_make(void* staging, uint64_t len, int32_t own) {
    return static_cast<Staging*>(staging)->make(len, own != 0);
}

void vicious_gpu_staging_made_drop(void* made) {
    auto* m = static_cast<Made*>(made);
    if (!m) return;
    release(m->buffer);
    delete m;
}

int32_t vicious_gpu_upload_unshared(void* buffer) {
    if (!buffer) return 0;
    auto* b = static_cast<ID3D12Resource*>(buffer);
    // The count after a reference of our own is let go again: the
    // references there are, the caller's among them. A piece cut from the
    // buffer holds one until its copy has run (its submission retires it)
    // or it is dropped.
    b->AddRef();
    return b->Release() == 1 ? 1 : 0;
}

void vicious_gpu_upload_queue_count(uint32_t what, uint64_t n) {
    if (what < VICIOUS_GPU_UPLOAD_COUNTS) g_upload_counts[what].fetch_add(n, std::memory_order_relaxed);
}

void vicious_gpu_upload_queue_line(double frames) {
    uint64_t c[VICIOUS_GPU_UPLOAD_COUNTS];
    bool any = false;
    for (size_t i = 0; i < VICIOUS_GPU_UPLOAD_COUNTS; i++) {
        c[i] = g_upload_counts[i].exchange(0, std::memory_order_relaxed);
        any |= c[i] != 0;
    }
    if (!any || frames <= 0) return;
    auto n = [&](size_t i) { return double(c[i]) / frames; };
    logf(Level::Debug, TARGET,
         "upload queue per frame: textures up on the copy queue {:.2f} ({:.1f} copies, {:.2f} MB, {:.2f} lists); "
         "upload buffers cut from again: texture events {:.2f}, pieces {:.2f}; made: texture events {:.2f}, pieces "
         "{:.2f}",
         n(VICIOUS_GPU_UPLOAD_TEXTURES), n(VICIOUS_GPU_UPLOAD_COPIES), n(VICIOUS_GPU_UPLOAD_BYTES) / 1e6,
         n(VICIOUS_GPU_UPLOAD_LISTS), n(VICIOUS_GPU_UPLOAD_TEXTURE_AGAIN), n(VICIOUS_GPU_UPLOAD_PIECES_AGAIN),
         n(VICIOUS_GPU_UPLOAD_TEXTURE_NEW), n(VICIOUS_GPU_UPLOAD_PIECES_NEW));
}

}  // extern "C"

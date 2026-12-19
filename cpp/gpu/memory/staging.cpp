// Upload memory for bytes the CPU sends to buffers in the card's memory. A
// user cuts a piece of `n` bytes, writes them into it and queues a copy out
// of it; the submission that takes the copy marks the piece taken by its
// number. Pieces are cut from arenas of 32 MiB, and an arena is cut from
// again once nothing waits in it and the highest submission that took a
// piece of it has finished. A piece of more than 16 MiB is an upload buffer
// of its own, which the caller retires once its copy is on a queue
// (`VICIOUS_STAGING_BIG_ARENAS=0`: 16 MiB arenas and 4 MiB pieces, as
// before). `VICIOUS_STAGING_CARD_MAPPED=1` (off unless set): an arena is
// made in the card's memory the CPU maps (Resizable BAR) while the card's
// placements stay under their line, else in upload memory as before.
//
// Each user keeps its own staging behind its own lock; the arenas are
// written only under it. The host's call that makes upload memory is made
// with no lock held, so a cut never makes memory: it says what is wanted,
// the user lets its lock go, has it made, takes the lock again and cuts from
// what was made. A thread whose arena another overtook meanwhile keeps a
// spare.
//
// `VICIOUS_STAGING_AFTER_UPLOAD=1`: an arena whose uploads all finished and
// that went unused for four frames is let go (one spare is kept), so the
// upload memory of a burst does not stay for the run.
//
// Also here: the switch of the upload copy queue (`VICIOUS_UPLOAD_QUEUE`,
// on unless 0), whether an upload buffer is held by its keeper alone, and
// the counts of that queue's line. The texture events' and the pieces'
// upload buffers (texevents, pieces) keep their own memory; with the switch
// a full one is kept and cut from again once nothing holds a piece of it,
// rather than let go and a new one made.

#include "gpu/memory/shared.h"

#include <bit>

#include "bridge/gpumirror.h"

namespace vicious::gpu::memory {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::staging";
constexpr uint64_t IDLE_FRAMES = 4;

// VICIOUS_STAGING_BIG_ARENAS (on unless `0`): 32 MiB arenas, pieces up to
// 16 MiB; off: 16 MiB and 4 MiB, as before.
bool big_arenas() {
    static const bool on = [] {
        const bool v = env("VICIOUS_STAGING_BIG_ARENAS") != "0";
        logf(Level::Info, TARGET,
             "staging: arenas of {} MiB, pieces cut up to {} MiB (VICIOUS_STAGING_BIG_ARENAS) on={}", v ? 32 : 16,
             v ? 16 : 4, v);
        return v;
    }();
    return on;
}
uint64_t arena_bytes() { return big_arenas() ? 32ull << 20 : 16ull << 20; }
uint64_t piece_most() { return big_arenas() ? 16ull << 20 : 4ull << 20; }

// VICIOUS_STAGING_CARD_MAPPED=1 (off unless set): arenas in the card's memory
// the CPU maps, while the card's placements stay under their line.
bool card_mapped() {
    static const bool on = [] {
        const bool v = env("VICIOUS_STAGING_CARD_MAPPED") == "1";
        logf(Level::Info, TARGET,
             "staging: arenas made in the card's memory the CPU maps while the card's placements stay under their "
             "line, else in upload memory (VICIOUS_STAGING_CARD_MAPPED) on={}",
             v);
        return v;
    }();
    return on;
}
std::atomic<uint64_t> g_card_mapped_arenas{0};

bool after_upload() {
    static const bool on = [] {
        bool set = env("VICIOUS_STAGING_AFTER_UPLOAD") == "1";
        if (set)
            log(Level::Info, TARGET,
                "VICIOUS_STAGING_AFTER_UPLOAD=1: an upload arena whose uploads finished and that went unused for four "
                "frames is let go (one spare kept)");
        return set;
    }();
    return on;
}

// The upload queue's counts since its last line (VICIOUS_GPU_UPLOAD_*).
std::atomic<uint64_t> g_upload_counts[VICIOUS_GPU_UPLOAD_COUNTS] = {};

struct Arena {
    ID3D12Resource* buffer = nullptr;  // null: a slot let go
    uint8_t* data = nullptr;
    uint64_t used = 0;
    uint32_t waiting = 0;
    uint64_t sent_in = 0;
    uint64_t frame = 0;  // the last frame a piece was cut
};

struct Made {
    ID3D12Resource* buffer;
    uint8_t* data;
    bool own;
    uint64_t len;
};

struct Staging {
    std::vector<Arena> arenas;
    int64_t current = -1;
    std::string name;
    vicious_gpu_staging_made made;
    void* ctx = nullptr;

    ~Staging() {
        for (auto& a : arenas) release(a.buffer);
    }

    bool free_arena(size_t i, uint64_t done) const {
        const Arena& a = arenas[i];
        return a.buffer && int64_t(i) != current && a.waiting == 0 && a.sent_in <= done;
    }

    // With the switch: lets go of arenas free for four frames, keeping one.
    void let_go(uint64_t done) {
        uint64_t frame = frame_now();
        bool kept = false;
        for (size_t i = 0; i < arenas.size(); i++) {
            if (!free_arena(i, done) || arenas[i].frame + IDLE_FRAMES > frame) continue;
            if (!kept) {
                kept = true;
                continue;
            }
            release(arenas[i].buffer);
            arenas[i] = Arena{};
        }
    }

    vicious_gpu_piece cut_current(uint64_t piece) {
        Arena& a = arenas[size_t(current)];
        uint64_t at = a.used;
        a.used += piece;
        a.waiting += 1;
        a.frame = frame_now();
        a.buffer->AddRef();
        return {a.buffer, at, a.data + at, current};
    }

    bool cut(uint64_t len, vicious_gpu_piece* out, uint64_t want[2]) {
        if (len > piece_most()) {
            want[0] = len;
            want[1] = 1;
            return false;
        }
        uint64_t piece = (std::max<uint64_t>(len, 1) + 15) & ~uint64_t(15);
        if (current < 0 || arenas[size_t(current)].used + piece > arena_bytes()) {
            uint64_t done = finished();
            if (after_upload()) let_go(done);
            int64_t found = -1;
            for (size_t i = 0; i < arenas.size() && found < 0; i++)
                if (free_arena(i, done)) found = int64_t(i);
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
        if (len > piece_most()) return false;
        size_t slot = arenas.size();
        for (size_t i = 0; i < arenas.size(); i++)
            if (!arenas[i].buffer) {
                slot = i;
                break;
            }
        Arena a;
        a.buffer = m->buffer;
        a.data = m->data;
        if (slot == arenas.size())
            arenas.push_back(a);
        else
            arenas[slot] = a;
        delete m;
        m = nullptr;
        uint64_t piece = (std::max<uint64_t>(len, 1) + 15) & ~uint64_t(15);
        if (current < 0 || arenas[size_t(current)].used + piece > arena_bytes()) current = int64_t(slot);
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

void* vicious_gpu_staging_make(void* staging, uint64_t len, int32_t own) {
    auto* s = static_cast<Staging*>(staging);
    uint64_t bytes = own ? len : arena_bytes();
    void* buffer = nullptr;
    uint8_t* data = nullptr;
    if (!own && card_mapped() && vicious_gpu_cardmem_may_place(bytes)) {
        buffer = vicious_gpu_host_card_mapped_buffer(uint32_t(Pool::Upload), bytes, 0, &data);
        if (buffer) {
            const uint64_t n = g_card_mapped_arenas.fetch_add(1, std::memory_order_relaxed) + 1;
            if (n <= 4 || std::has_single_bit(n))
                logf(Level::Info, TARGET, "staging: an arena made in the card's memory the CPU maps ({} so far)", n);
        }
    }
    if (!buffer && (!vicious_gpu_upload_buffer(size_t(Pool::Upload), bytes, &buffer, &data) || !buffer))
        return nullptr;
    if (!own) name(buffer, s->name);
    s->made(s->ctx, own ? 0 : 1, bytes);
    return new Made{static_cast<ID3D12Resource*>(buffer), data, own != 0, bytes};
}

void vicious_gpu_staging_made_drop(void* made) {
    auto* m = static_cast<Made*>(made);
    if (!m) return;
    release(m->buffer);
    delete m;
}

int32_t vicious_gpu_upload_queue_on(void) {
    static const bool on = [] {
        std::string v = env("VICIOUS_UPLOAD_QUEUE");
        while (!v.empty() && isspace(uint8_t(v.back()))) v.pop_back();
        while (!v.empty() && isspace(uint8_t(v.front()))) v.erase(v.begin());
        const bool set = v != "0";
        if (set) {
            log(Level::Info, TARGET,
                "upload queue (VICIOUS_UPLOAD_QUEUE): textures filled for the first time go up on the copy queue, "
                "beside the frame's work, and the texture events' and the pieces' full upload buffers are kept (two "
                "each) and cut from again once every copy out of them has finished");
        } else {
            log(Level::Info, TARGET,
                "upload queue (VICIOUS_UPLOAD_QUEUE=0): off; texture uploads on the graphics queue and a new upload "
                "buffer for each full one, as before");
        }
        return set;
    }();
    return on ? 1 : 0;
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

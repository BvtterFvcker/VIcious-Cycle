// The host copies of buffers made ahead of the draw that shows them.
//
// A buffer's host copy is made at its first fetch (shadow_find), measured up
// to 199 ms inside a draw's making on a recording thread. The title writes
// the buffer view's record before it draws with it, and that write's making
// leaves buffer views for later (the descriptor host's make_from, By::Write):
// the range of each such write goes to one worker thread (vicious-bufahead,
// below normal priority) that calls shadow_find for it, so the copy is made
// and stored exactly as a draw's fetch would make it; the draw then finds it.
//
// Bounds: a frame's copies made ahead are at most FRAME_BYTES and FRAME_N;
// while copies made ahead and not yet drawn exceed IDLE_BYTES nothing more is
// made (they leave the account after AGE_FRAMES frames; the copies themselves
// are let go by the copy table's own rules, as any copy).
#include "gpu/mirror/shadow.h"

#include <condition_variable>
#include <deque>
#include <map>
#include <thread>
#include <unordered_map>

#include "bridge/gpumirror.h"

namespace vicious::gpu::mirror {

namespace {

constexpr const char* TARGET = "vicious_gpu::bufahead";
constexpr auto RELAXED = std::memory_order_relaxed;
using Clock = std::chrono::steady_clock;

constexpr uint64_t FRAME_BYTES = 32ull << 20;
constexpr uint64_t FRAME_N = 32;
constexpr uint64_t IDLE_BYTES = 128ull << 20;
constexpr uint64_t AGE_FRAMES = 300;
// A range written again is handed over again after this long.
constexpr auto REHAND = std::chrono::milliseconds(2'000);
// Ranges noted at most (then the notes start again), and queued at most (more
// are dropped).
constexpr size_t MOST_NOTED = 32'768;
constexpr size_t MOST_QUEUED = 4'096;

// The ranges handed over, by their start: their end and when.
struct Note {
    uint64_t end;
    Clock::time_point at;
};
std::mutex noted_lock_;
std::map<uint64_t, Note> noted_;

// The copies made ahead until drawn, let go or aged. The table holds the
// copy, not this.
struct Ahead {
    uint64_t bytes = 0;
    uint64_t frame = 0;
};
std::mutex ahead_lock_;
std::unordered_map<Shadow*, Ahead> ahead_;
// Their bytes.
std::atomic<uint64_t> idle_bytes_{0};

std::mutex queue_lock_;
std::condition_variable wake_;
std::deque<std::pair<uint64_t, uint64_t>> queue_;

// Inside a draw's making (the descriptor host's make_from, By::Draw).
thread_local bool drawing_ = false;

// `copy` leaves the account (drawn, or going).
void leave(Shadow* copy) {
    std::lock_guard g(ahead_lock_);
    auto it = ahead_.find(copy);
    if (it == ahead_.end()) return;
    idle_bytes_.fetch_sub(it->second.bytes, RELAXED);
    copy->in_ahead.store(false, RELAXED);
    ahead_.erase(it);
}

void age(uint64_t frame) {
    std::lock_guard g(ahead_lock_);
    std::erase_if(ahead_, [&](auto& entry) {
        auto& [copy, a] = entry;
        if (!(frame > a.frame && frame - a.frame > AGE_FRAMES)) return false;
        idle_bytes_.fetch_sub(a.bytes, RELAXED);
        copy->in_ahead.store(false, RELAXED);
        return true;
    });
}

void worker() {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    SetThreadDescription(GetCurrentThread(), L"vicious-bufahead");
    vicious_gpu_hoststall_set_role(HOSTSTALL_AHEAD_WORKER);
    uint64_t frame = 0, frame_bytes = 0, frame_count = 0;
    for (;;) {
        std::pair<uint64_t, uint64_t> item;
        {
            std::unique_lock q(queue_lock_);
            wake_.wait(q, [] { return !queue_.empty(); });
            item = queue_.front();
            queue_.pop_front();
        }
        const auto [address, len] = item;
        const uint64_t now_frame = frame_current();
        if (now_frame != frame) {
            frame = now_frame;
            frame_bytes = 0;
            frame_count = 0;
            age(now_frame);
        }
        if (frame_bytes + len > FRAME_BYTES || frame_count >= FRAME_N || idle_bytes_.load(RELAXED) > IDLE_BYTES) continue;
        const uint64_t made = shadow_made_here();
        ShadowRef copy = shadow_find(address, len, __FILE__, __LINE__);
        // (None, or made before: nothing of ours.)
        if (!copy || shadow_made_here() == made) continue;
        frame_bytes += len;
        frame_count++;
        std::lock_guard g(ahead_lock_);
        auto [it, first] = ahead_.try_emplace(copy.get());
        if (!first) idle_bytes_.fetch_sub(it->second.bytes, RELAXED);
        it->second = Ahead{len, now_frame};
        idle_bytes_.fetch_add(len, RELAXED);
        copy->in_ahead.store(true, RELAXED);
    }
}

void start_worker() {
    static std::once_flag once;
    std::call_once(once, [] {
        try {
            std::thread(worker).detach();
        } catch (const std::exception& e) {
            logf(Level::Warn, TARGET, "buffers ahead: no worker thread, nothing is made ahead error={}", e.what());
        }
    });
}

}  // namespace

// The copy s made ahead is let go (its destructor).
void bufahead_forget(Shadow* s) { leave(s); }

}  // namespace vicious::gpu::mirror

using namespace vicious::gpu::mirror;

extern "C" {

// A draw's making begins; vicious_gpu_bufahead_drawing_end at its end.
void vicious_gpu_bufahead_drawing(void) { drawing_ = true; }
void vicious_gpu_bufahead_drawing_end(void) { drawing_ = false; }

// The title wrote a buffer view's record for [address, address + len), left
// for later by its making (cheap when seen).
void vicious_gpu_bufahead_written(uint64_t address, uint64_t len) {
    if (address == 0 || len == 0) return;
    const auto now = Clock::now();
    {
        std::lock_guard g(noted_lock_);
        auto it = noted_.find(address);
        if (it != noted_.end() && it->second.end == address + len && now - it->second.at < REHAND) return;
        if (noted_.size() >= MOST_NOTED) noted_.clear();
        noted_.insert_or_assign(address, Note{address + len, now});
    }
    start_worker();
    {
        std::lock_guard q(queue_lock_);
        if (queue_.size() >= MOST_QUEUED) return;
        queue_.emplace_back(address, len);
    }
    wake_.notify_one();
}

// A view's making fetched `copy`: inside a draw's, it is drawn now.
void vicious_gpu_bufahead_fetched(const void* copy) {
    auto* s = static_cast<Shadow*>(const_cast<void*>(copy));
    if (drawing_ && s->in_ahead.load(RELAXED)) leave(s);
}

}  // extern "C"

// VICIOUS_BUFFER_AHEAD=report|1 (off by default; unset, each hook is one
// cached load and today's code runs; nothing enters the shader-cache key).
//
// A buffer's host copy is made at its first fetch (shadow_find): flight Z13
// measured that fetch up to 199 ms inside a draw's making on a recording
// thread. The title writes the buffer view's record before it draws with it,
// and that write's making leaves buffer views for later (the descriptor
// host's make_from, By::Write). Here:
//
// - report: each such write's buffer range is noted (the first time it is
//   seen, again after REHAND_MS), counted as "would be handed over"; each
//   draw-time fetch of 1 ms+ is looked up: the lead from the range's write to
//   the fetch, as a distribution, and whether an ahead make would have
//   covered it (a lead of VICIOUS_BUFFER_AHEAD_LEAD_MS, default 5 ms).
// - 1: as report, and the range is handed to one worker thread
//   (vicious-bufahead, below normal priority) that calls shadow_find for it,
//   so the copy is made and stored exactly as a draw's fetch would make it;
//   the draw then finds it. Bounds: per frame at most
//   VICIOUS_BUFFER_AHEAD_FRAME_MB (default 32) and VICIOUS_BUFFER_AHEAD_FRAME_N
//   (default 32) copies made; while copies made ahead and not yet drawn exceed
//   VICIOUS_BUFFER_AHEAD_IDLE_MB (default 128), nothing more is made (they age
//   out of the account after AGE_FRAMES frames as "never drawn"; the copies
//   themselves are let go by the copy table's own rules, as any copy).
//
// Counters (line every 5 s and at exit): handed over, queue drops, made ahead
// (n, MB, ms) / found made already / no copy; skipped for the frame cap and
// the idle cap; made ahead and used by a draw; never drawn (aged, or let go);
// draw fetches of 1 ms+ despite a hand-over and why (not finished: still
// queued or being made; skipped for a cap; another range; the draw found
// another copy). Must be zero: a worker make with a view lock held; the draw
// found another copy than the one made ahead for its range while that one is
// alive.
//
// Not done: a byte compare of the copy made ahead with a draw-time one. A
// copy's bytes are brought up to date from title memory by the same paths
// (first upload, close uploads, write watch refresh ahead of each submission)
// whoever made it; at a fetch the two would be compared at two different
// times. The identity check above is what can differ.
// Not done: buffer objects queued at their creation (every object would get a
// copy whether drawn or not; the record write is the narrower signal).
#include "gpu/mirror/shadow.h"

#include <condition_variable>
#include <deque>
#include <map>
#include <thread>
#include <unordered_map>

namespace vicious::gpu::mirror {

namespace {

constexpr const char* TARGET = "vicious_gpu::bufahead";
constexpr auto RELAXED = std::memory_order_relaxed;
using Clock = std::chrono::steady_clock;

uint64_t env_u64(const char* var, uint64_t fallback) {
    std::string v = env(var);
    size_t a = v.find_first_not_of(" \t\r\n"), b = v.find_last_not_of(" \t\r\n");
    if (a == std::string::npos) return fallback;
    uint64_t out = 0;
    auto [end, err] = std::from_chars(v.data() + a, v.data() + b + 1, out);
    return err == std::errc() && end == v.data() + b + 1 ? out : fallback;
}
uint64_t lead_ms() {
    static const uint64_t v = env_u64("VICIOUS_BUFFER_AHEAD_LEAD_MS", 5);
    return v;
}
uint64_t frame_mb() {
    static const uint64_t v = env_u64("VICIOUS_BUFFER_AHEAD_FRAME_MB", 32);
    return v;
}
uint64_t frame_n() {
    static const uint64_t v = env_u64("VICIOUS_BUFFER_AHEAD_FRAME_N", 32);
    return v;
}
uint64_t idle_mb() {
    static const uint64_t v = env_u64("VICIOUS_BUFFER_AHEAD_IDLE_MB", 128);
    return v;
}

// A range seen again after this long is handed over again (its copy may have
// been let go, or the memory given to another buffer).
constexpr uint64_t REHAND_MS = 2'000;
// Ranges noted at most (the note is cleared when over: counted).
constexpr size_t MOST_NOTED = 32'768;
// Hand-overs queued at most (more are dropped: counted).
constexpr size_t MOST_QUEUED = 4'096;
// A copy made ahead and not drawn this many frames is counted never drawn.
constexpr uint64_t AGE_FRAMES = 300;

// ---- counters

enum class C : size_t {
    Handed,
    HandedMb,
    QueueDrops,
    NotedCleared,
    Made,
    MadeBytes,
    MadeNs,
    FoundMade,
    FoundNs,
    NoCopy,
    SkipFrame,
    SkipIdle,
    Used,
    NeverAged,
    NeverLetGo,
    SlowFetch,
    SlowFetchNs,
    Covered,
    SlowNotFinished,
    SlowSkipped,
    SlowOtherRange,
    SlowOtherCopy,
    SlowNotHanded,
    // Must be zero.
    WorkerUnderLock,
    OtherCopyAlive,
};
constexpr size_t N = size_t(C::OtherCopyAlive) + 1;
std::atomic<uint64_t> cn_[N];
std::atomic<uint64_t> ct_[N];
// Lead of draw fetches of 1 ms+: none noted, under 1, 1-5, 5-20, 20-100, 100+
// ms.
std::atomic<uint64_t> lead_[6];
std::atomic<uint64_t> made_longest_{0};

void add(C c, uint64_t n) {
    cn_[size_t(c)].fetch_add(n, RELAXED);
    ct_[size_t(c)].fetch_add(n, RELAXED);
}

void line(bool exit);
void start_worker();

// 0 off, 1 report, 2 on (1) (read once).
uint8_t mode() {
    static const uint8_t m = [] {
        std::string v = env("VICIOUS_BUFFER_AHEAD");
        size_t a = v.find_first_not_of(" \t\r\n"), b = v.find_last_not_of(" \t\r\n");
        std::string t = a == std::string::npos ? std::string() : v.substr(a, b - a + 1);
        uint8_t picked = 0;
        if (t.empty() || t == "0" || t == "off") {
            picked = 0;
        } else if (t == "report") {
            picked = 1;
        } else if (t == "1" || t == "on") {
            // 1 was withheld after flight Z14 (its exit line printed only the
            // last 5 s window, fixed in viewhold). Flight F1-stall-bus-alias:
            // the 1 ms+ fetches are the copy's creation (99.3 % of their time,
            // 91 % off the processor), and the lead from the view write to the
            // draw is 5 ms+ for 98.9 % of them: made real.
            picked = 2;
        } else {
            logf(Level::Warn, TARGET, "VICIOUS_BUFFER_AHEAD: report or 1; anything else is off value={}", t);
        }
        if (picked != 0) {
            std::string made = picked == 2 ? std::format(" and their host copies made by a worker ahead of the draw (per "
                                                    "frame at most {} MB / {} copies; none while {} MB made ahead are "
                                                    "not drawn yet)",
                                                    frame_mb(), frame_n(), idle_mb())
                                      : std::string();
            logf(Level::Info, TARGET,
                 "VICIOUS_BUFFER_AHEAD={}: buffer ranges of the title's view writes noted{}; lead to draw-time fetches "
                 "of 1 ms+ measured (lead {} ms counts as covered); a line every 5 s and at exit",
                 picked == 2 ? "1" : "report", made, lead_ms());
            on_exit([] { line(true); });
            try {
                std::thread([] {
                    SetThreadDescription(GetCurrentThread(), L"vicious-bufahead-report");
                    for (;;) {
                        std::this_thread::sleep_for(std::chrono::seconds(5));
                        line(false);
                    }
                }).detach();
            } catch (...) {
            }
        }
        return picked;
    }();
    return m;
}

// ---- the notes

// What became of a noted range.
enum class State : uint8_t {
    // Noted (report), or queued (1).
    Queued,
    Making,
    // Made by the worker (the copy), or found made.
    Made,
    Found,
    NoCopy,
    Skipped,
};

struct Note {
    uint64_t end = 0;
    // When it was noted (now_ns).
    uint64_t first = 0;
    State state = State::Queued;
    // The copy, for Made and Found (its address: an identity only).
    size_t id = 0;
};
std::mutex noted_lock_;
std::map<uint64_t, Note> noted_;

// A copy made ahead, until drawn or aged. The table holds the copy, not this:
// a copy let go meanwhile leaves the account (bufahead_forget) and is
// counted never drawn at the next aging.
struct Ahead {
    uint64_t bytes = 0;
    uint64_t frame = 0;
};
std::mutex ahead_lock_;
std::unordered_map<Shadow*, Ahead> ahead_;
// Copies made ahead let go before they were drawn or aged, and their bytes,
// not yet counted (age).
uint64_t let_go_n_ = 0, let_go_bytes_ = 0;
// Bytes of copies made ahead and not drawn yet (alive or not, until aged).
std::atomic<uint64_t> idle_bytes_{0};

std::mutex queue_lock_;
std::condition_variable wake_;
std::deque<std::pair<uint64_t, uint64_t>> queue_;

// Inside a draw's making (the descriptor host's make_from, By::Draw).
thread_local bool drawing_ = false;

// Nanoseconds since the first call, never 0 (0: no fetch timed).
uint64_t now_ns() {
    static const auto epoch = Clock::now();
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - epoch).count()) + 1;
}

void idle_less(uint64_t bytes) {
    idle_bytes_.fetch_sub(std::min(bytes, idle_bytes_.load(RELAXED)), RELAXED);
}

void set_state(uint64_t address, State state, size_t id = 0) {
    std::lock_guard g(noted_lock_);
    auto it = noted_.find(address);
    if (it == noted_.end()) return;
    it->second.state = state;
    it->second.id = id;
}

// ---- the worker

// Copies made ahead and not drawn for AGE_FRAMES, or let go: out of the
// account, counted never drawn.
void age(uint64_t frame) {
    std::lock_guard g(ahead_lock_);
    if (let_go_n_ > 0) {
        add(C::NeverLetGo, let_go_n_);
        idle_less(let_go_bytes_);
        let_go_n_ = 0;
        let_go_bytes_ = 0;
    }
    std::erase_if(ahead_, [&](auto& entry) {
        auto& [copy, a] = entry;
        if (!(frame > a.frame && frame - a.frame > AGE_FRAMES)) return false;
        add(C::NeverAged, 1);
        idle_less(a.bytes);
        copy->in_ahead.store(false, RELAXED);
        return true;
    });
}

void worker() {
    // THREAD_PRIORITY_BELOW_NORMAL: under the recording threads.
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    SetThreadDescription(GetCurrentThread(), L"vicious-bufahead");
    vicious_gpu_hoststall_set_role(HOSTSTALL_AHEAD_WORKER);
    uint64_t frame = 0, frame_bytes = 0, frame_count = 0;
    for (;;) {
        std::pair<uint64_t, uint64_t> item;
        {
            std::unique_lock q(queue_lock_);
            while (queue_.empty()) wake_.wait_for(q, std::chrono::milliseconds(500));
            item = queue_.front();
            queue_.pop_front();
        }
        auto [address, len] = item;
        uint64_t now_frame = frame_current();
        if (now_frame != frame) {
            frame = now_frame;
            frame_bytes = 0;
            frame_count = 0;
        }
        age(now_frame);
        if (frame_bytes + len > (frame_mb() << 20) || frame_count >= frame_n()) {
            add(C::SkipFrame, 1);
            set_state(address, State::Skipped);
            continue;
        }
        if (idle_bytes_.load(RELAXED) > (idle_mb() << 20)) {
            add(C::SkipIdle, 1);
            set_state(address, State::Skipped);
            continue;
        }
        if (vicious_gpu_viewhold_holding()) add(C::WorkerUnderLock, 1);
        set_state(address, State::Making);
        auto began = Clock::now();
        // (The fetch's parts noted on this thread: whether it made a copy.)
        vicious_gpu_viewhold_subs_on(1);
        ShadowRef copy = shadow_find(address, len, __FILE__, __LINE__);
        uint64_t subs[VIEWHOLD_SUBS] = {};
        vicious_gpu_viewhold_subs_take(subs, VIEWHOLD_SUBS);
        vicious_gpu_viewhold_subs_on(0);
        uint64_t ns = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - began).count());
        if (!copy) {
            add(C::NoCopy, 1);
            set_state(address, State::NoCopy);
            continue;
        }
        Shadow* id = copy.get();
        if (subs[size_t(ViewHold::Create)] > 0) {
            add(C::Made, 1);
            add(C::MadeBytes, len);
            add(C::MadeNs, ns);
            uint64_t was = made_longest_.load(RELAXED);
            while (ns > was && !made_longest_.compare_exchange_weak(was, ns, RELAXED)) {
            }
            frame_bytes += len;
            frame_count++;
            idle_bytes_.fetch_add(len, RELAXED);
            {
                std::lock_guard g(ahead_lock_);
                auto [it, inserted] = ahead_.insert_or_assign(id, Ahead{len, now_frame});
                (void)it;
                (void)inserted;
                id->in_ahead.store(true, RELAXED);
            }
            set_state(address, State::Made, size_t(id));
        } else {
            add(C::FoundMade, 1);
            add(C::FoundNs, ns);
            set_state(address, State::Found, size_t(id));
        }
    }
}

void start_worker() {
    static std::once_flag once;
    std::call_once(once, [] {
        try {
            std::thread(worker).detach();
        } catch (const std::exception& e) {
            logf(Level::Warn, TARGET,
                 "VICIOUS_BUFFER_AHEAD: the worker was not started (nothing is made ahead) error={}", e.what());
        }
    });
}

// ---- the line

void line(bool exit) {
    std::array<uint64_t, N> c{};
    for (size_t i = 0; i < N; i++) c[i] = exit ? ct_[i].load(RELAXED) : cn_[i].exchange(0, RELAXED);
    std::array<uint64_t, 6> lead{};
    for (size_t i = 0; i < 6; i++) lead[i] = exit ? lead_[i].load(RELAXED) : lead_[i].exchange(0, RELAXED);
    auto g = [&](C x) { return c[size_t(x)]; };
    auto ms = [](uint64_t ns) { return double(ns) / 1e6; };
    auto mb = [](uint64_t b) { return double(b) / 1048576.0; };
    size_t idle_n = 0;
    uint64_t idle_b = 0;
    {
        std::lock_guard l(ahead_lock_);
        idle_n = ahead_.size();
        for (const auto& [copy, a] : ahead_) idle_b += a.bytes;
    }
    logf(Level::Info, TARGET,
         "buffer ahead (VICIOUS_BUFFER_AHEAD={}) {}: buffer view writes handed over {} ({:.1f} MB), queue drops {}, "
         "notes cleared {}; made ahead {} ({:.1f} MB, {:.3f} ms, longest {:.3f} ms), found made already {} ({:.3f} "
         "ms), no copy {}, skipped for the frame cap {} / the idle cap {}; made ahead and drawn {}, never drawn: aged "
         "{} / let go {}; not drawn yet now {} ({:.1f} MB); DRAW FETCHES of 1 ms+ {} ({:.3f} ms), lead from the "
         "record's write: none noted {}, <1 ms {}, 1-5 {}, 5-20 {}, 20-100 {}, 100+ {}; covered (lead >= {} ms) {}; "
         "despite a hand-over: not finished {}, skipped {}, another range {}, another copy {} (with the ahead one "
         "alive {}, must be zero); not handed {}; worker make with a view lock held {} (must be zero)",
         mode() == 2 ? "1" : "report", exit ? "at exit, the whole run" : "the last 5 s", g(C::Handed),
         mb(g(C::HandedMb)), g(C::QueueDrops), g(C::NotedCleared), g(C::Made), mb(g(C::MadeBytes)), ms(g(C::MadeNs)),
         ms(made_longest_.exchange(0, RELAXED)), g(C::FoundMade), ms(g(C::FoundNs)), g(C::NoCopy), g(C::SkipFrame),
         g(C::SkipIdle), g(C::Used), g(C::NeverAged), g(C::NeverLetGo), idle_n, mb(idle_b), g(C::SlowFetch),
         ms(g(C::SlowFetchNs)), lead[0], lead[1], lead[2], lead[3], lead[4], lead[5], lead_ms(), g(C::Covered),
         g(C::SlowNotFinished), g(C::SlowSkipped), g(C::SlowOtherRange), g(C::SlowOtherCopy), g(C::OtherCopyAlive),
         g(C::SlowNotHanded), g(C::WorkerUnderLock));
}

}  // namespace

// Any value.
bool bufahead_on() { return mode() != 0; }

// A draw's making begins (true: switch on; bufahead_drawing_end at its end).
bool bufahead_drawing() {
    if (!bufahead_on()) return false;
    drawing_ = true;
    return true;
}
void bufahead_drawing_end() { drawing_ = false; }

// The copy s made ahead is let go (its destructor): out of the account,
// counted never drawn at the next aging.
void bufahead_forget(Shadow* s) {
    std::lock_guard g(ahead_lock_);
    auto it = ahead_.find(s);
    if (it == ahead_.end()) return;
    let_go_n_++;
    let_go_bytes_ += it->second.bytes;
    ahead_.erase(it);
}

// The title wrote a buffer view's record for [address, address + len), left
// for later by its making (call with switch on; cheap when seen).
void bufahead_written(uint64_t address, uint64_t len) {
    if (address == 0 || len == 0) return;
    uint64_t now = now_ns();
    {
        std::lock_guard g(noted_lock_);
        auto it = noted_.find(address);
        if (it != noted_.end() && it->second.end == address + len &&
            (now > it->second.first ? now - it->second.first : 0) / 1'000'000 < REHAND_MS)
            return;
        if (noted_.size() >= MOST_NOTED) {
            noted_.clear();
            add(C::NotedCleared, 1);
        }
        noted_.insert_or_assign(address, Note{address + len, now, State::Queued, 0});
    }
    add(C::Handed, 1);
    add(C::HandedMb, len);
    if (mode() != 2) return;
    start_worker();
    {
        std::lock_guard q(queue_lock_);
        if (queue_.size() >= MOST_QUEUED) {
            add(C::QueueDrops, 1);
            return;
        }
        queue_.emplace_back(address, len);
    }
    wake_.notify_one();
}

// A fetch of a buffer's copy begins: its start (0 unless inside a draw's
// making, switch on).
uint64_t bufahead_fetch_begin() { return bufahead_on() && drawing_ ? now_ns() : 0; }

// The draw-time fetch begun at began of [address, address + len) found the
// copy copy (null none).
void bufahead_fetch_end(uint64_t began, uint64_t address, uint64_t len, Shadow* copy) {
    if (began == 0) return;
    uint64_t ns = now_ns() - began;
    if (copy) {
        std::lock_guard g(ahead_lock_);
        auto it = ahead_.find(copy);
        if (it != ahead_.end()) {
            add(C::Used, 1);
            idle_less(it->second.bytes);
            copy->in_ahead.store(false, RELAXED);
            ahead_.erase(it);
        }
    }
    if (ns < 1'000'000) return;
    add(C::SlowFetch, 1);
    add(C::SlowFetchNs, ns);
    std::optional<std::pair<uint64_t, Note>> found;
    {
        std::lock_guard g(noted_lock_);
        auto it = noted_.upper_bound(address);
        if (it != noted_.begin()) {
            --it;
            if (it->second.end > address) found = *it;
        }
    }
    if (!found) {
        lead_[0].fetch_add(1, RELAXED);
        add(C::SlowNotHanded, 1);
        return;
    }
    auto [start, note] = *found;
    double lead = began > note.first ? double(began - note.first) / 1e6 : 0.0;
    size_t bucket = lead < 1.0 ? 1 : lead < 5.0 ? 2 : lead < 20.0 ? 3 : lead < 100.0 ? 4 : 5;
    lead_[bucket].fetch_add(1, RELAXED);
    if (lead >= double(lead_ms())) add(C::Covered, 1);
    if (mode() != 2) return;
    if (start != address || note.end != address + len) {
        add(C::SlowOtherRange, 1);
        return;
    }
    switch (note.state) {
    case State::Queued:
    case State::Making:
        add(C::SlowNotFinished, 1);
        break;
    case State::Skipped:
        add(C::SlowSkipped, 1);
        break;
    case State::Made:
    case State::Found:
        if (note.id != size_t(copy)) {
            add(C::SlowOtherCopy, 1);
            // The one made ahead still alive: the table holds two (must be
            // zero).
            std::lock_guard g(ahead_lock_);
            if (ahead_.contains(reinterpret_cast<Shadow*>(note.id))) add(C::OtherCopyAlive, 1);
        }
        // (Made ahead and the draw still slow: the fetch's other parts, e.g.
        // the table's lock; the view hold's fetch split says which.)
        break;
    case State::NoCopy:
        break;
    }
}

}  // namespace vicious::gpu::mirror

using namespace vicious::gpu::mirror;

extern "C" {

// The descriptor host's and viewhold's calls.
int32_t vicious_gpu_bufahead_on(void) { return bufahead_on() ? 1 : 0; }
int32_t vicious_gpu_bufahead_drawing(void) { return bufahead_drawing() ? 1 : 0; }
void vicious_gpu_bufahead_drawing_end(void) { bufahead_drawing_end(); }
void vicious_gpu_bufahead_written(uint64_t address, uint64_t len) { bufahead_written(address, len); }
uint64_t vicious_gpu_bufahead_fetch_begin(void) { return bufahead_fetch_begin(); }
// copy: the copy the fetch found, null none.
void vicious_gpu_bufahead_fetch_end(uint64_t began, uint64_t address, uint64_t len, const void* copy) {
    bufahead_fetch_end(began, address, len, static_cast<Shadow*>(const_cast<void*>(copy)));
}

}  // extern "C"

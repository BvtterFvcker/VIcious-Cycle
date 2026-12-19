// The title's graphics heap as one buffer in the card's memory, fed from title
// memory at the moments the title states a range of it written.
//
// Title memory stays what the title reads and writes. The heap's title buffer
// (the title's resource over its transient pool, frame heaps and pools) gets
// one buffer in the card's memory, which shaders bind and which is the
// layer's only copy of it (shadow: the fed heap). Its whole range goes up once
// when it is made (heapfeed_fill). After that the title-side hooks call
// heapfeed_written with each range the title announces: the bytes are taken
// from title memory into upload memory at once, on the caller's thread, and a
// copy of them into the card buffer is queued. Ahead of every host submission
// the copies queued so far go to the copy queue (the host's copy_send), and
// the submission's queue waits for them. Nothing comes back from the card and
// nothing is compared: the card's own writes live in the card buffer alone,
// and the ranges the card alone writes (the title's frame heaps 4 and 5,
// heapfeed_cards_own) are never a copy's destination.
//
// The feed knows nothing of the title's structures: the hooks turn the
// title's calls into byte ranges.
//
// In a GPU upload heap (VICIOUS_REBAR_HEAP, Hydrogen phase 8.1b.4b; on unless
// 0, where the device has them: Resizable BAR): the card buffer is card
// memory the CPU writes straight into, mapped for the run. Each region keeps
// its rule: the card's own ranges are never written by the CPU (as above);
// every range the title announces, the transient pool and the views' instance
// lists each frame as the material constants and the record pool now and
// then, is written from title memory into the card buffer at the
// announcement, on the caller's thread under the feed's lock (so a later
// write of the same bytes holds later bytes): no upload memory, no copy
// queue, no submission waiting behind copies. The card reads the heap at its
// own memory's speed. Without GPU upload heaps the heap is in place as before
// (or fed through the copy queue with VICIOUS_NATIVE_PLACE=off).
//
// The feed's lock protects what the feed holds; upload memory is made with no
// lock held, since every submission takes the lock, and the range it was made
// for is worked out again under the lock before it is cut (Feed).
//
// Diagnostics builds, VICIOUS_HEAP_CHECK=1: the feed keeps a model in the PC's
// memory of every byte it queued, the first fill's included, and at each flip
// (heapfeed_flipped) compares title memory with it over the heap's range but
// the transient pool (heapfeed_transient_pool), whose pages of contexts still
// recording differ rightly. A difference is a CPU write no announcement
// carried; one in the card's own ranges is a CPU write where the design has
// the CPU write nothing. And at each list's submission (Reads) it compares
// title memory with the model over the ranges of the heap the list's binds
// read, the transient pool's included: a difference there is bytes a list is
// sent to read that had not gone up as they are, announced after the list or
// written after their announcement.
//
// Such a difference is one of three things, which the submission alone cannot
// tell apart: bytes the title wrote for the list's frame and announced only
// after the submission (the card is stale for the list); bytes inside a wide
// view that no shader of the list reads; bytes the title already wrote for a
// later frame, or a list submitted late (a part a queue held behind a wait).
// So each differing range is said with the list's host queue, whether it is a
// released part, how many frame-heap flips lie between the recording of its
// binds and its submission, the program whose bind asked and the runs of
// differing bytes in it (where in a view they lie); and it is followed
// (Follow) to the announcements that cover its runs afterwards: which
// announcement, before the list's flight landed or by which flip, and whether
// it carried the bytes the list was sent beside, or never within FOLLOW_FLIPS
// flips.
#include "gpu/mirror/shadow.h"

#include <map>

namespace vicious::gpu::mirror {

namespace {

constexpr const char* TARGET = "vicious_gpu::heapfeed";
constexpr auto RELAXED = std::memory_order_relaxed;

// What the title's announcement was (for the counts only); the hooks' Event.
enum class Event : uint8_t {
    // A cache write-back of cached heap memory.
    WriteBack,
    // The frame heaps' flip: what was allocated after the write-back job.
    Flip,
    // A transient page released.
    TransientRelease,
    // A kept transient page at a kick, up to its cursor.
    TransientKick,
    // A transient page its context retired and still holds, at the enqueue of
    // lists that read it.
    TransientRetired,
    // The material constants pool.
    Material,
    // The record pool.
    RecordPool,
    // The instance lists a view's finish job fills (frame heap 5).
    InstanceLists,
    // A write of the layer's own into title memory (heapfeed_layer_wrote).
    Layer,
};
constexpr size_t EVENTS = 9;

#ifdef VICIOUS_DIAGNOSTICS
// The announcement in words, for the check's lines.
const char* event_words(Event e) {
    switch (e) {
    case Event::WriteBack: return "a cache write-back";
    case Event::Flip: return "the frame heaps' flip";
    case Event::TransientRelease: return "a transient release";
    case Event::TransientKick: return "a transient kick";
    case Event::TransientRetired: return "a retired transient page at an enqueue";
    case Event::Material: return "the material constants";
    case Event::RecordPool: return "the record pool";
    case Event::InstanceLists: return "a view's instance lists";
    case Event::Layer: return "a write of ours";
    }
    return "?";
}
#endif

// Whether the title-side hooks are all in (heapfeed_hooked).
std::atomic<bool> hooked_{false};
// Whether the heap is not fed: said once, at the first ask for its title
// buffer that finds it cannot be (heapfeed_feeding, heapfeed_refused).
std::atomic<bool> not_fed_{false};

// A named part of the heap's title memory, [from, to), for the check's report
// (heapfeed_regions). The name is the hooks' (a 'static str).
struct Region {
    std::string_view name;
    size_t from = 0, to = 0;
};

// A copy queued: len bytes from offset of upload buffer buffer (cut from arena
// arena, -1 a buffer of its own), to offset at of the card buffer.
struct Queued {
    Com<ID3D12Resource> buffer;
    uint64_t offset = 0;
    int64_t arena = -1;
    uint64_t at = 0;
    uint64_t len = 0;
};

// The card buffer and what it is of.
struct Heap {
    // Title memory [start, end): the heap's title buffer.
    size_t start = 0, end = 0;
    // Its copy, the fed heap (Shadow::fed), which holds the card buffer.
    ShadowRef shadow;
};

#ifdef VICIOUS_DIAGNOSTICS
// A program whose bind asked for a range: its stage and the first 8 bytes of
// its hash, as other lines print programs.
struct Program {
    std::string_view stage;
    uint64_t hash = 0;
    bool operator==(const Program&) const = default;
};

std::string program_words(const std::optional<Program>& program) {
    if (!program) return "no program (a bind outside a stage's roots and tables)";
    return std::format("{} {:016x}", program->stage, program->hash);
}

// Who asked for a range: the bind's kind (askwhy), and the program whose bind
// it was.
struct Asker {
    const char* who = "";
    std::optional<Program> program;
    bool operator==(const Asker& o) const { return std::strcmp(who, o.who) == 0 && program == o.program; }
};

// The list being submitted, for the check (Reads::check): its host queue
// (SIZE_MAX: not known), whether it is a part a queue held and released, its
// submission's number, and FLIPS when its binds were recorded.
struct Sent {
    size_t queue = SIZE_MAX;
    bool held = false;
    uint64_t number = 0;
    uint64_t recorded = 0;
};

// Differing bytes less than this far apart are one run.
constexpr size_t RUN_GAP = 16;
// The runs of a differing range said and followed, at most: its first.
constexpr size_t RUNS = 8;
// The bytes of title memory kept from a run's start at the submission,
// against which an announcement's are held (Stated::same).
constexpr size_t SAMPLE = 16;
// The flips after a submission over which its differing ranges are followed:
// as many as a frame heap has buffers at most, so a range of a frame heap is
// not followed into its buffer's next frame.
constexpr uint64_t FOLLOW_FLIPS = 3;
// The differing ranges followed at once, at most; more are counted.
constexpr size_t FOLLOW_MOST = 4096;

// The frame heaps' flips since the check began (heapfeed_flipped): the clock
// the check measures lists and announcements by. The title records the lists
// of frame k between the flip that begins k and the next one, and states
// frame k's frame-heap bytes final at its write-back job (after the first
// flip) and at the next flip's ranges.
std::atomic<uint64_t> flips_{0};

// An announcement (heapfeed_written) that covered the first byte of a run of
// differing bytes after the list's submission.
struct Stated {
    Event event = Event::Layer;
    // Whether the list's flight had landed.
    bool landed = false;
    // Flips between the submission and the announcement.
    uint64_t flips = 0;
    // Whether the announcement carried, from the run's start, the bytes title
    // memory held at the submission: the bytes the list was sent beside are
    // the ones the title stated final then.
    bool same = false;
};

// A run of differing bytes of a followed range: title memory [from, to), the
// first SAMPLE bytes from from at the submission (n of them), and the first
// announcement that covered from.
struct Run {
    size_t from = 0, to = 0;
    std::array<uint8_t, SAMPLE> now{};
    uint8_t n = 0;
    std::optional<Stated> stated;
};

// A differing range of a list's reads, followed from the list's submission
// until each of its runs is stated or FOLLOW_FLIPS flips have passed.
struct Followed {
    // Its number in the lines.
    uint64_t id = 0;
    // Whether the range was said in full: its outcome is said too.
    bool said = false;
    // Title memory [at, at + len), in the heap's part part.
    size_t at = 0, len = 0;
    std::string_view part;
    Asker asker;
    Sent sent;
    // FLIPS at the submission.
    uint64_t flip = 0;
    std::vector<Run> runs;
    // The range's runs beyond those followed.
    uint32_t more = 0;

    // The line said when a range said in full is settled.
    std::string line() const {
        size_t stated = 0;
        std::string runs_text;
        for (const Run& r : runs) {
            if (r.stated) stated++;
            if (!runs_text.empty()) runs_text += ", ";
            std::string place = std::format("+{:#x} ({} bytes)", r.from - at, r.to - r.from);
            if (!r.stated) {
                runs_text += place + ": not stated";
            } else {
                const Stated& s = *r.stated;
                runs_text += std::format("{}: {} {} {} flips after the submission, {} bytes", place,
                                         event_words(s.event),
                                         s.landed ? "after its flight landed," : "before its flight landed,", s.flips,
                                         s.same ? "the same" : "other");
            }
        }
        return std::format(
            "the fed graphics heap's range {} ({:#x} bytes at {:#x} in {}, read by a {} of {}, submission {}) followed "
            "to the title's statements: {} of its first {} runs of differing bytes (of {}) stated by the flip {} after "
            "the submission: {}",
            id, len, at, part, asker.who, program_words(asker.program), sent.number, stated, runs.size(),
            runs.size() + more, FOLLOW_FLIPS, runs_text);
    }
};

// The outcome of a settled range, by its first run: stated before the list's
// flight landed (the same bytes, other bytes), after it landed and before the
// next flip (same, other), by flip FOLLOW_FLIPS (same, other), or not by then.
constexpr size_t OUTCOMES = 7;

size_t outcome(const std::optional<Stated>& stated) {
    if (!stated) return 6;
    if (!stated->landed) return stated->same ? 0 : 1;
    if (stated->flips == 0) return stated->same ? 2 : 3;
    return stated->same ? 4 : 5;
}

// The ranges settled since the last report, by the heap's part, whether the
// list was submitted after a flip that followed its recording, and whether it
// was a released part; and the differing ranges not followed.
struct OutcomeKey {
    std::string_view part;
    bool late = false, held = false;
    bool operator==(const OutcomeKey&) const = default;
};
std::mutex settled_lock_;
std::vector<std::pair<OutcomeKey, std::array<uint64_t, OUTCOMES>>> settled_;
std::atomic<uint64_t> unfollowed_{0};

// The differing ranges being followed, under the feed's lock: a range is added
// at its list's submission (compare), every announcement queued marks the
// runs whose first byte it covers (Follow::stated), and at each flip the
// ranges whose runs are all stated, or whose FOLLOW_FLIPS flips have passed,
// are settled (Follow::flipped).
struct Follow {
    std::vector<Followed> ranges;
    // Each followed run's first byte, its range's place in ranges and its
    // place in that range's runs; sorted by the first byte when sorted.
    struct Index {
        size_t at;
        uint32_t place;
        uint8_t k;
    };
    std::vector<Index> index;
    bool sorted = true;
    uint64_t next = 0;

    // A differing range [at, at + now.size()) of a list's reads at its
    // submission: runs its first runs of differing bytes (offsets from at),
    // more the others, now title memory over it. Its number, unless
    // FOLLOW_MOST are followed already.
    std::optional<uint64_t> add(size_t at, std::span<const uint8_t> now, std::string_view part, const Asker& asker,
                                const Sent& sent, const std::vector<std::pair<size_t, size_t>>& runs, uint32_t more,
                                bool said) {
        if (ranges.size() >= FOLLOW_MOST) {
            unfollowed_.fetch_add(1, RELAXED);
            return std::nullopt;
        }
        uint64_t id = next++;
        uint32_t place = uint32_t(ranges.size());
        Followed f;
        f.id = id;
        f.said = said;
        f.at = at;
        f.len = now.size();
        f.part = part;
        f.asker = asker;
        f.sent = sent;
        f.flip = flips_.load(RELAXED);
        f.more = more;
        for (size_t k = 0; k < runs.size(); k++) {
            auto [from, to] = runs[k];
            Run r;
            size_t n = std::min(SAMPLE, now.size() - from);
            std::memcpy(r.now.data(), now.data() + from, n);
            r.n = uint8_t(n);
            r.from = at + from;
            r.to = at + to;
            index.push_back({at + from, place, uint8_t(k)});
            f.runs.push_back(r);
        }
        sorted = false;
        ranges.push_back(std::move(f));
        return id;
    }

    // An announcement event of [from, to) was queued, its bytes now in model
    // (the heap's from start): each followed run whose first byte it covers and
    // that nothing stated yet is stated by it.
    void stated(size_t from, size_t to, Event event, const std::vector<uint8_t>& model, size_t start) {
        if (index.empty()) return;
        if (!sorted) {
            std::sort(index.begin(), index.end(), [](const Index& a, const Index& b) { return a.at < b.at; });
            sorted = true;
        }
        uint64_t flips = flips_.load(RELAXED), finished = vicious_gpu_finished();
        auto first = std::partition_point(index.begin(), index.end(), [&](const Index& r) { return r.at < from; });
        for (auto it = first; it != index.end() && it->at < to; ++it) {
            Followed& range = ranges[it->place];
            Run& run = range.runs[it->k];
            if (run.stated) continue;
            size_t n = std::min<size_t>(run.n, to - it->at);
            Stated s;
            s.event = event;
            s.landed = finished >= range.sent.number;
            s.flips = flips > range.flip ? flips - range.flip : 0;
            s.same = std::memcmp(model.data() + (it->at - start), run.now.data(), n) == 0;
            run.stated = s;
        }
    }

    // Flip now (FLIPS): the ranges whose runs are all stated, or whose
    // FOLLOW_FLIPS flips have passed, are settled and counted; the lines of
    // those said in full come back.
    std::vector<std::string> flipped(uint64_t now) {
        std::vector<std::string> lines;
        size_t before = ranges.size();
        {
            std::lock_guard g(settled_lock_);
            std::erase_if(ranges, [&](const Followed& r) {
                bool open = std::any_of(r.runs.begin(), r.runs.end(), [](const Run& run) { return !run.stated; });
                if (now < r.flip + FOLLOW_FLIPS && open) return false;
                OutcomeKey key{r.part, r.flip > r.sent.recorded, r.sent.held};
                auto at = std::find_if(settled_.begin(), settled_.end(), [&](const auto& s) { return s.first == key; });
                if (at == settled_.end()) {
                    settled_.push_back({key, {}});
                    at = std::prev(settled_.end());
                }
                at->second[outcome(r.runs.empty() ? std::nullopt : r.runs.front().stated)]++;
                if (r.said) lines.push_back(r.line());
                return true;
            });
        }
        if (ranges.size() != before) {
            index.clear();
            for (size_t place = 0; place < ranges.size(); place++)
                for (size_t k = 0; k < ranges[place].runs.size(); k++)
                    index.push_back({ranges[place].runs[k].from, uint32_t(place), uint8_t(k)});
            sorted = false;
        }
        return lines;
    }
};
#endif

// What the feed holds, under one lock: an announcement takes its bytes and
// queues its copy under it, so the copies are queued in the order the bytes
// were taken, whatever threads announce.
//
// The lock protects what the feed holds; the host's calls that make memory
// (upload memory, staging) are made with no lock held, since every submission
// takes this lock (heapfeed_send). Where a range needs upload memory not yet
// made, the announcement lets the lock go, has it made, takes the lock again
// and goes on from that range (heapfeed_written, heapfeed_fill).
struct Feed {
    std::optional<Heap> heap;
    std::vector<Queued> queued;
    // The ranges the card alone writes, [from, to), sorted and apart
    // (heapfeed_cards_own).
    std::vector<std::pair<size_t, size_t>> cards_own;
    // In a GPU upload heap: the card buffer's first byte for the CPU, where
    // queue writes the bytes; null when fed through the copy queue.
    uint8_t* mapped = nullptr;
#ifdef VICIOUS_DIAGNOSTICS
    // The heap's named parts (heapfeed_regions), for the check's report.
    std::vector<Region> regions;
    // With the check: the heap's bytes as the feed queued them, from the
    // heap's start.
    std::optional<std::vector<uint8_t>> model;
    // With the check: the differing ranges of lists' reads being followed to
    // the announcements that cover them.
    Follow follow;
#endif

    bool queue(size_t start, size_t from, size_t to, StagingMade& made, uint64_t want[2]);
};

std::mutex feed_lock_;
Feed feed_;

// The transient pool's title range [from, to) (heapfeed_transient_pool).
std::atomic<uint64_t> transient_[2];

// The heap's title range [start, end) once its card buffer is made (0, 0
// before): asked with no lock. Set once, under the feed's lock.
std::atomic<uint64_t> range_[2];

// Whether copies are queued (asked at every submission).
std::atomic<bool> queued_{false};

// Since the last frame line: per Event, copies queued and their bytes; then
// ranges refused (in the card's own memory) and their bytes; ranges dropped
// before the card buffer was made and their bytes; reads of title memory that
// faulted and went through the kernel; microseconds the feed's lock was held
// by announcements.
constexpr size_t COUNTS = 2 * EVENTS + 6;
std::atomic<uint64_t> counts_[COUNTS];
constexpr size_t REFUSED = 2 * EVENTS;
constexpr size_t DROPPED = 2 * EVENTS + 2;
constexpr size_t FAULTED = 2 * EVENTS + 4;
constexpr size_t HELD_US = 2 * EVENTS + 5;

void count(size_t at, uint64_t n) { counts_[at].fetch_add(n, RELAXED); }

// Upload buffers made for the feed since the start: arenas, buffers of their
// own; and their bytes.
std::atomic<uint64_t> made_[4];

// The staging's note of an upload buffer made.
void uploads_made(void*, int32_t arena, uint64_t bytes) {
    size_t i = arena != 0 ? 0 : 1;
    made_[i].fetch_add(1, RELAXED);
    made_[2 + i].fetch_add(bytes, RELAXED);
}

// The feed's upload memory (staging.cpp), made at the first cut.
void* staging() {
    static const char NAME[] = "upload memory of the fed graphics heap";
    static void* handle = vicious_gpu_staging_new(NAME, sizeof NAME - 1, uploads_made, nullptr);
    return handle;
}

// The fed heap's copy once its card buffer is made, with no lock: it is made
// once and never let go (the feed holds it for the run), so what is made on
// its buffer or answers with it needs no count of its own. Its handle, made
// at the first ask, is kept for the run too.
std::atomic<Shadow*> fed_{nullptr};
std::atomic<const void*> fed_arc_{nullptr};

// Copies len bytes of title memory at src into dst (upload memory of ours).
// The source lies in the heap's range, which the runtime's views showed whole
// when the card buffer was made and which stays reserved for the run, so it is
// read where it is; a fault all the same goes to the kernel's read, and a
// range the kernel cannot read either is zeros.
void take(size_t src, uint8_t* dst, size_t len) {
    if (safecopy_copy_known(reinterpret_cast<const uint8_t*>(src), dst, len)) return;
    count(FAULTED, 1);
    if (!read_title(reinterpret_cast<const uint8_t*>(src), dst, len)) std::memset(dst, 0, len);
}

// Title bytes [from, to) of the heap into upload memory, and their copy
// queued, in this one section of the feed's lock. made: upload memory made for
// this range's want with the lock let go, taken first; what of it is not used
// stays there for the caller to drop with the lock let go. False: the range
// needs upload memory not yet made (want filled), and nothing was taken or
// queued.
bool Feed::queue(size_t start, size_t from, size_t to, StagingMade& made, uint64_t want[2]) {
    uint64_t len = to - from;
    // In a GPU upload heap: straight into the card buffer (write-combined:
    // written once, never read back), nothing queued.
    if (mapped) {
        uint8_t* into = mapped + (from - start);
#ifdef VICIOUS_DIAGNOSTICS
        if (model) {
            uint8_t* beside = model->data() + (from - start);
            take(from, beside, len);
            std::memcpy(into, beside, len);
            return true;
        }
#endif
        take(from, into, len);
        return true;
    }
    vicious_gpu_piece piece{};
    if (!staging_cut_from(staging(), len, made, piece, want)) return false;
    Queued q;
    q.buffer = Com<ID3D12Resource>(static_cast<ID3D12Resource*>(piece.buffer));
    q.offset = piece.offset;
    q.arena = piece.arena;
    q.at = from - start;
    q.len = len;
#ifdef VICIOUS_DIAGNOSTICS
    // With the check: taken into the model, and from there into the upload
    // memory (write-combined: not read back).
    if (model) {
        uint8_t* beside = model->data() + (from - start);
        take(from, beside, to - from);
        std::memcpy(piece.data, beside, to - from);
        queued.push_back(std::move(q));
        queued_.store(true, std::memory_order_release);
        return true;
    }
#endif
    take(from, piece.data, to - from);
    queued.push_back(std::move(q));
    queued_.store(true, std::memory_order_release);
    return true;
}

// No upload memory could be made for a range of the heap: it did not go up
// (said once).
void no_upload_memory() {
    static std::once_flag said;
    std::call_once(said, [] {
        logf(Level::Warn, TARGET, "the fed graphics heap: no upload memory; a range did not go up (said once)");
    });
}

// [from, to) without the ranges in skip (sorted and apart), in order.
std::vector<std::pair<size_t, size_t>> outside(size_t from, size_t to, const std::vector<std::pair<size_t, size_t>>& skip) {
    std::vector<std::pair<size_t, size_t>> out;
    size_t at = from;
    for (auto [a, b] : skip) {
        if (!(a < to && b > from)) continue;
        if (a > at) out.emplace_back(at, a);
        at = std::max(at, b);
    }
    if (at < to) out.emplace_back(at, to);
    return out;
}

// How the copies of the sends since the last line lie in the card buffer
// (lie): sends, their copies; of the copies, sorted by where they go in their
// send and each held against the furthest byte those before it reach, those
// that begin before it, at it (and of these, those whose upload piece also
// begins where that copy's ends), within LIE_NEAR bytes behind it and those
// bytes, within LIE_CLOSE and those bytes, and further.
std::atomic<uint64_t> lie_[10];
constexpr uint64_t LIE_NEAR = 64;
constexpr uint64_t LIE_CLOSE = 4096;

// Counts how the copies of one send lie in the card buffer (lie_), for what
// fewer and larger copies could be: copies that touch are one copy if their
// upload pieces touch as well; copies with a gap between are one only by a
// copy that writes the gap too.
void lie(const std::vector<Queued>& queued) {
    std::vector<const Queued*> order;
    order.reserve(queued.size());
    for (const Queued& q : queued) order.push_back(&q);
    std::sort(order.begin(), order.end(), [](const Queued* a, const Queued* b) { return a->at < b->at; });
    std::array<uint64_t, 10> c{};
    c[0] = 1;
    c[1] = order.size();
    // The copy before that reaches furthest.
    const Queued* reach = nullptr;
    for (const Queued* q : order) {
        if (reach) {
            uint64_t end = reach->at + reach->len;
            if (q->at < end) {
                c[2]++;
            } else if (q->at == end) {
                c[3]++;
                if (q->buffer.get() == reach->buffer.get() && q->offset == reach->offset + reach->len) c[4]++;
            } else if (uint64_t gap = q->at - end; gap <= LIE_NEAR) {
                c[5]++;
                c[6] += gap;
            } else if (gap <= LIE_CLOSE) {
                c[7]++;
                c[8] += gap;
            } else {
                c[9]++;
            }
            if (q->at + q->len <= end) continue;
        }
        reach = q;
    }
    for (size_t i = 0; i < 10; i++) lie_[i].fetch_add(c[i], RELAXED);
}

// Behind heapfeed_line, where sends were counted (lie).
void lie_line(double frames) {
    std::array<double, 10> c{};
    for (size_t i = 0; i < 10; i++) c[i] = double(lie_[i].exchange(0, RELAXED)) / frames;
    if (c[0] == 0.0) return;
    logf(Level::Info, TARGET,
         "the fed graphics heap's copies by where they lie (VICIOUS_CARD_TIMES), per frame: {:.1f} sends of {:.1f} "
         "copies; sorted by where they go in their send, each against the furthest byte those before it reach: "
         "{:.1f} begin before it, {:.1f} at it ({:.1f} of them with their upload pieces touching too), {:.1f} within "
         "{} bytes behind it ({:.0f} bytes between), {:.1f} within {} ({:.1f} KB between), {:.1f} further; the first "
         "of each send and those further make {:.1f} blocks",
         c[0], c[1], c[2], c[3], c[4], c[5], LIE_NEAR, c[6], c[7], LIE_CLOSE, c[8] / 1e3, c[9], c[0] + c[9]);
}

#ifdef VICIOUS_DIAGNOSTICS
// With the check: the program whose stage this thread binds (Binding).
thread_local std::optional<Program> program_;
// With the check: the submission this thread prepares: its host queue
// (Submitting, SIZE_MAX none), and whether its lists are a part a queue held
// behind a wait and released (Released).
thread_local size_t submitting_queue_ = SIZE_MAX;
thread_local bool submitting_held_ = false;

// The check's counts since the last report: flips checked, bytes that
// differed, the 4 KiB pages they lay in, and of the bytes those in the card's
// own ranges.
std::atomic<uint64_t> checked_[4];

// The reads' counts since the last report: ranges compared and their bytes;
// ranges that differed, their differing bytes, and of the ranges those in the
// transient pool; asks left out for no size, for their kind; ranges cut for
// the card's own memory; ranges that could not be read; asks left out for
// their width.
std::atomic<uint64_t> reads_[10];
namespace reads {
constexpr size_t RANGES = 0;
constexpr size_t BYTES = 1;
constexpr size_t DIFFER = 2;
constexpr size_t DIFFER_BYTES = 3;
constexpr size_t DIFFER_TRANSIENT = 4;
constexpr size_t NO_SIZE = 5;
constexpr size_t KIND = 6;
constexpr size_t OWN = 7;
constexpr size_t UNREAD = 8;
constexpr size_t WIDE = 9;
// The bytes of the widest ask compared.
constexpr uint64_t WIDEST = 1 << 20;
// The differing ranges said in full between two reports, at most: this many
// for each part of the heap, none of them said before (the ranges of a run's
// start do not use up the world's).
constexpr uint32_t SAID_MOST = 8;
// And in a whole run, at most: each differing range is looked for among those
// said.
constexpr size_t SAID_IN_ALL = 1024;
// The readers the report names, the most differing ranges first.
constexpr size_t READERS_SAID = 16;
}  // namespace reads

// A reader of a differing range in the tally: who asked, the heap's part, the
// host queue, whether the list was a released part, and whether it was
// submitted after a flip that followed the recording of its binds.
struct ReaderKey {
    Asker asker;
    std::string_view part;
    size_t queue = 0;
    bool held = false, late = false;
    bool operator==(const ReaderKey&) const = default;
};

// The differing ranges and their differing bytes since the last report, by
// reader.
std::mutex reads_by_lock_;
std::vector<std::pair<ReaderKey, std::pair<uint64_t, uint64_t>>> reads_by_;

// The differing ranges said in full so far (their first address and bytes),
// and how many of each part of the heap since the last report
// (reads::SAID_MOST).
std::mutex reads_said_lock_;
std::vector<std::pair<size_t, size_t>> said_ranges_;
std::vector<std::pair<std::string_view, uint32_t>> said_parts_;

// Whether the differing range [a, b) in part is to be said in full: not said
// before, and its part's count not full.
bool say(size_t a, size_t b, std::string_view part) {
    std::lock_guard g(reads_said_lock_);
    if (said_ranges_.size() >= reads::SAID_IN_ALL ||
        std::find(said_ranges_.begin(), said_ranges_.end(), std::make_pair(a, b - a)) != said_ranges_.end())
        return false;
    auto at = std::find_if(said_parts_.begin(), said_parts_.end(), [&](const auto& p) { return p.first == part; });
    if (at == said_parts_.end()) {
        said_parts_.emplace_back(part, 0);
        at = std::prev(said_parts_.end());
    }
    if (at->second >= reads::SAID_MOST) return false;
    at->second++;
    said_ranges_.emplace_back(a, b - a);
    return true;
}

// A host queue's name for the check's lines.
const char* queue_words(size_t queue) {
    if (queue == SIZE_MAX) return "unknown";
    return queue == 1 ? "compute" : "graphics";
}

// At a flip, with the check: title memory over the heap's range but the
// transient pool against the model, under the feed's lock (no announcement
// changes either meanwhile). One line when something differs: the bytes, the
// 4 KiB pages they lie in, those in the card's own ranges, and the first
// sixteen differing bytes with what went up and what is there now.
void check() {
    constexpr size_t CHUNK = 1 << 20;
    std::unique_lock g(feed_lock_);
    Feed& feed = feed_;
    if (!feed.heap || !feed.model) return;
    const Heap& heap = *feed.heap;
    const std::vector<uint8_t>& model = *feed.model;
    std::pair<size_t, size_t> transient{size_t(transient_[0].load(RELAXED)), size_t(transient_[1].load(RELAXED))};
    // Not before the transient pool is known: its pages would be compared.
    if (transient.first >= transient.second) return;
    std::vector<std::pair<size_t, size_t>> skip{transient};
    // The bytes that differ, by named part; the last count is of those in none.
    std::vector<uint64_t> by_part(feed.regions.size() + 1, 0);
    auto own = [&](size_t at) {
        auto it = std::partition_point(feed.cards_own.begin(), feed.cards_own.end(),
                                       [&](const std::pair<size_t, size_t>& r) { return r.second <= at; });
        return it != feed.cards_own.end() && it->first <= at;
    };
    std::vector<uint8_t> now(CHUNK);
    uint64_t bytes = 0, pages = 0, in_own = 0, unread = 0;
    size_t last_page = SIZE_MAX;
    // The first differing bytes: the address, what went up, what title memory
    // holds.
    std::vector<std::tuple<size_t, uint8_t, uint8_t>> first;
    for (auto [a, b] : outside(heap.start, heap.end, skip)) {
        for (size_t at = a; at < b;) {
            size_t n = std::min(b - at, CHUNK);
            const uint8_t* src = reinterpret_cast<const uint8_t*>(at);
            if (!safecopy_copy_known(src, now.data(), n) && !read_title(src, now.data(), n)) {
                unread += n;
                at += n;
                continue;
            }
            const uint8_t* was = model.data() + (at - heap.start);
            if (std::memcmp(now.data(), was, n) != 0) {
                for (size_t i = 0; i < n; i++) {
                    if (now[i] == was[i]) continue;
                    size_t address = at + i;
                    bytes++;
                    if ((address >> 12) != last_page) {
                        last_page = address >> 12;
                        pages++;
                    }
                    in_own += own(address) ? 1 : 0;
                    size_t part = feed.regions.size();
                    for (size_t r = 0; r < feed.regions.size(); r++)
                        if (address >= feed.regions[r].from && address < feed.regions[r].to) {
                            part = r;
                            break;
                        }
                    by_part[part]++;
                    if (first.size() < 16) first.emplace_back(address, was[i], now[i]);
                }
            }
            at += n;
        }
    }
    std::string parts;
    for (size_t i = 0; i < by_part.size(); i++) {
        if (by_part[i] == 0) continue;
        if (!parts.empty()) parts += ", ";
        std::string_view name = i < feed.regions.size() ? feed.regions[i].name : "elsewhere in the heap";
        parts += std::format("{} {}", name, by_part[i]);
    }
    g.unlock();
    uint64_t adds[4] = {1, bytes, pages, in_own};
    for (size_t i = 0; i < 4; i++) checked_[i].fetch_add(adds[i], RELAXED);
    if (bytes > 0 || unread > 0) {
        std::string firsts;
        for (auto [a, went, is] : first) {
            if (!firsts.empty()) firsts += ", ";
            firsts += std::format("{:#x} {:02x}>{:02x}", a, went, is);
        }
        logf(Level::Debug, TARGET,
             "the fed graphics heap at the flip: {} bytes of title memory differ from what went up, in {} pages of 4 "
             "KiB, {} of them in the card's own ranges; by part: {}; the first (address, the byte that went up > the "
             "byte there now) {}; {} bytes could not be read",
             bytes, pages, in_own, parts, firsts, unread);
    }
}

// The ranges a list being submitted reads in the fed heap (the first address,
// the bytes, who asked), outside the card's own: title memory now against the
// model, under the feed's lock (every announcement so far is in the model, and
// its copy goes ahead of the submission). A range that differs is counted by
// its reader (ReaderKey), followed (Follow), and the first reads::SAID_MOST
// apart ones of each part since the last report are said with the list's
// submission, the runs of differing bytes, and sixteen bytes of both from the
// first that differs.
void compare(const std::vector<std::tuple<uint64_t, uint64_t, Asker>>& ranges, const Sent& sent) {
    auto add = [](size_t at, uint64_t n) { reads_[at].fetch_add(n, RELAXED); };
    std::lock_guard g(feed_lock_);
    Feed& feed = feed_;
    if (!feed.heap || !feed.model) return;
    const Heap& heap = *feed.heap;
    const std::vector<uint8_t>& model = *feed.model;
    std::pair<size_t, size_t> transient{size_t(transient_[0].load(RELAXED)), size_t(transient_[1].load(RELAXED))};
    uint64_t flips = flips_.load(RELAXED);
    uint64_t late = flips > sent.recorded ? flips - sent.recorded : 0;
    std::vector<uint8_t> now;
    for (const auto& [address, len, asker] : ranges) {
        size_t from = std::max(size_t(address), heap.start);
        uint64_t reach = address > UINT64_MAX - len ? UINT64_MAX : address + len;
        size_t to = std::min(size_t(reach), heap.end);
        if (from >= to) continue;
        auto pieces = outside(from, to, feed.cards_own);
        size_t kept = 0;
        for (auto [a, b] : pieces) kept += b - a;
        if (kept < to - from) add(reads::OWN, 1);
        for (auto [a, b] : pieces) {
            now.resize(b - a);
            const uint8_t* src = reinterpret_cast<const uint8_t*>(a);
            if (!safecopy_copy_known(src, now.data(), b - a) && !read_title(src, now.data(), b - a)) {
                add(reads::UNREAD, 1);
                continue;
            }
            add(reads::RANGES, 1);
            add(reads::BYTES, b - a);
            const uint8_t* went = model.data() + (a - heap.start);
            if (std::memcmp(now.data(), went, b - a) == 0) continue;
            // The differing bytes, and their runs (offsets from a): the first
            // RUNS kept, the others counted.
            std::vector<std::pair<size_t, size_t>> runs;
            uint64_t differing = 0;
            uint32_t more = 0;
            std::optional<size_t> end;
            bool kept_run = false;
            for (size_t i = 0; i < b - a; i++) {
                if (now[i] == went[i]) continue;
                differing++;
                if (end && i < *end + RUN_GAP) {
                    if (kept_run && !runs.empty()) runs.back().second = i + 1;
                } else {
                    kept_run = runs.size() < RUNS;
                    if (kept_run) runs.emplace_back(i, i + 1);
                    else more++;
                }
                end = i + 1;
            }
            size_t first = runs.empty() ? 0 : runs.front().first;
            bool in_transient = a >= transient.first && a < transient.second;
            std::string_view part = "elsewhere in the heap";
            if (in_transient) {
                part = "the transient pool";
            } else {
                for (const Region& r : feed.regions)
                    if (a >= r.from && a < r.to) {
                        part = r.name;
                        break;
                    }
            }
            add(reads::DIFFER, 1);
            add(reads::DIFFER_BYTES, differing);
            add(reads::DIFFER_TRANSIENT, in_transient ? 1 : 0);
            {
                ReaderKey key{asker, part, sent.queue, sent.held, late > 0};
                std::lock_guard gb(reads_by_lock_);
                auto it = std::find_if(reads_by_.begin(), reads_by_.end(), [&](const auto& r) { return r.first == key; });
                if (it != reads_by_.end()) {
                    it->second.first++;
                    it->second.second += differing;
                } else {
                    reads_by_.push_back({key, {1, differing}});
                }
            }
            bool said = say(a, b, part);
            auto id = feed.follow.add(a, now, part, asker, sent, runs, more, said);
            if (said) {
                auto hex = [&](const uint8_t* bytes, size_t n) {
                    std::string out;
                    for (size_t i = first; i < std::min(n, first + 16); i++) out += std::format("{:02x}", bytes[i]);
                    return out;
                };
                std::string places;
                for (auto [x, y] : runs) {
                    if (!places.empty()) places += ", ";
                    places += std::format("+{:#x} ({} bytes)", x, y - x);
                }
                logf(Level::Warn, TARGET,
                     "the fed graphics heap at a list's submission (frame {}, submission {} to the {} queue{}, {} "
                     "flips after its binds were recorded): the {:#x} bytes at {:#x} in {} that a {} of {} reads "
                     "differ from what went up in {} bytes, in {} runs (bytes under {} apart are one run), the first "
                     "{}; at +{:#x}: went up {}, there now {}; the ask was {:#x} bytes at {:#x}; {}",
                     frame_current(), sent.number, queue_words(sent.queue),
                     sent.held ? ", a part held behind a wait and released" : "", late, b - a, a, part, asker.who,
                     program_words(asker.program), differing, runs.size() + more, RUN_GAP, places, first,
                     hex(went, b - a), hex(now.data(), b - a), len, address,
                     id ? std::format("followed as range {}", *id) : std::format("not followed ({} are)", FOLLOW_MOST));
            }
        }
    }
}

// With the check: the ranges of the fed heap a list's binds read (each ask of
// the fed heap's copy), each once, compared with the model at the list's
// submission (Reads::check). Left out: asks that declare no size, asks of
// what the card writes (unordered views, a copy's destination), asks spanning
// a whole copy, and asks of more than reads::WIDEST bytes (a view of a pool, a
// frame heap or the heap itself that its stage reads a part of by an index:
// most of it is other lists' memory, some still being written), each counted.
// A range asked for twice in a list is its first asker's.
class Reads {
public:
    // A bind asks for len bytes at title address address of the fed heap (cut
    // to the heap's end), by ask, for the program this thread binds.
    void note(uint64_t address, uint64_t len, Ask ask) {
        if (ask.who == Who::RootUav || ask.who == Who::TableUav || ask.who == Who::CopyDest ||
            ask.who == Who::HeapViews || ask.who == Who::RtWhole) {
            reads_[reads::KIND].fetch_add(1, RELAXED);
            return;
        }
        if (ask.declared == UINT64_MAX) {
            reads_[reads::NO_SIZE].fetch_add(1, RELAXED);
            return;
        }
        len = std::min(len, ask.declared);
        if (len > reads::WIDEST) {
            reads_[reads::WIDE].fetch_add(1, RELAXED);
            return;
        }
        if (len != 0 && seen_.insert({address, len}).second) {
            if (ranges_.empty()) recorded_ = flips_.load(RELAXED);
            ranges_.emplace_back(address, len, Asker{who_words(ask.who), program_});
        }
    }

    // At the list's submission, before the copies queued are sent: each
    // range's bytes in title memory against the model, the submission as this
    // thread prepares it (Submitting, Released).
    void check() {
        if (!ranges_.empty())
            compare(ranges_, Sent{submitting_queue_, submitting_held_, vicious_gpu_started(), recorded_});
        ranges_.clear();
        seen_.clear();
    }

    // At the list's reset: the room is kept for the list's next use.
    void reuse() {
        ranges_.clear();
        seen_.clear();
    }

private:
    // The first address, the bytes, and who asked.
    std::vector<std::tuple<uint64_t, uint64_t, Asker>> ranges_;
    struct PairHash {
        size_t operator()(const std::pair<uint64_t, uint64_t>& p) const noexcept {
            return std::hash<uint64_t>()(p.first) ^ (std::hash<uint64_t>()(p.second) * 0x9E3779B97F4A7C15ull);
        }
    };
    std::unordered_set<std::pair<uint64_t, uint64_t>, PairHash> seen_;
    // FLIPS when the first range was noted: the frame the list's binds were
    // recorded in.
    uint64_t recorded_ = 0;
};
#endif

}  // namespace

// ---- what the hooks say

// The title-side hooks are all in: announcements will come. Without this the
// heap is not fed.
namespace {
// The heap is title memory in place (heapfeed_placed): nothing is fed, every
// announcement is only counted.
std::atomic<bool> in_place_{false};
// The card buffer is in a GPU upload heap, written at the announcements
// (VICIOUS_REBAR_HEAP); set once, at the fill.
std::atomic<bool> mapped_{false};
// The GPU upload heap could not be made or filled (heapfeed_rebar_failed).
std::atomic<bool> rebar_failed_{false};
std::atomic<uint64_t> in_place_told_{0};
}  // namespace

void heapfeed_hooked() { hooked_.store(true, RELAXED); }

// Whether the heap is fed here (or is to be, once its title buffer is asked
// for): otherwise a hook has nothing to tell.
bool heapfeed_on() { return hooked_.load(RELAXED) && !not_fed_.load(std::memory_order_acquire); }

// The heap is not fed from now on, for why: each title buffer in it has a host
// copy of its own, as other title memory (said once).
void heapfeed_refused(uint64_t start, uint64_t len, const char* why) {
    if (!not_fed_.exchange(true, std::memory_order_acq_rel))
        logf(Level::Warn, TARGET,
             "the title's graphics heap {:#x}+{:#x} is not fed, its buffers have host copies of their own: {}", start,
             len, why);
}

// Whether the card buffer is made (heapfeed_fill).
bool heapfeed_made() { return range_[1].load(std::memory_order_acquire) != 0; }

// A title buffer [start, start + len) of the graphics heap is asked for a copy
// (shadow): whether the heap is fed. Says once why not.
bool heapfeed_feeding(uint64_t start, uint64_t len) {
    if (not_fed_.load(std::memory_order_acquire)) return false;
    if (heapfeed_made()) return true;
    if (!hooked_.load(RELAXED)) {
        heapfeed_refused(start, len,
                         "the heap events' hooks, the title's statements that a range of the heap is written, are not "
                         "all in for this build (`apps/vicious` `heap_events`)");
        return false;
    }
    if (!vicious_gpu_titleviews_shown(size_t(start), size_t(len))) {
        heapfeed_refused(start, len, "the runtime's views do not show all of its memory");
        return false;
    }
    return true;
}

// A title buffer [start, start + len) of the graphics heap that the fed heap
// does not hold has a host copy of its own beside it (said once: the heap has
// one title buffer over all of it, and that is what is fed).
void heapfeed_beside(uint64_t start, uint64_t len) {
    static std::once_flag said;
    std::call_once(said, [&] {
        logf(Level::Warn, TARGET,
             "the title's graphics heap: a title buffer {:#x}+{:#x} outside the fed heap's range has a host copy of "
             "its own (said once)",
             start, len);
    });
}

// The title's transient pool is [from, to) of title memory: the check leaves
// it out (heapfeed_flipped).
void heapfeed_transient_pool(size_t from, size_t to) {
    transient_[0].store(from, RELAXED);
    transient_[1].store(to, RELAXED);
}

#ifdef VICIOUS_DIAGNOSTICS
// VICIOUS_HEAP_CHECK=1 (diagnostics builds): the check of what went up against
// title memory, at each flip and at each list's submission.
bool heapfeed_check_on() {
    static const bool on = env("VICIOUS_HEAP_CHECK") == "1";
    return on;
}
#endif

// The fed heap shadow (Shadow::fed) is made: it is registered, and its whole
// range goes up from title memory, under the feed's lock (an announcement is
// then either before it, and inside it, or after it, and queued). Its upload
// memory is made first with no lock held (Feed); the lock is then taken
// again, and if another fill came first what was made is dropped with the
// lock let go. False if no upload memory could be had for it (the heap is then
// not fed), or if another fill came first.
bool heapfeed_fill(const ShadowRef& shadow) {
    size_t start = size_t(shadow->start), end = size_t(shadow->start + shadow->len);
    StagingMade made;
    for (;;) {
        std::unique_lock g(feed_lock_);
        Feed& feed = feed_;
        if (feed.heap) {
            g.unlock();
            made.reset();
            return false;
        }
#ifdef VICIOUS_DIAGNOSTICS
        if (heapfeed_check_on()) feed.model.emplace(end - start, uint8_t(0));
#endif
        feed.mapped = shadow->lines ? shadow->lines->mapped : nullptr;
        uint64_t want[2] = {};
        if (!feed.queue(start, start, end, made, want)) {
            feed.mapped = nullptr;
#ifdef VICIOUS_DIAGNOSTICS
            feed.model.reset();
#endif
            g.unlock();
            made.reset();
            made.at = vicious_gpu_staging_make(staging(), want[0], int32_t(want[1]));
            if (!made.at) {
                no_upload_memory();
                return false;
            }
            continue;
        }
#ifdef VICIOUS_DIAGNOSTICS
        if (heapfeed_check_on())
            logf(Level::Debug, TARGET,
                 "the fed graphics heap's check (VICIOUS_HEAP_CHECK=1): title memory against what went up, at each "
                 "flip and at each list's submission over the ranges its binds read");
#endif
        feed.heap = Heap{start, end, shadow};
        // (Before the range: a caller that finds the range finds the copy.)
        Shadow* none = nullptr;
        if (fed_.compare_exchange_strong(none, shadow.get(), std::memory_order_acq_rel)) shadow_retain(shadow.get());
        range_[0].store(start, std::memory_order_release);
        range_[1].store(end, std::memory_order_release);
        const bool mapped = feed.mapped != nullptr;
        mapped_.store(mapped, std::memory_order_release);
        g.unlock();
        made.reset();
        if (mapped)
            logf(Level::Info, TARGET,
                 "the title's graphics heap {:#x}+{:#x}: one buffer in a GPU upload heap (VICIOUS_REBAR_HEAP), the "
                 "title's bytes written into card memory at the title's announcements; no upload memory, no copy "
                 "queue; the card's own ranges never written by the CPU",
                 start, end - start);
        else
            logf(Level::Info, TARGET,
                 "the title's graphics heap {:#x}+{:#x}: one buffer in the card's memory, fed from title memory at the "
                 "title's announcements through the copy queue; nothing compared, nothing fetched back, no guards",
                 start, end - start);
        return true;
    }
}

// The heap's copy is title memory in place (nativeplace_fed, Hydrogen phase
// 8.1b.4a): it is registered as the fed heap is, so that every title buffer
// inside the heap shares it, and from now on nothing is fed: no first fill,
// no copies at the title's announcements, nothing for the copy queue. False
// if another copy came first.
bool heapfeed_placed(const ShadowRef& shadow) {
    size_t start = size_t(shadow->start), end = size_t(shadow->start + shadow->len);
    {
        std::lock_guard g(feed_lock_);
        Feed& feed = feed_;
        if (feed.heap) return false;
        in_place_.store(true, std::memory_order_release);
        feed.heap = Heap{start, end, shadow};
        Shadow* none = nullptr;
        if (fed_.compare_exchange_strong(none, shadow.get(), std::memory_order_acq_rel)) shadow_retain(shadow.get());
        range_[0].store(start, std::memory_order_release);
        range_[1].store(end, std::memory_order_release);
    }
    logf(Level::Info, TARGET,
         "the title's graphics heap {:#x}+{:#x}: title memory in place (VICIOUS_NATIVE_PLACE), the card reads and "
         "writes the title's own bytes; no first fill, no copies at the title's announcements",
         start, end - start);
    return true;
}

// VICIOUS_REBAR_HEAP (on unless 0): the heap in a GPU upload heap, where the
// device has them (asked when it was made) and none failed. Read at the
// heap's making, once a run; said once.
bool heapfeed_rebar_wanted() {
    static const bool wanted = [] {
        const bool on = env("VICIOUS_REBAR_HEAP") != "0";
        const int32_t has = vicious_gpu_host_gpu_upload_heaps();
        logf(Level::Info, TARGET,
             "the title's graphics heap in a GPU upload heap (VICIOUS_REBAR_HEAP) on={} device has GPU upload heaps={}{}",
             on, has == 1, on && has != 1 ? "; in place as before" : "");
        return on && has == 1;
    }();
    return wanted && !rebar_failed_.load(std::memory_order_acquire);
}

void heapfeed_rebar_failed() {
    if (rebar_failed_.exchange(true, std::memory_order_acq_rel)) return;
    logf(Level::Warn, TARGET,
         "the title's graphics heap: its GPU upload heap could not be made or filled (VICIOUS_REBAR_HEAP); in place "
         "as before");
}

// Whether title memory [at, at + len) lies in the fed heap (two loads).
bool heapfeed_holds(uint64_t at, uint64_t len) {
    uint64_t end = range_[1].load(std::memory_order_acquire);
    uint64_t reach = at > UINT64_MAX - len ? UINT64_MAX : at + len;
    return end != 0 && at >= range_[0].load(std::memory_order_acquire) && reach <= end;
}

// The fed heap, if it holds title memory [start, start + len): another title
// buffer inside the heap's shares its copy.
ShadowRef heapfeed_holding(uint64_t start, uint64_t len) {
    if (!heapfeed_holds(start, len)) return {};
    std::lock_guard g(feed_lock_);
    return feed_.heap ? feed_.heap->shadow : ShadowRef();
}

// The fed heap's copy, if title memory [at, at + len) lies in it, with no lock
// (kept for the run: no count taken).
Shadow* heapfeed_copy_holding(uint64_t at, uint64_t len) {
    if (!heapfeed_holds(at, len)) return nullptr;
    return fed_.load(std::memory_order_acquire);
}

// These bytes of title memory, [address, address + len), are final now (event:
// what the title's announcement was). Cut to the heap's range: their copy into
// the card buffer is queued, with the bytes as they are now, ahead of the next
// host submission (in a GPU upload heap: written into the card buffer now); what lies in the card's own ranges (heapfeed_cards_own) is
// refused (counted). Before the card buffer is made they are dropped
// (counted): its first fill carries them. Called from any title thread.
//
// Where a range needs upload memory not yet made, the feed's lock is let go
// while it is made (Feed) and the announcement goes on from that range with
// the lock taken again, the ranges worked out again with the card's own ranges
// as they are then. Each range's bytes are taken and its copy queued in one
// section of the lock, so a later copy of the same bytes holds later bytes.
void heapfeed_written(size_t address, size_t len, uint8_t event_value) {
    if (len == 0 || !heapfeed_on() || event_value >= EVENTS) return;
    // In place: the card reads these bytes where the title wrote them.
    if (in_place_.load(std::memory_order_acquire)) {
        in_place_told_.fetch_add(1, RELAXED);
        return;
    }
    Event event = Event(event_value);
    size_t end = address > SIZE_MAX - len ? SIZE_MAX : address + len;
    // Outside the heap, once its range is known: no lock.
    size_t start = size_t(range_[0].load(std::memory_order_acquire));
    size_t stop = size_t(range_[1].load(std::memory_order_acquire));
    if (stop != 0 && (address >= stop || end <= start)) return;
    // Where the bytes not yet queued begin, and upload memory made for the
    // range there.
    size_t at = address;
    StagingMade made;
    // Whether this announcement is counted among those refused in part.
    bool refused = false;
    for (;;) {
        std::unique_lock g(feed_lock_);
        Feed& feed = feed_;
        auto held = std::chrono::steady_clock::now();
        if (!feed.heap) {
            g.unlock();
            made.reset();
            count(DROPPED, 1);
            count(DROPPED + 1, len);
            return;
        }
        size_t heap_start = feed.heap->start;
        size_t from = std::max(at, heap_start), to = std::min(end, feed.heap->end);
        // The range that wants upload memory, and where it begins.
        std::optional<std::pair<std::array<uint64_t, 2>, size_t>> wanted;
        if (from < to) {
            auto pieces = outside(from, to, feed.cards_own);
            size_t kept = 0;
            for (auto [a, b] : pieces) {
                uint64_t want[2] = {};
                if (feed.queue(heap_start, a, b, made, want)) {
                    kept += b - a;
                    count(2 * size_t(event), 1);
                    count(2 * size_t(event) + 1, b - a);
#ifdef VICIOUS_DIAGNOSTICS
                    // With the check: the differing runs this covers are stated.
                    if (feed.model) feed.follow.stated(a, b, event, *feed.model, heap_start);
#endif
                } else {
                    wanted = std::make_pair(std::array<uint64_t, 2>{want[0], want[1]}, a);
                    break;
                }
            }
            // The card's own bytes passed over in this section.
            size_t passed = (wanted ? wanted->second : to) - from;
            if (kept < passed) {
                if (!refused) {
                    count(REFUSED, 1);
                    refused = true;
                }
                count(REFUSED + 1, passed - kept);
            }
        }
        g.unlock();
        count(HELD_US, uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
                                    std::chrono::steady_clock::now() - held)
                                    .count()));
        // Made for a range that came out otherwise: dropped unlocked.
        made.reset();
        if (!wanted) return;
        made.at = vicious_gpu_staging_make(staging(), wanted->first[0], int32_t(wanted->first[1]));
        if (!made.at) {
            no_upload_memory();
            return;
        }
        at = wanted->second;
    }
}

// The layer itself wrote title memory [at, at + len) on the CPU (a value a
// title list writes when it has run, what a card wrote put back, a title copy
// carried out in memory): what of it lies in the fed heap goes up to the card
// buffer as an announcement does, since title memory is the truth of every
// byte the CPU writes there.
void heapfeed_layer_wrote(size_t at, size_t len) {
    size_t start = size_t(range_[0].load(std::memory_order_acquire));
    size_t end = size_t(range_[1].load(std::memory_order_acquire));
    size_t reach = at > SIZE_MAX - len ? SIZE_MAX : at + len;
    if (end != 0 && at < end && reach > start) heapfeed_written(at, len, uint8_t(Event::Layer));
}

// The set of title address ranges [from, to) the card alone writes (the
// title's frame heaps 4 and 5) is now ranges: what an announcement holds there
// is refused (heapfeed_written). The hooks tell it at each frame flip.
void heapfeed_cards_own(std::span<const std::pair<size_t, size_t>> ranges) {
    std::vector<std::pair<size_t, size_t>> own;
    for (auto r : ranges)
        if (r.first < r.second) own.push_back(r);
    std::sort(own.begin(), own.end());
    std::vector<std::pair<size_t, size_t>> joined;
    joined.reserve(own.size());
    for (auto [a, b] : own) {
        if (!joined.empty() && a <= joined.back().second) joined.back().second = std::max(joined.back().second, b);
        else joined.emplace_back(a, b);
    }
    std::lock_guard g(feed_lock_);
    feed_.cards_own = std::move(joined);
}

// The heap's named parts are now named (the title's frame heaps' buffers and
// pools, as the hooks know them): the check reports the bytes that differ by
// them. The hooks tell it at each frame flip.
void heapfeed_regions([[maybe_unused]] std::span<const vicious_gpu_heapfeed_region> named) {
#ifdef VICIOUS_DIAGNOSTICS
    if (!heapfeed_check_on()) return;
    std::lock_guard g(feed_lock_);
    bool same = feed_.regions.size() == named.size();
    for (size_t i = 0; same && i < named.size(); i++)
        same = feed_.regions[i].from == named[i].from && feed_.regions[i].to == named[i].to;
    if (same) return;
    feed_.regions.clear();
    for (const auto& r : named)
        feed_.regions.push_back({std::string_view(reinterpret_cast<const char*>(r.name), r.name_len), r.from, r.to});
#endif
}

// The title's frame heaps flipped (after the flip's own heapfeed_written
// calls): with the check, title memory is compared with what went up, the flip
// is counted (FLIPS), and the differing ranges of lists' reads that are
// followed far enough are settled (Follow::flipped).
void heapfeed_flipped() {
#ifdef VICIOUS_DIAGNOSTICS
    vicious_gpu_passrec_flip();
    if (heapfeed_check_on() && heapfeed_on()) {
        check();
        uint64_t flips = flips_.fetch_add(1, RELAXED) + 1;
        std::vector<std::string> lines;
        {
            std::lock_guard g(feed_lock_);
            lines = feed_.follow.flipped(flips);
        }
        for (const std::string& line : lines) logf(Level::Debug, TARGET, "{}", line);
    }
#endif
}

// The card buffer (a reference of the caller's), with the title range it is of
// (start, bytes), once it is made.
bool heapfeed_card_buffer(ID3D12Resource*& buffer, uint64_t& start, uint64_t& len) {
    std::lock_guard g(feed_lock_);
    if (!feed_.heap) return false;
    buffer = feed_.heap->shadow->buffer.get();
    buffer->AddRef();
    start = feed_.heap->start;
    len = feed_.heap->end - feed_.heap->start;
    return true;
}

// For the frame line, when the heap is fed: per frame, the copies queued and
// their megabytes by Event, the ranges refused and dropped, and the
// microseconds announcements held the feed's lock. (What the copy queue was
// sent, and the submissions put behind it: the host's copy line.)
void heapfeed_line(double frames) {
    std::array<uint64_t, COUNTS> c{};
    for (size_t i = 0; i < COUNTS; i++) c[i] = counts_[i].exchange(0, RELAXED);
    if (!heapfeed_made()) return;
    auto n = [&](uint64_t v) { return double(v) / frames; };
    if (in_place_.load(std::memory_order_acquire)) {
        logf(Level::Debug, TARGET,
             "the title's graphics heap in place per frame: {:.1f} announcements of the title's, nothing copied",
             n(in_place_told_.exchange(0, RELAXED)));
        lie_line(frames);
        return;
    }
    auto mb = [&](uint64_t v) { return double(v) / 1e6 / frames; };
    auto e = [&](Event ev) { return std::make_pair(n(c[2 * size_t(ev)]), mb(c[2 * size_t(ev) + 1])); };
    auto [w, wm] = e(Event::WriteBack);
    auto [f, fm] = e(Event::Flip);
    auto [r, rm] = e(Event::TransientRelease);
    auto [k, km] = e(Event::TransientKick);
    auto [t, tm] = e(Event::TransientRetired);
    auto [m, mm] = e(Event::Material);
    auto [p, pm] = e(Event::RecordPool);
    auto [i, im] = e(Event::InstanceLists);
    auto [l, lm] = e(Event::Layer);
    logf(Level::Debug, TARGET,
         "the fed graphics heap per frame: {} (MB) at cache write-backs {:.1f} ({:.2f}), the frame heaps' "
         "flip {:.1f} ({:.2f}), transient releases {:.1f} ({:.2f}), transient kicks {:.1f} ({:.2f}), retired transient "
         "pages still held at an enqueue {:.1f} ({:.2f}), the material constants {:.1f} ({:.2f}), the record pool "
         "{:.1f} ({:.2f}), views' instance lists {:.1f} ({:.2f}), writes of ours {:.1f} ({:.2f}); ranges refused in "
         "the card's own memory {:.2f} ({:.3f} MB), dropped before the card buffer was made {:.2f} ({:.3f} MB); the "
         "feed's lock held by announcements {:.0f} microseconds; reads of title memory that faulted {:.2f}",
         mapped_.load(std::memory_order_acquire) ? "written into card memory (GPU upload heap)" : "copies queued", w, wm, f, fm, r, rm, k, km, t, tm, m, mm, p, pm, i, im, l, lm, n(c[REFUSED]), mb(c[REFUSED + 1]),
         n(c[DROPPED]), mb(c[DROPPED + 1]), n(c[HELD_US]), n(c[FAULTED]));
    lie_line(frames);
}

// Whether copies wait for a submission (heapfeed_send).
bool heapfeed_queued() { return queued_.load(std::memory_order_acquire); }

// Ahead of host submission number's lists: every copy queued so far goes to
// the copy queue (the host's copy_send), in the order queued, the staging
// pieces taken by number. The submission's queue goes behind them where its
// lists are sent.
void heapfeed_send(uint64_t number) {
    std::vector<Queued> queued;
    Com<ID3D12Resource> buffer;
    {
        std::lock_guard g(feed_lock_);
        queued_.store(false, std::memory_order_release);
        queued.swap(feed_.queued);
        for (const Queued& q : queued)
            if (q.arena >= 0) vicious_gpu_staging_taken(staging(), q.arena, number);
        if (!feed_.heap) return;
        buffer = Com<ID3D12Resource>(feed_.heap->shadow->buffer.get(), true);
    }
    if (queued.empty()) return;
    if (vicious_gpu_cardzones_times()) lie(queued);
    // VICIOUS_FEED_MERGE (on unless 0): a copy that goes on where the one
    // queued just before it ends, from where that one's upload piece ends,
    // is one copy with it (the same bytes in the same order).
    static const bool merge = env("VICIOUS_FEED_MERGE") != "0";
    std::vector<vicious_gpu_copy_up> copies;
    copies.reserve(queued.size());
    for (const Queued& q : queued) {
        if (merge && !copies.empty()) {
            vicious_gpu_copy_up& last = copies.back();
            if (last.from == q.buffer.get() && last.at + last.len == q.at && last.offset + last.len == q.offset) {
                last.len += q.len;
                continue;
            }
        }
        copies.push_back(vicious_gpu_copy_up{0, buffer.get(), q.buffer.get(), q.offset, q.at, q.len});
    }
    vicious_gpu_host_copy_send(number, copies.data(), copies.size());
    // A buffer of its own is kept until this submission has finished (its
    // queue ran behind the copy); an arena's piece by its arena.
    for (Queued& q : queued)
        if (q.arena < 0) vicious_gpu_retire_resource(q.buffer.detach());
}

#ifdef VICIOUS_DIAGNOSTICS
// The diagnostics report's lines of the check (checked_, reads_, settled_),
// per frame.
void heapfeed_report(double frames) {
    if (!heapfeed_check_on()) return;
    std::array<double, 4> ch{};
    for (size_t i = 0; i < 4; i++) ch[i] = double(checked_[i].exchange(0, RELAXED)) / frames;
    logf(Level::Debug, TARGET,
         "the fed graphics heap's check per frame: {:.2f} flips checked, {:.0f} bytes of title memory differing from "
         "what went up, in {:.1f} pages of 4 KiB, {:.0f} of the bytes in the card's own ranges",
         ch[0], ch[1], ch[2], ch[3]);
    std::array<double, 10> r{};
    for (size_t i = 0; i < 10; i++) r[i] = double(reads_[i].exchange(0, RELAXED)) / frames;
    std::vector<std::pair<ReaderKey, std::pair<uint64_t, uint64_t>>> by;
    {
        std::lock_guard g(reads_by_lock_);
        by.swap(reads_by_);
    }
    std::stable_sort(by.begin(), by.end(), [](const auto& a, const auto& b) { return a.second.first > b.second.first; });
    size_t named = std::min(by.size(), reads::READERS_SAID);
    std::string readers;
    for (size_t i = 0; i < named; i++) {
        const auto& [key, n] = by[i];
        if (!readers.empty()) readers += ", ";
        readers += std::format("a {} of {} in {}, {} queue{}{}: {} ({} bytes)", key.asker.who,
                               program_words(key.asker.program), key.part, queue_words(key.queue),
                               key.held ? ", released parts" : "",
                               key.late ? ", submitted after a flip since their recording" : "", n.first, n.second);
    }
    if (by.size() > named) {
        uint64_t rn = 0, rb = 0;
        for (size_t i = named; i < by.size(); i++) {
            rn += by[i].second.first;
            rb += by[i].second.second;
        }
        if (!readers.empty()) readers += ", ";
        readers += std::format("{} other readers: {} ({} bytes)", by.size() - named, rn, rb);
    }
    size_t said_all = 0;
    {
        std::lock_guard g(reads_said_lock_);
        said_all = said_ranges_.size();
    }
    logf(Level::Debug, TARGET,
         "the fed graphics heap's reads at lists' submissions per frame: {:.1f} ranges ({:.2f} MB) of binds compared "
         "with what went up, {:.2f} differing ({:.1f} bytes), {:.2f} of them in the transient pool; not compared: "
         "{:.1f} asks with no size, {:.1f} of what the card writes or of a whole copy, {:.1f} wider than {} bytes, "
         "{:.2f} ranges cut for the card's own memory, {:.2f} not readable; differing since the last line, by reader "
         "(ranges, not per frame): [{}]; said in full since the start {} (at most {} apart ones of each part between "
         "two lines)",
         r[reads::RANGES], r[reads::BYTES] / 1e6, r[reads::DIFFER], r[reads::DIFFER_BYTES], r[reads::DIFFER_TRANSIENT],
         r[reads::NO_SIZE], r[reads::KIND], r[reads::WIDE], reads::WIDEST, r[reads::OWN], r[reads::UNREAD], readers,
         said_all, reads::SAID_MOST);
    {
        std::lock_guard g(reads_said_lock_);
        said_parts_.clear();
    }
    std::vector<std::pair<OutcomeKey, std::array<uint64_t, OUTCOMES>>> settled;
    {
        std::lock_guard g(settled_lock_);
        settled.swap(settled_);
    }
    std::string settled_text;
    for (const auto& [key, n] : settled) {
        if (!settled_text.empty()) settled_text += "; ";
        settled_text += std::format(
            "{}, lists submitted {}{}: before their flights landed {}/{}, after and before the next flip {}/{}, by "
            "flip {} {}/{}, not stated {}",
            key.part, key.late ? "after a flip since their recording" : "in the frame they were recorded in",
            key.held ? ", released parts" : "", n[0], n[1], n[2], n[3], FOLLOW_FLIPS, n[4], n[5], n[6]);
    }
    logf(Level::Debug, TARGET,
         "the fed graphics heap's differing ranges settled since the last line (ranges, not per frame), by the first "
         "announcement after the submission that covered the first byte of their first run of differing bytes, the "
         "same/other bytes as title memory held there at the submission: [{}]; {} differing ranges not followed",
         settled_text, unfollowed_.exchange(0, RELAXED));
}
#endif

}  // namespace vicious::gpu::mirror

using namespace vicious::gpu::mirror;

extern "C" {

// The game's hooks.
void vicious_gpu_heapfeed_hooked(void) { heapfeed_hooked(); }
int32_t vicious_gpu_heapfeed_on(void) { return heapfeed_on() ? 1 : 0; }
// event: the hooks' Event by value (WriteBack 0 ... Layer 8).
void vicious_gpu_heapfeed_written(size_t address, size_t len, uint8_t event) { heapfeed_written(address, len, event); }
// ranges: n pairs (from, to).
void vicious_gpu_heapfeed_cards_own(const size_t* ranges, size_t n) {
    heapfeed_cards_own({reinterpret_cast<const std::pair<size_t, size_t>*>(ranges), n});
}
void vicious_gpu_heapfeed_regions(const vicious_gpu_heapfeed_region* named, size_t n) { heapfeed_regions({named, n}); }
void vicious_gpu_heapfeed_transient_pool(size_t from, size_t to) { heapfeed_transient_pool(from, to); }
void vicious_gpu_heapfeed_flipped(void) { heapfeed_flipped(); }

// The layer's own callers (draw, descriptors, lists, queues, passrec, host).
void vicious_gpu_heapfeed_layer_wrote(size_t at, size_t len) { heapfeed_layer_wrote(at, len); }
int32_t vicious_gpu_heapfeed_queued(void) { return heapfeed_queued() ? 1 : 0; }
void vicious_gpu_heapfeed_send(uint64_t number) { heapfeed_send(number); }
void vicious_gpu_heapfeed_line(double frames) { heapfeed_line(frames); }

#ifdef VICIOUS_DIAGNOSTICS

// The check's guards: each returns 1 with what was before filled (the check
// on), and its end puts that back.
int32_t vicious_gpu_heapfeed_binding_stage(const uint8_t* stage, size_t stage_len, const uint8_t* hash, size_t hash_len,
                                           vicious_gpu_heapfeed_program* before) {
    if (!heapfeed_check_on()) return 0;
    *before = vicious_gpu_heapfeed_program{};
    if (program_) {
        before->present = 1;
        before->stage = reinterpret_cast<const uint8_t*>(program_->stage.data());
        before->stage_len = program_->stage.size();
        before->hash = program_->hash;
    }
    uint64_t h = 0;
    if (hash_len >= 16) {
        auto [end, err] = std::from_chars(reinterpret_cast<const char*>(hash), reinterpret_cast<const char*>(hash) + 16,
                                          h, 16);
        if (err != std::errc() || end != reinterpret_cast<const char*>(hash) + 16) h = 0;
    }
    program_ = Program{std::string_view(reinterpret_cast<const char*>(stage), stage_len), h};
    return 1;
}

void vicious_gpu_heapfeed_binding_end(const vicious_gpu_heapfeed_program* before) {
    if (before->present)
        program_ = Program{std::string_view(reinterpret_cast<const char*>(before->stage), before->stage_len), before->hash};
    else
        program_.reset();
}

int32_t vicious_gpu_heapfeed_submitting(size_t queue, size_t* before) {
    if (!heapfeed_check_on()) return 0;
    *before = submitting_queue_;
    submitting_queue_ = queue;
    return 1;
}

void vicious_gpu_heapfeed_submitting_end(size_t before) { submitting_queue_ = before; }

int32_t vicious_gpu_heapfeed_released(int32_t* before) {
    if (!heapfeed_check_on()) return 0;
    *before = submitting_held_ ? 1 : 0;
    submitting_held_ = true;
    return 1;
}

void vicious_gpu_heapfeed_released_end(int32_t before) { submitting_held_ = before != 0; }

// A list's reads of the fed heap (HostList's fed_reads): made at its first
// note, dropped with the list.
void* vicious_gpu_heapfeed_reads_new(void) { return new Reads(); }
void vicious_gpu_heapfeed_reads_drop(void* reads) { delete static_cast<Reads*>(reads); }
void vicious_gpu_heapfeed_reads_note(void* reads, uint64_t address, uint64_t len, uint32_t who, uint64_t declared) {
    static_cast<Reads*>(reads)->note(address, len, Ask{Who(who), declared});
}
void vicious_gpu_heapfeed_reads_check(void* reads) { static_cast<Reads*>(reads)->check(); }
void vicious_gpu_heapfeed_reads_reuse(void* reads) { static_cast<Reads*>(reads)->reuse(); }
#endif

}  // extern "C"

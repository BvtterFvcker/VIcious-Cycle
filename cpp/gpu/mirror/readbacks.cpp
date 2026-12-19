// Readback objects: the buffers the title creates with the readback mark (bit
// 2 of the GPU's kind, (mem_flags >> 3) & 2) and a GPU-write bind, in either
// heap: the members of the readback rings gbuf_readback_create 0x141D40F90
// makes. The GPU writes them (shaders through UAV views, copies into the
// ring's write slot), the title marks the write at its recording
// (gbuf_readback_mark_written, a frame stamp, no fence) and reads the member 2
// to 3 frames later through gbuf_readback_try_lock (a tex_lock of mode 1, a
// Map for reading) [V].
//
// Each is the GPU's from its creation to its release (taken at wcheap's
// registering): one card buffer, never refreshed from title memory, never
// asked about, snapshotted or compared. The ranges the lists of a submission
// declare written in it are copied behind the submission (readbacks_copies,
// in the list copyback's behind records) and land at the title's address once
// it has run (readbacks_land), as the layer's own write. A read lock waits for
// nothing: it finds the newest copy landed, and is counted by what it finds
// (readbacks_locked).
//
// The CPU writes one kind of them: the vfx triangle collection's members
// (pass_vfx_triangle_collection_create_q, 2000 x 4 B, GPU's kind 3), into
// which sub_141F79B60 copies the CPU's records while it holds the read lock,
// before sub_1401DB890 unlocks it; the next GPU use of the member reads them
// [V]. So at each lock's close title memory is compared with what the layer
// last left there (the last landing, or the last upload) and, where it
// differs, the whole member goes up to the card ahead of the next submission
// (readbacks_closing).
//
// What the layer left is held as a SHA-256 of the object's bytes (the
// system's BCrypt): only ever compared with another of the same object.
#include "gpu/mirror/copyback.h"

#include <bcrypt.h>

#include <deque>
#include <map>
#include <shared_mutex>

#pragma comment(lib, "bcrypt.lib")

namespace vicious::gpu::mirror {

// What a read lock found.
constexpr size_t FOUND = 4;

// A readback object.
struct Readback {
    size_t start = 0, len = 0;
    // In the coherent heap (else the write-combined heap).
    bool coherent = false;
    // False once released: copies in the air are not written.
    std::atomic<bool> alive{true};
    // VICIOUS_READBACK_LOCK=1: held by a landing from its alive check to the
    // end of its write, and by the release while it clears alive, so a
    // release cannot fall between the two (lock_mode).
    std::mutex land_lock;
    // Its copy on the card, once made (the check's compares): its destructor
    // clears it under copy_lock (readbacks_copy_gone).
    std::mutex copy_lock;
    Shadow* copy = nullptr;
    // Read-back buffers with the submission that last used each.
    std::mutex buffers_lock;
    std::vector<std::pair<Com<ID3D12Resource>, uint64_t>> buffers;
    // The frames the copies in the air were sent in, oldest first.
    std::mutex in_air_lock;
    std::deque<uint64_t> in_air;
    // The frame the last landed copy was sent in, plus one (0: none).
    std::atomic<uint64_t> landed_sent{0};
    // Copies sent (not the check's compares).
    std::atomic<uint64_t> sent{0};
    // Odd while the layer writes its title memory (a landing); moved by every
    // landing and every upload.
    std::atomic<uint64_t> seq{0};
    // The hash of its title memory as the layer last left it (a landing) or
    // sent it up (an upload); none before either.
    std::mutex hash_lock;
    std::optional<Hash> hash;
    // Diagnostics: landings; read locks by what they found; CPU writes found
    // at a lock's close; with the check, title memory's hash at a read with no
    // copy in the air for a copy that only compares, and the frame of the last
    // such read plus one; the frame the check last judged a read in, plus
    // one; whether its difference was said.
    std::atomic<uint64_t> landings{0};
    std::array<std::atomic<uint64_t>, FOUND> reads{};
    std::atomic<uint64_t> cpu_writes{0};
    std::mutex verify_lock;
    std::optional<Verify> verify;
    std::atomic<uint64_t> verified{0};
    std::atomic<uint64_t> checked{0};
    std::atomic<bool> said{false};

};

namespace {

constexpr const char* TARGET = "vicious_gpu::copyback::readbacks";
constexpr auto RELAXED = std::memory_order_relaxed;

#define VICIOUS_ONCE_WARN(...)                                                 \
    do {                                                                       \
        static std::once_flag once_;                                           \
        std::call_once(once_, [&] { logf(Level::Warn, TARGET, __VA_ARGS__); }); \
    } while (0)

// By start; they do not overlap.
std::shared_mutex objects_lock_;
std::map<size_t, std::shared_ptr<Readback>> objects_;
// Whether any was made (one relaxed load at every lock otherwise).
std::atomic<bool> any_{false};

// ---- counts (since the start)

constexpr size_t MADE = 0;  // + heap (0 write-combined, 1 coherent)
constexpr size_t MADE_BYTES = 2;  // + heap
constexpr size_t RELEASED = 4;
constexpr size_t OVER = 5;
constexpr size_t WRITER_SUBMISSIONS = 6;
constexpr size_t COPIES = 7;
constexpr size_t COPY_BYTES = 8;
constexpr size_t NO_BUFFER = 9;
constexpr size_t NO_LIST = 10;
constexpr size_t BUFFERS = 11;
constexpr size_t BUFFER_BYTES = 12;
constexpr size_t LANDED = 13;
constexpr size_t LANDED_BYTES = 14;
constexpr size_t LATENCY_FRAMES = 15;
constexpr size_t LATENCY_MOST = 16;
constexpr size_t GONE = 17;
constexpr size_t NOT_MAPPED = 18;
// Read locks: every copy sent had landed; a newer copy in the air with the
// last landed sent up to 1, 2, 3 or more frames before; a copy in the air and
// none landed; no copy ever sent (the GPU never wrote it).
constexpr size_t READ_CURRENT = 19;
constexpr size_t READ_IN_AIR = 20;  // + 0..3
constexpr size_t READ_NOTHING = 23;
constexpr size_t READ_NEVER = 24;
constexpr size_t WRITE_LOCKS = 25;
// At a lock's close: title memory as the layer left it; differing (a CPU
// write), sent up whole, and its bytes; of them with a copy in the air; of
// them before the copy was made (sent when it is); not judged (a landing
// under way, not readable).
constexpr size_t CLOSES = 26;
constexpr size_t CLOSE_UNCHANGED = 27;
constexpr size_t CPU_WRITES = 28;
constexpr size_t CPU_WRITE_BYTES = 29;
constexpr size_t CPU_WRITES_IN_AIR = 30;
constexpr size_t CPU_WRITES_NO_COPY = 31;
constexpr size_t CLOSE_NOT_JUDGED = 32;
// The check.
constexpr size_t C_READS = 33;
constexpr size_t C_EQUAL = 34;
constexpr size_t C_DIFFERENT = 35;
constexpr size_t C_NOT_HASHED = 36;
constexpr size_t VERIFY_COPIES = 37;
constexpr size_t VERIFY_EQUAL = 38;
constexpr size_t VERIFY_DIFFERENT = 39;
constexpr size_t VERIFY_SKIPPED = 40;
constexpr size_t N = 41;

std::atomic<uint64_t> ever_[N];

void add(size_t i, uint64_t n) { ever_[i].fetch_add(n, RELAXED); }

void fetch_max(std::atomic<uint64_t>& a, uint64_t v) {
    uint64_t was = a.load(RELAXED);
    while (v > was && !a.compare_exchange_weak(was, v, RELAXED)) {
    }
}

#ifdef VICIOUS_DIAGNOSTICS
// With the check: compares asked for and not yet sent.
std::atomic<bool> verify_waiting_{false};
#endif

std::optional<Hash> hash_bytes(const uint8_t* bytes, size_t len) {
    Hash out{};
    if (len > ULONG_MAX) return std::nullopt;
    NTSTATUS status = BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, const_cast<PUCHAR>(bytes), ULONG(len),
                                 out.data(), ULONG(out.size()));
    if (!BCRYPT_SUCCESS(status)) return std::nullopt;
    return out;
}

// The hash of the object's title memory now; none if not readable.
std::optional<Hash> title_hash(const Readback& rb) {
    thread_local std::vector<uint8_t> scratch;
    scratch.resize(rb.len);
    if (!read_title(reinterpret_cast<const uint8_t*>(rb.start), scratch.data(), rb.len)) return std::nullopt;
    return hash_bytes(scratch.data(), rb.len);
}

// ---- VICIOUS_READBACK_LOCK (the readback landing with an alive mutex held
// across it, and sorted joined ranges per object)

// What VICIOUS_READBACK_LOCK asks for:
// - unset / 0: today's landing (an alive flag read, then the write of the
//   whole span from the lowest to the highest declared byte).
// - report: nothing changes; the declared ranges are kept beside the span and
//   counted: bytes the span writes outside them (and of those, bytes where
//   the card's copy differs from title memory at the landing), and landings
//   whose object was released while the landing wrote (the race).
// - 1: as report, and the landing holds the object's lock from its alive
//   check to the end of its write; the release takes the same lock.
// - 1,ranges (or ranges): as 1, and only the declared ranges are copied back
//   and written.
enum class LockMode { Off, Report, Lock, LockRanges };

const char* lock_mode_name(LockMode m) {
    switch (m) {
    case LockMode::Off: return "Off";
    case LockMode::Report: return "Report";
    case LockMode::Lock: return "Lock";
    case LockMode::LockRanges: return "LockRanges";
    }
    return "?";
}

LockMode lock_mode() {
    static const LockMode mode = [] {
        LockMode m = LockMode::Off;
        if (env_set("VICIOUS_READBACK_LOCK")) {
            std::string raw = env("VICIOUS_READBACK_LOCK");
            size_t a = raw.find_first_not_of(" \t\r\n"), b = raw.find_last_not_of(" \t\r\n");
            std::string v = a == std::string::npos ? std::string() : raw.substr(a, b - a + 1);
            std::erase(v, ' ');
            if (v.empty() || v == "0") m = LockMode::Off;
            else if (v == "report") m = LockMode::Report;
            else if (v == "1") m = LockMode::Lock;
            else if (v == "1,ranges" || v == "ranges") m = LockMode::LockRanges;
            else
                logf(Level::Warn, TARGET,
                     "readback lock: VICIOUS_READBACK_LOCK={} is none of report, 1 and 1,ranges; off", v);
        }
        if (m != LockMode::Off)
            logf(Level::Info, TARGET,
                 "readback lock (VICIOUS_READBACK_LOCK): {}; a line every 20 s while landings happen mode={}",
                 m == LockMode::Report ? "report: declared ranges kept and counted, nothing changes"
                 : m == LockMode::Lock ? "a landing holds its object's lock across the alive check and the write"
                                       : "the lock, and only the declared ranges are copied back and written",
                 lock_mode_name(m));
        return m;
    }();
    return mode;
}

bool locking() { return lock_mode() == LockMode::Lock || lock_mode() == LockMode::LockRanges; }

// The lock's counts since the start: landings judged; landings that found the
// object released once they held the lock (races avoided); landings whose
// object was released while they wrote (report: races that happened; must be
// zero under 1); bytes the whole span wrote (or, under ranges, would have
// written) outside the declared ranges; of them, bytes where the card's copy
// differed from title memory at the landing (not judged under ranges);
// landings with such bytes; landings by ranges and the ranges they wrote.
std::atomic<uint64_t> lock_counts_[8];
constexpr size_t L_JUDGED = 0;
constexpr size_t L_RACE_AVOIDED = 1;
constexpr size_t L_RELEASED_WHILE_WRITING = 2;
constexpr size_t L_GAP_BYTES = 3;
constexpr size_t L_GAP_DIFFERING = 4;
constexpr size_t L_GAP_LANDINGS = 5;
constexpr size_t L_RANGED = 6;
constexpr size_t L_RANGES = 7;

// The lock's line, every 20 s from a landing.
void lock_line() {
    static std::mutex last_lock;
    static std::optional<std::chrono::steady_clock::time_point> last;
    {
        std::lock_guard g(last_lock);
        auto now = std::chrono::steady_clock::now();
        if (!last) {
            last = now;
            return;
        }
        if (now - *last < std::chrono::seconds(20)) return;
        last = now;
    }
    std::array<uint64_t, 8> c{};
    for (size_t i = 0; i < 8; i++) c[i] = lock_counts_[i].load(RELAXED);
    logf(Level::Info, TARGET,
         "readback lock (VICIOUS_READBACK_LOCK) since the start: released_while_writing must be zero under 1; "
         "of_them_card_differs_from_title > 0 means today's whole-span write changes title bytes nothing declared "
         "mode={} landings_judged={} races_avoided_under_lock={} released_while_writing={} "
         "span_bytes_outside_declared={} of_them_card_differs_from_title={} landings_with_such_bytes={} "
         "ranged_landings={} ranges_written={}",
         lock_mode_name(lock_mode()), c[L_JUDGED], c[L_RACE_AVOIDED], c[L_RELEASED_WHILE_WRITING], c[L_GAP_BYTES],
         c[L_GAP_DIFFERING], c[L_GAP_LANDINGS], c[L_RANGED], c[L_RANGES]);
}

// Clears alive: under VICIOUS_READBACK_LOCK=1 with the landing lock held, so
// it waits for a landing that is writing (and none starts writing after).
void release_alive(Readback& rb) {
    if (locking()) {
        std::lock_guard landing(rb.land_lock);
        rb.alive.store(false, RELAXED);
    } else {
        rb.alive.store(false, RELAXED);
    }
}

// A read-back buffer of its size that no submission in the air uses, noted as
// used by number.
Com<ID3D12Resource> buffer_of(Readback& rb, uint64_t number) {
    constexpr size_t MOST = 4;
    uint64_t finished = vicious_gpu_finished();
    std::lock_guard g(rb.buffers_lock);
    for (auto& [buffer, used] : rb.buffers) {
        if (used <= finished) {
            used = number;
            return Com<ID3D12Resource>(buffer.get(), true);
        }
    }
    Com<ID3D12Resource> buffer(static_cast<ID3D12Resource*>(vicious_gpu_host_read_back_buffer(rb.len)));
    if (!buffer) return {};
    std::string name = std::format("readback object {:#x}+{:#x}, copied back", rb.start, rb.len);
    vicious_gpu_name(buffer.get(), name.data(), name.size());
    add(BUFFERS, 1);
    add(BUFFER_BYTES, rb.len);
    if (rb.buffers.size() < MOST) rb.buffers.emplace_back(Com<ID3D12Resource>(buffer.get(), true), number);
    return buffer;
}

std::optional<uint64_t> oldest_in_air(Readback& rb) {
    std::lock_guard g(rb.in_air_lock);
    if (rb.in_air.empty()) return std::nullopt;
    return rb.in_air.front();
}

// VICIOUS_READBACK_LOCK: the bytes of the span [from, to) outside the
// declared ranges (offsets in the object), and with card (the mapped
// read-back buffer, the whole span copied) those where the card's bytes
// differ from title memory now, which today's whole-span write changes.
void gaps(const Readback& rb, size_t from, size_t to, const std::vector<std::pair<size_t, size_t>>& ranges,
          const uint8_t* card) {
    thread_local std::vector<uint8_t> title;
    size_t outside = 0;
    uint64_t differing = 0;
    size_t at = from;
    auto gap = [&](size_t x, size_t y) {
        if (x >= y) return;
        outside += y - x;
        if (!card) return;
        title.resize(y - x);
        if (read_title(reinterpret_cast<const uint8_t*>(rb.start + x), title.data(), y - x))
            for (size_t i = 0; i < y - x; i++) differing += card[x + i] != title[i] ? 1 : 0;
    };
    for (auto [x, y] : ranges) {
        gap(at, std::min(std::max(x, at), to));
        at = std::max(at, y);
    }
    gap(at, to);
    if (outside > 0) {
        lock_counts_[L_GAP_BYTES].fetch_add(outside, RELAXED);
        lock_counts_[L_GAP_DIFFERING].fetch_add(differing, RELAXED);
        lock_counts_[L_GAP_LANDINGS].fetch_add(1, RELAXED);
    }
}

#ifdef VICIOUS_DIAGNOSTICS
// The check at a read lock (diagnostics builds), once a frame per object:
// title memory against what the layer last left there; and every few frames,
// with no copy in the air, a copy behind the next submission that only
// compares the card's bytes with title memory at this read.
void check(Readback& rb, bool nothing_in_air, uint64_t frame) {
    if (rb.checked.exchange(frame + 1, RELAXED) == frame + 1) return;
    add(C_READS, 1);
    uint64_t seq = rb.seq.load(RELAXED);
    std::optional<Hash> have = seq % 2 == 0 ? title_hash(rb) : std::nullopt;
    if (!have || rb.seq.load(RELAXED) != seq) {
        add(C_NOT_HASHED, 1);
        return;
    }
    constexpr uint64_t VERIFY_EVERY = 8;
    uint64_t last = rb.verified.load(RELAXED);
    if (nothing_in_air && (last == 0 || frame + 1 >= last + VERIFY_EVERY)) {
        rb.verified.store(frame + 1, RELAXED);
        {
            std::lock_guard g(rb.verify_lock);
            rb.verify = Verify{*have, seq, rb.sent.load(RELAXED)};
        }
        verify_waiting_.store(true, RELAXED);
    }
    std::optional<Hash> want;
    {
        std::lock_guard g(rb.hash_lock);
        want = rb.hash;
    }
    if (!want) {
        add(C_NOT_HASHED, 1);
    } else if (*want == *have) {
        add(C_EQUAL, 1);
    } else {
        add(C_DIFFERENT, 1);
        if (!rb.said.exchange(true, RELAXED))
            logf(Level::Debug, TARGET,
                 "readback objects checked: title memory at a read lock differs from what the layer last left there "
                 "(said once per object) start={:#x} len={}",
                 rb.start, rb.len);
    }
}

// A copy that only compares: the card's bytes, unchanged by any landing,
// upload or copy sent since the read, against title memory's hash then.
void verify(const ReadbackBack& back, const Verify& v) {
    Readback& rb = *back.rb;
    if (!rb.alive.load(RELAXED) || rb.seq.load(RELAXED) != v.seq || rb.sent.load(RELAXED) != v.sent) {
        add(VERIFY_SKIPPED, 1);
        return;
    }
    void* data = nullptr;
    D3D12_RANGE read{0, rb.len};
    if (FAILED(back.buffer->Map(0, &read, &data)) || !data) {
        add(VERIFY_SKIPPED, 1);
        return;
    }
    std::optional<Hash> card = hash_bytes(static_cast<const uint8_t*>(data), rb.len);
    D3D12_RANGE none{0, 0};
    back.buffer->Unmap(0, &none);
    if (card && *card == v.hash) {
        add(VERIFY_EQUAL, 1);
        return;
    }
    add(VERIFY_DIFFERENT, 1);
    static std::mutex said_lock;
    static std::vector<size_t> said;
    std::lock_guard g(said_lock);
    if (std::find(said.begin(), said.end(), rb.start) != said.end()) return;
    said.push_back(rb.start);
    logf(Level::Warn, TARGET,
         "readback objects checked: the card's bytes differ from title memory at a read lock with no copy in the air "
         "(said once per object) start={:#x} len={}",
         rb.start, rb.len);
}
#endif

}  // namespace

// ---- naming

// The title's creation of [start, start + len), a readback object, was taken
// as the GPU's (wcheap's registering). Another one still standing over its
// bytes (its release not seen) is let go (counted).
void readbacks_created(size_t start, size_t len, bool coherent) {
    auto rb = std::make_shared<Readback>();
    rb->start = start;
    rb->len = len;
    rb->coherent = coherent;
    // What the layer leaves there to begin with is what the creation left: a
    // lock closed before the card copy is made (the title's forced reads) is
    // then judged against it, not taken for a CPU write.
    rb->hash = title_hash(*rb);
    size_t end = start + len;
    {
        std::unique_lock g(objects_lock_);
        std::vector<size_t> over;
        for (auto it = objects_.lower_bound(end); it != objects_.begin();) {
            --it;
            if (it->first + it->second->len <= start) break;
            over.push_back(it->first);
        }
        for (size_t s : over) {
            auto it = objects_.find(s);
            if (it == objects_.end()) continue;
            std::shared_ptr<Readback> old = std::move(it->second);
            objects_.erase(it);
            release_alive(*old);
            add(OVER, 1);
        }
        objects_[start] = rb;
        any_.store(true, RELAXED);
    }
    add(MADE + (coherent ? 1 : 0), 1);
    add(MADE_BYTES + (coherent ? 1 : 0), len);
    logf(Level::Debug, TARGET, "a readback object: the GPU's, copied back behind its writers start={:#x} len={} heap={}",
         start, len, coherent ? "coherent" : "write-combined");
}

// The readback object that starts at start.
std::shared_ptr<Readback> readbacks_at(size_t start) {
    if (!any_.load(RELAXED)) return nullptr;
    std::shared_lock g(objects_lock_);
    auto it = objects_.find(start);
    return it == objects_.end() ? nullptr : it->second;
}

// The readback object over exactly [start, start + len).
std::shared_ptr<Readback> readbacks_of(size_t start, size_t len) {
    auto rb = readbacks_at(start);
    return rb && rb->len == len ? rb : nullptr;
}

// The readback object at start is released (or its creation failed): its name
// goes and copies still in the air are not written. Whether one was there.
bool readbacks_released(size_t start) {
    if (!any_.load(RELAXED)) return false;
    std::shared_ptr<Readback> rb;
    {
        std::unique_lock g(objects_lock_);
        auto it = objects_.find(start);
        if (it == objects_.end()) return false;
        rb = std::move(it->second);
        objects_.erase(it);
    }
    release_alive(*rb);
    add(RELEASED, 1);
    return true;
}

// Its copy on the card is copy (shadow's, when it is made).
void readbacks_copy_made([[maybe_unused]] Readback& rb, [[maybe_unused]] const ShadowRef& copy) {
#ifdef VICIOUS_DIAGNOSTICS
    std::lock_guard g(rb.copy_lock);
    rb.copy = copy.get();
#endif
}

// Its copy on the card, copy, goes (the copy's destructor).
void readbacks_copy_gone(Readback& rb, Shadow* copy) {
    std::lock_guard g(rb.copy_lock);
    if (rb.copy == copy) rb.copy = nullptr;
}

// Whether lists keep each readback object's declared ranges beside the span
// (the host list's note_readback).
bool readbacks_ranges_kept() { return lock_mode() != LockMode::Off; }

// Adds [from, to) to sorted, joined ranges (n of them; room for n + 1)
// (overlapping and touching ranges joined), as the newer tree's
// Writes::insert: their count after.
size_t readbacks_insert_range(std::pair<size_t, size_t>* ranges, size_t n, size_t from, size_t to) {
    if (from >= to) return n;
    auto end_before = [&](size_t i) { return ranges[i].second < from; };
    auto start_within = [&](size_t i) { return ranges[i].first <= to; };
    size_t first = 0;
    while (first < n && end_before(first)) first++;
    size_t after = first;
    while (after < n && start_within(after)) after++;
    if (first == after) {
        std::memmove(ranges + first + 1, ranges + first, (n - first) * sizeof *ranges);
        ranges[first] = {from, to};
        return n + 1;
    }
    ranges[first] = {std::min(from, ranges[first].first), std::max(to, ranges[after - 1].second)};
    std::memmove(ranges + first + 1, ranges + after, (n - after) * sizeof *ranges);
    return n - (after - first - 1);
}

// ---- the copies

// The ranges of readback objects the lists of runs declared written (the host
// list's readback_writes), one span per object from the lowest to the highest
// byte declared, each with a read-back buffer; with the check, the compares
// asked for at reads of objects this submission does not write.
std::vector<ReadbackSpan> readbacks_copies(const void* const* runs, size_t n_runs, uint64_t number) {
    std::vector<ReadbackSpan> out;
    if (!any_.load(RELAXED)) return out;
    struct Gathered {
        ShadowRef shadow;
        std::shared_ptr<Readback> rb;
        size_t from, to;
        std::vector<std::pair<size_t, size_t>> ranges;
    };
    std::vector<Gathered> spans;
    for (size_t r = 0; r < n_runs; r++) {
        vicious_gpu_hostlist_readback_writes(
            runs[r],
            [](void* ctx, const void* raw, size_t a, size_t b, const size_t* declared, size_t n_declared) {
                auto& spans = *static_cast<std::vector<Gathered>*>(ctx);
                Shadow* shadow = static_cast<Shadow*>(const_cast<void*>(raw));
                if (!shadow || !shadow->readback) return;
                std::shared_ptr<Readback> rb = shadow->readback;
                size_t from = std::max(a, rb->start) - rb->start;
                size_t top = std::min(b, rb->start + rb->len);
                size_t to = top > rb->start ? top - rb->start : 0;
                if (from >= to) return;
                auto it = std::find_if(spans.begin(), spans.end(), [&](const Gathered& s) { return s.rb == rb; });
                if (it != spans.end()) {
                    it->from = std::min(it->from, from);
                    it->to = std::max(it->to, to);
                } else {
                    spans.push_back(Gathered{ShadowRef(shadow), rb, from, to, {}});
                    it = std::prev(spans.end());
                }
                // VICIOUS_READBACK_LOCK: the declared ranges, as offsets in the
                // object.
                for (size_t i = 0; i < n_declared; i++) {
                    size_t x0 = declared[2 * i], y0 = declared[2 * i + 1];
                    size_t x = std::max(x0, rb->start) - rb->start;
                    size_t ytop = std::min(y0, rb->start + rb->len);
                    size_t y = ytop > rb->start ? ytop - rb->start : 0;
                    it->ranges.reserve(it->ranges.size() + 1);
                    size_t len = it->ranges.size();
                    it->ranges.resize(len + 1);
                    it->ranges.resize(readbacks_insert_range(it->ranges.data(), len, x, y));
                }
            },
            &spans);
    }
    if (!spans.empty()) add(WRITER_SUBMISSIONS, 1);
    out.reserve(spans.size());
    for (Gathered& s : spans) {
        if (!s.rb->alive.load(RELAXED)) continue;
        Com<ID3D12Resource> buffer = buffer_of(*s.rb, number);
        if (!buffer) {
            add(NO_BUFFER, 1);
            continue;
        }
        out.push_back(ReadbackSpan{s.rb, std::move(s.shadow), std::move(buffer), s.from, s.to, std::move(s.ranges), {}});
    }
#ifdef VICIOUS_DIAGNOSTICS
    if (verify_waiting_.exchange(false, RELAXED)) {
        std::vector<std::shared_ptr<Readback>> all;
        {
            std::shared_lock g(objects_lock_);
            for (const auto& [start, rb] : objects_) all.push_back(rb);
        }
        for (const auto& rb : all) {
            std::optional<Verify> v;
            {
                std::lock_guard g(rb->verify_lock);
                v = std::exchange(rb->verify, std::nullopt);
            }
            if (!v) continue;
            ShadowRef shadow;
            {
                std::lock_guard g(rb->copy_lock);
                if (rb->copy && shadow_try_retain(rb->copy)) shadow = ShadowRef(rb->copy, true);
            }
            bool written = std::any_of(out.begin(), out.end(), [&](const ReadbackSpan& c) { return c.rb == rb; });
            if (!shadow || written) {
                add(VERIFY_SKIPPED, 1);
                continue;
            }
            Com<ID3D12Resource> buffer = buffer_of(*rb, number);
            if (!buffer) {
                add(VERIFY_SKIPPED, 1);
                continue;
            }
            out.push_back(ReadbackSpan{rb, std::move(shadow), std::move(buffer), 0, rb->len, {}, v});
        }
    }
#endif
    return out;
}

// Records copies on list, behind what the submission's shaders wrote.
void readbacks_record(ID3D12GraphicsCommandList* list, const std::vector<ReadbackSpan>& copies) {
    if (copies.empty()) return;
    // An open list; the card buffers and read-back buffers are live (the
    // copies hold them); each range lies inside both (the read-back buffer has
    // the object's size, the card buffer at least that).
    D3D12_RESOURCE_BARRIER uav{};
    uav.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    list->ResourceBarrier(1, &uav);
    bool ranged = lock_mode() == LockMode::LockRanges;
    for (const ReadbackSpan& c : copies) {
        ID3D12Resource* card = c.shadow->buffer.get();
        if (ranged && !c.ranges.empty()) {
            // VICIOUS_READBACK_LOCK=1,ranges: only what the lists declared.
            for (auto [from, to] : c.ranges) {
                list->CopyBufferRegion(c.buffer.get(), from, card, from, to - from);
                busacct_read_back(to - from);  // VICIOUS_BUS_ACCOUNT
            }
        } else {
            list->CopyBufferRegion(c.buffer.get(), c.from, card, c.from, c.to - c.from);
            busacct_read_back(c.to - c.from);  // VICIOUS_BUS_ACCOUNT
        }
    }
}

// The list holding copies could not be recorded.
void readbacks_not_recorded(const std::vector<ReadbackSpan>& copies) { add(NO_LIST, copies.size()); }

// copies are recorded behind the submission last ends, sent in frame: they
// land with it (readbacks_land).
void readbacks_recorded(const void* last, std::vector<ReadbackSpan> copies, uint64_t frame) {
    if (copies.empty()) return;
    std::vector<ReadbackBack*> backs;
    backs.reserve(copies.size());
    for (ReadbackSpan& c : copies) {
        if (c.verify) {
            add(VERIFY_COPIES, 1);
        } else {
            add(COPIES, 1);
            add(COPY_BYTES, c.to - c.from);
            c.rb->sent.fetch_add(1, RELAXED);
            std::lock_guard g(c.rb->in_air_lock);
            c.rb->in_air.push_back(frame);
        }
        backs.push_back(new ReadbackBack{std::move(c.rb), std::move(c.shadow), std::move(c.buffer), c.from, c.to,
                                         std::move(c.ranges), frame, c.verify});
    }
    // The host list owns them from here (dropped through
    // vicious_gpu_readbacks_back_drop, or landed).
    vicious_gpu_hostlist_defer_readback_backs(last, reinterpret_cast<void* const*>(backs.data()), backs.size());
}

// The copies of a submission that has run: each range written at the title's
// address as the layer's own write.
void readbacks_land(std::vector<std::unique_ptr<ReadbackBack>> backs) {
    VICIOUS_GPU_ZONE("copies back: readback objects land");
    uint64_t frame = frame_current();
    for (const auto& back_ptr : backs) {
        const ReadbackBack& back = *back_ptr;
        Readback& rb = *back.rb;
#ifdef VICIOUS_DIAGNOSTICS
        if (back.verify) {
            verify(back, *back.verify);
            continue;
        }
#endif
        {
            std::lock_guard g(rb.in_air_lock);
            if (!rb.in_air.empty()) rb.in_air.pop_front();
        }
        uint64_t waited = frame > back.frame ? frame - back.frame : 0;
        add(LATENCY_FRAMES, waited);
        fetch_max(ever_[LATENCY_MOST], waited);
        if (!rb.alive.load(RELAXED)) {
            add(GONE, 1);
            continue;
        }
        LockMode mode = lock_mode();
        // VICIOUS_READBACK_LOCK=1: held from the alive check to the end of the
        // write; a release waits for it (release_alive).
        std::unique_lock<std::mutex> landing;
        if (mode == LockMode::Lock || mode == LockMode::LockRanges) {
            landing = std::unique_lock(rb.land_lock);
            if (!rb.alive.load(RELAXED)) {
                lock_counts_[L_RACE_AVOIDED].fetch_add(1, RELAXED);
                add(GONE, 1);
                continue;
            }
        }
        size_t len = back.to - back.from;
        void* mapped = nullptr;
        D3D12_RANGE read{back.from, back.to};
        // Our read-back buffer, written by the submission that has run; the
        // range lies inside it.
        if (FAILED(back.buffer->Map(0, &read, &mapped)) || !mapped) {
            add(NOT_MAPPED, 1);
            VICIOUS_ONCE_WARN("a readback object's read-back buffer could not be mapped: not written");
            continue;
        }
        const uint8_t* data = static_cast<const uint8_t*>(mapped);
        bool ranged = mode == LockMode::LockRanges && !back.ranges.empty();
        if (mode != LockMode::Off) {
            lock_counts_[L_JUDGED].fetch_add(1, RELAXED);
            if (!back.ranges.empty()) gaps(rb, back.from, back.to, back.ranges, ranged ? nullptr : data);
        }
        rb.seq.fetch_add(1, RELAXED);
        if (ranged) {
            len = 0;
            for (auto [from, to] : back.ranges) {
                size_t at = rb.start + from;
                titlewatch_note(TitleSite::ReadbackRanged, at, to - from);
                // A declared range inside the mapped span, copied by the card.
                watch_our_write(at, to - from,
                                [&] { write_mapped(reinterpret_cast<uint8_t*>(at), data + from, to - from); });
                len += to - from;
            }
            lock_counts_[L_RANGED].fetch_add(1, RELAXED);
            lock_counts_[L_RANGES].fetch_add(back.ranges.size(), RELAXED);
        } else {
            size_t at = rb.start + back.from;
            titlewatch_note(TitleSite::ReadbackLanding, at, len);
            watch_our_write(at, len, [&] { write_mapped(reinterpret_cast<uint8_t*>(at), data + back.from, len); });
        }
        if (mode != LockMode::Off && !rb.alive.load(RELAXED))
            // Released while this landing wrote: a write over memory the title
            // had handed back (must be zero under 1).
            lock_counts_[L_RELEASED_WHILE_WRITING].fetch_add(1, RELAXED);
        D3D12_RANGE none{0, 0};
        back.buffer->Unmap(0, &none);
        // The whole object as the layer leaves it: what a lock's close and the
        // check compare title memory with.
        std::optional<Hash> left = title_hash(rb);
        {
            std::lock_guard g(rb.hash_lock);
            rb.hash = left;
        }
        rb.seq.fetch_add(1, RELAXED);
        rb.landed_sent.store(back.frame + 1, RELAXED);
        rb.landings.fetch_add(1, RELAXED);
        add(LANDED, 1);
        add(LANDED_BYTES, len);
    }
    if (lock_mode() != LockMode::Off) lock_line();
}

// bytes, the object's title memory, went up to its card copy (shadow's
// uploads): what the layer left on the card.
void readbacks_sent_up(Readback& rb, const uint8_t* bytes, size_t len) {
    std::optional<Hash> h = hash_bytes(bytes, len);
    {
        std::lock_guard g(rb.hash_lock);
        rb.hash = h;
    }
    rb.seq.fetch_add(2, RELAXED);
}

// ---- the title's locks

// tex_lock returned true on the readback object rb; read: mode 1
// (gbuf_readback_try_lock sets it). A read finds title memory as it is, the
// newest copy landed, and is counted by what that is; nothing waits.
void readbacks_locked(Readback& rb, bool read) {
    if (!read) {
        add(WRITE_LOCKS, 1);
        static std::once_flag said;
        std::call_once(said, [&] {
            logf(Level::Debug, TARGET,
                 "readback objects: a lock that may write on one (its close sends a CPU write up; said once; counted) "
                 "start={:#x} len={}",
                 rb.start, rb.len);
        });
        return;
    }
    std::optional<uint64_t> in_air = oldest_in_air(rb);
    uint64_t landed = rb.landed_sent.load(RELAXED);
    uint64_t frame = frame_current();
    size_t found = 0;
    if (landed == 0 && !in_air) {
        add(READ_NEVER, 1);
        found = 3;
    } else if (landed == 0) {
        add(READ_NOTHING, 1);
        found = 2;
    } else if (in_air) {
        uint64_t age = std::clamp<uint64_t>(frame > landed - 1 ? frame - (landed - 1) : 0, 1, 3);
        add(READ_IN_AIR + age - 1, 1);
        found = 1;
    } else {
        add(READ_CURRENT, 1);
        found = 0;
    }
#ifdef VICIOUS_DIAGNOSTICS
    rb.reads[found].fetch_add(1, RELAXED);
    check(rb, !in_air, frame);
#else
    (void)found;
#endif
}

// tex_unlock is about to run on a lock of the readback object rb: title
// memory differing from what the layer last left there is a CPU write, which
// goes up whole to the card ahead of the next submission.
void readbacks_closing(Readback& rb) {
    add(CLOSES, 1);
    uint64_t seq = rb.seq.load(RELAXED);
    std::optional<Hash> now = seq % 2 == 0 ? title_hash(rb) : std::nullopt;
    if (!now || rb.seq.load(RELAXED) != seq) {
        add(CLOSE_NOT_JUDGED, 1);
        return;
    }
    {
        std::lock_guard g(rb.hash_lock);
        if (rb.hash == now) {
            add(CLOSE_UNCHANGED, 1);
            return;
        }
    }
    add(CPU_WRITES, 1);
    add(CPU_WRITE_BYTES, rb.len);
    rb.cpu_writes.fetch_add(1, RELAXED);
    if (oldest_in_air(rb)) add(CPU_WRITES_IN_AIR, 1);
    if (!shadow_readback_written(rb.start)) add(CPU_WRITES_NO_COPY, 1);
}

#ifdef VICIOUS_DIAGNOSTICS
// The frame lines (copyback's report).
void readbacks_report(double frames) {
    static std::mutex last_lock;
    static std::array<uint64_t, N> last{};
    std::array<uint64_t, N> ever{}, d{};
    for (size_t i = 0; i < N; i++) ever[i] = ever_[i].load(RELAXED);
    {
        std::lock_guard g(last_lock);
        for (size_t i = 0; i < N; i++) d[i] = ever[i] - last[i];
        last = ever;
    }
    auto per = [&](size_t i) { return double(d[i]) / frames; };
    auto mb = [&](size_t i) { return double(d[i]) / 1e6 / frames; };
    // Now, by heap and size: objects, and since their making copies sent,
    // landed, read locks by what they found, CPU writes found.
    struct Group {
        uint64_t n = 0, sent = 0, landed = 0;
        std::array<uint64_t, FOUND> reads{};
        uint64_t cpu = 0;
    };
    std::map<std::pair<bool, size_t>, Group> groups;
    std::array<std::pair<uint64_t, uint64_t>, 2> now{};
    {
        std::shared_lock g(objects_lock_);
        for (const auto& [start, rb] : objects_) {
            Group& gr = groups[{rb->coherent, rb->len}];
            gr.n++;
            gr.sent += rb->sent.load(RELAXED);
            gr.landed += rb->landings.load(RELAXED);
            for (size_t i = 0; i < FOUND; i++) gr.reads[i] += rb->reads[i].load(RELAXED);
            gr.cpu += rb->cpu_writes.load(RELAXED);
            auto& h = now[rb->coherent ? 1 : 0];
            h.first++;
            h.second += rb->len;
        }
    }
    uint64_t landed = d[LANDED] + d[GONE] + d[NOT_MAPPED];
    logf(Level::Debug, TARGET,
         "  copies back of readback objects (the GPU's from their creation, copied back behind the submissions that "
         "write them; never refreshed or asked about): now {} in the coherent heap ({:.3f} MB), {} in the "
         "write-combined heap ({:.3f} MB); since the start made {} / {} ({:.2f} / {:.2f} MB), released {}, let go "
         "under a creation over them {} (expected 0). Per frame: submissions writing one {:.1f}; copies {:.1f} ({:.3f} "
         "MB); not made: no read-back buffer {:.2f}, no list {:.2f}; read-back buffers made {:.2f} ({:.3f} MB); landed "
         "{:.1f} ({:.3f} MB), frames from send to landing mean {:.2f} (most since the start {}); not written: released "
         "{:.2f}, not mapped {:.2f}",
         now[1].first, double(now[1].second) / 1e6, now[0].first, double(now[0].second) / 1e6, ever[MADE + 1],
         ever[MADE], double(ever[MADE_BYTES + 1]) / 1e6, double(ever[MADE_BYTES]) / 1e6, ever[RELEASED], ever[OVER],
         per(WRITER_SUBMISSIONS), per(COPIES), mb(COPY_BYTES), per(NO_BUFFER), per(NO_LIST), per(BUFFERS),
         mb(BUFFER_BYTES), per(LANDED), mb(LANDED_BYTES),
         landed > 0 ? double(d[LATENCY_FRAMES]) / double(landed) : 0.0, ever[LATENCY_MOST], per(GONE),
         per(NOT_MAPPED));
    uint64_t reads_ever = 0, in_air_ever = 0;
    for (size_t i = READ_CURRENT; i <= READ_NEVER; i++) reads_ever += ever[i];
    for (size_t i = READ_IN_AIR; i <= READ_NOTHING; i++) in_air_ever += ever[i];
    logf(Level::Debug, TARGET,
         "  readback objects' locks per frame: read locks {:.2f}: every copy sent had landed (the newest GPU write "
         "handed back) {:.2f}, a newer copy in the air (the last landed handed back, its copy sent up to 1 frame "
         "before {:.2f}, 2 {:.2f}, 3 or more {:.2f}), a copy in the air and none landed {:.2f}, no copy ever sent (the "
         "GPU never wrote it) {:.2f}; locks that may write {:.2f} (since the start {}); at a lock's close {:.2f}: "
         "title memory as the layer left it {:.2f}, a CPU write found and the object sent up whole {:.2f} ({:.3f} MB; "
         "of them with a copy in the air {:.2f}, before its card copy was made {:.2f}), not judged {:.2f}; the read "
         "waits for no copy (0 ms); since the start {} read locks, {} with a copy in the air, {} CPU writes found",
         per(READ_CURRENT) + per(READ_IN_AIR) + per(READ_IN_AIR + 1) + per(READ_IN_AIR + 2) + per(READ_NOTHING) +
             per(READ_NEVER),
         per(READ_CURRENT), per(READ_IN_AIR), per(READ_IN_AIR + 1), per(READ_IN_AIR + 2), per(READ_NOTHING),
         per(READ_NEVER), per(WRITE_LOCKS), ever[WRITE_LOCKS], per(CLOSES), per(CLOSE_UNCHANGED), per(CPU_WRITES),
         mb(CPU_WRITE_BYTES), per(CPU_WRITES_IN_AIR), per(CPU_WRITES_NO_COPY), per(CLOSE_NOT_JUDGED), reads_ever,
         in_air_ever, ever[CPU_WRITES]);
    for (const auto& [key, g] : groups) {
        auto [coherent, len] = key;
        logf(Level::Debug, TARGET,
             "  readback objects of {} B in the {} heap: {} now; since their making copies sent {}, landed {}; read "
             "locks {} (every copy landed {}, a newer copy in the air {}, a copy in the air and none landed {}, never "
             "written {}); CPU writes found at a lock's close {}",
             len, coherent ? "coherent" : "write-combined", g.n, g.sent, g.landed,
             g.reads[0] + g.reads[1] + g.reads[2] + g.reads[3], g.reads[0], g.reads[1], g.reads[2], g.reads[3], g.cpu);
    }
    logf(Level::Debug, TARGET,
         "  readback objects checked per frame, read locks judged (once a frame per object) {:.2f}: title memory "
         "against what the layer last left there: equal {:.2f}, different {:.2f}, not hashed {:.2f}; copies that only "
         "compare {:.2f}: the card's bytes equal to title memory at the read {:.2f}, different {:.2f} (expected 0), "
         "not judged {:.2f}; since the start {} judged, {} different, {} compares, {} the card different",
         per(C_READS), per(C_EQUAL), per(C_DIFFERENT), per(C_NOT_HASHED), per(VERIFY_COPIES), per(VERIFY_EQUAL),
         per(VERIFY_DIFFERENT), per(VERIFY_SKIPPED), ever[C_READS], ever[C_DIFFERENT],
         ever[VERIFY_EQUAL] + ever[VERIFY_DIFFERENT], ever[VERIFY_DIFFERENT]);
}
#endif

}  // namespace vicious::gpu::mirror

using namespace vicious::gpu::mirror;

extern "C" {

// A copy recorded behind a submission that was never landed: its list let it
// go.
void vicious_gpu_readbacks_back_drop(void* back) { delete static_cast<ReadbackBack*>(back); }
// The copies of a submission that has run (the host list's backs), taken.
void vicious_gpu_readbacks_land(void* const* backs, size_t n) {
    std::vector<std::unique_ptr<ReadbackBack>> owned;
    owned.reserve(n);
    for (size_t i = 0; i < n; i++) owned.emplace_back(static_cast<ReadbackBack*>(backs[i]));
    readbacks_land(std::move(owned));
}

}  // extern "C"

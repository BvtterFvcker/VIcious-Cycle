// What one host copy does: its making, its refreshes from title memory, the
// snapshots and compares that find what shaders wrote, and the merges that
// put those bytes back into title memory (shadow.h holds the shapes).
#include "gpu/mirror/shadow.h"

#include "bridge/simd.h"

#include <condition_variable>
#include <deque>

namespace vicious::gpu::mirror {

std::atomic<uint64_t> shadow_live_[2];
std::atomic<uint64_t> shadow_small_[3];
std::atomic<uint64_t> shadow_mapped_[4];
std::atomic<uint64_t> shadow_mapped_read_[5];
std::atomic<uint64_t> shadow_race_[8];
std::atomic<uint64_t> shadow_card_bytes_[2];
std::atomic<uint64_t> shadow_card_stats_[7];
std::atomic<uint64_t> shadow_merge_settles_[4];
std::atomic<uint64_t> shadow_owned_live_[3];
std::atomic<uint64_t> shadow_taken_live_[2];
std::atomic<uint64_t> shadow_uploaded_live_[2];
std::atomic<uint64_t> shadow_let_go_[2];

namespace {

constexpr const char* TARGET = "vicious_gpu::shadow";
constexpr auto RELAXED = std::memory_order_relaxed;
constexpr size_t PAGE = SHADOW_PAGE;
// The host pools (hostmem's order).
constexpr size_t POOL_COPIES = 2, POOL_FED_HEAP = 3;

#define HERE std::string_view(__FILE__), uint32_t(__LINE__)

uint64_t round64k(uint64_t n) { return (n + 0xFFFF) & ~uint64_t(0xFFFF); }

// A host heap's line: where a buffer can be placed in it.
constexpr uint64_t FED_LINE = uint64_t(1) << 16;
// The lines a fed copy's heap has ahead of the copy's buffer: buffers placed
// in them begin one or two lines below the copy's first byte, which puts a
// view anywhere in the copy on a 12-byte element (65,536 mod 12 is 4), the
// heap's first lines included.
constexpr uint64_t FED_LEAD_LINES = 2;

// The fed heap's bytes ahead of its copy's buffer: two lines, or none with
// VICIOUS_FED_LEAD_LINES=0.
uint64_t fed_lead() {
    static const uint64_t lead = [] {
        const bool v = env("VICIOUS_FED_LEAD_LINES") != "0";
        logf(Level::Info, TARGET,
             "fed graphics heap: two 64 KiB lines ahead of its copy, so typed views in its first lines are not "
             "null (VICIOUS_FED_LEAD_LINES) on={}",
             v);
        return v ? FED_LEAD_LINES * FED_LINE : 0;
    }();
    return lead;
}

// Where in a fed copy's host heap a buffer begins for the copy's byte
// `offset` to lie a whole number of `element`s into it: the heap byte the
// buffer begins at, and the byte's offset in that buffer. The copy's own
// buffer begins `lead` into the heap and holds `bytes`. None if no line
// serves. A line below the copy's first byte is tried first (with the lead
// they serve every offset on 4 bytes for 12-byte elements), then a line after
// it, which needs the offset to be at least that far in (65,536 mod element
// repeats within element lines; the copy's own buffer is its line 0).
std::optional<std::pair<uint64_t, uint64_t>> fed_grid_line(uint64_t offset, uint64_t element, uint64_t bytes,
                                                           uint64_t lead) {
    if (element == 0 || offset >= bytes) return std::nullopt;
    for (uint64_t k = 1; k * FED_LINE <= lead; ++k)
        if ((offset + k * FED_LINE) % element == 0) return std::make_pair(lead - k * FED_LINE, offset + k * FED_LINE);
    for (uint64_t k = 1; k < element; ++k)
        if (k * FED_LINE <= offset && (offset - k * FED_LINE) % element == 0)
            return std::make_pair(lead + k * FED_LINE, offset - k * FED_LINE);
    return std::nullopt;
}

uint64_t micros_since(std::chrono::steady_clock::time_point from) {
    return uint64_t(
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - from).count());
}

uint64_t nanos_since(std::chrono::steady_clock::time_point from) {
    return uint64_t(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - from).count());
}

// ---- the counters (shadow.h names them; their slots)

// shadow_live_: host copies alive (also those only a list, a descriptor pass
// or a snapshot still holds) and the bytes of title memory they copy.
// shadow_small_: small title buffers' copies (under CARD_LEAST) alive (they
// stay in the PC's memory); then per frame line (taken): copies asked for
// (bound, or brought up to date) in the card's memory and in the PC's only.
// shadow_mapped_: mapped windows: bytes alive, windows made, windows left in
// the PC's memory for room, and declarations of shader writes to them (each
// makes the CPU read the copy over the bus).
// shadow_mapped_read_: bytes the CPU read from copies mapped in the card's
// memory since the last frame-rate line, by caller: a snapshot of a declared
// range (0), the compare of the relay's landing and of a waited-for
// submission (1, shadow_find_all), unused (2), the relay's merge (3),
// diagnostics (4).
// shadow_race_: what can lose or spoil bytes shaders wrote between their
// submission and its landing (each also said in a warning, the first few
// times):
// 0. a declared range released (no longer closed to refreshes, its snapshot
//    free to be given back or taken again) by a landing flight while another
//    flight still in the air declared it too (the host's landing);
// 1. a range a landing flight would have released twice, once as a range its
//    shaders write and once as a range its card copies write (it is released
//    once);
// 2. a snapshot given back with parts still noted for shadow_take_snapshots
//    (they would be copied into memory handed to another copy, and the range
//    compared with nothing);
// 3. unused;
// 4. a landing's compare or merge of a declared range of a copy in the PC's
//    memory that found no snapshot: what shaders wrote there is not put back;
// 5. pieces a landing's merge left because title memory was not there (for
//    a copy in the card's memory: its CPU side took the card's bytes and
//    title memory did not);
// 6. snapshot parts taken by shadow_take_snapshots (for scale);
// 7. 4 KiB pieces of our writes into title memory (write_mapped) that
//    failed: a page not there, or one guarded again between its opening and
//    the write (watch's our_write).
// shadow_card_bytes_: bytes alive of copies' card sides, and of their
// "before" twins.
// shadow_card_stats_: since the last frame line: bytes copied to card sides
// and the ranges they were; pieces compared on the card, pieces fetched and
// their bytes; the waits for the card the fetches added and their
// microseconds.
// shadow_merge_settles_: since the last frame line, why
// Shadow::merge_under_writes asked for a settle: the copy not write-watched,
// the journal could not say what the title wrote, no snapshot, more changed
// runs than a submission takes for copies in the card's memory.
// shadow_owned_live_: copies of memory the GPU owns: how many, their
// buffers' bytes in the card's memory, and how many are windows.
// shadow_taken_live_: of them, copies of taken buffers of the write-combined
// heap: how many, and their buffers' bytes.
// shadow_uploaded_live_: copies of buffer objects: how many, and their
// buffers' bytes (not among the owned).
// shadow_let_go_: copies of windows outside buffers let go since the start,
// and their bytes.

// Since the last frame-rate line, of the shader-written ranges looked for on
// the CPU (copies not in the card's memory): bytes snapshotted in windows
// outside buffers and in title buffers' copies; bytes compared in windows,
// in buffers' copies, and of those in copies of 1 MiB or more; ranges
// compared in windows and in buffers' copies.
std::atomic<uint64_t> back_class_[7];

// Since the last frame-rate line, of Shadow::merge_under_writes: pages
// compared, changed runs put in, and their bytes.
std::atomic<uint64_t> merged_[3];

#ifdef VICIOUS_DIAGNOSTICS
// Diagnostics, since the last frame-rate line, of shadow_store_runs: stores,
// their runs, the bytes from each store's first run to its last, and the
// bytes stored.
std::atomic<uint64_t> stored_[4];
// Refreshes around declared ranges (Shadow::update) and the gaps they
// refreshed.
std::atomic<uint64_t> gaps_[2];
// Of Shadow::writing: calls (0), declared ranges they found in the copy (1),
// microseconds waiting for the lock of pending (2), of the flights' counts
// (3), of before (4), (5 unused); snapshot buffers made (6) and the
// microseconds that took (7); shadow_take_snapshots calls (8) and their
// microseconds (9); bytes noted for snapshots (10); flights' counted ranges
// the calls found (11); (12 unused).
std::atomic<uint64_t> snap_stats_[13];
#endif

// Since the last frame-rate line, of shadow_wide calls of more than one job:
// calls of the submitting side and their wall time (microseconds), the time
// those callers waited for the kept threads after their own jobs; the same
// for calls from behind (shadow_wide_behind); jobs of another call run by a
// caller.
std::atomic<uint64_t> wide_pool_[7];

// The submission being prepared (its number among those started): what
// Shadow::writing counts a declared range for (Flights).
std::atomic<uint64_t> prepared_{0};

// The number of the last send of changed ranges to the card (the host's
// order of the queue) that every fetch still to be merged came after. Notes
// of sends up to it are of no use any more.
std::atomic<uint64_t> relay_fetched_{0};

// A lock taken; with diagnostics, the time spent waiting for it (only when
// it was held) counted in snap_stats_'s slot.
std::unique_lock<std::mutex> locked(std::mutex& m, [[maybe_unused]] size_t slot) {
    std::unique_lock<std::mutex> g(m, std::try_to_lock);
    if (g.owns_lock()) return g;
#ifdef VICIOUS_DIAGNOSTICS
    auto waiting = std::chrono::steady_clock::now();
    g.lock();
    snap_stats_[slot].fetch_add(micros_since(waiting), RELAXED);
#else
    g.lock();
#endif
    return g;
}

// ---- the byte scans (VICIOUS_SIMD, VICIOUS_SIMD_MEMORY, VICIOUS_SIMD_VERIFY:
// read once for the process, cpp\simd\config.cpp)

struct ByteKinds {
    int kind = 0;  // 0 plain, 1 vector
    bool verify = false;
};

const ByteKinds& byte_kinds() {
    static const ByteKinds k = [] {
        const vicious_simd_config_t& simd = *vicious_simd_config();
        ByteKinds out;
        out.kind = simd.memory ? 1 : 0;
        out.verify = simd.memory && simd.verify;
        return out;
    }();
    return k;
}

void scan_differs(const char* kernel, bool differ) {
    static std::atomic<bool> warned{false};
    if (differ && !warned.exchange(true))
        logf(Level::Warn, TARGET, "VICIOUS_SIMD_VERIFY: the vector byte scan differs from the reference kernel={}",
             kernel);
}

size_t common_prefix(const uint8_t* a, const uint8_t* b, size_t n) {
    const ByteKinds& k = byte_kinds();
    size_t got = vicious_simd_common_prefix(a, b, n, k.kind);
    if (k.verify && k.kind != 0) {
        size_t want = vicious_simd_common_prefix(a, b, n, 0);
        scan_differs("common_prefix", got != want);
        return want;
    }
    return got;
}

// Fixed-size chunks compared with memcmp (two vector comparisons on x64);
// only the last unequal chunk is searched byte by byte.
constexpr size_t DIFF_CHUNK = 32;

// Thread-local scratch reused across refreshes (extra 12): no allocation per
// refresh once grown. VICIOUS_FLAT_NOTES=0 gives each use its own memory, as
// before.
bool flat_notes() {
    static const bool on = env("VICIOUS_FLAT_NOTES") != "0";
    return on;
}

template <typename V>
void scratch_done(V& v) {
    v.clear();
    if (!flat_notes()) v.shrink_to_fit();
}

}  // namespace

// ---- the helpers shared by the copies' files

const char* who_words(Who who) {
    static constexpr const char* WORDS[WHOS] = {
        "root SRV with an engine size",
        "root SRV without a size",
        "root CBV",
        "root UAV",
        "vertex buffer",
        "index buffer",
        "table SRV",
        "table UAV",
        "table CBV",
        "table view of another kind",
        "view heap picked by index (declared: the span of the copy's views)",
        "indirect arguments",
        "title copy source",
        "title copy destination",
        "fill or copy on the card",
        "ray-tracing builder range",
        "ray-tracing whole copy",
    };
    size_t i = size_t(who);
    return i < WHOS ? WORDS[i] : "?";
}

std::optional<size_t> shadow_first_difference(const uint8_t* a, const uint8_t* b, size_t n) {
    size_t at = common_prefix(a, b, n);
    if (at >= n) return std::nullopt;
    return at;
}

std::optional<size_t> shadow_last_difference(const uint8_t* a, const uint8_t* b, size_t n) {
    size_t tail = n % DIFF_CHUNK;
    for (size_t i = n; i > n - tail; i--)
        if (a[i - 1] != b[i - 1]) return i - 1;
    size_t chunks = n / DIFF_CHUNK;
    for (size_t c = chunks; c > 0; c--) {
        size_t at = (c - 1) * DIFF_CHUNK;
        if (std::memcmp(a + at, b + at, DIFF_CHUNK) == 0) continue;
        for (size_t i = at + DIFF_CHUNK; i > at; i--)
            if (a[i - 1] != b[i - 1]) return i - 1;
    }
    return std::nullopt;
}

void shadow_changed_runs(const uint8_t* now, const uint8_t* was, size_t n, std::vector<Range>& out) {
    out.clear();
    if (n == 0) return;
    const ByteKinds& k = byte_kinds();
    if (k.verify && k.kind != 0) {
        // Each scan checked against the reference, a run at a time.
        size_t i = 0;
        while (i < n) {
            size_t eq = vicious_simd_common_prefix(now + i, was + i, n - i, k.kind);
            size_t eq_ref = vicious_simd_common_prefix(now + i, was + i, n - i, 0);
            scan_differs("common_prefix", eq != eq_ref);
            i += eq_ref;
            if (i >= n) break;
            size_t first = i;
            size_t ne = vicious_simd_differing_prefix(now + i, was + i, n - i, k.kind);
            size_t ne_ref = vicious_simd_differing_prefix(now + i, was + i, n - i, 0);
            scan_differs("differing_prefix", ne != ne_ref);
            i += ne_ref;
            out.emplace_back(first, i - first);
        }
        return;
    }
    thread_local std::vector<size_t> pairs;
    size_t room = 2 * (n / 2 + 1);
    if (pairs.size() < room) pairs.resize(room);
    size_t count = vicious_simd_changed_runs(now, was, n, k.kind, pairs.data());
    out.reserve(count);
    for (size_t i = 0; i < count; i++) out.emplace_back(pairs[2 * i], pairs[2 * i + 1]);
    if (!flat_notes()) {
        pairs.clear();
        pairs.shrink_to_fit();
    }
}

void shadow_race(size_t kind, const std::function<std::string()>& what) {
    uint64_t n = shadow_race_[kind].fetch_add(1, RELAXED);
    static std::atomic<uint64_t> said[8];
    if (kind != 6 && said[kind].fetch_add(1, RELAXED) < 8)
        logf(Level::Warn, TARGET, "shader-written bytes at risk: {} kind={} count={}", what(), kind, n + 1);
}

void shadow_mapped_read(size_t caller, size_t bytes) {
    shadow_mapped_read_[caller].fetch_add(bytes, RELAXED);
    busacct_mapped_read(bytes);  // VICIOUS_BUS_ACCOUNT
}

std::vector<Range> shadow_joined(std::vector<Range> ranges) {
    std::sort(ranges.begin(), ranges.end());
    std::vector<Range> out;
    out.reserve(ranges.size());
    for (auto [from, to] : ranges) {
        if (!out.empty() && from <= out.back().second)
            out.back().second = std::max(out.back().second, to);
        else
            out.emplace_back(from, to);
    }
    return out;
}

std::vector<Range> shadow_outside(size_t from, size_t to, std::vector<Range> skip) {
    std::sort(skip.begin(), skip.end());
    std::vector<Range> out;
    size_t at = from;
    for (auto [a, b] : skip) {
        if (b <= at) continue;
        if (a >= to) break;
        if (a > at) out.emplace_back(at, a);
        at = std::max(at, b);
    }
    if (at < to) out.emplace_back(at, to);
    return out;
}

namespace {

// The merge of what the card wrote in a stretch of a copy. now is what the
// card's memory holds there, read once; was is the copy's reference for the
// stretch (its snapshot, or the CPU's side of a copy in the card's memory):
// what the card's memory held when it was last looked at; title is title
// memory as just read. Every byte the card changed (now differs from was)
// goes into title; every other byte of title keeps what was read, so a byte
// the title wrote and the card did not keeps the title's value. The runs of
// changed bytes that title memory did not already hold are added to runs, as
// (offset in the stretch plus at, bytes): those, and only those, are stored
// into title memory (store_runs). A byte between them is not stored, not even
// with the value just read: a title thread may write it between the read and
// the store, and nothing excludes it (title writes to write-watched memory
// fault nowhere), so the store would undo the title's write.
//
// Nothing is stored into now's source here, and the relay's callers store
// nothing there: the card may be writing it for a later flight at this
// moment, and a store there, even of the value just read, could undo that
// write. Each caller sets the reference itself.
void merge_piece(const uint8_t* now, const uint8_t* was, uint8_t* title, size_t n, size_t at,
                 std::vector<Range>& runs) {
    thread_local std::vector<Range> changed;
    shadow_changed_runs(now, was, n, changed);
    for (auto [a, m] : changed) {
        if (std::memcmp(title + a, now + a, m) != 0) {
            std::memcpy(title + a, now + a, m);
            runs.emplace_back(at + a, m);
        }
    }
    scratch_done(changed);
}

// Stores the runs of a merge into title memory: runs are (offset, bytes) in
// bytes, whose offset 0 is title address start, in order. One watch
// our_write over the runs' cover, from the first run's first byte to the last
// run's last: the notices of a layer write (final ranges, buffer objects, the
// title's textures, the fed heap) and the opening of the guarded blocks are
// made once for the cover, under one hold of the guards' lock, and the runs
// are written one by one inside it. The notices over the cover are more than
// was stored, never less: each only makes its consumer take title memory
// again. The bytes between runs are not written, so the kernel's write watch
// marks only the pages of runs; a title write between them marks its own.
//
// What it costs: one kernel write (write_mapped) per run, all of them inside
// the one hold of the guards' lock, which a title write to a guarded block
// anywhere waits for. A stretch of values the card changed in some bytes and
// not others (floats whose high byte stays) is a run every few bytes. The
// bytes stored.
size_t store_runs(size_t start, const uint8_t* bytes, std::span<const Range> runs) {
    if (runs.empty()) return 0;
    size_t first = runs.front().first;
    size_t last = runs.back().first, n = runs.back().second;
    size_t cover = last + n - first;
    // VICIOUS_TITLE_WRITES: the cover (the runs lie inside it).
    titlewatch_note(TitleSite::ShaderPutBack, start + first, cover);
    watch_our_write(start + first, cover, [&] {
        for (auto [a, m] : runs)
            write_mapped(reinterpret_cast<uint8_t*>(start + a), bytes + a, m);
    });
    size_t stored = 0;
    for (auto [a, m] : runs) stored += m;
#ifdef VICIOUS_DIAGNOSTICS
    stored_[0].fetch_add(1, RELAXED);
    stored_[1].fetch_add(runs.size(), RELAXED);
    stored_[2].fetch_add(cover, RELAXED);
    stored_[3].fetch_add(stored, RELAXED);
#endif
    return stored;
}

// What Shadow::copy_back_with does with a piece that differs from the
// snapshot: host is the copy's bytes there, old the snapshot's (n each). From
// the first byte that differs to the last, title memory is read into title
// (scratch, sized to that stretch) by read (the stretch's offset in the
// piece, where to, bytes), the GPU's bytes are put in (merge_piece) and host
// takes the result. The stretch's offset in the piece, with runs (scratch)
// holding the runs to store, as offsets in the stretch (the bytes are
// title's); none if nothing differs or title memory is not there.
template <typename Read>
std::optional<size_t> back_piece(uint8_t* host, const uint8_t* old, size_t n, std::vector<uint8_t>& title,
                                 std::vector<Range>& runs, Read&& read) {
    // From the first byte that differs to the last: title memory is read
    // there only (a shader that sets a few words of a piece cost a read, a
    // walk and a write of all 64 KiB of it).
    auto first = shadow_first_difference(host, old, n);
    if (!first) return std::nullopt;
    size_t last = shadow_last_difference(host, old, n).value_or(*first);
    size_t m = last + 1 - *first;
    title.assign(m, 0);
    if (!read(*first, title.data(), m)) return std::nullopt;
    // Title memory with the GPU's bytes put in; the copy takes the title's
    // bytes in turn (a title write after the read marks its page written, and
    // the copy's next refresh takes it).
    runs.clear();
    merge_piece(host + *first, old + *first, title.data(), m, 0, runs);
    std::memcpy(host + *first, title.data(), m);
    if (runs.empty()) return std::nullopt;
    return first;
}

// ---- the snapshot pool

// Snapshot memory kept for reuse (already touched, so no page faults).
std::mutex pool_lock_;
std::vector<SnapBuf> pool_;

// An empty buffer with room for n bytes, from the pool if it has one of
// about that size: a small copy's snapshot took the 174 MB buffer kept for
// the big heap's, which then got another, until eight of them were reserved
// (1.4 GB in one run).
SnapBuf pooled(size_t n) {
    std::lock_guard g(pool_lock_);
    size_t most = std::max(n > SIZE_MAX / 4 ? SIZE_MAX : n * 4, size_t(1) << 20);
    std::optional<size_t> fit;
    for (size_t i = 0; i < pool_.size(); i++) {
        size_t cap = pool_[i].cap;
        if (cap >= n && cap <= most && (!fit || cap < pool_[*fit].cap)) fit = i;
    }
    if (fit) {
        SnapBuf out = std::move(pool_[*fit]);
        pool_[*fit] = std::move(pool_.back());
        pool_.pop_back();
        return out;
    }
    return SnapBuf(n);
}

// Returns a snapshot buffer to the pool: at most 8 kept, the largest, and of
// those the largest one and the next ones up to KEPT bytes in all.
void give_back(SnapBuf v) {
    constexpr size_t KEPT = size_t(512) << 20;
    std::lock_guard g(pool_lock_);
    pool_.push_back(std::move(v));
    std::stable_sort(pool_.begin(), pool_.end(), [](const SnapBuf& a, const SnapBuf& b) { return a.cap > b.cap; });
    if (pool_.size() > 8) pool_.resize(8);
    size_t seen = 0, total = 0;
    std::erase_if(pool_, [&](const SnapBuf& b) {
        seen++;
        total = total > SIZE_MAX - b.cap ? SIZE_MAX : total + b.cap;
        return !(seen == 1 || total <= KEPT);
    });
}

// ---- the kept threads
//
// The snapshots of a submission's shader-written ranges, and the compare
// that finds what the shaders wrote, run on several threads across ranges.
//
// Both ran range by range on the submitting thread, a range on several
// threads only if it was 16 MiB or more. The ranges left on the CPU's side
// since the big buffers went to the card are small and many: in one run,
// 7,024 declared ranges a frame, 375 MB of them compared after the card ran
// in 563 pieces of work, none of 16 MiB: 51 ms a frame of snapshots and 35 ms
// of comparing, one thread, bound by one core's memory speed.
//
// So a submission's snapshots are noted as it is prepared and taken together
// when its refreshes are done, just before it goes to the card
// (shadow_take_snapshots), and the compares of everything declared run
// together after the card (shadow_find_all), both cut into pieces of work of
// about 1 MiB for a few threads that are kept (shadow_wide). The bytes taken
// and the bytes compared are the same ones: a range's bytes cannot change
// between the moment it is declared and the end of the preparing (a declared
// range is left alone by every refresh, the title's own copies write title
// memory and not the copy, and the card runs the lists only afterwards).

// The jobs of one call of shadow_wide not yet taken: the call's number and
// the jobs.
struct WideBatch {
    uint64_t id = 0;
    std::deque<WideJob> jobs;
};

struct Workers {
    std::mutex lock;
    std::condition_variable more;
    std::vector<WideBatch> batches;
};

thread_local bool wide_behind_ = false;

// The next job: the first batch's; empty batches are let go.
std::optional<WideJob> next_job(std::vector<WideBatch>& batches) {
    auto it = std::find_if(batches.begin(), batches.end(), [](const WideBatch& b) { return !b.jobs.empty(); });
    if (it == batches.end()) return std::nullopt;
    WideJob job = std::move(it->jobs.front());
    it->jobs.pop_front();
    std::erase_if(batches, [](const WideBatch& b) { return b.jobs.empty(); });
    return job;
}

Workers& workers() {
    static Workers w;
    static std::once_flag started;
    std::call_once(started, [] {
        unsigned hw = std::thread::hardware_concurrency();
        size_t n = std::clamp<size_t>(hw ? hw / 4 : 4, 2, 6);
        for (size_t i = 0; i < n; i++) {
            std::thread([i] {
                std::wstring name = L"vicious-wide-" + std::to_wstring(i);
                SetThreadDescription(GetCurrentThread(), name.c_str());
                vicious_gpu_layer_thread_starts();
                for (;;) {
                    WideJob job;
                    {
                        std::unique_lock g(w.lock);
                        StallNote noted(Doing::Idle, 0);
                        for (;;) {
                            if (auto j = next_job(w.batches)) {
                                job = std::move(*j);
                                break;
                            }
                            w.more.wait(g);
                        }
                    }
                    VICIOUS_GPU_ZONE("refresh job");
                    job();
                }
            }).detach();
        }
    });
    return w;
}

// About this many bytes to a piece of work for shadow_wide.
constexpr size_t WIDE_JOB = 1 << 20;

// The snapshots noted while a submission is prepared (from, to, bytes),
// taken by shadow_take_snapshots.
std::mutex snaps_lock_;
std::vector<std::tuple<size_t, size_t, size_t>> snaps_;

// copies (from, to, bytes) as pieces of work of about WIDE_JOB bytes each:
// long ones cut, short ones together.
std::vector<WideJob> copy_jobs(const std::vector<std::tuple<size_t, size_t, size_t>>& copies) {
    std::vector<WideJob> jobs;
    std::vector<std::tuple<size_t, size_t, size_t>> group;
    size_t bytes = 0;
    auto flush = [&] {
        if (group.empty()) return;
        jobs.emplace_back([g = std::move(group)] {
            // The caller's ranges: a host copy's mapping and its snapshot,
            // which do not overlap.
            for (auto [src, dst, len] : g)
                std::memcpy(reinterpret_cast<void*>(dst), reinterpret_cast<const void*>(src), len);
        });
        group = {};
    };
    for (auto [src, dst, len] : copies) {
        size_t at = 0;
        while (at < len) {
            size_t n = std::min(WIDE_JOB - bytes, len - at);
            group.emplace_back(src + at, dst + at, n);
            at += n;
            bytes += n;
            if (bytes >= WIDE_JOB) {
                flush();
                bytes = 0;
            }
        }
    }
    flush();
    return jobs;
}

// For each of scans (where a copy's bytes are, where its snapshot's are, the
// title address the copy starts at, offsets from and to): the 64 KiB pieces
// (cut at multiples of 64 KiB of title memory) of [from, to) whose bytes
// differ, as (offset, bytes) in order. On several threads (shadow_wide), in
// pieces of work of about WIDE_JOB bytes that hold whole pieces.
std::vector<std::vector<Range>> find_pieces(
    const std::vector<std::tuple<size_t, size_t, size_t, size_t, size_t>>& scans) {
    // What a job finds: (which scan, its place among that scan's jobs, the
    // pieces).
    struct Found {
        size_t which, place;
        std::vector<Range> pieces;
    };
    struct Part {
        size_t data, before, start, from, to, which, place;
    };
    auto found = std::make_shared<std::pair<std::mutex, std::vector<Found>>>();
    std::vector<WideJob> jobs;
    std::vector<Part> group;
    size_t bytes = 0;
    auto flush = [&] {
        if (group.empty()) return;
        jobs.emplace_back([g = std::move(group), found] {
            std::vector<Found> mine;
            mine.reserve(g.size());
            for (const Part& p : g) {
                std::vector<Range> pieces;
                size_t at = p.from;
                while (at < p.to) {
                    size_t n = std::min(PIECE - (p.start + at) % PIECE, p.to - at);
                    // Inside the copy's mapping and its snapshot (which holds
                    // the copy's bytes at the copy's offsets); nothing writes
                    // either while a submission's results are compared.
                    if (std::memcmp(reinterpret_cast<const void*>(p.data + at),
                                    reinterpret_cast<const void*>(p.before + at), n) != 0)
                        pieces.emplace_back(at, n);
                    at += n;
                }
                mine.push_back({p.which, p.place, std::move(pieces)});
            }
            std::lock_guard l(found->first);
            for (Found& f : mine) found->second.push_back(std::move(f));
        });
        group = {};
    };
    size_t count = scans.size();
    for (size_t which = 0; which < count; which++) {
        auto [data, before, start, from, to] = scans[which];
        size_t at = from, place = 0;
        while (at < to) {
            // Cut where pieces end, so that every job sees whole pieces.
            size_t room = std::max(WIDE_JOB > bytes ? WIDE_JOB - bytes : 0, PIECE);
            size_t next = std::min(at + room, to);
            if (next < to) {
                next -= (start + next) % PIECE;
                if (next <= at) next = std::min(at + PIECE - (start + at) % PIECE, to);
            }
            group.push_back({data, before, start, at, next, which, place});
            bytes += next - at;
            place++;
            at = next;
            if (bytes >= WIDE_JOB) {
                flush();
                bytes = 0;
            }
        }
    }
    flush();
    shadow_wide(std::move(jobs));
    std::vector<Found> all;
    {
        std::lock_guard l(found->first);
        all = std::move(found->second);
    }
    std::sort(all.begin(), all.end(),
              [](const Found& a, const Found& b) { return std::tie(a.which, a.place) < std::tie(b.which, b.place); });
    std::vector<std::vector<Range>> out(count);
    for (Found& f : all) out[f.which].insert(out[f.which].end(), f.pieces.begin(), f.pieces.end());
    return out;
}

// The 64 KiB pieces, cut at multiples of 64 KiB of title memory, that hold
// offsets [from, to) of a copy of memory from start on (from < to); piece 0
// holds offset 0.
std::pair<size_t, size_t> pieces_of(size_t start, size_t from, size_t to) {
    size_t first = start / PIECE;
    return {(start + from) / PIECE - first, (start + to - 1) / PIECE - first + 1};
}

// The offsets that piece holds of a copy of len bytes of memory from start on.
Range piece_at(size_t start, size_t len, size_t piece) {
    size_t first = start / PIECE;
    size_t lo = (first + piece) * PIECE;
    lo = lo > start ? lo - start : 0;
    size_t hi = std::min((first + piece + 1) * PIECE - start, len);
    return {lo, hi};
}

// CardSpan for offsets [from, to) (from < to) of a copy of title memory from
// start on.
CardSpan card_span_of(size_t start, size_t from, size_t to) {
    auto [lo, hi] = pieces_of(start, from, to);
    return CardSpan{uint32_t(from), uint32_t(to), uint32_t(lo), uint32_t(hi - lo), uint32_t(start % PIECE)};
}

// The offsets of piece i of span that lie in the span, for a copy of len
// bytes of title memory from start on: what is fetched and merged of a piece
// the compare found differing.
Range card_piece_of(size_t start, size_t len, const CardSpan& span, uint32_t i) {
    auto [lo, hi] = piece_at(start, len, size_t(span.first) + i);
    return {std::max(lo, size_t(span.from)), std::min(hi, size_t(span.to))};
}

// ---- the copies in the card's memory

std::mutex carded_lock_;
std::vector<Shadow*> carded_;

void carded_remove(Shadow* s) {
    std::lock_guard g(carded_lock_);
    std::erase(carded_, s);
}

// ---- the making of copies

std::atomic<uint64_t> next_id_{1};

void host_name(ID3D12Resource* buffer, const std::string& text) {
    vicious_gpu_name(buffer, text.data(), text.size());
}

uint64_t gpu_of(ID3D12Resource* buffer) { return buffer->GetGPUVirtualAddress(); }

// A buffer of size bytes in the card's memory for a title buffer's copy, if
// the copy is to be there: the size is at least CARD_LEAST and below 1 GiB
// (the compare counts in 32 bits), and the host has what it takes
// (card_ready). why: set to why a copy that could be on the card is not
// (placeline's PLACE_WHY_*), for VICIOUS_PLACE_LINE.
ID3D12Resource* card_for(uint64_t size, uint8_t& why) {
    if (size < CARD_LEAST || size >= (uint64_t(1) << 30)) return nullptr;
    if (!vicious_gpu_host_present() || !vicious_gpu_host_card_ready()) return nullptr;
    // Only while the card has room by the layer's budget (cardmem's
    // may_place), and CARD_MOST at most.
    if (!vicious_gpu_cardmem_may_place(size)) {
        why = PLACE_WHY_LINE;
        return nullptr;
    }
    if (shadow_card_bytes_[0].fetch_add(size, RELAXED) + size > CARD_MOST) {
        shadow_card_bytes_[0].fetch_sub(size, RELAXED);
        why = PLACE_WHY_CAP;
        return nullptr;
    }
    auto* buffer = static_cast<ID3D12Resource*>(vicious_gpu_host_uav_buffer(POOL_COPIES, size));
    if (!buffer) {
        shadow_card_bytes_[0].fetch_sub(size, RELAXED);
        why = PLACE_WHY_RUNTIME;
        placeline_runtime_refused();
    }
    return buffer;
}

// Windows hold what draws and dispatches read from the title's own allocator
// (root views, vertices, indices, views of memory): one run had 1,452 of them
// alive, 5,976 MB, every one in the PC's memory, so every such read crossed
// the bus (the walks' page directory, in that memory, cost the walks 71 ms a
// frame against 12 in the card's). A mapped window is one buffer: the
// refresh copies title memory into it as before, the stores going over the
// bus as the card's copies do now ("sent up"), and shaders read it in the
// card's memory. Nothing is staged, hashed or sent.
//
// What it needs is that the CPU never reads the copy: the refresh writes it,
// and the paths that read a copy are those for shader writes (the snapshot
// before a submission, the compare and copy-back after), which windows do
// not take (one run: "0.0 MB compared in 0 ranges of windows outside
// buffers"; counted on the memory line if one does: it works, slowly), and
// diagnostics.
//
// A window is mapped while the bytes are under WINDOW_MAPPED_MOST and the
// card has room by the layer's budget, as for title buffers (card_for).
ID3D12Resource* window_mapped_for(uint64_t size, uint8_t& why, uint8_t*& data) {
    if (!vicious_gpu_host_present()) return nullptr;
    bool room = vicious_gpu_cardmem_may_place(size) != 0;
    if (!room || shadow_mapped_[0].fetch_add(size, RELAXED) + size > WINDOW_MAPPED_MOST) {
        if (room) shadow_mapped_[0].fetch_sub(size, RELAXED);
        why = room ? PLACE_WHY_CAP : PLACE_WHY_LINE;
        shadow_mapped_[2].fetch_add(1, RELAXED);
        return nullptr;
    }
    auto* made = static_cast<ID3D12Resource*>(vicious_gpu_host_card_mapped_buffer(POOL_COPIES, size, 1, &data));
    if (!made) {
        shadow_mapped_[0].fetch_sub(size, RELAXED);
        why = PLACE_WHY_RUNTIME;
        placeline_runtime_refused();
    } else {
        shadow_mapped_[1].fetch_add(1, RELAXED);
    }
    return made;
}

// mirrored's copy on a standing piece (VICIOUS_COPY_SLABS): the piece's
// buffer is of the copy's size on 64 KiB, as the host's shared buffer, zero
// at hand-out, and in the PC's memory as today (or, with
// VICIOUS_COPY_SLABS_MEM=card, in the card's memory the CPU maps: marked
// mapped as a mapped window is).
ShadowRef slab_copy(uint64_t start, uint64_t len, uint64_t size, std::unique_ptr<Slab> slab) {
    ID3D12Resource* buffer = slab->resource();
    buffer->AddRef();
    host_name(buffer, std::format("title buffer {:#x}+{:#x} (slab)", start, len));
    ShadowRef s(shadow_new(buffer, slab->data(), gpu_of(buffer), start, len), true);
    if (slab->card()) {
        s->mapped = true;
    } else {
        shadow_small_[0].fetch_add(1, RELAXED);
        copyslab_alive(size, true);
    }
    s->slab = std::move(slab);
    s->place.refused(0, size);
    return s;
}

}  // namespace

// ---- the copy object

SnapBuf::SnapBuf(size_t n) : bytes(new uint8_t[n ? n : 1]), cap(n) {}

void shadow_retain(Shadow* s) { s->refs.fetch_add(1, std::memory_order_relaxed); }

bool shadow_try_retain(Shadow* s) {
    size_t r = s->refs.load(std::memory_order_relaxed);
    while (r != 0)
        if (s->refs.compare_exchange_weak(r, r + 1, std::memory_order_acquire, std::memory_order_relaxed)) return true;
    return false;
}

void shadow_release(Shadow* s) {
    if (s->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) delete s;
}

Shadow* shadow_new(ID3D12Resource* buffer, uint8_t* data, uint64_t gpu, uint64_t start, uint64_t len) {
    auto* s = new Shadow();
    size_t pages = size_t((start + len + PAGE - 1) / PAGE - start / PAGE);
    shadow_live_[0].fetch_add(1, RELAXED);
    shadow_live_[1].fetch_add(len, RELAXED);
    s->buffer = Com<ID3D12Resource>(buffer);
    s->data = data;
    s->gpu_base = gpu;
    s->start = start;
    s->len = len;
    s->copied.assign(pages, 0);
    s->used.store(vicious_gpu_moment(), RELAXED);
    s->id = next_id_.fetch_add(1, RELAXED);
    s->refs.store(1, std::memory_order_relaxed);
    return s;
}

Shadow::~Shadow() {
    if (in_carded) carded_remove(this);
    if (in_ahead.load(RELAXED)) bufahead_forget(this);
    if (readback) readbacks_copy_gone(*readback, this);
    if (place.listed()) placeline_forget(this);
    // The buffer goes before the heap it is placed in (place_hold).
    if (in_place) {
        nativeplace_forget(this);
        buffer = Com<ID3D12Resource>();
    }
    // Never counted (shadow_pieces).
    if (pieces) return;
    shadow_live_[0].fetch_sub(1, RELAXED);
    shadow_live_[1].fetch_sub(len, RELAXED);
    // VICIOUS_COPY_SLABS: a slab in the card's memory is mapped but was not
    // counted among the mapped windows' bytes; the piece goes back to the
    // stock (after the running submissions, copyslab).
    bool slab_card = slab && slab->card();
    if (slab) copyslab_give_back(std::move(slab));
    if (card_small) copyslab_card_gone(round64k(len));
    if (mapped && !slab_card) shadow_mapped_[0].fetch_sub(len, RELAXED);
    if (in_place) {
        // Not among the counted kinds (nativeplace counts them).
    } else if (uploaded) {
        shadow_uploaded_live_[0].fetch_sub(1, RELAXED);
        shadow_uploaded_live_[1].fetch_sub(round64k(len), RELAXED);
    } else if (fed) {
        // Not among the copies of memory the GPU owns.
    } else if (owned) {
        shadow_owned_live_[0].fetch_sub(1, RELAXED);
        const uint64_t width = page_width ? page_width : round64k(len);
        shadow_owned_live_[1].fetch_sub(width, RELAXED);
        if (window) shadow_owned_live_[2].fetch_sub(1, RELAXED);
        if (taken) {
            shadow_taken_live_[0].fetch_sub(1, RELAXED);
            shadow_taken_live_[1].fetch_sub(width, RELAXED);
        }
    } else if (!card && !window && !mapped && round64k(len) < CARD_LEAST) {
        shadow_small_[0].fetch_sub(1, RELAXED);
        copyslab_alive(round64k(len), false);  // VICIOUS_COPY_SLABS
    }
    if (card) {
        shadow_card_bytes_[0].fetch_sub(card->size, RELAXED);
        if (card->before) shadow_card_bytes_[1].fetch_sub(shadow_card_hash_bytes(card->size), RELAXED);
    }
}

ShadowRef shadow_pieces(ID3D12Resource* buffer, uint64_t start, uint64_t len) {
    ShadowRef s(shadow_new(buffer, nullptr, gpu_of(buffer), start, 0), true);
    shadow_live_[0].fetch_sub(1, RELAXED);
    s->len = len;
    s->watched.store(NOT_WATCHED, RELAXED);
    s->owned = true;
    s->pieces = true;
    return s;
}

// The host copy of [start, start + len), memory the GPU owns (regions'
// owned): a buffer in the card's memory of the copy's size on 64 KiB, made
// zeroed, that no CPU maps. Shaped as a copy so that everything that binds,
// views or keeps one works on it unchanged; what copies does nothing
// (refresh, gpu_writes, update).
//
// A buffer of the title's alias pool is placed in the pool's heap where its
// host copies share memory (poolheap): its bytes are then another resource's
// outside its own passes, as on the console, and it is not zeroed.
ShadowRef shadow_owned_copy(uint64_t start, uint64_t len, bool window) {
    uint64_t size = round64k(len);
    if (!vicious_gpu_host_present()) return {};
    ID3D12Resource* buffer = nullptr;
    uint64_t page_width = 0;  // placed on pages: the buffer's bytes
    if (!window) {
        void* heap = nullptr;
        uint64_t offset = 0;
        if (vicious_gpu_poolheap_buffer(size_t(start), size, &heap, &offset)) {
            buffer = static_cast<ID3D12Resource*>(vicious_gpu_host_uav_buffer_from(heap, offset, size));
            if (buffer && !vicious_gpu_poolheap_hold(buffer, heap)) {
                buffer->Release();
                buffer = nullptr;
            }
            if (!buffer) vicious_gpu_poolheap_refused();
            static_cast<IUnknown*>(heap)->Release();
        }
    }
    bool counting = copyslab_card_counting();
    std::optional<uint64_t> card_made;
    std::unique_ptr<Slab> slab;
    std::shared_ptr<void> owned_place;
    if (buffer) {
        if (counting) copyslab_card_not_served(false);
    } else {
        // VICIOUS_COPY_SLABS=verify|1: a standing card piece.
        if (!window) slab = copyslab_take_card(size);
        // VICIOUS_OWNED_SLABS: placed in a heap shared by many, not a
        // committed buffer of its own (a kernel call of 1-3 ms); a small one
        // on 4 KiB pages where the device places buffers so (ownedslab_grain).
        std::optional<OwnedPlace> placed;
        if (!slab && !window) placed = ownedslab_place(ownedslab_grain(len));
        if (placed && placed->pages) {
            buffer = static_cast<ID3D12Resource*>(
                vicious_gpu_host_uav_buffer_from_tight(placed->heap.get(), placed->offset, placed->bytes));
            if (buffer) page_width = placed->bytes;
        } else if (placed) {
            buffer = static_cast<ID3D12Resource*>(vicious_gpu_host_uav_buffer_from(placed->heap.get(), placed->offset, size));
        }
        if (placed) {
            if (buffer && !vicious_gpu_poolheap_hold(buffer, placed->heap.get())) {
                buffer->Release();
                buffer = nullptr;
            }
            // A reused range is tied to its buffer (and zeroed ahead of the
            // next submission when it was used before).
            if (buffer && !ownedslab_bind(*placed, buffer)) {
                buffer->Release();
                buffer = nullptr;
            }
            if (!buffer) {
                ownedslab_unplace(*placed);
                placed.reset();
                page_width = 0;
            }
        }
        if (slab) {
            buffer = slab->resource();
            buffer->AddRef();
        } else if (placed) {
            owned_place = std::move(placed->place);
        } else {
            auto at = std::chrono::steady_clock::now();
            buffer = static_cast<ID3D12Resource*>(vicious_gpu_host_uav_buffer(POOL_COPIES, size));
            if (!buffer) return {};
            if (counting) card_made = nanos_since(at);
        }
    }
    host_name(buffer, std::format("title memory {:#x}+{:#x}, the GPU's", start, len));
    ShadowRef s(shadow_new(buffer, nullptr, gpu_of(buffer), start, len), true);
    s->watched.store(NOT_WATCHED, RELAXED);
    s->window = window;
    s->owned = true;
    s->slab = std::move(slab);
    s->owned_place = std::move(owned_place);
    s->page_width = page_width;
    s->taken = !window && regions_in_taken(size_t(start), size_t(len));
    if (card_made) {
        if (window) {
            copyslab_card_not_served(true);
        } else {
            CardKind kind = s->taken ? CardKind::Taken : CardKind::Owned;
            s->card_small = copyslab_card_made(kind, size, *card_made);
        }
    }
    const uint64_t width = page_width ? page_width : size;
    shadow_owned_live_[0].fetch_add(1, RELAXED);
    shadow_owned_live_[1].fetch_add(width, RELAXED);
    if (window) shadow_owned_live_[2].fetch_add(1, RELAXED);
    if (s->taken) {
        shadow_taken_live_[0].fetch_add(1, RELAXED);
        shadow_taken_live_[1].fetch_add(width, RELAXED);
        s->readback = readbacks_of(size_t(start), size_t(len));
    }
    logf(Level::Trace, TARGET, "host copy: of memory the GPU owns, made in the card's memory start={:#x} len={} window={}",
         start, len, window);
    return s;
}

// The title's graphics heap fed (heapfeed): a buffer in the card's memory of
// the heap's title buffer's size on 64 KiB, made zeroed, that no CPU maps,
// placed over a host heap of its own (Shadow::on_element places more in it).
// Shaped as shadow_owned_copy's, so that everything that binds, views or
// keeps a copy works on it unchanged: nothing refreshes it, guards it,
// compares it or copies it back; its bytes go up from title memory through
// the feed. Not counted with the copies of memory the GPU owns.
//
// mapped (VICIOUS_REBAR_HEAP, Hydrogen phase 8.1b.4b): the host heap is a GPU
// upload heap and the buffer stays mapped (Lines::mapped): the feed writes the
// title's bytes straight into it, with no upload memory and no copy queue.
// None where the device has no GPU upload heaps.
ShadowRef shadow_fed_copy(uint64_t start, uint64_t len, bool mapped) {
    uint64_t size = round64k(len);
    if (!vicious_gpu_host_present()) return {};
    void* heap = nullptr;
    uint8_t* data = nullptr;
    const uint64_t lead = fed_lead();
    auto* buffer = static_cast<ID3D12Resource*>(
        mapped ? vicious_gpu_host_mapped_buffer_in_heap(POOL_FED_HEAP, size, lead, &heap, &data)
               : vicious_gpu_host_uav_buffer_in_heap(POOL_FED_HEAP, size, lead, &heap));
    if (!buffer) return {};
    host_name(buffer, mapped ? std::format("the title's graphics heap {:#x}+{:#x}, in a GPU upload heap", start, len)
                             : std::format("the title's graphics heap {:#x}+{:#x}, fed in the card's memory", start,
                                           len));
    ShadowRef s(shadow_new(buffer, nullptr, gpu_of(buffer), start, len), true);
    s->watched.store(NOT_WATCHED, RELAXED);
    s->owned = true;
    s->fed = true;
    s->lines = std::make_unique<Lines>();
    s->lines->heap = Com<ID3D12Heap>(static_cast<ID3D12Heap*>(heap));
    s->lines->bytes = size;
    s->lines->lead = lead;
    s->lines->mapped = data;
    return s;
}

// The copy of a buffer object (bufobj): as shadow_owned_copy's, a buffer in
// the card's memory of the object's size on 64 KiB, made zeroed (with
// VICIOUS_SMALL_BUFFERS_PLACED a piece of a standing heap, not zeroed: the
// whole object is uploaded into it before anything reads it), that no CPU
// maps; counted apart from the copies of memory the GPU owns.
ShadowRef shadow_uploaded_copy(const ObjectRef& object) {
    uint64_t start = object.start(), len = object.len();
    uint64_t size = round64k(len);
    if (!vicious_gpu_host_present()) return {};
    // VICIOUS_COPY_SLABS=verify|1: a standing card piece, else committed.
    std::unique_ptr<Slab> slab = copyslab_take_card(size);
    ID3D12Resource* buffer = nullptr;
    std::optional<uint64_t> card_made;
    if (slab) {
        buffer = slab->resource();
        buffer->AddRef();
    } else {
        bool counting = copyslab_card_counting();
        auto at = std::chrono::steady_clock::now();
        // A piece of a standing heap where one fits (VICIOUS_SMALL_BUFFERS_PLACED):
        // the whole object goes up before the first submission that reads it.
        buffer = static_cast<ID3D12Resource*>(vicious_gpu_host_uav_piece(POOL_COPIES, size));
        if (!buffer) return {};
        if (counting) card_made = nanos_since(at);
    }
    host_name(buffer, std::format("buffer object {:#x}+{:#x}, uploaded", start, len));
    ShadowRef s(shadow_new(buffer, nullptr, gpu_of(buffer), start, len), true);
    s->watched.store(NOT_WATCHED, RELAXED);
    s->owned = true;
    s->uploaded = object;
    s->slab = std::move(slab);
    if (card_made) s->card_small = copyslab_card_made(CardKind::Uploaded, size, *card_made);
    shadow_uploaded_live_[0].fetch_add(1, RELAXED);
    shadow_uploaded_live_[1].fetch_add(size, RELAXED);
    return s;
}

// A mirrored copy of the title buffer [start, start + len): a buffer in the
// PC's memory of its size on 64 KiB (views ending in the buffer's last 256
// bytes fit; shaders write some buffers, so not upload memory), and, for a
// big one, a buffer in the card's memory that shaders see, the one in the
// PC's memory then the CPU's side (card_for).
ShadowRef shadow_mirrored(uint64_t start, uint64_t len) {
    uint64_t size = round64k(len);
    // VICIOUS_COPY_SLABS: under 1 MiB (never a copy on the card, card_for),
    // counted, and with the slabs live a standing piece if one is in stock:
    // no host call at all.
    if (size < CARD_LEAST) {
        if (auto slab = copyslab_take(size)) return slab_copy(start, len, size, std::move(slab));
    }
    if (!vicious_gpu_host_present()) return {};
    uint8_t* data = nullptr;
    auto* buffer = static_cast<ID3D12Resource*>(vicious_gpu_host_shared_buffer(POOL_COPIES, size, &data));
    if (!buffer) return {};
    host_name(buffer, std::format("title buffer {:#x}+{:#x}", start, len));
    uint8_t why = 0;
    ID3D12Resource* on_card = nullptr;
    {
        ViewHoldSub t(ViewHold::Card);
        on_card = card_for(size, why);
    }
    std::unique_ptr<Card> card;
    ID3D12Resource* seen = buffer;
    if (on_card) {
        host_name(on_card, std::format("title buffer {:#x}+{:#x} on the card", start, len));
        logf(Level::Debug, TARGET, "host copy: a buffer's is in the card's memory start={:#x} len={}", start, len);
        card = std::make_unique<Card>();
        card->staging = Com<ID3D12Resource>(buffer);
        card->size = size;
        // Hydrogen phase 8.7i: the pages shaders write (written_pages).
        const size_t pages = size_t((start + len + PAGE - 1) / PAGE - start / PAGE);
        card->written_words = (pages + 63) / 64;
        card->written_pages = std::make_unique<std::atomic<uint64_t>[]>(card->written_words);
        seen = on_card;
    }
    if (len >= (uint64_t(16) << 20))
        logf(Level::Debug, TARGET, "host copy: a large buffer's made start={:#x} len={}", start, len);
    else
        logf(Level::Trace, TARGET, "host copy: a buffer's made start={:#x} len={}", start, len);
    ShadowRef s(shadow_new(seen, data, gpu_of(seen), start, len), true);
    // A small one in the PC's memory alone: counted alive until its drop.
    if (!card && size < CARD_LEAST) {
        shadow_small_[0].fetch_add(1, RELAXED);
        copyslab_alive(size, true);  // VICIOUS_COPY_SLABS
    }
    s->card = std::move(card);
    s->place.refused(why, size);
    return s;
}

ShadowRef shadow_window_copy(uint64_t start, uint64_t len) {
    uint8_t why = 0;
    uint8_t* data = nullptr;
    ID3D12Resource* buffer = nullptr;
    bool is_mapped = false;
    {
        ViewHoldSub t(ViewHold::Create);
        buffer = window_mapped_for(len, why, data);
        is_mapped = buffer != nullptr;
        if (!buffer) {
            if (!vicious_gpu_host_present()) return {};
            buffer = static_cast<ID3D12Resource*>(vicious_gpu_host_shared_buffer(POOL_COPIES, len, &data));
        }
    }
    if (!buffer) return {};
    host_name(buffer, std::format("title memory {:#x}+{:#x}", start, len));
    logf(Level::Trace, TARGET, "host copy: of loose memory, made start={:#x} len={}", start, len);
    ShadowRef s(shadow_new(buffer, data, gpu_of(buffer), start, len), true);
    s->window = true;
    s->mapped = is_mapped;
    s->place.refused(why, len);
    return s;
}

// ---- shared state of the copies

void shadow_preparing(uint64_t number) { prepared_.store(number, RELAXED); }

void shadow_relay_fetched(uint64_t number) {
    uint64_t cur = relay_fetched_.load(std::memory_order_relaxed);
    while (cur < number && !relay_fetched_.compare_exchange_weak(cur, number, std::memory_order_acq_rel)) {
    }
}

void shadow_wide_behind() { wide_behind_ = true; }

void shadow_wide(std::vector<WideJob> jobs) {
    VICIOUS_GPU_ZONE("refreshes spread over threads");
    if (jobs.size() < 2) {
        for (auto& job : jobs) job();
        return;
    }
    static std::atomic<uint64_t> calls{0};
    uint64_t id = calls.fetch_add(1, RELAXED);
    bool behind = wide_behind_;
    auto started = std::chrono::steady_clock::now();
    Workers& w = workers();
    struct Left {
        std::mutex lock;
        std::condition_variable done;
        size_t n = 0;
    };
    auto left = std::make_shared<Left>();
    left->n = jobs.size();
    {
        std::lock_guard g(w.lock);
        WideBatch batch;
        batch.id = id;
        for (auto& job : jobs)
            batch.jobs.emplace_back([job = std::move(job), left] {
                job();
                std::lock_guard l(left->lock);
                if (--left->n == 0) left->done.notify_all();
            });
        w.batches.push_back(std::move(batch));
    }
    w.more.notify_all();
    for (;;) {
        std::optional<WideJob> job;
        {
            std::lock_guard g(w.lock);
            // Whatever is at the head of the line.
            auto head = std::find_if(w.batches.begin(), w.batches.end(),
                                     [](const WideBatch& b) { return !b.jobs.empty(); });
            bool foreign = head != w.batches.end() && head->id != id;
            job = next_job(w.batches);
            if (foreign && job) wide_pool_[6].fetch_add(1, RELAXED);
        }
        if (!job) break;
        VICIOUS_GPU_ZONE("refresh job");
        (*job)();
    }
    uint64_t ran = micros_since(started);
    {
        std::unique_lock l(left->lock);
        StallNote noted(Doing::WideWait, left->n);
        left->done.wait(l, [&] { return left->n == 0; });
    }
    size_t at = behind ? 3 : 0;
    uint64_t all = micros_since(started);
    wide_pool_[at].fetch_add(1, RELAXED);
    wide_pool_[at + 1].fetch_add(all, RELAXED);
    wide_pool_[at + 2].fetch_add(all > ran ? all - ran : 0, RELAXED);
}

void shadow_take_snapshots() {
    VICIOUS_GPU_ZONE("snapshots of ranges shaders may write");
    std::vector<std::tuple<size_t, size_t, size_t>> snaps;
    {
        std::lock_guard g(snaps_lock_);
        snaps.swap(snaps_);
    }
    if (snaps.empty()) return;
    shadow_race_[6].fetch_add(snaps.size(), RELAXED);
#ifdef VICIOUS_DIAGNOSTICS
    auto timed = std::chrono::steady_clock::now();
    snap_stats_[8].fetch_add(1, RELAXED);
#endif
    shadow_wide(copy_jobs(snaps));
#ifdef VICIOUS_DIAGNOSTICS
    snap_stats_[9].fetch_add(micros_since(timed), RELAXED);
#endif
}

std::vector<std::vector<Range>> shadow_find_all(std::span<const std::tuple<Shadow*, size_t, size_t>> work) {
    VICIOUS_GPU_ZONE("what shaders wrote: find changed pieces");
    std::vector<std::tuple<size_t, size_t, size_t, size_t, size_t>> scans;
    scans.reserve(work.size());
    for (auto [s, address, end] : work) {
        auto [from, to] = s->inside(address, end > address ? end - address : 0);
        if (s->mapped) shadow_mapped_read(1, to > from ? to - from : 0);
        // The snapshot's memory stays until the range is done with
        // (copy_back_done), which comes after this.
        std::lock_guard g(s->before_lock);
        if (s->before) {
            scans.emplace_back(size_t(s->data), size_t(s->before->bytes.get()), size_t(s->start), from, to);
        } else {
            if (from < to) {
                uint64_t id = s->id;
                shadow_race(4, [&] { return std::format("copy {}: compare of {:#x}..{:#x} found no snapshot", id, address, end); });
            }
            scans.emplace_back(0, 0, 0, 0, 0);
        }
    }
    return find_pieces(scans);
}

std::vector<std::pair<ShadowRef, std::vector<Range>>> shadow_card_dirty(uint64_t sent_as) {
    std::vector<std::pair<ShadowRef, std::vector<Range>>> out;
    std::lock_guard g(carded_lock_);
    uint64_t fetched = relay_fetched_.load(std::memory_order_acquire);
    std::erase_if(carded_, [&](Shadow* s) {
        // Being let go: out of the list (its destructor finds it gone).
        if (!shadow_try_retain(s)) return true;
        ShadowRef shadow(s, true);
        std::vector<Range> ranges;
        if (shadow->card) {
            Card& c = *shadow->card;
            std::lock_guard d(c.dirty_lock);
            ranges.swap(c.dirty);
            std::lock_guard sl(c.sent_lock);
            std::erase_if(c.sent, [&](const auto& t) { return std::get<2>(t) <= fetched; });
            for (auto [a, b] : ranges) c.sent.emplace_back(a, b, sent_as);
        }
        if (!ranges.empty()) out.emplace_back(std::move(shadow), shadow_joined(std::move(ranges)));
        return false;
    });
    return out;
}

void shadow_carded_push(Shadow* s) {
    std::lock_guard g(carded_lock_);
    s->in_carded = true;
    carded_.push_back(s);
}

size_t shadow_carded_alive() {
    std::lock_guard g(carded_lock_);
    size_t n = 0;
    for (Shadow* s : carded_)
        if (s->refs.load(std::memory_order_relaxed) > 0) n++;
    return n;
}

std::pair<uint64_t, uint64_t> shadow_pool_figures() {
    std::lock_guard g(pool_lock_);
    uint64_t bytes = 0;
    for (const SnapBuf& b : pool_) bytes += b.cap;
    return {pool_.size(), bytes};
}

uint64_t shadow_pool_trim() {
    std::vector<SnapBuf> taken;
    {
        std::lock_guard g(pool_lock_);
        taken.swap(pool_);
    }
    uint64_t bytes = 0;
    for (const SnapBuf& b : taken) bytes += b.cap;
    return bytes;
}

// ---- the frame line's figures

std::array<uint64_t, 10> shadow_card_stats() {
    std::array<uint64_t, 10> out{};
    for (size_t i = 0; i < 7; i++) out[i] = shadow_card_stats_[i].exchange(0, RELAXED);
    out[7] = shadow_carded_alive();
    out[8] = shadow_card_bytes_[0].load(RELAXED);
    out[9] = shadow_card_bytes_[1].load(RELAXED);
    return out;
}

std::array<uint64_t, 7> shadow_wide_stats() {
    std::array<uint64_t, 7> out{};
    for (size_t i = 0; i < 7; i++) out[i] = wide_pool_[i].exchange(0, RELAXED);
    return out;
}

std::array<uint64_t, 2> shadow_gaps_stats() {
#ifdef VICIOUS_DIAGNOSTICS
    return {gaps_[0].exchange(0, RELAXED), gaps_[1].exchange(0, RELAXED)};
#else
    return {0, 0};
#endif
}

std::array<uint64_t, 13> shadow_snap_stats() {
    std::array<uint64_t, 13> out{};
#ifdef VICIOUS_DIAGNOSTICS
    for (size_t i = 0; i < 13; i++) out[i] = snap_stats_[i].exchange(0, RELAXED);
#endif
    return out;
}

std::array<uint64_t, 3> shadow_merged_stats() {
    return {merged_[0].exchange(0, RELAXED), merged_[1].exchange(0, RELAXED), merged_[2].exchange(0, RELAXED)};
}

std::array<uint64_t, 3> shadow_owned_copies() {
    return {shadow_owned_live_[0].load(RELAXED), shadow_owned_live_[1].load(RELAXED),
            shadow_owned_live_[2].load(RELAXED)};
}

std::array<uint64_t, 2> shadow_taken_copies() {
    return {shadow_taken_live_[0].load(RELAXED), shadow_taken_live_[1].load(RELAXED)};
}

std::array<uint64_t, 2> shadow_uploaded_copies() {
    return {shadow_uploaded_live_[0].load(RELAXED), shadow_uploaded_live_[1].load(RELAXED)};
}

// For the frame-rate line: where the CPU's search for shader writes goes
// (per frame). A copy of a title buffer can go to the card's memory, where
// the card does the search (CARD_LEAST); a window outside buffers cannot as
// the code stands.
void shadow_back_line(double frames) {
#ifdef VICIOUS_DIAGNOSTICS
    {
        double s[4];
        for (size_t i = 0; i < 4; i++) s[i] = double(stored_[i].exchange(0, RELAXED)) / frames;
        if (s[0] > 0.0)
            logf(Level::Debug, TARGET,
                 "what the card changed, stored into title memory per frame: {:.1f} stores of {:.1f} runs, {:.1f} KB "
                 "stored of {:.1f} KB from each store's first run to its last",
                 s[0], s[1], s[3] / 1024.0, s[2] / 1024.0);
    }
#endif
    double c[7];
    bool any = false;
    for (size_t i = 0; i < 7; i++) {
        c[i] = double(back_class_[i].exchange(0, RELAXED)) / frames;
        any |= c[i] != 0.0;
    }
    if (!any) return;
    auto mb = [](double v) { return v / double(1 << 20); };
    logf(Level::Debug, TARGET,
         "shader writes looked for on the CPU per frame: {:.1f} MB compared in {:.0f} ranges of windows outside "
         "buffers ({:.1f} MB snapshotted), {:.1f} MB in {:.0f} ranges of title buffers' copies ({:.1f} MB "
         "snapshotted), of them {:.1f} MB in copies of 1 MiB or more (the card would look there)",
         mb(c[2]), c[5], mb(c[0]), mb(c[3]), c[6], mb(c[1]), mb(c[4]));
}

// ---- what one copy does

std::pair<uint64_t, D3D12_RESOURCE_FLAGS> Shadow::host_shape() {
    std::call_once(host_shape_once, [&] {
        D3D12_RESOURCE_DESC d = buffer->GetDesc();
        host_width = d.Width;
        host_flags = d.Flags;
    });
    return {host_width, host_flags};
}

void Shadow::used_again() {
    if (!window) return;
    uint64_t now = vicious_gpu_moment();
    if (used.load(RELAXED) != now) used.store(now, RELAXED);
}

// A host typed buffer view begins a whole number of elements into its buffer
// (FirstElement); the console's begins at any address on 4 bytes. The title's
// views of 12-byte elements (R32G32B32: the entity boxes the shadow tile
// classify pass reads, which the title puts on a transient page on 16 bytes
// each frame) are so on an element of the copy's buffer one time in three,
// and the other two the view read nothing. A buffer placed in the same host
// heap 64 KiB further moves the grid by 65,536 mod 12 = 4 bytes, so a buffer
// from the heap's 0th, 1st or 2nd line has such a view on an element.
//
// The fed heap's copy is placed over a heap of the layer's for this
// (shadow_fed_copy): the buffers from its later lines take no memory and
// show the copy's bytes, which reach the card through the copy's own buffer
// alone (the feed's copies, in submissions of their own ahead of the lists';
// shaders' writes). No aliasing barrier is recorded between a list's write
// through the copy's buffer and its read of the same bytes through one of
// these, which D3D12 asks for of overlapping placed resources within one
// submission: the host is taken to read a buffer's bytes where they lie.
//
// The heap has two lines ahead of the copy's buffer (fed_lead), so a view in
// the copy's first lines has a line below it to start from too
// (fed_grid_line). Without them (VICIOUS_FED_LEAD_LINES=0) a view in the
// heap's first line (or its first two, where its bytes lie 8 past an element)
// has no line below it to start from, and is left null: a 12-byte view 44,080
// bytes in read nothing. Every other copy is a buffer of its own with no heap
// to place in: its views off its elements are left null.
std::optional<std::tuple<ID3D12Resource*, uint64_t, uint64_t>> Shadow::on_element(uint64_t address,
                                                                                   uint64_t element) {
    if (!lines || element == 0 || address < start) return std::nullopt;
    uint64_t offset = address - start;
    const auto line = fed_grid_line(offset, element, lines->bytes, lines->lead);
    if (!line) return std::nullopt;
    const auto [from, at] = *line;
    const uint64_t bytes = lines->lead + lines->bytes - from;
    std::lock_guard g(lines->made_lock);
    for (auto& [begins, buf] : lines->made)
        if (begins == from) return std::make_tuple(buf.get(), at, bytes);
    // In place: the section's heap takes buffers made as it asks (nativeplace).
    auto* made = in_place ? nativeplace_place(this, from, bytes)
                          : static_cast<ID3D12Resource*>(vicious_gpu_host_uav_buffer_from(lines->heap.get(), from,
                                                                                                  bytes));
    if (!made) return std::nullopt;
    host_name(made, std::format("the title's graphics heap fed in the card's memory from {:#x}, for typed views on an "
                                "element",
                                from));
    logf(Level::Debug, TARGET,
         "fed graphics heap: a buffer of {} MB placed at {:#x} of its host heap of {} MB for typed buffer views of "
         "{}-byte elements on its element grid",
         bytes >> 20, from, (lines->lead + lines->bytes) >> 20, element);
    lines->made.emplace_back(from, Com<ID3D12Resource>(made));
    return std::make_tuple(made, at, bytes);
}

std::optional<uint64_t> Shadow::slab_fill() const {
    if (slab && slab->needs_fill()) return slab->bytes();
    return std::nullopt;
}

Range Shadow::inside(size_t address, size_t n) const {
    size_t s = size_t(start), e = size_t(start + len);
    size_t from = std::clamp(address, s, e);
    size_t to = std::clamp(address + n, from, e);
    return {from - s, to - s};
}

// At submission: a card copy of a flight writes [address, address + len) of
// this copy from another copy's bytes (the host's refreshes done on the card,
// its Closed ranges). As Shadow::writing for refreshes (they leave the range
// alone until the flight lands) and for the flights' counts, but with no
// snapshot: nothing of such a range is put back into title memory, and the
// title's bytes are not put in beside it either (merge_under_writes: the card
// copy would write over them).
//
// Five runs: these ranges were declared with writing, and in windows mapped
// in the card's memory its snapshot read them over the bus, write-combined:
// under 1 MB a frame took the snapshots from 2.3 ms (a run that had no such
// ranges) to 26-120 ms, 62% of the submitting thread.
void Shadow::closing(size_t address, size_t n) {
    if (owned) return;
    Range range{address, address + n};
    std::lock_guard p(pending_lock);
    {
        std::lock_guard f(flights_lock);
        flights.declare(range, prepared_.load(RELAXED));
    }
    if (pending.contains(range)) return;
    pending.push(range);
    pending.closed.insert(range);
}

// At submission, after the range's refresh: a submitted list's shaders write
// this range. Its bytes are kept to tell later what the GPU wrote: one
// snapshot per copy and submission, each byte taken once, when the first
// range holding it is declared (the world declares overlapping views of its
// 174 MB heap dozens of times, from different offsets: a snapshot grown to
// cover each was copied whole every time), in reused memory (fresh snapshots
// cost ~2.3 million page faults per world frame).
void Shadow::writing(size_t address, size_t n) {
    if (owned) return;
    if (mapped) shadow_mapped_[3].fetch_add(1, RELAXED);
    if (card && !mapped) card_note_written(address, n);
    Range range{address, address + n};
    auto p = locked(pending_lock, 2);
#ifdef VICIOUS_DIAGNOSTICS
    snap_stats_[0].fetch_add(1, RELAXED);
    snap_stats_[1].fetch_add(pending.size(), RELAXED);
#endif
    // Counted for this submission (once), whether or not an earlier one still
    // holds the range (the copy-back runs on its own thread).
    {
        auto f = locked(flights_lock, 3);
#ifdef VICIOUS_DIAGNOSTICS
        snap_stats_[11].fetch_add(flights.map.size(), RELAXED);
#endif
        flights.declare(range, prepared_.load(RELAXED));
    }
    // Dispatches declare the same ranges thousands of times. A range declared
    // closed only (closing) has no snapshot yet: it gets one now, as a range
    // shaders write.
    if (pending.contains(range)) {
        if (!pending.only_closed(range) || card) return;
        pending.closed.erase(range);
    }
    // In the card's memory: no snapshot. What shaders wrote is found on the
    // card (the host's card_before reads the declared ranges from the lists).
    if (card) {
        pending.push(range);
        return;
    }
    // The parts no declared range holds yet: their bytes are taken now, just
    // after the range's refresh (a part declared earlier has not been
    // refreshed since, and keeps the bytes taken then).
    thread_local std::vector<Range> parts, rest;
    parts.clear();
    parts.push_back(inside(address, n));
    for (const Range& r : pending) {
        auto [a, e] = r;
        // (Most declared ranges lie elsewhere in the copy. A closed range has
        // no bytes in the snapshot.)
        if (e <= address || a >= address + n || r == range || pending.only_closed(r)) continue;
        auto [ia, ie] = inside(a, e - a);
        rest.clear();
        for (auto [from, to] : parts) {
            if (ie <= from || ia >= to) {
                rest.emplace_back(from, to);
                continue;
            }
            if (from < ia) rest.emplace_back(from, ia);
            if (ie < to) rest.emplace_back(ie, to);
        }
        parts.swap(rest);
    }
    pending.push(range);
    size_t taken_bytes = 0;
    for (auto [from, to] : parts) taken_bytes += to > from ? to - from : 0;
    back_class_[window ? 0 : 1].fetch_add(taken_bytes, RELAXED);
    if (mapped) shadow_mapped_read(0, taken_bytes);
    size_t total = size_t(len);
    auto b = locked(before_lock, 4);
#ifdef VICIOUS_DIAGNOSTICS
    auto made = std::chrono::steady_clock::now();
#endif
    if (!before) {
#ifdef VICIOUS_DIAGNOSTICS
        snap_stats_[6].fetch_add(1, RELAXED);
#endif
        before = pooled(total);
    }
#ifdef VICIOUS_DIAGNOSTICS
    snap_stats_[7].fetch_add(micros_since(made), RELAXED);
    snap_stats_[10].fetch_add(taken_bytes, RELAXED);
#endif
    size_t at = size_t(before->bytes.get());
    // Noted, and taken with the submission's other snapshots when its
    // refreshes are done (shadow_take_snapshots): the range is declared from
    // here on, so nothing changes its bytes before then. The snapshot's
    // memory stays where it is until the range is done with (copy_back_done).
    std::lock_guard s(snaps_lock_);
    size_t base = size_t(data);
    for (auto [from, to] : parts)
        if (from < to) snaps_.emplace_back(base + from, at + from, to - from);
    scratch_done(parts);
    scratch_done(rest);
}

// After the submission ran: copies the bytes its shaders wrote back into
// title memory (unmapped pages left alone), and only those: the title's
// threads write the same buffers while the GPU runs (its command memory
// shares the big GPU heap with what shaders write), and putting back the
// copy's older bytes there broke the title's own records (a fence list read
// as -1). So not the title's bytes either, as they were read a moment
// before: only the runs of bytes the GPU changed are stored (merge_piece,
// store_runs). Returns the bytes written. The range must lie in ranges
// declared with writing and not yet done: the host passes the union of a
// submission's ranges, each byte once, then calls copy_back_done. found is
// the pieces of the range that differ from the snapshot, found beforehand
// (shadow_find_all).
size_t Shadow::copy_back_with(size_t address, size_t n, std::vector<Range> found) {
    VICIOUS_GPU_ZONE("what shaders wrote: copy back");
    // (Memory the GPU owns has no declared ranges to put back.)
    if (owned) return 0;
    std::lock_guard snapshot(before_lock);
    size_t written = 0;
    auto [from, to] = inside(address, n);
    size_t s = size_t(start);
    compared(from, to);
    if (before && from < to) {
        // writing set the snapshot's bytes of every declared range, at the
        // copy's offsets.
        const uint8_t* old_base = before->bytes.get();
#ifdef VICIOUS_DIAGNOSTICS
        copystat_add(CopyStat::BackDiffer, found.size());
        auto syncing = std::chrono::steady_clock::now();
#endif
        // The pieces' guards opened together.
        opening(found);
        // Sized to each stretch read (back_piece): a zeroed 64 KiB per range,
        // most of whose ranges differ nowhere, was most of the work for small
        // ranges.
        thread_local std::vector<uint8_t> title;
        thread_local std::vector<Range> runs;
        for (auto [at, m] : found) {
            // Inside the mapping; only the submitting thread writes it.
            uint8_t* host = data + at;
            const uint8_t* old = old_base + at;
            auto read = [&](size_t first, uint8_t* into, size_t k) {
                return read_into(reinterpret_cast<const uint8_t*>(s + at + first), into, k, HERE);
            };
            auto first = back_piece(host, old, m, title, runs, read);
            if (!first) continue;
            // Only the runs the GPU changed (merge_piece).
            written += store_runs(s + at + *first, title.data(), runs);
        }
        scratch_done(title);
        scratch_done(runs);
        // Our write shows as a title write at the copy's next refresh, which
        // copies those pages once more (some dozens of MB a frame). Asking
        // about the whole range here, to note them current, cost more: 19-31
        // askings a frame over 110-174 MB of view memory, each a walk of its
        // guards.
#ifdef VICIOUS_DIAGNOSTICS
        copystat_add(CopyStat::BackSyncUs, micros_since(syncing));
#endif
    }
    return written;
}

// Offsets [from, to) of the copy are compared with the snapshot: for the
// frame line's counts.
void Shadow::compared(size_t from, size_t to) {
#ifdef VICIOUS_DIAGNOSTICS
    copystat_add(CopyStat::BackCompared, to - from);
#endif
    size_t bytes = window ? 2 : 3, ranges = window ? 5 : 6;
    back_class_[bytes].fetch_add(to - from, RELAXED);
    back_class_[ranges].fetch_add(1, RELAXED);
    if (!window && len >= (uint64_t(1) << 20)) back_class_[4].fetch_add(to - from, RELAXED);
}

void Shadow::relay_compared(size_t address, size_t n) {
    auto [from, to] = inside(address, n);
    compared(from, to);
}

// The relay, for a copy in the PC's memory: offsets [at, at + n) are a 64 KiB
// piece of a declared range that differed from the snapshot when it was
// looked through. What the card wrote there since the snapshot was last
// brought up goes into title memory, those bytes only (merge_piece), and the
// stretch from the first to the last of them into the snapshot, so that the
// next flight's merge finds only what the card writes from now on. The copy
// is read once and never written: a later flight's shaders may be writing it
// at this moment. Under the snapshot's lock, which merge_under_writes holds
// while it reads title memory and puts the title's bytes into the copy and
// the snapshot: the two never see each other half done. now and title are
// scratch memory. Returns the bytes written to title memory.
size_t Shadow::relay_merge(size_t at, size_t n, std::vector<uint8_t>& now, std::vector<uint8_t>& title) {
    size_t s = size_t(start);
    if (card || owned || n == 0 || at + n > size_t(len)) return 0;
    std::lock_guard snapshot(before_lock);
    if (!before) {
        uint64_t i = id;
        shadow_race(4, [&] { return std::format("copy {}: merge of {:#x}+{:#x} found no snapshot", i, s + at, n); });
        return 0;
    }
    if (mapped) shadow_mapped_read(3, n);
    // Inside the copy's mapping (checked above); the card may write the
    // mapping meanwhile, and each byte read is one it held at some moment.
    now.resize(n);
    std::memcpy(now.data(), data + at, n);
    // The snapshot holds the copy's length (writing), and these offsets are
    // in a range declared and not done with, whose bytes it holds; nothing
    // else touches them without the lock held here.
    uint8_t* held_bytes = before->bytes.get() + at;
    auto first = shadow_first_difference(now.data(), held_bytes, n);
    if (!first) return 0;
    size_t last = shadow_last_difference(now.data(), held_bytes, n).value_or(*first);
    size_t at2 = at + *first, m = last + 1 - *first;
    const uint8_t* now2 = now.data() + *first;
    uint8_t* held2 = held_bytes + *first;
    title.assign(m, 0);
    // Title memory not there: looked at again when the next flight that
    // declared the range lands (the snapshot stays as it is).
    if (!read_into(reinterpret_cast<const uint8_t*>(s + at2), title.data(), m, HERE)) {
        uint64_t i = id;
        shadow_race(5, [&] {
            return std::format("copy {}: merge of {:#x}+{:#x} left, title memory not there", i, s + at2, m);
        });
        return 0;
    }
    thread_local std::vector<Range> runs;
    runs.clear();
    merge_piece(now2, held2, title.data(), m, 0, runs);
    std::memcpy(held2, now2, m);
    size_t stored = store_runs(s + at2, title.data(), runs);
    scratch_done(runs);
    return stored;
}

// After copy_back_with of a submission's ranges: every submitted step that
// declared one of ranges ((address, end), as declared) is done with it (one
// submission runs at a time), and the snapshot with the last range.
//
// Several submissions may hold a range: ranges are those of one of them
// (each once), and a range is done with when the last submission that
// declared it is (Flights).
void Shadow::copy_back_done(std::span<const Range> ranges) {
    std::lock_guard p(pending_lock);
    std::vector<Range> free_list;
    {
        std::lock_guard f(flights_lock);
        free_list = flights.done(ranges);
    }
    std::unordered_set<Range, RangeHash> free(free_list.begin(), free_list.end());
    pending.retain([&](const Range& r) { return !free.contains(r); });
    if (!pending.empty() || card) return;
    std::optional<SnapBuf> bytes;
    {
        std::lock_guard b(before_lock);
        bytes.swap(before);
    }
    if (!bytes) return;
    // Parts noted for the snapshot and not yet taken: none, if nothing
    // declared is released early (the lock order is pending, before, the
    // snapshots' list, as in writing).
    {
        size_t lo = size_t(bytes->bytes.get()), hi = lo + bytes->cap;
        size_t noted = 0;
        {
            std::lock_guard s(snaps_lock_);
            for (auto& [src, to, n] : snaps_)
                if (to >= lo && to < hi) noted++;
        }
        if (noted > 0) {
            uint64_t i = id, st = start;
            size_t k = ranges.size();
            shadow_race(2, [&] {
                return std::format("copy {} at {:#x}: snapshot given back with {} parts noted, {} ranges released now", i,
                                   st, noted, k);
            });
        }
    }
    give_back(std::move(*bytes));
}

bool Shadow::holds(Range range) {
    std::lock_guard p(pending_lock);
    return pending.contains(range);
}

bool Shadow::writes_pending() {
    std::lock_guard p(pending_lock);
    return !pending.empty();
}

// Whether update of [address, address + len) would leave title bytes behind,
// and why: a range shaders may be writing holds a page the title wrote since
// the copy last took it. The answer comes from the write-watch journal alone,
// as the submission's one asking left it (watch_asked); where the journal
// cannot say it is yes. A page the copy never took whole counts as written if
// the title ever wrote it. Why: 0 the memory is not write-watched, 1 the
// submission's asking did not cover the range (view memory that is guarded
// and not write-watched), 2 the journal has a page there that the title wrote
// since the copy took it (whole 64 KiB pages: the title may have written
// other bytes of the page than the declared ones).
std::optional<size_t> Shadow::stale_why(size_t address, size_t n) {
    size_t s = size_t(start), e = size_t(start + len);
    size_t from = std::max(address, s), to = std::min(address + n, e);
    if (from >= to) return std::nullopt;
    std::vector<Range> busy_ranges;
    {
        std::lock_guard p(pending_lock);
        for (auto [a, b] : pending)
            if (a < to && b > from) busy_ranges.emplace_back(std::max(a, from), std::min(b, to));
    }
    if (busy_ranges.empty()) return std::nullopt;
    if (watched.load(RELAXED) == NOT_WATCHED) return 0;
    size_t base = s / PAGE;
    std::lock_guard c(copied_lock);
    thread_local std::vector<std::pair<size_t, uint64_t>> written;
    for (auto [a, b] : busy_ranges) {
        written.clear();
        if (!watch_asked(a, b, written)) return 1;
        for (auto [page, write] : written) {
            if (page < base) continue;
            size_t i = page - base;
            if (i >= copied.size() || copied[i] == 0 || write > copied[i]) return 2;
        }
    }
    return std::nullopt;
}

// Where stale_why says yes: puts the bytes the title changed into the copy,
// in the ranges shaders may be writing, and only those bytes, so that what
// the shaders write beside them stays (the host's late refresh). For each
// page of such a range that the title wrote since the copy last took it,
// title memory as it is now is compared with what the copy held when the
// range was given to the shaders: the copy's CPU side for a copy in the
// card's memory (the changed runs go up before the next submission, each a
// copy of its own bytes, runs_left of them at most), the snapshot for the
// others (the changed bytes go into the copy and into the snapshot, so the
// compare after the card ran takes them for the title's and not the
// shaders').
//
// Whether the caller must still settle the flights: the journal cannot say
// what was written, a snapshot is missing, or runs_left ran out. Pages done
// before that stay done.
bool Shadow::merge_under_writes(size_t address, size_t n, size_t& runs_left) {
    size_t s = size_t(start), e = size_t(start + len);
    size_t from = std::max(address, s), to = std::min(address + n, e);
    // Memory the GPU owns: the title's bytes are never put in.
    if (from >= to || owned) return false;
    // Not the closed ranges (closing): a card copy of a flight writes them
    // over whatever is put in now, and the step that reads them is itself
    // done on the card behind it.
    std::vector<Range> busy_ranges;
    {
        std::lock_guard p(pending_lock);
        for (const Range& r : pending)
            if (r.first < to && r.second > from && !pending.only_closed(r))
                busy_ranges.emplace_back(std::max(r.first, from), std::min(r.second, to));
    }
    if (busy_ranges.empty()) return false;
    if (watched.load(RELAXED) == NOT_WATCHED) {
        shadow_merge_settles_[0].fetch_add(1, RELAXED);
        return true;
    }
    size_t base = s / PAGE;
    std::vector<uint8_t> title_page(PAGE);
    std::vector<std::pair<size_t, uint64_t>> written;
    std::vector<Range> runs;
    for (auto [a, b] : busy_ranges) {
        // As the refresh itself asks (update_free): the journal if the
        // submission's asking covered the range, else the kernel, else the
        // guards. The journal alone said nothing for copies of view memory,
        // which is guarded and not write-watched, and those were all of one
        // run's cases: the flights were settled 4-5 times a frame for "0
        // pages looked at".
        written.clear();
        auto now = watch_writes(a, b, written);
        if (!now) {
            shadow_merge_settles_[1].fetch_add(1, RELAXED);
            return true;
        }
        std::vector<size_t> stale;
        {
            std::lock_guard c(copied_lock);
            for (auto [page, write] : written) {
                if (page < base) continue;
                size_t i = page - base;
                if (i >= copied.size() || copied[i] == 0 || write > copied[i]) stale.push_back(page);
            }
        }
        for (size_t page : stale) {
            size_t lo = std::max(page * PAGE, a), hi = std::min((page + 1) * PAGE, b);
            if (lo >= hi) continue;
            size_t m = hi - lo;
            uint8_t* title = title_page.data();
            // The lock of the copy's reference (the snapshot, or the CPU's
            // side of a copy in the card's memory), from before title memory
            // is read until the title's bytes are in: with the copy-back on
            // its own thread that thread puts what the card wrote into title
            // memory and into the reference under the same lock, and a page
            // read before such a merge and compared after it would take the
            // card's bytes for the title's.
            {
                std::lock_guard bl(before_lock);
                // A page that is not there is left as it is, and looked at
                // again next time.
                if (!read_into(reinterpret_cast<const uint8_t*>(lo), title, m, HERE)) continue;
                merged_[0].fetch_add(1, RELAXED);
                size_t at = lo - s;
                if (card) {
                    // Inside the mapping of the copy's CPU side, which only the
                    // submitting thread writes.
                    uint8_t* held_bytes = data + at;
                    shadow_changed_runs(title, held_bytes, m, runs);
                    if (runs.size() > runs_left) {
                        shadow_merge_settles_[3].fetch_add(1, RELAXED);
                        return true;
                    }
                    runs_left -= runs.size();
                    for (auto [r, k] : runs) {
                        std::memcpy(held_bytes + r, title + r, k);
                        card_changed(at + r, at + r + k);
                        merged_[1].fetch_add(1, RELAXED);
                        merged_[2].fetch_add(k, RELAXED);
                    }
                } else {
                    if (!before) {
                        shadow_merge_settles_[2].fetch_add(1, RELAXED);
                        return true;
                    }
                    // The snapshot holds the copy's bytes at the copy's offsets
                    // (writing), and these are in a declared range.
                    uint8_t* held_bytes = before->bytes.get() + at;
                    shadow_changed_runs(title, held_bytes, m, runs);
                    for (auto [r, k] : runs) {
                        // Inside the copy's mapping. The card may be writing the
                        // copy beside these bytes; they are written here and
                        // nothing around them.
                        std::memcpy(data + at + r, title + r, k);
                        std::memcpy(held_bytes + r, title + r, k);
                        merged_[1].fetch_add(1, RELAXED);
                        merged_[2].fetch_add(k, RELAXED);
                    }
                }
            }
            // Taken, if the range holds all of the page that is in the copy;
            // else the rest of it is the refresh's, which notes only whole
            // pages, and the page is looked at again.
            if (std::max(page * PAGE, s) >= a && std::min((page + 1) * PAGE, e) <= b) {
                std::lock_guard c(copied_lock);
                size_t i = page - base;
                if (i < copied.size()) copied[i] = *now;
            }
        }
    }
    return false;
}

size_t Shadow::update(size_t address, size_t n) {
    size_t bytes = update_body(address, n);
    // VICIOUS_COPY_SLABS=verify: a sampled slab copy's first update compared
    // with title memory.
    if (bytes > 0 && slab && copyslab_wants_compare(*slab)) slab_compare(address, n);
    return bytes;
}

// VICIOUS_COPY_SLABS=verify: the copy's bytes of [address, address + len)
// against two reads of title memory (a range shaders may be writing, or title
// bytes changing between the reads, is not judged).
void Shadow::slab_compare(size_t address, size_t n) {
    size_t s = size_t(start), e = size_t(start + len);
    size_t from = std::max(address, s), to = std::min(address + n, e);
    if (from >= to || !data) return;
    bool any_busy = false;
    {
        std::lock_guard p(pending_lock);
        for (auto [a, b] : pending)
            if (a < to && b > from) any_busy = true;
    }
    size_t m = to - from;
    std::vector<uint8_t> first(m), again(m), mine(m);
    bool ok1 = read_title(reinterpret_cast<const uint8_t*>(from), first.data(), m);
    // Inside the copy's mapping; the card may write it meanwhile (then busy
    // above, or a byte it held at some moment).
    std::memcpy(mine.data(), data + (from - s), m);
    bool ok2 = read_title(reinterpret_cast<const uint8_t*>(from), again.data(), m);
    copyslab_compared(mine, ok1 ? first.data() : nullptr, ok2 ? again.data() : nullptr, any_busy);
}

size_t Shadow::update_body(size_t address, size_t n) {
    VICIOUS_GPU_ZONE_FINE("mirror: bring a range up to date");
    // Memory the GPU owns: the copy holds its bytes.
    if (owned) return 0;
    size_t s = size_t(start), e = size_t(start + len);
    size_t from = std::max(address, s), to = std::min(address + n, e);
    if (from >= to) return 0;
    thread_local std::vector<Range> busy_ranges;
    busy_ranges.clear();
    {
        std::lock_guard p(pending_lock);
        for (auto [a, b] : pending)
            if (a < to && b > from) busy_ranges.emplace_back(a, b);
    }
#ifdef VICIOUS_DIAGNOSTICS
    // The bytes left alone under shader writes (askwhy).
    if (!busy_ranges.empty() && askwhy_on()) {
        size_t left_bytes = 0;
        for (auto [a, b] : shadow_outside(from, to, busy_ranges)) left_bytes += b - a;
        askwhy_busy(to - from - left_bytes);
    }
    // The write-combined heap's bytes asked about, by class (wcheap).
    if (regions_meets_wc_heap(from, to - from)) wcheap_refresh(held, shadow_outside(from, to, busy_ranges));
#endif
    // Final ranges there (finals): taken once per generation, never asked
    // about; the rest as below.
    if (finals_touches(from, to)) {
        auto gaps = shadow_outside(from, to, busy_ranges);
        if (auto bytes = update_final(gaps)) {
            scratch_done(busy_ranges);
            return *bytes;
        }
    }
    if (!busy_ranges.empty()) {
        // Around ranges shaders are writing: the gaps, each as below (in the
        // world most submissions have such ranges; copying the gaps whole
        // cost ~1 s per frame).
        std::sort(busy_ranges.begin(), busy_ranges.end());
        thread_local std::vector<Range> gaps;
        gaps.clear();
        size_t at = from;
        for (auto [a, b] : busy_ranges) {
            if (a > at) gaps.emplace_back(at, a);
            at = std::max(at, b);
        }
        if (at < to) gaps.emplace_back(at, to);
#ifdef VICIOUS_DIAGNOSTICS
        gaps_[0].fetch_add(1, RELAXED);
        gaps_[1].fetch_add(gaps.size(), RELAXED);
#endif
        scratch_done(busy_ranges);
        // (update_free does not use gaps.)
        size_t bytes = 0;
        for (auto [a, b] : gaps) bytes += update_free(a, b);
        scratch_done(gaps);
        return bytes;
    }
    scratch_done(busy_ranges);
    return update_free(from, to);
}

// update of gaps (in order, apart; where no shader writes) when final ranges
// lie there (finals' refresh): their parts the copy does not hold at their
// generation are copied, the others left alone with nothing asked, and the
// rest of each gap is brought up to date as update_free does
// (update_pieces). None (nothing done) if no final range meets a gap.
std::optional<size_t> Shadow::update_final(std::span<const Range> gaps) {
    bool any = false;
    size_t bytes = 0;
    // The parts outside final ranges, each with its gap.
    std::vector<std::tuple<size_t, size_t, Range>> pieces_out;
    for (auto [from, to] : gaps) {
        auto once = [&](size_t a, size_t b) -> size_t {
#ifdef VICIOUS_DIAGNOSTICS
            regions_why(a, b, RegionWhy::Final);
#endif
            return copy(a, b);
        };
        std::vector<Range> plain;
        size_t copied_bytes = 0;
        if (finals_refresh(held, from, to, FinalsPath::Refresh, once, plain, copied_bytes)) {
            any = true;
            bytes += copied_bytes;
            for (auto [a, b] : plain) pieces_out.emplace_back(a, b, Range{from, to});
        } else {
            pieces_out.emplace_back(from, to, Range{from, to});
        }
    }
    if (!any) return std::nullopt;
#ifdef VICIOUS_DIAGNOSTICS
    if (askwhy_on()) {
        size_t all = 0, plain = 0;
        for (auto [a, b] : gaps) all += b - a;
        for (auto& [a, b, g] : pieces_out) plain += b - a;
        askwhy_finals(all - plain);
    }
#endif
    return bytes + update_pieces(pieces_out);
}

// Brings pieces (in order, apart; each with the gap of update it lies in) up
// to date as update_free does, where the rest of their gaps is final ranges
// just brought up to date. The pieces of a gap whose pages meet are one
// asking of the write watch or the guards; a final range that covers a whole
// page between two pieces splits them, and its pages are not asked about. A
// page is noted copied if its gap holds all of it that is in the copy: the
// bytes of it outside the pieces are final and in the copy.
size_t Shadow::update_pieces(std::span<const std::tuple<size_t, size_t, Range>> list) {
    size_t bytes = 0;
    size_t i = 0;
    std::vector<Range> group;
    thread_local std::vector<std::pair<size_t, uint64_t>> written;
    while (i < list.size()) {
        Range span = std::get<2>(list[i]);
        size_t k = i + 1;
        while (k < list.size() && std::get<2>(list[k]) == span &&
               std::get<0>(list[k]) / PAGE <= (std::get<1>(list[k - 1]) - 1) / PAGE + 1)
            k++;
        group.clear();
        for (size_t j = i; j < k; j++) group.emplace_back(std::get<0>(list[j]), std::get<1>(list[j]));
        i = k;
        size_t first = group.front().first, last = group.back().second;
        if (watched.load(RELAXED) != NOT_WATCHED) {
#ifdef VICIOUS_DIAGNOSTICS
            auto asking = std::chrono::steady_clock::now();
#endif
            written.clear();
            if (auto now = watch_writes(first, last, written)) {
                watched.store(1, RELAXED);
#ifdef VICIOUS_DIAGNOSTICS
                watch_observe(first, last);
                uint64_t us = micros_since(asking);
                regions_asked(first, us);
                askwhy_asked(first, last, us);
#endif
                size_t got = copy_stale_pieces(group, span, *now, written);
#ifdef VICIOUS_DIAGNOSTICS
                size_t asked_bytes = 0;
                for (auto [a, b] : group) asked_bytes += b - a;
                copystat_add(CopyStat::Checked, asked_bytes);
                copystat_add(CopyStat::Unchanged, asked_bytes > got ? asked_bytes - got : 0);
#endif
                bytes += got;
                continue;
            }
            watched.store(NOT_WATCHED, RELAXED);
        }
        // Not watched (or nothing asked): copied whole.
        for (auto [a, b] : group) bytes += update_free(a, b);
    }
    scratch_done(written);
    return bytes;
}

// copy_stale of the pieces of one asking (in order, apart, in the gap span):
// which pages are stale is decided for all of them before any page is noted,
// so a page two pieces share is copied in both; a page is noted copied at now
// if span holds all of it that is in the copy.
size_t Shadow::copy_stale_pieces(std::span<const Range> list, Range span, uint64_t now,
                                 const std::vector<std::pair<size_t, uint64_t>>& written) {
    size_t base = size_t(start) / PAGE;
    size_t s = size_t(start), e = size_t(start + len);
    size_t first = list.front().first / PAGE;
    size_t last = (list.back().second - 1) / PAGE;
    // Per page of the pieces: stale (and whether never copied), or not.
    std::vector<int8_t> stale;  // -1 not stale, 1 never copied, 0 written since
    stale.reserve(last + 1 - first);
    {
        std::lock_guard c(copied_lock);
        size_t w = 0;
        while (w < written.size() && written[w].first < first) w++;
        for (size_t page = first; page <= last; page++) {
            uint64_t write = 0;
            if (w < written.size() && written[w].first == page) write = written[w++].second;
            uint64_t& at = copied[page - base];
            if (at == 0 || write > at) {
                stale.push_back(at == 0 ? 1 : 0);
                if (std::max(page * PAGE, s) >= span.first && std::min((page + 1) * PAGE, e) <= span.second) at = now;
            } else {
                stale.push_back(-1);
            }
        }
    }
    size_t bytes = 0;
    for (auto [a, b] : list) {
        std::optional<size_t> run;
        size_t lo = a / PAGE, hi = (b - 1) / PAGE;
        for (size_t page = lo; page <= hi + 1; page++) {
            bool is_stale = page <= hi && stale[page - first] >= 0;
#ifdef VICIOUS_DIAGNOSTICS
            if (page <= hi && stale[page - first] >= 0) {
                size_t x = std::max(page * PAGE, a), y = std::min((page + 1) * PAGE, b);
                regions_why(x, y, stale[page - first] == 1 ? RegionWhy::First : RegionWhy::Written);
                askwhy_said(y - x);
            }
#endif
            if (is_stale) {
                if (!run) run = page;
            } else if (run) {
                bytes += copy(std::max(*run * PAGE, a), std::min(page * PAGE, b));
                run.reset();
            }
        }
    }
    return bytes;
}

// update of [from, to) (inside the buffer) where no shader writes.
size_t Shadow::update_free(size_t from, size_t to) {
    if (watched.load(RELAXED) != NOT_WATCHED) {
#ifdef VICIOUS_DIAGNOSTICS
        auto asking = std::chrono::steady_clock::now();
#endif
        thread_local std::vector<std::pair<size_t, uint64_t>> written;
        written.clear();
        if (auto now = watch_writes(from, to, written)) {
            watched.store(1, RELAXED);
#ifdef VICIOUS_DIAGNOSTICS
            watch_observe(from, to);
            uint64_t us = micros_since(asking);
            regions_asked(from, us);
            askwhy_asked(from, to, us);
#endif
            size_t got = copy_stale(from, to, *now, written);
            scratch_done(written);
#ifdef VICIOUS_DIAGNOSTICS
            copystat_add(CopyStat::Checked, to - from);
            copystat_add(CopyStat::Unchanged, (to - from) > got ? (to - from) - got : 0);
#endif
            return got;
        }
        watched.store(NOT_WATCHED, RELAXED);
    }
#ifdef VICIOUS_DIAGNOSTICS
    copystat_add(CopyStat::WholeBytes, to - from);
    askwhy_whole(to - from);
    auto started = std::chrono::steady_clock::now();
    regions_why(from, to, RegionWhy::Unwatched);
#endif
    copy(from, to);
#ifdef VICIOUS_DIAGNOSTICS
    copystat_whole(from, to - from, micros_since(started));
#endif
    return to - from;
}

// Copies the pages of [from, to) written after their last copy (written: last
// writes by page, in page order; now: this asking), whole pages within the
// buffer.
size_t Shadow::copy_stale(size_t from, size_t to, uint64_t now,
                          const std::vector<std::pair<size_t, uint64_t>>& written) {
    size_t base = size_t(start) / PAGE;
    size_t s = size_t(start), e = size_t(start + len);
    std::unique_lock c(copied_lock);
    size_t w = 0;
    size_t bytes = 0;
    std::optional<size_t> run;
    size_t last = (to - 1) / PAGE;
    for (size_t page = from / PAGE; page <= last; page++) {
        uint64_t write = 0;
        if (w < written.size() && written[w].first == page) write = written[w++].second;
        uint64_t& at = copied[page - base];
        if (at == 0 || write > at) {
#ifdef VICIOUS_DIAGNOSTICS
            {
                size_t x = std::max(page * PAGE, from), y = std::min((page + 1) * PAGE, to);
                regions_why(x, y, at == 0 ? RegionWhy::First : RegionWhy::Written);
                askwhy_said(y - x);
            }
#endif
            // A page only partly in the range is copied in part: it stays
            // stale for the rest.
            if (std::max(page * PAGE, s) >= from && std::min((page + 1) * PAGE, e) <= to) at = now;
            if (!run) run = page;
        } else if (run) {
            bytes += copy(std::max(*run * PAGE, from), std::min(page * PAGE, to));
            run.reset();
        }
    }
    // Cut to the range: next to it shaders may be writing the copy.
    if (run) bytes += copy(std::max(*run * PAGE, from), std::min((last + 1) * PAGE, to));
    return bytes;
}

// Hydrogen phase 8.7i: VICIOUS_CARD_WRITTEN_PAGES (on; =0 copies whole
// pages as before): Card::written_pages.
bool card_written_pages_on() {
    static const bool on = [] {
        const bool yes = env("VICIOUS_CARD_WRITTEN_PAGES") != "0";
        logf(Level::Info, TARGET,
             "host copy: pages of a card copy that shaders write get only the bytes the title changed at a refresh "
             "(VICIOUS_CARD_WRITTEN_PAGES) on={}",
             yes);
        return yes;
    }();
    return on;
}

// Shaders are declared to write title memory [address, address + n): its
// pages are noted (Card::written_pages).
void Shadow::card_note_written(size_t address, size_t n) {
    if (!card || !card->written_pages || n == 0) return;
    auto [from, to] = inside(address, n);
    if (from >= to) return;
    const size_t base = size_t(start) / PAGE;
    const size_t first = (size_t(start) + from) / PAGE - base, last = (size_t(start) + to - 1) / PAGE - base;
    for (size_t i = first; i <= last && i / 64 < card->written_words; ++i)
        card->written_pages[i / 64].fetch_or(uint64_t(1) << (i % 64), RELAXED);
}

// Whether shaders were declared to write title page `page` (a page number of
// title memory).
bool Shadow::card_page_written(size_t page) const {
    if (!card || !card->written_pages) return false;
    const size_t base = size_t(start) / PAGE;
    if (page < base) return false;
    const size_t i = page - base;
    if (i / 64 >= card->written_words) return false;
    return (card->written_pages[i / 64].load(RELAXED) >> (i % 64)) & 1;
}

// Whether any page of title memory [from, to) is one of them.
bool Shadow::card_any_written(size_t from, size_t to) const {
    if (!card || !card->written_pages || from >= to) return false;
    for (size_t page = from / PAGE; page <= (to - 1) / PAGE; ++page)
        if (card_page_written(page)) return true;
    return false;
}

// Copies the bytes of title memory [from, to) (inside the buffer) that differ
// from the CPU's side into it and notes only those for the card: what the
// card's side holds elsewhere in the range stays. A part of title memory
// that is not there is left as it is.
size_t Shadow::copy_changed(size_t from, size_t to) {
    const size_t s = size_t(start);
    thread_local std::vector<uint8_t> title;
    thread_local std::vector<Range> runs;
    for (size_t lo = from; lo < to;) {
        const size_t hi = std::min((lo / PAGE + 1) * PAGE, to), m = hi - lo;
        title.resize(m);
        if (read_into(reinterpret_cast<const uint8_t*>(lo), title.data(), m, HERE)) {
            const size_t at = lo - s;
            // Inside the mapping of the copy's CPU side, which only the
            // submitting thread writes.
            uint8_t* held_bytes = data + at;
            runs.clear();
            shadow_changed_runs(title.data(), held_bytes, m, runs);
            for (auto [r, k] : runs) {
                std::memcpy(held_bytes + r, title.data() + r, k);
                card_changed(at + r, at + r + k);
            }
        }
        lo = hi;
    }
    return to - from;
}

// Copies title memory [from, to), cut to the buffer, into the copy.
size_t Shadow::copy(size_t from, size_t to) {
    size_t s = size_t(start), e = size_t(start + len);
    from = std::max(from, s);
    to = std::min(to, e);
    if (from >= to) return 0;
    // Hydrogen phase 8.7i: pages shaders write take only the bytes the title
    // changed; the others are copied whole.
    if (card && card_any_written(from, to) && card_written_pages_on()) {
        size_t bytes = 0;
        for (size_t lo = from; lo < to;) {
            const bool written = card_page_written(lo / PAGE);
            size_t hi = lo;
            while (hi < to && card_page_written(hi / PAGE) == written) hi = std::min((hi / PAGE + 1) * PAGE, to);
            if (written) {
                bytes += copy_changed(lo, hi);
            } else {
#ifdef VICIOUS_DIAGNOSTICS
                regions_read(lo, hi);
#endif
                copy_mapped(data + (lo - s), reinterpret_cast<const uint8_t*>(lo), hi - lo, false, HERE);
                card_changed(lo - s, hi - s);
                bytes += hi - lo;
            }
            lo = hi;
        }
        return bytes;
    }
#ifdef VICIOUS_DIAGNOSTICS
    regions_read(from, to);
#endif
    // Inside the mapping (from and to are within the buffer).
    copy_mapped(data + (from - s), reinterpret_cast<const uint8_t*>(from), to - from, false, HERE);
    card_changed(from - s, to - s);
    return to - from;
}

// At submission, the ranges of title memory a submission's lists read through
// views of the engine's size (rootsize), in any order: each is copied whole
// but where shaders of a submission not yet copied back may be writing (those
// parts are left as update leaves them), and where final ranges the copy
// holds lie (finals). Returns the ranges after joining, the bytes copied and
// the bytes left alone under shader writes.
std::tuple<size_t, size_t, size_t> Shadow::take_exact(std::span<const Range> ranges) {
    if (owned) return {0, 0, 0};
    std::vector<Range> joined = cut(ranges);
    if (joined.empty()) return {0, 0, 0};
    size_t from = joined.front().first, to = joined.back().second;
    std::vector<Range> busy_ranges = busy(from, to);
    std::vector<Range> free;
    for (auto [lo, hi] : joined) {
        auto parts = shadow_outside(lo, hi, busy_ranges);
        free.insert(free.end(), parts.begin(), parts.end());
    }
    size_t copied_bytes = 0;
    for (auto [lo, hi] : free) {
        // Final ranges there (finals): taken once per generation, then left
        // alone.
        auto once = [&](size_t a, size_t b) -> size_t {
            regions_why(a, b, RegionWhy::Final);
            return copy(a, b);
        };
        std::vector<Range> plain;
        size_t got = 0;
        if (finals_refresh(held, lo, hi, FinalsPath::BySize, once, plain, got))
            copied_bytes += got;
        else
            plain = {{lo, hi}};
        for (auto [a, b] : plain) {
            regions_why(a, b, RegionWhy::BySize);
            copied_bytes += copy(a, b);
        }
    }
    size_t asked_bytes = 0, free_bytes = 0;
    for (auto [a, b] : joined) asked_bytes += b - a;
    for (auto [a, b] : free) free_bytes += b - a;
    return {joined.size(), copied_bytes, asked_bytes - free_bytes};
}

// ranges of title memory cut to the buffer, in order, those that overlap or
// touch as one.
std::vector<Range> Shadow::cut(std::span<const Range> ranges) const {
    size_t s = size_t(start), e = size_t(start + len);
    std::vector<Range> out;
    for (auto [a, b] : ranges) {
        Range r{std::max(a, s), std::min(b, e)};
        if (r.first < r.second) out.push_back(r);
    }
    return shadow_joined(std::move(out));
}

// The ranges shaders of a submission not yet copied back may be writing, cut
// to title memory [from, to): what a refresh leaves alone, as update does.
std::vector<Range> Shadow::busy(size_t from, size_t to) {
    std::vector<Range> out;
    std::lock_guard p(pending_lock);
    for (auto [a, b] : pending)
        if (a < to && b > from) out.emplace_back(std::max(a, from), std::min(b, to));
    return out;
}

// The CPU side's bytes at offsets [from, to) changed: they go to the card's
// side before the next submission.
void Shadow::card_changed(size_t from, size_t to) {
    if (!card || from >= to) return;
    std::lock_guard d(card->dirty_lock);
    auto& dirty = card->dirty;
    if (!dirty.empty() && from <= dirty.back().second && to >= dirty.back().first)
        dirty.back() = {std::min(dirty.back().first, from), std::max(dirty.back().second, to)};
    else
        dirty.emplace_back(from, to);
}

bool Shadow::card_sides(ID3D12Resource*& staging, ID3D12Resource*& before_twin, uint64_t& size) {
    if (!card) return false;
    staging = card->staging.get();
    {
        std::lock_guard b(card->before_lock);
        before_twin = card->before.get();
        if (before_twin) before_twin->AddRef();
    }
    size = card->size;
    return true;
}

// Shader writes are declared for a copy in the card's memory: makes its
// "before" twin with make (bytes to buffer) if it has none. Whether one was
// made now: the caller fills it, whole, from the card's side before the
// submission's lists run. Without one (no memory) every piece of a declared
// range is fetched.
bool Shadow::card_make_before(const std::function<ID3D12Resource*(uint64_t)>& make) {
    if (!card) return false;
    std::lock_guard b(card->before_lock);
    if (card->before) return false;
    card->before = Com<ID3D12Resource>(make(card->size));
    if (card->before) shadow_card_bytes_[1].fetch_add(shadow_card_hash_bytes(card->size), RELAXED);
    return bool(card->before);
}

std::optional<CardSpan> Shadow::card_span(size_t address, size_t end) const {
    auto [from, to] = inside(address, end > address ? end - address : 0);
    if (from >= to) return std::nullopt;
    return card_span_of(size_t(start), from, to);
}

CardSpan Shadow::card_run(size_t from, size_t to) const {
    to = std::min(to, size_t(len));
    return card_span_of(size_t(start), std::min(from, to ? to - 1 : 0), to);
}

Range Shadow::card_piece(const CardSpan& span, uint32_t i) const {
    return card_piece_of(size_t(start), size_t(len), span, i);
}

// Before a copy-back puts pieces (offset in the copy, bytes) into title
// memory: their guards opened together (watch_opening).
void Shadow::opening(std::span<const Range> list) {
    std::vector<Range> at;
    at.reserve(list.size());
    for (auto [o, n] : list) at.emplace_back(size_t(start) + o, n);
    watch_opening(at);
}

// After a submission, for a copy in the card's memory: gpu is what the card's
// side holds at offset at on, in a piece the compare found differing. The
// bytes shaders wrote (those that differ from the CPU's side, which is what
// the card's side held when they started) go into title memory, those bytes
// only, as copy_back_with puts them; the CPU's side takes the stretch from
// the first to the last of them merged (the title's bytes as read between
// them) and sends it up before the next submission. title is scratch memory.
// Returns the bytes written to title memory.
size_t Shadow::card_merge(size_t at, const uint8_t* gpu, size_t n, std::vector<uint8_t>& title) {
    size_t s = size_t(start);
    if (!card || at + n > size_t(len)) return 0;
    // Inside the mapping (checked above); only the submitting thread writes
    // it.
    uint8_t* old = data + at;
    auto first = shadow_first_difference(gpu, old, n);
    if (!first) return 0;
    size_t last = shadow_last_difference(gpu, old, n).value_or(*first);
    size_t at2 = at + *first, m = last + 1 - *first;
    const uint8_t* gpu2 = gpu + *first;
    uint8_t* old2 = old + *first;
    title.assign(m, 0);
    size_t written = 0;
    if (read_into(reinterpret_cast<const uint8_t*>(s + at2), title.data(), m, HERE)) {
        // As in copy_back_with: the card's byte where it is not what it was
        // before the submission, else the title's as read; the CPU's side
        // takes that, and only the card's runs are stored.
        thread_local std::vector<Range> runs;
        runs.clear();
        merge_piece(gpu2, old2, title.data(), m, 0, runs);
        std::memcpy(old2, title.data(), m);
        written = store_runs(s + at2, title.data(), runs);
        scratch_done(runs);
    } else {
        // Title memory is not mapped there: the copy keeps what the card
        // wrote, as before.
        std::memcpy(old2, gpu2, m);
    }
    // The card's side and its "before" take the result.
    card_changed(at2, at2 + m);
    return written;
}

// The relay, for a copy in the card's memory: gpu is what the card's side
// held at offset at on when a fetch sent after send fetched_after (the host's
// order of the queue) ran, in a piece the compare found differing. The bytes
// that differ from the CPU's side are what shaders wrote; they go into title
// memory, those bytes only (merge_piece), and into the CPU's side. Nothing is
// sent up afterwards (the card holds these bytes or newer ones: sending them
// up could undo a later flight's write), and the title's other bytes are left
// to the refresh.
//
// Left out: bytes of the CPU's side that hold title bytes the card had not
// received when the fetch ran, those still to go up and those that went up
// with a later send. There the card's side is the older one, and taking it
// for a shader's write would put it over what the title wrote. Under the CPU
// side's lock (the snapshot's, which such a copy has no other use for), as
// merge_under_writes. title is scratch memory. Returns the bytes written to
// title memory.
size_t Shadow::card_merge_relay(size_t at, const uint8_t* gpu, size_t n, uint64_t fetched_after,
                                std::vector<uint8_t>& title) {
    size_t s = size_t(start);
    if (!card || at + n > size_t(len)) return 0;
    std::lock_guard side(before_lock);
    // Inside the mapping (checked above). The offsets are in a range declared
    // and not done with, which no refresh writes; what does write it (the
    // title's bytes put in under shader writes) holds the lock held here.
    uint8_t* held_bytes = data + at;
    auto first = shadow_first_difference(gpu, held_bytes, n);
    if (!first) return 0;
    size_t last = shadow_last_difference(gpu, held_bytes, n).value_or(*first);
    size_t at2 = at + *first, m = last + 1 - *first;
    const uint8_t* gpu2 = gpu + *first;
    uint8_t* held2 = held_bytes + *first;
    std::vector<Range> skip;
    {
        std::lock_guard d(card->dirty_lock);
        std::lock_guard sl(card->sent_lock);
        for (auto [a, b] : card->dirty)
            if (a < at2 + m && b > at2) skip.emplace_back(a, b);
        for (auto& [a, b, k] : card->sent)
            if (k > fetched_after && a < at2 + m && b > at2) skip.emplace_back(a, b);
    }
    title.assign(m, 0);
    bool is_mapped = read_into(reinterpret_cast<const uint8_t*>(s + at2), title.data(), m, HERE);
    thread_local std::vector<Range> runs;
    runs.clear();
    for (auto [a, b] : shadow_outside(at2, at2 + m, std::move(skip))) {
        size_t x = a - at2, y = b - at2;
        // Title memory that is not mapped: the CPU's side keeps what the card
        // wrote, as before; title is scratch then.
        merge_piece(gpu2 + x, held2 + x, title.data() + x, y - x, x, runs);
        std::memcpy(held2 + x, gpu2 + x, y - x);
    }
    if (!is_mapped && !runs.empty()) {
        uint64_t i = id;
        shadow_race(5, [&] {
            return std::format("copy {} (card): merge of {:#x}+{:#x} into its CPU side only, title memory not there", i,
                               s + at2, m);
        });
    }
    size_t stored = is_mapped ? store_runs(s + at2, title.data(), runs) : 0;
    scratch_done(runs);
    return stored;
}

}  // namespace vicious::gpu::mirror

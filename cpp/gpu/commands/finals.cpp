// Final ranges of title memory: bytes the title said, through one of its
// own calls, it will not write until a later call of its own says
// otherwise. Host copies take them once per generation and then neither
// ask the write watch or the guards about them nor copy them again.
//
// Each class of final range has its own title events (the front end's
// detours) and its own counts; the mechanism is this one:
//
// - Streamed (streamed.cpp): a streamed resource's physical chunks, from
//   their placement to their release.
// - WcHeap (wcheap.cpp): a buffer of the title's write-combined heap, from
//   the end of a write lock (or its creation with initial data) to the next
//   lock, its release, or a fresh allocation over it.
//
// A final range has a generation no other range has had. A new event over
// a final range replaces it; the class's own ends end it. A host copy of
// title memory (the shadow) takes the bytes of a final range from title
// memory once per generation, and from then on neither asks the write
// watch or the guards about them nor copies them again (refresh). Outside
// final ranges, and for a range that stopped being final, everything is as
// before.
//
// The layer's own writes. The title's statements are about its CPU. The
// layer writes title memory too: a storage read it performs, a title copy
// it carries out in title memory, what shaders wrote put back after a
// submission. A final range such a write touches stops being final before
// the write (written), and the write watch and the guards cover it as
// before.
//
// Diagnostics builds count all of it per class in the frame lines (report)
// and, with the class's check switch, check the title's statement: a
// checksum of each final range's title bytes is taken at its first copy,
// and each time a copy of it is passed over (once a frame per range), and
// when a lock of the title's opens over it, the title's bytes are
// checksummed again; a difference is counted and said once per range, with
// the title's callers of the event that made the range final.
#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "bridge/gpu.h"
#include "bridge/gpumirror.h"
#include "bridge/gpurender.h"
#include "gpu/common.h"
#include "vicious_blake3_names.h"
#include "blake3.h"

namespace vicious::gpu::commands {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::finals";
constexpr auto RELAXED = std::memory_order_relaxed;

// The classes of final ranges.
enum Class : uint8_t { STREAMED = 0, WC_HEAP = 1 };
constexpr size_t CLASSES = 2;

// Why final ranges stopped being final: an event of the title's over them
// (counted only); xmem_stream_free_single_chunk_q;
// xmem_resource_map_release_q (a tiny chunk, or a map going back whole); a
// write of ours that puts what shaders wrote back into title memory; any
// other write of ours (a storage read, a title copy carried out in title
// memory); a write lock of the title's opened over them; the buffer's
// memory went back to the heap; a buffer's fresh allocation over them.
enum Ended : uint8_t { REPLACED, RELEASED, RELEASED_IN_MAP, COPIED_BACK, WRITTEN, LOCK_OPENED, BUFFER_RELEASED, ALLOCATED };
constexpr size_t ENDS = 8;

// Who reads title memory, as the reader says just before the read: nothing
// said (fills of list memory, descriptors, compares and checks of ours); a
// buffer's refresh as before; a root view taken by the engine's size; a
// final range's one copy; the check's checksums.
enum Reader : uint8_t { OTHER, REFRESH, BY_SIZE, ONCE, CHECK };
constexpr size_t READERS = 5;

// Which reader brings a host copy up to date: a refresh of a buffer's host
// copy at submission; a root view taken by the engine's size.
enum Path : uint8_t { PATH_REFRESH = 0, PATH_BY_SIZE = 1 };

// The title's frames above an event (the writers' chain).
constexpr size_t DEPTH = 6;

#ifdef VICIOUS_DIAGNOSTICS
// A final range's checksum and what the check did with it.
struct CheckState {
    std::mutex lock;
    // Taken at the range's first copy: empty not yet, holding an empty one
    // when its bytes could not be read.
    std::optional<std::optional<uint64_t>> sum;
    // The frame (plus one) it was last checksummed again in.
    std::atomic<uint64_t> frame{0};
    // Its difference was said.
    std::atomic<bool> said{false};
};
#endif

// A final range: title addresses [start, end) (for a streamed chunk the
// address the GPU is given).
struct Final {
    size_t start = 0;
    size_t end = 0;
    // No other range has had it.
    uint64_t generation = 0;
    Class cls = STREAMED;
    // Where the class's title calls name it: a streamed chunk's address in
    // window A; a write-combined buffer's memory (its allocation, which a
    // release names).
    size_t origin = 0;
#ifdef VICIOUS_DIAGNOSTICS
    // Which title event made it final (the check says it).
    std::string_view how;
    // The title's frames above that event (with the class's check switch).
    std::array<uint64_t, DEPTH> chain{};
    CheckState check;
#endif
};

using Range = std::shared_ptr<Final>;
using Map = std::map<size_t, Range>;

// Final ranges by start; they never overlap.
std::shared_mutex FINALS_LOCK;
Map FINALS;
// The lowest start and highest end any final range had (never narrowed):
// most ranges asked about lie outside, and are answered without a lock.
std::atomic<size_t> SPAN_LOW{SIZE_MAX};
std::atomic<size_t> SPAN_HIGH{0};
std::atomic<uint64_t> GENERATION{1};

void lower_to(std::atomic<size_t>& a, size_t v) {
    size_t now = a.load(RELAXED);
    while (v < now && !a.compare_exchange_weak(now, v, RELAXED, RELAXED)) {
    }
}

void raise_to(std::atomic<size_t>& a, size_t v) {
    size_t now = a.load(RELAXED);
    while (v > now && !a.compare_exchange_weak(now, v, RELAXED, RELAXED)) {
    }
}

// Whether [from, to) may share a byte with a final range. No lock.
inline bool touches(size_t from, size_t to) {
    return from < to && from < SPAN_HIGH.load(RELAXED) && to > SPAN_LOW.load(RELAXED);
}

size_t end_of(size_t at, size_t len) { return at > SIZE_MAX - len ? SIZE_MAX : at + len; }

// The final ranges sharing a byte with [from, to), in address order
// (ranges do not overlap, so their ends rise with their starts).
std::vector<Range> overlapping(const Map& map, size_t from, size_t to) {
    std::vector<Range> v;
    auto it = map.lower_bound(to);
    while (it != map.begin()) {
        --it;
        if (it->second->end <= from) break;
        v.push_back(it->second);
    }
    std::reverse(v.begin(), v.end());
    return v;
}

std::vector<Range> overlapping_now(size_t from, size_t to) {
    std::shared_lock g(FINALS_LOCK);
    return overlapping(FINALS, from, to);
}

#ifdef VICIOUS_DIAGNOSTICS
uint64_t frame_now() { return std::atomic_ref<uint64_t>(vicious_gpu_frame_count).load(RELAXED); }

// ---- the counts per class, taken by the classes' reports ----
namespace counts {
// Ranges made final, and their bytes.
constexpr size_t MADE = 0, MADE_BYTES = 1;
// By Ended (ENDS).
constexpr size_t ENDED = 2;
constexpr size_t REMAPS = ENDED + ENDS;
// By Path (two): pieces passed over, their bytes, refreshes passed over
// whole (nothing asked, nothing copied); uploads and their bytes.
constexpr size_t SKIPS = REMAPS + 1;
constexpr size_t SKIP_BYTES = SKIPS + 2;
constexpr size_t SKIPPED_WHOLE = SKIP_BYTES + 2;
constexpr size_t UPLOADS = SKIPPED_WHOLE + 2;
constexpr size_t UPLOAD_BYTES = UPLOADS + 2;
constexpr size_t VIEWS_INSIDE = UPLOAD_BYTES + 2;
constexpr size_t VIEWS_PARTLY = VIEWS_INSIDE + 1;
constexpr size_t VIEWS_OUTSIDE = VIEWS_PARTLY + 1;
// Bytes read inside final ranges, by Reader (READERS).
constexpr size_t READ_INSIDE = VIEWS_OUTSIDE + 1;
constexpr size_t CHECKS = READ_INSIDE + READERS;
constexpr size_t CHECK_BYTES = CHECKS + 1;
constexpr size_t N = CHECK_BYTES + 1;

// Final ranges now and their bytes.
std::atomic<uint64_t> NOW[CLASSES][2];
// Per frame (taken at each report).
std::atomic<uint64_t> FRAME[CLASSES][N];
// Since the start: ranges ended by copy-backs (final ranges shaders wrote),
// checked ranges whose title bytes differed, ranges whose bytes could not
// be read for a checksum.
std::atomic<uint64_t> EVER[CLASSES][3];
constexpr size_t EVER_COPIED_BACK = 0, EVER_CHANGED = 1, EVER_UNREADABLE = 2;

void add(Class c, size_t what, uint64_t n) { FRAME[c][what].fetch_add(n, RELAXED); }

uint64_t ever_add(Class c, size_t what) { return EVER[c][what].fetch_add(1, RELAXED) + 1; }

void made(Class c, size_t size) {
    add(c, MADE, 1);
    add(c, MADE_BYTES, size);
    NOW[c][0].fetch_add(1, RELAXED);
    NOW[c][1].fetch_add(size, RELAXED);
}

void gone(Class c, size_t size) {
    NOW[c][0].fetch_sub(1, RELAXED);
    NOW[c][1].fetch_sub(size, RELAXED);
}

void ended(Class c, Ended why) {
    add(c, ENDED + why, 1);
    if (why == COPIED_BACK) ever_add(c, EVER_COPIED_BACK);
}

void skipped(Class c, Path path, size_t bytes, bool whole) {
    if (bytes > 0) {
        add(c, SKIPS + path, 1);
        add(c, SKIP_BYTES + path, bytes);
    }
    if (whole) add(c, SKIPPED_WHOLE + path, 1);
}

void uploaded(Class c, Path path, size_t bytes) {
    add(c, UPLOADS + path, 1);
    add(c, UPLOAD_BYTES + path, bytes);
}
}  // namespace counts

// The next read of title memory on this thread is made by this reader.
thread_local Reader READING = OTHER;

void reading(Reader r) { READING = r; }

// ---- the class's check switch (VICIOUS_STREAMED_FINAL_CHECK=1,
// VICIOUS_WCHEAP_FINAL_CHECK=1): whether the title's bytes of final ranges
// stay what their first copy took ----
namespace check {
bool streamed_on() {
    static const bool ON = [] {
        const bool on = env("VICIOUS_STREAMED_FINAL_CHECK") == "1";
        if (on)
            logf(Level::Debug, TARGET,
                 "streamed chunks checked (VICIOUS_STREAMED_FINAL_CHECK=1): each final range's title bytes are "
                 "checksummed at its first copy and again, once a frame, whenever a copy of it is passed over");
        return on;
    }();
    return ON;
}

bool wcheap_on() {
    static const bool ON = [] {
        const bool on = env("VICIOUS_WCHEAP_FINAL_CHECK") == "1";
        if (on)
            logf(Level::Debug, TARGET,
                 "write-combined heap checked (VICIOUS_WCHEAP_FINAL_CHECK=1): each final range's title bytes are "
                 "checksummed at its first copy and again, once a frame, whenever a copy of it is passed over; no "
                 "lock of the title's is open on a final range, so a change is a write outside every lock seen");
        return on;
    }();
    return ON;
}

bool on(Class c) { return c == STREAMED ? streamed_on() : wcheap_on(); }

// The checksum of title memory [start, end), read as a copy reads it;
// empty if a page of it cannot be read.
std::optional<uint64_t> sum(Class c, size_t start, size_t end) {
    thread_local std::vector<uint8_t> scratch;
    scratch.assign(end - start, 0);
    reading(CHECK);
    static constexpr std::string_view FILE_NAME = "cpp/gpu/commands/finals.cpp";
    if (vicious_gpu_titlemem_read_into(reinterpret_cast<const uint8_t*>(start), scratch.data(), scratch.size(),
                                       reinterpret_cast<const uint8_t*>(FILE_NAME.data()), FILE_NAME.size(),
                                       __LINE__) == 0)
        return std::nullopt;
    counts::add(c, counts::CHECK_BYTES, end - start);
    blake3_hasher h;
    blake3_hasher_init(&h);
    blake3_hasher_update(&h, scratch.data(), scratch.size());
    uint8_t first[8];
    blake3_hasher_finalize(&h, first, sizeof first);
    uint64_t v = 0;
    for (int i = 7; i >= 0; --i) v = (v << 8) | first[i];
    return v;
}

// A copy took part of `f` from title memory: its checksum is taken if it
// has none.
void taken(Final& f) {
    if (!on(f.cls)) return;
    std::lock_guard g(f.check.lock);
    if (!f.check.sum) {
        const auto now = sum(f.cls, f.start, f.end);
        if (!now) counts::ever_add(f.cls, counts::EVER_UNREADABLE);
        f.check.sum = now;
    }
}

std::string chain_text(const std::array<uint64_t, DEPTH>& chain) {
    std::string text;
    vicious_gpu_writers_chain_text(
        chain.data(),
        [](void* ctx, const uint8_t* t, size_t n) {
            static_cast<std::string*>(ctx)->append(reinterpret_cast<const char*>(t), n);
        },
        &text);
    return text;
}

// `f`'s title bytes are checksummed again and held against the first
// (`found`: at what).
void again(Final& f, const char* found) {
    if (!on(f.cls)) return;
    uint64_t first = 0;
    {
        std::lock_guard g(f.check.lock);
        if (!f.check.sum || !*f.check.sum) return;
        first = **f.check.sum;
    }
    counts::add(f.cls, counts::CHECKS, 1);
    const auto now = sum(f.cls, f.start, f.end);
    if (!now) return;
    // The range ended while its bytes were read (a lock of the title's
    // opened, a release, a placement): what was read may be the next write,
    // which says nothing about this range.
    if (*now != first) {
        std::shared_lock g(FINALS_LOCK);
        const auto it = FINALS.find(f.start);
        if (it == FINALS.end() || it->second->generation != f.generation) return;
    }
    // A write of ours ends the range before it is made (written): a range
    // still final whose bytes differ was written by something else.
    if (*now != first && !f.check.said.exchange(true, RELAXED)) {
        const uint64_t n = counts::ever_add(f.cls, counts::EVER_CHANGED);
        if (f.cls == STREAMED) {
            logf(Level::Warn, TARGET,
                 "streamed chunks: a final range's title bytes changed after its placement "
                 "(VICIOUS_STREAMED_FINAL_CHECK; said once per range) address={:#x} title_address={:#x} size={} "
                 "generation={} ranges_so_far={}",
                 f.start, f.origin, f.end - f.start, f.generation, n);
        } else {
            logf(Level::Warn, TARGET,
                 "write-combined heap: a final range's title bytes changed with no lock of the title's open on it "
                 "(VICIOUS_WCHEAP_FINAL_CHECK; said once per range) address={:#x} buffer={:#x} size={} generation={} "
                 "made_final_by={} its_callers={} found_at={} ranges_so_far={}",
                 f.start, f.origin, f.end - f.start, f.generation, f.how, chain_text(f.chain), found, n);
        }
    }
}

// A copy passed over part of `f`: once a frame, its title bytes are
// checksummed again and held against the first.
void passed(Final& f) {
    if (!on(f.cls)) return;
    const uint64_t frame = frame_now() + 1;
    if (f.check.frame.exchange(frame, RELAXED) == frame) return;
    again(f, "a copy passing over it");
}
}  // namespace check
#endif

// `gone` stopped being final for `why` (counted in diagnostics builds).
void gone_for(const std::vector<Range>& gone, Ended why) {
#ifdef VICIOUS_DIAGNOSTICS
    for (const Range& f : gone) {
        counts::gone(f->cls, f->end - f->start);
        counts::ended(f->cls, why);
        if (f->cls == WC_HEAP && (why == COPIED_BACK || why == WRITTEN))
            vicious_gpu_wcheap_ended_by_us(f->start, f->end, f->origin);
    }
#else
    (void)gone;
    (void)why;
#endif
}

// Takes the final ranges sharing a byte with [from, to) out of the
// registry and counts them under `why`.
void end_in(Map& map, size_t from, size_t to, Ended why) {
    const std::vector<Range> gone = overlapping(map, from, to);
    for (const Range& f : gone) map.erase(f->start);
    gone_for(gone, why);
}

// Ends the final ranges sharing a byte with [from, to), counted under
// `why`; the write lock only if there are any.
void end(size_t from, size_t to, Ended why) {
    if (!touches(from, to)) return;
    {
        const std::vector<Range> over = overlapping_now(from, to);
        if (over.empty()) return;
#ifdef VICIOUS_DIAGNOSTICS
        // A lock of the title's is open and its pointer not yet back with
        // the title: the last moment the range's bytes are as its event left
        // them.
        if (why == LOCK_OPENED)
            for (const Range& f : over) check::again(*f, "the next lock");
#endif
    }
    std::unique_lock g(FINALS_LOCK);
    end_in(FINALS, from, to, why);
}

Ended ended_of(uint8_t why) { return Ended(std::min<uint8_t>(why, ALLOCATED)); }

using Parts = std::vector<std::pair<size_t, size_t>>;

// What a host copy holds of final ranges: per range (by start), its
// generation and the parts of it copied at that generation, in order and
// apart.
struct Held {
    std::mutex lock;
    std::map<size_t, std::pair<uint64_t, Parts>> ranges;

    // [a, b) of `f` is in the copy now, at `f`'s generation.
    void mark(const Final& f, size_t a, size_t b) {
        std::lock_guard g(lock);
        auto& entry = ranges.try_emplace(f.start, f.generation, Parts{}).first->second;
        // Another generation took the entry meanwhile: what was copied here
        // is not its bytes.
        if (entry.first != f.generation) return;
        Parts& parts = entry.second;
        parts.emplace_back(a, b);
        std::sort(parts.begin(), parts.end());
        Parts joined;
        joined.reserve(parts.size());
        for (const auto& [x, y] : parts) {
            if (!joined.empty() && x <= joined.back().second) {
                joined.back().second = std::max(joined.back().second, y);
            } else {
                joined.emplace_back(x, y);
            }
        }
        parts = std::move(joined);
    }
};

// [a, b) without `parts` (in order, apart).
Parts missing(const Parts& parts, size_t a, size_t b) {
    Parts out;
    size_t at = a;
    for (const auto& [x, y] : parts) {
        if (y <= at) continue;
        if (x >= b) break;
        if (x > at) out.emplace_back(at, x);
        at = std::max(at, y);
        if (at >= b) break;
    }
    if (at < b) out.emplace_back(at, b);
    return out;
}

#ifdef VICIOUS_DIAGNOSTICS
// How many bytes of [a, b) of `f` the copy holds at `f`'s generation.
size_t holds(Held& held, const Final& f, size_t a, size_t b) {
    std::lock_guard g(held.lock);
    const auto it = held.ranges.find(f.start);
    if (it == held.ranges.end() || it->second.first != f.generation) return 0;
    size_t lacking = 0;
    for (const auto& [x, y] : missing(it->second.second, a, b)) lacking += y - x;
    return (b - a) - lacking;
}
#endif

}  // namespace

}  // namespace vicious::gpu::commands

using namespace vicious::gpu::commands;

extern "C" {

// ---- the names the mirror modules call (gpumirror.h) ----

void* vicious_gpu_held_new(void) { return new Held(); }

void vicious_gpu_held_drop(const void* held) { delete static_cast<Held*>(const_cast<void*>(held)); }

// [start, end) is final from now on, of class `cls`, with a new
// generation, in place of any final range it overlaps. `what` (static
// text) names the title event.
void vicious_gpu_finals_make(uint8_t cls, size_t start, size_t end, size_t origin, const uint8_t* what,
                                  size_t len) {
    const Class c = cls == 0 ? STREAMED : WC_HEAP;
    auto f = std::make_shared<Final>();
    f->start = start;
    f->end = end;
    f->generation = GENERATION.fetch_add(1, RELAXED);
    f->cls = c;
    f->origin = origin;
#ifdef VICIOUS_DIAGNOSTICS
    f->how = std::string_view(reinterpret_cast<const char*>(what), len);
    if (check::on(c)) vicious_gpu_writers_title_chain(f->chain.data(), 16);
#else
    (void)what;
    (void)len;
#endif
    std::unique_lock g(FINALS_LOCK);
    end_in(FINALS, start, end, REPLACED);
#ifdef VICIOUS_DIAGNOSTICS
    counts::made(c, end - start);
#endif
    FINALS[start] = std::move(f);
    lower_to(SPAN_LOW, start);
    raise_to(SPAN_HIGH, end);
}

void vicious_gpu_finals_end(size_t start, size_t end_at, uint8_t ended) { end(start, end_at, ended_of(ended)); }

// Ends the final ranges of class `cls` whose origin is `origin`, from
// `origin` on in address order (a buffer's: they lie in its allocation,
// which starts at its origin and holds no other buffer's).
void vicious_gpu_finals_end_origin(uint8_t cls, size_t origin, uint8_t ended) {
    if (!touches(origin, SIZE_MAX)) return;
    const Class c = cls == 0 ? STREAMED : WC_HEAP;
    const auto mine = [&](const Map& map) {
        std::vector<size_t> starts;
        for (auto it = map.lower_bound(origin); it != map.end(); ++it) {
            if (it->second->cls != c || it->second->origin != origin) break;
            starts.push_back(it->first);
        }
        return starts;
    };
    {
        std::shared_lock g(FINALS_LOCK);
        if (mine(FINALS).empty()) return;
    }
    std::vector<Range> gone;
    {
        std::unique_lock g(FINALS_LOCK);
        for (const size_t s : mine(FINALS)) {
            const auto it = FINALS.find(s);
            if (it == FINALS.end()) continue;
            gone.push_back(std::move(it->second));
            FINALS.erase(it);
        }
    }
    gone_for(gone, ended_of(ended));
}

// A write of ours into title memory [at, at + len) is about to be made;
// `copy_back`: it puts what shaders wrote back. What is final there stops
// being so. Addresses in the streaming pager's window A are found at their
// window-B address too.
void vicious_gpu_finals_written(size_t at, size_t len, int32_t copy_back) {
    if (len == 0) return;
    const Ended why = copy_back ? COPIED_BACK : WRITTEN;
    end(at, end_of(at, len), why);
    size_t bound = 0;
    if (vicious_gpu_streamed_alias(at, &bound) != 0) end(bound, end_of(bound, len), why);
}

// The runtime changed what title memory [at, at + len) shows: nothing final
// changes; counted where it meets a final range.
void vicious_gpu_finals_remapped(size_t at, size_t len) {
#ifdef VICIOUS_DIAGNOSTICS
    const size_t to = end_of(at, len);
    if (touches(at, to))
        for (const Range& f : overlapping_now(at, to)) counts::add(f->cls, counts::REMAPS, 1);
#else
    (void)at;
    (void)len;
#endif
}

void vicious_gpu_finals_reading(uint32_t reader) {
#ifdef VICIOUS_DIAGNOSTICS
    reading(reader > CHECK ? CHECK : Reader(reader));
#else
    (void)reader;
#endif
}

// Title memory [from, from + len) was read: the bytes of it inside final
// ranges are counted by the reader, per class.
void vicious_gpu_finals_read(size_t from, size_t len) {
#ifdef VICIOUS_DIAGNOSTICS
    const Reader reader = READING;
    READING = OTHER;
    const size_t to = end_of(from, len);
    if (!touches(from, to)) return;
    for (const Range& f : overlapping_now(from, to))
        counts::add(f->cls, counts::READ_INSIDE + reader, std::min(f->end, to) - std::max(f->start, from));
#else
    (void)from;
    (void)len;
#endif
}

int32_t vicious_gpu_finals_touches(size_t from, size_t to) { return touches(from, to) ? 1 : 0; }

// Brings [from, to) of a host copy up to date as far as final ranges go:
// the parts of final ranges the copy does not hold at their current
// generation are copied with `copy` and noted in `held`; the parts it holds
// are left alone, nothing asked. `plain` gets the parts outside final
// ranges, in order; `copied` what `copy` returned in all. 0 if no final
// range meets [from, to): nothing was done.
int32_t vicious_gpu_finals_refresh(const void* held_ptr, size_t from, size_t to, uint8_t path_in,
                                        size_t (*copy)(void* ctx, size_t a, size_t b), void* copy_ctx,
                                        void (*plain_cb)(void* ctx, size_t a, size_t b), void* plain_ctx,
                                        size_t* copied_out) {
    if (!touches(from, to)) return 0;
    const std::vector<Range> finals = overlapping_now(from, to);
    if (finals.empty()) return 0;
    Held& held = *static_cast<Held*>(const_cast<void*>(held_ptr));
    const Path path = path_in == 0 ? PATH_REFRESH : PATH_BY_SIZE;
    Parts plain;
    std::vector<std::tuple<size_t, size_t, Final*>> upload;
#ifdef VICIOUS_DIAGNOSTICS
    std::vector<Final*> passed;
    size_t skipped[CLASSES] = {0, 0};
#endif
    {
        std::lock_guard g(held.lock);
        // Entries of ranges no longer final, inside what is asked: gone.
        for (auto it = held.ranges.begin(); it != held.ranges.end();) {
            const size_t start = it->first;
            const uint64_t generation = it->second.first;
            const bool keep = !(from <= start && start < to) ||
                              std::any_of(finals.begin(), finals.end(), [&](const Range& f) {
                                  return f->start == start && f->generation == generation;
                              });
            it = keep ? std::next(it) : held.ranges.erase(it);
        }
        size_t at = from;
        for (const Range& f : finals) {
            const size_t a = std::max(f->start, from), b = std::min(f->end, to);
            if (at < a) plain.emplace_back(at, a);
            auto& entry = held.ranges.try_emplace(f->start, f->generation, Parts{}).first->second;
            if (entry.first != f->generation) entry = {f->generation, Parts{}};
            const Parts wanted = missing(entry.second, a, b);
#ifdef VICIOUS_DIAGNOSTICS
            size_t taking = 0;
            for (const auto& [x, y] : wanted) taking += y - x;
            if (taking < b - a) {
                skipped[f->cls] += b - a - taking;
                passed.push_back(f.get());
            }
#endif
            for (const auto& [x, y] : wanted) upload.emplace_back(x, y, f.get());
            at = b;
        }
        if (at < to) plain.emplace_back(at, to);
    }
    size_t copied = 0;
    for (const auto& [a, b, f] : upload) {
        copied += copy(copy_ctx, a, b);
        held.mark(*f, a, b);
#ifdef VICIOUS_DIAGNOSTICS
        counts::uploaded(f->cls, path, b - a);
        check::taken(*f);
#endif
    }
#ifdef VICIOUS_DIAGNOSTICS
    const bool nothing_else = upload.empty() && plain.empty();
    bool met[CLASSES] = {false, false};
    for (const Range& f : finals) met[f->cls] = true;
    for (const Class c : {STREAMED, WC_HEAP})
        if (met[c]) counts::skipped(c, path, skipped[c], nothing_else);
    for (Final* f : passed) check::passed(*f);
#else
    (void)path;
#endif
    for (const auto& [a, b] : plain) plain_cb(plain_ctx, a, b);
    *copied_out = copied;
    return 1;
}

// The class's figures since the last frame line (taken), and the ever
// counts (diagnostics; zeros otherwise).
void vicious_gpu_finals_class_figures(uint8_t cls, vicious_gpu_finals_figures* out) {
    *out = vicious_gpu_finals_figures{};
#ifdef VICIOUS_DIAGNOSTICS
    using namespace counts;
    const Class c = cls == 0 ? STREAMED : WC_HEAP;
    uint64_t v[N];
    for (size_t i = 0; i < N; ++i) v[i] = FRAME[c][i].exchange(0, RELAXED);
    out->now = NOW[c][0].load(RELAXED);
    out->now_bytes = NOW[c][1].load(RELAXED);
    out->made = v[MADE];
    out->made_bytes = v[MADE_BYTES];
    for (size_t i = 0; i < ENDS; ++i) out->ended[i] = v[ENDED + i];
    out->remaps = v[REMAPS];
    out->ever_copied_back = EVER[c][EVER_COPIED_BACK].load(RELAXED);
    for (size_t i = 0; i < 2; ++i) {
        out->skips[i] = v[SKIPS + i];
        out->skip_bytes[i] = v[SKIP_BYTES + i];
        out->skipped_whole[i] = v[SKIPPED_WHOLE + i];
        out->uploads[i] = v[UPLOADS + i];
        out->upload_bytes[i] = v[UPLOAD_BYTES + i];
    }
    out->views[0] = v[VIEWS_INSIDE];
    out->views[1] = v[VIEWS_PARTLY];
    out->views[2] = v[VIEWS_OUTSIDE];
    for (size_t i = 0; i < READERS; ++i) out->read_inside[i] = v[READ_INSIDE + i];
    out->check_on = check::on(c) ? 1 : 0;
    out->checks = v[CHECKS];
    out->check_bytes = v[CHECK_BYTES];
    out->ever_changed = EVER[c][EVER_CHANGED].load(RELAXED);
    out->ever_unreadable = EVER[c][EVER_UNREADABLE].load(RELAXED);
#else
    (void)cls;
#endif
}

// The final ranges meeting [from, to): cb(start, end, class, held), held
// being what `held` holds of a write-combined heap's range over its part
// inside [from, to) (diagnostics).
void vicious_gpu_finals_meeting(const void* held_ptr, size_t from, size_t to,
                                     void (*cb)(void* ctx, size_t start, size_t end, uint8_t cls, size_t held_bytes),
                                     void* ctx) {
#ifdef VICIOUS_DIAGNOSTICS
    if (!touches(from, to)) return;
    Held* held = static_cast<Held*>(const_cast<void*>(held_ptr));
    for (const Range& f : overlapping_now(from, to)) {
        const size_t x = std::max(f->start, from), y = std::min(f->end, to);
        const size_t bytes = held && f->cls == WC_HEAP && x < y ? holds(*held, *f, x, y) : 0;
        cb(ctx, f->start, f->end, uint8_t(f->cls), bytes);
    }
#else
    (void)held_ptr;
    (void)from;
    (void)to;
    (void)cb;
    (void)ctx;
#endif
}

// ---- the C exports (finals) ----

// Whether the byte at `at` lies in a final range of class `cls`.
int32_t vicious_gpu_finals_in_class(uint8_t cls, size_t at) {
    if (!touches(at, at + 1)) return 0;
    for (const Range& f : overlapping_now(at, at + 1))
        if (f->cls == cls) return 1;
    return 0;
}

// A root view bound with the engine's size, [at, at + len): counted as
// lying in one streamed chunk's final range, partly in such ranges, or in
// none (diagnostics).
void vicious_gpu_finals_view_bound(size_t at, size_t len) {
#ifdef VICIOUS_DIAGNOSTICS
    const size_t to = end_of(at, std::max<size_t>(len, 1));
    std::vector<Range> over;
    if (touches(at, to))
        for (Range& f : overlapping_now(at, to))
            if (f->cls == STREAMED) over.push_back(std::move(f));
    size_t which = counts::VIEWS_PARTLY;
    if (over.empty()) {
        which = counts::VIEWS_OUTSIDE;
    } else if (over.size() == 1 && over[0]->start <= at && to <= over[0]->end) {
        which = counts::VIEWS_INSIDE;
    }
    counts::add(STREAMED, which, 1);
#else
    (void)at;
    (void)len;
#endif
}

// The frame lines of each class (diagnostics).
void vicious_gpu_finals_report(double frames) {
#ifdef VICIOUS_DIAGNOSTICS
    vicious_gpu_streamed_report(frames);
    vicious_gpu_wcheap_report(frames);
#else
    (void)frames;
#endif
}

}  // extern "C"

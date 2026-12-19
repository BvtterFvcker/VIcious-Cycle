// Diagnostics: whether the constants a list reads in the heap view hold
// from its submission until the card has run it.
//
// A table's constant view in the title's graphics heap is read by the card
// in the heap view, the fed heap's card buffer (draw's table_constants,
// HostHeap::heap_view, heapfeed), when the card runs the draw. A fill of the
// list's scratch memory reads the same bytes from title memory on the CPU
// when the list is submitted. What the title writes reaches the card buffer
// by the feed's copies, which the copy queue runs without waiting for lists
// sent before them. The two give a draw the same constants only if nothing
// writes the bytes in between.
//
// Each range a list names so is kept once. Its bytes are copied when the
// list is submitted, where a fill reads them, and compared with the title's
// memory when the list has run, before the title is told so (the fence
// signals and bottom-of-pipe writes behind it follow). A range that differs
// then was written, by the title or by a shader, while a list that reads it
// was not yet reported run: the card may have read the bytes of the
// submission, the later ones, or some of each.
//
// And whether a stage reads such a view past its size (read_past): the
// console's view carries its size, and the host's constant buffer view that
// read it before had room up to the next 256 bytes; the heap view has no
// size, and a read past it gets the title's bytes that follow.
#include "gpu/pipeline/shared.h"

#ifdef VICIOUS_DIAGNOSTICS

#include <algorithm>
#include <cstring>

#include "bridge/gpumirror.h"
#include "gpu/mirror/shared.h"
#include "gpu/resource/views.h"

namespace vicious::gpu::pipeline {

namespace {

constexpr const char* TARGET = "vicious_gpu::constcheck";
constexpr auto RELAXED = std::memory_order_relaxed;
using Clock = std::chrono::steady_clock;

// A list's buffers past this many bytes are let go at its reset, not kept
// (the pipelines' KEEP_BYTES).
constexpr size_t KEEP_BYTES = size_t(256) << 10;

// Since the last report: ranges compared; ranges whose span of title memory
// could not be read in place (not compared); ranges that differ in the
// transient pool and elsewhere, of all of them those off 256 bytes, and
// their bytes that differ; lists with a range that differs; frames in which
// such a list was found.
std::atomic<uint64_t> counts_[8];

constexpr size_t COMPARED = 0;
constexpr size_t NOT_READ = 1;
constexpr size_t DIFFERENT_TRANSIENT = 2;
constexpr size_t DIFFERENT_ELSEWHERE = 3;
constexpr size_t DIFFERENT_OFF_256 = 4;
constexpr size_t DIFFERENT_BYTES = 5;
constexpr size_t LISTS = 6;
constexpr size_t FRAMES = 7;

// Since the last report, of a bind's constant views in the heap view that
// its stage reads (read_past): views; those read at fixed offsets past
// their size, and of them past their room on 256 bytes; those read at
// offsets the code computes.
std::atomic<uint64_t> past_[4];

// The places of the views said by read_past: read at fixed offsets past
// their size; read at computed offsets only.
std::mutex past_said_lock_[2];
std::vector<ConstPlace> past_said_[2];

// The most views read_past says, of each of the two.
constexpr size_t PAST_SAID_MOST[2] = {64, 32};

// The frame in which a list with a range that differs was last found.
std::atomic<uint64_t> last_frame_{UINT64_MAX};

// Since the start: the ranges that differ, counted by their size and by
// whether they lie in the transient pool (the size names the title's
// allocation site), and the lines said about them.
struct SizeCount {
    uint32_t size;
    bool transient;
    uint64_t n;
    uint32_t said;
};
std::mutex sizes_lock_;
std::vector<SizeCount> sizes_;

// The most lines said for one size, and for all of them.
constexpr uint32_t SAID_PER_SIZE = 6;
constexpr uint32_t SAID_IN_ALL = 96;

void add(size_t i, uint64_t n) { counts_[i].fetch_add(n, RELAXED); }

bool on_256(uint64_t address) { return address % 256 == 0; }

// Title memory [from, to) read on the CPU: what holds its mapping still, if
// views the runtime mapped show every byte of it now.
mirror::WatchReading readable(uint64_t from, uint64_t to) {
    const size_t at = size_t(from), len = size_t(to - from);
    mirror::WatchReading held = mirror::watch_reading_now(at, len);
    if (!held) return held;
    if (!resource::titleviews_shown(at, len)) return mirror::WatchReading(0);
    return held;
}

// Appends the `len` bytes of title memory at `address` to `to`. The bytes
// are mapped and stay so for the call (readable). A copy, not a view: the
// title may write the bytes.
void append(std::vector<uint8_t>& to, uint64_t address, size_t len) {
    const size_t was = to.size();
    to.resize(was + len);
    std::memcpy(to.data() + was, reinterpret_cast<const void*>(size_t(address)), len);
}

// Counts a range of `size` bytes that differs; whether a line is said about it.
bool said(uint32_t size, bool transient) {
    std::lock_guard g(sizes_lock_);
    uint32_t all = 0;
    for (const auto& s : sizes_) all += s.said;
    auto it = std::find_if(sizes_.begin(), sizes_.end(),
                           [&](const SizeCount& s) { return s.size == size && s.transient == transient; });
    if (it == sizes_.end()) {
        sizes_.push_back(SizeCount{size, transient, 0, 0});
        it = sizes_.end() - 1;
    }
    it->n += 1;
    const bool say = it->said < SAID_PER_SIZE && all < SAID_IN_ALL;
    it->said += say ? 1 : 0;
    return say;
}

// The `size` bytes of constants at `address`, named by a bind of
// `pipeline`, held `then` at their list's submission (in `frame`, at
// `when`) and hold `now`, which differs: counted, and said for the first of
// each size.
void differs(uint64_t address, uint32_t size, size_t pipeline, std::span<const uint8_t> then,
             std::span<const uint8_t> now, uint64_t frame, Clock::time_point when) {
    const size_t n = std::min(then.size(), now.size());
    size_t differ = 0;
    std::optional<size_t> first_at;
    for (size_t i = 0; i < n; ++i) {
        if (then[i] != now[i]) {
            differ += 1;
            if (!first_at) first_at = i;
        }
    }
    const size_t first = first_at.value_or(0) & ~size_t(3);
    const bool transient = vicious_gpu_regions_in_execute_read(size_t(address), size_t(size)) != 0;
    add(transient ? DIFFERENT_TRANSIENT : DIFFERENT_ELSEWHERE, 1);
    add(DIFFERENT_OFF_256, on_256(address) ? 0 : 1);
    add(DIFFERENT_BYTES, differ);
    if (!said(size, transient)) return;
    const auto dwords = [&](std::span<const uint8_t> bytes) {
        std::string out;
        size_t taken = 0;
        for (size_t at = first; at + 4 <= bytes.size() && taken < 4; at += 4, ++taken) {
            const uint32_t d = uint32_t(bytes[at]) | uint32_t(bytes[at + 1]) << 8 | uint32_t(bytes[at + 2]) << 16 |
                               uint32_t(bytes[at + 3]) << 24;
            if (!out.empty()) out += ' ';
            out += std::format("{:08x}", d);
        }
        return out;
    };
    const double ago_ms = std::chrono::duration<double>(Clock::now() - when).count() * 1e3;
    logf(Level::Warn, TARGET,
         "table constants: those read in the heap view changed between their list's submission and its run: {:#x}+{:#x} "
         "({} 256 bytes; {}), named by a bind of pipeline {:#x}; {} bytes differ, from +{:#x}: {} at the submission, {} "
         "now; submitted in frame {}, {:.1f} ms ago, now frame {}",
         address, size, on_256(address) ? "on" : "off",
         mirror::regions_describe(mirror::regions_base_of(size_t(address))), pipeline, differ, first, dwords(then),
         dwords(now), frame, ago_ms, mirror::frame_current());
}

// A buffer emptied at a list's reset, or let go when it grew past KEEP_BYTES.
template <class T>
void reuse_vec(std::vector<T>& v) {
    if (v.capacity() > KEEP_BYTES / sizeof(T)) {
        std::vector<T>().swap(v);
    } else {
        v.clear();
    }
}

}  // namespace

void Held::note(uint64_t address, uint32_t size, size_t pipeline) {
    if (size != 0 && !taken_ && seen_.insert({address, size}).second) ranges_.push_back(Range{address, size, pipeline});
}

std::pair<uint64_t, uint64_t> Held::span() const {
    uint64_t from = UINT64_MAX, to = 0;
    for (const auto& r : ranges_) {
        from = std::min(from, r.address);
        to = std::max(to, r.address + uint64_t(r.size));
    }
    return {from, to};
}

void Held::take() {
    if (ranges_.empty() || taken_) return;
    taken_ = std::pair{mirror::frame_current(), Clock::now()};
    bytes_.clear();
    const auto [from, to] = span();
    const mirror::WatchReading held = readable(from, to);
    if (!held) return;
    // Title memory that views show whole and that stays mapped while `held` lives.
    for (const auto& r : ranges_) append(bytes_, r.address, r.size);
}

void Held::compare() {
    if (!taken_) return;
    const auto [frame, when] = *taken_;
    taken_.reset();
    const auto [from, to] = span();
    mirror::WatchReading held = bytes_.empty() ? mirror::WatchReading(0) : readable(from, to);
    if (!held) {
        add(NOT_READ, ranges_.size());
    } else {
        add(COMPARED, ranges_.size());
        size_t offset = 0;
        bool any = false;
        std::vector<uint8_t> now;
        for (const auto& r : ranges_) {
            const std::span<const uint8_t> then(bytes_.data() + offset, r.size);
            offset += r.size;
            now.clear();
            // As in take, while `held` lives.
            append(now, r.address, r.size);
            if (std::equal(then.begin(), then.end(), now.begin(), now.end())) continue;
            any = true;
            differs(r.address, r.size, r.pipeline, then, now, frame, when);
        }
        if (any) {
            add(LISTS, 1);
            if (last_frame_.exchange(frame, RELAXED) != frame) add(FRAMES, 1);
        }
    }
    held = mirror::WatchReading(0);
    ranges_.clear();
    seen_.clear();
    bytes_.clear();
}

void Held::reuse() {
    reuse_vec(ranges_);
    if (seen_.bucket_count() > KEEP_BYTES / sizeof(std::pair<uint64_t, uint32_t>)) {
        decltype(seen_)().swap(seen_);
    } else {
        seen_.clear();
    }
    reuse_vec(bytes_);
    taken_.reset();
}

void constcheck_read_past(ConstPlace place, uint64_t address, uint32_t size, uint32_t end, uint32_t computed,
                          ProgramName program, void* ctx) {
    past_[0].fetch_add(1, RELAXED);
    const bool past = end > size;
    const bool past_room = uint64_t(end) > ((uint64_t(size) + 255) & ~uint64_t(255));
    past_[1].fetch_add(past ? 1 : 0, RELAXED);
    past_[2].fetch_add(past_room ? 1 : 0, RELAXED);
    past_[3].fetch_add(computed != 0 ? 1 : 0, RELAXED);
    if (!past && computed == 0) return;
    const size_t which = past ? 0 : 1;
    {
        std::lock_guard g(past_said_lock_[which]);
        auto& s = past_said_[which];
        if (s.size() >= PAST_SAID_MOST[which] || std::find(s.begin(), s.end(), place) != s.end()) return;
        s.push_back(place);
    }
    if (!enabled(Level::Debug, TARGET)) return;
    logf(Level::Debug, TARGET,
         "table constants: a stage reads them in the heap view at offsets that can pass their size: program {} table "
         "s{}+{}, {} bytes at {:#x} ({} 256 bytes), read to byte {} at fixed offsets{}, {} reads at offsets the code "
         "computes",
         program(ctx), unsigned(place.slot), place.dword, size, address, on_256(address) ? "on" : "off", end,
         past_room ? " (past the room on 256 bytes)"
         : past    ? " (past the size)"
                   : "",
         computed);
}

void constcheck_line(double frames) {
    uint64_t c[8];
    for (size_t i = 0; i < 8; ++i) c[i] = counts_[i].exchange(0, RELAXED);
    const auto f = [&](size_t i) { return double(c[i]) / frames; };
    std::vector<SizeCount> sizes;
    {
        std::lock_guard g(sizes_lock_);
        sizes = sizes_;
    }
    std::stable_sort(sizes.begin(), sizes.end(), [](const SizeCount& a, const SizeCount& b) { return a.n > b.n; });
    std::string by_size;
    for (size_t i = 0; i < sizes.size() && i < 16; ++i) {
        if (!by_size.empty()) by_size += ", ";
        by_size += std::format("{} of {} bytes {}", sizes[i].n, sizes[i].size,
                               sizes[i].transient ? "in the transient pool" : "elsewhere");
    }
    logf(Level::Debug, TARGET,
         "  constants read in the heap view, their bytes at the list's submission against those when it has run, per "
         "frame: {:.0f} ranges compared, {:.0f} not read; {:.2f} differ in the transient pool, {:.2f} elsewhere ({:.2f} "
         "of both off 256 bytes, {:.0f} bytes); {:.2f} lists with one; since the last line {} frames with such a list; "
         "ranges that differ since the start, by size: {}",
         f(COMPARED), f(NOT_READ), f(DIFFERENT_TRANSIENT), f(DIFFERENT_ELSEWHERE), f(DIFFERENT_OFF_256),
         f(DIFFERENT_BYTES), f(LISTS), c[FRAMES], by_size.empty() ? std::string("none") : by_size);
    double p[4];
    for (size_t i = 0; i < 4; ++i) p[i] = double(past_[i].exchange(0, RELAXED)) / frames;
    size_t said_past, said_computed;
    {
        std::lock_guard g(past_said_lock_[0]);
        said_past = past_said_[0].size();
    }
    {
        std::lock_guard g(past_said_lock_[1]);
        said_computed = past_said_[1].size();
    }
    logf(Level::Debug, TARGET,
         "  constant views in the heap view that binds' stages read, per frame: {:.0f}; read at fixed offsets past "
         "their size {:.1f}, {:.1f} of them past their room on 256 bytes; read at offsets the code computes {:.1f}; "
         "places said since the start: {} read past their size, {} read at computed offsets only",
         p[0], p[1], p[2], p[3], said_past, said_computed);
}

}  // namespace vicious::gpu::pipeline

using namespace vicious::gpu::pipeline;

extern "C" {

void vicious_gpu_constcheck_held_note(void** held, uint64_t address, uint32_t size, size_t pipeline) {
    if (!held) return;
    if (!*held) {
        // Nothing to keep for a bind that names no bytes.
        if (size == 0) return;
        *held = new Held();
    }
    static_cast<Held*>(*held)->note(address, size, pipeline);
}

void vicious_gpu_constcheck_held_take(void* held) {
    if (held) static_cast<Held*>(held)->take();
}

void vicious_gpu_constcheck_held_compare(void* held) {
    if (held) static_cast<Held*>(held)->compare();
}

void vicious_gpu_constcheck_held_reuse(void* held) {
    if (held) static_cast<Held*>(held)->reuse();
}

void vicious_gpu_constcheck_held_drop(void* held) { delete static_cast<Held*>(held); }

void vicious_gpu_constcheck_line(double frames) { constcheck_line(frames); }

}  // extern "C"

#endif  // VICIOUS_DIAGNOSTICS

// What the files of the title-memory mirror (cpp/gpu/mirror/, roadmap 6.4 +
// 6.5) share: the log and switch helpers, the small guards over the stall,
// timing and view-hold notes, the enums whose numbers cross the C exports
// or index the modules' tables, and the functions one file
// gives the others. shadow.h adds the copies' types on top of this.
#pragma once

#include <windows.h>

#include <d3d12.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <format>
#include <memory>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "bridge/gpumem.h"
#include "bridge/gpumirror.h"
#include "bridge/gpupresent.h"
#include "bridge/gpuqueue.h"
#include "bridge/gpustall.h"
#include "bridge/simd.h"
#include "core/calltimes.h"
#include "gpu/common.h"

namespace vicious::gpu::mirror {

using vicious::gpu::enabled;
using vicious::gpu::env;
using vicious::gpu::env_set;
using vicious::gpu::Level;
using vicious::gpu::log;
using vicious::gpu::logf;

using Range = std::pair<size_t, size_t>;

// writers.cpp DEPTH: the frames of a writer's chain kept.
constexpr size_t WRITERS_DEPTH = VICIOUS_GPU_WRITERS_DEPTH;
// The write watch's page (64 KiB) and the views at which a range counts as
// mapped through many.
constexpr size_t WATCH_PAGE = 64 << 10;
constexpr size_t WATCH_MANY_VIEWS = 64;
// A large piece (pieces.cpp's sections; memory's by-address sections).
constexpr uint64_t PIECES_LARGE = uint64_t(256) << 20;
// hoststall's role of the ahead worker (C_AHEAD_WORKER).
constexpr uint8_t HOSTSTALL_AHEAD_WORKER = 7;

// How a copy or fill step's first read of title memory went (safecopy.cpp
// how::*); HOW_N kinds counted.
constexpr uint8_t HOW_VIEWS = 0, HOW_GUARDS = 1, HOW_CARD = 2, HOW_TITLE_DST = 3, HOW_NOT_SHOWN = 4, HOW_CHANGING = 5,
                  HOW_FAULTED = 6, HOW_HEAPS = 7, HOW_NONE = 8;
constexpr size_t HOW_N = 9;

// Raises a to v when v is larger; the value before (C++26's fetch_max).
inline uint64_t atomic_raise(std::atomic<uint64_t>& a, uint64_t v,
                             std::memory_order order = std::memory_order_relaxed) {
    uint64_t was = a.load(std::memory_order_relaxed);
    while (was < v && !a.compare_exchange_weak(was, v, order, std::memory_order_relaxed)) {
    }
    return was;
}

// ---- the host and the frame ----

inline ID3D12Device* host_device() { return static_cast<ID3D12Device*>(vicious_gpu_host_device()); }
inline uint64_t frame_current() {
    return std::atomic_ref<uint64_t>(vicious_gpu_frame_count).load(std::memory_order_relaxed);
}
inline void on_exit(void (*f)()) { vicious_gpu_on_exit(f); }

// Where the title, the submit thread and the card are, read at once.
struct Progress {
    uint64_t frame = 0;                // frames the title's submit thread has begun
    uint64_t finished = 0;             // submissions the card has finished
    uint64_t run = 0, handed = 0;      // queue calls the submit thread has run, was handed
    uint64_t started = 0;              // submissions started

    // (each read no sooner than what it is compared with, so that a wait can
    // only come out longer than it must)
    static Progress now() {
        Progress p;
        p.frame = frame_current();
        p.finished = vicious_gpu_finished();
        uint64_t handed[2];
        vicious_gpu_queue_handed(handed);
        p.run = handed[0];
        p.handed = handed[1];
        p.started = vicious_gpu_started();
        return p;
    }
};

// Whether every list that can name a thing let go in frame `frame` has run:
// FRAMES frames begun since (the title has handed all of them over), those
// calls run by the submit thread, and the submissions started by then
// finished by the card.
class LastUse {
public:
    static constexpr uint64_t FRAMES = 3;

    explicit LastUse(uint64_t frame) : frame_(frame) {}
    uint64_t frame() const { return frame_; }

    bool over(const Progress& p) {
        if (step_ == Step::Frames) {
            if (p.frame < frame_ + FRAMES) return false;
            mark_ = p.handed;
            step_ = Step::Handed;
        }
        if (step_ == Step::Handed) {
            if (p.run < mark_) return false;
            mark_ = p.started;
            step_ = Step::Card;
        }
        return p.finished >= mark_;
    }

private:
    enum class Step : uint8_t { Frames, Handed, Card };
    uint64_t frame_;
    uint64_t mark_ = 0;
    Step step_ = Step::Frames;
};

// A text a call writes through a sink, as a string.
template <typename F>
std::string sink_to_string(F&& f) {
    std::string out;
    vicious_gpu_text_sink sink = [](void* ctx, const uint8_t* text, size_t len) {
        static_cast<std::string*>(ctx)->append(reinterpret_cast<const char*>(text), len);
    };
    f(sink, static_cast<void*>(&out));
    return out;
}

// ---- stall notes (stall.cpp: what a thread waits in, for the stall report) ----

enum class Doing : uint32_t {
    Nothing = 0,
    Idle,
    GuardsLock,
    JournalLock,
    ReadingWait,
    ChangeWait,
    Handler,
    CardWait,
    LineWait,
    WideWait,
    PipelineWait,
    PipelineMake,
};

// Notes what the thread does while it lives (and, with the profiler
// connected, a zone named after it); the note before comes back after.
class StallNote {
public:
    StallNote(Doing what, uint64_t arg)
#ifdef VICIOUS_TRACY
        : zone_(location(what))
#endif
    {
        noted_ = vicious_gpu_stall_doing(uint32_t(what), arg, before_) != 0;
        // The call times (VICIOUS_CALL_TIMES): our handler of a guarded write
        // is a call of its own, a wait is a wait, idling and making a
        // pipeline are neither.
        if (core::calltimes::on()) {
            if (what == Doing::Handler)
                call_.emplace(core::calltimes::Group::GuardFault);
            else if (what != Doing::Nothing && what != Doing::Idle && what != Doing::PipelineMake)
                waiting_.emplace();
        }
    }
    ~StallNote() {
        if (noted_) vicious_gpu_stall_undo(before_);
    }
    StallNote(const StallNote&) = delete;
    StallNote& operator=(const StallNote&) = delete;

private:
    std::optional<core::calltimes::Call> call_;
    std::optional<core::calltimes::Waiting> waiting_;
#ifdef VICIOUS_TRACY
    static const vicious_tracy_location_t* location(Doing what) {
        static const vicious_tracy_location_t at[] = {
            {"stall: nothing", "stall", __FILE__, __LINE__, 0},
            {"stall: idle", "stall", __FILE__, __LINE__, 0},
            {"stall: guards lock", "stall", __FILE__, __LINE__, 0},
            {"stall: journal lock", "stall", __FILE__, __LINE__, 0},
            {"stall: reading wait", "stall", __FILE__, __LINE__, 0},
            {"stall: change wait", "stall", __FILE__, __LINE__, 0},
            {"stall: handler", "stall", __FILE__, __LINE__, 0},
            {"stall: card wait", "stall", __FILE__, __LINE__, 0},
            {"stall: line wait", "stall", __FILE__, __LINE__, 0},
            {"stall: wide wait", "stall", __FILE__, __LINE__, 0},
            {"stall: pipeline wait", "stall", __FILE__, __LINE__, 0},
            {"stall: pipeline make", "stall", __FILE__, __LINE__, 0},
        };
        size_t i = size_t(what);
        return i < std::size(at) ? &at[i] : nullptr;
    }
    ::vicious::gpu::Zone zone_;
#endif
    uint64_t before_[3] = {};
    bool noted_ = false;
};

// The watch's lock `which` (0 guards, 1 journal) was taken (stall.cpp took).
inline void stall_took(size_t which) { vicious_gpu_stall_took(uint32_t(which)); }

// ---- VICIOUS_SUBMIT_SPLIT's timed sites ----

constexpr uint32_t VQ_TITLE = 0, VQ_WATCH_IS_VIEW = 1, VQ_WATCH_UNCOMMITTED_END = 2, VQ_WATCH_ACCESSIBLE = 3,
                   VQ_WATCH_WRITABLE = 4, VQ_HOST_READ_SPARSE = 5, VQ_XMEM_FAULT = 6;

class VqTimer {
public:
    explicit VqTimer(uint32_t site) : site_(site), began_(vicious_gpu_split_vq_begin()) {}
    ~VqTimer() {
        if (began_) vicious_gpu_split_vq_end(site_, began_, 0, 0);
    }
    VqTimer(const VqTimer&) = delete;
    VqTimer& operator=(const VqTimer&) = delete;

private:
    uint32_t site_;
    uint64_t began_;
};

// ---- askwhy (diagnostics: why copies are asked for) ----

// askwhy.cpp: VICIOUS_ASK_WHY=1 (diagnostics builds; false in others); what
// the refresh unit open on this thread did; a unit opened (hostbatch.cpp);
// the frame lines. askwhy_end is shadow.h's.
bool askwhy_switch();
inline bool askwhy_on() {
    static const bool on = askwhy_switch();
    return on;
}
void askwhy_busy(uint64_t bytes);
void askwhy_finals(uint64_t bytes);
void askwhy_asked(uint64_t first, uint64_t last, uint64_t us);
void askwhy_said(uint64_t bytes);
void askwhy_whole(uint64_t bytes);
void askwhy_begin();
void askwhy_report(double frames);

// ---- finals (final ranges: taken once per generation) ----

inline bool finals_touches(size_t from, size_t to) { return vicious_gpu_finals_touches(from, to) != 0; }
enum class FinalsPath : uint8_t { Refresh = 0, BySize = 1 };

// A copy's refresh of the final ranges in [from, to) (finals::refresh):
// once(a, b) copies each part the copy does not hold at its generation and
// gives the bytes copied; plain gets the parts outside final ranges, copied
// the sum. False (nothing done) when no final range meets the range. held:
// the copy's HeldRef.
template <typename H, typename F>
bool finals_refresh(const H& held, size_t from, size_t to, FinalsPath path, F&& once, std::vector<Range>& plain,
                    size_t& copied) {
    using C = std::remove_reference_t<F>;
    plain.clear();
    copied = 0;
    return vicious_gpu_finals_refresh(
               held.get(), from, to, uint8_t(path),
               [](void* ctx, size_t a, size_t b) -> size_t { return (*static_cast<C*>(ctx))(a, b); },
               const_cast<void*>(static_cast<const void*>(std::addressof(once))),
               [](void* ctx, size_t a, size_t b) { static_cast<std::vector<Range>*>(ctx)->emplace_back(a, b); },
               &plain, &copied) != 0;
}

// ---- copystat (diagnostics; copystat::C's order) ----

enum class CopyStat : uint32_t {
    Submissions, Copies, CopyBytes, Refreshes, RefreshBytes, Skipped, SkippedBytes, Runs, RunUs, Queries, QueryUs,
    MoveUs, Unmapped, Watches, WatchUs, Checked, Unchanged, Fallbacks, GuardFaults, Frames, RecordCalls, RecordNs,
    PipelineWaitUs, DynamicAsked, DynamicRefused, DynamicNs, NoteNs, GpuWrites, SnapshotUs, BackCompared, SparseUs,
    GuardUs, WholeBytes, BackSubmissions, PaceWaits, PaceUs, UntilRecordUs, UntilSubmitUs, TailUs, ResetNs,
    BackScanUs, BackDiffer, BackSyncUs, GpuWritesLeftOut, GpuWritesLeftOutBytes, WaitChecks, WaitCheckNs,
    HostLists, HostListNs, HostListsNotRun, HostListsOver, PartsTogether, WholeUs, CardUnder2, Card2To8, Card8To32,
    CardOver32, CardUnder2Us, Card2To8Us, Card8To32Us, CardOver32Us, NothingBack, NothingBackUs, WaitsForGroups,
    WaitsForBuffers, IndirectBounded, TimedGroups, TimedOutsideUs, TimedOutsideFirstUs, UntimedCommands,
};
constexpr size_t COPY_STATS = 70;
static_assert(size_t(CopyStat::UntimedCommands) + 1 == COPY_STATS);

void copystat_add(CopyStat c, uint64_t n);
void copystat_whole(size_t src, size_t len, uint64_t us);

// ---- vmcalls (the memory-map calls the mirror makes, timed by kind and phase) ----

enum class Vm : uint32_t {
    Watch = 0,
    WatchFailed,
    Protect,
    Query,
    Read,
    Write,
    Map,
    Unmap,
    Split,
    SplitFailed,
    ReadInPlace,
};

enum class Phase : uint32_t {
    Outside = 0,
    Begin,
    AskOnce,
    Refresh,
    Snapshot,
    CardBefore,
    Card,
    Back,
    HeapPass,
    RelayWait,
    RelayLand,
    RefreshOne,
    RefreshSmall,
    RefreshWide,
    Steps,
    Declare,
};

void vm_count(Vm kind, uint64_t us);
uint64_t vm_clock();
void vm_count_since(Vm kind, uint64_t started);
uint64_t vm_micros_since(uint64_t started);
void vm_spared();
void vm_aliases_released(size_t opened);
uint8_t vm_enter(Phase p);
void vm_back(uint8_t was);

// A remap of len bytes under way (counted and timed while it lives).
class Remapped {
public:
    explicit Remapped(size_t len);
    ~Remapped();
    Remapped(const Remapped&) = delete;
    Remapped& operator=(const Remapped&) = delete;

private:
    uint64_t started = 0;
};

// ---- writers (who wrote a watched page: the title's chains) ----

bool writers_observing();
void writers_title_chain(uint64_t out[WRITERS_DEPTH], size_t frames_asked);
std::string writers_chain_text(const uint64_t chain[WRITERS_DEPTH]);
void writers_fault(const CONTEXT* context, size_t at);
void writers_view(bool compute, uint32_t slot, uint64_t address, bool sizeless);
size_t writers_module_of(size_t address);
void writers_report();

// ---- safecopy (copies that survive a page going away under them) ----

void safecopy_not_in_place(size_t why, size_t len);
void safecopy_step_begin();
void safecopy_step_end();
uint8_t safecopy_step_how();
void safecopy_step_read(uint8_t how);
bool safecopy_copy_known(const uint8_t* src, uint8_t* dst, size_t len);
bool safecopy_read(const uint8_t* src, uint8_t* dst, size_t len);
// The kernel read the range whole: no block of it is noted as missing.
void safecopy_there(const uint8_t* src, size_t len);
void safecopy_count_step(size_t from, uint8_t how, size_t len);
void safecopy_steps_line(double frames);

// ---- regions (the title's reservations and what each is for) ----

enum class RegionWhy : uint8_t { First = 0, Written, Unwatched, BySize, Final };
enum class RegionRefused : uint8_t {
    RectList = 0,
    Readback,
    BottomOfPipe,
    Constants,
    TitleCopy,
    Window,
    WindowPart,
    WindowBefore,
    CopyPart,
};

struct MappedPage {
    size_t at;
    std::array<size_t, 2> page;
};
struct PoolTexture {
    size_t start, end;
    uint64_t host;
};
struct PoolResource {
    uint32_t kind;
    size_t start, end;
    uint64_t host;
};

inline std::string resource_kind_name(uint32_t kind) {
    return sink_to_string([&](vicious_gpu_text_sink sink, void* ctx) { vicious_gpu_resource_kind_name(kind, sink, ctx); });
}

bool regions_in_wc_heap(size_t at, size_t len);
bool regions_meets_wc_heap(size_t at, size_t len);
std::vector<std::pair<size_t, size_t>> regions_wc_heap_parts(size_t from, size_t to);
bool regions_in_coherent(size_t at, size_t len);
bool regions_in_committed_heap(size_t at, size_t len);
bool regions_owned(size_t at, size_t len);
// How much of the bytes the GPU owns, in one look: regions_owned is `All`,
// regions_touches_owned all but `None`.
enum class Owned : uint8_t { None, Some, All };
Owned regions_owned_of(size_t at, size_t len);
bool regions_touches_taken(size_t at, size_t len);
bool regions_in_taken(size_t at, size_t len);
std::vector<size_t> regions_taken_meeting(size_t at, size_t len);
bool regions_take(size_t start, size_t len);
bool regions_untake(size_t start);
std::array<uint64_t, 2> regions_taken_now();
std::optional<std::vector<MappedPage>> regions_pool_pages(size_t from, size_t to);
void regions_log_pool(const std::vector<PoolTexture>& textures, const std::vector<PoolResource>& all);
size_t regions_base_of(size_t address);
std::string regions_describe(size_t base);
void regions_refreshed(size_t from, size_t len, uint64_t us);
void regions_read(size_t from, size_t to);
void regions_why(size_t from, size_t to, RegionWhy why);
void regions_asked(size_t from, uint64_t us);
bool regions_in_graphics_heap(size_t at, size_t end);
void regions_read_any(size_t from, size_t len);
void regions_compared(size_t from, size_t len, size_t written);
void regions_kept(size_t from, size_t len);
void regions_unbacked(size_t from, size_t len);
void regions_into(size_t to, size_t len);
void regions_refused(RegionRefused kind, size_t at, size_t len);
void regions_window_over_taken(size_t at, size_t len, size_t start, size_t bytes, std::string_view file,
                               uint32_t line);
void regions_stale_read(size_t at, size_t len, std::string_view file, uint32_t line);
void regions_log(double frames);

// ---- watch (the write watch over title memory) ----

class WatchReading;
class WatchRemapping;
class WatchWriting;

void watch_ask_ahead(std::span<const Range> ranges);
void watch_ask_ahead_done();
// Whether a submission's one asking stands: the ask ahead would do nothing then.
bool watch_kept();
void watch_ask_once(std::span<const Range> ranges);
void watch_ask_once_end();
void watch_wrote(size_t at, size_t len);
void watch_pond(size_t at, size_t len);
void watch_pond_gone(size_t at);
std::optional<uint64_t> watch_asked(size_t start, size_t end, std::vector<std::pair<size_t, uint64_t>>& out);
// `anew`: asked now, though a submission's one asking stands (that one is from before).
std::optional<uint64_t> watch_writes(size_t start, size_t end, std::vector<std::pair<size_t, uint64_t>>& out,
                                     bool anew = false);
void watch_views_mapped(size_t at, size_t len);
uint8_t watch_read_only_why(size_t at, size_t len);
void watch_opening(std::span<const Range> ranges);
WatchWriting watch_writing(size_t at, size_t len);
void watch_write_told(size_t at, size_t len);
void watch_our_write_raw(size_t at, size_t len, void (*write)(void*), void* ctx);
void watch_kernel_write_begins(size_t at, size_t len);
void watch_kernel_wrote(size_t at, size_t len);
void watch_view_short(uint32_t why, size_t n);
void watch_view_call(bool map, size_t pages, size_t alive);
void watch_view_cut(size_t again);
WatchRemapping watch_remapping(size_t at, size_t len);
void watch_remapping_end(uint64_t id, int64_t since);
WatchReading watch_reading(size_t at, size_t len);
WatchReading watch_reading_now(size_t at, size_t len);
uint64_t watch_changes_over();
bool watch_change_met(size_t at, size_t len, uint64_t over);
void watch_reading_end(uint64_t id);
void watch_remapped(size_t at, size_t len);
void watch_view_again(size_t at, size_t len);
void watch_observe(size_t start, size_t end);
void watch_locks_state(bool& guards_held, bool& journal_held, std::string& text);
void watch_calls_report(double frames);
uint64_t watch_views_alive();
std::array<uint64_t, 3> watch_aliases();

// A range the watch is reading (no remap may cut it meanwhile); the id is
// handed back when it goes. 0: nothing held.
class WatchReading {
public:
    explicit WatchReading(uint64_t id) : id_(id) {}
    WatchReading(WatchReading&& o) noexcept : id_(std::exchange(o.id_, 0)) {}
    WatchReading& operator=(WatchReading&& o) noexcept {
        if (this != &o) {
            if (id_) watch_reading_end(id_);
            id_ = std::exchange(o.id_, 0);
        }
        return *this;
    }
    WatchReading(const WatchReading&) = delete;
    WatchReading& operator=(const WatchReading&) = delete;
    ~WatchReading() {
        if (id_) watch_reading_end(id_);
    }
    explicit operator bool() const { return id_ != 0; }
    uint64_t release() { return std::exchange(id_, 0); }

private:
    uint64_t id_;
};

// A remap under way over a range (readers wait for it), with when it began.
class WatchRemapping {
public:
    WatchRemapping(uint64_t id, int64_t since) : id_(id), since_(since) {}
    WatchRemapping(WatchRemapping&& o) noexcept : id_(std::exchange(o.id_, 0)), since_(o.since_) {}
    WatchRemapping& operator=(WatchRemapping&& o) noexcept {
        if (this != &o) {
            if (id_) watch_remapping_end(id_, since_);
            id_ = std::exchange(o.id_, 0);
            since_ = o.since_;
        }
        return *this;
    }
    WatchRemapping(const WatchRemapping&) = delete;
    WatchRemapping& operator=(const WatchRemapping&) = delete;
    ~WatchRemapping() {
        if (id_) watch_remapping_end(id_, since_);
    }
    void release(uint64_t& id, int64_t& since) {
        id = std::exchange(id_, 0);
        since = since_;
    }

private:
    uint64_t id_;
    int64_t since_;
};

// A write of ours into title memory under way: the watch's consumers are
// told once it is in (when this goes).
class WatchWriting {
public:
    WatchWriting(size_t at, size_t len) : at_(at), len_(len), live_(true) {}
    WatchWriting(WatchWriting&& o) noexcept : at_(o.at_), len_(o.len_), live_(std::exchange(o.live_, false)) {}
    WatchWriting& operator=(WatchWriting&& o) noexcept {
        if (this != &o) {
            if (live_) watch_write_told(at_, len_);
            at_ = o.at_;
            len_ = o.len_;
            live_ = std::exchange(o.live_, false);
        }
        return *this;
    }
    WatchWriting(const WatchWriting&) = delete;
    WatchWriting& operator=(const WatchWriting&) = delete;
    ~WatchWriting() {
        if (live_) watch_write_told(at_, len_);
    }

private:
    size_t at_, len_;
    bool live_;
};

// Runs write (our write into title memory at [at, at + len)) with the
// watch's guards open over the range, then tells its consumers.
template <typename F>
void watch_our_write(size_t at, size_t len, F&& write) {
    using W = std::remove_reference_t<F>;
    watch_our_write_raw(
        at, len, [](void* ctx) { (*static_cast<W*>(ctx))(); },
        const_cast<void*>(static_cast<const void*>(std::addressof(write))));
}

// ---- titlemem (reads and writes of title memory that survive a fault) ----

bool read_title(const uint8_t* src, uint8_t* dst, size_t len);
bool read_into(const uint8_t* src, uint8_t* dst, size_t len, std::string_view file, uint32_t line);
void copy_mapped(uint8_t* dst, const uint8_t* src, size_t len, bool title_dst, std::string_view file, uint32_t line);
// What could not be written, as (title address, bytes) in order, goes into
// `left`.
void write_mapped(uint8_t* dst, const uint8_t* src, size_t len,
                  std::vector<std::pair<size_t, size_t>>* left = nullptr);

// ---- heapfeed (the descriptor heap's feed) ----

void heapfeed_layer_wrote(size_t at, size_t len);

}  // namespace vicious::gpu::mirror

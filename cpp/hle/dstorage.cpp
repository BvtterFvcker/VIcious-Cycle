// The console's DirectStorage (`XCRDAPI.dll`): a factory that opens files
// and creates request queues and status arrays the title polls. Its
// interfaces have grown since 2020 (new interface ids, new slots); the
// slots here are the ones the title calls, read from its call sites
// (IDStorageFactoryX2, IDStorageQueueX, IDStorageStatusArrayX,
// IDStorageFileX). Slots nobody has needed yet log their offset.
//
// Submitted requests of every queue run on one pool of workers, as the
// console's hardware runs them: in parallel, started in queue order, queues
// served by weighted round robin over their priorities (about 10x per
// level, counted in bytes), with at most the staging buffer's worth of
// compressed source in flight. Each request reads its source (a file or
// memory), inflates zlib data and/or unpacks BCPack data, and writes the
// destination, an address (a request whose destination is physical pages
// fails). Completion is what stays in order: a status entry is written
// once every request enqueued before it on its queue has finished, with the
// first failure (in queue order) since the previous status entry, or
// success.
//
// A BCPack request from a file is served from the decoded-result store
// (dstore.cpp) when it holds the same request's bytes, and its decoded
// bytes are kept there when not; every other request is decoded.
// Diagnostics builds count the requests and their time (the stats below).
#include "hle/dstorage.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <tuple>
#include <utility>
#include <unordered_map>
#include <variant>

#include "bridge/formats.h"
#include "bridge/gpumips.h"
#include "hle/common.h"
#include "hle/gpuside.h"
#include "hle/placement.h"
#include "hle/readwarm.h"
#include "hle/registry.h"
#include "hle/threadname.h"
#include "hle/xgameruntime.h"
#include "hle/zlib.h"

namespace vicious::hle::dstorage {
namespace {

constexpr std::string_view kTarget = "dstorage";

// The factory interface the title asks for (IDStorageFactoryX2).
constexpr Guid kFactory{0x62959d11, 0xd45f, 0x4884, {0xa0, 0xa3, 0xf7, 0x86, 0x2e, 0xa2, 0x43, 0xae}};
constexpr HRESULT kPending = int32_t(0x8000000Au);
constexpr HRESULT kNoInterface = int32_t(0x80004002u);
// HRESULT_FROM_WIN32(ERROR_HANDLE_EOF): the source ends early.
constexpr HRESULT kEndOfFile = int32_t(0x80070026u);
// HRESULT_FROM_WIN32(ERROR_INVALID_DATA): a bad compressed stream.
constexpr HRESULT kInvalidData = int32_t(0x8007000Du);

HRESULT from_win32(DWORD error) { return int32_t(0x80070000u | (error & 0xFFFF)); }

template <class F>
const void* m(F* f) {
    return reinterpret_cast<const void*>(f);
}

std::string iid_text(const Guid* iid) { return as_quoted(iid ? guid_text(*iid) : "null"); }

std::string text(const char* name) { return name ? narrow(name) : std::string(); }

bool diagnostics() {
    static const bool on = vicious_hle_diagnostics() != 0;
    return on;
}

// ---- the stall watcher (VICIOUS_STALL_STACKS) -------------------------------

bool stall_on() { return gpu::stalls_on(); }

void stamp(std::atomic<uint64_t>& at) {
    if (stall_on()) at.store(std::max<uint64_t>(vicious_gpu_stallstacks_now_ms(), 1), std::memory_order_relaxed);
}

// When requests were last submitted and last finished (the watcher's clock,
// ms; kept with VICIOUS_STALL_STACKS).
std::atomic<uint64_t> g_last_submit{0}, g_last_finish{0};

// When a request or status entry was submitted: its instant in diagnostics
// builds; else, with VICIOUS_STALL_STACKS, the watcher's clock (0 otherwise).
struct Stamp {
    std::chrono::steady_clock::time_point at{};
    uint64_t ms = 0;

    static Stamp now() {
        Stamp s;
        if (diagnostics())
            s.at = std::chrono::steady_clock::now();
        else if (stall_on())
            s.ms = std::max<uint64_t>(vicious_gpu_stallstacks_now_ms(), 1);
        return s;
    }
    // Milliseconds since, if kept.
    std::optional<uint64_t> ms_ago() const {
        if (diagnostics())
            return uint64_t(
                std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - at).count());
        if (ms == 0) return std::nullopt;
        const uint64_t now = vicious_gpu_stallstacks_now_ms();
        return now > ms ? now - ms : 0;
    }
    uint64_t us_ago() const {
        return uint64_t(
            std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - at).count());
    }
};

// ---- diagnostics: what the requests are and where their time goes ----------
//
// Printed with the GPU side's report every five seconds: requests by kind
// (zlib, BCPack by BC format, both, plain) with their destination bytes,
// destination sizes, the sources (file or memory), each request's time by
// phase (exclusive: the phase a stretch is in when it ends is charged it
// alone), the waits (in the queue before a worker takes the request; from
// the title's Submit to the status entry it polls), the queue's depth, the
// staging refusals and the decoded-result store's counts. Other builds make
// the same calls, which do nothing.
namespace stats {

constexpr std::string_view kTarget = "dstorage_stats";

// Where a worker's time goes while it runs a request: reading the source,
// inflating, BCPack, writing the destination (everything around the decode
// it runs), and the store (looking up, reading, copying a result for it).
enum Phase : int { kRead, kInflate, kUnpack, kWrite, kStore, kPhases };
// How a request was served: read or copied, decoded, from the store, or
// failed (counted, not timed).
enum Served : int { kPlain, kDecoded, kStored, kFailed };

constexpr size_t kServed = 3;
// Kinds: plain, zlib, BCPack by BC format (2 + format), zlib then BCPack
// (18 + format).
constexpr size_t kKinds = 34;
// Destination sizes: up to 4 KiB, 16, 64, 256 KiB, 1, 4, 16 MiB, more.
constexpr size_t kSizes = 8;

using Count = std::atomic<uint64_t>;
Count g_requests[kKinds], g_bytes[kKinds], g_by_size[kSizes], g_sources[2], g_failed, g_served_n[kServed],
    g_served_bytes[kServed], g_phase_ns[kServed][kPhases], g_refused, g_depth;
// Microseconds: each request's wait in the queue, each status entry's from
// its Submit.
std::mutex g_lists;
std::vector<uint32_t> g_queue_us, g_status_us;
std::mutex g_since_lock;
std::optional<std::chrono::steady_clock::time_point> g_since;

// The phase this worker is in and since when, and the nanoseconds charged
// to each phase of its request so far.
thread_local int t_phase = -1;
thread_local std::optional<std::chrono::steady_clock::time_point> t_since;
thread_local uint64_t t_spent[kPhases] = {};

// Charges the stretch since the last boundary to the phase it was in;
// `next` is the phase from now. Returns the phase it was in.
int boundary(int next) {
    const auto now = std::chrono::steady_clock::now();
    if (t_phase >= 0 && t_since)
        t_spent[t_phase] += uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(now - *t_since).count());
    const int was = t_phase;
    t_phase = next;
    t_since = now;
    return was;
}

// Runs `f` in `phase`; a phase inside it takes its own stretch.
template <class F>
auto timed(Phase phase, F&& f) {
    if (!diagnostics()) return f();
    const int outer = boundary(phase);
    auto result = f();
    boundary(outer);
    return result;
}

void push(std::vector<uint32_t>& list, uint64_t us) {
    std::lock_guard lock(g_lists);
    list.push_back(uint32_t(std::min<uint64_t>(us, UINT32_MAX)));
}

// A worker takes a request submitted at `queued`.
void started(const Stamp& queued) {
    if (!diagnostics()) return;
    push(g_queue_us, queued.us_ago());
    std::lock_guard lock(g_since_lock);
    if (!g_since) g_since = std::chrono::steady_clock::now();
}

// A worker has run `request`.
void finished(const Request& request, Served served) {
    if (!diagnostics()) return;
    boundary(-1);
    uint64_t spent[kPhases];
    std::memcpy(spent, t_spent, sizeof spent);
    std::memset(t_spent, 0, sizeof t_spent);
    const uint64_t options = request.options;
    const size_t bc = size_t((options & kBcpack) >> 1);
    const bool zlib = (options & kZlib) != 0;
    const size_t kind = !zlib && bc == 0 ? 0 : zlib && bc == 0 ? 1 : !zlib ? 2 + bc : 18 + bc;
    const uint64_t bytes = request.destination_size;
    g_requests[kind].fetch_add(1, std::memory_order_relaxed);
    g_bytes[kind].fetch_add(bytes, std::memory_order_relaxed);
    const uint64_t x = std::max<uint64_t>(bytes > 0 ? bytes - 1 : 0, 1);
    const uint32_t bits = 63 - uint32_t(std::countl_zero(x));
    const size_t size = std::min<size_t>((bits > 10 ? bits - 10 : 0) / 2, kSizes - 1);
    g_by_size[size].fetch_add(1, std::memory_order_relaxed);
    g_sources[(options & kMemorySource) ? 1 : 0].fetch_add(1, std::memory_order_relaxed);
    if (served == kFailed) {
        g_failed.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    g_served_n[served].fetch_add(1, std::memory_order_relaxed);
    g_served_bytes[served].fetch_add(bytes, std::memory_order_relaxed);
    for (size_t p = 0; p < kPhases; ++p) g_phase_ns[served][p].fetch_add(spent[p], std::memory_order_relaxed);
}

void status_written(const Stamp& submitted) {
    if (diagnostics()) push(g_status_us, submitted.us_ago());
}

// Requests waiting for a worker after a submission.
void depth(size_t waiting) {
    if (!diagnostics()) return;
    uint64_t was = g_depth.load(std::memory_order_relaxed);
    while (waiting > was && !g_depth.compare_exchange_weak(was, waiting, std::memory_order_relaxed)) {
    }
}

// A start waited for staging space.
void refused() {
    if (diagnostics()) g_refused.fetch_add(1, std::memory_order_relaxed);
}

uint64_t take(Count& a) { return a.exchange(0, std::memory_order_relaxed); }
std::string mb(uint64_t bytes) { return fixed(double(bytes) / 1e6, 1); }

// Median, 99th percentile and worst, in ms, and how many.
std::string spread(std::vector<uint32_t>& list) {
    std::vector<uint32_t> us;
    {
        std::lock_guard lock(g_lists);
        us.swap(list);
    }
    if (us.empty()) return "none";
    std::sort(us.begin(), us.end());
    const auto at = [&](double q) { return double(us[size_t(double(us.size() - 1) * q)]) / 1e3; };
    return "median " + fixed(at(0.5), 2) + " ms, 99% " + fixed(at(0.99), 1) + ", worst " + fixed(at(1.0), 1) + " (" +
           std::to_string(us.size()) + ")";
}

// Overlapped reads: issued, their bytes and the nanoseconds from issue to
// completion, the ones read again the old way (short or failed), and the
// most in flight at once.
Count g_fetches, g_fetch_bytes, g_fetch_ns, g_fetch_again, g_fetch_most;

void fetched(uint64_t bytes, uint64_t ns, bool whole) {
    if (!diagnostics()) return;
    g_fetches.fetch_add(1, std::memory_order_relaxed);
    g_fetch_bytes.fetch_add(bytes, std::memory_order_relaxed);
    g_fetch_ns.fetch_add(ns, std::memory_order_relaxed);
    if (!whole) g_fetch_again.fetch_add(1, std::memory_order_relaxed);
}

void fetching(size_t n) {
    if (!diagnostics()) return;
    uint64_t was = g_fetch_most.load(std::memory_order_relaxed);
    while (n > was && !g_fetch_most.compare_exchange_weak(was, n, std::memory_order_relaxed)) {
    }
}

void report();

}  // namespace stats

// ---- objects ------------------------------------------------------------------

// One of our objects with state: the runtime's object header (method table
// first), a reference count, then `T`.
template <class T>
struct Instance {
    Object base;
    std::atomic<uint32_t> refs{1};
    T state;
};

template <class T>
uint32_t __stdcall add_ref_instance(Instance<T>* self) {
    return self->refs.fetch_add(1, std::memory_order_relaxed) + 1;
}

template <class T>
uint32_t __stdcall release(Instance<T>* self) {
    const uint32_t left = self->refs.fetch_sub(1, std::memory_order_acq_rel) - 1;
    if (left == 0) delete self;
    return left;
}

struct File {
    HANDLE file = INVALID_HANDLE_VALUE;
    // The same file opened again for overlapped reads (none: its reads
    // block, as before).
    HANDLE async = nullptr;
    // What the decoded-result store knows it by (none: its size and time
    // could not be read; nothing of it is stored).
    std::optional<store::FileId> id;
    // Its number in the list of pieces read (readwarm.cpp; kNone: not noted).
    uint32_t warm = readwarm::kNone;
    // The file opened again for blocking reads, one taken by each read under
    // way and given back after (VICIOUS_STORAGE_READERS); none could be
    // opened: its reads share `file`.
    mutable std::mutex readers_lock;
    mutable std::vector<HANDLE> readers;
    mutable std::atomic<bool> no_readers{false};
    File() = default;
    File(const File&) = delete;
    ~File() {
        for (const HANDLE h : readers) CloseHandle(h);
        if (async) CloseHandle(async);
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    }
};

struct StatusArray {
    std::unique_ptr<std::atomic<int32_t>[]> entries;
    uint32_t count = 0;
};

using Array = Instance<StatusArray>;

void close_lane(uint64_t id);

// A queue object: its lane in the scheduler.
struct Queue {
    uint64_t id = 0;
    Queue() = default;
    Queue(const Queue&) = delete;
    ~Queue() { close_lane(id); }
};

extern const void* const kFileMethods[8];
extern const void* const kStatusMethods[5];
extern const void* const kQueueMethods[12];

// ---- requests in the scheduler ------------------------------------------------

// Where a read's address destination lies, asked at its enqueue (the GPU
// side's mips): from then on the request names that memory, and one in a
// mip handle's transient buffer holds the buffer's memory until the request
// has run (landed) or is dropped unrun (a queue closed). None for page
// destinations.
struct Into {
    enum Kind : int32_t { kNone = -1, kTitle = 0, kBuffer = 1, kRefused = 2 };
    int32_t kind = kNone;
    void* hold = nullptr;

    Into() = default;
    Into(int32_t k, void* h) : kind(k), hold(h) {}
    Into(Into&& o) noexcept : kind(o.kind), hold(std::exchange(o.hold, nullptr)) {}
    Into& operator=(Into&& o) noexcept {
        if (this != &o) {
            reset();
            kind = o.kind;
            hold = std::exchange(o.hold, nullptr);
        }
        return *this;
    }
    ~Into() { reset(); }
    // A read that never ran: its bytes land failed, so a mip handle's buffer
    // still completes and is let go (only dropped, the buffer waited the rest
    // of the run for bytes that never came; VICIOUS_DSTORAGE_UNRUN_FAIL=0).
    void reset() {
        if (!hold) return;
        static const bool fail = [] {
            char v[4] = {};
            return !(GetEnvironmentVariableA("VICIOUS_DSTORAGE_UNRUN_FAIL", v, sizeof v) == 1 && v[0] == '0');
        }();
        if (fail) vicious_gpu_mips_landed(std::exchange(hold, nullptr), 0);
        else vicious_gpu_mips_drop(std::exchange(hold, nullptr));
    }
    // The read has run: a buffer it completes is detiled and its copy
    // queued before the status entry after it is written.
    void landed(bool ok) {
        if (hold) vicious_gpu_mips_landed(std::exchange(hold, nullptr), ok ? 1 : 0);
    }
};

// A status entry to write, holding a reference on its array.
struct Status {
    Array* array = nullptr;
    uint32_t index = 0;
    // When the title submitted it.
    Stamp submitted;

    Status(Array* a, uint32_t i, Stamp s) : array(a), index(i), submitted(s) {}
    Status(Status&& o) noexcept : array(std::exchange(o.array, nullptr)), index(o.index), submitted(o.submitted) {}
    Status& operator=(Status&& o) noexcept {
        if (this != &o) {
            if (array) release(array);
            array = std::exchange(o.array, nullptr);
            index = o.index;
            submitted = o.submitted;
        }
        return *this;
    }
    ~Status() {
        if (array) release(array);
    }
    std::atomic<int32_t>& entry() const { return array->state.entries[index]; }
};

struct Read {
    Request request;
    Into into;
};

using Command = std::variant<Read, Status>;

using Range = std::optional<std::pair<uintptr_t, size_t>>;

// The range of title memory a read writes, if it names it by address.
Range address_destination(const Request& r) {
    if (r.options & kPageDestination) return std::nullopt;
    return std::make_pair(reinterpret_cast<uintptr_t>(r.destination), size_t(r.destination_size));
}

// Priority weights per class (low, normal, high and real-time), as the
// console's: about 10x per level, counted against request sizes.
constexpr size_t kClasses = 4;
constexpr uint64_t kCost[kClasses] = {1000, 100, 10, 1};
// The console's default staging buffer.
constexpr uint64_t kStaging = 32u << 20;

struct Waiting {
    uint64_t seq;
    Request request;
    Stamp queued;
    Into into;
};

// A queue's requests in the scheduler.
struct Lane {
    size_t klass = 1;
    size_t capacity = 0;
    // Bytes started, for round robin among the lanes of a class.
    uint64_t clock = 0;
    // Enqueued, not yet submitted.
    std::vector<Command> unsubmitted;
    // Submitted, by sequence number: reads not started, status entries not
    // written, reads running (with the range each writes), and failures not
    // yet reported.
    std::deque<Waiting> reads;
    std::deque<std::pair<uint64_t, Status>> statuses;
    std::map<uint64_t, Range> running;
    std::map<uint64_t, HRESULT> failures;
    bool closed = false;

    // Requests and status entries held, submitted or not.
    size_t entries() const { return unsubmitted.size() + reads.size() + statuses.size() + running.size(); }

    // Writes the status entries whose earlier reads have all finished.
    void flush() {
        while (!statuses.empty()) {
            const uint64_t seq = statuses.front().first;
            if ((!reads.empty() && reads.front().seq < seq) || (!running.empty() && running.begin()->first < seq))
                return;
            Status status = std::move(statuses.front().second);
            statuses.pop_front();
            const auto later = failures.lower_bound(seq);
            const HRESULT first = failures.begin() != later ? failures.begin()->second : kOk;
            failures.erase(failures.begin(), later);
            status.entry().store(first, std::memory_order_release);
            stats::status_written(status.submitted);
        }
    }
};

// A read a worker runs.
struct Job {
    uint64_t lane;
    uint64_t seq;
    Request request;
    // Its destination, taken when it has run.
    Into into;
    uint64_t staging;
    Stamp queued;
};

// Staging bytes a request holds while it runs: what it buffers between the
// file and the destination. Raw reads go straight to their destination,
// memory sources need none (as on the console).
uint64_t staging_bytes(const Request& r) {
    const bool buffered = (r.options & (kZlib | kBcpack)) != 0;
    return buffered && !(r.options & kMemorySource) ? uint64_t(r.source_size) : 0;
}

struct Lanes {
    std::unordered_map<uint64_t, Lane> lanes;
    uint64_t next_id = 0;
    // Submission order over all queues.
    uint64_t next_seq = 0;
    // Bytes of staging held by running requests, and the limit.
    uint64_t staged = 0;
    uint64_t staging = kStaging;
    // A start waited for staging space since the last finish.
    bool starved = false;
    // Weighted round robin: each class's virtual time (bytes x cost), and
    // the time of the last start; within a class, the lane clock of the
    // last start.
    uint64_t clock[kClasses] = {};
    uint64_t now = 0;
    uint64_t lane_now[kClasses] = {};

    // Starts the next read of the class with the least virtual time, from
    // its lane with the oldest batch (VICIOUS_DSTORAGE_ORDER=fair: that has
    // started the fewest bytes), if the staging buffer has room for it (or
    // nothing else holds any).
    std::optional<Job> start() {
        std::optional<std::pair<uint64_t, size_t>> best_class;
        for (const auto& [id, l] : lanes) {
            if (l.reads.empty()) continue;
            const auto c = std::make_pair(clock[l.klass], l.klass);
            if (!best_class || c < *best_class) best_class = c;
        }
        if (!best_class) return std::nullopt;
        const size_t klass = best_class->second;
        std::optional<std::tuple<uint64_t, uint64_t, uint64_t>> best_lane;
        for (const auto& [id, l] : lanes) {
            if (l.reads.empty() || l.klass != klass) continue;
            // A lane's first read is of its oldest batch, whose reads are
            // numbered between that batch's submit and the next, so the first
            // reads' numbers order the lanes' oldest batches.
            const uint64_t seq = l.reads.front().seq;
            const auto t = std::make_tuple(oldest_first() ? seq : l.clock, seq, id);
            if (!best_lane || t < *best_lane) best_lane = t;
        }
        if (!best_lane) return std::nullopt;
        const uint64_t id = std::get<2>(*best_lane);
        Lane& lane = lanes.at(id);
        const uint64_t need = staging_bytes(lane.reads.front().request);
        if (staged > 0 && staged + need > staging) {
            starved = true;
            stats::refused();
            return std::nullopt;
        }
        Waiting w = std::move(lane.reads.front());
        lane.reads.pop_front();
        lane.running.emplace(w.seq, address_destination(w.request));
        staged += need;
        const uint64_t size =
            std::max<uint64_t>(std::max(w.request.destination_size, w.request.source_size), 1);
        now = clock[klass];
        clock[klass] += size * kCost[klass];
        lane_now[klass] = lane.clock;
        lane.clock += size;
        return Job{id, w.seq, w.request, std::move(w.into), need, w.queued};
    }

    void finish(const Job& job, HRESULT result) {
        staged -= job.staging;
        const auto it = lanes.find(job.lane);
        if (it == lanes.end()) return;
        Lane& lane = it->second;
        lane.running.erase(job.seq);
        if (result != kOk) lane.failures[job.seq] = result;
        lane.flush();
    }

    // Moves a queue's enqueued commands to the workers (on the title's
    // Submit, or because the queue fills).
    void submit(uint64_t id) {
        const auto found = lanes.find(id);
        if (found == lanes.end()) return;
        const size_t klass = found->second.klass;
        // A class that had nothing waiting starts from now, not from the
        // credit it left behind.
        bool waiting = false;
        for (const auto& [_, l] : lanes)
            if (l.klass == klass && !l.reads.empty()) waiting = true;
        if (!waiting) clock[klass] = std::max(clock[klass], now);
        Lane& lane = found->second;
        if (lane.reads.empty()) lane.clock = std::max(lane.clock, lane_now[klass]);
        const Stamp at = Stamp::now();
        stamp(g_last_submit);
        std::vector<Command> commands = std::move(lane.unsubmitted);
        lane.unsubmitted.clear();
        // Oldest first: each batch's reads (up to a status entry, or to the end
        // of this submit) costliest first. Their numbers stay, so status
        // entries and the first failure keep the submission's order; reads
        // submitted before, without their status yet, stay where they are.
        size_t batch = lane.reads.size();
        auto costliest_first = [&] {
            if (oldest_first() && lane.reads.size() - batch > 1)
                std::stable_sort(lane.reads.begin() + ptrdiff_t(batch), lane.reads.end(),
                                 [](const Waiting& a, const Waiting& b) {
                                     return read_cost(a.request) > read_cost(b.request);
                                 });
            batch = lane.reads.size();
        };
        for (auto& command : commands) {
            const uint64_t seq = next_seq++;
            if (auto* read = std::get_if<Read>(&command)) {
                lane.reads.push_back(Waiting{seq, read->request, at, std::move(read->into)});
            } else {
                costliest_first();
                Status& status = std::get<Status>(command);
                status.submitted = at;
                lane.statuses.emplace_back(seq, std::move(status));
            }
        }
        costliest_first();
        lane.flush();
        if (diagnostics()) {
            size_t n = 0;
            for (const auto& [_, l] : lanes) n += l.reads.size();
            stats::depth(n);
        }
    }
};

// A request whose source is being read overlapped: the read, and the
// request until a worker takes it back.
struct Fetch {
    OVERLAPPED ov{};
    std::optional<Job> job;
    std::vector<uint8_t> bytes;
    std::chrono::steady_clock::time_point issued;
    // The read brought every byte.
    bool whole = false;
};

// Every queue's requests, run by a pool of workers.
struct Scheduler {
    std::mutex lock;
    Lanes lanes;
    // Requests to start, or staging space freed.
    std::condition_variable work;
    // A request finished (for full queues and close).
    std::condition_variable finished;
    // Overlapped reads issued and not yet taken back by a worker, their
    // bytes, and the ones complete, in the order they completed.
    size_t fetching = 0;
    uint64_t fetching_bytes = 0;
    std::deque<std::unique_ptr<Fetch>> fetched;
};

void worker(Scheduler& s, size_t i);
void stall_lines(void (*out)(void* context, const char* text, size_t len), void* context);
void stall_lines_to(void* unused, vicious_gpu_text_sink sink, void* sink_context);

// The scheduler, with its workers started on first use.
Scheduler& scheduler() {
    static Scheduler* s = new Scheduler;
    static std::once_flag started;
    std::call_once(started, [] {
        size_t workers = 0;
        if (const auto v = env_trimmed("VICIOUS_STORAGE_WORKERS"))
            if (const auto n = parse_unsigned(*v); n && *n > 0) {
                workers = size_t(std::min<uint64_t>(*n, 64));
                log(Level::Info, kTarget, "dstorage: VICIOUS_STORAGE_WORKERS sets the pool workers=" + std::to_string(workers));
            }
        if (workers == 0) {
            const unsigned n = std::thread::hardware_concurrency();
            workers = n ? n : 4;
        }
        size_t running = 0;
        for (size_t i = 0; i < workers; ++i) {
            try {
                std::thread([i] { worker(*s, i); }).detach();
                ++running;
            } catch (...) {
            }
        }
        log(Level::Debug, kTarget, "dstorage: workers workers=" + std::to_string(running));
        log(Level::Info, kTarget,
            std::string("dstorage: within a priority the workers start ") +
                (oldest_first() ? "the oldest batch first, its costliest reads first (VICIOUS_DSTORAGE_ORDER=fair "
                                  "goes back)"
                                : "the queue that has started the fewest bytes first (VICIOUS_DSTORAGE_ORDER=fair)"));
        // VICIOUS_BULK_CORES: the pool and the mask its workers take.
        placement::bulk_pool("dstorage", running);
        if (diagnostics()) vicious_gpu_hostdev_on_report(stats::report);
        vicious_gpu_stallstacks_lines_from(stall_lines_to, nullptr);  // VICIOUS_STALL_STACKS
    });
    return *s;
}

// Ends a queue: what was not started is dropped, and this waits for the
// reads already running (they write title memory).
void close_lane(uint64_t id) {
    Scheduler& s = scheduler();
    std::unique_lock lock(s.lock);
    auto it = s.lanes.lanes.find(id);
    if (it == s.lanes.lanes.end()) return;
    Lane& lane = it->second;
    lane.closed = true;
    // The unrun reads go after the lock is let go: their mip buffers land
    // failed, which takes the mip table's lock.
    auto unsubmitted = std::move(lane.unsubmitted);
    auto reads = std::move(lane.reads);
    lane.unsubmitted.clear();
    lane.reads.clear();
    lane.statuses.clear();  // releases their arrays
    s.finished.wait(lock, [&] {
        const auto l = s.lanes.lanes.find(id);
        return l == s.lanes.lanes.end() || l->second.running.empty();
    });
    s.lanes.lanes.erase(id);
    s.finished.notify_all();
    lock.unlock();
}

// The stall report's lines: every queue's requests not yet finished, if the
// scheduler's lock is free (it never waits).
void stall_lines(void (*out)(void* context, const char* text, size_t len), void* context) {
    Scheduler& s = scheduler();
    const uint64_t now = vicious_gpu_stallstacks_now_ms();
    const auto say = [&](const std::string& line) { out(context, line.data(), line.size()); };
    const auto ago = [&](const std::atomic<uint64_t>& at) {
        const uint64_t v = at.load(std::memory_order_relaxed);
        return v == 0 ? std::string("never") : std::to_string(now > v ? now - v : 0) + " ms ago";
    };
    std::unique_lock lock(s.lock, std::try_to_lock);
    if (!lock.owns_lock()) {
        say("dstorage: the scheduler's lock is held; last submit " + ago(g_last_submit) + ", last finish " +
            ago(g_last_finish));
        return;
    }
    const Lanes& lanes = s.lanes;
    std::vector<std::pair<uint64_t, const Lane*>> open;
    for (const auto& [id, l] : lanes.lanes)
        if (l.entries() > 0) open.emplace_back(id, &l);
    say("dstorage: " + std::to_string(lanes.lanes.size()) + " queues, " + std::to_string(open.size()) +
        " with requests open; staging " + std::to_string(lanes.staged) + " of " + std::to_string(lanes.staging) +
        " bytes held" + (lanes.starved ? ", a start waits for staging" : "") + "; last submit " + ago(g_last_submit) +
        ", last finish " + ago(g_last_finish));
    const auto age = [](const Stamp* s) {
        if (!s) return std::string();
        const auto ms = s->ms_ago();
        return ms ? " (oldest " + std::to_string(*ms) + " ms)" : std::string();
    };
    for (const auto& [id, l] : open) {
        say("dstorage:   queue " + std::to_string(id) + " (class " + std::to_string(l->klass) +
            (l->closed ? ", closed" : "") + "): not submitted " + std::to_string(l->unsubmitted.size()) +
            ", reads waiting for a worker " + std::to_string(l->reads.size()) +
            age(l->reads.empty() ? nullptr : &l->reads.front().queued) + ", running " +
            std::to_string(l->running.size()) + ", status entries pending " + std::to_string(l->statuses.size()) +
            age(l->statuses.empty() ? nullptr : &l->statuses.front().second.submitted) + ", failures " +
            std::to_string(l->failures.size()));
    }
}

// Those lines as the stall watcher takes them (each to its sink); a
// failure while they are made ends them, never the watcher's dump.
void stall_lines_to(void*, vicious_gpu_text_sink sink, void* sink_context) {
    struct To {
        vicious_gpu_text_sink sink;
        void* context;
    } to{sink, sink_context};
    try {
        stall_lines(
            [](void* c, const char* text, size_t len) {
                const To& t = *static_cast<const To*>(c);
                t.sink(t.context, reinterpret_cast<const uint8_t*>(text), len);
            },
            &to);
    } catch (...) {
    }
}

// ---- running a request ----------------------------------------------------------

// Says why a request failed; its result.
HRESULT fail(const Request& r, HRESULT hr, const std::string& why) {
    log(Level::Warn, kTarget,
        "dstorage: request failed: " + why + " options=" + hex(r.options) + " offset=" + std::to_string(r.offset) +
            " source_size=" + std::to_string(r.source_size) + " destination_size=" + std::to_string(r.destination_size) +
            " intermediate_size=" + std::to_string(r.intermediate_size) + " tag=" + std::to_string(r.tag) +
            " name=" + as_quoted(text(r.name)) + " hr=" + hex_padded(uint32_t(hr), 8));
    return hr;
}

// Reads of the game's files whose compressed data would not unpack, and of
// those the ones that were only zeros: a file copied short or damaged on
// the way to this PC (an incomplete download, a disk error) reads as zeros
// or garbage where the data should be. Named in every crash report.
std::atomic<uint64_t> g_damaged_reads{0};
std::atomic<uint64_t> g_zero_reads{0};

// VICIOUS_DAMAGED_FILES (on unless 0): such reads counted and named.
bool damaged_files_on() {
    static const bool on = [] {
        const bool o = env_trimmed("VICIOUS_DAMAGED_FILES") != std::optional<std::string>("0");
        log(Level::Info, kTarget,
            std::string("dstorage: damaged game file reports (VICIOUS_DAMAGED_FILES) on=") + (o ? "true" : "false"));
        return o;
    }();
    return on;
}

// A request from a file (not memory) whose source `data` would not unpack:
// counted, and when it is only zeros, said so (the first few times).
void note_damaged(const Request& r, const uint8_t* data, size_t len) {
    if ((r.options & kMemorySource) != 0 || !damaged_files_on()) return;
    g_damaged_reads.fetch_add(1, std::memory_order_relaxed);
    if (!data || len == 0 || std::any_of(data, data + len, [](uint8_t b) { return b != 0; })) return;
    if (g_zero_reads.fetch_add(1, std::memory_order_relaxed) < 8)
        log(Level::Warn, kTarget,
            "dstorage: a game file gave only zeros where compressed data should be: the game's files on this PC "
            "look damaged or incomplete name=" + as_quoted(text(r.name)) + " offset=" + std::to_string(r.offset) +
                " source_size=" + std::to_string(len));
}

// A result and how much it made.
struct Made {
    HRESULT hr = kOk;
    size_t n = 0;
};

// BCPack: the tables and the VICIOUS_BCPACK_FIX counts.
std::atomic<uint64_t> g_bc7_counts[3];

void bcpack_fix_report_start(const vicious_bcpack_tables_t* tables) {
    const int mode = bc7_fix();
    if (!bc7_fix_counts()) {
        log(Level::Info, kTarget,
            std::string("BCPack BC7 dictionary indices read ") +
                (mode == 2 ? "the console's way, 32 words (VICIOUS_BCPACK_FIX=0: as before)"
                           : "as before, one pixel early (VICIOUS_BCPACK_FIX=0)"));
        return;
    }
    const bool live = mode == 2;
    const char* name = live ? "1" : "report";
    size_t differ = 0, all = 0;
    vicious_bcpack_bc7_differing(tables, &differ, &all);
    log(Level::Info, kTarget,
        std::string("BCPack BC7 fix (VICIOUS_BCPACK_FIX=") + name + "): dictionary indices read " +
            (live ? "the console's way (32 words)" : "as before (31 words, one pixel early)") + "; " +
            std::to_string(differ) + " of " + std::to_string(all) +
            " BC7 dictionary entries read differently by the two readings; a line every 20 s that decoded BC7 blocks");
    try {
        std::thread([name, live] {
            SetThreadDescription(GetCurrentThread(), L"vicious-bcpack-report");
            uint64_t total[3] = {};
            for (;;) {
                std::this_thread::sleep_for(std::chrono::seconds(20));
                uint64_t n[3];
                for (int i = 0; i < 3; ++i) n[i] = g_bc7_counts[i].exchange(0, std::memory_order_relaxed);
                if (n[0] == 0) continue;
                for (int i = 0; i < 3; ++i) total[i] += n[i];
                log(Level::Info, kTarget,
                    std::string("BCPack BC7 fix (VICIOUS_BCPACK_FIX=") + name + "): last 20 s BC7 blocks decoded " +
                        std::to_string(n[0]) + ", indices on a dictionary entry " + std::to_string(n[1]) +
                        ", on one the readings differ in " + std::to_string(n[2]) + " (" +
                        (live ? "decoded the console's way" : "would change with =1") + "); since start " +
                        std::to_string(total[0]) + " / " + std::to_string(total[1]) + " / " + std::to_string(total[2]));
            }
        }).detach();
    } catch (...) {
        log(Level::Warn, kTarget, "BCPack BC7 fix: the report thread was not started");
    }
}

const char* bcpack_error(int code) {
    switch (code) {
        case VICIOUS_BCPACK_WRONG_SIZE: return "table file has the wrong size";
        case VICIOUS_BCPACK_EMPTY_BUCKET: return "a model has an empty bucket";
        case VICIOUS_BCPACK_NOT_TILED: return "a model does not tile 65536";
        case VICIOUS_BCPACK_UNSUPPORTED: return "unsupported BC format";
        case VICIOUS_BCPACK_NOT_WHOLE: return "destination is not a whole number of blocks";
        case VICIOUS_BCPACK_ENDS_EARLY: return "the stream ends early or is corrupt";
        case VICIOUS_BCPACK_BC7_CONTROL: return "unused BC7 control code";
        case VICIOUS_BCPACK_BC6_MODE: return "BC6H mode out of range";
        default: return "unknown BCPack error";
    }
}

// The BCPack format's constant tables, parsed once for the process. If they
// do not parse every BCPack request fails: one warning, then trace lines.
const vicious_bcpack_tables_t* bcpack_tables(HRESULT& hr) {
    static std::string why;
    static const vicious_bcpack_tables_t* tables = [] {
        const Builtin b = bcpack_builtin();
        vicious_bcpack_tables_t* t = nullptr;
        const int e = vicious_bcpack_tables_new(b.tables, b.tables_len, bc7_fix() == 2 ? 1 : 0, &t);
        if (e != VICIOUS_BCPACK_OK) {
            why = std::string("the built-in BCPack tables: ") + bcpack_error(e);
            return static_cast<const vicious_bcpack_tables_t*>(nullptr);
        }
        bcpack_fix_report_start(t);
        return static_cast<const vicious_bcpack_tables_t*>(t);
    }();
    static std::atomic<bool> warned{false};
    if (tables) return tables;
    if (!warned.exchange(true, std::memory_order_relaxed))
        log(Level::Warn, kTarget, "dstorage: BCPack requests fail: " + why);
    else
        log(Level::Trace, kTarget, "dstorage: BCPack request failed: no tables");
    hr = kNotImpl;
    return nullptr;
}

// Inflates a zlib stream into `out`, the bytes written. A stream that ends
// short of `out` passes: the title's chunks fill it exactly, and nothing
// says that is required.
Made inflate(const uint8_t* src, size_t len, uint8_t* out, size_t room) {
    return stats::timed(stats::kInflate, [&] {
        const auto n = zlib::inflate(src, len, out, room);
        if (!n) {
            log(Level::Debug, kTarget, "dstorage: zlib stream other=Err(DataError)");
            return Made{kInvalidData, 0};
        }
        return Made{kOk, *n};
    });
}

const File* file_of(const Request& r) { return &static_cast<const Instance<File>*>(r.source)->state; }

// The store's name for a request's file (none for a memory source).
const store::FileId* file_id(const Request& r) {
    if (r.options & kMemorySource) return nullptr;
    const auto& id = file_of(r)->id;
    return id ? &*id : nullptr;
}

// The source bytes of the request this worker runs, when an overlapped read
// brought them all (taken once).
thread_local std::vector<uint8_t>* t_fetched = nullptr;

// VICIOUS_STORAGE_REUSE (default on; 0 off): the buffers a request reads its
// source into, inflates into before BCPack, or reads beside its destination
// are kept by the worker that finished with them (4 at most, none over
// 32 MiB) and handed to its next request, so a request seldom allocates or
// zero-fills: each use writes every byte it reads later (a read fills its
// length or fails, an inflate's buffer is cut to what it made).
constexpr size_t kSpares = 4;
constexpr size_t kSpareMost = 32u << 20;
thread_local std::vector<std::vector<uint8_t>> t_spares;

bool reuse_on() {
    static const bool on = [] {
        const auto v = env_trimmed("VICIOUS_STORAGE_REUSE");
        const bool off = v && *v == "0";
        log(Level::Info, kTarget,
            off ? std::string("dstorage: VICIOUS_STORAGE_REUSE=0: each request allocates its buffers, as before")
                : std::string("dstorage: request buffers kept by each worker for its next requests "
                              "(VICIOUS_STORAGE_REUSE=0 allocates each)"));
        return !off;
    }();
    return on;
}

// A buffer of `n` bytes (a kept one where one is large enough; its bytes
// are not cleared).
std::vector<uint8_t> spare(size_t n) {
    if (reuse_on()) {
        auto best = t_spares.end();
        for (auto it = t_spares.begin(); it != t_spares.end(); ++it)
            if (it->capacity() >= n && (best == t_spares.end() || it->capacity() < best->capacity())) best = it;
        if (best != t_spares.end()) {
            std::vector<uint8_t> v = std::move(*best);
            t_spares.erase(best);
            v.resize(n);
            return v;
        }
    }
    return std::vector<uint8_t>(n);
}

// Keeps `v` for this worker's next request (the smallest kept goes when
// four are).
void give_back(std::vector<uint8_t>&& v) {
    if (!reuse_on() || v.capacity() == 0 || v.capacity() > kSpareMost) return;
    if (t_spares.size() >= kSpares) {
        auto least = std::min_element(t_spares.begin(), t_spares.end(),
                                      [](const auto& a, const auto& b) { return a.capacity() < b.capacity(); });
        if (least->capacity() >= v.capacity()) return;
        t_spares.erase(least);
    }
    t_spares.push_back(std::move(v));
}

bool take_fetched(size_t len, std::vector<uint8_t>& out) {
    if (!t_fetched || t_fetched->size() != len) return false;
    out = std::move(*t_fetched);
    t_fetched = nullptr;
    return true;
}

// VICIOUS_STORAGE_READERS (on unless `0`): a blocking read of a file goes
// through a handle of its own, the file opened again, kept for the file's
// next reads. Blocking reads through one handle are done one at a time by
// Windows, so the workers reading one package file waited for each other.
// Said once, at the first blocking read.
bool readers_on() {
    static const bool on = [] {
        const auto v = env_trimmed("VICIOUS_STORAGE_READERS");
        const bool off = v && *v == "0";
        log(Level::Info, kTarget,
            std::string("dstorage: blocking file reads each through a handle of their own, the file opened again "
                        "and kept (VICIOUS_STORAGE_READERS) on=") +
                (off ? "false" : "true"));
        return !off;
    }();
    return on;
}

// A handle of `f` for one blocking read, given back when it ends; `f.file`
// itself where none can be opened (said once).
class Reader {
public:
    explicit Reader(const File& f) : f_(f) {
        if (!readers_on() || f.no_readers.load(std::memory_order_relaxed)) return;
        {
            std::lock_guard g(f.readers_lock);
            if (!f.readers.empty()) {
                own_ = f.readers.back();
                f.readers.pop_back();
                return;
            }
        }
        const HANDLE h = ReOpenFile(f.file, GENERIC_READ, FILE_SHARE_READ, 0);
        if (h != INVALID_HANDLE_VALUE) {
            own_ = h;
            return;
        }
        const DWORD e = GetLastError();
        f.no_readers.store(true, std::memory_order_relaxed);
        static std::once_flag said;
        std::call_once(said, [&] {
            log(Level::Warn, kTarget,
                "dstorage: a file could not be opened again for its reads, they share its one handle "
                "(VICIOUS_STORAGE_READERS; said once) error=" +
                    os_error_text(e));
        });
    }
    ~Reader() {
        if (!own_) return;
        std::lock_guard g(f_.readers_lock);
        f_.readers.push_back(own_);
    }
    Reader(const Reader&) = delete;
    Reader& operator=(const Reader&) = delete;
    HANDLE handle() const { return own_ ? own_ : f_.file; }

private:
    const File& f_;
    HANDLE own_ = nullptr;
};

HRESULT read_from(const Request& r, uint8_t* out, size_t len) {
    if (r.options & kMemorySource) {
        if (len) std::memcpy(out, r.source, len);
        return kOk;
    }
    const Reader reader(*file_of(r));
    const HANDLE file = reader.handle();
    readwarm::read(file_of(r)->warm, r.offset, len);
    size_t done = 0;
    while (done < len) {
        const uint64_t at = r.offset + done;
        OVERLAPPED ov{};
        ov.Offset = DWORD(at);
        ov.OffsetHigh = DWORD(at >> 32);
        const size_t left = len - done;
        DWORD n = 0;
        if (!ReadFile(file, out + done, left > 0xFFFFFFFFu ? 0xFFFFFFFFu : DWORD(left), &n, &ov)) {
            const DWORD e = GetLastError();
            if (e != ERROR_HANDLE_EOF) return from_win32(e);
            n = 0;
        }
        if (n == 0) return kEndOfFile;
        done += n;
    }
    return kOk;
}

// Fills `out` (the source size) from the request's file or memory.
HRESULT read_into(const Request& r, uint8_t* out, size_t len) {
    return stats::timed(stats::kRead, [&] { return read_from(r, out, len); });
}

// A compressed request's source: borrowed from memory, or read.
struct Source {
    const uint8_t* data = nullptr;
    size_t len = 0;
    std::vector<uint8_t> owned;
    Source() = default;
    Source(const Source&) = delete;
    ~Source() { give_back(std::move(owned)); }
};

HRESULT read_source(const Request& r, Source& s) {
    const size_t size = r.source_size;
    if (r.options & kMemorySource) {
        s.data = static_cast<const uint8_t*>(r.source);
        s.len = size;
        return kOk;
    }
    if (!take_fetched(size, s.owned)) {
        s.owned = spare(size);
        if (const HRESULT hr = read_into(r, s.owned.data(), size); hr != kOk) return hr;
    }
    s.data = s.owned.data();
    s.len = size;
    return kOk;
}

// A compressed request's source as the last stage takes it: read, and with
// zlib before BCPack (the console's order) inflated.
HRESULT unpacked_source(const Request& r, uint32_t bc, Source& s) {
    if (const HRESULT hr = read_source(r, s); hr != kOk) return fail(r, hr, "reading the source");
    if (bc != 0 && (r.options & kZlib)) {
        std::vector<uint8_t> packed = spare(r.intermediate_size);
        const Made m = inflate(s.data, s.len, packed.data(), packed.size());
        if (m.hr != kOk) {
            note_damaged(r, s.data, s.len);
            give_back(std::move(packed));
            return fail(r, m.hr, "zlib");
        }
        packed.resize(m.n);
        give_back(std::move(s.owned));
        s.owned = std::move(packed);
        s.data = s.owned.data();
        s.len = s.owned.size();
    }
    return kOk;
}

// The last stage into `out` (the destination's size): BCPack with
// `tables`, else zlib. The bytes it produced.
Made unpack(const Request& r, uint32_t bc, const vicious_bcpack_tables_t* tables, const Source& s, uint8_t* out,
            size_t len) {
    if (tables) {
        return stats::timed(stats::kUnpack, [&] {
            uint64_t counts[3] = {};
            const bool counting = bc == 7 && bc7_fix_counts();
            const int e = vicious_bcpack_decode(uint8_t(bc), s.data, s.len, out, len, tables, counting ? counts : nullptr);
            if (e != VICIOUS_BCPACK_OK) {
                note_damaged(r, s.data, s.len);
                return Made{fail(r, kInvalidData, bcpack_error(e)), 0};
            }
            if (counting)
                for (int i = 0; i < 3; ++i) g_bc7_counts[i].fetch_add(counts[i], std::memory_order_relaxed);
            return Made{kOk, len};
        });
    }
    const Made m = inflate(s.data, s.len, out, len);
    if (m.hr != kOk) {
        note_damaged(r, s.data, s.len);
        return Made{fail(r, m.hr, "zlib"), 0};
    }
    return m;
}

// Runs `fill` on the destination's first `len` bytes; `fill` returns how
// many it produced. GPU-visible destinations are host memory like the rest
// (GPU address = CPU address), so the address is written in place. One
// inside a mip handle's transient buffer is the layer's own memory: written
// there, with nothing announced. One that is a handle, or that runs past
// such a buffer, is no memory to write: the request fails.
template <class F>
HRESULT into_destination(const Request& r, const Into& into, size_t len, F&& fill) {
    auto* out = static_cast<uint8_t*>(r.destination);
    switch (into.kind) {
        case Into::kTitle:
            break;
        case Into::kBuffer:
            return fill(out).hr;
        default:
            // (None: a page destination, which `execute` fails before.)
            return kInvalidArg;
    }
    const auto at = reinterpret_cast<uintptr_t>(r.destination);
    // Opens the guarded blocks. `fill` writes from user mode (a file read is
    // read beside first, see `execute`), so a block guarded again meanwhile
    // faults into the guard instead of failing the write.
    gpu::kernel_write_begins(at, len);
    const Made done = fill(out);
    // The GPU side is told the bytes changed once they are in (after a
    // failure too: part may be written).
    vicious_gpu_watch_kernel_wrote(at, len);
    return done.hr;
}

struct Outcome {
    HRESULT hr = kOk;
    stats::Served served = stats::kFailed;
};

// Reads, inflates and/or unpacks, and writes one request; how it was
// served.
Outcome execute(const Request& r, const Into& into) {
    const uint64_t options = r.options;
    if (options & kPageDestination) {
        static std::once_flag said;
        std::call_once(said, [&] {
            log(Level::Error, kTarget,
                "dstorage: requests that name their destination by physical pages are not supported: they fail "
                "with their destinations unwritten options=" +
                    hex(options) + " destination_size=" + std::to_string(r.destination_size) +
                    " name=" + as_quoted(text(r.name)));
        });
        return {kNotImpl};
    }
    if (options & ~(kZlib | kBcpack | kMemorySource)) return {fail(r, kNotImpl, "unsupported options")};
    if (!r.source || !r.destination) return {fail(r, kInvalidArg, "no source or destination")};
    const uint32_t bc = uint32_t((options & kBcpack) >> 1);
    const size_t size = r.destination_size;
    if (!(options & (kZlib | kBcpack))) {
        if (r.source_size > r.destination_size) return {fail(r, kInvalidArg, "source larger than destination")};
        const size_t n = r.source_size;
        // A file read into a title address is the kernel's write, and the
        // kernel does not fault into the GPU side's guard: it is read
        // beside and copied in, and our copy faults into the guard like the
        // title's own writes.
        const bool bounce = !(options & kMemorySource);
        const HRESULT hr = stats::timed(stats::kWrite, [&] {
            return into_destination(r, into, n, [&](uint8_t* out) {
                if (!bounce) return Made{read_into(r, out, n), n};
                std::vector<uint8_t> data;
                if (!take_fetched(n, data)) {
                    data = spare(n);
                    const HRESULT got = read_into(r, data.data(), n);
                    if (got != kOk) {
                        give_back(std::move(data));
                        return Made{got, 0};
                    }
                }
                if (n) std::memcpy(out, data.data(), n);
                give_back(std::move(data));
                return Made{kOk, n};
            });
        });
        if (hr != kOk) return {fail(r, hr, "copying")};
        return {kOk, stats::kPlain};
    }
    const vicious_bcpack_tables_t* tables = nullptr;
    if (bc != 0) {
        HRESULT hr = kOk;
        tables = bcpack_tables(hr);
        if (!tables) return {hr};
    }
    // The store: a BCPack request from a file it holds is written from
    // there, through the same destination path as a decode.
    const auto wanted = store::wanted(r, file_id(r));
    // VICIOUS_DSTORAGE_HIT_DIRECT (on unless `0`): into a transient buffer,
    // our own memory, a stored result is read straight in and checked there
    // (a bad one is decoded over), not read into a buffer and copied. A
    // title address keeps the copy: the kernel's read does not fault into
    // the guards (see the plain reads above).
    static const bool hit_direct = [] {
        const auto e = env_trimmed("VICIOUS_DSTORAGE_HIT_DIRECT");
        const bool v = !e || *e != "0";
        log(Level::Info, kTarget,
            std::string("dstorage: stored results read straight into a transient buffer destination "
                        "(VICIOUS_DSTORAGE_HIT_DIRECT) on=") +
                (v ? "true" : "false"));
        return v;
    }();
    if (wanted && hit_direct && !store::check() && into.kind == Into::kBuffer) {
        std::optional<size_t> got;
        const HRESULT hr = stats::timed(stats::kStore, [&] {
            return into_destination(r, into, size, [&](uint8_t* out) {
                got = wanted->get_into(out, size);
                return Made{got ? kOk : kInvalidArg, got ? *got : 0};
            });
        });
        if (hr == kOk && got) return {kOk, stats::kStored};
    }
    std::optional<store::Stored> stored;
    if (wanted) stored = stats::timed(stats::kStore, [&] { return wanted->get(); });
    if (wanted && stored) {
        if (store::check()) {
            std::vector<uint8_t> decoded(size);
            Source s;
            std::optional<size_t> n;
            if (unpacked_source(r, bc, s) == kOk) {
                const Made m = unpack(r, bc, tables, s, decoded.data(), size);
                if (m.hr == kOk) n = m.n;
            }
            if (n) decoded.resize(*n);
            wanted->checked(r, stored->data(), stored->size(), n ? &decoded : nullptr);
        }
        const size_t n = std::min(stored->size(), size);
        const HRESULT hr = stats::timed(stats::kWrite, [&] {
            return into_destination(r, into, size, [&](uint8_t* out) {
                if (n) std::memcpy(out, stored->data(), n);
                return Made{kOk, n};
            });
        });
        if (hr != kOk) return {hr};
        return {kOk, stats::kStored};
    }
    Source s;
    if (const HRESULT hr = unpacked_source(r, bc, s); hr != kOk) return {hr};
    std::optional<store::Kept> kept;
    const HRESULT hr = stats::timed(stats::kWrite, [&] {
        return into_destination(r, into, size, [&](uint8_t* out) {
            const Made m = unpack(r, bc, tables, s, out, size);
            if (m.hr == kOk && wanted) kept = stats::timed(stats::kStore, [&] { return wanted->keep(out, m.n); });
            return m;
        });
    });
    if (hr != kOk) return {hr};
    if (wanted && kept) wanted->put(std::move(*kept));
    if (enabled(Level::Trace, kTarget))
        log(Level::Trace, kTarget,
            "dstorage: request done options=" + hex(options) + " offset=" + std::to_string(r.offset) +
                " size=" + std::to_string(size));
    return {kOk, stats::kDecoded};
}

// ---- overlapped reads ------------------------------------------------------------
//
// The console keeps the drive busy with many large reads at once (16 MB
// or more in flight). A worker that
// starts a request from a file issues its read here, overlapped, and goes on
// to the next request; when the read completes, the request comes back to
// the first free worker to be decoded and written.
// VICIOUS_STORAGE_FETCH=0: every read blocking in its worker, as before.

// Reads in flight: the title's plain requests average 44 KB (12-09 run),
// so 1024 keeps 16 MB or more in flight through a
// loading burst of thousands; the byte cap bounds the buffers.
constexpr size_t kFetchMost = 1024;
constexpr uint64_t kFetchBytes = 64u << 20;

bool fetch_on() {
    static const bool on = [] {
        const auto v = env_trimmed("VICIOUS_STORAGE_FETCH");
        const bool off = v && *v == "0";
        log(Level::Info, kTarget,
            off ? std::string("dstorage: VICIOUS_STORAGE_FETCH=0: file reads block in their workers, as before")
                : "dstorage: file reads overlapped, up to " + std::to_string(kFetchMost) + " and " +
                      std::to_string(kFetchBytes >> 20) + " MB in flight");
        return !off;
    }();
    return on;
}

// Hands each completed read back to the workers.
void completions(HANDLE port) {
    SetThreadDescription(GetCurrentThread(), L"dstorage reads");
    const std::string name = "dstorage reads";
    vicious::hle::thread_name(name.data(), name.size());
    Scheduler& s = scheduler();
    for (;;) {
        DWORD n = 0;
        ULONG_PTR key = 0;
        OVERLAPPED* ov = nullptr;
        const BOOL ok = GetQueuedCompletionStatus(port, &n, &key, &ov, INFINITE);
        if (!ov) {
            if (!ok) return;  // (the port is gone)
            continue;
        }
        std::unique_ptr<Fetch> f(CONTAINING_RECORD(ov, Fetch, ov));
        f->whole = ok && n == f->bytes.size();
        stats::fetched(f->bytes.size(),
                       uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                    std::chrono::steady_clock::now() - f->issued)
                                    .count()),
                       f->whole);
        {
            std::lock_guard lock(s.lock);
            s.fetched.push_back(std::move(f));
        }
        s.work.notify_one();
    }
}

// The completion port, with its thread started on first use (none: reads
// block, as before).
HANDLE completion_port() {
    static const HANDLE port = [] {
        const HANDLE p = CreateIoCompletionPort(INVALID_HANDLE_VALUE, nullptr, 0, 1);
        if (!p) return HANDLE(nullptr);
        try {
            std::thread([p] { completions(p); }).detach();
        } catch (...) {
            CloseHandle(p);
            return HANDLE(nullptr);
        }
        return p;
    }();
    return port;
}

// `file` opened again for overlapped reads, on the port (none: its reads
// block, as before).
HANDLE open_async(HANDLE file) {
    if (!fetch_on()) return nullptr;
    const HANDLE port = completion_port();
    if (!port) return nullptr;
    const HANDLE h = ReOpenFile(file, GENERIC_READ, FILE_SHARE_READ, FILE_FLAG_OVERLAPPED);
    if (h == INVALID_HANDLE_VALUE) return nullptr;
    if (!CreateIoCompletionPort(h, port, 0, 0)) {
        CloseHandle(h);
        return nullptr;
    }
    return h;
}

// Issues the source read of `job`, a request from a file, overlapped: true
// when issued (the job goes with it), false to run it here, as before.
bool issue(Scheduler& s, std::optional<Job>& job) {
    const Request& r = job->request;
    const uint64_t options = r.options;
    if (options & ~kZlib) return false;  // (BCPack, memory sources, page destinations: as before)
    if (!r.source || !r.destination || r.source_size == 0) return false;
    if (!(options & kZlib) && r.source_size > r.destination_size) return false;
    const HANDLE async = file_of(r)->async;
    if (!async) return false;
    const uint32_t size = r.source_size;
    {
        std::lock_guard lock(s.lock);
        if (s.fetching >= kFetchMost || (s.fetching > 0 && s.fetching_bytes + size > kFetchBytes)) return false;
        ++s.fetching;
        s.fetching_bytes += size;
        stats::fetching(s.fetching);
    }
    auto f = std::make_unique<Fetch>();
    f->bytes = spare(size);
    f->ov.Offset = DWORD(r.offset);
    f->ov.OffsetHigh = DWORD(r.offset >> 32);
    f->issued = std::chrono::steady_clock::now();
    f->job = std::move(job);
    readwarm::read(file_of(r)->warm, r.offset, size);
    Fetch* raw = f.release();
    // (from here the completion owns it)
    if (ReadFile(async, raw->bytes.data(), size, nullptr, &raw->ov) || GetLastError() == ERROR_IO_PENDING)
        return true;
    // Refused at once: no completion comes.
    job = std::move(raw->job);
    delete raw;
    std::lock_guard lock(s.lock);
    --s.fetching;
    s.fetching_bytes -= size;
    return false;
}

// A worker: runs the next read of the most deserving queue.
void worker(Scheduler& s, size_t i) {
    const std::wstring name = L"dstorage " + std::to_wstring(i);
    SetThreadDescription(GetCurrentThread(), name.c_str());
    const std::string narrow_name = "dstorage " + std::to_string(i);
    vicious::hle::thread_name(narrow_name.data(), narrow_name.size());
    // Off the fast cores where VICIOUS_BULK_CORES asks; with after_warm at
    // the first job after the warm.
    placement::bulk_thread("dstorage");
    std::unique_lock lock(s.lock);
    for (;;) {
        // A completed read first, then the next request.
        std::unique_ptr<Fetch> fetch;
        std::optional<Job> job;
        if (!s.fetched.empty()) {
            fetch = std::move(s.fetched.front());
            s.fetched.pop_front();
            --s.fetching;
            s.fetching_bytes -= fetch->bytes.size();
            job = std::move(fetch->job);
        } else {
            job = s.lanes.start();
            if (!job) {
                s.work.wait(lock);
                continue;
            }
        }
        lock.unlock();
        placement::bulk_thread("dstorage");
        if (!fetch) {
            stats::started(job->queued);
            if (fetch_on() && issue(s, job)) {
                lock.lock();
                continue;
            }
        }
        // (a read that came back short or failed is read again, as before)
        if (fetch && fetch->whole) t_fetched = &fetch->bytes;
        const Outcome result = execute(job->request, job->into);
        t_fetched = nullptr;
        // A read into a mip handle's transient buffer: its bytes are in (or
        // failed), and the buffer it completes is detiled and its copy
        // queued here, before the status entry after it is written: a view
        // the title writes after the status never names a level whose copy
        // is not queued. Its hold on the buffer's memory goes with it.
        job->into.landed(result.hr == kOk);
        stats::finished(job->request, result.hr == kOk ? result.served : stats::kFailed);
        stamp(g_last_finish);
        lock.lock();
        s.lanes.finish(*job, result.hr);
        if (std::exchange(s.lanes.starved, false)) s.work.notify_all();
        s.finished.notify_all();
    }
}

// ---- the factory, files, status arrays and queues -------------------------------

using Factory = const Object*;

// Opens `path` for reading; the file object owns the handle. Through our
// files' CreateFileW, so paths on our virtual drives work too.
HRESULT __stdcall open_file(Factory, const wchar_t* path, const Guid* iid, void** out) {
    if (!path) return kInvalidArg;
    using CreateFile = HANDLE(WINAPI*)(const wchar_t*, DWORD, DWORD, void*, DWORD, DWORD, HANDLE);
    static const auto create = [] {
        const auto at = lookup("kernel32.dll", "CreateFileW");
        return at ? reinterpret_cast<CreateFile>(*at) : nullptr;
    }();
    const HANDLE handle = create ? create(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr)
                                 : INVALID_HANDLE_VALUE;
    const DWORD error = handle == INVALID_HANDLE_VALUE ? GetLastError() : 0;
    const std::string name = wide(path);
    if (handle == INVALID_HANDLE_VALUE) {
        log(Level::Warn, kTarget,
            "dstorage: opening a file failed path=" + as_quoted(name) + " error=" + os_error_text(error));
        return from_win32(error);
    }
    log(Level::Debug, kTarget, "dstorage: file opened path=" + as_quoted(name) + " iid=" + iid_text(iid));
    auto* file = new Instance<File>{{kFileMethods, "dstorage file"}};
    file->state.file = handle;
    file->state.async = open_async(handle);
    file->state.id = store::file_id(name, handle);
    file->state.warm = readwarm::file_of(handle);
    if (!out) {
        delete file;
        return kInvalidArg;
    }
    *out = file;
    return kOk;
}

// (capacity, name, iid, out).
HRESULT __stdcall create_status_array(Factory, uint32_t capacity, const char* name, const Guid* iid, void** out) {
    log(Level::Debug, kTarget,
        "dstorage: status array capacity=" + std::to_string(capacity) + " name=" + as_quoted(text(name)) +
            " iid=" + iid_text(iid));
    auto* array = new Array{{kStatusMethods, "dstorage status array"}};
    array->state.entries = std::make_unique<std::atomic<int32_t>[]>(capacity);
    for (uint32_t i = 0; i < capacity; ++i) array->state.entries[i].store(kOk, std::memory_order_relaxed);
    array->state.count = capacity;
    if (!out) {
        delete array;
        return kInvalidArg;
    }
    *out = array;
    return kOk;
}

// The queue's description (DSTORAGE_QUEUE_DESC1): as in 2020 (source type,
// capacity, priority, name), plus the queue options, which the title sets
// to 1 (automatic submission off).
struct QueueDesc {
    uint64_t source_type;
    uint16_t capacity;
    int8_t priority;
    const char* name;
    uint64_t options;
};
static_assert(sizeof(QueueDesc) == 32);

HRESULT __stdcall create_queue(Factory, const QueueDesc* desc, const Guid* iid, void** out) {
    if (!desc) return kInvalidArg;
    log(Level::Debug, kTarget,
        "dstorage: queue source=" + std::to_string(desc->source_type) + " capacity=" + std::to_string(desc->capacity) +
            " priority=" + std::to_string(desc->priority) + " name=" + as_quoted(text(desc->name)) +
            " unknown=" + std::to_string(desc->options) + " iid=" + iid_text(iid));
    Scheduler& s = scheduler();
    uint64_t id;
    {
        std::lock_guard lock(s.lock);
        id = s.lanes.next_id++;
        Lane lane;
        // Low, normal, high and real-time (DSTORAGE_PRIORITY -1..2).
        lane.klass = size_t(std::clamp<int>(desc->priority, -1, 2) + 1);
        lane.capacity = desc->capacity;
        s.lanes.lanes.emplace(id, std::move(lane));
    }
    auto* queue = new Instance<Queue>{{kQueueMethods, "dstorage queue"}};
    queue->state.id = id;
    if (!out) {
        delete queue;
        return kInvalidArg;
    }
    *out = queue;
    return kOk;
}

// The title asks for 32 MiB and stops if this fails.
HRESULT __stdcall set_staging_buffer_size(Factory, uint32_t size) {
    log(Level::Debug, kTarget, "dstorage: staging buffer size size=" + std::to_string(size));
    Scheduler& s = scheduler();
    std::lock_guard lock(s.lock);
    s.lanes.staging = size;
    return kOk;
}

// The result of the requests before entry `index`: pending, the first
// failure, or success.
HRESULT __stdcall status_result(Array* self, uint32_t index) {
    if (index >= self->state.count) return kInvalidArg;
    return self->state.entries[index].load(std::memory_order_acquire);
}

// The title polls this (entry 0, a Sleep(1) loop) and never reads the
// result itself.
bool __stdcall is_complete(Array* self, uint32_t index) { return status_result(self, index) != kPending; }

using QueueRef = Instance<Queue>*;

// Adds a command to the queue; blocks while the queue is full. A queue's
// requests start at the title's Submit and not before.
//
// The title fills a batch of up to 4,095 requests into a queue of 4,159
// (`g_xmem_stream_batch_request_limit` 4095, set by sub_1428CB7D0; the
// queue line in the log says its capacity) and only at its own Submit
// (`xmem_pager_submit_vfn` 0x1400E88F0) makes their destinations: first
// `xmem_pager_flush` 0x140F2C470 maps the batch's pages in its CPU window
// (`XMemMapPhysicalPagesScatter`) and its GPU window (the page-mapping
// copies) and writes each mapped page's physical frame into
// `g_xmem_pager_page_frames` (`xmem_pager_set_page_frame` 0x1455AA6A0,
// called only there), the array a page-destination request names; then it
// enqueues the status entry and submits. A request started before that
// reads the page array of the last mapping of those pages (no code clears
// an entry when a page is unmapped: `xmem_pager_take_page_frame`
// 0x14221BA60 leaves it) or zeros, and an address destination in the CPU
// window is written before its pages are mapped there: the bytes go to the
// pages of the range's previous owner, and the pages the title's resource
// gets keep what they held. The title sees the request complete all the
// same and places the resource.
//
// A queue submits on its own only when it is full and the title could
// otherwise wait for room forever (never with the title's batches, which
// fit).
void queue(QueueRef self, Command command) {
    const uint64_t id = self->state.id;
    Scheduler& s = scheduler();
    std::unique_lock lock(s.lock);
    for (;;) {
        const auto it = s.lanes.lanes.find(id);
        if (it == s.lanes.lanes.end() || it->second.closed) return;  // closed: dropped (a status releases its array)
        Lane& lane = it->second;
        // One slot stays free, as the console's count of empty slots says.
        if (lane.entries() + 1 < std::max<size_t>(lane.capacity, 2)) break;
        // Full with commands the title has not submitted: nothing would
        // ever make room. They go now.
        if (!lane.unsubmitted.empty()) {
            s.lanes.submit(id);
            s.work.notify_all();
            continue;
        }
        s.finished.wait(lock);
    }
    const auto it = s.lanes.lanes.find(id);
    if (it == s.lanes.lanes.end()) return;
    it->second.unsubmitted.push_back(std::move(command));
}

void __stdcall enqueue_request(QueueRef self, const Request* request) {
    if (!request) return;
    const Request r = *request;
    Into into;
    if (const auto range = address_destination(r)) {
        void* hold = nullptr;
        const int32_t kind = vicious_gpu_mips_destination(range->first, range->second, &hold);
        into = Into(kind, hold);
    }
    queue(self, Read{r, std::move(into)});
}

void __stdcall enqueue_status(QueueRef self, Array* array, uint32_t index) {
    if (!array) return;
    if (index >= array->state.count) {
        log(Level::Warn, kTarget, "dstorage: status entry out of range index=" + std::to_string(index));
        return;
    }
    array->state.entries[index].store(kPending, std::memory_order_release);
    add_ref_instance(array);
    queue(self, Status(array, index, Stamp::now()));
}

void __stdcall submit(QueueRef self) {
    const uint64_t id = self->state.id;
    Scheduler& s = scheduler();
    std::lock_guard lock(s.lock);
    if (enabled(Level::Trace, kTarget)) {
        const auto it = s.lanes.lanes.find(id);
        log(Level::Trace, kTarget,
            "dstorage: submit commands=" + std::to_string(it == s.lanes.lanes.end() ? 0 : it->second.unsubmitted.size()));
    }
    s.lanes.submit(id);
    s.work.notify_all();
}

// Ends the queue whatever its reference count: what was not started never
// completes, and this returns once the reads already running have
// finished. The title calls this, not Release.
void __stdcall close(QueueRef self) { close_lane(self->state.id); }

HRESULT __stdcall get_factory(const Guid* iid, void** out);

const void* const kFactoryMethods[16] = {
    m(missing_at<0>),
    m(add_ref),
    m(add_ref),
    m(missing_at<3>),            // 0x18 CreateQueue (DSTORAGE_QUEUE_DESC)
    m(open_file),                // 0x20
    m(create_status_array),      // 0x28
    m(missing_at<6>),            // 0x30 SetCpuAffinity
    m(missing_at<7>),            // 0x38 SetDebugFlags
    m(set_staging_buffer_size),  // 0x40
    m(missing_at<9>),            // 0x48 GetStats
    m(create_queue),             // 0x50 CreateQueue1
    m(missing_at<11>),
    m(missing_at<12>),
    m(missing_at<13>),
    m(missing_at<14>),
    m(missing_at<15>),
};

const Object kFactoryObject{kFactoryMethods, "dstorage factory"};

// Slots 3 and 4 (Close, GetHandle) the title does not call.
const void* const kFileMethods[8] = {
    m(missing_at<0>), m(add_ref_instance<File>), m(release<File>), m(missing_at<3>),
    m(missing_at<4>), m(missing_at<5>),          m(missing_at<6>), m(missing_at<7>),
};

const void* const kStatusMethods[5] = {
    m(missing_at<0>), m(add_ref_instance<StatusArray>), m(release<StatusArray>),
    m(is_complete),    // 0x18
    m(status_result),  // 0x20
};

// Slots by the order of IDStorageQueueX, which the argument shapes at the
// title's call sites match (0x18, 0x20, 0x30 and 0x40 are called).
const void* const kQueueMethods[12] = {
    m(missing_at<0>),
    m(add_ref_instance<Queue>),
    m(release<Queue>),
    m(enqueue_request),  // 0x18
    m(enqueue_status),   // 0x20
    m(missing_at<5>),    // 0x28 EnqueueSignal
    m(submit),           // 0x30
    m(missing_at<7>),    // 0x38 CancelRequestsWithTag
    m(close),            // 0x40
    m(missing_at<9>),    // 0x48 GetErrorEvent
    m(missing_at<10>),   // 0x50 RetrieveErrorRecord
    m(missing_at<11>),   // 0x58 Query
};

HRESULT __stdcall get_factory(const Guid* iid, void** out) {
    if (iid && *iid == kFactory) return put(out, const_cast<void*>(static_cast<const void*>(&kFactoryObject)));
    log(Level::Warn, kTarget,
        "DStorageGetFactory: unknown interface iid=" + (iid ? "Some(" + as_quoted(guid_text(*iid)) + ")" : std::string("None")));
    return kNoInterface;
}

void stats::report() {
    std::optional<std::chrono::steady_clock::time_point> since;
    std::array<uint64_t, kKinds> requests{};
    uint64_t total = 0;
    {
        std::lock_guard lock(g_since_lock);
        since = g_since;
        g_since.reset();
        if (!since) return;
        for (size_t k = 0; k < kKinds; ++k) total += requests[k] = take(g_requests[k]);
        if (total > 0) g_since = std::chrono::steady_clock::now();
    }
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - *since).count();
    std::array<uint64_t, kKinds> bytes{};
    uint64_t all_bytes = 0;
    for (size_t k = 0; k < kKinds; ++k) all_bytes += bytes[k] = take(g_bytes[k]);
    std::string kinds;
    for (size_t k = 0; k < kKinds; ++k) {
        if (!requests[k]) continue;
        const std::string name = k == 0   ? "plain"
                                 : k == 1 ? "zlib"
                                 : k < 18 ? "BC" + std::to_string(k - 2)
                                          : "zlib+BC" + std::to_string(k - 18);
        if (!kinds.empty()) kinds += ", ";
        kinds += name + " " + std::to_string(requests[k]) + " (" + mb(bytes[k]) + " MB)";
    }
    const uint64_t file_sources = take(g_sources[0]), memory_sources = take(g_sources[1]);
    log(Level::Debug, kTarget,
        "dstorage requests, last " + fixed(seconds, 1) + " s: " + std::to_string(total) + " (" + mb(all_bytes) +
            " MB of destination; file sources " + std::to_string(file_sources) + ", memory " +
            std::to_string(memory_sources) + "), failed " + std::to_string(take(g_failed)) + "; by kind: " + kinds);
    uint64_t sizes[kSizes];
    for (size_t i = 0; i < kSizes; ++i) sizes[i] = take(g_by_size[i]);
    log(Level::Debug, kTarget,
        "dstorage destination sizes: to 4 KiB " + std::to_string(sizes[0]) + ", 4-16 KiB " + std::to_string(sizes[1]) +
            ", 16-64 KiB " + std::to_string(sizes[2]) + ", 64-256 KiB " + std::to_string(sizes[3]) +
            ", 256 KiB-1 MiB " + std::to_string(sizes[4]) + ", 1-4 MiB " + std::to_string(sizes[5]) + ", 4-16 MiB " +
            std::to_string(sizes[6]) + ", over 16 MiB " + std::to_string(sizes[7]));
    uint64_t busy = 0;
    std::string served;
    const char* what[kServed] = {"plain", "decoded", "from the store"};
    for (size_t s = 0; s < kServed; ++s) {
        const uint64_t n = take(g_served_n[s]), b = take(g_served_bytes[s]);
        uint64_t ns[kPhases], sum = 0;
        for (size_t p = 0; p < kPhases; ++p) sum += ns[p] = take(g_phase_ns[s][p]);
        busy += sum;
        const auto per = [&](size_t p) { return fixed(double(ns[p]) / 1e6 / double(std::max<uint64_t>(n, 1)), 2); };
        if (!served.empty()) served += "; ";
        served += std::string(what[s]) + " " + std::to_string(n) + " (" + mb(b) + " MB): read " + per(0) + ", inflate " +
                  per(1) + ", unpack " + per(2) + ", write " + per(3) + ", store " + per(4) + " (" +
                  fixed(double(sum) / 1e9, 1) + " s in all)";
    }
    log(Level::Debug, kTarget,
        "dstorage time per request, ms by phase (workers busy on average " + fixed(double(busy) / 1e9 / seconds, 2) +
            "): " + served);
    size_t waiting = 0, running = 0;
    {
        Scheduler& sch = scheduler();
        std::lock_guard lock(sch.lock);
        for (const auto& [_, l] : sch.lanes.lanes) {
            waiting += l.reads.size();
            running += l.running.size();
        }
    }
    const std::string queue_spread = spread(g_queue_us);
    const std::string status_spread = spread(g_status_us);
    log(Level::Debug, kTarget,
        "dstorage waits: in the queue " + queue_spread + "; Submit to status entry " + status_spread + "; queue now " +
            std::to_string(waiting) + " waiting, " + std::to_string(running) +
            " running, most waiting after a Submit " + std::to_string(take(g_depth)) + "; staging refusals " +
            std::to_string(take(g_refused)));
    const uint64_t fetches = take(g_fetches);
    log(Level::Debug, kTarget,
        "dstorage overlapped reads: " + std::to_string(fetches) + " (" + mb(take(g_fetch_bytes)) +
            " MB), ms from issue to completion on average " +
            fixed(double(take(g_fetch_ns)) / 1e6 / double(std::max<uint64_t>(fetches, 1)), 2) +
            ", read again the old way " + std::to_string(take(g_fetch_again)) + ", most in flight " +
            std::to_string(take(g_fetch_most)));
    store::report();
}

}  // namespace

Builtin bcpack_builtin() {
    static const Builtin b = [] {
        Builtin out{};
        vicious_bcpack_builtin(&out.tables, &out.tables_len, &out.source, &out.source_len);
        return out;
    }();
    return b;
}

// VICIOUS_BCPACK_FIX: unset, the console's way (the default); `0` the old
// reading (one pixel early); `report` the old reading with the counts; `1`
// the console's way with the counts.
namespace {
struct Bc7Fix {
    int mode = 2;
    bool counts = false;
};
const Bc7Fix& bc7_fix_read() {
    static const Bc7Fix f = [] {
        Bc7Fix out;
        wchar_t value[16];
        const DWORD n = GetEnvironmentVariableW(L"VICIOUS_BCPACK_FIX", value, 16);
        if (n == 0 || n >= 16) return out;
        const std::wstring v(value, n);
        if (v == L"0") out.mode = 0;
        else if (v == L"report") out = {1, true};
        else if (v == L"1") out = {2, true};
        return out;
    }();
    return f;
}
}  // namespace

int bc7_fix() { return bc7_fix_read().mode; }
bool bc7_fix_counts() { return bc7_fix_read().counts; }

bool oldest_first() {
    static const bool on = [] {
        const auto v = env_trimmed("VICIOUS_DSTORAGE_ORDER");
        return !(v && *v == "fair");
    }();
    return on;
}

// Reading about 2 ns a byte (between the host's file cache and the disk) and
// 50 us a request; decoding by bytes out, in picoseconds a byte: zlib about
// 830 MB/s, BCPack as this decoder runs on one thread (BC1/BC4 about 92 MB/s,
// BC3/BC5 90, BC6/BC7 54; fix-8's measure on the title's streams). A hit in
// the decoded-result store costs far less than this says; it only starts
// earlier.
uint64_t read_cost(const Request& r) {
    const uint64_t read = (r.options & kMemorySource) ? 0 : 2 * uint64_t(r.source_size) + 50'000;
    const uint64_t bc = (r.options & kBcpack) >> 1;
    const bool zlib = (r.options & kZlib) != 0;
    uint64_t per_byte = zlib ? 1'200 : 0;
    if (bc != 0) {
        per_byte = bc == 1 || bc == 4 ? 10'900 : bc == 3 || bc == 5 ? 11'100 : 18'500;
        // The zlib stage inflates the packed stream, smaller than the blocks.
        if (zlib) per_byte += 800;
    }
    return read + uint64_t(r.destination_size) * per_byte / 1000;
}

const Module& module() {
    static const Module m{"dstorage", {"xcrdapi.dll"}, {exported("DStorageGetFactory", get_factory)}};
    return m;
}

}  // namespace vicious::hle::dstorage

using namespace vicious::hle::dstorage;

extern "C" {

void vicious_hle_dstorage_crash_lines(void (*each)(void* context, const char* text, size_t len), void* context) {
    // Nothing when every read of the game's files unpacked.
    const uint64_t damaged = g_damaged_reads.load(std::memory_order_relaxed);
    if (damaged == 0) return;
    const uint64_t zeros = g_zero_reads.load(std::memory_order_relaxed);
    const std::string line =
        "  game files: " + std::to_string(damaged) + " read(s) of the game's files would not unpack" +
        (zeros ? " (" + std::to_string(zeros) + " only zeros)" : std::string()) +
        ": the game's files on this PC look damaged or incomplete. Copy the game's folder again (or verify it), "
        "then start again.";
    each(context, line.data(), line.size());
}

int32_t vicious_hle_dstorage_destination_in_flight(uintptr_t at, size_t len) {
    // Whether a read the layer serves, enqueued and not finished or
    // dropped, writes title memory in [at, at + len) by address: the
    // streaming allocator's question before it hands a released block out
    // again (vicious-gpu's pager).
    Scheduler& s = scheduler();
    const uintptr_t end = at + std::max<size_t>(len, 1) < at ? UINTPTR_MAX : at + std::max<size_t>(len, 1);
    const auto meets = [&](const Range& d) {
        if (!d) return false;
        const uintptr_t a = d->first;
        const uintptr_t stop = a + std::max<size_t>(d->second, 1) < a ? UINTPTR_MAX : a + std::max<size_t>(d->second, 1);
        return a < end && at < stop;
    };
    std::lock_guard lock(s.lock);
    for (const auto& [id, l] : s.lanes.lanes) {
        for (const auto& c : l.unsubmitted)
            if (const auto* read = std::get_if<Read>(&c); read && meets(address_destination(read->request))) return 1;
        for (const auto& w : l.reads)
            if (meets(address_destination(w.request))) return 1;
        for (const auto& [seq, d] : l.running)
            if (meets(d)) return 1;
    }
    return 0;
}

void vicious_hle_dstorage_use_cache(const uint16_t* dir, size_t len) {
    // Keeps BCPack requests' decoded bytes in `dir` (a folder of the cache)
    // across runs.
    store::open(std::wstring(reinterpret_cast<const wchar_t*>(dir), len));
    // And warms the file cache from the pieces the last run read
    // (VICIOUS_READ_WARM), noting this run's there.
    vicious::hle::readwarm::start(std::wstring(reinterpret_cast<const wchar_t*>(dir), len));
}

}  // extern "C"

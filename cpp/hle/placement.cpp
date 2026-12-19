// Which of the host's processors the title runs on.
//
// The console is uniform: eight cores of one kind, two hardware threads
// each, seven of them the title's: the fourteen processors its masks count.
// The title places its threads by those numbers with SetThreadGroupAffinity
// (the five recording threads share 8 to 12). On the console that only keeps
// groups of threads apart; it says nothing of which host cores are the
// better ones, and a host has kinds: cores under a larger shared cache, or
// of a faster class.
//
// VICIOUS_CORES:
// - fast (the default): the threads that run the title are bound to the
//   host's better cores, with the layer's frame threads beside them; the
//   title's masks are not passed on and the host's scheduler spreads those
//   threads over those cores. Every other thread (the pipeline workers, the
//   layer's writers, storage and XMA, the host libraries' threads) runs on
//   all of the process's processors. The process itself is not bound, and a
//   new thread starts with its process's mask, so each thread is bound by
//   itself before it runs anything of its own: the title's main thread
//   first thing, every thread a title image creates (created suspended and
//   bound here), the layer's threads that run title code as each starts, and
//   the layer's frame threads as each starts. A title image's
//   SetThreadAffinityMask is not passed on either.
// - title: nothing bound, and a mask of console processors is translated:
//   each console processor is one host core in the host's order, and the
//   thread may run on every hardware thread of the cores named. A host that
//   cannot give each console processor a core gets no placement.
// - free: nothing is bound and no mask is passed on.
#include "hle/placement.h"

#include <windows.h>

#include <immintrin.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstdlib>
#include <mutex>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "hle/common.h"
#include "hle/registry.h"
#include "bridge/gpuhost.h"
#include "bridge/gpupipeline.h"

namespace vicious::hle::placement {
namespace {

constexpr std::string_view kTarget = "placement";

void info(const std::string& text) { log(Level::Info, kTarget, text); }
void warn(const std::string& text) { log(Level::Warn, kTarget, text); }
void debug(const std::string& text) { log(Level::Debug, kTarget, text); }

// Processors the console gives a title, numbered from 0.
constexpr size_t kConsoleProcessors = 14;

// Why the host has no core for each console processor.
struct NotTold {};
struct Groups {};
struct Few {
    size_t cores;
};
using NoCores = std::variant<NotTold, Groups, Few>;

template <class T>
struct Result {
    std::optional<T> value;
    NoCores why;
};

// The `n` bytes of `bytes` at `at` as a number (little-endian).
uint64_t word(const std::vector<uint8_t>& bytes, size_t at, size_t n) {
    uint64_t v = 0;
    for (size_t i = n; i-- > 0;) v = v << 8 | bytes[at + i];
    return v;
}

constexpr uint32_t kCore = 0;   // RelationProcessorCore
constexpr uint32_t kCache = 2;  // RelationCache

// The host's description of itself by `relation`: of each entry, its bytes.
std::optional<std::vector<std::vector<uint8_t>>> described(uint32_t relation) {
    DWORD len = 0;
    GetLogicalProcessorInformationEx(LOGICAL_PROCESSOR_RELATIONSHIP(relation), nullptr, &len);
    // (In 8-byte words: the entries hold 8-byte masks.)
    std::vector<uint64_t> words((len + 7) / 8);
    if (len == 0 || !GetLogicalProcessorInformationEx(LOGICAL_PROCESSOR_RELATIONSHIP(relation),
                                                      reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(
                                                          words.data()),
                                                      &len))
        return std::nullopt;
    std::vector<uint8_t> bytes(len);
    std::memcpy(bytes.data(), words.data(), len);
    std::vector<std::vector<uint8_t>> entries;
    size_t at = 0;
    while (at + 8 <= bytes.size()) {
        const size_t size = size_t(word(bytes, at + 4, 4));
        if (size < 8 || at + size > bytes.size()) return std::nullopt;
        if (uint32_t(word(bytes, at, 4)) == relation)
            entries.emplace_back(bytes.begin() + ptrdiff_t(at), bytes.begin() + ptrdiff_t(at + size));
        at += size;
    }
    return entries;
}

// The host's cores: of each, its efficiency class and its processors.
Result<std::vector<std::pair<uint8_t, uint64_t>>> classed_cores() {
    // A core's entry with one group: the group count at 30, its mask at 32
    // and its number at 40; the efficiency class at 9.
    constexpr size_t kEntry = 48;
    const auto entries = described(kCore);
    if (!entries) return {std::nullopt, NotTold{}};
    std::vector<std::pair<uint8_t, uint64_t>> found;
    for (const auto& entry : *entries) {
        if (entry.size() < kEntry) return {std::nullopt, NotTold{}};
        if (word(entry, 30, 2) != 1 || word(entry, 40, 2) != 0) return {std::nullopt, Groups{}};
        found.emplace_back(entry[9], word(entry, 32, 8));
    }
    return {std::move(found), NotTold{}};
}

// VICIOUS_ONE_CORE_GROUP=1 (off unset): a host whose cores are alike but stand in
// groups, each under a shared cache of its own, gives the title's threads and the
// frame threads one group: a line two of them share then stays in one cache. The
// other threads keep every processor.
bool one_core_group() {
    const auto v = env_trimmed("VICIOUS_ONE_CORE_GROUP");
    return v && *v == "1";
}

// The host's better cores, as a mask of their processors: of its fastest
// class, those under the largest third-level cache where those caches differ
// in size, else all of that class, or one group of them (above). None where the host does not describe its
// cores, or has several groups.
std::optional<uint64_t> better() {
    // A cache's entry: its level at 8, its size at 12, its processors' mask
    // at 40 and their group at 48.
    constexpr size_t kEntry = 56;
    const auto cores = classed_cores();
    if (!cores.value || cores.value->empty()) return std::nullopt;
    uint8_t fastest = 0;
    for (const auto& c : *cores.value) fastest = std::max(fastest, c.first);
    uint64_t fast = 0;
    for (const auto& c : *cores.value)
        if (c.first == fastest) fast |= c.second;
    std::vector<std::pair<uint64_t, uint64_t>> caches;
    for (const auto& entry : described(kCache).value_or(std::vector<std::vector<uint8_t>>{})) {
        if (entry.size() < kEntry || entry[8] != 3 || word(entry, 48, 2) != 0) continue;
        const uint64_t size = word(entry, 12, 4), mask = word(entry, 40, 8);
        if (mask & fast) caches.emplace_back(size, mask);
    }
    std::optional<uint64_t> largest;
    for (const auto& c : caches) largest = std::max(largest.value_or(0), c.first);
    uint64_t under = 0;
    for (const auto& c : caches)
        if (largest && c.first == *largest) under |= c.second;
    const uint64_t all = (under & fast) ? under & fast : fast;
    if (!one_core_group()) return all;
    // Several largest caches of one size: the cores under the first of them, when
    // they are enough for the console's eight cores of two threads.
    std::optional<uint64_t> first;
    size_t groups = 0;
    for (const auto& c : caches) {
        const uint64_t mask = c.second & fast;
        if (c.first != *largest || mask == 0) continue;
        ++groups;
        if (!first || (mask & (~mask + 1)) < (*first & (~*first + 1))) first = mask;
    }
    return groups > 1 && std::popcount(*first) >= 16 ? *first : all;
}

enum class Mode { Fast, Title, Free };

Mode mode() {
    static const Mode m = [] {
        const auto v = env_trimmed("VICIOUS_CORES");
        Mode mode = Mode::Fast;
        if (v && *v == "title") mode = Mode::Title;
        else if (v && *v == "free") mode = Mode::Free;
        else if (v && *v != "fast")
            warn("thread placement: VICIOUS_CORES=" + *v + " is none of fast, title and free; fast is used");
        if (mode == Mode::Free) info("thread placement: VICIOUS_CORES=free; nothing is bound");
        return mode;
    }();
    return m;
}

std::optional<size_t> chosen() {
    DWORD_PTR allowed = 0, system = 0;
    if (!GetProcessAffinityMask(GetCurrentProcess(), &allowed, &system)) {
        warn("thread placement: the host would not say the process's processors; nothing is bound");
        return std::nullopt;
    }
    const auto fast = better();
    if (!fast) {
        info("thread placement: the host does not describe its cores in one group; nothing is bound");
        return std::nullopt;
    }
    // (Inside what the process was started with.)
    const uint64_t wanted = *fast & uint64_t(allowed);
    if (wanted == 0 || wanted == uint64_t(allowed)) {
        info("thread placement: the host's cores are all alike to the process; nothing is bound processors=" +
             as_quoted(listed(allowed)));
        return std::nullopt;
    }
    info("thread placement: the title's threads and the layer's frame threads are bound to the host's better cores "
         "as each starts; every other thread (pipeline compiles, the layer's writers, storage and XMA, the host "
         "libraries' threads) runs on all of the process's processors bound=" +
         as_quoted(listed(wanted)) + " free=" + as_quoted(listed(allowed)));
    return size_t(wanted);
}

// Threads bound so far: the title's, the layer's frame threads, those bound
// by class (the record side's reserve); and binds the host refused.
std::atomic<uint64_t> g_bound_threads[4];

void bind(HANDLE thread, Side side) {
    if (const auto mask = bound_to()) bind_mask(thread, side, *mask);
}

// Binds `thread` of `class` where the record side's reserve puts it, or, where
// that does not move it, as bind does for `side`.
void bind_class(HANDLE thread, Side side, uint32_t klass) {
    size_t mask = 0;
    if (vicious_hle_record_live_mask(klass, &mask)) {
        if (!bind_mask(thread, Side::Record, mask)) vicious_hle_record_bind_refused();
    } else {
        bind(thread, side);
    }
}

// MXCSR's flush-to-zero (results) and denormals-are-zero (inputs) bits.
constexpr uint32_t kFtzDaz = 0x8000 | 0x0040;

// Whether title threads get the bits: on unless VICIOUS_DENORMALS=keep.
bool flush_denormals() {
    static const bool on = [] {
        const auto v = env_trimmed("VICIOUS_DENORMALS");
        const bool keep = v && equal_ignoring_ascii_case(*v, "keep");
        info(std::string("title threads: denormal floats flushed to zero as on the console (VICIOUS_DENORMALS=keep "
                         "turns it off) flush=") +
             (keep ? "false" : "true"));
        return !keep;
    }();
    return on;
}

// A title thread's start routine and parameter, for title_start.
struct Start {
    LPTHREAD_START_ROUTINE start;
    void* parameter;
};

// Where a title image's new thread starts: the console's floating point mode
// first, then the title's own start routine.
DWORD WINAPI title_start(void* start) {
    const Start s = *static_cast<Start*>(start);
    delete static_cast<Start*>(start);
    console_float_mode();
    return s.start(s.parameter);
}

// title_thread for a layer thread that does a frame's work.
void frame_thread() {
    if (vicious_hle_record_on()) {
        const uint32_t klass = vicious_hle_record_frame_thread_class();
        vicious_hle_record_register(GetCurrentThread(), klass, 0, 0);
        bind_class(GetCurrentThread(), Side::Layer, klass);
        return;
    }
    bind(GetCurrentThread(), Side::Layer);
}

// The report's line, when threads were bound since the last one.
void report() {
    static std::mutex lock;
    static uint64_t said[4] = {};
    uint64_t now[4];
    for (int i = 0; i < 4; ++i) now[i] = g_bound_threads[i].load(std::memory_order_relaxed);
    std::lock_guard guard(lock);
    if (std::equal(now, now + 4, said)) return;
    std::copy(now, now + 4, said);
    debug("thread placement: bound so far: " + std::to_string(now[0]) + " title threads, " + std::to_string(now[1]) +
          " frame threads, " + std::to_string(now[2]) + " by class; " + std::to_string(now[3]) + " binds refused");
}

bool warm_over() { return vicious_gpu_pipeline_warm_over() != 0; }

const char* bulk_text(BulkMode m) {
    switch (m) {
        case BulkMode::Report: return "Report";
        case BulkMode::On: return "On";
        case BulkMode::AfterWarm: return "AfterWarm";
        default: return "Off";
    }
}

Result<std::array<uint64_t, kConsoleProcessors>> host_cores() {
    const auto found = classed_cores();
    if (!found.value) return {std::nullopt, found.why};
    if (found.value->empty()) return {std::nullopt, NotTold{}};
    uint8_t fastest = 0;
    for (const auto& c : *found.value) fastest = std::max(fastest, c.first);
    std::vector<uint64_t> masks;
    for (const auto& c : *found.value)
        if (c.first == fastest && c.second != 0) masks.push_back(c.second);
    std::stable_sort(masks.begin(), masks.end(),
                     [](uint64_t a, uint64_t b) { return _tzcnt_u64(a) < _tzcnt_u64(b); });
    if (masks.size() < kConsoleProcessors) return {std::nullopt, Few{masks.size()}};
    std::array<uint64_t, kConsoleProcessors> out{};
    std::copy_n(masks.begin(), kConsoleProcessors, out.begin());
    return {out, NotTold{}};
}

// The host's cores of its fastest kind in its order, one for each console
// processor.
const Result<std::array<uint64_t, kConsoleProcessors>>& cores() {
    static const auto c = [] {
        auto r = host_cores();
        if (r.value) {
            std::string list;
            for (size_t i = 0; i < r.value->size(); ++i) list += (i ? ", " : "") + listed((*r.value)[i]);
            info("thread placement: a console processor is a host core; console processors 0 to " +
                 std::to_string(kConsoleProcessors - 1) + " are the host's processors " + list);
        } else {
            std::string why;
            if (std::holds_alternative<NotTold>(r.why)) why = "it would not describe its cores";
            else if (std::holds_alternative<Groups>(r.why)) why = "its processors are in more than one group";
            else why = "it has " + std::to_string(std::get<Few>(r.why).cores) + " cores of its fastest kind";
            info("thread placement: the host has no core for each of the console's " +
                 std::to_string(kConsoleProcessors) + " processors (" + why +
                 "); the title's placement of its threads is not passed on");
        }
        return r;
    }();
    return c;
}

// What becomes of a mask the title places a thread with, in title mode.
struct Host {
    uint64_t mask;
};
struct Dropped {};
struct AsItIs {};
using Placed = std::variant<Host, Dropped, AsItIs>;

Placed placed(uint64_t mask) {
    if (mask == 0 || mask >> kConsoleProcessors != 0) return AsItIs{};
    const auto& c = cores();
    if (!c.value) return Dropped{};
    uint64_t host = 0;
    for (size_t k = 0; k < kConsoleProcessors; ++k)
        if (mask >> k & 1) host |= (*c.value)[k];
    return Host{host};
}

// Each mask of console processors the title places threads with, said once.
void said(uint64_t mask, std::optional<uint64_t> host, bool done) {
    static std::mutex lock;
    static std::vector<uint64_t> seen;
    std::lock_guard guard(lock);
    if (std::find(seen.begin(), seen.end(), mask) != seen.end()) return;
    seen.push_back(mask);
    if (host)
        debug("thread placement: the title places a thread on console processors; it runs on the host's console=" +
              as_quoted(listed(mask)) + " host=" + as_quoted(listed(*host)) + " accepted=" + (done ? "true" : "false"));
    else
        debug("thread placement: the title places a thread on console processors; not passed on console=" +
              as_quoted(listed(mask)));
}

// ---- The process's wake boost (VICIOUS_PRIORITY_BOOST) -------------------
//
// The title turns the host's wake boost off for the whole process at its
// start (0x1421b5cf7), so the layer's threads lose it too. Unset: keep. 0 or
// off: passed on as asked; report: counted and said, passed on; keep: a call
// asking it off is answered done and not passed on (counted); one asking it
// on is passed on.
enum class Boost { Off, Report, Keep };

Boost boost_mode() {
    static const Boost m = [] {
        const auto v = env_trimmed("VICIOUS_PRIORITY_BOOST");
        if (!v) return Boost::Keep;
        if (v->empty() || *v == "0" || *v == "off") return Boost::Off;
        if (*v == "report") return Boost::Report;
        if (*v == "keep") return Boost::Keep;
        warn("priority boost: VICIOUS_PRIORITY_BOOST=" + *v + " is neither report nor keep; off");
        return Boost::Off;
    }();
    return m;
}

const char* boost_text() {
    switch (boost_mode()) {
        case Boost::Report: return "report";
        case Boost::Keep: return "keep";
        default: return "unset";
    }
}

// The title's SetProcessPriorityBoost calls: all, asking it off, not passed on.
std::atomic<uint64_t> g_boost_calls[3];
// What the title last asked: 0 nothing, 1 the boost on, 2 off.
std::atomic<uint64_t> g_boost_asked{0};

void boost_start() {
    if (boost_mode() == Boost::Off) return;
    info(std::string("priority boost (VICIOUS_PRIORITY_BOOST=") + boost_text() + "): " +
         (boost_mode() == Boost::Keep
              ? "the title's calls asking the wake boost off are answered done and not passed on"
              : "the title's calls are counted and passed on as asked") +
         "; the process's wake boost is " + boost_now_text() + " now; a line at each of the title's calls and at exit");
    std::atexit([] {
        info(std::string("priority boost (VICIOUS_PRIORITY_BOOST=") + boost_text() +
             ", at exit): the title's SetProcessPriorityBoost calls " + std::to_string(g_boost_calls[0].load()) +
             ", asking the boost off " + std::to_string(g_boost_calls[1].load()) + ", not passed on " +
             std::to_string(g_boost_calls[2].load()) + "; the process's wake boost is " + boost_now_text() + " now");
    });
}

// ---- The title's calls ----------------------------------------------------

constexpr DWORD kCreateSuspended = 4;

// The title's threads by id, in the order they were made (the first 256):
// the thread sampler's list (cpp\app\simsample.cpp).
constexpr size_t kTitleThreads = 256;
std::atomic<uint32_t> g_title_threads[kTitleThreads];
std::atomic<size_t> g_title_thread_count{0};

HANDLE noted(HANDLE thread) {
    if (!thread) return thread;
    if (const DWORD id = GetThreadId(thread)) {
        const size_t i = g_title_thread_count.fetch_add(1, std::memory_order_relaxed);
        if (i < kTitleThreads) g_title_threads[i].store(id, std::memory_order_release);
    }
    return thread;
}

// A title image's new thread, bound where the title's threads run before it
// runs: created suspended, bound, then let go unless the title asked for it
// suspended.
HANDLE WINAPI create_thread(SECURITY_ATTRIBUTES* attributes, SIZE_T stack, LPTHREAD_START_ROUTINE start,
                            void* parameter, DWORD flags, DWORD* id) {
    const uintptr_t original_start = reinterpret_cast<uintptr_t>(start);
    const uintptr_t original_parameter = reinterpret_cast<uintptr_t>(parameter);
    const bool sorted = vicious_hle_record_on() != 0;
    // The title's start routine behind ours, which sets the console's
    // floating point mode first.
    Start* wrapped = nullptr;
    if (start && flush_denormals()) {
        wrapped = new Start{start, parameter};
        start = title_start;
        parameter = wrapped;
    }
    auto free_if_not_made = [&](HANDLE thread) {
        if (!thread && wrapped) delete wrapped;
        return thread;
    };
    if (!bound_to() && !sorted)
        return noted(free_if_not_made(CreateThread(attributes, stack, start, parameter, flags, id)));
    HANDLE thread = free_if_not_made(CreateThread(attributes, stack, start, parameter, flags | kCreateSuspended, id));
    if (!thread) return thread;
    if (sorted) {
        // (Before it runs: its priority under `1` too.)
        uint32_t klass = 0;
        size_t detail = 0;
        vicious_hle_record_title_class(original_start, original_parameter, &klass, &detail);
        vicious_hle_record_register(thread, klass, detail, 1);
        vicious_hle_record_created(thread, klass);
        bind_class(thread, Side::Title, klass);
    } else {
        bind(thread, Side::Title);
    }
    noted(thread);
    if (!(flags & kCreateSuspended)) ResumeThread(thread);
    return thread;
}

// A title image's mask for a thread: in fast mode not passed on (the answer
// is the mask the thread is taken to have); otherwise the host's call.
DWORD_PTR WINAPI set_thread_affinity_mask(HANDLE thread, DWORD_PTR mask) {
    static std::once_flag said_once;
    if (vicious_hle_record_on()) vicious_hle_record_title_affinity(thread);
    if (const auto bound = bound_to()) {
        std::call_once(said_once, [&] {
            debug("thread placement: a title image places a thread with SetThreadAffinityMask; not passed on asked=" +
                  as_quoted(listed(mask)));
        });
        return *bound;
    }
    return SetThreadAffinityMask(thread, mask);
}

// The title's placement of a thread: not passed on, or translated from the
// console's processors to the host's, by the mode.
BOOL WINAPI set_thread_group_affinity(HANDLE thread, const GROUP_AFFINITY* affinity, GROUP_AFFINITY* previous) {
    if (vicious_hle_record_on()) vicious_hle_record_title_affinity(thread);
    if (!affinity) return SetThreadGroupAffinity(thread, affinity, previous);
    GROUP_AFFINITY asked;
    std::memcpy(&asked, affinity, sizeof asked);
    const Placed p = mode() == Mode::Title ? placed(uint64_t(asked.Mask)) : Placed{Dropped{}};
    if (std::holds_alternative<AsItIs>(p)) return SetThreadGroupAffinity(thread, affinity, previous);
    if (const auto* host = std::get_if<Host>(&p)) {
        // (The group as the title has it: it reads the thread's own first,
        // and the cores are all of group 0.)
        GROUP_AFFINITY to = asked;
        to.Mask = KAFFINITY(host->mask);
        const BOOL done = SetThreadGroupAffinity(thread, &to, previous);
        said(uint64_t(asked.Mask), host->mask, done != 0);
        return done;
    }
    said(uint64_t(asked.Mask), std::nullopt, true);
    if (!previous) return 1;
    // What the thread has, as the call would have told it.
    return GetThreadGroupAffinity(thread, previous);
}

// A title image's priority for a thread: the host's call as it is, unless
// VICIOUS_RECORD_SIDE counts it by class (and may hold the render and
// recording threads at their mapped level).
BOOL WINAPI set_thread_priority(HANDLE thread, int priority) {
    if (!vicious_hle_record_on()) return SetThreadPriority(thread, priority);
    return vicious_hle_record_title_priority(thread, priority);
}

BOOL WINAPI set_process_priority_boost(HANDLE process, BOOL disable) {
    const Boost m = boost_mode();
    if (m == Boost::Off && !vicious_hle_record_boost_cycle()) return SetProcessPriorityBoost(process, disable);
    g_boost_calls[0].fetch_add(1, std::memory_order_relaxed);
    if (disable) g_boost_calls[1].fetch_add(1, std::memory_order_relaxed);
    g_boost_asked.store(disable ? 2 : 1, std::memory_order_relaxed);
    const DWORD pid = GetProcessId(process);
    const bool own = pid != 0 && pid == GetCurrentProcessId();
    const bool arm = vicious_hle_record_boost_arm_now() != 0;
    const std::string fields = " disable=" + std::to_string(disable) + " own_process=" + (own ? "true" : "false");
    if (disable && (m == Boost::Keep || arm)) {
        g_boost_calls[2].fetch_add(1, std::memory_order_relaxed);
        if (arm) vicious_hle_record_boost_call_held();
        info(std::string("priority boost (VICIOUS_PRIORITY_BOOST=") + boost_text() +
             (arm ? ", the record-side cycle's boost arm" : "") +
             "): the title's SetProcessPriorityBoost asks the wake boost off; answered done, not passed on" + fields +
             " calls=" + std::to_string(g_boost_calls[0].load()) + " boost_now=" + as_quoted(boost_now_text()));
        return 1;
    }
    const BOOL done = SetProcessPriorityBoost(process, disable);
    info(std::string("priority boost (VICIOUS_PRIORITY_BOOST=") + boost_text() +
         "): the title's SetProcessPriorityBoost, passed on as asked" + fields + " done=" + std::to_string(done) +
         " calls=" + std::to_string(g_boost_calls[0].load()) + " boost_now=" + as_quoted(boost_now_text()));
    return done;
}

}  // namespace

std::string listed(uint64_t mask) {
    std::string out;
    int n = 0;
    while (n < 64) {
        if (!(mask >> n & 1)) {
            ++n;
            continue;
        }
        const int first = n;
        while (n < 64 && (mask >> n & 1)) ++n;
        if (!out.empty()) out += ", ";
        out += n - 1 == first ? std::to_string(first) : std::to_string(first) + "-" + std::to_string(n - 1);
    }
    return out;
}

std::optional<size_t> bound_to() {
    static const std::optional<size_t> b = mode() == Mode::Fast ? chosen() : std::nullopt;
    return b;
}

bool bind_mask(HANDLE thread, Side side, size_t mask) {
    if (SetThreadAffinityMask(thread, mask) == 0) {
        if (g_bound_threads[3].fetch_add(1, std::memory_order_relaxed) == 0)
            warn("thread placement: the host refused to bind a thread; it runs on all of the process's processors "
                 "error=" +
                 os_error_text(GetLastError()));
        return false;
    }
    g_bound_threads[size_t(side)].fetch_add(1, std::memory_order_relaxed);
    return true;
}

void console_float_mode() {
    if (!flush_denormals()) return;
    _mm_setcsr(_mm_getcsr() | kFtzDaz);
}

void title_thread() {
    console_float_mode();
    if (vicious_hle_record_on()) {
        // (The first is the title's main thread.)
        vicious_hle_record_register(GetCurrentThread(), vicious_hle_record_title_thread_class(), 0, 0);
    }
    bind(GetCurrentThread(), Side::Title);
}

void start() {
    if (bound_to()) {
        vicious_gpu_hostdev_on_frame_thread(frame_thread);
        if (vicious_hle_diagnostics()) vicious_gpu_hostdev_on_report(report);
    } else if (vicious_hle_record_on()) {
        // (Sorted and counted; nothing is bound.)
        vicious_gpu_hostdev_on_frame_thread(frame_thread);
    }
    vicious_hle_record_start();
    boost_start();
}

BulkMode bulk_mode() {
    static const BulkMode m = [] {
        const auto v = env_trimmed("VICIOUS_BULK_CORES");
        if (!v || v->empty() || *v == "0") return BulkMode::Off;
        if (*v == "report") return BulkMode::Report;
        if (*v == "1") return BulkMode::On;
        if (*v == "after_warm") return BulkMode::AfterWarm;
        warn("bulk cores: VICIOUS_BULK_CORES=" + *v + " is none of report, 1 and after_warm; off");
        return BulkMode::Off;
    }();
    return m;
}

std::optional<size_t> slow_cores() {
    static const std::optional<size_t> s = []() -> std::optional<size_t> {
        DWORD_PTR allowed = 0, system = 0;
        if (!GetProcessAffinityMask(GetCurrentProcess(), &allowed, &system)) return std::nullopt;
        const auto cores = classed_cores();
        if (!cores.value || cores.value->empty()) return std::nullopt;
        uint8_t fastest = 0;
        for (const auto& c : *cores.value) fastest = std::max(fastest, c.first);
        if (std::all_of(cores.value->begin(), cores.value->end(), [&](const auto& c) { return c.first == fastest; }))
            return std::nullopt;
        uint64_t slow = 0;
        for (const auto& c : *cores.value)
            if (c.first != fastest) slow |= c.second;
        slow &= uint64_t(allowed);
        if (slow == 0 || slow == uint64_t(allowed)) return std::nullopt;
        return size_t(slow);
    }();
    return s;
}

void bulk_pool(std::string_view pool, size_t threads) {
    const BulkMode m = bulk_mode();
    if (m == BulkMode::Off) return;
    const std::string fields =
        " pool=" + as_quoted(pool) + " threads=" + std::to_string(threads) + " mode=" + bulk_text(m);
    if (const auto mask = slow_cores())
        info(std::string("bulk cores (VICIOUS_BULK_CORES): this pool's workers ") +
             (m == BulkMode::Report ? "would be bound (report: nothing bound)" : "are bound") + " to the slow cores" +
             fields + " mask=" + hex(*mask) + " processors=" + as_quoted(listed(*mask)));
    else
        info("bulk cores (VICIOUS_BULK_CORES): the host has no slow cores apart from its fast ones (not hybrid); "
             "nothing is bound" +
             fields);
}

void bulk_thread(std::string_view pool) {
    thread_local bool done = false;
    if (done) return;
    const BulkMode m = bulk_mode();
    const auto mask = slow_cores();
    if (!mask || !(m == BulkMode::On || m == BulkMode::AfterWarm)) {
        done = true;
        return;
    }
    if (m == BulkMode::AfterWarm && !warm_over()) return;
    done = true;
    static std::atomic<uint64_t> bound{0}, refused{0};
    const DWORD_PTR before = SetThreadAffinityMask(GetCurrentThread(), *mask);
    if (before == 0) {
        if (refused.fetch_add(1, std::memory_order_relaxed) == 0)
            warn("bulk cores: the host refused to bind a worker; it runs on all of the process's processors pool=" +
                 as_quoted(pool) + " error=" + os_error_text(GetLastError()));
        return;
    }
    const uint64_t n = bound.fetch_add(1, std::memory_order_relaxed) + 1;
    static std::mutex lock;
    static std::vector<std::string> said_pools;
    std::lock_guard guard(lock);
    if (std::find(said_pools.begin(), said_pools.end(), pool) != said_pools.end()) return;
    said_pools.emplace_back(pool);
    info("bulk cores: a worker of this pool is bound to the slow cores (the first of the pool) pool=" +
         as_quoted(pool) + " before=" + as_quoted(listed(before)) + " now=" + as_quoted(listed(*mask)) +
         " bulk_threads_bound_so_far=" + std::to_string(n));
}

bool boost_disabled_as_passed() {
    return g_boost_asked.load(std::memory_order_relaxed) == 2 && boost_mode() != Boost::Keep;
}

std::optional<bool> boost_now() {
    BOOL disabled = 0;
    if (!GetProcessPriorityBoost(GetCurrentProcess(), &disabled)) return std::nullopt;
    return disabled != 0;
}

const char* boost_now_text() {
    const auto b = boost_now();
    if (!b) return "not told";
    return *b ? "off" : "on";
}

bool set_boost(int disable) {
    return SetProcessPriorityBoost(GetCurrentProcess(), disable) != 0 && boost_now() == std::optional<bool>(disable != 0);
}

const Module& module() {
    static const Module m{
        "placement",
        {"kernel32.dll", "kernelbase.dll", "api-ms-win-core-processtopology-*", "api-ms-win-core-processthreads-*"},
        {
            exported("SetThreadGroupAffinity", set_thread_group_affinity),
            exported("SetThreadAffinityMask", set_thread_affinity_mask),
            exported("CreateThread", create_thread),
            exported("SetThreadPriority", set_thread_priority),
            exported("SetProcessPriorityBoost", set_process_priority_boost),
        },
    };
    return m;
}

// The title's threads made so far (up to `most` of their ids in `ids`):
// their count.
size_t title_threads(uint32_t* ids, size_t most) {
    const size_t n = std::min(g_title_thread_count.load(std::memory_order_acquire), kTitleThreads);
    size_t out = 0;
    for (size_t i = 0; i < n && out < most; ++i)
        if (const uint32_t id = g_title_threads[i].load(std::memory_order_acquire)) ids[out++] = id;
    return out;
}

}  // namespace vicious::hle::placement

using namespace vicious::hle;

extern "C" {

void vicious_hle_placement_start(void) { placement::start(); }
void vicious_hle_placement_title_thread(void) { placement::title_thread(); }
size_t vicious_hle_title_threads(uint32_t* ids, size_t most) { return placement::title_threads(ids, most); }
int32_t vicious_hle_placement_slow_cores(size_t* mask) {
    const auto m = placement::slow_cores();
    if (!m) return 0;
    *mask = *m;
    return 1;
}
int32_t vicious_hle_placement_bound_to(size_t* mask) {
    const auto m = placement::bound_to();
    if (!m) return 0;
    *mask = *m;
    return 1;
}
int32_t vicious_hle_placement_bind_mask(void* thread, uint32_t side, size_t mask) {
    return placement::bind_mask(thread, placement::Side(side), mask) ? 1 : 0;
}
int32_t vicious_hle_placement_boost_disabled_as_passed(void) { return placement::boost_disabled_as_passed() ? 1 : 0; }
int32_t vicious_hle_placement_set_boost(int32_t disable) { return placement::set_boost(disable) ? 1 : 0; }
int32_t vicious_hle_placement_boost_kept(void) {
    return vicious::hle::placement::boost_mode() == vicious::hle::placement::Boost::Keep ? 1 : 0;
}
const char* vicious_hle_placement_boost_now_text(void) { return placement::boost_now_text(); }
size_t vicious_hle_placement_listed(uint64_t mask, char* out, size_t room) {
    const std::string s = placement::listed(mask);
    if (out && room >= s.size()) std::memcpy(out, s.data(), s.size());
    return s.size();
}

}  // extern "C"

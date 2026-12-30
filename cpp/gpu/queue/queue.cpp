// Command queues. Submitted lists run on the host GPU and are waited for,
// so fence signals complete at once.
#include "gpu/queue/queue.h"

#include "bridge/gpuhost.h"
#include "core/calltimes.h"
#include "core/pc.h"

#include <windows.h>

#include <algorithm>
#include <bit>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <format>
#include <memory>
#include <mutex>
#include <span>
#include <system_error>
#include <thread>
#include <utility>
#include <variant>

#include "bridge/gpucommands.h"
#include "bridge/gpudescriptor.h"
#include "bridge/gpudrawtables.h"
#include "bridge/gpumem.h"
#include "bridge/gpumirror.h"
#include "bridge/gpupipeline.h"
#include "bridge/gpupresent.h"
#include "bridge/gpurender.h"
#include "bridge/gpuresource.h"
#include "bridge/gpustall.h"
#include "gpu/common.h"
#include "gpu/list/list.h"
#include "gpu/mirror/shared.h"

#ifdef VICIOUS_TRACY
#include "bridge/tracy.h"
#endif

// Frames presented so far, under its C name (gpuqueue.h): read with no call.
extern "C" {
std::atomic<uint64_t> vicious_gpu_queue_frames{0};
}

namespace vicious::gpu::queue {

namespace {

constexpr auto RELAXED = std::memory_order_relaxed;
constexpr auto SEQ = std::memory_order_seq_cst;

// The object kind of the queue's table (object.cpp `QUEUE`).
constexpr size_t QUEUE = 8;

constexpr Iid QUEUE_IIDS[4] = {
    guid(0x0ec870a6, 0x5d7e, 0x4c22, {0x8c, 0xfc, 0x5b, 0xaa, 0xe0, 0x76, 0x16, 0xed}),
    PAGEABLE_IIDS[0], PAGEABLE_IIDS[1], PAGEABLE_IIDS[2]};

struct QueueDesc {
    uint32_t kind = 0;
    int32_t priority = 0;
    uint32_t flags = 0;
    uint32_t nodes = 0;
};

// The console's queue description: an engine or pipe and a queue on it in
// place of PC's priority and node mask.
struct QueueDescX {
    uint32_t kind = 0;
    uint32_t flags = 0;
    uint32_t engine_or_pipe = 0;
    uint32_t queue = 0;
};

// Whether a fence has stood at a value since a wait for it was made: it may be
// set back before the queue is looked at again. Lives no longer than its fence.
struct Watch {
    const void* fence;
    std::atomic<bool> met{false};
    Watch(const void* f, uint64_t value) : fence(f) { vicious_gpu_fence_watch(f, value, &met); }
    Watch(const Watch&) = delete;
    Watch& operator=(const Watch&) = delete;
    ~Watch() { vicious_gpu_fence_unwatch(fence, &met); }
};

// One thing a waiting queue holds back.
// The queue waits for the fence (its address) to reach the value.
struct HeldWait {
    size_t fence;
    uint64_t value;
    FenceRef keep;
    std::unique_ptr<Watch> watch;  // (let go before `keep`)
};
// A list of the next submission waits for a memory value.
struct HeldValue {
    list::ValueWait wait;
};
// A submission: the lists' host sides, taken from the title's lists (which
// it may reset meanwhile), and the order they run in; and per host queue
// (queues.cpp) the fence value from which the card has run what came
// before the bottom-of-pipe write that met a wait before it (value_met; 0:
// none).
struct HeldRun {
    std::vector<list::Detached> lists;
    std::vector<size_t> order;
    std::array<uint64_t, 2> after{};
};
// A signal of the queue's, due after what it holds before it.
struct HeldSignal {
    size_t fence;
    uint64_t value;
    FenceRef keep;
};
using Held = std::variant<HeldWait, HeldValue, HeldRun, HeldSignal>;

// The title reads the list type right after the header.
struct Queue {
    Object object;
    uint32_t kind = 0;
    QueueDesc desc{};
    // What the queue was given after a wait for a fence that had not been
    // reached, in order; it runs when the fence gets there.
    std::mutex held_lock;
    std::deque<Held> held;
    // Per host queue, what the next submission goes behind: a wait that was
    // passed on the card, its signal still behind work in the air, when no
    // submission stood behind it yet (HeldRun::after of the one to come).
    std::array<uint64_t, 2> behind{};
    // Taken by that submission, `held_lock` held.
    std::array<uint64_t, 2> take_behind() { return std::exchange(behind, {}); }
};
static_assert(offsetof(Queue, kind) == 0x10);

Queue& queue(const void* self) {
    return *static_cast<Queue*>(const_cast<void*>(self));
}

// The queues that hold something (their addresses). A queue is taken off it
// and freed with this lock and RELEASING held (release): who reads a queue
// through it holds one of the two.
std::mutex WAITING_LOCK;
std::vector<size_t> WAITING;

// One pass of release_held at a time. A queue's own submissions keep their
// order without it: a pass holds the queue's held lock from taking a
// submission off its front until the submission is sent, so a second pass
// cannot send the one behind it first. What it orders is the pass's last
// word, STANDS_AT_VALUE: each pass says whether a queue is left standing at
// an unmet memory value, and with two passes at once an older pass's "no"
// could land after a newer pass's "yes", and the watcher (watch_values)
// would sleep while a queue stands at the gate. It is held for the whole
// pass, waits for the card included, and is not narrowed: every wait for the
// card inside a pass is also under the host's submission lock (a submission
// sent or waited for, a settle for a value wait), which any caller that
// could send work needs as well, so a narrower lock would free no one to
// send. It also keeps a queue from being freed while a pass reads it from
// its copy of WAITING (release).
std::mutex RELEASING;

// The submit path's zones in the profiler (submitzones.cpp, its places by
// number; the profiling build) and their time (VICIOUS_SUBMIT_TIMES).
constexpr uint32_t PLACE_QUEUE = 17, PLACE_RELEASE = 21, PLACE_PRESENT = 22, PLACE_SIGNAL = 23, PLACE_WAIT = 24;

struct Zones {
    vicious_gpu_zones_opened opened{};
    explicit Zones(uint32_t place) { vicious_gpu_zones_enter(place, &opened); }
    ~Zones() { vicious_gpu_zones_leave(&opened); }
    Zones(const Zones&) = delete;
    Zones& operator=(const Zones&) = delete;
};

// The title made the call `what` (framewaits.cpp: 0 execute, 1 signal, 2
// wait, 3 present) on this thread: timed until this goes; with
// VICIOUS_SUBMIT_SPLIT an ExecuteCommandLists is placed in its frame.
struct Timed {
    vicious_gpu_split_timed_t split{};
    bool split_on = false;
    uint64_t token = 0;
    explicit Timed(uint32_t what) {
        if (what == 0) {
            split_on = vicious_gpu_split_execute(&split) != 0;
            vicious_gpu_core_role_tick(1);
        }
        token = vicious_gpu_framewaits_call(what);
    }
    ~Timed() {
        vicious_gpu_framewaits_done(token);
        if (split_on) vicious_gpu_split_execute_end(&split);
    }
    Timed(const Timed&) = delete;
    Timed& operator=(const Timed&) = delete;
};
constexpr uint32_t CALL_EXECUTE = 0, CALL_SIGNAL = 1, CALL_WAIT = 2, CALL_PRESENT = 3;

// Notes in this thread's slot that it is doing `what` until it goes
// (stall.cpp; 1 a kept thread with nothing to do).
struct Noted {
    uint64_t before[3] = {};
    bool noted = false;
    explicit Noted(uint32_t what) { noted = vicious_gpu_stall_doing(what, 0, before) != 0; }
    ~Noted() {
        if (noted) vicious_gpu_stall_undo(before);
    }
    Noted(const Noted&) = delete;
    Noted& operator=(const Noted&) = delete;
};
constexpr uint32_t DOING_IDLE = 1;

// ---- async submission (VICIOUS_ASYNC_SUBMIT, on unless "0") ----
//
// The title's ExecuteCommandLists, Signal, Wait and present on a queue
// return at once: the thread "vicious submit" runs them in the order they
// were made, so the title's thread goes on with its next work while ours
// prepares and sends. What a call reads of the title's objects that the
// title may change once it returns is taken before it returns: the lists'
// host sides (list::detach), a present's planes. Fences are set only behind
// the work, as before, so a title that waits for one waits for our thread
// too. At most one present is queued: the next waits for it, so the title
// runs at most a frame ahead of what is sent. Only with the host's late
// sends (the lists are sent and not waited for).

// One call handed to the submit thread (move-only: it owns the lists).
class Job {
public:
    template <typename F>
    explicit Job(F f) : run_(std::make_unique<Of<F>>(std::move(f))) {}
    void operator()() { run_->run(); }

private:
    struct Base {
        virtual ~Base() = default;
        virtual void run() = 0;
    };
    template <typename F>
    struct Of final : Base {
        F f;
        explicit Of(F g) : f(std::move(g)) {}
        void run() override { f(); }
    };
    std::unique_ptr<Base> run_;
};

// Whether this thread is the submit thread.
thread_local bool ON_SENDER = false;

// The calls handed to it so far, and those it has run.
std::atomic<uint64_t> HANDED{0}, HANDED_RUN{0};

bool async_on() {
    static const bool on = env("VICIOUS_ASYNC_SUBMIT") != "0";
    return on && vicious_gpu_host_late() != 0;
}

// Whether a queue call made on this thread goes to the submit thread.
bool hand_over() { return async_on() && !ON_SENDER; }

// The submit thread: the calls handed to it, in order. Made at the first
// call; never ended (it waits until the process exits).
class Sender {
public:
    static Sender& get() {
        static Sender* made = new Sender();
        return *made;
    }

    // Queues `job`. A present waits for the one before it to have run.
    void post(Job job, bool present) {
        std::unique_lock g(lock_);
        if (present) {
            if (presents_ != 0) {
                const auto from = std::chrono::steady_clock::now();
                ran_wait(g, [&] { return presents_ == 0; });
                stood_us_ += uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
                                          std::chrono::steady_clock::now() - from)
                                          .count());
            }
            presents_++;
        }
        jobs_.push_back(Item{std::move(job), present, std::chrono::steady_clock::now()});
        posted_++;
        HANDED.fetch_add(1, std::memory_order_acq_rel);
        most_ = std::max<uint64_t>(most_, jobs_.size());
        // (Awake it finds the job by itself; woken, it finds the lock free.)
        const bool wake = std::exchange(sleeps_, false);
        g.unlock();
        if (wake) work_.notify_one();
    }

    // Waits until every call queued so far has run (nothing on the submit
    // thread itself).
    void drain() {
        if (ON_SENDER) return;
        std::unique_lock g(lock_);
        const uint64_t target = posted_;
        if (finished_ >= target) return;
        const auto from = std::chrono::steady_clock::now();
        ran_wait(g, [&] { return finished_ >= target; });
        drained_us_ += uint64_t(
            std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - from).count());
    }

    // Since the last call: calls run, microseconds the thread ran them, the
    // title stood at a present for the one before, at a drain; the most
    // queued at once.
    std::array<uint64_t, 5> take() {
        std::lock_guard g(lock_);
        std::array<uint64_t, 5> out{finished_ - reported_, busy_us_, stood_us_, drained_us_, most_};
        reported_ = finished_;
        busy_us_ = stood_us_ = drained_us_ = 0;
        most_ = jobs_.size();
        return out;
    }

private:
    struct Item {
        Job job;
        bool present;
        std::chrono::steady_clock::time_point posted;
    };

    // VICIOUS_SUBMIT_TIMES: what this thread did from one present to the
    // next, said at a present LATE after the one before (at most LATE_MOST a
    // run): whether it had work, waited for the title's calls, or stood in
    // one.
    static constexpr std::chrono::milliseconds LATE{80};
    static constexpr uint32_t LATE_MOST = 200;
    void late_said(const Item& item, std::chrono::steady_clock::time_point began,
                   std::chrono::steady_clock::time_point ended) {
        const auto ms = [](std::chrono::steady_clock::duration d) {
            return std::chrono::duration<double, std::milli>(d).count();
        };
        ran_++;
        ran_for_ += ended - began;
        if (ended - began > longest_) {
            longest_ = ended - began;
            longest_at_ = ran_;
        }
        if (!item.present) return;
        if (shown_ != std::chrono::steady_clock::time_point{} && ended - shown_ >= LATE && late_n_ < LATE_MOST) {
            late_n_++;
            logf(Level::Info, TARGET,
                 "a late present (VICIOUS_SUBMIT_TIMES): {:.1f} ms after the one before; the title made the call {:.1f} "
                 "ms after its last one, it stood {:.1f} ms behind earlier calls and ran {:.1f} ms; since the present "
                 "before, {} calls ran for {:.1f} ms in all, the longest (call {}) {:.1f} ms",
                 ms(ended - shown_), ms(item.posted - present_posted_), ms(began - item.posted), ms(ended - began),
                 ran_, ms(ran_for_), longest_at_, ms(longest_));
        }
        shown_ = ended;
        present_posted_ = item.posted;
        ran_ = longest_at_ = 0;
        ran_for_ = longest_ = {};
    }
    std::chrono::steady_clock::time_point shown_{}, present_posted_{};
    std::chrono::steady_clock::duration ran_for_{}, longest_{};
    uint64_t ran_ = 0, longest_at_ = 0;
    uint32_t late_n_ = 0;

    Sender() {
        std::thread([this] { run(); }).detach();
    }

    // Waits, `lock_` held by `g`, until `there()`: counted, so that the
    // thread wakes nobody after a call no one waits for.
    template <typename F>
    void ran_wait(std::unique_lock<std::mutex>& g, F there) {
        waiting_++;
        done_.wait(g, there);
        waiting_--;
    }

    // The next call's arrival, `lock_` held by `g` before and after. A frame
    // hands over some seventeen calls, most a few hundredths of a
    // millisecond apart: the thread looks for LOOK before it sleeps, since a
    // sleep and its wake cost the caller and it more. After EMPTY looks in
    // vain it sleeps at once, until a call comes within SOON of a sleep's
    // start again; with few processors it never looks.
    static constexpr std::chrono::microseconds LOOK{100}, SOON{500};
    static constexpr uint32_t EMPTY = 8;
    void next(std::unique_lock<std::mutex>& g) {
        static const bool looks = core::processors() >= 12;
        if (!jobs_.empty()) return;
        if (looks && empty_looks_ < EMPTY) {
            const uint64_t seen = posted_;
            g.unlock();
            const auto until = std::chrono::steady_clock::now() + LOOK;
            bool there = false;
            while (!(there = HANDED.load(std::memory_order_acquire) != seen) &&
                   std::chrono::steady_clock::now() < until)
                for (int i = 0; i < 16; i++) _mm_pause();
            empty_looks_ = there ? 0 : empty_looks_ + 1;
            g.lock();
        }
        if (!jobs_.empty()) return;
        const auto slept = std::chrono::steady_clock::now();
        while (jobs_.empty()) {
            sleeps_ = true;
            work_.wait(g);
        }
        sleeps_ = false;
        if (std::chrono::steady_clock::now() - slept < SOON) empty_looks_ = 0;
    }

    void run() {
        ON_SENDER = true;
        SetThreadDescription(GetCurrentThread(), L"vicious submit");
        // It does the work of the title's own submit thread, which the title
        // runs above its others: it runs on the title's cores and stands
        // above the job pools, or the card waits while they work.
        // (Below time critical: it waits for the recording threads.)
        vicious_gpu_layer_thread_starts();
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
        std::unique_lock g(lock_);
        for (;;) {
            next(g);
            std::optional<Item> item(std::move(jobs_.front()));
            jobs_.pop_front();
            g.unlock();
            const auto began = std::chrono::steady_clock::now();
            // A call that throws is said and passed: the thread goes on.
            try {
                item->job();
            } catch (const std::exception& e) {
                logf(Level::Error, TARGET, "async submission: a queued call failed error={}", e.what());
            } catch (...) {
                logf(Level::Error, TARGET, "async submission: a queued call failed");
            }
            const auto ended = std::chrono::steady_clock::now();
            const uint64_t us =
                uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(ended - began).count());
            if (vicious_gpu_place_times() != 0) late_said(*item, began, ended);
            // (what the call held goes before the lock is taken again)
            const bool present = item->present;
            item.reset();
            HANDED_RUN.fetch_add(1, std::memory_order_acq_rel);
            // One hold of the lock ends this call and takes the next.
            g.lock();
            finished_++;
            busy_us_ += us;
            if (present) presents_--;
            if (waiting_ != 0) {
                g.unlock();
                done_.notify_all();
                g.lock();
            }
        }
    }

    std::mutex lock_;
    std::condition_variable work_, done_;
    std::deque<Item> jobs_;
    uint64_t posted_ = 0, finished_ = 0, reported_ = 0, presents_ = 0;
    uint64_t busy_us_ = 0, stood_us_ = 0, drained_us_ = 0, most_ = 0;
    // Threads in `ran_wait`; whether the thread sleeps and nobody woke it
    // yet; its looks in vain in a row.
    uint32_t waiting_ = 0, empty_looks_ = 0;
    bool sleeps_ = false;
};

Sender& sender() { return Sender::get(); }

// The submit thread's line, every 5 s (from a present it runs).
void async_line(uint64_t frame) {
    static std::chrono::steady_clock::time_point last{};
    static uint64_t last_frame = 0;
    const auto now = std::chrono::steady_clock::now();
    if (last == std::chrono::steady_clock::time_point{}) {
        last = now;
        last_frame = frame;
        (void)sender().take();
        return;
    }
    if (now - last < std::chrono::seconds(5)) return;
    const double frames = double(std::max<uint64_t>(1, frame - last_frame));
    last = now;
    last_frame = frame;
    const auto t = sender().take();
    logf(Level::Debug, TARGET,
         "async submission (VICIOUS_ASYNC_SUBMIT=1) per frame: {:.1f} calls run by the submit thread in {:.1f} ms; "
         "the title stood {:.1f} ms at a present for the one before and {:.1f} ms waiting for queued calls; the "
         "most queued at once {}",
         double(t[0]) / frames, double(t[1]) / 1000.0 / frames, double(t[2]) / 1000.0 / frames,
         double(t[3]) / 1000.0 / frames, t[4]);
}

// Names this thread in the profiler, the first time only and only if the
// thread has no name yet (the title's threads keep the names they gave).
void title_thread_name([[maybe_unused]] std::string_view name) {
#ifdef VICIOUS_TRACY
    thread_local bool asked = false;
    if (asked) return;
    asked = true;
    if (vicious_tracy_thread_described() == 0) vicious_tracy_thread_name(name.data(), name.size());
#endif
}

#ifdef VICIOUS_DIAGNOSTICS
// capture.cpp `op`: `make` gives the operation's line, only made when the
// list is captured.
template <typename F>
void capture_op(size_t list, F make) {
    vicious_gpu_capture_op(
        list,
        [](void* ctx, vicious_gpu_bytes_sink sink, void* sink_ctx) {
            const std::string text = (*static_cast<F*>(ctx))();
            sink(sink_ctx, reinterpret_cast<const uint8_t*>(text.data()), text.size());
        },
        &make);
}

// The lists as the frame's other lines name them (their host sides).
std::string named(std::span<const void* const> lists) {
    std::string out = "[";
    for (size_t i = 0; i < lists.size(); i++) {
        if (i > 0) out += ", ";
        if (const list::OwnedHost* h = list::host_list(lists[i]))
            out += std::format("\"{:#x}\"", reinterpret_cast<size_t>(h->get()));
        else
            out += std::format("\"title {:#x}\"", reinterpret_cast<size_t>(lists[i]));
    }
    return out + "]";
}
#endif

std::string debug(const list::ValueWait& w) {
    return std::format("ValueWait {{ address: {}, comparison: {}, reference: {}, wide: {} }}", w.address, w.comparison,
                       w.reference, w.wide);
}

std::string debug(std::optional<uint64_t> v) {
    return v ? std::format("Some({})", *v) : std::string("None");
}

// Whether a queue stands at a wait for a memory value that is not met
// (release_held says so each time it has looked), and the word for the
// thread that watches such memory (watch_values).
std::mutex STANDS_LOCK;
bool STANDS = false;
std::condition_variable STANDS_CV;

// How often the memory of a value wait a queue stands at is read (ns).
constexpr uint64_t VALUE_WATCH_NS = 100'000;

// The thread that reads the memory value a queue stands at, while one does,
// and has the queues looked at once it is met.
//
// A queue's wait for a memory value is the card's on the console: the card
// goes on when the value is there, whoever stored it. The title stores one
// such value with its CPU, with no call of ours behind the store: its CPU
// gate word, by a job that nothing on its CPU waits for. Everything else
// that looks at the queues is a call of the title's or a landing of ours
// (release_held's callers), and the title need not make one: its render
// thread, in a synchronous texture read-back, submits and then spins on its
// fence's memory, the signal of which the queue holds behind the gate's
// wait. With the store after the last look, no frame followed (five runs,
// the first frame of the world at a cap of 60).
void watch_values() {
    SetThreadDescription(GetCurrentThread(), L"vicious-value-wait");
    vicious_gpu_layer_thread_starts();
    for (;;) {
        {
            std::unique_lock stands(STANDS_LOCK);
            while (!STANDS) {
                Noted noted(DOING_IDLE);
                STANDS_CV.wait(stands);
            }
        }
        precise_sleep(VALUE_WATCH_NS);
        // Without a wait for a lock a looker holds: it looks itself.
        bool met = false;
        {
            std::unique_lock waiting(WAITING_LOCK, std::try_to_lock);
            if (waiting.owns_lock()) {
                for (size_t q : WAITING) {
                    // A live queue: one is freed and taken off the list with
                    // the list locked (release).
                    Queue& at = *reinterpret_cast<Queue*>(q);
                    std::unique_lock held(at.held_lock, std::try_to_lock);
                    if (!held.owns_lock() || at.held.empty()) continue;
                    const auto* value = std::get_if<HeldValue>(&at.held.front());
                    if (value && value->wait.met()) {
                        met = true;
                        break;
                    }
                }
            }
        }
        if (met) {
            static std::atomic<uint64_t> SEEN{0};
            const uint64_t seen = SEEN.fetch_add(1, RELAXED) + 1;
            if (seen <= 4 || std::has_single_bit(seen))
                logf(Level::Debug, TARGET,
                     "queues: a memory value a queue stood at was stored with no call behind it; the queues are "
                     "looked at times={}",
                     seen);
            release_held(Releaser::Watcher);
        }
    }
}

// Says whether a queue stands at an unmet wait for a memory value
// (STANDS_AT_VALUE), and starts the thread that watches for it.
void stands_at_value(bool stands) {
    std::unique_lock now(STANDS_LOCK);
    if (STANDS == stands) return;
    STANDS = stands;
    now.unlock();
    if (stands) {
        static std::once_flag watcher;
        std::call_once(watcher, [] {
            try {
                std::thread(watch_values).detach();
            } catch (const std::system_error& e) {
                logf(Level::Warn, TARGET, "queues: no thread to watch the memory values they wait for error={}",
                     e.what());
            }
        });
        STANDS_CV.notify_one();
    }
}

// Queues wait for fences, and a list is cut into host lists at its waits for
// memory values (list.cpp `cut`): a queue runs a submission part by part
// (submit_cut), standing at each wait until the value is in memory, with
// everything recorded before the wait run and its bottom-of-pipe writes
// done, as on the console.
//
// Holding a submission whole made the title's queues wait for each other: a
// graphics submission was held for a value a compute list writes, and that
// compute list for a value an earlier list of the same graphics submission
// writes. Nothing moved until the present forced it, and the title reached
// its present only after waiting about 2.5 s, every frame (four runs:
// 2.4-2.9 s from the last submission to the present call, 13-32 ms before
// waits were honoured; the frame's main graphics submissions, 88 lists, ran
// forced, the compute lists before them). Held list by list a wait still
// held its whole list: the title's lists are chains of jobs, each behind a
// wait for a value another queue's list writes in the middle of its own
// chain (one frame: a compute list of 433 commands with 13 waits; graphics
// lists of the form "341 dispatches, wait, draws"), so two lists each waited
// for a write behind the other's wait and only the present moved them, in
// the wrong order.
//
// A present stands behind what its own queue still holds until every wait there
// is met (wait_behind_queue); other queues' waits stay where they are.

// Host::execute_late of lists taken from title lists (handed to the host,
// which owns them until it gives them back).
void execute_late(std::vector<list::Detached> lists, const std::vector<size_t>& order, size_t to,
                  std::array<uint64_t, 2> after) {
    std::vector<void*> raw;
    raw.reserve(lists.size());
    for (list::Detached& d : lists) raw.push_back(list::detached_into_raw(std::move(d)));
    vicious_gpu_host_execute_late(raw.data(), raw.size(), order.data(), order.size(), to, after.data());
}

// Host::execute of host lists, waited for; false without a host.
bool host_execute(const std::vector<const void*>& lists) {
    return vicious_gpu_host_execute(lists.data(), lists.size()) != 0;
}

void add_waiting(const void* self) {
    std::lock_guard g(WAITING_LOCK);
    const size_t q = reinterpret_cast<size_t>(self);
    if (std::find(WAITING.begin(), WAITING.end(), q) == WAITING.end()) WAITING.push_back(q);
}

// A submission to a queue whose lists are cut at their waits. The lists
// before the first one that waits run at once if the queue holds nothing;
// the rest goes behind what the queue holds, part by part
// (list::detach_parts): the waits of a part, then its host lists.
// release_held runs the queue's line as far as the values are there, now
// and whenever a submission has run.
void submit_cut_handed(const void* self, std::span<const void* const> lists);

void submit_cut(const void* self, std::span<const void* const> lists) {
    if (vicious_gpu_host_present() == 0) return;
    if (hand_over()) {
        submit_cut_handed(self, lists);
        return;
    }
    Queue& q = queue(self);
    bool empty;
    std::array<uint64_t, 2> behind{};
    {
        std::lock_guard g(q.held_lock);
        empty = q.held.empty();
        // (the lists that run at once; else the first part takes it below)
        if (empty && !lists.empty() && !list::cut_list(lists[0])) behind = q.take_behind();
    }
    size_t first = 0;
    if (empty) {
        first = lists.size();
        for (size_t i = 0; i < lists.size(); i++)
            if (list::cut_list(lists[i])) {
                first = i;
                break;
            }
    }
#ifdef VICIOUS_DIAGNOSTICS
    capture_op(reinterpret_cast<size_t>(self), [&] {
        return std::format(
            "SUBMIT queue kind Some({}) held {} lists {} (the first {} run at once, the rest part by part)", q.kind,
            first < lists.size(), named(lists), first);
    });
#endif
    if (first > 0 && vicious_gpu_host_late() != 0) {
        // Sent to the card and not waited for: their host sides are taken
        // from the title's lists (which it may reset before they have run)
        // and come back, with their tables' slots, when they are settled.
        auto [taken, order] = list::detach(lists.first(first));
        execute_late(std::move(taken), order, vicious_gpu_queues_for_kind(q.kind), behind);
    } else if (first > 0) {
        std::vector<const void*> now;
        for (size_t i = 0; i < first; i++)
            for (const list::OwnedHost* h : list::host_lists_of(lists[i])) now.push_back(h->get());
        host_execute(now);
        // They have run: their descriptor tables' slots are free again, as
        // on the path without cuts (execute). This path replaced that one
        // without the call, so the lists that run at once kept their slots
        // until the title's reset and the ring ran out as before (one run:
        // 3,143 of 15,942 tables refused in one frame).
        list::tables_done(lists.first(first));
    }
    // An upscaler dispatch among them is the one the next present's frame
    // generation goes by, whether its list runs now or is held at a wait:
    // the present runs what the queues still hold before it shows anything.
    vicious_gpu_dlssfg_submitted(lists.data(), lists.size());
    if (first < lists.size()) {
        list::Parts parts = list::detach_parts(lists.subspan(first));
        static std::atomic<uint64_t> SEEN{0};
        if (SEEN.fetch_add(1, RELAXED) < 8) {
            size_t waits = 0;
            for (const list::Part& p : parts) waits += p.waits.size();
            logf(Level::Debug, TARGET,
                 "queues: a submission is given to its queue part by part (its lists wait for memory values) "
                 "kind={} lists={} run_at_once={} parts={} waits={}",
                 q.kind, lists.size(), first, parts.size(), waits);
        }
        {
            std::lock_guard g(q.held_lock);
            for (list::Part& p : parts) {
                for (const list::ValueWait& w : p.waits) q.held.emplace_back(HeldValue{w});
                q.held.emplace_back(HeldRun{std::move(p.taken), std::move(p.order), q.take_behind()});
            }
        }
        add_waiting(self);
    }
    // What ran may be what another queue waits for, and what was just given
    // to the queue may be free to run already.
    release_held(Releaser::Queue);
}

// VICIOUS_ASYNC_SUBMIT: submit_cut with the lists' host sides taken from
// the title's lists now (it may reset them once the call returns) and run
// by the submit thread as submit_cut runs them: the lists before the first
// that waits at once if the queue holds nothing then, behind what it holds
// otherwise; the rest part by part.
void submit_cut_handed(const void* self, std::span<const void* const> lists) {
    Queue& q = queue(self);
    size_t first = lists.size();
    for (size_t i = 0; i < lists.size(); i++)
        if (list::cut_list(lists[i])) {
            first = i;
            break;
        }
#ifdef VICIOUS_DIAGNOSTICS
    capture_op(reinterpret_cast<size_t>(self), [&] {
        return std::format(
            "SUBMIT queue kind Some({}) lists {} (to the submit thread; the first {} run at once if it holds "
            "nothing then, the rest part by part)",
            q.kind, named(lists), first);
    });
#endif
    std::vector<list::Detached> taken;
    std::vector<size_t> order;
    if (first > 0) std::tie(taken, order) = list::detach(lists.first(first));
    list::Parts parts;
    if (first < lists.size()) parts = list::detach_parts(lists.subspan(first));
    // The upscaler dispatch the next present's frame generation goes by.
    vicious_gpu_dlssfg_submitted(lists.data(), lists.size());
    const size_t to = vicious_gpu_queues_for_kind(q.kind);
    sender().post(Job([self, to, taken = std::move(taken), order = std::move(order),
                       parts = std::move(parts)]() mutable {
                      Queue& q = queue(self);
                      bool held = false;
                      if (!taken.empty()) {
                          std::unique_lock g(q.held_lock);
                          const std::array<uint64_t, 2> behind = q.take_behind();
                          if (q.held.empty()) {
                              g.unlock();
                              execute_late(std::move(taken), order, to, behind);
                          } else {
                              q.held.emplace_back(HeldRun{std::move(taken), std::move(order), behind});
                              held = true;
                          }
                      }
                      if (!parts.empty()) {
                          std::lock_guard g(q.held_lock);
                          for (list::Part& p : parts) {
                              for (const list::ValueWait& w : p.waits) q.held.emplace_back(HeldValue{w});
                              q.held.emplace_back(HeldRun{std::move(p.taken), std::move(p.order), q.take_behind()});
                          }
                          held = true;
                      }
                      if (held) add_waiting(self);
                      release_held(Releaser::Queue);
                  }),
                  false);
}

// Adds `what()` to what the queue holds, if it holds anything (it waits for
// a fence): whether it was added.
template <typename F>
bool hold(const void* self, F what) {
    if (!self) return false;
    Queue& q = queue(self);
    std::lock_guard g(q.held_lock);
    if (q.held.empty()) return false;
    q.held.push_back(what());
    return true;
}

// Whether a queue may pass `wait`: memory holds the value, or, with
// submissions sent to the card without a wait (the host's late sends), it
// will once those in the air have run. If it may, per host queue the fence
// value from which the card has run what came before the bottom-of-pipe
// write that meets it (0: none), which the part behind the wait goes behind.
std::optional<std::array<uint64_t, 2>> value_met(const list::ValueWait& wait) {
    if (wait.met()) return std::array<uint64_t, 2>{0, 0};
    if (vicious_gpu_host_late() != 0) {
        uint64_t out[2] = {};
        if (vicious_gpu_host_late_met(&wait, out) != 0) return std::array<uint64_t, 2>{out[0], out[1]};
    }
    return std::nullopt;
}

// One pass over the waiting queues, RELEASING held by the caller.
void drain_held() {
    // Whether a queue is left standing at a memory value: the last pass over
    // the queues says (it moves nothing).
    bool at_value;
    for (;;) {
        at_value = false;
        std::vector<size_t> queues;
        {
            std::lock_guard g(WAITING_LOCK);
            queues = WAITING;
        }
        bool moved = false;
        for (size_t qa : queues) {
            // A live queue: one is freed and taken off the list only with
            // RELEASING held, which this pass holds (release).
            Queue& q = *reinterpret_cast<Queue*>(qa);
            // The fences' references let go once the queue's lock is.
            std::vector<FenceRef> let_go;
            std::unique_lock held(q.held_lock);
            for (;;) {
                if (q.held.empty()) break;
                std::optional<std::array<uint64_t, 2>> met;
                Held& front = q.held.front();
                if (const auto* w = std::get_if<HeldWait>(&front)) {
                    if (!w->watch->met.load(std::memory_order_acquire)) {
                        // Its signal waits in the
                        // host's line behind work sent to the card; the part
                        // behind it goes to the card behind that work (only
                        // where parts are sent ahead, as they then are).
                        uint64_t out[2] = {};
                        if (vicious_gpu_host_late() == 0 || vicious_gpu_host_present() == 0 ||
                            vicious_gpu_host_late_signal_met(w->fence, w->value, out) == 0)
                            break;
                        met = std::array<uint64_t, 2>{out[0], out[1]};
                    }
                } else if (const auto* v = std::get_if<HeldValue>(&front)) {
                    met = value_met(v->wait);
                    if (!met) {
                        at_value = true;
                        break;
                    }
                }
                Held taken = std::move(q.held.front());
                q.held.pop_front();
                // A wait passed on the card: the part behind it goes behind
                // the work before the signal or the write that meets it, on
                // whichever host queue; the queue's next submission if none
                // stands behind it yet.
                if (met) {
                    std::array<uint64_t, 2>* after = &q.behind;
                    for (Held& h : q.held)
                        if (auto* run = std::get_if<HeldRun>(&h)) {
                            after = &run->after;
                            break;
                        }
                    for (size_t i = 0; i < 2; i++) (*after)[i] = std::max((*after)[i], (*met)[i]);
                }
                if (auto* run = std::get_if<HeldRun>(&taken)) {
#ifdef VICIOUS_DIAGNOSTICS
                    // The fed heap's check names the lists a released part
                    // (heapfeed's Released).
                    int32_t released_before = 0;
                    const bool released = vicious_gpu_heapfeed_released(&released_before) != 0;
                    capture_op(qa, [&] {
                        return std::format("RUN held submission of {} lists", run->order.size());
                    });
                    // The part behind this one stands at waits that are met
                    // already, so the two could have been one host submission
                    // (one wait for the card, each range shaders write
                    // compared once).
                    {
                        size_t waits = 0;
                        while (waits < q.held.size() && std::holds_alternative<HeldValue>(q.held[waits])) waits++;
                        bool all_met = true;
                        for (size_t i = 0; i < waits && all_met; i++)
                            all_met = std::get<HeldValue>(q.held[i]).wait.met();
                        if (waits > 0 && waits < q.held.size() && std::holds_alternative<HeldRun>(q.held[waits]) &&
                            all_met)
                            vicious_gpu_copystat_add(uint32_t(mirror::CopyStat::PartsTogether), 1);
                    }
#endif
                    if (vicious_gpu_host_late() != 0 && vicious_gpu_host_present() != 0) {
                        // Not waited for: the host keeps the lists until they
                        // are settled.
                        execute_late(std::move(run->lists), run->order, vicious_gpu_queues_for_kind(q.kind),
                                     run->after);
                    } else {
                        std::vector<const void*> runs;
                        runs.reserve(run->order.size());
                        for (size_t i : run->order) runs.push_back(run->lists[i].host.get());
                        // They have run: their host lists are used again.
                        if (host_execute(runs)) list::recycle(std::move(run->lists), run->order);
                    }
#ifdef VICIOUS_DIAGNOSTICS
                    if (released) vicious_gpu_heapfeed_released_end(released_before);
#endif
                } else if (const auto* sig = std::get_if<HeldSignal>(&taken)) {
                    // Behind what was sent to the card and not waited for, if
                    // anything was.
                    if (vicious_gpu_host_late_signal(sig->fence, sig->value) == 0) {
                        vicious_gpu_fence_reached(reinterpret_cast<const void*>(sig->fence), sig->value);
                    }
                }
                if (auto* w = std::get_if<HeldWait>(&taken))
                    let_go.push_back(std::move(w->keep));
                else if (auto* s = std::get_if<HeldSignal>(&taken))
                    let_go.push_back(std::move(s->keep));
                moved = true;
            }
            if (q.held.empty()) {
                std::lock_guard g(WAITING_LOCK);
                std::erase(WAITING, qa);
            }
        }
        if (!moved) break;
    }
    stands_at_value(at_value);
}

// Set by a pass that found RELEASING held and left; the holder, having let
// the lock go, finds it and runs one more pass.
//
// Nothing is lost: the flag is set (sequentially consistent) before the
// failed try-lock, so the holder that made it fail lets the lock go after
// the set, and every holder reads the flag after letting the lock go; a
// holder clears it only right before a pass, which then sees what the flag
// was set for. A holder that finds the flag but cannot take the lock again
// leaves it to the thread that has the lock, which reads the flag in its
// turn. Every holder of RELEASING does so (release too).
std::atomic<bool> RECHECK{false};

// ---- the queue's methods ----

HRESULT create(const void*, const QueueDesc* given, const uint8_t* iid, const void** out);

HRESULT query(const void* self, const uint8_t* iid, const void** out) {
    return answer(QUEUE, iid, is(iid, QUEUE_IIDS) ? self : nullptr, out);
}

// The title's release of a queue reference. The last one frees the queue,
// which may still be in WAITING; whoever reads a queue through that list
// holds RELEASING (a pass of release_held, from its copy of the list to its
// end) or the list's own lock (the memory value watcher, the stall report).
// So the last release takes both, in a pass's order, takes the queue off the
// list and frees it before either is let go: no one finds it there freed. A
// release that leaves a reference takes neither.
uint32_t release(const void* self) {
    uint32_t left = 0;
    const uint32_t n = vicious_gpu_object_let_go(self);
    if (n == 1) {
        std::unique_lock one(RELEASING);
        std::unique_lock waiting(WAITING_LOCK);
        std::erase(WAITING, reinterpret_cast<size_t>(self));
        vicious_gpu_object_gone(self);
        delete static_cast<Queue*>(const_cast<void*>(self));
        one.unlock();
        waiting.unlock();
    } else if (n > 1) {
        left = n - 1;
    }
    // (A holder of RELEASING too, so it reads the flag a pass that left it
    // set, RECHECK.)
    if (RECHECK.load(SEQ)) release_held(Releaser::Queue);
    return left;
}

// Runs the lists' host lists and waits for them (decision 0007). A queue
// that waits for a fence keeps them until the fence is reached.
void execute(const void* self, uint32_t count, const void* const* lists) {
    if (!lists) return;
    Timed timed(CALL_EXECUTE);
    if (vicious_gpu_host_present() != 0) {
        const std::span<const void* const> all(lists, count);
        title_thread_name("title: submits");
        Zones zones(PLACE_QUEUE);
#ifdef VICIOUS_DIAGNOSTICS
        {
            std::vector<size_t> parts;
            for (const void* l : all)
                for (size_t p : list::host_parts(l)) parts.push_back(p);
            vicious_gpu_passes_submitted(reinterpret_cast<size_t>(self), self ? queue(self).kind : UINT32_MAX,
                                         parts.data(), parts.size());
        }
#endif
        if (self) {
            vicious_gpu_queues_title_submitted(queue(self).kind, all.size());
            submit_cut(self, all);
            return;
        }
        // What the submit thread holds runs first.
        if (async_on()) sender().drain();
        // Diagnostics: the order submissions are made in, next to the
        // commands of the frame's `ops` file (which are in recording order).
#ifdef VICIOUS_DIAGNOSTICS
        capture_op(reinterpret_cast<size_t>(self), [&] {
            return std::format("SUBMIT queue kind None lists {}", named(all));
        });
#endif
        std::vector<const void*> host_lists;
        for (const void* l : all)
            for (const list::OwnedHost* h : list::host_lists_of(l)) host_lists.push_back(h->get());
        host_execute(host_lists);
        list::tables_done(all);
        // What the lists wrote at the bottom of the pipe may be a fence
        // another queue waits for.
        release_held(Releaser::Queue);
        return;
    }
    static std::atomic<bool> ONCE{false};
    if (!ONCE.exchange(true, RELAXED))
        logf(Level::Warn, TARGET, "queues: command lists submitted with no host device to run them count={}", count);
}

// A present's plane as the title fills it (frame_submit_thread_main, 72
// bytes each): frame token, the plane's resources, then the part of each
// that is shown and where on the screen (the title gives the whole of one
// resource over the whole screen, planes.cpp) and its colour space.
struct Plane {
    uint64_t token;
    uint32_t count;
    const void* const* resources;
    const uint8_t* source;
    const uint8_t* placement;
    uint32_t colour_space;
    uint32_t rest[7];
};
static_assert(sizeof(Plane) == 72);

// Submission tagged with the frame it belongs to (count, lists, frame token,
// flags); frames are paced elsewhere, so it runs as a plain one.
void execute_x(const void* self, uint32_t count, const void* const* lists, uint64_t, uint32_t) {
    execute(self, count, lists);
}

HRESULT signal(const void* self, const void* fence, uint64_t value);

// Signal with sync settings for the top and bottom of the pipe; our
// submissions are complete when they return, so it signals at once.
HRESULT signal2_x(const void* self, const void* fence, uint64_t value, const uint8_t*, const uint8_t*) {
    return signal(self, fence, value);
}

// Markers and events only matter to profilers.
void marker(const void*) {}

HRESULT signal_now(const void* self, const void* fence, uint64_t value);

HRESULT signal(const void* self, const void* fence, uint64_t value) {
    if (!fence) return E_INVALIDARG;
    Zones zones(PLACE_SIGNAL);
    Timed timed(CALL_SIGNAL);
    vicious_gpu_framewaits_signalled(reinterpret_cast<size_t>(fence), value);
    // VICIOUS_ASYNC_SUBMIT: behind the queue's submissions on the submit
    // thread.
    if (hand_over()) {
        if (self) {
            sender().post(Job([self, fence, value, keep = FenceRef(fence)] {
                (void)keep;
                (void)signal_now(self, fence, value);
            }),
                          false);
            return S_OK;
        }
        sender().drain();
    }
    return signal_now(self, fence, value);
}

HRESULT signal_now(const void* self, const void* fence, uint64_t value) {
    // A queue that waits signals after what it holds.
    if (hold(self, [&] { return Held{HeldSignal{reinterpret_cast<size_t>(fence), value, FenceRef(fence)}}; })) return S_OK;
    // Behind the submissions sent to the card and not waited for: the fence
    // is set when they are settled.
    if (vicious_gpu_host_late_signal(reinterpret_cast<size_t>(fence), value) != 0) return S_OK;
    // Nothing in the air: the fence is there at once, and what other queues
    // held for it runs.
    vicious_gpu_fence_reached(fence, value);
    vicious_gpu_queue_release_held(2);
    return S_OK;
}

// From here on the queue runs nothing it is given until `fence` reaches
// `value`: how the console orders work between queues (the title's compute
// queue waits for the depth the graphics queue draws). Our submissions run
// when they are made, so a wait for a value already reached is nothing;
// otherwise what the queue is given next is held (Held) until a signal or a
// list's bottom-of-pipe write gets the fence there.
HRESULT wait_now(const void* self, const void* fence, uint64_t value);

HRESULT wait(const void* self, const void* fence, uint64_t value) {
    if (!fence) return E_INVALIDARG;
    Zones zones(PLACE_WAIT);
    Timed timed(CALL_WAIT);
    // VICIOUS_ASYNC_SUBMIT: in the queue's order on the submit thread.
    if (self && hand_over()) {
        sender().post(Job([self, fence, value, keep = FenceRef(fence)] {
            (void)keep;
            (void)wait_now(self, fence, value);
        }),
                      false);
        return S_OK;
    }
    return wait_now(self, fence, value);
}

HRESULT wait_now(const void* self, const void* fence, uint64_t value) {
    if (self) {
        Queue& q = queue(self);
        const uint64_t now = vicious_gpu_fence_value(fence);
        // Whether the title uses this at all (the first calls).
        {
            static std::atomic<uint64_t> CALLS{0};
            if (CALLS.fetch_add(1, RELAXED) < 8)
                logf(Level::Debug, TARGET, "queues: a queue is told to wait for a fence kind={} now={} value={}",
                     q.kind, now, value);
        }
#ifdef VICIOUS_DIAGNOSTICS
        capture_op(reinterpret_cast<size_t>(self), [&] {
            return std::format("WAIT queue kind {} for fence {:#x} value {} (now {})", q.kind,
                               reinterpret_cast<size_t>(fence), value, now);
        });
#endif
        bool behind;
        {
            std::lock_guard g(q.held_lock);
            behind = !q.held.empty() || now < value;
            if (behind)
                q.held.emplace_back(HeldWait{reinterpret_cast<size_t>(fence), value, FenceRef(fence),
                                             std::make_unique<Watch>(fence, value)});
        }
        if (behind) {
            static std::atomic<uint64_t> SEEN{0};
            if (SEEN.fetch_add(1, RELAXED) < 8)
                logf(Level::Debug, TARGET, "queues: a queue waits for a fence not reached yet kind={} now={} value={}",
                     q.kind, now, value);
            add_waiting(self);
            // The fence may have got there meanwhile.
            release_held(Releaser::Queue);
        }
    }
    return S_OK;
}

// Ticks per second of GPU timestamps (Written::GpuTimestamp).
HRESULT timestamp_frequency(const void*, uint64_t* out) {
    if (!out) return E_INVALIDARG;
    *out = TIMESTAMP_FREQUENCY;
    return S_OK;
}

// Frames presented so far, and what runs after each present, on the
// presenting thread, once the host's Present has returned (vicious-hle
// gameinput: the time from a change of pad state to the presents after it).
struct Hook {
    void (*f)(void*);
    void* ctx;
};
std::atomic<const Hook*> ON_PRESENT{nullptr};

#ifdef VICIOUS_DIAGNOSTICS
std::string recent_levels() {
    std::string text;
    vicious_gpu_capture_recent_levels(
        [](void* ctx, const uint8_t* bytes, size_t len) {
            static_cast<std::string*>(ctx)->append(reinterpret_cast<const char*>(bytes), len);
        },
        &text);
    return text;
}

std::vector<std::string> draw_take_frame() {
    std::vector<std::string> lines;
    vicious_gpu_draw_take_frame(
        [](void* ctx, const uint8_t* bytes, size_t len) {
            static_cast<std::vector<std::string>*>(ctx)->emplace_back(reinterpret_cast<const char*>(bytes), len);
        },
        &lines);
    return lines;
}

// Diagnostics: logs a presented frame that is black after one that was not,
// with what was presented and how many draws ran since. `shown` -1 nothing
// shown, else whether black.
void blinks(uint64_t frame, const void* resource, int32_t shown) {
    static std::mutex lock;
    static bool last_black = false;
    static uint64_t last_drawn = 0, black_frames = 0;
    // Six frames on: the levels around it (a fade or a single drop).
    static std::atomic<uint64_t> AFTER{0};
    std::lock_guard g(lock);
    const uint64_t drawn = vicious_gpu_draw_drawn();
    const bool black = shown == 1;
    const std::vector<std::string> draws = draw_take_frame();
    if (black && !last_black) {
        black_frames++;
        logf(Level::Debug, TARGET,
             "present: a black frame after a frame that was not frame={} resource={:#x} draws={} copied={} "
             "black_frames={} levels={}",
             frame, reinterpret_cast<size_t>(resource), drawn - last_drawn, shown != -1, black_frames,
             recent_levels());
        for (const std::string& d : draws) logf(Level::Trace, TARGET, "present: black frame {}, draw: {}", frame, d);
        AFTER.store(frame + 6, RELAXED);
    }
    if (AFTER.load(RELAXED) == frame)
        logf(Level::Debug, TARGET, "present: levels six frames after the black frame frame={} levels={}", frame,
             recent_levels());
    last_black = black;
    last_drawn = drawn;
}
#endif

// Shows the planes' first resources in our window, the later planes laid
// over the first (planes.cpp).
//
// shortcut: every plane whole over the whole window, whatever part and
// placement its parameters give; the sources expected in the common state.
HRESULT present_now(const void* self, uint32_t planes, const Plane* plane_parameters);

HRESULT present(const void* self, uint32_t planes, const Plane* plane_parameters, const uint8_t*) {
    title_thread_name("title: presents");
    Zones zones(PLACE_PRESENT);
    Timed timed(CALL_PRESENT);
    // VICIOUS_ASYNC_SUBMIT: behind the submissions on the submit thread, with
    // the planes as the call gives them (the title's arrays may change once
    // it returns).
    if (hand_over()) {
        std::vector<Plane> copied;
        std::vector<std::vector<const void*>> resources;
        if (plane_parameters) {
            copied.assign(plane_parameters, plane_parameters + planes);
            resources.resize(planes);
            for (uint32_t i = 0; i < planes; i++)
                if (copied[i].resources && copied[i].count > 0)
                    resources[i].assign(copied[i].resources, copied[i].resources + copied[i].count);
        }
        // The frame's number goes with it: the title may be in its next frame
        // when the job runs.
        const uint64_t taken = vicious_gpu_reflex_present_take();
        sender().post(Job([self, taken, copied = std::move(copied), resources = std::move(resources)]() mutable {
                          for (size_t i = 0; i < copied.size(); i++)
                              copied[i].resources = resources[i].empty() ? nullptr : resources[i].data();
                          vicious_gpu_reflex_present_carries(taken);
                          (void)present_now(self, uint32_t(copied.size()), copied.empty() ? nullptr : copied.data());
                          vicious_gpu_reflex_present_carries(0);
                          async_line(vicious_gpu_queue_frames.load(RELAXED));
                      }),
                      true);
        return S_OK;
    }
    return present_now(self, planes, plane_parameters);
}

// A present that has waited this long behind its queue is said in the log, and
// again each doubling. It never goes ahead of the queue's waits: a picture is
// shown only once the work before it has passed them.
constexpr std::chrono::milliseconds PRESENT_WAIT_LONG{250};

// Whether the queue `self` holds anything: it stands at a wait not met.
bool holds_any(const void* self) {
    if (!self) return false;
    Queue& q = queue(self);
    std::lock_guard g(q.held_lock);
    return !q.held.empty();
}

// The present waits until its queue has passed every wait it holds, as the
// console's present does, posted behind them on the same queue: the queues
// are looked at every VALUE_WATCH_NS until it holds nothing, however long that
// takes. Waits of other queues stay where they are. Each wait is counted, the
// first ones and the long ones said.
void wait_behind_queue(const void* self) {
    if (!holds_any(self)) return;
    const auto began = std::chrono::steady_clock::now();
    std::chrono::milliseconds next = PRESENT_WAIT_LONG;
    for (;;) {
        release_held(Releaser::Present);
        if (!holds_any(self)) break;
        if (std::chrono::steady_clock::now() - began >= next) {
            logf(Level::Warn, TARGET, "present: its queue still stands at a wait after {} ms; the present waits on queue={}",
                 next.count(), self);
            next *= 2;
        }
        precise_sleep(VALUE_WATCH_NS);
    }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
    static std::atomic<uint64_t> WAITS{0};
    const uint64_t n = WAITS.fetch_add(1, RELAXED) + 1;
    if (n <= 8 || std::has_single_bit(n)) {
        logf(Level::Info, TARGET, "present: waited behind its queue's waits ms={:.2f} queue={} waits={}", ms, self, n);
    }
}

HRESULT present_now(const void* self, uint32_t planes, const Plane* plane_parameters) {
#ifdef VICIOUS_DIAGNOSTICS
    vicious_gpu_copystat_present_begins();
    vicious_gpu_passrec_present_begins();
#endif
    // The present is sent ahead too: what waits for a value a flight will
    // write runs behind that flight, and nothing is settled here; what a
    // queue holds runs in its own order.
    if (vicious_gpu_host_late() != 0) release_held(Releaser::Present);
    // On the console the queue that stands at a wait stays there, and the
    // present, posted behind it on the same queue, waits with it. The one
    // wait the title leaves to time is its CPU gate: the frame's graphics
    // lists wait on the GPU for the gate word, which a write-back job on
    // another thread stores, and nothing on the title's CPU waits for that
    // job before the present of the same frame is posted. So the present
    // waits here until its queue has passed the gate (wait_behind_queue),
    // what the queue holds running as the value lands. Nothing is ever run
    // past a wait not met.
    wait_behind_queue(self);
    const uint64_t frame = vicious_gpu_queue_frames.fetch_add(1, RELAXED) + 1;
    if (std::has_single_bit(frame)) {
        static std::atomic<uint64_t> DRAWN{0};
        static std::atomic<uint64_t> DISPATCHED{0};
        const auto since = [](std::atomic<uint64_t>& last, uint64_t now) { return now - last.exchange(now, RELAXED); };
        const uint64_t drawn = since(DRAWN, vicious_gpu_draw_drawn());
        const uint64_t dispatched = since(DISPATCHED, vicious_gpu_draw_dispatched());
        logf(Level::Debug, TARGET,
             "present: draws and dispatches run on the host since the last line frame={} drawn={} dispatched={}", frame,
             drawn, dispatched);
        if (frame >= 256) {
            uint64_t counts[2] = {};
            vicious_gpu_shader_cache_counts(counts);
            logf(Level::Debug, TARGET, "shaders: from the cache and translated so far hits={} misses={}", counts[0],
                 counts[1]);
        }
    }
    vicious_gpu_capture_frame_drew(frame, vicious_gpu_draw_drawn());
#ifdef VICIOUS_DIAGNOSTICS
    if (vicious_gpu_capture_listed(frame) != 0) vicious_gpu_capture_dump_targets(frame);
#endif
    if (planes > 0 && plane_parameters && plane_parameters->count > 0 && plane_parameters->resources) {
        const void* resource = plane_parameters->resources[0];
        const void* texture = nullptr;
        const void* twin = nullptr;
        if (vicious_gpu_resource_host_side(resource, &texture, &twin) != 0 && texture &&
            vicious_gpu_host_present() != 0) {
#ifdef VICIOUS_DIAGNOSTICS
            if (vicious_gpu_capture_listed(frame) != 0) {
                // The line of a captured frame's picture: the title's
                // resource and the layouts of the host texture shown.
                std::string layouts;
                vicious_gpu_resource_host_layouts(
                    texture,
                    [](void* ctx, const uint32_t* sub, uint32_t layout) {
                        auto& out = *static_cast<std::string*>(ctx);
                        out += std::format("{}([{}, {}, {}, {}, {}, {}], {})", out.empty() ? "" : ", ", sub[0],
                                           sub[1], sub[2], sub[3], sub[4], sub[5], layout);
                    },
                    &layouts);
                logf(Level::Debug, TARGET, "present: a captured frame's picture frame={} resource={} layouts=[{}]",
                     frame, resource, layouts);
            }
#endif
            // The planes after the first, each by its first resource.
            std::vector<const void*> over;
            for (uint32_t i = 1; i < planes; i++) {
                const Plane& p = plane_parameters[i];
                if (p.count > 0 && p.resources)
                    if (const void* copy = vicious_gpu_resource_host_copy(const_cast<void*>(p.resources[0])))
                        over.push_back(copy);
            }
            const uint64_t reflex = vicious_gpu_reflex_present_begin();
            [[maybe_unused]] const int32_t shown = vicious_gpu_hostdev_show(texture, over.data(), over.size(), frame);
            vicious_gpu_reflex_present_end(reflex);
#ifdef VICIOUS_DIAGNOSTICS
            blinks(frame, resource, shown);
#endif
            for (const void* o : over) vicious_gpu_host_texture_release(o);
        }
        if (texture) vicious_gpu_host_texture_release(texture);
        if (twin) vicious_gpu_twin_release(twin);
    }
    // Diagnostics: the pass recorder's frame, triggers and saves.
#ifdef VICIOUS_DIAGNOSTICS
    vicious_gpu_passrec_presented(frame);
#endif
    if (const Hook* hook = ON_PRESENT.load(std::memory_order_acquire)) hook->f(hook->ctx);
    // The profiler's frame: from present to present.
#ifdef VICIOUS_TRACY
    if (vicious_tracy_connected() != 0) vicious_tracy_frame_mark(nullptr);
#endif
    return S_OK;
}

void description(const void* self, QueueDesc* out) {
    if (out) *out = queue(self).desc;
}

// The queue methods by their slot in older titles' queues (the 2020-era
// layout): IUnknown 3, object 4, device child 1, queue 26 (12 as on PC, then
// console ones).
//
// Newer titles' queues have two more methods before Signal, which moved from
// 0x70 to 0x80: every slot from 0x70 on is two later (taken here as starting
// exactly at 0x70, the methods before it kept in place). Inferred from the
// title's calls: Signal 0x80 (fence, value), timestamp frequency 0x90
// (title+0x24841a6), suspend and resume 0xb8/0xc0, PresentX 0x100, the
// frame-token submission 0x118 (count, lists, token, flags)
// (title+0x24821dd).
constexpr size_t newer_slot(size_t slot) {
    return slot >= 14 ? slot + 2 : slot;
}

// The table has the newer queues' length, 38 methods (to 0x128): a call of
// one we do not have is answered and said, not a jump past the table.
namespace ct = core::calltimes;

template <bool NEWER>
const void* const* functions() {
    static const Table<38> table = [] {
        Table<38> t(QUEUE, true);
        const auto at = [](size_t slot) { return NEWER ? newer_slot(slot) : slot; };
        t.set(at(0), &query);
        t.set(at(2), &release);
        t.set(at(7), &vicious_gpu_object_parent_device);  // 0x38
        t.set(at(10), ct::method<&execute, ct::Group::Execute>());                          // 0x50
        t.set(at(11), &marker);                           // 0x58 set marker
        t.set(at(12), &marker);                           // 0x60 begin event
        t.set(at(13), &marker);                           // 0x68 end event
        t.set(at(14), ct::method<&signal, ct::Group::QueueSignal>());                           // 0x70
        t.set(at(15), ct::method<&wait, ct::Group::QueueWait>());                             // 0x78
        t.set(at(16), &timestamp_frequency);              // 0x80
        t.set(at(26), &description);                      // 0xd0
        // 29 (0xe8) CopyPageMappingsBatchX: the title's streaming pager calls
        // it, and it does not run (pager.cpp); a call is said by the slot's
        // report.
        t.set(at(30), ct::method<&present, ct::Group::Present>());    // 0xf0
        t.set(at(33), ct::method<&execute_x, ct::Group::Execute>());  // 0x108
        t.set(at(32), ct::method<&signal2_x, ct::Group::QueueSignal>());  // 0x100
        return t;
    }();
    return table.slots;
}

HRESULT create(const void*, const QueueDesc* given, const uint8_t* iid, const void** out) {
    // The title passes a description (null is tolerated).
    if (!given) return E_INVALIDARG;
    logf(Level::Debug, TARGET,
         "queues: command queue made desc=QueueDesc {{ kind: {}, priority: {}, flags: {}, nodes: {} }}", given->kind,
         given->priority, given->flags, given->nodes);
    auto* q = new Queue;
    q->object.functions = vicious_gpu_device_newer() != 0 ? functions<true>() : functions<false>();
    q->kind = given->kind;
    q->desc = *given;
    return hand_out(QUEUE, q, iid, QUEUE_IIDS, out);
}

// Device method CreateCommandQueueX. The host picks engines itself, so the
// queue is created as on PC.
HRESULT create_x(const void* self, const QueueDescX* x, const uint8_t* iid, const void** out) {
    // The title passes a description (null is tolerated).
    if (!x) return E_INVALIDARG;
    logf(Level::Debug, TARGET,
         "queues: console command queue made desc=QueueDescX {{ kind: {}, flags: {}, engine_or_pipe: {}, queue: {} }}",
         x->kind, x->flags, x->engine_or_pipe, x->queue);
    const QueueDesc pc{x->kind, 0, x->flags, 1};
    return create(self, &pc, iid, out);
}

}  // namespace

// A title queue call, the helper and the value watcher leave at a held lock,
// the flag set (RECHECK); a fence signal and the present wait for it.
void release_held(Releaser by) {
    {
        std::lock_guard g(WAITING_LOCK);
        if (WAITING.empty()) return;
    }
    Zones zones(PLACE_RELEASE);
    std::unique_lock<std::mutex> one(RELEASING, std::defer_lock);
    if (by == Releaser::Fence || by == Releaser::Present) {
        one.lock();
    } else {
        RECHECK.store(true, SEQ);
        if (!one.try_lock()) return;
    }
    do {
        RECHECK.store(false, SEQ);
        drain_held();
        one.unlock();
    } while (RECHECK.load(SEQ) && one.try_lock());
}

// What each waiting queue holds, for the stall report (stall.cpp): its
// kind, what it stands at with the value there now, and what is behind
// that. A title thread that waits for a fence a queue holds a signal of,
// before the present that would run the queue on, waits for good (the
// title's synchronous texture read-back does, in three runs). Looks without
// waiting: a lock found held is said.
std::vector<std::string> held_report() {
    std::unique_lock waiting(WAITING_LOCK, std::try_to_lock);
    if (!waiting.owns_lock()) return {"queues: the list of waiting queues is locked"};
    std::vector<std::string> lines;
    for (size_t qa : WAITING) {
        // A live queue: one is freed and taken off the list with the list
        // locked (release).
        Queue& q = *reinterpret_cast<Queue*>(qa);
        std::unique_lock held(q.held_lock, std::try_to_lock);
        if (!held.owns_lock()) {
            lines.push_back(std::format("queue {:#x} kind {}: what it holds is locked", qa, q.kind));
            continue;
        }
        std::string stands = "nothing";
        if (!q.held.empty()) {
            const Held& front = q.held.front();
            if (const auto* w = std::get_if<HeldWait>(&front))
                stands = std::format("a wait for the fence {:#x} to reach {} (now {})", w->fence, w->value,
                                     vicious_gpu_fence_value(reinterpret_cast<const void*>(w->fence)));
            else if (const auto* v = std::get_if<HeldValue>(&front))
                stands = std::format("{} (in memory now: {})", debug(v->wait), debug(v->wait.now()));
            else if (const auto* r = std::get_if<HeldRun>(&front))
                stands = std::format("a submission of {} lists", r->order.size());
            else if (const auto* s = std::get_if<HeldSignal>(&front))
                stands = std::format("a signal of the fence {:#x} to {}", s->fence, s->value);
        }
        size_t counts[4] = {};
        std::string signals = "[";
        size_t listed = 0;
        for (const Held& h : q.held) {
            counts[h.index()]++;
            if (const auto* s = std::get_if<HeldSignal>(&h); s && listed < 4) {
                if (listed++ > 0) signals += ", ";
                signals += std::format("\"{:#x} to {} (now {})\"", s->fence, s->value,
                                       vicious_gpu_fence_value(reinterpret_cast<const void*>(s->fence)));
            }
        }
        signals += "]";
        lines.push_back(std::format(
            "queue {:#x} kind {} stands at {}; behind it {} fence waits, {} value waits, {} submissions, {} signals {}",
            qa, q.kind, stands, counts[0], counts[1], counts[2], counts[3], signals));
    }
    return lines;
}

// The PC's performance counter in TIMESTAMP_FREQUENCY ticks since the program
// started (before any list the title asks the time in).
struct PcClock {
    LARGE_INTEGER start{};
    LARGE_INTEGER hz{};
    PcClock() {
        QueryPerformanceFrequency(&hz);
        QueryPerformanceCounter(&start);
    }
    uint64_t ticks(int64_t counter) const {
        const int64_t past = std::max<int64_t>(counter - start.QuadPart, 0);
        return uint64_t(past / hz.QuadPart) * TIMESTAMP_FREQUENCY +
               uint64_t(past % hz.QuadPart) * TIMESTAMP_FREQUENCY / uint64_t(hz.QuadPart);
    }
};
const PcClock PC_CLOCK;

// The card's clock `stamp`, of host queue `queue`, on the same scale. The two
// clocks are held together once a second. Never less than the last one given
// for that queue; one tick more than it where the card stored none (its list
// was left out).
uint64_t title_ticks(size_t queue, uint64_t stamp) {
    struct Queue {
        uint64_t card = 0, pc = 0, hz = 0, last = 0;
        int64_t taken = 0;
    };
    static std::mutex lock;
    static Queue queues[2];
    std::lock_guard g(lock);
    Queue& q = queues[queue < 2 ? queue : 0];
    if (stamp == UINT64_MAX) return ++q.last;
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    if (q.hz == 0 || now.QuadPart - q.taken > PC_CLOCK.hz.QuadPart) {
        uint64_t card = 0, pc = 0, hz = 0;
        if (vicious_gpu_queue_clocks(queue < 2 ? queue : 0, &card, &pc, &hz) != 0 && hz != 0) q.card = card, q.pc = pc, q.hz = hz;
        q.taken = now.QuadPart;
    }
    if (q.hz == 0) return q.last = std::max(q.last + 1, PC_CLOCK.ticks(now.QuadPart));
    const double off = double(int64_t(stamp - q.card)) * double(PC_CLOCK.hz.QuadPart) / double(q.hz);
    return q.last = std::max(q.last, PC_CLOCK.ticks(int64_t(q.pc) + int64_t(off)));
}

// What a list's bottom-of-pipe write stores when the list has run.
void written_write(commands::Written what, uint8_t* at, size_t bytes) {
    using K = commands::WrittenKind;
    // The layer's own words: an aligned qword held while the list that
    // writes it is.
    const auto own = [at] { return std::atomic_ref<uint64_t>(*reinterpret_cast<uint64_t*>(at)); };
    switch (what.kind) {
    case K::Own: own().store(what.value, RELAXED); return;
    case K::Add: {
        // A qword of a mapping the list keeps.
        const uint64_t n = *reinterpret_cast<const volatile uint64_t*>(static_cast<size_t>(what.value));
        own().fetch_add(n, RELAXED);
        return;
    }
    default: break;
    }
    uint64_t value = 0;
    switch (what.kind) {
    case K::Value: value = what.value; break;
    case K::GpuTimestamp: {
        // The moment the list is found done.
        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        value = PC_CLOCK.ticks(now.QuadPart);
        break;
    }
    case K::CardStamp:
        value = title_ticks(what.queue, *reinterpret_cast<const volatile uint64_t*>(static_cast<size_t>(what.value)));
        break;
    case K::SystemTimestamp: {
        // The CPU's performance counter.
        LARGE_INTEGER count{};
        QueryPerformanceCounter(&count);
        value = uint64_t(count.QuadPart);
        break;
    }
    // A mapped buffer the list keeps until its reset.
    case K::Mapped: value = *reinterpret_cast<const volatile uint64_t*>(static_cast<size_t>(what.value)); break;
    case K::Answer: value = vicious_gpu_query_landed(static_cast<size_t>(what.value)); break;
    default: return;
    }
    // The title names writable GPU memory (unified with ours).
    if (bytes == 4) {
        const uint32_t low = uint32_t(value);
        std::memcpy(at, &low, 4);
    } else {
        std::memcpy(at, &value, 8);
    }
    // Into a live piece's system copy: the piece does not see it (counted).
#ifdef VICIOUS_DIAGNOSTICS
    vicious_gpu_pieces_ours(reinterpret_cast<size_t>(at), bytes, 0 /* BottomOfPipe */);
#endif
    // Into the heap fed in the card's memory: likewise.
    vicious_gpu_heapfeed_layer_wrote(reinterpret_cast<size_t>(at), bytes);
}

uint64_t presented() {
    return vicious_gpu_queue_frames.load(RELAXED);
}

}  // namespace vicious::gpu::queue

using namespace vicious::gpu;

extern "C" {

vicious_gpu_hresult vicious_gpu_queue_create(const void* device, const void* desc, const uint8_t* iid,
                                             const void** out) {
    return queue::create(device, static_cast<const queue::QueueDesc*>(desc), iid, out);
}

vicious_gpu_hresult vicious_gpu_queue_create_x(const void* device, const void* desc, const uint8_t* iid,
                                               const void** out) {
    return queue::create_x(device, static_cast<const queue::QueueDescX*>(desc), iid, out);
}

void vicious_gpu_queue_release_held(uint32_t by) {
    queue::release_held(queue::Releaser(by < 5 ? by : 0));
}

void vicious_gpu_queue_held_report(vicious_gpu_text_sink sink, void* ctx) {
    for (const std::string& line : queue::held_report())
        sink(ctx, reinterpret_cast<const uint8_t*>(line.data()), line.size());
}

void vicious_gpu_queue_written_write(const vicious_gpu_written* what, uint8_t* at, size_t bytes) {
    commands::Written w{};
    std::memcpy(&w, what, sizeof w);
    queue::written_write(w, at, bytes);
}

void vicious_gpu_queue_handed(uint64_t out[2]) {
    out[0] = queue::HANDED_RUN.load(std::memory_order_acquire);
    out[1] = queue::HANDED.load(std::memory_order_acquire);
}

void vicious_gpu_queue_on_present(void (*hook)(void* ctx), void* ctx) {
    auto* made = new queue::Hook{hook, ctx};
    const queue::Hook* none = nullptr;
    if (!queue::ON_PRESENT.compare_exchange_strong(none, made, std::memory_order_acq_rel)) delete made;
}

}  // extern "C"

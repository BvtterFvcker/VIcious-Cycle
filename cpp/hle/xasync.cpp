// XTaskQueue and XAsync: the runtime's callback queues and async-call
// blocks, served as the task-queue provider's object from QueryApiImpl.
//
// As documented for the public API: a queue has a work port and a
// completion port, each dispatched manually (the title calls dispatch), on
// a thread pool, serialised on one thread, or immediately on the
// submitting thread. A null queue handle means the process queue. An async
// block's system area holds its status and result size, so both stay
// readable after our state for the call is gone.
#include "hle/xasync.h"

#include <windows.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <utility>

#include "bridge/hle.h"
#include "hle/placement.h"
#include "hle/registry.h"
#include "hle/threadname.h"

namespace vicious::hle::xasync {
namespace {

// The task-queue provider; it is also the interface id titles ask for.
constexpr Guid kProvider{0x073b7dcb, 0x1fcf, 0x4030, {0x94, 0xbe, 0xe3, 0xc9, 0xeb, 0x62, 0x34, 0x28}};

constexpr uint32_t kWork = 0;
constexpr uint32_t kCompletion = 1;
constexpr uint32_t kInfinite = UINT32_MAX;

using Callback = void(__stdcall*)(void* context, bool canceled);
using MonitorCallback = void(__stdcall*)(void* context, Queue* queue, uint32_t port);
using TerminatedCallback = void(__stdcall*)(void* context);
using Work = HRESULT(__stdcall*)(AsyncBlock* block);

enum class Mode : uint32_t { Manual, ThreadPool, Serialized, Immediate };

std::optional<Mode> mode_of(uint32_t raw) {
    if (raw > uint32_t(Mode::Immediate)) return std::nullopt;
    return Mode(raw);
}

void name_thread(std::string_view name) { vicious::hle::thread_name(name.data(), name.size()); }

// A pending call's work keeps its state while it runs and completes only the
// call it was for; a delayed submission of a terminated queue runs canceled.
// VICIOUS_XASYNC_SAFE=0: as before.
bool safe_on() {
    static const bool on = [] {
        char v[8] = {};
        const DWORD n = GetEnvironmentVariableA("VICIOUS_XASYNC_SAFE", v, sizeof v);
        return n == 0 || n >= sizeof v || v[0] != '0';
    }();
    return on;
}

// A title callback and its context.
struct Task {
    void* context;
    Callback callback;
    void run(bool canceled) const { callback(context, canceled); }
};

// A counted reference to a port or queue: handles are their addresses,
// duplicating and closing a handle add and drop a reference.
template <class T>
class Ref {
public:
    Ref() = default;
    // Takes over one reference already counted.
    static Ref adopt(T* p) {
        Ref r;
        r.p_ = p;
        return r;
    }
    // Counts one more reference to `p`.
    static Ref share(T* p) {
        if (p) p->refs.fetch_add(1, std::memory_order_relaxed);
        return adopt(p);
    }
    Ref(const Ref& o) : p_(o.p_) {
        if (p_) p_->refs.fetch_add(1, std::memory_order_relaxed);
    }
    Ref(Ref&& o) noexcept : p_(std::exchange(o.p_, nullptr)) {}
    Ref& operator=(Ref o) noexcept {
        std::swap(p_, o.p_);
        return *this;
    }
    ~Ref() { drop(p_); }
    // Gives the reference up to the caller (a handle).
    T* leak() { return std::exchange(p_, nullptr); }
    T* get() const { return p_; }
    T* operator->() const { return p_; }
    T& operator*() const { return *p_; }
    explicit operator bool() const { return p_ != nullptr; }
    static void drop(T* p) {
        if (p && p->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) delete p;
    }

private:
    T* p_ = nullptr;
};

// The thread pool behind thread-pool ports: idle workers are reused, and a
// new one starts whenever more tasks wait than workers idle, so a callback
// that blocks on another never starves it. Workers stay for reuse.
class Pool {
public:
    void submit(Task task) {
        std::unique_lock guard(lock_);
        tasks_.push_back(task);
        if (tasks_.size() > idle_) {
            std::thread([this] {
                name_thread("xasync: worker");
                placement::title_thread();
                work();
            }).detach();
        } else {
            ready_.notify_one();
        }
    }

private:
    void work() {
        std::unique_lock guard(lock_);
        for (;;) {
            while (tasks_.empty()) {
                ++idle_;
                ready_.wait(guard);
                --idle_;
            }
            const Task task = tasks_.front();
            tasks_.pop_front();
            guard.unlock();
            task.run(false);
            guard.lock();
        }
    }

    std::mutex lock_;
    std::deque<Task> tasks_;
    size_t idle_ = 0;
    std::condition_variable ready_;
};

Pool& pool() {
    static Pool* p = new Pool;  // workers outlive static destruction
    return *p;
}

}  // namespace

struct Port {
    std::atomic<long> refs{1};
    Mode mode;
    std::mutex lock;
    std::deque<Task> tasks;
    std::condition_variable ready;

    explicit Port(Mode m) : mode(m) {}

    static Ref<Port> make(Mode mode) {
        Ref<Port> port = Ref<Port>::adopt(new Port(mode));
        if (mode == Mode::Serialized) {
            // The worker ends once it holds the last reference (every queue
            // using the port is closed) and nothing is left to run.
            std::thread([worker = port] {
                name_thread("xasync: serialized port");
                placement::title_thread();
                for (;;) {
                    if (const auto task = worker->take(1000, [] { return false; }))
                        task->run(false);
                    else if (worker->refs.load(std::memory_order_acquire) == 1)
                        break;
                }
            }).detach();
        }
        return port;
    }

    void submit(Task task) {
        switch (mode) {
            case Mode::Immediate:
                task.run(false);
                break;
            case Mode::ThreadPool:
                pool().submit(task);
                break;
            case Mode::Manual:
            case Mode::Serialized: {
                std::lock_guard guard(lock);
                tasks.push_back(task);
            }
                ready.notify_one();
                break;
        }
    }

    // The next queued task, waiting up to `timeout_ms`, or until `ended`
    // (checked whenever the port is woken) says no task will come.
    template <class Ended>
    std::optional<Task> take(uint32_t timeout_ms, Ended ended) {
        std::unique_lock guard(lock);
        const auto go = [&] { return !tasks.empty() || ended(); };
        if (timeout_ms == kInfinite)
            ready.wait(guard, go);
        else
            ready.wait_for(guard, std::chrono::milliseconds(timeout_ms), go);
        if (tasks.empty()) return std::nullopt;
        const Task task = tasks.front();
        tasks.pop_front();
        return task;
    }
};

namespace {
// (below Queue: the timer of delayed submissions)
void submit_later(Ref<Queue> queue, uint32_t port, uint32_t delay_ms, Task task);
}  // namespace

struct Monitor {
    uint64_t token;
    void* context;
    MonitorCallback callback;
};

struct Queue {
    std::atomic<long> refs{1};
    Ref<Port> ports[2];
    std::mutex monitors_lock;
    std::vector<Monitor> monitors;
    std::atomic<bool> terminated{false};

    static Ref<Queue> make(Ref<Port> work, Ref<Port> completion) {
        Queue* q = new Queue;
        q->ports[0] = std::move(work);
        q->ports[1] = std::move(completion);
        return Ref<Queue>::adopt(q);
    }

    HRESULT submit(uint32_t port, uint32_t delay_ms, Task task) {
        if (port > kCompletion) return kInvalidArg;
        if (terminated.load(std::memory_order_acquire)) return kAbort;
        if (delay_ms == 0) {
            deliver(port, task);
        } else {
            submit_later(Ref<Queue>::share(this), port, delay_ms, task);
        }
        return kOk;
    }

    void deliver(uint32_t port, Task task) {
        ports[port]->submit(task);
        // Copied out: a monitor may unregister itself.
        std::vector<Monitor> copy;
        {
            std::lock_guard guard(monitors_lock);
            copy = monitors;
        }
        for (const auto& m : copy) m.callback(m.context, this, port);
    }
};

namespace {

// Delayed submissions: a pending list and one timer
// for the next closest time. One thread waits; each submission that comes
// due is delivered by the pool, since delivering runs title code (the
// queue's monitors, an immediate port's callback) and a slow one must hold
// no other up.
struct Due {
    Ref<Queue> queue;
    uint32_t port;
    Task task;
};

void __stdcall deliver_due(void* context, bool) {
    const std::unique_ptr<Due> due(static_cast<Due*>(context));
    // Its queue was terminated meanwhile: it runs canceled, not queued.
    if (safe_on() && due->queue->terminated.load(std::memory_order_acquire)) {
        due->task.run(true);
        return;
    }
    due->queue->deliver(due->port, due->task);
}

class Timer {
public:
    void add(uint32_t delay_ms, Due* due) {
        const auto at = std::chrono::steady_clock::now() + std::chrono::milliseconds(delay_ms);
        {
            std::lock_guard guard(lock_);
            pending_.emplace(at, due);
            if (!started_) {
                started_ = true;
                try {
                    std::thread([this] { run(); }).detach();
                } catch (...) {
                    started_ = false;  // (the next submission tries again)
                }
            }
        }
        wake_.notify_one();
    }

    // Takes out the submissions of `queue` still waiting for their time.
    std::vector<Due*> take_for(const Queue* queue) {
        std::vector<Due*> out;
        std::lock_guard guard(lock_);
        for (auto it = pending_.begin(); it != pending_.end();) {
            if (it->second->queue.get() == queue) {
                out.push_back(it->second);
                it = pending_.erase(it);
            } else {
                ++it;
            }
        }
        return out;
    }

private:
    void run() {
        name_thread("xasync: delayed callbacks");
        std::unique_lock guard(lock_);
        for (;;) {
            if (pending_.empty()) {
                wake_.wait(guard);
                continue;
            }
            const auto next = pending_.begin();
            if (std::chrono::steady_clock::now() < next->first) {
                wake_.wait_until(guard, next->first);
                continue;
            }
            Due* const due = next->second;
            pending_.erase(next);
            guard.unlock();
            pool().submit({due, deliver_due});
            guard.lock();
        }
    }

    std::mutex lock_;
    std::condition_variable wake_;
    // By the time each is due; those due together in the order submitted.
    std::multimap<std::chrono::steady_clock::time_point, Due*> pending_;
    bool started_ = false;
};

Timer& timer() {
    static Timer* t = new Timer;  // its thread outlives static destruction
    return *t;
}

void submit_later(Ref<Queue> queue, uint32_t port, uint32_t delay_ms, Task task) {
    timer().add(delay_ms, new Due{std::move(queue), port, task});
}

// The process queue: not set until first used (then a thread-pool queue),
// set and empty once the title clears it.
std::mutex process_lock;
bool process_set = false;
Ref<Queue>* process_queue_slot() {
    static Ref<Queue>* slot = new Ref<Queue>;  // lives as long as the program
    return slot;
}

Ref<Queue> process_queue() {
    std::lock_guard guard(process_lock);
    if (!process_set) {
        *process_queue_slot() = Queue::make(Port::make(Mode::ThreadPool), Port::make(Mode::ThreadPool));
        process_set = true;
    }
    return *process_queue_slot();
}

// A new reference to the queue behind `handle` (null: the process queue).
Ref<Queue> queue(Queue* handle) {
    if (!handle) return process_queue();
    return Ref<Queue>::share(handle);
}

HRESULT WINAPI queue_create(uint32_t work, uint32_t completion, Queue** out) {
    const auto w = mode_of(work), c = mode_of(completion);
    if (!w || !c || !out) return kInvalidArg;
    *out = Queue::make(Port::make(*w), Port::make(*c)).leak();
    return kOk;
}

// A port handle points at the port, which its queue keeps alive.
HRESULT WINAPI queue_get_port(Queue* handle, uint32_t port, Port** out) {
    const Ref<Queue> q = queue(handle);
    if (!q) return kInvalidArg;
    if (port > kCompletion || !out) return kInvalidArg;
    *out = q->ports[port].get();
    return kOk;
}

HRESULT WINAPI queue_create_composite(Port* work, Port* completion, Queue** out) {
    if (!work || !completion || !out) return kInvalidArg;
    *out = Queue::make(Ref<Port>::share(work), Ref<Port>::share(completion)).leak();
    return kOk;
}

HRESULT WINAPI queue_duplicate(Queue* handle, Queue** out) {
    Ref<Queue> q = queue(handle);
    if (!q || !out) return kInvalidArg;
    *out = q.leak();
    return kOk;
}

void WINAPI queue_close(Queue* handle) { Ref<Queue>::drop(handle); }

// Runs one queued callback of a manual port; false if none came in time,
// or none can come: the queue was terminated (which ends a wait under way,
// as a dispatcher thread's loop expects).
bool WINAPI queue_dispatch(Queue* handle, uint32_t port, uint32_t timeout_ms) {
    const Ref<Queue> q = queue(handle);
    if (!q || port > kCompletion) return false;
    Port& p = *q->ports[port];
    if (p.mode != Mode::Manual) return false;
    const auto task = p.take(timeout_ms, [&] { return q->terminated.load(std::memory_order_acquire); });
    if (!task) return false;
    task->run(false);
    return true;
}

HRESULT WINAPI queue_submit_delayed(Queue* handle, uint32_t port, uint32_t delay_ms, void* context,
                                    Callback callback) {
    const Ref<Queue> q = queue(handle);
    if (!q || !callback) return kInvalidArg;
    return q->submit(port, delay_ms, {context, callback});
}

// Cancels what is still queued (callbacks see `canceled`), refuses new
// work, then calls `callback`.
HRESULT WINAPI queue_terminate(Queue* handle, uint8_t, void* context, TerminatedCallback callback) {
    const Ref<Queue> q = queue(handle);
    if (!q) return kInvalidArg;
    q->terminated.store(true, std::memory_order_release);
    for (auto& port : q->ports) {
        std::deque<Task> pending;
        {
            std::lock_guard guard(port->lock);
            pending.swap(port->tasks);
        }
        // Dispatches waiting on this queue end: nothing more will come.
        // (Those of other queues on the port see theirs is open and wait
        // on.) After the lock above, so none misses both flag and wake.
        port->ready.notify_all();
        for (const auto& task : pending) task.run(true);
    }
    // Its delayed submissions not yet due run canceled too, before the
    // callback: after it the title may free what they point to.
    if (safe_on())
        for (Due* d : timer().take_for(q.get())) {
            const std::unique_ptr<Due> due(d);
            due->task.run(true);
        }
    if (callback) callback(context);
    return kOk;
}

std::atomic<uint64_t> next_token{1};

HRESULT WINAPI queue_register_monitor(Queue* handle, void* context, MonitorCallback callback, uint64_t* token) {
    const Ref<Queue> q = queue(handle);
    if (!q || !callback || !token) return kInvalidArg;
    const uint64_t id = next_token.fetch_add(1, std::memory_order_relaxed);
    {
        std::lock_guard guard(q->monitors_lock);
        q->monitors.push_back({id, context, callback});
    }
    *token = id;
    return kOk;
}

void WINAPI queue_unregister_monitor(Queue* handle, uint64_t token) {
    const Ref<Queue> q = queue(handle);
    if (!q) return;
    std::lock_guard guard(q->monitors_lock);
    std::erase_if(q->monitors, [&](const Monitor& m) { return m.token == token; });
}

// A new handle to the process queue, if there is one.
bool WINAPI queue_get_process(Queue** out) {
    Ref<Queue> found = process_queue();
    const bool some = bool(found);
    if (out) *out = found.leak();
    return some;
}

void WINAPI queue_set_process(Queue* handle) {
    Ref<Queue> next = handle ? queue(handle) : Ref<Queue>();
    std::lock_guard guard(process_lock);
    *process_queue_slot() = std::move(next);
    process_set = true;
}

// One call in flight, until its result is taken or it fails.
struct Call {
    Provider provider;
    void* context;
    const void* identity;
    std::mutex lock;
    bool done = false;
    std::condition_variable finished;

    HRESULT run(uint32_t op, AsyncBlock* block, size_t size = 0, void* buffer = nullptr) const {
        const ProviderData data{block, size, buffer, context};
        return provider(op, &data);
    }
};

// Calls by block address.
std::mutex calls_lock;
std::unordered_map<AsyncBlock*, std::shared_ptr<Call>>& calls() {
    static auto* map = new std::unordered_map<AsyncBlock*, std::shared_ptr<Call>>;
    return *map;
}

std::shared_ptr<Call> call_of(AsyncBlock* block) {
    std::lock_guard guard(calls_lock);
    const auto it = calls().find(block);
    return it == calls().end() ? nullptr : it->second;
}

// The block's status and result-size words (the title's block outlives
// the call; its system area is ours).
std::atomic_ref<uintptr_t> status_word(AsyncBlock* block) { return std::atomic_ref(block->internal[1]); }
std::atomic_ref<uintptr_t> size_word(AsyncBlock* block) { return std::atomic_ref(block->internal[2]); }

HRESULT status(AsyncBlock* block) { return HRESULT(uint32_t(status_word(block).load(std::memory_order_acquire))); }

void release(AsyncBlock* block) {
    // Unlocked before the provider runs: it may call back into us.
    std::shared_ptr<Call> removed;
    {
        std::lock_guard guard(calls_lock);
        const auto it = calls().find(block);
        if (it != calls().end()) {
            removed = std::move(it->second);
            calls().erase(it);
        }
    }
    if (removed) removed->run(kCleanup, block);
}

void __stdcall do_work(void* context, bool canceled) {
    auto* block = static_cast<AsyncBlock*>(context);
    const auto call = call_of(block);
    if (!call) return;
    const HRESULT hr = canceled ? kAbort : call->run(kDoWork, block);
    if (hr != kPending) complete(block, hr, 0);
}

void __stdcall run_completion(void* context, bool) {
    auto* block = static_cast<AsyncBlock*>(context);
    // Read before the status was published; see complete.
    if (block->callback) block->callback(block);
}

HRESULT __stdcall run_provider(uint32_t op, const ProviderData* data) {
    switch (op) {
        case kBegin:
            return schedule(data->block, 0);
        case kDoWork:
            return reinterpret_cast<Work>(data->context)(data->block);
        default:
            return kOk;
    }
}

}  // namespace

HRESULT begin(AsyncBlock* block, void* context, const void* identity, const char*, Provider provider) {
    if (!provider || !block || call_of(block)) return kInvalidArg;
    status_word(block).store(uintptr_t(uint32_t(kPending)), std::memory_order_release);
    size_word(block).store(0, std::memory_order_release);
    auto call = std::make_shared<Call>();
    call->provider = provider;
    call->context = context;
    call->identity = identity;
    {
        std::lock_guard guard(calls_lock);
        calls()[block] = call;
    }
    // A failed begin fails the call, so the completion routine still runs.
    const HRESULT hr = call->run(kBegin, block);
    if (hr < 0) complete(block, hr, 0);
    return kOk;
}

// Queues the provider's DoWork on the block's work port.
HRESULT schedule(AsyncBlock* block, uint32_t delay_ms) {
    if (!block || !call_of(block)) return kInvalidArg;
    const Ref<Queue> q = queue(block->queue);
    if (!q) return kInvalidArg;
    return q->submit(kWork, delay_ms, {block, do_work});
}

// Records the result of `call` (the first one wins), wakes waiters and
// queues the completion routine on the block's completion port. Nothing for
// a call already over (its block may be free or hold a newer call).
static void complete_call(AsyncBlock* block, const std::shared_ptr<Call>& call, HRESULT result,
                          size_t required_size) {
    if (!call || result == kPending) return;
    std::unique_lock done(call->lock);
    if (call->done) return;
    // Read before publishing: once the status is set, the title may free
    // the block.
    Queue* const handle = block->queue;
    const bool routine = block->callback != nullptr;
    if (result < 0 || required_size == 0) release(block);
    size_word(block).store(required_size, std::memory_order_release);
    status_word(block).store(uintptr_t(uint32_t(result)), std::memory_order_release);
    call->done = true;
    call->finished.notify_all();
    done.unlock();
    if (routine) {
        const Task task{block, run_completion};
        const Ref<Queue> q = queue(handle);
        if (!q || q->submit(kCompletion, 0, task) != kOk) task.run(true);
    }
}

// The block's call's result.
void complete(AsyncBlock* block, HRESULT result, size_t required_size) {
    complete_call(block, call_of(block), result, required_size);
}

HRESULT get_status(AsyncBlock* block, bool wait) {
    if (!block) return kInvalidArg;
    if (wait) {
        if (const auto call = call_of(block)) {
            std::unique_lock done(call->lock);
            call->finished.wait(done, [&] { return call->done; });
        }
    }
    return status(block);
}

HRESULT get_result_size(AsyncBlock* block, size_t* out) {
    if (!block || !out) return kInvalidArg;
    const HRESULT hr = status(block);
    // Any nonnegative completion carries a result, not just S_OK: S_FALSE
    // is a success code too and a provider may return data with it.
    if (hr >= 0) *out = size_word(block).load(std::memory_order_acquire);
    return hr;
}

// Asks the provider to cancel; the call fails with E_ABORT unless the
// provider completed it first.
void cancel(AsyncBlock* block) {
    if (const auto call = call_of(block)) {
        call->run(kCancel, block);
        complete(block, kAbort, 0);
    }
}

// Has the provider write the result into `buffer`, then ends the call.
HRESULT get_result(AsyncBlock* block, const void* identity, size_t buffer_size, void* buffer, size_t* used) {
    if (!block) return kInvalidArg;
    const HRESULT hr = status(block);
    const size_t size = size_word(block).load(std::memory_order_acquire);
    if (hr < 0 || size == 0) {
        if (hr >= 0 && used) *used = 0;
        return hr;
    }
    const auto call = call_of(block);
    if (!call) return kIllegalMethodCall;
    if (call->identity != identity) return kInvalidArg;
    if (buffer_size < size || !buffer) return kNotSufficientBuffer;
    const HRESULT got = call->run(kGetResult, block, buffer_size, buffer);
    if (used) *used = size;
    release(block);
    return got;
}

namespace {

// A call already over: its error, or the bytes get_result hands out.
struct Done {
    Outcome outcome;
};

HRESULT __stdcall done_provider(uint32_t op, const ProviderData* data) {
    auto* state = static_cast<Done*>(data->context);
    switch (op) {
        case kCleanup:
            delete state;
            break;
        case kBegin: {
            // Copied out: completing may clean up.
            const HRESULT hr = state->outcome.hr;
            const size_t len = hr < 0 ? 0 : state->outcome.bytes.size();
            complete(data->block, hr < 0 ? hr : kOk, len);
            break;
        }
        case kGetResult:
            // The runtime checked the buffer's size.
            if (state->outcome.hr >= 0 && !state->outcome.bytes.empty())
                std::memcpy(data->buffer, state->outcome.bytes.data(), state->outcome.bytes.size());
            break;
        default:
            break;
    }
    return kOk;
}

// The work's state: the work until it starts, then its bytes. Held by the
// call and, while it runs, by the work (safe_on): the last to let go frees
// it, so a call canceled under its running work frees nothing the work uses.
struct Later {
    std::mutex lock;
    std::function<Outcome()> work;
    std::vector<uint8_t> bytes;
    std::atomic<uint32_t> refs{1};
    // Set when the call is cleaned up: the work completes nothing then.
    std::atomic<bool> cleaned{false};
    void keep() { refs.fetch_add(1, std::memory_order_relaxed); }
    void drop() {
        if (refs.fetch_sub(1, std::memory_order_acq_rel) == 1) delete this;
    }
};

// A pending call's work, run by the pool (its completion can run the
// title's callback there); with safe_on, the call it completes.
struct LaterRun {
    AsyncBlock* block;
    Later* state;
    std::function<Outcome()> work;
    std::shared_ptr<Call> call;
};

void __stdcall run_later(void* context, bool) {
    const std::unique_ptr<LaterRun> r(static_cast<LaterRun*>(context));
    if (r->call) {
        struct Drop {
            Later* state;
            ~Drop() { state->drop(); }
        } const drop{r->state};
        Outcome result = r->work ? r->work() : Outcome{kAbort, {}};
        // The call was canceled meanwhile: its block may be free or hold a
        // newer call.
        if (r->state->cleaned.load(std::memory_order_acquire)) return;
        const HRESULT hr = result.hr < 0 ? result.hr : kOk;
        const size_t len = result.hr < 0 ? 0 : result.bytes.size();
        if (result.hr >= 0) {
            std::lock_guard guard(r->state->lock);
            r->state->bytes = std::move(result.bytes);
        }
        complete_call(r->block, r->call, hr, len);
        return;
    }
    Outcome result = r->work ? r->work() : Outcome{kAbort, {}};
    const HRESULT hr = result.hr < 0 ? result.hr : kOk;
    const size_t len = result.hr < 0 ? 0 : result.bytes.size();
    if (result.hr >= 0) {
        std::lock_guard guard(r->state->lock);
        r->state->bytes = std::move(result.bytes);
    }
    complete(r->block, hr, len);
}

HRESULT __stdcall later_provider(uint32_t op, const ProviderData* data) {
    auto* state = static_cast<Later*>(data->context);
    switch (op) {
        case kCleanup:
            if (safe_on()) {
                state->cleaned.store(true, std::memory_order_release);
                state->drop();
            } else {
                delete state;
            }
            break;
        case kBegin: {
            std::function<Outcome()> work;
            {
                std::lock_guard guard(state->lock);
                work = std::move(state->work);
                state->work = nullptr;
            }
            AsyncBlock* const block = data->block;
            std::shared_ptr<Call> call = safe_on() ? call_of(block) : nullptr;
            if (call) state->keep();
            pool().submit({new LaterRun{block, state, std::move(work), std::move(call)}, run_later});
            break;
        }
        case kGetResult: {
            std::lock_guard guard(state->lock);
            if (!state->bytes.empty()) std::memcpy(data->buffer, state->bytes.data(), state->bytes.size());
            break;
        }
        default:
            break;
    }
    return kOk;
}

}  // namespace

HRESULT finished(void* block, const void* identity, HRESULT hr, const void* data, size_t len) {
    auto* state = new Done;
    state->outcome.hr = hr;
    if (hr >= 0 && data && len)
        state->outcome.bytes.assign(static_cast<const uint8_t*>(data), static_cast<const uint8_t*>(data) + len);
    const HRESULT began = begin(static_cast<AsyncBlock*>(block), state, identity, nullptr, done_provider);
    // Refused before the call existed, so no cleanup will come.
    if (began < 0) delete state;
    return began;
}

HRESULT pending(void* block, const void* identity, std::function<Outcome()> work) {
    auto* state = new Later;
    state->work = std::move(work);
    const HRESULT began = begin(static_cast<AsyncBlock*>(block), state, identity, nullptr, later_provider);
    if (began < 0) delete state;
    return began;
}

namespace {

// XAsyncRun: `work` on the block's work port as an async call of its own;
// its return value is the call's result.
HRESULT run(AsyncBlock* block, Work work) {
    if (!work) return kInvalidArg;
    static const char identity = 0;
    return begin(block, reinterpret_cast<void*>(work), &identity, nullptr, run_provider);
}

// The object QueryApiImpl returns. Each method takes the object first, then
// the API's arguments; slot offsets as titles call them.
HRESULT WINAPI m_get_status(const Object*, AsyncBlock* b, uint8_t wait) { return get_status(b, wait != 0); }
HRESULT WINAPI m_get_result_size(const Object*, AsyncBlock* b, size_t* out) { return get_result_size(b, out); }
void WINAPI m_cancel(const Object*, AsyncBlock* b) { cancel(b); }
HRESULT WINAPI m_run(const Object*, AsyncBlock* b, Work work) { return run(b, work); }
HRESULT WINAPI m_begin(const Object*, AsyncBlock* b, void* context, const void* identity, const char* name,
                       Provider provider) {
    return begin(b, context, identity, name, provider);
}
HRESULT WINAPI m_schedule(const Object*, AsyncBlock* b, uint32_t delay) { return schedule(b, delay); }
void WINAPI m_complete(const Object*, AsyncBlock* b, HRESULT hr, size_t size) { complete(b, hr, size); }
HRESULT WINAPI m_get_result(const Object*, AsyncBlock* b, const void* identity, size_t size, void* buffer,
                            size_t* used) {
    return get_result(b, identity, size, buffer, used);
}
HRESULT WINAPI m_create(const Object*, uint32_t work, uint32_t completion, Queue** out) {
    return queue_create(work, completion, out);
}
HRESULT WINAPI m_create_composite(const Object*, Port* work, Port* completion, Queue** out) {
    return queue_create_composite(work, completion, out);
}
HRESULT WINAPI m_get_port(const Object*, Queue* q, uint32_t port, Port** out) { return queue_get_port(q, port, out); }
HRESULT WINAPI m_duplicate(const Object*, Queue* q, Queue** out) { return queue_duplicate(q, out); }
bool WINAPI m_dispatch(const Object*, Queue* q, uint32_t port, uint32_t timeout) {
    return queue_dispatch(q, port, timeout);
}
void WINAPI m_close(const Object*, Queue* q) { queue_close(q); }
HRESULT WINAPI m_submit(const Object*, Queue* q, uint32_t port, void* context, Callback callback) {
    return queue_submit_delayed(q, port, 0, context, callback);
}
HRESULT WINAPI m_submit_delayed(const Object*, Queue* q, uint32_t port, uint32_t delay, void* context,
                                Callback callback) {
    return queue_submit_delayed(q, port, delay, context, callback);
}
HRESULT WINAPI m_terminate(const Object*, Queue* q, uint8_t wait, void* context, TerminatedCallback callback) {
    return queue_terminate(q, wait, context, callback);
}
HRESULT WINAPI m_register_monitor(const Object*, Queue* q, void* context, MonitorCallback callback,
                                  uint64_t* token) {
    return queue_register_monitor(q, context, callback, token);
}
void WINAPI m_unregister_monitor(const Object*, Queue* q, uint64_t token) { queue_unregister_monitor(q, token); }
bool WINAPI m_get_process_queue(const Object*, Queue** out) { return queue_get_process(out); }
void WINAPI m_set_process_queue(const Object*, Queue* q) { queue_set_process(q); }
// The runtime's debug check that the caller is not a time-critical thread,
// which every runtime call in a title makes first.
void WINAPI m_check_thread(const Object*) {}

template <class F>
const void* m(F* f) {
    return reinterpret_cast<const void*>(f);
}

const void* const kMethods[] = {
    m(&missing_at<0>),           // 0x00 QueryInterface
    m(&add_ref),                 // 0x08 AddRef
    m(&add_ref),                 // 0x10 Release: the object is static
    m(&m_get_status),            // 0x18
    m(&m_get_result_size),       // 0x20
    m(&m_cancel),                // 0x28
    m(&m_run),                   // 0x30
    m(&m_begin),                 // 0x38
    m(&missing_at<8>),           // 0x40
    m(&m_schedule),              // 0x48
    m(&m_complete),              // 0x50
    m(&m_get_result),            // 0x58
    m(&m_create),                // 0x60
    m(&m_create_composite),      // 0x68
    m(&m_get_port),              // 0x70
    m(&m_duplicate),             // 0x78
    m(&m_dispatch),              // 0x80
    m(&m_close),                 // 0x88
    m(&m_submit),                // 0x90
    m(&m_submit_delayed),        // 0x98
    m(&missing_at<20>),          // 0xa0 register a wait handle
    m(&missing_at<21>),          // 0xa8 unregister it
    m(&m_terminate),             // 0xb0
    m(&m_register_monitor),      // 0xb8
    m(&m_unregister_monitor),    // 0xc0
    m(&m_get_process_queue),     // 0xc8
    m(&m_set_process_queue),     // 0xd0
    m(&missing_at<27>),          // 0xd8 thread time-sensitivity
    m(&missing_at<28>),          // 0xe0
    m(&m_check_thread),          // 0xe8
    m(&missing_at<30>),          // 0xf0
};
static_assert(sizeof kMethods / sizeof *kMethods == 31);
const Object kObject{kMethods, "task queue"};

}  // namespace

}  // namespace vicious::hle::xasync

namespace vicious::hle {

// Its interface id is the provider's.
std::vector<vicious_hle_interface> xasync_interfaces() {
    return {{xasync::kProvider, xasync::kProvider, &xasync::kObject}};
}

}  // namespace vicious::hle

// Work shared out (share.h): the team's threads stay for the run, as a
// thread that makes views keeps state of its own.
#include "gpu/share.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <exception>
#include <format>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include <windows.h>

#include "bridge/gpumirror.h"
#include "core/pc.h"
#include "gpu/common.h"

namespace vicious::gpu {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::share";

struct Job {
    const std::function<void(size_t, size_t)>* f;  // the caller's, while pieces are left
    std::function<void(size_t, size_t)> own;       // or its own (share_post)
    size_t n, piece;
    // Each thread of the team that takes it wakes the next while pieces are
    // left: the one that posts pays for a single wake.
    bool chained = false;
    std::atomic<size_t> next{0};
    std::atomic<size_t> done{0};
    std::exception_ptr thrown;  // under the team's lock
    void work();
    bool left() const { return next.load(std::memory_order_acquire) < n; }
    bool more() const { return next.load(std::memory_order_acquire) + piece < n; }
};

struct Team {
    std::mutex lock;
    std::condition_variable posted;
    std::condition_variable finished;
    std::vector<std::shared_ptr<Job>> jobs;
    std::deque<std::function<void()>> left;  // (share_leave: after every job's pieces)
};

Team& team() {
    static Team* t = new Team;
    return *t;
}

void Job::work() {
    for (;;) {
        const size_t from = next.fetch_add(piece, std::memory_order_acq_rel);
        if (from >= n) return;
        const size_t to = std::min(from + piece, n);
        try {
            (*f)(from, to);
        } catch (...) {
            std::lock_guard g(team().lock);
            if (!thrown) thrown = std::current_exception();
        }
        if (done.fetch_add(to - from, std::memory_order_acq_rel) + (to - from) == n) {
            std::lock_guard g(team().lock);
            team().finished.notify_all();
        }
    }
}

// Whether this is a thread of the team.
thread_local bool t_member = false;

void member(size_t number) {
    t_member = true;
    SetThreadDescription(GetCurrentThread(), std::format(L"vicious share {}", number).c_str());
    // Kept out of Windows' power saving mode for threads: a frame waits.
    THREAD_POWER_THROTTLING_STATE keep{};
    keep.Version = THREAD_POWER_THROTTLING_CURRENT_VERSION;
    keep.ControlMask = THREAD_POWER_THROTTLING_EXECUTION_SPEED;
    keep.StateMask = 0;
    SetThreadInformation(GetCurrentThread(), ThreadPowerThrottling, &keep, sizeof keep);
    vicious_gpu_layer_thread_starts();
    Team& t = team();
    for (;;) {
        std::shared_ptr<Job> job;
        std::function<void()> left;
        {
            std::unique_lock g(t.lock);
            t.posted.wait(g, [&] {
                auto it = std::find_if(t.jobs.begin(), t.jobs.end(), [](const auto& j) { return j->left(); });
                if (it != t.jobs.end()) {
                    job = *it;
                    return true;
                }
                if (t.left.empty()) return false;
                left = std::move(t.left.front());
                t.left.pop_front();
                return true;
            });
        }
        if (job) {
            if (job->chained && job->more()) t.posted.notify_one();
            job->work();
            continue;
        }
        try {
            left();
        } catch (const std::exception& e) {
            logf(Level::Error, TARGET, "work left to the team failed: {}", e.what());
        }
    }
}

// How many of the team run (started at the first call).
size_t started() {
    static const size_t n = [] {
        size_t up = 0;
        for (; up < share_threads(); up++) {
            try {
                std::thread(member, up).detach();
            } catch (const std::system_error& e) {
                logf(Level::Warn, TARGET, "work shared out: {} threads, no more could be started: {}", up, e.what());
                break;
            }
        }
        return up;
    }();
    return n;
}

}  // namespace

size_t share_threads() {
    static const size_t n = [] {
        const size_t out = std::clamp<size_t>(core::processors() / 2, 2, 8);
        logf(Level::Info, TARGET, "work shared out: a team of {} threads", out);
        return out;
    }();
    return n;
}

// Hands the job to the team: `wake` of its threads, all from there on.
static void give(const std::shared_ptr<Job>& job, size_t wake) {
    Team& t = team();
    {
        std::lock_guard g(t.lock);
        t.jobs.push_back(job);
    }
    if (wake >= started())
        t.posted.notify_all();
    else
        for (size_t i = 0; i < wake; i++) t.posted.notify_one();
}

// Takes what pieces are left, then waits for those others took: first awake,
// some 20 us, as a piece is mostly shorter than the system takes to put a
// thread to sleep and wake it, then asleep.
static void finish(const std::shared_ptr<Job>& job) {
    job->work();
    constexpr int TURNS = 200;
    for (int turn = 0; turn < TURNS && job->done.load(std::memory_order_acquire) != job->n; turn++)
        for (int i = 0; i < 8; i++) YieldProcessor();
    Team& t = team();
    std::unique_lock g(t.lock);
    std::erase(t.jobs, job);
    t.finished.wait(g, [&] { return job->done.load(std::memory_order_acquire) == job->n; });
    if (job->thrown) std::rethrow_exception(job->thrown);
}

void share_out(size_t n, size_t piece, const std::function<void(size_t, size_t)>& f) {
    if (n == 0) return;
    piece = std::max<size_t>(piece, 1);
    if (n <= piece || started() == 0) {
        f(0, n);
        return;
    }
    auto job = std::make_shared<Job>();
    job->f = &f;
    job->n = n;
    job->piece = piece;
    // As many as there are pieces for, this thread taking its share.
    give(job, (n + piece - 1) / piece - 1);
    finish(job);
}

std::shared_ptr<void> share_post(size_t n, size_t piece, std::function<void(size_t, size_t)> f) {
    if (n == 0) return nullptr;
    if (started() == 0) {
        f(0, n);
        return nullptr;
    }
    auto job = std::make_shared<Job>();
    job->own = std::move(f);
    job->f = &job->own;
    job->n = n;
    job->piece = std::max<size_t>(piece, 1);
    job->chained = true;
    give(job, 1);
    return job;
}

void share_finish(const std::shared_ptr<void>& posted) {
    if (posted) finish(std::static_pointer_cast<Job>(posted));
}

std::unique_lock<std::mutex> lock_soon(std::mutex& m) {
    constexpr int TURNS = 64;
    std::unique_lock g(m, std::try_to_lock);
    for (int turn = 0; turn < TURNS && !g.owns_lock(); turn++) {
        for (int i = 0; i < 8; i++) YieldProcessor();
        (void)g.try_lock();
    }
    if (!g.owns_lock()) g.lock();
    return g;
}

void share_leave(std::function<void()> f) {
    // (What a thread of the team leaves it does itself.)
    if (t_member || started() == 0) return f();
    Team& t = team();
    {
        std::lock_guard g(t.lock);
        t.left.push_back(std::move(f));
    }
    t.posted.notify_one();
}

}  // namespace vicious::gpu

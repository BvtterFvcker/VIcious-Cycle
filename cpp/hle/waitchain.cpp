// The title's waits and who ended each (cpp\hle\waitchain.h).
#include "hle/waitchain.h"

#include <windows.h>

#include <algorithm>
#include <mutex>
#include <vector>

namespace vicious::hle::waitchain {

std::atomic<bool> g_on{false};

namespace {

uintptr_t g_lo = 0, g_hi = 0;

// A wait shorter than this is not kept.
constexpr double SHORT_MS = 0.3;
constexpr size_t KEPT = 256, SIGNALS = 4096;

struct Signal {
    uintptr_t object = 0;
    uint32_t by = 0;
    double when = 0;
    Places from{};
};
struct Bucket {
    std::mutex lock;
    std::array<Signal, 4> last;
    size_t next = 0;
};

struct Thread {
    uint32_t id = 0;
    std::mutex lock;
    std::array<Wait, KEPT> waits;
    size_t n = 0;
};

Bucket* buckets() {
    static Bucket* const b = new Bucket[SIGNALS];
    return b;
}
Bucket& bucket_of(uintptr_t object) { return buckets()[(object >> 2) * 0x9E3779B1u % SIGNALS]; }

std::mutex g_threads_lock;
std::vector<Thread*>& threads() {
    static auto* const t = new std::vector<Thread*>;
    return *t;
}

Thread& mine() {
    thread_local Thread* t = nullptr;
    if (!t) {
        t = new Thread;
        t->id = GetCurrentThreadId();
        std::lock_guard g(g_threads_lock);
        threads().push_back(t);
    }
    return *t;
}

// The title's addresses on the calling thread's stack.
__declspec(noinline) Places places() {
    Places p{};
    MEMORY_BASIC_INFORMATION m{};
    const auto here = reinterpret_cast<uintptr_t>(&m);
    if (VirtualQuery(reinterpret_cast<const void*>(here), &m, sizeof m) != sizeof m) return p;
    const uintptr_t end = std::min(reinterpret_cast<uintptr_t>(m.BaseAddress) + m.RegionSize, here + 4096);
    size_t n = 0;
    for (uintptr_t at = (here + 7) & ~uintptr_t(7); at + 8 <= end && n < p.size(); at += 8) {
        const uintptr_t v = *reinterpret_cast<const volatile uintptr_t*>(at);
        if (v >= g_lo && v < g_hi) p[n++] = v;
    }
    return p;
}

}  // namespace

double now_ms() {
    static const double each = [] {
        LARGE_INTEGER f{};
        QueryPerformanceFrequency(&f);
        return 1000.0 / double(f.QuadPart);
    }();
    LARGE_INTEGER t{};
    QueryPerformanceCounter(&t);
    return double(t.QuadPart) * each;
}

void start(uintptr_t lo, uintptr_t hi) {
    g_lo = lo;
    g_hi = hi;
    (void)buckets();
    g_on.store(true, std::memory_order_release);
}

void signalled(uintptr_t object) {
    Signal s{object, GetCurrentThreadId(), now_ms(), places()};
    Bucket& b = bucket_of(object);
    std::lock_guard g(b.lock);
    for (Signal& x : b.last)
        if (x.object == object) {
            x = s;
            return;
        }
    b.last[b.next++ % b.last.size()] = s;
}

void waited(uintptr_t object, double began, bool got) {
    const double now = now_ms();
    if (now - began < SHORT_MS) return;
    Wait w;
    w.began = began;
    w.ended = now;
    w.at = places();
    if (got) {
        Bucket& b = bucket_of(object);
        std::lock_guard g(b.lock);
        for (const Signal& x : b.last)
            if (x.object == object && x.when >= began - 1.0) {
                w.by = x.by;
                w.signalled = x.when;
                w.from = x.from;
            }
    }
    Thread& t = mine();
    std::lock_guard g(t.lock);
    t.waits[t.n++ % KEPT] = w;
}

std::optional<Wait> last_of(uint32_t thread, double after, double before) {
    Thread* t = nullptr;
    {
        std::lock_guard g(g_threads_lock);
        // (The newest of an id Windows gave out again.)
        for (Thread* x : threads())
            if (x->id == thread) t = x;
    }
    if (!t) return std::nullopt;
    std::lock_guard g(t->lock);
    for (size_t i = 0; i < std::min(t->n, KEPT); i++) {
        const Wait& w = t->waits[(t->n - 1 - i) % KEPT];
        if (w.ended <= before) return w.ended > after ? std::optional(w) : std::nullopt;
    }
    return std::nullopt;
}

}  // namespace vicious::hle::waitchain

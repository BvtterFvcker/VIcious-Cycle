// The host's two queues. The title has one graphics queue and four compute
// queues, ordered against each other only by its own fences (its value
// waits and bottom-of-pipe writes, and its queue fences). Its graphics
// queue's submissions run on host queue GRAPHICS, those of its compute
// queues on COMPUTE, one host queue for the four, in the order they are
// submitted. The ordering itself is the host's (its order of submissions,
// the reasons WHY_TITLE to WHY_FETCH); here are the switches that choose
// the queues and the counts of the line about them.
#include "gpu/common.h"

#include <algorithm>

namespace {

using namespace vicious::gpu;
constexpr std::string_view TARGET = "vicious_gpu::queues";

constexpr size_t GRAPHICS = 0, COMPUTE = 1;
// The allocator kinds (the allocators module's).
constexpr size_t ALLOCATOR_DIRECT = 0, ALLOCATOR_COMPUTE = 2;

std::string trimmed(std::string s) {
    auto space = [](unsigned char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    while (!s.empty() && space(s.back())) s.pop_back();
    size_t i = 0;
    while (i < s.size() && space(s[i])) i++;
    return s.substr(i);
}

// VICIOUS_ONE_QUEUE=1: the title's compute queues' submissions run on the
// graphics host queue.
bool one() {
    static const bool on = [] {
        bool v = env("VICIOUS_ONE_QUEUE") == "1";
        if (v)
            log(Level::Info, TARGET,
                "host queues: one (VICIOUS_ONE_QUEUE=1); the title's compute queues' submissions run on the graphics "
                "host queue");
        return v;
    }();
    return on;
}

bool async_report() {
    static const bool on = [] {
        std::string v = trimmed(env("VICIOUS_ASYNC_COMPUTE"));
        return v == "report" || v == "1";
    }();
    return on;
}

// VICIOUS_COMPUTE_QUEUE=compute: the title's compute queues run on a host
// compute queue and their lists are compute lists; direct (the default) a
// direct queue.
bool compute_queue() {
    static const bool on = [] {
        std::string text = trimmed(env("VICIOUS_COMPUTE_QUEUE"));
        bool v;
        if (text.empty() || text == "direct") {
            v = false;
        } else if (text == "compute") {
            v = !one();
        } else {
            logf(Level::Warn, TARGET,
                 "host queues: VICIOUS_COMPUTE_QUEUE={} is not compute or direct; a direct queue", text);
            v = false;
        }
        if (v)
            log(Level::Info, TARGET,
                "host queues: the title's compute queues run on a compute queue (VICIOUS_COMPUTE_QUEUE=compute); "
                "their lists are compute lists");
        return v;
    }();
    return on;
}

// The counts of the compute-queue line, in every build.
std::atomic<uint64_t> g_switch[14];
constexpr size_t SENT_LISTS = 0;  // + queue
constexpr size_t TITLE_SUBMISSIONS = 2, TITLE_LISTS = 3, TITLE_DISPATCHES = 4, SPLIT_RUNS = 5;
constexpr size_t SPLIT_WAITS = 6;  // + the queue that waited
constexpr size_t WRONG_TYPE = 8, ILLEGAL_LAYOUT = 9, DRAW_ON_COMPUTE = 10, EARLY_USE = 11, WIDENED = 12,
                 ORDER_WAITS = 13;

void bump(size_t at, uint64_t n) {
    g_switch[at].fetch_add(n, std::memory_order_relaxed);
}

#ifdef VICIOUS_DIAGNOSTICS
constexpr size_t WHYS = 6;
constexpr size_t WHY_TITLE = 0, WHY_SHARED = 1, WHY_SEND = 2, WHY_UNTOLD = 3, WHY_SETUP = 4, WHY_FETCH = 5;
std::atomic<uint64_t> g_counts[2][3 + WHYS];
std::atomic<uint64_t> g_untold[2][2];
std::atomic<uint64_t> g_untold_sends[6];
constexpr size_t SEND_READBACK = 0, SEND_EVENT_TEXTURES = 1, SEND_MIP_HANDLES = 2, SEND_OBJECT_TEXTURES = 3,
                 SEND_COPIES = 4, SEND_TILES = 5;
std::atomic<uint64_t> g_unordered[2][3];
std::atomic<uint64_t> g_settled{0};
std::atomic<uint64_t> g_repeats[2][3];
std::atomic<uint64_t> g_writes[12];
constexpr size_t WRITE_VALUE32 = 0, WRITE_VALUE64 = 1, WRITE_GPU_CLOCK = 2, WRITE_SYSTEM_CLOCK = 3,
                 WRITE_WAITED = 4, WRITE_ENDED = 5, WRITE_JOINED = 6, WRITE_NO_LIST = 7;

void count(size_t queue, size_t at) {
    g_counts[queue][at].fetch_add(1, std::memory_order_relaxed);
}

void writes_line(double frames) {
    double w[12];
    for (int i = 0; i < 12; i++) w[i] = double(g_writes[i].exchange(0, std::memory_order_relaxed)) / frames;
    logf(Level::Debug, TARGET,
         "  bottom-of-pipe writes of the title per frame: values of 32 bits {:.1f}, of 64 bits {:.1f}, the GPU clock "
         "{:.1f}, the system clock {:.1f}; of the values, {:.1f} at memory a value wait has named: their host list "
         "ended there {:.1f}, joined to the host list before with nothing between {:.1f}, left to their flight's end "
         "for want of a host list {:.1f}; groups the submissions were sent in beyond one each (an "
         "ExecuteCommandLists and a fence signal each): graphics {:.1f}, compute {:.1f}; waits for memory values met "
         "by a flight's write: from a mark before the flight's end {:.1f}, from its end {:.1f}",
         w[WRITE_VALUE32], w[WRITE_VALUE64], w[WRITE_GPU_CLOCK], w[WRITE_SYSTEM_CLOCK], w[WRITE_WAITED],
         w[WRITE_ENDED], w[WRITE_JOINED], w[WRITE_NO_LIST], w[8 + GRAPHICS], w[8 + COMPUTE], w[10], w[11]);
}
#endif

}  // namespace

extern "C" {

int32_t vicious_gpu_queues_compute_queue(void) {
    return compute_queue() ? 1 : 0;
}

// The allocator kind of a title allocator of list kind `kind`.
size_t vicious_gpu_queues_title_allocator_kind(uint32_t kind) {
    return kind == 2 && compute_queue() ? ALLOCATOR_COMPUTE : ALLOCATOR_DIRECT;
}

// The host queue of a title queue of list kind `kind`.
size_t vicious_gpu_queues_for_kind(uint32_t kind) {
    return kind == 2 && !one() ? COMPUTE : GRAPHICS;
}

void vicious_gpu_queues_guard(size_t what) {
    bump(what, 1);
}
void vicious_gpu_queues_lists_sent(size_t queue, size_t n) {
    bump(SENT_LISTS + queue, n);
}
void vicious_gpu_queues_title_submitted(uint32_t kind, size_t lists) {
    if (kind == 2) {
        bump(TITLE_SUBMISSIONS, 1);
        bump(TITLE_LISTS, lists);
    }
}
void vicious_gpu_queues_title_dispatch(uint32_t kind) {
    if (kind == 2) bump(TITLE_DISPATCHES, 1);
}
void vicious_gpu_queues_split_run(void) {
    bump(SPLIT_RUNS, 1);
}
void vicious_gpu_queues_split_wait(size_t queue) {
    bump(SPLIT_WAITS + queue, 1);
}

void vicious_gpu_queues_log(double frames) {
    uint64_t c[14];
    for (int i = 0; i < 14; i++) c[i] = g_switch[i].exchange(0, std::memory_order_relaxed);
    if (!compute_queue() && !async_report()) return;
    auto f = [&](size_t i) { return double(c[i]) / std::max(frames, 1.0); };
    logf(Level::Info, TARGET,
         "compute queue ({}; VICIOUS_ASYNC_COMPUTE line): per frame: lists of title submissions sent: graphics {:.1f}, "
         "compute {:.1f}; the title's compute queues: {:.1f} submissions, {:.1f} lists, {:.1f} dispatches on its "
         "compute lists; split: {:.1f} runs of direct lists of a compute submission on the graphics queue, fence "
         "waits placed by it: graphics for compute {:.1f}, compute for graphics {:.1f}; waits for the other queue by "
         "the layer's order {:.1f}; barriers on compute lists narrowed to the compute stage {:.1f}; must be 0: lists "
         "of another type than their queue {}, texture barriers with a direct-queue layout left out {}, draws on "
         "compute lists {}, cross-queue waits not placed {}",
         compute_queue() ? "a compute queue" : "a direct queue", f(SENT_LISTS + GRAPHICS), f(SENT_LISTS + COMPUTE),
         f(TITLE_SUBMISSIONS), f(TITLE_LISTS), f(TITLE_DISPATCHES), f(SPLIT_RUNS), f(SPLIT_WAITS + GRAPHICS),
         f(SPLIT_WAITS + COMPUTE), f(ORDER_WAITS), f(WIDENED), c[WRONG_TYPE], c[ILLEGAL_LAYOUT], c[DRAW_ON_COMPUTE],
         c[EARLY_USE]);
}

void vicious_gpu_queues_repeated(size_t queue, int32_t syncs, int32_t worked) {
#ifdef VICIOUS_DIAGNOSTICS
    bool on[3] = {true, syncs != 0, worked != 0};
    for (int i = 0; i < 3; i++)
        if (on[i]) g_repeats[queue][i].fetch_add(1, std::memory_order_relaxed);
#else
    (void)queue, (void)syncs, (void)worked;
#endif
}

void vicious_gpu_queues_submitted(size_t queue) {
#ifdef VICIOUS_DIAGNOSTICS
    count(queue, 0);
#else
    (void)queue;
#endif
}

void vicious_gpu_queues_sent(size_t queue, int32_t beside) {
#ifdef VICIOUS_DIAGNOSTICS
    count(queue, 1);
    if (beside) count(queue, 2);
#else
    (void)queue, (void)beside;
#endif
}

void vicious_gpu_queues_waited(size_t queue, size_t why) {
    bump(ORDER_WAITS, 1);
#ifdef VICIOUS_DIAGNOSTICS
    count(queue, 3 + why);
#else
    (void)queue, (void)why;
#endif
}

void vicious_gpu_queues_untold_textures(size_t queue, uint32_t found0, uint32_t found1, int32_t waited) {
#ifdef VICIOUS_DIAGNOSTICS
    if (waited) {
        g_untold[queue][0].fetch_add(found0, std::memory_order_relaxed);
        g_untold[queue][1].fetch_add(found1, std::memory_order_relaxed);
    }
#else
    (void)queue, (void)found0, (void)found1, (void)waited;
#endif
}

void vicious_gpu_queues_untold_send(size_t kind) {
#ifdef VICIOUS_DIAGNOSTICS
    g_untold_sends[kind].fetch_add(1, std::memory_order_relaxed);
#else
    (void)kind;
#endif
}

void vicious_gpu_queues_settled(void) {
#ifdef VICIOUS_DIAGNOSTICS
    g_settled.fetch_add(1, std::memory_order_relaxed);
#endif
}

void vicious_gpu_queues_unordered(size_t queue, uint64_t a, uint64_t b, uint64_t c) {
#ifdef VICIOUS_DIAGNOSTICS
    g_unordered[queue][0].fetch_add(a, std::memory_order_relaxed);
    g_unordered[queue][1].fetch_add(b, std::memory_order_relaxed);
    g_unordered[queue][2].fetch_add(c, std::memory_order_relaxed);
#else
    (void)queue, (void)a, (void)b, (void)c;
#endif
}

void vicious_gpu_queues_write(size_t what) {
#ifdef VICIOUS_DIAGNOSTICS
    g_writes[what].fetch_add(1, std::memory_order_relaxed);
#else
    (void)what;
#endif
}

void vicious_gpu_queues_marked(size_t queue) {
#ifdef VICIOUS_DIAGNOSTICS
    g_writes[8 + queue].fetch_add(1, std::memory_order_relaxed);
#else
    (void)queue;
#endif
}

void vicious_gpu_queues_met_at(int32_t early) {
#ifdef VICIOUS_DIAGNOSTICS
    g_writes[early ? 10 : 11].fetch_add(1, std::memory_order_relaxed);
#else
    (void)early;
#endif
}

void vicious_gpu_queues_line(double frames) {
#ifdef VICIOUS_DIAGNOSTICS
    writes_line(frames);
    double c[2][3 + WHYS], u[2][3], r[2][3], t[2][2], sends[6];
    for (int q = 0; q < 2; q++) {
        for (size_t i = 0; i < 3 + WHYS; i++) c[q][i] = double(g_counts[q][i].exchange(0, std::memory_order_relaxed)) / frames;
        for (int i = 0; i < 3; i++) u[q][i] = double(g_unordered[q][i].exchange(0, std::memory_order_relaxed)) / frames;
        for (int i = 0; i < 3; i++) r[q][i] = double(g_repeats[q][i].exchange(0, std::memory_order_relaxed)) / frames;
        for (int i = 0; i < 2; i++) t[q][i] = double(g_untold[q][i].exchange(0, std::memory_order_relaxed)) / frames;
    }
    double settled = double(g_settled.exchange(0, std::memory_order_relaxed)) / frames;
    for (int i = 0; i < 6; i++) sends[i] = double(g_untold_sends[i].exchange(0, std::memory_order_relaxed)) / frames;
    const double* g = c[GRAPHICS];
    const double* k = c[COMPUTE];
    auto why = [](const double* q, size_t w) { return q[3 + w]; };
    auto waits = [](const double* q) {
        double s = 0;
        for (size_t i = 3; i < 3 + WHYS; i++) s += q[i];
        return s;
    };
    auto untold = [&](size_t q) {
        return std::format(
            "{:.1f} textures of the submissions told to wait by theirs, taken to a copy layout for a copy back and "
            "not written, {:.1f} of the flights they were told to wait for, taken to a copy layout for a copy back "
            "behind the flight and not named by the submission",
            t[q][0], t[q][1]);
    };
    std::string untold_g = untold(GRAPHICS), untold_k = untold(COMPUTE);
    logf(Level::Debug, TARGET,
         "  host queues per frame: graphics {:.1f} submissions prepared, {:.1f} sent with their lists, {:.1f} of them "
         "with compute work on the card they were not told to wait for; {:.1f} waits for compute flights (the "
         "title's value waits {:.1f}, a texture or range both touch {:.1f}, a send touching what a flight names "
         "{:.1f}, could not tell {:.1f} ({}; of the waits, asked by the layer's sends: {:.1f} readback objects' "
         "bytes, {:.1f} the texture events' uploads, {:.1f} the mip handles' copies, {:.1f} uploads into texture "
         "objects, {:.1f} sends to copies in the card's memory and card copies, {:.1f} tile mappings taken out), a "
         "title list's wait for earlier work {:.1f}); {:.1f} settles with compute flights in the air; compute {:.1f} "
         "prepared, {:.1f} sent, {:.1f} of them with graphics work on the card they were not told to wait for; "
         "{:.1f} waits for the graphics queue, each by what asked the furthest (the title's value waits {:.1f}, the "
         "sends ahead of them {:.1f}, a texture or range both touch {:.1f}, could not tell {:.1f} ({}), a title "
         "list's wait for earlier work {:.1f}, the relay's fetch of card copies' pieces {:.1f}); title lists "
         "submitted again with no reset since: graphics {:.1f} ({:.1f} with a wait for earlier work, {:.1f} whose "
         "first submission did other work, not run again), compute {:.1f} ({:.1f}, {:.1f}); pairs the title's waits "
         "leave unordered, one writing what the other touches (0 if the title's fences order all it shares between "
         "its queues; the layer orders those it sees): a graphics submission against compute flights {:.1f} by "
         "textures, {:.1f} by ranges of host copies, a compute submission against graphics flights {:.1f}, {:.1f}; "
         "such pairs that both name a copy of memory the GPU owns or a buffer object (reads and writes not told "
         "apart; the layer does nothing to those in a list and leaves them to the title's fences): {:.1f}, {:.1f}",
         g[0], g[1], g[2], waits(g), why(g, WHY_TITLE), why(g, WHY_SHARED), why(g, WHY_SEND), why(g, WHY_UNTOLD),
         untold_g, sends[SEND_READBACK], sends[SEND_EVENT_TEXTURES], sends[SEND_MIP_HANDLES],
         sends[SEND_OBJECT_TEXTURES], sends[SEND_COPIES], sends[SEND_TILES], why(g, WHY_SETUP), settled, k[0], k[1],
         k[2], waits(k), why(k, WHY_TITLE), why(k, WHY_SEND), why(k, WHY_SHARED), why(k, WHY_UNTOLD), untold_k,
         why(k, WHY_SETUP), why(k, WHY_FETCH), r[GRAPHICS][0], r[GRAPHICS][1], r[GRAPHICS][2], r[COMPUTE][0],
         r[COMPUTE][1], r[COMPUTE][2], u[GRAPHICS][0], u[GRAPHICS][1], u[COMPUTE][0], u[COMPUTE][1], u[GRAPHICS][2],
         u[COMPUTE][2]);
#else
    (void)frames;
#endif
}

}  // extern "C"

// The structure builds' queue (VICIOUS_RT_BUILD_QUEUE, buildq.h): the
// counts by kind, the windows between a build call and the first trace after
// it, the layer's compute queue and its launches, the line.
#include "gpu/rt/buildq.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "bridge/gputitlelist.h"
#include "core/text.h"
#include "gpu/cardfence.h"
#include "gpu/common.h"
#include "gpu/host/sidecar.h"
#include "gpu/memory/shared.h"
#include "gpu/resource/resource.h"
#include "gpu/rt/rt.h"

namespace vicious::gpu::rt::buildq {

using resource::Com;
using Clock = std::chrono::steady_clock;

namespace {

uint64_t micros_since(Clock::time_point at) {
    return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - at).count());
}

using core::trimmed;

// ---- counts ----

constexpr size_t N_BUILDS = 0;
constexpr size_t N_REFITS = 1;
constexpr size_t N_REHYDRATES = 2;
constexpr size_t N_TOPS = 3;
constexpr size_t N_CALLS = 4;
constexpr size_t N_CALLS_MOVABLE = 5;
constexpr size_t N_JOBS_MOVABLE = 6;
constexpr size_t N_CALLS_TOPS = 7;
constexpr size_t N_CALLS_POSTS = 8;
// Windows from a build call to the first trace after it: in the same title
// list, in another; their microseconds of recording time.
constexpr size_t N_WIN_SAME = 9;
constexpr size_t N_WIN_SAME_US = 10;
constexpr size_t N_WIN_OTHER = 11;
constexpr size_t N_WIN_OTHER_US = 12;
// compute: calls moved, structures in them, launches, the cuts made at a
// build, at a trace, the waits placed, the calls that stayed for want of a
// list.
constexpr size_t N_MOVED = 13;
constexpr size_t N_MOVED_JOBS = 14;
constexpr size_t N_LAUNCHES = 15;
constexpr size_t N_CUT_BUILD = 16;
constexpr size_t N_CUT_TRACE = 17;
constexpr size_t N_WAITS = 18;
constexpr size_t N_STAYED = 19;
// Microseconds from a moved call's recording to its launch (how far ahead
// of the submission's send the builds were recorded).
constexpr size_t N_LAUNCH_US = 20;
// Card time of the launches read back (VICIOUS_CARD_TIMES on):
// microseconds, launches.
constexpr size_t N_CARD_US = 21;
constexpr size_t N_CARD_READ = 22;
// A submission waited for at once that carried a launch or a wait (not
// reached: the mode needs submissions sent ahead).
constexpr size_t N_SYNC = 26;
constexpr size_t COUNTS = 27;
std::array<Count, COUNTS> N{};

void add(size_t at, uint64_t n) { N[at].fetch_add(n, std::memory_order_relaxed); }

#ifdef VICIOUS_DIAGNOSTICS
// Title lists with a build call recorded and no trace seen since, and when
// the first such call was recorded (`counted`, `trace_seen`).
std::mutex OPEN_LOCK;
// (never destroyed: the process's end lets nothing go)
std::map<size_t, Clock::time_point>& OPEN = *new std::map<size_t, Clock::time_point>();
std::atomic<bool> OPEN_ANY{false};
#endif

// ---- the queue ----

// Two timestamps per launch, in a ring of RING launches, resolved into a
// read-back buffer by the launch's own list.
constexpr uint32_t RING = 256;

struct Stamps {
    Com<ID3D12QueryHeap> heap;
    Com<ID3D12Resource> back;
    const uint64_t* at = nullptr;
    std::atomic<uint64_t> next{0};
    uint64_t frequency = 0;
};

// ---- the buffers with a lifetime ----

// A title buffer the frame graph gives a lifetime (its barriers from and to
// no access), by its object: its title bytes, and since when it is known as
// an input of the builds (GetTickCount64; 0: it is none).
struct Lifetime {
    uint64_t from = 0;
    uint64_t to = 0;
    uint64_t input_since = 0;
    // (Moons: when hunt began, when last fed on. Dead: grass already closed over.)
    uint64_t input_moon = 0;
    uint64_t fed_moon = 0;
    bool dead = false;
};
std::mutex LIFETIMES_LOCK;
// (never destroyed: the process's end lets nothing go)
std::map<const void*, Lifetime>& LIFETIMES = *new std::map<const void*, Lifetime>();
constexpr size_t LIFETIMES_MOST = 4096;
// The same by where their bytes start, each with the furthest end of those up
// to it, so that the ones that meet a range are found with no look at the
// rest; made again at the next ask after a buffer came or moved.
struct Place {
    uint64_t from = 0;
    uint64_t furthest = 0;
    Lifetime* life = nullptr;
};
std::vector<Place>& PLACES = *new std::vector<Place>();
bool PLACES_OLD = false;

void places_again() {
    PLACES.clear();
    for (auto& [_, l] : LIFETIMES) PLACES.push_back(Place{l.from, l.to, &l});
    std::sort(PLACES.begin(), PLACES.end(), [](const Place& a, const Place& z) { return a.from < z.from; });
    for (size_t i = 1; i < PLACES.size(); i++)
        PLACES[i].furthest = std::max(PLACES[i].furthest, PLACES[i - 1].furthest);
    PLACES_OLD = false;
}

// Calls `f` with each lifetime that meets [from, to), until it says false.
template <class F>
void meeting(uint64_t from, uint64_t to, F&& f) {
    size_t i = size_t(std::partition_point(PLACES.begin(), PLACES.end(), [&](const Place& p) { return p.from < to; }) -
                      PLACES.begin());
    while (i-- > 0 && PLACES[i].furthest > from)
        if (PLACES[i].life->to > from && !f(*PLACES[i].life)) return;
}
// How long a buffer is known as an input before builds that read it move.
constexpr uint64_t KNOWN_MS = 500;
// (Long sleep in one night is still one night: count moons too.)
constexpr uint64_t KNOWN_MOONS = 15;
// (Nobody fed on it so many moons: bones, throw out.)
constexpr uint64_t BONES_MOONS = 600;

// (Hut given to far tribe, by place. Stone in basket: tribe scratch number on stone when tribe walk off.)
std::mutex BUILDING_LOCK;
using Mark = std::shared_ptr<std::atomic<uint64_t>>;
std::map<uint64_t, Mark>& BUILDING = *new std::map<uint64_t, Mark>();
constexpr size_t BUILDING_MOST = 16384;

// The layer's compute queue for structure builds, its fence (the value of
// each launch, in launch order), and the card-time stamps.
struct Queue {
    Com<ID3D12CommandQueue> queue;
    Com<ID3D12Fence> fence;
    // The newest value signalled (under the lock: launches are made one at
    // a time).
    mutable std::mutex value_lock;
    mutable uint64_t value = 0;
    // The value each title queue was last told to wait for (under the lock).
    mutable std::map<const void*, uint64_t> waited;
    std::unique_ptr<Stamps> stamps;
};

// (never destroyed: the process's end lets nothing go)
host::Once<std::unique_ptr<Queue>>& QUEUE = *new host::Once<std::unique_ptr<Queue>>();

std::unique_ptr<Stamps> make_stamps(ID3D12CommandQueue* queue) {
    const host::Host* h = host::host();
    if (!h) return nullptr;
    ID3D12Device* device = h->device.get();
    const uint32_t count = 2 * RING;
    auto s = std::make_unique<Stamps>();
    D3D12_HEAP_PROPERTIES readback{};
    readback.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = uint64_t(count) * 8;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.SampleDesc = DXGI_SAMPLE_DESC{1, 0};
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    // (a read-back buffer may stay mapped)
    const D3D12_QUERY_HEAP_DESC heap{D3D12_QUERY_HEAP_TYPE_TIMESTAMP, count, 0};
    if (FAILED(device->CreateQueryHeap(&heap, IID_PPV_ARGS(s->heap.put())))) return nullptr;
    if (FAILED(device->CreateCommittedResource(&readback, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST,
                                               nullptr, IID_PPV_ARGS(s->back.put()))))
        return nullptr;
    void* at = nullptr;
    if (FAILED(s->back->Map(0, nullptr, &at))) return nullptr;
    if (FAILED(queue->GetTimestampFrequency(&s->frequency))) return nullptr;
    memory::committed(memory::Pool::Diagnostics, readback, s->back.get());
    s->at = static_cast<const uint64_t*>(at);
    return s;
}

const Queue* queue() {
    return QUEUE
        .get_or_init([]() -> std::unique_ptr<Queue> {
            const host::Host* h = host::host();
            if (!h) return nullptr;
            D3D12_COMMAND_QUEUE_DESC desc{};
            desc.Type = D3D12_COMMAND_LIST_TYPE_COMPUTE;
            auto q = std::make_unique<Queue>();
            HRESULT hr = h->device->CreateCommandQueue(&desc, IID_PPV_ARGS(q->queue.put()));
            if (SUCCEEDED(hr)) hr = h->device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(q->fence.put()));
            if (FAILED(hr)) {
                logf(Level::Warn, TARGET, "VICIOUS_RT_BUILD_QUEUE=compute: no compute queue; the builds stay error={}",
                     host::error_text(hr));
                return nullptr;
            }
            host::name(q->queue.get(), [] { return std::string("host ray tracing: structure builds (compute)"); });
            if (host::cardzones::times()) q->stamps = make_stamps(q->queue.get());
            logf(Level::Info, TARGET,
                 "VICIOUS_RT_BUILD_QUEUE=compute: the layer's compute queue for structure builds is made stamps={}",
                 q->stamps != nullptr);
            return q;
        })
        .get();
}

}  // namespace

// ---- moved calls ----

// A host list of ours, let go as the host's lists are (its heap pass
// joined first).
struct ListDrop {
    void operator()(host::HostList* list) const {
        draw::heap_pass_join(list);
        delete list;
    }
};
using OwnList = std::unique_ptr<host::HostList, ListDrop>;

struct Pending {
    mutable std::atomic<uint64_t> count{1};
    // Open while calls record into it; taken at the launch.
    mutable std::mutex lock;
    mutable OwnList list;
    mutable std::atomic<bool> launched{false};
    // Its stamps' place in the ring, if stamped.
    std::optional<uint32_t> stamp;
    Clock::time_point recorded;
    // (The stone. Zero: tribe still sit here.)
    Mark mark = std::make_shared<std::atomic<uint64_t>>(0);
};

namespace {

const Pending* pending_of(const void* raw) { return static_cast<const Pending*>(raw); }

// Host lists of launches that have run, given back and kept for the next
// (`take_list`).
std::mutex IDLE_LOCK;
// (never destroyed: the process's end lets nothing go)
std::vector<OwnList>& IDLE = *new std::vector<OwnList>();
constexpr size_t IDLE_MOST = 32;

// Launches whose card work may still run: the fence value, the host list,
// its stamps' place.
struct Running {
    uint64_t value = 0;
    OwnList list;
    std::optional<uint32_t> stamp;
};
std::mutex RUNNING_LOCK;
// (never destroyed: the process's end lets nothing go)
std::deque<Running>& RUNNING = *new std::deque<Running>();

// A compute host list open for recording on this thread's allocators.
OwnList take_list() {
    OwnList idle;
    {
        std::lock_guard g(IDLE_LOCK);
        if (!IDLE.empty()) {
            idle = std::move(IDLE.back());
            IDLE.pop_back();
        }
    }
    if (idle) {
        idle->open();
        return idle;
    }
    const host::Host* h = host::host();
    if (!h) return nullptr;
    auto made = h->new_list_of(host::ALLOCATORS_COMPUTE);
    if (auto* list = std::get_if<0>(&made)) return OwnList(list->release());
    return nullptr;
}

// Gives back the host lists of launches the card has run (their stamps
// read).
void retire(const Queue& q) {
    const uint64_t done = card_reached(q.fence.get());
    std::vector<Running> ran;
    {
        std::lock_guard g(RUNNING_LOCK);
        while (!RUNNING.empty() && RUNNING.front().value <= done) {
            ran.push_back(std::move(RUNNING.front()));
            RUNNING.pop_front();
        }
    }
    for (Running& r : ran) {
        if (q.stamps && r.stamp) {
            // (the mapping of the read-back buffer, written by a list that has run)
            const volatile uint64_t* at = q.stamps->at + 2 * size_t(*r.stamp);
            const uint64_t a = at[0];
            const uint64_t b = at[1];
            if (b > a && q.stamps->frequency > 0) {
                add(N_CARD_US, (b - a) * 1'000'000 / q.stamps->frequency);
                add(N_CARD_READ, 1);
            }
        }
        r.list->release();
        // (a list past the most kept goes after the lock)
        OwnList spare;
        {
            std::lock_guard g(IDLE_LOCK);
            if (IDLE.size() < IDLE_MOST)
                IDLE.push_back(std::move(r.list));
            else
                spare = std::move(r.list);
        }
    }
}

void launch(const Queue& q, const Pending& p, ID3D12Fence* fence, std::optional<uint64_t> mark) {
    if (p.launched.exchange(true, std::memory_order_acq_rel)) return;
    OwnList list;
    {
        std::lock_guard g(p.lock);
        list = std::move(p.list);
    }
    if (!list) return;
    if (q.stamps && p.stamp) {
        const uint32_t at = *p.stamp;
        list->list->EndQuery(q.stamps->heap.get(), D3D12_QUERY_TYPE_TIMESTAMP, 2 * at + 1);
        list->list->ResolveQueryData(q.stamps->heap.get(), D3D12_QUERY_TYPE_TIMESTAMP, 2 * at, 2,
                                     q.stamps->back.get(), uint64_t(at) * 16);
    }
    list->close();
    if (list->list->GetType() != D3D12_COMMAND_LIST_TYPE_COMPUTE) guard(WRONG_QUEUE);
    std::lock_guard value(q.value_lock);
    // Our queue; the other queue's fence at a value signalled behind the
    // work the builds follow; a closed compute list.
    HRESULT hr = S_OK;
    if (mark) hr = q.queue->Wait(fence, *mark);
    if (SUCCEEDED(hr)) {
        ID3D12CommandList* lists[] = {list->list.get()};
        q.queue->ExecuteCommandLists(1, lists);
        hr = q.queue->Signal(q.fence.get(), q.value + 1);
    }
    if (FAILED(hr))
        host::fail(std::format("VICIOUS_RT_BUILD_QUEUE: the structure builds could not be sent ({})",
                               host::error_text(hr)));
    q.value += 1;
    p.mark->store(q.value, std::memory_order_release);
    add(N_LAUNCHES, 1);
    add(N_LAUNCH_US, micros_since(p.recorded));
    std::lock_guard g(RUNNING_LOCK);
    RUNNING.push_back(Running{q.value, std::move(list), p.stamp});
}

}  // namespace

uint8_t mode() {
    static const uint8_t m = [] {
        const std::string text = trimmed(env("VICIOUS_RT_BUILD_QUEUE"));
        uint8_t mode = OFF;
        // (Two fires, one meat: second fire ate hut plans still wet. One fire now, one after other, tribe's order.)
        const bool compute = text == "compute" || text == "1";
        if (text.empty() || text == "0" || text == "off") {
            logf(Level::Info, TARGET,
                 "host ray tracing: structures are built in the title's own lists, in its order, on the graphics queue");
            mode = OFF;
        } else if (text == "report") {
            mode = REPORT;
        } else if (compute && host::late()) {
            mode = COMPUTE;
        } else if (compute) {
            logf(Level::Warn, TARGET,
                 "VICIOUS_RT_BUILD_QUEUE=compute needs the submissions sent ahead (VICIOUS_GPU_TIMING unset); report "
                 "only");
            mode = REPORT;
        } else {
            logf(Level::Warn, TARGET, "VICIOUS_RT_BUILD_QUEUE={} is not report or compute; off", text);
            mode = OFF;
        }
        if (mode != OFF) {
            logf(Level::Info, TARGET, "VICIOUS_RT_BUILD_QUEUE: host ray-tracing structure builds {} mode={}",
                 mode == COMPUTE ? "(refits and top levels) on a compute queue of the layer's own, beside the drawing"
                                 : "counted",
                 host::debug_str(mode == COMPUTE ? "compute" : "report"));
        }
        return mode;
    }();
    return m;
}

void guard(size_t at) { add(at, 1); }

bool held(std::span<const uint64_t> vertices) {
    if (vertices.empty()) return false;
    const uint64_t now = GetTickCount64();
    const uint64_t moon = std::atomic_ref<uint64_t>(vicious_gpu_frame_count).load(std::memory_order_relaxed);
    bool known = true;
    // The bytes of the buffer the last address lay in.
    uint64_t from = 0, to = 0;
    std::lock_guard g(LIFETIMES_LOCK);
    if (PLACES_OLD) places_again();
    for (const uint64_t at : vertices) {
        if (at >= from && at < to) continue;
        const Lifetime* in = nullptr;
        meeting(at, at + 1, [&](const Lifetime& l) {
            in = &l;
            return false;
        });
        if (!in) return false;
        from = in->from;
        to = in->to;
        // Buffers may take turns in the same memory: which of them is alive
        // is not known here, so each is one the builds read.
        meeting(from, to, [&](Lifetime& l) {
            if (l.input_since == 0) {
                l.input_since = now;
                l.input_moon = moon;
            }
            l.fed_moon = moon;
            if (now - l.input_since < KNOWN_MS || moon - l.input_moon < KNOWN_MOONS) known = false;
            return true;
        });
    }
    return known;
}

void title_barriers(size_t list, uint32_t count, const uint8_t* groups) {
    if (mode() != COMPUTE || !groups || count == 0) return;
    // (Too many to count: say yes.)
    if (count > 256) {
        reader(list);
        return;
    }
    // (the title's groups are the PC's, barriers.cpp)
    const auto* all = reinterpret_cast<const D3D12_BARRIER_GROUP*>(groups);
    bool ends = false;
    for (uint32_t i = 0; i < count; i++) {
        const D3D12_BARRIER_GROUP& group = all[i];
        if (group.Type != D3D12_BARRIER_TYPE_BUFFER || !group.pBufferBarriers) continue;
        if (group.NumBarriers > 1024) {
            ends = true;
            continue;
        }
        for (uint32_t k = 0; k < group.NumBarriers; k++) {
            const D3D12_BUFFER_BARRIER& b = group.pBufferBarriers[k];
            const bool born = b.AccessBefore == D3D12_BARRIER_ACCESS_NO_ACCESS;
            const bool ended = b.AccessAfter == D3D12_BARRIER_ACCESS_NO_ACCESS;
            if ((!born && !ended) || !b.pResource) continue;
            const auto* object = reinterpret_cast<const resource::Object*>(b.pResource);
            if (!resource::resource_is_resource(object)) continue;
            const auto bytes = resource::resource_buffer_bytes(object);
            if (!bytes || bytes->second == 0) continue;
            const uint64_t from = reinterpret_cast<uint64_t>(bytes->first);
            std::lock_guard g(LIFETIMES_LOCK);
            auto at = LIFETIMES.find(object);
            if (at == LIFETIMES.end()) {
                // (Cave full. Old way: burn all, forget who still eats. New way: only bones and stones out.)
                static size_t most = LIFETIMES_MOST;
                if (LIFETIMES.size() >= most) {
                    const uint64_t moon = std::atomic_ref<uint64_t>(vicious_gpu_frame_count).load(std::memory_order_relaxed);
                    std::erase_if(LIFETIMES, [&](const auto& e) {
                        return e.second.input_since == 0 || moon - e.second.fed_moon > BONES_MOONS;
                    });
                    PLACES.clear();
                    PLACES_OLD = true;
                    most = std::max(LIFETIMES_MOST, 2 * LIFETIMES.size());
                }
                at = LIFETIMES.emplace(object, Lifetime{}).first;
            }
            Lifetime& l = at->second;
            if (l.from != from || l.to != from + bytes->second) {
                // (Moved camp, never said bye.)
                if (l.input_since != 0 && !l.dead) ends = true;
                l = Lifetime{from, from + bytes->second};
                PLACES_OLD = true;
            }
            if (ended && l.input_since != 0) ends = true;
            l.dead = ended;
        }
    }
    if (ends) reader(list);
}

namespace {

// (Hut done? Look at far fire, not at sun.)
bool built(const Queue& q, const Mark& mark) {
    // (Count hands first, read stone after: other way round, tribe can walk off in between.)
    const bool alone = mark.use_count() == 1;
    const uint64_t value = mark->load(std::memory_order_acquire);
    if (value != 0) return card_passed(q.fence.get(), value);
    if (!alone) return false;
    // (Tribe gone, never walked. Older tribe may still be out there with same hut: ask for all.)
    std::lock_guard g(q.value_lock);
    return card_passed(q.fence.get(), q.value);
}

}  // namespace

void building_at(uint64_t dest, const host::PendingRef& launch) {
    const std::unique_ptr<Queue>* made = QUEUE.get();
    if (!made || !*made || !launch) return;
    std::lock_guard g(BUILDING_LOCK);
    if (BUILDING.size() >= BUILDING_MOST) std::erase_if(BUILDING, [&](const auto& e) { return built(**made, e.second); });
    BUILDING[dest] = pending_of(launch.get())->mark;
}

bool building(uint64_t dest) {
    if (mode() != COMPUTE) return mode() == REPORT;
    const std::unique_ptr<Queue>* made = QUEUE.get();
    if (!made || !*made) return false;
    std::lock_guard g(BUILDING_LOCK);
    const auto e = BUILDING.find(dest);
    if (e == BUILDING.end()) return false;
    if (!built(**made, e->second)) return true;
    BUILDING.erase(e);
    return false;
}

bool on_graphics(size_t list) {
    const void* raw = vicious_gpu_list_host_list(reinterpret_cast<const void*>(list));
    return raw && static_cast<const host::HostList*>(raw)->list->GetType() == D3D12_COMMAND_LIST_TYPE_DIRECT;
}

bool needs_wait(ID3D12CommandQueue* queue) {
    const std::unique_ptr<Queue>* made = QUEUE.get();
    if (!made || !*made) return false;
    const Queue& q = **made;
    uint64_t value = 0;
    {
        std::lock_guard g(q.value_lock);
        const auto e = q.waited.find(queue);
        if (q.value <= (e != q.waited.end() ? e->second : 0)) return false;
        value = q.value;
    }
    // (Hut already stands: nobody waits for its builder.)
    return q.fence->GetCompletedValue() < value;
}

#ifdef VICIOUS_DIAGNOSTICS
void counted(size_t list, std::span<const Job> jobs, bool rehydrate, size_t moves) {
    add(N_CALLS, 1);
    for (const Job& j : jobs) {
        size_t at = N_BUILDS;
        if (rehydrate)
            at = N_REHYDRATES;
        else if (j.top != 0)
            at = N_TOPS;
        else if ((j.flags & 0x20) != 0)
            at = N_REFITS;
        add(at, 1);
    }
    if (moves > 0) {
        add(N_CALLS_MOVABLE, 1);
        add(N_JOBS_MOVABLE, uint64_t(moves));
    } else if (std::any_of(jobs.begin(), jobs.end(), [](const Job& j) { return j.top != 0; })) {
        add(N_CALLS_TOPS, 1);
    } else {
        add(N_CALLS_POSTS, 1);
    }
    if (mode() != OFF && moves > 0) {
        std::lock_guard g(OPEN_LOCK);
        OPEN.try_emplace(list, Clock::now());
        OPEN_ANY.store(true, std::memory_order_release);
    }
}

void trace_seen(size_t list) {
    if (!OPEN_ANY.load(std::memory_order_acquire)) return;
    std::lock_guard g(OPEN_LOCK);
    std::map<size_t, Clock::time_point> open = std::exchange(OPEN, {});
    for (const auto& [l, at] : open) {
        const uint64_t us = micros_since(at);
        if (l == list) {
            add(N_WIN_SAME, 1);
            add(N_WIN_SAME_US, us);
        } else {
            add(N_WIN_OTHER, 1);
            add(N_WIN_OTHER_US, us);
        }
    }
    OPEN_ANY.store(false, std::memory_order_release);
}
#endif

bool watching() {
    switch (mode()) {
        case OFF:
            return false;
        case COMPUTE:
            return true;
#ifdef VICIOUS_DIAGNOSTICS
        default:
            return OPEN_ANY.load(std::memory_order_relaxed);
#else
        default:
            return false;
#endif
    }
}

bool trace_needs_cut([[maybe_unused]] size_t list, const host::HostList& host) {
#ifdef VICIOUS_DIAGNOSTICS
    trace_seen(list);
#endif
    return mode() == COMPUTE && !host.rt_waits_before();
}

void reader(size_t list) {
    if (mode() == OFF) return;
    const void* title = reinterpret_cast<const void*>(list);
    const void* raw = vicious_gpu_list_host_list(title);
    if (!raw) return;
    if (trace_needs_cut(list, *static_cast<const host::HostList*>(raw)) && vicious_gpu_list_rt_trace_cut(title) == 0)
        guard(TRACE_UNCUT);
}

host::PendingRef pending_at(const host::HostList& after) {
    const Queue* q = queue();
    if (!q) return {};
    {
        host::PendingRef last = after.rt_last_launch();
        if (last && !pending_of(last.get())->launched.load(std::memory_order_acquire)) return last;
    }
    OwnList list = take_list();
    if (!list) return {};
    if (list->list->GetType() != D3D12_COMMAND_LIST_TYPE_COMPUTE) {
        guard(WRONG_QUEUE);
        return {};
    }
    std::optional<uint32_t> stamp;
    if (q->stamps) {
        const uint32_t at = uint32_t(q->stamps->next.fetch_add(1, std::memory_order_relaxed) % uint64_t(RING));
        list->list->EndQuery(q->stamps->heap.get(), D3D12_QUERY_TYPE_TIMESTAMP, 2 * at);
        stamp = at;
    }
    auto* p = new Pending();
    p->list = std::move(list);
    p->stamp = stamp;
    p->recorded = Clock::now();
    host::PendingRef made(p);
    after.rt_launch_before(made);
    add(N_CUT_BUILD, 1);
    return made;
}

bool with_list(const Pending& p, const std::function<void(const host::HostList&)>& f) {
    std::lock_guard g(p.lock);
    if (!p.list) return false;
    f(*p.list);
    return true;
}

void moved(uint64_t jobs) {
    add(N_MOVED, 1);
    add(N_MOVED_JOBS, jobs);
}

void stayed() { add(N_STAYED, 1); }

void trace_cut() { add(N_CUT_TRACE, 1); }

void boundary(ID3D12CommandQueue* queue, ID3D12Fence* fence, std::optional<uint64_t> mark,
              const vicious_gpu_buildq_boundary& b) {
    const Queue* q = buildq::queue();
    if (!q) {
        if (b.launches_len != 0) guard(WRONG_QUEUE);
        return;
    }
    for (size_t i = 0; i < b.launches_len; i++) launch(*q, *pending_of(b.launches[i]), fence, mark);
    if (b.wait != 0) {
        bool early = false;
        for (size_t i = 0; i < b.own_len && !early; i++)
            early = !pending_of(b.own[i])->launched.load(std::memory_order_acquire);
        if (early) guard(TRACE_EARLY);
        uint64_t value = 0;
        {
            std::lock_guard g(q->value_lock);
            const auto e = q->waited.find(queue);
            // (A wait for what the queue waited for already, or for what the
            // card has built by now, stops nothing and is not put: it would
            // cut the queue's call in two.)
            if (e == q->waited.end() || e->second < q->value) value = q->value;
        }
        if (value > 0 && q->fence->GetCompletedValue() < value) {
            // Our queue and fence; the value is signalled on the compute
            // queue by a launch already sent.
            const HRESULT hr = queue->Wait(q->fence.get(), value);
            if (SUCCEEDED(hr)) {
                add(N_WAITS, 1);
                std::lock_guard g(q->value_lock);
                uint64_t& waited = q->waited[queue];
                waited = std::max(waited, value);
            } else {
                guard(TRACE_EARLY);
                logf(Level::Warn, TARGET,
                     "VICIOUS_RT_BUILD_QUEUE: a wait for the structure builds was not placed error={}",
                     host::error_text(hr));
            }
        }
    }
    retire(*q);
}

void sync_sent(ID3D12Fence* fence, uint64_t value, std::span<const vicious_gpu_buildq_boundary> boundaries) {
    add(N_SYNC, 1);
    const Queue* q = queue();
    if (!q) return;
    for (const vicious_gpu_buildq_boundary& b : boundaries) {
        for (size_t i = 0; i < b.launches_len; i++) launch(*q, *pending_of(b.launches[i]), fence, value);
        if (b.wait != 0) guard(TRACE_EARLY);
    }
}

void standing_said(Level level) {
    const std::unique_ptr<Queue>* made = QUEUE.get();
    if (!made || !*made) return;
    const Queue& q = **made;
    uint64_t sent = 0;
    {
        std::lock_guard g(q.value_lock);
        sent = q.value;
    }
    std::lock_guard g(RUNNING_LOCK);
    logf(level, "vicious_gpu::host", "ray tracing's second queue: {} launches sent, {} of them not known to have run", sent,
         RUNNING.size());
    for (const Running& r : RUNNING) {
        const std::string card = r.list->card_is();
        logf(level, "vicious_gpu::host", "ray tracing's second queue, launch {}: {}", r.value,
             card.empty() ? "no marks" : card);
        if (card.starts_with("begun"))
            for (const std::string& piece : r.list->card_items_said())
                logf(level, "vicious_gpu::host", "ray tracing's second queue, launch {}: {}", r.value, piece);
    }
}

#ifdef VICIOUS_DIAGNOSTICS
void log(double frames) {
    std::array<uint64_t, COUNTS> n{};
    for (size_t i = 0; i < COUNTS; i++) n[i] = N[i].exchange(0, std::memory_order_relaxed);
    if (mode() == OFF) return;
    if (const std::unique_ptr<Queue>* made = QUEUE.get(); made && *made) retire(**made);
    const double per = std::fmax(frames, 1.0);
    auto f = [&](size_t i) { return double(n[i]) / per; };
    auto ms = [&](size_t us, size_t k) { return n[k] > 0 ? double(n[us]) / 1000.0 / double(n[k]) : 0.0; };
    logf(Level::Info, TARGET,
         "VICIOUS_RT_BUILD_QUEUE={} per frame: structures built {:.1f} (bottom full builds {:.1f}, refits {:.1f}, "
         "rehydrates {:.1f}, top levels {:.1f}) in {:.1f} calls; for the compute queue {:.1f} calls ({:.1f} "
         "structures), calls staying whole: with a top level {:.1f}, others {:.1f}; room to overlap "
         "(recording time from a build call to the first trace after it): same title list {:.1f} windows, {:.3f} ms "
         "each; another list {:.1f}, {:.3f} ms each; moved {:.1f} calls ({:.1f} structures), launches {:.1f} ({:.3f} "
         "ms from recording to launch each), cuts at builds {:.1f}, lists with a wait {:.1f}, waits sent {:.1f}, "
         "builds that were to move and stayed {:.1f}; card time of launches {:.3f} ms each ({} read; VICIOUS_CARD_TIMES on); "
         "synchronous submissions with launches {}; must be 0: traces before their builds' fence {}, traces not cut "
         "{}, builds on a list or queue not compute-type {}",
         mode() == COMPUTE ? "compute" : "report", f(N_BUILDS) + f(N_REFITS) + f(N_REHYDRATES) + f(N_TOPS),
         f(N_BUILDS), f(N_REFITS), f(N_REHYDRATES), f(N_TOPS), f(N_CALLS), f(N_CALLS_MOVABLE), f(N_JOBS_MOVABLE),
         f(N_CALLS_TOPS), f(N_CALLS_POSTS), f(N_WIN_SAME), ms(N_WIN_SAME_US, N_WIN_SAME), f(N_WIN_OTHER),
         ms(N_WIN_OTHER_US, N_WIN_OTHER), f(N_MOVED), f(N_MOVED_JOBS), f(N_LAUNCHES), ms(N_LAUNCH_US, N_LAUNCHES),
         f(N_CUT_BUILD), f(N_CUT_TRACE), f(N_WAITS), f(N_STAYED), ms(N_CARD_US, N_CARD_READ), n[N_CARD_READ],
         n[N_SYNC], n[TRACE_EARLY], n[TRACE_UNCUT], n[WRONG_QUEUE]);
}
#endif

}  // namespace vicious::gpu::rt::buildq

// ---- the C names (bridge/gpurt.h) ----

using namespace vicious::gpu::rt;

extern "C" {

static_assert(sizeof(vicious_gpu_buildq_job) == 8);

int32_t vicious_gpu_buildq_with_list(const void* pending, void (*f)(void* ctx, const void* list), void* ctx) {
    return buildq::with_list(*static_cast<const buildq::Pending*>(pending),
                             [&](const vicious::gpu::host::HostList& list) { f(ctx, &list); })
               ? 1
               : 0;
}

void vicious_gpu_buildq_pending_retain(const void* pending) {
    if (!pending) return;
    static_cast<const buildq::Pending*>(pending)->count.fetch_add(1, std::memory_order_relaxed);
}

void vicious_gpu_buildq_pending_release(const void* pending) {
    if (!pending) return;
    const auto* p = static_cast<const buildq::Pending*>(pending);
    if (p->count.fetch_sub(1, std::memory_order_acq_rel) == 1) delete p;
}

int32_t vicious_gpu_buildq_watching(void) { return buildq::watching() ? 1 : 0; }

int32_t vicious_gpu_buildq_trace_needs_cut(size_t list, const void* host) {
    return buildq::trace_needs_cut(list, *static_cast<const vicious::gpu::host::HostList*>(host)) ? 1 : 0;
}

void vicious_gpu_buildq_uncut(void) { buildq::guard(buildq::TRACE_UNCUT); }

void vicious_gpu_buildq_barriers(size_t list, uint32_t count, const uint8_t* groups) {
    buildq::title_barriers(list, count, groups);
}

int32_t vicious_gpu_buildq_needs_wait(const void* queue) {
    return buildq::needs_wait(static_cast<ID3D12CommandQueue*>(const_cast<void*>(queue))) ? 1 : 0;
}

void vicious_gpu_buildq_trace_cut(void) { buildq::trace_cut(); }

void vicious_gpu_buildq_at_boundary(void* queue, void* fence, int32_t has_mark, uint64_t mark,
                                    const vicious_gpu_buildq_boundary* b) {
    if (!queue || !fence || !b) return;
    buildq::boundary(static_cast<ID3D12CommandQueue*>(queue), static_cast<ID3D12Fence*>(fence),
                     has_mark != 0 ? std::optional<uint64_t>(mark) : std::nullopt, *b);
}

void vicious_gpu_buildq_sync_sent(void* fence, uint64_t value, const vicious_gpu_buildq_boundary* b, size_t n) {
    if (!fence) return;
    buildq::sync_sent(static_cast<ID3D12Fence*>(fence), value,
                      std::span<const vicious_gpu_buildq_boundary>(n > 0 ? b : nullptr, n));
}

}  // extern "C"

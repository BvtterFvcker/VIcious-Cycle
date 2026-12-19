// `VICIOUS_PRESENT_QUEUE` (ours, off by default): the present on a queue of
// its own, and the layer's own lists off the main graphics queue.
//
// Why: on D3D12 frame generation blocks the queue the swap chain presents
// on until its work has run (`sl_dlss_g.h` `DLSSGQueueParallelismMode`:
// "client's presenting queue is blocked until DLSSG workload execution
// completes"; the parallel mode is Vulkan only). The swap chain was made on
// the host's graphics queue, which carries the title's next lists, so those
// stood behind frame generation every frame.
//
// Part `present`: a second direct queue owns the swap chain and runs
// nothing but the presents. The picture (planes, UI, the area filter, the
// layer's panel) is still put into the swap chain's buffer by the present's
// copy on the graphics queue, as before; the hand-over is a fence: the
// present queue waits on the graphics queue's hand fence, signalled behind
// the frame's last list (the copy), before it presents; and the graphics
// queue waits on the present queue's fence, signalled behind the previous
// present, before any list of ours that writes a swap chain buffer or the
// frame generation inputs (the tag list, the copy, the layer's own frame
// generation lists). The buffer is handed over in the present (= common)
// state. Since the present queue is blocked behind the previous frame's
// frame generation, that fence also covers the frame generation inputs
// (guide 15.1: inputs modified on a non-presenting queue only after the
// generation consumed them).
//
// Part `own`: the layer's own lists sent ahead of a submission. Of them,
// the texture events' uploads whose every texture is filled for the first
// time (never readable by any list: made in the copy-destination state,
// cut from heap space no flight may still read, `texheap`) go to a
// third direct queue; the graphics queue (and the compute queue) wait on
// its fence at once, and a list of ours on the graphics queue moves the
// textures from common to the shader-read state. Everything else stays:
// the ray-tracing structure builds are recorded inside title lists
// (`rt`, read skinned vertices written earlier on the same list);
// the mip handles' copies and refilled textures' uploads write textures
// lists in the air may read through views picked from a heap (not tracked);
// the uploads into texture objects likewise.
//
// Modes: unset/0 off; `report` (nothing moves: timestamps around the
// present and inside the layer's own lists, read back late); `verify`
// (report plus the hand-over bookkeeping as if live, must-be-zero
// counters); `1` (live, same counters). `VICIOUS_PRESENT_QUEUE_PARTS`:
// `present`, `own`, or both (default).
#include <windows.h>

#include <d3d12.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <deque>
#include <format>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "bridge/gpumem.h"
#include "bridge/gpumirror.h"
#include "bridge/gpustall.h"
#include "gpu/host/frametiming.h"
#include "gpu/host/sidecar.h"

namespace vicious::gpu::host::presentq {

namespace {

constexpr auto RELAXED = std::memory_order_relaxed;

// The host queues by index (queues).
constexpr size_t GRAPHICS = 0;
constexpr size_t COMPUTE = 1;

enum class Mode { Off, Report, Verify, Live };

const char* name(Mode m) {
    switch (m) {
        case Mode::Off: return "off";
        case Mode::Report: return "report";
        case Mode::Verify: return "verify";
        case Mode::Live: return "1";
    }
    return "off";
}

std::string trimmed(std::string_view v) {
    const size_t from = v.find_first_not_of(" \t\r\n");
    if (from == std::string_view::npos) return {};
    return std::string(v.substr(from, v.find_last_not_of(" \t\r\n") - from + 1));
}

Mode mode();

// `VICIOUS_PRESENT_QUEUE_PARTS`: (present, own); unset: both.
std::pair<bool, bool> parts() {
    static const std::pair<bool, bool> PARTS = [] {
        const std::string v = env("VICIOUS_PRESENT_QUEUE_PARTS");
        if (trimmed(v).empty()) return std::pair{true, true};
        std::pair p{false, false};
        size_t at = 0;
        while (at <= v.size()) {
            size_t end = v.find(',', at);
            if (end == std::string::npos) end = v.size();
            const std::string part = trimmed(std::string_view(v).substr(at, end - at));
            at = end + 1;
            if (part.empty()) continue;
            if (part == "present")
                p.first = true;
            else if (part == "own")
                p.second = true;
            else
                logf(Level::Warn, TARGET, "VICIOUS_PRESENT_QUEUE_PARTS: present or own; this one is left out part={}",
                     debug_str(part));
        }
        return p;
    }();
    return PARTS;
}

void at_exit(void*);

// The switch's value, read once.
Mode mode() {
    static const Mode MODE = [] {
        const std::string v = env("VICIOUS_PRESENT_QUEUE");
        const std::string t = trimmed(v);
        Mode m = Mode::Off;
        if (t.empty() || t == "0")
            // VICIOUS_FRAME_TIMING reads the present's timestamps.
            m = frametiming::on() ? Mode::Report : Mode::Off;
        else if (t == "report")
            m = Mode::Report;
        else if (t == "verify")
            m = Mode::Verify;
        else if (t == "1")
            m = Mode::Live;
        else
            logf(Level::Warn, TARGET, "VICIOUS_PRESENT_QUEUE: report, verify or 1; anything else is off value={}",
                 debug_str(t));
        if (m != Mode::Off) {
            vicious_gpu_stall_on_exit(&at_exit, nullptr);
            const auto [present, own] = parts();
            logf(Level::Info, TARGET, "present queue (VICIOUS_PRESENT_QUEUE): {} mode={} present={} own={}",
                 m == Mode::Live     ? "live: the parts named run on queues of their own"
                 : m == Mode::Verify ? "nothing moves; the hand-over is bookkept as if live"
                                     : "nothing moves; the main queue's time at the present and in the layer's own "
                                       "lists is measured",
                 debug_str(name(m)), present, own);
        }
        return m;
    }();
    return MODE;
}

bool present_on() {
    return mode() != Mode::Off && parts().first;
}

bool own_on() {
    return mode() != Mode::Off && parts().second;
}

// Queues by index in `Side`: the host's graphics queue, the present queue,
// the own queue.
constexpr size_t MAIN = 0;
constexpr size_t PQ = 1;
constexpr size_t OQ = 2;

// What the timestamps measure (kinds), each summed in microseconds and counted.
constexpr size_t K_MAIN_PRESENT = 0;
constexpr size_t K_PQ_PRESENT = 1;
constexpr size_t K_MAIN_BEHIND = 2;
constexpr size_t K_MIPS = 3;
constexpr size_t K_TEX_FRESH = 4;
constexpr size_t K_TEX_REFILL = 5;
constexpr size_t K_OBJECTS = 6;
constexpr size_t K_TEX_MOVED = 7;
constexpr size_t KINDS = 8;

// Counters, since the start.
constexpr size_t C_FRAMES = 0;
constexpr size_t C_PRESENTS = 1;
constexpr size_t C_RT_BUILDS = 2;
constexpr size_t C_RT_LISTS = 3;
constexpr size_t C_TEX_FRESH = 4;
constexpr size_t C_TEX_REFILL = 5;
constexpr size_t C_MIPS = 6;
constexpr size_t C_OBJECTS = 7;
constexpr size_t C_TEX_MOVED = 8;
constexpr size_t C_FG_NOT_OK = 9;
constexpr size_t C_DROPPED = 10;
constexpr size_t C_REMOVED = 11;
// Must be zero.
constexpr size_t Z_PRESENT_EARLY = 12;
constexpr size_t Z_NOT_COMMON = 13;
constexpr size_t Z_TITLE_BEFORE_LAYER = 14;
constexpr size_t Z_LAYER_BEFORE_INPUT = 15;
constexpr size_t Z_CYCLE = 16;
constexpr size_t Z_WRITE_UNWAITED = 17;
constexpr size_t N = 18;

// The layer's own lists that take timestamps (`own_begin`), by presentq::Own
// in its order: mips, textures fresh, textures refill, objects,
// textures moved.
constexpr size_t OWN_KINDS = 5;
constexpr size_t OWN_KIND[OWN_KINDS] = {K_MIPS, K_TEX_FRESH, K_TEX_REFILL, K_OBJECTS, K_TEX_MOVED};
constexpr size_t OWN_COUNTER[OWN_KINDS] = {C_MIPS, C_TEX_FRESH, C_TEX_REFILL, C_OBJECTS, C_TEX_MOVED};

std::atomic<uint64_t> TOTAL[N];
std::atomic<uint64_t> SUM_US[KINDS];
std::atomic<uint64_t> COUNT[KINDS];

void add(size_t at, uint64_t n) {
    TOTAL[at].fetch_add(n, RELAXED);
}

// A must-be-zero counter rose: counted, and said the first few times.
void broke(size_t at, const std::string& what) {
    add(at, 1);
    static std::atomic<uint64_t> SAID{0};
    if (SAID.fetch_add(1, RELAXED) < 16)
        logf(Level::Error, TARGET, "present queue (VICIOUS_PRESENT_QUEUE): must be zero, rose: {}", what);
}

// Timestamp pairs in the ring.
constexpr uint32_t PAIRS = 1024;

struct Pending {
    size_t kind = 0;
    uint32_t slot = 0;
    size_t queue = 0;
    uint64_t value = 0;
};

// The timestamps: a heap of `2 * PAIRS`, the read-back buffer they are
// resolved into (mapped for the run), what waits to be read.
struct Stamps {
    ID3D12QueryHeap* heap = nullptr;
    ID3D12Resource* back = nullptr;
    const uint64_t* at = nullptr;
    std::atomic<uint64_t> next{0};
    std::mutex pending_lock;
    std::deque<Pending> pending;
    // Pairs taken at the present, until the present is made.
    std::mutex present_lock;
    std::pair<std::optional<uint32_t>, std::optional<uint32_t>> present;
};

// A list of ours for timestamps and barriers only, with the queue it went
// to and the value of that queue's tick fence behind it.
struct Tiny {
    ID3D12CommandAllocator* allocator = nullptr;
    ID3D12GraphicsCommandList* list = nullptr;
    size_t queue = 0;
    uint64_t value = 0;
};

// (The objects stay for the run.)
struct Side {
    // The present queue (live, part present) and the own queue (live, part
    // own); `MAIN` is the host's graphics queue (null here).
    ID3D12CommandQueue* queues[3] = {};
    // Signalled on the graphics queue behind the frame's last list; the
    // present queue waits for it before presenting.
    ID3D12Fence* hand = nullptr;
    std::mutex hand_lock;
    uint64_t hand_sent = 0;
    // Signalled on the present queue behind each present (live). In verify
    // the count of presents as if signalled.
    ID3D12Fence* done = nullptr;
    std::atomic<uint64_t> done_sent{0};
    // The value of `done` the graphics queue was told to wait for (live), or
    // would have been (verify).
    std::atomic<uint64_t> main_waited{0};
    // Signalled on the own queue behind each list of ours there.
    ID3D12Fence* own = nullptr;
    std::mutex own_lock;
    uint64_t own_sent = 0;
    // Waited for by the graphics queue (live).
    std::atomic<uint64_t> own_waited{0};
    // Per queue: a fence signalled behind our tiny lists and stamped lists,
    // and its last value.
    ID3D12Fence* ticks[3] = {};
    std::mutex ticks_lock[3];
    uint64_t ticks_sent[3] = {};
    uint64_t freq[3] = {};
    std::mutex tiny_lock;
    std::vector<Tiny> tiny;
    std::unique_ptr<Stamps> stamps;
    // A swap chain buffer was taken for writing this frame and its list not
    // yet sent (`back_buffer_written`, `back_buffer_sent`).
    std::atomic<bool> writing{false};

    ID3D12CommandQueue* queue(const vicious_gpu_presentq_host* host, size_t q) const {
        return q == MAIN ? static_cast<ID3D12CommandQueue*>(host->queues[GRAPHICS]) : queues[q];
    }

    uint64_t tick(const vicious_gpu_presentq_host* host, size_t q);
    template <typename F>
    bool tiny_list(const vicious_gpu_presentq_host* host, size_t q, F record);
    std::optional<uint32_t> slot();
    void stamp(ID3D12GraphicsCommandList* list, uint32_t index);
    bool stamp_alone(const vicious_gpu_presentq_host* host, size_t q, uint32_t index);
    void expect(size_t kind, uint32_t slot, size_t q, uint64_t value);
    void collect();
};

template <typename T>
void drop(T*& p) {
    if (p) p->Release();
    p = nullptr;
}

std::unique_ptr<Stamps> stamps(ID3D12Device* device) {
    const uint32_t count = 2 * PAIRS;
    D3D12_HEAP_PROPERTIES readback{};
    readback.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = uint64_t(count) * 8;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.SampleDesc = {1, 0};
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    auto s = std::make_unique<Stamps>();
    const D3D12_QUERY_HEAP_DESC heap{D3D12_QUERY_HEAP_TYPE_TIMESTAMP, count, 0};
    HRESULT hr = device->CreateQueryHeap(&heap, __uuidof(ID3D12QueryHeap), reinterpret_cast<void**>(&s->heap));
    if (SUCCEEDED(hr))
        hr = device->CreateCommittedResource(&readback, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST,
                                             nullptr, __uuidof(ID3D12Resource), reinterpret_cast<void**>(&s->back));
    if (SUCCEEDED(hr) && !s->back) hr = E_POINTER;
    void* at = nullptr;
    // A read-back buffer may stay mapped.
    if (SUCCEEDED(hr)) hr = s->back->Map(0, nullptr, &at);
    if (FAILED(hr)) {
        logf(Level::Warn, TARGET, "present queue: no timestamps error={}", error_text(hr));
        drop(s->back);
        drop(s->heap);
        return nullptr;
    }
    vicious_gpu_hostmem_committed(11, &readback, s->back);  // Pool::Diagnostics
    s->at = static_cast<const uint64_t*>(at);
    return s;
}

Side* make(const vicious_gpu_presentq_host* host) {
    auto* device = static_cast<ID3D12Device*>(host->device);
    const bool live = mode() == Mode::Live;
    auto s = std::make_unique<Side>();
    HRESULT hr = S_OK;
    const auto queue = [&](bool on, ID3D12CommandQueue*& out) {
        if (!on || FAILED(hr)) return;
        D3D12_COMMAND_QUEUE_DESC desc{};
        desc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        hr = device->CreateCommandQueue(&desc, __uuidof(ID3D12CommandQueue), reinterpret_cast<void**>(&out));
    };
    queue(live && parts().first, s->queues[PQ]);
    queue(live && parts().second, s->queues[OQ]);
    const auto fence = [&](ID3D12Fence*& out) {
        if (FAILED(hr)) return;
        hr = device->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence), reinterpret_cast<void**>(&out));
    };
    if (FAILED(hr)) {
        logf(Level::Error, TARGET, "present queue (VICIOUS_PRESENT_QUEUE): not made; the switch does nothing error={}",
             error_text(hr));
        drop(s->queues[PQ]);
        drop(s->queues[OQ]);
        return nullptr;
    }
    const auto freq_of = [](ID3D12CommandQueue* q) -> uint64_t {
        uint64_t f = 0;
        if (!q || FAILED(q->GetTimestampFrequency(&f))) return 0;
        return f;
    };
    s->freq[MAIN] = freq_of(static_cast<ID3D12CommandQueue*>(host->queues[GRAPHICS]));
    s->freq[PQ] = freq_of(s->queues[PQ]);
    s->freq[OQ] = freq_of(s->queues[OQ]);
    s->stamps = stamps(device);
    logf(Level::Info, TARGET,
         "present queue (VICIOUS_PRESENT_QUEUE): queues and fences made present_queue={} own_queue={} timestamps={}",
         s->queues[PQ] != nullptr, s->queues[OQ] != nullptr, s->stamps != nullptr);
    fence(s->hand);
    fence(s->done);
    fence(s->own);
    for (ID3D12Fence*& t : s->ticks) fence(t);
    if (FAILED(hr)) {
        logf(Level::Error, TARGET, "present queue (VICIOUS_PRESENT_QUEUE): not made; the switch does nothing error={}",
             error_text(hr));
        drop(s->hand);
        drop(s->done);
        drop(s->own);
        for (ID3D12Fence*& t : s->ticks) drop(t);
        drop(s->queues[PQ]);
        drop(s->queues[OQ]);
        if (s->stamps) {
            drop(s->stamps->back);
            drop(s->stamps->heap);
        }
        return nullptr;
    }
    return s.release();
}

// Made once, at the first call that asks with the switch on.
std::atomic<Side*> MADE{nullptr};

Side* side(const vicious_gpu_presentq_host* host) {
    if (mode() == Mode::Off) return nullptr;
    static Side* const SIDE = [host] {
        Side* s = make(host);
        MADE.store(s, std::memory_order_release);
        return s;
    }();
    return SIDE;
}

// Signals queue `q`'s tick fence behind what was sent to it: the value.
uint64_t Side::tick(const vicious_gpu_presentq_host* host, size_t q) {
    std::lock_guard sent(ticks_lock[q]);
    ID3D12CommandQueue* on = queue(host, q);
    if (!on) return ticks_sent[q];
    ticks_sent[q] += 1;
    if (const HRESULT hr = on->Signal(ticks[q], ticks_sent[q]); FAILED(hr))
        logf(Level::Warn, TARGET, "present queue: a tick fence could not be signalled error={}", error_text(hr));
    return ticks_sent[q];
}

// A list of ours recorded by `record` and run on queue `q`, tick fence
// signalled behind it. False if it did not run.
template <typename F>
bool Side::tiny_list(const vicious_gpu_presentq_host* host, size_t q, F record) {
    ID3D12CommandQueue* on = queue(host, q);
    if (!on) return false;
    std::lock_guard held(tiny_lock);
    const uint64_t done_value = ticks[q]->GetCompletedValue();
    size_t i = tiny.size();
    for (size_t k = 0; k < tiny.size(); k++)
        if (tiny[k].queue == q && tiny[k].value <= done_value && done_value != UINT64_MAX) {
            i = k;
            break;
        }
    if (i == tiny.size()) {
        auto* device = static_cast<ID3D12Device*>(host->device);
        Tiny t;
        t.queue = q;
        HRESULT hr = device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, __uuidof(ID3D12CommandAllocator),
                                                    reinterpret_cast<void**>(&t.allocator));
        if (SUCCEEDED(hr))
            hr = device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, t.allocator, nullptr,
                                           __uuidof(ID3D12GraphicsCommandList), reinterpret_cast<void**>(&t.list));
        if (SUCCEEDED(hr)) hr = t.list->Close();
        if (FAILED(hr)) {
            logf(Level::Warn, TARGET, "present queue: no list of ours error={}", error_text(hr));
            drop(t.list);
            drop(t.allocator);
            return false;
        }
        tiny.push_back(t);
    }
    Tiny& t = tiny[i];
    // The list's last run has finished; it is closed before it runs.
    HRESULT hr = t.allocator->Reset();
    if (SUCCEEDED(hr)) hr = t.list->Reset(t.allocator, nullptr);
    if (SUCCEEDED(hr)) {
        record(t.list);
        hr = t.list->Close();
    }
    if (FAILED(hr)) {
        logf(Level::Warn, TARGET, "present queue: a list of ours did not run error={}", error_text(hr));
        return false;
    }
    ID3D12CommandList* lists[1] = {t.list};
    on->ExecuteCommandLists(1, lists);
    const uint64_t value = tick(host, q);
    tiny[i].value = value;
    return true;
}

// A timestamp pair's slot, if there is room in the ring.
std::optional<uint32_t> Side::slot() {
    if (!stamps) return std::nullopt;
    {
        std::lock_guard held(stamps->pending_lock);
        if (uint32_t(stamps->pending.size()) >= PAIRS - 16) {
            add(C_DROPPED, 1);
            return std::nullopt;
        }
    }
    return uint32_t(stamps->next.fetch_add(1, RELAXED) % PAIRS);
}

// Timestamp `index` on `list`, resolved into the read-back buffer.
void Side::stamp(ID3D12GraphicsCommandList* list, uint32_t index) {
    if (!stamps) return;
    // An open list; our heap and buffer, the index inside them.
    list->EndQuery(stamps->heap, D3D12_QUERY_TYPE_TIMESTAMP, index);
    list->ResolveQueryData(stamps->heap, D3D12_QUERY_TYPE_TIMESTAMP, index, 1, stamps->back, uint64_t(index) * 8);
}

// A list of ours with only timestamp `index`, on queue `q`.
bool Side::stamp_alone(const vicious_gpu_presentq_host* host, size_t q, uint32_t index) {
    return tiny_list(host, q, [&](ID3D12GraphicsCommandList* list) { stamp(list, index); });
}

// Pair `slot` of kind `kind` is complete once queue `q`'s tick fence
// reaches `value`.
void Side::expect(size_t kind, uint32_t at, size_t q, uint64_t value) {
    if (!stamps) return;
    std::lock_guard held(stamps->pending_lock);
    stamps->pending.push_back(Pending{kind, at, q, value});
}

// Reads the pairs whose lists have run.
void Side::collect() {
    if (!stamps) return;
    std::lock_guard held(stamps->pending_lock);
    uint64_t done_values[3];
    for (size_t q = 0; q < 3; q++) done_values[q] = ticks[q]->GetCompletedValue();
    if (std::find(std::begin(done_values), std::end(done_values), UINT64_MAX) != std::end(done_values)) {
        // The device is gone: nothing more is read.
        stamps->pending.clear();
        return;
    }
    std::erase_if(stamps->pending, [&](const Pending& p) {
        if (done_values[p.queue] < p.value) return false;
        // The mapped buffer holds 2 * PAIRS values; both were resolved by
        // lists that have run.
        const uint64_t a = stamps->at[2 * size_t(p.slot)];
        const uint64_t b = stamps->at[2 * size_t(p.slot) + 1];
        const uint64_t f = freq[p.queue];
        // (A pair across a removed device or a lost stamp reads nonsense:
        // more than a second is left out.)
        if (b >= a && f > 0 && b - a < f) {
            const uint64_t us = (b - a) * 1'000'000 / f;
            // The presenting queue's pair: the frame timing's generated time.
            if (p.kind == (mode() == Mode::Live && queues[PQ] ? K_PQ_PRESENT : K_MAIN_PRESENT))
                frametiming::present_held(a, b, f);
            SUM_US[p.kind].fetch_add(us, RELAXED);
            COUNT[p.kind].fetch_add(1, RELAXED);
        }
        return true;
    });
}

// `queue` waits for `fence` to reach `value`, whose signal must already be
// on its queue (`issued` the last value signalled). A wait for a value not
// yet signalled is counted (a cycle: it could never be met if the signal is
// behind it) and not made.
bool wait(ID3D12CommandQueue* queue, ID3D12Fence* fence, uint64_t value, uint64_t issued, const char* what) {
    if (value > issued) {
        broke(Z_CYCLE, std::format("{}: a wait for {}, signalled so far {}; not made", what, value, issued));
        return false;
    }
    if (fence->GetCompletedValue() >= value) return true;
    if (const HRESULT hr = queue->Wait(fence, value); FAILED(hr))
        fail(std::format("present queue: {}: a queue could not be told to wait ({})", what, error_text(hr)));
    return true;
}

bool live_present(const Side& s) {
    return mode() == Mode::Live && s.queues[PQ] != nullptr;
}

uint64_t locked(std::mutex& lock, const uint64_t& value) {
    std::lock_guard held(lock);
    return value;
}

void say(ID3D12Device* device, const uint64_t (&d)[N], const uint64_t (&sums)[KINDS], const uint64_t (&counts)[KINDS],
         const std::string& when) {
    const double frames = double(std::max<uint64_t>(d[C_FRAMES], 1));
    const auto per = [&](uint64_t n) { return double(n) / frames; };
    const auto ms = [&](size_t k) { return double(sums[k]) / 1e3 / frames; };
    std::string removed = "no";
    if (device)
        if (const HRESULT hr = device->GetDeviceRemovedReason(); FAILED(hr)) removed = std::format("{:#x}", uint32_t(hr));
    if (removed != "no") add(C_REMOVED, 1);
    const auto [present, own] = parts();
    const double got_back = ms(K_PQ_PRESENT) - ms(K_MAIN_PRESENT) - ms(K_MAIN_BEHIND);
    logf(Level::Info, TARGET,
         "present queue (VICIOUS_PRESENT_QUEUE={} parts={}{}) {}: frames={} presents={}; main queue held at the present "
         "ms_per_frame={:.3f} (stamped {}); present queue held at the present ms_per_frame={:.3f} (stamped {}); main "
         "queue at its wait for the present queue ms_per_frame={:.3f} (stamped {}); main_got_back_ms_per_frame={:.3f}; "
         "the layer's own lists on the main queue ms_per_frame: mip_copies={:.3f} ({} lists) "
         "texture_uploads_first_fill={:.3f} ({}, movable) texture_uploads_refill={:.3f} ({}, stay) "
         "object_uploads={:.3f} ({}, stay); ray-tracing builds {:.1f} a frame in {:.2f} title lists a frame (stay: "
         "inside title lists; card time in the card-times line); own queue: texture_uploads_moved={:.3f} ms_per_frame "
         "({} lists) = own_ms_got_back_per_frame; dlssg_status_not_ok_presents={} stamps_dropped={} "
         "device_removed={}; must be zero: present_before_frame_end={} not_common_at_boundary={} "
         "title_before_layer={} layer_before_input={} wait_cycles={} write_before_present_done={}",
         name(mode()), present ? "present" : "", own ? (present ? ",own" : "own") : "", when, d[C_FRAMES],
         d[C_PRESENTS], ms(K_MAIN_PRESENT), counts[K_MAIN_PRESENT], ms(K_PQ_PRESENT), counts[K_PQ_PRESENT],
         ms(K_MAIN_BEHIND), counts[K_MAIN_BEHIND], mode() == Mode::Live ? got_back : 0.0, ms(K_MIPS), d[C_MIPS],
         ms(K_TEX_FRESH), d[C_TEX_FRESH], ms(K_TEX_REFILL), d[C_TEX_REFILL], ms(K_OBJECTS), d[C_OBJECTS],
         per(d[C_RT_BUILDS]), per(d[C_RT_LISTS]), ms(K_TEX_MOVED), d[C_TEX_MOVED], d[C_FG_NOT_OK], d[C_DROPPED],
         removed, d[Z_PRESENT_EARLY], d[Z_NOT_COMMON], d[Z_TITLE_BEFORE_LAYER], d[Z_LAYER_BEFORE_INPUT], d[Z_CYCLE],
         d[Z_WRITE_UNWAITED]);
}

struct Shown {
    uint64_t total[N];
    uint64_t sums[KINDS];
    uint64_t counts[KINDS];
    uint64_t at;
};

// The interval's line every 5 s.
void line_due(const vicious_gpu_presentq_host* host) {
    static std::atomic<uint64_t> LINE_MS{0};
    static std::mutex SHOWN_LOCK;
    static std::optional<Shown> SHOWN;
    const uint64_t now = vicious_gpu_host_now_ms();
    uint64_t last = LINE_MS.load(RELAXED);
    if (now < last + 5'000 || !LINE_MS.compare_exchange_strong(last, now, RELAXED)) return;
    Shown taken{};
    for (size_t i = 0; i < N; i++) taken.total[i] = TOTAL[i].load(RELAXED);
    for (size_t i = 0; i < KINDS; i++) taken.sums[i] = SUM_US[i].load(RELAXED);
    for (size_t i = 0; i < KINDS; i++) taken.counts[i] = COUNT[i].load(RELAXED);
    taken.at = now;
    uint64_t d[N];
    uint64_t ds[KINDS];
    uint64_t dc[KINDS];
    double secs = 0;
    {
        std::lock_guard held(SHOWN_LOCK);
        const Shown before = SHOWN.value_or(Shown{{}, {}, {}, now});
        SHOWN = taken;
        for (size_t i = 0; i < N; i++) d[i] = taken.total[i] - before.total[i];
        for (size_t i = 0; i < KINDS; i++) ds[i] = taken.sums[i] - before.sums[i];
        for (size_t i = 0; i < KINDS; i++) dc[i] = taken.counts[i] - before.counts[i];
        secs = double(now > before.at ? now - before.at : 0) / 1e3;
    }
    say(static_cast<ID3D12Device*>(host->device), d, ds, dc, std::format("last {:.0f} s", secs));
}

// shortcut: the side is not made at exit when no call made it before (it
// would collect nothing); the device asked is the host's.
void at_exit(void*) {
    if (vicious_gpu_host_present() == 0) return;
    if (Side* s = MADE.load(std::memory_order_acquire)) s->collect();
    uint64_t total[N];
    uint64_t sums[KINDS];
    uint64_t counts[KINDS];
    for (size_t i = 0; i < N; i++) total[i] = TOTAL[i].load(RELAXED);
    for (size_t i = 0; i < KINDS; i++) sums[i] = SUM_US[i].load(RELAXED);
    for (size_t i = 0; i < KINDS; i++) counts[i] = COUNT[i].load(RELAXED);
    say(static_cast<ID3D12Device*>(vicious_gpu_host_device()), total, sums, counts,
        "summary since start (at exit)");
}

D3D12_RESOURCE_BARRIER transition(ID3D12Resource* resource, D3D12_RESOURCE_STATES before,
                                  D3D12_RESOURCE_STATES after) {
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
    b.Transition.pResource = resource;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = before;
    b.Transition.StateAfter = after;
    return b;
}

}  // namespace

// The queue the swap chain is made on: the present queue with
// `VICIOUS_PRESENT_QUEUE=1` and part `present`, else the graphics queue (a
// new reference).
ID3D12CommandQueue* swap_chain_queue(const vicious_gpu_presentq_host* host) {
    if (mode() == Mode::Live && parts().first) {
        if (Side* s = side(host); s && s->queues[PQ]) {
            logf(Level::Info, TARGET,
                 "present queue (VICIOUS_PRESENT_QUEUE=1): the swap chain is made on the present queue");
            s->queues[PQ]->AddRef();
            return s->queues[PQ];
        }
    }
    auto* main = static_cast<ID3D12CommandQueue*>(host->queues[GRAPHICS]);
    main->AddRef();
    return main;
}

// A title frame comes to be presented (`Host::present`'s start).
void title_frame(const vicious_gpu_presentq_host* host) {
    if (mode() == Mode::Off) return;
    add(C_FRAMES, 1);
    if (Side* s = side(host)) {
        s->collect();
        line_due(host);
    }
}

// Before a list of ours on the graphics queue writes a swap chain buffer or
// frame generation's inputs: the graphics queue goes behind the last present
// (live), or is bookkept as if (verify).
void behind(const vicious_gpu_presentq_host* host) {
    if (!present_on()) return;
    Side* s = side(host);
    if (!s) return;
    const uint64_t done = s->done_sent.load(RELAXED);
    if (s->main_waited.load(RELAXED) >= done) return;
    if (live_present(*s)) {
        auto* main = static_cast<ID3D12CommandQueue*>(host->queues[GRAPHICS]);
        const std::optional<uint32_t> slot = s->slot();
        if (slot) s->stamp_alone(host, MAIN, 2 * *slot);
        wait(main, s->done, done, s->done_sent.load(RELAXED), "the graphics queue behind the last present");
        if (slot && s->stamp_alone(host, MAIN, 2 * *slot + 1)) {
            const uint64_t value = locked(s->ticks_lock[MAIN], s->ticks_sent[MAIN]);
            s->expect(K_MAIN_BEHIND, *slot, MAIN, value);
        }
    }
    uint64_t waited = s->main_waited.load(RELAXED);
    while (waited < done && !s->main_waited.compare_exchange_weak(waited, done, RELAXED)) {
    }
}

// A swap chain buffer was taken to be written by a list of ours on the
// graphics queue (checked: the queue is behind the last present).
void back_buffer_written(const vicious_gpu_presentq_host* host) {
    if (!present_on()) return;
    Side* s = side(host);
    if (!s) return;
    if (mode() != Mode::Report && s->main_waited.load(RELAXED) < s->done_sent.load(RELAXED))
        broke(Z_WRITE_UNWAITED, "a swap chain buffer written with the graphics queue not behind the last present");
    s->writing.store(true, RELAXED);
}

// The state a list of ours leaves a swap chain buffer (or a texture moved
// between queues) in at the hand-over: must be the present / common state.
void handed(D3D12_RESOURCE_STATES state) {
    if ((mode() == Mode::Verify || mode() == Mode::Live) && state != D3D12_RESOURCE_STATE_COMMON)
        broke(Z_NOT_COMMON, std::format("handed over in state {:#x}, not common", uint32_t(state)));
}

// The list that writes the buffer was sent.
void back_buffer_sent(const vicious_gpu_presentq_host* host) {
    if (Side* s = side(host)) s->writing.store(false, RELAXED);
}

// Right before the swap chain's `Present`: the main queue's timestamp; live,
// the present queue goes behind everything sent to the graphics queue so far
// (the frame's last list is the copy into the buffer), with its own
// timestamp.
void before_present(const vicious_gpu_presentq_host* host) {
    if (!present_on()) return;
    Side* s = side(host);
    if (!s) return;
    add(C_PRESENTS, 1);
    if (mode() != Mode::Report) {
        if (s->writing.load(RELAXED)) broke(Z_PRESENT_EARLY, "a present before the list that writes its buffer was sent");
        // The buffer leaves the graphics queue in the present (common) state:
        // every path that writes it ends there (`Host::present`,
        // dlssfg.cpp); a path that did not would leave `writing` set.
    }
    const std::optional<uint32_t> main_slot = s->slot();
    if (main_slot) s->stamp_alone(host, MAIN, 2 * *main_slot);
    std::optional<uint32_t> pq_slot;
    if (live_present(*s)) {
        auto* main = static_cast<ID3D12CommandQueue*>(host->queues[GRAPHICS]);
        uint64_t value = 0;
        {
            std::lock_guard held(s->hand_lock);
            s->hand_sent += 1;
            if (const HRESULT hr = main->Signal(s->hand, s->hand_sent); FAILED(hr))
                fail(std::format("present queue: the hand fence could not be signalled ({})", error_text(hr)));
            value = s->hand_sent;
        }
        if (ID3D12CommandQueue* pq = s->queues[PQ]) {
            wait(pq, s->hand, value, value, "the present queue behind the frame's last list");
            pq_slot = s->slot();
            if (pq_slot) s->stamp_alone(host, PQ, 2 * *pq_slot);
        }
    }
    if (s->stamps) {
        std::lock_guard held(s->stamps->present_lock);
        s->stamps->present = {main_slot, pq_slot};
    }
}

// Right after the swap chain's `Present`: the timestamps behind it (where
// frame generation blocks the presenting queue, they run once it has
// finished); live, the present queue's fence behind it.
void after_present(const vicious_gpu_presentq_host* host) {
    if (!present_on()) return;
    Side* s = side(host);
    if (!s) return;
    std::pair<std::optional<uint32_t>, std::optional<uint32_t>> taken;
    if (s->stamps) {
        std::lock_guard held(s->stamps->present_lock);
        taken = std::exchange(s->stamps->present, {});
    }
    const auto [main_slot, pq_slot] = taken;
    if (main_slot && s->stamp_alone(host, MAIN, 2 * *main_slot + 1)) {
        const uint64_t value = locked(s->ticks_lock[MAIN], s->ticks_sent[MAIN]);
        s->expect(K_MAIN_PRESENT, *main_slot, MAIN, value);
    }
    if (live_present(*s)) {
        if (pq_slot && s->stamp_alone(host, PQ, 2 * *pq_slot + 1)) {
            const uint64_t value = locked(s->ticks_lock[PQ], s->ticks_sent[PQ]);
            s->expect(K_PQ_PRESENT, *pq_slot, PQ, value);
        }
        if (ID3D12CommandQueue* pq = s->queues[PQ]) {
            const uint64_t value = s->done_sent.load(RELAXED) + 1;
            if (const HRESULT hr = pq->Signal(s->done, value); FAILED(hr))
                fail(std::format("present queue: its fence could not be signalled ({})", error_text(hr)));
            s->done_sent.store(value, RELAXED);
        }
    } else if (mode() == Mode::Verify) {
        // As if signalled on the present queue.
        s->done_sent.fetch_add(1, RELAXED);
    }
}

// Before the swap chain's buffers are made again: the present queue has run
// every present (live; bounded, a removed device never signals).
void idle(const vicious_gpu_presentq_host* host) {
    Side* s = side(host);
    if (!s || !live_present(*s)) return;
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    const uint64_t want = s->done_sent.load(RELAXED);
    while (s->done->GetCompletedValue() < want && std::chrono::steady_clock::now() < until)
        std::this_thread::sleep_for(std::chrono::microseconds(200));
}

// DLSS-G's status at a present (0 fine).
void fg_status(uint32_t status) {
    if (mode() != Mode::Off && status != 0) add(C_FG_NOT_OK, 1);
}

// `rt`: `builds` structure builds recorded into a title list.
void rt_builds(size_t builds) {
    if (own_on()) {
        add(C_RT_BUILDS, uint64_t(builds));
        add(C_RT_LISTS, 1);
    }
}

// Before a list of the layer's own (`kind`) is recorded into: its first
// timestamp, and the pair's slot.
std::optional<uint32_t> own_begin(const vicious_gpu_presentq_host* host, ID3D12GraphicsCommandList* list,
                                  uint32_t kind) {
    if (!own_on() || kind >= OWN_KINDS) return std::nullopt;
    add(OWN_COUNTER[kind], 1);
    Side* s = side(host);
    if (!s) return std::nullopt;
    const std::optional<uint32_t> slot = s->slot();
    if (!slot) return std::nullopt;
    s->stamp(list, 2 * *slot);
    return slot;
}

// Before the list's close: its last timestamp.
void own_end(const vicious_gpu_presentq_host* host, ID3D12GraphicsCommandList* list, std::optional<uint32_t> slot) {
    if (!slot) return;
    if (Side* s = side(host)) s->stamp(list, 2 * *slot + 1);
}

// The list went to the graphics queue (or, `moved`, to the own queue).
void own_sent(const vicious_gpu_presentq_host* host, std::optional<uint32_t> slot, uint32_t kind, bool moved) {
    if (!slot || kind >= OWN_KINDS) return;
    Side* s = side(host);
    if (!s) return;
    const size_t q = moved ? OQ : MAIN;
    const uint64_t value = s->tick(host, q);
    s->expect(OWN_KIND[kind], *slot, q, value);
}

// Whether the texture events' uploads of a drain whose every texture is
// filled for the first time go to the own queue (live, part own).
bool own_moves(const vicious_gpu_presentq_host* host) {
    if (mode() != Mode::Live || !parts().second) return false;
    Side* s = side(host);
    return s && s->queues[OQ];
}

// Sends `list` (closed; the drain's uploads, every texture left in the
// common state) to the own queue; the graphics and compute queues go behind
// it, and a list of ours on the graphics queue moves `textures` from common
// to `read`. `refilled`: a texture of the list was readable before (must not
// be: counted, and the list runs on the graphics queue, followed by the same
// list of ours). Only called where `own_moves`.
void own_send(const vicious_gpu_presentq_host* host, ID3D12GraphicsCommandList* list,
              std::span<ID3D12Resource* const> textures, D3D12_RESOURCE_STATES read, bool refilled) {
    auto* main = static_cast<ID3D12CommandQueue*>(host->queues[GRAPHICS]);
    std::vector<D3D12_RESOURCE_BARRIER> barriers;
    barriers.reserve(textures.size());
    for (ID3D12Resource* t : textures) barriers.push_back(transition(t, D3D12_RESOURCE_STATE_COMMON, read));
    const auto settle = [&](Side& s) {
        // The textures from common (the hand-over) to the state they rest in.
        if (!barriers.empty() && !s.tiny_list(host, MAIN, [&](ID3D12GraphicsCommandList* l) {
                // An open list of ours; the textures are in the common state
                // once the list before it on the queue has run.
                l->ResourceBarrier(UINT(barriers.size()), barriers.data());
            }))
            fail("present queue: the textures uploaded could not be given their state on the graphics queue");
    };
    Side* s = side(host);
    if (!s || refilled) {
        if (refilled)
            broke(Z_LAYER_BEFORE_INPUT,
                  "uploads into a texture readable before were to go to the own queue; sent on the graphics queue");
        // A closed list and our queue.
        ID3D12CommandList* lists[1] = {list};
        main->ExecuteCommandLists(1, lists);
        if (s) settle(*s);
        return;
    }
    ID3D12CommandQueue* oq = s->queues[OQ];
    // (Not reached: `own_moves` asked for the queue.)
    if (!oq) fail("present queue: no own queue for a list made for it");
    uint64_t value = 0;
    {
        std::lock_guard held(s->own_lock);
        // A closed list and our queue and fence.
        ID3D12CommandList* lists[1] = {list};
        oq->ExecuteCommandLists(1, lists);
        if (const HRESULT hr = oq->Signal(s->own, s->own_sent + 1); FAILED(hr))
            fail(std::format("present queue: the own queue's list could not be sent ({})", error_text(hr)));
        s->own_sent += 1;
        value = s->own_sent;
    }
    wait(main, s->own, value, value, "the graphics queue behind the own queue");
    uint64_t waited = s->own_waited.load(RELAXED);
    while (waited < value && !s->own_waited.compare_exchange_weak(waited, value, RELAXED)) {
    }
    wait(static_cast<ID3D12CommandQueue*>(host->queues[COMPUTE]), s->own, value, value,
         "the compute queue behind the own queue");
    handed(D3D12_RESOURCE_STATE_COMMON);
    settle(*s);
}

// A title submission's lists go to host queue `queue`: on the graphics queue
// every list of the own queue must be waited for (live).
void title_send(const vicious_gpu_presentq_host* host, size_t queue) {
    if (mode() != Mode::Live || queue != GRAPHICS || !parts().second) return;
    Side* s = side(host);
    if (!s) return;
    const uint64_t sent = locked(s->own_lock, s->own_sent);
    if (s->own_waited.load(RELAXED) < sent)
        broke(Z_TITLE_BEFORE_LAYER, "a title submission sent with a list of the own queue not waited for");
}

}  // namespace vicious::gpu::host::presentq

using namespace vicious::gpu::host;

namespace {

std::optional<uint32_t> slot_of(int64_t slot) {
    if (slot < 0) return std::nullopt;
    return uint32_t(slot);
}

}  // namespace

extern "C" {

void vicious_gpu_presentq_title_frame(const vicious_gpu_presentq_host* host) { presentq::title_frame(host); }
void vicious_gpu_presentq_behind(const vicious_gpu_presentq_host* host) { presentq::behind(host); }
void vicious_gpu_presentq_back_buffer_written(const vicious_gpu_presentq_host* host) {
    presentq::back_buffer_written(host);
}
void vicious_gpu_presentq_handed(int32_t state) { presentq::handed(D3D12_RESOURCE_STATES(state)); }
void vicious_gpu_presentq_back_buffer_sent(const vicious_gpu_presentq_host* host) { presentq::back_buffer_sent(host); }
void vicious_gpu_presentq_before_present(const vicious_gpu_presentq_host* host) { presentq::before_present(host); }
void vicious_gpu_presentq_after_present(const vicious_gpu_presentq_host* host) { presentq::after_present(host); }
void vicious_gpu_presentq_idle(const vicious_gpu_presentq_host* host) { presentq::idle(host); }
void vicious_gpu_presentq_fg_status(uint32_t status) { presentq::fg_status(status); }
void vicious_gpu_presentq_rt_builds(size_t builds) { presentq::rt_builds(builds); }

int64_t vicious_gpu_presentq_own_begin(const vicious_gpu_presentq_host* host, void* list, uint32_t kind) {
    const auto slot = presentq::own_begin(host, static_cast<ID3D12GraphicsCommandList*>(list), kind);
    return slot ? int64_t(*slot) : -1;
}

void vicious_gpu_presentq_own_end(const vicious_gpu_presentq_host* host, void* list, int64_t slot) {
    presentq::own_end(host, static_cast<ID3D12GraphicsCommandList*>(list), slot_of(slot));
}

void vicious_gpu_presentq_own_sent(const vicious_gpu_presentq_host* host, int64_t slot, uint32_t kind, int32_t moved) {
    presentq::own_sent(host, slot_of(slot), kind, moved != 0);
}

int32_t vicious_gpu_presentq_own_moves(const vicious_gpu_presentq_host* host) {
    return presentq::own_moves(host) ? 1 : 0;
}

void vicious_gpu_presentq_own_send(const vicious_gpu_presentq_host* host, void* list, void* const* textures, size_t n,
                                   int32_t read, int32_t refilled) {
    presentq::own_send(host, static_cast<ID3D12GraphicsCommandList*>(list),
                       std::span<ID3D12Resource* const>(reinterpret_cast<ID3D12Resource* const*>(textures), n),
                       D3D12_RESOURCE_STATES(read), refilled != 0);
}

void vicious_gpu_presentq_title_send(const vicious_gpu_presentq_host* host, size_t queue) {
    presentq::title_send(host, queue);
}

void* vicious_gpu_presentq_swap_chain_queue(const vicious_gpu_presentq_host* host) {
    return presentq::swap_chain_queue(host);
}

}  // extern "C"

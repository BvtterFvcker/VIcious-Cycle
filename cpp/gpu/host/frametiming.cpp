// `VICIOUS_FRAME_TIMING=1` (off by default): a line a real frame (each frame
// the upscaler ran for), from card timestamps right before and after the
// upscaler's call on the caller's list:
//
// - render: the card's time from the last upscale's end to this one's start
//   (the frame's work before the upscaler, and any time the card waited);
// - upscale: the upscaler's own time;
// - generated: the presenting queue held at the present that followed it
//   (frame generation blocks the queue the swap chain presents on until its
//   work has run), from the present queue's timestamps (presentq.cpp, which
//   the switch puts in its `report` mode when VICIOUS_PRESENT_QUEUE is not
//   set); "not stamped" where no present's pair came after it;
// - the card busy, read from NVAPI once a second (the graphics engine and
//   the memory controller, the first NVIDIA card).
//
// The upscale pairs are resolved into a read-back ring by the caller's list
// and read 8 presents later; a pair whose list never ran (its values older
// than the last pair read) is left out. Both pairs are the graphics queue's
// clock. The lines go to the log; nothing is written at the exit.
#include "gpu/host/frametiming.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <deque>
#include <format>
#include <mutex>
#include <thread>

#include "bridge/gpupresent.h"
#include "gpu/host/host.h"

namespace vicious::gpu::host::frametiming {

namespace {

constexpr std::string_view FRAME_TARGET = "vicious_gpu::frametiming";
constexpr auto RELAXED = std::memory_order_relaxed;

// Upscale pairs in the ring, and the presents after which a pair is read.
constexpr uint32_t RING = 64;
constexpr uint64_t READ_AFTER = 8;
// The presents after which an upscale with no present pair after it is said
// without one.
constexpr uint64_t HELD_WAIT = 24;
// Present pairs kept to match.
constexpr size_t HELD_KEPT = 64;

struct Stamps {
    Com<ID3D12QueryHeap> heap;
    Com<ID3D12Resource> back;
    const uint64_t* at = nullptr;
};

// A pair taken: the presents counted when it was taken.
struct Taken {
    uint64_t presents = 0;
    bool open = false;
};

// An upscale read back, waiting for its present.
struct Upscale {
    uint64_t begin, end, presents;
    double render_ms;
};

struct State {
    std::unique_ptr<Stamps> stamps;
    bool tried = false;
    std::array<Taken, RING> taken{};
    uint32_t next = 0;
    uint64_t presents = 0;
    uint64_t frequency = 0;
    // The last upscale read: its end (ticks), to measure the next one from
    // and to leave out stale pairs.
    uint64_t last_end = 0;
    std::deque<Upscale> waiting;
    std::deque<std::pair<uint64_t, uint64_t>> held;
    uint64_t held_frequency = 0;
    uint64_t real_frames = 0;
};

std::mutex& LOCK = *new std::mutex();
State& STATE = *new State();

// The card busy, percent (graphics engine, memory controller); -1 not read.
std::atomic<int32_t> BUSY_GRAPHICS{-1}, BUSY_MEMORY{-1};

// NVAPI's functions, by their numbers for nvapi_QueryInterface.
constexpr uint32_t ENUM_PHYSICAL_GPUS = 0xE5AC'921F;
constexpr uint32_t DYNAMIC_PSTATES_INFO_EX = 0x60DE'D2ED;

// NV_GPU_DYNAMIC_PSTATES_INFO_EX (version 1).
struct Pstates {
    uint32_t version;
    uint32_t flags;
    struct {
        uint32_t present;
        uint32_t percentage;
    } utilization[8];
};
static_assert(sizeof(Pstates) == 72);

// The card busy once a second, on a thread of its own.
void busy_thread() {
    SetThreadDescription(GetCurrentThread(), L"vicious-card-busy");
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    std::string why;
    const auto sink = [](void* ctx, const uint8_t* text, size_t len) {
        static_cast<std::string*>(ctx)->assign(reinterpret_cast<const char*>(text), len);
    };
    using Query = void* (*)(uint32_t);
    const auto query = reinterpret_cast<Query>(vicious_gpu_reflex_interface(sink, &why));
    using Enum = int32_t (*)(void* handles[64], uint32_t* count);
    using Info = int32_t (*)(void* gpu, Pstates* info);
    const auto enumerate = query ? reinterpret_cast<Enum>(query(ENUM_PHYSICAL_GPUS)) : nullptr;
    const auto info = query ? reinterpret_cast<Info>(query(DYNAMIC_PSTATES_INFO_EX)) : nullptr;
    void* gpus[64] = {};
    uint32_t count = 0;
    if (!enumerate || !info || enumerate(gpus, &count) != 0 || count == 0) {
        logf(Level::Info, FRAME_TARGET, "frame timing: no card busy figure ({})",
             !query ? why : !enumerate || !info ? std::string("NVAPI lacks the functions") : std::string("no NVIDIA card"));
        return;
    }
    for (;;) {
        Pstates p{};
        p.version = uint32_t(sizeof(Pstates)) | (1u << 16);
        // The first card's handle; the struct as NVAPI's header gives it.
        if (info(gpus[0], &p) == 0) {
            BUSY_GRAPHICS.store(p.utilization[0].present & 1 ? int32_t(p.utilization[0].percentage) : -1, RELAXED);
            BUSY_MEMORY.store(p.utilization[1].present & 1 ? int32_t(p.utilization[1].percentage) : -1, RELAXED);
        }
        Sleep(1000);
    }
}

std::string busy_text() {
    const int32_t g = BUSY_GRAPHICS.load(RELAXED), m = BUSY_MEMORY.load(RELAXED);
    if (g < 0) return "card busy not read";
    return m < 0 ? std::format("card busy {}%", g) : std::format("card busy {}% (memory controller {}%)", g, m);
}

std::unique_ptr<Stamps> make(ID3D12Device* device) {
    auto s = std::make_unique<Stamps>();
    const D3D12_QUERY_HEAP_DESC heap{D3D12_QUERY_HEAP_TYPE_TIMESTAMP, 2 * RING, 0};
    D3D12_HEAP_PROPERTIES readback{};
    readback.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = uint64_t(2 * RING) * 8;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.SampleDesc = {1, 0};
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    HRESULT hr = device->CreateQueryHeap(&heap, IID_PPV_ARGS(s->heap.put()));
    if (SUCCEEDED(hr))
        hr = device->CreateCommittedResource(&readback, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST,
                                             nullptr, IID_PPV_ARGS(s->back.put()));
    void* at = nullptr;
    // A read-back buffer may stay mapped.
    if (SUCCEEDED(hr) && s->back) hr = s->back->Map(0, nullptr, &at);
    if (FAILED(hr) || !at) {
        logf(Level::Warn, FRAME_TARGET, "frame timing: no timestamps; no lines error={}", error_text(hr));
        return nullptr;
    }
    vicious_gpu_hostmem_committed(11, &readback, s->back.get());  // Pool::Diagnostics
    s->at = static_cast<const uint64_t*>(at);
    return s;
}

double ms(uint64_t ticks, uint64_t frequency) { return double(ticks) * 1e3 / double(std::max<uint64_t>(frequency, 1)); }

// The real frames whose present pair has come (or that waited long enough).
void say_ready(State& s) {
    while (!s.waiting.empty()) {
        const Upscale& u = s.waiting.front();
        // The first present pair that began after the upscale's end.
        const auto after = std::find_if(s.held.begin(), s.held.end(), [&](const auto& h) { return h.first >= u.end; });
        if (after == s.held.end() && s.presents < u.presents + HELD_WAIT) break;
        s.real_frames += 1;
        const std::string generated =
            after == s.held.end() ? std::string("not stamped")
                                  : std::format("{:.3f} ms", ms(after->second - after->first, s.held_frequency));
        logf(Level::Info, FRAME_TARGET, "real frame {}: render {:.3f} ms, upscale {:.3f} ms, generated {}; {}",
             s.real_frames, u.render_ms, ms(u.end - u.begin, s.frequency), generated, busy_text());
        if (after != s.held.end()) s.held.erase(s.held.begin(), after + 1);
        s.waiting.pop_front();
    }
}

}  // namespace

bool on() {
    static const bool ON = [] {
        std::string v = env("VICIOUS_FRAME_TIMING");
        std::erase_if(v, [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; });
        const bool on = v == "1";
        if (on)
            logf(Level::Info, FRAME_TARGET,
                 "frame timing (VICIOUS_FRAME_TIMING=1): a line a real frame: render (the card's time from the last "
                 "upscale to this one), upscale, generated (the presenting queue held at the present after it), the "
                 "card busy read once a second");
        return on;
    }();
    return ON;
}

std::optional<uint32_t> upscale_begin(ID3D12GraphicsCommandList* list) {
    if (!on() || !list) return std::nullopt;
    std::lock_guard held(LOCK);
    State& s = STATE;
    if (!s.tried) {
        s.tried = true;
        Com<ID3D12Device> device;
        if (SUCCEEDED(list->GetDevice(IID_PPV_ARGS(device.put())))) s.stamps = make(device.get());
        if (const Host* h = host())
            if (const auto clock = h->queue_clock(queues::GRAPHICS)) s.frequency = clock->second;
        try {
            std::thread(busy_thread).detach();
        } catch (...) {
        }
    }
    if (!s.stamps || s.frequency == 0) return std::nullopt;
    const uint32_t slot = s.next;
    // A slot still open (its list not yet read) is not taken again.
    if (s.taken[slot].open) return std::nullopt;
    s.next = (s.next + 1) % RING;
    s.taken[slot] = Taken{s.presents, true};
    // An open list; our heap, the index inside it.
    list->EndQuery(s.stamps->heap.get(), D3D12_QUERY_TYPE_TIMESTAMP, 2 * slot);
    return slot;
}

void upscale_end(ID3D12GraphicsCommandList* list, uint32_t slot) {
    std::lock_guard held(LOCK);
    State& s = STATE;
    if (!s.stamps || slot >= RING) return;
    // An open list; our heap and buffer, the indexes inside them.
    list->EndQuery(s.stamps->heap.get(), D3D12_QUERY_TYPE_TIMESTAMP, 2 * slot + 1);
    list->ResolveQueryData(s.stamps->heap.get(), D3D12_QUERY_TYPE_TIMESTAMP, 2 * slot, 2, s.stamps->back.get(),
                           uint64_t(slot) * 16);
}

void present_held(uint64_t begin, uint64_t end, uint64_t frequency) {
    if (!on()) return;
    std::lock_guard held(LOCK);
    State& s = STATE;
    s.held_frequency = frequency;
    s.held.emplace_back(begin, end);
    while (s.held.size() > HELD_KEPT) s.held.pop_front();
}

void frame() {
    if (!on()) return;
    std::lock_guard held(LOCK);
    State& s = STATE;
    s.presents += 1;
    if (!s.stamps) return;
    // The slots in the order taken, from the oldest.
    for (uint32_t k = 0; k < RING; k++) {
        const uint32_t slot = (s.next + k) % RING;
        Taken& t = s.taken[slot];
        if (!t.open || s.presents < t.presents + READ_AFTER) continue;
        t.open = false;
        const uint64_t a = s.stamps->at[2 * size_t(slot)], b = s.stamps->at[2 * size_t(slot) + 1];
        // A pair whose list did not run reads values older than the last.
        if (b < a || b - a >= s.frequency || a <= s.last_end) continue;
        const double render = s.last_end != 0 && a - s.last_end < 10 * s.frequency ? ms(a - s.last_end, s.frequency) : 0.0;
        s.last_end = b;
        s.waiting.push_back(Upscale{a, b, s.presents, render});
    }
    say_ready(s);
}

}  // namespace vicious::gpu::host::frametiming

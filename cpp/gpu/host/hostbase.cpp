// The host GPU's shared state and small helpers: the retired objects, the copy queue's lists and counts, the
// clocks, the noted objects, the trail said at a device removal, the card
// clock, the failure path and the making of the device.
#include "gpu/host/host.h"
#include "gpu/host/sendgather.h"
#include "gpu/host/zeroprobe.h"

#include <psapi.h>
#include <tlhelp32.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <condition_variable>
#include <deque>
#include <map>
#include <numeric>
#include <set>
#include <thread>
#include <unordered_map>

#include "bridge/gpupresent.h"
#include "core/pc.h"
#include "core/text.h"

namespace vicious::gpu::descriptor {
std::pair<uint64_t, uint64_t> stage_list_watermark();
}  // namespace vicious::gpu::descriptor

namespace vicious::gpu::host {

// ---- retired objects and the submission counts ----

// What waits for a submission, in sixteen lines by thread, each with a lock of
// its own: some thousands of objects a frame are let go by every thread that
// records, and none of them waits for another, nor for the landing thread that
// takes the finished ones out. A number each keeps the order they came in.
template <typename T>
class Lanes {
public:
    void add(uint64_t stamp, T value) {
        Lane& lane = lanes_[mine()];
        std::lock_guard g(lane.lock);
        lane.waiting.push_back({stamp, next_.fetch_add(1, std::memory_order_relaxed), std::move(value)});
    }
    // Those whose submission is up to `finished`, in order, behind `done`.
    void take(uint64_t finished, std::vector<std::pair<uint64_t, T>>& done) {
        std::vector<Entry> due;
        for (Lane& lane : lanes_) {
            std::lock_guard g(lane.lock);
            std::vector<Entry>& waiting = lane.waiting;
            size_t left = 0;
            for (size_t i = 0; i < waiting.size(); ++i) {
                if (waiting[i].stamp <= finished) {
                    due.push_back(std::move(waiting[i]));
                } else {
                    if (left != i) waiting[left] = std::move(waiting[i]);
                    ++left;
                }
            }
            waiting.erase(waiting.begin() + ptrdiff_t(left), waiting.end());
        }
        std::sort(due.begin(), due.end(), [](const Entry& a, const Entry& b) { return a.number < b.number; });
        done.reserve(done.size() + due.size());
        for (Entry& e : due) done.emplace_back(e.stamp, std::move(e.value));
    }
    size_t size() {
        size_t n = 0;
        for (Lane& lane : lanes_) {
            std::lock_guard g(lane.lock);
            n += lane.waiting.size();
        }
        return n;
    }

private:
    static constexpr size_t LANES = 16;
    struct Entry {
        uint64_t stamp, number;
        T value;
    };
    struct alignas(64) Lane {
        std::mutex lock;
        std::vector<Entry> waiting;
    };
    static size_t mine() {
        static std::atomic<uint32_t> threads{0};
        thread_local const size_t lane = threads.fetch_add(1, std::memory_order_relaxed) % LANES;
        return lane;
    }
    std::array<Lane, LANES> lanes_;
    alignas(64) std::atomic<uint64_t> next_{0};
};
static Lanes<Retired> RETIRED;
// Host resources (a reference each) that wait for a submission: most of what
// is let go, some thousands a frame, so kept as plain pointers.
static Lanes<ID3D12Resource*> RETIRED_RESOURCES;
std::atomic<uint64_t> STARTED{0};
std::atomic<uint64_t> FINISHED{0};

Locked<std::vector<SmallList>> SMALL_LISTS;
Locked<std::vector<CopyList>> COPY_LISTS;

void keep_small(uint64_t number, Small sent, std::vector<ShadowRef> held) {
    sent.lease.closed();
    SMALL_LISTS.lock()->push_back(SmallList{number, std::move(sent.lease), std::move(sent.list), std::move(held)});
}

void keep_copy(uint64_t number, Small copy) {
    copy.lease.closed();
    COPY_LISTS.lock()->push_back(CopyList{number, std::move(copy.lease), std::move(copy.list)});
}

#ifdef VICIOUS_DIAGNOSTICS
std::atomic<uint64_t> COPY_COUNTS[2 * COPY_CLASSES + 1] = {};
#endif

// ---- the buffer copies' runs ----

namespace {

// Disjoint ranges [from, to) of one buffer by their start, those that touch
// joined.
struct Spans {
    std::map<uint64_t, uint64_t> at;

    // Whether one range holds all of [from, to).
    bool covers(uint64_t from, uint64_t to) const {
        auto it = at.upper_bound(from);
        if (it == at.begin()) return false;
        --it;
        return it->second >= to;
    }

    // Whether a range shares a byte with [from, to).
    bool meets(uint64_t from, uint64_t to) const {
        auto it = at.lower_bound(to);
        if (it == at.begin()) return false;
        --it;
        return it->second > from;
    }

    void add(uint64_t from, uint64_t to) {
        auto it = at.upper_bound(from);
        if (it != at.begin()) {
            auto before = std::prev(it);
            if (before->second >= from) {
                from = before->first;
                to = std::max(to, before->second);
            }
        }
        for (auto in = at.lower_bound(from); in != at.end() && in->first <= to;) {
            to = std::max(to, in->second);
            in = at.erase(in);
        }
        at[from] = to;
    }
};

}  // namespace

std::vector<std::vector<size_t>> copy_runs(std::span<const std::tuple<size_t, uint64_t, uint64_t>> copies) {
    // Nearly always no byte is written twice: one run of all of them, in order.
    thread_local std::vector<std::tuple<size_t, uint64_t, uint64_t>> sorted;
    sorted.assign(copies.begin(), copies.end());
    std::sort(sorted.begin(), sorted.end());
    const bool apart = std::adjacent_find(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) {
                           return std::get<0>(a) == std::get<0>(b) && std::get<1>(a) + std::get<2>(a) > std::get<1>(b);
                       }) == sorted.end();
    if (apart) {
        std::vector<std::vector<size_t>> all(1);
        all[0].resize(copies.size());
        std::iota(all[0].begin(), all[0].end(), size_t(0));
        return all;
    }
    std::unordered_map<size_t, Spans> later;
    std::vector<bool> kept(copies.size(), false);
    for (size_t i = copies.size(); i-- > 0;) {
        const auto& [to, at, len] = copies[i];
        Spans& spans = later[to];
        if (!spans.covers(at, at + len)) {
            kept[i] = true;
            spans.add(at, at + len);
        }
    }
    std::vector<std::vector<size_t>> runs;
    std::unordered_map<size_t, Spans> run;
    for (size_t i = 0; i < copies.size(); i++) {
        if (!kept[i]) continue;
        const auto& [to, at, len] = copies[i];
        auto found = run.find(to);
        if (runs.empty() || (found != run.end() && found->second.meets(at, at + len))) {
            runs.emplace_back();
            run.clear();
        }
        run[to].add(at, at + len);
        runs.back().push_back(i);
    }
    return runs;
}

void copy_line([[maybe_unused]] double frames) {
#ifdef VICIOUS_DIAGNOSTICS
    // The upload copy queue's own line beside this one (staging).
    vicious_gpu_upload_queue_line(frames);
    uint64_t c[2 * COPY_CLASSES + 1];
    bool any = false;
    for (size_t i = 0; i < std::size(c); i++) {
        c[i] = COPY_COUNTS[i].exchange(0, std::memory_order_relaxed);
        any |= c[i] != 0;
    }
    if (!any) return;
    auto n = [&](uint64_t v) { return double(v) / frames; };
    auto mb = [&](uint64_t v) { return double(v) / 1e6 / frames; };
    auto count = [&](CopyClass k) { return n(c[2 * size_t(k)]); };
    auto bytes = [&](CopyClass k) { return mb(c[2 * size_t(k) + 1]); };
    logf(Level::Debug, TARGET,
         "buffer copies per frame: sent (MB) of the fed graphics heap {:.1f} ({:.2f}), of buffer objects {:.1f} "
         "({:.2f}), of taken buffers {:.1f} ({:.2f}), of pieces {:.1f} ({:.2f}); {:.1f} lists",
         count(CopyClass::Heap), bytes(CopyClass::Heap), count(CopyClass::Object), bytes(CopyClass::Object),
         count(CopyClass::Taken), bytes(CopyClass::Taken), count(CopyClass::Pieces), bytes(CopyClass::Pieces),
         n(c[COPY_LIST_COUNT]));
#endif
}

// ---- clocks ----

namespace {

std::chrono::steady_clock::time_point epoch_ms() {
    static const auto at = std::chrono::steady_clock::now();
    return at;
}

std::chrono::steady_clock::time_point epoch_us() {
    static const auto at = std::chrono::steady_clock::now();
    return at;
}

}  // namespace

uint64_t now_ms() {
    const auto since = std::chrono::steady_clock::now() - epoch_ms();
    return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(since).count());
}

std::atomic<uint64_t> COARSE_MS{0};

void tick() { atomic_raise(COARSE_MS, now_ms()); }

uint64_t moment() {
    uint64_t ms = COARSE_MS.load(std::memory_order_relaxed);
    if (ms == 0) ms = now_ms();
    return (frame_now() << 32) | ((ms / 100) & 0xffffffffull);
}

uint64_t fresh_id() {
    static std::atomic<uint64_t> next{1};
    return next.fetch_add(1, std::memory_order_relaxed);
}

std::optional<uint64_t> available_physical_ram() {
    MEMORYSTATUSEX m{};
    m.dwLength = sizeof(m);
    if (!core::memory_status(&m)) return std::nullopt;
    return uint64_t(m.ullAvailPhys);
}

uint64_t ram_idle_ms(std::optional<uint64_t> avail_phys) {
    constexpr uint64_t GIB = uint64_t(1) << 30;
    // Memory Saver lets go sooner.
    const bool saver = vicious_gpu_memory_saver_enabled() != 0;
    const uint64_t normal_ms = saver ? 5000 : 10000;
    const uint64_t moderate_ms = saver ? 3000 : 5000;
    const uint64_t high_ms = 2000;
    if (!avail_phys) return normal_ms;
    if (*avail_phys < 2 * GIB) return high_ms;
    if (*avail_phys < 4 * GIB) return moderate_ms;
    return normal_ms;
}

uint32_t references(IUnknown* object) {
    object->AddRef();
    return uint32_t(object->Release());
}

void sweep() {
    tick();
    // Staged views, every few frames (descriptor::stage).
    descriptor::stage_sweep();
    static std::atomic<uint64_t> last_at{0};
    const uint64_t now = now_ms();
    uint64_t last = last_at.load(std::memory_order_relaxed);
    if (now < last + 1000 ||
        !last_at.compare_exchange_strong(last, now, std::memory_order_relaxed, std::memory_order_relaxed)) {
        return;
    }
    vicious_gpu_pipeline_save_lists_soon();
    mirror::shadow_let_go_idle();
}

uint64_t finished() { return FINISHED.load(std::memory_order_acquire); }

uint64_t started() { return STARTED.load(std::memory_order_acquire); }

// ---- noted host objects (VICIOUS_NOTE_BUFFERS) ----

namespace {

bool notes_on() {
    static const bool on = env("VICIOUS_NOTE_BUFFERS") == "1";
    return on;
}

// The key of Gone in an object's private data.
constexpr GUID GONE_KEY = {0x5d1c7a3e, 0x9b42, 0x4f0e, {0x8c, 0x61, 0x2a, 0x7d, 0xe3, 0xb9, 0x0f, 0x14}};
#ifdef VICIOUS_DIAGNOSTICS
// The key of shows's Gone in an object's private data.
constexpr GUID SHOWN_KEY = {0x5d1c7a3e, 0x9b42, 0x4f0e, {0x8c, 0x61, 0x2a, 0x7d, 0xe3, 0xb9, 0x0f, 0x16}};
// The key of LET_GO's Gone in a texture's private data.
constexpr GUID LET_GO_KEY = {0x5d1c7a3e, 0x9b42, 0x4f0e, {0x8c, 0x61, 0x2a, 0x7d, 0xe3, 0xb9, 0x0f, 0x15}};
// What the descriptor record's (shows) Gone is.
constexpr std::string_view SHOWS_WHAT = "an object a descriptor showed";
constexpr std::string_view LET_GO_WHAT = "a texture let go at a held slot's null";

// The host textures a freed slot's host slot showed when it was made null
// with the slot still held back from the title's pool, by the object's
// address with what was said of it, from that null until the host destroys
// the texture (Gone under LET_GO_KEY).
Locked<std::optional<FastMap<size_t, std::string>>> LET_GO;
std::atomic<size_t> LET_GO_N{0};
#endif

// What a noted host object was, logged when the host destroys the object:
// kept as private data of the object, which the host releases when it
// destroys it, after it gave back the object's memory. A minimal COM
// object: IUnknown alone.
class Gone final : public IUnknown {
public:
    Gone(std::string_view what, std::string shape, size_t object) : what_(what), shape_(std::move(shape)) {
#ifdef VICIOUS_DIAGNOSTICS
        object_ = object;
#else
        (void)object;
#endif
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        if (iid == __uuidof(IUnknown)) {
            AddRef();
            *out = static_cast<IUnknown*>(this);
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return refs_.fetch_add(1, std::memory_order_relaxed) + 1; }
    ULONG STDMETHODCALLTYPE Release() override {
        const uint32_t left = refs_.fetch_sub(1, std::memory_order_acq_rel) - 1;
        if (left == 0) {
            gone();
            delete this;
        }
        return left;
    }

    // Gives `object` a Gone that logs `what` and `shape` when the host
    // destroys it, under `key`: an object has one Gone for each key.
    static void attach_as(ID3D12Resource* object, const GUID& key, std::string_view what, std::string shape) {
        auto* gone = new Gone(what, std::move(shape), size_t(object));
        const HRESULT hr = object->SetPrivateDataInterface(key, gone);
        // The host took a reference of its own (or none, on failure).
        gone->Release();
        if (FAILED(hr)) {
            logf(Level::Warn, TARGET, "noted host objects: one takes no private data; its end is not said error={} what={}",
                 error_text(hr), debug_str(what));
        }
    }

private:
    void gone() {
#ifdef VICIOUS_DIAGNOSTICS
        if (what_ == SHOWS_WHAT) {
            vicious_gpu_shows_gone(object_, shape_.data(), shape_.size());
            return;
        }
#endif
        logf(Level::Debug, TARGET, "noted host objects: one gone, {} what={}", shape_, debug_str(what_));
#ifdef VICIOUS_DIAGNOSTICS
        if (what_ == LET_GO_WHAT) {
            auto let_go = LET_GO.lock();
            if (let_go->has_value()) {
                (*let_go)->erase(object_);
                LET_GO_N.store((*let_go)->size(), std::memory_order_relaxed);
            }
        }
#endif
    }

    std::atomic<uint32_t> refs_{1};
    std::string_view what_;
    std::string shape_;
#ifdef VICIOUS_DIAGNOSTICS
    // The object, as LET_GO has it.
    size_t object_ = 0;
#endif
};

void gone_attach(ID3D12Resource* object, std::string_view what, std::string shape) {
    Gone::attach_as(object, GONE_KEY, what, std::move(shape));
}

std::string texture_shape(const D3D12_RESOURCE_DESC& d) {
    return std::format("{}x{}x{} levels={} format={} flags={:#x}", d.Width, d.Height, d.DepthOrArraySize, d.MipLevels,
                       int32_t(d.Format), uint32_t(d.Flags));
}

}  // namespace

void note_buffer(std::string_view what, ID3D12Resource* buffer, uint64_t size) {
    if (size < (1u << 20) || !notes_on()) return;
    const uint64_t at = buffer->GetGPUVirtualAddress();
    logf(Level::Debug, TARGET, "noted host objects: a buffer made what={} size={} at={:#x}", debug_str(what), size, at);
    gone_attach(buffer, what, std::format("size={} at={:#x}", size, at));
}

void note_texture(std::string_view what, ID3D12Resource* texture) {
    if (!notes_on()) return;
    const Host* h = host();
    if (!h) return;
    const D3D12_RESOURCE_DESC desc = texture->GetDesc();
    const uint64_t size = h->device->GetResourceAllocationInfo(0, 1, &desc).SizeInBytes;
    if (size < (1u << 20)) return;
    const std::string shape = std::format("size={} {}", size, texture_shape(desc));
    logf(Level::Debug, TARGET, "noted host objects: a texture made, {} what={}", shape, debug_str(what));
    gone_attach(texture, what, shape);
}

#ifdef VICIOUS_DIAGNOSTICS
void watch_shown(ID3D12Resource* object, std::string shape) {
    Gone::attach_as(object, SHOWN_KEY, SHOWS_WHAT, std::move(shape));
}

void let_go_at_null(ID3D12Resource* texture, uint32_t slot, uint64_t handle, std::string_view showed,
                    const std::function<std::pair<size_t, std::vector<uint32_t>>()>& others) {
    // The walks of the heap a frame, and the lines since the start.
    constexpr uint64_t LET_GO_LOOKS = 8;
    constexpr uint64_t LET_GO_SAID = 4000;
    static Locked<std::pair<uint64_t, uint64_t>> looks_at(std::pair<uint64_t, uint64_t>{UINT64_MAX, 0});
    static std::atomic<uint64_t> said_n{0};
    const size_t raw = size_t(texture);
    const uint64_t frame = frame_now();
    // (The slot's reference and the caller's.)
    const uint32_t refs = references(texture);
    const uint32_t beside = refs > 2 ? refs - 2 : 0;
    const std::string shape = texture_shape(texture->GetDesc());
    std::string slots;
    if (beside == 0) {
        slots = "none looked for";
    } else {
        bool look;
        {
            auto looks = looks_at.lock();
            if (looks->first != frame) *looks = {frame, 0};
            looks->second += 1;
            look = looks->second <= LET_GO_LOOKS;
        }
        if (look) {
            auto [n, first] = others();
            slots = std::format("{} {}", n, debug_list(first));
        } else {
            slots = "not looked for (the frame's walks are spent)";
        }
    }
    const std::string said = std::format(
        "slot {} at {:#x}, frame {}, {}, object {:#x}; it showed {}; references beside the slot's {} (other slots of "
        "the heap, lists, staged views, the texture's owner); other slots that keep it: {}",
        slot, handle, frame, shape, raw, showed, beside, slots);
    bool first;
    {
        auto let_go = LET_GO.lock();
        if (!let_go->has_value()) let_go->emplace();
        first = (*let_go)->insert_or_assign(raw, said).second;
        LET_GO_N.store((*let_go)->size(), std::memory_order_relaxed);
    }
    if (said_n.fetch_add(1, std::memory_order_relaxed) < LET_GO_SAID) {
        logf(Level::Trace, TARGET, "freed view slots: a held slot's null lets go of a host texture{}: {}",
             first ? "" : " (let go by another such null before)", said);
    }
    if (first) {
        name(texture, [&] { return std::format("let go at null: slot {} frame {} {}", slot, frame, shape); });
        Gone::attach_as(texture, LET_GO_KEY, LET_GO_WHAT, said);
    }
}

void shown_after_let_go(ID3D12Resource* texture, uint32_t slot, std::string_view by) {
    if (LET_GO_N.load(std::memory_order_relaxed) == 0) return;
    static std::atomic<uint64_t> said_n{0};
    auto let_go = LET_GO.lock();
    if (!let_go->has_value()) return;
    auto found = (*let_go)->find(size_t(texture));
    if (found != (*let_go)->end() && said_n.fetch_add(1, std::memory_order_relaxed) < 400) {
        logf(Level::Debug, TARGET,
             "freed view slots: slot {} is made ({}) of a host texture a held slot's null let go of (frame {}): {}", slot,
             by, frame_now(), found->second);
    }
}
#endif

// ---- retire ----

namespace {

// What is let go in one go: retired objects and host resources, with the
// submission count each waited for.
struct Bag {
    std::vector<std::pair<uint64_t, Retired>> objects;
    std::vector<std::pair<uint64_t, ID3D12Resource*>> resources;
};

// The thread that drops the bags handed to it, in order, so that no drop holds
// up a thread that submits or records. Made at the first bag; never ended (it
// waits until the process exits).
class Dropper {
public:
    static Dropper& get() {
        static Dropper* dropper = new Dropper;
        return *dropper;
    }
    void add(Bag bag) {
        {
            std::lock_guard g(lock_);
            bags_.push_back(std::move(bag));
        }
        ready_.notify_one();
    }

private:
    Dropper() { std::thread([this] { run(); }).detach(); }
    void run() {
        SetThreadDescription(GetCurrentThread(), L"vicious bury");
        for (;;) {
            Bag bag;
            {
                std::unique_lock g(lock_);
                ready_.wait(g, [&] { return !bags_.empty(); });
                bag = std::move(bags_.front());
                bags_.pop_front();
            }
            drop(bag);
        }
    }
    // (D3D12 objects are free-threaded: their last release may run on any
    // thread.)
    static void drop(Bag& bag) {
        using namespace commands;
        if (hoststall_on()) {
            // VICIOUS_HOST_STALL: each release timed, the other objects as one.
            hoststall_set_role(C_REAPER);
            hoststall_reaper_slice();
            for (auto& [at, resource] : bag.resources) {
                const HostStallTimed timed = hoststall_begin(Kind::ReaperRelease, 0);
                resource->Release();
            }
            const HostStallTimed timed = hoststall_begin(Kind::InlineDrop, 0);
            bag.objects.clear();
            return;
        }
        for (auto& [at, resource] : bag.resources) resource->Release();
        bag.objects.clear();
    }
    std::mutex lock_;
    std::condition_variable ready_;
    std::deque<Bag> bags_;
};

// What waits for lists (retire_held_as), in the order of the stamps: the
// last list serial given when it was let go, its kind, the bytes it is counted
// at, when that was.
std::mutex g_retired_lists_lock;
using HeldSince = std::chrono::steady_clock::time_point;
std::deque<std::tuple<uint64_t, Retiring, uint64_t, Retired, HeldSince>> g_retired_lists;
// The longest any of them waited since the most was last said (behind the lock).
HeldSince::duration g_longest_wait{};
// The bytes that wait, by kind; and by kind as they stood each time they were
// the most so far (behind the lock; g_most_new: not said yet).
constexpr size_t KINDS = size_t(Retiring::RtPrebuilt) + 1;
std::array<uint64_t, KINDS> g_held_kind{}, g_most_kind{};
uint64_t g_held_now = 0, g_most_sum = 0;
bool g_most_new = false;
// From here on a new most is said.
constexpr uint64_t MOST_SAID = uint64_t(192) << 20;
std::atomic<uint64_t> g_held[5] = {};
enum { HELD_N, HELD_BYTES, HELD_PEAK, HELD_TOTAL_N, HELD_TOTAL_BYTES };
// Bytes waiting for lists past which a warning is said, once: a list kept
// live holds back every held object let go after it.
constexpr uint64_t HELD_WARN_BYTES = uint64_t(512) << 20;
// Entries past which the same is said, once.
constexpr size_t HELD_WARN_ENTRIES = size_t(1) << 14;

// The most that waited at once, by kind, where it grew since it was last said.
void say_most() {
    std::array<uint64_t, KINDS> kinds;
    uint64_t sum;
    HeldSince::duration longest;
    {
        std::lock_guard g(g_retired_lists_lock);
        if (!g_most_new || g_most_sum < MOST_SAID) return;
        g_most_new = false;
        kinds = g_most_kind;
        sum = g_most_sum;
        longest = std::exchange(g_longest_wait, {});
    }
    logf(Level::Info, TARGET,
         "let go and waiting for lists, the most so far: {} MB, of textures in shared heaps {}, copies of title memory {}, "
         "ray tracing's structures {}, prebuilt ones {}; the longest any waited since the last such line {} ms",
         sum >> 20, kinds[1] >> 20, kinds[2] >> 20, kinds[3] >> 20, kinds[4] >> 20,
         std::chrono::duration_cast<std::chrono::milliseconds>(longest).count());
}

}  // namespace

static std::atomic<uint64_t> g_textures_leaving{0};
uint64_t textures_leaving() { return g_textures_leaving.load(std::memory_order_relaxed); }

HeldForLists held_for_lists() {
    say_most();
    return {g_held[HELD_N].load(std::memory_order_relaxed), g_held[HELD_BYTES].load(std::memory_order_relaxed),
            g_held[HELD_PEAK].load(std::memory_order_relaxed), g_held[HELD_TOTAL_N].load(std::memory_order_relaxed),
            g_held[HELD_TOTAL_BYTES].load(std::memory_order_relaxed)};
}

void retire_held_as(Retiring kind, uint64_t bytes, Retired object) {
    if (kind == Retiring::Other) {
        retire_held(std::move(object));
        return;
    }
    const auto [stamp, oldest] = descriptor::stage_list_watermark();
    if (oldest > stamp) {
        retire_held(std::move(object));
        return;
    }
    g_held[HELD_N].fetch_add(1, std::memory_order_relaxed);
    g_held[HELD_TOTAL_N].fetch_add(1, std::memory_order_relaxed);
    if (bytes != 0) {
        g_held[HELD_TOTAL_BYTES].fetch_add(bytes, std::memory_order_relaxed);
        const uint64_t now = g_held[HELD_BYTES].fetch_add(bytes, std::memory_order_relaxed) + bytes;
        uint64_t before = g_held[HELD_PEAK].load(std::memory_order_relaxed);
        while (before < now && !g_held[HELD_PEAK].compare_exchange_weak(before, now, std::memory_order_relaxed)) {
        }
        if (now > HELD_WARN_BYTES && before <= HELD_WARN_BYTES)
            logf(Level::Warn, TARGET,
                 "objects let go wait for a list live long ago: card memory held longer held_mb={} objects={}",
                 now >> 20, g_held[HELD_N].load(std::memory_order_relaxed));
    }
    std::lock_guard g(g_retired_lists_lock);
    g_held_kind[size_t(kind)] += bytes;
    if (kind == Retiring::PlacedTexture) g_textures_leaving.store(g_held_kind[size_t(kind)], std::memory_order_relaxed);
    g_held_now += bytes;
    if (g_held_now > g_most_sum) {
        g_most_sum = g_held_now;
        g_most_kind = g_held_kind;
        g_most_new = true;
    }
    g_retired_lists.emplace_back(stamp, kind, bytes, std::move(object), HeldSince::clock::now());
}

void retire_held(Retired object) {
    const uint64_t started = STARTED.load(std::memory_order_acquire);
    if (started <= FINISHED.load(std::memory_order_acquire)) {
        Bag bag;
        bag.objects.emplace_back(started, std::move(object));
        Dropper::get().add(std::move(bag));
        return;
    }
    RETIRED.add(started, std::move(object));
}

void retire_resource(ID3D12Resource* resource) {
    if (!resource) return;
    const uint64_t started = STARTED.load(std::memory_order_acquire);
    if (started <= FINISHED.load(std::memory_order_acquire)) {
        Bag bag;
        bag.resources.emplace_back(started, resource);
        Dropper::get().add(std::move(bag));
        return;
    }
    RETIRED_RESOURCES.add(started, resource);
}

namespace {

// What waited for lists that have all run now waits for the submissions
// running (or the next one). The watermark is read under the lock of the
// list: an entry pushed after this read carries a stamp at or above a list
// live then. That lock is let go before a line of RETIRED is taken.
void promote_held() {
    std::vector<std::pair<uint64_t, Retired>> promoted;
    {
        std::lock_guard g(g_retired_lists_lock);
        if (g_retired_lists.empty()) return;
        const uint64_t oldest = descriptor::stage_list_watermark().second;
        const uint64_t started = STARTED.load(std::memory_order_acquire);
        const uint64_t at = started > FINISHED.load(std::memory_order_acquire) ? started : started + 1;
        uint64_t n = 0, bytes = 0;
        while (!g_retired_lists.empty() && std::get<0>(g_retired_lists.front()) < oldest) {
            auto& [stamp, kind, b, object, since] = g_retired_lists.front();
            if (n == 0) g_longest_wait = std::max(g_longest_wait, HeldSince::clock::now() - since);
            ++n;
            bytes += b;
            g_held_kind[size_t(kind)] -= b;
            g_held_now -= b;
            promoted.emplace_back(at, std::move(object));
            g_retired_lists.pop_front();
        }
        if (n != 0) {
            g_textures_leaving.store(g_held_kind[size_t(Retiring::PlacedTexture)], std::memory_order_relaxed);
            g_held[HELD_N].fetch_sub(n, std::memory_order_relaxed);
            g_held[HELD_BYTES].fetch_sub(bytes, std::memory_order_relaxed);
        }
        if (g_retired_lists.size() > HELD_WARN_ENTRIES) {
            static std::once_flag once;
            const size_t waiting = g_retired_lists.size();
            std::call_once(once, [&] {
                logf(Level::Warn, TARGET,
                     "retired objects wait for a list made live long ago waiting={}", waiting);
            });
        }
    }
    for (auto& [at, object] : promoted) RETIRED.add(at, std::move(object));
}

}  // namespace

void bury(uint64_t finished) {
    // What waited for lists that have all run.
    promote_held();
    Bag bag;
    RETIRED_RESOURCES.take(finished, bag.resources);
    RETIRED.take(finished, bag.objects);
    if (!bag.resources.empty() || !bag.objects.empty()) Dropper::get().add(std::move(bag));
}

size_t retired_waiting() { return RETIRED.size() + RETIRED_RESOURCES.size(); }

// ---- the trail said at a device removal ----

namespace {

struct TrailEntry {
    uint64_t at;
    uint32_t thread;
    std::string what;
};

// What the layer did to the host's objects lately, newest last (sweeps that
// let host copies go, pipeline creations and trims): said once when the
// host device is removed (log_removal_context).
Locked<std::deque<TrailEntry>> TRAIL;
// The entries kept.
constexpr size_t TRAIL_MOST = 96;

std::string pipeline_removal_note() {
    std::string out;
    vicious_gpu_pipeline_removal_note(
        [](void* ctx, const uint8_t* bytes, size_t len) {
            static_cast<std::string*>(ctx)->append(reinterpret_cast<const char*>(bytes), len);
        },
        &out);
    return out;
}

const char* phase_words(uint64_t phase) {
    switch (phase) {
        case 0: return "between submissions";
        case 1: return "preparing a submission";
        case 2: return "waiting for the card to run a submission";
        default: return "copying back what a submission wrote";
    }
}

}  // namespace

uint64_t now_us() {
    const auto since = std::chrono::steady_clock::now() - epoch_us();
    return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(since).count());
}

uint32_t thread_id() { return GetCurrentThreadId(); }

void trail_text(std::string what) {
    TrailEntry entry{now_us(), thread_id(), std::move(what)};
    auto trail = TRAIL.lock();
    if (trail->size() >= TRAIL_MOST) trail->pop_front();
    trail->push_back(std::move(entry));
}

std::atomic<uint64_t> SUBMITTING[3] = {};

void submitting(uint64_t phase, size_t lists) {
    SUBMITTING[1].store(lists, std::memory_order_relaxed);
    SUBMITTING[2].store(now_us(), std::memory_order_relaxed);
    SUBMITTING[0].store(phase, std::memory_order_relaxed);
}

std::string submitting_now() {
    const uint64_t since = SUBMITTING[2].load(std::memory_order_relaxed);
    const uint64_t now = now_us();
    return std::format("the submitting thread is {} (of {} lists) for {:.1f} ms",
                       phase_words(SUBMITTING[0].load(std::memory_order_relaxed)),
                       SUBMITTING[1].load(std::memory_order_relaxed), double(now > since ? now - since : 0) / 1000.0);
}

std::string removal_context() {
    const uint64_t now = now_us();
    auto ms = [&](uint64_t at) { return double(now > at ? now - at : 0) / 1000.0; };
    const uint64_t phase = SUBMITTING[0].load(std::memory_order_relaxed);
    // Submissions sent ahead (late) run on the card whatever the submitting
    // thread is doing.
    const uint64_t s = STARTED.load(std::memory_order_relaxed), f = FINISHED.load(std::memory_order_relaxed);
    const uint64_t open = s > f ? s - f : 0;
    std::string card;
    if (phase == 2) {
    } else if (open == 0) {
        card = " (nothing of ours was running on the card)";
    } else {
        card = std::format(" ({} submissions started and not finished)", open);
    }
    std::string text = std::format(
        "the submitting thread was {}{}, of {} lists, for {:.1f} ms; {}; submissions started {} finished {}",
        phase_words(phase), card, SUBMITTING[1].load(std::memory_order_relaxed),
        ms(SUBMITTING[2].load(std::memory_order_relaxed)), pipeline_removal_note(),
        STARTED.load(std::memory_order_relaxed), FINISHED.load(std::memory_order_relaxed));
    auto trail = TRAIL.lock();
    text += std::format("; the last {} things done, newest last:", trail->size());
    for (const TrailEntry& e : *trail) text += std::format("\n  {:.1f} ms before, thread {}: {}", ms(e.at), e.thread, e.what);
    return text;
}

// ---- time spent, the card's clock ----

thread_local std::optional<TargetViews> TARGET_VIEWS;

std::atomic<uint64_t> SUBMISSION_US[2] = {};
std::atomic<uint64_t> COPY_BACK[2] = {};
std::atomic<uint64_t> CARD_CLOCK_US[6] = {};
std::atomic<uint64_t> WORKING[2] = {};

namespace {

uint64_t micros_since(std::chrono::steady_clock::time_point since) {
    return uint64_t(
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - since).count());
}

}  // namespace

bool working(bool on) {
    const uint64_t now = now_us() + 1;
    const uint64_t since = WORKING[1].exchange(on ? now : 0, std::memory_order_relaxed);
    if (since != 0) WORKING[0].fetch_add(now > since ? now - since : 0, std::memory_order_relaxed);
    return since != 0;
}

uint64_t worked() {
    const uint64_t since = WORKING[1].load(std::memory_order_relaxed);
    uint64_t now = 0;
    if (since != 0) {
        const uint64_t at = now_us() + 1;
        now = at > since ? at - since : 0;
    }
    return WORKING[0].load(std::memory_order_relaxed) + now;
}

void stood(std::chrono::steady_clock::time_point since) {
    CARD_CLOCK_US[2].fetch_add(micros_since(since), std::memory_order_relaxed);
}

void clock_both(ClockState& state) {
    const bool on = !state.idle[0] && !state.held[0] && !state.idle[1] && !state.held[1];
    if (on) {
        if (!state.both) state.both = std::chrono::steady_clock::now();
    } else if (state.both) {
        CARD_CLOCK_US[3].fetch_add(micros_since(*state.both), std::memory_order_relaxed);
        state.both.reset();
    }
}

void card_clock_held(CardClock* clock, size_t queue) {
    HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!event) return;
    auto reached = [&](ID3D12Fence* fence, uint64_t value) {
        if (fence->GetCompletedValue() < value && SUCCEEDED(fence->SetEventOnCompletion(value, event))) {
            WaitForSingleObject(event, INFINITE);
        }
    };
    const size_t other = queues::other(queue);
    for (;;) {
        std::pair<uint64_t, uint64_t> wait;
        {
            auto state = clock->state.lock();
            mirror::StallNote noted(mirror::Doing::Idle, 0);
            for (;;) {
                if (!state->waits[queue].empty()) {
                    wait = state->waits[queue].front();
                    state->waits[queue].pop_front();
                    break;
                }
                clock->waits[queue].wait(state.unique());
            }
        }
        const auto [before, value] = wait;
        reached(clock->fences[queue].get(), before);
        if (clock->host[other]->GetCompletedValue() >= value) continue;
        {
            auto state = clock->state.lock();
            state->held[queue] = std::chrono::steady_clock::now();
            clock_both(*state);
        }
        reached(clock->host[other].get(), value);
        auto state = clock->state.lock();
        if (state->held[queue]) {
            CARD_CLOCK_US[4 + queue].fetch_add(micros_since(*state->held[queue]), std::memory_order_relaxed);
            state->held[queue].reset();
        }
        clock_both(*state);
    }
}

void card_clock_watch(CardClock* clock, size_t queue) {
    HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!event) return;
    const size_t other = queues::other(queue);
    uint64_t seen = 0;
    for (;;) {
        uint64_t target;
        {
            auto state = clock->state.lock();
            mirror::StallNote noted(mirror::Doing::Idle, 0);
            while (state->sent[queue] == seen) clock->sent[queue].wait(state.unique());
            target = state->sent[queue];
        }
        if (SUCCEEDED(clock->fences[queue]->SetEventOnCompletion(target, event))) WaitForSingleObject(event, INFINITE);
        seen = target;
        auto state = clock->state.lock();
        if (state->sent[queue] == target && !state->idle[queue]) {
            const auto now = std::chrono::steady_clock::now();
            state->idle[queue] = now;
            clock_both(*state);
            if (state->idle[other]) state->none = std::make_pair(now, worked());
        }
    }
}

// ---- presents sent ahead ----

namespace {

// Presents sent ahead (late), since the last frame-rate line: how many
// earlier ones the card had not finished at each, how long the swap chain's
// Present took, and how long after that call the present's own flight
// landed (the card had copied the frame to the back buffer).
struct PresentsAhead {
    // Presents in the air by the submission they flew as, and when their
    // Present returned.
    std::deque<std::pair<uint64_t, std::chrono::steady_clock::time_point>> flying;
    uint64_t presents = 0;
    // Earlier presents in the air at a present: summed, the most.
    std::pair<uint64_t, uint64_t> air{0, 0};
    // Present calls, microseconds: summed, the longest.
    std::pair<uint64_t, uint64_t> call{0, 0};
    // From Present returning to the flight landing, microseconds: landings,
    // summed, the longest.
    std::array<uint64_t, 3> land{0, 0, 0};
};

Locked<std::optional<PresentsAhead>> PRESENTS_AHEAD;

}  // namespace

void present_ahead(uint64_t flown, uint64_t air, std::chrono::microseconds call) {
    auto guard = PRESENTS_AHEAD.lock();
    if (!guard->has_value()) guard->emplace();
    PresentsAhead& p = **guard;
    const uint64_t us = uint64_t(call.count());
    p.presents += 1;
    p.air = {p.air.first + air, std::max(p.air.second, air)};
    p.call = {p.call.first + us, std::max(p.call.second, us)};
    p.flying.emplace_back(flown, std::chrono::steady_clock::now());
}

void presents_landed(uint64_t last) {
    auto guard = PRESENTS_AHEAD.lock();
    if (!guard->has_value()) return;
    PresentsAhead& p = **guard;
    while (!p.flying.empty()) {
        const auto [flown, since] = p.flying.front();
        if (flown > last) break;
        p.flying.pop_front();
        const uint64_t us = micros_since(since);
        p.land = {p.land[0] + 1, p.land[1] + us, std::max(p.land[2], us)};
    }
}

void presents_ahead_line() {
    auto guard = PRESENTS_AHEAD.lock();
    if (!guard->has_value()) return;
    PresentsAhead& p = **guard;
    if (p.presents == 0) return;
    const double n = double(p.presents);
    logf(Level::Debug, TARGET,
         "presents sent ahead: {} since the last line; earlier presents the card had not finished at each: {:.2f} on "
         "average, {} at most; the swap chain's Present call {:.2f} ms on average, {:.1f} ms the longest; from that "
         "call to the present's flight landing {:.1f} ms on average, {:.1f} ms the longest ({} landed)",
         p.presents, double(p.air.first) / n, p.air.second, double(p.call.first) / n / 1000.0,
         double(p.call.second) / 1000.0, p.land[0] == 0 ? 0.0 : double(p.land[1]) / double(p.land[0]) / 1000.0,
         double(p.land[2]) / 1000.0, p.land[0]);
    p.presents = 0;
    p.air = {0, 0};
    p.call = {0, 0};
    p.land = {0, 0, 0};
}

namespace {

// What held the frames back over the last 5 s (limit_line): the card's clock
// summed over the seconds' frames, in ms.
struct LimitSums {
    double frames = 0.0, ms = 0.0, idle = 0.0, behind = 0.0, stood = 0.0;
};
Locked<LimitSums> LIMIT_SUMS;

}  // namespace

double card_clock_line(double frames, double ms) {
    double c[6];
    for (size_t i = 0; i < 6; i++) c[i] = double(CARD_CLOCK_US[i].exchange(0, std::memory_order_relaxed)) / 1000.0 / frames;
    const auto [idle, behind, stood_ms, both, graphics, compute] = c;
    const double busy = ms > 0.0 ? std::clamp(100.0 * (1.0 - idle / ms), 0.0, 100.0) : 0.0;
    {
        auto sums = LIMIT_SUMS.lock();
        sums->frames += frames;
        sums->ms += ms * frames;
        sums->idle += idle * frames;
        sums->behind += behind * frames;
        sums->stood += stood_ms * frames;
    }
    logf(Level::Debug, TARGET,
         "the card's clock per frame: nothing of ours queued {:.1f} ms (the card about {:.0f}% busy by this count), "
         "{:.1f} ms of that while the submitting thread was working (the card idle behind us), the rest while the "
         "title had not submitted; the submitting thread stood waiting for the card {:.1f} ms; both host queues had "
         "something of ours to run, neither standing at a wait for the other, {:.1f} ms; standing at a wait for "
         "the other queue: the graphics queue {:.1f} ms, the compute queue {:.1f} ms",
         idle, busy, behind, stood_ms, both, graphics, compute);
    return busy;
}

// VICIOUS_LIMIT_LINE (on unless 0): every 5 s, what held the frames back
// (the frame rate limit, the graphics card, or the CPU: our submitting
// thread or the game's threads), from the card's clock, and the card's
// memory against Windows' figure.
void limit_line() {
    static const bool ON = [] {
        const bool v = env("VICIOUS_LIMIT_LINE") != "0";
        logf(Level::Info, TARGET,
             "frame limit: a line every 5 s naming what held the frames back (the frame rate limit, the graphics "
             "card, or the CPU) and the card's memory against Windows' figure (VICIOUS_LIMIT_LINE, 0 turns it off) "
             "on={}",
             v);
        return v;
    }();
    LimitSums s;
    {
        auto sums = LIMIT_SUMS.lock();
        s = *sums;
        *sums = {};
    }
    if (!ON || s.frames <= 0.0 || s.ms <= 0.0) return;
    const double ms = s.ms / s.frames, idle = s.idle / s.frames, behind = s.behind / s.frames,
                 stood = s.stood / s.frames;
    const double busy = std::clamp(100.0 * (1.0 - idle / ms), 0.0, 100.0);
    const double fps = 1000.0 / ms;
    const uint32_t cap = memory::framecap_fps();
    std::string held;
    if (cap != 0 && fps >= double(cap) * 0.97)
        held = std::format("the frame rate limit ({} fps; the card busy {:.0f}% of the frame)", cap, busy);
    else if (busy >= 90.0)
        held = std::format("the graphics card (busy {:.0f}% of the frame; the submitting thread waited for it {:.1f} "
                           "ms a frame)",
                           busy, stood);
    else
        held = std::format("the CPU (the card busy {:.0f}%, idle {:.1f} ms a frame: {:.1f} ms while the submitting "
                           "thread was still working, {:.1f} ms before the game's threads had sent the frame's work)",
                           busy, idle, behind, std::max(0.0, idle - behind));
    vicious_gpu_figures f{};
    std::string memory = "the card's memory not known";
    if (vicious_gpu_cardmem_figures(&f) != 0)
        memory = std::format("the card's memory {} MB in use of Windows' {} MB (our budget {} MB, the card's own {} "
                             "MB; {} MB of ours really on it){}",
                             f.used >> 20, f.system >> 20, f.budget >> 20, vicious_gpu_cardmem_own() >> 20,
                             f.on_card >> 20, f.used > f.full ? ", past where it is full for us" : "");
    logf(Level::Info, TARGET, "frame limit: {:.1f} fps over the last 5 s, held back by {}; {}", fps, held, memory);
}

// ---- counts for the memory line ----

std::atomic<uint64_t> PREPARING[2] = {};
std::atomic<uint64_t> MADE[6] = {};
std::atomic<uint64_t> ALIVE[8] = {};
std::atomic<uint64_t> LISTS[4] = {};

#ifdef VICIOUS_DIAGNOSTICS
uint64_t private_bytes() {
    PROCESS_MEMORY_COUNTERS c{};
    c.cb = sizeof(c);
    K32GetProcessMemoryInfo(GetCurrentProcess(), &c, c.cb);
    return uint64_t(c.PagefileUsage);
}
#endif

uint64_t private_resident() {
    // PROCESS_MEMORY_COUNTERS_EX2: cb, the page faults, six sizes (the
    // working set's and the quotas'), PagefileUsage, its peak and
    // PrivateUsage, PrivateWorkingSetSize, SharedCommitUsage.
    struct Counters {
        uint32_t cb;
        uint32_t page_faults;
        size_t before[6];
        size_t pagefile;
        size_t between[2];
        size_t private_working_set;
        uint64_t shared_commit;
    };
    Counters c{};
    c.cb = sizeof(Counters);
    // The structure begins as the short form does and cb says its whole
    // size, which is what the call may fill.
    const bool filled =
        K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&c), c.cb) != 0;
    if (filled && c.private_working_set != 0) return uint64_t(c.private_working_set);
    // The short form, which every system fills.
    c = Counters{};
    c.cb = sizeof(PROCESS_MEMORY_COUNTERS);
    K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&c), c.cb);
    return uint64_t(c.pagefile);
}

// ---- what the runtime hooks in ----

namespace {

// What the runtime does when the host GPU fails for good: report it like a
// crash and end the run.
std::atomic<FailureReport> ON_FAILURE{nullptr};
// What each of the layer's frame threads calls first.
std::atomic<void (*)()> ON_FRAME_THREAD{nullptr};

}  // namespace

Locked<std::vector<void (*)()>> ON_REPORT;
std::atomic<void (*)()> ON_EVERY_REPORT{nullptr};

void on_failure(FailureReport report) {
    FailureReport none = nullptr;
    ON_FAILURE.compare_exchange_strong(none, report);
}

void on_report(void (*report)()) { ON_REPORT.lock()->push_back(report); }

void on_every_report(void (*report)()) {
    void (*none)() = nullptr;
    ON_EVERY_REPORT.compare_exchange_strong(none, report);
}

void on_frame_thread(void (*start)()) {
    void (*none)() = nullptr;
    ON_FRAME_THREAD.compare_exchange_strong(none, start);
}

void frame_thread() {
    vicious_gpu_split_layer_thread();  // VICIOUS_SUBMIT_SPLIT: classed as the layer's
    if (auto start = ON_FRAME_THREAD.load()) start();
}

// ---- the failure path ----

namespace {

// VKD3D_CONFIG, if it asks vkd3d-proton for its fault report or its
// breadcrumbs (whole names between commas or semicolons, as it reads them).
std::optional<std::string> vkd3d_reports_faults() {
    if (!env_set("VKD3D_CONFIG")) return std::nullopt;
    const std::string config = env("VKD3D_CONFIG");
    size_t at = 0;
    for (;;) {
        const size_t end = config.find_first_of(",;", at);
        const std::string_view o = std::string_view(config).substr(at, end == std::string::npos ? std::string::npos : end - at);
        if (o == "fault" || o == "breadcrumbs" || o == "breadcrumbs_sync" || o == "breadcrumbs_trace") return config;
        if (end == std::string::npos) return std::nullopt;
        at = end + 1;
    }
}

}  // namespace

void fail(const std::string& what) {
    std::string text = what;
    bool removed = false;
    if (const Host* h = host()) {
        const HRESULT reason = h->device->GetDeviceRemovedReason();
        if (FAILED(reason)) {
            removed = true;
            text += std::format("; device removed: {}", error_text(reason));
            text += h->removal_data({});
            log_removal_context();
        }
        if (auto first = h->log_messages()) {
            text += std::format("; debug layer: {}", *first);
        } else if (!h->messages) {
            text +=
                "; no debug layer messages (VICIOUS_D3D12_DEBUG=1, where the D3D12 has the layer; vkd3d-proton has "
                "none, and reports a fault in its own log with VKD3D_CONFIG=fault and VKD3D_DEBUG=err)";
        }
    }
    log(Level::Error, TARGET, text);
#ifdef VICIOUS_AFTERMATH
    // The card driver's dump of the fault, if Aftermath is on: written by a
    // thread of the driver's, which the end of the process would cut off.
    if (removed) vicious_gpu_aftermath_wait_dump();
#endif
    // vkd3d-proton marks the device removed before it writes its fault report
    // (up to 5 s to see the loss, 1 s for the driver's report); ending the
    // process at once would cut the report off.
    if (removed) {
        if (auto config = vkd3d_reports_faults()) {
            logf(Level::Error, TARGET,
                 "device removal: the process ends in 6 s, after vkd3d-proton's fault report (VKD3D_CONFIG={})", *config);
            std::this_thread::sleep_for(std::chrono::seconds(6));
        }
    }
    if (FailureReport report = ON_FAILURE.load()) report(text.data(), text.size());
    std::abort();
}

// ---- the host device ----

std::string HostError::text() const {
    if (message.empty()) return error_text(code);
    return std::format("{} (0x{:08X})", message, uint32_t(code));
}

namespace {

// What the host device must have for the layer's barriers: D3D12 enhanced
// barriers (D3D12_OPTIONS12.EnhancedBarriersSupported), and its lists as
// ID3D12GraphicsCommandList7, whose Barrier records them. The title's
// barrier groups and the layer's own waits go to the host as enhanced
// barriers (barriers.cpp), and a title texture's host texture is made in
// the layout the title names, which ID3D12Device10 takes. The error names
// the missing one; a device without it is no host device.
std::optional<HostError> enhanced_barriers(ID3D12Device* device) {
    D3D12_FEATURE_DATA_D3D12_OPTIONS12 options{};
    const bool ok = SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS12, &options, sizeof(options)));
    if (!ok || !options.EnhancedBarriersSupported) {
        return HostError{DXGI_ERROR_UNSUPPORTED,
                         "the host device has no D3D12 enhanced barriers (D3D12_OPTIONS12.EnhancedBarriersSupported), "
                         "which the layer requires"};
    }
    Com<ID3D12Device10> device10;
    HRESULT hr = device->QueryInterface(IID_PPV_ARGS(device10.put()));
    if (FAILED(hr)) {
        return HostError{hr,
                         "the host device is no ID3D12Device10 (D3D12 enhanced barriers: a texture made in a layout), "
                         "which the layer requires"};
    }
    Com<ID3D12GraphicsCommandList> list;
    hr = allocators_closed_list(ALLOCATORS_DIRECT, device, list);
    if (FAILED(hr)) return HostError{hr, {}};
    Com<ID3D12GraphicsCommandList7> list7;
    hr = list->QueryInterface(IID_PPV_ARGS(list7.put()));
    if (FAILED(hr)) {
        return HostError{hr,
                         "the host device's command lists are no ID3D12GraphicsCommandList7 (D3D12 enhanced "
                         "barriers), which the layer requires"};
    }
    return std::nullopt;
}

// The runtime's background threads run only where nothing else wants the
// processor: every one of them, looked for every 2 s as the driver makes them.
void background_idle() {
    std::thread([] {
        SetThreadDescription(GetCurrentThread(), L"vicious driver threads");
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        std::set<DWORD> seen;
        size_t idle = 0;
        for (;; Sleep(2'000)) {
            const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
            if (all == INVALID_HANDLE_VALUE) continue;
            std::set<DWORD> now;
            const size_t before = idle;
            THREADENTRY32 e{};
            e.dwSize = sizeof e;
            for (BOOL more = Thread32First(all, &e); more; more = Thread32Next(all, &e)) {
                if (e.th32OwnerProcessID != GetCurrentProcessId()) continue;
                const HANDLE t = seen.contains(e.th32ThreadID)
                                     ? nullptr
                                     : OpenThread(THREAD_QUERY_LIMITED_INFORMATION | THREAD_SET_LIMITED_INFORMATION, FALSE,
                                                  e.th32ThreadID);
                PWSTR name = nullptr;
                // (One without a name yet is looked at again.)
                bool named = t == nullptr;
                if (t && SUCCEEDED(GetThreadDescription(t, &name)) && name) {
                    named = *name != 0;
                    // (Numbered behind it by some versions of the runtime.)
                    if (std::wstring_view(name).starts_with(L"D3D Background Thread") &&
                        SetThreadPriority(t, THREAD_PRIORITY_IDLE))
                        idle++;
                }
                if (name) LocalFree(name);
                if (t) CloseHandle(t);
                if (named) now.insert(e.th32ThreadID);
            }
            CloseHandle(all);
            seen = std::move(now);
            if (idle != before)
                logf(Level::Info, TARGET, "host device: the runtime's background shader threads at idle priority: {} so far",
                     idle);
        }
    }).detach();
}

// The runtime's background work: the driver compiles shaders again on its
// "D3D Background Thread"s for minutes after pipelines are made or loaded,
// 30 to 150 ms of processor a frame in a heavy scene, on cores the title's
// threads want. Switched off for the run (ID3D12Device6::
// SetBackgroundProcessingMode), and where Windows refuses that, at idle
// priority (background_idle). VICIOUS_D3D12_BACKGROUND=1 leaves it as the
// runtime has it, =idle takes the second way at once.
void background_work(ID3D12Device* device) {
    const std::string asked = env("VICIOUS_D3D12_BACKGROUND");
    if (asked == "idle") return background_idle();
    if (asked == "1") {
        log(Level::Info, TARGET,
            "host device: the runtime's background shader work left on (VICIOUS_D3D12_BACKGROUND=1)");
        return;
    }
    Com<ID3D12Device6> device6;
    if (FAILED(device->QueryInterface(IID_PPV_ARGS(device6.put()))) || !device6) {
        log(Level::Warn, TARGET, "host device: no ID3D12Device6; the runtime's background shader work left on");
        return;
    }
    const HRESULT hr = device6->SetBackgroundProcessingMode(D3D12_BACKGROUND_PROCESSING_MODE_DISABLE_BACKGROUND_WORK,
                                                            D3D12_MEASUREMENTS_ACTION_KEEP_ALL, nullptr, nullptr);
    if (SUCCEEDED(hr))
        log(Level::Info, TARGET,
            "host device: the runtime's background shader work off (VICIOUS_D3D12_BACKGROUND=1 leaves it on)");
    else
        logf(Level::Info, TARGET,
             "host device: the runtime refused to turn its background shader work off (hr {:#010x}; Windows allows "
             "it with Developer Mode on); its threads get idle priority",
             uint32_t(hr));
    if (FAILED(hr)) background_idle();
}

// Windows' own rule for a card that does not answer, where someone changed it:
// a report of a frozen PC, a blue screen or a lost card reads otherwise then.
// Read only.
void card_timeout_said() {
    const auto value = [](const wchar_t* name) -> std::optional<DWORD> {
        DWORD v = 0, n = sizeof v;
        if (RegGetValueW(HKEY_LOCAL_MACHINE, LR"(SYSTEM\CurrentControlSet\Control\GraphicsDrivers)", name, RRF_RT_REG_DWORD,
                         nullptr, &v, &n) != ERROR_SUCCESS)
            return std::nullopt;
        return v;
    };
    const std::optional<DWORD> level = value(L"TdrLevel"), delay = value(L"TdrDelay"), ddi = value(L"TdrDdiDelay");
    if (!level && !delay && !ddi) return;
    const auto text = [](const std::optional<DWORD>& v) { return v ? std::to_string(*v) : std::string("Windows' own"); };
    const bool odd = (level && *level < 3) || (delay && *delay < 2);
    logf(odd ? Level::Warn : Level::Info, TARGET,
         "host device: Windows' timeout for the graphics card was changed on this PC: TdrLevel={} TdrDelay={} "
         "TdrDdiDelay={}{}",
         text(level), text(delay), text(ddi),
         odd ? " (a card that hangs may freeze the PC or end the game early)" : "");
}

// The card Windows calls the fastest: on a laptop with two, its first one may be
// the processor's own. None where Windows does not say, or names a software one.
Com<IDXGIAdapter1> fast_card() {
    Com<IDXGIFactory6> factory;
    Com<IDXGIAdapter1> card;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(factory.put()))) ||
        FAILED(factory->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(card.put()))))
        return {};
    DXGI_ADAPTER_DESC1 d{};
    if (FAILED(card->GetDesc1(&d)) || (d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0) return {};
    return card;
}

std::unique_ptr<Host> create(HostError& error) {
    // Before the device: vkd3d-proton reads its options when it is made.
    vicious_gpu_pipeline_prepare_host();
    // And PIX's capture libraries hook its making.
    vicious_gpu_pix_load();
#ifdef VICIOUS_AFTERMATH
    // And NVIDIA's Aftermath takes no device made before it was enabled.
    vicious_gpu_aftermath_enable();
#endif
    // And NVIDIA's driver applies this program's profile to the process,
    // which has the shader heap setting from here on.
    vicious_gpu_nvprofile_apply();
    // The debug layer under its switch, in every build: a fault that shows
    // only at a release build's frame times is looked for there.
    const bool debug = env_wanted("VICIOUS_D3D12_DEBUG");
    if (debug) {
        Com<ID3D12Debug> layer;
        const HRESULT hr = D3D12GetDebugInterface(IID_PPV_ARGS(layer.put()));
        if (SUCCEEDED(hr)) {
            if (layer) layer->EnableDebugLayer();
        } else {
            logf(Level::Warn, TARGET, "D3D12 debug layer: not available (VICIOUS_D3D12_DEBUG) error={}", error_text(hr));
        }
        // GPU-based validation (VICIOUS_D3D12_GBV): out-of-range descriptor
        // heap indices and the like become messages naming the command
        // instead of page faults. Without state tracking (directly indexed
        // textures are not transitioned).
        if (env_wanted("VICIOUS_D3D12_GBV") && layer) {
            Com<ID3D12Debug1> d1;
            if (SUCCEEDED(layer->QueryInterface(IID_PPV_ARGS(d1.put())))) d1->SetEnableGPUBasedValidation(TRUE);
            Com<ID3D12Debug2> d2;
            if (SUCCEEDED(layer->QueryInterface(IID_PPV_ARGS(d2.put())))) {
                d2->SetGPUBasedValidationFlags(D3D12_GPU_BASED_VALIDATION_FLAGS_DISABLE_STATE_TRACKING);
            }
            log(Level::Debug, TARGET, "D3D12 debug layer: GPU-based validation on (VICIOUS_D3D12_GBV)");
        }
    }
    // Device-removed data (the command that faulted, the faulting address),
    // read when the device is removed.
    // (Crumb trail heavy: only when asked. Bad-ground mark light: always, zero say no.)
    if (dred_on() || env("VICIOUS_D3D12_DRED") != "0") {
        Com<ID3D12DeviceRemovedExtendedDataSettings> dred;
        if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(dred.put()))) && dred) {
            if (dred_on()) dred->SetAutoBreadcrumbsEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
            dred->SetPageFaultEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
        }
    }
    auto h = std::make_unique<Host>();
    const Com<IDXGIAdapter1> card = fast_card();
    HRESULT hr = D3D12CreateDevice(card.get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(h->device.put()));
    if (FAILED(hr) && card) {
        logf(Level::Warn, TARGET, "host device: the fast card makes no device, Windows' own choice is tried error={}", error_text(hr));
        hr = D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(h->device.put()));
    }
    if (FAILED(hr)) return error = HostError{hr, {}}, nullptr;
    if (!h->device) return error = HostError{S_OK, {}}, nullptr;
    ID3D12Device* device = h->device.get();
    // The title's static samplers in one order before any other root signature (NVIDIA).
    vicious_gpu_pipeline_sampler_order(device);
    // Before any swap chain is made. A Prepare shows no frames: Streamline (some 4 s of loading its
    // plugins and checking their signatures) is left out of it.
    if (vicious_gpu_pipeline_prepare_only())
        log(Level::Info, TARGET, "host device: Streamline not loaded in a Prepare (no swap chain, no frames)");
    else
        vicious_gpu_streamline_init(device);
#ifdef VICIOUS_AFTERMATH
    vicious_gpu_aftermath_initialize(device);
#endif
    if (auto missing = enhanced_barriers(device)) return error = std::move(*missing), nullptr;
    background_work(device);
    // The widest wave the GPU runs: 32 (NVIDIA) gets console wave64 compute
    // programs whose cross-lane code stays in 32-lane halves translated for
    // waves of 32. (VICIOUS_WAVE_LANES=32: so does a card that could run 64.)
    D3D12_FEATURE_DATA_D3D12_OPTIONS1 o1{};
    if (SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS1, &o1, sizeof(o1)))) {
        const bool narrow = env("VICIOUS_WAVE_LANES") == "32" && o1.WaveLaneCountMin <= 32 && o1.WaveLaneCountMax > 32;
        logf(Level::Info, TARGET, "host device: wave lanes min={} max={}{}", o1.WaveLaneCountMin, o1.WaveLaneCountMax,
             narrow ? ", 32 used (VICIOUS_WAVE_LANES=32)" : "");
        vicious_translator_set_host_max_wave(narrow ? 32 : o1.WaveLaneCountMax);
        vicious_translator_set_host_min_wave(o1.WaveLaneCountMin);
        // (Small-hand beast never makes the big half count. Its word must not wake the whole forge.)
        if ((narrow || o1.WaveLaneCountMax <= 32) && !env("VICIOUS_HALF_SUM_PARTIAL").empty() && SetEnvironmentVariableW(L"VICIOUS_HALF_SUM_PARTIAL", nullptr))
            log(Level::Info, TARGET, "host device: waves of 32: VICIOUS_HALF_SUM_PARTIAL changes no shader here, left out");
    }
    auto make_queue = [&](D3D12_COMMAND_LIST_TYPE type, Com<ID3D12CommandQueue>& out) {
        D3D12_COMMAND_QUEUE_DESC desc{};
        desc.Type = type;
        return device->CreateCommandQueue(&desc, IID_PPV_ARGS(out.put()));
    };
    auto make_fence = [&](Com<ID3D12Fence>& out) {
        return device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(out.put()));
    };
    if (FAILED(hr = make_queue(D3D12_COMMAND_LIST_TYPE_DIRECT, h->queues[0])) ||
        FAILED(hr = make_queue(queues::compute_type(), h->queues[1])) || FAILED(hr = make_fence(h->fences[0])) ||
        FAILED(hr = make_fence(h->fences[1])) || FAILED(hr = make_queue(D3D12_COMMAND_LIST_TYPE_COPY, h->copy_queue)) ||
        FAILED(hr = make_fence(h->copy_fence)) || FAILED(hr = make_fence(h->gcopy_fence)) ||
        FAILED(hr = make_fence(h->fresh_fence))) {
        return error = HostError{hr, {}}, nullptr;
    }
    // Before any shader is translated: whether the card's float minimum and
    // maximum order two zeros as the console's (VICIOUS_ORDERED_ZEROS).
    // (Big fire carry the poke: small fire lit and stomped same blink as sniffer's = bad smoke.)
    zero_probe(device, h->queues[0].get());
    // Card memory the CPU writes straight into, read by the fed graphics heap
    // (VICIOUS_REBAR_HEAP, Hydrogen phase 8.1b.4b).
    gpu_upload_heaps_ask(device);
    // The vendor, for the translation: NVIDIA's user-data rows add the zero
    // dword.
    vicious_translator_set_host_device(device);
    logf(Level::Info, TARGET,
         "host device: user-data rows read at index plus a zero dword (NVIDIA) on={}",
         vicious_translator_nv_user_zero() != 0);
    logf(Level::Info, TARGET,
         "host device: vendor={:#06x}, shaders in the forms AMD's compiler takes (VICIOUS_AMD_FORMS) on={}",
         vicious_translator_host_vendor(), vicious_translator_amd_forms() != 0);
    if (debug) {
        Com<ID3D12InfoQueue> messages;
        if (SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(messages.put())))) h->messages = std::move(messages);
    }
    h->queues[0] = gather_queue(device, std::move(h->queues[0]));
    h->event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!h->event) return error = HostError{HRESULT_FROM_WIN32(GetLastError()), {}}, nullptr;
    h->rtv_size = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    h->dsv_size = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
    Com<IDXGIFactory4> factory;
    if (SUCCEEDED(CreateDXGIFactory2(0, IID_PPV_ARGS(factory.put())))) {
        Com<IDXGIAdapter3> adapter;
        if (SUCCEEDED(factory->EnumAdapterByLuid(device->GetAdapterLuid(), IID_PPV_ARGS(adapter.put())))) {
            h->adapter = std::move(adapter);
            DXGI_ADAPTER_DESC d{};
            if (SUCCEEDED(h->adapter->GetDesc(&d)))
                logf(Level::Info, TARGET, "host device: on {} with {} MB of its own", core::utf8(d.Description), d.DedicatedVideoMemory >> 20);
        }
    }
    log(Level::Info, TARGET, "host device: D3D12 device made");
    card_timeout_said();
    return h;
}

}  // namespace

const Host* host() {
    static const Host* const made = [] {
        HostError error;
        std::unique_ptr<Host> h = create(error);
        if (!h) {
            logf(Level::Error, TARGET, "host device: no D3D12 device; command lists will not run error={}", error.text());
            return static_cast<const Host*>(nullptr);
        }
        // Static: the host device outlives every user of it.
        return static_cast<const Host*>(h.release());
    }();
    return made;
}

}  // namespace vicious::gpu::host

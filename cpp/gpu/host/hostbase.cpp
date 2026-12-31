// Big tribe Fire spirit's chewed together mood and pup helpers: buried things, twin waiting row's trails and tallys,
// sun sticks, notched down things, trail howled out at fire pit removal, fire spirit sun stick, failure deer path and
// knapping of fire pit.
#include "gpu/host/host.h"
#include "core/clock.h"
#include "gpu/host/sendgather.h"
#include "gpu/host/zeroprobe.h"
#include "gpu/rt/toldcorners.h"

#include <psapi.h>

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <chrono>
#include <cstdlib>
#include <condition_variable>
#include <deque>
#include <format>
#include <functional>
#include <map>
#include <numeric>
#include <set>
#include <thread>
#include <unordered_map>

#include "bridge/gpuhost.h"
#include "bridge/gpupresent.h"
#include "bridge/hle.h"
#include "core/pc.h"
#include "core/steps.h"
#include "core/text.h"
#include "gpu/pipeline/firstset.h"

namespace vicious::gpu::descriptor {
std::pair<uint64_t, uint64_t> stage_list_watermark();
}  // Namespace vicious::gpu::descriptor

namespace vicious::gpu::host {

// ---- retired objects and the submission counts ----

// What squats for offering, in sixteen scratches by hunter, each with knot of own: some thousands of things sunrise
// wave on trot by each hunter that bone notes, and empty paw of them squats for other, nor for landing hunter that
// grabs finished ones out. Tally each hoards marching order they wandered in in.
template <typename T>
class Lanes {
public:
    void add(uint64_t stamp, T value) {
        Lane& lane = lanes_[mine()];
        std::lock_guard g(lane.lock);
        lane.waiting.push_back({stamp, next_.fetch_add(1, std::memory_order_relaxed), std::move(value)});
    }
    // Those whose offering up to `finished`, in marching order, at tail of `done`.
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
// Big tribe hides (reference each) that squat for offering: most of what wave on trot, some thousands sunrise, so
// hoarded as plain pointing sticks.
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

// Disjoint stretches [from, to) of one basket by their dawn, those that touch joined.
struct Spans {
    std::map<uint64_t, uint64_t> at;

    // If so one stretch clutches all of [from, to).
    bool covers(uint64_t from, uint64_t to) const {
        auto it = at.upper_bound(from);
        if (it == at.begin()) return false;
        --it;
        return it->second >= to;
    }

    // If so stretch chews together pebble with [from, to).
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

}  // Namespace

std::vector<std::vector<size_t>> copy_runs(std::span<const std::tuple<size_t, uint64_t, uint64_t>> copies) {
    // Nearly each moon no pebble scratched two times: one gallop of all of them, in marching order.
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
    // Carry up twin waiting row's own scratch beside this one (staging).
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

}  // Namespace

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
    // Cave Saver waves on trot sooner.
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

// Bone key of Trotted in thing's private data.
constexpr GUID GONE_KEY = {0x5d1c7a3e, 0x9b42, 0x4f0e, {0x8c, 0x61, 0x2a, 0x7d, 0xe3, 0xb9, 0x0f, 0x14}};
#ifdef VICIOUS_DIAGNOSTICS
// Bone key of points at's Trotted in thing's private data.
constexpr GUID SHOWN_KEY = {0x5d1c7a3e, 0x9b42, 0x4f0e, {0x8c, 0x61, 0x2a, 0x7d, 0xe3, 0xb9, 0x0f, 0x16}};
// Bone key of LET_GO's Trotted in hide painting's private data.
constexpr GUID LET_GO_KEY = {0x5d1c7a3e, 0x9b42, 0x4f0e, {0x8c, 0x61, 0x2a, 0x7d, 0xe3, 0xb9, 0x0f, 0x15}};
// What totem bone note's (points at) Trotted.
constexpr std::string_view SHOWS_WHAT = "an object a descriptor showed";
constexpr std::string_view LET_GO_WHAT = "a texture let go at a held slot's null";

// Big tribe hide paintings let loose nest's big tribe nest showed when it knapped empty paw with nest still clutched
// home from big beast's pond, by thing's footpath with what howled out of it, from that empty paw till big tribe
// destroys hide painting (Trotted under LET_GO_KEY).
Locked<std::optional<FastMap<size_t, std::string>>> LET_GO;
std::atomic<size_t> LET_GO_N{0};
#endif

// What notched down big tribe thing, logged when big tribe destroys thing: hoarded as private data of thing, that big
// tribe letting gos when it destroys it, behind it tossed home thing's cave. Minimal COM thing: IUnknown lone.
class Gone final : public IUnknown {
public:
    Gone(std::string_view what, std::string shape, size_t object) : what_(what), shape_(std::move(shape)) {
#ifdef VICIOUS_DIAGNOSTICS
        object_ = object;
#else
        (void)object;
#endif
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override { return only_unknown(this, iid, out); }
    ULONG STDMETHODCALLTYPE AddRef() override { return refs_.fetch_add(1, std::memory_order_relaxed) + 1; }
    ULONG STDMETHODCALLTYPE Release() override {
        const uint32_t left = refs_.fetch_sub(1, std::memory_order_acq_rel) - 1;
        if (left == 0) {
            gone();
            delete this;
        }
        return left;
    }

    // Tosses `object` Trotted that smoke scrolls `what` and `shape` when big tribe destroys it, under `key`: thing
    // one Trotted for each bone key.
    static void attach_as(ID3D12Resource* object, const GUID& key, std::string_view what, std::string shape) {
        auto* gone = new Gone(what, std::move(shape), size_t(object));
        const HRESULT hr = object->SetPrivateDataInterface(key, gone);
        // Big tribe grabbed reference of own (or empty paw, on failure).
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
    // Thing, as LET_GO it.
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

}  // Namespace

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
    // Stalks of meat pile sunrise, and scratches since dawn.
    constexpr uint64_t LET_GO_LOOKS = 8;
    constexpr uint64_t LET_GO_SAID = 4000;
    static Locked<std::pair<uint64_t, uint64_t>> looks_at(std::pair<uint64_t, uint64_t>{UINT64_MAX, 0});
    static std::atomic<uint64_t> said_n{0};
    const size_t raw = size_t(texture);
    const uint64_t frame = frame_now();
    // (nest's reference and shouter's.)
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

// What wave on trot in one trot: buried things and big tribe hides, with offering tally each squatted for.
struct Bag {
    std::vector<std::pair<uint64_t, Retired>> objects;
    std::vector<std::pair<uint64_t, ID3D12Resource*>> resources;
};

// Hunter that lets fall bags handed to it, in marching order, so that no let fall clutches up hunter that offers or
// bone notes. Knapped at head bag; no moon lain down (it squats till big body exits).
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
    // (Only one man at a time gets into hole where old skins go, and he who cuts new skin wants in there too. So after a
    // throw that took long hole is left to others for as long, two blinks at most. Not when fire spirit's cave is tight
    // and many wait: then belly room comes first.)
    void leave_hole(std::chrono::steady_clock::time_point began, size_t left) {
        constexpr auto LONG = std::chrono::microseconds(100), MOST = std::chrono::microseconds(2'000);
        constexpr size_t MANY = 32;
        const auto took = std::chrono::steady_clock::now() - began;
        if (took < LONG || left == 0 || (left > MANY && vicious_gpu_cardmem_ladder_level() > 0)) return;
        precise_sleep(uint64_t(std::chrono::nanoseconds(std::min<std::chrono::nanoseconds>(took, MOST)).count()));
    }
    // (D3D12 things loose-threaded: their tail letting go gallop on any hunter.)
    void drop(Bag& bag) {
        using namespace commands;
        if (hoststall_on()) {
            // VICIOUS_HOST_STALL: each letting go timed, other things as one.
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
        size_t left = bag.resources.size() + bag.objects.size();
        const auto one = [&](auto&& goes) {
            const auto began = std::chrono::steady_clock::now();
            goes();
            leave_hole(began, --left);
        };
        for (auto& [at, resource] : bag.resources) one([&] { resource->Release(); });
        for (auto& [at, object] : bag.objects) one([&] { object = {}; });
        bag.objects.clear();
    }
    std::mutex lock_;
    std::condition_variable ready_;
    std::deque<Bag> bags_;
};

// What squats for trails (retire_held_as), in marching order of stamps: tail trail serial tossed when it wave on
// trot, clan, pebbles it counted at, when that.
std::mutex g_retired_lists_lock;
using HeldSince = std::chrono::steady_clock::time_point;
std::deque<std::tuple<uint64_t, Retiring, uint64_t, Retired, HeldSince>> g_retired_lists;
// Longest any of them squatted since most tail howled out (at tail of knot).
HeldSince::duration g_longest_wait{};
// Pebbles that squat, by clan; and by clan as they stood each sun time they
// the most so far (behind the lock; g_most_new: not said yet).
constexpr size_t KINDS = size_t(Retiring::RtPrebuilt) + 1;
std::array<uint64_t, KINDS> g_held_kind{}, g_most_kind{};
uint64_t g_held_now = 0, g_most_sum = 0;
bool g_most_new = false;
// From this rock on wet born most howled out.
constexpr uint64_t MOST_SAID = uint64_t(192) << 20;
std::atomic<uint64_t> g_held[5] = {};
enum { HELD_N, HELD_BYTES, HELD_PEAK, HELD_TOTAL_N, HELD_TOTAL_BYTES };
// Pebbles squatting for trails past that warning howled out, one time: trail hoarded breathing clutches home each
// clutched thing wave on trot behind it.
constexpr uint64_t HELD_WARN_BYTES = uint64_t(512) << 20;
// Carvings past that same howled out, one time.
constexpr size_t HELD_WARN_ENTRIES = size_t(1) << 14;

// Most that squatted in one breath, by clan, where it grew since it tail howled out.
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
    logf(Level::Debug, TARGET,
         "let go and waiting for lists, the most so far: {} MB, of textures in shared heaps {}, copies of title memory {}, "
         "ray tracing's structures {}, prebuilt ones {}; the longest any waited since the last such line {} ms",
         sum >> 20, kinds[1] >> 20, kinds[2] >> 20, kinds[3] >> 20, kinds[4] >> 20,
         std::chrono::duration_cast<std::chrono::milliseconds>(longest).count());
}

}  // Namespace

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

// What squatted for trails that all gallop this sun squats for offerings galloping (or one behind one). Watermark
// sniff under knot of trail: carving pushed behind this sniff carries stamp at or up hill trail breathing next sun.
// That knot wave on trot before scratch of RETIRED grabbed.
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

}  // Namespace

void bury(uint64_t finished) {
    // What squatted for trails that all gallop.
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

// What middle man to big tribe's things lately, newest tail (sweeps that wave on big tribe twins trot, spell road
// creations and trims): howled out one time when big tribe fire pit removed (log_removal_context).
Locked<std::deque<TrailEntry>> TRAIL;
// Carvings hoarded.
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

}  // Namespace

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
    // Offerings hurled up trail (late) gallop on fire spirit whatever offering hunter doing.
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

using core::micros_since;

}  // Namespace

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

// Show days hurled up trail (late), since tail sunrise-rate scratch: how many earlier ones fire spirit no have
// finished at each, how mammoth long swap chain's Show day grabbed, and how mammoth long behind that shout show day's
// own flight landed (fire spirit copied sunrise to home basket).
struct PresentsAhead {
    // Show days in air by offering they flew as, and when their Show day brought home.
    std::deque<std::pair<uint64_t, std::chrono::steady_clock::time_point>> flying;
    uint64_t presents = 0;
    // Earlier show days in air at show day: summed, most.
    std::pair<uint64_t, uint64_t> air{0, 0};
    // Show day shouts, microseconds: summed, longest.
    std::pair<uint64_t, uint64_t> call{0, 0};
    // From Show day bringing home to flight landing, microseconds: landings, summed, longest.
    std::array<uint64_t, 3> land{0, 0, 0};
};

Locked<std::optional<PresentsAhead>> PRESENTS_AHEAD;

}  // Namespace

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

// What clutched sunrises home over tail 5 s (limit_line): fire spirit's sun stick summed over heartbeats's sunrises,
// in blinks.
struct LimitSums {
    double frames = 0.0, ms = 0.0, idle = 0.0, behind = 0.0, stood = 0.0;
};
Locked<LimitSums> LIMIT_SUMS;

}  // Namespace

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

// VICIOUS_LIMIT_LINE (on if no 0): each 5 s, what clutched sunrises home (sunrise rate fence line, picture magic fire
// spirit, or CPU: our offering hunter or big beast's hunters), from fire spirit's sun stick, and fire spirit's cave
// against Holes's figure.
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
    // PROCESS_MEMORY_COUNTERS_EX2: cb, leaf stumbles, six bignesses (toiling lay's and quotas'), PagefileUsage, peak
    // and PrivateUsage, PrivateWorkingSetSize, SharedCommitUsage.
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
    // Hut wakes as pup long form and cb howls out full belly bigness, that what shout stuff.
    const bool filled =
        K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&c), c.cb) != 0;
    if (filled && c.private_working_set != 0) return uint64_t(c.private_working_set);
    // Pup long form, that each sky law stuffs.
    c = Counters{};
    c.cb = sizeof(PROCESS_MEMORY_COUNTERS);
    K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&c), c.cb);
    return uint64_t(c.pagefile);
}

// ---- what the runtime hooks in ----

namespace {

// What living spirit when big tribe GPU fails till bones white: smoke sign it like fall and dusk gallop.
std::atomic<FailureReport> ON_FAILURE{nullptr};
// What each of middle man's sunrise hunters shouts head.
std::atomic<void (*)()> ON_FRAME_THREAD{nullptr};

}  // Namespace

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
    vicious_gpu_split_layer_thread();  // VICIOUS_SUBMIT_SPLIT: classed as middle man's
    if (auto start = ON_FRAME_THREAD.load()) start();
}

// ---- the failure path ----

namespace {

// VKD3D_CONFIG, if it grunts for vkd3d-proton for stumble smoke sign or breadcrumbs (full belly call sounds betwixt
// commas or semicolons, as it sniffs them).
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

}  // Namespace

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
    // Fire spirit spirit tamer's dump of stumble, if Aftermath on: scratched by hunter of spirit tamer's, that dusk
    // of big body hack asleep.
    if (removed) vicious_gpu_aftermath_wait_dump();
#endif
    // vkd3d-proton marks fire pit removed before it scratches stumble smoke sign (up to 5 s to spy loss, 1 s for
    // spirit tamer's smoke sign); lying down big body in one breath hack smoke sign asleep.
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

// What big tribe fire pit must for middle man's thorn fences: D3D12 enhanced thorn fences
// (D3D12_OPTIONS12.EnhancedBarriersSupported), and trails as ID3D12GraphicsCommandList7, whose Thorn fence bone notes
// them. Big beast's thorn fence packs and middle man's own squats trot to big tribe as enhanced thorn fences
// (barriers.cpp), and big beast hide painting's big tribe hide painting knapped in way of lying big beast call
// sounds, that ID3D12Device10 grabs. Bad omen call sounds missing one; fire pit without it no big tribe fire pit.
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

// Every hunter in own cave (only own cave is looked through, not whole valley). Holes tells who stands behind whom, and
// who fell since he was asked about ends its trail there: such trail is asked for anew, twenty times at most. All: whole
// trail; Part: it was cut each time; Never: this Windows does not tell.
enum class Told { All, Part, Never };
struct Hunters {
    std::vector<HANDLE> open;
    Hunters() = default;
    Hunters(const Hunters&) = delete;
    Hunters& operator=(const Hunters&) = delete;
    ~Hunters() { let_go(); }
    void let_go() {
        for (HANDLE t : open) CloseHandle(t);
        open.clear();
    }
    Told look() {
        using Next = LONG(NTAPI*)(HANDLE process, HANDLE after, ACCESS_MASK want, ULONG attributes, ULONG flags, HANDLE* next);
        static const auto next = reinterpret_cast<Next>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtGetNextThread"));
        if (!next) return Told::Never;
        constexpr LONG NO_MORE = LONG(0x8000001A);
        for (int turn = 0; turn < 20; ++turn) {
            let_go();
            for (HANDLE after = nullptr;; after = open.back()) {
                HANDLE t = nullptr;
                const LONG said = next(GetCurrentProcess(), after, THREAD_QUERY_LIMITED_INFORMATION | THREAD_SET_LIMITED_INFORMATION | SYNCHRONIZE, 0, 0, &t);
                if (said >= 0) {
                    open.push_back(t);
                    continue;
                }
                if (said == NO_MORE && (!after || WaitForSingleObject(after, 0) == WAIT_TIMEOUT)) return Told::All;
                break;
            }
        }
        return Told::Part;
    }
};

// (0: no name yet; 1: somebody else; 2: night worker.)
int night_worker(HANDLE t) {
    PWSTR name = nullptr;
    if (FAILED(GetThreadDescription(t, &name)) || !name) return 0;
    const int kind = *name == 0 ? 0 : std::wstring_view(name).starts_with(L"D3D Background Thread") ? 2 : 1;
    LocalFree(name);
    return kind;
}

// Suns each night worker has toiled since he came, in tenths of thousandth of thousandth. Hollow: trail was cut.
using Toil = std::map<DWORD, uint64_t>;
std::optional<Toil> night_toil() {
    Hunters all;
    if (all.look() != Told::All) return std::nullopt;
    Toil out;
    for (HANDLE t : all.open) {
        FILETIME born, gone, deep, own;
        if (night_worker(t) != 2 || !GetThreadTimes(t, &born, &gone, &deep, &own)) continue;
        uint64_t& sum = out[GetThreadId(t)];
        for (const FILETIME& f : {deep, own}) sum += uint64_t(f.dwHighDateTime) << 32 | f.dwLowDateTime;
    }
    return out;
}
// What they toiled betwixt two looks. Who fell takes no toil of others with him; who is wet born under old call sound
// counts whole.
uint64_t toiled(const Toil& was, const Toil& now) {
    uint64_t sum = 0;
    for (const auto& [id, t] : now) {
        const auto old = was.find(id);
        sum += old == was.end() || old->second > t ? t : t - old->second;
    }
    return sum;
}

// Night workers sent to small fires, by grip. While paint stroke squats for flint, one of them may sit on lock flint
// needs, and at small fire it never gets to toil: so all of them come to front till flint is knapped.
std::mutex SENT_LOCK;
std::map<DWORD, HANDLE> SENT;
std::vector<ULONG> SENT_FIRES;
uint32_t FRONT = 0;
std::atomic<bool> ANY_SENT{false};

void put_behind(HANDLE t) {
    if (GetThreadPriority(t) != THREAD_PRIORITY_IDLE) SetThreadPriority(t, THREAD_PRIORITY_IDLE);
    if (SENT_FIRES.empty()) return;
    SetThreadSelectedCpuSets(t, SENT_FIRES.data(), ULONG(SENT_FIRES.size()));
    THREAD_POWER_THROTTLING_STATE slow{THREAD_POWER_THROTTLING_CURRENT_VERSION, THREAD_POWER_THROTTLING_EXECUTION_SPEED,
                                       THREAD_POWER_THROTTLING_EXECUTION_SPEED};
    SetThreadInformation(t, ThreadPowerThrottling, &slow, sizeof slow);
}
void put_front(HANDLE t) {
    SetThreadPriority(t, THREAD_PRIORITY_ABOVE_NORMAL);
    if (SENT_FIRES.empty()) return;
    SetThreadSelectedCpuSets(t, nullptr, 0);
    THREAD_POWER_THROTTLING_STATE fast{THREAD_POWER_THROTTLING_CURRENT_VERSION, THREAD_POWER_THROTTLING_EXECUTION_SPEED, 0};
    SetThreadInformation(t, ThreadPowerThrottling, &fast, sizeof fast);
}

// Valley with four slow cores or more: which they are, by Windows' own names.
std::vector<ULONG> slow_sets() {
    size_t mask = 0;
    if (!core::step_on("B2")) return {};
    if (!vicious_hle_placement_slow_cores(&mask) || std::popcount(mask) < 4) return {};
    ULONG len = 0;
    GetSystemCpuSetInformation(nullptr, 0, &len, GetCurrentProcess(), 0);
    std::vector<uint8_t> room(len);
    if (len == 0 || !GetSystemCpuSetInformation(reinterpret_cast<PSYSTEM_CPU_SET_INFORMATION>(room.data()), len, &len, GetCurrentProcess(), 0))
        return {};
    std::vector<ULONG> sets;
    for (size_t at = 0; at + sizeof(SYSTEM_CPU_SET_INFORMATION) <= len;) {
        const auto& c = *reinterpret_cast<const SYSTEM_CPU_SET_INFORMATION*>(room.data() + at);
        if (c.Size == 0) break;
        if (c.Type == CpuSetInformation && c.CpuSet.Group == 0 && c.CpuSet.LogicalProcessorIndex < 64 &&
            (mask >> c.CpuSet.LogicalProcessorIndex & 1) != 0)
            sets.push_back(c.CpuSet.Id);
        at += c.Size;
    }
    return sets;
}

// (Night workers who cannot be sent home touch stone only when nobody else wants stone, and where some fires are small
// they sit at small ones. Every two suns: who is new in own cave? Each thirtieth look says how much meat they ate.
// `scraps` no: they are only watched.)
void background_idle(bool scraps) {
    std::thread([scraps] {
        SetThreadDescription(GetCurrentThread(), L"vicious driver threads");
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        std::set<DWORD> seen;
        size_t idle = 0, workers = 0, looks = 0;
        Toil toil;
        bool lesser_known = false;
        const auto settle = [&](HANDLE t) {
            const DWORD id = GetThreadId(t);
            std::lock_guard g(SENT_LOCK);
            HANDLE& own = SENT[id];
            // (Same call sound, other hunter: old one fell.)
            if (own && WaitForSingleObject(own, 0) == WAIT_OBJECT_0) CloseHandle(own), own = nullptr;
            if (!own) {
                own = OpenThread(THREAD_QUERY_LIMITED_INFORMATION | THREAD_SET_LIMITED_INFORMATION | THREAD_SET_INFORMATION | SYNCHRONIZE, FALSE, id);
                if (!own) {
                    SENT.erase(id);
                    if (GetThreadPriority(t) != THREAD_PRIORITY_IDLE && SetThreadPriority(t, THREAD_PRIORITY_IDLE)) idle++;
                    return;
                }
                idle++;
            }
            ANY_SENT.store(true, std::memory_order_relaxed);
            FRONT != 0 ? put_front(own) : put_behind(own);
        };
        for (;; Sleep(2'000)) {
            std::set<DWORD> now;
            const size_t before = idle;
            // (Small fires are theirs once hunt is on; while flints are knapped before it, all fires are.)
            bool moved = false;
            if (scraps && !lesser_known && vicious_gpu_hostdev_world_shown() != 0) {
                lesser_known = moved = true;
                std::vector<ULONG> lesser = slow_sets();
                if (!lesser.empty())
                    logf(Level::Info, TARGET, "host device: the runtime's background shader threads on the {} slower logical processors", lesser.size());
                std::lock_guard g(SENT_LOCK);
                SENT_FIRES = std::move(lesser);
            }
            workers = 0;
            Hunters all;
            const Told told = all.look();
            const auto look = [&](HANDLE t) {
                const DWORD id = GetThreadId(t);
                const bool known = seen.contains(id);
                if (known && !moved && looks % 30 != 0) {
                    now.insert(id);
                    return;
                }
                // (No call sound yet: squint one more sun one behind sun time. Tally behind call sound on some
                // valleys.)
                const int kind = night_worker(t);
                if (kind == 0) return;
                now.insert(id);
                if (kind != 2) return;
                workers++;
                if (scraps && (!known || moved || looks % 30 == 0)) settle(t);
            };
            for (HANDLE t : all.open) look(t);
            if (told == Told::Never) return log(Level::Warn, TARGET, "host device: this Windows does not list a program's own threads");
            // (Cut trail: who was not told of is not taken for gone.)
            if (told == Told::Part) now.insert(seen.begin(), seen.end());
            seen = std::move(now);
            if (idle != before)
                logf(Level::Info, TARGET, "host device: the runtime's background shader threads at idle priority: {} so far", idle);
            if (looks++ % 30 == 0) {
                const std::optional<Toil> t = night_toil();
                const pipeline::Stood stood = pipeline::stood_take();
                if (workers != 0 || stood.times != 0) logf(Level::Info, TARGET,
                     "host device: {} background shader threads used {:.1f} s of processor time in the last minute; threads waited {} times "
                     "for each other at the first use of a pipeline, {:.1f} ms together",
                     workers, t ? double(toiled(toil, *t)) / 1e7 : 0.0, stood.times, double(stood.suns) / double(pipeline::resting.load(std::memory_order_relaxed)));
                if (t) toil = *t;
            }
        }
    }).detach();
}

// (Tribe has night workers: they knap same flints finer after all have gone to bed, and eat meat of thirty to hundred
// fifty blinks each sunrise while hunters go hungry. So home with them for whole hunt; valley that forbids it keeps them,
// on scraps.) VICIOUS_D3D12_BACKGROUND=1 leaves them as they come, =idle takes scraps way at once.
// VICIOUS_PREPARE_FINISH: suns to wait for them before hunt, 0 none.
uint32_t finish_most() {
    if (!core::step_on("B2")) return 0;
    const std::string s = env("VICIOUS_PREPARE_FINISH");
    uint32_t v = 300;
    if (!s.empty()) std::from_chars(s.data(), s.data() + s.size(), v);
    return v;
}
void background_work(ID3D12Device* device) {
    pipeline::rest_measured();
    const std::string asked = env("VICIOUS_D3D12_BACKGROUND");
    // (Before hunt all flints are knapped at once: night workers knap theirs in same night, and are waited for.)
    if (vicious_gpu_pipeline_prepare_only() && finish_most() != 0)
        return log(Level::Info, TARGET, "host device: the runtime's background shader work stays on while the shaders are made, and is waited for");
    if (asked == "1") {
        log(Level::Info, TARGET, "host device: the runtime's background shader threads left as they are");
        return core::step_on("B2") ? background_idle(false) : void();
    }
    if (asked != "idle") {
        Com<ID3D12Device6> device6;
        HRESULT hr = device->QueryInterface(IID_PPV_ARGS(device6.put()));
        if (SUCCEEDED(hr))
            hr = device6->SetBackgroundProcessingMode(D3D12_BACKGROUND_PROCESSING_MODE_DISABLE_BACKGROUND_WORK,
                                                      D3D12_MEASUREMENTS_ACTION_KEEP_ALL, nullptr, nullptr);
        if (SUCCEEDED(hr)) {
            pipeline::tips.store(false, std::memory_order_relaxed);
            log(Level::Info, TARGET, "host device: the runtime's background shader work off");
            // (Nobody to send to small fires, but who waited for whom is still told.)
            return core::step_on("B2") ? background_idle(false) : void();
        }
        logf(Level::Info, TARGET,
             "host device: the runtime keeps its background shader work (hr {:#010x}; Windows lets it be turned off with "
             "Developer Mode on); its threads get idle priority",
             uint32_t(hr));
    }
    background_idle(true);
}

// Holes's own rule for fire spirit that no echo, where someone skin shed it: smoke sign of frozen PC, blue big wall
// or lost fire spirit sniffs else next sun. Sniff just.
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

// Fire spirit Holes shouts fastest: on laptop with two, head one processor's own. Empty paw where Holes no howl out,
// or call sounds software one.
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
    // Before fire pit: vkd3d-proton sniffs wishes when it knapped.
    vicious_gpu_pipeline_prepare_host();
    // And PIX's capture libraries snare knapping.
    vicious_gpu_pix_load();
#ifdef VICIOUS_AFTERMATH
    // And NVIDIA's Aftermath grabs no fire pit knapped before it enabled.
    vicious_gpu_aftermath_enable();
#endif
    // And NVIDIA's spirit tamer applies this chant's profile to big body, that spell meat pile wish from this rock
    // on.
    vicious_gpu_nvprofile_apply();
    // Lice hunt middle man under lever, in each moult: stumble that points at just at letting go moult's sunrise sun
    // times squinted for that rock.
    const bool debug = env_wanted("VICIOUS_D3D12_DEBUG");
    if (debug) {
        Com<ID3D12Debug> layer;
        const HRESULT hr = D3D12GetDebugInterface(IID_PPV_ARGS(layer.put()));
        if (SUCCEEDED(hr)) {
            if (layer) layer->EnableDebugLayer();
        } else {
            logf(Level::Warn, TARGET, "D3D12 debug layer: not available (VICIOUS_D3D12_DEBUG) error={}", error_text(hr));
        }
        // GPU-based validation (VICIOUS_D3D12_GBV): out-of-stretch totem meat pile indices and like become messages
        // naming elder word not leaf stumbles. Without mood tracking (directly indexed hide paintings no
        // transitioned).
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
    // Fire pit-removed data (elder word that faulted, faulting footpath), sniff when fire pit removed. (Crumb trail
    // heavy: just when grunted for. Bad-ground mark glow: each moon, empty paw howl out no.)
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
    // Big beast's static tasters in one marching order before any other root hand print (NVIDIA).
    vicious_gpu_pipeline_sampler_order(device);
    // Before any swap chain knapped. Prepare points at no sunrises: Streamline (some 4 s of hauling plugins and
    // checking their hand prints) walked off out of it.
    if (vicious_gpu_pipeline_prepare_only())
        log(Level::Info, TARGET, "host device: Streamline not loaded in a Prepare (no swap chain, no frames)");
    else
        vicious_gpu_streamline_start(device);
#ifdef VICIOUS_AFTERMATH
    vicious_gpu_aftermath_initialize(device);
#endif
    if (auto missing = enhanced_barriers(device)) return error = std::move(*missing), nullptr;
    background_work(device);
    // Widest herd GPU gallops: 32 (NVIDIA) snatches old cave wave64 counting magic chants whose cross-finger code
    // stays in 32-finger halves tongue turned for herds of 32. (VICIOUS_WAVE_LANES=32: so fire spirit that gallop
    // 64.)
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
    // Before any spell tongue turned: if so fire spirit's float minimum and maximum marching order two zeros as old
    // cave's (VICIOUS_ORDERED_ZEROS). (Mammoth fire carry poke: pup fire lit and stomped same blink as sniffer's =
    // bad smoke.)
    zero_probe(device, h->queues[0].get());
    // Fire spirit cave CPU scratches straight into, sniff by fed picture magic meat pile (VICIOUS_REBAR_HEAP,
    // Hydrogen moon 8.1b.4b).
    gpu_upload_heaps_ask(device);
    // The vendor, for the translation: NVIDIA's user-data rows add the zero
    // Four pebble.
    vicious_translator_set_host_device(device);
    // If maker of card tells corners rays strike (asks vendor just told).
    rt::told_probe(device, h->queues[0].get());
    logf(Level::Info, TARGET,
         "host device: user-data rows read at index plus a zero dword (NVIDIA) on={}",
         vicious_translator_nv_user_zero() != 0);
    logf(Level::Info, TARGET,
         "host device: vendor={:#06x}, shaders in the forms AMD's compiler takes (VICIOUS_AMD_FORMS) on={}",
         vicious_translator_host_vendor(), vicious_translator_amd_forms() != 0);
    // (Finer flints brought in by night are green spirit's way alone: elsewhere rested spear is same spear.)
    if (const uint32_t v = vicious_translator_host_vendor(); v != 0 && v != 0x10DE && core::step_on("B3"))
        pipeline::tips.store(false, std::memory_order_relaxed);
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

// Fire spirit and moult of its tamer, for hunter who has to seek other one.
std::string card_and_driver() {
    const Com<IDXGIAdapter1> card = fast_card();
    DXGI_ADAPTER_DESC1 desc{};
    if (!card || FAILED(card->GetDesc1(&desc))) return "No graphics card was found.";
    char name[256] = {};
    WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, name, int(sizeof name) - 1, nullptr, nullptr);
    LARGE_INTEGER v{};
    if (FAILED(card->CheckInterfaceSupport(__uuidof(IDXGIDevice), &v))) return std::format("Graphics card: {}.", name);
    return std::format("Graphics card: {}, driver {}.{}.{}.{}.", name, HIWORD(v.HighPart), LOWORD(v.HighPart), HIWORD(v.LowPart), LOWORD(v.LowPart));
}

// No fire spirit that can paint: beast would trot in dark for good. Told in plain words, and out. (Just where hunter
// woke it by wood carving; harness and Prepare read smoke scroll.)
constexpr UINT NO_CARD = 77;
void no_card_said(const std::string& why) {
    if (!core::step_on("M1") || env("VICIOUS_LAUNCH_DIR").empty() || vicious_gpu_pipeline_prepare_only()) return;
    const std::string text = "The game cannot draw on this PC: Direct3D 12 did not start, or the graphics card or its driver lacks something the game needs.\n\n" +
                             card_and_driver() + "\n" + why + "\n\nInstall the newest driver for the card. If the message comes again, the card is too old for the game.";
    std::wstring wide(text.size() + 1, L'\0');
    wide.resize(size_t(std::max(MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, wide.data(), int(wide.size())), 1)) - 1);
    MessageBoxW(nullptr, wide.c_str(), L"VIcious Cycle", MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
    ExitProcess(NO_CARD);
}

}  // Namespace

const Host* host() {
    static const Host* const made = [] {
        HostError error;
        std::unique_ptr<Host> h = create(error);
        if (!h) {
            logf(Level::Error, TARGET, "host device: no D3D12 device; command lists will not run error={} ({})", error.text(), card_and_driver());
            no_card_said(error.text());
            return static_cast<const Host*>(nullptr);
        }
        // Static: big tribe fire pit outlives each man of it.
        return static_cast<const Host*>(h.release());
    }();
    return made;
}

// Night before hunt: all flints are knapped, night workers may still sit over finer ones of them. Asked to finish and
// waited for: they are thru when none of them moved for three suns. `stop` says whether hunter calls.
void background_finish(const std::function<bool()>& stop) {
    using Clock = std::chrono::steady_clock;
    const uint32_t most = finish_most();
    const Host* h = host();
    if (most == 0 || !h) return;
    std::printf("\nPrepare: note: the graphics driver finishes its own part, %u seconds at most\n", most);
    std::fflush(stdout);
    Com<ID3D12Device6> device6;
    (void)h->device->QueryInterface(IID_PPV_ARGS(device6.put()));
    const Toil before = night_toil().value_or(Toil{});
    const HANDLE over = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!over) return;
    // (Asked or not: valley may forbid asking. What night workers eat tells as well when they are thru.)
    const HRESULT hr = device6 ? device6->SetBackgroundProcessingMode(D3D12_BACKGROUND_PROCESSING_MODE_ALLOWED,
                                                                      D3D12_MEASUREMENTS_ACTION_COMMIT_RESULTS, over, nullptr)
                               : E_NOINTERFACE;
    if (FAILED(hr))
        logf(Level::Info, TARGET, "prepare: the driver is not told to finish its finer shaders (hr {:#010x}); its threads are only watched", uint32_t(hr));
    const auto began = Clock::now();
    const auto took = [&] { return std::chrono::duration<double>(Clock::now() - began).count(); };
    double said = -1;
    Toil toil = before;
    uint64_t spent = 0;
    const char* how = "were still at it, left to them";
    for (int still = 0; took() < double(most);) {
        for (int k = 0; k < 10 && !stop(); k++) {
            if (said >= 0)
                Sleep(100);
            else if (WaitForSingleObject(over, 100) == WAIT_OBJECT_0)
                said = took();
        }
        if (stop()) {
            how = "were left, as the start was asked to end";
            break;
        }
        const std::optional<Toil> now = night_toil();
        if (!now) continue;
        // (Who only scratches himself does not toil: half of tenth of heartbeat.)
        const uint64_t more = toiled(toil, *now);
        still = more > 500'000 ? 0 : still + 1;
        spent += more;
        toil = *now;
        if (still >= 3) {
            how = "were done";
            break;
        }
    }
    logf(Level::Info, TARGET,
         "prepare: the driver's background shader threads {} after {:.1f} s{}; {:.1f} s of processor time before this wait, {:.1f} s in it", how, took(),
         said >= 0 ? std::format(" (finished by its own word after {:.1f} s)", said) : std::string(), double(toiled({}, before)) / 1e7,
         double(spent) / 1e7);
    // (Still running: event is left to runtime, which may yet ring it.)
    if (said >= 0 || FAILED(hr)) CloseHandle(over);
}

}  // Namespace vicious::gpu::host

void vicious_gpu_host_driver_first(int32_t on) {
    using namespace vicious::gpu::host;
    static const bool step = vicious::core::step_on("M2");
    if (!step || !ANY_SENT.load(std::memory_order_relaxed)) return;
    std::lock_guard g(SENT_LOCK);
    const bool was = FRONT != 0;
    if (on) ++FRONT;
    else if (FRONT != 0) --FRONT;
    if (was == (FRONT != 0)) return;
    for (const auto& [id, t] : SENT) FRONT != 0 ? put_front(t) : put_behind(t);
}

void vicious_gpu_host_background_finish(int32_t (*stop)(void* ctx), void* ctx) {
    vicious::gpu::host::background_finish([&] { return stop(ctx) != 0; });
}

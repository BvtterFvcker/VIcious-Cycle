// Diagnostics: what each host descriptor shows, and the descriptors that
// show a host object the host has destroyed.
//
// A descriptor holds no reference: a slot that shows a texture stays as it
// was written when the texture is destroyed, and a program that reads it
// then reads memory the card has unmapped, a page fault of the card. The
// layer keeps a slot's texture alive by a reference beside the slot
// (cpp\gpu\descriptor\host.cpp, the heap's kept references; a list's and a
// staged view's own). This record does not rest on those references: every
// write of a view descriptor tells it the object written (wrote), and the
// host tells it each such object's end (the host's watch_shown). A
// descriptor that shows the object then is one the references missed: it is
// said with the place that wrote it (gone), counted until it is written
// again, and said again when a stage's list of slots names it (listed): that
// stage's program reads the destroyed object. A slot its list gave back
// (given) is nobody's until it is written again: an object that ends while
// only such slots show it is no fault, but a list that names one still is.
//
// In a build without diagnostics the functions are empty.
#include <windows.h>

#include <d3d12.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <format>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "bridge/gpu.h"
#include "bridge/gpuhost.h"
#include "bridge/gpupresent.h"
#include "gpu/common.h"

#ifdef VICIOUS_DIAGNOSTICS
namespace vicious::gpu::present {
namespace {

using vicious::gpu::Level;
using vicious::gpu::log;

constexpr std::string_view TARGET = "vicious_gpu::shows";

// A descriptor's last write of an object.
struct Shown {
    size_t object = 0;
    std::string_view by;
    uint64_t frame = 0;
    // Whether the slot was given back since.
    bool given = false;
};

// A descriptor that shows a destroyed object.
struct Stale {
    std::shared_ptr<const std::string> shape;
    std::string_view by;
    // The frames of the write and of the object's end.
    std::array<uint64_t, 2> frames{};
    // Whether the slot had been given back by the object's end.
    bool given = false;
    // Whether a list that names it was said.
    bool said = false;
};

// A host view heap's slots, for a descriptor's place: its first handle, the
// handles' step, and where its title slots, its lists' single slots and its
// staged views end.
struct Heap {
    size_t cpu = 0;
    size_t step = 0;
    std::array<uint32_t, 3> ends{};
};

struct Record {
    // By descriptor handle.
    std::unordered_map<size_t, Shown> shown;
    // By object, from its first write into a descriptor to its end: the
    // descriptors that show it now.
    std::unordered_map<size_t, uint32_t> objects;
    std::unordered_map<size_t, Stale> stale;
    std::vector<Heap> heaps;
};

std::mutex RECORD_LOCK;
std::optional<Record> RECORD;
// The stale descriptors now (Record::stale's size).
std::atomic<size_t> STALE{0};
// Since the start: objects destroyed while a descriptor showed them, those
// descriptors, the ones written again since, and binds whose list named one.
std::atomic<uint64_t> N[4];
constexpr size_t N_OBJECTS = 0, N_SLOTS = 1, N_REWRITTEN = 2, N_LISTED = 3;
// The lines said of each kind.
constexpr uint64_t SAID_MOST = 600;

uint64_t frame_now() { return std::atomic_ref<uint64_t>(vicious_gpu_frame_count).load(std::memory_order_relaxed); }

// Where the descriptor at `at` is.
std::string place(const std::vector<Heap>& heaps, size_t at) {
    for (const Heap& h : heaps) {
        if (at < h.cpu) continue;
        const size_t index = (at - h.cpu) / std::max<size_t>(h.step, 1);
        if (uint64_t(index) >= uint64_t(h.ends[2])) continue;
        const uint32_t i = uint32_t(index);
        const char* region = i < h.ends[0]   ? "a title slot"
                             : i < h.ends[1] ? "a single slot of a list's"
                                             : "a staged view's slot";
        return std::format("slot {} ({})", i, region);
    }
    return std::format("a descriptor of another heap at {:#x}", at);
}

std::string joined(const std::vector<std::string>& parts, std::string_view between) {
    std::string out;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i) out += between;
        out += parts[i];
    }
    return out;
}

void wrote(size_t at, ID3D12Resource* object, std::string_view by) {
    const uint64_t frame = frame_now();
    const size_t raw = reinterpret_cast<size_t>(object);
    bool first = false;
    {
        std::lock_guard held(RECORD_LOCK);
        Record& r = RECORD ? *RECORD : RECORD.emplace();
        if (const auto it = r.stale.find(at); it != r.stale.end()) {
            if (!it->second.given) N[N_REWRITTEN].fetch_add(1, std::memory_order_relaxed);
            r.stale.erase(it);
            STALE.store(r.stale.size(), std::memory_order_relaxed);
        }
        std::optional<Shown> old;
        if (const auto it = r.shown.find(at); it != r.shown.end()) old = it->second;
        if (raw == 0)
            r.shown.erase(at);
        else
            r.shown[at] = Shown{raw, by, frame};
        if (old && old->object == raw) return;
        if (old)
            if (const auto it = r.objects.find(old->object); it != r.objects.end() && it->second > 0) --it->second;
        if (raw == 0) return;
        if (const auto it = r.objects.find(raw); it != r.objects.end()) {
            ++it->second;
        } else {
            r.objects.emplace(raw, 1);
            first = true;
        }
    }
    // The object's first descriptor: its end is told from here on. (The
    // caller holds the object, so it does not end before this.)
    if (first && object) {
        const D3D12_RESOURCE_DESC d = object->GetDesc();
        const std::string shape =
            std::format("{}x{}x{} levels={} format={} flags={:#x} dimension={}, object {:#x}", d.Width, d.Height,
                        d.DepthOrArraySize, d.MipLevels, int32_t(d.Format), int32_t(d.Flags), int32_t(d.Dimension), raw);
        vicious_gpu_hostdev_watch_shown(object, reinterpret_cast<const uint8_t*>(shape.data()), shape.size());
    }
}

}  // namespace
}  // namespace vicious::gpu::present

using namespace vicious::gpu::present;
#endif

extern "C" {

void vicious_gpu_shows_wrote(size_t at, void* object, const uint8_t* by, size_t by_len) {
#ifdef VICIOUS_DIAGNOSTICS
    wrote(at, static_cast<ID3D12Resource*>(object), std::string_view(reinterpret_cast<const char*>(by), by_len));
#else
    (void)at, (void)object, (void)by, (void)by_len;
#endif
}

#ifdef VICIOUS_DIAGNOSTICS

void vicious_gpu_shows_heap(uint64_t cpu64, uint32_t step, const uint32_t* bounds) {
    const size_t cpu = size_t(cpu64);
    const std::array<uint32_t, 3> ends{bounds[0], bounds[1], bounds[2]};
    std::lock_guard held(RECORD_LOCK);
    Record& r = RECORD ? *RECORD : RECORD.emplace();
    // The heap starts null: what the record has of handles in its range (a
    // heap made before in the same memory) is dropped.
    const size_t lo = cpu, hi = cpu + size_t(step) * size_t(ends[2]);
    const auto in = [&](size_t at) { return at >= lo && at < hi; };
    for (auto it = r.shown.begin(); it != r.shown.end();) {
        if (!in(it->first)) {
            ++it;
            continue;
        }
        if (const auto o = r.objects.find(it->second.object); o != r.objects.end() && o->second > 0) --o->second;
        it = r.shown.erase(it);
    }
    std::erase_if(r.stale, [&](const auto& kv) { return in(kv.first); });
    STALE.store(r.stale.size(), std::memory_order_relaxed);
    std::erase_if(r.heaps, [&](const Heap& h) { return in(h.cpu); });
    r.heaps.push_back(Heap{cpu, size_t(step), ends});
}

void vicious_gpu_shows_given(size_t at, uint32_t step, uint32_t n) {
    std::lock_guard held(RECORD_LOCK);
    if (!RECORD) return;
    for (uint32_t i = 0; i < n; ++i)
        if (const auto it = RECORD->shown.find(at + size_t(i) * step); it != RECORD->shown.end())
            it->second.given = true;
}

void vicious_gpu_shows_gone(size_t object, const char* shape_text, size_t len) {
    const std::string shape_s(shape_text, len);
    const uint64_t frame = frame_now();
    std::vector<std::string> said;
    size_t slots = 0;
    {
        std::lock_guard held(RECORD_LOCK);
        if (!RECORD) return;
        Record& r = *RECORD;
        const auto o = r.objects.find(object);
        if (o == r.objects.end()) return;
        const uint32_t n = o->second;
        r.objects.erase(o);
        if (n == 0) return;
        std::vector<std::pair<size_t, Shown>> at;
        for (const auto& [where, s] : r.shown)
            if (s.object == object) at.emplace_back(where, s);
        if (at.empty()) return;
        const auto shape = std::make_shared<const std::string>(shape_s);
        for (const auto& [where, s] : at) {
            r.shown.erase(where);
            r.stale[where] = Stale{shape, s.by, {s.frame, frame}, s.given, false};
            if (s.given) continue;
            if (++slots <= 12)
                said.push_back(std::format("{}, written {} in frame {}", place(r.heaps, where), s.by, s.frame));
        }
        STALE.store(r.stale.size(), std::memory_order_relaxed);
        if (slots == 0) return;
        N[N_OBJECTS].fetch_add(1, std::memory_order_relaxed);
        N[N_SLOTS].fetch_add(slots, std::memory_order_relaxed);
    }
    static std::atomic<uint64_t> SAID{0};
    if (SAID.fetch_add(1, std::memory_order_relaxed) < SAID_MOST)
        vicious::gpu::log(vicious::gpu::Level::Error, TARGET,
            std::format("descriptors of destroyed objects: the host destroyed {} in frame {} while {} descriptor(s) "
                        "showed it: {}",
                        shape_s, frame, slots, joined(said, "; ")));
}

int32_t vicious_gpu_shows_stale_any(void) { return STALE.load(std::memory_order_relaxed) != 0 ? 1 : 0; }

void vicious_gpu_shows_listed(const uint32_t* words, size_t n, uint64_t cpu, uint32_t step,
                              void (*program)(void* ctx, void (*sink)(void* sink_ctx, const uint8_t* text, size_t len),
                                              void* sink_ctx),
                              void* ctx) {
    if (STALE.load(std::memory_order_relaxed) == 0) return;
    const uint64_t frame = frame_now();
    std::vector<std::string> said;
    size_t named = 0;
    {
        std::lock_guard held(RECORD_LOCK);
        if (!RECORD) return;
        Record& r = *RECORD;
        for (size_t k = 0; k < n; ++k) {
            const uint32_t word = words[k];
            if (word & (1u << 31)) continue;
            const size_t at = size_t(cpu) + size_t(word) * size_t(step);
            const auto it = r.stale.find(at);
            if (it == r.stale.end()) continue;
            ++named;
            Stale& s = it->second;
            if (!s.said) {
                s.said = true;
                said.push_back(std::format("entry {}: {} shows {}, written {} in frame {}, destroyed in frame {}", k,
                                           place(r.heaps, at), *s.shape, s.by, s.frames[0], s.frames[1]));
            }
        }
    }
    if (named == 0) return;
    N[N_LISTED].fetch_add(1, std::memory_order_relaxed);
    static std::atomic<uint64_t> SAID{0};
    if (!said.empty() && SAID.fetch_add(1, std::memory_order_relaxed) < SAID_MOST) {
        std::string name;
        if (program)
            program(
                ctx,
                [](void* sink_ctx, const uint8_t* text, size_t len) {
                    static_cast<std::string*>(sink_ctx)->append(reinterpret_cast<const char*>(text), len);
                },
                &name);
        vicious::gpu::log(vicious::gpu::Level::Error, TARGET,
            std::format("descriptors of destroyed objects: in frame {} a bind of program {} reads a list of slots that "
                        "names {} of them (each said at its first bind): {}",
                        frame, name, named, joined(said, "; ")));
    }
}

void vicious_gpu_shows_line(void) {
    std::array<uint64_t, 4> n{};
    for (size_t i = 0; i < 4; ++i) n[i] = N[i].load(std::memory_order_relaxed);
    if (n[N_OBJECTS] == 0 && n[N_LISTED] == 0) return;
    size_t now = 0;
    std::map<std::pair<std::string, std::string_view>, uint32_t> kinds;
    {
        std::lock_guard held(RECORD_LOCK);
        if (!RECORD) return;
        const Record& r = *RECORD;
        for (const auto& [at, s] : r.stale) {
            if (s.given) continue;
            ++now;
            const std::string where = place(r.heaps, at);
            std::string region = where;
            if (const size_t open = where.find('('); open != std::string::npos) {
                region = where.substr(open + 1);
                while (!region.empty() && region.back() == ')') region.pop_back();
            }
            ++kinds[{region, s.by}];
        }
    }
    std::vector<std::string> list;
    for (const auto& [key, count] : kinds) list.push_back(std::format("{} {} written {}", count, key.first, key.second));
    vicious::gpu::log(vicious::gpu::Level::Debug, TARGET,
        std::format("  descriptors of destroyed objects (must be 0): since the start {} objects destroyed while {} "
                    "descriptors showed them, {} of those written again since, {} binds whose list of slots named one; "
                    "now {}: {}",
                    n[N_OBJECTS], n[N_SLOTS], n[N_REWRITTEN], n[N_LISTED], now,
                    list.empty() ? std::string("none") : joined(list, ", ")));
}

#endif  // VICIOUS_DIAGNOSTICS

}  // extern "C"

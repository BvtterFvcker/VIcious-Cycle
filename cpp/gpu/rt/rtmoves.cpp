// Prebuilt structures moved to a range of their own size (VICIOUS_RT_SHRINK,
// on unless 0).
//
// A build's range is the most its structure may take; the card says behind the
// build what it took, often half. A prebuilt structure (a rehydrate's) is
// built once and read for minutes, so it is copied, in the compacting mode, to
// a range of that size: the same structure, the same hits, in less of the
// card's memory. The ranges of structures built lately and of those moved are
// in separate buffers (Lease): the first empty again a few frames after a
// load, the second stay full. Where what left them leaves one of the second
// half empty and the others have room, what it holds is copied there and it
// goes.
//
// The order of a move:
// 1. A build's structure waits BUILT_FRAMES, and until the card has written
//    its size. A build into the range it has (`Writing`) keeps it from a move,
//    and a range being moved is not built into again (`Lease::moving`): what
//    is copied is whole and stays as it is.
// 2. The copies go on a list that builds a top level, before its builds, and
//    the card writes each copy's size behind them. The structure's record
//    still names the old range: every top level, recorded anywhere, reads it.
// 3. Once the card has written that size, and SEEN_FRAMES later, the record
//    names the new range, if it is still that structure's. Top levels made
//    from then on read it there. The old range is free when the last top level
//    and list that could read it are gone, as any range is.
#include "gpu/rt/rt.h"

#include "core/steps.h"
#include "gpu/letgo.h"

#include <atomic>
#include <deque>

namespace vicious::gpu::rt {

namespace {

constexpr uint64_t BUILT_FRAMES = 8, SEEN_FRAMES = 4, AGAIN_FRAMES = 30, GIVEN_UP_FRAMES = 1200;
constexpr uint32_t ASKS_MOST = 40;
// What one list copies at most.
constexpr uint64_t COPIED_MOST = 16ull << 20;
constexpr size_t COPIES_MOST = 64;
constexpr uint64_t LOOK_MS = 1000, NOT_YET_MS = 15000, LINE_MS = 30000;

struct Waiting {
    uint64_t name = 0;
    uint64_t due = 0;  // the frame it is looked at
    uint32_t asks = 0;
};

struct Moving {
    uint64_t name = 0;
    std::shared_ptr<Lease> from, to;
    uint64_t size = 0;  // the bytes copied
    bool shrunk = false;
    PostSlot written;
    uint64_t recorded = 0;  // the frame
    uint64_t seen = 0;      // the frame the card was seen to have made it; 0: not yet
};

struct Moves {
    std::deque<Waiting> waiting;
    std::vector<Moving> moving;
    uint64_t look_ms = 0, line_ms = 0;
    uint64_t moved = 0, from = 0, to = 0, packed = 0, dropped = 0;
};
// (taken inside the map's lock where both are held, never the reverse)
host::Locked<Moves>& MOVES = *new host::Locked<Moves>();
std::atomic<bool> ANY{false};

// The structure at `name`, if a move may copy it now.
Structure* movable(Map& m, uint64_t name) {
    auto e = m.find(name);
    if (e == m.end()) return nullptr;
    Structure& s = e->second;
    if (s.top || s.updatable || !s.lease || s.lease->cached.load(std::memory_order_relaxed) || s.lease->moving ||
        s.lease->writers != 0)
        return nullptr;
    return &s;
}

// 3. above, for the moves the card has made.
void land(Map& m, Moves& v, uint64_t frame) {
    std::erase_if(v.moving, [&](Moving& k) {
        if (k.seen == 0) {
            if (Structure::qword(k.written) == 0) {
                if (frame < k.recorded + GIVEN_UP_FRAMES) return false;
                // (its list never ran; the structure stays where it is)
                v.dropped += 1;
                return true;
            }
            k.seen = frame;
            return false;
        }
        if (frame < k.seen + SEEN_FRAMES) return false;
        auto e = m.find(k.name);
        if (e == m.end() || e->second.lease != k.from) {
            v.dropped += 1;
            return true;
        }
        const Structure& s = e->second;
        Structure now;
        now.resource = k.to->resource;
        now.gpu = k.to->gpu;
        now.size = k.to->len;
        now.lease = k.to;
        now.range = s.range;
        now.recorded = s.recorded;
        put(m, k.name, std::move(now));
        v.moved += k.shrunk ? 1 : 0;
        v.packed += k.shrunk ? 0 : 1;
        v.from += k.from->len;
        v.to += k.to->len;
        return true;
    });
}

// The structures to copy now, each range marked moving.
std::vector<Moving> picked(Map& m, Moves& v, uint64_t frame) {
    std::vector<Moving> out;
    uint64_t bytes = 0;
    const auto room = [&] { return out.size() < COPIES_MOST && bytes < COPIED_MOST; };
    for (size_t n = v.waiting.size(); n-- > 0 && room();) {
        Waiting w = v.waiting.front();
        if (w.due > frame) break;
        v.waiting.pop_front();
        Structure* s = movable(m, w.name);
        // (another took the name, or it was moved: that one waits by itself)
        if (!s || !s->compactable) continue;
        const std::optional<uint64_t> size = s->compacted_size();
        if (!size || frame < s->recorded + BUILT_FRAMES) {
            if (++w.asks < ASKS_MOST) {
                w.due = frame + AGAIN_FRAMES;
                v.waiting.push_back(w);
            }
            continue;
        }
        s->lease->moving = true;
        bytes += s->lease->len;
        Moving k;
        k.name = w.name;
        k.from = s->lease;
        k.size = *size;
        k.shrunk = true;
        out.push_back(std::move(k));
    }
    if (!out.empty() || !v.moving.empty()) return out;
    const uint64_t now = GetTickCount64();
    if (now < v.look_ms) return out;
    v.look_ms = now + LOOK_MS;
    const std::optional<uint64_t> slab = Lease::to_empty();
    if (!slab) return out;
    for (const auto& [name, held] : m) {
        if (!held.lease || held.lease->slab != *slab) continue;
        Structure* s = movable(m, name);
        if (!s) continue;
        s->lease->moving = true;
        Moving k;
        k.name = name;
        k.from = s->lease;
        k.size = s->lease->len;
        out.push_back(std::move(k));
    }
    return out;
}

}  // namespace

bool shrink_on() {
    static const bool on = [] {
        // (by old habit on NVIDIA fire spirits just, and not on youngest clan of them, 0x2900 to 0x2FFF: both that clan's
        // tamer and AMD's lost fire pit in twins of prebuilt huts)
        const std::string asked = trimmed(env("VICIOUS_RT_SHRINK"));
        const host::Host* h = host::host();
        DXGI_ADAPTER_DESC d{};
        const bool known = h && h->adapter && SUCCEEDED(h->adapter->GetDesc(&d));
        const bool v = asked.empty() ? known && d.VendorId == 0x10DE && !(d.DeviceId >= 0x2900 && d.DeviceId <= 0x2FFF && core::step_on("B1")) : asked != "0";
        logf(Level::Info, TARGET,
             "host ray tracing: prebuilt structures moved to ranges of their own size once built (VICIOUS_RT_SHRINK) "
             "on={}",
             v);
        return v;
    }();
    return on;
}

Writing::Writing(std::shared_ptr<Lease> lease) : lease_(std::move(lease)) { lease_->writers += 1; }
Writing::~Writing() {
    if (lease_) lease_->writers -= 1;
}

void moves_wait(uint64_t name) {
    MOVES.lock()->waiting.push_back(Waiting{name, host::frame_now() + BUILT_FRAMES, 0});
    ANY.store(true, std::memory_order_relaxed);
}

void moves(const host::HostList& l, ID3D12GraphicsCommandList4* l4) {
    if (!shrink_on() && core::step_on("B1")) {
        // (Nobody moves: how much camp they stand on is told all same.)
        static std::atomic<uint64_t> next{0};
        const uint64_t ms = GetTickCount64();
        uint64_t due = next.load(std::memory_order_relaxed);
        if (ms >= due && next.compare_exchange_strong(due, ms + LINE_MS, std::memory_order_relaxed)) {
            const auto mb = [](uint64_t b) { return double(b) / double(1 << 20); };
            const auto [leases, leased, slabs, slab_bytes, own] = slab_counts();
            if (leases != 0)
                logf(Level::Info, TARGET, "host ray tracing, prebuilt structures: none moved; {} in {:.1f} MB of {} buffers of {:.1f} MB", leases,
                     mb(leased), slabs, mb(slab_bytes));
        }
    }
    if (!ANY.load(std::memory_order_relaxed)) return;
    const uint64_t frame = host::frame_now();
    std::vector<Moving> now;
    {
        auto m = map();
        auto v = MOVES.lock();
        land(*m, *v, frame);
        now = picked(*m, *v, frame);
        const uint64_t ms = GetTickCount64();
        if (ms >= v->line_ms) {
            if (v->moved + v->packed + v->dropped != 0) {
                const auto mb = [](uint64_t b) { return double(b) / double(1 << 20); };
                const auto [leases, leased, slabs, slab_bytes, own] = slab_counts();
                logf(Level::Info, TARGET,
                     "host ray tracing, prebuilt structures: {} moved to ranges of their own size and {} to fuller "
                     "buffers ({:.1f} MB to {:.1f} MB), {} not used; now {} in {:.1f} MB of {} buffers of {:.1f} MB",
                     v->moved, v->packed, mb(v->from), mb(v->to), v->dropped, leases, mb(leased), slabs,
                     mb(slab_bytes));
            }
            v->moved = v->packed = v->from = v->to = v->dropped = 0;
            v->line_ms = ms + LINE_MS;
        }
    }
    if (now.empty()) return;
    // The new ranges, with no lock held: one may make a buffer.
    size_t taken = 0;
    for (; taken < now.size(); ++taken) {
        Moving& k = now[taken];
        k.to = k.shrunk ? Lease::take(k.size, Lease::Use::Kept) : Lease::take_once(k.size, Lease::Use::Packed);
        if (!k.to) break;
    }
    // (no memory for the rest, or for the sizes: they stay where they are)
    std::shared_ptr<PostBuild> post = taken != 0 ? post_build(taken) : nullptr;
    if (!post) taken = 0;
    if (taken < now.size()) {
        auto m = map();
        for (size_t i = taken; i < now.size(); ++i) now[i].from->moving = false;
        if (!now[0].shrunk) MOVES.lock()->look_ms = GetTickCount64() + NOT_YET_MS;
    }
    now.resize(taken);
    if (now.empty()) return;

    std::vector<ID3D12Resource*> both, made;
    std::vector<uint64_t> at;
    std::vector<std::shared_ptr<Lease>> held;
    for (const Moving& k : now) {
        both.push_back(k.from->resource.get());
        both.push_back(k.to->resource.get());
        made.push_back(k.to->resource.get());
        at.push_back(k.to->gpu);
        held.push_back(k.from);
        held.push_back(k.to);
    }
    // (an open list; the structures live while it holds their ranges)
    std::vector<D3D12_RESOURCE_BARRIER> open;
    ID3D12Resource* const sizes = sizes_into(l, post, taken, open);
    uav_barriers(l4, std::move(both), std::move(open));
    const uint32_t most_beside = few_at_once() ? FEW : UINT32_MAX;
    uint32_t beside = 0;
    for (const Moving& k : now) {
        if (beside++ == most_beside) uav_barriers(l4, made), beside = 1;
        if (letgo::on()) {
            const host::CardSpan spans[] = {{"reads", k.from->gpu, k.from->len}, {"writes", k.to->gpu, k.to->len}};
            l.card_item(k.shrunk ? "a shape shrunk" : "a shape moved", k.from->gpu, 0, spans, beside == 1);
        }
        l4->CopyRaytracingAccelerationStructure(k.to->gpu, k.from->gpu,
                                                k.shrunk ? D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE_COMPACT
                                                         : D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE_CLONE);
    }
    uav_barriers(l4, std::move(made));
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC info{};
    info.DestBuffer = sizes->GetGPUVirtualAddress();
    info.InfoType = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_CURRENT_SIZE;
    l4->EmitRaytracingAccelerationStructurePostbuildInfo(&info, UINT(at.size()), at.data());
    uav_barriers(l4, {sizes});
    sizes_copied(l4, sizes, post, taken);
    l.hold(host::Retired::of(std::move(held)));
    l.keep(post->resource.get());

    auto v = MOVES.lock();
    for (size_t i = 0; i < now.size(); ++i) {
        now[i].written = PostSlot{post, uint32_t(i)};
        now[i].recorded = frame;
        v->moving.push_back(std::move(now[i]));
    }
}

}  // namespace vicious::gpu::rt

// Structures the title streams in, built within the triangles a frame may
// rebuild.
//
// The title hands a prebuilt structure over the frame it has streamed it in
// (its rehydrate call), and may hand over many at once. Each waits here until
// the frame's top levels are built: those an instance of a top level names are
// built then, before it, so that no ray meets an object whose structure is not
// there; the others follow, the longest waiting first, while the frame's
// rebuilds stay within A_FRAME triangles. The rest wait for the next frame.
#include <algorithm>
#include <array>
#include <cstring>
#include <map>
#include <span>
#include <utility>
#include <vector>

#include "gpu/common.h"
#include "gpu/host/host.h"
#include "gpu/rt/rt.h"

namespace vicious::gpu::rt::stream {

namespace {

// The triangles streamed structures may take in one frame.
constexpr uint64_t A_FRAME = 120'000;

// One structure that waits: the title's inputs (24 bytes) and the build made of
// them at the call, with the copies it reads.
struct Waiting {
    uint64_t order = 0;
    uint64_t triangles = 0;
    uint64_t frame = 0;
    std::array<uint64_t, 3> inputs{};
    Job job;
    std::vector<CopyRead> copies;
    std::optional<cache::Keyed> key;
};

struct State {
    std::map<uint64_t, Waiting> by_dest;
    // Those whose memory the title took back: let go of by the next call here
    // (the title's pager calls `given_back` with its lock held).
    std::vector<Waiting> dead;
    uint64_t order = 0;
    // The frame the triangles are counted in, those built in it, and whether
    // its top levels have been built.
    uint64_t frame = 0;
    uint64_t built = 0;
    bool topped = false;
#ifdef VICIOUS_DIAGNOSTICS
    // Since the last line: frames with any built, those over A_FRAME, the most
    // of one; structures and triangles built because a top level named them, and
    // the frames those alone were over A_FRAME; the longest wait, in frames, and
    // the most that waited.
    uint64_t named_now = 0;
    uint64_t frames = 0, over = 0, most = 0, named = 0, named_triangles = 0, named_over = 0, named_most = 0;
    uint64_t rest = 0, longest = 0, waited_most = 0, dropped = 0, changed = 0, next_ms = 0;
#endif
};
host::Locked<State>& STATE = *new host::Locked<State>();

#ifdef VICIOUS_DIAGNOSTICS
void close_frame(State& s) {
    if (s.built > 0) {
        s.frames += 1;
        s.over += s.built > A_FRAME ? 1 : 0;
        s.most = std::max(s.most, s.built);
        s.named_over += s.named_now > A_FRAME ? 1 : 0;
        s.named_most = std::max(s.named_most, s.named_now);
    }
    s.named_now = 0;
    const uint64_t now = GetTickCount64();
    if (now < s.next_ms) return;
    if (s.next_ms != 0 && s.frames > 0)
        logf(Level::Info, TARGET,
             "host ray tracing: streamed structures by frame, the last 5 s: {} frames built any, {} of them over {} "
             "triangles, the most {}; built for a top level that names them {} ({} triangles; the most in one frame "
             "{}, {} frames over by these alone), built ahead of any {}; the longest wait {} frames, the most waiting "
             "{}, given back while they waited {}, inputs written again meanwhile {}",
             s.frames, s.over, A_FRAME, s.most, s.named, s.named_triangles, s.named_most, s.named_over, s.rest,
             s.longest, s.waited_most, s.dropped, s.changed);
    s.next_ms = now + 5000;
    s.frames = s.over = s.most = s.named = s.named_triangles = s.named_over = s.named_most = 0;
    s.rest = s.longest = s.waited_most = s.dropped = s.changed = 0;
}
#endif

// The count starts again with the first call after a frame's top levels once
// that frame was presented; where no top level is built (nothing traces), every
// third present, and then true.
bool frame_begins(State& s) {
    const uint64_t now = host::frame_now();
    const bool idle = !s.topped && now >= s.frame + 3;
    if (!idle && !(s.topped && now != s.frame)) return false;
#ifdef VICIOUS_DIAGNOSTICS
    close_frame(s);
#endif
    s.frame = now;
    s.built = 0;
    s.topped = false;
    return idle;
}

void counted(State& s, const Waiting& w, [[maybe_unused]] bool named) {
    s.built += w.triangles;
#ifdef VICIOUS_DIAGNOSTICS
    (named ? s.named : s.rest) += 1;
    if (named) {
        s.named_triangles += w.triangles;
        s.named_now += w.triangles;
    }
    s.longest = std::max(s.longest, host::frame_now() - w.frame);
#endif
}

// What fits the frame, the longest waiting first; one larger than a whole
// frame's triangles goes in a frame of its own.
void take_fitting(State& s, std::vector<Waiting>& out) {
    std::vector<std::pair<uint64_t, uint64_t>> by_order;
    by_order.reserve(s.by_dest.size());
    for (const auto& [dest, w] : s.by_dest) by_order.emplace_back(w.order, dest);
    std::sort(by_order.begin(), by_order.end());
    for (const auto& [_, dest] : by_order) {
        if (s.built >= A_FRAME) break;
        auto e = s.by_dest.find(dest);
        if (s.built != 0 && s.built + e->second.triangles > A_FRAME) continue;
        counted(s, e->second, false);
        out.push_back(std::move(e->second));
        s.by_dest.erase(e);
    }
}

// Whether the two builds read the same buffers of the title's.
bool same_inputs(const Job& a, const Job& b) {
    if (a.geometries.size() != b.geometries.size() || a.vertices != b.vertices) return false;
    for (size_t i = 0; i < a.geometries.size(); i++) {
        const D3D12_RAYTRACING_GEOMETRY_TRIANGLES_DESC& x = a.geometries[i].Triangles;
        const D3D12_RAYTRACING_GEOMETRY_TRIANGLES_DESC& y = b.geometries[i].Triangles;
        if (x.IndexCount != y.IndexCount || x.VertexCount != y.VertexCount) return false;
    }
    return true;
}

// Records `taken` on the title's list. Each build is made of the title's inputs
// again, so that it reads the copies its buffers have now; where the title has
// written that record anew since, the build made at the call stands.
void record_waiting(size_t list, std::vector<Waiting> taken) {
    if (taken.empty()) return;
    const Ready* ready = rt::ready();
    if (!ready) return;
    std::vector<Job> jobs;
    std::vector<CopyRead> copies;
    std::vector<std::pair<uint64_t, cache::Keyed>> keyed;
    jobs.reserve(taken.size());
    std::vector<CopyRead> outer = std::exchange(copies_read(), {});
    for (Waiting& w : taken) {
        const uint64_t dest = w.job.dest;
        std::optional<Job> now = streamed_job(*ready, dest, reinterpret_cast<uint64_t>(w.inputs.data()));
        std::vector<CopyRead> read = std::exchange(copies_read(), {});
        if (now && same_inputs(*now, w.job)) {
            w.job = std::move(*now);
            w.copies = std::move(read);
        } else {
#ifdef VICIOUS_DIAGNOSTICS
            STATE.lock()->changed += 1;
#endif
        }
        if (w.key) keyed.emplace_back(dest, *w.key);
        for (CopyRead& c : w.copies) copies.push_back(std::move(c));
        jobs.push_back(std::move(w.job));
    }
    copies_read() = std::move(outer);
    record_with(list, std::move(jobs), std::move(copies), true,
                [keyed = std::move(keyed)](const host::HostList& t) {
                    for (const auto& [dest, k] : keyed) cache::built(t, dest, k);
                });
}

// Of `waiting` (sorted), the bottom levels the instances of `tops` name, as the
// title wrote them (64 bytes each, the structure's address in the last 8).
std::vector<uint64_t> named_by(std::span<const Job> tops, const std::vector<uint64_t>& waiting) {
    std::vector<uint64_t> names;
    thread_local std::vector<uint8_t> bytes;
    for (const Job& j : tops) {
        if (!j.top || j.count == 0 || j.described_at == 0) continue;
        bytes.resize(size_t(j.count) * 64);
        if (!host::read_title(reinterpret_cast<const uint8_t*>(j.described_at), bytes)) continue;
        for (size_t i = 0; i < j.count; i++) {
            uint64_t at = 0;
            std::memcpy(&at, bytes.data() + i * 64 + 56, 8);
            if (at >= waiting.front() && at <= waiting.back() &&
                std::binary_search(waiting.begin(), waiting.end(), at))
                names.push_back(at);
        }
    }
    std::sort(names.begin(), names.end());
    names.erase(std::unique(names.begin(), names.end()), names.end());
    return names;
}

}  // namespace

void wait(const std::array<uint64_t, 3>& inputs, Job job, std::vector<CopyRead> copies,
          std::optional<cache::Keyed> key) {
    Waiting w;
    w.inputs = inputs;
    for (const D3D12_RAYTRACING_GEOMETRY_DESC& g : job.geometries)
        if (g.Type == D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES) {
            const D3D12_RAYTRACING_GEOMETRY_TRIANGLES_DESC& t = g.Triangles;
            w.triangles += (t.IndexCount != 0 ? t.IndexCount : t.VertexCount) / 3;
        }
    w.frame = host::frame_now();
    const uint64_t dest = job.dest;
    w.job = std::move(job);
    w.copies = std::move(copies);
    w.key = std::move(key);
    // (let go of with no lock held)
    std::optional<Waiting> old;
    std::vector<Waiting> dead;
    auto s = STATE.lock();
    dead.swap(s->dead);
    w.order = s->order++;
    if (auto e = s->by_dest.find(dest); e != s->by_dest.end()) {
        old = std::move(e->second);
        s->by_dest.erase(e);
    }
    s->by_dest.emplace(dest, std::move(w));
#ifdef VICIOUS_DIAGNOSTICS
    s->waited_most = std::max(s->waited_most, uint64_t(s->by_dest.size()));
#endif
}

void before_streamed(size_t list) {
    std::vector<Waiting> taken;
    {
        // (a frame that builds top levels takes them there, those it names
        // first)
        auto s = STATE.lock();
        if (frame_begins(*s)) take_fitting(*s, taken);
    }
    record_waiting(list, std::move(taken));
}

void before_tops(size_t list, std::span<const Job> jobs) {
    std::vector<Waiting> dead;
    std::vector<uint64_t> waiting;
    uint64_t order = 0;
    // Under the lock: those that wait now, by address.
    const auto look = [&](const State& s) {
        waiting.clear();
        waiting.reserve(s.by_dest.size());
        for (const auto& e : s.by_dest) waiting.push_back(e.first);
        order = s.order;
    };
    {
        auto s = STATE.lock();
        frame_begins(*s);
        s->topped = true;
        dead.swap(s->dead);
        if (s->by_dest.empty()) return;
        look(*s);
    }
    std::vector<Waiting> taken;
    for (;;) {
        const std::vector<uint64_t> names = named_by(jobs, waiting);
        auto s = STATE.lock();
        // (another came to wait meanwhile, which these may name too)
        if (s->order != order) {
            if (s->by_dest.empty()) return;
            look(*s);
            continue;
        }
        for (uint64_t at : names) {
            auto e = s->by_dest.find(at);
            if (e == s->by_dest.end()) continue;
            counted(*s, e->second, true);
            taken.push_back(std::move(e->second));
            s->by_dest.erase(e);
        }
        take_fitting(*s, taken);
        break;
    }
    record_waiting(list, std::move(taken));
}

void needed(size_t list, uint64_t dest) {
    std::vector<Waiting> taken;
    {
        auto s = STATE.lock();
        auto e = s->by_dest.find(dest);
        if (e == s->by_dest.end()) return;
        counted(*s, e->second, true);
        taken.push_back(std::move(e->second));
        s->by_dest.erase(e);
    }
    record_waiting(list, std::move(taken));
}

void given_back(uint64_t at, uint64_t len) {
    auto s = STATE.lock();
    const uint64_t end = at + std::max<uint64_t>(len, 1);
    for (auto e = s->by_dest.lower_bound(at); e != s->by_dest.end() && e->first < end;) {
        s->dead.push_back(std::move(e->second));
        e = s->by_dest.erase(e);
#ifdef VICIOUS_DIAGNOSTICS
        s->dropped += 1;
#endif
    }
}

}  // namespace vicious::gpu::rt::stream

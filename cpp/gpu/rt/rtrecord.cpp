// Host ray tracing: the jobs of the title's calls recorded on host lists, the
// instance arrays and the compacted sizes (rt.h, retranslated).
#include "gpu/rt/rt.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cstring>
#include <mutex>

#include "bridge/gpudraw.h"
#include "bridge/gpumem.h"
#include "bridge/gpumirror.h"
#include "bridge/gpurender.h"
#include "bridge/gputitlelist.h"
#include "bridge/gpuviews.h"
#include "core/looks.h"
#include "core/steps.h"
#include "gpu/commands/commands.h"
#include "gpu/letgo.h"
#include "gpu/host/sidecar.h"
#include "gpu/mirror/shared.h"
#include "gpu/rt/buildq.h"
#include "gpu/rt/toldcorners.h"

namespace vicious::gpu::rt {

D3D12_RESOURCE_BARRIER uav_barrier() {
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    b.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
    b.UAV.pResource = nullptr;
    return b;
}

// A barrier after ray tracing's own writes waits for the resources written
// there only (the structures built or copied, the copies' pool, the
// post-build and compacted-size buffers), not for every resource's unordered
// accesses on the list. Barriers before a build or an instance pass stay on
// every resource: they order what the title's shaders wrote earlier on the
// list (skinned vertices, instance descriptions), whose host buffers are not
// known there. VICIOUS_RT_WIDE_BARRIERS=1: all on every resource, as before.
void uav_barriers(ID3D12GraphicsCommandList* list, std::vector<ID3D12Resource*> resources,
                  const std::vector<D3D12_RESOURCE_BARRIER>& also) {
    static const bool WIDE = [] {
        const bool wide = trimmed(env("VICIOUS_RT_WIDE_BARRIERS")) == "1";
        if (wide)
            logf(Level::Info, TARGET, "ray-tracing barriers on every resource (VICIOUS_RT_WIDE_BARRIERS=1)");
        else
            logf(Level::Info, TARGET,
                 "ray-tracing barriers after its writes on the resources written (VICIOUS_RT_WIDE_BARRIERS=1: on "
                 "every resource)");
        return wide;
    }();
    std::erase(resources, nullptr);
    std::sort(resources.begin(), resources.end());
    resources.erase(std::unique(resources.begin(), resources.end()), resources.end());
    thread_local std::vector<D3D12_RESOURCE_BARRIER> barriers;
    barriers.clear();
    if (WIDE || resources.size() > 64) {
        barriers.push_back(uav_barrier());
    } else {
        barriers.reserve(resources.size() + also.size());
        for (ID3D12Resource* r : resources) {
            D3D12_RESOURCE_BARRIER b = uav_barrier();
            b.UAV.pResource = r;
            barriers.push_back(b);
        }
    }
    barriers.insert(barriers.end(), also.begin(), also.end());
    // (an open list; the resources live while the list holds them)
    if (!barriers.empty()) list->ResourceBarrier(UINT(barriers.size()), barriers.data());
}

namespace {

// D3D12's (and the title's build descriptions') `ALLOW_COMPACTION` build flag.
constexpr uint32_t ALLOW_COMPACTION = uint32_t(D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_COMPACTION);

uint64_t round_up(uint64_t n, uint64_t step) { return (n + step - 1) / step * step; }

// The bytes the decoded indices of `triangles` triangles take: a pair of
// triangles in 12 bytes, on 256.
uint64_t decoded_indices(uint32_t triangles) { return round_up(uint64_t((triangles + 1) / 2) * 12, 256); }

// (Hand of two or four bone fingers, builder would get it raw.)
bool raw_numbers(const D3D12_RAYTRACING_GEOMETRY_DESC& g) {
    const D3D12_RAYTRACING_GEOMETRY_TRIANGLES_DESC& t = g.Triangles;
    return t.IndexBuffer != 0 && t.IndexCount >= 3 &&
           (t.IndexFormat == DXGI_FORMAT_R16_UINT || t.IndexFormat == DXGI_FORMAT_R32_UINT);
}

uint64_t looked_numbers(const D3D12_RAYTRACING_GEOMETRY_TRIANGLES_DESC& t) {
    return t.IndexFormat == DXGI_FORMAT_R32_UINT ? round_up(uint64_t(t.IndexCount) * 4, 256)
                                                 : decoded_indices(t.IndexCount / 3);
}

// (Read notches on bone. New ones: shout, few times only.)
void strays_said(const Ready& ready) {
    static std::atomic<uint64_t> last{0};
    static std::atomic<uint32_t> said{0};
    const auto* n = reinterpret_cast<const volatile uint32_t*>(ready.strays_data);
    const uint32_t two = n[0], four = n[1], farthest = n[2], streamed = n[3];
    const uint64_t now = uint64_t(two) + four;
    uint64_t was = last.load(std::memory_order_relaxed);
    if (now == was || said.load(std::memory_order_relaxed) >= 32) return;
    if (!last.compare_exchange_strong(was, now, std::memory_order_relaxed)) return;
    said.fetch_add(1, std::memory_order_relaxed);
    logf(Level::Warn, "vicious_gpu::host",
         "ray tracing: triangles whose corner numbers lie past their shape's corners, left out of the build (the first "
         "32 changes are said): {} of 16 bits, {} of 32 bits, {} of them in streamed shapes; the farthest number {}",
         two, four, streamed, farthest);
}

// (Same bone, two more notches: spear tips that point nowhere, and whose hut.)
void wild_said(const Ready& ready) {
    static std::atomic<uint32_t> last{0}, said{0};
    const auto* n = reinterpret_cast<const volatile uint32_t*>(ready.strays_data);
    const uint32_t raw = n[4];
    uint32_t was = last.load(std::memory_order_relaxed);
    if (raw == was || said.load(std::memory_order_relaxed) >= 32) return;
    if (!last.compare_exchange_strong(was, raw, std::memory_order_relaxed)) return;
    said.fetch_add(1, std::memory_order_relaxed);
    const uint64_t shape = uint64_t(n[6]) | uint64_t(n[7]) << 32;
    logf(Level::Warn, "vicious_gpu::host",
         "ray tracing: triangles with a corner that is no number or past 1e10 went into a build as the title wrote "
         "them (the first 32 changes are said): {}, the last of the shape {:#x}",
         raw, shape);
}

// The bytes the numbers and corners of a geometry take where the build reads them, for the crash
// logger's pieces.
void spans_of(const D3D12_RAYTRACING_GEOMETRY_DESC& g, std::vector<host::CardSpan>& out) {
    if (g.Type != D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES) return;
    const D3D12_RAYTRACING_GEOMETRY_TRIANGLES_DESC& t = g.Triangles;
    const uint32_t stride = uint32_t(t.VertexBuffer.StrideInBytes);
    if (t.VertexBuffer.StartAddress != 0)
        out.push_back({"corners", t.VertexBuffer.StartAddress,
                       t.VertexCount > 0 ? uint64_t(t.VertexCount - 1) * stride + vertex_bytes(uint32_t(t.VertexFormat)) : 0,
                       uint32_t(t.VertexFormat), t.VertexCount, stride});
    if (t.IndexBuffer != 0) {
        const uint32_t size = t.IndexFormat == DXGI_FORMAT_R32_UINT ? 4 : 2;
        out.push_back({"numbers", t.IndexBuffer, uint64_t(t.IndexCount) * size, uint32_t(t.IndexFormat), t.IndexCount, size});
    }
    if (t.Transform3x4 != 0) out.push_back({"transform", t.Transform3x4, 48});
}

// `len` pebbles at `at` of twin brought up to date when `list` offered, twin clutched till trail wash clean (who:
// hut's stretch).
void refresh(const host::HostList& list, const mirror::ShadowRef& copy, uint64_t at, uint64_t len) {
    vicious_gpu_shadow_refresh(copy.get(), &list, at, len, uint32_t(mirror::Who::RtRange), len);
}

#ifdef VICIOUS_DIAGNOSTICS
// The jobs as the build queue counts them.
std::vector<buildq::Job> jobs_c(const std::vector<Job>& jobs) {
    std::vector<buildq::Job> c;
    c.reserve(jobs.size());
    for (const Job& j : jobs) {
        buildq::Job x{};
        x.flags = j.flags;
        x.top = j.top ? 1 : 0;
        x.posts = j.posts.empty() ? 0 : 1;
        x.pad = 0;
        c.push_back(x);
    }
    return c;
}
#endif

// Runs `f` with the host lists before and after a cut of the title's list
// `list`, if it is one of ours. Whether it ran.
bool rt_boundary(size_t list, const std::function<void(const host::HostList&, const host::HostList&)>& f) {
    using F = std::function<void(const host::HostList&, const host::HostList&)>;
    auto call = +[](void* ctx, const void* before, const void* after) {
        if (!before || !after) return;
        (*static_cast<const F*>(ctx))(*static_cast<const host::HostList*>(before),
                                      *static_cast<const host::HostList*>(after));
    };
    return vicious_gpu_list_rt_boundary(reinterpret_cast<const void*>(list), call, const_cast<F*>(&f)) != 0;
}

// Runs `f` on the open compute list of the launch `p`; false once launched.
bool with_list(const host::PendingRef& p, const std::function<void(const host::HostList&)>& f) {
    using F = std::function<void(const host::HostList&)>;
    auto call = +[](void* ctx, const void* l) {
        if (!l) return;
        (*static_cast<const F*>(ctx))(*static_cast<const host::HostList*>(l));
    };
    return vicious_gpu_buildq_with_list(p.get(), call, const_cast<F*>(&f)) != 0;
}

// The top levels' instance arrays by the structure's name, from its first
// build until the title gives the memory at that name back (`arrays_end`).
// Taken with no other lock of this module held but the pool's inside it.
host::Locked<std::map<uint64_t, std::shared_ptr<Range>>>& ARRAYS =
    *new host::Locked<std::map<uint64_t, std::shared_ptr<Range>>>();

// The range of top-level `job`'s instance array: one for the structure's name,
// at one place from its first build on. The structure is built in place at its
// name, so a list recorded before a build and run after it traces the new
// structure: the array it bound when it was recorded (`structure`) must be the
// one that build writes, in the same list order. So the array is made for
// every count the title can build there: the largest count it asked a
// top-level size for that fits the range it gave the structure (TOP_ASKS: its
// capacity), and no less than this build's. A build of more instances than the
// array holds gets a new one at another place (counted: must be 0; a list
// recorded before then reads the old one, which is short of the new
// structure's instances).
std::shared_ptr<Range> instance_array(const Job& job) {
    const uint64_t len = uint64_t(job.count) * 4;
    {
        auto a = ARRAYS.lock();
        if (auto e = a->find(job.dest); e != a->end() && e->second->len >= len) return e->second;
    }
    // (the title's arena entries take a lock of its own: with none of ours
    // held)
    const uint64_t given = given_range(job.dest);
    uint32_t most = 0;
    {
        auto asked = top_asks();
        for (auto e = asked->begin(); e != asked->end() && e->first <= given; ++e) most = std::max(most, e->second);
    }
    const uint64_t bytes = uint64_t(std::max(most, job.count)) * 4;
    std::shared_ptr<Range> made =
        insist("a top level's instance array", bytes, [&] { return allocate(bytes, 0, true); });
    {
        std::shared_ptr<Range> old;
        {
            auto a = ARRAYS.lock();
            std::shared_ptr<Range>& at = (*a)[job.dest];
            old = std::exchange(at, made);
        }
        if (old) POS[X_ARRAYS_MOVED].fetch_add(1, std::memory_order_relaxed);
    }
    return made;
}

}  // namespace

// The instance array the builds of the top level at `dest` use, made now if
// none was yet.
std::shared_ptr<Range> array_for(uint64_t dest) {
    Job job;
    job.dest = dest;
    job.top = true;
    return instance_array(job);
}

// A PostBuild of `qwords` qwords, zeroed; none (counted: no buffer) when it
// cannot be made, and then the call's structures have no compacted size.
std::shared_ptr<PostBuild> post_build(uint64_t qwords) {
    const host::Host* h = host::host();
    if (!h) return nullptr;
    auto got = h->shared_scratch(memory::Pool::RayTracing, qwords * 8);
    if (!got) {
        add(C_NO_MEMORY);
        return nullptr;
    }
    auto post = std::make_shared<PostBuild>();
    post->resource = std::move(got->first);
    post->data = got->second;
    host::name(post->resource.get(), [] { return std::string("host ray tracing: compacted sizes"); });
    // (the mapping of a buffer of that many bytes)
    std::memset(post->data, 0, size_t(qwords) * 8);
    return post;
}

// AMD's first chips that trace rays (RX 6000 and the small ones of their kind)
// can lose the device when a call builds many structures side by side, or
// writes their sizes straight into the PC's memory. There a barrier goes
// after every fourth, and the sizes go through the card's memory. None is
// left out, and every other card builds as before.
// VICIOUS_RT_FEW_AT_ONCE=1 or 0 says it for any card.
bool few_at_once() {
    static const bool on = [] {
        const std::string v = env("VICIOUS_RT_FEW_AT_ONCE");
        if (v == "0" || v == "1") return v == "1";
        const host::Host* h = host::host();
        DXGI_ADAPTER_DESC d{};
        if (!h || !h->adapter || FAILED(h->adapter->GetDesc(&d)) || d.VendorId != 0x1002) return false;
        const UINT id = d.DeviceId;
        constexpr UINT SMALL[] = {0x1435, 0x1506, 0x163F, 0x164D, 0x164E, 0x1681};
        return (id >= 0x73A0 && id <= 0x73FF) || (id >= 0x7420 && id <= 0x743F) || std::ranges::find(SMALL, id) != std::end(SMALL);
    }();
    static std::atomic<bool> said{false};
    if (on && !said.exchange(true, std::memory_order_relaxed))
        logf(Level::Info, "vicious_gpu::host", "host ray tracing: at most {} structures are built side by side on this card", FEW);
    return on;
}

// NVIDIA's driver can stand still for good where an update in place carries
// ALLOW_COMPACTION or asks for its compacted size. There an update goes without
// both. Nothing is lost: an update's size is that of the full build it stands on
// (counted, C_UPDATE_RESIZED: never another), so the title is given that one, and
// the structure compacts as its full build allows.
// VICIOUS_RT_UPDATE_PLAIN=1 or 0 says it for any card.
static bool updates_plain() {
    static const bool on = [] {
        const std::string v = env("VICIOUS_RT_UPDATE_PLAIN");
        if (v == "0" || v == "1") return v == "1";
        // (Nobody tells whose spirit it is: careful way.)
        const host::Host* h = host::host();
        DXGI_ADAPTER_DESC d{};
        const bool told = h && h->adapter && SUCCEEDED(h->adapter->GetDesc(&d));
        return core::step_on("B1") ? !told || d.VendorId != 0x1002 : told && d.VendorId == 0x10DE;
    }();
    static std::atomic<bool> said{false};
    if (on && !said.exchange(true, std::memory_order_relaxed))
        log(Level::Info, "vicious_gpu::host",
            "host ray tracing: an update in place is told nothing of compacting on this card; its size is its full build's");
    return on;
}

// (Step of its own: 1 way of today, 0 way before it.)
static bool first_way() {
    static const bool on = core::step_on("B1");
    return on;
}

// Top height touched up in place can stop AMD spirit for good: knapped whole each time there.
// VICIOUS_RT_TOPS_WHOLE=1 or 0 howls out it for any fire spirit.
static bool tops_whole() {
    static const bool on = [] {
        const std::string v = env("VICIOUS_RT_TOPS_WHOLE");
        if (v == "0" || v == "1") return v == "1";
        const host::Host* h = host::host();
        DXGI_ADAPTER_DESC d{};
        return core::step_on("B1") && h && h->adapter && SUCCEEDED(h->adapter->GetDesc(&d)) && d.VendorId == 0x1002;
    }();
    return on;
}

ID3D12Resource* sizes_into(const host::HostList& l, const std::shared_ptr<PostBuild>& post, uint64_t qwords,
                           std::vector<D3D12_RESOURCE_BARRIER>& before) {
    if (few_at_once()) {
        if (std::shared_ptr<Transient> own = transient(qwords * 8, "ray tracing structures' sizes")) {
            ID3D12Resource* const made = own->resource.get();
            before.push_back(transition(made, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS));
            l.hold(host::Retired::of(std::move(own)));
            return made;
        }
    }
    before.push_back(transition(post->resource.get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS));
    return post->resource.get();
}

void sizes_copied(ID3D12GraphicsCommandList* list, ID3D12Resource* from, const std::shared_ptr<PostBuild>& post, uint64_t qwords) {
    ID3D12Resource* const to = post->resource.get();
    if (from == to) return;
    const D3D12_RESOURCE_BARRIER open[2] = {
        transition(from, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE),
        transition(to, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST)};
    list->ResourceBarrier(2, open);
    list->CopyBufferRegion(to, 0, from, 0, qwords * 8);
    const D3D12_RESOURCE_BARRIER close = transition(to, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    list->ResourceBarrier(1, &close);
}

namespace {

// A build of `record_jobs`: its description, its job and its compacted size's
// qword.
struct Desc {
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC desc{};
    size_t k = 0;
    std::optional<uint32_t> slot;
    // An update that asks the card for no size (`updates_plain`), and where the
    // card writes that of the full build it stands on (none: it is compacted
    // already, and its size is the structure's).
    bool plain = false;
    std::optional<PostSlot> whole;
    // The structure's size, the scratch the build uses, its level.
    uint64_t size = 0;
    uint64_t scratch = 0;
    bool top = false;
    // Way its bigness was grunted for (Structure::told).
    bool told = false;
};

// What the builds since the last barrier wrote, kept sorted with ranges that
// meet or touch joined, so that a build's check is a binary search and not a
// look at every earlier range (each
// range kept and looked at would answer the same). The answer is the same: a range [a, b)
// meets the written ones exactly where it meets their union, and in a sorted
// list of ranges apart from each other the last one starting before b has
// the furthest end of those.
struct Written {
    std::vector<std::pair<uint64_t, uint64_t>> spans;
    bool meets(uint64_t a, uint64_t b) const {
        const auto after = std::partition_point(spans.begin(), spans.end(),
                                                [&](const std::pair<uint64_t, uint64_t>& r) { return r.first < b; });
        return after != spans.begin() && std::prev(after)->second > a;
    }
    void add(uint64_t a, uint64_t b) {
        // (ends rise with starts: the first that ends at a or past it, and on
        // through every one that starts at b or before)
        auto from = std::partition_point(spans.begin(), spans.end(),
                                         [&](const std::pair<uint64_t, uint64_t>& r) { return r.second < a; });
        auto to = from;
        for (; to != spans.end() && to->first <= b; ++to) {
            a = std::min(a, to->first);
            b = std::max(b, to->second);
        }
        if (from == to) {
            spans.insert(from, {a, b});
        } else {
            *from = {a, b};
            spans.erase(from + 1, to);
        }
    }
};

// A structure the title asked for that could not be built: rays pass through
// where it stands. Said, the first 32 and then each doubling, by why.
void left_out(uint64_t dest, bool top, std::string_view why) {
    static std::atomic<uint64_t> n{0};
    const uint64_t now = n.fetch_add(1, std::memory_order_relaxed) + 1;
    if (now <= 32 || std::has_single_bit(now))
        logf(Level::Warn, TARGET, "host ray tracing: a structure was not built why={} at={:#x} level={} times={}", why,
             dest, top ? "top" : "bottom", now);
}

// Scratch in the system's memory, for when the card has none: slower for the
// card to build in, and still built.
std::shared_ptr<Transient> system_scratch(uint64_t size) {
    const host::Host* h = host::host();
    if (!h) return nullptr;
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_CUSTOM;
    heap.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_NOT_AVAILABLE;
    heap.MemoryPoolPreference = D3D12_MEMORY_POOL_L0;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = round_up(std::max<uint64_t>(size, 256), 256);
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.SampleDesc = {1, 0};
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    ID3D12Resource* made = nullptr;
    if (FAILED(h->device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON,
                                                  nullptr, __uuidof(ID3D12Resource), reinterpret_cast<void**>(&made))) ||
        !made)
        return nullptr;
    return std::make_shared<Transient>(Transient{Com<ID3D12Resource>(made), desc.Width});
}

#ifdef VICIOUS_DIAGNOSTICS
// Every 5 s a line of the structures built since: bottom levels built whole
// and updated, top levels, the triangles the bottom levels' builds took in,
// and the prebuild answers asked of the device (shapes it had not answered
// before). Where the card's frame grows with the scene, it shows whether the
// builds grow with it.
struct BuildTally {
    std::atomic<uint64_t> whole{0}, updated{0}, tops{0}, triangles{0}, instances{0};
    std::atomic<uint64_t> asks_before{0};
    std::atomic<uint64_t> next_ms{0};
};
BuildTally& build_tally() {
    static BuildTally t;
    return t;
}

// The triangles of the prebuilt structures streamed in (rehydrated: each built
// whole at its call), frame by frame: the most of one frame, said with the tally.
struct StreamedTally {
    std::mutex lock;
    uint64_t frame = 0, tris = 0, builds = 0;
    uint64_t frames = 0, most = 0, most_builds = 0, total = 0;
};
StreamedTally& streamed_tally() {
    static StreamedTally t;
    return t;
}
void close_streamed_frame(StreamedTally& t) {
    if (t.builds == 0) return;
    t.frames++;
    t.total += t.tris;
    if (t.tris > t.most) {
        t.most = t.tris;
        t.most_builds = t.builds;
    }
    t.tris = t.builds = 0;
}
void tally_streamed(uint64_t tris) {
    StreamedTally& t = streamed_tally();
    const std::lock_guard held(t.lock);
    const uint64_t frame = host::frame_now();
    if (frame != t.frame) close_streamed_frame(t);
    t.frame = frame;
    t.tris += tris;
    t.builds++;
}
void say_streamed() {
    StreamedTally& t = streamed_tally();
    const std::lock_guard held(t.lock);
    logf(Level::Info, TARGET,
         "host ray tracing: structures streamed in, the last 5 s: {} frames with any; "
         "the most in one frame {} triangles in {} structures; {} triangles in all",
         t.frames, t.most, t.most_builds, t.total);
    t.frames = t.most = t.most_builds = t.total = 0;
}

// Notes one build of `in` (`streamed`: a prebuilt structure the title streamed
// in), and every 5 s says the tally.
void tally_build(const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS& in, bool streamed) {
    BuildTally& t = build_tally();
    if (in.Type == D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL) {
        t.tops.fetch_add(1, std::memory_order_relaxed);
        t.instances.fetch_add(in.NumDescs, std::memory_order_relaxed);
    } else {
        const bool update = (in.Flags & D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PERFORM_UPDATE) != 0;
        (update ? t.updated : t.whole).fetch_add(1, std::memory_order_relaxed);
        uint64_t tris = 0;
        if (in.DescsLayout == D3D12_ELEMENTS_LAYOUT_ARRAY && in.pGeometryDescs)
            for (uint32_t i = 0; i < in.NumDescs; ++i) {
                const auto& g = in.pGeometryDescs[i];
                if (g.Type != D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES) continue;
                tris += (g.Triangles.IndexBuffer != 0 ? g.Triangles.IndexCount : g.Triangles.VertexCount) / 3;
            }
        t.triangles.fetch_add(tris, std::memory_order_relaxed);
        if (streamed) tally_streamed(tris);
    }
    const uint64_t now = GetTickCount64();
    uint64_t due = t.next_ms.load(std::memory_order_relaxed);
    if (due == 0) {
        t.next_ms.compare_exchange_strong(due, now + 5000, std::memory_order_relaxed);
        t.asks_before.store(prebuild_asks(), std::memory_order_relaxed);
        return;
    }
    if (now < due || !t.next_ms.compare_exchange_strong(due, now + 5000, std::memory_order_relaxed)) return;
    const uint64_t asks = prebuild_asks();
    const uint64_t asked = asks - t.asks_before.exchange(asks, std::memory_order_relaxed);
    logf(Level::Info, TARGET,
         "host ray tracing builds, the last 5 s: bottom levels {} built whole, {} updated ({} million triangles "
         "taken in); top levels {} ({} instances); prebuild answers asked of the device {}",
         t.whole.exchange(0, std::memory_order_relaxed), t.updated.exchange(0, std::memory_order_relaxed),
         double(t.triangles.exchange(0, std::memory_order_relaxed)) / 1e6, t.tops.exchange(0, std::memory_order_relaxed),
         t.instances.exchange(0, std::memory_order_relaxed), asked);
    say_streamed();
}
#endif

// After the builds of `record_jobs` on `l` (their post-build information
// written into `post`, in unordered access), each title ask for a compacted
// size of a structure built here is answered: the qword copied from `post`
// into the host copy of the title's destination, declared written, so that the
// layer puts it back into title memory after the submission, where the title
// reads it (`gbuf_readback_size_qword_then_alloc_q`, two BVH frames later). As
// a title copy into that memory is (the list's owned copy): a buffer object
// there leaves its class first; a destination whose copy is the GPU's own
// memory, or that has no copy, is not answered (counted).
void give_sizes(const host::HostList& l, const host::HostList& t, const std::shared_ptr<PostBuild>& post,
                const std::vector<Job>& jobs, const std::vector<Desc>& descs) {
    if (post) {
        // (an open list; the buffer was written by this list's builds, whose
        // barrier is just before)
        uav_barriers(l.list.get(), {post->resource.get()},
                     {transition(post->resource.get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                                       D3D12_RESOURCE_STATE_COPY_SOURCE)});
        l.keep(post->resource.get());
    }
    // The host copies the sizes were copied into.
    std::vector<ID3D12Resource*> given;
    // (Bigness known without asking spirit, for camp only spirit writes to. Many of them in one row, not whole hide dug
    // for each; full row goes when last trail that reads it is walked.)
    const auto known = [](uint64_t size) -> std::pair<std::shared_ptr<PostBuild>, uint64_t> {
        static const uint64_t many = core::step_on("C6") ? 8192 : 1;
        static std::mutex lock;
        static std::shared_ptr<PostBuild>& row = *new std::shared_ptr<PostBuild>();
        static uint64_t next = 0;
        std::lock_guard hold(lock);
        if (!row || next == many) {
            row = post_build(many);
            next = 0;
            if (!row) return {};
        }
        const uint64_t at = 8 * next++;
        std::memcpy(row->data + at, &size, sizeof size);
        return {row, at};
    };
    for (const Desc& d : descs) {
        const Job& job = jobs[d.k];
        if (job.posts.empty()) continue;
        if (!d.plain && (!post || !d.slot)) {
            // Built without ALLOW_COMPACTION, or the call's post-build buffer
            // could not be made.
            const size_t why = (job.flags & ALLOW_COMPACTION) == 0 ? C_POST_UNFLAGGED : C_POST_NO_BUFFER;
            add(why, job.posts.size());
            continue;
        }
        const std::shared_ptr<PostBuild> source = !d.plain ? post : d.whole ? d.whole->first : nullptr;
        const uint32_t slot = !d.plain ? *d.slot : d.whole ? d.whole->second : 0;
        for (uint64_t dest : job.posts) {
            // At a piece's address (the pieces): not memory; refused.
            if (mirror::pieces_holds(dest)) {
                mirror::pieces_refused(mirror::PieceRefused::PostBuild, dest, 8);
                continue;
            }
            vicious_gpu_bufobj_destination(size_t(dest), 8);
            // The destination is a slot of the title's staging buffer, memory
            // the GPU owns (the write-combined heap): the size is stored there
            // when the list has run, and the slot remembers its answer for the
            // title's own copy of it into the entry's readback buffer
            // (`size_copied`), which is what its CPU reads.
            if (mirror::regions_owned(size_t(dest), 8)) {
                if (!source) {
                    // shrunk long ago. size is size, no card asked
                    t.defer_write(reinterpret_cast<uint8_t*>(dest),
                                  commands::written(commands::WrittenKind::Value, d.size), 8);
                    slots()->insert_or_assign(dest, SizeAnswer{nullptr, 0, d.size});
                    continue;
                }
                const size_t from = reinterpret_cast<size_t>(source->data) + 8 * size_t(slot);
                if (d.plain) t.hold(host::Retired::of(std::shared_ptr<PostBuild>(source)));
                t.defer_write(reinterpret_cast<uint8_t*>(dest), commands::written(commands::WrittenKind::Mapped, from),
                              8);
                slots()->insert_or_assign(dest,
                                          SizeAnswer{source, from, d.plain ? d.size : job.info.ResultDataMaxSizeInBytes});
                continue;
            }
            const mirror::ShadowRef copy = mirror::shadow_find(dest, 8);
            const bool there = copy && copy->left(dest) >= 8 && !copy->owned_only() && !copy->uploaded;
            const auto [told, at] = source || !there || !d.plain ? std::pair{source, 8 * uint64_t(slot)} : known(d.size);
            if (!told || !there) {
                add(C_POST_NO_COPY);
                continue;
            }
            refresh(t, copy, dest, 8);
            vicious_gpu_shadow_gpu_writes(copy.get(), &t, dest, 8);
            // (crack trail; both baskets breathing as trail clutches them: twin hoarded by refresh; fat moult's of
            // before sniff as it lies, in common mood)
            if (d.plain) l.keep(told->resource.get());
            l.list->CopyBufferRegion(copy->buffer.get(), dest - copy->start, told->resource.get(), at, 8);
            given.push_back(copy->buffer.get());
            add(C_POST_GIVEN);
        }
    }
    if (!given.empty()) uav_barriers(l.list.get(), std::move(given));
}

// Records POSITIONS-copies (the TRIANGLES pass) for each bottom level of
// `writes` (its job in `jobs`, its range): one dispatch a geometry, from the
// geometry descriptions as the build takes them (the decoded indices and
// positions in place of the console's formats).
void write_copies(const Copies& copies, const host::HostList& l, const std::vector<Job>& jobs,
                  const std::vector<std::pair<size_t, std::shared_ptr<Range>>>& writes, bool compute, uint64_t strays) {
    l.used_pipeline("[layer: position copies]");
    l.card_step("[layer: position copies]");
    if (!compute) host::zones_own(l, "layer: position copies for the builds");
    copies.triangles.bind(l.list.get());
    l.list->SetComputeRootUnorderedAccessView(5, strays);
    std::vector<host::CardSpan> spans;
    const auto align = [](uint64_t a) { return std::pair{a & ~uint64_t(15), uint32_t(a & 15)}; };
    for (const auto& [k, range] : writes) {
        const Job& job = jobs[k];
        const uint32_t geometries = uint32_t(job.geometries.size());
        uint32_t first = 0;
        if (letgo::on()) {
            spans.clear();
            spans.push_back({"writes", copies.gpu + range->at, range->len});
            for (const D3D12_RAYTRACING_GEOMETRY_DESC& d : job.geometries) spans_of(d, spans);
            l.card_item("copy of the corners", job.dest, job.flags, spans, true);
        }
        for (size_t g = 0; g < job.geometries.size(); g++) {
            const D3D12_RAYTRACING_GEOMETRY_DESC& d = job.geometries[g];
            const uint32_t triangles = triangles_of(d);
            const D3D12_RAYTRACING_GEOMETRY_TRIANGLES_DESC& t = d.Triangles;
            const uint32_t index_size =
                t.IndexFormat == DXGI_FORMAT_R16_UINT ? 2 : t.IndexFormat == DXGI_FORMAT_R32_UINT ? 4 : 0;
            // (a view nothing reads, where a geometry has no such buffer: the
            // vertices', or the pool's)
            const uint64_t any = t.VertexBuffer.StartAddress != 0 ? t.VertexBuffer.StartAddress : copies.gpu;
            const auto [vb, vbias] = align(any);
            const auto [ib, ibias] = align(index_size != 0 && t.IndexBuffer != 0 ? t.IndexBuffer : any);
            const auto [tf, tbias] = align(t.Transform3x4 != 0 ? t.Transform3x4 : any);
            const uint32_t groups = std::clamp((triangles + 63) / 64, 1u, MOST_GROUPS);
            const uint32_t constants[16] = {triangles,
                                            first,
                                            uint32_t(g),
                                            geometries,
                                            uint32_t(t.VertexFormat),
                                            uint32_t(t.VertexBuffer.StrideInBytes),
                                            t.VertexCount,
                                            vbias,
                                            index_size,
                                            ibias,
                                            t.Transform3x4 != 0 ? 1u : 0u,
                                            tbias,
                                            groups * 64,
                                            uint32_t(job.dest),
                                            uint32_t(job.dest >> 32),
                                            std::ranges::any_of(job.positions, [&](const Positions& p) { return p.geometry == g; })
                                                ? 1u
                                                : 0u};
            // (an open list; the inputs live while the list holds them: their
            // copies, the call's decode buffer; the pool as long as the
            // process)
            l.list->SetComputeRoot32BitConstants(0, 16, constants, 0);
            l.list->SetComputeRootShaderResourceView(1, vb);
            l.list->SetComputeRootShaderResourceView(2, ib);
            l.list->SetComputeRootShaderResourceView(3, tf);
            l.list->SetComputeRootUnorderedAccessView(4, copies.gpu + range->at);
            l.list->Dispatch(groups, 1, 1);
            first += triangles;
        }
        l.hold(host::Retired::of(range));
        POS[X_WRITTEN].fetch_add(1, std::memory_order_relaxed);
        POS[X_TRIANGLES].fetch_add(first, std::memory_order_relaxed);
    }
}

#ifdef VICIOUS_DIAGNOSTICS
// Counts (diagnostics) the instances of a top-level build (`described`, as the
// call read them) whose bottom level has a copy, and those whose bottom level
// has a host structure without one, by the instance pass's table of (title,
// host) pairs and the copies' offsets beside it; and those that name no host
// structure at an address whose structure ended with its memory.
void count_instances(const std::vector<std::array<uint32_t, 16>>& described, const std::vector<uint64_t>& table,
                     const std::vector<uint32_t>& offsets) {
    uint64_t with = 0;
    uint64_t without = 0;
    std::vector<uint64_t> unnamed;
    for (const auto& d : described) {
        const uint64_t bottom = uint64_t(d[14]) | uint64_t(d[15]) << 32;
        if (bottom == 0) continue;
        // (the table's title addresses are sorted, as the pass searches them)
        size_t lo = 0;
        size_t hi = offsets.size();
        while (lo < hi) {
            const size_t mid = (lo + hi) / 2;
            if (table[2 * mid] < bottom)
                lo = mid + 1;
            else
                hi = mid;
        }
        if (lo < offsets.size() && table[2 * lo] == bottom) {
            if (offsets[lo] != NONE)
                with += 1;
            else
                without += 1;
        } else {
            unnamed.push_back(bottom);
        }
    }
    POS[X_WITH].fetch_add(with, std::memory_order_relaxed);
    POS[X_WITHOUT].fetch_add(without, std::memory_order_relaxed);
    if (!unnamed.empty()) add(C_NAMED_ENDED, report_named_ended(unnamed));
}
#endif

// Counts the top levels whose instance descriptions the title wrote again
// between the call that builds them and the send of the list that does: the
// card then reads some rows of the next build's. Only the sample's rows are
// compared.
void watch_instances(const host::HostList& l, const Job& job) {
    if (job.sample.empty()) return;
    l.defer_host_read(reinterpret_cast<const uint8_t*>(size_t(job.described_at)), size_t(job.count) * 64,
                      [sample = job.sample, at = job.described_at, count = job.count] {
                          const auto now = sample_instances(at, count);
                          if (now.size() != sample.size()) return;
                          size_t other = 0;
                          for (size_t i = 0; i < now.size(); i++) other += now[i] != sample[i];
                          if (other == 0) return;
                          static core::Look WRITTEN;
                          WRITTEN.seen(TARGET, "a ray tracing scene's instances were written again before its list was sent",
                                       [&] { return std::format(" ({} of {} looked at, of {})", other, now.size(), count); });
                      });
}

// A top level's instances as the host takes them, written by its instance
// pass: its job's place in the call, the buffer, what the structures it names
// hold, and the buffer's hold.
struct Table {
    size_t k = 0;
    Com<ID3D12Resource> out;
    std::shared_ptr<Holds> holds;
    HeldRanges ranges;
    std::shared_ptr<Transient> pooled;
    // The bottom levels its instances may name, (title, card) pairs, for the crash logger.
    std::shared_ptr<const uint64_t> bottoms;
    size_t bottom_count = 0;
};

// The instance passes' own name in the cards' zones (a graphics list's).
void zones_instances(const host::HostList& l, const std::vector<Job>& jobs) {
    if (std::any_of(jobs.begin(), jobs.end(), [](const Job& j) { return bool(j.instances); }))
        host::zones_own(l, "layer: ray tracing's instance lists");
}

// The instance passes of the top levels of `jobs` on `l`: each one's
// instances with host addresses into `tables`, and each instance's copy in
// the top level's instance array. Their buffers go to `written`, whose
// barriers the caller records. Whether a pass ran.
bool instance_passes(const Ready& ready, const host::HostList& l, std::vector<Job>& jobs, std::vector<Table>& tables,
                     std::vector<Com<ID3D12Resource>>& written) {
    const D3D12_RESOURCE_BARRIER uav = uav_barrier();
    bool passes = false;
    for (size_t k = 0; k < jobs.size(); k++) {
        Job& job = jobs[k];
        // (an empty top level has its array too: a list recorded while it was
        // empty binds it, and may run after a build with instances)
        if (job.top) job.array = instance_array(job);
        if (!job.instances) continue;
        const auto [source, bias] = *job.instances;
        std::shared_ptr<Range> array = job.array;
        std::shared_ptr<Transient> pooled = insist("a top level's instances", uint64_t(job.count) * 64, [&] {
            return transient(uint64_t(job.count) * 64, "ray tracing instances");
        });
        Com<ID3D12Resource> made = pooled->resource;
        // (held by the list until it is reset)
        l.hold(host::Retired::of(pooled));
        const std::shared_ptr<Live> lv = live();
        const std::vector<uint64_t>& table = lv->table;
        const std::vector<uint32_t>& offsets = lv->offsets;
        // The table where the Live keeps it for the card (the list holds it),
        // else copied into the list's scratch.
        uint64_t table_gpu = 0, offsets_gpu = 0;
        if (lv->upload) {
            table_gpu = lv->upload->gpu;
            offsets_gpu = lv->upload->gpu + lv->upload->offsets_at;
            l.hold(host::Retired::of(lv->upload));
        } else {
            const auto scratch = [&](uint64_t bytes) {
                return insist("a top level's table", bytes, [&] { return l.scratch(bytes); });
            };
            const auto table_at = scratch(std::max<uint64_t>(uint64_t(table.size()) * 8, 16));
            // (`bytes` of upload memory the list holds; the table fits)
            std::memcpy(table_at->second, table.data(), table.size() * 8);
            const auto offsets_at = scratch(std::max<uint64_t>(uint64_t(offsets.size()) * 4, 16));
            std::memcpy(offsets_at->second, offsets.data(), offsets.size() * 4);
            table_gpu = table_at->first;
            offsets_gpu = offsets_at->first;
        }
        ready.copies.instances.bind(l.list.get());
        l.hold(host::Retired::of(array));
#ifdef VICIOUS_DIAGNOSTICS
        count_instances(job.described, table, offsets);
#endif
        watch_instances(l, job);
        const uint64_t array_gpu = ready.copies.gpu + array->at;
        // (an open list, live buffers)
        const uint32_t constants[4] = {job.count, lv->entries, bias, 0};
        l.list->SetComputeRoot32BitConstants(0, 4, constants, 0);
        l.list->SetComputeRootShaderResourceView(1, source - uint64_t(bias));
        l.list->SetComputeRootShaderResourceView(2, table_gpu);
        l.list->SetComputeRootShaderResourceView(3, offsets_gpu);
        l.list->SetComputeRootUnorderedAccessView(4, made->GetGPUVirtualAddress());
        l.list->SetComputeRootUnorderedAccessView(
            5, ready.counts->GetGPUVirtualAddress() + uint64_t(shader::emit::sites::RT_COUNTS) * 4);
        l.list->SetComputeRootUnorderedAccessView(6, array_gpu);
        // The array may be written again in place: after any dispatch on this
        // list that read it.
        l.list->ResourceBarrier(1, &uav);
        if (letgo::on()) {
            const host::CardSpan spans[] = {
                {"instances", source, uint64_t(job.count) * 64, 0, job.count, 64},
                {"table", table_gpu, uint64_t(lv->entries) * 16, 0, lv->entries, 16},
                {"offsets", offsets_gpu, uint64_t(lv->entries) * 4, 0, lv->entries, 4},
                {"writes", made->GetGPUVirtualAddress(), uint64_t(job.count) * 64},
                {"writes", array_gpu, array->len},
            };
            l.card_item("instances of a top level", job.dest, job.flags, spans, true);
        }
        l.list->Dispatch((job.count + 63) / 64, 1, 1);
        l.keep(ready.counts.get());
        POS[X_ARRAYS].fetch_add(1, std::memory_order_relaxed);
        passes = true;
        const uint64_t* const pairs = lv->upload ? reinterpret_cast<const uint64_t*>(lv->upload->data) : table.data();
        tables.push_back(Table{k, made, lv->holds, lv->ranges, std::move(pooled),
                               std::shared_ptr<const uint64_t>(lv, pairs), lv->entries});
        written.push_back(std::move(made));
    }
    return passes;
}

// The barriers after the passes that wrote `written` on `l`, before what
// reads them: the instance arrays' pool and the counters, the decoded inputs
// and the instances.
void passes_written(const Ready& ready, const host::HostList& l, const std::vector<Com<ID3D12Resource>>& written) {
    if (written.empty()) return;
    std::vector<D3D12_RESOURCE_BARRIER> barriers;
    for (const Com<ID3D12Resource>& w : written)
        barriers.push_back(transition(w.get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                                            D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE));
    // (an open list, live buffers in unordered access)
    uav_barriers(l.list.get(), {ready.copies.pool.get(), ready.counts.get()}, barriers);
    for (const Com<ID3D12Resource>& w : written) l.keep(w.get());
}

// The structures of one call, in the map from their recording on. Let go with
// their list never sent, they name memory the card never wrote (said; none seen
// yet).
struct OnItsWay {
    explicit OnItsWay(size_t n) : structures(n) {}
    OnItsWay(const OnItsWay&) = delete;
    ~OnItsWay() {
        if (sent) return;
        static std::atomic<uint32_t> said{0};
        if (said.fetch_add(1, std::memory_order_relaxed) < 8)
            logf(Level::Warn, TARGET,
                 "host ray tracing: {} structures were recorded on a list that was never sent (the first 8 are said)",
                 structures);
    }
    size_t structures;
    bool sent = false;
};

// `record` on the host list `l` (`compute`: the layer's compute list of the
// build queue; else the title's), the steps that go with the title's
// submission on `t` (the title's host list, `l` itself when not `compute`).
// `made_tables`: the top levels' instance passes, when they were recorded
// before (record_split). Whether a pass of ours ran.
bool record_jobs(const Ready& ready, const host::HostList& l, const host::HostList& t, std::vector<Job> jobs,
                 bool rehydrate, bool compute, std::vector<Table>* made_tables = nullptr) {
    VICIOUS_GPU_ZONE("ray tracing: host structure builds recorded");
    ID3D12GraphicsCommandList4* raw4 = nullptr;
    if (FAILED(l.list->QueryInterface(IID_PPV_ARGS(&raw4))) || !raw4) return false;
    const Com<ID3D12GraphicsCommandList4> l4(raw4);
    if (!rehydrate && std::any_of(jobs.begin(), jobs.end(), [](const Job& j) { return j.top; })) moves(l, l4.get());
    place_transforms(l, jobs);
    if (jobs.empty()) return false;
    strays_said(ready);
    wild_said(ready);
    const D3D12_RESOURCE_BARRIER uav = uav_barrier();
    // Decoded indices (`decoded_indices`) and positions (12 bytes a vertex):
    // one buffer for the call.
    uint64_t decoded = 0;
    for (const Job& j : jobs) {
        for (const Decode& d : j.decodes) decoded += decoded_indices(d.triangles);
        for (const Positions& p : j.positions) decoded += round_up(uint64_t(p.vertices) * 12, 256);
        for (const D3D12_RAYTRACING_GEOMETRY_DESC& g : j.geometries)
            if (raw_numbers(g)) decoded += looked_numbers(g.Triangles);
    }
    bool passes = false;
    std::vector<Com<ID3D12Resource>> written;
    Com<ID3D12Resource> out;
    if (decoded > 0) {
        // (held by the list until it is reset)
        std::shared_ptr<Transient> pooled = insist("the decoded inputs of a build", decoded, [&] {
            return transient(decoded, "ray tracing decoded inputs");
        });
        out = pooled->resource;
        l.hold(host::Retired::of(std::move(pooled)));
    }
    if (decoded > 0) {
        const uint64_t base = out->GetGPUVirtualAddress();
        uint64_t at = 0;
        // The passes read what the title's shaders wrote before its build call,
        // whose own barriers stand before the builds only.
        l.list->ResourceBarrier(1, &uav);
        if (letgo::on()) {
            // (one mark for the passes of all: they run side by side)
            std::vector<host::CardSpan> spans;
            bool first = true;
            for (const Job& job : jobs) {
                spans.clear();
                spans.push_back({"writes", base, decoded});
                for (const D3D12_RAYTRACING_GEOMETRY_DESC& g : job.geometries) spans_of(g, spans);
                for (const Decode& d : job.decodes)
                    spans.push_back({"packed numbers", d.source.first + d.source.second, d.ib_bytes, 0, d.triangles, 0});
                for (const Positions& p : job.positions)
                    spans.push_back({"packed corners", p.source.first + p.source.second,
                                     HEADER + uint64_t(p.vertices) * p.stride, 16, p.vertices, p.stride});
                if (spans.size() == 1) continue;
                l.card_item(rehydrate ? "inputs of a streamed shape" : "inputs", job.dest, job.flags, spans, first);
                first = false;
            }
        }
        // (Raw hands first: unpacked ones below are looked at while unpacked.)
        bool bound = false;
        for (Job& job : jobs) {
            for (D3D12_RAYTRACING_GEOMETRY_DESC& g : job.geometries) {
                if (!raw_numbers(g)) continue;
                D3D12_RAYTRACING_GEOMETRY_TRIANGLES_DESC& raw = g.Triangles;
                if (!bound) {
                    ready.numbers.bind(l.list.get());
                    l.list->SetComputeRootUnorderedAccessView(3, ready.strays->GetGPUVirtualAddress());
                    bound = true;
                }
                const bool wide = raw.IndexFormat == DXGI_FORMAT_R32_UINT;
                const uint32_t triangles = raw.IndexCount / 3, hands = wide ? triangles : (triangles + 1) / 2;
                const uint32_t groups = std::clamp((hands + 63) / 64, 1u, MOST_GROUPS);
                const uint32_t constants[6] = {triangles,       wide ? 4u : 2u, uint32_t(raw.IndexBuffer & 15),
                                               raw.VertexCount, groups * 64,  rehydrate ? 1u : 0u};
                l.list->SetComputeRoot32BitConstants(0, 6, constants, 0);
                l.list->SetComputeRootShaderResourceView(1, raw.IndexBuffer & ~uint64_t(15));
                l.list->SetComputeRootUnorderedAccessView(2, base + at);
                l.list->Dispatch(groups, 1, 1);
                raw.IndexBuffer = base + at;
                at += looked_numbers(raw);
            }
        }
        if (std::any_of(jobs.begin(), jobs.end(), [](const Job& j) { return !j.decodes.empty(); }))
            ready.decode.bind(l.list.get());
        for (Job& job : jobs) {
            for (const Decode& d : job.decodes) {
                // (an open list, live buffers: the copy is held by the list)
                const uint32_t vertices = job.geometries[d.geometry].Triangles.VertexCount;
                const uint32_t constants[5] = {d.triangles, d.swap ? 1u : 0u, uint32_t(d.source.second),
                                               vertices, d.ib_bytes};
                l.list->SetComputeRoot32BitConstants(0, 5, constants, 0);
                l.list->SetComputeRootShaderResourceView(1, d.source.first);
                l.list->SetComputeRootUnorderedAccessView(2, base + at);
                l.list->Dispatch(std::max(((d.triangles + 1) / 2 + 63) / 64, 1u), 1, 1);
                job.geometries[d.geometry].Triangles.IndexBuffer = base + at;
                at += decoded_indices(d.triangles);
                add(C_DECODED);
            }
        }
        if (std::any_of(jobs.begin(), jobs.end(), [](const Job& j) { return !j.positions.empty(); }))
            ready.positions.bind(l.list.get());
        for (Job& job : jobs) {
            for (const Positions& p : job.positions) {
                // (an open list, live buffers: the copy is held by the list)
                const uint32_t constants[4] = {p.vertices, p.stride, uint32_t(p.source.second), 1u};
                l.list->SetComputeRoot32BitConstants(0, 4, constants, 0);
                l.list->SetComputeRootShaderResourceView(1, p.source.first);
                l.list->SetComputeRootUnorderedAccessView(2, base + at);
                l.list->Dispatch(std::max((p.vertices + 63) / 64, 1u), 1, 1);
                job.geometries[p.geometry].Triangles.VertexBuffer.StartAddress = base + at;
                at += round_up(uint64_t(p.vertices) * 12, 256);
                add(C_POSITIONS);
                add(C_POSITION_VERTICES, p.vertices);
            }
        }
        passes = true;
        written.push_back(out);
    }
    // Top levels: the instances with host addresses, and each instance's copy
    // in the top level's instance array; made already where a top level is
    // built on the compute queue (record_split).
    std::vector<Table> tables;
    if (!made_tables && !compute) zones_instances(l, jobs);
    if (made_tables) {
        tables = std::move(*made_tables);
        for (const Table& tb : tables) l.hold(host::Retired::of(tb.pooled));
    } else if (instance_passes(ready, l, jobs, tables, written)) {
        passes = true;
    }
    passes_written(ready, l, written);
    // The builds.
    std::vector<Desc> descs;
    // Each build's scratch: the title's (a host address) or a range of the
    // layer's buffer (an offset in it, for a rehydrate).
    struct ScratchAt {
        bool title = false;
        uint64_t value = 0;
    };
    std::vector<ScratchAt> scratch_at;
    uint64_t scratch_len = 0;
    // The bottom levels' copies to write (job, range).
    std::vector<std::pair<size_t, std::shared_ptr<Range>>> writes;
    // A qword of the call's post-build buffer for each structure built with
    // ALLOW_COMPACTION (one taken by a structure skipped below stays unused).
    const uint64_t sized = uint64_t(std::count_if(
        jobs.begin(), jobs.end(), [](const Job& j) { return (j.flags & ALLOW_COMPACTION) != 0; }));
    // (Dug with first moult that hungers for it: shout of touch-ups only digs none.)
    const bool early = !first_way() && sized > 0;
    std::shared_ptr<PostBuild> post = early ? post_build(sized) : nullptr;
    bool post_asked = early;
    uint32_t slots_taken = 0;
    // The top levels built (dest, buffer, address, span, holds): the heap
    // slots that show them (`shown_built`), once the builds are recorded.
    struct Top {
        uint64_t dest = 0;
        Com<ID3D12Resource> resource;
        uint64_t gpu = 0;
        std::shared_ptr<Span> span;
        std::shared_ptr<Holds> holds;
    };
    std::vector<Top> tops;
    // The buffers the structures are built into (the list keeps each).
    std::vector<ID3D12Resource*> built_into;
    for (size_t k = 0; k < jobs.size(); k++) {
        Job& job = jobs[k];
        const Table* instances = nullptr;
        for (const Table& tb : tables)
            if (tb.k == k) {
                instances = &tb;
                break;
            }
        if (job.top && job.count > 0 && !instances) {
            refused(Refusal::NoCopy);
            left_out(job.dest, true, "its instances have no host copy");
            auto m = map();
            gone(*m, job.dest);
            continue;
        }
        // The structure mapped there now (its level, whether it takes updates,
        // its size, buffer and address, its range of a slab): the map is not
        // locked over the host's calls below.
        struct Mapped {
            bool updates = false;
            bool compactable = false, told = false;
            std::optional<PostSlot> compacted;
            bool top = false;
            uint64_t size = 0;
            Com<ID3D12Resource> resource;
            uint64_t gpu = 0;
            std::shared_ptr<Lease> lease;
            // (until its record is replaced below no move takes its range)
            std::optional<Writing> writing;
        };
        std::optional<Mapped> mapped;
        std::shared_ptr<Holds> old_holds;
        HeldRanges old_ranges;
        {
            auto m = map();
            if (auto e = m->find(job.dest); e != m->end()) {
                const Structure& s = e->second;
                mapped.emplace(Mapped{s.takes_update(job.shape), s.compactable, s.told, s.compacted, s.top, s.size,
                                      s.resource, s.gpu, s.lease, std::nullopt});
                if (s.lease && !s.lease->moving) mapped->writing.emplace(s.lease);
                // (a list recorded after this one may run before it: it traces
                // the level that stands there now, whose bottom levels stay
                // until this one has run)
                if (s.top) old_holds = s.holds, old_ranges = s.ranges;
            }
        }
        if (old_holds) keep_holds(l, old_holds);
        if (old_ranges) l.hold(host::Retired::of(std::move(old_ranges)));
        uint32_t flags = job.flags;
        if (job.top && tops_whole()) flags &= ~0x20u;
        const bool update = (flags & 0x20) != 0;
        // (one that stands in a range of the layer's own is not updated into the
        // title's block: a full build there)
        if (update && mapped && mapped->top == job.top && !mapped->updates) {
            static std::atomic<uint32_t> said{0};
            if (said.fetch_add(1, std::memory_order_relaxed) < 8)
                logf(Level::Info, TARGET,
                     "host ray tracing: an update whose geometry, counts or flags are not its structure's; built "
                     "whole (the first 8 are said) at={:#x} top={} count={}",
                     job.dest, job.top, job.count);
        }
        if (update && !(mapped && mapped->updates && (!job.block || mapped->gpu == job.dest))) {
            add(C_UPDATE_WITHOUT);
            flags &= ~0x20u;
        }
        // (Hut in stretch of middle man's own: touched up right there, shrunk or not. Not where winter store or drag
        // holds that stretch: fat moult elsewhere.)
        const bool own_hut = mapped && mapped->top == job.top && mapped->writing &&
                             !mapped->lease->cached.load(std::memory_order_relaxed);
        if ((flags & 0x20) != 0 && !job.block && !own_hut) {
            add(C_UPDATE_WITHOUT);
            flags &= ~0x20u;
        }
        // The bytes a build writes must fit the range the title gave its
        // destination, in a reserved block or a whole buffer, and in a reserved
        // block the span taken at the call (`built`) as well: an update the
        // structure there no longer takes is a full build here, and may be
        // larger than the range of a compacted structure, over the structures
        // packed after it. One that does not fit is built in a range of the
        // layer's own instead.
        if (job.block) {
            const bool in_place = (flags & 0x20) != 0;
            const uint64_t writes_now = in_place ? mapped->size : job.info.ResultDataMaxSizeInBytes;
            const uint64_t room = job.span ? std::min(job.span->second, job.range) : job.range;
            if (writes_now > room) {
                add(C_LARGER);
                static std::atomic<uint32_t> said{0};
                if (said.fetch_add(1, std::memory_order_relaxed) < 16)
                    logf(Level::Warn, TARGET,
                         "host ray tracing: a build writes more than the range the title gave it; built in a range of "
                         "the layer's own (the first 16 are said) at={:#x} writes={} range={} span={} update={}",
                         job.dest, writes_now, job.range, job.span ? job.span->second : 0, in_place);
                job.block = {};
                job.span.reset();
                flags &= ~0x20u;
            }
        }
        // Touch-up: howl out no grunt word of shrinking, whoever wants tally (give_sizes knows it).
        const bool plain = (flags & 0x20u) != 0 && (flags & ALLOW_COMPACTION) != 0 && updates_plain() &&
                           (first_way() || mapped->compacted ||
                            std::ranges::all_of(job.posts, [](uint64_t dest) { return mirror::regions_owned(size_t(dest), 8); }));
        if (plain) flags &= ~ALLOW_COMPACTION;
        const uint64_t instance_descs = instances ? instances->out->GetGPUVirtualAddress() : 0;
        const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs =
            host_inputs(job.top, flags, job.count, job.geometries, instance_descs);
        const D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info = job.info;
        const bool updating = (flags & 0x20) != 0;
        const bool compactable = (flags & ALLOW_COMPACTION) != 0;
        // (Hut already shrunk, touched up: its bigness is known, spirit is not asked.)
        const bool own_size = updating && first_way() && compactable && !mapped->compactable;
        if (compactable && !own_size && !std::exchange(post_asked, true)) post = post_build(sized);
        // (buffer, address, the structure's range of a slab) it is built into.
        // One the title allocated: at its destination, in its block (`placed`),
        // the console's structure the same bytes; an update is in place there.
        // A rehydrate's (a prebuilt structure, Lease): into the mapped one's
        // range where that is one and large enough (the console's rehydrate is
        // in place too, at the same address), else into a new range, and the
        // mapped one's goes back when the new one replaces it.
        std::optional<std::tuple<Com<ID3D12Resource>, uint64_t, std::shared_ptr<Lease>>> into;
        if (job.block) {
            into = std::tuple{job.block, job.dest, std::shared_ptr<Lease>()};
        } else if (own_hut && (updating || mapped->size >= info.ResultDataMaxSizeInBytes)) {
            // (not into stretch winter store hoards: other call sounds ground drawing it; nor into one drag twins)
            add(C_IN_PLACE);
            into = std::tuple{mapped->resource, mapped->gpu, mapped->lease};
        } else {
            std::shared_ptr<Lease> lease = insist("a structure", info.ResultDataMaxSizeInBytes, [&] {
                return Lease::take(info.ResultDataMaxSizeInBytes);
            });
            into = std::tuple{lease->resource, lease->gpu, lease};
        }
        auto m = map();
        auto [resource, gpu, lease] = std::move(*into);
        built_into.push_back(resource.get());
        const uint64_t need = updating ? info.UpdateScratchDataSizeInBytes : info.ScratchDataSizeInBytes;
        // (an update the layer makes a full build needs the full build's
        // scratch, more than the title gave it: the layer's own then)
        const bool short_of = job.scratch && !compute && need > job.scratch->second;
        if (short_of) add(C_SCRATCH_SHORT);
        if (job.scratch && !compute && !short_of) {
            scratch_at.push_back(ScratchAt{true, job.scratch->first});
        } else {
            // (on the compute queue the layer's own: the title's is transient
            // memory the title's queue may reuse meanwhile, the build queue)
            scratch_at.push_back(ScratchAt{false, scratch_len});
            scratch_len += round_up(std::max<uint64_t>(need, 1), 256);
        }
        // (a range of a slab keeps its size; an update keeps the structure's)
        uint64_t size = info.ResultDataMaxSizeInBytes;
        if (lease) {
            size = lease->len;
        } else if (updating) {
            if (auto e = m->find(job.dest); e != m->end()) size = e->second.size;
        }
        l.keep(resource.get());
        std::shared_ptr<Span> span = job.span ? job.span->first : nullptr;
        keep_span(l, span);
        // (a prebuilt structure's range: not handed out again before this list
        // has run, should its memory be taken back first)
        if (lease) l.hold(host::Retired::of(lease));
        std::shared_ptr<Holds> holds = instances ? instances->holds : nullptr;
        if (holds) keep_holds(l, holds);
        auto ranges = instances ? instances->ranges : nullptr;
        if (ranges) l.hold(host::Retired::of(ranges));
        // A bottom level's copy: in its own range again where its structure is
        // built in place (an update always is) and the range is large enough,
        // else in a new one. A top level built before keeps the range it was
        // built with, so a structure built in place whose copy moved is read
        // through its old copy until the next top-level build: positions of
        // before, bounded by that copy's own counts.
        std::shared_ptr<Range> range;
        if (job.top) {
            range = job.array;
        } else {
            const auto [len, triangles] = copy_len(job.geometries);
            std::shared_ptr<Range> own;
            if (auto e = m->find(job.dest);
                e != m->end() && e->second.gpu == gpu && e->second.range && e->second.range->len >= len)
                own = e->second.range;
            if (triangles == 0) {
                range = nullptr;
            } else if (own) {
                POS[X_IN_PLACE].fetch_add(1, std::memory_order_relaxed);
                range = std::move(own);
            } else {
                range = allocate(len, triangles, false);
            }
            if (range) writes.emplace_back(k, range);
        }
        // Its compacted size's qword.
        std::optional<PostSlot> slot;
        if (post && compactable && !own_size) {
            slots_taken += 1;
            slot = PostSlot{post, slots_taken - 1};
        }
        const std::optional<uint32_t> at = slot ? std::optional<uint32_t>(slot->second) : std::nullopt;
        if (job.top) tops.push_back(Top{job.dest, resource, gpu, span, holds});
        // (an update keeps the full build's qword of the structure it updates,
        // and its own is its newest update's, Structure::compacted_size)
        if (updating)
            if (auto e = m->find(job.dest); e != m->end() && e->second.resized()) add(C_UPDATE_RESIZED);
        std::optional<PostSlot> compacted;
        std::optional<PostSlot> updated;
        if (updating) {
            if (auto e = m->find(job.dest); e != m->end()) compacted = e->second.compacted;
            updated = slot;
        } else {
            compacted = slot;
        }
        Structure s;
        s.resource = std::move(resource);
        s.gpu = gpu;
        s.size = size;
        s.lease = std::move(lease);
        s.span = std::move(span);
        s.top = job.top;
        s.updatable = (flags & 0x1) != 0;
        const bool told = updating && mapped ? mapped->told : job.told;
        s.told = told;
        s.shape = job.shape;
        s.holds = std::move(holds);
        s.range = std::move(range);
        s.ranges = std::move(ranges);
        s.compactable = plain || (updating && first_way()) ? mapped->compactable : compactable;
        s.compacted = std::move(compacted);
        s.updated = std::move(updated);
        const bool moves_on = s.lease && s.compacted && !s.updatable && shrink_on();
        if (moves_on) s.recorded = host::frame_now();
        put(*m, job.dest, std::move(s));
        if (moves_on) moves_wait(job.dest);
        Desc d;
        d.desc.DestAccelerationStructureData = gpu;
        d.desc.Inputs = inputs;
        d.desc.SourceAccelerationStructureData = updating ? gpu : 0;
        d.desc.ScratchAccelerationStructureData = 0;
        d.k = k;
        d.slot = at;
        d.plain = plain || own_size;
        if (d.plain) d.whole = mapped->compacted;
        d.size = std::max<uint64_t>(size, 1);
        d.scratch = std::max<uint64_t>(need, 1);
        d.top = job.top;
        d.told = told;
        descs.push_back(d);
        const size_t counter = rehydrate ? C_REHYDRATES : job.top ? C_TOPS : updating ? C_UPDATES : C_BUILDS;
        add(counter);
#ifdef VICIOUS_DIAGNOSTICS
        if (job.top) {
            report_top(job.dest, std::move(job.described));
        } else {
            const char* how = rehydrate                     ? "rehydrated"
                              : updating                    ? "updated"
                              : (job.flags & 0x20) != 0     ? "built (an update without a structure)"
                                                            : "built";
            report_bottom(job.dest, how, job);
        }
#endif
    }
    if (descs.empty()) return passes;
    // (on the title's list: a compute list of ours runs no steps, and goes out
    // ahead of it)
    t.defer_host([way = std::make_shared<OnItsWay>(descs.size())] { way->sent = true; });
    // The layer's scratch, for a rehydrate call's builds.
#ifdef VICIOUS_DIAGNOSTICS
    for (uint64_t was = SCRATCH_MOST.load(std::memory_order_relaxed);
         scratch_len > was && !SCRATCH_MOST.compare_exchange_weak(was, scratch_len, std::memory_order_relaxed);) {
    }
#endif
    Com<ID3D12Resource> scratch;
    if (scratch_len != 0) {
        std::shared_ptr<Transient> pooled = transient(scratch_len, "ray tracing scratch");
        if (!pooled) {
            // No memory for all of them side by side: the builds take turns in
            // the room of the largest, in the card's memory or in the
            // system's.
            uint64_t most = 0;
            for (size_t i = 0; i < descs.size(); i++)
                if (!scratch_at[i].title) most = std::max(most, descs[i].scratch);
            pooled = insist("the scratch of a build", most, [&] {
                std::shared_ptr<Transient> one = transient(most, "ray tracing scratch, one build after another");
                return one ? one : system_scratch(most);
            });
            for (ScratchAt& at : scratch_at)
                if (!at.title) at.value = 0;
            logf(Level::Warn, TARGET,
                 "host ray tracing: no card memory for the scratch of a call's builds; they take turns in the room "
                 "of the largest builds={} asked={} largest={}",
                 descs.size(), scratch_len, most);
        }
        scratch = pooled->resource;
        // (held by the list until it is reset)
        l.hold(host::Retired::of(std::move(pooled)));
    }
    const uint64_t base = scratch ? scratch->GetGPUVirtualAddress() : 0;
    // One barrier for the builds and the copies of the positions: both read
    // what shaders wrote earlier on this list (skinned vertices), and a copy
    // written again in place may have been read by a dispatch before it.
    std::vector<D3D12_RESOURCE_BARRIER> before{uav};
    ID3D12Resource* const sizes = post ? sizes_into(l, post, sized, before) : nullptr;
    // (an open list; the post-build buffer is new, in the common state)
    l4->ResourceBarrier(UINT(before.size()), before.data());
    l.used_pipeline("[layer: host ray-tracing builds]");
    l.card_step("[layer: host ray-tracing builds]");
    // The copies of the positions, from what the builds read.
    if (!writes.empty()) {
        write_copies(ready.copies, l, jobs, writes, compute, ready.strays->GetGPUVirtualAddress());
        passes = true;
        if (few_at_once()) l4->ResourceBarrier(1, &uav);
    }
    // (counting magic trail of moult waiting row timed by own stamps)
    if (!compute) host::zones_own(l, "layer: ray-tracing structure builds");
    // (crack trail; huts, sand drawing and inputs breathing as trail clutches them; shape stones tellings breathing
    // thru shouts)
    const uint64_t post_gpu = sizes ? sizes->GetGPUVirtualAddress() : 0;
    // What the builds since the last barrier wrote, and their level: a barrier
    // goes before a build whose structure or scratch overlaps it, or whose
    // level differs (a top level reads the bottom levels built before it);
    // builds that touch disjoint memory still run together.
    Written since;
    std::optional<bool> since_level;
    uint32_t beside = 0;
    const uint32_t most_beside = few_at_once() ? FEW : UINT32_MAX;
    // (the crash logger's: a mark each few builds, so that builds side by side stay so)
    std::vector<host::CardSpan> spans;
    uint32_t unmarked = 0;
    constexpr uint32_t A_MARK_EVERY = 4;
    for (size_t i = 0; i < descs.size(); i++) {
        Desc& d = descs[i];
        d.desc.ScratchAccelerationStructureData =
            scratch_at[i].title ? scratch_at[i].value : base + scratch_at[i].value;
        const std::pair<uint64_t, uint64_t> mine[2] = {
            {d.desc.DestAccelerationStructureData, d.desc.DestAccelerationStructureData + d.size},
            {d.desc.ScratchAccelerationStructureData, d.desc.ScratchAccelerationStructureData + d.scratch}};
        if ((since_level && *since_level != d.top) || since.meets(mine[0].first, mine[0].second) ||
            since.meets(mine[1].first, mine[1].second) || beside >= most_beside) {
            l4->ResourceBarrier(1, &uav);
            since.spans.clear();
            beside = 0;
            unmarked = 0;
        }
        ++beside;
        for (const auto& [a, z] : mine) since.add(a, z);
        since_level = d.top;
        if (letgo::on()) {
            const Job& job = jobs[d.k];
            const bool onto = d.desc.SourceAccelerationStructureData != 0;
            spans.clear();
            spans.push_back({"writes", mine[0].first, d.size});
            spans.push_back({scratch_at[i].title ? "the title's scratch" : "scratch", mine[1].first, d.scratch});
            const Table* named = nullptr;
            if (d.top) {
                spans.push_back({"instances", d.desc.Inputs.InstanceDescs, uint64_t(job.count) * 64, 0, job.count, 64});
                for (const Table& tb : tables)
                    if (tb.k == d.k) named = &tb;
            } else {
                for (const D3D12_RAYTRACING_GEOMETRY_DESC& g : job.geometries) spans_of(g, spans);
            }
            l.card_item(d.top       ? (onto ? "update of a top level" : "build of a top level")
                        : rehydrate ? "build of a streamed shape"
                        : onto      ? "update"
                                    : "build",
                        job.dest, uint32_t(d.desc.Inputs.Flags), spans, unmarked == 0,
                        named ? named->bottoms : nullptr, named ? named->bottom_count : 0);
            unmarked = (unmarked + 1) % A_MARK_EVERY;
        }
#ifdef VICIOUS_DIAGNOSTICS
        tally_build(d.desc.Inputs, rehydrate);
#endif
        if (d.slot) {
            D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC info{};
            info.DestBuffer = post_gpu + 8 * uint64_t(*d.slot);
            info.InfoType = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_COMPACTED_SIZE;
            if (!d.told || !told_build(l4.get(), d.desc, &info)) l4->BuildRaytracingAccelerationStructure(&d.desc, 1, &info);
        } else {
            if (!d.told || !told_build(l4.get(), d.desc, nullptr)) l4->BuildRaytracingAccelerationStructure(&d.desc, 0, nullptr);
        }
    }
    l.card_items_end();
    // The structures built, their compacted sizes and the positions' copies.
    {
        std::vector<ID3D12Resource*> after = std::move(built_into);
        if (sizes) after.push_back(sizes);
        if (!writes.empty()) after.push_back(ready.copies.pool.get());
        uav_barriers(l4.get(), std::move(after));
    }
    if (post) sizes_copied(l4.get(), sizes, post, sized);
    // (what is done at the submission or after it: on the title's host list)
    for (const Top& top : tops) shown_built(t, top.dest, top.resource, top.gpu, top.span, top.holds);
    give_sizes(l, t, post, jobs, descs);
    if (scratch) l.keep(scratch.get());
    jobs.clear();
    return passes;
}

}  // namespace

// The title gives `len` bytes of structure memory at `at` back: the instance
// arrays of the top levels named there go (a list or record that holds one
// keeps it until it is reset or replaced).
void arrays_end(uint64_t at, uint64_t len) {
    std::vector<std::shared_ptr<Range>> ended;
    {
        auto a = ARRAYS.lock();
        const uint64_t end = at + std::max<uint64_t>(len, 1);
        for (auto e = a->lower_bound(at); e != a->end() && e->first < end;) {
            ended.push_back(std::move(e->second));
            e = a->erase(e);
        }
    }
}

namespace {

// `jobs` (their inputs' twins refreshed before) bone noted into big beast's trail where it this sun. If so trail
// grabbed them.
bool record_here(size_t list, const Ready& ready, std::vector<Job>& jobs, bool rehydrate, std::vector<CopyRead>& copies,
                 const std::function<void(const host::HostList&)>& then = {}, std::vector<Table>* tables = nullptr,
                 bool quiet = false) {
    const bool done = with_recording(list, [&](const host::HostList& l, void* state) {
        for (const CopyRead& cr : std::exchange(copies, {})) refresh(l, cr.copy, cr.at, cr.len);
        // (`quiet`: huts nobody behind leans on but a roof: next moved shout needs no hack of its own.)
        std::optional<host::QuietWork> uncounted;
        if (quiet) uncounted.emplace(l.work_slot());
        const bool passes = record_jobs(ready, l, l, std::move(jobs), rehydrate, false, tables);
        // Our passes set the compute root signature and pipeline.
        if (passes) vicious_gpu_draw_host_compute_lost(state);
        if (then) then(l);
    });
    if (!done) add(C_NO_LIST);
    return done;
}

// `jobs` recorded into a compute list launched at a cut of the title's list
// here (buildq.h). False, and nothing recorded, without a cut or a list.
// (`fed_in`: food for these was put down in that list. Second tribe must start behind it, never before: no cut, no second tribe.)
bool record_beside(size_t list, const Ready& ready, std::vector<Job>& jobs, std::vector<CopyRead>& copies,
                   const std::vector<mirror::ShadowRef>& held, std::vector<Table>* tables,
                   const host::HostList* fed_in = nullptr) {
    bool recorded = false;
    rt_boundary(list, [&](const host::HostList& t, const host::HostList& after) {
        if (&after == fed_in) {
            static std::atomic<uint32_t> said{0};
            if (said.fetch_add(1, std::memory_order_relaxed) < 8)
                logf(Level::Warn, TARGET,
                     "host ray tracing: no cut behind the instances of {} top levels; built in the title's own list "
                     "(the first 8 are said)", jobs.size());
            return;
        }
        const host::PendingRef p = buildq::pending_at(after);
        if (!p) return;
        with_list(p, [&](const host::HostList& cl) {
            for (const CopyRead& cr : std::exchange(copies, {})) refresh(t, cr.copy, cr.at, cr.len);
            // (the compute list holds the copies it reads as the title's list
            // does)
            cl.hold(host::Retired::of(std::vector<mirror::ShadowRef>(held)));
            buildq::moved(jobs.size());
            for (const Job& j : jobs) buildq::building_at(j.dest, p);
            record_jobs(ready, cl, t, std::move(jobs), false, true, tables);
            recorded = true;
        });
    });
    return recorded;
}

// A build call's structures with `VICIOUS_RT_BUILD_QUEUE=compute` (buildq.h):
// those that stay, into the title's list; then the bottom levels that move;
// then the top levels, their instance passes in the title's list (the
// title's shaders write over the instances after the call), their builds
// moved. The compute queue runs its launches in their order, each behind the
// title's work before it, so a top level is built after every bottom level
// recorded before it, wherever that is built.
void record_split(size_t list, const Ready& ready, std::vector<Job> jobs, std::vector<CopyRead> copies) {
    std::vector<Job> stays, bottoms, tops;
#ifdef VICIOUS_DIAGNOSTICS
    const std::vector<buildq::Job> c = jobs_c(jobs);
#endif
    for (Job& j : jobs) {
        if (j.top)
            tops.push_back(std::move(j));
        else if (j.posts.empty() && buildq::held(j.vertices))
            bottoms.push_back(std::move(j));
        else
            stays.push_back(std::move(j));
    }
    std::vector<mirror::ShadowRef> held;
    held.reserve(copies.size());
    for (const CopyRead& cr : copies) held.push_back(cr.copy);
    if (std::any_of(stays.begin(), stays.end(), [](const Job& j) { return buildq::building(j.dest); }))
        buildq::reader(list);
#ifdef VICIOUS_DIAGNOSTICS
    buildq::counted(list, c, false, bottoms.size() + tops.size());
#endif
    if (!stays.empty()) record_here(list, ready, stays, false, copies, {}, nullptr, true);
    if (!bottoms.empty() && !record_beside(list, ready, bottoms, copies, held, nullptr)) {
        buildq::stayed();
        buildq::reader(list);
        record_here(list, ready, bottoms, false, copies);
    }
    if (tops.empty()) return;
    std::vector<Table> tables;
    const host::HostList* fed_in = nullptr;
    const bool done = with_recording(list, [&](const host::HostList& l, void* state) {
        for (const CopyRead& cr : std::exchange(copies, {})) refresh(l, cr.copy, cr.at, cr.len);
        std::vector<Com<ID3D12Resource>> written;
        zones_instances(l, tops);
        if (instance_passes(ready, l, tops, tables, written)) {
            vicious_gpu_draw_host_compute_lost(state);
            fed_in = &l;
        }
        passes_written(ready, l, written);
    });
    if (!done) {
        add(C_NO_LIST);
        return;
    }
    if (!record_beside(list, ready, tops, copies, held, &tables, fed_in)) {
        buildq::stayed();
        buildq::reader(list);
        record_here(list, ready, tops, false, copies, {}, &tables);
    }
}

}  // namespace

// Records `jobs`, which read `copies`, on the host list of the title's list
// `list`: the decodes and instance passes, then the builds and the compacted
// sizes; then `then` with the title's host list the jobs' steps were put on
// (whose submission sends their builds).
//
// `VICIOUS_RT_BUILD_QUEUE` (buildq.h): counted; with `compute`, a build call
// on the graphics queue is split (record_split), and a call that stays whole
// is cut before with a wait only where it builds over a structure the compute
// queue may still be building.
void record_with(size_t list, std::vector<Job> jobs, std::vector<CopyRead> copies, bool rehydrate,
                 std::function<void(const host::HostList&)> then) {
    if (jobs.empty()) return;
    const Ready* ready = made();
    if (!ready) return;
    const uint8_t mode = buildq::mode();
    if (mode == buildq::COMPUTE && !rehydrate && !then && buildq::on_graphics(list)) {
        record_split(list, *ready, std::move(jobs), std::move(copies));
        return;
    }
    if (mode != buildq::OFF) {
        // A top level reads host structures on the title's queue.
        if (std::any_of(jobs.begin(), jobs.end(), [](const Job& j) { return j.top || buildq::building(j.dest); }))
            buildq::reader(list);
#ifdef VICIOUS_DIAGNOSTICS
        buildq::counted(list, jobs_c(jobs), rehydrate, 0);
#endif
    }
    record_here(list, *ready, jobs, rehydrate, copies, then);
}

}  // namespace vicious::gpu::rt

// Host ray tracing: the title's prebuild, build, rehydrate and copy calls as
// the host takes them (rt.h, retranslated).
#include "gpu/rt/rt.h"

#include <algorithm>
#include <cstring>
#include <mutex>
#include <string_view>

#include "bridge/gpudraw.h"
#include "bridge/gputitlelist.h"
#include "core/steps.h"
#include "gpu/host/sidecar.h"
#include "gpu/rt/buildflags.h"
#include "gpu/rt/buildq.h"
#include "gpu/rt/bvh.h"
#include "gpu/mirror/shared.h"

namespace vicious::gpu::rt {

std::vector<CopyRead>& copies_read() {
    thread_local std::vector<CopyRead> copies;
    return copies;
}

bool with_recording(size_t list, const std::function<void(const host::HostList&, void* state)>& f) {
    auto call = +[](void* ctx, const void* h, void* state) {
        if (!h) return;
        (*static_cast<const std::function<void(const host::HostList&, void*)>*>(ctx))(
            *static_cast<const host::HostList*>(h), state);
    };
    using F = std::function<void(const host::HostList&, void*)>;
    return vicious_gpu_list_with_recording(reinterpret_cast<const void*>(list), call,
                                           const_cast<F*>(&f)) != 0;
}

namespace {

// The instance counts the title asked top-level sizes for (`prebuild`): the
// host's size to the largest count answered with it. The title sizes a top
// level's memory once, by a prebuild of its capacity
// (`xmem_bvh_tlas_prebuild`), and builds any count up to that there.
host::Locked<std::map<uint64_t, uint32_t>>& TOP_ASKS = *new host::Locked<std::map<uint64_t, uint32_t>>();

}  // namespace

host::Locked<std::map<uint64_t, uint32_t>>::Guard top_asks() { return TOP_ASKS.lock(); }

namespace {

// The scratch the title gave a build: its address `at` in the title's scratch buffer (`rt_BuildBvhBatch_dup` hands each build
// of a batch the next range of it, on 256 bytes, of the size its prebuild
// returned, the host's), as the host address of the buffer's copy, and the
// bytes to the next build's range in the same call (`sorted`, the call's scratch
// addresses in rising order) or to the buffer's end. The title's buffer is memory the card owns
// (`gbuf_new_rw_transient`: the alias pool or the write-combined heap), whose
// copy is a buffer in the card's memory with unordered access that nothing
// copies in or out (the mirror's owned copy), kept by the list it is used on;
// between batches that reuse the buffer the title puts an unordered access
// barrier, as on the console. None, counted, when the description names no
// scratch, the address is in no memory the card owns, or its host address is
// not on 256 bytes: the build then takes scratch of the layer's own.
std::optional<std::pair<uint64_t, uint64_t>> title_scratch(uint64_t at, std::span<const uint64_t> sorted) {
    const auto refuse = [&](size_t why) -> std::optional<std::pair<uint64_t, uint64_t>> {
        add(why);
        return std::nullopt;
    };
    if (at == 0) return refuse(C_SCRATCH_NONE);
    mirror::ShadowRef copy = mirror::shadow_find(at, 1);
    if (!copy || !copy->owned_only()) {
        static std::once_flag said;
        std::call_once(said, [&] {
            logf(Level::Warn, TARGET,
                 "host ray tracing: a build's scratch is not in memory the card owns; the layer's own is used at={:#x}",
                 at);
        });
        return refuse(C_SCRATCH_NOT_OWNED);
    }
    const uint64_t left = copy->left(at);
    // (the call's scratches in rising order: the first above `at`)
    std::optional<uint64_t> next;
    if (auto s = std::upper_bound(sorted.begin(), sorted.end(), at); s != sorted.end()) next = *s;
    const uint64_t range = next ? std::min(*next - at, left) : left;
    const uint64_t gpu = copy->gpu(at);
    // D3D12 wants a build's scratch on 256 bytes; the title's are (its cursor
    // steps by 256 from its buffer's start), so the host's are when the copy
    // begins where the title's buffer does.
    if (gpu % 256 != 0) return refuse(C_SCRATCH_UNALIGNED);
    copies_read().push_back(CopyRead{std::move(copy), at, range});
    return std::pair{gpu, range};
}

// The compacted-size asks of a build description: its `n` post-build
// descriptions at `at` (each D3D12's 16 bytes, the destination then the info
// type). Asks of another type are
// counted and not answered (the first of each type said once).
std::vector<uint64_t> post_asks(uint32_t n, uint64_t at) {
    std::vector<uint64_t> asks;
    for (uint64_t p = 0; p < uint64_t(std::min<uint32_t>(n, 16)); p++) {
        const std::optional<uint64_t> dest = read<uint64_t>(at + p * 16);
        const std::optional<uint32_t> kind = read<uint32_t>(at + p * 16 + 8);
        if (!dest || !kind) continue;
        if (*dest == 0) continue;
        if (*kind == uint32_t(D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_COMPACTED_SIZE)) {
            add(C_POST_ASKED);
            asks.push_back(*dest);
            continue;
        }
        add(C_POST_OTHER_TYPE);
        static host::Locked<std::vector<uint32_t>>& said = *new host::Locked<std::vector<uint32_t>>();
        auto s = said.lock();
        if (std::find(s->begin(), s->end(), *kind) == s->end()) {
            s->push_back(*kind);
            logf(Level::Warn, TARGET,
                 "host ray tracing: the title asks for post-build information of a type other than the compacted "
                 "size; not answered kind={} dest={:#x}",
                 *kind, *dest);
        }
    }
    return asks;
}

// What `geometry` takes of one geometry description.
struct Taken {
    D3D12_RAYTRACING_GEOMETRY_DESC desc{};
    // The packed index buffer to decode: (host address and bias, triangles,
    // corner swap).
    std::optional<std::tuple<std::pair<uint64_t, uint64_t>, uint32_t, bool, uint32_t>> decode;
    // The quantised positions to decode: (host address and bias of the header,
    // stride).
    std::optional<std::pair<std::pair<uint64_t, uint64_t>, uint32_t>> positions;
    // Its transform (title address, the 48 bytes there now).
    std::optional<std::pair<uint64_t, std::array<uint32_t, 12>>> transform;
    // The title address of its vertices; 0 without any.
    uint64_t vertices = 0;
#ifdef VICIOUS_DIAGNOSTICS
    Source seen;
#endif
};
struct TakenOr {
    std::optional<Taken> taken;
    Refusal refusal = Refusal::Unreadable;
};

// A geometry description (56 bytes) at `g` in host form (`describe`, with the
// build's addresses), the packed index buffer to decode for it, the quantised
// positions to decode for it, its transform (the description's `Transform3x4`
// is set by `place_transforms`), and its title side.
TakenOr geometry(uint64_t g, std::vector<CopyRead>& copies) {
    const auto no = [](Refusal r) { return TakenOr{std::nullopt, r}; };
    DescribedOr d = describe(g, 0);
    if (!d.described) return no(d.refusal);
    Described& x = *d.described;
    const std::optional<uint64_t> comp = component(x.vertex_format);
    if (!comp) return no(Refusal::VertexFormat);
    const auto copy_of = [&](uint64_t at, uint64_t len) -> std::optional<uint64_t> {
        mirror::ShadowRef c = mirror::shadow_find(at, len);
        if (!c || c->left(at) < len) return std::nullopt;
        const uint64_t gpu = c->gpu(at);
        copies.push_back(CopyRead{std::move(c), at, len});
        return gpu;
    };
    Taken t;
    t.desc = x.desc;
    // The title's bytes now: it wrote them before the call and does not again
    // while the record is in use (`Job::transforms`).
    if (x.transform != 0) {
        const std::optional<std::array<uint32_t, 12>> bytes = read<std::array<uint32_t, 12>>(x.transform);
        if (!bytes) return no(Refusal::Unreadable);
        t.transform = std::pair{x.transform, *bytes};
        // One that holds a number that is none, endless or past 1e10: every
        // corner goes to the origin, triangles nothing hits.
        if (std::any_of(bytes->begin(), bytes->end(), [](uint32_t w) { return (w & 0x7FFFFFFF) > 0x501502F9; }))
            t.transform->second = {};
    }
    // Vertex format 16, the console's quantised position (POSITIONS): its
    // header, before the vertex buffer, is read with the vertices from the same
    // host copy.
    const bool quantised = x.vertex_format == 16;
    uint64_t vertex_gpu = 0;
    if (x.vertices > 0) {
        const uint64_t len = uint64_t(x.vertices - 1) * x.stride + vertex_bytes(x.vertex_format);
        uint64_t gpu = 0;
        if (quantised) {
            if (x.vb < HEADER) return no(Refusal::Header);
            const uint64_t header = x.vb - HEADER;
            // Readable title memory: a page that is not reads as zeros in a
            // copy. A piece's address is not memory: its system copy is read
            // (the pieces), and a header outside the vertex buffer's piece is
            // counted.
            mirror::pieces_header(header, x.vb);
            if (!read<std::array<uint32_t, 8>>(mirror::pieces_readable(header, mirror::PieceReader::Header)))
                return no(Refusal::Header);
            const std::optional<uint64_t> c = copy_of(header, HEADER + len);
            if (!c) return no(Refusal::NoCopy);
            gpu = *c + HEADER;
        } else {
            const std::optional<uint64_t> c = copy_of(x.vb, len);
            if (!c) return no(Refusal::NoCopy);
            gpu = *c;
        }
        if (gpu % *comp != 0) return no(Refusal::Alignment);
        if (quantised) {
            const uint64_t header = gpu - HEADER;
            // (the decoded buffer's address is set when it is made)
            t.positions = std::pair{std::pair{header & ~uint64_t(15), header & 15}, uint32_t(x.stride)};
        } else {
            vertex_gpu = gpu;
        }
    }
    uint64_t index_gpu = 0;
    switch (x.index_format) {
        case 0:
            break;
        case 57:
        case 42: {
            const uint64_t size = x.index_format == 57 ? 2 : 4;
            const std::optional<uint64_t> c = copy_of(x.ib, uint64_t(x.indices) * size);
            if (!c) return no(Refusal::NoCopy);
            if (*c % size != 0) return no(Refusal::Alignment);
            index_gpu = *c;
            break;
        }
        // 53 (`describe` takes no other)
        default: {
            const uint64_t len = bvh::packed_indices(x.ib);
            if (len == 0 || len > UINT32_MAX - 16) return no(Refusal::Unreadable);
            const std::optional<uint64_t> c = copy_of(x.ib, len);
            if (!c) return no(Refusal::NoCopy);
            if (*c % 4 != 0) return no(Refusal::Alignment);
            // (the decoded buffer's address is set when it is made)
            t.decode = std::tuple{std::pair{*c & ~uint64_t(15), *c & 15}, x.indices / 3, x.swap, uint32_t(len)};
            break;
        }
    }
    D3D12_RAYTRACING_GEOMETRY_TRIANGLES_DESC& tri = t.desc.Triangles;
    tri.Transform3x4 = 0;
    tri.IndexBuffer = index_gpu;
    tri.VertexBuffer.StartAddress = vertex_gpu;
    t.vertices = x.vertices > 0 ? x.vb : 0;
#ifdef VICIOUS_DIAGNOSTICS
    t.seen = Source{x.vb, x.ib, x.transform, x.stride, x.vertex_format, x.index_format, x.swap, x.vertices, x.indices};
#endif
    return TakenOr{std::move(t), Refusal::Unreadable};
}

}  // namespace

std::vector<std::array<uint8_t, 64>> sample_instances(uint64_t at, uint32_t count) {
    std::vector<std::array<uint8_t, 64>> rows(std::min<uint32_t>(count, 16));
    for (size_t i = 0; i < rows.size(); i++) {
        const uint64_t row = uint64_t(count) * i / rows.size();
        if (!host::read_title(reinterpret_cast<const uint8_t*>(size_t(at + row * 64)), rows[i])) return {};
    }
    return rows;
}

namespace {

// The host form of the D3D12 inputs at `inputs` (type, flags, count, layout,
// pointer) for a structure at `dest`; none (the structure loses any host
// structure it had) when refused.
std::optional<Job> job_of(uint64_t dest, uint64_t inputs) {
    const auto refuse = [&](Refusal r) -> std::optional<Job> {
        refused(r);
        auto m = map();
        gone(*m, dest);
        return std::nullopt;
    };
    const HeaderOr h = header(inputs);
    if (!h.header) return refuse(h.refusal);
    const auto [top, flags, count, at] = *h.header;
    Job job;
    job.dest = dest;
    job.top = top;
    job.flags = flags;
    job.count = count;
    if (count == 0) return job;
    if (top) {
        // 64-byte instance descriptions in title memory.
        const uint64_t len = uint64_t(count) * 64;
        mirror::ShadowRef copy = mirror::shadow_find(at, len);
        if (!copy || copy->left(at) < len) return refuse(Refusal::NoCopy);
        const uint64_t gpu = copy->gpu(at);
        if (gpu % 4 != 0) return refuse(Refusal::Alignment);
        job.instances = std::pair{gpu, uint32_t(gpu & 15)};
        job.described_at = at;
        job.sample = sample_instances(at, count);
#ifdef VICIOUS_DIAGNOSTICS
        {
            std::vector<std::array<uint32_t, 16>> d(std::min<uint32_t>(count, 1u << 16));
            // Title memory holds the descriptions as the CPU wrote them, which
            // is what the build reads, also when the ring member is a buffer
            // the GPU owns (its shader writes come after the build): not a
            // stale read.
            if (host::read_title(reinterpret_cast<const uint8_t*>(at),
                                 std::span<uint8_t>(reinterpret_cast<uint8_t*>(d.data()), d.size() * 64)))
                job.described = std::move(d);
        }
#endif
        copies_read().push_back(CopyRead{std::move(copy), at, len});
        return job;
    }
    std::vector<CopyRead> copies;
    for (uint64_t i = 0; i < count; i++) {
        TakenOr g = geometry(at + i * 56, copies);
        if (!g.taken) return refuse(g.refusal);
        Taken& t = *g.taken;
        const size_t index = job.geometries.size();
        if (t.decode) {
            const auto& [source, triangles, swap, ib_bytes] = *t.decode;
            job.decodes.push_back(Decode{index, source, triangles, swap, ib_bytes});
        }
        if (t.positions) {
            job.positions.push_back(
                Positions{index, t.positions->first, t.desc.Triangles.VertexCount, t.positions->second});
        }
        if (t.transform) job.transforms.push_back(Transform{index, t.transform->first, t.transform->second});
        if (t.vertices != 0) job.vertices.push_back(t.vertices);
        job.geometries.push_back(t.desc);
#ifdef VICIOUS_DIAGNOSTICS
        job.sources.push_back(t.seen);
#endif
    }
    std::vector<CopyRead>& read_now = copies_read();
    for (CopyRead& c : copies) read_now.push_back(std::move(c));
    return job;
}

// What D3D12 lets no update change of its full build, in one number: the level,
// the flags but the update's own, how many, and each geometry's kind, formats,
// counts and whether it has a transform. (Positions, transforms' values and
// addresses may change.) Drivers do not check it.
uint64_t shape_of(const Job& job) {
    uint64_t h = 0xCBF2'9CE4'8422'2325;
    const auto take = [&](uint64_t v) { h = std::rotl((h ^ v) * 0x9E37'79B9'7F4A'7C15, 29); };
    take(uint64_t(job.flags & ~0x20u) << 1 | uint64_t(job.top));
    take(job.count);
    for (const D3D12_RAYTRACING_GEOMETRY_DESC& g : job.geometries) {
        take(uint64_t(g.Type) << 32 | uint64_t(g.Flags));
        if (g.Type != D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES) continue;
        const auto& t = g.Triangles;
        take(uint64_t(t.IndexFormat) << 33 | uint64_t(t.VertexFormat) << 1 | uint64_t(t.Transform3x4 != 0));
        take(uint64_t(t.IndexCount) << 32 | t.VertexCount);
    }
    for (const Transform& t : job.transforms) take(t.geometry);
    return h;
}

// The host's sizes of `job` built in full (an update's scratch beside them),
// into Job::info: the prebuild of the inputs the build will take, with the
// addresses the build sets later (transforms, decoded indices and positions,
// the instances) present.
void size_job(const Ready& ready, Job& job) {
    job.shape = shape_of(job);
    // (a live buffer of ours; its address is only compared with null by the
    // prebuild)
    const uint64_t stand_in = ready.empty->GetGPUVirtualAddress();
    std::span<const D3D12_RAYTRACING_GEOMETRY_DESC> geometries = job.geometries;
    std::vector<D3D12_RAYTRACING_GEOMETRY_DESC> stood;
    if (!job.transforms.empty() || !job.decodes.empty() || !job.positions.empty()) {
        stood = job.geometries;
        for (const Transform& t : job.transforms) stood[t.geometry].Triangles.Transform3x4 = stand_in;
        for (const Decode& d : job.decodes) stood[d.geometry].Triangles.IndexBuffer = stand_in;
        for (const Positions& p : job.positions) stood[p.geometry].Triangles.VertexBuffer.StartAddress = stand_in;
        geometries = stood;
    }
    const uint64_t instances = job.top && job.count > 0 ? stand_in : 0;
    const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs =
        host_inputs(job.top, job.flags & ~0x20u, job.count, geometries, instances);
    // (inputs whose descriptions live through the call; D3D12 reads no address)
    job.told = prebuild_info(ready.device.get(), inputs, &job.info);
}

// The structure a rehydrate at `dest` would
// build, kept from an earlier build of the same inputs (`cache::look`), is
// mapped there: the same range of its slab, positions copy and compacted size;
// no card work.
void reuse(uint64_t dest, cache::Hit hit) {
    Structure s;
    s.resource = hit.lease->resource;
    s.gpu = hit.lease->gpu;
    s.size = hit.lease->len;
    s.lease = std::move(hit.lease);
    s.top = false;
    s.updatable = false;
    s.range = std::move(hit.range);
    s.compactable = hit.compactable;
    s.compacted = std::move(hit.compacted);
    {
        auto m = map();
        put(*m, dest, std::move(s));
    }
#ifdef VICIOUS_DIAGNOSTICS
    report_made(dest, "rehydrated (kept from an earlier build)");
#endif
}

#ifdef VICIOUS_DIAGNOSTICS
// The transforms' check since the last report: the same at the submission,
// changed, not readable.
std::atomic<uint64_t> TRANSFORM_CHECK[3] = {};
constexpr size_t T_SAME = 0;
constexpr size_t T_CHANGED = 1;
constexpr size_t T_UNREADABLE = 2;

// The transforms' check (diagnostics builds), at the submission of the list a
// call's builds were recorded on: the title's 48 bytes at each transform's
// address against those read at the call (TRANSFORM_CHECK).
void transforms_checked(const std::vector<std::pair<uint64_t, std::array<uint32_t, 12>>>& kept) {
    for (const auto& [at, bytes] : kept) {
        std::array<uint32_t, 12> now{};
        size_t i = T_SAME;
        if (!host::read_title(reinterpret_cast<const uint8_t*>(at),
                              std::span<uint8_t>(reinterpret_cast<uint8_t*>(now.data()), 48))) {
            i = T_UNREADABLE;
        } else if (now != bytes) {
            static std::atomic<uint32_t> said{0};
            if (said.fetch_add(1, std::memory_order_relaxed) < 8)
                logf(Level::Warn, TARGET,
                     "host ray tracing: a geometry transform changed in title memory between the title's build call "
                     "and the submission of its list, the build used the bytes at the call (the first 8 are said) "
                     "at={:#x}",
                     at);
            i = T_CHANGED;
        }
        TRANSFORM_CHECK[i].fetch_add(1, std::memory_order_relaxed);
    }
}
#endif

}  // namespace

#ifdef VICIOUS_DIAGNOSTICS
std::array<uint64_t, 3> take_transform_check() {
    std::array<uint64_t, 3> n{};
    for (size_t i = 0; i < 3; i++) n[i] = TRANSFORM_CHECK[i].exchange(0, std::memory_order_relaxed);
    return n;
}
#endif

// In place of the DLL's `BuildRaytracingAccelerationStructureBatched2X(list,
// count, descs)`: the title's asks for compacted sizes (the descriptions'
// post-build information) are answered from the host structures.
//
// Each structure is built at its destination, in the block of the title's
// structure memory it lies in, when its host size fits the range the title
// gave it (`placed`, decided here, where no lock of the layer is held: the
// arena's entries take a lock of the title's), with the scratch the title gave
// it (`title_scratch`).
void built(size_t list, uint32_t count, const uint8_t* descs) {
    const Ready* ready = rt::ready();
    if (!ready) return;
    add(C_CALL_BUILDS);
    const uint64_t n = count;
    const uint64_t base = reinterpret_cast<uint64_t>(descs);
    // The call's 80-byte descriptions read in one go: in place, a fault sending it to the kernel's read, which
    // takes the whole as well; their destinations and scratch addresses come
    // from that copy. Where the whole cannot be read, each is read alone.
    std::vector<uint64_t> words;
    if (n > 0 && base >= 0x1'0000) {
        words.resize(size_t(n) * 10);
        auto* const bytes = reinterpret_cast<uint8_t*>(words.data());
        const size_t len = words.size() * 8;
        if (!mirror::safecopy_copy_known(descs, bytes, len) &&
            !host::read_into(descs, std::span<uint8_t>(bytes, len)))
            words.clear();
    }
    const auto word = [&](uint64_t i, uint64_t off) -> std::optional<uint64_t> {
        if (!words.empty()) return words[size_t(i * 10 + off / 8)];
        return read<uint64_t>(base + i * 80 + off);
    };
    // Every description's scratch address (+0x28): each build's range ends
    // where the next of the call begins.
    std::vector<uint64_t> scratches(n);
    for (uint64_t i = 0; i < n; i++) scratches[i] = word(i, 0x28).value_or(0);
    std::vector<uint64_t> rising = scratches;
    std::sort(rising.begin(), rising.end());
    std::vector<Job> jobs;
    for (uint64_t i = 0; i < n; i++) {
        const uint64_t d = base + i * 80;
        const std::optional<uint64_t> dest = word(i, 0);
        if (!dest || *dest == 0) continue;
        // (its post-build descriptions: their count at +0x30, the pointer at +0x38)
        std::vector<uint64_t> posts = post_asks(uint32_t(word(i, 0x30).value_or(0)), word(i, 0x38).value_or(0));
        std::optional<Job> job = job_of(*dest, d + 8);
        if (!job) continue;
        job->posts = std::move(posts);
        size_job(*ready, *job);
        // An update writes where its source stands and needs the source's
        // bytes (D3D12: "the memory requirement for the output acceleration
        // structure is the same as in the input"), not a full build's: the
        // title updates a compacted structure in the range it allocated at the
        // compacted size. An update with no structure to update is made a full
        // build (`record_jobs`) and needs a full build's.
        std::optional<uint64_t> standing;
        if (job->flags & 0x20) {
            auto m = map();
            if (auto e = m->find(*dest); e != m->end() && e->second.takes_update(job->shape))
                standing = e->second.size;
        }
        uint64_t need = job->info.ResultDataMaxSizeInBytes;
        std::string_view what = "a build";
        if (standing) {
            need = *standing;
            what = "an update";
        } else if (job->flags & 0x20) {
            what = "an update with no structure, a full build";
        }
        // The structure standing there, of the title's block at the same size,
        // keeps its place (its block and span) for the build; else placed.
        std::optional<std::pair<Com<ID3D12Resource>, std::shared_ptr<Span>>> at;
        uint64_t range = 0;
        // (Hut too fat for big beast's boulder stands in stretch of middle man's own: touch-up stays there, footpath and
        // ground drawing of all huts with it.)
        static const bool stay = core::step_on("H11");
        bool own = false;
        {
            auto m = map();
            if (auto e = m->find(*dest); e != m->end()) {
                if (!e->second.lease && e->second.size == need && e->second.resource)
                    at = std::pair{e->second.resource, e->second.span};
                else
                    own = stay && standing && e->second.lease;
            }
        }
        if (own) {
            const uint64_t given = given_range(*dest);
            own = given != 0 && given < need;
        }
        // (the range of a kept place read here: no lock of the layer is held)
        if (at) range = given_range(*dest);
        if (!at && !own) at = placed(*dest, need, what, &range);
        job->scratch = title_scratch(scratches[i], rising);
        // (no place at its destination: built in a range of the layer's own,
        // as a rehydrate is, never left out)
        if (at) {
            job->block = std::move(at->first);
            if (at->second) job->span = std::pair{std::move(at->second), need};
            job->range = range;
        }
        jobs.push_back(std::move(*job));
    }
    record_with(list, std::move(jobs), std::exchange(copies_read(), {}), false, {});
}

// The build of the prebuilt structure the title streams in to `dest`, from its
// inputs (24 bytes at `inputs`), sized; none when refused.
static std::optional<Job> streamed_job(const Ready& ready, uint64_t dest, uint64_t inputs) {
    std::optional<Job> job = job_of(dest, inputs);
    if (!job) return std::nullopt;
    job->flags &= ~0x20u;
    // A structure built once says what it takes, and is moved to a range of
    // that size (rtmoves.cpp).
    if (!job->top && !(job->flags & uint32_t(D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_UPDATE)) &&
        shrink_on())
        job->flags |= uint32_t(D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_COMPACTION);
    size_job(ready, *job);
    return job;
}

// In place of the DLL's `RehydrateRaytracingAccelerationStructureBatched2X(list,
// count, descs, cpu)`: full builds from the descriptions' inputs, every one of
// them on the call's own list, however many it names. Diagnostics
// builds also count the opaque bits of the dehydrated leaves against the
// geometries' flags (`leaf_flags`).
void rehydrated(size_t list, uint32_t count, const uint8_t* descs, const uint64_t* cpu) {
    const Ready* ready = rt::ready();
    if (!ready) return;
    add(C_CALL_REHYDRATES);
#ifndef VICIOUS_DIAGNOSTICS
    (void)cpu;
#endif
    // (the description's index, its address, its destination)
    struct Named {
        uint64_t i, d, dest;
    };
    std::vector<Named> dests;
    const uint64_t base = reinterpret_cast<uint64_t>(descs);
    for (uint64_t i = 0; i < count; i++) {
        const uint64_t d = base + i * 48;
        const std::optional<uint64_t> dest = read<uint64_t>(d);
        if (dest && *dest != 0) dests.push_back(Named{i, d, *dest});
    }
    // A rehydrate where a structure stands: the title rehydrates a blob again
    // while its resource is loaded (or names one where its memory was not seen
    // taken back).
    {
        uint64_t over = 0;
        auto m = map();
        for (const Named& e : dests) over += m->contains(e.dest) ? 1 : 0;
        add(C_REHYDRATE_OVER, over);
    }
    // The cache: each description's key; a kept structure maps at its name with
    // no build; the others are kept once recorded.
    copies_read().clear();
    std::vector<Job> jobs;
    std::vector<std::pair<uint64_t, cache::Keyed>> keyed;
    for (const auto& [i, d, dest] : dests) {
#ifndef VICIOUS_DIAGNOSTICS
        (void)i;
#endif
        std::optional<cache::Keyed> key = cache::key(d);
        if (key) {
            if (std::optional<cache::Hit> hit = cache::look(*key)) {
                reuse(dest, std::move(*hit));
                continue;
            }
        }
        std::optional<Job> job = streamed_job(*ready, dest, d + 8);
        if (!job) continue;
#ifdef VICIOUS_DIAGNOSTICS
        leaf_flags(*job, d, reinterpret_cast<uint64_t>(cpu), i);
#endif
        if (key) keyed.emplace_back(dest, std::move(*key));
        jobs.push_back(std::move(*job));
    }
    record_with(list, std::move(jobs), std::exchange(copies_read(), {}), true,
                [keyed = std::move(keyed)](const host::HostList& t) {
                    for (const auto& [dest, k] : keyed) cache::built(t, dest, k);
                });
}

// In place of the DLL's `CopyRaytracingAccelerationStructure(list, dest,
// source, mode)`: a copy in the compacting mode (D3D12's, 1) of a source built
// with `ALLOW_COMPACTION` whose compacted size the card has written compacts
// the host structure to that size; any other copy is a clone, counted by why.
// The copy is made at its destination, in its block, when its size fits the
// range the title gave it (`placed`).
void copied(size_t list, uint64_t dest, uint64_t source, uint32_t mode) {
    const Ready* ready = rt::ready();
    if (!ready) return;
    constexpr uint32_t COMPACT = uint32_t(D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE_COMPACT);
    constexpr uint32_t CLONE = uint32_t(D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE_CLONE);
    add(C_CALL_COPIES);
    // (Hut carried onto itself: it stands there already.)
    static const bool stands = core::step_on("B1");
    if (dest == source && stands) return;
    // `VICIOUS_RT_BUILD_QUEUE`: the copy reads a structure the compute queue
    // may build.
    if (buildq::building(source) || buildq::building(dest)) buildq::reader(list);
    if (mode != COMPACT && mode != CLONE) {
        add(C_COPY_OTHER_MODE);
        static host::Locked<std::vector<uint32_t>>& said = *new host::Locked<std::vector<uint32_t>>();
        auto s = said.lock();
        if (std::find(s->begin(), s->end(), mode) == s->end()) {
            s->push_back(mode);
            logf(Level::Warn, TARGET,
                 "host ray tracing: a structure copy of a mode other than clone and compact; made as a clone mode={}",
                 mode);
        }
    }
    // The compacted size when this copy compacts, read once (the card writes
    // it), and the bytes the copy needs: the map is not held over the title's
    // arena entries (`placed`).
    std::optional<std::pair<std::optional<uint64_t>, uint64_t>> sized;
    std::pair<uint64_t, uint64_t> stood{};  // (where spring stands, how far)
    // A top level's instance array, for its copy's (length, triangles).
    std::optional<std::pair<uint64_t, uint64_t>> array;
    {
        auto m = map();
        if (auto e = m->find(source); e != m->end()) {
            const Structure& from = e->second;
            stood = std::pair{from.gpu, from.size};
            std::optional<uint64_t> compact;
            if (mode == COMPACT) {
                if (!from.compactable) {
                    add(C_COMPACT_UNFLAGGED);
                } else {
                    compact = from.compacted_size();
                    if (!compact) add(C_COMPACT_UNREAD);
                }
            }
            sized = std::pair{compact, compact.value_or(from.size)};
            if (from.top && from.range) {
                auto d = m->find(dest);
                if (d == m->end() || !d->second.top || !d->second.range || d->second.range->len < from.range->len)
                    array = std::pair{from.range->len, from.range->triangles};
            }
        }
    }
    if (!sized) {
        add(C_COPY_WITHOUT);
        auto m = map();
        gone(*m, dest);
        return;
    }
    const auto [compact, size] = *sized;
    // At the destination, in its block, when it fits the range the title gave
    // it.
    auto at = placed(dest, size, compact ? "a compaction copy" : "a copy");
    // (Carried onto part of itself, spirit may not: hut gets middle man's stretch, that nobody else stands on.)
    if (at && stands && stood.first < dest + size && dest < stood.first + stood.second) at.reset();
    // (no place there: a range of the layer's own, as a build's)
    std::shared_ptr<Lease> lease;
    if (!at) lease = insist("a structure's copy", size, [&] { return Lease::take(size); });
    std::shared_ptr<Range> room;
    if (array) room = insist("a top level's instance array", array->first, [&] { return allocate(array->first, array->second, true); });
    Com<ID3D12Resource> block = at ? std::move(at->first) : lease->resource;
    std::shared_ptr<Span> span = at ? std::move(at->second) : nullptr;
    const bool done = with_recording(list, [&](const host::HostList& l, void* state) {
        auto m = map();
        auto fe = m->find(source);
        if (fe == m->end()) {
            add(C_COPY_WITHOUT);
            gone(*m, dest);
            return;
        }
        const Structure& from = fe->second;
        const uint64_t from_gpu = from.gpu;
        const bool top = from.top;
        std::shared_ptr<Holds> holds = from.holds;
        // A compacted structure takes updates as its source did (D3D12 keeps
        // in it what an update needs while ALLOW_UPDATE is set, and an update's
        // output needs its input's bytes: the title updates it in place, in the
        // range of the compacted size) and is not compacted again; a clone
        // keeps the source's flags and compacted size.
        const bool updatable = from.updatable;
        const uint64_t shape = from.shape;
        const bool told = from.told;
        bool compactable = false;
        std::optional<PostSlot> compacted;
        std::optional<PostSlot> updated;
        if (!compact) {
            compactable = from.compactable;
            compacted = from.compacted;
            updated = from.updated;
        }
        if (compact) {
            add(C_COMPACTED);
            add(C_COMPACTED_FROM, from.size);
            add(C_COMPACTED_TO, *compact);
        }
        Com<ID3D12Resource> from_resource = from.resource;
        std::shared_ptr<Span> from_span = from.span;
        std::shared_ptr<Range> from_range = from.range;
        auto ranges = from.ranges;
        ID3D12GraphicsCommandList4* raw4 = nullptr;
        if (FAILED(l.list->QueryInterface(IID_PPV_ARGS(&raw4))) || !raw4) {
            gone(*m, dest);
            return;
        }
        const Com<ID3D12GraphicsCommandList4> l4(raw4);
        Com<ID3D12Resource> resource = std::move(block);
        const uint64_t gpu = lease ? lease->gpu : dest;
        // The copy's positions: the destination's own range again where it
        // holds them, else a new one.
        const auto fits = [&](const Structure& s) {
            return s.range && from_range && s.range->len >= from_range->len;
        };
        std::shared_ptr<Range> range;
        if (from_range) {
            if (auto d = m->find(dest); d != m->end() && d->second.top == top && fits(d->second)) range = d->second.range;
            if (!range && room && room->len >= from_range->len) range = room;
            if (!range) range = allocate(from_range->len, from_range->triangles, from_range->array);
        }
        if (top && from_range && !range) {
            host::fail("host ray tracing: no room for a top level's instance array in its copy");
        }
        const auto how = compact ? D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE_COMPACT
                                 : D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE_CLONE;
        // Spring piled up, far camp's tail sniffs done, pond's stretches loose (crack trail; both huts breathing as
        // trail clutches them).
        // (Both in same place: nothing to carry.)
        const bool same_place = stands && from_range && range && from_range->at < range->at + range->len && range->at < from_range->at + from_range->len;
        const bool pool_copy = from_range && range && !same_place;
        uav_barriers(l4.get(), {from_resource.get(), resource.get(), pool_copy ? ready->copies.pool.get() : nullptr});
        l4->CopyRaytracingAccelerationStructure(gpu, from_gpu, how);
        if (pool_copy) {
            const Copies& copies = ready->copies;
            copies.copy.bind(l.list.get());
            const uint32_t quads = uint32_t(from_range->len / 16);
            const uint32_t groups = std::clamp((quads + 63) / 64, 1u, MOST_GROUPS);
            // (the pool lives as long as the process, both ranges while the list
            // holds them)
            const uint32_t constants[4] = {uint32_t(from_range->at), uint32_t(range->at), quads, groups * 64};
            l.list->SetComputeRoot32BitConstants(0, 4, constants, 0);
            l.list->SetComputeRootUnorderedAccessView(1, copies.gpu);
            l.list->Dispatch(groups, 1, 1);
            l.hold(host::Retired::of(std::array<std::shared_ptr<Range>, 2>{from_range, range}));
            vicious_gpu_draw_host_compute_lost(state);
            POS[X_COPIED].fetch_add(1, std::memory_order_relaxed);
        }
        uav_barriers(l4.get(), {resource.get(), pool_copy ? ready->copies.pool.get() : nullptr});
        l.keep(from_resource.get());
        l.keep(resource.get());
        keep_span(l, from_span);
        keep_span(l, span);
        if (lease) l.hold(host::Retired::of(lease));
        Structure s;
        s.resource = std::move(resource);
        s.gpu = gpu;
        s.size = lease ? lease->len : size;
        s.lease = lease;
        s.span = span;
        s.top = top;
        s.updatable = updatable;
        s.told = told;
        s.shape = shape;
        s.holds = std::move(holds);
        s.range = std::move(range);
        s.ranges = std::move(ranges);
        s.compactable = compactable;
        s.compacted = std::move(compacted);
        s.updated = std::move(updated);
        put(*m, dest, std::move(s));
        add(C_COPIES);
#ifdef VICIOUS_DIAGNOSTICS
        report_copied(dest, source, top);
#endif
    });
    if (!done) add(C_NO_LIST);
}

HeaderOr header(uint64_t at) {
    // The 24 bytes in one read: all of them are needed.
    struct Raw {
        uint32_t kind, flags, count, layout;
        uint64_t descs;
    };
    static_assert(sizeof(Raw) == 24);
    if (const std::optional<Raw> r = read<Raw>(at)) {
        if (r->count > 0 && r->layout != 0) return HeaderOr{std::nullopt, Refusal::Layout};
        return HeaderOr{Header{r->kind == 0, r->flags & 0x3F, r->count, r->descs}, Refusal::Unreadable};
    }
    return HeaderOr{std::nullopt, Refusal::Unreadable};
}

std::optional<uint64_t> component(uint32_t format) {
    switch (format) {
        case 6:
        case 16:
        case 24:
            return 4;
        case 10:
        case 34:
        case 13:
        case 37:
        case 11:
        case 35:
            return 2;
        case 28:
        case 31:
        case 49:
        case 51:
            return 1;
        default:
            return std::nullopt;
    }
}

uint64_t vertex_bytes(uint32_t format) {
    switch (format) {
        case 6:
            return 12;
        case 16:
        case 10:
        case 13:
        case 11:
            return 8;
        case 34:
        case 37:
        case 35:
        case 24:
        case 28:
        case 31:
            return 4;
        default:
            return 2;
    }
}

// The geometry description (56 bytes: type, flags, transform, index format,
// vertex format, index count, vertex count, index buffer, vertex buffer,
// stride) at `g` in host form, reading no buffer: what the build takes
// (`geometry` sets its addresses) and the prebuild sizes (`prebuild`), so that
// the title is told the sizes of what the host builds. The host's formats:
// format 16 (quantised positions) decoded to R32G32B32_FLOAT with a stride of
// 12, the packed index format 53 decoded to R16_UINT, three indices a triangle
// (what the title tells its prebuilds: 57 and that count). D3D12's prebuild may
// look at whether an address is null and at nothing behind it: each address
// the build will have (a transform where the field is not 0, an index buffer
// where there is an index format, a vertex buffer where there are vertices) is
// `stand_in` here, the others 0. Counts are cut to whole triangles; a
// geometry with none, or without vertices, is empty: no buffers, no transform,
// the geometries behind it keep their places.
DescribedOr describe(uint64_t g, uint64_t stand_in) {
    const auto no = [](Refusal r) { return DescribedOr{std::nullopt, r}; };
    // The 56 bytes in one read: all of them are needed.
    struct Raw {
        uint32_t kind, flags;
        uint64_t transform;
        uint32_t index_format, vertex_format, indices, vertices;
        uint64_t ib, vb, stride_word;
    };
    static_assert(sizeof(Raw) == 56);
    const std::optional<Raw> r = read<Raw>(g);
    if (!r) return no(Refusal::Unreadable);
    if (r->kind != 0) return no(Refusal::Procedural);
    // The console's stride is the low 15 bits; bit 15 swaps corners 0 and 2 of
    // a packed index buffer's triangles.
    const uint64_t stride = r->stride_word & 0x7FFF;
    const bool swap = (r->stride_word & 0x8000) != 0;
    const std::optional<uint64_t> comp = component(r->vertex_format);
    if (!comp) return no(Refusal::VertexFormat);
    if (r->vertices > 0 && stride % *comp != 0) return no(Refusal::Alignment);
    // What the build reads: the decoded positions of format 16, else the
    // title's vertices.
    const DXGI_FORMAT vertex_host = r->vertex_format == 16 ? DXGI_FORMAT_R32G32B32_FLOAT : DXGI_FORMAT(r->vertex_format);
    const uint64_t stride_host = r->vertex_format == 16 ? 12 : stride;
    DXGI_FORMAT index_host = DXGI_FORMAT_UNKNOWN;
    switch (r->index_format) {
        case 0:
            break;
        case 57:
        case 42:
            index_host = DXGI_FORMAT(r->index_format);
            break;
        case 53:
            index_host = DXGI_FORMAT_R16_UINT;
            break;
        default:
            return no(Refusal::IndexFormat);
    }
    const uint32_t corners = (r->index_format != 0 ? r->indices : r->vertices) / 3 * 3;
    const bool empty = corners == 0 || r->vertices == 0;
    const uint32_t indices = !empty && r->index_format != 0 ? corners : 0;
    const uint32_t vertices = empty ? 0 : r->index_format != 0 ? r->vertices : corners;
    const uint64_t transform = empty ? 0 : r->transform;
    const auto present = [&](bool yes) { return yes ? stand_in : uint64_t(0); };
    Described x;
    x.desc.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
    x.desc.Flags = D3D12_RAYTRACING_GEOMETRY_FLAGS(r->flags & 3);
    D3D12_RAYTRACING_GEOMETRY_TRIANGLES_DESC& t = x.desc.Triangles;
    t.Transform3x4 = present(transform != 0);
    t.IndexFormat = empty ? DXGI_FORMAT_UNKNOWN : index_host;
    t.VertexFormat = vertex_host;
    t.IndexCount = indices;
    t.VertexCount = vertices;
    t.IndexBuffer = present(indices > 0);
    t.VertexBuffer.StartAddress = present(vertices > 0);
    t.VertexBuffer.StrideInBytes = stride_host;
    x.index_format = empty ? 0 : r->index_format;
    x.vertex_format = r->vertex_format;
    x.transform = transform;
    x.indices = indices;
    x.vertices = vertices;
    x.ib = r->ib;
    x.vb = r->vb;
    x.stride = stride;
    x.swap = swap;
    return DescribedOr{x, Refusal::Unreadable};
}

D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS host_inputs(
    bool top, uint32_t flags, uint32_t count, std::span<const D3D12_RAYTRACING_GEOMETRY_DESC> geometries,
    uint64_t instances) {
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS in{};
    in.Type = top ? D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL
                  : D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
    // (At the prebuild and the build alike, so the sizes the title is told fit
    // the build.)
    in.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS(build_flags(top, flags));
    in.NumDescs = top ? count : uint32_t(geometries.size());
    in.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
    if (top)
        in.InstanceDescs = instances;
    else
        in.pGeometryDescs = geometries.data();
    return in;
}

// In place of the DLL's `GetRaytracingAccelerationStructurePrebuildInfo(inputs,
// stream, info)`: the sizes (result, scratch, update scratch) the title is told
// for a structure of the 24-byte D3D12 inputs at `inputs` (descriptions as the
// build's, `header` and `describe`), the host device's prebuild of them; 0 for
// inputs the layer does not build by their description (counted by why), which
// the title takes as no structure. None without host ray tracing (`ready`): the
// console library answers (bvh.cpp). The stream description (the console's, of
// a dehydrated structure) is null at every call the title makes; one that is
// not is said once, counted and not read.
std::optional<std::array<uint64_t, 3>> prebuild(uint64_t inputs, uint64_t stream) {
    const Ready* ready = rt::ready();
    if (!ready) {
        add(C_PREBUILD_CONSOLE);
        return std::nullopt;
    }
    if (stream != 0) {
        add(C_PREBUILD_STREAM);
        static std::once_flag said;
        std::call_once(said, [&] {
            logf(Level::Warn, TARGET,
                 "host ray tracing: a prebuild with a stream description; answered with the host's sizes of its "
                 "inputs, the description not read stream={:#x}",
                 stream);
        });
    }
    // (a live buffer of ours; its address is only compared with null by the
    // prebuild)
    const uint64_t stand_in = ready->empty->GetGPUVirtualAddress();
    const HeaderOr h = header(inputs);
    if (!h.header) {
        zero(h.refusal);
        return std::array<uint64_t, 3>{};
    }
    const Header& hh = *h.header;
    std::vector<D3D12_RAYTRACING_GEOMETRY_DESC> geometries;
    if (!hh.top) {
        for (uint64_t i = 0; i < hh.count; i++) {
            DescribedOr d = describe(hh.descs + i * 56, stand_in);
            if (!d.described) {
                zero(d.refusal);
                return std::array<uint64_t, 3>{};
            }
            geometries.push_back(d.described->desc);
        }
    }
    const uint64_t instances = hh.top && hh.count > 0 ? stand_in : 0;
    const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS in =
        host_inputs(hh.top, hh.flags, hh.count, geometries, instances);
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info{};
    // (inputs whose descriptions live through the call; D3D12 reads no address)
    prebuild_info(ready->device.get(), in, &info);
    add(hh.top ? C_PREBUILD_TOP : C_PREBUILD_BOTTOM);
    if (hh.top && info.ResultDataMaxSizeInBytes > 0) {
        auto asked = top_asks();
        uint32_t& most = (*asked)[info.ResultDataMaxSizeInBytes];
        most = std::max(most, hh.count);
    }
    // A scratch of 0 is the title's word for no structure as much as a result
    // of 0; D3D12 may need none for a structure it builds: the title is told
    // 256 bytes (the scratch's alignment) for it.
    const uint64_t result = info.ResultDataMaxSizeInBytes;
    const uint64_t scratch =
        result > 0 ? std::max<uint64_t>(info.ScratchDataSizeInBytes, 256) : info.ScratchDataSizeInBytes;
    return std::array<uint64_t, 3>{result, scratch, info.UpdateScratchDataSizeInBytes};
}

// Puts the jobs' transforms (Job::transforms) in `l`'s upload memory, 48 bytes
// each (on 16 bytes, as D3D12 asks), and points their geometries'
// `Transform3x4` there.
// In diagnostics builds the title's bytes are read again when the list is
// submitted, where the mirror read them before, and compared
// (`transforms_checked`).
void place_transforms(const host::HostList& l, std::vector<Job>& jobs) {
    size_t n = 0;
    for (const Job& j : jobs) n += j.transforms.size();
    if (n == 0) return;
    const std::optional<std::pair<uint64_t, uint8_t*>> got =
        insist("the transforms of a build", 48 * uint64_t(n), [&] { return l.scratch(48 * uint64_t(n)); });
    const auto [gpu, data] = *got;
    uint64_t at = 0;
    for (Job& job : jobs) {
        for (const Transform& t : job.transforms) {
            // (`data` maps `48 * n` bytes of upload memory the list holds until
            // it is reset; `at` stays below that)
            std::memcpy(data + at, t.bytes.data(), 48);
            job.geometries[t.geometry].Triangles.Transform3x4 = gpu + at;
            at += 48;
        }
    }
    add(C_TRANSFORMS, n);
#ifdef VICIOUS_DIAGNOSTICS
    std::vector<std::pair<uint64_t, std::array<uint32_t, 12>>> kept;
    for (const Job& j : jobs)
        for (const Transform& t : j.transforms) kept.emplace_back(t.at, t.bytes);
    l.defer_host([kept = std::move(kept)] { transforms_checked(kept); });
#endif
}

}  // namespace vicious::gpu::rt

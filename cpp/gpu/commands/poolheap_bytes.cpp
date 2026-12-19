// `VICIOUS_ALIAS_SHARE=verify`: the sharing path run on shadow copies, and
// their bytes compared (7 Dec 2026).
//
// The title's textures keep a host copy of their own each (nothing is
// shared). The layout's textures-alone heaps are made for real, empty
// (poolheap.cpp's lay_out, the shadow heaps: what `textures` holds), and
// each texture the title uses gets a shadow copy placed there at its
// offset, overlapping its peers as `textures` would place its host copy.
//
// Mirrors. Behind the lists of a graphics submission (copyback.cpp's
// `behind`, the list that already runs behind them), each texture whose
// barriers in the submission end in a layout that only reads, and that may
// have been written in it (a barrier into use, or to a layout that writes,
// or a shadow not yet in step), is copied whole into its shadow copy: in
// the order of its last barrier, so that where two overlap the later
// owner's bytes are the ones left, as with sharing. A mirror over a shadow
// copy marks every peer whose place it overlaps as written over
// ("clobbered").
//
// Compares. A texture whose first barrier in the submission takes it from
// a defined layout (the title keeps its bytes) and every barrier of which
// there leaves it in a layout that only reads, whose shadow copy was
// mirrored after it was last written: its host copy's first subresource
// and its shadow copy's are copied to read-back buffers in the same list,
// before that submission's mirrors, and compared byte for byte when the
// list has run (the host's `read_backs`). With sharing the host copy would
// be the shadow copy: a difference is bytes a peer left in it (must be
// zero). A compare of a texture whose last mirror landed on bytes a peer's
// mirror had written (a hand-over to it) is a hand-over compared: the
// self-check's count (poolheap.cpp's at_exit).
//
// Bounded: 4 compares a frame (first subresources of 64 MiB or less, not
// multisampled), 2 GiB of mirrors a frame (a texture over the bound is left
// out of step and not compared until mirrored again). Compute-queue
// submissions are not mirrored (the list behind is a graphics one): the
// textures they name leave step. Not seen: a texture the title writes with
// no barrier at all while it rests in a layout that writes (it is not
// compared until a barrier takes it to one that only reads and it is
// mirrored there), and other subresources than the first in the compare.
//
// Locks: MEMBERS on the submission thread with nothing of ours held
// (poolheap_shadow_place takes the pool's state under it, nothing else);
// LANDING alone, at landing.

#include "gpu/commands/poolheap.h"

#include <algorithm>
#include <format>
#include <unordered_map>

#include "bridge/gpumem.h"
#include "gpu/commands/barriers.h"
#include "gpu/mirror/shared.h"

namespace vicious::gpu::commands {

using resource::Com;

// What runs behind a submission's lists.
struct BytesWork;

namespace {

constexpr std::string_view TARGET = "vicious_gpu::poolheap::bytes";

// Compares a frame, at most; a compared subresource's bytes, at most.
constexpr uint64_t MOST_COMPARES = 4;
constexpr uint64_t MOST_COMPARE_BYTES = 64 << 20;
// Mirrored bytes a frame, at most.
constexpr uint64_t MOST_MIRROR_BYTES = uint64_t(2) << 30;

// Whether the title's layout `layout` (a D3D12_BARRIER_LAYOUT) only reads:
// generic read, depth read, shader resource, copy and resolve source,
// shading rate source, and the direct and compute queues' of these. Every
// other (common included) may write.
bool reads_only(uint32_t layout) {
    switch (layout) {
        case 1: case 5: case 6: case 7: case 9: case 11: case 19: case 21: case 22: case 25: case 27: case 28:
            return true;
        default: return false;
    }
}

// The counts since the start.
constexpr size_t SHADOW_HEAP_MB = 0, SHADOW_HEAPS_REFUSED = 1, SHADOWS_MADE = 2, SHADOWS_REFUSED = 3, MIRRORS = 4,
                 MIRROR_MB = 5, MIRRORS_OVER_BOUND = 6, COMPARES_SENT = 7, COMPARED = 8, DIFFER = 9,
                 DIFFER_AFTER_PEER = 10, HANDOVERS_COMPARED = 11, COMPARES_OVER_BOUND = 12, COMPARES_NOT_FIT = 13,
                 COMPUTE_LEFT = 14, NOT_RECORDED = 15, MAP_FAILED = 16, CLOBBERS = 17, N = 18;
std::atomic<uint64_t> C[N];
// Differences described so far (the first 8).
std::atomic<uint64_t> SAID{0};

// What the module keeps of a pool texture with a shadow copy.
struct Member {
    size_t object = 0;
    uint64_t placement = 0;
    Com<ID3D12Resource> shadow;
    Com<ID3D12Heap> heap;
    std::vector<size_t> peers;
    // Bytes of a whole copy (the mirror bound).
    uint64_t bytes = 0;
    bool target = false;
    bool multisampled = false;
    // The shadow copy holds the host copy's bytes as last mirrored, and the
    // title has not had it in a layout that writes since.
    bool in_step = false;
    // A peer's mirror wrote over its place since its own last mirror.
    bool clobbered = false;
    // Its last mirror landed on bytes a peer's had written (a hand-over to
    // it), not yet compared.
    bool took_over = false;
};

std::mutex MEMBERS_LOCK;
std::optional<std::unordered_map<size_t, Member>> MEMBERS;

std::mutex SEEN_LOCK;
std::vector<BytesSeen> SEEN;

struct Compare {
    size_t address = 0;
    resource::HostRef own;
    Com<ID3D12Resource> shadow;
    Com<ID3D12Heap> heap;
    Com<ID3D12Resource> read[2];
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    uint32_t rows = 0;
    uint64_t row_bytes = 0;
    bool clobbered = false;
    bool took_over = false;
};

struct Mirror {
    size_t address = 0;
    resource::HostRef own;
    Com<ID3D12Resource> shadow;
    Com<ID3D12Heap> heap;
    bool target = false;
};

// This frame's compares and mirrored bytes.
std::mutex FRAME_LOCK;
uint64_t FRAME[3] = {0, 0, 0};

// What waits for a list to run: the compares, and what the mirrors use.
struct Landing {
    std::vector<Compare> compares;
    std::vector<Mirror> held;
};
std::mutex LANDING_LOCK;
std::optional<std::unordered_map<uint64_t, std::vector<Landing>>> LANDING;

AliasMode alias_mode() { return AliasMode(vicious_gpu_cardmem_alias_mode()); }

// A shadow copy for the texture at `address` whose host copy is `own`.
bool shadow_of(std::unordered_map<size_t, Member>& members, size_t address, size_t object,
               const resource::HostTexture& own) {
    const uint64_t current = vicious_gpu_regions_pool_placements();
    if (auto m = members.find(address); m != members.end() && m->second.object == object && m->second.placement == current)
        return true;
    members.erase(address);
    ID3D12Device* device = resource::host_device();
    if (!device) return false;
    std::optional<ShadowPlace> place = poolheap_shadow_place(address);
    if (!place) return false;
    const D3D12_RESOURCE_DESC desc = own.texture->GetDesc();
    if (!poolheap_same(desc, place->desc)) {
        C[SHADOWS_REFUSED].fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    // In a live heap, at an offset its layout gave.
    Com<ID3D12Resource> shadow;
    if (FAILED(device->CreatePlacedResource(place->heap.get(), place->offset, &desc, D3D12_RESOURCE_STATE_COPY_DEST,
                                            nullptr, IID_PPV_ARGS(shadow.put())))) {
        C[SHADOWS_REFUSED].fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    const uint64_t bytes = device->GetResourceAllocationInfo(0, 1, &desc).SizeInBytes;
    C[SHADOWS_MADE].fetch_add(1, std::memory_order_relaxed);
    Member m;
    m.object = object;
    m.placement = place->placement;
    m.shadow = std::move(shadow);
    m.heap = std::move(place->heap);
    m.peers = std::move(place->peers);
    m.bytes = bytes;
    m.target = (desc.Flags & (D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)) != 0;
    m.multisampled = desc.SampleDesc.Count > 1;
    members[address] = std::move(m);
    return true;
}

// A read-back buffer of `bytes`.
Com<ID3D12Resource> read_back(uint64_t bytes) {
    ID3D12Device* device = resource::host_device();
    if (!device) return {};
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = std::max<uint64_t>(bytes, 1);
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    Com<ID3D12Resource> buffer;
    if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST,
                                               nullptr, IID_PPV_ARGS(buffer.put()))))
        return {};
    vicious_gpu_hostmem_committed(11, &heap, buffer.get());  // Pool::Diagnostics
    return buffer;
}

// Whether every subresource of host copy `own` is in a layout that only
// reads.
bool own_reads_only(const resource::HostTexture& own) {
    for (const auto& [sub, layout] : own.layouts())
        if (!reads_only(layout)) return false;
    return true;
}

D3D12_TEXTURE_COPY_LOCATION location(ID3D12Resource* resource,
                                     const std::optional<D3D12_PLACED_SUBRESOURCE_FOOTPRINT>& footprint) {
    D3D12_TEXTURE_COPY_LOCATION l{};
    // The location borrows the resource; the caller keeps it alive while
    // the list is recorded and run.
    l.pResource = resource;
    if (footprint) {
        l.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        l.PlacedFootprint = *footprint;
    } else {
        l.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        l.SubresourceIndex = 0;
    }
    return l;
}

}  // namespace

struct BytesWork {
    std::vector<Texture> to, back;
    std::vector<Compare> compares;
    std::vector<Mirror> mirrors;
};

// Whether the shadow copies run (`verify`).
bool poolheap_bytes_on() { return alias_mode() == AliasMode::Verify; }

// lay_out made a shadow heap of `bytes`.
void poolheap_bytes_shadow_heap_made(uint64_t bytes) { C[SHADOW_HEAP_MB].fetch_add(bytes >> 20, std::memory_order_relaxed); }

// lay_out could not make a shadow heap (said once).
void poolheap_bytes_shadow_heap_refused() {
    if (C[SHADOW_HEAPS_REFUSED].fetch_add(1, std::memory_order_relaxed) == 0)
        log(Level::Warn, TARGET,
            "alias pool verify: a shadow heap could not be made: its textures are not mirrored (said once)");
}

// The texture barriers of a submitted list on laid-out members, in order.
void poolheap_bytes_submitted(std::vector<BytesSeen> events) {
    std::lock_guard g(SEEN_LOCK);
    // (Bounded: a submission path that never comes behind leaves them.)
    if (SEEN.size() > (size_t(1) << 16)) SEEN.clear();
    for (BytesSeen& e : events) SEEN.push_back(std::move(e));
}

// The member at `address` (object `object`) ended.
void poolheap_bytes_gone(size_t object, size_t address) {
    if (!poolheap_bytes_on()) return;
    std::lock_guard g(MEMBERS_LOCK);
    if (!MEMBERS) return;
    auto m = MEMBERS->find(address);
    if (m != MEMBERS->end() && m->second.object == object) MEMBERS->erase(m);
}

// For copyback.cpp's `behind`: the mirrors and compares behind `runs`, the
// lists of one submission (host lists; none on a compute submission).
BytesWork* poolheap_bytes_behind(const void* const* runs, size_t n) {
    if (!poolheap_bytes_on()) return nullptr;
    std::vector<BytesSeen> seen;
    {
        std::lock_guard g(SEEN_LOCK);
        seen = std::exchange(SEEN, {});
    }
    if (seen.empty()) return nullptr;
    std::vector<uint64_t> ids;
    for (size_t i = 0; i < n; i++) ids.push_back(vicious_gpu_hostlist_id(runs[i]));
    const HostList last = n ? HostList::parts(runs[n - 1]) : HostList{};
    const bool graphics = last.list && last.list->GetType() == D3D12_COMMAND_LIST_TYPE_DIRECT;
    std::unique_lock members_held(MEMBERS_LOCK);
    if (!MEMBERS) MEMBERS.emplace();
    auto& members = *MEMBERS;
    // Each texture's barriers in this submission, in order of first use.
    struct Use {
        size_t object = 0;
        bool first_into_use = false;
        bool any_into_use = false;
        bool all_read = false;
        bool last_read = false;
        size_t last_at = 0;
        resource::HostRef copy;
    };
    std::vector<std::pair<size_t, Use>> uses;
    for (size_t at = 0; at < seen.size(); at++) {
        BytesSeen& s = seen[at];
        if (std::find(ids.begin(), ids.end(), s.list) == ids.end() || !graphics) {
            // Another submission's (or the compute queue's): out of step.
            if (auto m = members.find(s.address); m != members.end()) m->second.in_step = false;
            C[COMPUTE_LEFT].fetch_add(1, std::memory_order_relaxed);
            continue;
        }
        const bool read = reads_only(s.after);
        auto u = std::find_if(uses.begin(), uses.end(),
                              [&](const auto& p) { return p.first == s.address && p.second.object == s.object; });
        if (u != uses.end()) {
            u->second.any_into_use |= s.into_use;
            u->second.all_read &= read;
            u->second.last_read = read;
            u->second.last_at = at;
            if (s.copy) u->second.copy = std::move(s.copy);
        } else {
            Use n2;
            n2.object = s.object;
            n2.first_into_use = s.into_use;
            n2.any_into_use = s.into_use;
            n2.all_read = read;
            n2.last_read = read;
            n2.last_at = at;
            n2.copy = std::move(s.copy);
            uses.emplace_back(s.address, std::move(n2));
        }
    }
    if (uses.empty()) return nullptr;
    const uint64_t frame = mirror::frame_current();
    std::unique_lock budget_held(FRAME_LOCK);
    if (FRAME[0] != frame) {
        FRAME[0] = frame;
        FRAME[1] = 0;
        FRAME[2] = 0;
    }
    auto work = std::make_unique<BytesWork>();
    auto usable = [](const resource::HostRef& c) { return c && !c->rest && own_reads_only(*c); };
    // The compares, hand-overs first.
    std::vector<const std::pair<size_t, Use>*> candidates;
    for (const auto& p : uses) {
        const auto& [a, u] = p;
        auto m = members.find(a);
        if (!u.first_into_use && u.all_read && usable(u.copy) && m != members.end() && m->second.object == u.object &&
            m->second.in_step)
            candidates.push_back(&p);
    }
    std::stable_sort(candidates.begin(), candidates.end(), [&](const auto* x, const auto* y) {
        auto took = [&](size_t a) {
            auto m = members.find(a);
            return m != members.end() && m->second.took_over;
        };
        return took(x->first) && !took(y->first);
    });
    ID3D12Device* device = resource::host_device();
    for (const auto* p : candidates) {
        const auto& [address, u] = *p;
        Member& m = members.at(address);
        if (FRAME[1] >= MOST_COMPARES) {
            C[COMPARES_OVER_BOUND].fetch_add(1, std::memory_order_relaxed);
            continue;
        }
        if (m.multisampled) {
            C[COMPARES_NOT_FIT].fetch_add(1, std::memory_order_relaxed);
            continue;
        }
        if (!device) break;
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
        UINT rows = 0;
        UINT64 row_bytes = 0, total = 0;
        // Outputs for one subresource.
        const D3D12_RESOURCE_DESC desc = u.copy->texture->GetDesc();
        device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, &rows, &row_bytes, &total);
        if (total == 0 || total == UINT64_MAX || total > MOST_COMPARE_BYTES || rows == 0) {
            C[COMPARES_NOT_FIT].fetch_add(1, std::memory_order_relaxed);
            continue;
        }
        Com<ID3D12Resource> a = read_back(total);
        Com<ID3D12Resource> b = read_back(total);
        if (!a || !b) {
            C[COMPARES_NOT_FIT].fetch_add(1, std::memory_order_relaxed);
            continue;
        }
        FRAME[1] += 1;
        C[COMPARES_SENT].fetch_add(1, std::memory_order_relaxed);
        Compare c;
        c.address = address;
        c.own = u.copy;
        c.shadow = m.shadow;
        c.heap = m.heap;
        c.read[0] = std::move(a);
        c.read[1] = std::move(b);
        c.footprint = footprint;
        c.rows = rows;
        c.row_bytes = row_bytes;
        c.clobbered = m.clobbered;
        c.took_over = m.took_over;
        work->compares.push_back(std::move(c));
        m.took_over = false;
    }
    // The mirrors, in the order of each texture's last barrier.
    std::vector<const std::pair<size_t, Use>*> order;
    for (const auto& p : uses) order.push_back(&p);
    std::stable_sort(order.begin(), order.end(),
                     [](const auto* x, const auto* y) { return x->second.last_at < y->second.last_at; });
    for (const auto* p : order) {
        const auto& [address, u] = *p;
        const bool may_have_written = u.any_into_use || !u.all_read;
        auto existing = members.find(address);
        const bool in_step = existing != members.end() && existing->second.object == u.object && existing->second.in_step;
        const bool wants = u.last_read && usable(u.copy) && (may_have_written || !in_step);
        if (!wants) {
            // Left in a layout that writes (or with no host copy at hand):
            // out of step until mirrored again.
            if ((may_have_written || !u.last_read) && existing != members.end()) existing->second.in_step = false;
            continue;
        }
        if (!shadow_of(members, address, u.object, *u.copy)) continue;
        Member& m = members.at(address);
        if (FRAME[2] + m.bytes > MOST_MIRROR_BYTES) {
            m.in_step = false;
            C[MIRRORS_OVER_BOUND].fetch_add(1, std::memory_order_relaxed);
            continue;
        }
        FRAME[2] += m.bytes;
        C[MIRRORS].fetch_add(1, std::memory_order_relaxed);
        C[MIRROR_MB].fetch_add(m.bytes >> 20, std::memory_order_relaxed);
        Mirror mirror_of;
        mirror_of.address = address;
        mirror_of.own = u.copy;
        mirror_of.shadow = m.shadow;
        mirror_of.heap = m.heap;
        mirror_of.target = m.target;
        work->mirrors.push_back(std::move(mirror_of));
        m.took_over |= m.clobbered;
        m.clobbered = false;
        m.in_step = true;
        const std::vector<size_t> peers = m.peers;
        for (size_t peer : peers) {
            if (auto o = members.find(peer); o != members.end()) {
                o->second.clobbered = true;
                C[CLOBBERS].fetch_add(1, std::memory_order_relaxed);
            }
        }
    }
    budget_held.unlock();
    members_held.unlock();
    if (work->compares.empty() && work->mirrors.empty()) return nullptr;
    // Each host copy taken to the copy source layout and back.
    std::vector<resource::HostTexture*> sources;
    auto add_source = [&](const resource::HostRef& own) {
        if (std::find(sources.begin(), sources.end(), own.get()) == sources.end()) sources.push_back(own.get());
    };
    for (const Compare& c : work->compares) add_source(c.own);
    for (const Mirror& m : work->mirrors) add_source(m.own);
    for (resource::HostTexture* own : sources) {
        auto [there, from] = barriers_bracket(*own, ACCESS_COPY_SOURCE);
        work->to.insert(work->to.end(), there.begin(), there.end());
        work->back.insert(work->back.end(), from.begin(), from.end());
    }
    return work.release();
}

// Records the work into `list`, a list of the layer's on the graphics queue
// behind the submission's lists (every host copy in the layouts they leave
// it in).
void poolheap_bytes_record(const BytesWork& work, ID3D12GraphicsCommandList* list) {
    barriers_record_layer(list, &FULL, 1, work.to.data(), work.to.size());
    // The compares: the shadow copies as their last mirror (and any peer's
    // since) left them, before this submission's mirrors.
    if (!work.compares.empty()) {
        std::vector<Texture> there;
        for (const Compare& c : work.compares)
            there.push_back(barriers_layer_whole(c.shadow.get(), {SYNC_COPY, SYNC_COPY},
                                                 {ACCESS_COPY_DEST, ACCESS_COPY_SOURCE},
                                                 {LAYOUT_COPY_DEST, LAYOUT_COPY_SOURCE}, 0));
        barriers_record_layer(list, nullptr, 0, there.data(), there.size());
        for (const Compare& c : work.compares) {
            // Live resources, held with the work until the list has run.
            const D3D12_TEXTURE_COPY_LOCATION a = location(c.read[0].get(), c.footprint);
            const D3D12_TEXTURE_COPY_LOCATION own = location(c.own->texture.get(), std::nullopt);
            list->CopyTextureRegion(&a, 0, 0, 0, &own, nullptr);
            const D3D12_TEXTURE_COPY_LOCATION b = location(c.read[1].get(), c.footprint);
            const D3D12_TEXTURE_COPY_LOCATION shadow = location(c.shadow.get(), std::nullopt);
            list->CopyTextureRegion(&b, 0, 0, 0, &shadow, nullptr);
        }
        std::vector<Texture> back;
        for (const Compare& c : work.compares)
            back.push_back(barriers_layer_whole(c.shadow.get(), {SYNC_COPY, SYNC_COPY},
                                                {ACCESS_COPY_SOURCE, ACCESS_COPY_DEST},
                                                {LAYOUT_COPY_SOURCE, LAYOUT_COPY_DEST}, 0));
        barriers_record_layer(list, &FULL, 1, back.data(), back.size());
    }
    // The mirrors, one after the other (where two overlap, the later one's
    // bytes stay), each shadow copy taken into use over whatever its place
    // holds, as the title's barrier from UNDEFINED does.
    for (const Mirror& m : work.mirrors) {
        const Texture into_use =
            barriers_layer_whole(m.shadow.get(), {SYNC_NONE, SYNC_COPY}, {ACCESS_NO_ACCESS, ACCESS_COPY_DEST},
                                 {LAYOUT_UNDEFINED, LAYOUT_COPY_DEST}, m.target ? 1u : 0u);
        barriers_record_layer(list, &FULL, 1, &into_use, 1);
        // Live resources of one description, held with the work until the
        // list has run.
        list->CopyResource(m.shadow.get(), m.own->texture.get());
    }
    barriers_record_layer(list, &FULL, 1, work.back.data(), work.back.size());
}

// The work was recorded behind the submission's last list, numbered
// `last`: its compares are read when that list has run.
void poolheap_bytes_recorded(uint64_t last, BytesWork* work) {
    std::unique_ptr<BytesWork> w(work);
    std::lock_guard g(LANDING_LOCK);
    if (!LANDING) LANDING.emplace();
    (*LANDING)[last].push_back(Landing{std::move(w->compares), std::move(w->mirrors)});
}

// The list behind could not be recorded: the mirrored textures are out of
// step.
void poolheap_bytes_not_recorded(BytesWork* work) {
    std::unique_ptr<BytesWork> w(work);
    C[NOT_RECORDED].fetch_add(1, std::memory_order_relaxed);
    std::lock_guard g(MEMBERS_LOCK);
    if (!MEMBERS) return;
    auto out_of_step = [&](size_t a) {
        if (auto m = MEMBERS->find(a); m != MEMBERS->end()) m->second.in_step = false;
    };
    for (const Mirror& m : w->mirrors) out_of_step(m.address);
    for (const Compare& c : w->compares) out_of_step(c.address);
}

// The host list numbered `list` has run (the host's `read_backs`): its
// compares are read.
void poolheap_bytes_landed(uint64_t list) {
    if (!poolheap_bytes_on()) return;
    std::vector<Landing> done;
    {
        std::lock_guard g(LANDING_LOCK);
        if (!LANDING) return;
        auto found = LANDING->find(list);
        if (found == LANDING->end()) return;
        done = std::move(found->second);
        LANDING->erase(found);
    }
    for (Landing& l : done) {
        for (Compare& c : l.compares) {
            void* data[2] = {nullptr, nullptr};
            // Read-back buffers of ours, written by the list that has run,
            // mapped whole and read within their footprint.
            if (FAILED(c.read[0]->Map(0, nullptr, &data[0])) || FAILED(c.read[1]->Map(0, nullptr, &data[1]))) {
                C[MAP_FAILED].fetch_add(1, std::memory_order_relaxed);
                continue;
            }
            const D3D12_SUBRESOURCE_FOOTPRINT& f = c.footprint.Footprint;
            const size_t pitch = f.RowPitch;
            const size_t row = size_t(c.row_bytes);
            std::optional<std::array<size_t, 3>> differ_at;
            for (size_t z = 0; z < f.Depth && !differ_at; z++) {
                for (size_t y = 0; y < c.rows; y++) {
                    const size_t at = size_t(c.footprint.Offset) + (z * c.rows + y) * pitch;
                    const uint8_t* a = static_cast<const uint8_t*>(data[0]) + at;
                    const uint8_t* b = static_cast<const uint8_t*>(data[1]) + at;
                    if (std::memcmp(a, b, row) != 0) {
                        size_t x = 0;
                        while (x < row && a[x] == b[x]) x++;
                        differ_at = std::array<size_t, 3>{z, y, x < row ? x : 0};
                        break;
                    }
                }
            }
            c.read[0]->Unmap(0, nullptr);
            c.read[1]->Unmap(0, nullptr);
            C[COMPARED].fetch_add(1, std::memory_order_relaxed);
            if (c.took_over) C[HANDOVERS_COMPARED].fetch_add(1, std::memory_order_relaxed);
            if (!differ_at) continue;
            C[DIFFER].fetch_add(1, std::memory_order_relaxed);
            if (c.clobbered) C[DIFFER_AFTER_PEER].fetch_add(1, std::memory_order_relaxed);
            if (SAID.fetch_add(1, std::memory_order_relaxed) < 8) {
                const D3D12_RESOURCE_DESC d = c.own->texture->GetDesc();
                const auto [z, y, x] = *differ_at;
                logf(Level::Warn, TARGET,
                     "alias pool verify (VICIOUS_ALIAS_SHARE): a host copy's bytes differ from its shadow copy's in the "
                     "shared heap (must be zero): member {:#x}, texture {}x{}x{} format {} flags {:#x}, first difference "
                     "at slice {} row {} byte {}; a peer's bytes landed on its place since its mirror: {}; its mirror "
                     "was a hand-over to it: {}",
                     c.address, d.Width, d.Height, d.DepthOrArraySize, int32_t(d.Format), uint32_t(d.Flags), z, y, x,
                     c.clobbered, c.took_over);
            }
        }
    }
}

BytesTotals poolheap_bytes_totals() {
    BytesTotals t;
    t.compared = C[COMPARED].load(std::memory_order_relaxed);
    t.differ = C[DIFFER].load(std::memory_order_relaxed);
    t.differ_after_peer = C[DIFFER_AFTER_PEER].load(std::memory_order_relaxed);
    t.handovers_compared = C[HANDOVERS_COMPARED].load(std::memory_order_relaxed);
    return t;
}

// The 20 s line (poolheap_line), under `verify`.
void poolheap_bytes_line() {
    if (!poolheap_bytes_on()) return;
    std::array<uint64_t, N> c{};
    for (size_t i = 0; i < N; i++) c[i] = C[i].load(std::memory_order_relaxed);
    logf(Level::Info, TARGET,
         "alias pool verify, shadow copies in the shared heaps (VICIOUS_ALIAS_SHARE=verify) since the start: "
         "bytes_differ must be zero; handovers_compared must not be handovers_compared={} byte_compares_sent={} "
         "byte_compares_done={} bytes_differ={} bytes_differ_after_peer_landed={} mirrors={} mirrored_mb={} "
         "peer_places_written_over={} shadow_heaps_mb={} shadow_copies_made={} shadow_copies_refused={} "
         "shadow_heaps_refused={} mirrors_over_bound={} compares_over_bound={} compares_not_fit={} "
         "left_out_of_step={} not_recorded={} map_failed={}",
         c[HANDOVERS_COMPARED], c[COMPARES_SENT], c[COMPARED], c[DIFFER], c[DIFFER_AFTER_PEER], c[MIRRORS],
         c[MIRROR_MB], c[CLOBBERS], c[SHADOW_HEAP_MB], c[SHADOWS_MADE], c[SHADOWS_REFUSED], c[SHADOW_HEAPS_REFUSED],
         c[MIRRORS_OVER_BOUND], c[COMPARES_OVER_BOUND], c[COMPARES_NOT_FIT], c[COMPUTE_LEFT], c[NOT_RECORDED],
         c[MAP_FAILED]);
}

}  // namespace vicious::gpu::commands

using namespace vicious::gpu::commands;

// ---- the names copyback.cpp calls (gpumirror.h) ----

extern "C" {

// `VICIOUS_ALIAS_SHARE=verify`: the alias pool's mirrors and compares
// behind `runs` (host lists), boxed, or null.
void* vicious_gpu_poolheap_bytes_behind(const void* const* runs, size_t n) {
    if (!runs || n == 0) return nullptr;
    return poolheap_bytes_behind(runs, n);
}

void vicious_gpu_poolheap_bytes_record(void* bytes, void* list) {
    if (!bytes || !list) return;
    poolheap_bytes_record(*static_cast<BytesWork*>(bytes), static_cast<ID3D12GraphicsCommandList*>(list));
}

void vicious_gpu_poolheap_bytes_not_recorded(void* bytes) {
    if (bytes) poolheap_bytes_not_recorded(static_cast<BytesWork*>(bytes));
}

void vicious_gpu_poolheap_bytes_recorded(const void* last, void* bytes) {
    if (!bytes) return;
    poolheap_bytes_recorded(vicious_gpu_hostlist_id(last), static_cast<BytesWork*>(bytes));
}

// ---- the C export (`poolheap::bytes::landed`) ----

void vicious_gpu_poolheap_bytes_landed(uint64_t list) { poolheap_bytes_landed(list); }

}  // extern "C"

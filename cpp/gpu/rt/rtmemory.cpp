// Host ray tracing: the title's structure memory as the layer's buffers, and
// the view-heap slots that show top levels (rt.h, retranslated).
#include "gpu/rt/rt.h"

#include <algorithm>
#include <mutex>
#include <set>
#include <unordered_map>

#include "bridge/gpudescriptor.h"
#include "bridge/gpumem.h"
#include "bridge/gpupresent.h"
#include "bridge/gpuviews.h"
#include "gpu/descriptor/whole.h"
#include "gpu/host/sidecar.h"
#include "gpu/letgo.h"
#include "gpu/rt/bvh.h"

namespace vicious::gpu::rt {

void end_at(uint64_t at);

// ---- the title's structure memory ----

namespace {

// A block of structure memory the title asked for (`xmem_alloc_wc_256_or_break`):
// a host buffer in the structures' state, named by its card address (BLOCKS).
// It is a reserved buffer (Sparse, chunks of BLOCK_CHUNK) mapped where
// structures lie (`placed`): the title sizes the arena's block for all it may
// hold and a top level's for its capacity, not its instance count, and a
// structure in it is named by its address there. Where a reserved buffer cannot
// be made the block is made whole.
struct Block {
    Com<ID3D12Resource> resource;
    // The reserved buffer it is; none for a block made whole.
    std::shared_ptr<Sparse> sparse;
    // The size the title asked for.
    uint64_t len = 0;
    // The buffer's bytes (the size on D3D12's or a heap piece's step, or on a
    // reserved buffer's chunk).
    uint64_t width = 0;
    // The title's arena lies over it (seen when a build or copy was given a
    // range of it).
    bool arena = false;
};

// The blocks alive by card address, and the addresses of blocks the title's own
// function made where no buffer could be made (title memory: no structure is
// built there, and their free is the title's).
struct Blocks {
    std::map<uint64_t, Block> by_gpu;
    std::set<uint64_t> title;
};

// (never destroyed: the process's end lets nothing go)
host::Locked<Blocks>& BLOCKS = *new host::Locked<Blocks>();

// Buffers made one after another that met streamed memory's range, at most,
// before the making is given up (a block or slab then has no buffer).
constexpr size_t ASIDE_MOST = 16;

}  // namespace

// A device-local buffer of `size` bytes in the structures' state (`what` it is
// for, as `buffer` logs it) whose card range does not meet the address range of
// streamed memory (the pager's meets_window): one that does is kept aside until
// another is made, then released (never named by anything, it goes at once),
// so that the next is not the same range again. A structure in such a buffer is
// named by its card address, a prebuilt one by its address in streamed memory:
// so no name is both, and the title's window test on a top level's view
// address (`xmem_bvh_tlas_srv_init_q`, which rebases an address inside window
// A) is never true. With `reserved`, a reserved buffer (Sparse, chunks of
// BLOCK_CHUNK; its card range is its whole size, and one set aside costs no
// memory) where one can be made, else a whole one. None when no buffer could be
// made, or every one tried met the range.
std::optional<std::pair<Com<ID3D12Resource>, std::shared_ptr<Sparse>>> structure_buffer(uint64_t size,
                                                                                        std::string_view what,
                                                                                        bool reserved) {
    constexpr D3D12_RESOURCE_STATES STATE = D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE;
    std::vector<std::pair<Com<ID3D12Resource>, std::shared_ptr<Sparse>>> aside;
    for (;;) {
        std::shared_ptr<Sparse> sparse = reserved ? Sparse::make(size, BLOCK_CHUNK, STATE, Class::Structures) : nullptr;
        std::pair<Com<ID3D12Resource>, std::shared_ptr<Sparse>> made;
        if (sparse) {
            host::note_buffer(what, sparse->resource().get(), size);
            made = {sparse->resource(), std::move(sparse)};
        } else {
            if (reserved) vicious_gpu_sparse_whole(size_t(Class::Structures));
            Com<ID3D12Resource> b = buffer(size, STATE, what);
            if (!b) return std::nullopt;
            made = {std::move(b), nullptr};
        }
        const uint64_t gpu = made.first->GetGPUVirtualAddress();
        const uint64_t width = made.first->GetDesc().Width;
        if (vicious_gpu_pager_meets_window(gpu, width) == 0) return made;
        add(C_ASIDE);
        if (aside.size() >= ASIDE_MOST) {
            logf(Level::Warn, TARGET,
                 "host ray tracing: every structure buffer made met streamed memory's address range; none is made "
                 "tries={} size={}",
                 ASIDE_MOST + 1, size);
            return std::nullopt;
        }
        aside.push_back(std::move(made));
    }
}

// In place of `xmem_alloc_wc_256_or_break(size)`: a host buffer of `size` bytes
// in the structures' state (`structure_buffer`), and its card address, the name
// the title uses for the block from now on. The title's own function (`title`)
// makes it without host ray tracing (`ready`), and where no buffer could be
// made: rather than a null the title breaks on, title memory, in which every
// build is then refused as in no block of ours (counted, said once), and whose
// free is the title's.
uint64_t block(uint64_t size, const std::function<uint64_t(uint64_t)>& title) {
    if (!ready()) return title(size);
    auto made = structure_buffer(size, "ray tracing structure memory", true);
    if (!made) {
        add(C_BLOCKS_TITLE);
        static std::once_flag said;
        std::call_once(said, [&] {
            logf(Level::Warn, TARGET,
                 "host ray tracing: no buffer for a block of the title's structure memory; the title's function "
                 "makes it in title memory, and no structure is built in it size={}",
                 size);
        });
        const uint64_t at = title(size);
        if (at != 0) BLOCKS.lock()->title.insert(at);
        return at;
    }
    auto [resource, sparse] = std::move(*made);
    host::name(resource.get(), [&] { return std::format("host ray tracing: structure memory, {} bytes", size); });
    const uint64_t gpu = resource->GetGPUVirtualAddress();
    const uint64_t width = resource->GetDesc().Width;
    BLOCKS.lock()->by_gpu.insert_or_assign(gpu, Block{std::move(resource), std::move(sparse), size, width, false});
    add(C_BLOCKS_MADE);
    logf(Level::Trace, TARGET, "host ray tracing: a block of the title's structure memory made at={:#x} size={}",
         gpu, size);
    return gpu;
}

// In place of `xmem_free_bvh(at)`: what the title gives back. True: the title's
// own function runs after (it gives the address to the arena or the
// write-combined heap).
//
// - A range the title's arena handed out (its owns entry, then its size entry
//   not 0): the record there ends, and the arena has the range back by the
//   title's own free.
// - A block of ours: the records in it end and its buffer is released once the
//   submissions in flight have run (host::retire; a list or top level holding
//   it keeps it until then). The arena's block has the address of the first
//   range the arena can hand out: the arena's size entry tells them apart, 0
//   for its base when nothing is handed out there, which is so whenever the
//   title frees the block (at a re-creation after everything was evicted, while
//   the old arena is current; at the device's end, with the arena gone).
// - A block the title's function made (no buffer): the title's.
// - Anything else (no caller was found to pass one: a prebuilt entry's +0x20 is
//   freed only when the write-combined heap owns it,
//   `xmem_bvh_deferred_free_list_flush_q`): counted, its record (if any) ends,
//   and the title's function does what it does with it.
//
// Without host ray tracing nothing here was made, and the title's function
// runs.
bool freed(uint64_t at) {
    if (at == 0 || !made()) return true;
    // The title's arena first: its entries take a lock of the title's.
    if (bvh::in_arena(at) && bvh::handed_out(at) != 0) {
        end_at(at);
        arrays_end(at, 1);
        return true;
    }
    std::optional<Block> block;
    bool title = false;
    {
        auto b = BLOCKS.lock();
        if (auto e = b->by_gpu.find(at); e != b->by_gpu.end()) {
            block = std::move(e->second);
            b->by_gpu.erase(e);
        } else {
            title = b->title.erase(at) != 0;
        }
    }
    if (block) {
        std::vector<std::pair<uint64_t, Structure>> ended_here;
        {
            auto m = map();
            std::vector<uint64_t> names;
            for (auto e = m->lower_bound(at); e != m->end() && e->first < at + block->len; ++e)
                names.push_back(e->first);
            for (uint64_t a : names)
                if (std::optional<Structure> s = gone(*m, a)) ended_here.emplace_back(a, std::move(*s));
        }
        for (auto& [name, s] : ended_here) ended(name, std::move(s));
        arrays_end(at, block->len);
        add(C_BLOCKS_RELEASED);
        letgo::gone(at, block->len, "a block of structures the title freed");
        // (a reserved block's memory goes once no span of it is left either)
        host::retire_as(host::Retiring::RtStructure, block->len, std::pair{std::move(block->resource), std::move(block->sparse)});
        return false;
    }
    if (!title) {
        add(C_FREED_NEITHER);
        static std::atomic<uint32_t> said{0};
        if (said.fetch_add(1, std::memory_order_relaxed) < 8)
            logf(Level::Warn, TARGET,
                 "host ray tracing: the title frees structure memory at an address that is neither a range its "
                 "arena handed out nor a block; the title's function frees it (the first 8 are said) at={:#x}",
                 at);
        end_at(at);
        arrays_end(at, 1);
    }
    return true;
}

namespace {

// The block a structure the title allocated at `dest` lies in, and the size of
// the range the title gave it: the arena's size entry for an address in the
// arena's block (0 for one it did not hand out), the block's size for a block's
// own address, else 0; with the block's reserved buffer and `dest`'s offset in
// it. None: in no block of ours. Calls the arena's entries, which take a lock
// of the title's: with no lock of the layer held.
struct RangeAt {
    Com<ID3D12Resource> block;
    uint64_t range = 0;
    std::shared_ptr<Sparse> sparse;
    uint64_t offset = 0;
};
std::optional<RangeAt> range_at(uint64_t dest) {
    const bool in_arena = bvh::in_arena(dest);
    const uint64_t handed = in_arena ? bvh::handed_out(dest) : 0;
    auto b = BLOCKS.lock();
    auto e = b->by_gpu.upper_bound(dest);
    if (e == b->by_gpu.begin()) return std::nullopt;
    --e;
    const uint64_t base = e->first;
    Block& block = e->second;
    if (dest >= base + block.len) return std::nullopt;
    uint64_t range = 0;
    if (in_arena) {
        block.arena = true;
        range = handed;
    } else if (dest == base) {
        range = block.len;
    }
    return RangeAt{block.resource, range, block.sparse, dest - base};
}

}  // namespace

void await_memory(std::string_view what, uint64_t bytes, uint32_t& tries) {
    constexpr uint32_t PAUSE_MS = 4, TRIES_MOST = 7500;
    if (tries == 0)
        logf(Level::Warn, TARGET, "host ray tracing: waiting for memory: {} ({} bytes)", what, bytes);
    if (++tries > TRIES_MOST)
        host::fail(std::format("host ray tracing: no memory for {} ({} bytes) after half a minute", what, bytes));
    cache::relieve();
    vicious_gpu_host_settle_for_fence();
    Sleep(PAUSE_MS);
}

uint64_t given_range(uint64_t dest) {
    const std::optional<RangeAt> r = range_at(dest);
    return r ? r->range : 0;
}

// Where a build or copy of the title's at `dest` goes: its block's buffer, when
// the host's size `need` fits the range the title gave it (`range_at`), with the
// span of its `need` bytes in a reserved block: taken here, so that they are
// mapped before the list that writes them runs (a chunk is mapped before the
// first build into it: mapping a tile into an acceleration structure
// invalidates its contents). Else refused, counted, and the record at `dest`
// ends (a build then takes a range of the layer's own); refused too where no
// heap memory can be had for the span (counted by sparse.cpp). `what`: the kind of
// call, for the line.
std::optional<std::pair<Com<ID3D12Resource>, std::shared_ptr<Span>>> placed(uint64_t dest, uint64_t need,
                                                                           std::string_view what,
                                                                           uint64_t* range) {
    const auto refuse = [&](std::optional<size_t> why)
        -> std::optional<std::pair<Com<ID3D12Resource>, std::shared_ptr<Span>>> {
        if (why) add(*why);
        std::optional<Structure> was;
        {
            auto m = map();
            was = gone(*m, dest);
        }
        return std::nullopt;
    };
    std::optional<RangeAt> r = range_at(dest);
    if (!r || r->range == 0) return refuse(C_UNPLACED);
    if (range) *range = r->range;
    if (need > r->range) {
        static std::atomic<uint32_t> said{0};
        if (said.fetch_add(1, std::memory_order_relaxed) < 8)
            logf(Level::Warn, TARGET,
                 "host ray tracing: a structure's host size is larger than the range the title gave it; built in a "
                 "range of the layer's own (the first 8 are said) at={:#x} host={} range={} what={}",
                 dest, need, r->range, host::debug_str(what));
        return refuse(C_LARGER);
    }
    if (!r->sparse) return std::pair{std::move(r->block), std::shared_ptr<Span>()};
    std::unique_ptr<Span> span = Span::of(r->sparse, r->offset, need);
    if (!span) return refuse(std::nullopt);
    return std::pair{std::move(r->block), std::shared_ptr<Span>(std::move(span))};
}

// Streamed memory's range `[base, base + len)` was reserved (the pager's open):
// a structure buffer made before it, whose card range meets it, is counted and
// said (none is expected: the title makes its structure memory after its
// pager's).
void window_opened(uint64_t base, uint64_t len) {
    size_t blocks = 0;
    {
        auto b = BLOCKS.lock();
        for (const auto& [g, block] : b->by_gpu)
            if (g < base + len && base < g + block.width) blocks += 1;
    }
    const size_t slabs = slabs_meeting(base, len);
    const uint64_t n = uint64_t(blocks + slabs);
    if (n > 0) {
        MET_AT_OPEN.fetch_add(n, std::memory_order_relaxed);
        logf(Level::Warn, TARGET,
             "host ray tracing: structure buffers made before streamed memory's range was reserved meet it n={}", n);
    }
}

#ifdef VICIOUS_DIAGNOSTICS
std::array<uint64_t, 4> block_counts() {
    auto b = BLOCKS.lock();
    std::array<uint64_t, 4> n{};
    for (const auto& [_, block] : b->by_gpu) {
        if (block.arena) {
            n[0] += 1;
            n[1] += block.width;
        } else {
            n[2] += 1;
            n[3] += block.width;
        }
    }
    return n;
}
#endif

// ---- heap slots ----
//
// Title view-heap slots that hold a structure view show, at the same host
// index, the host top level at that view's address: for programs that pick
// their structure from the heap by an index they read from memory. A top
// level's name is its card address and never changes, so a slot shows our
// empty top level until the first build there has run (Remake, once per top
// level), and that address from then on; a build afterwards is in place and
// changes only what the slot keeps (`shown_built`). (Before the first build the
// address holds no structure D3D12 may trace; the title's window test leaves
// the view's address as it is.)

namespace {

// A top level, as a heap slot shows it and keeps it: its buffer, the span of
// its bytes in a reserved block, and the bottom levels it holds.
struct Shown {
    Com<ID3D12Resource> resource;
    uint64_t gpu = 0;
    std::shared_ptr<Span> span;
    std::shared_ptr<Holds> holds;
};

// The slots, by the title slot's handle: the title address of the top level its
// view names, and what it shows (none: a null view, made before Ready).
struct Slots {
    std::unordered_map<uint64_t, std::pair<uint64_t, std::optional<Shown>>> by_handle;
    // By title address, the newest top level whose build has finished: what a
    // slot shows.
    std::unordered_map<uint64_t, Shown> built;
};

host::Locked<Slots>& HEAP_SLOTS = *new host::Locked<Slots>();

// Counts: remakes retired (at a build's submission), remakes run (when it
// finished), slots made while the host side was not ready, dispatches of
// programs that read heap structures, those dispatched while no slot showed a
// structure.
constexpr size_t H_RETIRED = 0;
constexpr size_t H_RUN = 1;
constexpr size_t H_UNREADY = 2;
constexpr size_t H_DISPATCHES = 3;
constexpr size_t H_NONE_SHOWN = 4;
std::atomic<uint64_t> H[5] = {};

void h_add(size_t at) { H[at].fetch_add(1, std::memory_order_relaxed); }

// The title address of the structure view in the title slot `handle`, if it
// holds one.
std::optional<uint64_t> structure_view_at(uint64_t handle) {
    uint64_t out = 0;
    if (vicious_gpu_descriptor_structure_view_at(handle, &out) == 0) return std::nullopt;
    return out;
}

// The host slot of `handle` made again from its title record (by a write).
void remake(uint64_t handle) { vicious_gpu_descriptor_remake(handle); }

// Dropped when the submission that builds a top level has finished: the slots
// of `dest` show it.
struct Remake {
    uint64_t dest = 0;
    std::optional<Shown> shown;

    Remake(uint64_t d, Shown s) : dest(d), shown(std::move(s)) {}
    Remake(Remake&& o) noexcept : dest(o.dest), shown(std::exchange(o.shown, std::nullopt)) {}
    Remake(const Remake&) = delete;
    Remake& operator=(const Remake&) = delete;
    Remake& operator=(Remake&&) = delete;
    ~Remake() {
        if (!shown) return;
        Shown now = std::move(*shown);
        shown.reset();
        h_add(H_RUN);
        std::vector<uint64_t> handles;
        {
            auto s = HEAP_SLOTS.lock();
            const uint64_t gpu = now.gpu;
            if (auto e = s->built.find(dest); e != s->built.end()) {
                Shown old = std::move(e->second);
                e->second = std::move(now);
                host::retire_as(host::Retiring::RtStructure, 0, std::move(old));
            } else {
                s->built.emplace(dest, std::move(now));
            }
            for (const auto& [h, slot] : s->by_handle)
                if (slot.first == dest && (!slot.second || slot.second->gpu != gpu)) handles.push_back(h);
        }
        // Only a slot that still holds a view of this top level: one the title
        // wrote with another view since leaves the registry.
        std::vector<uint64_t> current;
        std::vector<uint64_t> stale;
        for (uint64_t h : handles) (structure_view_at(h) == dest ? current : stale).push_back(h);
        if (!stale.empty()) {
            auto s = HEAP_SLOTS.lock();
            for (uint64_t h : stale) {
                if (auto e = s->by_handle.find(h); e != s->by_handle.end()) {
                    std::optional<Shown> old = std::move(e->second.second);
                    s->by_handle.erase(e);
                    if (old) host::retire_as(host::Retiring::RtStructure, 0, std::move(*old));
                }
            }
        }
        for (uint64_t handle : current) remake(handle);
    }
};

}  // namespace

void unshow(uint64_t at) {
    auto s = HEAP_SLOTS.lock();
    if (auto e = s->built.find(at); e != s->built.end()) {
        Shown old = std::move(e->second);
        s->built.erase(e);
        host::retire_as(host::Retiring::RtStructure, 0, std::move(old));
    }
}

// Makes the host slot at `at` for the title slot `handle`, which holds a
// structure view of the top level at `title`: a structure view of the newest
// top level built there, else of our empty one. What the slot keeps; none
// before Ready is made (the slot is made null, and made again at the first bind
// of a program that reads it).
Com<ID3D12Resource> show(uint64_t handle, uint64_t title, D3D12_CPU_DESCRIPTOR_HANDLE at) {
    auto s = HEAP_SLOTS.lock();
    std::optional<Shown> shown;
    if (auto e = s->built.find(title); e != s->built.end()) {
        shown = e->second;
    } else if (const Ready* r = made()) {
        shown = Shown{r->empty, r->empty->GetGPUVirtualAddress(), nullptr, nullptr};
    }
    if (!shown) {
        h_add(H_UNREADY);
        s->by_handle.insert_or_assign(handle, std::pair{title, std::optional<Shown>()});
        return {};
    }
    D3D12_SHADER_RESOURCE_VIEW_DESC desc{};
    desc.Format = DXGI_FORMAT_UNKNOWN;
    desc.ViewDimension = D3D12_SRV_DIMENSION_RAYTRACING_ACCELERATION_STRUCTURE;
    desc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    desc.RaytracingAccelerationStructure.Location = shown->gpu;
    const host::Host* h = host::host();
    if (!h) return {};
    // (a slot of our heap; a structure view names no resource)
    h->device->CreateShaderResourceView(nullptr, &desc, descriptor::Whole(h->device.get(), at));
    constexpr std::string_view BY = "as a structure's view";
    vicious_gpu_shows_wrote(at.ptr, nullptr, reinterpret_cast<const uint8_t*>(BY.data()), BY.size());
    Com<ID3D12Resource> resource = shown->resource;
    // What it showed before goes once the submissions running now have
    // finished.
    std::optional<Shown> old;
    if (auto e = s->by_handle.find(handle); e != s->by_handle.end()) {
        old = std::move(e->second.second);
        e->second = std::pair{title, std::move(shown)};
    } else {
        s->by_handle.emplace(handle, std::pair{title, std::move(shown)});
    }
    if (old) host::retire_as(host::Retiring::RtStructure, 0, std::move(*old));
    return resource;
}

// The top level at `dest` was built on `l` into `gpu` (its name), its bytes'
// span `span`: if the slots of `dest` do not show it yet (its first build), they
// show it once `l`'s submission has finished (Remake), the empty top level until
// then; else they keep what it holds now.
void shown_built(const host::HostList& l, uint64_t dest, const Com<ID3D12Resource>& resource, uint64_t gpu,
                 const std::shared_ptr<Span>& span, const std::shared_ptr<Holds>& holds) {
    {
        auto s = HEAP_SLOTS.lock();
        if (auto b = s->built.find(dest); b != s->built.end() && b->second.gpu == gpu) {
            // Built in place: the slots show this buffer already, and keep what
            // it holds now (the bottom levels of before go once the submissions
            // running now have finished; a list that binds the slots keeps them
            // too, `heap_structures`).
            const auto keep_now = [&](Shown& now) {
                if (now.gpu != gpu) return;
                if (std::shared_ptr<Holds> old = std::exchange(now.holds, holds)) host::retire_as(host::Retiring::RtStructure, 0, std::move(old));
                if (std::shared_ptr<Span> old = std::exchange(now.span, span)) host::retire_as(host::Retiring::RtStructure, 0, std::move(old));
            };
            keep_now(b->second);
            for (auto& [_, slot] : s->by_handle)
                if (slot.first == dest && slot.second) keep_now(*slot.second);
            return;
        }
    }
    const Shown shown{resource, gpu, span, holds};
    l.defer_host([dest, shown] {
        h_add(H_RETIRED);
        host::retire(Remake(dest, shown));
    });
}

// At a bind of a program that picks structures from the view heap (a
// substituted walk's, or a `.views` file's `heap` line) on `list`: the slots made before the host side was ready
// are made, and the list keeps what every slot shows and the structure at its
// title address now (an in-place rebuild changes what a top level holds). The
// host side is made here if no call made it before; false only where the card
// has no ray tracing (counted for `hash`).
bool heap_structures(const host::HostList& list, std::string_view hash) {
    if (!ready()) {
        count(hash, P_DROPPED);
        return false;
    }
    h_add(H_DISPATCHES);
    // A slot the title wrote with another view since is let go of here.
    std::vector<std::pair<uint64_t, uint64_t>> entries;
    {
        auto s = HEAP_SLOTS.lock();
        for (const auto& [h, slot] : s->by_handle) entries.emplace_back(h, slot.first);
    }
    std::vector<uint64_t> stale;
    for (const auto& [h, t] : entries)
        if (structure_view_at(h) != t) stale.push_back(h);
    std::vector<uint64_t> unmade;
    {
        auto s = HEAP_SLOTS.lock();
        for (uint64_t h : stale) {
            if (auto e = s->by_handle.find(h); e != s->by_handle.end()) {
                std::optional<Shown> old = std::move(e->second.second);
                s->by_handle.erase(e);
                if (old) host::retire_as(host::Retiring::RtStructure, 0, std::move(*old));
            }
        }
        for (const auto& [h, slot] : s->by_handle)
            if (!slot.second) unmade.push_back(h);
    }
    for (uint64_t handle : unmade) remake(handle);
    std::vector<uint64_t> titles;
    size_t shown = 0;
    {
        auto s = HEAP_SLOTS.lock();
        for (const auto& [_, slot] : s->by_handle) {
            if (const std::optional<Shown>& now = slot.second) {
                shown += 1;
                list.keep(now->resource.get());
                keep_span(list, now->span);
                if (now->holds) keep_holds(list, now->holds);
            }
            if (std::find(titles.begin(), titles.end(), slot.first) == titles.end()) titles.push_back(slot.first);
        }
    }
    {
        auto m = map();
        for (uint64_t title : titles) {
            if (auto e = m->find(title); e != m->end() && e->second.top) {
                const Structure& st = e->second;
                list.keep(st.resource.get());
                keep_span(list, st.span);
                if (st.holds) keep_holds(list, st.holds);
            }
        }
    }
    if (shown == 0) {
        h_add(H_NONE_SHOWN);
        static std::once_flag once;
        std::call_once(once, [&] {
            logf(Level::Warn, TARGET,
                 "host ray tracing: a program that picks structures from the view heap is dispatched while no heap "
                 "slot shows a structure: a slot its records name holds no structure view of the layer's hash={}",
                 host::debug_str(hash));
        });
    }
    return true;
}

#ifdef VICIOUS_DIAGNOSTICS
std::array<uint64_t, 7> heap_counts() {
    uint64_t on_host = 0;
    uint64_t on_empty = 0;
    std::optional<uint64_t> empty_gpu;
    if (const Ready* r = made()) empty_gpu = r->empty->GetGPUVirtualAddress();
    {
        auto s = HEAP_SLOTS.lock();
        for (const auto& [_, slot] : s->by_handle) {
            if (!slot.second) continue;
            if (empty_gpu && slot.second->gpu == *empty_gpu)
                on_empty += 1;
            else
                on_host += 1;
        }
    }
    const auto h = [](size_t i) { return H[i].load(std::memory_order_relaxed); };
    return {on_host, on_empty, h(H_RETIRED), h(H_RUN), h(H_UNREADY), h(H_DISPATCHES), h(H_NONE_SHOWN)};
}
#endif

// ---- what the draws ask ----

namespace {

// Hashes said once.
bool first_said(host::Locked<std::vector<std::string>>& said, std::string_view hash) {
    auto s = said.lock();
    if (std::find(s->begin(), s->end(), hash) != s->end()) return false;
    s->emplace_back(hash);
    return true;
}

// Whether this thread has seen `hash` for `which` (0: walks bound, 1: walks
// unbuilt) before, so a later bind of it takes no shared lock.
bool said_here(int which, std::string_view hash) {
    thread_local std::vector<std::string> seen[2];
    std::vector<std::string>& s = seen[which];
    if (std::find(s.begin(), s.end(), hash) != s.end()) return true;
    s.emplace_back(hash);
    return false;
}

#ifdef VICIOUS_DIAGNOSTICS
// `walks_unbuilt`'s dispatches since the last report: program, count.
host::Locked<std::vector<std::pair<std::string, uint64_t>>>& UNBUILT =
    *new host::Locked<std::vector<std::pair<std::string, uint64_t>>>();
#endif

}  // namespace

#ifdef VICIOUS_DIAGNOSTICS
std::vector<std::pair<std::string, uint64_t>> take_unbuilt() {
    auto u = UNBUILT.lock();
    return std::exchange(*u, {});
}
#endif

// A listed program bound with its walks (its translation without queries).
void walks_bound(std::string_view hash) {
    count(hash, P_WALKS_BOUND);
    static host::Locked<std::vector<std::string>>& said = *new host::Locked<std::vector<std::string>>();
    if (!said_here(0, hash) && first_said(said, hash))
        logf(Level::Warn, TARGET,
             "host ray tracing: a program with query sites runs with its walks (its translation says why) hash={}",
             host::debug_str(hash));
}

// A program that reads title memory by address and traces no host structure is
// bound for a dispatch: one of the title's programs with a node test that is
// neither in the site table nor replaced, whose walks read title memory where
// nothing builds a structure. The first of each program is said once;
// diagnostics builds count the dispatches by program for the report.
void walks_unbuilt(std::string_view hash) {
    static host::Locked<std::vector<std::string>>& said = *new host::Locked<std::vector<std::string>>();
    if (!said_here(1, hash) && first_said(said, hash))
        logf(Level::Warn, TARGET,
             "host ray tracing: a program runs with its walks of the console's structures, which nothing builds "
             "hash={}",
             host::debug_str(hash));
#ifdef VICIOUS_DIAGNOSTICS
    auto u = UNBUILT.lock();
    auto e = std::find_if(u->begin(), u->end(), [&](const auto& x) { return x.first == hash; });
    if (e != u->end())
        e->second += 1;
    else
        u->emplace_back(std::string(hash), 1);
#endif
}

}  // namespace vicious::gpu::rt

// ---- the C names the libraries below call ----

namespace rt = vicious::gpu::rt;

extern "C" uint64_t vicious_gpu_rt_block(uint64_t size, uint64_t (*title)(void* ctx, uint64_t size), void* ctx) {
    return rt::block(size, [&](uint64_t n) { return title(ctx, n); });
}

extern "C" int32_t vicious_gpu_rt_freed(uint64_t at) { return rt::freed(at) ? 1 : 0; }

extern "C" void vicious_gpu_rt_window_opened(uint64_t base, uint64_t len) { rt::window_opened(base, len); }

extern "C" int32_t vicious_gpu_rt_show(uint64_t handle, uint64_t title, uint64_t cpu, void** kept) {
    D3D12_CPU_DESCRIPTOR_HANDLE at{};
    at.ptr = size_t(cpu);
    vicious::gpu::resource::Com<ID3D12Resource> shown = rt::show(handle, title, at);
    const int32_t found = shown ? 1 : 0;
    // (the reference goes to the caller)
    *kept = shown.detach();
    return found;
}

extern "C" int32_t vicious_gpu_rt_heap_structures(const void* list, const char* hash, size_t len) {
    return rt::heap_structures(*static_cast<const vicious::gpu::host::HostList*>(list), std::string_view(hash, len))
               ? 1
               : 0;
}

extern "C" int32_t vicious_gpu_rt_pool(uint64_t* gpu) {
    const rt::Ready* r = rt::made();
    if (!r) return 0;
    *gpu = r->copies.gpu;
    return 1;
}

extern "C" int32_t vicious_gpu_rt_counters(uint64_t* gpu) {
    const rt::Ready* r = rt::made();
    if (!r) return 0;
    *gpu = r->counts->GetGPUVirtualAddress();
    return 1;
}

extern "C" void vicious_gpu_rt_walks_bound(const char* hash, size_t len) {
    rt::walks_bound(std::string_view(hash, len));
}

extern "C" void vicious_gpu_rt_walks_unbuilt(const char* hash, size_t len) {
    rt::walks_unbuilt(std::string_view(hash, len));
}

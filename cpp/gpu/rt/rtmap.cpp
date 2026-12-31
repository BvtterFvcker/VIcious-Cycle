// Host ray tracing: the layer's records of the structures (the map), what top
// levels hold, and the prebuilt structures' buffers (rt.h, retranslated).
#include "gpu/rt/rt.h"

#include "gpu/memory/shared.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <deque>
#include <format>
#include <string>
#include <cstring>
#include <mutex>
#include <unordered_set>

#include "gpu/commands/commands.h"
#include "gpu/letgo.h"
#include "gpu/host/sidecar.h"

namespace vicious::gpu::rt {

std::shared_ptr<Range> allocate(uint64_t len, uint64_t triangles, bool array);

// ---- a structure's compacted sizes ----

uint64_t Structure::qword(const PostSlot& slot) {
    // (the mapping of a buffer of at least `slot + 1` qwords, alive while the
    // post-build buffer is; the card writes it whole)
    return reinterpret_cast<const volatile uint64_t*>(slot.first->data)[slot.second];
}

// The size a compaction copy recorded now compacts it to, if the card has
// written it: not 0 and no more than the structure. The copy reads the
// structure as its newest update left it: that update's compacted size once
// the card has run the update, else its full build's. The title compacts two
// fills after the build and updates the structure every fill in between, so the
// copy is recorded before the card has run the last update; the build's size is
// written whenever the title has read it (its readback is that qword, put into
// title memory after the list that wrote it has run, `size_copied`). D3D12
// keeps an update's bytes ("the memory requirement for the output acceleration
// structure is the same as in the input") and does not say an update keeps the
// compacted size; the title takes it to, sizing the copy's destination from the
// build's. An update's size, written, that is larger than that range refuses
// the copy, counted (`placed`); one the card writes after the copy's recording
// is not seen here, and the card's copy takes that size: whether updates change
// it at all is counted (`Structure::resized`).
std::optional<uint64_t> Structure::compacted_size() const {
    uint64_t n = 0;
    for (const std::optional<PostSlot>* slot : {&updated, &compacted}) {
        if (!*slot) continue;
        n = qword(**slot);
        if (n != 0) break;
    }
    if (n == 0 || n > size) return std::nullopt;
    return n;
}

bool Structure::resized() const {
    const auto written = [](const std::optional<PostSlot>& slot) -> std::optional<uint64_t> {
        if (!slot) return std::nullopt;
        const uint64_t n = qword(*slot);
        if (n == 0) return std::nullopt;
        return n;
    };
    const std::optional<uint64_t> update = written(updated);
    const std::optional<uint64_t> build = written(compacted);
    return update && build && *update != *build;
}

// ---- the map ----

namespace {

// (never destroyed: the process's end lets nothing go)
host::Locked<Map>& MAP = *new host::Locked<Map>();
host::Locked<std::map<uint64_t, SizeAnswer>>& SLOTS =
    *new host::Locked<std::map<uint64_t, SizeAnswer>>();

// Changes of what a top level's instance pass reads of the bottom levels in the
// map (their name, card address, buffer and copy), counted under the map's
// lock: `live` makes its table again only after one.
std::atomic<uint64_t> BOTTOMS{1};

// What the instance pass reads of a bottom level, with the chunks of its span
// (what a top level built over it holds of its memory); none for a top level.
using Bottom =
    std::tuple<uint64_t, uintptr_t, uintptr_t, std::optional<std::tuple<uint64_t, uint32_t, uint32_t>>>;
std::optional<Bottom> bottom(const Structure& s) {
    if (s.top) return std::nullopt;
    std::optional<std::tuple<uint64_t, uint32_t, uint32_t>> chunks;
    if (s.span) chunks = s.span->chunks();
    return Bottom{s.gpu, uintptr_t(s.resource.get()), uintptr_t(s.range.get()), chunks};
}

// The last Live made and the count of BOTTOMS it was made at.
host::Locked<std::optional<std::pair<uint64_t, std::shared_ptr<Live>>>>& LIVE =
    *new host::Locked<std::optional<std::pair<uint64_t, std::shared_ptr<Live>>>>();

// A Live is made of chunks, each the bottom levels of 4 MiB of title
// addresses with what they hold: a change makes only its chunk again.
constexpr unsigned CHUNK_SHIFT = 22;

struct LiveChunk {
    std::vector<uint64_t> table;
    std::vector<uint32_t> offsets;
    std::shared_ptr<const Holds> holds;
    std::shared_ptr<RangeChunk> ranges;
};

// The chunks whose bottom levels changed since the last Live (all, at first).
struct Dirty {
    bool all = true;
    std::unordered_set<uint64_t> chunks;
};
host::Locked<Dirty>& DIRTY = *new host::Locked<Dirty>();
// (taken inside LIVE's lock only)
std::map<uint64_t, std::shared_ptr<const LiveChunk>>& CHUNKS = *new std::map<uint64_t, std::shared_ptr<const LiveChunk>>();

// Under the map's lock, where BOTTOMS counts a change at `at`.
void changed_at(uint64_t at) {
    auto d = DIRTY.lock();
    if (!d->all) d->chunks.insert(at >> CHUNK_SHIFT);
}

// The chunk of the map's entries [from, to), none without bottom levels.
std::shared_ptr<const LiveChunk> chunk_of(Map::const_iterator from, Map::const_iterator to) {
    size_t count = 0;
    std::vector<LiveItem> items;
    for (auto e = from; e != to; ++e) {
        const Structure& s = e->second;
        if (!s.top) count += 1;
        items.push_back(LiveItem{s.top, e->first, s.gpu, s.range ? uint32_t(s.range->at) : NONE, &s.resource,
                                 s.lease ? &s.lease : nullptr, s.span ? &s.span : nullptr,
                                 s.range ? &s.range : nullptr});
    }
    if (count == 0) return nullptr;
    LiveParts parts = parts_of(std::span<const LiveItem>(items), count);
    // Each buffer once (the arena's block holds many).
    std::sort(parts.buffers.begin(), parts.buffers.end(),
              [](const Com<ID3D12Resource>& a, const Com<ID3D12Resource>& b) {
                  return uintptr_t(a.get()) < uintptr_t(b.get());
              });
    parts.buffers.erase(std::unique(parts.buffers.begin(), parts.buffers.end(),
                                    [](const Com<ID3D12Resource>& a, const Com<ID3D12Resource>& b) {
                                        return a.get() == b.get();
                                    }),
                        parts.buffers.end());
    auto c = std::make_shared<LiveChunk>();
    c->table = std::move(parts.table);
    c->offsets = std::move(parts.offsets);
    c->holds = std::make_shared<const Holds>(
        Holds{std::move(parts.buffers), std::move(parts.leases), std::move(parts.spans), {}});
    if (!parts.ranges.empty()) c->ranges = std::make_shared<RangeChunk>(std::move(parts.ranges));
    return c;
}

// Spare upload buffers of Lives gone (at most 8, 64 MiB).
struct Spares {
    std::vector<LiveUpload> spare;
    uint64_t bytes = 0;
};
host::Locked<Spares>& SPARES = *new host::Locked<Spares>();
constexpr size_t SPARES_MOST = 8;
constexpr uint64_t SPARES_BYTES = 64ull << 20;

void spare(LiveUpload* u) {
    {
        auto s = SPARES.lock();
        if (s->spare.size() < SPARES_MOST && s->bytes + u->cap <= SPARES_BYTES) {
            s->bytes += u->cap;
            s->spare.push_back(std::move(*u));
        }
    }
    delete u;
}

// The table and offsets of `chunks` in memory the card reads (none where none
// can be had: the list's scratch takes them then).
std::shared_ptr<LiveUpload> upload(const std::map<uint64_t, std::shared_ptr<const LiveChunk>>& chunks,
                                   uint32_t entries) {
    const uint64_t offsets_at = (uint64_t(entries) * 16 + 255) / 256 * 256 + 256;
    const uint64_t need = offsets_at + uint64_t(entries) * 4 + 16;
    std::optional<LiveUpload> u;
    {
        auto s = SPARES.lock();
        size_t best = s->spare.size();
        for (size_t i = 0; i < s->spare.size(); ++i)
            if (s->spare[i].cap >= need && s->spare[i].cap <= std::max<uint64_t>(need * 4, 256 << 10) &&
                (best == s->spare.size() || s->spare[i].cap < s->spare[best].cap))
                best = i;
        if (best < s->spare.size()) {
            s->bytes -= s->spare[best].cap;
            u = std::move(s->spare[best]);
            // (order does not matter: the last one takes its place)
            if (best + 1 != s->spare.size()) s->spare[best] = std::move(s->spare.back());
            s->spare.pop_back();
        }
    }
    if (!u) {
        const host::Host* h = host::host();
        if (!h) return nullptr;
        uint64_t cap = 64 << 10;
        while (cap < need) cap <<= 1;
        auto made = h->card_mapped_buffer(memory::Pool::RayTracing, cap);
        if (!made) made = h->shared_buffer(memory::Pool::RayTracing, cap);
        if (!made) return nullptr;
        host::name(made->first.get(), [] { return std::string("host ray tracing: live bottom-level table"); });
        LiveUpload n;
        n.resource = std::move(made->first);
        n.data = made->second;
        n.gpu = n.resource->GetGPUVirtualAddress();
        n.cap = cap;
        u = std::move(n);
    }
    u->offsets_at = offsets_at;
    // (`data` maps `cap >= need` bytes of ours, read by no list now)
    uint8_t* t = u->data;
    uint8_t* o = u->data + offsets_at;
    if (entries == 0) {
        std::memset(t, 0, 16);
        std::memset(o, 0, 16);
    }
    for (const auto& [_, c] : chunks) {
        std::memcpy(t, c->table.data(), c->table.size() * 8);
        t += c->table.size() * 8;
        std::memcpy(o, c->offsets.data(), c->offsets.size() * 4);
        o += c->offsets.size() * 4;
    }
    return std::shared_ptr<LiveUpload>(new LiveUpload(std::move(*u)), spare);
}

}  // namespace

Count TABLES{};

host::Locked<Map>::Guard map() { return MAP.lock(); }

host::Locked<std::map<uint64_t, SizeAnswer>>::Guard slots() {
    return SLOTS.lock();
}

void put(Map& m, uint64_t at, Structure s) {
    const std::optional<Bottom> now = bottom(s);
#ifdef VICIOUS_DIAGNOSTICS
    report_put(at);
#endif
    std::optional<Structure> old;
    if (auto e = m.find(at); e != m.end()) {
        old = std::move(e->second);
        e->second = std::move(s);
    } else {
        m.emplace(at, std::move(s));
    }
    const std::optional<Bottom> before = old ? bottom(*old) : std::nullopt;
    // (its chunk is made again at the next new table whatever changed, so it
    // holds what the map holds then)
    if (now || before) changed_at(at);
    if (now != before) BOTTOMS.fetch_add(1, std::memory_order_relaxed);
}

namespace {

// The structures that left the map in the last GONE_MS: their bytes may still
// be read by work the card has not run, so no place is saved over them
// (`save_place`). Used under the map's lock.
struct Lately {
    uint64_t at, end;
    std::chrono::steady_clock::time_point when;
};
constexpr std::chrono::milliseconds GONE_MS{3000};
constexpr size_t GONE_MOST = 16384;
std::deque<Lately>& LATELY = *new std::deque<Lately>();

void gone_lately(uint64_t at, uint64_t size) {
    const auto now = std::chrono::steady_clock::now();
    while (!LATELY.empty() && (LATELY.size() >= GONE_MOST || now - LATELY.front().when > GONE_MS)) LATELY.pop_front();
    LATELY.push_back(Lately{at, at + std::max<uint64_t>(size, 1), now});
}

// Whether no structure stands, or stood a moment ago, in `[at, end)`.
bool clear_at(const Map& m, uint64_t at, uint64_t end) {
    auto e = m.lower_bound(at);
    if (e != m.end() && e->first < end) return false;
    if (e != m.begin()) {
        --e;
        if (e->first + std::max<uint64_t>(e->second.size, 1) > at) return false;
    }
    const auto now = std::chrono::steady_clock::now();
    for (const Lately& l : LATELY)
        if (now - l.when <= GONE_MS && l.at < end && at < l.end) return false;
    return true;
}

}  // namespace

std::optional<Structure> gone(Map& m, uint64_t at) {
    auto e = m.find(at);
    if (e == m.end()) return std::nullopt;
    std::optional<Structure> old(std::move(e->second));
    m.erase(e);
    gone_lately(at, old->size);
    if (!old->top) {
        changed_at(at);
        BOTTOMS.fetch_add(1, std::memory_order_relaxed);
    }
    return old;
}

std::shared_ptr<Live> live() {
    // The Live this one replaces, let go once LIVE's lock is (its upload
    // goes to the spares under their own lock, its holds release buffers).
    std::optional<std::pair<uint64_t, std::shared_ptr<Live>>> old;
    auto kept = LIVE.lock();
    uint64_t at = 0;
    {
        auto m = map();
        at = BOTTOMS.load(std::memory_order_relaxed);
        if (*kept && kept->value().first == at) return kept->value().second;
        // The chunks that changed made again from the map's entries in them;
        // the others kept.
        Dirty dirty;
        {
            auto d = DIRTY.lock();
            dirty.all = std::exchange(d->all, false);
            dirty.chunks.swap(d->chunks);
        }
        if (dirty.all) {
            CHUNKS.clear();
            for (auto e = m->begin(); e != m->end();) {
                const uint64_t b = e->first >> CHUNK_SHIFT;
                const auto next = ((b + 1) << CHUNK_SHIFT) == 0 ? m->end() : m->lower_bound((b + 1) << CHUNK_SHIFT);
                if (auto c = chunk_of(e, next)) CHUNKS.emplace(b, std::move(c));
                e = next;
            }
        } else {
            for (const uint64_t b : dirty.chunks) {
                const uint64_t lo = b << CHUNK_SHIFT;
                const auto from = m->lower_bound(lo);
                const auto to = ((b + 1) << CHUNK_SHIFT) == 0 ? m->end() : m->lower_bound((b + 1) << CHUNK_SHIFT);
                if (auto c = chunk_of(from, to))
                    CHUNKS[b] = std::move(c);
                else
                    CHUNKS.erase(b);
            }
        }
    }
    auto made = std::make_shared<Live>();
    size_t entries = 0;
    for (const auto& [_, c] : CHUNKS) entries += c->offsets.size();
    made->entries = uint32_t(entries);
    made->upload = upload(CHUNKS, made->entries);
#ifndef VICIOUS_DIAGNOSTICS
    if (!made->upload)
#endif
    {
        made->table.reserve(entries * 2);
        made->offsets.reserve(entries);
        for (const auto& [_, c] : CHUNKS) {
            made->table.insert(made->table.end(), c->table.begin(), c->table.end());
            made->offsets.insert(made->offsets.end(), c->offsets.begin(), c->offsets.end());
        }
    }
    auto holds = std::make_shared<Holds>();
    auto ranges = std::make_shared<std::vector<std::shared_ptr<RangeChunk>>>();
    holds->chunks.reserve(CHUNKS.size());
    for (const auto& [_, c] : CHUNKS) {
        holds->chunks.push_back(c->holds);
        if (c->ranges) ranges->push_back(c->ranges);
    }
    made->holds = std::move(holds);
    made->ranges = std::move(ranges);
    TABLES.fetch_add(1, std::memory_order_relaxed);
    old = std::move(*kept);
    *kept = std::pair{at, made};
    return made;
}

void keep_holds(const host::HostList& list, const std::shared_ptr<Holds>& holds) {
    if (list.first(size_t(uintptr_t(holds.get())))) list.hold(host::Retired::of(holds));
}

void keep_span(const host::HostList& list, const std::shared_ptr<Span>& span) {
    if (span && list.first(size_t(uintptr_t(span.get())))) list.hold(host::Retired::of(span));
}

void end_at(uint64_t at) {
    std::optional<Structure> was;
    {
        auto m = map();
        was = gone(*m, at);
    }
    add(was ? C_FREED : C_FREED_OTHER);
    ended(at, std::move(was));
}

// The structure at `at`, taken out of the map, ends: the heap slots that show
// it stop, and the diagnostics' records of it. Dropped here, with no lock of
// this module held: its buffer, and its range of a Slab, live on while a top
// level or a list holds them.
void ended(uint64_t at, std::optional<Structure> was) {
    // The heap slots that show it keep it until the title writes them again.
    unshow(at);
#ifdef VICIOUS_DIAGNOSTICS
    report_ended(at);
#endif
    was.reset();
}

// The streaming allocator takes back `[at, at + len)` of its arena (pager.cpp,
// a block or a small page's slots, beside the pieces' release): the structures
// named in it end, as `freed` ends one. On the console a prebuilt structure is
// bytes of its resource's memory and goes with it; the title frees none. A
// structure the title allocates is named by a card address, which never lies in
// streamed memory's range (`structure_buffer`), so only prebuilt ones are found
// here (any other is counted).
//
// Called under the title's pager lock and the allocator's, from a title
// thread: this module's locks are taken one at a time here (the map, then the
// heap slots, the diagnostics' maps, and the slabs and the positions' pool as
// the structures drop), and no lock of this module is held where the pager's
// are taken.
void released(size_t at, size_t len) {
    if (!made() || len == 0) return;
    const uint64_t from = uint64_t(at);
    const uint64_t to = uint64_t(at) + uint64_t(len);
    std::vector<std::pair<uint64_t, Structure>> ended_here;
    {
        auto m = map();
        std::vector<uint64_t> names;
        for (auto e = m->lower_bound(from); e != m->end() && e->first < to; ++e) names.push_back(e->first);
        for (uint64_t a : names)
            if (std::optional<Structure> s = gone(*m, a)) ended_here.emplace_back(a, std::move(*s));
    }
    for (auto& [name, s] : ended_here) {
        add(C_ENDED_WITH_MEMORY);
        if (!s.lease) add(C_ENDED_UNLEASED);
#ifdef VICIOUS_DIAGNOSTICS
        report_ended_with_memory(name);
#endif
        ended(name, std::move(s));
    }
}

namespace {

// Why a structure view was bound to the empty top level, logged once for each
// program, view and reason (benchmark rule 2: a ray traced against nothing
// where the console has geometry): no address in the view, an address no host
// structure is mapped at, or a bottom level there. The first 16 bytes of title
// memory at the address are given: zero where the title built nothing.
void note_empty(std::string_view hash, uint32_t view, std::optional<uint64_t> title, std::string_view why) {
    static std::mutex lock;
    static std::unordered_set<uint64_t>& seen = *new std::unordered_set<uint64_t>();
    // (`why` is one of three texts, told apart by their lengths)
    const uint64_t key = (std::hash<std::string_view>()(hash) ^ (uint64_t(view) << 8) ^ why.size()) * 0x9E3779B97F4A7C15ull;
    {
        std::lock_guard hold(lock);
        if (!seen.insert(key).second) return;
    }
    std::array<uint8_t, 16> head{};
    std::string bytes = "not read";
    if (title && host::read_title(reinterpret_cast<const uint8_t*>(uintptr_t(*title)), head)) {
        bytes.clear();
        for (uint8_t b : head) bytes += std::format("{:02x}", b);
    }
    logf(Level::Warn, TARGET,
         "host ray tracing: a structure view bound to the empty top level (benchmark rule 2, once per program, view "
         "and reason) program={} view={} why={} title={:#x} title_bytes={}",
         hash, view, why, title.value_or(0), bytes);
}

}  // namespace

// ---- places saved for top levels not built yet ----
//
// A list may bind a top level before the list that builds it is recorded: the
// title records them on several threads and sends the build first. A top
// level's name is its card address, so the view can name it already: here an
// empty top level is built at that address, ahead of every list sent from then
// on, and the title's build there, sent later, goes over it in place. The
// instance array is the one that build will use (`array_for`). A title that
// builds nothing there has the empty top level, as before.

namespace {

// An empty top level's build at a saved place: its list, what it uses, and the
// fence value behind it once sent.
struct Place {
    Com<ID3D12CommandAllocator> allocator;
    Com<ID3D12GraphicsCommandList4> list;
    Com<ID3D12Resource> scratch, block;
    std::shared_ptr<Span> span;
    uint64_t sent = 0;
};
host::Locked<std::vector<Place>>& PLACES = *new host::Locked<std::vector<Place>>();
std::atomic<bool> PLACES_DUE{false};

// VICIOUS_RT_SAVED_PLACE (on unless 0).
bool saved_place_on() {
    static const bool on = [] {
        const bool v = trimmed(env("VICIOUS_RT_SAVED_PLACE")) != "0";
        logf(Level::Info, TARGET,
             "host ray tracing: a top level bound before its first build has its place saved "
             "(VICIOUS_RT_SAVED_PLACE=0 turns it off) on={}",
             v);
        return v;
    }();
    return on;
}

// Saves the place of the top level named `title`, whose first build has not
// been recorded. Whether the map has a top level there now. With no lock of
// the layer held (`given_range`, `placed`).
bool save_place(const Ready& r, uint64_t title, std::string_view hash) {
    if (!saved_place_on() || title == 0 || title % 256 != 0) return false;
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC desc{};
    desc.Inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
    desc.Inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
    static const D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info = [&] {
        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO i{};
        r.device->GetRaytracingAccelerationStructurePrebuildInfo(&desc.Inputs, &i);
        return i;
    }();
    const uint64_t need = info.ResultDataMaxSizeInBytes;
    if (need == 0 || given_range(title) < need) return false;
    {
        auto m = map();
        if (!clear_at(*m, title, title + need)) return false;
    }
    std::shared_ptr<Range> array = array_for(title);
    if (!array || array->len < 4) return false;
    auto at = placed(title, need, "a saved place");
    if (!at) return false;
    Place p;
    p.block = at->first;
    p.span = at->second;
    p.scratch = buffer(std::max<uint64_t>(info.ScratchDataSizeInBytes, 256), D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                       "ray tracing scratch");
    if (!p.scratch) return false;
    ID3D12CommandAllocator* allocator = nullptr;
    if (FAILED(r.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator))) || !allocator)
        return false;
    p.allocator = Com<ID3D12CommandAllocator>(allocator);
    ID3D12GraphicsCommandList4* list = nullptr;
    if (FAILED(r.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator, nullptr, IID_PPV_ARGS(&list))) ||
        !list)
        return false;
    p.list = Com<ID3D12GraphicsCommandList4>(list);
    desc.DestAccelerationStructureData = title;
    desc.ScratchAccelerationStructureData = p.scratch->GetGPUVirtualAddress();
    D3D12_RESOURCE_BARRIER all{};
    all.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    list->ResourceBarrier(1, &all);
    list->BuildRaytracingAccelerationStructure(&desc, 0, nullptr);
    list->ResourceBarrier(1, &all);
    if (FAILED(list->Close())) return false;
    Structure s;
    s.resource = at->first;
    s.gpu = title;
    s.size = need;
    s.span = at->second;
    s.top = true;
    s.range = array;
    {
        // The build waits to be sent before the map shows the place, under one
        // hold: the title's own build there is put in the map after it, so its
        // list is sent after it too.
        auto m = map();
        if (auto e = m->find(title); e != m->end()) return e->second.top;
        if (!clear_at(*m, title, title + need)) return false;
        PLACES.lock()->push_back(std::move(p));
        PLACES_DUE.store(true, std::memory_order_release);
        put(*m, title, std::move(s));
    }
    static std::atomic<uint32_t> said{0};
    if (said.fetch_add(1, std::memory_order_relaxed) < 16)
        logf(Level::Info, TARGET,
             "host ray tracing: a top level bound before its first build, its place saved (the first 16 are said) "
             "title={:#x} program={} bytes={} instances={}",
             title, hash, need, array->len / 4);
    return true;
}

}  // namespace

namespace {

// Tent not there, spot not free: other hunter hammer pegs right now, or old tent just burned. Wait short, look again.
// Same spot never waited at twice, all spots together not more than this.
constexpr uint32_t PEGS_MS = 12, SPOTS_MOST = 32;

bool wait_for_builder(uint64_t title) {
    static std::mutex lock;
    static std::unordered_set<uint64_t>& spots = *new std::unordered_set<uint64_t>();
    if (title == 0 || title % 256 != 0) return false;
    {
        std::lock_guard hold(lock);
        if (spots.size() >= SPOTS_MOST || !spots.insert(title).second) return false;
    }
    const auto from = std::chrono::steady_clock::now();
    bool came = false;
    while (!came && std::chrono::steady_clock::now() - from < std::chrono::milliseconds(PEGS_MS)) {
        {
            auto m = map();
            const auto e = m->find(title);
            came = e != m->end() && e->second.top;
        }
        if (!came) Sleep(1);
    }
    logf(Level::Info, "vicious_gpu::host",
         "host ray tracing: a top level bound while it was being built: {} after {:.2f} ms (once per address, the first {}) title={:#x}",
         came ? "there" : "not there", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count(), SPOTS_MOST, title);
    return came;
}

}  // namespace

// The host GPU address of the top level a structure view names, for a
// translated query (the draws): the host structure mapped at `title`, else our
// empty one; kept alive with what it holds until `list` is reset. None before
// Ready is made: the dispatch is dropped. Counted for the program `hash` (as
// logs name it), whose structure view `view` (its slot: the sites' view_slot
// for a program of the table, the `k` a replacement's declaration gives
// otherwise) this is.
//
// Beside it, from the same look-up, the address of that top level's instance
// array (SLOT_INSTANCES): for the empty top level, or one with no instances,
// the pool's start (a top level with no instances has no hit, so it is not
// read).
std::optional<std::pair<uint64_t, uint64_t>> structure(const host::HostList& list, std::optional<uint64_t> title,
                                                       std::string_view hash, uint32_t view) {
#ifdef VICIOUS_DIAGNOSTICS
    if (title)
        if (const std::optional<size_t> k = program_of(hash)) report_bound(*k, view, *title);
#else
    (void)view;
#endif
    const Ready* r = made();
    if (!r) {
        count(hash, P_DROPPED);
        static std::once_flag once;
        std::call_once(once, [] {
            logf(Level::Warn, TARGET,
                 "host ray tracing: a program translated with ray queries is dispatched before the host side is "
                 "ready (no builder call yet, the builder not hooked, or the tier refused): its dispatches are "
                 "dropped until it is");
        });
        return std::nullopt;
    }
    const uint64_t pool = r->copies.gpu;
    std::string_view why = "no address in the view";
    for (int look = 0; title && look < 2; look++) {
        // (looked for again where its place was saved, or where its builder came in between)
        if (look == 1 && !save_place(*r, *title, hash) && !wait_for_builder(*title)) break;
        auto m = map();
        const auto e = m->find(*title);
        why = e == m->end() ? "no host structure at the address" : "a bottom level at the address";
        if (e != m->end() && e->second.top) {
            const Structure& s = e->second;
            list.keep(s.resource.get());
            keep_span(list, s.span);
            if (s.holds) keep_holds(list, s.holds);
            if (s.ranges) list.hold(host::Retired::of(s.ranges));
            uint64_t array = pool;
            if (s.range) {
                list.hold(host::Retired::of(s.range));
                array = pool + s.range->at;
            }
            count(hash, P_BOUND_HOST);
            return std::pair{s.gpu, array};
        }
    }
    list.keep(r->empty.get());
    count(hash, P_BOUND_EMPTY);
    note_empty(hash, view, title, why);
    return std::pair{r->empty->GetGPUVirtualAddress(), pool};
}

// ---- the prebuilt structures' buffers ----

namespace {

// A buffer of the layer's in the structures' state that prebuilt structures lie
// in, several to it, each in a range on 256 bytes (D3D12's alignment of a
// structure's address) (Lease).
struct Slab {
    Com<ID3D12Resource> resource;
    uint64_t gpu = 0;
    uint64_t len = 0;
    Runs free;
    // Bytes leased.
    uint64_t used = 0;
    // Of structures moved to their own size (rtmoves.cpp), not of those built
    // lately: the two are never in one slab.
    bool kept = false;
};

// The slabs by the order they were made in, which is the order a range is
// looked for in: the oldest fill first, and the newest are the first to empty
// and go.
struct Slabs {
    std::map<uint64_t, Slab> by_id;
    uint64_t next = 0;
    // Leases alive and their bytes, for the report.
    uint64_t leases = 0;
    uint64_t leased = 0;
    // The one being emptied: it gives no range.
    std::optional<uint64_t> emptying;
};

host::Locked<Slabs>& SLABS = *new host::Locked<Slabs>();

}  // namespace

// A structure's range of a Slab: its bytes are free again when its last holder
// drops it. The holders are the structure and every top level built while the
// structure was alive (Holds), with the lists that built or bound such a top
// level until their reset. So a range is another structure's only once no top
// level that could name the first stands or is in a list not yet run: when the
// title takes a resource's memory back relative to the last top level that
// named its structure was not read in the title, so the layer does not rest on
// it (the positions' copies are held the same way, Range).
//
// A slab whose last range is given back leaves the slabs and its buffer is let
// go once the submissions in flight have run (host::retire).
std::shared_ptr<Lease> Lease::take(uint64_t size, Use use) {
    std::shared_ptr<Lease> l = take_once(size, use);
    if (!l && cache::relieve()) l = take_once(size, use);
    return l;
}

// New shared slabs: 2 MB on a card of under 10 GiB of its own, SLAB (4 MB) on
// bigger ones.
uint64_t slab_size() {
    static const uint64_t size = [] {
        const uint64_t own = memory::card_own_bytes();
        return own != 0 && own < (uint64_t(10) << 30) ? uint64_t(2) << 20 : uint64_t(SLAB);
    }();
    return size;
}

// A range for a structure of `size` bytes: in the first slab of its use with
// room, else in a new one; over half a slab (slab_size), a slab of its own.
// None when no buffer could be made (counted).
std::shared_ptr<Lease> Lease::take_once(uint64_t size, Use use) {
    const bool kept = use != Use::Built;
    const uint64_t len = (std::max<uint64_t>(size, 1) + 255) / 256 * 256;
    const uint64_t slab = slab_size(), own_over = slab / 2;
    auto s = SLABS.lock();
    std::optional<std::pair<uint64_t, uint64_t>> found;
    if (len <= own_over) {
        for (auto& [id, b] : s->by_id) {
            if (b.kept != kept || s->emptying == id) continue;
            if (const std::optional<uint64_t> at = b.free.take(len)) {
                found = std::pair{id, *at};
                break;
            }
        }
    }
    if (!found && use == Use::Packed) return nullptr;
    if (!found) {
        const uint64_t whole = len > own_over ? len : slab;
        auto made = structure_buffer(whole, "ray tracing prebuilt structures", false);
        if (!made) return nullptr;
        Com<ID3D12Resource> resource = std::move(made->first);
        host::name(resource.get(), [] { return std::string("host ray tracing: prebuilt structures"); });
        const uint64_t gpu = resource->GetGPUVirtualAddress();
        Runs free(whole);
        const std::optional<uint64_t> at = free.take(len);
        if (!at) return nullptr;
        const uint64_t id = s->next;
        s->next += 1;
        s->by_id.emplace(id, Slab{std::move(resource), gpu, whole, std::move(free), 0, kept});
        add(C_SLABS_MADE);
        found = std::pair{id, *at};
    }
    const auto [id, at] = *found;
    auto b = s->by_id.find(id);
    if (b == s->by_id.end()) return nullptr;
    b->second.used += len;
    Com<ID3D12Resource> resource = b->second.resource;
    const uint64_t gpu = b->second.gpu + at;
    s->leases += 1;
    s->leased += len;
    return std::make_shared<Lease>(id, at, len, std::move(resource), gpu);
}

std::optional<uint64_t> Lease::to_empty() {
    const uint64_t slab = slab_size();
    auto s = SLABS.lock();
    s->emptying.reset();
    std::optional<std::pair<uint64_t, uint64_t>> least;
    uint64_t room = 0;
    for (const auto& [id, b] : s->by_id) {
        if (!b.kept || b.len != slab) continue;
        room += b.len - b.used;
        if (!least || b.used < least->second) least = std::pair{id, b.used};
    }
    if (!least || least->second > slab / 2 || room - (slab - least->second) < 2 * least->second) return std::nullopt;
    s->emptying = least->first;
    return s->emptying;
}

Lease::~Lease() {
    letgo::gone(gpu, len, "a structure's range");
    std::optional<Slab> emptied;
    {
        auto s = SLABS.lock();
        s->leases -= 1;
        s->leased -= len;
        if (auto b = s->by_id.find(slab); b != s->by_id.end()) {
            b->second.free.give(at, len);
            b->second.used -= len;
            if (b->second.used == 0) {
                if (s->emptying == slab) s->emptying.reset();
                emptied = std::move(b->second);
                s->by_id.erase(b);
            }
        }
    }
    if (emptied) {
        add(C_SLABS_RELEASED);
        // Once every list live now has run as well: one recorded but not submitted yet may trace a
        // top level whose instances are in it.
        host::retire_as(host::Retiring::RtPrebuilt, emptied->len, std::move(emptied->resource));
    }
}

std::tuple<uint64_t, uint64_t, size_t, uint64_t, size_t> slab_counts() {
    const uint64_t slab = slab_size();
    auto s = SLABS.lock();
    size_t own = 0;
    uint64_t bytes = 0;
    for (const auto& [_, b] : s->by_id) {
        if (b.len != slab) own += 1;
        bytes += b.len;
    }
    return {s->leases, s->leased, s->by_id.size(), bytes, own};
}

size_t slabs_meeting(uint64_t base, uint64_t len) {
    auto s = SLABS.lock();
    size_t n = 0;
    for (const auto& [_, b] : s->by_id)
        if (b.gpu < base + len && base < b.gpu + b.len) n += 1;
    return n;
}

}  // namespace vicious::gpu::rt

// ---- the C names the libraries below call ----

namespace rt = vicious::gpu::rt;

extern "C" void vicious_gpu_rt_released(size_t at, size_t len) { rt::released(at, len); }

extern "C" int32_t vicious_gpu_rt_size_copied(const void* list, size_t to, size_t from, uint64_t len) {
    const auto& l = *static_cast<const vicious::gpu::host::HostList*>(list);
    // The title copies `len` bytes from `from` to `to` on `l` (its
    // CopyBufferRegion). True if `from` is a post-build slot the host answered
    // (`give_sizes`): the title's copy of a compacted size into the entry's
    // readback buffer, which its CPU reads through Map
    // (`tex_readback_first_qword_q`). The host's size is stored at `to` when
    // this list has run, in place of the copy (the slot's bytes in title memory
    // are not the answer when the copy is recorded).
    if (len != 8) return 0;
    std::optional<rt::SizeAnswer> found;
    {
        auto s = rt::slots();
        if (auto e = s->find(uint64_t(from)); e != s->end()) found = e->second;
    }
    if (!found) return 0;
    // The title reads it two frames later without a look whether it is there:
    // until the card's answer lands the size is the whole structure's, never
    // that of the slot's last user, which may be too small.
    std::atomic_ref(*reinterpret_cast<uint64_t*>(to)).store(found->most, std::memory_order_release);
    if (!found->post) {
        // number known by heart, no paper to read
        l.defer_write(reinterpret_cast<uint8_t*>(to),
                      vicious::gpu::commands::written(vicious::gpu::commands::WrittenKind::Value, found->most), 8);
        rt::add(rt::C_POST_GIVEN);
        return 1;
    }
    l.defer_write(reinterpret_cast<uint8_t*>(to),
                  vicious::gpu::commands::written(vicious::gpu::commands::WrittenKind::Mapped, found->from), 8);
    l.hold(vicious::gpu::host::Retired::of(std::move(found->post)));
    rt::add(rt::C_POST_GIVEN);
    return 1;
}

extern "C" int32_t vicious_gpu_rt_structure(const void* list, int32_t has_title, uint64_t title, const char* hash,
                                            size_t len, uint32_t view, uint64_t* gpu, uint64_t* array) {
    const auto& l = *static_cast<const vicious::gpu::host::HostList*>(list);
    const std::optional<uint64_t> t = has_title != 0 ? std::optional<uint64_t>(title) : std::nullopt;
    const std::string_view h(hash, len);
    const auto found = rt::structure(l, t, h, view);
    if (!found) return 0;
    *gpu = found->first;
    *array = found->second;
    return 1;
}

// Before a submission's lists, behind its tile mappings: the empty top levels
// of the places saved since go to the graphics queue, and the compute queue
// waits for them.
extern "C" void vicious_gpu_rt_places_send(void* graphics_queue, void* compute_queue) {
    auto* const graphics = static_cast<ID3D12CommandQueue*>(graphics_queue);
    auto* const compute = static_cast<ID3D12CommandQueue*>(compute_queue);
    using namespace vicious::gpu;
    if (!rt::PLACES_DUE.load(std::memory_order_acquire)) return;
    static std::mutex& order = *new std::mutex();
    static std::vector<rt::Place>& sent = *new std::vector<rt::Place>();
    static ID3D12Fence* fence = nullptr;
    static uint64_t value = 0;
    std::lock_guard hold(order);
    std::vector<rt::Place> due;
    {
        auto p = rt::PLACES.lock();
        due.swap(*p);
        rt::PLACES_DUE.store(false, std::memory_order_release);
    }
    const rt::Ready* r = rt::made();
    if (due.empty() || !r || !graphics) return;
    if (!fence && FAILED(r->device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)))) fence = nullptr;
    if (fence) {
        const uint64_t done = card_reached(fence);
        std::erase_if(sent, [&](const rt::Place& p) { return p.sent <= done; });
    }
    std::vector<ID3D12CommandList*> lists;
    for (const rt::Place& p : due) lists.push_back(p.list.get());
    graphics->ExecuteCommandLists(UINT(lists.size()), lists.data());
    value += 1;
    if (fence && SUCCEEDED(graphics->Signal(fence, value)) && compute) compute->Wait(fence, value);
    for (rt::Place& p : due) {
        p.sent = value;
        sent.push_back(std::move(p));
    }
}

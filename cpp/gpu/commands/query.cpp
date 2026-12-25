// Query heaps, and the title's occlusion queries on the host GPU.
//
// A title heap keeps one answer per query (Answers). The title's occlusion
// queries run as host queries in segments (OnList): at every title Begin
// or End the host query open on the host list is ended, and if title
// queries are still open a new one is begun, so at most one host occlusion
// query is active at a time although the title nests them (Vulkan forbids
// two active queries of one type). Each segment's count is added to every
// title query that was open for it when the list has run; the title's
// `ResolveQueryData` stores the answers into its buffer when the resolving
// list has run (the list module's `resolve_queries`).

#include "gpu/commands/commands.h"

#include <algorithm>
#include <map>

#include "bridge/gpumem.h"
#include "gpu/resource/resource.h"

namespace vicious::gpu::commands {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::query";

constexpr Iid HEAP_IIDS[4] = {
    guid(0x0d9658ae, 0xed45, 0x469e, {0xa6, 0x1d, 0x97, 0x0e, 0xc5, 0x83, 0xca, 0xb4}),
    PAGEABLE_IIDS[0],
    PAGEABLE_IIDS[1],
    PAGEABLE_IIDS[2],
};

// D3D12's occlusion heap type.
constexpr uint32_t HEAP_OCCLUSION = 0;

// Host queries a chunk of a list's slots holds.
constexpr uint32_t CHUNK = 512;

// The most title queries open on one host list at once; a Begin beyond is
// not counted (the old answer).
constexpr size_t OPEN_MOST = 64;

// The counters (diagnostics builds).
constexpr size_t C_BEGINS = 0, C_ENDS = 5, C_RESOLVES = 10, C_RESOLVED = 15, C_BEYOND = 20, C_RESOLVED_BEYOND = 21,
                 C_NESTED = 22, C_SEGMENTS = 23, C_SPLIT = 24, C_CUT = 25, C_OPEN_AT_CLOSE = 26, C_UNBEGUN = 27,
                 C_NONE_DRAWN = 28, C_NO_SLOT = 29, C_FULL = 30, C_TWICE = 31, C_SOME_DROPPED = 32, C_BANDS = 33,
                 C_LATE = 37, C_DRAWS = 38, C_DRAWS_DROPPED = 39, C_CHUNKS = 40, COUNTERS = 41;

#ifdef VICIOUS_DIAGNOSTICS
std::atomic<uint64_t> C[COUNTERS];
// The most slots one host list took, the deepest nesting (since the last
// report).
std::atomic<uint64_t> SLOTS_MOST{0};
std::atomic<uint64_t> DEEPEST{0};
// The host pipelines and targets of draws inside queries, by description
// (since the last report).
std::mutex INSIDE_LOCK;
std::map<std::string, uint64_t> INSIDE;

void fetch_max(std::atomic<uint64_t>& at, uint64_t v) {
    uint64_t now = at.load(std::memory_order_relaxed);
    while (now < v && !at.compare_exchange_weak(now, v, std::memory_order_relaxed)) {
    }
}
#endif

void count(size_t at, uint64_t n) {
#ifdef VICIOUS_DIAGNOSTICS
    C[at].fetch_add(n, std::memory_order_relaxed);
#else
    (void)at;
    (void)n;
#endif
}

// A query type's place among the counters of each kind: the four types,
// then the rest.
size_t type_place(uint32_t kind) {
    switch (kind) {
        case OCCLUSION:
        case BINARY_OCCLUSION:
        case TIMESTAMP:
        case PIPELINE_STATISTICS: return kind;
        default: return 4;
    }
}

struct Desc {
    uint32_t kind;
    uint32_t count;
    uint32_t nodes;
};

}  // namespace

// A heap's answers, one per query: the answer, then (diagnostics) a word
// that is not 0 from the recording of the query's End until the list that
// ended it has run. Held by the heap and by every host list whose steps
// name them, until it is reset.
struct Answers {
    std::unique_ptr<std::atomic<uint64_t>[]> words;
    explicit Answers(uint32_t count) : words(new std::atomic<uint64_t>[size_t(count) * 2]) {
        for (size_t i = 0; i < size_t(count); i++) {
            words[i * 2].store(OLD, std::memory_order_relaxed);
            words[i * 2 + 1].store(0, std::memory_order_relaxed);
        }
    }
    uintptr_t answer(uint32_t index) const { return reinterpret_cast<uintptr_t>(&words[size_t(index) * 2]); }
    std::atomic<uint64_t>& pending(uint32_t index) const { return words[size_t(index) * 2 + 1]; }
};

// A title query open on a host list.
struct Open {
    std::shared_ptr<Answers> answers;
    uint32_t index = 0;
    // The title's draws while it was open, and those that reached the
    // host.
    uint64_t draws = 0;
    uint64_t recorded = 0;
    // The host slots of its segments on this list whose steps are not
    // recorded yet (Queries::flush).
    std::vector<uint32_t> slots;
    // Begun on this list, its step from zero not recorded yet.
    bool fresh = true;
    uint32_t segments = 0;
    // It was begun in an earlier part of its title list (hand_over).
    bool cut = false;
    // A segment could not be had for it (no host slot).
    bool lost = false;
};

namespace {

struct Chunk {
    resource::Com<ID3D12QueryHeap> heap;
    resource::Com<ID3D12Resource> back;
    const uint64_t* data = nullptr;
};

struct Heap {
    Object object;
    Desc desc;
    std::shared_ptr<Answers> answers;
};

const void* const* heap_functions();

// Our query heap behind `self`, if it is one.
const Heap* heap_of(const void* self) {
    if (!self) return nullptr;
    // The title passes an object of ours; its table says which.
    if (static_cast<const Object*>(self)->functions != heap_functions()) return nullptr;
    return static_cast<const Heap*>(self);
}

// The occlusion heap behind `self` and query `index` in it, if the layer
// answers it (an occlusion heap, `index` in it).
const Heap* occlusion(const void* self, uint32_t index) {
    const Heap* heap = heap_of(self);
    if (!heap || heap->desc.kind != HEAP_OCCLUSION) return nullptr;
    if (index >= heap->desc.count) {
        count(C_BEYOND, 1);
        return nullptr;
    }
    return heap;
}

HRESULT heap_query(const void* self, const uint8_t* iid, const void** out) {
    return answer(QUERY_HEAP_KIND, iid, is(iid, HEAP_IIDS) ? self : nullptr, out);
}
uint32_t heap_release(const void* self) { return release_boxed<Heap>(self); }

// IUnknown 3, object 4, device child 1.
const void* const* heap_functions() {
    static const Table<24> table = [] {
        Table<24> t(QUERY_HEAP_KIND, true);
        t.set(0, &heap_query);
        t.set(2, &heap_release);
        return t;
    }();
    return table.slots;
}

// A chunk of host slots: an occlusion heap and a mapped read-back buffer.
std::optional<Chunk> chunk() {
    ID3D12Device* device = resource::host_device();
    if (!device) return std::nullopt;
    Chunk c;
    D3D12_HEAP_PROPERTIES readback{};
    readback.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = uint64_t(CHUNK) * 8;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    D3D12_QUERY_HEAP_DESC heap_desc{};
    heap_desc.Type = D3D12_QUERY_HEAP_TYPE_OCCLUSION;
    heap_desc.Count = CHUNK;
    // A read-back buffer stays mapped (it is read only after the lists
    // that resolve into it have run).
    HRESULT hr = device->CreateQueryHeap(&heap_desc, IID_PPV_ARGS(c.heap.put()));
    if (SUCCEEDED(hr))
        hr = device->CreateCommittedResource(&readback, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST,
                                             nullptr, IID_PPV_ARGS(c.back.put()));
    void* data = nullptr;
    if (SUCCEEDED(hr)) hr = c.back->Map(0, nullptr, &data);
    if (FAILED(hr)) {
        static std::once_flag once;
        std::call_once(once, [&] {
            logf(Level::Warn, TARGET,
                 "occlusion queries: no host query heap, the title's queries answer a million samples error={:#x}",
                 uint32_t(hr));
        });
        return std::nullopt;
    }
    count(C_CHUNKS, 1);
    vicious_gpu_hostmem_committed(10, &readback, c.back.get());  // Pool::ReadBack
    resource::name_host(c.back.get(), [] { return std::string("host occlusion query results"); });
    c.data = static_cast<const uint64_t*>(data);
    return c;
}

}  // namespace

struct Queries {
    // Host query heaps and their mapped read-back buffers, kept over
    // resets.
    std::vector<Chunk> chunks;
    // Slots taken since the reset, from the first chunk's first on.
    uint32_t used = 0;
    // The title queries open on the list.
    std::vector<Open> open;
    // The host slot of the segment open now.
    std::optional<uint32_t> segment;
    // Answers the list's steps name, each once.
    std::vector<std::shared_ptr<Answers>> held;

    void hold(const std::shared_ptr<Answers>& answers) {
        if (std::find(held.begin(), held.end(), answers) == held.end()) held.push_back(answers);
    }

    // The steps that give query `o` its count on this list, done when the
    // list has run: from zero if it was begun here, then each segment's
    // count added. Recorded when it ends or goes on in the next part, not
    // at each segment: a query the title never ends on the list (the
    // per-item queries of a context whose +0xC is not 1) gets only the old
    // answer at the close.
    void flush(const HostList& list, Open& o) {
        uint64_t at = o.answers->answer(o.index);
        if (std::exchange(o.fresh, false)) list.defer_write(at, written(WrittenKind::Own, 0), 8);
        for (uint32_t slot : o.slots) {
            const Chunk& c = chunks[slot / CHUNK];
            uint64_t from = reinterpret_cast<uint64_t>(c.data + (slot % CHUNK));
            list.defer_write(at, written(WrittenKind::Add, from), 8);
        }
        o.slots.clear();
    }

    // Ends the open segment, if any: its count goes to every open query.
    void end_segment(const HostList& list) {
        if (!segment) return;
        uint32_t slot = *segment;
        segment.reset();
        const Chunk& c = chunks[slot / CHUNK];
        // An open list; our heap, the slot begun on it.
        list.list->EndQuery(c.heap.get(), D3D12_QUERY_TYPE_OCCLUSION, slot % CHUNK);
        for (Open& q : open) {
            q.segments++;
            q.slots.push_back(slot);
        }
    }

    // Begins a segment for the open queries, if there are any.
    void begin_segment(const HostList& list) {
        if (open.empty()) return;
        uint32_t slot = used;
        if (size_t(slot / CHUNK) >= chunks.size()) {
            std::optional<Chunk> c = chunk();
            if (!c) {
                for (Open& q : open) q.lost = true;
                return;
            }
            chunks.push_back(std::move(*c));
        }
        used++;
#ifdef VICIOUS_DIAGNOSTICS
        count(C_SEGMENTS, 1);
        fetch_max(SLOTS_MOST, used);
#endif
        const Chunk& c = chunks[slot / CHUNK];
        // An open list and our heap; no other host occlusion query is
        // active on it.
        list.list->BeginQuery(c.heap.get(), D3D12_QUERY_TYPE_OCCLUSION, slot % CHUNK);
        segment = slot;
    }
};

namespace {

// A host list's occlusion queries (`host::HostList::queries`).
struct Recorded : OnList {
    std::mutex lock;
    Queries state;
};
Recorded& of(const HostList& list) { return *static_cast<Recorded*>(list.queries); }
// The same, written to by the caller: the list's reset empties them.
Recorded& touch(const HostList& list) {
    list.queries->touched.store(true, std::memory_order_relaxed);
    return of(list);
}

// Query `q`, no longer open on `list`, is answered: the old answer if the
// host could not count it.
void finish(const HostList& list, const Open& q) {
#ifdef VICIOUS_DIAGNOSTICS
    if (q.segments > 1) count(C_SPLIT, 1);
    if (q.cut) count(C_CUT, 1);
    if (q.recorded < q.draws) count(C_SOME_DROPPED, 1);
#endif
    std::optional<size_t> why;
    if (q.lost)
        why = C_NO_SLOT;
    else if (q.draws > 0 && q.recorded == 0)
        why = C_NONE_DRAWN;
    if (why) {
        count(*why, 1);
        list.defer_write(q.answers->answer(q.index), written(WrittenKind::Own, OLD), 8);
    }
}

}  // namespace

// Device method.
HRESULT query_create(const void*, const void* desc_in, const uint8_t* iid, const void** out) {
    // The title passes a description (null is tolerated).
    if (!desc_in) return E_INVALIDARG;
    Desc desc;
    std::memcpy(&desc, desc_in, sizeof desc);
    logf(Level::Debug, TARGET, "query heap: created desc=Desc {{ kind: {}, count: {}, nodes: {} }}", desc.kind,
         desc.count, desc.nodes);
    auto* heap = new Heap{};
    heap->object.functions = heap_functions();
    heap->desc = desc;
    heap->answers = std::make_shared<Answers>(desc.count);
    return hand_out(QUERY_HEAP_KIND, heap, iid, HEAP_IIDS, out);
}

std::optional<std::pair<std::shared_ptr<Answers>, std::vector<uintptr_t>>> query_resolved(const void* self,
                                                                                         uint32_t kind, uint32_t first,
                                                                                         uint32_t n) {
    count(C_RESOLVES + type_place(kind), 1);
    count(C_RESOLVED + type_place(kind), n);
    if (kind != OCCLUSION) return std::nullopt;
    const Heap* heap = heap_of(self);
    if (!heap || heap->desc.kind != HEAP_OCCLUSION) return std::nullopt;
    uint32_t end = first + n < first ? UINT32_MAX : first + n;
    uint32_t inside = std::min(end, heap->desc.count);
    count(C_RESOLVED_BEYOND, uint64_t(end - std::max(inside, first)));
    std::vector<uintptr_t> at;
    for (uint32_t i = first; i < inside; i++) at.push_back(heap->answers->answer(i));
    return std::make_pair(heap->answers, std::move(at));
}

// The answer at `at` (one of Answers), as the resolving list's landing
// stores it into the title's buffer (`queue::Written::Answer`);
// counted by value (diagnostics).
uint64_t query_landed(uintptr_t at) {
    // An answer of a heap the resolving list holds.
    uint64_t value = reinterpret_cast<const std::atomic<uint64_t>*>(at)->load(std::memory_order_relaxed);
#ifdef VICIOUS_DIAGNOSTICS
    // The answer's pending word follows it.
    uint64_t pending = reinterpret_cast<const std::atomic<uint64_t>*>(at + 8)->load(std::memory_order_relaxed);
    if (pending != 0) count(C_LATE, 1);
    size_t band = value == 0 ? 0 : value <= 16 ? 1 : value <= 1023 ? 2 : 3;
    count(C_BANDS + band, 1);
#endif
    return value;
}

OnList* query_on_list_new() { return new Recorded(); }
void query_on_list_drop(OnList* q) { delete static_cast<Recorded*>(q); }

// The list's steps name `answers` (a resolve's): held until its reset.
void query_hold(const HostList& list, std::shared_ptr<Answers> answers) {
    if (!list.queries) return;
    Recorded& r = touch(list);
    std::lock_guard g(r.lock);
    r.state.hold(answers);
}

// The title's `BeginQuery(heap, kind, index)` on host list `list`.
void query_begin(const HostList& list, const void* heap_in, uint32_t kind, uint32_t index) {
    count(C_BEGINS + type_place(kind), 1);
    if (kind != OCCLUSION || !list.queries) return;
    const Heap* heap = occlusion(heap_in, index);
    if (!heap) return;
    std::lock_guard g(touch(list).lock);
    Queries& q = of(list).state;
    q.hold(heap->answers);
    q.end_segment(list);
    // Begun again while open: what it counted so far is not its answer.
    auto again = std::find_if(q.open.begin(), q.open.end(),
                              [&](const Open& o) { return o.answers == heap->answers && o.index == index; });
    if (again != q.open.end()) {
        q.open.erase(again);
        count(C_TWICE, 1);
    }
    if (q.open.size() >= OPEN_MOST) {
        count(C_FULL, 1);
        list.defer_write(heap->answers->answer(index), written(WrittenKind::Own, OLD), 8);
        q.begin_segment(list);
        return;
    }
#ifdef VICIOUS_DIAGNOSTICS
    if (!q.open.empty()) {
        count(C_NESTED, 1);
        fetch_max(DEEPEST, q.open.size() + 1);
    }
#endif
    Open o;
    o.answers = heap->answers;
    o.index = index;
    q.open.push_back(std::move(o));
    q.begin_segment(list);
    list.queries->open.store(true, std::memory_order_relaxed);
}

// The title's `EndQuery(heap, kind, index)` on host list `list`.
void query_end(const HostList& list, const void* heap_in, uint32_t kind, uint32_t index) {
    count(C_ENDS + type_place(kind), 1);
    if (kind != OCCLUSION || !list.queries) return;
    const Heap* heap = occlusion(heap_in, index);
    if (!heap) return;
    {
        std::lock_guard g(touch(list).lock);
        Queries& q = of(list).state;
        q.hold(heap->answers);
        auto at = std::find_if(q.open.begin(), q.open.end(),
                               [&](const Open& o) { return o.answers == heap->answers && o.index == index; });
        if (at == q.open.end()) {
            // Begun on another list, or not at all: not counted here.
            count(C_UNBEGUN, 1);
            list.defer_write(heap->answers->answer(index), written(WrittenKind::Own, OLD), 8);
        } else {
            q.end_segment(list);
            // (end_segment added a slot to every open query, this one too.)
            auto again = std::find_if(q.open.begin(), q.open.end(),
                                      [&](const Open& o) { return o.answers == heap->answers && o.index == index; });
            Open o = std::move(*again);
            q.open.erase(again);
            q.flush(list, o);
            finish(list, o);
            q.begin_segment(list);
        }
        list.queries->open.store(!q.open.empty(), std::memory_order_relaxed);
    }
#ifdef VICIOUS_DIAGNOSTICS
    heap->answers->pending(index).store(1, std::memory_order_relaxed);
    list.defer_write(reinterpret_cast<uint64_t>(&heap->answers->pending(index)), written(WrittenKind::Own, 0), 8);
#endif
}

// A title draw on `list` (`ran`: recorded on the host), with title queries
// open there: they note it. `what` describes the host pipeline and targets
// it drew with (diagnostics).
void query_drawn(const HostList& list, bool ran, const std::function<std::string()>& what) {
    if (!query_open(list)) return;
    {
        std::lock_guard g(of(list).lock);
        Queries& q = of(list).state;
        if (q.open.empty()) return;
        for (Open& o : q.open) {
            o.draws++;
            o.recorded += ran ? 1 : 0;
        }
    }
#ifdef VICIOUS_DIAGNOSTICS
    count(C_DRAWS, 1);
    if (!ran) count(C_DRAWS_DROPPED, 1);
    std::string text = what ? what() : std::string();
    std::lock_guard g(INSIDE_LOCK);
    INSIDE[text]++;
#else
    (void)what;
#endif
}

// Records `work`, a draw of the layer's own, into `list` outside the
// title's queries: the open segment ends before it and another begins
// after, so no query counts its samples.
void query_outside(const HostList& list, const std::function<void()>& work) {
    if (!query_open(list)) {
        work();
        return;
    }
    {
        std::lock_guard g(of(list).lock);
        of(list).state.end_segment(list);
    }
    work();
    std::lock_guard g(of(list).lock);
    of(list).state.begin_segment(list);
}

// `list` is closed where its title list waits for a memory value (the list module's
// `cut`): the open segment ends there, and the open queries go on in the next
// part (query_take_over).
std::vector<Open> query_hand_over(const HostList& list) {
    if (!list.queries) return {};
    std::lock_guard g(of(list).lock);
    Queries& q = of(list).state;
    q.end_segment(list);
    list.queries->open.store(false, std::memory_order_relaxed);
    std::vector<Open> open = std::exchange(q.open, {});
    for (Open& o : open) {
        q.flush(list, o);
        o.cut = true;
    }
    return open;
}

// The queries `open` of the part before `list` go on in it.
void query_take_over(const HostList& list, std::vector<Open> open) {
    if (open.empty() || !list.queries) return;
    std::lock_guard g(touch(list).lock);
    Queries& q = of(list).state;
    for (const Open& o : open) q.hold(o.answers);
    q.open = std::move(open);
    q.begin_segment(list);
    list.queries->open.store(true, std::memory_order_relaxed);
}

// Before `list` closes: its open segment ends, queries still open get the
// old answer, and the counts are resolved into the chunks' buffers.
void query_close(const HostList& list) {
    if (!list.queries || !list.queries->touched.load(std::memory_order_relaxed)) return;
    std::lock_guard g(of(list).lock);
    Queries& q = of(list).state;
    if (q.used == 0 && q.open.empty()) return;
    q.end_segment(list);
    list.queries->open.store(false, std::memory_order_relaxed);
    for (const Open& o : std::exchange(q.open, {})) {
        count(C_OPEN_AT_CLOSE, 1);
        list.defer_write(o.answers->answer(o.index), written(WrittenKind::Own, OLD), 8);
    }
    uint32_t used = q.used;
    for (size_t i = 0; i < q.chunks.size(); i++) {
        uint32_t from = uint32_t(i) * CHUNK;
        if (from >= used) break;
        // An open list; our heap and read-back buffer, the slots begun and
        // ended on this list.
        list.list->ResolveQueryData(q.chunks[i].heap.get(), D3D12_QUERY_TYPE_OCCLUSION, 0,
                                    std::min(used - from, CHUNK), q.chunks[i].back.get(), 0);
    }
}

// `list` is reset: its slots are free, the answers it held let go.
void query_reset(const HostList& list) {
    if (!list.queries || !list.queries->touched.load(std::memory_order_relaxed)) return;
    list.queries->touched.store(false, std::memory_order_relaxed);
    std::lock_guard g(of(list).lock);
    Queries& q = of(list).state;
    q.used = 0;
    q.segment.reset();
    q.open.clear();
    q.held.clear();
    list.queries->open.store(false, std::memory_order_relaxed);
}

// The report's line (diagnostics).
void query_report(double frames) {
#ifdef VICIOUS_DIAGNOSTICS
    std::array<uint64_t, COUNTERS> c{};
    for (size_t i = 0; i < COUNTERS; i++) c[i] = C[i].exchange(0, std::memory_order_relaxed);
    auto per = [&](size_t i) { return double(c[i]) / frames; };
    auto types = [&](size_t from) {
        return std::format("occlusion {:.1f}, binary {:.1f}, timestamp {:.1f}, statistics {:.1f}, other {:.1f}", per(from),
                           per(from + 1), per(from + 2), per(from + 3), per(from + 4));
    };
    std::vector<std::pair<std::string, uint64_t>> inside;
    {
        std::lock_guard g(INSIDE_LOCK);
        inside.assign(INSIDE.begin(), INSIDE.end());
        INSIDE.clear();
    }
    std::stable_sort(inside.begin(), inside.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    std::string shown;
    for (size_t i = 0; i < inside.size() && i < 6; i++) {
        if (i) shown += ", ";
        shown += std::format("{:.1f} [{}]", double(inside[i].second) / frames, inside[i].first);
    }
    if (shown.empty()) shown = "none";
    logf(Level::Debug, TARGET,
         "  occlusion queries on the host, per frame: begins {}; ends {}; resolves {} of queries {}; outside the "
         "heap's count: begun or ended {:.1f}, resolved {:.1f}; nesting: begins with another open {:.1f}, deepest {}; "
         "segments {:.1f}; queries in more than one segment {:.1f}, spanning a cut {:.1f}; not counted (old answer): "
         "open at a host list's close {:.1f}, ended without a begin on the list {:.1f}, no title draw reached the host "
         "{:.1f}, no host slot {:.1f}, open set full {:.1f}, begun again while open {:.1f}; queries with some draws "
         "dropped {:.1f}; answers stored by value: 0 {:.1f}, 1-16 {:.1f}, 17-1023 {:.1f}, 1024 or more {:.1f}, with the "
         "ending list not landed {:.1f}; host slots at most {} a list, chunks made {:.1f}; draws inside {:.1f} (dropped "
         "{:.1f}), by host pipeline: {}",
         types(C_BEGINS), types(C_ENDS), types(C_RESOLVES), types(C_RESOLVED), per(C_BEYOND), per(C_RESOLVED_BEYOND),
         per(C_NESTED), DEEPEST.exchange(0, std::memory_order_relaxed), per(C_SEGMENTS), per(C_SPLIT), per(C_CUT),
         per(C_OPEN_AT_CLOSE), per(C_UNBEGUN), per(C_NONE_DRAWN), per(C_NO_SLOT), per(C_FULL), per(C_TWICE),
         per(C_SOME_DROPPED), per(C_BANDS), per(C_BANDS + 1), per(C_BANDS + 2), per(C_BANDS + 3), per(C_LATE),
         SLOTS_MOST.exchange(0, std::memory_order_relaxed), per(C_CHUNKS), per(C_DRAWS), per(C_DRAWS_DROPPED), shown);
#else
    (void)frames;
#endif
}

}  // namespace vicious::gpu::commands

using namespace vicious::gpu::commands;

namespace {

HostList host_of_list(const vicious_gpu_host_list* list) { return HostList::of(list); }

// A heap's answers, held by a handle (`query::Answers`).
using AnswersBox = std::shared_ptr<Answers>;
// The queries a cut hands over (`query::Handed`).
using OpenBox = std::vector<Open>;

}  // namespace

// ---- the C exports (`query`) ----

extern "C" {

int32_t vicious_gpu_query_create(const void* device, const void* desc, const uint8_t* iid, const void** out) {
    return query_create(device, desc, iid, out);
}

// The open queries (boxed, the caller's), or null for none.
void* vicious_gpu_query_hand_over(const vicious_gpu_host_list* list) {
    OpenBox open = query_hand_over(host_of_list(list));
    if (open.empty()) return nullptr;
    return new OpenBox(std::move(open));
}

// `open` (from vicious_gpu_query_hand_over; taken) goes on in `list`.
void vicious_gpu_query_take_over(const vicious_gpu_host_list* list, void* open) {
    std::unique_ptr<OpenBox> o(static_cast<OpenBox*>(open));
    if (o) query_take_over(host_of_list(list), std::move(*o));
}

void vicious_gpu_query_handed_drop(void* open) { delete static_cast<OpenBox*>(open); }

uint64_t vicious_gpu_query_landed(size_t at) { return query_landed(at); }
void vicious_gpu_query_report(double frames) { query_report(frames); }

}  // extern "C"

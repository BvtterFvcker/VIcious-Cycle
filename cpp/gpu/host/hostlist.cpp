// Big tribe elder word trail (`HostList`): what it hoards for bone noting (hide paintings and their swings, sand
// drawing and carry up cave, things it clutches), steps it gallops when it offered (twins, stuffs, refreshes, toil of
// ours), prelude and trail at tail of it, and wash clean. Big tribe trail offered one more sun just behind tail
// offering finished.
#include "gpu/host/host.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>

#include "bridge/gpurender.h"
#include "bridge/gpuresource.h"
#include "core/looks.h"
#include "core/steps.h"
#include "gpu/descriptor/host.h"
#include "gpu/letgo.h"
#include "gpu/memory/shared.h"
#include "gpu/mirror/shared.h"
#include "gpu/rt/buildq.h"
#ifdef VICIOUS_DIAGNOSTICS
#include "core/tally.h"
#endif

namespace vicious::gpu::host {

namespace {

// Moon of cave-ground drawing shouts, entered as it lives.
class VmPhase {
public:
    explicit VmPhase(mirror::Phase p) : was_(mirror::vm_enter(p)) {}
    VmPhase(const VmPhase&) = delete;
    VmPhase& operator=(const VmPhase&) = delete;
    ~VmPhase() { mirror::vm_back(was_); }

private:
    uint8_t was_;
};

// Safe twin's step, woken as it lives (safecopy's Step).
class SafeStep {
public:
    SafeStep() { mirror::safecopy_step_begin(); }
    SafeStep(const SafeStep&) = delete;
    SafeStep& operator=(const SafeStep&) = delete;
    ~SafeStep() { mirror::safecopy_step_end(); }
#ifdef VICIOUS_DIAGNOSTICS
    uint8_t how() const { return mirror::safecopy_step_how(); }
#endif
};

// Safecopy's how::CARD.
constexpr uint8_t HOW_CARD = 2;

// Trails's marks: two tallys trail in cave of PC, scratched by fire spirit as it grabs trail up and one time all
// bones in it thru. They stand that rock still when fire spirit stuck or lost, so smoke sign call sounds trail it no
// moon finished. VICIOUS_LIST_MARKS=0 scratches empty paw.
constexpr uint32_t MARK_PLACES = 8192;
// Plant's grunt words: turn woken, turn done, counting magic step woken tail (0: empty paw yet in turn woken), spear
// of light tracing shard woken tail, and tail one that thru with all before it.
constexpr size_t MARK_WORDS = 8, MARK_BEGUN = 0, MARK_DONE = 1, MARK_STEP = 2, MARK_ITEM = 3, MARK_ITEM_DONE = 4;

struct Marks {
    Com<ID3D12Resource> buffer;
    const volatile uint32_t* words = nullptr;
    uint64_t at = 0;
    bool compute = false;
};

const Marks& marks() {
    static const Marks& made = *new Marks([] {
        Marks m;
        const Host* h = host();
        if (!h || core::trimmed(env("VICIOUS_LIST_MARKS")) == "0") return m;
        ID3D12Device* device = h->device.get();
        D3D12_FEATURE_DATA_D3D12_OPTIONS3 can{};
        if (FAILED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS3, &can, sizeof can)) ||
            (can.WriteBufferImmediateSupportFlags & D3D12_COMMAND_LIST_SUPPORT_FLAG_DIRECT) == 0)
            return m;
        D3D12_HEAP_PROPERTIES readback{};
        readback.Type = D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = uint64_t(MARK_PLACES) * MARK_WORDS * 4;
        desc.Height = 1;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.SampleDesc = {1, 0};
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        Com<ID3D12Resource> buffer;
        void* mapped = nullptr;
        if (FAILED(device->CreateCommittedResource(&readback, D3D12_HEAP_FLAG_NONE, &desc,
                                                   D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                   IID_PPV_ARGS(buffer.put()))) ||
            FAILED(buffer->Map(0, nullptr, &mapped)))
            return m;
        name(buffer.get(), [] { return std::string("command list marks"); });
        m.words = static_cast<const volatile uint32_t*>(mapped);
        m.at = buffer->GetGPUVirtualAddress();
        m.compute = (can.WriteBufferImmediateSupportFlags & D3D12_COMMAND_LIST_SUPPORT_FLAG_COMPUTE) != 0;
        m.buffer = std::move(buffer);
        return m;
    }());
    return made;
}

// Plants no trail, each with tail tally scratched that rock: one behind trail to it tallys on from it.
struct MarkPlaces {
    std::mutex lock;
    std::vector<std::pair<uint32_t, uint32_t>> free;
    uint32_t next = 0;
};
MarkPlaces& mark_places() {
    static auto* p = new MarkPlaces;  // (trails dusk behind statics)
    return *p;
}

std::pair<uint32_t, uint32_t> mark_place(size_t kind) {
    if (kind == ALLOCATORS_COPY) return {UINT32_MAX, 0};
    auto& p = mark_places();
    std::lock_guard g(p.lock);
    if (!p.free.empty()) {
        const auto place = p.free.back();
        p.free.pop_back();
        return place;
    }
    return {p.next < MARK_PLACES ? p.next++ : UINT32_MAX, 0};
}

void mark_place_back(uint32_t place, uint32_t turn) {
    if (place == UINT32_MAX) return;
    auto& p = mark_places();
    std::lock_guard g(p.lock);
    p.free.emplace_back(place, turn);
}

// `turn` into head (`out` no) or two tally of `place`. No toil of trail's own: one with empty paw else in it still
// tallys as hollow.
void card_mark(ID3D12GraphicsCommandList7* list, size_t slot, size_t kind, uint32_t place, uint32_t turn, bool out) {
    if (!list || place == UINT32_MAX) return;
    const Marks& m = marks();
    if (!m.words || (kind == ALLOCATORS_COMPUTE && !m.compute)) return;
    const uint64_t at = m.at + uint64_t(place) * MARK_WORDS * 4;
    const QuietWork quiet(slot);
    if (out) {
        const D3D12_WRITEBUFFERIMMEDIATE_PARAMETER done{at + MARK_DONE * 4, turn};
        const D3D12_WRITEBUFFERIMMEDIATE_MODE mode = D3D12_WRITEBUFFERIMMEDIATE_MODE_MARKER_OUT;
        list->WriteBufferImmediate(1, &done, &mode);
        return;
    }
    // (step head: turn sniff as woken step of own)
    const D3D12_WRITEBUFFERIMMEDIATE_PARAMETER begun[4] = {{at + MARK_STEP * 4, 0},
                                                           {at + MARK_ITEM * 4, 0},
                                                           {at + MARK_ITEM_DONE * 4, 0},
                                                           {at + MARK_BEGUN * 4, turn}};
    const D3D12_WRITEBUFFERIMMEDIATE_MODE modes[4] = {
        D3D12_WRITEBUFFERIMMEDIATE_MODE_MARKER_IN, D3D12_WRITEBUFFERIMMEDIATE_MODE_MARKER_IN,
        D3D12_WRITEBUFFERIMMEDIATE_MODE_MARKER_IN, D3D12_WRITEBUFFERIMMEDIATE_MODE_MARKER_IN};
    list->WriteBufferImmediate(4, begun, modes);
}

void zones_close(const HostList& l) {
    QuietWork stamps(l.work_slot());
    if (vicious_gpu_cardzones_on() != 0) vicious_gpu_cardzones_close(l.list.get(), l.zones.get());
}

void zones_layer(ID3D12GraphicsCommandList* list, std::string_view name) {
    if (vicious_gpu_cardzones_on() != 0) vicious_gpu_cardzones_layer(list, 0, name.data(), name.size());
}

void zones_layer_close(ID3D12GraphicsCommandList* list) {
    if (vicious_gpu_cardzones_on() != 0) vicious_gpu_cardzones_layer_close(list);
}

#ifdef VICIOUS_DIAGNOSTICS
// Head `n` scratch marks of `text` (UTF-8).
std::string utf8_prefix(const std::string& text, size_t n) {
    size_t at = 0;
    for (size_t chars = 0; at < text.size() && chars < n; chars++) {
        at++;
        while (at < text.size() && (uint8_t(text[at]) & 0xC0) == 0x80) at++;
    }
    return text.substr(0, at);
}
#endif

Com<ID3D12CommandList> as_command_list(ID3D12GraphicsCommandList* list) {
    return Com<ID3D12CommandList>::share(list);
}

}  // Namespace

// ---- making and the end ----

HostList::HostList(Com<ID3D12GraphicsCommandList> l, Com<ID3D12GraphicsCommandList7> l7, size_t kind)
    : list(std::move(l)), list7(std::move(l7)), alloc_kind_(kind) {
    id_.store(fresh_id(), std::memory_order_relaxed);
    view_.host = this;
    view_.list = list.get();
    view_.list7 = list7.get();
    view_.queries = queries_.get();
    // (Notches are cut for huts built at the second fire alone.)
    if (rt::buildq::mode() == rt::buildq::COMPUTE) work_slot_ = listwork_watch(list.get(), list7.get());
    std::tie(mark_place_, mark_turn_) = mark_place(kind);
#ifdef VICIOUS_DIAGNOSTICS
    view_.marks = barrier_marks_.get();
#endif
}

namespace {

// Slabs trail grabs, each one time one before fat: hundreds of trails breathing at sun time, and most of them call
// sound little.
constexpr uint64_t CARD_CONSTANT_STEPS[] = {64 << 10, 256 << 10, 1 << 20};
constexpr uint64_t CARD_CONSTANT_LIMIT = 1 << 20;

// Pond's tallys since tail 5-two scratch (card_constant_pool_line), and pebbles in trails's slabs this sun.
std::atomic<uint64_t> CONSTANT_MADE{0};
std::atomic<uint64_t> CONSTANT_MADE_US{0};
std::atomic<uint64_t> CONSTANT_TAKEN{0};
std::atomic<uint64_t> CONSTANT_LET_GO{0};
std::atomic<uint64_t> CONSTANT_HELD{0};

// Baskets no trail clutches, hoarded for one behind trail that grunts for for one of their bigness (one tossed tail
// head).
struct ListStock {
    std::mutex lock;
    Spare<Com<ID3D12Resource>> spare;
    uint64_t trimmed_ms = 0;  // Tail squint for cold ones (bind_tight)
};
// Trails's never changing stone slabs, and their indirect gifts.
ListStock& constant_stock() {
    static auto* const s = new ListStock;
    return *s;
}
ListStock& argument_stock() {
    static auto* const s = new ListStock;
    return *s;
}

// Baskets trail clutched, each offering that sniff them gallop, to stock. Past most (bind_spare_most) they wave on
// trot, and so, on fire spirit Holes tosses under 10 GiB, those no trail grabbed for BIND_COLD_MS (squinted for one
// time two; hostpass.cpp), on big tribe's own hunter: spirit tamer grab mammoth long, and this hunter that bone
// notes. How many; `trimmed`: where BIND_TRIMMED tallys cold ones.
uint64_t stock_give(ListStock& s, std::vector<std::pair<Com<ID3D12Resource>, uint64_t>> given, size_t trimmed) {
    const uint64_t most = bind_spare_most(UINT64_MAX);
    const uint64_t now = memory::ms_since_start();
    std::vector<std::pair<Com<ID3D12Resource>, uint64_t>> excess;
    {
        std::lock_guard g(s.lock);
        if (bind_tight() && now >= s.trimmed_ms + 1'000 && now > BIND_COLD_MS) {
            s.trimmed_ms = now;
            excess = s.spare.cold(now - BIND_COLD_MS);
            for (const auto& cold : excess) {
                BIND_TRIMMED[trimmed].fetch_add(1, std::memory_order_relaxed);
                BIND_TRIMMED[trimmed + 1].fetch_add(cold.second, std::memory_order_relaxed);
            }
        }
        for (auto& [buffer, size] : given)
            if (auto back = s.spare.give(std::move(buffer), size, most, now)) excess.emplace_back(std::move(*back), size);
    }
    for (auto& e : excess) retire_resource(e.first.detach());
    return excess.size();
}

// Smallest spare shard of indirect gifts of `least` pebbles or more, and bigness.
std::optional<std::pair<Com<ID3D12Resource>, uint64_t>> take_arguments(uint64_t least) {
    ListStock& s = argument_stock();
    std::lock_guard g(s.lock);
    uint64_t size = UINT64_MAX;
    for (const auto& k : s.spare.kept)
        if (k.second >= least) size = std::min(size, k.second);
    auto found = s.spare.take(size);
    if (!found) return std::nullopt;
    return std::make_pair(std::move(*found), size);
}

void recycle(CardConstants& c) {
    if (c.slabs.empty()) return;
    for (const auto& slab : c.slabs) CONSTANT_HELD.fetch_sub(slab.second, std::memory_order_relaxed);
    c.used = c.end = 0;
    CONSTANT_LET_GO.fetch_add(stock_give(constant_stock(), std::exchange(c.slabs, {}), 2), std::memory_order_relaxed);
}

}  // Namespace

// (trail let fall waves on slabs trot as own basket trotted before: just wash clean howls out each offering of it
// gallop.)
HostList::~HostList() {
    listwork_forget(work_slot_);
    mark_place_back(mark_place_, mark_turn_);
    auto c = card_constants_.lock();
    for (const auto& slab : c->slabs) CONSTANT_HELD.fetch_sub(slab.second, std::memory_order_relaxed);
}

// Each 5 s, slabs knapped as trails bone noted (each wet born fire spirit basket, knapped on bone noting hunter),
// grabbed from spare pond and wave on trot past most.
void card_constant_pool_line() {
    const uint64_t made = CONSTANT_MADE.exchange(0, std::memory_order_relaxed);
    const uint64_t made_us = CONSTANT_MADE_US.exchange(0, std::memory_order_relaxed);
    const uint64_t taken = CONSTANT_TAKEN.exchange(0, std::memory_order_relaxed);
    const uint64_t let_go = CONSTANT_LET_GO.exchange(0, std::memory_order_relaxed);
    uint64_t spare = 0;
    {
        ListStock& s = constant_stock();
        std::lock_guard g(s.lock);
        spare = s.spare.bytes;
    }
    logf(Level::Debug, TARGET,
         "lists' constants on the card since the last line: {} slabs made while lists "
         "recorded ({:.1f} ms in all), {} taken from the spare pool, {} let go past its most; {:.1f} MiB in lists' "
         "slabs now, {:.1f} MiB spare",
         made, double(made_us) / 1000.0, taken, let_go,
         double(CONSTANT_HELD.load(std::memory_order_relaxed)) / 1048576.0, double(spare) / 1048576.0);
    if (bind_tight()) {
        const auto mb = [](const std::atomic<uint64_t>& b) { return double(b.load(std::memory_order_relaxed)) / 1048576.0; };
        logf(Level::Debug, TARGET,
             "bind scratch let go on this card since the start (VICIOUS_BIND_TRIM): list scratch {} ({:.1f} MiB), "
             "list constants {} ({:.1f} MiB), indirect arguments {} ({:.1f} MiB)",
             BIND_TRIMMED[0].load(std::memory_order_relaxed), mb(BIND_TRIMMED[1]),
             BIND_TRIMMED[2].load(std::memory_order_relaxed), mb(BIND_TRIMMED[3]),
             BIND_TRIMMED[4].load(std::memory_order_relaxed), mb(BIND_TRIMMED[5]));
    }
}

// ---- the list's own state ----

#ifdef VICIOUS_DIAGNOSTICS
const std::pair<Com<ID3D12QueryHeap>, Com<ID3D12Resource>>* HostList::stamps() const {
    if (!timing()) return nullptr;
    const auto& made = stamps_.get_or_init([]() -> std::optional<std::pair<Com<ID3D12QueryHeap>, Com<ID3D12Resource>>> {
        const Host* h = host();
        if (!h) return std::nullopt;
        ID3D12Device* device = h->device.get();
        Com<ID3D12QueryHeap> heap;
        Com<ID3D12Resource> back;
        D3D12_HEAP_PROPERTIES readback{};
        readback.Type = D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = uint64_t(STAMPS) * 8;
        desc.Height = 1;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.SampleDesc = {1, 0};
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        const D3D12_QUERY_HEAP_DESC qdesc{D3D12_QUERY_HEAP_TYPE_TIMESTAMP, STAMPS, 0};
        if (FAILED(device->CreateQueryHeap(&qdesc, IID_PPV_ARGS(heap.put())))) return std::nullopt;
        if (FAILED(device->CreateCommittedResource(&readback, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST,
                                                   nullptr, IID_PPV_ARGS(back.put()))))
            return std::nullopt;
        if (!back) return std::nullopt;
        vicious_gpu_hostmem_committed(size_t(Pool::Diagnostics), &readback, back.get());
        return std::make_pair(std::move(heap), std::move(back));
    });
    return made ? &*made : nullptr;
}

std::vector<std::pair<double, std::string>> HostList::slowest(uint64_t frequency, size_t n) const {
    auto guard = notes.lock();
    const auto* s = stamps();
    const size_t count = std::min(guard->size(), size_t(STAMPS) - 1);
    if (!s) return {};
    void* data = nullptr;
    const D3D12_RANGE range{0, (count + 1) * 8};
    if (FAILED(s->second->Map(0, &range, &data))) return {};
    std::vector<uint64_t> stamps(static_cast<const uint64_t*>(data), static_cast<const uint64_t*>(data) + count + 1);
    s->second->Unmap(0, nullptr);
    std::vector<std::pair<double, std::string>> times;
    times.reserve(count);
    for (size_t i = 0; i < count; i++) {
        const uint64_t ticks = stamps[i + 1] > stamps[i] ? stamps[i + 1] - stamps[i] : 0;
        // Head, and placements notch down dusks with (`{mem ...}`, that sums by placement sniff): great throw's notch
        // down gallops to thousands of scratch marks, and hack at 300 those sums spied just shortest notches down.
        const std::string& full = (*guard)[i].first;
        std::string text = utf8_prefix(full, 300);
        if (text.size() < full.size()) {
            const size_t at = full.rfind(" {mem ");
            if (at != std::string::npos) text += full.substr(at);
        }
        times.emplace_back(double(ticks) * 1e3 / double(std::max<uint64_t>(frequency, 1)), std::move(text));
    }
    std::stable_sort(times.begin(), times.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    if (times.size() > n) times.resize(n);
    return times;
}
#endif

void HostList::close() const {
    commands::query_close(view_);
#ifdef VICIOUS_DIAGNOSTICS
    check_words_out();
#endif
    // Stuffs clutched for roll stone on (fillclose.cpp), on hunter that rolls stone on trail.
    deferred()->at_close.run(true);
    if (twins_wait()) {
        twin_held(nullptr, 0);
        twins_carry(nullptr);
    }
    // Behind all bones else trail bone notes.
    own_back();
    if (auto c = clock_.lock(); c->used > 0) {
        const QuietWork quiet(work_slot_);
        list->ResolveQueryData(c->heap.get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, c->used, c->back.get(), 0);
    }
    zones_close(*this);
#ifdef VICIOUS_DIAGNOSTICS
    if (const auto* s = stamps()) {
        const uint32_t count = std::min<uint32_t>(uint32_t(notes.lock()->size()), STAMPS - 1);
        list->EndQuery(s->first.get(), D3D12_QUERY_TYPE_TIMESTAMP, count);
        list->ResolveQueryData(s->first.get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, count + 1, s->second.get(), 0);
    }
#endif
    card_mark(list7.get(), work_slot_, alloc_kind_, mark_place_, mark_turn_, true);
    const HRESULT hr = list->Close();
    if (FAILED(hr)) {
        fail(std::format("a host command list did not close ({}): a command recorded into it was invalid",
                         HostError{hr, {}}.text()));
    }
    closed_side(LEASE_LIST);
    // (meat pile basket window holes dance still on hunter sums trail up when it thru.)
    closed_.store(true, std::memory_order_seq_cst);
    if (!draw::heap_pass_runs(this)) sum_if_closed();
}

void HostList::sum_if_closed() const {
    if (!closed_.load(std::memory_order_seq_cst)) return;
    (void)deferred()->sums();
#ifdef VICIOUS_DIAGNOSTICS
    const auto sorting = core::Tally::Clock::now();
#endif
    (void)named.lock()->in_order();
#ifdef VICIOUS_DIAGNOSTICS
    static core::Tally sorted;
    sorted.done(TARGET, "a closed list's named textures put in order", sorting);
#endif
}

void HostList::reset() const {
#ifdef VICIOUS_DIAGNOSTICS
    const auto started = std::chrono::steady_clock::now();
#endif
    clear();
    open();
#ifdef VICIOUS_DIAGNOSTICS
    mirror::copystat_add(mirror::CopyStat::ResetNs,
                         uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                      std::chrono::steady_clock::now() - started)
                                      .count()));
#endif
}

void HostList::open() const {
    const HRESULT hr = open_side(LEASE_LIST, list.get());
    if (FAILED(hr)) fail(std::format("a host command list did not reset ({})", HostError{hr, {}}.text()));
    card_mark(list7.get(), work_slot_, alloc_kind_, mark_place_, ++mark_turn_, false);
}

void HostList::release() const {
    clear();
    auto l = leases.lock();
    for (auto& lease : *l) lease.reset();
}

size_t HostList::alloc_kind() const { return alloc_kind_; }

bool HostList::released() const { return !(*leases.lock())[LEASE_LIST].has_value(); }

HRESULT HostList::open_side(size_t side, ID3D12GraphicsCommandList* side_list) const {
    auto l = leases.lock();
    (*l)[side].reset();
    const size_t kind = side == LEASE_LIST ? alloc_kind_ : ALLOCATORS_DIRECT;
    Lease lease;
    HRESULT hr = S_OK;
    {
        ZoneWithin zone(ZoneKind::Host);
        hr = allocators_open(kind, side_list, lease);
    }
    if (FAILED(hr)) return hr;
    (*l)[side].emplace(std::move(lease));
    return S_OK;
}

void HostList::closed_side(size_t side) const {
    auto l = leases.lock();
    if ((*l)[side]) (*l)[side]->closed();
}

void HostList::clear() const {
    draw::heap_pass_join(this);
    closed_.store(false, std::memory_order_seq_cst);
    alive_.used();
    // (alias pond's sniffs bone key trail's thorn fences by this tally, that trail hoards when offering drags it.)
    const uint64_t old_id = id_.exchange(fresh_id(), std::memory_order_relaxed);
    {
        auto d = deferred();
        d->clear();
        for (auto& held : held_lately) held.store(0, std::memory_order_relaxed);
    }
#ifdef VICIOUS_DIAGNOSTICS
    vicious_gpu_texlevels_reset(reinterpret_cast<size_t>(this));
#endif
    commands::query_reset(view_);
    clock_.lock()->used = 0;
    if (vicious_gpu_cardzones_on() != 0) vicious_gpu_cardzones_onlist_reset(zones.get());
    named.lock()->clear();
    listwork_clear(work_slot_);
    entries.lock()->clear();
    vicious_gpu_poolheap_list_cleared(old_id);
    away.lock()->clear();
    held_in.lock()->clear();
    held_any.store(false, std::memory_order_relaxed);
    twins.lock()->clear();
    turns.lock()->clear();
    pass_state.store(false, std::memory_order_relaxed);
    pipelines.lock()->clear();
    card_steps_.lock()->clear();
    card_step_ = 0;
    {
        auto k = card_items_.lock();
        k->items.clear();
        k->spans.clear();
    }
    card_reads.lock()->clear();
    // Bone noting let fall unsent (big beast wash clean trail without offering it) walks off no stretches for one
    // behind offering to apply as own: twins it declared, stretches it stone rolled on on fire spirit and stuffs from
    // carry up lumps since wave on trot. Hurled one walked off empty paw.
    card_fills.lock()->clear();
    card_declared.lock()->clear();
    card_closed.lock()->clear();
    repeat_.store(0, std::memory_order_relaxed);
    {
        // Each offering of trail gallop: indirect gifts trot to one behind trail that grunts for for some.
        auto args = indirect_args.lock();
        if (!args->empty()) stock_give(argument_stock(), std::exchange(*args, {}), 4);
    }
    {
        auto c = card_constants_.lock();
        // Each offering of trail gallop: slabs home in common mood, for any trail on either waiting row.
        recycle(*c);
    }
    notes.lock()->clear();
    {
        auto s = scratch_.lock();
        s->current = 0;
        s->used = 0;
        // Each offering of trail gallop: empty paw sniffs sand drawing cave any more, and one behind trail to grunt
        // for grabs it.
        give_chunks(std::exchange(s->chunks, {}));
    }
}

// ---- textures ----

bool HostList::uses(const void* resource, const resource::HostRef& copy, uint32_t wanted, Here at) const {
    const uint32_t legal = legal_for(copy->flags, wanted);
    if (copy->rest) own_use(copy, wanted);
    if (mirror::copyback_writes(legal)) {
        deferred()->wrote.try_emplace(reinterpret_cast<size_t>(resource), copy);
        // Lice hunt: GPU carver of hide painting whose knot scratches trot into big tribe twin (texevents'
        // lock_written).
#ifdef VICIOUS_DIAGNOSTICS
        copy->note_list_write();
#endif
    }
    // (By what big beast grunts for: unordered access to farness hide painting, that big tribe twin's feathers no
    // allow, scratches twin.)
    const bool write = (wanted & WRITE_STATES) != 0;
    const uint32_t cls = use_class(wanted);
    uint32_t before = 0;
    [[maybe_unused]] bool fresh = false;
    {
        auto n_lock = named.lock();
        Named& n = *n_lock->name(copy, write).first;
        before = std::exchange(n.last, cls);
        if (before != cls) n.seen = 0, n.writes += write;
        fresh = (n.seen & wanted) != wanted || (wanted == 0 && before != cls);
        n.seen |= wanted;
    }
    // Lice hunt: what big beast's thorn fences howl out of hide painting where swing stands. (Unordered access
    // grunted for of farness hide painting twin's: big beast hide painting in that way of lying all same.)
#ifdef VICIOUS_DIAGNOSTICS
    if (fresh && !copy->rest) {
        constexpr uint32_t UNORDERED_ACCESS = 0x8, DEPTH_WRITE = 0x10, DEPTH_READ = 0x20;
        // (farness throw mark whose spell road scratches empty paw sniff.)
        const uint32_t needed = wanted == UNORDERED_ACCESS                              ? wanted
                                : wanted == DEPTH_WRITE && commands::barriers_keeps_depth ? DEPTH_READ
                                                                                           : legal;
        commands::barriers_used(view_, reinterpret_cast<size_t>(resource), needed,
                                commands::Site{at.file_name(), at.line()});
    }
#else
    (void)at;
#endif
    if (before == cls) return false;
    uses_changed.fetch_add(1, std::memory_order_relaxed);
    // (hide painting trail call sounds head no paint stroke of trail that knapped it readable.)
    if (write && before != 0) texture_writes_.fetch_add(1, std::memory_order_relaxed);
    return true;
}

bool HostList::source_written(const resource::HostRef& view, const resource::HostRef& source) const {
    auto n = named.lock();
    const uint32_t now = n->name(source, false).first->writes;
    return std::exchange(n->name(view, false).first->copied, now) != now;
}

uint64_t HostList::texture_writes() const { return texture_writes_.load(std::memory_order_relaxed); }

#ifdef VICIOUS_DIAGNOSTICS
std::optional<uint32_t> HostList::last_use(const resource::HostRef& copy) const {
    auto n = named.lock();
    const auto it = n->at.find(reinterpret_cast<size_t>(copy.get()));
    if (it == n->at.end() || it->second.last == 0) return std::nullopt;
    return it->second.last;
}
#endif

std::pair<uint64_t, uint64_t> HostList::uses_key() const {
    return {id(), uses_changed.load(std::memory_order_relaxed)};
}

void HostList::stated(std::span<const vicious_gpu_stated> said) const {
    auto names = named.lock();
    auto to = entries.lock();
    for (const vicious_gpu_stated& s : said) {
        auto copy = resource::HostRef::share(static_cast<resource::HostTexture*>(const_cast<void*>(s.copy)));
        names->name(copy, s.written != 0);
        to->emplace_back(std::move(copy), std::to_array(s.sub), s.layout, s.scope);
    }
}

uint64_t next_call() {
    static std::atomic<uint64_t> calls{0};
    return calls.fetch_add(1, std::memory_order_relaxed) + 1;
}

uint64_t HostList::letting_go(uint64_t call) const {
    auto e = entries.lock();
    const bool again = std::ranges::any_of(*e, [&](const auto& s) {
        return (std::get<3>(s) & 2) != 0 && std::get<0>(s)->let_go_in.load(std::memory_order_relaxed) == call;
    });
    if (again) call = next_call();
    for (const auto& [copy, sub, layout, scope] : *e)
        if ((scope & 1) != 0) copy->let_go_in.store(call, std::memory_order_relaxed);
    return call;
}

void HostList::layouts_submitted() const {
    // VICIOUS_ALIAS_SHARE=verify|hide paintings: trail's thorn fences on alias pond's members, in this marching order
    // (poolheap).
    if (vicious_gpu_poolheap_checking() != 0) {
        const uint8_t kind = uint8_t(list->GetType());
        vicious_gpu_poolheap_submitted(id(), kind);
    }
    auto e = entries.lock();
    for (auto& [copy, sub, layout, scope] : *e) const_cast<resource::HostTexture*>(copy.get())->stated(sub, layout);
}

void HostList::own_use(const resource::HostRef& copy, uint32_t wanted) const {
    if (!copy->rest) return;
    const uint32_t rest = *copy->rest;
    wanted = legal_for(copy->flags, wanted);
    const uint32_t to = (wanted & ~rest) == 0 ? rest : wanted;
    uint32_t from = rest;
    {
        auto a = away.lock();
        auto it = std::find_if(a->begin(), a->end(), [&](const auto& e) { return e.first.get() == copy.get(); });
        from = it == a->end() ? rest : it->second;
        if (from == to) return;
        if (it != a->end() && to == rest) {
            // (swap_remove)
            std::iter_swap(it, a->end() - 1);
            a->pop_back();
        } else if (it != a->end()) {
            it->second = to;
        } else {
            a->emplace_back(copy, to);
        }
    }
    const auto barrier = transition(copy->texture.get(), D3D12_RESOURCE_STATES(from), D3D12_RESOURCE_STATES(to));
    list->ResourceBarrier(1, &barrier);
}

void HostList::own_back() const {
    std::vector<std::pair<resource::HostRef, uint32_t>> taken = std::exchange(*away.lock(), {});
    std::vector<D3D12_RESOURCE_BARRIER> barriers;
    barriers.reserve(taken.size());
    for (const auto& [copy, state] : taken) {
        if (!copy->rest) continue;
        barriers.push_back(
            transition(copy->texture.get(), D3D12_RESOURCE_STATES(state), D3D12_RESOURCE_STATES(*copy->rest)));
    }
    if (!barriers.empty()) list->ResourceBarrier(UINT(barriers.size()), barriers.data());
}

void HostList::holds_twin(const resource::TwinRef& twin) const {
    twins.lock()->try_emplace(reinterpret_cast<size_t>(twin.get()), twin);
}

bool HostList::twin_copy(const resource::HostRef& depth, const resource::TwinRef& twin,
                         const std::array<uint32_t, 6>& sub, bool colour, bool made) const {
    constexpr uint32_t UNORDERED_ACCESS = 0x8;
    constexpr uint32_t COPY_DEST = 0x400;
    constexpr uint32_t COPY_SOURCE = 0x800;
    if (twin->through && sub != commands::WHOLE) {
#ifdef VICIOUS_DIAGNOSTICS
        commands::barrier_stats::add(commands::barrier_stats::TWINS_NOT, 1);
#endif
        static std::once_flag said;
        std::call_once(said, [&] {
            logf(Level::Warn, TARGET,
                 "title barriers: one takes a range of a depth texture with a stencil plane into or out of "
                 "unordered access; the planes' twins are copied whole, and this one is not (said once; counted) "
                 "sub={}",
                 debug_list(std::vector<uint32_t>(sub.begin(), sub.end())));
        });
        return false;
    }
    holds_twin(twin);
    if (!colour) named.lock()->name(depth, true);
    if (!made) return true;
    zones_own(*this, "layer: depth textures and their twins");
    own_use(twin->colour, colour ? COPY_DEST : COPY_SOURCE);
    record_twin_copy(list.get(), *depth, *twin, sub, colour);
    own_use(twin->colour, UNORDERED_ACCESS);
    return true;
}

// If so baskets wait for who comes next (draw/depthhands.cpp). VICIOUS_DEPTH_HOLD=0: they walk at once.
static bool baskets_wait() {
    static const bool on = !says_zero(env("VICIOUS_DEPTH_HOLD")) && core::step_on("H6");
    return on;
}

// Baskets that waited and walked (carving called far-map; spell, paint stroke or trail's tail came), and those that
// never wait (one slice or one level of many).
static std::atomic<uint64_t> baskets_called, baskets_walked, baskets_at_once;

void HostList::twins_carry(const resource::Twin* only) const {
    std::vector<HeldIn> now;
    {
        auto h = held_in.lock();
        const auto at = std::stable_partition(h->begin(), h->end(), [&](const HeldIn& e) {
            return only ? e.twin.get() != only : e.stays;
        });
        now.assign(std::make_move_iterator(at), std::make_move_iterator(h->end()));
        h->erase(at, h->end());
        held_any.store(!h->empty(), std::memory_order_relaxed);
    }
    (only ? baskets_called : baskets_walked).fetch_add(now.size(), std::memory_order_relaxed);
    for (const HeldIn& e : now) {
        twin_copy(e.depth, e.twin, e.sub, true);
#ifdef VICIOUS_DIAGNOSTICS
        commands::barrier_stats::add(commands::barrier_stats::TWINS_IN, 1);
#endif
    }
}

bool HostList::twin_let_fall(const resource::Twin* twin, bool home, bool* deep) const {
    {
        auto h = held_in.lock();
        const auto at = std::find_if(h->begin(), h->end(), [&](const HeldIn& e) { return e.twin.get() == twin; });
        if (at == h->end()) return false;
        if (deep) *deep = at->deep;
        h->erase(at);
        held_any.store(!h->empty(), std::memory_order_relaxed);
    }
    static std::atomic<uint64_t> fallen[2];
    const uint64_t n = fallen[home].fetch_add(1, std::memory_order_relaxed) + 1;
    if (n == 1 || (n >= 512 && std::has_single_bit(n)))
        logf(Level::Debug, TARGET,
             "depth copies: {} left out so far, {}; {} made for whatever came next, {} as the picture was named, {} at once "
             "(VICIOUS_DEPTH_HOLD=0: each is made)",
             n,
             home ? "there and back, as nobody wrote between" : "as the shader that came next writes every texel",
             baskets_walked.load(std::memory_order_relaxed), baskets_called.load(std::memory_order_relaxed),
             baskets_at_once.load(std::memory_order_relaxed));
    return true;
}

void HostList::twin_held(const resource::Twin* twin, int32_t does) const {
    if (twin && does == 0) return twins_carry(twin);
    std::vector<const resource::Twin*> fallen;
    for (HeldIn& e : *held_in.lock()) {
        if (twin) {
            if (e.twin.get() != twin) continue;
            e.stays = true;
            e.falls = does == 1;
            e.deep = e.deep || does == 2;
        } else {
            if (does == 1 && e.falls) fallen.push_back(e.twin.get());
            e.stays = does == 2;
            e.falls = false;
        }
    }
    for (const resource::Twin* const t : fallen) twin_let_fall(t, false);
}

void HostList::twin_in(const resource::HostRef& depth, const resource::TwinRef& twin,
                       const std::array<uint32_t, 6>& sub) const {
    if (baskets_wait() && sub == commands::WHOLE && depth->shape[0] == 1 && depth->shape[1] == 1) {
        holds_twin(twin);
        held_in.lock()->push_back({depth, twin, sub, false, false, false});
        held_any.store(true, std::memory_order_relaxed);
        return;
    }
    baskets_at_once.fetch_add(1, std::memory_order_relaxed);
    if (twin_copy(depth, twin, sub, true)) {
#ifdef VICIOUS_DIAGNOSTICS
        commands::barrier_stats::add(commands::barrier_stats::TWINS_IN, 1);
#endif
    }
}

void HostList::twin_out(const resource::HostRef& depth, const resource::TwinRef& twin,
                        const std::array<uint32_t, 6>& sub) const {
    constexpr uint32_t UNORDERED_ACCESS = 0x8;
    constexpr uint32_t PIXEL_SHADER_RESOURCE = 0x80;
    // (Basket in still waits: nobody scratched what it holds, so none walks home either. Farness ground walks home just
    // if some spell scratched it: twin never drank it, so what lies there else is old paint.)
    bool deep = false;
    const bool same = twins_wait() && twin_let_fall(twin.get(), true, &deep);
    if (!twin_copy(depth, twin, sub, false, !same)) return;
#ifdef VICIOUS_DIAGNOSTICS
    commands::barrier_stats::add(commands::barrier_stats::TWINS_OUT, 1);
#endif
    if (!twin->plane || (same && !deep)) return;
    const resource::HostRef& plane = twin->plane;
    commands::query_outside(view_, [&] {
        const auto [write, back] = commands::barriers_depth_written(depth->texture.get());
        commands::barriers_record_textures(list.get(), {write});
        own_use(plane, PIXEL_SHADER_RESOURCE);
        record_plane_pass(list.get(), depth->texture.get(), plane->texture.get());
        own_use(plane, UNORDERED_ACCESS);
        commands::barriers_record_textures(list.get(), {back});
    });
    pass_state.store(true, std::memory_order_relaxed);
}

bool HostList::pass_state_left() const {
    // (Each spell and paint stroke asks this before it binds.)
    if (twins_wait()) twins_carry(nullptr);
    return pass_state.load(std::memory_order_relaxed) && pass_state.exchange(false, std::memory_order_relaxed);
}

Com<ID3D12CommandList> HostList::prelude(PreludeNotes& noted) const {
    VICIOUS_GPU_ZONE("list prelude");
    auto fills = std::exchange(*card_fills.lock(), {});
    for (const auto& f : fills) noted.read.push_back(reinterpret_cast<size_t>(std::get<2>(f).get()));
    if (fills.empty()) return {};
    const auto& made = prelude_.get_or_init([] {
        const Host* h = host();
        return h ? h->prelude_list() : Com<ID3D12GraphicsCommandList>();
    });
    if (!made) fail("no host list for a prelude");
    ID3D12GraphicsCommandList* p = made.get();
    // Prelude's tail offering finished (trail's: big tribe trail offered one more sun just behind that); baskets
    // breathing.
    HRESULT hr = open_side(LEASE_PRELUDE, p);
    if (SUCCEEDED(hr)) {
        zones_layer(p, "layer: preludes");
        // At tail of what flights' spells scratched to twins, into sand drawing (GPU carry up meat pile's basket, in
        // common mood, grabbed to twin mood by twin), that trail's paint strokes next sun sniff.
        FILL_LATE[5].fetch_add(1, std::memory_order_relaxed);
        commands::barriers_before_copies(p, false);
        std::vector<ID3D12Resource*> chunks;
        for (const auto& [chunk, at, shadow, from, len] : fills) {
            p->CopyBufferRegion(chunk.get(), at, shadow->buffer.get(), from, len);
            if (std::find(chunks.begin(), chunks.end(), chunk.get()) == chunks.end()) chunks.push_back(chunk.get());
        }
        std::vector<D3D12_RESOURCE_BARRIER> read;
        read.reserve(chunks.size());
        for (ID3D12Resource* c : chunks)
            read.push_back(transition(c, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_GENERIC_READ));
        p->ResourceBarrier(UINT(read.size()), read.data());
        zones_layer_close(p);
        hr = p->Close();
    }
    if (FAILED(hr)) fail(std::format("a host prelude did not record ({})", HostError{hr, {}}.text()));
    closed_side(LEASE_PRELUDE);
    // Twins clutched by trail's steps till it wash clean.
    fills.clear();
    return as_command_list(p);
}

// ---- notes and marks ----

#ifdef VICIOUS_DIAGNOSTICS
void HostList::note_op(const Text& what) const { note(what, std::nullopt); }

void HostList::note_read(const Text& what, std::pair<uint64_t, uint64_t> range) const { note(what, range); }

void HostList::note(const Text& what, std::optional<std::pair<uint64_t, uint64_t>> range) const {
    if (!dred_on()) {
        vicious_gpu_capture_op(reinterpret_cast<size_t>(this), &commands::detail::make_text<const Text>,
                                    const_cast<Text*>(&what));
        return;
    }
    const auto started = std::chrono::steady_clock::now();
    const uint32_t at = uint32_t(notes.lock()->size());
    if (const auto* s = stamps(); s && at < STAMPS - 1) list->EndQuery(s->first.get(), D3D12_QUERY_TYPE_TIMESTAMP, at);
    std::string text = what();
    auto again = [&text] { return text; };
    vicious_gpu_capture_op(reinterpret_cast<size_t>(this), &commands::detail::make_text<decltype(again)>, &again);
    marker(std::move(text), range);
    mirror::copystat_add(mirror::CopyStat::NoteNs,
                         uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                      std::chrono::steady_clock::now() - started)
                                      .count()));
}
#else
void HostList::note_program(const Text& what) const {
    if (dred_on()) marker(what(), std::nullopt);
}
#endif

void HostList::marker(std::string what, std::optional<std::pair<uint64_t, uint64_t>> range) const {
    std::wstring text;
    {
        const int n = MultiByteToWideChar(CP_UTF8, 0, what.data(), int(what.size()), nullptr, 0);
        text.resize(size_t(n));
        if (n > 0) MultiByteToWideChar(CP_UTF8, 0, what.data(), int(what.size()), text.data(), n);
    }
    constexpr UINT UNICODE_TEXT = 0;
    list->SetMarker(UNICODE_TEXT, text.c_str(), UINT(2 * (text.size() + 1)));
    notes.lock()->emplace_back(std::move(what), range);
}

void HostList::mark(Repeat r) const {
    const uint8_t bits = uint8_t(r.syncs) | uint8_t(uint8_t(r.again) << 1) | uint8_t(uint8_t(r.worked) << 2);
    repeat_.store(bits, std::memory_order_relaxed);
}

Repeat HostList::repeat() const {
    const uint8_t bits = repeat_.load(std::memory_order_relaxed);
    return Repeat{(bits & 1) != 0, (bits & 2) != 0, (bits & 4) != 0};
}

bool HostList::untouched() const {
    {
        auto d = deferred();
        if (!(d->copies.empty() && d->uploads.empty() && d->kept.empty() && d->copies_held.empty() && d->sets_held.empty() &&
              d->held.empty() && d->textures.empty() && d->writes.empty() && d->backs.empty() &&
              d->at_close.is_empty()))
            return false;
    }
    return named.lock()->at.empty();
}

void HostList::used_pipeline(std::string_view name) const {
    auto names = pipelines.lock();
    names->append(name);
    names->push_back('\n');
}

void HostList::drew_with(std::string_view name, ID3D12PipelineState* pso, ID3D12RootSignature* root) const {
    {
        auto d = deferred();
        d->keep(root);
        if (!d->keep(pso)) return;
    }
    used_pipeline(name);
}

std::set<std::string> HostList::pipeline_names() const {
    std::set<std::string> out;
    const std::string names = *pipelines.lock();
    for (size_t at = 0; at < names.size();) {
        const size_t end = names.find('\n', at);
        out.insert(names.substr(at, end - at));
        at = end + 1;
    }
    return out;
}

void HostList::card_step(std::string_view name) const {
    if (!list7 || mark_place_ == UINT32_MAX) return;
    const Marks& m = marks();
    if (!m.words || (alloc_kind_ == ALLOCATORS_COMPUTE && !m.compute)) return;
    {
        auto names = card_steps_.lock();
        names->append(name);
        names->push_back('\n');
    }
    const D3D12_WRITEBUFFERIMMEDIATE_PARAMETER step{
        m.at + (uint64_t(mark_place_) * MARK_WORDS + MARK_STEP) * 4, ++card_step_};
    const D3D12_WRITEBUFFERIMMEDIATE_MODE mode = D3D12_WRITEBUFFERIMMEDIATE_MODE_MARKER_IN;
    const QuietWork quiet(work_slot_);
    list7->WriteBufferImmediate(1, &step, &mode);
}

void HostList::card_item(const char* kind, uint64_t title, uint32_t flags, std::span<const CardSpan> spans, bool mark,
                         std::shared_ptr<const uint64_t> bottoms, size_t bottom_count) const {
    if (!list7 || mark_place_ == UINT32_MAX || !letgo::on()) return;
    const Marks& m = marks();
    if (!m.words || (alloc_kind_ == ALLOCATORS_COMPUTE && !m.compute)) return;
    uint32_t n = 0;
    {
        auto k = card_items_.lock();
        const size_t from = k->spans.size();
        k->spans.insert(k->spans.end(), spans.begin(), spans.end());
        k->items.push_back({kind, title, flags, mark, from, k->spans.size(), letgo::now(), std::move(bottoms),
                            bottom_count});
        n = uint32_t(k->items.size());
    }
    if (!mark) return;
    const uint64_t at = m.at + uint64_t(mark_place_) * MARK_WORDS * 4;
    const D3D12_WRITEBUFFERIMMEDIATE_PARAMETER step[2] = {{at + MARK_ITEM_DONE * 4, n - 1}, {at + MARK_ITEM * 4, n}};
    const D3D12_WRITEBUFFERIMMEDIATE_MODE modes[2] = {D3D12_WRITEBUFFERIMMEDIATE_MODE_MARKER_OUT,
                                                      D3D12_WRITEBUFFERIMMEDIATE_MODE_MARKER_IN};
    const QuietWork quiet(work_slot_);
    list7->WriteBufferImmediate(2, step, modes);
}

void HostList::card_items_end() const {
    if (!list7 || mark_place_ == UINT32_MAX) return;
    const Marks& m = marks();
    if (!m.words || (alloc_kind_ == ALLOCATORS_COMPUTE && !m.compute)) return;
    const uint32_t n = uint32_t(card_items_.lock()->items.size());
    if (n == 0) return;
    const D3D12_WRITEBUFFERIMMEDIATE_PARAMETER done{
        m.at + (uint64_t(mark_place_) * MARK_WORDS + MARK_ITEM_DONE) * 4, n};
    const D3D12_WRITEBUFFERIMMEDIATE_MODE mode = D3D12_WRITEBUFFERIMMEDIATE_MODE_MARKER_OUT;
    const QuietWork quiet(work_slot_);
    list7->WriteBufferImmediate(1, &done, &mode);
}

std::vector<std::string> HostList::card_items_said() const {
    std::vector<std::string> out;
    if (!list7 || mark_place_ == UINT32_MAX) return out;
    const Marks& m = marks();
    if (!m.words || (alloc_kind_ == ALLOCATORS_COMPUTE && !m.compute)) return out;
    const auto k = card_items_.lock();
    const size_t all = k->items.size();
    if (all == 0) return out;
    const volatile uint32_t* const words = m.words + size_t(mark_place_) * MARK_WORDS;
    const size_t begun = letgo::trial() ? all : std::min<size_t>(words[MARK_ITEM], all),
                 done = letgo::trial() ? 0 : std::min<size_t>(words[MARK_ITEM_DONE], all);
    // Ones up to one behind mark woken with marked one.
    size_t last = begun;
    while (begun > 0 && last < all && !k->items[last].marked) ++last;
    out.push_back(std::format("ray tracing pieces: {} of {} through, begun up to {}{}", done, all, last,
                              done >= last ? "; the card stands past them or before the next" : ""));
    constexpr size_t PIECES = 200, SPANS = 48, BOTTOMS = 24;
    for (size_t i = done; i < last && i < done + PIECES; ++i) {
        const CardItem& item = k->items[i];
        std::string text = std::format("piece {} of {}: {} of the shape {:#x}, flags {:#x}:", i + 1, all, item.kind,
                                       item.title, item.flags);
        size_t said = 0;
        for (size_t s = item.from; s < item.to; ++s) {
            const CardSpan& span = k->spans[s];
            const std::string gone = letgo::said(span.at, span.at + std::max<uint64_t>(span.len, 1), item.since);
            if (gone.empty() && said >= SPANS) continue;
            ++said;
            text += std::format(" {} {:#x}+{:#x}", span.what, span.at, span.len);
            if (span.count != 0) text += std::format(" (format {}, {} of {} bytes)", span.format, span.count, span.stride);
            text += gone + ";";
        }
        if (item.to - item.from > said) text += std::format(" and {} more;", item.to - item.from - said);
        if (item.bottoms) {
            const uint64_t* const b = item.bottoms.get();
            size_t bad = 0;
            for (size_t p = 0; p + 1 < 2 * item.bottom_count; p += 2) {
                const std::string gone = letgo::said(b[p + 1], b[p + 1] + 256, item.since);
                if (gone.empty() || ++bad > BOTTOMS) continue;
                text += std::format(" bottom level {:#x} at {:#x}{};", b[p], b[p + 1], gone);
            }
            text += std::format(" {} bottom levels named, {} of them given back meanwhile;", item.bottom_count, bad);
        }
        if (!letgo::whole(item.since)) text += " (more was given back since than is kept)";
        out.push_back(std::move(text));
    }
    if (last > done + PIECES) out.push_back(std::format("and {} pieces more", last - done - PIECES));
    return out;
}

std::string HostList::card_is() const {
    if (!list7 || mark_place_ == UINT32_MAX) return {};
    const Marks& m = marks();
    if (!m.words || (alloc_kind_ == ALLOCATORS_COMPUTE && !m.compute)) return {};
    const volatile uint32_t* const words = m.words + size_t(mark_place_) * MARK_WORDS;
    if (words[MARK_DONE] == mark_turn_) return "done";
    if (words[MARK_BEGUN] != mark_turn_) return "not begun";
    std::string out = "begun and not done";
    // Step fire spirit woke tail, and one before it (two gallop flank by flank).
    const uint32_t step = words[MARK_STEP];
    const std::string names = *card_steps_.lock();
    std::string_view last, before;
    uint32_t n = 0;
    for (size_t at = 0; at < names.size() && n < step; ++n) {
        const size_t end = names.find('\n', at);
        before = last;
        last = std::string_view(names).substr(at, end - at);
        at = end + 1;
    }
    if (n == 0) return out + ", before its first compute step";
    out += std::format(", compute step {} of {} begun last: {}", step, card_step_, last);
    if (!before.empty()) out += std::format(" (before it {})", before);
    return out;
}

// ---- deferred steps ----

void HostList::defer_copy(uint8_t* dst, const uint8_t* src, size_t len, StepFrom from) const {
    auto d = deferred();
    // (These gallop before trail. Good paw as mammoth long as no trail twins two times to one plant, or from what
    // spell of own scratched: if so one counted, over tail few steps.)
    for (size_t k = d->copies.size(), least = k > 24 ? k - 24 : 0; k > least; k--) {
        const Step& step = d->copies[k - 1];
        const size_t to = reinterpret_cast<size_t>(dst), at = reinterpret_cast<size_t>(src);
        if (const auto* c = std::get_if<StepCopy>(&step); c && c->dst < to + len && to < c->dst + c->len) {
            static core::Look TWICE;
            TWICE.seen(TARGET, "a list copies twice to one place in the title's memory",
                       [&] { return std::format(" to={:#x} bytes={}", to, len); });
            break;
        }
        if (const auto* w = std::get_if<StepGpuWrite>(&step); w && w->address < at + len && at < w->address + w->len) {
            static core::Look WROTE;
            WROTE.seen(TARGET, "a list copies from memory a shader of its own wrote",
                       [&] { return std::format(" from={:#x} bytes={}", at, len); });
            break;
        }
    }
    d->copies.emplace_back(StepCopy{reinterpret_cast<size_t>(dst), reinterpret_cast<size_t>(src), len, from});
    d->refreshed.clear();
    refresh_epoch.fetch_add(1, std::memory_order_relaxed);
}

std::optional<std::pair<Com<ID3D12Resource>, uint64_t>> HostList::card_constants_at(mirror::Shadow& shadow,
                                                                                    uint64_t address,
                                                                                    uint64_t len) const {
    const Host* h = host();
    if (!h) return std::nullopt;
    const auto offset = shadow.offset_in(address);
    if (!offset) return std::nullopt;
    if (len == 0 || len > CARD_CONSTANT_LIMIT || shadow.left(address) < len) return std::nullopt;
    const uint64_t room = (len + 255) / 256 * 256;
    auto c = card_constants_.lock();
    // Trail's fence line, as before; past it shouter sniffs twin itself.
    if (room > CARD_CONSTANT_LIMIT - c->used) return std::nullopt;
    if (c->slabs.empty() || c->end + room > c->slabs.back().second) {
        size_t step = std::min(c->slabs.size(), std::size(CARD_CONSTANT_STEPS) - 1);
        while (CARD_CONSTANT_STEPS[step] < room) step++;
        const uint64_t size = CARD_CONSTANT_STEPS[step];
        Com<ID3D12Resource> buffer;
        {
            ListStock& s = constant_stock();
            std::lock_guard g(s.lock);
            if (auto spare = s.spare.take(size)) buffer = std::move(*spare);
        }
        if (buffer) {
            CONSTANT_TAKEN.fetch_add(1, std::memory_order_relaxed);
        } else {
            const auto began = std::chrono::steady_clock::now();
            buffer = h->uav_buffer(Pool::Bind, size);
            if (!buffer) return std::nullopt;
            name(buffer.get(), [] { return std::string("list constants on the card"); });
            CONSTANT_MADE.fetch_add(1, std::memory_order_relaxed);
            CONSTANT_MADE_US.fetch_add(uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
                                                    std::chrono::steady_clock::now() - began)
                                                    .count()),
                                       std::memory_order_relaxed);
        }
        CONSTANT_HELD.fetch_add(size, std::memory_order_relaxed);
        c->slabs.emplace_back(std::move(buffer), size);
        c->end = 0;
    }
    Com<ID3D12Resource> buffer = c->slabs.back().first;
    const uint64_t at = c->end;
    c->end += room;
    c->used += room;
    // At tail of what spells of this trail scratched to twin before; sniff behind as never changing stone basket
    // (root window hole) and thru raw window hole (stone table's never changing stones).
    commands::barriers_wait(view_, commands::Wait::ConstantsBefore);
    list->CopyBufferRegion(buffer.get(), at, shadow.buffer.get(), *offset, len);
    commands::barriers_wait(view_, commands::Wait::ConstantsAfter);
    card_reads.lock()->emplace_back(reinterpret_cast<size_t>(&shadow), size_t(address), size_t(address + len));
    return std::make_pair(buffer, at);
}

void HostList::copy_on_card(const ShadowRef& source, const ShadowRef& dest, size_t dst, size_t src, size_t len,
                            Batch& batch) const {
    const auto from = source->offset_in(src);
    const auto to = dest->offset_in(dst);
    if (!from || !to) return;
    // Spring's big beast pebbles around what flights' spells scratch.
    batch.add(source, src, len, Ask{Who::Fill, uint64_t(len)});
    // Far camp as big beast cave it, next sun declared scratched: what sheds skin that rock dug out behind flight and
    // drop home, as for spell's scratch (StepGpuWrite).
    batch.add(dest, dst, len, Ask{Who::Fill, uint64_t(len)});
    batch.flush_one(dest);
    {
        VmPhase phase(mirror::Phase::Declare);
        dest->writing(dst, len);
    }
    card_declared.lock()->emplace_back(dest, dst, len);
    CARD_COPIES.push_back(CardCopy{source, *from, dest, *to, uint64_t(len)});
}

std::optional<std::pair<Com<ID3D12Resource>, uint64_t>> HostList::fill_chunk(size_t dst, size_t len) const {
    auto s = scratch_.lock();
    for (const auto& [c, size] : s->chunks) {
        if ((c.card || c.reserve) && c.data <= dst && dst + len <= c.data + size_t(size))
            return std::make_pair(c.buffer, uint64_t(dst - c.data));
    }
    return std::nullopt;
}

void HostList::defer_fill(uint8_t* dst, const uint8_t* src, size_t len, StepFrom from) const {
    // Shard's footpath no cave: sky law twin sniff (shards).
    const size_t source = size_t(mirror::pieces_readable(reinterpret_cast<uint64_t>(src), mirror::PieceReader::Fill));
    auto d = deferred();
    if (d->at_close.hold(reinterpret_cast<size_t>(dst), source, len, from)) return;
    d->copies.emplace_back(StepFill{reinterpret_cast<size_t>(dst), source, len, from});
}

#ifdef VICIOUS_DIAGNOSTICS
void HostList::heap_constants(uint64_t address, uint32_t size, size_t pipeline) const {
    deferred()->heap_constants.note(address, size, pipeline);
}

void HostList::fed_read(uint64_t address, uint64_t len, Ask ask) const { deferred()->fed_reads.note(address, len, ask); }
#endif

void HostList::defer_refresh(const ShadowRef& shadow, size_t address, size_t len, Ask ask) const {
    auto d = deferred();
    if (d->refreshed.insert({reinterpret_cast<size_t>(shadow.get()), address, len}).second)
        d->copies.emplace_back(StepRefresh{shadow, address, len, ask});
}

void HostList::defer_refresh_many(std::span<const vicious_gpu_list_refresh> items) const {
    auto d = deferred();
    // Room for mammoth long batch in one breath (meat pile's basket window holes dance: thousands).
    if (items.size() >= 256) {
        d->refreshed.reserve(d->refreshed.size() + items.size());
        d->copies.reserve(std::max(d->copies.capacity(), d->copies.size() + items.size() + items.size() / 4));
    }
    for (const vicious_gpu_list_refresh& item : items) {
        if (d->refreshed.insert({reinterpret_cast<size_t>(item.shadow), item.address, item.len}).second)
            d->copies.emplace_back(StepRefresh{ShadowRef(static_cast<mirror::Shadow*>(const_cast<void*>(item.shadow))),
                                               item.address, item.len, Ask{mirror::Who(item.who), item.declared}});
    }
}

void HostList::defer_exact(const ShadowRef& shadow, size_t address, size_t len, Ask ask) const {
    auto d = deferred();
    // Apart from plain refresh of same stretch.
    if (d->refreshed.insert({reinterpret_cast<size_t>(shadow.get()), address, len | (size_t(1) << 63)}).second)
        d->copies.emplace_back(StepExact{shadow, address, len, ask});
}

void HostList::defer_gpu_write(const ShadowRef& shadow, size_t address, size_t len) const {
    deferred()->copies.emplace_back(StepGpuWrite{shadow, address, len});
}

void HostList::defer_read_back(Com<ID3D12Resource> buffer, uint8_t* dst, std::array<size_t, 3> shape) const {
    deferred()->backs.emplace_back(std::move(buffer), reinterpret_cast<size_t>(dst), shape);
}

std::vector<std::pair<size_t, resource::HostRef>> HostList::wrote() const {
    auto d = deferred();
    return {d->wrote.begin(), d->wrote.end()};
}

Com<ID3D12CommandList> HostList::record_behind(const std::function<void(ID3D12GraphicsCommandList*)>& record) const {
    const auto& made = behind.get_or_init([] {
        const Host* h = host();
        return h ? h->prelude_list() : Com<ID3D12GraphicsCommandList>();
    });
    if (!made) return {};
    ID3D12GraphicsCommandList* b = made.get();
    // As for prelude; shouter bone notes elder words on breathing things.
    HRESULT hr = open_side(LEASE_BEHIND, b);
    if (SUCCEEDED(hr)) {
        zones_layer(b, "layer: copies back behind the lists");
        record(b);
        zones_layer_close(b);
        hr = b->Close();
    }
    if (FAILED(hr)) fail(std::format("a host list of texture copies back did not record ({})", HostError{hr, {}}.text()));
    closed_side(LEASE_BEHIND);
    return as_command_list(b);
}

void HostList::defer_texture_backs(std::vector<CopyBack> backs) const {
    auto d = deferred();
    for (auto& b : backs) d->texture_backs.push_back(std::move(b));
}

void HostList::note_readback(const ShadowRef& shadow, size_t address, size_t len) const {
    const size_t end = address + len < address ? SIZE_MAX : address + len;
    auto d = deferred();
    auto it = std::find_if(d->readbacks.begin(), d->readbacks.end(),
                           [&](const auto& r) { return std::get<0>(r) == shadow; });
    if (it != d->readbacks.end()) {
        auto& [s, from, to] = *it;
        from = std::min(from, address);
        to = std::max(to, end);
    } else {
        d->readbacks.emplace_back(shadow, address, end);
    }
}

std::vector<std::tuple<ShadowRef, size_t, size_t>> HostList::readback_writes() const {
    return deferred()->readbacks;
}

void HostList::defer_readback_backs(std::vector<ReadbackBack> backs) const {
    auto d = deferred();
    for (auto& b : backs) d->readback_backs.push_back(std::move(b));
}

void HostList::defer_write(uint8_t* dst, commands::Written what, size_t bytes) const {
    deferred()->writes.emplace_back(reinterpret_cast<size_t>(dst), what, bytes);
}

uint64_t HostList::stamp() const {
    auto c = clock_.lock();
    if (c->none || c->used >= ClockStamps::MOST) return 0;
    if (!c->data) {
        const Host* h = host();
        if (!h) return 0;
        ID3D12Device* device = h->device.get();
        D3D12_HEAP_PROPERTIES readback{};
        readback.Type = D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = uint64_t(ClockStamps::MOST) * 8;
        desc.Height = 1;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.SampleDesc = {1, 0};
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        const D3D12_QUERY_HEAP_DESC places{D3D12_QUERY_HEAP_TYPE_TIMESTAMP, ClockStamps::MOST, 0};
        void* data = nullptr;
        if (FAILED(device->CreateQueryHeap(&places, IID_PPV_ARGS(c->heap.put()))) ||
            FAILED(device->CreateCommittedResource(&readback, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST,
                                                   nullptr, IID_PPV_ARGS(c->back.put()))) ||
            FAILED(c->back->Map(0, nullptr, &data))) {
            c->none = true;
            return 0;
        }
        c->data = static_cast<uint64_t*>(data);
    }
    const uint32_t at = c->used++;
    c->data[at] = UINT64_MAX;
    const QuietWork quiet(work_slot_);
    list->EndQuery(c->heap.get(), D3D12_QUERY_TYPE_TIMESTAMP, at);
    return reinterpret_cast<uint64_t>(c->data + at);
}

void HostList::end_at_write() const { deferred()->ends_at_write = true; }

bool HostList::ends_at_write() const { return deferred()->ends_at_write; }

void HostList::rt_launch_before(PendingRef pending) const {
    deferred()->rt_boundary.launches.push_back(std::move(pending));
}

PendingRef HostList::rt_last_launch() const {
    auto d = deferred();
    return d->rt_boundary.launches.empty() ? PendingRef() : d->rt_boundary.launches.back();
}

std::vector<PendingRef> HostList::rt_launches() const { return deferred()->rt_boundary.launches; }

void HostList::rt_wait_before(std::vector<PendingRef> own) const {
    auto d = deferred();
    d->rt_boundary.wait = true;
    d->rt_boundary.own = std::move(own);
}

bool HostList::rt_waits_before() const { return deferred()->rt_boundary.wait; }

std::optional<Boundary> HostList::rt_boundary_now() const {
    auto d = deferred();
    if (d->rt_boundary.is_empty()) return std::nullopt;
    return d->rt_boundary;
}

// ---- memory ----

std::optional<std::pair<Com<ID3D12Resource>, uint8_t*>> HostList::upload(const Host& h, uint64_t size) const {
    auto made = h.upload_buffer(Pool::Upload, size);
    if (!made) return std::nullopt;
    name(made->first.get(), [size] { return std::format("list upload {:#x}", size); });
    deferred()->hold_upload(made->first, size);
    return made;
}

std::optional<std::pair<uint64_t, uint8_t*>> HostList::scratch(uint64_t len) const {
    auto at = scratch_at(len, false);
    if (!at) return std::nullopt;
    return std::make_pair(std::get<1>(*at), std::get<2>(*at));
}

std::optional<std::tuple<ID3D12Resource*, uint64_t, uint64_t, uint8_t*>> HostList::scratch_view(uint64_t len) const {
    auto at = scratch_at(len, true);
    if (!at || !std::get<0>(*at)) return std::nullopt;
    const auto [buffer, offset] = *std::get<0>(*at);
    return std::make_tuple(buffer, offset, std::get<1>(*at), std::get<2>(*at));
}

std::optional<std::tuple<std::optional<std::pair<ID3D12Resource*, uint64_t>>, uint64_t, uint8_t*>> HostList::scratch_at(
    uint64_t len, bool place) const {
    // Baskets lent (no tally): trail clutches them till wash clean or letting go, that bone noting shout that borrows
    // trail no spy happen (scratch_view).
    const Host* h = host();
    if (!h) return std::nullopt;
    auto s = scratch_.lock();
    len = (std::max<uint64_t>(len, 1) + 255) / 256 * 256;
    if (len > SCRATCH_CHUNK) {
        auto made = scratch_buffer(*h, len);
        if (!made) return std::nullopt;
        auto& [buffer, data] = *made;
        name(buffer.get(), [len] { return std::format("list scratch {:#x}", len); });
        const uint64_t gpu = buffer->GetGPUVirtualAddress();
        std::optional<std::pair<ID3D12Resource*, uint64_t>> at;
        if (place) at.emplace(buffer.get(), 0);
        deferred()->hold_upload(std::move(buffer), len);
        return std::make_tuple(at, gpu, data);
    }
    // Lump in swing as `len` fits in what walked off of it, else one behind one (trail's head lump pup one).
    while (s->current < s->chunks.size() && s->used + len > s->chunks[s->current].second) {
        s->current += 1;
        s->used = 0;
    }
    if (s->current == s->chunks.size()) {
        const uint64_t size = s->chunks.empty() && len <= SCRATCH_FIRST ? SCRATCH_FIRST : SCRATCH_CHUNK;
        auto chunk = take_chunk(*h, size);
        if (!chunk) return std::nullopt;
        s->chunks.emplace_back(std::move(*chunk), size);
        s->used = 0;
    }
    const Chunk& c = s->chunks[s->current].first;
    const uint64_t at = s->used;
    s->used += len;
    std::optional<std::pair<ID3D12Resource*, uint64_t>> where;
    if (place) where.emplace(c.buffer.get(), at);
    return std::make_tuple(where, c.gpu + at, reinterpret_cast<uint8_t*>(c.data + size_t(at)));
}

uint64_t HostList::scratch_kept() const {
    auto s = scratch_.lock();
    uint64_t sum = 0;
    for (const auto& c : s->chunks) sum += c.second;
    return sum;
}

#ifdef VICIOUS_DIAGNOSTICS
// Grunt words sniff of bone notes executed as knapped notches down what it digs out in (indirect.cpp): zeroed on fire
// spirit at head sniff of bone noting, copied to Camp's cave at trail's dusk, and sniff that rock before trail
// gallops one more sun.
constexpr uint32_t CHECK_WORDS = 3;

std::optional<uint64_t> HostList::check_words() const {
    const auto& kept = noted_.get_or_init([]() -> std::optional<std::pair<Com<ID3D12Resource>, size_t>> {
        const Host* h = host();
        if (!h) return std::nullopt;
        auto made = h->shared_buffer(Pool::Bind, 256);
        if (!made) return std::nullopt;
        return std::make_pair(std::move(made->first), reinterpret_cast<size_t>(made->second));
    });
    const Com<ID3D12Resource>& card = noted_card_.get_or_init([] {
        const Host* h = host();
        Com<ID3D12Resource> buffer = h ? h->uav_piece(Pool::Bind, 256) : Com<ID3D12Resource>();
        if (buffer) name(buffer.get(), [] { return std::string("indirect check"); });
        return buffer;
    });
    if (!kept || !card) return std::nullopt;
    const uint64_t address = card->GetGPUVirtualAddress();
    if (notes_.exchange(true, std::memory_order_relaxed)) return address;
    deferred()->copies.emplace_back(StepHost{[at = kept->second] {
        volatile uint32_t* words = reinterpret_cast<volatile uint32_t*>(at);
        vicious_gpu_indirect_exempt_asked[0].fetch_add(uint64_t(words[0]), std::memory_order_relaxed);
        atomic_raise(vicious_gpu_indirect_exempt_asked[1], uint64_t(words[1]));
        atomic_raise(vicious_gpu_indirect_exempt_asked[2], uint64_t(words[2]));
        for (uint32_t k = 0; k < CHECK_WORDS; k++) words[k] = 0;
    }});
    Com<ID3D12GraphicsCommandList2> list2;
    if (FAILED(list->QueryInterface(IID_PPV_ARGS(list2.put())))) return address;
    D3D12_WRITEBUFFERIMMEDIATE_PARAMETER zeros[CHECK_WORDS];
    for (uint32_t k = 0; k < CHECK_WORDS; k++) zeros[k] = {address + 4 * k, 0};
    // Basket trail's own and in common mood at dawn of each bone noting.
    const auto in = transition(card.get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
    list->ResourceBarrier(1, &in);
    list2->WriteBufferImmediate(CHECK_WORDS, zeros, nullptr);
    const auto out = transition(card.get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    list->ResourceBarrier(1, &out);
    return address;
}

void HostList::check_words_out() const {
    if (!notes_.exchange(false, std::memory_order_relaxed)) return;
    // Both baskets trail's own, knapped by check_words. Ground drawn one promoted from common to twin far camp.
    ID3D12Resource* card = noted_card_.get()->get();
    const auto a = transition(card, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->ResourceBarrier(1, &a);
    list->CopyBufferRegion((*noted_.get())->first.get(), 0, card, 0, 4 * CHECK_WORDS);
    const auto b = transition(card, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
    list->ResourceBarrier(1, &b);
}
#endif

Com<ID3D12Resource> HostList::indirect_scratch(uint64_t size) const {
    const uint64_t needed = std::max<uint64_t>(size, 64 << 10);
    // (Those it outgrew stay with trail too, till wash clean.)
    auto held = indirect_args.lock();
    if (!held->empty() && held->back().second >= needed) return held->back().first;
    const uint64_t prev = held->empty() ? 0 : held->back().second;
    const uint64_t doubled = prev > UINT64_MAX / 2 ? UINT64_MAX : prev * 2;
    const uint64_t alloc = (std::max(doubled, needed) + (64 << 10) - 1) / (64 << 10) * (64 << 10);
    if (auto spare = take_arguments(alloc)) {
        held->push_back(std::move(*spare));
        return held->back().first;
    }
    // Shard of meat pile of ours (meat piles): clamp scratches plant of it before execution it for retrieves that
    // rock.
    const Host* h = host();
    if (!h) return {};
    Com<ID3D12Resource> buffer = h->uav_piece(Pool::Bind, alloc);
    if (!buffer) return {};
    name(buffer.get(), [alloc] { return std::format("indirect arguments {:#x}", alloc); });
    held->emplace_back(buffer, alloc);
    return buffer;
}

std::optional<std::pair<Com<ID3D12Resource>, uint64_t>> HostList::indirect_slot(uint64_t size) const {
    const uint64_t at = deferred()->indirect_used;
    if (at > UINT64_MAX - size) return std::nullopt;
    Com<ID3D12Resource> buffer = indirect_scratch(at + size);
    if (!buffer) return std::nullopt;
    deferred()->indirect_used = at + size;
    return std::make_pair(std::move(buffer), at);
}

bool HostList::note_open_use(const resource::BufRef& object) const {
    {
        auto d = deferred();
        for (const auto& o : d->open_uses)
            if (o.get() == object.get()) return false;
        d->open_uses.push_back(object);
    }
#ifdef VICIOUS_DIAGNOSTICS
    vicious_gpu_bufobj_used_open(object.get());
#endif
    return true;
}

#ifdef VICIOUS_DIAGNOSTICS
bool HostList::noted_open_use(const void* object) const {
    auto d = deferred();
    for (const auto& o : d->open_uses)
        if (static_cast<const void*>(o.get()) == object) return true;
    return false;
}
#endif

std::vector<resource::BufRef> HostList::take_open_uses() const { return std::exchange(deferred()->open_uses, {}); }

std::pair<uint64_t, uint64_t> HostList::refresh_key() const {
    return {id(), refresh_epoch.load(std::memory_order_relaxed)};
}

#ifdef VICIOUS_DIAGNOSTICS
bool HostList::refresh_asked(const ShadowRef& shadow, size_t address, size_t len) const {
    return deferred()->refreshed.contains({reinterpret_cast<size_t>(shadow.get()), address, len});
}
#endif

bool HostList::hold_copy(const ShadowRef& shadow) const {
    const size_t copy = reinterpret_cast<size_t>(shadow.get());
    static_assert(HELD_LATELY == 32);
    auto& lately = held_lately[(copy * 0x9E37'79B9'7F4A'7C15ull) >> 59];
    bool first = false;
    if (lately.load(std::memory_order_relaxed) != copy) {
        auto d = deferred();
        first = d->copies_held.try_emplace(copy, shadow).second;
        lately.store(copy, std::memory_order_relaxed);
    }
#ifdef VICIOUS_DIAGNOSTICS
    descriptor::drawstat::add(first ? descriptor::drawstat::COPIES_HELD : descriptor::drawstat::COPIES_HELD_AGAIN, 1);
#endif
    return first;
}

void HostList::hold_copies(std::shared_ptr<const mirror::HeldCopies> copies) const {
    deferred()->sets_held.push_back(std::move(copies));
}

#ifdef VICIOUS_DIAGNOSTICS
bool HostList::holds_copy(const ShadowRef& shadow) const {
    const size_t copy = reinterpret_cast<size_t>(shadow.get());
    auto d = deferred();
    return d->copies_held.contains(copy) || std::any_of(d->sets_held.begin(), d->sets_held.end(), [&](const auto& set) {
               return std::binary_search(set->keys.begin(), set->keys.end(), copy);
           });
}
#endif

void HostList::keep(IUnknown* object) const {
    deferred()->keep(object);
}

bool HostList::first(size_t id) const { return deferred()->kept_ids.insert(id).second; }

void HostList::hold(Retired thing) const { deferred()->held.push_back(std::move(thing)); }

uint64_t HostList::id() const { return id_.load(std::memory_order_relaxed); }

bool HostList::first_use(size_t key) const { return deferred()->textures.insert(key).second; }

void HostList::defer_host(std::function<void()> work) const { deferred()->copies.emplace_back(StepHost{std::move(work)}); }

void HostList::defer_host_read(const uint8_t* src, size_t len, std::function<void()> work) const {
    deferred()->copies.emplace_back(StepHostRead{reinterpret_cast<size_t>(src), len, std::move(work)});
}

// ---- the steps at submission ----

void HostList::run_deferred(Batch& batch) const {
    draw::heap_pass_join(this);
#ifdef VICIOUS_TRACY
    // (Named apart from steps' own zones in belly.)
    static const vicious_tracy_location_t steps_at{"steps of a list", __func__, __FILE__, __LINE__, 0};
    Zone steps_zone(&steps_at);
#endif
#ifdef VICIOUS_DIAGNOSTICS
    using mirror::CopyStat;
    vicious_gpu_texlevels_submitted(reinterpret_cast<size_t>(this), started());
#endif
    {
        auto d = deferred();
        // Stuffs clutched for roll stone on that no wander in; with sniff, those done at roll stone on against their
        // springs this sun.
        d->at_close.run(false);
#ifdef VICIOUS_DIAGNOSTICS
        d->at_close.check();
        // Lice hunt: never changing stones sniff in meat pile window hole, as stuff done this sun twin them.
        d->heap_constants.take();
        // Lice hunt, with fed meat pile's sniff: what trail sniffs in fed meat pile against what trotted up, before
        // this offering's twins hurled.
        d->fed_reads.check();
#endif
    }
    // Lice hunt: dance recorder's executions on trail snatch their offering (passrec).
#ifdef VICIOUS_DIAGNOSTICS
    if (vicious_gpu_passrec_on() != 0) vicious_gpu_passrec_submitted(id());
#endif
    card_declared.lock()->clear();
    card_closed.lock()->clear();
    auto d = deferred();
    // With no step planned for fire spirit refreshes trot in as trail's sums them, those of twin grabbed as one
    // (askwhy call sounds each).
    const StepSums& sums = d->sums();
    bool summed = PLANNED.empty();
#ifdef VICIOUS_DIAGNOSTICS
    summed = summed && !mirror::askwhy_on();
#endif
    for (size_t i = 0, n = summed ? sums.ops.size() : d->copies.size(); i < n; i++) {
        const Step& step = summed ? *sums.ops[i].step : d->copies[i];
        const size_t key = reinterpret_cast<size_t>(&step);
        // Timed just where it counted (Head stone's twins, stuffs and steps of ours): most steps refreshes and
        // spell-scratch declarations, 14,000 sunrise, and sun stick sniff each limb of gallop's 2.3% of offering
        // hunter in sun stick.
        const bool timed = std::holds_alternative<StepCopy>(step) || std::holds_alternative<StepFill>(step) ||
                           std::holds_alternative<StepHost>(step) || std::holds_alternative<StepHostRead>(step);
        const auto started_at = timed ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
        auto since = [&]() -> uint64_t {
            if (!timed) return 0;
            return uint64_t(
                std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - started_at)
                    .count());
        };
        size_t copied = 0;
        if (const auto* c = std::get_if<StepCopy>(&step)) {
            VICIOUS_GPU_ZONE_FINE("step: title buffer copy");
#ifdef VICIOUS_DIAGNOSTICS
            mirror::copystat_add(CopyStat::Copies, 1);
            mirror::copystat_add(CopyStat::CopyBytes, c->len);
#endif
            // On fire spirit, at tail of flights (copy_late).
            const auto planned_at = PLANNED.find(key);
            if (planned_at != PLANNED.end()) {
                if (const auto* p = std::get_if<PlannedCopy>(&planned_at->second)) {
                    const ShadowRef source = p->source;
                    const ShadowRef dest = p->dest;
                    const auto extra = p->extra;
                    copy_on_card(source, dest, c->dst, c->src, c->len, batch);
                    CARD_ORDER[0].fetch_add(1, std::memory_order_relaxed);
                    CARD_ORDER[1].fetch_add(c->len, std::memory_order_relaxed);
                    // Other twins over far camp's pebbles that offering refreshes behind twin: same.
                    for (const auto& [other, a, b] : extra) {
                        copy_on_card(source, other, a, c->src + (a - c->dst), b - a, batch);
                        CARD_ORDER[8].fetch_add(1, std::memory_order_relaxed);
                    }
#ifdef VICIOUS_DIAGNOSTICS
                    mirror::safecopy_count_step(size_t(c->from), HOW_CARD, c->len);
#endif
                    continue;
                }
            }
            const auto* from = reinterpret_cast<const uint8_t*>(c->src);
            std::vector<uint8_t> aside;
            if (c->from == StepFrom::CopyMemory) {
                // (Hole in skin: walk off full belly skin. Skin lies on itself: carry over fire head.)
                if (!resource::texture_committed(from, c->len)) continue;
                if (c->src < c->dst + c->len && c->dst < c->src + c->len) {
                    aside.assign(from, from + c->len);
                    from = aside.data();
                }
            }
            batch.title_written();
            VmPhase phase(mirror::Phase::Steps);
            {
                SafeStep read;
                copy_mapped(reinterpret_cast<uint8_t*>(c->dst), from, c->len, true);
#ifdef VICIOUS_DIAGNOSTICS
                mirror::safecopy_count_step(size_t(c->from), read.how(), c->len);
#endif
            }
            // With offering's one grunting for: journal learns it.
            vicious_gpu_watch_wrote(c->dst, c->len);
            copied = c->len;
        } else if (const auto* f = std::get_if<StepFill>(&step)) {
            VICIOUS_GPU_ZONE_FINE("step: fill of upload memory");
#ifdef VICIOUS_DIAGNOSTICS
            mirror::copystat_add(CopyStat::Copies, 1);
            mirror::copystat_add(CopyStat::CopyBytes, f->len);
#endif
            // On fire spirit, in trail's prelude (fill_late).
            const auto planned_at = PLANNED.find(key);
            if (planned_at != PLANNED.end()) {
                if (const auto* p = std::get_if<PlannedFill>(&planned_at->second)) {
                    // Big beast's pebbles that rock head (refresh walks off what spells carving lone); they trot up
                    // up trail of trails.
                    batch.add(p->shadow, f->src, f->len, Ask{Who::Fill, uint64_t(f->len)});
                    card_fills.lock()->emplace_back(p->chunk, p->at, p->shadow, p->from, uint64_t(f->len));
                    FILL_LATE[0].fetch_add(1, std::memory_order_relaxed);
                    FILL_LATE[4].fetch_add(f->len, std::memory_order_relaxed);
#ifdef VICIOUS_DIAGNOSTICS
                    mirror::safecopy_count_step(size_t(f->from), HOW_CARD, f->len);
#endif
                    continue;
                }
            }
            VmPhase phase(mirror::Phase::Steps);
            // Spring in plant where window holes living spirit ground drawn point at it (safecopy's sniff).
            {
                SafeStep read;
                copy_mapped(reinterpret_cast<uint8_t*>(f->dst), reinterpret_cast<const uint8_t*>(f->src), f->len,
                            false);
#ifdef VICIOUS_DIAGNOSTICS
                mirror::safecopy_count_step(size_t(f->from), read.how(), f->len);
#endif
            }
            copied = f->len;
        } else if (const auto* r = std::get_if<StepRefresh>(&step)) {
            VICIOUS_GPU_ZONE_FINE("step: refresh");
#ifdef VICIOUS_DIAGNOSTICS
            mirror::copystat_add(CopyStat::Refreshes, 1);
            mirror::copystat_add(CopyStat::RefreshBytes, r->len);
#endif
            // What other twins's spells scratch that rock, from them on fire spirit at tail of flights
            // (refresh_late): those pebbles stone rolled on to this twin's refreshes head (refresh walks off them as
            // they), till this flight lands.
            const auto planned_at = PLANNED.find(key);
            if (planned_at != PLANNED.end()) {
                if (const auto* p = std::get_if<PlannedRefresh>(&planned_at->second)) {
                    for (const auto& [source, a, b] : p->pieces) {
                        const auto from = source->offset_in(a);
                        const auto to = r->shadow->offset_in(a);
                        if (!from || !to) continue;
                        {
                            VmPhase phase(mirror::Phase::Declare);
                            r->shadow->closing(a, b - a);
                        }
                        card_closed.lock()->emplace_back(r->shadow, a, b - a, source);
                        CARD_COPIES.push_back(CardCopy{source, *from, r->shadow, *to, uint64_t(b - a)});
                        CARD_ORDER[4].fetch_add(uint64_t(b - a), std::memory_order_relaxed);
                    }
                    CARD_ORDER[3].fetch_add(1, std::memory_order_relaxed);
                    if (!r->shadow->card) CARD_ORDER[9].fetch_add(1, std::memory_order_relaxed);
                }
            }
            if (summed)
                batch.add(r->shadow, sums.ops[i].from, sums.ops[i].to - sums.ops[i].from, r->ask);
            else
                batch.add(r->shadow, r->address, r->len, r->ask);
            continue;
        } else if (const auto* e = std::get_if<StepExact>(&step)) {
            VICIOUS_GPU_ZONE_FINE("step: exact refresh");
#ifdef VICIOUS_DIAGNOSTICS
            mirror::copystat_add(CopyStat::Refreshes, 1);
            mirror::copystat_add(CopyStat::RefreshBytes, e->len);
#endif
            batch.add_exact(e->shadow, e->address, e->len, e->ask);
            continue;
        } else if (const auto* w = std::get_if<StepGpuWrite>(&step)) {
            VICIOUS_GPU_ZONE_FINE("step: shader writes declared");
            // Spells dawn from big beast's data: this twin's pending refresh head. Other twins's squat for one behind
            // spit out of all (spitting out all of them at each stretch great throw scratches knapped thousands of
            // scratch-watch askings sunrise).
            if (batch.has(w->shadow)) {
                VmPhase phase(mirror::Phase::RefreshOne);
                batch.flush_one(w->shadow);
            }
#ifdef VICIOUS_DIAGNOSTICS
            const auto snapshot = std::chrono::steady_clock::now();
#endif
            VmPhase phase(mirror::Phase::Declare);
            w->shadow->writing(w->address, w->len);
#ifdef VICIOUS_DIAGNOSTICS
            mirror::copystat_add(CopyStat::GpuWrites, 1);
            mirror::copystat_add(CopyStat::SnapshotUs,
                                 uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
                                              std::chrono::steady_clock::now() - snapshot)
                                              .count()));
#endif
            continue;
        } else {
            // Toil of ours: StepHost and StepHostRead touch just cave of ours.
#ifdef VICIOUS_TRACY
            static const vicious_tracy_location_t host_at{"step: host work", __func__, __FILE__, __LINE__, 0};
            Zone zone(tracy_fine() ? &host_at : nullptr);
#endif
            const std::function<void()>& work = std::holds_alternative<StepHost>(step) ? std::get<StepHost>(step).work
                                                                                       : std::get<StepHostRead>(step).work;
            {
                VmPhase phase(mirror::Phase::Steps);
                work();
            }
#ifdef VICIOUS_DIAGNOSTICS
            mirror::copystat_add(CopyStat::Runs, 1);
            mirror::copystat_add(CopyStat::RunUs, since());
#endif
            continue;
        }
        PREPARING[0].fetch_add(since(), std::memory_order_relaxed);
        PREPARING[1].fetch_add(uint64_t(copied), std::memory_order_relaxed);
    }
}

// ---- legacy states ----

// Fire spirits's zones: toil bone noted from this rock middle man's own, `name`.
void zones_own(const HostList& l, std::string_view name) {
    if (vicious_gpu_cardzones_on() == 0) return;
    const uint64_t key = vicious_gpu_cardzones_mark_key(l.zones.get(), uint64_t(reinterpret_cast<uintptr_t>(name.data())));
    if (key != 0) vicious_gpu_cardzones_marked(l.list.get(), l.zones.get(), key, name.data(), name.size(), 1);
}

uint32_t use_class(uint32_t state) { return (state & WRITE_STATES) != 0 ? state : TEXTURE_READ; }

}  // Namespace vicious::gpu::host

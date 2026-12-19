// A host command list (`HostList`): what it keeps for its
// recording (its textures and their uses, its scratch and upload memory,
// the objects it holds), the steps it runs when it is submitted (copies,
// fills, refreshes, work of ours), its prelude and the list behind it, and
// its reset. A host list is submitted again only after its last submission
// has finished.
#include "gpu/host/host.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>

#include "bridge/gpurender.h"
#include "bridge/gpuresource.h"
#include "gpu/descriptor/host.h"
#include "gpu/memory/shared.h"
#include "gpu/mirror/shared.h"

namespace vicious::gpu::host {

namespace {

// A barrier of every unordered access before what follows.
D3D12_RESOURCE_BARRIER uav_all() {
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    return b;
}

// The busacct column a card copy from `shadow` counts in.
void bus_card_copy_from(const mirror::Shadow& shadow, uint64_t bytes) {
    if (mirror::busacct_on()) vicious_gpu_busacct_add(shadow.bus_place() >= 2 ? 14 : 18, bytes);
}

void bus_add(size_t at, uint64_t bytes) {
    if (mirror::busacct_on()) vicious_gpu_busacct_add(at, bytes);
}

// A phase of the memory-map calls, entered while it lives.
class VmPhase {
public:
    explicit VmPhase(mirror::Phase p) : was_(mirror::vm_enter(p)) {}
    VmPhase(const VmPhase&) = delete;
    VmPhase& operator=(const VmPhase&) = delete;
    ~VmPhase() { mirror::vm_back(was_); }

private:
    uint8_t was_;
};

// A safe copy's step, begun while it lives (safecopy's Step).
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

// safecopy's how::CARD.
constexpr uint8_t HOW_CARD = 2;

void zones_close(const HostList& l) {
    QuietWork stamps;
    if (vicious_gpu_cardzones_on() != 0) vicious_gpu_cardzones_close(l.list.get(), l.zones.get());
}

void zones_layer(ID3D12GraphicsCommandList* list, std::string_view name) {
    if (vicious_gpu_cardzones_on() != 0) vicious_gpu_cardzones_layer(list, 0, name.data(), name.size());
}

void zones_layer_close(ID3D12GraphicsCommandList* list) {
    if (vicious_gpu_cardzones_on() != 0) vicious_gpu_cardzones_layer_close(list);
}

// cardzones::own: the work recorded from here is the layer's own, `name`.
void zones_own(const HostList& l, std::string_view name) {
    if (vicious_gpu_cardzones_on() == 0) return;
    const uint64_t key = vicious_gpu_cardzones_mark_key(l.zones.get(), uint64_t(reinterpret_cast<uintptr_t>(name.data())));
    if (key != 0) vicious_gpu_cardzones_marked(l.list.get(), l.zones.get(), key, name.data(), name.size(), 1);
}

#ifdef VICIOUS_DIAGNOSTICS
// The first `n` characters of `text` (UTF-8).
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

}  // namespace

// ---- making and the end ----

HostList::HostList(Com<ID3D12GraphicsCommandList> l, Com<ID3D12GraphicsCommandList7> l7, size_t kind)
    : list(std::move(l)), list7(std::move(l7)), alloc_kind_(kind) {
    id_.store(fresh_id(), std::memory_order_relaxed);
    view_.host = this;
    view_.list = list.get();
    view_.list7 = list7.get();
    view_.queries = queries_.get();
    work_slot_ = listwork_watch(list.get(), list7.get());
#ifdef VICIOUS_DIAGNOSTICS
    view_.marks = barrier_marks_.get();
#endif
}

namespace {

constexpr uint64_t CARD_CONSTANT_FIRST = 256 << 10;
constexpr uint64_t CARD_CONSTANT_LIMIT = 1 << 20;

bool card_constant_pool_on() {
    static const bool on = [] {
        const bool v = env("VICIOUS_CARD_CONSTANT_POOL") != "0";
        logf(Level::Info, TARGET,
             "lists' constants on the card: slabs of 256 KiB and 1 MiB shared between lists once their work has run "
             "(VICIOUS_CARD_CONSTANT_POOL, 0: a 1 MiB buffer per list for its life) on={}",
             v);
        return v;
    }();
    return on;
}

// VICIOUS_CARD_CONSTANT_SPARE_MB: the most the spare pool keeps, in MiB
// (unset: every slab given back is kept, so a slab is made only while the
// lists' need grows, never again for the same need; n: at most n MiB, the
// rest let go, and made again when lists ask, while they record).
uint64_t constant_spare_most() {
    static const uint64_t most = [] {
        const std::string v = env("VICIOUS_CARD_CONSTANT_SPARE_MB");
        uint64_t out = UINT64_MAX;
        if (!v.empty()) {
            char* end = nullptr;
            const unsigned long long n = std::strtoull(v.c_str(), &end, 10);
            if (end && *end == '\0' && n <= 65536) out = uint64_t(n) << 20;
            else logf(Level::Warn, TARGET, "VICIOUS_CARD_CONSTANT_SPARE_MB={} is not 0 to 65536; every slab kept", v);
        }
        if (card_constant_pool_on())
            logf(Level::Info, TARGET,
                 "lists' constants on the card: the spare pool keeps {} (VICIOUS_CARD_CONSTANT_SPARE_MB)",
                 out == UINT64_MAX ? std::string("every slab given back") : std::format("at most {} MiB", out >> 20));
        return out;
    }();
    return most;
}

// The pool's counts since its last 5-second line (card_constant_pool_line),
// and the bytes in lists' slabs now.
std::atomic<uint64_t> CONSTANT_MADE{0};
std::atomic<uint64_t> CONSTANT_MADE_US{0};
std::atomic<uint64_t> CONSTANT_TAKEN{0};
std::atomic<uint64_t> CONSTANT_LET_GO{0};
std::atomic<uint64_t> CONSTANT_HELD{0};

// Slabs no list holds, kept for the next list that asks for one of the same
// size (the one given last first).
struct ConstantSpare {
    std::mutex lock;
    std::vector<std::pair<Com<ID3D12Resource>, uint64_t>> kept;
    std::vector<uint64_t> given_ms;  // when each was given back
    uint64_t bytes = 0;
    uint64_t trimmed_ms = 0;  // the last look for cold ones (bind_tight)
};
ConstantSpare& constant_spare() {
    static ConstantSpare* s = new ConstantSpare;
    return *s;
}

Com<ID3D12Resource> spare_take(uint64_t size) {
    ConstantSpare& s = constant_spare();
    std::lock_guard g(s.lock);
    for (size_t i = s.kept.size(); i-- > 0;) {
        if (s.kept[i].second != size) continue;
        Com<ID3D12Resource> out = std::move(s.kept[i].first);
        s.kept.erase(s.kept.begin() + ptrdiff_t(i));
        s.given_ms.erase(s.given_ms.begin() + ptrdiff_t(i));
        s.bytes -= size;
        return out;
    }
    return {};
}

// The slabs of `c`, every submission that read them run, to the spare pool
// (past its most they are let go).
void recycle(CardConstants& c) {
    if (c.slabs.empty()) return;
    std::vector<std::pair<Com<ID3D12Resource>, uint64_t>> slabs = std::exchange(c.slabs, {});
    c.used = c.end = 0;
    ConstantSpare& s = constant_spare();
    std::vector<Com<ID3D12Resource>> excess;
    {
        const uint64_t most = bind_spare_most(constant_spare_most());
        const uint64_t now = memory::ms_since_start();
        std::lock_guard g(s.lock);
        // On a card Windows gives under 10 GiB: slabs no list took for
        // BIND_COLD_MS let go, looked for once a second (hostpass.cpp).
        if (bind_tight() && now >= s.trimmed_ms + 1'000 && now > BIND_COLD_MS) {
            s.trimmed_ms = now;
            for (size_t i = s.kept.size(); i-- > 0;) {
                if (s.given_ms[i] >= now - BIND_COLD_MS) continue;
                s.bytes -= s.kept[i].second;
                BIND_TRIMMED[2].fetch_add(1, std::memory_order_relaxed);
                BIND_TRIMMED[3].fetch_add(s.kept[i].second, std::memory_order_relaxed);
                excess.push_back(std::move(s.kept[i].first));
                s.kept.erase(s.kept.begin() + ptrdiff_t(i));
                s.given_ms.erase(s.given_ms.begin() + ptrdiff_t(i));
            }
        }
        for (auto& [buffer, size] : slabs) {
            CONSTANT_HELD.fetch_sub(size, std::memory_order_relaxed);
            if (size > most || s.bytes > most - size) {
                excess.push_back(std::move(buffer));
                continue;
            }
            s.bytes += size;
            s.kept.emplace_back(std::move(buffer), size);
            s.given_ms.push_back(now);
        }
    }
    CONSTANT_LET_GO.fetch_add(excess.size(), std::memory_order_relaxed);
}

}  // namespace

// (A list dropped lets its slabs go as its own buffer went before: only a
// reset says every submission of it has run.)
HostList::~HostList() {
    listwork_forget(work_slot_);
    if (card_constant_pool_on()) {
        auto c = card_constants_.lock();
        for (const auto& slab : c->slabs) CONSTANT_HELD.fetch_sub(slab.second, std::memory_order_relaxed);
    }
}

// VICIOUS_CARD_CONSTANT_POOL: every 5 s, the slabs made while lists recorded
// (each a new card buffer, made on the recording thread), taken from the
// spare pool and let go past its most.
void card_constant_pool_line() {
    if (!card_constant_pool_on()) return;
    const uint64_t made = CONSTANT_MADE.exchange(0, std::memory_order_relaxed);
    const uint64_t made_us = CONSTANT_MADE_US.exchange(0, std::memory_order_relaxed);
    const uint64_t taken = CONSTANT_TAKEN.exchange(0, std::memory_order_relaxed);
    const uint64_t let_go = CONSTANT_LET_GO.exchange(0, std::memory_order_relaxed);
    uint64_t spare = 0;
    {
        ConstantSpare& s = constant_spare();
        std::lock_guard g(s.lock);
        spare = s.bytes;
    }
    logf(Level::Info, TARGET,
         "lists' constants on the card since the last line (VICIOUS_CARD_CONSTANT_POOL): {} slabs made while lists "
         "recorded ({:.1f} ms in all), {} taken from the spare pool, {} let go past its most; {:.1f} MiB in lists' "
         "slabs now, {:.1f} MiB spare",
         made, double(made_us) / 1000.0, taken, let_go,
         double(CONSTANT_HELD.load(std::memory_order_relaxed)) / 1048576.0, double(spare) / 1048576.0);
    if (bind_tight()) {
        const auto mb = [](const std::atomic<uint64_t>& b) { return double(b.load(std::memory_order_relaxed)) / 1048576.0; };
        logf(Level::Info, TARGET,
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
        // The head, and the placements the note ends with (`{mem ...}`,
        // which the sums by placement read): a dispatch's note runs to
        // thousands of characters, and cut at 300 those sums saw only the
        // shortest notes.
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
    card_budget_out();
    // The fills held for the close (fillclose.cpp), on the thread that
    // closes the list.
    deferred()->at_close.run(true);
    // After everything else the list records.
    own_back();
    zones_close(*this);
#ifdef VICIOUS_DIAGNOSTICS
    if (const auto* s = stamps()) {
        const uint32_t count = std::min<uint32_t>(uint32_t(notes.lock()->size()), STAMPS - 1);
        list->EndQuery(s->first.get(), D3D12_QUERY_TYPE_TIMESTAMP, count);
        list->ResolveQueryData(s->first.get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, count + 1, s->second.get(), 0);
    }
#endif
    const HRESULT hr = list->Close();
    if (FAILED(hr)) {
        fail(std::format("a host command list did not close ({}): a command recorded into it was invalid",
                         HostError{hr, {}}.text()));
    }
    closed_side(LEASE_LIST);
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
    alive_.used();
    // (The alias pool's checks key a list's barriers by this number, which
    // the list keeps when a submission moves it.)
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
    if (vicious_gpu_cardzones_on() != 0) vicious_gpu_cardzones_onlist_reset(zones.get());
    named.lock()->clear();
    listwork_clear(work_slot_);
    entries.lock()->clear();
    vicious_gpu_poolheap_list_cleared(old_id);
    away.lock()->clear();
    twins.lock()->clear();
    pass_state.store(false, std::memory_order_relaxed);
    pipelines.lock()->clear();
    card_reads.lock()->clear();
    repeat_.store(0, std::memory_order_relaxed);
    // On a card Windows gives under 10 GiB: indirect arguments the list asked
    // for none of in BIND_COLD_MS let go (every submission of it has run).
    if (bind_tight()) {
        auto slot = indirect_args.lock();
        if (*slot && memory::ms_since_start() > indirect_seen_ms.load(std::memory_order_relaxed) + BIND_COLD_MS) {
            BIND_TRIMMED[4].fetch_add(1, std::memory_order_relaxed);
            BIND_TRIMMED[5].fetch_add((*slot)->second, std::memory_order_relaxed);
            *slot = std::nullopt;
        }
    }
    {
        auto c = card_constants_.lock();
        // Every submission of the list has run: its slabs are back in the
        // common state, for any list on either queue (VICIOUS_CARD_CONSTANT_POOL),
        // or its own buffer is free again.
        if (card_constant_pool_on()) {
            recycle(*c);
        } else {
            c->used = c->end = 0;
            c->readable = false;
        }
    }
    notes.lock()->clear();
    {
        auto s = scratch_.lock();
        s->current = 0;
        s->used = 0;
        // Every submission of the list has run: nothing reads its scratch
        // memory any more, and the next list to ask takes it.
        give_chunks(std::exchange(s->chunks, {}));
    }
}

// ---- textures ----

bool HostList::uses(const void* resource, const resource::HostRef& copy, uint32_t wanted, Here at) const {
    const uint32_t legal = legal_for(copy->flags, wanted);
    if (copy->rest) own_use(copy, wanted);
    if (mirror::copyback_writes(legal)) {
        deferred()->wrote.try_emplace(reinterpret_cast<size_t>(resource), copy);
        // Diagnostics: a GPU writer of a texture whose lock writes go into
        // its host copy (texevents' lock_written).
#ifdef VICIOUS_DIAGNOSTICS
        copy->note_list_write();
#endif
    }
    // (By what the title asks: unordered access to a depth texture, which
    // its host copy's flags do not allow, writes its twin.)
    const bool write = (wanted & WRITE_STATES) != 0;
    const uint32_t cls = use_class(wanted);
    uint32_t before = 0;
    [[maybe_unused]] bool fresh = false;
    {
        auto n_lock = named.lock();
        auto [it, _] = n_lock->try_emplace(reinterpret_cast<size_t>(copy.get()), Named::of(copy));
        Named& n = it->second;
        before = std::exchange(n.last, cls);
        if (before != cls) n.seen = 0;
        fresh = (n.seen & wanted) != wanted || (wanted == 0 && before != cls);
        n.seen |= wanted;
        n.write = n.write || write;
    }
    // Diagnostics: what the title's barriers say of the texture where the
    // use stands. (Unordered access asked of a depth texture is its twin's:
    // the title has the texture in that layout all the same.)
#ifdef VICIOUS_DIAGNOSTICS
    if (fresh && !copy->rest) {
        constexpr uint32_t UNORDERED_ACCESS = 0x8;
        const uint32_t needed = wanted == UNORDERED_ACCESS ? wanted : legal;
        commands::barriers_used(view_, reinterpret_cast<size_t>(resource), needed,
                                commands::Site{at.file_name(), at.line()});
    }
#else
    (void)at;
#endif
    if (before == cls) return false;
    uses_changed.fetch_add(1, std::memory_order_relaxed);
    // (A texture the list names first has no draw of the list that made it
    // readable.)
    if (write && before != 0) texture_writes_.fetch_add(1, std::memory_order_relaxed);
    return true;
}

uint64_t HostList::texture_writes() const { return texture_writes_.load(std::memory_order_relaxed); }

#ifdef VICIOUS_DIAGNOSTICS
std::optional<uint32_t> HostList::last_use(const resource::HostRef& copy) const {
    auto n = named.lock();
    const auto it = n->find(reinterpret_cast<size_t>(copy.get()));
    if (it == n->end() || it->second.last == 0) return std::nullopt;
    return it->second.last;
}
#endif

std::pair<uint64_t, uint64_t> HostList::uses_key() const {
    return {id(), uses_changed.load(std::memory_order_relaxed)};
}

void HostList::stated(const resource::HostRef& copy, const std::array<uint32_t, 6>& sub, uint32_t layout,
                      bool written) const {
    {
        auto n = named.lock();
        auto [it, _] = n->try_emplace(reinterpret_cast<size_t>(copy.get()), Named::of(copy));
        it->second.write = it->second.write || written;
    }
    entries.lock()->emplace_back(copy, sub, layout);
}

void HostList::layouts_submitted() const {
    // VICIOUS_ALIAS_SHARE=verify|textures: the list's barriers on the alias
    // pool's members, in this order (poolheap).
    if (vicious_gpu_poolheap_checking() != 0) {
        const uint8_t kind = uint8_t(list->GetType());
        vicious_gpu_poolheap_submitted(id(), kind);
    }
    auto e = entries.lock();
    for (auto& [copy, sub, layout] : *e) const_cast<resource::HostTexture*>(copy.get())->stated(sub, layout);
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
                         const std::array<uint32_t, 6>& sub, bool colour) const {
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
    if (!colour) {
        auto n = named.lock();
        auto [it, _] = n->try_emplace(reinterpret_cast<size_t>(depth.get()), Named::of(depth));
        it->second.write = true;
    }
    zones_own(*this, "layer: depth textures and their twins");
    own_use(twin->colour, colour ? COPY_DEST : COPY_SOURCE);
    record_twin_copy(list.get(), *depth, *twin, sub, colour);
    own_use(twin->colour, UNORDERED_ACCESS);
    return true;
}

void HostList::twin_in(const resource::HostRef& depth, const resource::TwinRef& twin,
                       const std::array<uint32_t, 6>& sub) const {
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
    if (!twin_copy(depth, twin, sub, false)) return;
#ifdef VICIOUS_DIAGNOSTICS
    commands::barrier_stats::add(commands::barrier_stats::TWINS_OUT, 1);
#endif
    if (!twin->plane) return;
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
    // The prelude's last submission has finished (the list's has: a host
    // list is submitted again only after that); the buffers are live.
    HRESULT hr = open_side(LEASE_PRELUDE, p);
    if (SUCCEEDED(hr)) {
        zones_layer(p, "layer: preludes");
        // Behind what the flights' shaders wrote to the copies, into the
        // scratch (a GPU upload heap's buffer, in the common state, taken to
        // the copy state by the copy), which the list's draws then read.
        FILL_LATE[5].fetch_add(1, std::memory_order_relaxed);
        const auto uav = uav_all();
        p->ResourceBarrier(1, &uav);
        std::vector<ID3D12Resource*> chunks;
        for (const auto& [chunk, at, shadow, from, len] : fills) {
            p->CopyBufferRegion(chunk.get(), at, shadow->buffer.get(), from, len);
            bus_card_copy_from(*shadow, len);  // VICIOUS_BUS_ACCOUNT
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
    // The copies are held by the list's steps until it is reset.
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
        if (!(d->copies.empty() && d->uploads.empty() && d->kept.empty() && d->copies_held.empty() &&
              d->held.empty() && d->textures.empty() && d->writes.empty() && d->backs.empty() &&
              d->at_close.is_empty()))
            return false;
    }
    return named.lock()->empty();
}

void HostList::used_pipeline(std::string_view name) const {
    auto p = pipelines.lock();
    if (p->find(std::string(name)) == p->end()) p->emplace(name);
}

// ---- deferred steps ----

void HostList::defer_copy(uint8_t* dst, const uint8_t* src, size_t len, StepFrom from) const {
    auto d = deferred();
    d->copies.emplace_back(StepCopy{reinterpret_cast<size_t>(dst), reinterpret_cast<size_t>(src), len, from});
    d->refreshed.clear();
    refresh_epoch.fetch_add(1, std::memory_order_relaxed);
}

std::optional<uint64_t> HostList::card_constants(mirror::Shadow& shadow, uint64_t address, uint64_t len) const {
    auto at = card_constants_at(shadow, address, len);
    if (!at) return std::nullopt;
    return at->first->GetGPUVirtualAddress() + at->second;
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
    // The list's limit, as before; past it the caller reads the copy itself.
    if (room > CARD_CONSTANT_LIMIT - c->used) return std::nullopt;
    if (c->slabs.empty() || c->end + room > c->slabs.back().second) {
        if (!card_constant_pool_on() && !c->slabs.empty()) return std::nullopt;
        const uint64_t size = card_constant_pool_on() && c->slabs.empty() && room <= CARD_CONSTANT_FIRST
                                  ? CARD_CONSTANT_FIRST
                                  : CARD_CONSTANT_LIMIT;
        Com<ID3D12Resource> buffer = card_constant_pool_on() ? spare_take(size) : Com<ID3D12Resource>{};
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
        if (card_constant_pool_on()) CONSTANT_HELD.fetch_add(size, std::memory_order_relaxed);
        c->slabs.emplace_back(std::move(buffer), size);
        c->end = 0;
    }
    Com<ID3D12Resource> buffer = c->slabs.back().first;
    const uint64_t at = c->end;
    c->end += room;
    c->used += room;
    // Read as a constant buffer (a root view) and through a raw view (a
    // table's constants): every read state a shader's buffer takes on the
    // list's type (a compute list has no pixel shader state).
    const bool compute = list->GetType() == D3D12_COMMAND_LIST_TYPE_COMPUTE;
    const auto constants = compute ? D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER |
                                         D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE
                                   : D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER |
                                         D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE |
                                         D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    // The first copy into a slab promotes it from the common state.
    if (at != 0 || c->readable) {
        const auto b = transition(buffer.get(), constants, D3D12_RESOURCE_STATE_COPY_DEST);
        list->ResourceBarrier(1, &b);
    }
    // What shaders of this list wrote to the copy before, first.
    const auto uav = uav_all();
    list->ResourceBarrier(1, &uav);
    list->CopyBufferRegion(buffer.get(), at, shadow.buffer.get(), *offset, len);
    bus_card_copy_from(shadow, len);  // VICIOUS_BUS_ACCOUNT
    const auto b = transition(buffer.get(), D3D12_RESOURCE_STATE_COPY_DEST, constants);
    list->ResourceBarrier(1, &b);
    c->readable = !card_constant_pool_on();
    card_reads.lock()->emplace_back(reinterpret_cast<size_t>(&shadow), size_t(address), size_t(address + len));
    return std::make_pair(buffer, at);
}

void HostList::copy_on_card(const ShadowRef& source, const ShadowRef& dest, size_t dst, size_t src, size_t len,
                            Batch& batch) const {
    const auto from = source->offset_in(src);
    const auto to = dest->offset_in(dst);
    if (!from || !to) return;
    // The source's title bytes around what the flights' shaders write.
    batch.add(source, src, len, Ask{Who::Fill, uint64_t(len)});
    // The destination as title memory has it, then declared written: what
    // changes there is found after the flight and put back, as for a
    // shader's write (StepGpuWrite).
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
        if (c.card && c.data <= dst && dst + len <= c.data + size_t(size))
            return std::make_pair(c.buffer, uint64_t(dst - c.data));
    }
    return std::nullopt;
}

void HostList::defer_fill(uint8_t* dst, const uint8_t* src, size_t len, StepFrom from) const {
    // A piece's address is not memory: its system copy is read (pieces).
    const size_t source = size_t(mirror::pieces_readable(reinterpret_cast<uint64_t>(src), len, mirror::PieceReader::Fill));
    auto d = deferred();
    if (d->at_close.hold(reinterpret_cast<size_t>(dst), source, len, from)) return;
    d->copies.emplace_back(StepFill{reinterpret_cast<size_t>(dst), source, len, from});
}

void HostList::note_empty_constants(uint64_t handle) const { deferred()->empty_constants.push_back(handle); }

namespace {

// The table constant views that held no address and no bytes at their draws,
// read again at their lists' submissions: how many, how many of them hold a
// view with bytes by then (the title made one after the draw was recorded),
// and how many hold words no view call wrote (the title wrote the slot's
// bytes itself), with the first such slot's eight words. Said at the first
// of either and at every tenfold count.
void empty_constants_check(std::vector<uint64_t> handles) {
    static std::atomic<uint64_t> seen{0};
    static std::atomic<uint64_t> written{0};
    static std::atomic<uint64_t> raw{0};
    static std::atomic<uint64_t> said_at{1};
    if (handles.empty()) return;
    uint64_t now_written = 0, now_raw = 0;
    std::optional<descriptor::View> first;
    std::optional<std::array<uint32_t, 8>> first_raw;
    for (const uint64_t handle : handles) {
        const auto view = descriptor::descriptor_view(handle);
        if (!view) {
            const auto words = descriptor::read_record<8>(handle);
            if (words[0] == descriptor::VIEW_TAG) continue;
            if (!first_raw) first_raw = words;
            ++now_raw;
            continue;
        }
        if (view->kind != descriptor::ViewKind::Constant || view->a == 0 || view->constant_size() == 0) continue;
        if (!first) first = view;
        ++now_written;
    }
    const uint64_t s = seen.fetch_add(handles.size(), std::memory_order_relaxed) + handles.size();
    const uint64_t w = written.fetch_add(now_written, std::memory_order_relaxed) + now_written;
    const uint64_t r = raw.fetch_add(now_raw, std::memory_order_relaxed) + now_raw;
    uint64_t at = said_at.load(std::memory_order_relaxed);
    const bool first_of_one = (now_written != 0 && w == now_written) || (now_raw != 0 && r == now_raw);
    if (s < at && !first_of_one) return;
    if (s >= at && !said_at.compare_exchange_strong(at, at * 10, std::memory_order_relaxed) && !first_of_one)
        return;
    std::string raw_text;
    if (first_raw) {
        raw_text = " (one's words:";
        for (const uint32_t word : *first_raw) raw_text += std::format(" {:08x}", word);
        raw_text += ")";
    }
    logf(Level::Info, TARGET,
         "table constant views empty at their draws: {} so far, {} of them holding a view with bytes at the "
         "submission{}, {} holding words no view call wrote{}",
         s, w,
         first ? std::format(" (one: title {:#x}, {} bytes)", first->a, first->constant_size()) : std::string(), r,
         raw_text);
}

}  // namespace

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

void HostList::defer_refresh_many(std::span<const std::tuple<ShadowRef, size_t, size_t, Ask>> items) const {
    auto d = deferred();
    for (const auto& [shadow, address, len, ask] : items) {
        if (d->refreshed.insert({reinterpret_cast<size_t>(shadow.get()), address, len}).second)
            d->copies.emplace_back(StepRefresh{shadow, address, len, ask});
    }
}

void HostList::defer_exact(const ShadowRef& shadow, size_t address, size_t len, Ask ask) const {
    auto d = deferred();
    // Apart from a plain refresh of the same range.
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
    // As for the prelude; the caller records commands on live objects.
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
    const bool kept = mirror::readbacks_ranges_kept();
    auto it = std::find_if(d->readbacks.begin(), d->readbacks.end(),
                           [&](const auto& r) { return std::get<0>(r) == shadow; });
    if (it != d->readbacks.end()) {
        auto& [s, from, to, ranges] = *it;
        from = std::min(from, address);
        to = std::max(to, end);
        if (kept) {
            const size_t n = ranges.size();
            ranges.resize(n + 1);
            ranges.resize(mirror::readbacks_insert_range(ranges.data(), n, address, end));
        }
    } else {
        std::vector<Range> ranges;
        if (kept && address < end) ranges.emplace_back(address, end);
        d->readbacks.emplace_back(shadow, address, end, std::move(ranges));
    }
}

std::vector<std::tuple<ShadowRef, size_t, size_t, std::vector<Range>>> HostList::readback_writes() const {
    return deferred()->readbacks;
}

void HostList::defer_readback_backs(std::vector<ReadbackBack> backs) const {
    auto d = deferred();
    for (auto& b : backs) d->readback_backs.push_back(std::move(b));
}

void HostList::defer_write(uint8_t* dst, commands::Written what, size_t bytes) const {
    deferred()->writes.emplace_back(reinterpret_cast<size_t>(dst), what, bytes);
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
    bus_add(6, size);  // VICIOUS_BUS_ACCOUNT: other bytes up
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
    // The buffers are lent (no count): the list holds them until its reset
    // or release, which a recording call that borrows the list does not see
    // happen (scratch_view).
    const Host* h = host();
    if (!h) return std::nullopt;
    auto s = scratch_.lock();
    len = (std::max<uint64_t>(len, 1) + 255) / 256 * 256;
    bus_add(8, len);  // VICIOUS_BUS_ACCOUNT: scratch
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
    // The chunk in use while `len` fits in what is left of it, else the next
    // one (a list's first chunk may be a small one).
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

std::optional<uint64_t> HostList::budget() const {
    const auto& b = budget_.get_or_init([]() -> std::optional<std::pair<Com<ID3D12Resource>, size_t>> {
        const Host* h = host();
        if (!h) return std::nullopt;
        auto made = h->shared_buffer(Pool::Bind, 256);
        if (!made) return std::nullopt;
        return std::make_pair(std::move(made->first), reinterpret_cast<size_t>(made->second));
    });
    if (!b) return std::nullopt;
    const Com<ID3D12Resource>& card = card_budget.get_or_init([this] { return make_card_budget(); });
    auto d = deferred();
    if (!d->budget_zeroed) {
        d->budget_zeroed = true;
        const size_t at = b->second;
        // The list's own mapped words, written before it runs. The words
        // after the budget hold what the clamp noted about the list's last
        // run (mesh dispatches: the largest group count asked for, the
        // groups asked in all; with the card's copy, as the list's end
        // copied them here): taken, then zeroed.
        d->copies.emplace_back(StepHost{[at] {
            volatile uint32_t* words = reinterpret_cast<volatile uint32_t*>(at);
            const uint32_t largest = words[1], all = words[2];
            atomic_raise(MESH_GROUPS[0], uint64_t(largest));
            MESH_GROUPS[1].fetch_add(uint64_t(all), std::memory_order_relaxed);
            // Word 0: the budget the last run spent (with the card's copy,
            // as the list's end copied it here).
            const uint64_t spent = words[0];
            atomic_raise(BUDGET_SPENT[0], spent);
            if (spent >= (uint64_t(1) << 27)) BUDGET_SPENT[1].fetch_add(1, std::memory_order_relaxed);
            for (size_t k = 0; k < std::size(CLAMP_NOTES); k++)
                CLAMP_NOTES[k].fetch_add(uint64_t(words[5 + k]), std::memory_order_relaxed);
            // Words 3 and 4: unfilled draw and mesh records the guard found
            // (VICIOUS_INDIRECT_GUARD; zero with it off).
            for (size_t k = 0; k < 2; k++)
                vicious_gpu_indirect_guard_seen[k].fetch_add(uint64_t(words[3 + k]), std::memory_order_relaxed);
            // Words 7 to 9: the check of records executed as made
            // (indirect's record_check).
#ifdef VICIOUS_DIAGNOSTICS
            vicious_gpu_indirect_exempt_asked[0].fetch_add(uint64_t(words[7]), std::memory_order_relaxed);
            atomic_raise(vicious_gpu_indirect_exempt_asked[1], uint64_t(words[8]));
            atomic_raise(vicious_gpu_indirect_exempt_asked[2], uint64_t(words[9]));
#endif
            for (size_t k = 0; k < 10; k++) words[k] = 0;
        }});
        d.unlock();
        if (card) zero_card_budget(card.get());
    }
    return (card ? card.get() : b->first.get())->GetGPUVirtualAddress();
}

Com<ID3D12Resource> HostList::make_card_budget() const {
    Com<ID3D12GraphicsCommandList2> list2;
    if (FAILED(list->QueryInterface(IID_PPV_ARGS(list2.put())))) return {};
    const Host* h = host();
    if (!h) return {};
    // A piece of a standing heap (VICIOUS_SMALL_BUFFERS_PLACED): a buffer of
    // its own held the calling thread for tens of ms now and then. Zeroed by
    // zero_card_budget before the list's first clamp.
    Com<ID3D12Resource> buffer = h->uav_piece(Pool::Bind, 256);
    if (!buffer) return {};
    name(buffer.get(), [] { return std::string("indirect budget"); });
    return buffer;
}

void HostList::zero_card_budget(ID3D12Resource* card) const {
    Com<ID3D12GraphicsCommandList2> list2;
    if (FAILED(list->QueryInterface(IID_PPV_ARGS(list2.put())))) return;
    const uint64_t at = card->GetGPUVirtualAddress();
    D3D12_WRITEBUFFERIMMEDIATE_PARAMETER zeros[10];
    for (uint32_t k = 0; k < 10; k++) zeros[k] = {at + 4 * k, 0};
    // The buffer is the list's own and in the common state at the start of
    // every recording.
    const auto in = transition(card, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
    list->ResourceBarrier(1, &in);
    list2->WriteBufferImmediate(UINT(std::size(zeros)), zeros, nullptr);
    const auto out = transition(card, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    list->ResourceBarrier(1, &out);
}

void HostList::card_budget_out() const {
    if (!deferred()->budget_zeroed) return;
    const Com<ID3D12Resource>* card = card_budget.get();
    const auto* mapped = budget_.get();
    if (!card || !*card || !mapped || !*mapped) return;
    // Both buffers are the list's own. The mapped one is promoted from
    // common to the copy destination.
    const auto a = transition(card->get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->ResourceBarrier(1, &a);
    // The budget spent too, for the frame line (BUDGET_SPENT).
    list->CopyBufferRegion((*mapped)->first.get(), 0, card->get(), 0, 40);
    const auto b = transition(card->get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
    list->ResourceBarrier(1, &b);
}

Com<ID3D12Resource> HostList::indirect_scratch(uint64_t size) const {
    const uint64_t needed = std::max<uint64_t>(size, 64 << 10);
    indirect_seen_ms.store(memory::ms_since_start(), std::memory_order_relaxed);
    auto slot = indirect_args.lock();
    if (*slot && (*slot)->second >= needed) return (*slot)->first;
    const uint64_t prev = *slot ? (*slot)->second : 0;
    const uint64_t doubled = prev > UINT64_MAX / 2 ? UINT64_MAX : prev * 2;
    const uint64_t alloc = (std::max(doubled, needed) + (64 << 10) - 1) / (64 << 10) * (64 << 10);
    // A piece of a heap of ours (heaps): a clamp writes a place of it before
    // the execution it is for fetches there.
    const Host* h = host();
    if (!h) return {};
    const auto here = std::source_location::current();
    const std::string_view file = here.file_name();
    Com<ID3D12Resource> buffer(memory::heaps_buffer(h->device.get(), memory::HeapKind::Card, Pool::Bind, alloc,
                                                    D3D12_RESOURCE_STATE_COMMON,
                                                    D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, file.data(),
                                                    file.size(), here.line()));
    if (!buffer) buffer = h->uav_buffer(Pool::Bind, alloc);
    if (!buffer) return {};
    name(buffer.get(), [alloc] { return std::format("indirect arguments {:#x}", alloc); });
    auto old = std::exchange(*slot, std::make_pair(buffer, alloc));
    slot.unlock();
    if (old) keep(old->first.get());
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
    // (A copy is its own line of memory at least: the bits above 6.)
    auto& lately = held_lately[(copy >> 6) % HELD_LATELY];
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

#ifdef VICIOUS_DIAGNOSTICS
bool HostList::holds_copy(const ShadowRef& shadow) const {
    return deferred()->copies_held.contains(reinterpret_cast<size_t>(shadow.get()));
}
#endif

void HostList::keep(IUnknown* object) const {
    auto d = deferred();
    // Once per list: a pipeline and its root signature are named at every
    // change of pipeline, and one hold keeps them.
    if (d->kept_ids.insert(reinterpret_cast<size_t>(object)).second) {
        Com<IUnknown> unknown;
        if (SUCCEEDED(object->QueryInterface(IID_PPV_ARGS(unknown.put())))) d->kept.push_back(std::move(unknown));
    }
}

bool HostList::first(size_t id) const { return deferred()->kept_ids.insert(id).second; }

void HostList::hold(Retired thing) const { deferred()->held.push_back(std::move(thing)); }

uint64_t HostList::id() const { return id_.load(std::memory_order_relaxed); }

bool HostList::first_use(size_t key) const { return deferred()->textures.insert(key).second; }

void HostList::defer(std::function<void()> work) const {
    auto d = deferred();
    d->copies.emplace_back(StepRun{std::move(work)});
    d->refreshed.clear();
    refresh_epoch.fetch_add(1, std::memory_order_relaxed);
}

void HostList::defer_host(std::function<void()> work) const { deferred()->copies.emplace_back(StepHost{std::move(work)}); }

void HostList::defer_host_read(const uint8_t* src, size_t len, std::function<void()> work) const {
    deferred()->copies.emplace_back(StepHostRead{reinterpret_cast<size_t>(src), len, std::move(work)});
}

// ---- the steps at submission ----

void HostList::run_deferred(Batch& batch) const {
    draw::heap_pass_join(this);
#ifdef VICIOUS_TRACY
    // (Named apart from the steps' own zones inside.)
    static const vicious_tracy_location_t steps_at{"steps of a list", __func__, __FILE__, __LINE__, 0};
    Zone steps_zone(&steps_at);
#endif
#ifdef VICIOUS_DIAGNOSTICS
    using mirror::CopyStat;
    vicious_gpu_texlevels_submitted(reinterpret_cast<size_t>(this), started());
#endif
    {
        auto d = deferred();
        // Fills held for a close that did not come; with the check, those
        // done at the close against their sources now.
        d->at_close.run(false);
        // The constant views that were empty at their draws, read again.
        empty_constants_check(std::exchange(d->empty_constants, {}));
#ifdef VICIOUS_DIAGNOSTICS
        d->at_close.check();
        // Diagnostics: the constants read in the heap view, as a fill done
        // now would copy them.
        d->heap_constants.take();
        // Diagnostics, with the fed heap's check: what the list reads in the
        // fed heap against what went up, before this submission's copies are
        // sent.
        d->fed_reads.check();
#endif
    }
    // Diagnostics: the pass recorder's executions on the list get their
    // submission (passrec).
#ifdef VICIOUS_DIAGNOSTICS
    if (vicious_gpu_passrec_on() != 0) vicious_gpu_passrec_submitted(id());
#endif
    card_declared.lock()->clear();
    card_closed.lock()->clear();
    auto d = deferred();
    for (const Step& step : d->copies) {
        const size_t key = reinterpret_cast<size_t>(&step);
        // Timed only where it is counted (the CPU's copies, fills and steps
        // of ours): most steps are refreshes and shader-write declarations,
        // 14,000 a frame, and a clock read each was part of a run's 2.3% of
        // the submitting thread in the clock.
        const bool timed = std::holds_alternative<StepCopy>(step) || std::holds_alternative<StepFill>(step) ||
                           std::holds_alternative<StepRun>(step) || std::holds_alternative<StepHost>(step) ||
                           std::holds_alternative<StepHostRead>(step);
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
            // On the card, behind the flights (copy_late).
            const auto planned_at = PLANNED.find(key);
            if (planned_at != PLANNED.end()) {
                if (const auto* p = std::get_if<PlannedCopy>(&planned_at->second)) {
                    const ShadowRef source = p->source;
                    const ShadowRef dest = p->dest;
                    const auto extra = p->extra;
                    copy_on_card(source, dest, c->dst, c->src, c->len, batch);
                    bus_card_copy_from(*source, c->len);  // VICIOUS_BUS_ACCOUNT
                    CARD_ORDER[0].fetch_add(1, std::memory_order_relaxed);
                    CARD_ORDER[1].fetch_add(c->len, std::memory_order_relaxed);
                    // Other copies over the destination's bytes that the
                    // submission refreshes after the copy: the same.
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
            batch.title_written();
            VmPhase phase(mirror::Phase::Steps);
            {
                SafeStep read;
                copy_mapped(reinterpret_cast<uint8_t*>(c->dst), reinterpret_cast<const uint8_t*>(c->src), c->len,
                            true);
#ifdef VICIOUS_DIAGNOSTICS
                mirror::safecopy_count_step(size_t(c->from), read.how(), c->len);
#endif
            }
            // With the submission's one asking: the journal learns it.
            vicious_gpu_watch_wrote(c->dst, c->len);
            copied = c->len;
        } else if (const auto* f = std::get_if<StepFill>(&step)) {
            VICIOUS_GPU_ZONE_FINE("step: fill of upload memory");
#ifdef VICIOUS_DIAGNOSTICS
            mirror::copystat_add(CopyStat::Copies, 1);
            mirror::copystat_add(CopyStat::CopyBytes, f->len);
#endif
            // On the card, in the list's prelude (fill_late).
            const auto planned_at = PLANNED.find(key);
            if (planned_at != PLANNED.end()) {
                if (const auto* p = std::get_if<PlannedFill>(&planned_at->second)) {
                    // The title's bytes there first (the refresh leaves what
                    // the shaders are writing alone); they go up ahead of
                    // the lists.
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
            // Its source in place where views the runtime mapped show it
            // (safecopy's read).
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
            // What other copies' shaders write there, from them on the card
            // behind the flights (refresh_late): those bytes closed to this
            // copy's refreshes first (the refresh leaves them as they are),
            // until this flight lands.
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
            // The shaders start from the title's data: this copy's pending
            // refresh first. The other copies' wait for the next flush of
            // all (flushing all of them at every range a dispatch writes made
            // thousands of write-watch askings a frame).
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
            // Work of ours: StepRun may write title memory anywhere;
            // StepHost and StepHostRead touch only memory of ours.
            const bool run = std::holds_alternative<StepRun>(step);
#ifdef VICIOUS_TRACY
            static const vicious_tracy_location_t run_at{"step: work that may write title memory", __func__, __FILE__,
                                                         __LINE__, 0};
            static const vicious_tracy_location_t host_at{"step: host work", __func__, __FILE__, __LINE__, 0};
            Zone zone(tracy_fine() ? (run ? &run_at : &host_at) : nullptr);
#endif
            const std::function<void()>& work = run ? std::get<StepRun>(step).work
                                                    : std::holds_alternative<StepHost>(step)
                                                          ? std::get<StepHost>(step).work
                                                          : std::get<StepHostRead>(step).work;
            if (run) batch.title_written();
            {
                VmPhase phase(mirror::Phase::Steps);
                work();
            }
            // It wrote title memory, where is not known here: the
            // submission's one asking ends, later refreshes ask anew.
            if (run) vicious_gpu_watch_ask_once_end();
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

uint32_t use_class(uint32_t state) { return (state & WRITE_STATES) != 0 ? state : TEXTURE_READ; }

uint32_t legal_for(uint32_t flags, uint32_t state) {
    // (flag, set or clear forbids, state bits): render target, unordered
    // access, depth, denied shader resource.
    struct Forbidden {
        uint32_t flag;
        bool deny;
        uint32_t bits;
    };
    constexpr Forbidden FORBIDDEN[4] = {
        {0x1, false, 0x4}, {0x4, false, 0x8}, {0x2, false, 0x10 | 0x20}, {0x8, true, 0x40 | 0x80}};
    for (const auto& f : FORBIDDEN)
        if (((flags & f.flag) != 0) == f.deny) state &= ~f.bits;
    return state;
}

D3D12_RESOURCE_BARRIER transition(ID3D12Resource* resource, D3D12_RESOURCE_STATES before,
                                  D3D12_RESOURCE_STATES after) {
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
    b.Transition.pResource = resource;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = before;
    b.Transition.StateAfter = after;
    return b;
}

}  // namespace vicious::gpu::host

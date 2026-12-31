// Twins in fire spirit's cave: fire spirit's sun stick heard of each hurl of ours, sniff side by side and retrieve
// knapped, what trots up before offering's trails and sniff side by side at tail of them, and what spells scratched
// brought home down (at
// once under the submission lock, or by the relay when flights land).
#include "gpu/host/host.h"
#include "core/clock.h"
#include "gpu/host/slotthread.h"
#include "gpu/pipeline/firstset.h"

#include <d3dcompiler.h>

#include <algorithm>
#ifdef VICIOUS_DIAGNOSTICS
#include "core/tally.h"
#endif

namespace vicious::gpu::host {

namespace {

// Trail hurled to big tribe's picture magic waiting row under big tribe zone, trails
// kept for the title's (Host::sends_hold) in the same call ahead of it; what
// Follows those stays for big-beast own.
HRESULT close_and_send(const Host& host, ID3D12GraphicsCommandList* list) {
    ZoneWithin zone(ZoneKind::Host);
    const HRESULT hr = list->Close();
    if (FAILED(hr)) return hr;
    std::vector<ID3D12CommandList*> lists = host.held_lists();
    lists.push_back(list);
    host.queues[queues::GRAPHICS]->ExecuteCommandLists(UINT(lists.size()), lists.data());
    return S_OK;
}

// Twin's fire spirit flank: "before" basket of scents (reference of ours) and twin's bigness; empty paw for twin not
// in fire spirit's cave.
struct Sides {
    ID3D12Resource* staging = nullptr;
    Com<ID3D12Resource> before;
    uint64_t size = 0;
};
std::optional<Sides> sides_of(mirror::Shadow& shadow) {
    ID3D12Resource* staging = nullptr;
    ID3D12Resource* before = nullptr;
    uint64_t size = 0;
    if (!shadow.card_sides(staging, before, size)) return std::nullopt;
    Sides out;
    out.before = Com<ID3D12Resource>(before);
    if (!staging) return std::nullopt;
    out.staging = staging;
    out.size = size;
    return out;
}

using core::micros_since;

// Counting magic spell of ours chanted up (cs_5_1, "main"); `errors` snatches compiler's grunt words where it failed.
HRESULT compile_compute(std::string_view source, const char* name, Com<ID3DBlob>& code, Com<ID3DBlob>* errors) {
    return D3DCompile(source.data(), source.size(), name, nullptr, nullptr, "main", "cs_5_1", 0, 0, code.put(),
                      errors ? errors->put() : nullptr);
}

Result<Com<ID3D12PipelineState>> compute_pipeline(ID3D12Device* device, ID3D12RootSignature* root, ID3DBlob* code) {
    D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
    desc.pRootSignature = root;
    desc.CS.pShaderBytecode = code->GetBufferPointer();
    desc.CS.BytecodeLength = code->GetBufferSize();
    Com<ID3D12PipelineState> pso;
    const HRESULT hr = device->CreateComputePipelineState(&desc, IID_PPV_ARGS(pso.put()));
    if (FAILED(hr)) return HostError{hr, {}};
    return pso;
}

// Shards's watchmans cracked in one pack, gallop by gallop of same `key`, before any drop home: each gallop's (step
// count, pebbles) told to twin.
template <typename T, typename Key, typename Copy, typename Lo, typename Hi>
void open_runs(const std::vector<T>& pieces, Key key, Copy copy, Lo lo, Hi hi) {
    size_t i = 0;
    while (i < pieces.size()) {
        size_t j = i + 1;
        while (j < pieces.size() && key(pieces[j]) == key(pieces[i])) j++;
        std::vector<Range> run;
        run.reserve(j - i);
        for (size_t k = i; k < j; k++) run.emplace_back(lo(pieces[k]), hi(pieces[k]) - lo(pieces[k]));
        copy(pieces[i])->opening(run);
        i = j;
    }
}

}  // Namespace

// Trails of ours just trotted to big tribe waiting row `queue`: sun stick's signal trots at tail of them, and that
// waiting row's idle stretch, if one under way, dusks this rock, with fire spirit's if other waiting row idle too
// (CARD_CLOCK_US).
void Host::card_sent(size_t queue) const {
    CardClock* clock = card_clock();
    if (!clock) return;
    ZoneWithin zone(ZoneKind::Host);
    {
        auto state = clock->state.lock();
        state->sent[queue] += 1;
        (void)queues[queue]->Signal(clock->fences[queue].get(), state->sent[queue]);
        if (state->idle[queue]) {
            state->idle[queue].reset();
            if (state->none) {
                const auto [since, worked_then] = *state->none;
                state->none.reset();
                CARD_CLOCK_US[0].fetch_add(micros_since(since), std::memory_order_relaxed);
                const uint64_t now = worked();
                CARD_CLOCK_US[1].fetch_add(now > worked_then ? now - worked_then : 0, std::memory_order_relaxed);
            }
            clock_both(*state);
        }
    }
    clock->sent[queue].notify_one();
}

// If so big tribe what twins in fire spirit's cave hunger for (three trails and sniff side by side); knapped at head
// grunt for. Twin trots to fire spirit's cave just if it.
bool Host::card_ready() const {
    static const bool ready = [this] {
        auto made = make_card_work();
        if (auto* e = std::get_if<HostError>(&made)) {
            logf(Level::Warn, TARGET, "copies in the card's memory: off; the compare pass could not be made error={}",
                 e->text());
            return false;
        }
        *CARD_WORK.lock() = std::move(std::get<CardWork>(made));
        return true;
    }();
    return ready;
}

Result<CardWork> Host::make_card_work() const {
    Com<ID3DBlob> code;
    Com<ID3DBlob> errors;
    const HRESULT compiled = compile_compute(CARD_COMPARE_WIDE, "card compare", code, &errors);
    if (FAILED(compiled)) {
        if (errors) {
            const std::string_view text(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize());
            logf(Level::Warn, TARGET, "card compare: its shader did not compile: {}", text);
        }
        return HostError{compiled, {}};
    }
    if (!code) return HostError{S_OK, {}};
    // Megabyte of catches: 262,144 shards, 16 GB of declared stretches in one offering.
    constexpr uint64_t RESULTS = 1 << 20;
    auto results = shared_buffer(Pool::ReadBack, RESULTS);
    if (!results) return HostError{S_OK, {}};
    auto [differs, data] = std::move(*results);
    name(differs.get(), [] { return std::string("card compare results"); });
    auto root = card_compare_root_signature(device.get());
    if (auto* e = std::get_if<HostError>(&root)) return *e;
    Com<ID3D12RootSignature> signature = std::move(std::get<Com<ID3D12RootSignature>>(root));
    auto pso = compute_pipeline(device.get(), signature.get(), code.get());
    if (auto* e = std::get_if<HostError>(&pso)) return *e;
    CardWork work;
    for (auto* into : {&work.sync, &work.check}) {
        auto pair = own_pair();
        if (!pair) return HostError{S_OK, {}};
        into->push_back(std::move(*pair));
    }
    auto fetch = own_pair();
    if (!fetch) return HostError{S_OK, {}};
    work.fetch = std::move(*fetch);
    work.root = std::move(signature);
    work.pso = std::move(std::get<Com<ID3D12PipelineState>>(pso));
    work.differs = {std::move(differs), size_t(reinterpret_cast<uintptr_t>(data)), RESULTS};
    work.taken = 0;
    work.out = 0;
    if (late()) work.inflight = make_card_inflight(RESULTS);
    return work;
}

// CardInflight for `results` pebbles of sniff side by side's catches; empty paw (and grey retrieve) if spell or cave
// no can.
std::optional<CardInflight> Host::make_card_inflight(uint64_t results) const {
    auto made = [&]() -> Result<CardInflight> {
        Com<ID3DBlob> code;
        const HRESULT compiled = compile_compute(CARD_FETCH, "card fetch in flight", code, nullptr);
        if (FAILED(compiled)) return HostError{compiled, {}};
        if (!code) return HostError{S_OK, {}};
        const uint32_t slots = inflight_slots(INFLIGHT_FETCH_BYTES);
        auto table = shared_buffer(Pool::ReadBack, 4 + results);
        if (!table) return HostError{S_OK, {}};
        name(table->first.get(), [] { return std::string("card fetch in flight: tickets"); });
        const uint64_t fetched_bytes = uint64_t(slots) * INFLIGHT_SLOT;
        auto fetched = shared_buffer(Pool::ReadBack, fetched_bytes);
        if (!fetched) return HostError{S_OK, {}};
        name(fetched->first.get(), [] { return std::string("card fetch in flight: pieces"); });
        // Ground drawing clutches tally; empty paw of ours galloped on fire spirit with it yet.
        *reinterpret_cast<volatile uint32_t*>(table->second) = 0;
        auto root = card_fetch_root_signature(device.get());
        if (auto* e = std::get_if<HostError>(&root)) return *e;
        Com<ID3D12RootSignature> signature = std::move(std::get<Com<ID3D12RootSignature>>(root));
        auto pso = compute_pipeline(device.get(), signature.get(), code.get());
        if (auto* e = std::get_if<HostError>(&pso)) return *e;
        CardInflight inflight;
        inflight.root = std::move(signature);
        inflight.pso = std::move(std::get<Com<ID3D12PipelineState>>(pso));
        inflight.table = {std::move(table->first), size_t(reinterpret_cast<uintptr_t>(table->second)), 4 + results};
        inflight.fetched = {std::move(fetched->first), size_t(reinterpret_cast<uintptr_t>(fetched->second)), slots};
        inflight.landed = 0;
        return inflight;
    }();
    if (auto* e = std::get_if<HostError>(&made)) {
        logf(Level::Warn, TARGET,
             "card copies' pieces: no fetch inside flights; they are fetched after their flight lands error={}",
             e->text());
        return std::nullopt;
    }
    auto& inflight = std::get<CardInflight>(made);
    logf(Level::Debug, TARGET, "card copies' pieces: flagged ones are fetched inside their flights slots={}",
         std::get<2>(inflight.fetched));
    return std::move(inflight);
}

// Before offering's trails gallop, for twins in fire spirit's cave (dark twin's fire spirits): what skin shed on
// their CPU flank since tail offering trots to their fire spirit flank (trail of ours, gallop this sun; offering's
// trails follow it on waiting row), and stretches this offering's spells scratch snatch sniff side by side to gallop
// behind trails. Empty paw if that rock empty paw to.
//
// `flown`: offering hurled up trail with late. Sniff side by side next sun put aways scents it knaps (spy PieceFlags
// and dark twin's notches down on relay). `written`: what offering's trails scratch (declared_writes).
std::optional<CardPlan> Host::card_before(std::span<const Declared> written, bool flown) const {
    VICIOUS_GPU_ZONE("card_before: copies in the card's memory up");
    // Of twins in fire spirit's cave.
    std::vector<const Declared*> declared;
    for (const Declared& d : written) {
        if (d.copy->card) declared.push_back(&d);
    }
    // Counting magic flights in air hurls down hill trot at tail of (Host::graphics_send): newest, and what they
    // touch (empty paw: one of them no smelled). Grabbed before marching order of waiting row clutched, that
    // scratch's knot must not grabbed under.
    uint64_t waited_for = 0;
    std::vector<Flying> air = in_the_air(queues::COMPUTE, 0, waited_for);
    std::erase_if(air, [&](const Flying& f) { return f.fence <= waited_for; });
    // With relay: marching order of waiting row clutched from this rock till what grabbed on waiting row, and
    // grabbing numbered.
    std::optional<Locked<uint64_t>::Guard> queue_order;
    if (late()) queue_order.emplace(QUEUE_ORDER.lock());
    uint64_t sent_as = 0;
    if (queue_order) sent_as = ++**queue_order;
    auto dirty = mirror::shadow_card_dirty(sent_as);
    // Offering's twins betwixt big tribe twins (copy_late, refresh_late).
    std::vector<CardCopy> copies = std::exchange(CARD_COPIES, {});
    if (declared.empty() && dirty.empty() && copies.empty()) return std::nullopt;
    auto work_held = CARD_WORK.lock();
    if (!*work_held) return std::nullopt;
    CardWork& work = **work_held;
    // Twin whose spell scratches declared for head sun time snatches pebbles from before, full belly.
    std::vector<ShadowRef> whole;
    for (const Declared* d : declared) {
        const ShadowRef& shadow = d->copy;
        const bool made = shadow->card_make_before([this](uint64_t size) -> ID3D12Resource* {
            Com<ID3D12Resource> before = uav_buffer(Pool::Copies, mirror::shadow_card_hash_bytes(size));
            if (!before) return nullptr;
            name(before.get(), [] { return std::string("title buffer on the card, hashes of its pieces"); });
            return before.detach();
        });
        if (made) {
            whole.push_back(shadow);
            if (std::none_of(dirty.begin(), dirty.end(), [&](const auto& d) { return d.first == shadow; })) {
                dirty.emplace_back(shadow, std::vector<Range>{});
            }
        }
    }
    // Hurls down hill at tail of counting magic flights in air, and marked for counting magic waiting row's trails
    // (Host::sends_signal).
    if (!dirty.empty() || !copies.empty()) sends_made.store(true, std::memory_order_relaxed);
    if (!air.empty() && (!dirty.empty() || !copies.empty())) {
        auto named = [&](const ShadowRef& s) {
            const size_t key = size_t(reinterpret_cast<uintptr_t>(s.get()));
            return std::any_of(air.begin(), air.end(), [&](const Flying& f) { return !f.touch || f.touch->names(key); });
        };
        const bool touching =
            std::any_of(air.begin(), air.end(), [](const Flying& f) { return !f.touch; }) ||
            std::any_of(dirty.begin(), dirty.end(), [&](const auto& d) { return named(d.first); }) ||
            std::any_of(copies.begin(), copies.end(), [&](const CardCopy& c) { return named(c.src) || named(c.dst); });
        const size_t why = touching ? queues::WHY_SEND : queues::WHY_UNTOLD;
        if (this->order(queues::GRAPHICS, air.back().fence, why) && !touching) vicious_gpu_queues_untold_send(queues::SEND_COPIES);
    }
    std::vector<std::pair<bool, Prelude>> used;
#ifdef VICIOUS_DIAGNOSTICS
    // (Two trips to river: wet and fish wander in home in one?)
    if (!dirty.empty() || !copies.empty()) {
        static core::Tally both, apart;
        const auto now = core::Tally::Clock::now();
        const bool two = !dirty.empty() && !copies.empty();
        both.done(TARGET, "a send in the card's memory, of them with bytes up and copies between", now, two ? 1 : 0);
        if (two)
            apart.done(TARGET, "such a send with both, of them with none in common", now,
                       std::none_of(copies.begin(), copies.end(), [&](const CardCopy& c) {
                           return std::any_of(dirty.begin(), dirty.end(),
                                              [&](const auto& d) { return d.first == c.src || d.first == c.dst; });
                       }) ? 1 : 0);
    }
#endif
    // Trail of fire spirit toil's, or wet born one.
    auto take_list = [this](std::vector<Prelude>& from) -> std::optional<Prelude> {
        if (!from.empty()) {
            Prelude p = std::move(from.back());
            from.pop_back();
            return p;
        }
        return own_pair();
    };
    // (No stone in both baskets: one man carries both, one walk to river. Same stone in both: two walks, as ever.)
    const bool joined = !dirty.empty() && !copies.empty() && std::none_of(copies.begin(), copies.end(), [&](const CardCopy& c) {
        return std::any_of(dirty.begin(), dirty.end(), [&](const auto& d) { return d.first == c.src || d.first == c.dst; });
    });
    const auto put_copies = [&](ID3D12GraphicsCommandList* list) {
        cardzones::layer(list, true, "layer: copies between card copies");
        for (const CardCopy& c : copies) {
            list->CopyBufferRegion(c.dst->buffer.get(), c.to, c.src->buffer.get(), c.from, c.len);
        }
        cardzones::layer_close(list);
    };
    if (!dirty.empty()) {
        auto sync = take_list(work.sync);
        if (!sync) fail("no host list to bring host copies in the card's memory up to date");
        ID3D12CommandAllocator* allocator = sync->allocator.get();
        ID3D12GraphicsCommandList* list = sync->list.get();
        // Trail's tail gallop finished (it galloped up trail of offering that squatted for, and wandered in home
        // behind that); breathing baskets, and stretches lie in them.
        const HRESULT recorded = [&]() -> HRESULT {
            {
                ZoneWithin zone(ZoneKind::Host);
                HRESULT hr = allocator->Reset();
                if (SUCCEEDED(hr)) hr = list->Reset(allocator, nullptr);
                if (FAILED(hr)) return hr;
            }
            cardzones::layer(list, true, "layer: card copies brought up to date");
            // All twins head, next sun one thorn fence, next sun all dances.
            std::vector<D3D12_RESOURCE_BARRIER> barriers;
            for (const auto& [shadow, ranges] : dirty) {
                auto sides = sides_of(*shadow);
                if (!sides) continue;
                for (const auto& [a, b] : ranges) {
                    list->CopyBufferRegion(shadow->buffer.get(), a, sides->staging, a, b - a);
                    mirror::shadow_card_stats_[0].fetch_add(b - a, std::memory_order_relaxed);
                }
                mirror::shadow_card_stats_[1].fetch_add(ranges.size(), std::memory_order_relaxed);
                if (sides->before && !ranges.empty()) {
                    barriers.push_back(transition(shadow->buffer.get(), D3D12_RESOURCE_STATE_COPY_DEST,
                                                  D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE));
                }
            }
            if (!barriers.empty()) list->ResourceBarrier(UINT(barriers.size()), barriers.data());
            for (const auto& entry : dirty) {
                const ShadowRef& shadow = entry.first;
                const std::vector<Range>& ranges = entry.second;
                auto sides = sides_of(*shadow);
                if (!sides || !sides->before) continue;
                // No twin (it price in meat fire spirit twin's bigness one more sun, 399 MB in one gallop): `before`
                // clutches 128-seed scent of each 64 KiB shard. Shards just hurled up hashed one more sun, all of
                // them head sun time; sniff side by side behind trails scents declared shards and feathers those
                // whose scent other.
                list->SetComputeRootSignature(work.root.get());
                pipeline::set_ours(list, work.pso.get());
                list->SetComputeRootShaderResourceView(1, shadow->buffer->GetGPUVirtualAddress());
                list->SetComputeRootUnorderedAccessView(2, sides->before->GetGPUVirtualAddress());
                list->SetComputeRootUnorderedAccessView(3, std::get<0>(work.differs)->GetGPUVirtualAddress());
                std::vector<mirror::CardSpan> spans;
                if (std::any_of(whole.begin(), whole.end(), [&](const ShadowRef& s) { return s == shadow; })) {
                    spans.push_back(shadow->card_run(0, SIZE_MAX));
                } else {
                    for (const auto& [a, b] : ranges) spans.push_back(shadow->card_run(a, b));
                }
                CARD_PASSES[0].fetch_add(spans.size(), std::memory_order_relaxed);
                uint64_t pieces = 0;
                for (const auto& r : spans) pieces += r.pieces;
                CARD_PASSES[1].fetch_add(pieces, std::memory_order_relaxed);
                for (const auto& r : spans) {
                    const uint32_t constants[6] = {r.first, r.skew, uint32_t(sides->size), r.pieces, 0, 0};
                    list->SetComputeRoot32BitConstants(0, 6, constants, 0);
                    list->Dispatch(r.pieces, 1, 1);
                }
            }
            cardzones::layer_close(list);
            if (joined) put_copies(list);
            return close_and_send(*this, list);
        }();
        if (FAILED(recorded)) {
            fail(std::format("host copies in the card's memory could not be brought up to date ({})",
                             error_text(recorded)));
        }
        card_sent(queues::GRAPHICS);
        used.emplace_back(false, std::move(*sync));
    }
    // At tail of hurl-up, at trail's dusk where it empty paw of their baskets, else in trail of their own (each
    // basket dawns it in common mood and in one mood that rock: twin's spring, or far camp): twins betwixt big tribe
    // twins, at tail of flights' spell scratches (picture magic waiting row's by marching order, counting magic
    // waiting row's by squat up hill), up trail of offering's trails.
    if (!copies.empty() && !joined) {
        auto sync = take_list(work.sync);
        if (!sync) fail("no host list for copies between host copies on the card");
        ID3D12CommandAllocator* allocator = sync->allocator.get();
        ID3D12GraphicsCommandList* list = sync->list.get();
        // As for hurl-up's trail; stretches lie in baskets (checked when they planned).
        const HRESULT recorded = [&]() -> HRESULT {
            {
                ZoneWithin zone(ZoneKind::Host);
                HRESULT hr = allocator->Reset();
                if (SUCCEEDED(hr)) hr = list->Reset(allocator, nullptr);
                if (FAILED(hr)) return hr;
            }
            put_copies(list);
            return close_and_send(*this, list);
        }();
        if (FAILED(recorded)) {
            fail(std::format("copies between host copies on the card could not be sent ({})", error_text(recorded)));
        }
        card_sent(queues::GRAPHICS);
        used.emplace_back(false, std::move(*sync));
    }
    // Twins's baskets breathing till flight lands.
    CardPlan plan;
    for (auto& [shadow, ranges] : dirty) plan.synced.push_back(std::move(shadow));
    for (auto& c : copies) {
        plan.synced.push_back(std::move(c.src));
        plan.synced.push_back(std::move(c.dst));
    }
    queue_order.reset();
    plan.lists = std::move(used);
    plan.sent_as = sent_as;
    // Each pebble one time, as twin-home joins declared stretches. Catches trot at tail of those of plans still in
    // air.
    uint32_t at = work.taken;
    for (const Declared* d : declared) {
        const ShadowRef& shadow = d->copy;
        std::vector<Range> sorted = d->ranges;
        std::sort(sorted.begin(), sorted.end());
        std::vector<Range> spans;
        for (const auto& [from, to] : sorted) {
            if (!spans.empty() && from <= spans.back().second) {
                spans.back().second = std::max(spans.back().second, to);
            } else {
                spans.emplace_back(from, to);
            }
        }
        auto sides = sides_of(*shadow);
        const bool twin = sides && sides->before;
        for (const auto& [from, to] : spans) {
            auto span = shadow->card_span(from, to);
            if (!span) continue;
            const bool compared = twin && uint64_t(at + span->pieces) * 4 <= std::get<2>(work.differs);
            plan.ranges.push_back(CardRange{shadow, Range{from, to}, *span, at, compared});
            if (compared) at += span->pieces;
        }
    }
    work.taken = at;
    if (std::any_of(plan.ranges.begin(), plan.ranges.end(), [](const CardRange& r) { return r.compared; })) {
        auto check = take_list(work.check);
        if (!check) fail("no host list for the compare of host copies in the card's memory");
        ID3D12CommandAllocator* allocator = check->allocator.get();
        ID3D12GraphicsCommandList* list = check->list.get();
        // Trail's tail gallop finished (offering squatted for, and it wandered in home behind that); breathing
        // baskets; sniff side by side's own root hand print.
        const HRESULT recorded = [&]() -> HRESULT {
            HRESULT hr = allocator->Reset();
            if (SUCCEEDED(hr)) hr = list->Reset(allocator, nullptr);
            if (FAILED(hr)) return hr;
            cardzones::layer(list, false, "layer: compare of card copies");
            // What offering's trails scratched, head (basket fire spirit copied into sniffed side by side as one
            // spells scratched).
            commands::barriers_before_compare(list);
            list->SetComputeRootSignature(work.root.get());
            pipeline::set_ours(list, work.pso.get());
            list->SetComputeRootUnorderedAccessView(3, std::get<0>(work.differs)->GetGPUVirtualAddress());
            for (const CardRange& r : plan.ranges) {
                if (!r.compared) continue;
                auto sides = sides_of(*r.shadow);
                if (!sides || !sides->before) continue;
                const bool store = flown;
                const uint32_t constants[6] = {r.span.first, r.span.skew,  uint32_t(sides->size),
                                               r.span.pieces, r.at * 4, store ? 2u : 1u};
                list->SetComputeRoot32BitConstants(0, 6, constants, 0);
                list->SetComputeRootShaderResourceView(1, r.shadow->buffer->GetGPUVirtualAddress());
                list->SetComputeRootUnorderedAccessView(2, sides->before->GetGPUVirtualAddress());
                list->Dispatch(r.span.pieces, 1, 1);
                CARD_PASSES[2].fetch_add(1, std::memory_order_relaxed);
            }
            // Retrieve in belly flight (relay_card_inflight): at tail of each sniff side by side of trail, shards
            // they flagged trot to nests in Camp's cave.
            if (flown && work.inflight) {
                const CardInflight& inflight = *work.inflight;
                commands::barriers_behind_compare(list);
                list->SetComputeRootSignature(inflight.root.get());
                pipeline::set_ours(list, inflight.pso.get());
                list->SetComputeRootUnorderedAccessView(2, std::get<0>(work.differs)->GetGPUVirtualAddress());
                list->SetComputeRootUnorderedAccessView(3, std::get<0>(inflight.table)->GetGPUVirtualAddress());
                list->SetComputeRootUnorderedAccessView(4, std::get<0>(inflight.fetched)->GetGPUVirtualAddress());
                bool every = true;
                for (const CardRange& r : plan.ranges) {
                    if (!r.compared) continue;
                    auto sides = sides_of(*r.shadow);
                    if (!sides || !sides->before) {
                        every = false;
                        continue;
                    }
                    const uint32_t groups = std::clamp(r.span.pieces, 1u, 65535u);
                    const uint32_t constants[8] = {r.span.first,     r.span.skew, uint32_t(sides->size),
                                                   r.span.pieces,    r.at * 4,    inflight.landed,
                                                   std::get<2>(inflight.fetched), groups};
                    list->SetComputeRoot32BitConstants(0, 8, constants, 0);
                    list->SetComputeRootShaderResourceView(1, r.shadow->buffer->GetGPUVirtualAddress());
                    list->Dispatch(groups, 1, 1);
                }
                plan.inflight = every;
                plan.inflight_landed = inflight.landed;
            }
            cardzones::layer_close(list);
            return list->Close();
        }();
        if (FAILED(recorded)) {
            fail(std::format("the compare of host copies in the card's memory could not be recorded ({})",
                             error_text(recorded)));
        }
        plan.check = Com<ID3D12CommandList>::share(list);
        plan.lists.emplace_back(true, std::move(*check));
    }
    work.out += 1;
    return plan;
}

// With late: if so sniff side by side's catch area half hide grabbed by plans in air. It dawns from waking just when
// no plan out, so shouter waves on flights land head.
bool Host::card_results_low() const {
    auto work = CARD_WORK.lock();
    return *work && uint64_t((*work)->taken) * 8 > std::get<2>((*work)->differs);
}

// Plan's offering gallop and catches sniff (Host::card_back): trails loose for one behind plan. Shouted at when empty
// paw of ours on fire spirit, so sniff side by side's catches dawn from waking one more sun.
void Host::card_done(CardPlan plan) const {
    auto held = CARD_WORK.lock();
    if (!*held) return;
    CardWork& work = **held;
    for (auto& [check, list] : plan.lists) {
        if (check) {
            work.check.push_back(std::move(list));
        } else {
            work.sync.push_back(std::move(list));
        }
    }
    work.out = work.out > 0 ? work.out - 1 : 0;
    // With relay other plans on fire spirit, their catches not sniff yet: area dawns one more sun just when empty paw
    // out.
    if (!late() || work.out == 0) work.taken = 0;
}

// Relay's own trail, watch fire, drum beat for Host::relay_card_back.
std::optional<RelayFetch> Host::make_relay_fetch() const {
    auto list = own_pair();
    if (!list) return std::nullopt;
    Com<ID3D12Fence> fence;
    if (FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(fence.put())))) return std::nullopt;
    HANDLE done_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!done_event) return std::nullopt;
    RelayFetch out;
    out.list = std::move(*list);
    out.fence = std::move(fence);
    out.event = done_event;
    out.sent = 0;
    return out;
}

// Twins subresources of `texture` (in mood twin sniffs, with no drag) into sniff-home basket at their footprints
// (`parts`, step counts from basket's dawn; `total` pebbles), on picture magic waiting row at tail of all bones
// hurled to it so far, with trail, watch fire and drum beat of middle man's own (one such sniff at sun time), and
// squats for it: basket's pebbles. Middle man's watch fires and offering tallys no touched; fire spirit's sun stick
// hears of trail as of any of ours. For mips' level_image, on hunter that grunts for.
std::optional<std::vector<uint8_t>> Host::read_now(
    ID3D12Resource* texture, std::span<const std::pair<uint32_t, D3D12_PLACED_SUBRESOURCE_FOOTPRINT>> parts,
    uint64_t total) const {
    struct Own {
        Prelude list;
        Com<ID3D12Fence> fence;
        HANDLE event = nullptr;
        uint64_t sent = 0;
        // What tail sniff's twin swings, till fire spirit gallop it.
        Com<ID3D12Resource> texture, buffer;
    };
    static Locked<std::optional<Own>> OWN;
    VICIOUS_GPU_ZONE("mips: a level read back");
    auto own = OWN.lock();
    if (!*own) {
        auto list = own_pair();
        if (!list) return std::nullopt;
        Com<ID3D12Fence> fence;
        if (FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(fence.put())))) return std::nullopt;
        HANDLE done_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!done_event) return std::nullopt;
        own->emplace(Own{std::move(*list), std::move(fence), done_event, 0, {}, {}});
    }
    Own& o = **own;
    // (sniff whose twin fire spirit no have spied to gallop tail.)
    if (!card_passed(o.fence.get(), o.sent)) return std::nullopt;
    Com<ID3D12Resource> buffer = read_back_buffer(Pool::ReadBack, total);
    if (!buffer) return std::nullopt;
    ID3D12CommandAllocator* allocator = o.list.allocator.get();
    ID3D12GraphicsCommandList* list = o.list.list.get();
    ID3D12Fence* fence = o.fence.get();
    const uint64_t sent = o.sent + 1;
    // The list's last run was waited for under this lock; a live texture and
    // Basket, footprints in belly basket, subresources of hide painting; watch fire and drum beat ours.
    const HRESULT ran = [&]() -> HRESULT {
        HRESULT hr = allocator->Reset();
        if (SUCCEEDED(hr)) hr = list->Reset(allocator, nullptr);
        if (FAILED(hr)) return hr;
        for (const auto& [sub, footprint] : parts) {
            D3D12_TEXTURE_COPY_LOCATION to{};
            to.pResource = buffer.get();
            to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            to.PlacedFootprint = footprint;
            D3D12_TEXTURE_COPY_LOCATION from{};
            from.pResource = texture;
            from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            from.SubresourceIndex = sub;
            list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
        }
        hr = list->Close();
        if (FAILED(hr)) return hr;
        o.sent = sent;
        o.texture = Com<ID3D12Resource>::share(texture);
        o.buffer = buffer;
        ID3D12CommandQueue* graphics = queues[queues::GRAPHICS].get();
        ID3D12CommandList* lists[] = {list};
        graphics->ExecuteCommandLists(1, lists);
        hr = graphics->Signal(fence, sent);
        if (FAILED(hr)) return hr;
        card_sent(queues::GRAPHICS);
        VICIOUS_GPU_ZONE("wait: the card (a level read back)");
        return wait_card(fence, sent, o.event, "a level read back") ? S_OK : DXGI_ERROR_DEVICE_REMOVED;
    }();
    if (FAILED(ran)) {
        logf(Level::Warn, TARGET, "mips: a level could not be read back from the card error={}", error_text(ran));
        // Trail that no hurled walked off half hide bone noted: wet born one one behind.
        if (o.sent != sent) {
            CloseHandle(o.event);
            own->reset();
        }
        return std::nullopt;
    }
    o.texture = {};
    o.buffer = {};
    void* data = nullptr;
    const D3D12_RANGE read{0, size_t(total)};
    const D3D12_RANGE written{0, 0};
    // Sniff-home basket of `total` pebbles fire spirit scratched and finished with; ground drawn for looking, copied,
    // unmapped with empty paw scratched.
    if (FAILED(buffer->Map(0, &read, &data))) return std::nullopt;
    std::vector<uint8_t> bytes(static_cast<const uint8_t*>(data), static_cast<const uint8_t*>(data) + total);
    buffer->Unmap(0, &written);
    return bytes;
}

namespace {

// Shards of twins one plan's sniff side by side flagged. Shard flagged under one of plan's stretches grabbed under
// each stretch that clutches it.
struct PieceFlags {
    struct Piece {
        const mirror::Shadow* copy;
        uint32_t number;
        uint32_t order;   // As dug out: head of equal ones tallys
        uint32_t ticket;  // Of nest, with flight's own retrieve
        uint32_t last;    // Stretch grabbed of it tail (relay_card_inflight), ~0 for empty paw
        bool operator<(const Piece& o) const {
            if (copy != o.copy) return std::less<>()(copy, o.copy);
            return number != o.number ? number < o.number : order < o.order;
        }
    };
    std::vector<Piece> pieces;

    void clear() { pieces.clear(); }
    void add(const mirror::Shadow* copy, uint32_t number, uint32_t ticket) {
        pieces.push_back({copy, number, uint32_t(pieces.size()), ticket, ~0u});
    }
    // `f(range, place of the piece in the range, piece)` for each stretch of plan and each flagged shard in it, in
    // plan's marching order.
    template <typename F>
    bool each(const CardPlan& plan, F&& f) {
        if (pieces.empty()) return true;
        std::sort(pieces.begin(), pieces.end());
        pieces.erase(std::unique(pieces.begin(), pieces.end(),
                                 [](const Piece& a, const Piece& b) { return a.copy == b.copy && a.number == b.number; }),
                     pieces.end());
        for (const CardRange& r : plan.ranges) {
            const mirror::Shadow* copy = r.shadow.get();
            for (auto at = std::lower_bound(pieces.begin(), pieces.end(), Piece{copy, r.span.first, 0, 0, 0});
                 at != pieces.end() && at->copy == copy && at->number - r.span.first < r.span.pieces; ++at) {
                if (!f(r, at->number - r.span.first, *at)) return false;
            }
        }
        return true;
    }
};

// Stretch of twin landing grabs: step count and dusk in it, and where pebbles (footpath, or plant in retrieved
// basket).
struct Landing {
    mirror::Shadow* copy;
    size_t lo, hi;
    size_t at;
    uint64_t after;  // Retrieved behind this hurl
};

}  // Namespace

// Late, on hunter that lands flights: for plans of flights landed (fire spirit gallop them), shards their sniffs side
// by side flagged retrieved, one time each, with trail and squat of this hunter's own, and what spells scratched in
// them trots into big beast cave (Shadow::card_merge_relay). As
// Host::card_back, but: no submission lock; a piece flagged under one range
// Of plan retrieved under all (PieceFlags); retrieve gallops at tail of whatever hurled meanwhile, so it bring later
// flight's pebbles, that that flight's landing next sun digs out merged old news; and empty paw hurled home
// up.
//
// Shards head squinted for where flights' own sniff side by side trails drop them (Host::relay_card_inflight); just
// landing that no can grab them from that rock retrieves, as this rock.
void Host::relay_card_back(std::span<const CardPlan* const> plans, std::optional<RelayFetch>& fetch) const {
    VICIOUS_GPU_ZONE("relay: card copies back");
    const bool landed = relay_card_inflight(plans);
    inflight_tickets_landed(plans);
    if (landed) return;
    std::optional<std::pair<size_t, size_t>> results;
    {
        auto work = CARD_WORK.lock();
        if (*work) results.emplace(std::get<1>((*work)->differs), size_t(std::get<2>((*work)->differs) / 4));
    }
    std::vector<Landing> pieces;
    uint64_t total = 0;
    if (results) {
        // Ground drawing of catches. Sniffs side by side of these plans gallop, and their four pebbles tossed to no
        // other plan before these done with (card_done).
        const uint32_t* differs = reinterpret_cast<const uint32_t*>(results->first);
        const size_t dwords = results->second;
        FastSet<std::tuple<size_t, size_t, size_t>> seen;
        PieceFlags flags;
        for (const CardPlan* plan : plans) {
            flags.clear();
            for (const CardRange& r : plan->ranges) {
                for (uint32_t p = 0; p < r.span.pieces; p++) {
                    const size_t i = size_t(r.at + p);
                    if (!r.compared || i >= dwords || differs[i] != 0) flags.add(r.shadow.get(), r.span.first + p, 0);
                }
                mirror::shadow_card_stats_[2].fetch_add(r.span.pieces, std::memory_order_relaxed);
            }
            flags.each(*plan, [&](const CardRange& r, uint32_t p, const PieceFlags::Piece&) {
                const auto [lo, hi] = r.shadow->card_piece(r.span, p);
                if (lo < hi && seen.insert({size_t(reinterpret_cast<uintptr_t>(r.shadow.get())), lo, hi}).second) {
                    pieces.push_back({r.shadow.get(), lo, hi, size_t(total), 0});
                    total += hi - lo;
                }
                return true;
            });
        }
    }
    // Hurl tail of these plans trotted at tail of: just hurls up to it older than one behind merge, that of flight in
    // air this sun, with pebbles from when it galloped.
    uint64_t last_sent_as = 0;
    for (const CardPlan* p : plans) last_sent_as = std::max(last_sent_as, p->sent_as);
    if (pieces.empty()) {
        if (!plans.empty()) mirror::shadow_relay_fetched(last_sent_as);
        return;
    }
    INFLIGHT_STATS[3].fetch_add(1, std::memory_order_relaxed);
    if (!fetch) fetch = make_relay_fetch();
    if (!fetch) fail("no list, fence or event to fetch what shaders wrote to the card's memory");
    RelayFetch& f = *fetch;
    if (!f.buffer || std::get<2>(*f.buffer) < total) {
        constexpr uint64_t STEP = 16 << 20;
        const uint64_t size = (total + STEP - 1) / STEP * STEP;
        auto made = shared_buffer(Pool::ReadBack, size);
        if (made) {
            f.buffer.emplace(std::move(made->first), size_t(reinterpret_cast<uintptr_t>(made->second)), size);
        } else {
            f.buffer.reset();
        }
    }
    if (!f.buffer) {
        fail(std::format("no memory to fetch what shaders wrote to the card's memory ({} bytes)", total));
    }
    ID3D12Resource* buffer = std::get<0>(*f.buffer).get();
    const size_t data = std::get<1>(*f.buffer);
    f.sent += 1;
    ID3D12CommandAllocator* allocator = f.list.allocator.get();
    ID3D12GraphicsCommandList* list = f.list.list.get();
    const Com<ID3D12Fence> fence = f.fence;
    const HANDLE done_event = f.event;
    const uint64_t sent = f.sent;
    const auto waiting = std::chrono::steady_clock::now();
    uint64_t after = 0;
    // Trail's tail gallop squatted for by this hunter; breathing baskets (twins clutched by plans); watch fire and
    // drum beat this hunter's.
    const HRESULT ran = [&]() -> HRESULT {
        HRESULT hr = allocator->Reset();
        if (SUCCEEDED(hr)) hr = list->Reset(allocator, nullptr);
        if (FAILED(hr)) return hr;
        for (const Landing& p : pieces) list->CopyBufferRegion(buffer, p.at, p.copy->buffer.get(), p.lo, p.hi - p.lo);
        hr = list->Close();
        if (FAILED(hr)) return hr;
        ID3D12CommandList* lists[] = {list};
        // In marching order of picture magic waiting row, where each hurl trots: hurls of big beast pebbles so far up
        // trail of this retrieve, each later one at tail of it. At tail of counting magic waiting row's toil hurled
        // so far too: twins it sniffs scratched that rock; and counting magic waiting row's trails hurled behind it
        // trot at tail of it (Host::behind_fetch), so it no moon sniffs shard later flight carving.
        {
            auto queue_order = QUEUE_ORDER.lock();
            ID3D12CommandQueue* graphics = queues[queues::GRAPHICS].get();
            this->order(queues::GRAPHICS, signalled[queues::COMPUTE].load(std::memory_order_acquire), queues::WHY_SEND);
            graphics->ExecuteCommandLists(1, lists);
            hr = graphics->Signal(fence.get(), sent);
            if (FAILED(hr)) return hr;
            {
                auto mark = RELAY_FETCH.lock();
                const uint64_t told = *mark ? (*mark)->told : 0;
                *mark = FetchMark{fence, sent, told};
            }
            after = *queue_order;
        }
        card_sent(queues::GRAPHICS);
        VICIOUS_GPU_ZONE("wait: the card (card copies fetched)");
        return wait_card(fence.get(), sent, done_event, "the relay's fetch") ? S_OK : DXGI_ERROR_DEVICE_REMOVED;
    }();
    if (FAILED(ran)) {
        fail(std::format("what shaders wrote to the card's memory could not be fetched ({})", error_text(ran)));
    }
    // This retrieve bring pebbles of flights in air this sun: their own nests older than what it drops in Head
    // stone's flank that rock (relay_card_inflight). Hurls up to `after` numbered, and offering numbered `after` not
    // trails on waiting row yet; each one before it (offering knot).
    if (after > 1) {
        auto work = CARD_WORK.lock();
        if (*work && (*work)->inflight) {
            auto& brought = (*work)->inflight->brought;
            for (const Landing& p : pieces) brought.emplace_back(ShadowRef(p.copy), p.lo, p.hi, after - 1);
        }
    }
    const uint64_t us = micros_since(waiting);
    RELAY_STATS[3].fetch_add(us, std::memory_order_relaxed);
    mirror::shadow_card_stats_[3].fetch_add(pieces.size(), std::memory_order_relaxed);
    mirror::shadow_card_stats_[4].fetch_add(total, std::memory_order_relaxed);
    mirror::shadow_card_stats_[5].fetch_add(1, std::memory_order_relaxed);
    mirror::shadow_card_stats_[6].fetch_add(us, std::memory_order_relaxed);
    // Shards's watchmans cracked in one pack, twin by twin, before any drop home.
    open_runs(
        pieces, [](const Landing& p) { return p.copy; }, [](const Landing& p) { return p.copy; },
        [](const Landing& p) { return p.lo; }, [](const Landing& p) { return p.hi; });
    std::vector<uint8_t> title;
    size_t written = 0;
    for (const Landing& p : pieces) {
        // Ground drawing of retrieved pebbles, `total` of them; twin into it gallop.
        const uint8_t* gpu = reinterpret_cast<const uint8_t*>(data + p.at);
        written += p.copy->card_merge_relay(p.lo, gpu, p.hi - p.lo, after, title);
    }
    COPY_BACK[1].fetch_add(written, std::memory_order_relaxed);
    mirror::shadow_relay_fetched(std::min(last_sent_as, after));
}

// Host::relay_card_back's head way: shards these plans' sniffs side by side flagged grabbed from nests their own
// sniff side by side trails copied them to (CARD_FETCH) and merged, plan by plan in scratch's marching order, with no
// trail or squat of ours. No (empty paw merged) if any plan no can land so; shouter next sun retrieves them all.
//
// Merge's "fetched after" (Shadow::card_merge_relay) plan's own sent_as. QUEUE_ORDER raised just in
// Host::card_before, under
// submission lock, and that lock is held until the submission's lists and
// Sniff side by side's trail on waiting row at tail of sync trail: so when sniff side by side's trail galloped, fire
// spirit received exactly hurls 1..=sent_as of big beast pebbles and no later one, that what merge's skip of later
// hurls grunts for. (grey retrieve, by contrast, galloped whenever it pawed at waiting row, and grabbed tally at own
// ExecuteCommandLists.)
//
// When landing trots grey way in stead, all of it: retrieve grey way brings fire spirit's pebbles as they this sun,
// newer than nests of plans in air next sun, and merging older nest behind it drop flight's pebbles home over later
// flight's. For same reason pebbles such retrieve brought (CardInflight::brought) walked off out of nests of flights
// whose trails on waiting row up trail of it: Head stone's flank clutches what fire spirit clutched behind them that
// rock. Rest of their nests merged, newer than any bone merged that rock before. (Walked off out full belly, flight
// hurled before such retrieve to land grey way, retrieve grabbing later tally still: one overflow hoarded each
// landing on grey way as flights in air.) Plans land in scratch's marching order, each plan's nest as it good paw at
// tail of own trails, so each merge this rock of pebbles no less than as wet born as Head stone's flank clutches.
//
// Shortcut: all or empty paw per landing, and plan whose shards overflow nests lands grey way for all shards, not
// just ones walked off out.
bool Host::relay_card_inflight(std::span<const CardPlan* const> plans) const {
    VICIOUS_GPU_ZONE("relay: card copies fetched in flight");
    std::vector<Landing> pieces;
    uint64_t looked = 0;
    {
        auto held = CARD_WORK.lock();
        if (!*held) return false;
        const CardWork& work = **held;
        if (!work.inflight) return false;
        const CardInflight& inflight = *work.inflight;
        const size_t dwords = size_t(std::get<2>(work.differs) / 4);
        // Mappings of catches and tickets. Sniffs side by side and retrieves of these plans gallop, and their four
        // pebbles tossed to no other plan before these done with (card_done).
        const uint32_t* differs = reinterpret_cast<const uint32_t*>(std::get<1>(work.differs));
        const uint32_t* table = reinterpret_cast<const uint32_t*>(std::get<1>(inflight.table)) + 1;
        const uint32_t slots = std::get<2>(inflight.fetched);
        PieceFlags flags;
        struct Taken {
            size_t lo, hi;
            uint32_t before;  // Stretch of same shard grabbed before it
        };
        std::vector<Taken> taken;
        std::vector<const std::tuple<ShadowRef, size_t, size_t, uint64_t>*> newer;
        for (const CardPlan* plan : plans) {
            if (plan->ranges.empty()) continue;
            if (!plan->inflight ||
                std::any_of(plan->ranges.begin(), plan->ranges.end(), [](const CardRange& r) { return !r.compared; })) {
                return false;
            }
            flags.clear();
            for (const CardRange& r : plan->ranges) {
                if (size_t(r.at) + r.span.pieces > dwords) return false;
                looked += r.span.pieces;
                for (uint32_t p = 0; p < r.span.pieces; p++) {
                    if (differs[r.at + p] == 0) continue;
                    const uint32_t entry = table[r.at + p];
                    if (entry == INFLIGHT_NONE) return false;
                    if (!inflight_gets_slot(entry, plan->inflight_landed, slots)) {
                        INFLIGHT_STATS[2].fetch_add(1, std::memory_order_relaxed);
                        return false;
                    }
                    flags.add(r.shadow.get(), r.span.first + p, entry);
                }
            }
            // What retrieves brought behind this flight galloped.
            newer.clear();
            for (const auto& b : inflight.brought) {
                if (std::get<3>(b) >= plan->sent_as) newer.push_back(&b);
            }
            taken.clear();
            const bool all = flags.each(*plan, [&](const CardRange& r, uint32_t p, PieceFlags::Piece& piece) {
                const auto [lo, hi] = r.shadow->card_piece(r.span, p);
                if (lo >= hi) return true;
                // same stretch under other stretch of plan: one time.
                for (uint32_t t = piece.last; t != ~0u; t = taken[t].before) {
                    if (taken[t].lo == lo && taken[t].hi == hi) return true;
                }
                taken.push_back({lo, hi, std::exchange(piece.last, uint32_t(taken.size()))});
                const size_t from = inflight_piece_from(r.span, p);
                if (lo < from || uint64_t(hi - from) > INFLIGHT_SLOT) return false;
                const size_t slot = std::get<1>(inflight.fetched) + size_t(piece.ticket % slots) * size_t(INFLIGHT_SLOT);
                std::vector<Range> left_out;
                for (const auto* b : newer) {
                    const auto& [shadow, b_lo, b_hi, b_after] = *b;
                    if (shadow == r.shadow && b_lo < hi && b_hi > lo) left_out.emplace_back(b_lo, b_hi);
                }
                if (left_out.empty()) {
                    pieces.push_back({r.shadow.get(), lo, hi, slot + (lo - from), plan->sent_as});
                    return true;
                }
                for (const auto& [a, b] : mirror::shadow_outside(lo, hi, std::move(left_out))) {
                    pieces.push_back({r.shadow.get(), a, b, slot + (a - from), plan->sent_as});
                }
                return true;
            });
            if (!all) return false;
        }
    }
    // Out of cave knot: no nest of these plans scratched over before their tickets landed (inflight_tickets_landed,
    // behind this).
    std::vector<uint8_t> title;
    size_t written = 0;
    uint64_t bytes = 0;
    for (const Landing& p : pieces) {
        // In belly ground drawing of nests (checked up hill); twin into it galloped in plan's flight, that fire
        // spirit gallop.
        const uint8_t* gpu = reinterpret_cast<const uint8_t*>(p.at);
        written += p.copy->card_merge_relay(p.lo, gpu, p.hi - p.lo, p.after, title);
        bytes += p.hi - p.lo;
    }
    mirror::shadow_card_stats_[2].fetch_add(looked, std::memory_order_relaxed);
    COPY_BACK[1].fetch_add(written, std::memory_order_relaxed);
    INFLIGHT_STATS[0].fetch_add(pieces.size(), std::memory_order_relaxed);
    INFLIGHT_STATS[1].fetch_add(bytes, std::memory_order_relaxed);
    // One behind merge of later plan, or retrieve grey way hurled this sun.
    std::optional<uint64_t> last;
    for (const CardPlan* p : plans) last = std::max(last.value_or(0), p->sent_as);
    if (last) mirror::shadow_relay_fetched(*last);
    return true;
}

// Late, on hunter that lands flights: `items` head things of scratch, flights fire spirit gallop and what follows
// them. What their spells scratched trots into big beast cave (twins in fire spirit's cave head, next sun others,
// each pebble one time whichever flights declared it); next sun each flight's stretches done with; next sun, in
// scratch's marching order, each flight's sniff-backs, bottom-of-pipe scratches and watch fire signals at tail of it.
// Big beast cave complete before big beast told any bone.
void Host::relay_land(std::vector<Late> items, std::optional<RelayFetch>& fetch) const {
    VICIOUS_GPU_ZONE("relay: land flights");
    const auto landing = std::chrono::steady_clock::now();
    VmEntered phase(mirror::Phase::RelayLand);
    {
        std::vector<const Flight*> flights;
        for (const Late& item : items) {
            if (const Flight* f = std::get_if<Flight>(&item)) flights.push_back(f);
        }
        if (!flights.empty()) {
            if (FAILED(device->GetDeviceRemovedReason())) {
                // Removed fire pit's watch fires sniff as pawed at (vkd3d-proton with stumble smoke sign and
                // breadcrumbs asleep), so these each flight scratch clutched, ones fire spirit finished before
                // stumble among them: that one it stood in no smelled this rock, so all named. (With stumble smoke
                // sign on, watch fires stay blocked and squat for head unfinished flight call sounds it, wait_card.)
                say_flights(flights, "landing at the removal", 3, true);
                std::vector<const HostList*> runs;
                for (const Flight* f : flights) {
                    for (size_t i : f->order) runs.push_back(host_of(f->lists[i]));
                }
                fail(std::format("host GPU device removed after {} submissions sent ahead of {} lists{}{}",
                                 flights.size(), runs.size(), removal_data(runs), last_notes(runs)));
            }
            std::vector<const CardPlan*> plans;
            for (const Flight* f : flights) {
                if (f->card) plans.push_back(&*f->card);
            }
            relay_card_back(plans, fetch);
            std::vector<Declared> back;
            for (const Flight* flight : flights) {
                for (const Declared& d : flight->back) {
                    auto it = std::find_if(back.begin(), back.end(), [&](const Declared& b) { return b.copy == d.copy; });
                    if (it != back.end()) {
                        for (const Range& range : d.ranges) {
                            if (std::find(it->ranges.begin(), it->ranges.end(), range) == it->ranges.end()) {
                                it->ranges.push_back(range);
                            }
                        }
                    } else {
                        back.push_back(Declared{d.copy, d.ranges});
                    }
                }
            }
            relay_hand_back(back);
            // Just this sun, and flight by flight: stretch other flight in air declared too stays stone rolled on to
            // refreshes.
            for (const Flight* flight : flights) release(*flight);
            COPY_BACK[0].fetch_add(micros_since(landing), std::memory_order_relaxed);
            RELAY_STATS[0].fetch_add(1, std::memory_order_relaxed);
            RELAY_STATS[1].fetch_add(flights.size(), std::memory_order_relaxed);
        }
    }
    // In marching order tossed: what tells big beast fire spirit done.
    uint64_t last = 0;
    std::vector<std::pair<std::vector<list::Detached>, std::vector<size_t>>> landed;
    for (Late& item : items) {
        if (Flight* flight = std::get_if<Flight>(&item)) {
            last = flight->number;
            for (size_t run = 0; run < flight->order.size(); run++) {
                const size_t i = flight->order[run];
                cardzones::layers_landed(flight->layers, run, flight->sent_at);
                read_backs(*host_of(flight->lists[i]));
                cardzones::landed(flight->queue, *host_of(flight->lists[i]), flight->sent_at);
            }
            cardzones::layers_landed(flight->layers, SIZE_MAX, flight->sent_at);
            if (flight->card) card_done(std::move(*flight->card));
            landed.emplace_back(std::move(flight->lists), std::move(flight->order));
        } else if (LateWrite* w = std::get_if<LateWrite>(&item)) {
            queue::written_write(w->what, reinterpret_cast<uint8_t*>(w->at), w->bytes);
        } else if (LateSignal* s = std::get_if<LateSignal>(&item)) {
            vicious_gpu_fence_reached(reinterpret_cast<const void*>(s->fence), s->value);
        }
    }
    if (last > 0) {
        FINISHED.store(last, std::memory_order_release);
        slots_landed();
        presents_landed(last);
    }
    (void)log_messages();
    {
        auto held = line();
        Line& l = *held;
        if (!landed.empty()) {
            const auto at = std::chrono::steady_clock::now();
            for (auto& [lists, order] : landed) l.landed.emplace_back(at, std::move(lists), std::move(order));
            size_t waiting = 0;
            for (const auto& kept : l.landed) waiting += std::get<1>(kept).size();
            atomic_raise(LAND_STATS[0], waiting);
        }
        l.in_hand.clear();
        // What still in air, from flights that.
        l.written.clear();
        l.by_copy.clear();
        l.lists = 0;
        std::vector<Range> ranges;
        std::vector<std::tuple<size_t, size_t, size_t>> copy_ranges;
        for (const Late& item : l.line) {
            const Flight* flight = std::get_if<Flight>(&item);
            if (!flight) continue;
            l.lists += std::max<size_t>(flight->order.size(), 1);
            for (const Declared& d : flight->back) {
                const size_t owner = size_t(reinterpret_cast<uintptr_t>(d.copy.get()));
                ranges.insert(ranges.end(), d.ranges.begin(), d.ranges.end());
                for (const auto& [a, b] : d.ranges) copy_ranges.emplace_back(owner, a, b);
            }
            ranges.insert(ranges.end(), flight->backs.begin(), flight->backs.end());
            for (const auto& [a, b] : flight->backs) copy_ranges.emplace_back(0, a, b);
            for (const auto& [owner, a, b] : closed_in_line(flight->closed)) {
                ranges.emplace_back(a, b);
                copy_ranges.emplace_back(owner, a, b);
            }
        }
        join_ranges(l.written, ranges);
        join_copy_ranges(l.by_copy, copy_ranges);
        in_air_changed(l.written, l.by_copy);
        l.settling = false;
        // What waiting rows clutch squinted at by helper hunter (it grabs knots waiter clutch); landed trails wash
        // clean by lander, that this landing's notice wakes: not this rock, where each settle squats for landing to
        // dusk.
        l.poke = true;
    }
    LINE_MOVED.notify_all();
    LINE_LANDED.notify_all();
    // Just this sun, with no knot clutched and waiters woken: lets fall hunger for
    // neither the line's lock nor the submission lock, and no waiter counts
    // On these things trotted when it wakes (settle for big beast
    // memory, a fence, a value or the count of lists in the air, all set
    // Up hill; fire spirit's meat share figures sniff, not squatted on).
    if (last > 0) bury(last);
    RELAY_STATS[4].fetch_add(micros_since(landing), std::memory_order_relaxed);
}

// Behind offering galloped, for twins in fire spirit's cave: shards of declared stretches that sniff side by side dug
// out differing (all of stretch it no sniff side by side) retrieved, with one more squat for fire spirit, and what
// spells scratched in them trots into big beast cave. `submitted` clutches tail berrys signalled on waiting rows's
// watch fires (retrieve trots to picture magic waiting row). `seen` clutches shards retrieved old news since fire
// spirit tail squatted for (several offerings settled in one pack call sound same ones).
void Host::card_back(const CardPlan& plan, std::array<uint64_t, 2>& values,
                     FastSet<std::tuple<size_t, size_t, size_t>>& seen) const {
    VICIOUS_GPU_ZONE("card copies back");
    if (plan.ranges.empty()) return;
    auto held = CARD_WORK.lock();
    if (!*held) return;
    CardWork& work = **held;
    // Ground drawing of catches, that sniff side by side (it gallop) scratched.
    const uint32_t* differs = reinterpret_cast<const uint32_t*>(std::get<1>(work.differs));
    // Shards to retrieve: stretch, step counts in twin, and where pebbles wander in down.
    std::vector<std::tuple<size_t, size_t, size_t, uint64_t>> pieces;
    uint64_t total = 0;
    for (size_t i = 0; i < plan.ranges.size(); i++) {
        const CardRange& r = plan.ranges[i];
        for (uint32_t p = 0; p < r.span.pieces; p++) {
            if (r.compared && differs[r.at + p] == 0) continue;
            const auto [lo, hi] = r.shadow->card_piece(r.span, p);
            if (lo < hi && seen.insert({size_t(reinterpret_cast<uintptr_t>(r.shadow.get())), lo, hi}).second) {
                pieces.emplace_back(i, lo, hi, total);
                total += hi - lo;
            }
        }
        mirror::shadow_card_stats_[2].fetch_add(r.span.pieces, std::memory_order_relaxed);
    }
    std::vector<size_t> written(plan.ranges.size(), 0);
    if (!pieces.empty()) {
        if (!work.fetched || std::get<2>(*work.fetched) < total) {
            constexpr uint64_t STEP = 16 << 20;
            const uint64_t size = (total + STEP - 1) / STEP * STEP;
            auto made = shared_buffer(Pool::ReadBack, size);
            if (made) {
                work.fetched.emplace(std::move(made->first), size_t(reinterpret_cast<uintptr_t>(made->second)), size);
            } else {
                work.fetched.reset();
            }
        }
        if (!work.fetched) {
            fail(std::format("no memory to fetch what shaders wrote to the card's memory ({} bytes)", total));
        }
        ID3D12Resource* fetched = std::get<0>(*work.fetched).get();
        const size_t data = std::get<1>(*work.fetched);
        const auto waiting = std::chrono::steady_clock::now();
        ID3D12CommandAllocator* allocator = work.fetch.allocator.get();
        ID3D12GraphicsCommandList* list = work.fetch.list.get();
        // Trail's tail gallop squatted for; breathing baskets; watch fire and drum beat ours, under offering knot.
        const HRESULT ran = [&]() -> HRESULT {
            HRESULT hr = allocator->Reset();
            if (SUCCEEDED(hr)) hr = list->Reset(allocator, nullptr);
            if (FAILED(hr)) return hr;
            for (const auto& [i, lo, hi, at] : pieces) {
                list->CopyBufferRegion(fetched, at, plan.ranges[i].shadow->buffer.get(), lo, hi - lo);
            }
            hr = list->Close();
            if (FAILED(hr)) return hr;
            ID3D12CommandList* lists[] = {list};
            queues[queues::GRAPHICS]->ExecuteCommandLists(1, lists);
            card_sent(queues::GRAPHICS);
            auto value = signal(values, queues::GRAPHICS);
            if (auto* e = std::get_if<HostError>(&value)) return e->code;
            const bool was_working = working(false);
            const bool ran_here =
                wait_card(fences[queues::GRAPHICS].get(), std::get<uint64_t>(value), event, "a submission waited for at once");
            stood(waiting);
            working(was_working);
            return ran_here ? S_OK : DXGI_ERROR_DEVICE_REMOVED;
        }();
        if (FAILED(ran)) {
            fail(std::format("what shaders wrote to the card's memory could not be fetched ({})", error_text(ran)));
        }
        mirror::shadow_card_stats_[3].fetch_add(pieces.size(), std::memory_order_relaxed);
        mirror::shadow_card_stats_[4].fetch_add(total, std::memory_order_relaxed);
        mirror::shadow_card_stats_[5].fetch_add(1, std::memory_order_relaxed);
        mirror::shadow_card_stats_[6].fetch_add(micros_since(waiting), std::memory_order_relaxed);
        // Shards's watchmans cracked in one pack, twin by twin, before any drop home.
        open_runs(
            pieces, [](const auto& p) { return std::get<0>(p); },
            [&](const auto& p) -> const ShadowRef& { return plan.ranges[std::get<0>(p)].shadow; },
            [](const auto& p) { return std::get<1>(p); }, [](const auto& p) { return std::get<2>(p); });
        std::vector<uint8_t> title;
        for (const auto& [i, lo, hi, at] : pieces) {
            // Ground drawing of retrieved pebbles, `total` of them; twin into it gallop.
            const uint8_t* gpu = reinterpret_cast<const uint8_t*>(data + size_t(at));
            written[i] += plan.ranges[i].shadow->card_merge(lo, gpu, hi - lo, title);
        }
    }
    for (size_t i = 0; i < plan.ranges.size(); i++) {
        COPY_BACK[1].fetch_add(written[i], std::memory_order_relaxed);
#ifdef VICIOUS_DIAGNOSTICS
        const auto [from, to] = plan.ranges[i].declared;
        vicious_gpu_copystat_compared(from, to - from, written[i]);
#endif
    }
}

}  // Namespace vicious::gpu::host

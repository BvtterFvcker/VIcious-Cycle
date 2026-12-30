// Copies in the card's memory: the card's clock heard of each send of ours,
// the compare and the fetch made, what goes up before a submission's lists
// and the compare behind them, and what shaders wrote brought back down (at
// once under the submission lock, or by the relay when flights land).
#include "gpu/host/host.h"

#include <d3dcompiler.h>

#include <algorithm>
#ifdef VICIOUS_DIAGNOSTICS
#include "core/tally.h"
#endif

namespace vicious::gpu::host {

namespace {

// The list sent to the host's graphics queue under the host zone, the lists
// kept for the title's (Host::sends_hold) in the same call ahead of it; what
// follows those stays for the title's own.
HRESULT close_and_send(const Host& host, ID3D12GraphicsCommandList* list) {
    ZoneWithin zone(ZoneKind::Host);
    const HRESULT hr = list->Close();
    if (FAILED(hr)) return hr;
    std::vector<ID3D12CommandList*> lists = host.held_lists();
    lists.push_back(list);
    host.queues[queues::GRAPHICS]->ExecuteCommandLists(UINT(lists.size()), lists.data());
    return S_OK;
}

// A copy's card side: the "before" buffer of hashes (a reference of ours) and
// the copy's size; none for a copy not in the card's memory.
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

uint64_t micros_since(std::chrono::steady_clock::time_point since) {
    return uint64_t(
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - since).count());
}

// A compute shader of ours compiled (cs_5_1, "main"); `errors` gets the
// compiler's words where it failed.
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

// The pieces' guards opened together, run by run of the same `key`, before
// any is put back: each run's (offset, bytes) told to its copy.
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

}  // namespace

// Lists of ours just went to host queue `queue`: the clock's signal goes
// behind them, and that queue's idle stretch, if one was under way, ends
// here, with the card's if the other queue was idle too (CARD_CLOCK_US).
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

// Whether the host has what copies in the card's memory need (three lists
// and the compare); made at the first ask. A copy goes to the card's memory
// only if it has.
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
    // A megabyte of results: 262,144 pieces, 16 GB of declared ranges in one
    // submission.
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

// CardInflight for `results` bytes of the compare's results; none (and the
// old fetch) if the shader or the memory cannot be had.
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
        // The mapping holds the counter; nothing of ours ran on the card with
        // it yet.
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

// Before a submission's lists run, for copies in the card's memory (shadow's
// cards): what changed on their CPU side since the last submission goes to
// their card side (a list of ours, run now; the submission's lists follow it
// on the queue), and the ranges this submission's shaders may write get a
// compare to run after its lists. None if there is nothing to do.
//
// `flown`: the submission is sent ahead with late. Its compare then stores
// the hashes it makes (see PieceFlags and shadow's notes on the relay).
// `written`: what the submission's lists may write (declared_writes).
std::optional<CardPlan> Host::card_before(std::span<const Declared> written, bool flown) const {
    VICIOUS_GPU_ZONE("card_before: copies in the card's memory up");
    // Of the copies in the card's memory.
    std::vector<const Declared*> declared;
    for (const Declared& d : written) {
        if (d.copy->card) declared.push_back(&d);
    }
    // The compute flights in the air the sends below go behind
    // (Host::graphics_send): the newest, and what they touch (null: one of
    // them is not known). Taken before the order of the queue is held, which
    // the line's lock must not be taken under.
    uint64_t waited_for = 0;
    std::vector<Flying> air = in_the_air(queues::COMPUTE, 0, waited_for);
    std::erase_if(air, [&](const Flying& f) { return f.fence <= waited_for; });
    // With the relay: the order of the queue is held from here until what is
    // taken is on the queue, and the taking is numbered.
    std::optional<Locked<uint64_t>::Guard> queue_order;
    if (late()) queue_order.emplace(QUEUE_ORDER.lock());
    uint64_t sent_as = 0;
    if (queue_order) sent_as = ++**queue_order;
    auto dirty = mirror::shadow_card_dirty(sent_as);
    // The submission's copies between host copies (copy_late, refresh_late).
    std::vector<CardCopy> copies = std::exchange(CARD_COPIES, {});
    if (declared.empty() && dirty.empty() && copies.empty()) return std::nullopt;
    auto work_held = CARD_WORK.lock();
    if (!*work_held) return std::nullopt;
    CardWork& work = **work_held;
    // A copy whose shader writes are declared for the first time gets its
    // bytes from before, whole.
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
    // The sends below behind the compute flights in the air, and marked for
    // the compute queue's lists (Host::sends_signal).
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
    // (Two trips to river: could water and fish come home in one?)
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
    // A list of the card work's, or a new one.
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
        // The list's last run finished (it ran ahead of a submission that
        // was waited for, and came back after that); live buffers, and the
        // ranges lie in them.
        const HRESULT recorded = [&]() -> HRESULT {
            {
                ZoneWithin zone(ZoneKind::Host);
                HRESULT hr = allocator->Reset();
                if (SUCCEEDED(hr)) hr = list->Reset(allocator, nullptr);
                if (FAILED(hr)) return hr;
            }
            cardzones::layer(list, true, "layer: card copies brought up to date");
            // All copies first, then one barrier, then all passes.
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
                // No twin (it cost the card the copy's size again, 399 MB in
                // one run): `before` holds a 128-bit hash of each 64 KiB
                // piece. The pieces just sent up are hashed again, all of them
                // the first time; the compare after the lists hashes the
                // declared pieces and flags those whose hash is another.
                list->SetComputeRootSignature(work.root.get());
                list->SetPipelineState(work.pso.get());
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
    // Behind the send-up, at its list's end where it has none of their buffers,
    // else in a list of their own (every buffer starts it in the common state
    // and is in one state there: a copy's source, or its destination): the
    // copies between host copies, behind the flights'
    // shader writes (the graphics queue's by its order, the compute queue's by
    // the wait above), ahead of the submission's lists.
    if (!copies.empty() && !joined) {
        auto sync = take_list(work.sync);
        if (!sync) fail("no host list for copies between host copies on the card");
        ID3D12CommandAllocator* allocator = sync->allocator.get();
        ID3D12GraphicsCommandList* list = sync->list.get();
        // As for the send-up's list; the ranges lie in the buffers (checked
        // when they were planned).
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
    // The copies' buffers live until the flight lands.
    CardPlan plan;
    for (auto& [shadow, ranges] : dirty) plan.synced.push_back(std::move(shadow));
    for (auto& c : copies) {
        plan.synced.push_back(std::move(c.src));
        plan.synced.push_back(std::move(c.dst));
    }
    queue_order.reset();
    plan.lists = std::move(used);
    plan.sent_as = sent_as;
    // Each byte once, as the copy-back joins the declared ranges. The results
    // go behind those of plans still in the air.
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
        // The list's last run finished (its submission was waited for, and it
        // came back after that); live buffers; the compare's own root
        // signature.
        const HRESULT recorded = [&]() -> HRESULT {
            HRESULT hr = allocator->Reset();
            if (SUCCEEDED(hr)) hr = list->Reset(allocator, nullptr);
            if (FAILED(hr)) return hr;
            cardzones::layer(list, false, "layer: compare of card copies");
            // What the submission's lists wrote, first (a buffer the card
            // copied into is compared as one its shaders wrote).
            commands::barriers_all_written(list);
            list->SetComputeRootSignature(work.root.get());
            list->SetPipelineState(work.pso.get());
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
            // The fetch inside the flight (relay_card_inflight): behind every
            // compare of the list, the pieces they flagged go to slots in the
            // PC's memory.
            if (flown && work.inflight) {
                const CardInflight& inflight = *work.inflight;
                commands::barriers_all_written(list);
                list->SetComputeRootSignature(inflight.root.get());
                list->SetPipelineState(inflight.pso.get());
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

// With late: whether the compare's result area is half taken by plans in the
// air. It starts from the beginning only when no plan is out, so the caller
// lets the flights land first.
bool Host::card_results_low() const {
    auto work = CARD_WORK.lock();
    return *work && uint64_t((*work)->taken) * 8 > std::get<2>((*work)->differs);
}

// The plan's submission has run and its results were read (Host::card_back):
// its lists are free for the next plan. Called when nothing of ours is on the
// card, so the compare's results start from the beginning again.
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
    // With the relay other plans may be on the card, their results not read
    // yet: the area starts again only when none is out.
    if (!late() || work.out == 0) work.taken = 0;
}

// The relay's own list, fence, event for Host::relay_card_back.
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

// Copies subresources of `texture` (in a state a copy reads, with no move)
// into a read-back buffer at their footprints (`parts`, offsets from the
// buffer's start; `total` its bytes), on the graphics queue behind everything
// sent to it so far, with a list, a fence and an event of the layer's own
// (one such read at a time), and waits for it: the buffer's bytes. The
// layer's fences and submission numbers are not touched; the card's clock
// hears of the list as of any of ours. For mips' level_image, on the thread
// that asks.
std::optional<std::vector<uint8_t>> Host::read_now(
    ID3D12Resource* texture, std::span<const std::pair<uint32_t, D3D12_PLACED_SUBRESOURCE_FOOTPRINT>> parts,
    uint64_t total) const {
    struct Own {
        Prelude list;
        Com<ID3D12Fence> fence;
        HANDLE event = nullptr;
        uint64_t sent = 0;
        // What the last read's copy uses, until the card has run it.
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
    // (A read whose copy the card has not been seen to run is the last.)
    if (!card_passed(o.fence.get(), o.sent)) return std::nullopt;
    Com<ID3D12Resource> buffer = read_back_buffer(Pool::ReadBack, total);
    if (!buffer) return std::nullopt;
    ID3D12CommandAllocator* allocator = o.list.allocator.get();
    ID3D12GraphicsCommandList* list = o.list.list.get();
    ID3D12Fence* fence = o.fence.get();
    const uint64_t sent = o.sent + 1;
    // The list's last run was waited for under this lock; a live texture and
    // buffer, footprints inside the buffer, subresources of the texture; the
    // fence and the event are ours.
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
        // A list that was not sent may be left half recorded: a new one next.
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
    // A read-back buffer of `total` bytes the card has written and finished
    // with; mapped for reading, copied, unmapped with nothing written.
    if (FAILED(buffer->Map(0, &read, &data))) return std::nullopt;
    std::vector<uint8_t> bytes(static_cast<const uint8_t*>(data), static_cast<const uint8_t*>(data) + total);
    buffer->Unmap(0, &written);
    return bytes;
}

namespace {

// The pieces of copies one plan's compare flagged. A piece flagged under one
// of the plan's ranges is taken under every range that holds it.
struct PieceFlags {
    struct Piece {
        const mirror::Shadow* copy;
        uint32_t number;
        uint32_t order;   // as found: the first of equal ones counts
        uint32_t ticket;  // of its slot, with a flight's own fetch
        uint32_t last;    // the stretch taken of it last (relay_card_inflight), ~0 for none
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
    // `f(range, place of the piece in the range, piece)` for every range of
    // the plan and each flagged piece in it, in the plan's order.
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

// A stretch of a copy a landing takes: offset and end in it, and where its
// bytes are (an address, or a place in the fetched buffer).
struct Landing {
    mirror::Shadow* copy;
    size_t lo, hi;
    size_t at;
    uint64_t after;  // fetched after this send
};

}  // namespace

// late, on the thread that lands flights: for the plans of the flights being
// landed (the card has run them), the pieces their compares flagged are
// fetched, once each, with a list and a wait of this thread's own, and what
// shaders wrote in them goes into title memory (Shadow::card_merge_relay). As
// Host::card_back, but: no submission lock; a piece flagged under one range
// of a plan is fetched under all (PieceFlags); the fetch runs behind
// whatever was sent meanwhile, so it may bring a later flight's bytes, which
// that flight's landing then finds merged already; and nothing is sent back
// up.
//
// The pieces are first looked for where the flights' own compare lists put
// them (Host::relay_card_inflight); only a landing that cannot take them from
// there fetches, as here.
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
        // The mapping of the results. The compares of these plans have run,
        // and their dwords are given to no other plan before these are done
        // with (card_done).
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
    // The send the last of these plans went behind: only sends up to it are
    // older than the next merge, which may be of a flight in the air now,
    // with bytes from when it ran.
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
    // The list's last run was waited for by this thread; live buffers (the
    // copies are held by the plans); the fence and the event are this
    // thread's.
    const HRESULT ran = [&]() -> HRESULT {
        HRESULT hr = allocator->Reset();
        if (SUCCEEDED(hr)) hr = list->Reset(allocator, nullptr);
        if (FAILED(hr)) return hr;
        for (const Landing& p : pieces) list->CopyBufferRegion(buffer, p.at, p.copy->buffer.get(), p.lo, p.hi - p.lo);
        hr = list->Close();
        if (FAILED(hr)) return hr;
        ID3D12CommandList* lists[] = {list};
        // In the order of the graphics queue, where every send goes: the
        // sends of title bytes so far are ahead of this fetch, every later
        // one behind it. Behind the compute queue's work sent so far too: the
        // copies it reads may be written there; and the compute queue's lists
        // sent after it go behind it (Host::behind_fetch), so it never reads
        // a piece a later flight is writing.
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
    // This fetch may bring bytes of flights in the air now: their own slots
    // are older than what it puts in the CPU's side there
    // (relay_card_inflight). Sends up to `after` are numbered, and the
    // submission numbered `after` may not have its lists on the queue yet;
    // every one before it has (the submission lock).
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
    // The pieces' guards opened together, copy by copy, before any is put
    // back.
    open_runs(
        pieces, [](const Landing& p) { return p.copy; }, [](const Landing& p) { return p.copy; },
        [](const Landing& p) { return p.lo; }, [](const Landing& p) { return p.hi; });
    std::vector<uint8_t> title;
    size_t written = 0;
    for (const Landing& p : pieces) {
        // The mapping of the fetched bytes, `total` of them; the copy into it
        // has run.
        const uint8_t* gpu = reinterpret_cast<const uint8_t*>(data + p.at);
        written += p.copy->card_merge_relay(p.lo, gpu, p.hi - p.lo, after, title);
    }
    COPY_BACK[1].fetch_add(written, std::memory_order_relaxed);
    mirror::shadow_relay_fetched(std::min(last_sent_as, after));
}

// Host::relay_card_back's first way: the pieces these plans' compares
// flagged are taken from the slots their own compare lists copied them to
// (CARD_FETCH) and merged, plan by plan in the line's order, with no list or
// wait of ours. False (nothing merged) if any plan cannot land so; the caller
// then fetches them all.
//
// The merge's "fetched after" (Shadow::card_merge_relay) is the plan's own
// sent_as. QUEUE_ORDER is raised only in Host::card_before, under the
// submission lock, and that lock is held until the submission's lists and
// its compare's list are on the queue behind its sync list: so when the
// compare's list ran, the card had received exactly the sends 1..=sent_as of
// title bytes and no later one, which is what the merge's skip of later
// sends asks. (The old fetch, by contrast, ran whenever it reached the queue,
// and took the count at its own ExecuteCommandLists.)
//
// When a landing goes the old way instead, all of it does: a fetch the old
// way brings the card's bytes as they are now, newer than the slots of plans
// in the air then, and merging an older slot after it would put a flight's
// bytes back over a later flight's. For the same reason the bytes such a
// fetch brought (CardInflight::brought) are left out of the slots of flights
// whose lists were on the queue ahead of it: the CPU's side holds what the
// card held after them there. The rest of their slots is merged, newer than
// anything merged there before. (Left out whole, a flight sent before such a
// fetch would have had to land the old way, its fetch taking a later count
// still: one overflow kept every landing on the old way while flights were
// in the air.) Plans land in the line's order, each plan's slot as it was
// right behind its own lists, so every merge here is of bytes at least as new
// as the CPU's side holds.
//
// shortcut: all or nothing per landing, and a plan whose pieces overflow the
// slots lands the old way for all its pieces, not only the ones left out.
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
        // The mappings of the results and the tickets. The compares and
        // fetches of these plans have run, and their dwords are given to no
        // other plan before these are done with (card_done).
        const uint32_t* differs = reinterpret_cast<const uint32_t*>(std::get<1>(work.differs));
        const uint32_t* table = reinterpret_cast<const uint32_t*>(std::get<1>(inflight.table)) + 1;
        const uint32_t slots = std::get<2>(inflight.fetched);
        PieceFlags flags;
        struct Taken {
            size_t lo, hi;
            uint32_t before;  // the stretch of the same piece taken before it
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
            // What fetches brought after this flight ran.
            newer.clear();
            for (const auto& b : inflight.brought) {
                if (std::get<3>(b) >= plan->sent_as) newer.push_back(&b);
            }
            taken.clear();
            const bool all = flags.each(*plan, [&](const CardRange& r, uint32_t p, PieceFlags::Piece& piece) {
                const auto [lo, hi] = r.shadow->card_piece(r.span, p);
                if (lo >= hi) return true;
                // The same stretch under another range of the plan: once.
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
    // Outside the lock: no slot of these plans is written over before their
    // tickets are landed (inflight_tickets_landed, after this).
    std::vector<uint8_t> title;
    size_t written = 0;
    uint64_t bytes = 0;
    for (const Landing& p : pieces) {
        // Inside the mapping of the slots (checked above); the copy into it
        // ran in the plan's flight, which the card has run.
        const uint8_t* gpu = reinterpret_cast<const uint8_t*>(p.at);
        written += p.copy->card_merge_relay(p.lo, gpu, p.hi - p.lo, p.after, title);
        bytes += p.hi - p.lo;
    }
    mirror::shadow_card_stats_[2].fetch_add(looked, std::memory_order_relaxed);
    COPY_BACK[1].fetch_add(written, std::memory_order_relaxed);
    INFLIGHT_STATS[0].fetch_add(pieces.size(), std::memory_order_relaxed);
    INFLIGHT_STATS[1].fetch_add(bytes, std::memory_order_relaxed);
    // The next merge is of a later plan, or a fetch the old way sent now.
    std::optional<uint64_t> last;
    for (const CardPlan* p : plans) last = std::max(last.value_or(0), p->sent_as);
    if (last) mirror::shadow_relay_fetched(*last);
    return true;
}

// late, on the thread that lands flights: `items` are the first things of
// the line, flights the card has run and what follows them. What their
// shaders wrote goes into title memory (copies in the card's memory first,
// then the others, each byte once whichever flights declared it); then every
// flight's ranges are done with; then, in the line's order, each flight's
// read-backs, its bottom-of-pipe writes and the fence signals behind it.
// Title memory is complete before the title is told anything.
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
                // A removed device's fences read as reached (vkd3d-proton with
                // its fault report and breadcrumbs off), so these are every
                // flight the line held, the ones the card finished before the
                // fault among them: which one it stood in is not known here,
                // so all are named. (With the fault report on, fences stay
                // blocked and the wait for the first unfinished flight names
                // it, wait_card.)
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
            // Only now, and flight by flight: a range another flight in the
            // air declared too stays closed to refreshes.
            for (const Flight* flight : flights) release(*flight);
            COPY_BACK[0].fetch_add(micros_since(landing), std::memory_order_relaxed);
            RELAY_STATS[0].fetch_add(1, std::memory_order_relaxed);
            RELAY_STATS[1].fetch_add(flights.size(), std::memory_order_relaxed);
        }
    }
    // In the order given: what tells the title the card is done.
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
        // What is still in the air, from the flights that are.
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
        // What queues hold is looked at by the helper thread (it takes locks a
        // waiter may hold); the landed lists are reset by the lander, which
        // this landing's notice wakes: not here, where every settle waits for
        // the landing to end.
        l.poke = true;
    }
    LINE_MOVED.notify_all();
    LINE_LANDED.notify_all();
    // Only now, with no lock held and the waiters woken: the drops need
    // neither the line's lock nor the submission lock, and no waiter counts
    // on these objects being gone when it wakes (a settle is for title
    // memory, a fence, a value or the count of lists in the air, all set
    // above; the card's budget figures are read, not waited on).
    if (last > 0) bury(last);
    RELAY_STATS[4].fetch_add(micros_since(landing), std::memory_order_relaxed);
}

// After a submission ran, for copies in the card's memory: the pieces of the
// declared ranges that the compare found differing (all of a range it did
// not compare) are fetched, with one more wait for the card, and what shaders
// wrote in them goes into title memory. `submitted` holds the last values
// signalled on the queues' fences (the fetch goes to the graphics queue).
// `seen` holds the pieces fetched already since the card was last waited for
// (several submissions settled together name the same ones).
void Host::card_back(const CardPlan& plan, std::array<uint64_t, 2>& values,
                     FastSet<std::tuple<size_t, size_t, size_t>>& seen) const {
    VICIOUS_GPU_ZONE("card copies back");
    if (plan.ranges.empty()) return;
    auto held = CARD_WORK.lock();
    if (!*held) return;
    CardWork& work = **held;
    // The mapping of the results, which the compare (it has run) wrote.
    const uint32_t* differs = reinterpret_cast<const uint32_t*>(std::get<1>(work.differs));
    // The pieces to fetch: the range, the offsets in its copy, and where the
    // bytes come down.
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
        // The list's last run was waited for; live buffers; the fence and
        // event are ours, under the submission lock.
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
        // The pieces' guards opened together, copy by copy, before any is
        // put back.
        open_runs(
            pieces, [](const auto& p) { return std::get<0>(p); },
            [&](const auto& p) -> const ShadowRef& { return plan.ranges[std::get<0>(p)].shadow; },
            [](const auto& p) { return std::get<1>(p); }, [](const auto& p) { return std::get<2>(p); });
        std::vector<uint8_t> title;
        for (const auto& [i, lo, hi, at] : pieces) {
            // The mapping of the fetched bytes, `total` of them; the copy
            // into it has run.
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

}  // namespace vicious::gpu::host

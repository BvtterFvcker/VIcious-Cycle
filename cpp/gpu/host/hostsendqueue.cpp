// The host queues: the order between them (waits for the other queue's
// fence), their signals, the sends of a submission's lists (in groups, split
// by list type with the compute queue, with the structure builds' launches),
// the flights a queue has in the air, the waits the layer's own sends put on
// the graphics queue, and a submission sent ahead joining the line.
#include "gpu/host/host.h"

#include <algorithm>

namespace vicious::gpu::host {

namespace {

// The raw pointers of `lists` (a null where a list could not be had).
std::vector<ID3D12CommandList*> raw_lists(std::span<const Com<ID3D12CommandList>> lists) {
    std::vector<ID3D12CommandList*> out;
    out.reserve(lists.size());
    for (const Com<ID3D12CommandList>& l : lists) out.push_back(l.get());
    return out;
}

// What a submission sent ahead declared, closed and reads back: joined into
// the line's ranges in the air (all, and by copy).
void join_sent(Line& l, const Sent& sent) {
    std::vector<Range> ranges;
    std::vector<std::tuple<size_t, size_t, size_t>> copy_ranges;
    const auto closed = closed_in_line(sent.closed);
    for (const Declared& d : sent.back) ranges.insert(ranges.end(), d.ranges.begin(), d.ranges.end());
    ranges.insert(ranges.end(), sent.backs.begin(), sent.backs.end());
    for (const auto& [owner, a, b] : closed) ranges.emplace_back(a, b);
    for (const Declared& d : sent.back) {
        const size_t owner = size_t(reinterpret_cast<uintptr_t>(d.copy.get()));
        for (const auto& [a, b] : d.ranges) copy_ranges.emplace_back(owner, a, b);
    }
    for (const auto& [a, b] : sent.backs) copy_ranges.emplace_back(0, a, b);
    copy_ranges.insert(copy_ranges.end(), closed.begin(), closed.end());
    join_ranges(l.written, ranges);
    join_copy_ranges(l.by_copy, copy_ranges);
    in_air_changed(l.written, l.by_copy);
}

// A flight of `sent`, with its lists and their order.
Flight flight_of(Sent& sent, bool effects, uint64_t number, std::vector<list::Detached> lists,
                 std::vector<size_t> order) {
    Flight flight;
    flight.effects = effects;
    flight.number = number;
    flight.queue = sent.queue;
    flight.fence = sent.fence;
    flight.lists = std::move(lists);
    flight.order = std::move(order);
    flight.card = std::move(sent.card);
    flight.back = std::move(sent.back);
    flight.closed = std::move(sent.closed);
    flight.backs = std::move(sent.backs);
    flight.touch = std::move(sent.touch);
    flight.layers = std::move(sent.layers);
    flight.sent_at = sent.sent_at;
    return flight;
}

// The bottom-of-pipe writes of `sent`, behind its flight in the line.
void push_writes(Line& l, Sent& sent) {
    for (const auto& [at, what, bytes, mark] : sent.writes) l.line.push_back(LateWrite{at, what, bytes, mark});
}

}  // namespace

void Host::execute(std::span<const HostList* const> runs) const {
    (void)submit(runs, false, false, queues::GRAPHICS, {0, 0});
}

// Host queue `queue` runs nothing sent to it from here on before the other
// queue has run what is signalled on its fence up to `value` (a value
// signalled already): a wait on the queue, unless it was told to wait for
// that much before. Counted for `why` (a WHY_ place of queues) if a wait was
// put on the queue. Taken under the lock of Host::waited, so that whatever
// any thread sends to the queue after it returns is behind the wait.
bool Host::order(size_t queue, uint64_t value, size_t why) const {
    auto held = waited.lock();
    const size_t other = queues::other(queue);
    if (value <= (*held)[queue] || fences[other]->GetCompletedValue() >= value) return false;
    // Our queue and the other queue's fence, at a value whose signal is on
    // that queue.
    const HRESULT hr = queues[queue]->Wait(fences[other].get(), value);
    if (FAILED(hr)) fail(std::format("a host queue could not be told to wait for the other ({})", error_text(hr)));
    (*held)[queue] = value;
    vicious_gpu_queues_waited(queue, why);
    cardzones::behind(queue, cardzones::WAIT_OTHER);
    // For the card's clock: the queue stands at this wait once what was
    // sent to it so far has run, until the other reaches `value`.
    if (CardClock* clock = card_clock()) {
        {
            auto state = clock->state.lock();
            const uint64_t before = state->sent[queue];
            state->waits[queue].emplace_back(before, value);
        }
        clock->waits[queue].notify_one();
    }
    return true;
}

// What host queue `queue`'s clock reads now, the clock its lists'
// timestamps are taken from, and its ticks a second.
std::optional<std::pair<uint64_t, uint64_t>> Host::queue_clock(size_t queue) const {
    uint64_t card = 0;
    uint64_t ours = 0;
    if (FAILED(queues[queue]->GetClockCalibration(&card, &ours))) return std::nullopt;
    uint64_t frequency = 0;
    if (FAILED(queues[queue]->GetTimestampFrequency(&frequency))) return std::nullopt;
    return std::make_pair(card, frequency);
}

// Signals host queue `queue`'s fence behind what was sent to it: the value
// (`submitted` is the submission lock's).
Result<uint64_t> Host::signal(std::array<uint64_t, 2>& values, size_t queue) const {
    values[queue] += 1;
    const uint64_t value = values[queue];
    const HRESULT hr = queues[queue]->Signal(fences[queue].get(), value);
    if (FAILED(hr)) return HostError{hr, {}};
    signalled[queue].store(value, std::memory_order_release);
    return value;
}

// Sends a submission's `lists` to host queue `queue` and signals its fence
// behind them: the value. Counted as sent beside the other queue's work
// where that queue has work the card may still run that this one was not
// told to wait for (diagnostics).
Result<uint64_t> Host::send_lists(std::array<uint64_t, 2>& values, size_t queue,
                                  std::span<const Com<ID3D12CommandList>> lists) const {
    // (None where every list of the submission was left out: then only the
    // signal is sent.)
    if (!lists.empty()) {
        const auto pq = presentq::parts_of(*this);
        vicious_gpu_presentq_title_send(&pq, queue);
        cardzones::sending(queue);
        const HRESULT hr = execute_split(values, queue, lists);
        if (FAILED(hr)) return HostError{hr, {}};
    }
#ifdef VICIOUS_DIAGNOSTICS
    {
        const size_t other = queues::other(queue);
        const uint64_t was = (*waited.lock())[queue];
        const uint64_t done = fences[other]->GetCompletedValue();
        vicious_gpu_queues_sent(queue, signalled[other].load(std::memory_order_acquire) > std::max(was, done) ? 1 : 0);
    }
#else
    vicious_gpu_queues_sent(queue, 0);
#endif
    return signal(values, queue);
}

// ExecuteCommandLists of a submission's `lists` on host queue `queue`. With
// VICIOUS_COMPUTE_QUEUE=compute the compute queue takes compute lists only:
// a submission's lists sent to it go in runs of one type, its compute lists
// to the compute queue and the layer's direct lists among them (a sync list,
// the copies back behind, the compare of copies in the card's memory) to the
// graphics queue, in their order: a run on the graphics queue behind
// everything sent to the compute queue before it, and the compute queue
// behind the run before what follows it (and before the signal the caller
// places behind the lists), by fence waits. A list whose type its queue does
// not take is not sent (counted; must be zero).
HRESULT Host::execute_split(std::array<uint64_t, 2>& values, size_t queue,
                            std::span<const Com<ID3D12CommandList>> lists) const {
    using queues::COMPUTE;
    using queues::GRAPHICS;
    vicious_gpu_queues_lists_sent(queue, lists.size());
    if (queue != COMPUTE || !queues::compute_queue()) {
        // Closed lists and our queue; the layer's own lists kept for this
        // call go first (VICIOUS_SENDS_JOINED).
        auto all = queue == GRAPHICS ? held_lists() : std::vector<ID3D12CommandList*>();
        const bool held = !all.empty();
        const auto own = raw_lists(lists);
        all.insert(all.end(), own.begin(), own.end());
        queues[queue]->ExecuteCommandLists(UINT(all.size()), all.data());
        if (held) held_sent();
        return S_OK;
    }
    // Plain queries of closed lists.
    auto compute = [](const Com<ID3D12CommandList>& l) {
        return l && l->GetType() == D3D12_COMMAND_LIST_TYPE_COMPUTE;
    };
    // Host queue `to` waits for what was sent to `from` so far (a value
    // signalled behind it now, or the last one if nothing was sent to `from`
    // since).
    auto behind = [&](size_t to, size_t from, bool fresh) -> HRESULT {
        uint64_t value = 0;
        if (fresh) {
            auto signalled_now = signal(values, from);
            if (auto* e = std::get_if<HostError>(&signalled_now)) return e->code;
            value = std::get<uint64_t>(signalled_now);
        } else {
            value = signalled[from].load(std::memory_order_acquire);
        }
        // Our queue and the other queue's fence, at a value signalled.
        const HRESULT hr = queues[to]->Wait(fences[from].get(), value);
        if (SUCCEEDED(hr)) {
            vicious_gpu_queues_split_wait(to);
        } else {
            vicious_gpu_queues_guard(queues::EARLY_USE);
            logf(Level::Warn, TARGET, "host queues: a fence wait between the queues was not placed error={}",
                 error_text(hr));
        }
        return S_OK;
    };
    size_t start = 0;
    // The queue the last run went to, and whether it was sent since its last
    // signal.
    std::optional<size_t> last;
    while (start < lists.size()) {
        const bool on_compute = compute(lists[start]);
        size_t end = start;
        while (end < lists.size() && compute(lists[end]) == on_compute) end++;
        const size_t to = on_compute ? COMPUTE : GRAPHICS;
        if (last && *last != to) {
            const HRESULT hr = behind(to, *last, true);
            if (FAILED(hr)) return hr;
        } else if (!last && to == GRAPHICS) {
            // The first run on the graphics queue: behind the compute
            // queue's work before this submission.
            const HRESULT hr = behind(GRAPHICS, COMPUTE, false);
            if (FAILED(hr)) return hr;
        }
        if (to == GRAPHICS) vicious_gpu_queues_split_run();
        std::vector<ID3D12CommandList*> run;
        for (size_t i = start; i < end; i++) {
            const Com<ID3D12CommandList>& l = lists[i];
            const bool fits = !l || compute(l) == (to == COMPUTE);
            if (!fits) vicious_gpu_queues_guard(queues::WRONG_TYPE);
            if (fits && l) run.push_back(l.get());
        }
        // Closed lists of the queue's type and our queue.
        if (!run.empty()) queues[to]->ExecuteCommandLists(UINT(run.size()), run.data());
        last = to;
        start = end;
    }
    // The caller signals the compute queue behind the lists: behind the last
    // run on the graphics queue too.
    if (last == GRAPHICS) {
        const HRESULT hr = behind(COMPUTE, GRAPHICS, true);
        if (FAILED(hr)) return hr;
    }
    return S_OK;
}

// Host::send_lists in groups: `lists` up to each of `ends` (places in
// `lists`, rising, each below its length) go to the queue with the fence
// signalled behind them, then the rest as send_lists sends them. The fence
// values behind the groups that `ends` closes, in order, and the value
// behind the last. A group's signal is reached once the card has run
// everything sent to the queue up to it: the mark from which a
// bottom-of-pipe write at the end of its last list counts (late_met).
Result<std::pair<std::vector<uint64_t>, uint64_t>> Host::send_groups(std::array<uint64_t, 2>& values,
                                                                     size_t queue,
                                                                     std::span<const Com<ID3D12CommandList>> lists,
                                                                     std::span<const size_t> ends) const {
    std::vector<uint64_t> marks;
    marks.reserve(ends.size());
    size_t start = 0;
    const auto pq = presentq::parts_of(*this);
    for (const size_t end : ends) {
        vicious_gpu_presentq_title_send(&pq, queue);
        cardzones::sending(queue);
        const HRESULT hr = execute_split(values, queue, lists.subspan(start, end - start));
        if (FAILED(hr)) return HostError{hr, {}};
        auto mark = signal(values, queue);
        if (auto* e = std::get_if<HostError>(&mark)) return *e;
        marks.push_back(std::get<uint64_t>(mark));
        vicious_gpu_queues_marked(queue);
        start = end;
    }
    auto last = send_lists(values, queue, lists.subspan(start));
    if (auto* e = std::get_if<HostError>(&last)) return *e;
    return std::make_pair(std::move(marks), std::get<uint64_t>(last));
}

// Host::send_groups with VICIOUS_RT_BUILD_QUEUE=compute's places (`rt`:
// places in `lists`, rising, below its length, with what stands there, the
// structure builds' Boundary): at each, the lists before it are sent and the
// fence is signalled behind them; the structure builds launched there go to
// the layer's compute queue behind that signal, and a wait for the compute
// queue's newest launch stands before the lists after it. The marks are
// those of `ends`' groups, as send_groups gives them.
Result<std::pair<std::vector<uint64_t>, uint64_t>> Host::send_groups_rt(
    std::array<uint64_t, 2>& values, size_t queue, std::span<const Com<ID3D12CommandList>> lists,
    std::span<const size_t> ends, std::span<const std::pair<size_t, Boundary>> rt) const {
    std::vector<uint64_t> marks;
    marks.reserve(ends.size());
    size_t start = 0;
    size_t e = 0;
    size_t r = 0;
    const auto pq = presentq::parts_of(*this);
    for (;;) {
        if (e >= ends.size() && r >= rt.size()) break;
        const size_t at = std::min(e < ends.size() ? ends[e] : SIZE_MAX, r < rt.size() ? rt[r].first : SIZE_MAX);
        if (at > start) {
            vicious_gpu_presentq_title_send(&pq, queue);
            cardzones::sending(queue);
            const HRESULT hr = execute_split(values, queue, lists.subspan(start, at - start));
            if (FAILED(hr)) return HostError{hr, {}};
            start = at;
        }
        bool launches = false;
        for (size_t k = r; k < rt.size() && rt[k].first == at; k++) {
            if (!rt[k].second.launches.empty()) launches = true;
        }
        const bool is_end = e < ends.size() && ends[e] == at;
        std::optional<uint64_t> mark;
        if (is_end || launches) {
            auto signalled_now = signal(values, queue);
            if (auto* err = std::get_if<HostError>(&signalled_now)) return *err;
            mark = std::get<uint64_t>(signalled_now);
        }
        while (e < ends.size() && ends[e] == at) {
            marks.push_back(mark.value_or(0));
            vicious_gpu_queues_marked(queue);
            e++;
        }
        while (r < rt.size() && rt[r].first == at) {
            buildq_boundary(queues[queue].get(), fences[queue].get(), mark, rt[r].second);
            r++;
        }
    }
    auto last = send_lists(values, queue, lists.subspan(start));
    if (auto* err = std::get_if<HostError>(&last)) return *err;
    return std::make_pair(std::move(marks), std::get<uint64_t>(last));
}

// The flights of host queue `of` the card may still be running whose fence
// value is above `floor`, oldest first, each with what it touches (null: not
// known), given to `f` under the line's lock, with the value of `of`'s fence
// the other queue was told to wait for so far (Host::order). False if there
// are none.
bool Host::flights(size_t of, uint64_t floor,
                   const std::function<void(std::span<const std::pair<uint64_t, const Touch*>>, uint64_t)>& f) const {
    const uint64_t latest = signalled[of].load(std::memory_order_acquire);
    const uint64_t was = (*waited.lock())[queues::other(of)];
    const uint64_t done = fences[of]->GetCompletedValue();
    floor = std::max(floor, done);
    if (latest <= floor) return false;
    auto held = line();
    std::vector<std::pair<uint64_t, const Touch*>> in_air;
    for (const Late& item : held->line) {
        const Flight* flight = std::get_if<Flight>(&item);
        if (flight && flight->queue == of && flight->fence > floor) in_air.emplace_back(flight->fence, flight->touch.get());
    }
    if (in_air.empty()) return false;
    f(in_air, was);
    return true;
}

// Before a send of the layer's to the graphics queue (title bytes, textures,
// tile mappings, copies on the card): behind every compute flight in the
// air, as what the title's shaders read through views picked from a heap is
// not tracked. Counted as a send if `touches` says a flight names what it
// writes, else as could not tell, by the send's `kind` (a SEND_ place of
// queues). The send is marked for the compute queue's lists
// (Host::sends_signal).
void Host::graphics_send(size_t kind, const std::function<bool(const Touch&)>& touches) const {
    sends_made.store(true, std::memory_order_relaxed);
    std::optional<std::pair<uint64_t, bool>> decided;
    flights(queues::COMPUTE, 0, [&](std::span<const std::pair<uint64_t, const Touch*>> in_air, uint64_t was) {
        std::optional<uint64_t> latest;
        bool named = false;
        for (const auto& [fence, touch] : in_air) {
            if (fence <= was) continue;
            latest = fence;
            if (!touch || touches(*touch)) named = true;
        }
        if (latest) decided.emplace(*latest, named);
    });
    if (decided) {
        const auto [latest, named] = *decided;
        const size_t why = named ? queues::WHY_SEND : queues::WHY_UNTOLD;
        if (order(queues::GRAPHICS, latest, why) && !named) vicious_gpu_queues_untold_send(kind);
    }
}

// After a submission's sends to the graphics queue (if it made any): the
// graphics queue's fence is signalled behind them, and the value is what
// every compute queue submission from here on goes behind
// (Host::compute_lists), whatever ran on the graphics queue after it.
void Host::sends_signal(std::array<uint64_t, 2>& values, bool late) const {
    if (!sends_made.exchange(false, std::memory_order_relaxed) || !late) return;
    // With one host queue nothing waits for the value.
    if (vicious_gpu_queues_for_kind(2) == queues::GRAPHICS) return;
    auto value = signal(values, queues::GRAPHICS);
    if (auto* e = std::get_if<HostError>(&value)) {
        fail(std::format("the sends to the graphics queue could not be followed by a signal ({})", e->text()));
    }
    sends_at.store(std::get<uint64_t>(value), std::memory_order_release);
}

// Tile mappings of reserved buffers (sparse) go to the graphics queue ahead
// of the submission's lists: `send` puts them on the queue it is given.
// With `unmaps` (mappings taken out) the queue goes behind every compute
// flight in the air first (Host::graphics_send): a list that holds nothing
// of the tiles may still run there. New mappings need no wait: nothing sent
// before them reaches their tiles. Either way the send is marked, so that
// every compute submission from here on goes behind it (Host::sends_signal).
void Host::tiles_send(bool unmaps, const std::function<void(ID3D12CommandQueue*)>& send) const {
    if (unmaps) {
        graphics_send(queues::SEND_TILES, [](const Touch&) { return false; });
    } else {
        sends_made.store(true, std::memory_order_relaxed);
    }
    ZoneWithin zone(ZoneKind::Host);
    send(queues[queues::GRAPHICS].get());
}

// A send mapped chunks of the pieces' buffers on the graphics queue (sparse
// send, under the submission lock): a fence of their own is signalled behind
// them there, for the copy queue (Host::copies_behind_tiles). The queues'
// own fences are left to the submissions.
void Host::geometry_tiles_sent() const {
    const uint64_t value = tiles_sent.load(std::memory_order_relaxed) + 1;
    // Our queue and a fence of ours.
    const HRESULT hr = queues[queues::GRAPHICS]->Signal(tiles_fence.get(), value);
    if (FAILED(hr)) {
        fail(std::format("the tile mappings' fence could not be signalled on the graphics queue ({})", error_text(hr)));
    }
    tiles_sent.store(value, std::memory_order_relaxed);
}

// The copy queue runs nothing sent to it from here on before the graphics
// queue has mapped every chunk of the pieces' buffers whose mapping was sent
// to it so far: a wait on the copy queue for the mappings' fence, unless it
// waits for that much already or the fence has reached it. Under the
// submission lock, as the sends are. No queue waits for what is sent after
// its own wait: the fence's signal is on the graphics queue before this wait
// is on the copy queue, and a host queue's wait for the copy queue
// (Host::behind_copies) is for a signal the copy queue got before or gets
// behind this.
void Host::copies_behind_tiles() const {
    const uint64_t value = tiles_sent.load(std::memory_order_relaxed);
    if (value <= tiles_waited.load(std::memory_order_relaxed)) return;
    tiles_waited.store(value, std::memory_order_relaxed);
    if (tiles_fence->GetCompletedValue() >= value) return;
    // Our queue and a fence of ours, at a value whose signal is on the
    // graphics queue.
    const HRESULT hr = copy_queue->Wait(tiles_fence.get(), value);
    if (FAILED(hr)) fail(std::format("the copy queue could not be told to wait for the tile mappings ({})", error_text(hr)));
    mirror::pieces_copies_waited();
}

// The title's waits put a submission to host queue `queue` behind the
// flights `after` names (per host queue, Host::execute_late): the other
// queue's fence value its work is behind by the title's waits, this one's or
// an earlier one's on the same queue. What is above it on the other queue
// the title left unordered against this submission.
uint64_t Host::title_ordered(size_t queue, std::array<uint64_t, 2> after) const {
    const uint64_t other = after[queues::other(queue)];
    const uint64_t was = atomic_raise(ordered[queue], other, std::memory_order_acq_rel);
    return std::max(was, other);
}

// Before a graphics queue submission's lists (what they touch `g`) go to the
// card: behind each compute flight in the air they share something with
// (meet), behind every compute flight if the layer takes a texture a flight
// may read through a view picked from a heap to a copy layout (untold), and
// behind a compute flight whose copy back takes a texture to a copy layout
// that the lists may reach so (bracketed). `floor` is the compute queue's
// fence value the title's waits put them behind (Host::title_ordered).
void Host::graphics_lists(const Touch& g, uint64_t floor) const {
    using queues::COMPUTE;
    using queues::GRAPHICS;
    std::optional<std::pair<uint64_t, std::optional<std::pair<uint64_t, std::array<uint32_t, 2>>>>> found;
    flights(COMPUTE, floor, [&](std::span<const std::pair<uint64_t, const Touch*>> in_air, uint64_t was) {
        found = across(GRAPHICS, g, in_air, was, floor);
    });
    if (!found) return;
    const auto& [shared, untold] = *found;
    order(GRAPHICS, shared, queues::WHY_SHARED);
    if (untold) {
        const auto& [latest, textures] = *untold;
        const bool was_waited = order(GRAPHICS, latest, queues::WHY_UNTOLD);
        vicious_gpu_queues_untold_textures(GRAPHICS, textures[0], textures[1], was_waited ? 1 : 0);
    }
}

// Before a compute queue submission's lists (what they touch `c`) go to the
// card: behind what they need of the graphics queue, and no more. One wait,
// for the furthest of
// - `title`, the graphics queue's fence value behind the list that ends at
//   the bottom-of-pipe write that met the title's value waits before them
//   (the flight's own if the write did not end its list);
// - with `setup` (a title list with a wait for earlier work), all sent to
//   the graphics queue so far;
// - the layer's last sends (Host::sends_signal): its own, or an earlier
//   submission's;
// - each graphics flight in the air they share something with (meet), every
//   one if the layer takes a texture a flight may read through a view picked
//   from a heap to a copy layout (untold), and one whose copy back takes a
//   texture to a copy layout that the lists may reach so (bracketed);
// counted for the reason that asked the furthest (the title's first on a
// tie, then a setup list's, the sends', what both touch). `floor` is the
// graphics queue's fence value the title's waits put them behind
// (Host::title_ordered).
void Host::compute_lists(const Touch& c, uint64_t title, uint64_t floor, bool setup) const {
    using queues::COMPUTE;
    using queues::GRAPHICS;
    std::pair<uint64_t, size_t> need{title, queues::WHY_TITLE};
    auto raise = [&](uint64_t value, size_t why) {
        if (value > need.first) need = {value, why};
    };
    if (setup) raise(signalled[GRAPHICS].load(std::memory_order_acquire), queues::WHY_SETUP);
    raise(sends_at.load(std::memory_order_acquire), queues::WHY_SEND);
    std::array<uint32_t, 2> found{0, 0};
    std::optional<std::pair<uint64_t, std::optional<std::pair<uint64_t, std::array<uint32_t, 2>>>>> seen;
    flights(GRAPHICS, floor, [&](std::span<const std::pair<uint64_t, const Touch*>> in_air, uint64_t was) {
        seen = across(COMPUTE, c, in_air, was, floor);
    });
    if (seen) {
        const auto& [shared, untold] = *seen;
        raise(shared, queues::WHY_SHARED);
        if (untold) {
            raise(untold->first, queues::WHY_UNTOLD);
            found = untold->second;
        }
    }
    const auto [value, why] = need;
    const bool was_waited = order(COMPUTE, value, why) && why == queues::WHY_UNTOLD;
    if (found != std::array<uint32_t, 2>{0, 0}) {
        vicious_gpu_queues_untold_textures(COMPUTE, found[0], found[1], was_waited ? 1 : 0);
    }
}

// A compute queue submission's lists go behind the relay's last fetch of
// card copies' pieces on the graphics queue (RELAY_FETCH), if the card has
// not run it: a wait on the relay's own fence. Called with QUEUE_ORDER held
// up to the lists' ExecuteCommandLists, so that a fetch is either behind
// them (it waits for every compute flight sent before it) or ahead of them.
// (Not in the card's clock's waits: the compute queue counts as running
// while it stands there.)
void Host::behind_fetch() const {
    std::optional<std::pair<Com<ID3D12Fence>, uint64_t>> mark;
    {
        auto held = RELAY_FETCH.lock();
        if (*held && (*held)->told < (*held)->value) {
            (*held)->told = (*held)->value;
            mark.emplace((*held)->fence, (*held)->value);
        }
    }
    if (!mark) return;
    const auto& [fence, value] = *mark;
    if (fence->GetCompletedValue() >= value) return;
    // Our queue and the relay's fence, at a value whose signal is on the
    // graphics queue.
    const HRESULT hr = queues[queues::COMPUTE]->Wait(fence.get(), value);
    if (FAILED(hr)) fail(std::format("the compute queue could not be told to wait for the relay's fetch ({})", error_text(hr)));
    vicious_gpu_queues_waited(queues::COMPUTE, queues::WHY_FETCH);
    cardzones::behind(queues::COMPUTE, cardzones::WAIT_FETCH);
}

// A queue's submission with late: the host lists `lists`, taken from the
// title's, go to the card in `order` on host queue `queue`, behind the
// flights whose fence values `after` names per host queue (the title's value
// waits before them met by those flights' bottom-of-pipe writes), and are
// not waited for. They join the line of flights and are settled, with the
// others in the air, at the next point where what they do can be observed
// (late lists those points); their host lists are reset and kept for reuse
// then, as a queue does for the lists it ran.
void Host::execute_late(std::vector<list::Detached> lists, std::vector<size_t> order, size_t queue,
                        std::array<uint64_t, 2> after) const {
    if (order.empty()) {
        list::recycle(std::move(lists), order);
        return;
    }
    // The profiler's zones of what is done here around the submission.
    ZoneOpened zones(ZonePlace::Join);
    // VICIOUS_SUBMIT_TIMES: the submission's time here by its host lists.
    struct Sized {
        size_t lists;
        std::chrono::steady_clock::time_point began;
        ~Sized() {
            if (lists != 0)
                vicious_gpu_place_sized(lists, uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
                                                            std::chrono::steady_clock::now() - began)
                                                            .count()));
        }
    } sized{vicious_gpu_place_times() != 0 ? order.size() : 0, std::chrono::steady_clock::now()};
    late_threads();
    std::optional<std::pair<Submitted, Sent>> submission;
    {
        std::vector<const HostList*> runs;
        runs.reserve(order.size());
        for (const size_t i : order) runs.push_back(host_of(lists[i]));
        submission = submit(runs, true, false, queue, after);
    }
    if (!submission) {
        // (Not reached: a submission sent ahead always comes back.)
        list::recycle(std::move(lists), order);
        return;
    }
    Sent& sent = submission->second;
    // (Before the line's lock: the lists' own locks are not taken under it.)
    const bool effects = flight_effects(sent, lists, order);
    bool most = false;
    {
        auto held = line();
        Line& l = *held;
        join_sent(l, sent);
        l.lists += order.size();
        const uint64_t number = sent.number;
        l.line.push_back(flight_of(sent, effects, number, std::move(lists), std::move(order)));
        push_writes(l, sent);
        most = l.lists >= LATE_MOST;
    }
    LATE_STATS[0].fetch_add(1, std::memory_order_relaxed);
    RELAY_MOVED.notify_one();
    zone_to(ZonePlace::Most);
    if (most) {
        // Until there are fewer, not until there are none.
        relay_wait(WHY_MOST, [](const Line& l) { return l.lists < LATE_MOST; });
    } else {
        LINE_MOVED.notify_one();
    }
    // (The lists of landed flights are reset by the lander, which each
    // landing wakes: not here, on the thread the frame waits for, nor on the
    // relay, whose landings every settle waits for.)
    submission.reset();
}

// Runs `list`, a closed list of frame generation's, on the graphics queue,
// behind everything sent to it so far, and signals `fence` with `value`
// behind it. The list reads the texture the title presents and textures of
// the caller's own, and writes those and the swap chain's buffer: nothing a
// flight lands, so it is no flight and nothing settles for it.
HRESULT Host::run_own(ID3D12GraphicsCommandList* list, ID3D12Fence* fence, uint64_t value) const {
    // VICIOUS_PRESENT_QUEUE=1: frame generation's lists (the tags, its
    // inputs, the buffers it shows) go behind the last present.
    const auto pq = presentq::parts_of(*this);
    vicious_gpu_presentq_behind(&pq);
    // A closed list, our queue and the caller's fence.
    Com<ID3D12CommandList> base;
    HRESULT hr = list->QueryInterface(IID_PPV_ARGS(base.put()));
    if (FAILED(hr)) return hr;
    ID3D12CommandList* lists[] = {base.get()};
    queues[queues::GRAPHICS]->ExecuteCommandLists(1, lists);
    hr = queues[queues::GRAPHICS]->Signal(fence, value);
    if (FAILED(hr)) return hr;
    card_sent(queues::GRAPHICS);
    return S_OK;
}

// Sends `list`, a closed list of ours (the present's copy), as a flight
// (late): not waited for, settled with the others. The caller keeps the list
// and does not reset it before the submission whose number comes back has
// finished (FINISHED); 0 if it ran and was waited for after all.
uint64_t Host::execute_own(const HostList& list) const {
    late_threads();
    const HostList* runs[] = {&list};
    auto submission = submit(runs, true, true, queues::GRAPHICS, {0, 0});
    if (!submission) return 0;
    Sent& sent = submission->second;
    const uint64_t number = sent.number;
    const bool effects = flight_effects(sent, {}, {});
    {
        auto held = line();
        Line& l = *held;
        join_sent(l, sent);
        l.lists += 1;
        l.line.push_back(flight_of(sent, effects, number, {}, {}));
        push_writes(l, sent);
    }
    LATE_STATS[0].fetch_add(1, std::memory_order_relaxed);
    LINE_MOVED.notify_one();
    RELAY_MOVED.notify_one();
    submission.reset();
    return number;
}

// Waits until the thread that lands flights (relay_worker) has landed
// everything in the air (late) and nothing is being landed. Every point that
// settled the flights comes here, so each still sees title memory, fences and
// bottom-of-pipe values as after a settle. `submitted` is the submission
// lock's value (held by the caller; the landing thread never takes it);
// `why` one of the WHY_ places. Nothing happens if nothing flies.
void Host::settle(Submitted& values, size_t why) const {
    (void)values;
    if (!late()) return;
    VICIOUS_GPU_ZONE("settle: every flight landed");
#ifdef VICIOUS_TRACY
    if (vicious_zone_.open) {
        const std::string text = std::format("why {}", why);
        vicious_tracy_zone_text(vicious_zone_.zone, text.data(), text.size());
    }
#endif
    VmEntered phase(mirror::Phase::RelayWait);
    relay_wait(why, [](const Line& l) { return l.line.empty() && !l.settling; });
}

}  // namespace vicious::gpu::host

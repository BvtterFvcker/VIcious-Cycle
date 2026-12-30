// A submission of host lists: prepared under the submission lock (flights
// settled or waited for as its steps need, refreshes, snapshots, the layer's
// own sends ahead of the lists), then sent ahead as a flight, or run and
// waited for with what shaders wrote brought back. Also the device-removed
// data, the debug layer's messages, and this thread's target views.
#include "gpu/host/host.h"

#include <algorithm>
#include <bit>

#include "gpu/descriptor/descriptor.h"
#include "gpu/descriptor/host.h"
#include "gpu/diag/flicker.h"
#include "gpu/share.h"
#ifdef VICIOUS_DIAGNOSTICS
#include "core/tally.h"
#endif

namespace vicious::gpu::host {

namespace {

// A graphics queue submission's lists go
// in one ExecuteCommandLists with one signal behind them, where before they
// were cut after each title list that ends at a bottom-of-pipe write (a call
// and a signal per group, so that such a write counted from its own group's
// signal). The writes then count from the submission's signal: the same
// card work, fewer calls into the driver and fewer fence signals; a write
// that ends a list inside the submission is seen once the submission has
// run.

uint64_t micros(std::chrono::steady_clock::duration d) {
    return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(d).count());
}

uint64_t micros_since(std::chrono::steady_clock::time_point since) {
    return micros(std::chrono::steady_clock::now() - since);
}

// A wide text of the runtime's as UTF-8 (empty if it is not valid UTF-16).
std::string utf8_of(const wchar_t* text) {
    const int n = int(wcslen(text));
    if (n == 0) return {};
    const int bytes = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text, n, nullptr, 0, nullptr, nullptr);
    if (bytes <= 0) return {};
    std::string out(size_t(bytes), '\0');
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text, n, out.data(), bytes, nullptr, nullptr);
    return out;
}

// The pipelines of `runs`, each once.
std::set<std::string> pipelines_of(std::span<const HostList* const> runs) {
    std::set<std::string> all;
    for (const HostList* l : runs) all.merge(l->pipeline_names());
    return all;
}

#ifdef VICIOUS_DIAGNOSTICS
// While it lives, with the fed heap's check: the lists' host queue, for its
// lines (heapfeed's Submitting).
class FedSubmitting {
public:
    explicit FedSubmitting(size_t queue) { on_ = vicious_gpu_heapfeed_submitting(queue, &before_) != 0; }
    FedSubmitting(const FedSubmitting&) = delete;
    FedSubmitting& operator=(const FedSubmitting&) = delete;
    ~FedSubmitting() {
        if (on_) vicious_gpu_heapfeed_submitting_end(before_);
    }

private:
    size_t before_ = 0;
    bool on_ = false;
};
#endif

}  // namespace

// Host::execute, or with `late` the first half of Host::execute_late: the
// lists are prepared and sent to host queue `queue` (the graphics queue
// without `late`), behind the flights `after` names, and what is to be done
// once they have run comes back with the submission lock still held.
std::optional<std::pair<Host::Submitted, Sent>> Host::submit(std::span<const HostList* const> runs, bool late,
                                                             bool own, size_t queue,
                                                             std::array<uint64_t, 2> after) const {
    using queues::COMPUTE;
    using queues::GRAPHICS;
    if (!late) queue = GRAPHICS;
    // A heap buffer views pass of one of the lists still on its thread
    // (heap_pass_join): its refreshes are part of the list.
    for (const HostList* l : runs) draw::heap_pass_join(l);
    // Diagnostics, with the fed heap's check: the lists' host queue, for its
    // lines (heapfeed's Reads check).
#ifdef VICIOUS_DIAGNOSTICS
    FedSubmitting fed(queue);
#endif
    // The profiler's zones of the stages from here to the return, and their
    // time (VICIOUS_SUBMIT_TIMES).
    ZoneOpened zones(ZoneOpened::Submission{});
#ifdef VICIOUS_DIAGNOSTICS
    const auto called = std::chrono::steady_clock::now();
    vicious_gpu_copystat_submission_begins();
#endif
    // Diagnostics: the phases of the submission (vmcalls).
    VmEntered phase(mirror::Phase::Begin);
    // One submission at a time from preparation to copy-back: snapshots and
    // the ranges shaders write are per host copy, not per submission.
    Submitted values = this->submitted.lock();
#ifdef VICIOUS_DIAGNOSTICS
    const auto locked = std::chrono::steady_clock::now();
#endif
    zone_to(ZonePlace::Plan);
    const bool was_working = working(true);
    submitting(1, runs.size());
    // Flights in the air (late): a submission that is waited for settles
    // them first, one sent ahead only if preparing it reads what they write.
    if (late) {
        plan_card_order(runs);
    } else {
        PLANNED.clear();
    }
    zone_to(ZonePlace::Blocked);
    if (!late) {
        settle(values, WHY_SYNC);
    } else if (const std::optional<size_t> why = late_blocked(runs)) {
        if (*why == WHY_READ) {
#ifdef VICIOUS_DIAGNOSTICS
            const ReadSettle read_settle = ReadSettle::begin(runs);
#endif
            // Only until the flights that may write what is read have
            // landed: their copy-back's end, not the card's other work.
            relay_wait(*why, [&](const Line& l) { return !blocked_by(l.written, l.by_copy, runs, false); });
#ifdef VICIOUS_DIAGNOSTICS
            read_settle.end();
#endif
        } else {
            settle(values, *why);
        }
    }
    zone_to(ZonePlace::Sweep);
    tick();
    bool behind = late && flying();
    // Before this submission counts as started: what the sweep lets go of is
    // named by no list, and nothing runs now (behind flights the sweep waits
    // for a submission that finds none in the air: there is one at every
    // present).
    static std::atomic<uint64_t> SWEPT{0};
    if (!behind) {
        sweep();
        SWEPT.store(now_ms(), std::memory_order_relaxed);
    } else if (now_ms() > SWEPT.load(std::memory_order_relaxed) + SWEEP_SETTLE_MS) {
        // No settle (it waited for every flight, a hitch every few seconds):
        // what the sweep lets go is retired (retire), and dropped only when
        // the submissions in the air have finished, so it is safe with
        // flights still running.
        sweep();
        SWEPT.store(now_ms(), std::memory_order_relaxed);
    }
    zone_to(ZonePlace::Begin);
    // VICIOUS_ALIAS_LET_GO: the view slots that still show a host copy
    // placed in an alias pool layout the title replaced let go of it (the
    // flights landed first, only if there is such a slot: none reads a slot
    // while it is written), so the old layout's heaps go.
    {
        const uint64_t now = now_ms();
        std::array<void*, 64> heaps{};
        const size_t n = vicious_gpu_poolheap_replaced_due(now, heaps.data(), heaps.size());
        if (n != 0) {
            const std::span<void* const> due(heaps.data(), n);
            const auto slots = descriptor::descriptor_slots_placed_in(due);
            std::vector<uint64_t> let_go(n, 0);
            if (!slots.empty()) {
                settle(values, WHY_SYNC);
                let_go = descriptor::descriptor_remake_placed_in(slots, due);
            }
            vicious_gpu_poolheap_replaced_looked(now, heaps.data(), let_go.data(), n);
        }
    }
    behind = late && flying();
    // The slots that waited for a texture's host copy, before the lists
    // that may read them run.
    clock_to(ClockPart::WaitedSlots);
    descriptor::descriptor_make_waiting();
    // The title's freed view slots whose lists have finished go back to its
    // pool.
    clock_to(ClockPart::FreedSlots);
    vicious_gpu_slotfree_send();
    vicious_gpu_place_to(uint32_t(ZonePlace::Begin));
    const uint64_t this_submission = STARTED.fetch_add(1, std::memory_order_acq_rel) + 1;
    // The graphics queue's work of this submission (its sends, and its lists
    // if they run there) goes behind a compute flight the title's value
    // waits before it wait for. Otherwise it waits for compute flights only
    // where a send or the lists touch what they touch (Host::graphics_send,
    // Host::graphics_lists). Compute lists go behind the graphics queue's
    // work they need, and no more (Host::compute_lists).
    if (queue == GRAPHICS) order(GRAPHICS, after[COMPUTE], queues::WHY_TITLE);
    const uint64_t floor = title_ordered(queue, after);
    vicious_gpu_queues_submitted(queue);
    // A title list with a wait for earlier work (its setup lists): the
    // submission goes behind everything submitted before it on both host
    // queues (on the compute queue at Host::compute_lists); on its own queue
    // the wait is the list's, recorded anew where the list was submitted
    // before with no reset (Host::sync_list).
    const bool setup = std::any_of(runs.begin(), runs.end(), [](const HostList* r) { return r->repeat().syncs; });
    for (const HostList* r : runs) {
        const Repeat repeat = r->repeat();
        if (repeat.again) vicious_gpu_queues_repeated(queue, repeat.syncs ? 1 : 0, repeat.worked ? 1 : 0);
    }
    if (setup && queue == GRAPHICS) order(GRAPHICS, (*values)[COMPUTE], queues::WHY_SETUP);
    // Uploads into title texture objects at the title's events (texevents,
    // the video planes): on the queue ahead of every list of this
    // submission.
    sends_hold(late && queue == GRAPHICS);
    object_send(this_submission);
    // The ranges shaders write are counted for it (with the relay).
    mirror::shadow_preparing(this_submission);
    const auto started = std::chrono::steady_clock::now();
#ifdef VICIOUS_DIAGNOSTICS
    const uint64_t lock = micros(locked - called);
    const uint64_t before = micros(started - locked);
    mirror::copystat_add(mirror::CopyStat::Submissions, 1);
#endif
    std::vector<Com<ID3D12CommandList>> lists;
    lists.reserve(2 * runs.size());
    // Where each run's lists start in `lists`.
    std::vector<size_t> firsts;
#ifdef VICIOUS_DIAGNOSTICS
    // (Small bags in this one throw, by who packed them; the last is hunters with only fences in the hand.)
    std::array<uint64_t, 5> small_ones{};
    uint64_t titles = 0;
#endif
    firsts.reserve(runs.size());
    Batch batch;
    // The time a settle of flights takes inside this preparing: the wait for
    // the card and the copy-back have their own places on the frame line
    // (one run showed them twice, "preparing" 250 ms for 135).
    std::chrono::steady_clock::duration settled{};
    zone_to(ZonePlace::AskOnce);
    vm_set(mirror::Phase::AskOnce);
    // One write-watch asking for everything the submission refreshes
    // (watch's ask_once): per copy, the span of its refreshed ranges.
    {
        // A row a copy and list, then one a copy.
        thread_local std::vector<TouchRow> spans;
        spans.clear();
        for (const HostList* list : runs) {
            auto deferred = list->deferred();
            for (const StepSums::Span& s : deferred->sums().spans) {
                if (s.from <= s.to && !s.copy->unwatched())
                    spans.push_back(TouchRow{reinterpret_cast<size_t>(s.copy), s.from, s.to});
            }
        }
        // The sources of steps done on the card (copy_late, refresh_late):
        // whether the title wrote them under the flights' writes is told by
        // this asking.
        for (const auto& [at, planned] : PLANNED) {
            std::vector<std::tuple<const ShadowRef*, size_t, size_t>> pieces;
            if (const auto* c = std::get_if<PlannedCopy>(&planned)) {
                pieces.emplace_back(&c->source, c->src, c->src + c->len);
            } else if (const auto* r = std::get_if<PlannedRefresh>(&planned)) {
                for (const auto& [w, a, b] : r->pieces) pieces.emplace_back(&w, a, b);
            } else if (const auto* f = std::get_if<PlannedFill>(&planned)) {
                pieces.emplace_back(&f->shadow, f->src_from, f->src_to);
            }
            for (const auto& [shadow, a, b] : pieces) {
                if (!(*shadow)->unwatched()) spans.push_back(TouchRow{reinterpret_cast<size_t>(shadow->get()), a, b});
            }
        }
        std::sort(spans.begin(), spans.end());
        std::vector<Range> ranges;
        ranges.reserve(spans.size());
        for (size_t i = 0; i < spans.size(); i++) {
            if (i != 0 && spans[i].key == spans[i - 1].key)
                ranges.back().second = std::max(ranges.back().second, spans[i].end);
            else
                ranges.emplace_back(spans[i].at, spans[i].end);
        }
        mirror::watch_ask_once(ranges);
        // Steps planned for the card whose source the title wrote under the
        // flights' writes: off the plan, and if that blocks the submission
        // now, the wait it would have had before its steps (only for the
        // flights that write what it reads), and the asking again (the
        // landing wrote title memory).
        if (late && recheck_plan() && late_blocked(runs) == WHY_READ) {
            const auto settling = std::chrono::steady_clock::now();
            {
                VmEntered relay(mirror::Phase::RelayWait);
                relay_wait(WHY_READ, [&](const Line& l) { return !blocked_by(l.written, l.by_copy, runs, false); });
            }
            const auto took = std::chrono::steady_clock::now() - settling;
            CARD_ORDER[7].fetch_add(micros(took), std::memory_order_relaxed);
            settled += took;
            mirror::watch_ask_once(ranges);
        }
        // Behind flights: the title wrote memory that a flight's shaders may
        // write too, and this submission refreshes it. The flights are
        // settled, and the asking made again: the copy-back wrote title
        // memory, which other copies of it must see.
        if (behind && stale_under_flights(runs)) {
            const auto settling = std::chrono::steady_clock::now();
            settle(values, WHY_STALE);
            settled += std::chrono::steady_clock::now() - settling;
            mirror::watch_ask_once(ranges);
        }
    }
    vm_set(mirror::Phase::Refresh);
    PreludeNotes noted;
    // Where groups of `lists` end (Host::send_groups), and per run the group
    // its list is in.
    std::vector<size_t> ends;
    std::vector<size_t> groups_of;
    groups_of.reserve(runs.size());
    // VICIOUS_RT_BUILD_QUEUE=compute (rt::buildq): places in `lists` with
    // launches of structure builds or a wait for them.
    std::vector<std::pair<size_t, Boundary>> rt_at;
    // (Tribe stands behind every builder sent so far: next one with a torch needs no halt of its own.)
    bool rt_behind = false;
    // The ExecuteCommandLists call the lists so far go into (letting_go).
    uint64_t call = next_call();
    for (size_t i = 0; i < runs.size(); i++) {
        const HostList* list = runs[i];
        zone_to(ZonePlace::Steps);
        // Fills of this list to be done on the CPU once the flights that
        // write their bytes have landed (fill_late): waited for here, with no
        // list's steps under way.
        std::vector<Range> waits;
        for (const auto& [at, planned] : PLANNED) {
            if (const auto* w = std::get_if<PlannedWait>(&planned); w && w->list == i) waits.emplace_back(w->from, w->to);
        }
        if (!waits.empty()) {
            auto met = [&](const Line& l) {
                return std::any_of(waits.begin(), waits.end(),
                                   [&](const Range& w) { return touches(l.written, w.first, w.second); });
            };
            const bool now_met = met(*line());
            if (now_met) {
                const auto waiting = std::chrono::steady_clock::now();
                {
                    VmEntered relay(mirror::Phase::RelayWait);
                    relay_wait(WHY_READ, [&](const Line& l) { return !met(l); });
                }
                const auto took = std::chrono::steady_clock::now() - waiting;
                FILL_LATE[1].fetch_add(1, std::memory_order_relaxed);
                FILL_LATE[2].fetch_add(micros(took), std::memory_order_relaxed);
                settled += took;
            }
        }
        list->run_deferred(batch);
        zone_to(ZonePlace::Preludes);
        firsts.push_back(lists.size());
        const Repeat repeat = list->repeat();
        if (repeat.again && repeat.syncs) {
            if (Com<ID3D12CommandList> sync =
                    sync_list(this_submission, "layer: title's waits for earlier work, recorded again"))
                lists.push_back(std::move(sync));
#ifdef VICIOUS_DIAGNOSTICS
            if (lists.size() > firsts.back()) small_ones[0]++;
#endif
        }
        if (Com<ID3D12CommandList> prelude = list->prelude(noted)) {
            lists.push_back(std::move(prelude));
#ifdef VICIOUS_DIAGNOSTICS
            small_ones[1]++;
#endif
        }
        cardzones::layers_before(i, queue);
        // A list given back with nothing recorded since (that of a title list
        // submitted again with no reset) is not run: its allocator may have
        // been reset since.
        // (Every other basket goes to the fire, empty ones too. The count of full and empty lied, and meat was thrown away.)
        std::optional<Boundary> rt_wait;
        const bool released = list->released();
        if (!released) rt_wait = list->rt_boundary_now();
        // A wait alone for launches the queue has waited for already, and none
        // new before it in this submission, is not sent.
        if (rt_wait && rt_wait->launches.empty() &&
            (rt_behind ||
             (vicious_gpu_buildq_needs_wait(queues[queue].get()) == 0 &&
              std::none_of(rt_at.begin(), rt_at.end(), [](const auto& at) { return !at.second.launches.empty(); }))))
            rt_wait.reset();
        if (released) {
            vicious_gpu_allocators_skipped();
        } else {
#ifdef VICIOUS_DIAGNOSTICS
            if (list->untouched()) vicious_gpu_allocators_sent_untouched();
#endif
            // Its title barriers run, in this order: the layouts they leave
            // are the textures' from here.
            list->layouts_submitted();
            // One that begins a texture a list of the same call let go goes
            // behind a barrier for everything, as at a call's end (on the
            // compute queue it starts a call of its own: an empty place,
            // execute_split).
            if (const uint64_t its = list->letting_go(call); its != call) {
                call = its;
                Com<ID3D12CommandList> between;
                if (queue == GRAPHICS) between = sync_list(this_submission, "layer: between lists that share memory");
#ifdef VICIOUS_DIAGNOSTICS
                if (between) small_ones[2]++;
#endif
                lists.push_back(std::move(between));
            }
            // VICIOUS_RT_BUILD_QUEUE=compute: structure builds launched here,
            // and a wait for them, right before the list (behind its
            // prelude).
            if (rt_wait) {
                rt_behind = rt_wait->wait || (rt_behind && rt_wait->launches.empty());
                rt_at.emplace_back(lists.size(), std::move(*rt_wait));
            }
            lists.push_back(Com<ID3D12CommandList>::share(list->list.get()));
#ifdef VICIOUS_DIAGNOSTICS
            titles++;
            if (list->only_barriers()) small_ones[4]++;
#endif
        }
        // A list that ends at a bottom-of-pipe value write a queue may wait
        // for ends a group: the fence is signalled behind it, and the write
        // counts from there, not from the end of the flight.
        groups_of.push_back(ends.size());
        if (late && list->ends_at_write()) ends.push_back(lists.size());
    }
    // Copies of the textures the title reads by raw address (copyback),
    // behind the lists that wrote them; every host texture's layouts are as
    // the lists leave them.
    if (!own) {
        auto moved = [](void* ctx, size_t at) { static_cast<std::vector<size_t>*>(ctx)->push_back(at); };
        // Live host lists; `noted.moves` outlives the call; a list returned
        // carries a reference of ours.
        void* behind_list = vicious_gpu_copyback_behind(reinterpret_cast<const void* const*>(runs.data()), runs.size(),
                                                        this_submission, moved, &noted.moves);
        if (behind_list) lists.emplace_back(static_cast<ID3D12CommandList*>(behind_list));
#ifdef VICIOUS_DIAGNOSTICS
        if (behind_list) small_ones[3]++;
#endif
    }
#ifdef VICIOUS_DIAGNOSTICS
    {
        static core::Tally seams[6];
        constexpr std::string_view SAY[] = {
            "a send, by lists for the title's waits recorded again", "a send, by lists of first work before a title list",
            "a send, by lists between two that share memory",        "a send, by lists of copies back behind the title's",
            "a send, by title lists with barriers alone",            "a send, by title lists"};
        const auto now = core::Tally::Clock::now();
        for (size_t i = 0; i < 5; ++i) seams[i].done(TARGET, SAY[i], now, small_ones[i]);
        seams[5].done(TARGET, SAY[5], now, titles);
    }
#endif
    zone_to(ZonePlace::Flush);
    batch.flush();
    zone_to(ZonePlace::Snapshots);
    mirror::watch_ask_once_end();
    vm_set(mirror::Phase::Snapshot);
    // The snapshots of the ranges shaders may write, left for now (shadow's
    // take_snapshots): the refreshes are done, the lists have not gone to
    // the card.
    {
#ifdef VICIOUS_DIAGNOSTICS
        const auto snapshots = std::chrono::steady_clock::now();
#endif
        mirror::shadow_take_snapshots();
#ifdef VICIOUS_DIAGNOSTICS
        mirror::copystat_add(mirror::CopyStat::SnapshotUs, micros_since(snapshots));
#endif
    }
    vm_set(mirror::Phase::CardBefore);
    // Copies in the card's memory: what changed on their CPU side goes up
    // ahead of the lists, and a compare of what the shaders may write
    // follows them in the same submission.
    const bool flown = late;
    if (flown && card_results_low()) {
        const auto settling = std::chrono::steady_clock::now();
        settle(values, WHY_MOST);
        settled += std::chrono::steady_clock::now() - settling;
    }
    // The pieces' uploads (pieces): ahead of everything of this submission.
    zone_to(ZonePlace::PiecesSend);
    // From here to the fed heap's copies, the buffer copies go in one send
    //.
    copies_gather_begin();
    zeros_send(this_submission);
    pieces_send(this_submission);
    // Textures of the title's events (texevents): their copies ahead of this
    // submission's lists, then the slots the events wrote.
    zone_to(ZonePlace::TextureSend);
    texture_send(this_submission);
    // Buffer objects (bufobj, diagnostics): the lists that used one while a
    // write lock on it was open, against the lock now; and the check's
    // sweep, once a frame.
    // An object a list used under an open write lock: the title wrote the
    // bytes the list reads before it recorded the use, and the close that
    // would send them up has not come or comes later. Its bytes as they are
    // now go up ahead of this submission, as the console's GPU reads them
    // when the list runs.
    clock_to(ClockPart::BufObjects);
    std::vector<resource::BufRef> open;
    for (const HostList* l : runs) {
        // Diagnostics: the list's uses of textures against the title's
        // barriers, in the order of submission.
#ifdef VICIOUS_DIAGNOSTICS
        commands::barriers_submitted(l->view());
        diag::flicker_submitted(l->view().id());
#endif
        if (memory::twinroom_any()) memory::twinroom_turns(*l->turns.lock(), this_submission);
        std::vector<resource::BufRef> used = l->take_open_uses();
#ifdef VICIOUS_DIAGNOSTICS
        if (!used.empty()) {
            std::vector<const resource::BufObject*> objects;
            objects.reserve(used.size());
            for (const resource::BufRef& object : used) objects.push_back(object.get());
            resource::bufobj_submitting(objects);
        }
#endif
        for (resource::BufRef& object : used)
            if (object->in_class()) open.push_back(std::move(object));
    }
    // (An object once, however many lists used it. Each is read and compared
    // under a lock of its own, so the team does several at once, share.h.)
    std::sort(open.begin(), open.end(), [](const auto& a, const auto& b) { return a.get() < b.get(); });
    open.erase(std::unique(open.begin(), open.end(), [](const auto& a, const auto& b) { return a.get() == b.get(); }),
               open.end());
    share_out(open.size(), 1, [&](size_t from, size_t to) {
        for (size_t i = from; i < to; i++) {
            const resource::BufObject& object = *open[i];
            resource::bufobj_lock_event(object);
            if (vicious_gpu_shadow_object_written(&object) != 0) resource::bufobj_sent_at_submission(object.len);
        }
    });
#ifdef VICIOUS_DIAGNOSTICS
    // On the check's own thread.
    clock_to(ClockPart::Check);
    resource::bufobj_check_frame();
#endif
    // Taken buffers' and buffer objects' bytes (shadow's owned_sends): up
    // ahead of everything.
    zone_to(ZonePlace::SmallSend);
    if (mirror::shadow_owned_sends_waiting()) small_send(this_submission);
    // The fed heap's bytes (heapfeed), whichever threads wrote them: up ahead
    // of this submission's lists, the ranges left to other threads written first.
    vicious_gpu_heapfeed_settle();
    if (vicious_gpu_heapfeed_queued() != 0) vicious_gpu_heapfeed_send(this_submission);
    copies_gather_end(this_submission);
    // Tile mappings of reserved buffers (sparse): the memory of what the
    // lists of this submission and later ones use, on the graphics queue
    // ahead of them.
    vicious_gpu_sparse_send();
    if (memory::twinroom_any()) memory::twinroom_send(this_submission);
    // And the empty top levels of the places saved for ray tracing (rtmap).
    vicious_gpu_rt_places_send(queues[queues::GRAPHICS].get(), queues[queues::COMPUTE].get());
    zone_to(ZonePlace::CardBefore);
    // What the lists' shaders may write, each range once however many
    // dispatches declared it (the world's passes declare the same big ranges
    // dozens of times).
    std::vector<Declared> written = declared_writes(runs);
    std::optional<CardPlan> card = card_before(written, flown);
    if (card && card->check) lists.push_back(card->check);
    // (Only the compute queue's lists wait for the sends: they are followed
    // by a signal when some are to go.)
    if (queue == COMPUTE) sends_signal(*values, late);
    // The slots of this submission's textures, made beside all this.
    texture_slots_end();
    zone_to(ZonePlace::CardBefore);
    const auto prepared = std::chrono::steady_clock::now();
    // What the lists touch, kept with the flight for the other queue's work
    // while they may run; the lists behind the other queue's flights they
    // need. (Every signal of a host queue is made under the submission lock:
    // the next on `queue` is this submission's first.)
    std::shared_ptr<const Touch> touch;
#ifdef VICIOUS_DIAGNOSTICS
    const auto touching = core::Tally::Clock::now();
#endif
    if (late) touch = std::make_shared<const Touch>(Touch::of(runs, card ? &*card : nullptr, noted, (*values)[queue]));
    if (touch) {
        if (queue == GRAPHICS) {
            graphics_lists(*touch, floor);
        } else {
            compute_lists(*touch, after[GRAPHICS], floor, setup);
        }
#ifdef VICIOUS_DIAGNOSTICS
        static core::Tally touched;
        touched.done(TARGET, "what a send touches worked out, by lists", touching, runs.size());
#endif
    }
    if (late) {
        zone_to(ZonePlace::Execute);
        Result<std::pair<std::vector<uint64_t>, uint64_t>> signalled_now = HostError{};
        {
            ZoneWithin host_zone(ZoneKind::Host);
            // The compute queue's lists and the relay's fetch go to the
            // queues one at a time (Host::behind_fetch).
            std::optional<Locked<uint64_t>::Guard> queue_order;
            if (queue == COMPUTE) {
                queue_order.emplace(QUEUE_ORDER.lock());
                behind_fetch();
            }
            // A group that would end with the submission's last list is the
            // submission itself; on the graphics queue, merged, every list is
            //.
            if (queue == GRAPHICS)
                ends.clear();
            else
                std::erase_if(ends, [&](size_t end) { return end >= lists.size(); });
            // Behind every copy sent so far, whichever thread queued it: the
            // lists may read what any of them copies.
            fresh_end();
            if (queue == COMPUTE)
                compute_behind_copies();
            else
                graphics_behind_fresh();
            // (The layer's own lists kept for the title's go with the first
            // of them; on their own where the submission has none.)
            if (lists.empty()) tex_batch_flush();
            sends_hold(false);
            if (rt_at.empty()) {
                signalled_now = send_groups(*values, queue, lists, ends);
            } else {
                signalled_now = send_groups_rt(*values, queue, lists, ends, rt_at);
            }
        }
        card_sent(queue);
        zone_to(ZonePlace::After);
        if (auto* e = std::get_if<HostError>(&signalled_now)) {
            fail(std::format("a submission sent ahead could not be followed by a signal ({})", e->text()));
        }
        auto& [marks, fence] = std::get<std::pair<std::vector<uint64_t>, uint64_t>>(signalled_now);
        std::vector<Closed> closed = closed_ranges(runs);
        std::vector<Range> backs;
        for (const HostList* l : runs) {
            auto deferred = l->deferred();
            for (const auto& [buffer, at, dims] : deferred->backs) {
                const auto [row, rows, pitch] = dims;
                if (row == 0 || rows == 0) continue;
                const size_t span = sat_add(sat_mul(rows - 1, pitch), row);
                backs.emplace_back(at, sat_add(at, span));
            }
        }
        // Each write counts from the signal behind its list's group.
        std::vector<std::tuple<size_t, commands::Written, size_t, uint64_t>> writes;
        for (size_t k = 0; k < runs.size(); k++) {
            const uint64_t mark = groups_of[k] < marks.size() ? marks[groups_of[k]] : fence;
            auto deferred = runs[k]->deferred();
            for (const auto& [at, what, bytes] : deferred->writes) writes.emplace_back(at, what, bytes, mark);
        }
        const auto took = prepared - started;
        SUBMISSION_US[0].fetch_add(micros(took > settled ? took - settled : std::chrono::steady_clock::duration{}),
                                   std::memory_order_relaxed);
        submitting(0, 0);
#ifdef VICIOUS_DIAGNOSTICS
        vicious_gpu_copystat_submission_ends(lock, before);
#endif
        Sent sent;
        sent.number = this_submission;
        sent.queue = queue;
        sent.fence = fence;
        sent.card = std::move(card);
        sent.back = std::move(written);
        sent.closed = std::move(closed);
        sent.backs = std::move(backs);
        sent.writes = std::move(writes);
        sent.touch = std::move(touch);
        sent.layers = cardzones::layers_sent(runs.size(), queue);
        sent.sent_at = cardzones::sent_at();
        working(was_working);
        return std::make_pair(std::move(values), std::move(sent));
    }
    // Diagnostics: each list on its own, timed (VICIOUS_GPU_TIMING).
    const std::span<const Com<ID3D12CommandList>> all(lists);
    std::vector<std::span<const Com<ID3D12CommandList>>> groups;
#ifdef VICIOUS_DIAGNOSTICS
    if (timing()) {
        for (size_t k = 0; k < firsts.size(); k++) {
            const size_t a = firsts[k];
            const size_t b = k + 1 < firsts.size() ? firsts[k + 1] : lists.size();
            groups.push_back(all.subspan(a, b - a));
        }
    } else {
        groups.push_back(all);
    }
#else
    groups.push_back(all);
#endif
    zone_to(ZonePlace::Sync);
    submitting(2, runs.size());
    vm_set(mirror::Phase::Card);
    fresh_end();
    graphics_behind_fresh();
    // VICIOUS_RT_BUILD_QUEUE=compute (not reached: the mode needs
    // submissions sent ahead): launches behind the whole submission, its
    // waits not placed (counted).
    if (!rt_at.empty()) {
        const uint64_t behind_all = (*values)[GRAPHICS] + groups.size();
        buildq_sync_sent(fences[GRAPHICS].get(), behind_all, rt_at);
    }
    for (size_t i = 0; i < groups.size(); i++) {
        VICIOUS_GPU_ZONE("synchronous submission: run and wait");
        const auto group_started = std::chrono::steady_clock::now();
        // Closed lists; the fence and event are ours.
        HRESULT waited_hr = S_OK;
        std::string waited_text;
        uint64_t sent_as = 0;
        auto value = send_lists(*values, GRAPHICS, groups[i]);
        if (auto* e = std::get_if<HostError>(&value)) {
            waited_hr = e->code;
            waited_text = e->text();
        } else {
            card_sent(GRAPHICS);
            sent_as = std::get<uint64_t>(value);
        }
        if (FAILED(waited_hr)) {
            // Not sent: what follows counts this submission finished, and what
            // it retired is freed on that count.
            fail(std::format("a synchronous submission could not be sent ({})", waited_text));
        }
        working(false);
        {
            // The submission lock stays held through this wait: it covers
            // the submission up to its copy-back (snapshots and declared
            // ranges are per host copy). A lost card ends the wait, and the
            // removal check below the run.
            ZoneWithin waiting(ZoneKind::Landings);
            (void)wait_card(fences[GRAPHICS].get(), sent_as, event, "a synchronous submission", [&] {
                for (size_t n = 0; n < runs.size(); n++) {
                    logf(Level::Warn, TARGET, "  unfinished submission {}, list {} of {}: pipelines {}", this_submission, n,
                         runs.size(), debug_str_set(runs[n]->pipeline_names()));
#ifdef VICIOUS_DIAGNOSTICS
                    // (all of them: the one the card stopped in may be the
                    // list's first, as vkd3d-proton's breadcrumbs showed)
                    auto notes = runs[n]->notes.lock();
                    size_t said = 0;
                    for (const Note& note : *notes) {
                        if (said++ == 400) break;
                        logf(Level::Warn, TARGET, "  unfinished list {} command: {}", n, first_chars(note.first, 6000));
                    }
#endif
                }
            });
        }
        stood(group_started);
        working(true);
        // With timing on each group is one of `runs` (and the compare of
        // copies in the card's memory, with the last): every command's time
        // on the card goes to the sums by pipeline.
#ifdef VICIOUS_DIAGNOSTICS
        if (timing()) {
            uint64_t frequency = 1;
            if (FAILED(queues[GRAPHICS]->GetTimestampFrequency(&frequency))) frequency = 1;
            double timed = 0.0;
            for (const auto& [ms, op] : runs[i]->slowest(frequency, SIZE_MAX)) {
                timed += ms;
                vicious_gpu_copystat_command_took(reinterpret_cast<const uint8_t*>(op.data()), op.size(), ms);
            }
            // What the wait took past the timed commands.
            const double elapsed =
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - group_started).count();
            const double outside = std::max(elapsed - timed, 0.0);
            mirror::copystat_add(mirror::CopyStat::TimedGroups, 1);
            mirror::copystat_add(i == 0 ? mirror::CopyStat::TimedOutsideFirstUs : mirror::CopyStat::TimedOutsideUs,
                                 uint64_t(outside * 1e3));
            const size_t notes = runs[i]->notes.lock()->size();
            mirror::copystat_add(mirror::CopyStat::UntimedCommands, notes > STAMPS - 1 ? notes - (STAMPS - 1) : 0);
        }
        // A submission of one list was never named here (`groups.len() > 1`
        // was the test): the two 50 ms lists of the gameplay frame, each a
        // submission of its own, printed nothing.
        if (timing() && std::chrono::steady_clock::now() - group_started > std::chrono::milliseconds(50)) {
            uint64_t frequency = 1;
            if (FAILED(queues[GRAPHICS]->GetTimestampFrequency(&frequency))) frequency = 1;
            const size_t commands = runs[i]->notes.lock()->size();
            logf(Level::Debug, TARGET, "host lists: a slow one (timing run) ms={} commands={}",
                 std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() -
                                                                       group_started)
                     .count(),
                 commands);
            for (const auto& [ms, op] : runs[i]->slowest(frequency, 6)) {
                logf(Level::Debug, TARGET, "  slow list command, {:.1} ms: {}", ms, op);
            }
        }
#endif
    }
    cardzones::layers_unread();
    FINISHED.store(this_submission, std::memory_order_release);
    const auto gpu = std::chrono::steady_clock::now() - prepared;
    SUBMISSION_US[0].fetch_add(micros(prepared - started), std::memory_order_relaxed);
    SUBMISSION_US[1].fetch_add(micros(gpu), std::memory_order_relaxed);
#ifdef VICIOUS_DIAGNOSTICS
    {
        const std::string text =
            first_chars(std::format("{} lists, pipelines {}", runs.size(), debug_str_set(pipelines_of(runs))), 1200);
        vicious_gpu_copystat_card_waited(micros(gpu), reinterpret_cast<const uint8_t*>(text.data()), text.size());
    }
#endif
    // The host resets a device whose submission runs for about 2 s.
    if (gpu > std::chrono::milliseconds(250)) {
        logf(Level::Warn, TARGET, "host submission: slow, over 250 ms ms={} lists={} pipelines={}",
             std::chrono::duration_cast<std::chrono::milliseconds>(gpu).count(), runs.size(),
             debug_str_set(pipelines_of(runs)));
    }
    if (FAILED(device->GetDeviceRemovedReason())) {
        // Flights sent ahead were settled before this submission was sent:
        // the card stood in one of these lists.
        for (size_t n = 0; n < runs.size(); n++) {
            const std::set<std::string> pipelines = runs[n]->pipeline_names();
            const std::string reached = runs[n]->card_is();
            logf(Level::Error, TARGET, "the submission at the removal, list {} of {}: {}{}pipelines {}", n, runs.size(),
                 reached, reached.empty() ? "" : ", ", debug_str_set(pipelines));
            if (reached.starts_with("begun"))
                for (const std::string& piece : runs[n]->card_items_said())
                    logf(Level::Error, TARGET, "the submission at the removal, list {}: {}", n, piece);
        }
        vicious_gpu_rt_lost_said(1);
        fail(std::format("host GPU device removed after a submission of {} lists{}{}", runs.size(), removal_data(runs),
                         last_notes(runs)));
    }
    submitting(3, runs.size());
    vm_set(mirror::Phase::Back);
    // What shaders wrote goes back before the bottom-of-pipe writes, which
    // tell the title the GPU is done.
    const auto copying = std::chrono::steady_clock::now();
    // For copies in the card's memory the compare has run there: the pieces
    // that differ are fetched and merged.
    if (card) {
        FastSet<std::tuple<size_t, size_t, size_t>> seen;
        card_back(*card, *values, seen);
    }
    hand_back(written);
    if (card) card_done(std::move(*card));
#ifdef VICIOUS_DIAGNOSTICS
    if (!written.empty()) mirror::copystat_add(mirror::CopyStat::BackSubmissions, 1);
    // Nothing of this submission goes back to the title: no range of shader
    // writes, no value written when it is done. The wait for such a one is
    // only for order and for what the card still holds.
    if (written.empty() &&
        std::all_of(runs.begin(), runs.end(), [](const HostList* l) { return l->deferred()->writes.empty(); })) {
        mirror::copystat_add(mirror::CopyStat::NothingBack, 1);
        mirror::copystat_add(mirror::CopyStat::NothingBackUs, micros(gpu));
    }
#endif
    COPY_BACK[0].fetch_add(micros_since(copying), std::memory_order_relaxed);
    for (const HostList* list : runs) {
        // Read backs first: a value written at the bottom of the pipe may be
        // what tells the title that they are there.
        read_backs(*list);
        auto deferred = list->deferred();
        for (const auto& [at, what, bytes] : deferred->writes) {
            queue::written_write(what, reinterpret_cast<uint8_t*>(at), bytes);
        }
    }
    (void)log_messages();
    submitting(0, 0);
#ifdef VICIOUS_DIAGNOSTICS
    vicious_gpu_copystat_submission_ends(lock, before);
#endif
    // With the relay: nothing is in the air now, so no fetch still to be
    // merged is older than the sends to card copies so far, and their notes
    // can go.
    if (host::late()) mirror::shadow_relay_fetched(*QUEUE_ORDER.lock());
    // What waited for this submission goes once the submission lock is let
    // go (the drops need no lock of ours, and no other submission need wait
    // for them), and still before the caller hears that the submission is
    // done.
    values.unlock();
    bury(this_submission);
    working(was_working);
    return std::nullopt;
}

namespace {

// A lost card's reason in words, with what helps against it where something does.
std::string_view removal_words(HRESULT reason) {
    switch (reason) {
    case DXGI_ERROR_DEVICE_HUNG:
        return "; the card did not finish a command in the time Windows gives it (2 s; the TdrDelay value in the registry "
               "sets another), or was sent one it cannot run";
    case DXGI_ERROR_DEVICE_REMOVED:
        return "; the card was taken away (a read or write outside its memory, a driver update, power or cable)";
    case DXGI_ERROR_DEVICE_RESET: return "; the card was reset for a command that was not well formed";
    case DXGI_ERROR_DRIVER_INTERNAL_ERROR: return "; the driver met a fault of its own";
    case DXGI_ERROR_INVALID_CALL: return "; the driver refused a call of ours";
    case E_OUTOFMEMORY: return "; memory ran out";
    default: return "";
    }
}

}  // namespace

// What a lost card tells of itself, collected once in a run, by the thread
// that finds it first (fail asks for it on every way out). With
// VICIOUS_D3D12_DRED: the faulting address and the allocations it lies
// in (by the names we give them) or the title memory copy just below it; for
// each list that did not finish, the command it stopped at and what the
// draws and dispatches in flight there run (the whole command in a
// diagnostics build, the program in one without; or, in lists that never
// started, the pipelines they bind).
std::string Host::removal_data(std::span<const HostList* const> runs) const {
    static std::atomic<bool> told{false};
    if (told.exchange(true, std::memory_order_acq_rel)) return {};
    leave_dred_mark();
    std::string text(removal_words(device->GetDeviceRemovedReason()));
    Com<ID3D12DeviceRemovedExtendedData1> dred;
    if (FAILED(device->QueryInterface(IID_PPV_ARGS(dred.put())))) {
        // vkd3d-proton has only the settings, as stubs: no data.
        if (dred_on()) text += "; no device-removed data from this D3D12";
        return text;
    }
    std::optional<uint64_t> fault_va;
    // The outputs are the runtime's, valid while the device lives; nodes are
    // walked as linked, histories have their counts.
    D3D12_DRED_PAGE_FAULT_OUTPUT1 fault{};
    if (SUCCEEDED(dred->GetPageFaultAllocationOutput1(&fault)) && fault.PageFaultVA != 0) {
        // (Drivers give the address with its top bit drawn through the upper
        // sixteen; our ranges have those empty.)
        const uint64_t va = fault.PageFaultVA & 0x0000'FFFF'FFFF'FFFF;
        fault_va = va;
        text += std::format("; page fault at {:#x}", va);
        const std::pair<const char*, const D3D12_DRED_ALLOCATION_NODE1*> heads[] = {
            {"inside", fault.pHeadExistingAllocationNode},
            {"inside freed", fault.pHeadRecentFreedAllocationNode},
        };
        for (const auto& [what, head] : heads) {
            std::vector<std::string> names;
            for (const D3D12_DRED_ALLOCATION_NODE1* n = head; n && names.size() < 8; n = n->pNext) {
                const std::string name = n->ObjectNameW ? utf8_of(n->ObjectNameW) : std::string("unnamed");
                names.push_back(std::format("{} (type {})", name, int32_t(n->AllocationType)));
            }
            if (!names.empty()) text += std::format("; {} {}", what, debug_str_list(names));
        }
        text += mirror::shadow_near(va);
        text += descriptor::host_near_heaps(va);
    }
    // The plain output: the extended one (with marker texts) came back
    // without stopped lists on this host.
    D3D12_DRED_AUTO_BREADCRUMBS_OUTPUT crumbs{};
    const HRESULT got = dred->GetAutoBreadcrumbsOutput(&crumbs);
    if (FAILED(got)) {
        text += std::format("; no breadcrumbs ({})", error_text(got));
        return text;
    }
    // Every list's progress (done/count), in the runtime's order.
    // (The runtime's own address of a list may not be the one we hold; its name
    // then is, make_list.)
    auto index_of = [&](const D3D12_AUTO_BREADCRUMB_NODE& node) -> std::optional<size_t> {
        const uint64_t named = node.pCommandListDebugNameW ? wcstoull(node.pCommandListDebugNameW, nullptr, 16) : 0;
        for (size_t i = 0; i < runs.size(); i++) {
            const ID3D12GraphicsCommandList* list = runs[i]->list.get();
            if (list == node.pCommandList || reinterpret_cast<uint64_t>(list) == named) return i;
        }
        return std::nullopt;
    };
    std::vector<std::string> progress;
    for (const D3D12_AUTO_BREADCRUMB_NODE* p = crumbs.pHeadAutoBreadcrumbNode; p; p = p->pNext) {
        const uint32_t done = p->pLastBreadcrumbValue ? *p->pLastBreadcrumbValue : 0;
        const std::optional<size_t> index = index_of(*p);
        progress.push_back(std::format("{}/{} {}", done, p->BreadcrumbCount,
                                       index ? std::format("Some({})", *index) : std::string("None")));
    }
    text += std::format("; breadcrumbs (done/count, list) {}", debug_str_list(progress));
    if (!fault_va && progress.empty())
        text += "; no list of ours was running and no address was at fault: the card was taken away from outside the "
                "game (its driver changed or reset, another program, power or heat)";
    for (const D3D12_AUTO_BREADCRUMB_NODE* p = crumbs.pHeadAutoBreadcrumbNode; p; p = p->pNext) {
        const uint32_t done = p->pLastBreadcrumbValue ? *p->pLastBreadcrumbValue : 0;
        if (done >= p->BreadcrumbCount || !p->pCommandHistory) continue;
        const std::span<const D3D12_AUTO_BREADCRUMB_OP> history(p->pCommandHistory, p->BreadcrumbCount);
        text += std::format("; a list stopped at command {} of {} (op {})", done, p->BreadcrumbCount,
                            int32_t(history[done]));
        const std::optional<size_t> at = index_of(*p);
        const HostList* run = at ? runs[*at] : nullptr;
        // The k-th marker command is the k-th note.
        std::vector<std::pair<uint32_t, std::string>> markers;
        if (run) {
            auto notes = run->notes.lock();
            size_t k = 0;
            for (size_t c = 0; c < history.size() && k < notes->size(); c++) {
                if (history[c] != D3D12_AUTO_BREADCRUMB_OP_SETMARKER) continue;
                const auto& [note, range] = (*notes)[k++];
                std::string place;
                if (fault_va && range) place = fault_in(*fault_va, *range);
                markers.emplace_back(uint32_t(c), note + place);
            }
        }
        if (done > 0) {
            text += in_flight(history, markers, done);
        } else if (run) {
            const std::set<std::string> pipelines = run->pipeline_names();
            text += std::format(", its pipelines {}", debug_str_set(pipelines));
        }
    }
    return text;
}

// Moves the debug layer's messages into our log; returns the first error
// among them.
std::optional<std::string> Host::log_messages() const {
    if (!messages) return std::nullopt;
    std::optional<std::string> first_error;
    // Each message is read into a buffer of the size the queue reports, then
    // the queue is emptied.
    const uint64_t stored = messages->GetNumStoredMessages();
    for (uint64_t i = 0; i < stored; i++) {
        SIZE_T size = 0;
        if (FAILED(messages->GetMessage(i, nullptr, &size)) || size == 0) continue;
        std::vector<uint64_t> buffer((size + 7) / 8);
        auto* message = reinterpret_cast<D3D12_MESSAGE*>(buffer.data());
        if (FAILED(messages->GetMessage(i, message, &size))) continue;
        std::string_view text(message->pDescription, message->DescriptionByteLength);
        while (!text.empty() && text.back() == '\0') text.remove_suffix(1);
        const std::string description = lossy_utf8(text);
        logf(Level::Warn, TARGET, "D3D12 debug layer: {} id={} severity={}", description, int32_t(message->ID),
             int32_t(message->Severity));
        if (int32_t(message->Severity) <= int32_t(D3D12_MESSAGE_SEVERITY_ERROR) && !first_error) {
            first_error = description;
        }
    }
    messages->ClearStoredMessages();
    return first_error;
}

// This thread's own view heaps (TargetViews): the start of each, render
// target and depth.
std::pair<D3D12_CPU_DESCRIPTOR_HANDLE, D3D12_CPU_DESCRIPTOR_HANDLE> Host::target_views() const {
    if (!TARGET_VIEWS) {
        auto heap = [&](D3D12_DESCRIPTOR_HEAP_TYPE kind, uint32_t count) {
            D3D12_DESCRIPTOR_HEAP_DESC desc{};
            desc.Type = kind;
            desc.NumDescriptors = count;
            Com<ID3D12DescriptorHeap> made;
            // A plain creation on our device.
            const HRESULT hr = device->CreateDescriptorHeap(&desc, IID_PPV_ARGS(made.put()));
            if (FAILED(hr)) fail(std::format("no heap for a thread's target views ({})", error_text(hr)));
            return made;
        };
        TargetViews views;
        views.rtvs = heap(D3D12_DESCRIPTOR_HEAP_TYPE_RTV, TARGET_SLOTS * (1 + TargetViews::WAYS));
        views.dsvs = heap(D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 1 + TargetViews::DEPTHS);
        TARGET_VIEWS.emplace(std::move(views));
    }
    // Plain queries of live heaps.
    return {TARGET_VIEWS->rtvs->GetCPUDescriptorHandleForHeapStart(),
            TARGET_VIEWS->dsvs->GetCPUDescriptorHandleForHeapStart()};
}

void TargetViews::recording(uint64_t of) {
    if (list == of) return;
    list = of;
    for (auto& k : colours) k.texture = {};
    for (auto& k : depths) k.texture = {};
}

// Where a view of `resource` by `desc` is kept, of `n` places.
template <typename Desc>
static size_t place_of(const ID3D12Resource* resource, const Desc& desc, size_t n) {
    uint64_t words[2] = {};
    std::memcpy(words, &desc, std::min(sizeof desc, sizeof words));
    const uint64_t mixed = (reinterpret_cast<uintptr_t>(resource) ^ words[0] ^ std::rotl(words[1], 29)) *
                           0x9e3779b97f4a7c15ull;
    return size_t(mixed >> 40) % n;
}

// Whether a texture of description `of` can have a target view of its kind:
// made for it (`needs`), and multisampled as the view is. A view that does not
// fit would cost the device; it becomes a typed null view, said a few times.
static bool fits(const D3D12_RESOURCE_DESC& of, D3D12_RESOURCE_FLAGS needs, bool many, const char* kind) {
    if ((of.Flags & needs) != 0 && many == (of.SampleDesc.Count > 1)) return true;
    static std::atomic<uint32_t> said{0};
    if (said.fetch_add(1, std::memory_order_relaxed) < 16)
        logf(Level::Warn, TARGET,
             "a {} target view its texture cannot have: a null view instead (the first 16 said) format={} {}x{} "
             "samples={} flags={:#x} the view multisampled={}",
             kind, uint32_t(of.Format), of.Width, of.Height, of.SampleDesc.Count, uint32_t(of.Flags), many);
    return false;
}

// A host render target view of `resource` in this thread's render target
// slot `slot` (below TARGET_SLOTS), valid until it is recorded or this
// thread makes another view at that slot (TargetViews).
D3D12_CPU_DESCRIPTOR_HANDLE Host::rtv(uint32_t slot, ID3D12Resource* resource,
                                      const D3D12_RENDER_TARGET_VIEW_DESC* desc, uint64_t list) const {
    // (A list binds no more targets than there are slots.)
    slot %= TARGET_SLOTS;
    D3D12_CPU_DESCRIPTOR_HANDLE handle = target_views().first;
    if (list != 0 && resource && desc) {
        TARGET_VIEWS->recording(list);
        const size_t at = slot * TargetViews::WAYS + place_of(resource, *desc, TargetViews::WAYS);
        auto& kept = TARGET_VIEWS->colours[at];
        slot = uint32_t(TARGET_SLOTS + at);
        if (kept.texture.get() == resource && std::memcmp(&kept.desc, desc, sizeof *desc) == 0) {
            handle.ptr += size_t(slot) * rtv_size;
            return handle;
        }
        resource->AddRef();
        kept.texture = Com<ID3D12Resource>(resource);
        kept.desc = *desc;
    }
    // A view of a mip or slice the host texture does not have is a typed
    // null view instead (descriptor's in_texture: a render target view's
    // description is laid out as an unordered access view's): the host would
    // draw into memory that is not the texture's.
    if (resource && desc) {
        uint32_t words[10] = {};
        std::memcpy(words, desc, std::min(sizeof(D3D12_RENDER_TARGET_VIEW_DESC), sizeof(words)));
        const D3D12_RESOURCE_DESC of = resource->GetDesc();
        const bool many = desc->ViewDimension == D3D12_RTV_DIMENSION_TEXTURE2DMS ||
                          desc->ViewDimension == D3D12_RTV_DIMENSION_TEXTURE2DMSARRAY;
        if (!fits(of, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, many, "colour") ||
            !descriptor::host_in_texture(of, words, 2, true))
            resource = nullptr;
    }
    // A slot of this thread's heap and a live resource, or none with a
    // description (a typed null view).
    handle.ptr += size_t(slot) * rtv_size;
    device->CreateRenderTargetView(resource, desc, handle);
    return handle;
}

// A host depth view of `resource` in this thread's depth slot, valid until
// it is recorded or this thread makes another depth view (TargetViews).
D3D12_CPU_DESCRIPTOR_HANDLE Host::dsv(ID3D12Resource* resource, const D3D12_DEPTH_STENCIL_VIEW_DESC* desc,
                                      uint64_t list) const {
    D3D12_CPU_DESCRIPTOR_HANDLE handle = target_views().second;
    if (list != 0 && resource && desc) {
        TARGET_VIEWS->recording(list);
        const size_t at = place_of(resource, *desc, TargetViews::DEPTHS);
        auto& kept = TARGET_VIEWS->depths[at];
        handle.ptr += (1 + at) * dsv_size;
        if (kept.texture.get() == resource && std::memcmp(&kept.desc, desc, sizeof *desc) == 0) return handle;
        resource->AddRef();
        kept.texture = Com<ID3D12Resource>(resource);
        kept.desc = *desc;
    }
    if (resource && desc) {
        // (A depth view's description has its flags before the level and the
        // slices, and its dimensions one below an unordered access view's.)
        uint32_t words[10] = {};
        std::memcpy(words, desc, std::min(sizeof(D3D12_DEPTH_STENCIL_VIEW_DESC), sizeof(words)));
        const D3D12_RESOURCE_DESC of = resource->GetDesc();
        const bool many = desc->ViewDimension == D3D12_DSV_DIMENSION_TEXTURE2DMS ||
                          desc->ViewDimension == D3D12_DSV_DIMENSION_TEXTURE2DMSARRAY;
        words[1] += 1;
        if (!fits(of, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL, many, "depth") ||
            (!many && !descriptor::host_in_texture(of, words, 3, true)))
            resource = nullptr;
    }
    // This thread's slot, and a live resource or a typed null view.
    device->CreateDepthStencilView(resource, desc, handle);
    return handle;
}

}  // namespace vicious::gpu::host

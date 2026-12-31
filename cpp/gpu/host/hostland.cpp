// The landing of submissions sent ahead: fence signals and memory values behind flights, the settles, the
// Hunters that land flights and wash clean their trails, sunrise scratch of scratch's tallys, and what landed trail
// hands home to big beast cave.
#include "gpu/host/host.h"

#include <algorithm>
#include <thread>

namespace vicious::gpu::host {

namespace {

// Waiting row's squat for big beast watch fire,
// or for a memory value at a fence's value, whose signal is already in the
// Scratch at tail of toil hurled to fire spirit passed in one breath: limb at tail of it trots to fire spirit at tail
// of that toil (per big tribe waiting row, watch fire berry big tribe signalled at tail of tail toil hurled before
// signal trotted into scratch) not squatting for toil to land and watch fire to lay. Fire spirit squats where old
// cave's waiting row squats; watch fire itself still lay at landing, so each looker on CPU spies what it spied. As
// with squat met by flight's bottom-of-pipe scratch (late_met), limb's own hurls stay at tail of what flights before
// it scratch.

// Squats passed on fire spirit: for watch fire, for cave
// value at a fence's value; said at 1, 1,000 and 100,000 of all.
std::atomic<uint64_t> SIGNAL_MET[2] = {};
void signal_met(size_t kind) {
    SIGNAL_MET[kind].fetch_add(1, std::memory_order_relaxed);
    const uint64_t a = SIGNAL_MET[0].load(std::memory_order_relaxed), b = SIGNAL_MET[1].load(std::memory_order_relaxed);
    const uint64_t n = a + b;
    if (n == 1 || n == 1'000 || n == 100'000)
        logf(Level::Info, TARGET,
             "queues: waits passed on the card behind a fence signal waiting in the line so far: {} for a fence, {} "
             "for a memory value at a fence's value",
             a, b);
}

// Watch fire's berry in thing (fence.cpp: big beasts sniff it that rock).
constexpr size_t FENCE_VALUE_AT = 16;

// Dawns hunter of middle man's named `name` that gallops `f`; bad omen's scratches if empty paw knapped.
std::optional<std::string> spawn_named(const wchar_t* name, void (*f)()) {
    try {
        std::thread([name, f] {
            SetThreadDescription(GetCurrentThread(), name);
            f();
        }).detach();
        return std::nullopt;
    } catch (const std::system_error& e) {
        return std::string(e.what());
    }
}

}  // Namespace

std::atomic<uint64_t> LAND_STATS[2] = {};

bool late_signal(size_t fence, uint64_t value) {
    if (!late()) return false;
    {
        auto held = line();
        if (held->line.empty() && !held->settling) return false;
        // Fire spirit's toil before it: all bones signalled by this sun.
        std::array<uint64_t, 2> sent{};
        if (const Host* h = host())
            sent = {h->signalled[0].load(std::memory_order_acquire), h->signalled[1].load(std::memory_order_acquire)};
        held->line.emplace_back(
            LateSignal{fence, value, FenceRef(reinterpret_cast<const void*>(fence)), sent});
        // (blocking squat for it squats for this)
        vicious_gpu_fence_asked(reinterpret_cast<const void*>(fence), value);
        LATE_STATS[14].fetch_add(1, std::memory_order_relaxed);
    }
    RELAY_MOVED.notify_one();
    return true;
}

std::optional<std::array<uint64_t, 2>> late_met(const list::ValueWait& wait) {
    const auto [address, bytes] = wait.place();
    {
        auto held = line();
        if (held->line.empty() && held->in_hand.empty()) return std::nullopt;
        bool unsure = touches(held->written, address, address + bytes);
        // Scratch that meet squat: flight's waiting row and watch fire and mark (empty paw for one in relay's hands).
        auto look = [&](std::optional<std::tuple<size_t, uint64_t, uint64_t>> by, size_t at,
                        const commands::Written& what, size_t n) -> std::optional<std::array<uint64_t, 2>> {
            if (at >= address + bytes || address >= at + n) return std::nullopt;
            if (what.kind == commands::WrittenKind::Value && at == address && n >= bytes) {
                if (wait.holds_for(what.value)) {
                    LATE_STATS[13].fetch_add(1, std::memory_order_relaxed);
                    std::array<uint64_t, 2> after{0, 0};
                    if (by) {
                        const auto [queue, fence, mark] = *by;
                        after[queue] = mark == 0 ? fence : std::min(mark, fence);
                        vicious_gpu_queues_met_at(mark != 0 && mark < fence ? 1 : 0);
                    }
                    return after;
                }
            } else {
                unsure = true;
            }
            return std::nullopt;
        };
        for (const auto& [at, what, n] : held->in_hand) {
            if (auto met = look(std::nullopt, at, what, n)) return met;
        }
        std::optional<std::pair<size_t, uint64_t>> flight;
        const bool by_signal = bytes <= 8;
        for (const Late& item : held->line) {
            if (const Flight* f = std::get_if<Flight>(&item)) {
                flight = std::make_pair(f->queue, f->fence);
            } else if (const LateWrite* w = std::get_if<LateWrite>(&item)) {
                std::optional<std::tuple<size_t, uint64_t, uint64_t>> by;
                if (flight) by = std::make_tuple(flight->first, flight->second, w->mark);
                if (auto met = look(by, w->at, w->what, w->bytes)) return met;
            } else if (const LateSignal* s = std::get_if<LateSignal>(&item); s && by_signal) {
                // A wait at the fence's value, which this signal sets (the
                // Low four pebbles for narrow squat).
                if (s->fence + FENCE_VALUE_AT == size_t(address) &&
                    wait.holds_for(bytes == 4 ? (s->value & 0xffffffffull) : s->value)) {
                    signal_met(1);
                    return s->sent;
                }
            }
        }
        if (!unsure) return std::nullopt;
    }
    settle_now(WHY_VALUE);
    if (wait.met()) return std::array<uint64_t, 2>{0, 0};
    return std::nullopt;
}

std::optional<std::array<uint64_t, 2>> late_signal_met(size_t fence, uint64_t value) {
    {
        auto held = line();
        for (const Late& item : held->line) {
            const LateSignal* s = std::get_if<LateSignal>(&item);
            if (s && s->fence == fence && s->value >= value) {
                signal_met(0);
                return s->sent;
            }
        }
    }
    return std::nullopt;
}

void settle_now(size_t why) {
    if (!late()) return;
    const Host* h = host();
    if (!h) return;
    std::optional<ZoneWithin> locking(std::in_place, ZoneKind::Lock);
    auto submitted = h->submitted.lock();
    locking.reset();
    h->settle(submitted, why);
}

void settle_for_fence() { settle_now(WHY_FENCE); }

// ---- the threads of the line ----

namespace {

// Washes clean trails of landed offerings (list::recycle), asleep relay.
void lander() {
    frame_thread();
    // Up trail of diggers, as relay: big beast squats for what they land.
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    for (;;) {
        std::vector<std::tuple<std::chrono::steady_clock::time_point, std::vector<list::Detached>, std::vector<size_t>>>
            landed;
        {
            auto held = line();
            while (held->landed.empty()) {
                mirror::StallNote noted(mirror::Doing::Idle, 0);
                LINE_LANDED.wait(held.unique());
            }
            landed = std::move(held->landed);
            held->landed.clear();
        }
        ZoneOpened zones(ZonePlace::Land);
        for (auto& [at, lists, order] : landed) {
            list::recycle(std::move(lists), order);
            const uint64_t us = uint64_t(
                std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - at).count());
            atomic_raise(LAND_STATS[1], us);
        }
    }
}

// Squints at what waiting rows clutch one time flights land (scratch's poke).
void late_helper() {
    frame_thread();
    for (;;) {
        {
            auto held = line();
            while (!held->poke) {
                mirror::StallNote noted(mirror::Doing::Idle, 0);
                LINE_MOVED.wait(held.unique());
            }
            held->poke = false;
        }
        VICIOUS_GPU_ZONE("queues looked at after a landing");
        queue::release_held(queue::Releaser::Helper);
    }
}

}  // Namespace

void late_threads() {
    static std::once_flag helper;
    std::call_once(helper, [] {
        if (auto e = spawn_named(L"vicious-late-wait", late_helper)) {
            logf(Level::Warn, TARGET, "submissions: no thread to look at what queues hold once flights land error={}", *e);
        }
        if (auto e = spawn_named(L"vicious-land", lander)) {
            fail(std::format("no thread to reset the lists of landed submissions: {}", *e));
        }
        log(Level::Debug, TARGET, "submissions: sent to the card without a wait for each, landed by a thread of their own");
        if (auto e = spawn_named(L"vicious-relay", relay_worker)) {
            fail(std::format("no thread to land submissions sent ahead: {}", *e));
        }
    });
}

void relay_wait(size_t why, const std::function<bool(const Line&)>& done) {
    auto held = line();
    if (done(*held)) return;
    LATE_STATS[1].fetch_add(1, std::memory_order_relaxed);
    LATE_STATS[why].fetch_add(1, std::memory_order_relaxed);
    if (std::any_of(held->line.begin(), held->line.end(), [](const Late& item) {
            const Flight* f = std::get_if<Flight>(&item);
            return f && f->queue == queues::COMPUTE;
        })) {
        vicious_gpu_queues_settled();
    }
    const bool was_working = working(false);
    std::optional<ZoneWithin> zone(std::in_place, ZoneKind::Landings);
    const auto waiting = std::chrono::steady_clock::now();
    {
        mirror::StallNote noted(mirror::Doing::LineWait, why);
        while (!done(*held)) LINE_LANDED.wait(held.unique());
    }
    held.unlock();
    zone.reset();
    stood(waiting);
    working(was_working);
    const uint64_t us =
        uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - waiting).count());
    LATE_STATS[12].fetch_add(us, std::memory_order_relaxed);
    LATE_WAITED[std::min<size_t>(why, 10)].fetch_add(us, std::memory_order_relaxed);
    SUBMISSION_US[1].fetch_add(us, std::memory_order_relaxed);
}

// (Of what can land, one landing grabs all up to head smoke and what hangs on it. Beast told empty paw before all of
// landing drop away: he who squats for that smoke squat for hunts at tail of it too. Those land one behind, with no
// rest betwixt.)
size_t to_first_signal(const std::vector<Late>& line, size_t n) {
    size_t i = 0;
    while (i < n && !std::holds_alternative<LateSignal>(line[i])) ++i;
    while (i < n && !std::holds_alternative<Flight>(line[i])) ++i;
    return i;
}

void relay_worker() {
    frame_thread();
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    const Host* h = host();
    if (!h) return;
#ifdef VICIOUS_DIAGNOSTICS
    vicious_gpu_copystat_own_thread();
#endif
    mirror::shadow_wide_behind();
    HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!event) fail("no event for the thread that lands submissions sent ahead");
    std::optional<RelayFetch> fetch;
    // Fire spirit lost: what in scratch lands as it, that call sounds it and dusks gallop (relay_land).
    bool lost = false;
    for (;;) {
        std::vector<Late> items;
        std::optional<std::pair<size_t, uint64_t>> wait_for;
        {
            auto held = line();
            for (;;) {
                if (held->line.empty()) {
                    mirror::StallNote noted(mirror::Doing::Idle, 0);
                    RELAY_MOVED.wait(held.unique());
                    continue;
                }
                std::vector<std::optional<std::pair<size_t, uint64_t>>> fences;
                fences.reserve(held->line.size());
                for (const Late& l : held->line) {
                    if (const Flight* f = std::get_if<Flight>(&l)) {
                        fences.emplace_back(std::make_pair(f->queue, f->fence));
                    } else {
                        fences.emplace_back(std::nullopt);
                    }
                }
                const std::array<uint64_t, 2> completed{card_reached(h->fences[0].get()), card_reached(h->fences[1].get())};
                const size_t n = lost ? fences.size() : to_first_signal(held->line, landable(fences, completed));
                if (n == 0) {
                    wait_for = fences[0].value_or(std::make_pair(queues::GRAPHICS, uint64_t(0)));
                    break;
                }
                held->settling = true;
                items.reserve(n);
                for (size_t i = 0; i < n; i++) items.push_back(std::move(held->line[i]));
                held->line.erase(held->line.begin(), held->line.begin() + ptrdiff_t(n));
                held->in_hand.clear();
                for (const Late& l : items) {
                    if (const LateWrite* w = std::get_if<LateWrite>(&l)) held->in_hand.emplace_back(w->at, w->what, w->bytes);
                }
                break;
            }
        }
        if (!wait_for) {
            h->relay_land(std::move(items), fetch);
        } else {
            const auto [queue, target] = *wait_for;
            const auto waiting = std::chrono::steady_clock::now();
            lost = !wait_card(h->fences[queue].get(), target, event, "the relay");
            RELAY_STATS[2].fetch_add(uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
                                                  std::chrono::steady_clock::now() - waiting)
                                                  .count()),
                                     std::memory_order_relaxed);
        }
    }
}

void relay_hand_back(std::span<const Declared> back) {
    VICIOUS_GPU_ZONE("relay: hand back what shaders wrote");
    std::vector<std::tuple<ShadowRef, size_t, size_t>> work;
    for (const Declared& d : back) {
        if (d.copy->card) continue;
        std::vector<Range> spans;
        join_ranges(spans, d.ranges);
        for (const auto& [from, to] : spans) d.copy->relay_compared(from, to - from);
        for (const auto& [from, to] : spans) work.emplace_back(d.copy, from, to);
    }
    if (work.empty()) return;
#ifdef VICIOUS_DIAGNOSTICS
    const auto scanning = std::chrono::steady_clock::now();
#endif
    const auto found = find_all(work);
#ifdef VICIOUS_DIAGNOSTICS
    mirror::copystat_add(mirror::CopyStat::BackScanUs,
                         uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
                                      std::chrono::steady_clock::now() - scanning)
                                      .count()));
#endif
    std::vector<uint8_t> now, title;
    for (size_t i = 0; i < work.size() && i < found.size(); i++) {
        const auto& [shadow, from, to] = work[i];
        size_t written = 0;
        for (const auto& [at, n] : found[i]) written += shadow->relay_merge(at, n, now, title);
        COPY_BACK[1].fetch_add(written, std::memory_order_relaxed);
#ifdef VICIOUS_DIAGNOSTICS
        vicious_gpu_copystat_compared(from, to - from, written);
#endif
    }
}

std::vector<std::vector<Range>> find_all(std::span<const std::tuple<ShadowRef, size_t, size_t>> work) {
    std::vector<std::tuple<mirror::Shadow*, size_t, size_t>> raw;
    raw.reserve(work.size());
    for (const auto& [shadow, from, to] : work) raw.emplace_back(shadow.get(), from, to);
    return mirror::shadow_find_all(raw);
}

// ---- the frame line of the line's counts ----

void late_line(double frames) {
    if (!late()) return;
    double s[18];
    for (size_t i = 0; i < 18; i++) s[i] = double(LATE_STATS[i].exchange(0, std::memory_order_relaxed)) / frames;
    logf(Level::Debug, TARGET,
         "submissions sent ahead per frame: {:.1f} in {:.1f} settles, {:.1f} ms waiting for the card in them; settled "
         "for: a synchronous submission or present {:.1f}, a wait for a memory value {:.1f}, title memory changed "
         "under shader writes {:.1f}, title memory read {:.1f} (by a buffer copy {:.1f}, a fill of upload memory "
         "{:.1f}, another copy {:.1f}), lists in the air {:.1f}, a blocking fence wait {:.1f}; "
         "{:.1f} waits for memory values met by a flight's bottom-of-pipe write, {:.1f} fence signals set behind "
         "flights",
         s[0], s[1], s[12] / 1000.0, s[WHY_SYNC], s[WHY_VALUE], s[WHY_STALE], s[WHY_READ], s[15], s[16], s[17],
         s[WHY_MOST], s[WHY_FENCE], s[13], s[14]);
    {
        const uint64_t most = LAND_STATS[0].exchange(0, std::memory_order_relaxed);
        const double longest = double(LAND_STATS[1].exchange(0, std::memory_order_relaxed)) / 1000.0;
        logf(Level::Debug, TARGET,
             "landed lists: at most {} waiting at once for their reset, {:.2f} ms the longest from a landing to its "
             "reset",
             most, longest);
    }
    {
        double w[11];
        for (size_t i = 0; i < 11; i++) w[i] = double(LATE_WAITED[i].exchange(0, std::memory_order_relaxed)) / 1000.0 / frames;
        logf(Level::Debug, TARGET,
             "of the waiting for the card in settles, per frame, by what settled: a synchronous submission or present "
             "{:.1f} ms, a wait for a memory value {:.1f}, title memory changed under shader writes {:.1f}, title "
             "memory read {:.1f}, lists in the air {:.1f}, a blocking fence wait {:.1f}",
             w[WHY_SYNC], w[WHY_VALUE], w[WHY_STALE], w[WHY_READ], w[WHY_MOST], w[WHY_FENCE]);
    }
#ifdef VICIOUS_DIAGNOSTICS
    {
        uint64_t r[10];
        for (size_t i = 0; i < 10; i++) r[i] = READ_SETTLES[i].exchange(0, std::memory_order_relaxed);
        const double n = double(std::max<uint64_t>(r[0], 1));
        logf(Level::Debug, TARGET,
             "settles for title memory read per frame (with the relay): {:.1f}, each {:.1f} ms; flights in the air "
             "when one began {:.1f}, still in the air when it ended {:.1f} (the card kept busy behind it), {:.1f} of "
             "them left nothing in the air (the card idle until the next submission is prepared); {:.1f} ms of the "
             "relay's waits for fetches of card copies' pieces ended inside them (a fetch runs behind every flight "
             "sent before it, so pieces come down inside their own flight where they can); of the settling "
             "submissions' steps, {:.0f} of {:.0f} came before the first one the flights block (those could be done "
             "while waiting); settles for the sweep (at least {} ms apart): {:.2f} a frame, {:.1f} ms a frame",
             double(r[0]) / frames, double(r[3]) / 1e3 / n, double(r[1]) / n, double(r[2]) / n, double(r[5]) / frames,
             double(r[4]) / 1e3 / frames, double(r[8]) / n, double(r[9]) / n, SWEEP_SETTLE_MS, double(r[6]) / frames,
             double(r[7]) / 1e3 / frames);
        uint64_t l[6];
        for (size_t i = 0; i < 6; i++) l[i] = FILL_LATE[i].exchange(0, std::memory_order_relaxed);
        logf(Level::Debug, TARGET,
             "  fills of upload memory that met flights' writes when their submission began, per frame (on: {}): "
             "{:.1f}; done on the card in their list's prelude {:.1f} ({:.3f} MB, in {:.1f} lists' preludes, each a "
             "barrier that waits for the work before it, the copies and a barrier for the scratch); the others on the "
             "CPU after the flights they meet: before their list's steps {:.1f} waits ({:.1f} ms), the rest found "
             "those flights landed by then",
             fill_late() ? 1 : 0, double(l[3]) / frames, double(l[0]) / frames, double(l[4]) / 1e6 / frames,
             double(l[5]) / frames, double(l[1]) / frames, double(l[2]) / 1e3 / frames);
        logf(Level::Debug, TARGET,
             "  tables' constant views in the fed graphics heap, read in the heap view with no copy: {:.1f} a frame",
             double(CONSTANTS_IN_PLACE.exchange(0, std::memory_order_relaxed)) / frames);
        double c[12];
        for (size_t i = 0; i < 12; i++) c[i] = double(CARD_CONSTANTS[i].exchange(0, std::memory_order_relaxed)) / frames;
        logf(Level::Debug, TARGET,
             "  constant views of bytes in a buffer on the card, a frame: tables' views of what flights write {:.1f} "
             "bound where they are, {:.1f} copied on the card for not lying on 256 bytes, {:.1f} for the view's room; "
             "of memory the GPU owns {:.1f} bound where they are, {:.1f} copied for not lying on 256 bytes, {:.1f} for "
             "the view's room; root views of memory the GPU owns not on 256 bytes, copied {:.1f}; of the tables' views "
             "not on 256 bytes of their host buffer, {:.1f} at a title address on 256 bytes, {:.1f} inside a piece: "
             "{:.1f} filled on the CPU from its system copy (no copy), and copied on the card {:.1f} of a piece a "
             "program was declared to write, {:.1f} with no scratch memory (a copy on the card is three legacy "
             "barrier calls and ends an open render pass)",
             c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7], c[8], c[9], c[10], c[11]);
        double w[6];
        for (size_t i = 0; i < 6; i++) w[i] = double(WIDE_REFRESH[i].exchange(0, std::memory_order_relaxed));
        uint64_t lock_waits[4] = {};
        vicious_gpu_watch_lock_waits_take(lock_waits);
        double lw[4];
        for (size_t i = 0; i < 4; i++) lw[i] = double(lock_waits[i]);
        logf(Level::Debug, TARGET,
             "the refreshes spread over threads per frame: {:.1f} flushes, {:.1f} ms of wall time, {:.0f} jobs (a copy "
             "each) of {:.1f} ms in all (so {:.1f} threads at once on average), the longest job of each flush {:.1f} "
             "ms summed, the submitting thread in jobs itself {:.1f} ms (it stood {:.1f} ms waiting for the others); "
             "waits for the guards' lock {:.1f} ms ({:.0f} of 0.1 ms or more), for the write-watch journal's {:.1f} ms "
             "({:.0f}), all threads",
             w[0] / frames, w[1] / 1e3 / frames, w[2] / frames, w[3] / 1e3 / frames, w[3] / std::max(w[1], 1.0),
             w[4] / 1e3 / frames, w[5] / 1e3 / frames, std::max(w[1] - w[5], 0.0) / 1e3 / frames, lw[0] / 1e3 / frames,
             lw[2] / frames, lw[1] / 1e3 / frames, lw[3] / frames);
        const auto wide = mirror::shadow_wide_stats();
        double p[7];
        for (size_t i = 0; i < 7; i++) p[i] = double(wide[i]);
        uint64_t notes[2] = {};
        vicious_gpu_stall_notes(notes);
        logf(Level::Debug, TARGET,
             "  the threads kept for work spread over threads, per frame: calls from the submitting side {:.1f}, "
             "{:.1f} ms of wall time, {:.1f} ms of it waiting for the kept threads after its own jobs; calls from the "
             "thread that lands flights {:.1f}, {:.1f} ms, {:.1f} ms waiting; jobs of another call run by a caller "
             "{:.1f}; the stall diagnostic's notes {:.0f} and lock takers noted {:.0f}",
             p[0] / frames, p[1] / 1e3 / frames, p[2] / 1e3 / frames, p[3] / frames, p[4] / 1e3 / frames,
             p[5] / 1e3 / frames, p[6] / frames, double(notes[0]) / frames, double(notes[1]) / frames);
        const auto g = mirror::shadow_gaps_stats();
        logf(Level::Debug, TARGET,
             "  refreshes around ranges shaders of flights in the air may be writing, per frame: {:.0f}, in {:.0f} gaps",
             double(g[0]) / frames, double(g[1]) / frames);
        const auto snap = mirror::shadow_snap_stats();
        double d[12];
        for (size_t i = 0; i < 12; i++) d[i] = double(snap[i]);
        logf(Level::Debug, TARGET,
             "  shader-written ranges declared per frame: {:.0f} declarations (their time: the phase \"submission: "
             "shader-written ranges declared\"; {:.1f} ms waiting for the copy's declared ranges' lock, {:.1f} for the "
             "flights' counts', {:.1f} for the snapshot's), each finding {:.1f} declared ranges and {:.1f} flights' "
             "counted ranges in its copy on average; {:.1f} "
             "snapshot buffers made ({:.1f} ms); {:.1f} MB noted for snapshots, taken in {:.1f} takings of {:.1f} ms",
             d[0] / frames, d[2] / 1e3 / frames, d[3] / 1e3 / frames, d[4] / 1e3 / frames, d[1] / std::max(d[0], 1.0),
             d[11] / std::max(d[0], 1.0), d[6] / frames, d[7] / 1e3 / frames, d[10] / 1e6 / frames,
             d[8] / frames, d[9] / 1e3 / frames);
        uint64_t flat[12] = {};
        vicious_gpu_safecopy_not_in_place_take(flat);
        double k[6][2];
        for (size_t i = 0; i < 6; i++) {
            k[i][0] = double(flat[2 * i]) / frames;
            k[i][1] = double(flat[2 * i + 1]) / 1e6 / frames;
        }
        logf(Level::Debug, TARGET,
             "reads of title memory through the kernel per frame, by why not in place: into title memory {:.0f} "
             "({:.1f} MB), the runtime changing the mapping {:.0f} ({:.1f} MB), the guards' lock held {:.0f} ({:.1f} "
             "MB), view memory not read-only by us now (open for writing, absent, an alias) {:.0f} ({:.1f} MB), memory "
             "the guards do not keep (write-watched heaps, windows) {:.0f} ({:.1f} MB), {:.1f} of them after a fault",
             k[0][0], k[0][1], k[2][0], k[2][1], k[3][0], k[3][1], k[4][0], k[4][1], k[5][0], k[5][1], k[1][0]);
        uint64_t o[10];
        for (size_t i = 0; i < 10; i++) o[i] = CARD_ORDER[i].exchange(0, std::memory_order_relaxed);
        logf(Level::Debug, TARGET,
             "  done on the card in queue order instead of settling, per frame: title buffer copies whose bytes "
             "flights write (on: {}) {:.1f} ({:.3f} MB; with {:.1f} card copies of their bytes into other copies over "
             "the destination that the submission refreshes after the copy), {:.1f} left to the settle; refreshes over "
             "bytes another copy's shaders write (on: {}) {:.1f} followed by card copies ({:.3f} MB; {:.1f} of them "
             "of copies not in the card's memory: windows), {:.1f} left to the settle (the first ones of each kind are "
             "said once, with why); {:.1f} steps taken off the plan after the asking (the title wrote their source "
             "under the flights' writes: copies, refreshes and fills), and the waits that made {:.1f} ms",
             copy_late() ? 1 : 0, double(o[0]) / frames, double(o[1]) / 1e6 / frames, double(o[8]) / frames,
             double(o[2]) / frames, refresh_late() ? 1 : 0, double(o[3]) / frames, double(o[4]) / 1e6 / frames,
             double(o[9]) / frames, double(o[5]) / frames, double(o[6]) / frames, double(o[7]) / 1e3 / frames);
        double rc[9];
        for (size_t i = 0; i < 9; i++) rc[i] = double(RECHECK[i].exchange(0, std::memory_order_relaxed)) / frames;
        logf(Level::Debug, TARGET,
             "  steps taken off the plan after the asking, per frame, by why their source counted as written under "
             "the flights' writes (not write-watched / the asking did not cover it / a 64 KiB page of it written "
             "since the copy took it): title buffer copies {:.1f} / {:.1f} / {:.1f}, refreshes (by piece) {:.1f} / "
             "{:.1f} / {:.1f}, fills {:.1f} / {:.1f} / {:.1f}",
             rc[0], rc[1], rc[2], rc[3], rc[4], rc[5], rc[6], rc[7], rc[8]);
        uint64_t f[8];
        for (size_t i = 0; i < 8; i++) f[i] = READ_FIRST[i].exchange(0, std::memory_order_relaxed);
        logf(Level::Debug, TARGET,
             "  the first blocked step of those settles, per frame: a fill of upload memory only one host copy's "
             "shaders may write {:.1f} (a copy on the card behind the flights could take it without the settle), "
             "another fill {:.1f}, a title buffer copy {:.1f}, a read of ours {:.1f}, a refresh of a copy over bytes "
             "another copy's shaders write {:.1f}, a step that may write title memory {:.1f}; it read {:.3f} MB on "
             "average, and met {:.1f} MB of declared shader writes",
             double(f[0]) / frames, double(f[1]) / frames, double(f[2]) / frames, double(f[3]) / frames,
             double(f[4]) / frames, double(f[5]) / frames, double(f[6]) / 1e6 / n, double(f[7]) / 1e6 / n);
    }
#endif
    {
        double r[5];
        for (size_t i = 0; i < 5; i++) r[i] = double(RELAY_STATS[i].exchange(0, std::memory_order_relaxed)) / frames;
        logf(Level::Debug, TARGET,
             "the relay per frame: {:.1f} flights landed in {:.1f} landings by the thread that copies back, beside the "
             "submitting thread; that thread waited {:.1f} ms for the card with nothing to land and {:.1f} ms for "
             "fetches of card copies' pieces, and was {:.1f} ms landing in all (the frame line's \"copying back\" is "
             "its time; \"settles\" above are waits of other threads for it)",
             r[1], r[0], r[2] / 1000.0, r[3] / 1000.0, r[4] / 1000.0);
        {
            double i4[4];
            for (size_t i = 0; i < 4; i++) i4[i] = double(INFLIGHT_STATS[i].exchange(0, std::memory_order_relaxed)) / frames;
            logf(Level::Debug, TARGET,
                 "card copies' pieces fetched inside their flights per frame: {:.1f} pieces ({:.2f} MB) merged with no "
                 "fetch of their own; {:.1f} landings fetched after their flight (the wait above), {:.1f} of them "
                 "because a flight's pieces overflowed the slots",
                 i4[0], i4[1] / double(1 << 20), i4[3], i4[2]);
        }
    }
    {
        const auto merged = mirror::shadow_merged_stats();
        const double pages = double(merged[0]) / frames, runs = double(merged[1]) / frames,
                     bytes = double(merged[2]) / frames;
        logf(Level::Debug, TARGET,
             "title bytes put in under flights' shader writes per frame: {:.0f} pages looked at, {:.0f} changed runs, "
             "{:.2f} MB",
             pages, runs, bytes / double(1 << 20));
    }
}

// ---- what a landed list hands back ----

std::vector<Declared> declared_writes(std::span<const HostList* const> runs) {
    std::vector<Declared> back;
    // (`ranges`: each one time.)
    auto add = [&](const ShadowRef& shadow, std::span<const Range> ranges) {
        auto found = std::find_if(back.begin(), back.end(), [&](const Declared& d) { return d.copy == shadow; });
        if (found == back.end()) {
            back.push_back(Declared{shadow, std::vector<Range>(ranges.begin(), ranges.end())});
            return;
        }
        for (const Range& range : ranges) {
            if (std::find(found->ranges.begin(), found->ranges.end(), range) == found->ranges.end())
                found->ranges.push_back(range);
        }
    };
    for (const HostList* list : runs) {
        {
            auto deferred = list->deferred();
            const StepSums& sums = deferred->sums();
            for (const StepSums::Writes& w : sums.writers)
                add(*w.copy, std::span(sums.written).subspan(w.first, w.last - w.first));
        }
        auto card_declared = list->card_declared.lock();
        for (const auto& [shadow, address, len] : *card_declared) {
            const Range range{address, address + len};
            add(shadow, std::span(&range, 1));
        }
    }
    return back;
}

void read_backs(const HostList& list) {
#ifdef VICIOUS_DIAGNOSTICS
    list.deferred()->heap_constants.compare();
#endif
    std::vector<CopyBack> texture_backs = std::exchange(list.deferred()->texture_backs, {});
    if (!texture_backs.empty()) {
        std::vector<void*> raw;
        raw.reserve(texture_backs.size());
        // C++ copyback owns each bone note from this rock.
        for (CopyBack& b : texture_backs) raw.push_back(b.release());
        vicious_gpu_copyback_ran(raw.data(), raw.size());
    }
    vicious_gpu_poolheap_bytes_landed(list.id());
    std::vector<ReadbackBack> readback_backs = std::exchange(list.deferred()->readback_backs, {});
    if (!readback_backs.empty()) {
        std::vector<void*> raw;
        raw.reserve(readback_backs.size());
        for (ReadbackBack& b : readback_backs) raw.push_back(b.release());
        vicious_gpu_readbacks_land(raw.data(), raw.size());
    }
    auto deferred = list.deferred();
    for (const auto& [buffer, at, shape] : deferred->backs) {
        const auto [row, rows, pitch] = shape;
        void* data = nullptr;
        if (SUCCEEDED(buffer->Map(0, nullptr, &data)) && data) {
            const auto* from = static_cast<const uint8_t*>(data);
            const size_t stride = (row + 255) & ~size_t(255);
            for (size_t l = 0; l < rows; l++) {
                std::memcpy(reinterpret_cast<uint8_t*>(at) + l * pitch, from + l * stride, row);
            }
            buffer->Unmap(0, nullptr);
        }
    }
}

void hand_back(std::span<const Declared> back) {
    VICIOUS_GPU_ZONE("hand back what shaders wrote");
    std::vector<std::tuple<ShadowRef, size_t, size_t>> work;
    for (const Declared& d : back) {
        if (d.copy->card) continue;
        std::vector<Range> sorted = d.ranges;
        std::sort(sorted.begin(), sorted.end());
        std::vector<Range> spans;
        for (const auto& [from, to] : sorted) {
            if (!spans.empty() && from <= spans.back().second) {
                spans.back().second = std::max(spans.back().second, to);
            } else {
                spans.emplace_back(from, to);
            }
        }
        for (const auto& [from, to] : spans) work.emplace_back(d.copy, from, to);
    }
#ifdef VICIOUS_DIAGNOSTICS
    const auto scanning = std::chrono::steady_clock::now();
#endif
    auto found = find_all(work);
#ifdef VICIOUS_DIAGNOSTICS
    mirror::copystat_add(mirror::CopyStat::BackScanUs,
                         uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
                                      std::chrono::steady_clock::now() - scanning)
                                      .count()));
#endif
    for (size_t i = 0; i < work.size() && i < found.size(); i++) {
        const auto& [shadow, from, to] = work[i];
        const size_t written = shadow->copy_back_with(from, to - from, std::move(found[i]));
        COPY_BACK[1].fetch_add(written, std::memory_order_relaxed);
#ifdef VICIOUS_DIAGNOSTICS
        vicious_gpu_copystat_compared(from, to - from, written);
#endif
    }
    for (const Declared& d : back) d.copy->copy_back_done(d.ranges);
}

}  // Namespace vicious::gpu::host

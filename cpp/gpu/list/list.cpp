// Command allocators and command lists.
//
// The title's inlined code writes packets into a list only while its put
// pointer is below a limit, and calls the list's method otherwise. Our lists
// keep the pointer and every limit at zero, so every command reaches the
// table as a call.
//
// Each list records onto a host command list as its methods are called
// (decision 0007); draw state lives in cpp\gpu\draw. Methods not written yet
// log once with their caller, so a run lists what to do next.

#include "gpu/list/titlelist.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <format>
#include <unordered_set>

#include "bridge/gpu.h"
#include "bridge/gpuqueue.h"
#include "bridge/gpurender.h"
#include "bridge/gpurt.h"
#include "gpu/commands/hoststall.h"
#include "gpu/host/host.h"
#include "gpu/memory/spares.h"
#include "gpu/mirror/shared.h"
#include "gpu/resource/resource.h"
#include "gpu/share.h"
#ifdef VICIOUS_TRACY
#include "bridge/tracy.h"
#endif

namespace vicious::gpu::list {

using commands::Written;
using commands::WrittenKind;

// ---- a host list, owned

OwnedHost::OwnedHost(void* owned) : host_(owned) {
    if (host_) {
        vicious_gpu_hostlist_parts(host_, &parts_);
        view_ = commands::HostList::of(&parts_);
    }
}
OwnedHost::OwnedHost(OwnedHost&& o) noexcept
    : host_(std::exchange(o.host_, nullptr)), parts_(o.parts_), view_(o.view_) {
    o.parts_ = {};
    o.view_ = {};
}
OwnedHost& OwnedHost::operator=(OwnedHost&& o) noexcept {
    if (this != &o) {
        if (host_) vicious_gpu_hostlist_drop(host_);
        host_ = std::exchange(o.host_, nullptr);
        parts_ = o.parts_;
        view_ = o.view_;
        o.parts_ = {};
        o.view_ = {};
    }
    return *this;
}
OwnedHost::~OwnedHost() {
    if (host_) vicious_gpu_hostlist_drop(host_);
}

namespace {

// A host list of the host's (`Host::new_list_of`, `new_closed_list_of`), on
// an allocator of `kind`; none without a host, or (`error`) the failure.
OwnedHost made_list(size_t kind, bool closed, std::string* error = nullptr) {
    std::string text;
    void* made = vicious_gpu_host_new_list(
        kind, closed ? 1 : 0,
        [](void* ctx, const uint8_t* bytes, size_t len) {
            static_cast<std::string*>(ctx)->assign(reinterpret_cast<const char*>(bytes), len);
        },
        &text);
    if (!made && error) *error = std::move(text);
    return OwnedHost(made);
}

}  // namespace

// ---- `VICIOUS_SUBMIT_SPLIT`

bool split_on() {
    static const bool on = vicious_gpu_split_on() != 0;
    return on;
}

uint8_t look_who_watches() {
    uint8_t w = WATCH_KNOWN;
    if (split_on() || commands::hoststall_on()) w |= WATCH_CALLS;
    if (split_on() || vicious_gpu_cardzones_times() != 0) w |= WATCH_DRAWS;
    if (vicious_gpu_buildq_watching() != 0) w |= WATCH_BUILDS;
    LIST_WATCH.store(w, std::memory_order_relaxed);
    return w;
}

SplitRec::SplitRec(const void* list, uint32_t kind) {
    if (!watched(WATCH_CALLS)) return;
    // The split's timer sees the host stall's class first, as its own
    // call does.
    if (!split_on()) {
        commands::hoststall_seen(0);
        return;
    }
    on_ = vicious_gpu_split_rec(list, kind, &timed_) != 0;
}
SplitRec::~SplitRec() {
    if (on_) vicious_gpu_split_rec_end(&timed_);
}

// ---- memory value waits

bool ValueWait::met() const {
#ifdef VICIOUS_DIAGNOSTICS
    const auto started = std::chrono::steady_clock::now();
#endif
    bool holds = true;
    const size_t bytes = wide ? 8 : 4;
    if (address != 0) {
        // The low `bytes` bytes; the rest stays zero.
        uint8_t raw[8] = {};
        if (mirror::read_into(reinterpret_cast<const uint8_t*>(address), raw, bytes, __FILE__, __LINE__)) {
            uint64_t value = 0;
            std::memcpy(&value, raw, 8);
            holds = holds_for(value);
        }
    }
#ifdef VICIOUS_DIAGNOSTICS
    mirror::copystat_add(mirror::CopyStat::WaitChecks, 1);
    mirror::copystat_add(mirror::CopyStat::WaitCheckNs,
                         uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                      std::chrono::steady_clock::now() - started)
                                      .count()));
#endif
    return holds;
}

std::optional<uint64_t> ValueWait::now() const {
    const size_t bytes = wide ? 8 : 4;
    uint8_t raw[8] = {};
    if (address == 0 || !mirror::read_into(reinterpret_cast<const uint8_t*>(address), raw, bytes, __FILE__, __LINE__))
        return std::nullopt;
    uint64_t value = 0;
    std::memcpy(&value, raw, 8);
    return value;
}

// ---- the title's list and its host side

bool ours(const void* self) {
    if (!self) return false;
    // The title passes a command list, ours or not: an object whose first
    // field is its function table.
    const void* const* table = static_cast<const Object*>(self)->functions;
    return table == list_table(false) || table == list_table(true);
}

uint32_t title_kind(const void* self) { return self ? list_of(self)->console.kind : 0; }

namespace {

// `VICIOUS_RT_BUILD_QUEUE=compute`'s cut and the cuts at waits and writes
// share this: the host list so far is closed and kept as a part, the
// title's calls record into `fresh` from here, which takes what the title
// set so far. `waits`: the waits that stand before the part kept.
// How many of ours the title's lists become, and why: said at every doubling
// (take_sides).
struct CutCounts {
    std::atomic<uint64_t> title{0}, ours{0}, idle{0}, writes{0}, others{0};
};
CutCounts g_cuts;

void cuts_line(size_t pieces, size_t idle) {
    const uint64_t ours = g_cuts.ours.fetch_add(pieces, std::memory_order_relaxed) + pieces;
    const uint64_t none = g_cuts.idle.fetch_add(idle, std::memory_order_relaxed) + idle;
    const uint64_t n = g_cuts.title.fetch_add(1, std::memory_order_relaxed) + 1;
    if (n < 65536 || (n & (n - 1)) != 0) return;
    logf(Level::Info, TARGET,
         "command lists: {} of the title's went to the card as {} of ours, {} of them with no work; cut at a write a "
         "queue may wait for {}, at a wait or before structure builds {}",
         n, ours, none, g_cuts.writes.load(std::memory_order_relaxed), g_cuts.others.load(std::memory_order_relaxed));
}

void move_on(List& list, OwnedHost fresh, std::vector<ValueWait> waits, bool at_write) {
    (at_write ? g_cuts.writes : g_cuts.others).fetch_add(1, std::memory_order_relaxed);
    // The title's queries open here go on in the next part.
    void* open = vicious_gpu_query_hand_over(list.host.c());
    if (at_write) host_op(list.host.get(), HostOp::EndAtWrite);
    host_op(list.host.get(), HostOp::Close);
    OwnedHost done = std::exchange(list.host, std::move(fresh));
    if (done) list.earlier.push_back(ListPart{std::move(waits), std::move(done)});
    // What the title set so far, on the new host list.
    if (list.host) {
        {
            std::lock_guard<core::SmallLock> lock(list.state_lock);
            list.state->replay(list.host.view());
        }
        vicious_gpu_query_take_over(list.host.c(), open);
    } else {
        vicious_gpu_query_handed_drop(open);
    }
}

}  // namespace

// ---- idle host lists and spare draw states

namespace {

// Host lists that have run, given back (HostList::release: closed, holding
// no allocator): the host side of a list a queue held, or of a part of a
// list cut at a wait, is taken from the title's list at its submission, and
// the title's list needs another. Each was made new and thrown away after
// its run: a hundred a frame in gameplay, each two command allocators and two
// lists, and for four in ten a budget and an argument buffer (one run: "104
// host lists made 21.2 ms" a frame, and the graphics kernel's time to free
// them).
struct IdleLists {
    std::mutex lock;
    // By the kind of their allocators, each with its upload memory; the last
    // one given back is taken first, so those nothing needs lie at the front.
    std::vector<std::pair<OwnedHost, uint64_t>> lists[3];
    size_t count = 0;
    uint64_t bytes = 0;
    // The fewest of each kind that lay here since the last look at them, and
    // when the next one is (unneeded_lists).
    size_t low[3] = {};
    std::chrono::steady_clock::time_point look{};
    // Lists that go: one with each submission given back.
    std::vector<OwnedHost> going;
};
IdleLists& idle() {
    static IdleLists* const it = new IdleLists();
    return *it;
}

// The most host lists kept idle, and the most upload memory they may keep
// between them (a list keeps no scratch chunks over a reset). The count is
// above what a frame's flights hold at once, not a budget: a list dropped
// here is made again at the next need, with its prelude's list and its
// budget and argument buffers, and on Microsoft's runtime each of those is
// an allocation of the graphics kernel's own, mapped into the card's address
// space and unmapped again (one run, native Windows, at 128: 45 host lists
// made a frame, 250 allocations a second, the card running packets 8% of the
// time; under vkd3d-proton they are pieces of larger allocations and 7 lists
// a frame were made).
constexpr size_t IDLE_MOST_LISTS = 1024;
constexpr uint64_t IDLE_MOST_BYTES = uint64_t(256) << 20;

// Of the lists of a kind that lay idle through a whole minute, those that
// stay: about what the flights of a frame in play take from the idle ones and
// give back. A menu needs next to none, and play after it finds them here.
constexpr size_t IDLE_STAY = 256;

// Draw states of lists that have run, cleared (State::clear), for the
// title's lists whose state goes with their submission (detach): a state
// taken new there grew its vectors and maps again in every recording. At
// most IDLE_MOST_LISTS of them, and past the first few within a number of
// bytes (memory/spares.h): one keeps the room of the largest list it stood
// for. The last one given back is taken first, so those nothing needs lie at
// the front; once a minute they go.
struct SpareStates {
    std::mutex lock;
    std::vector<std::pair<std::unique_ptr<draw::State>, size_t>> states;
    uint64_t bytes = 0;
    // The fewest that lay here since the last look, and when the next one is.
    size_t low = 0;
    std::chrono::steady_clock::time_point look{};
};
SpareStates& spare_states() {
    static SpareStates* const it = new SpareStates();
    return *it;
}

// Keeps `state`, cleared, of `bytes`, if there is room (under the lock);
// else it stays the caller's, to be let go outside the lock.
bool keep_state(SpareStates& s, std::unique_ptr<draw::State>& state, size_t bytes) {
    if (!memory::spare_state_kept(s.states.size(), s.bytes, bytes, IDLE_MOST_LISTS)) return false;
    s.bytes += bytes;
    s.states.emplace_back(std::move(state), bytes);
    return true;
}

// Once a minute, under the lock: the spare states nothing needed since the
// last look join those that go. How many.
size_t unneeded_states(SpareStates& s, std::vector<std::pair<std::unique_ptr<draw::State>, size_t>>& gone) {
    const auto now = std::chrono::steady_clock::now();
    if (now < s.look) return 0;
    s.look = now + std::chrono::minutes(1);
    const size_t n = memory::spare_states_unneeded(s.low);
    for (size_t at = 0; at < n; at++) {
        s.bytes -= s.states[at].second;
        gone.push_back(std::move(s.states[at]));
    }
    s.states.erase(s.states.begin(), s.states.begin() + ptrdiff_t(n));
    s.low = s.states.size();
    return n;
}

// A cleared draw state, or a new one.
std::unique_ptr<draw::State> spare_state() {
    auto& s = spare_states();
    {
        std::lock_guard<std::mutex> lock(s.lock);
        if (!s.states.empty()) {
            auto state = std::move(s.states.back().first);
            s.bytes -= s.states.back().second;
            s.states.pop_back();
            s.low = std::min(s.low, s.states.size());
            return state;
        }
        s.low = 0;
    }
    return std::make_unique<draw::State>();
}

// A host list that has run and was given back, if one is kept, on an
// allocator of `kind`.
OwnedHost idle_list(size_t kind) {
    auto& i = idle();
    std::lock_guard<std::mutex> lock(i.lock);
    auto& lists = i.lists[kind];
    if (lists.empty()) return OwnedHost();
    OwnedHost list = std::move(lists.back().first);
    i.bytes -= lists.back().second;
    i.count -= 1;
    lists.pop_back();
    i.low[kind] = std::min(i.low[kind], lists.size());
    return list;
}

// Once a minute, under the lock: the idle lists that nothing needed since the
// last look, past IDLE_STAY of a kind, are put with those that go (a loading
// burst takes several times what a frame in play does). How many.
size_t unneeded_lists(IdleLists& i) {
    const auto now = std::chrono::steady_clock::now();
    if (now < i.look) return 0;
    i.look = now + std::chrono::minutes(1);
    size_t found = 0;
    for (size_t kind = 0; kind < std::size(i.lists); kind++) {
        auto& lists = i.lists[kind];
        if (i.low[kind] > IDLE_STAY) {
            const size_t n = i.low[kind] - IDLE_STAY;
            for (size_t at = 0; at < n; at++) {
                i.bytes -= lists[at].second;
                i.going.push_back(std::move(lists[at].first));
            }
            lists.erase(lists.begin(), lists.begin() + ptrdiff_t(n));
            i.count -= n;
            found += n;
        }
        i.low[kind] = lists.size();
    }
    return found;
}

// A host list open for recording on one of this thread's allocators (for
// the part after a cut): one that has run, or a new one.
OwnedHost fresh_list(size_t kind) {
    OwnedHost list = idle_list(kind);
    if (list) {
        host_op(list.get(), HostOp::Open);
        return list;
    }
    return made_list(kind, false);
}

// A closed host list on no allocator, for a title list whose host side a
// submission takes: the title's next call on its list is a reset, which
// opens it on the thread that records (reset). One that has run, or a new
// one.
OwnedHost spare_list(size_t kind) {
    if (OwnedHost list = idle_list(kind)) return list;
    return made_list(kind, true);
}

bool contains(std::span<const size_t> ran, size_t i) { return std::find(ran.begin(), ran.end(), i) != ran.end(); }

}  // namespace

// The host sides of lists whose submission has run (submissions are waited
// for; `ran` names the ones it ran, by their place in `lists`): what they
// held is let go, and the host lists are given back (their allocators with
// them) and kept for fresh_list and spare_list. Each pool's lock is taken
// once for all the lists; a list past the pool's room is let go, and one of
// those not needed for a minute with them, by an idle core (share_leave): the
// driver and the system take its memory back there.
void recycle(std::vector<Detached> lists, std::span<const size_t> ran) {
    const size_t count = lists.size();
    std::vector<std::pair<std::unique_ptr<draw::State>, size_t>> states;
    std::vector<std::pair<OwnedHost, uint64_t>> to_idle;
    states.reserve(count);
    to_idle.reserve(count);
    size_t projected = 0;
    if (std::any_of(ran.begin(), ran.end(), [&](size_t i) { return i < count; })) {
        std::lock_guard<std::mutex> lock(idle().lock);
        projected = idle().count;
    }
    for (size_t i = 0; i < count; i++) {
        Detached& d = lists[i];
        if (d.state) {
            d.state->clear();
            const size_t bytes = d.state->kept_bytes();
            states.emplace_back(std::move(d.state), bytes);
        }
        std::vector<std::vector<uint8_t>>().swap(d.uploads);
        if (!contains(ran, i)) {
#ifdef VICIOUS_DIAGNOSTICS
            mirror::copystat_add(mirror::CopyStat::HostListsNotRun, 1);
#endif
            continue;
        }
        if (projected >= IDLE_MOST_LISTS) {
#ifdef VICIOUS_DIAGNOSTICS
            mirror::copystat_add(mirror::CopyStat::HostListsOver, 1);
#endif
            continue;
        }
        // As the title's reset does: what the list kept for its commands
        // goes; and its allocators' leases.
        host_op(d.host.get(), HostOp::Release);
        const uint64_t bytes = host_op(d.host.get(), HostOp::ScratchKept);
        to_idle.emplace_back(std::move(d.host), bytes);
        projected += 1;
    }
    if (!states.empty()) {
        auto& s = spare_states();
        size_t go = 0;
        {
            std::lock_guard<std::mutex> lock(s.lock);
            for (auto& [state, bytes] : states) go += keep_state(s, state, bytes) ? 0 : 1;
            go += unneeded_states(s, states);
            vicious_gpu_spare_states_now(s.states.size(), s.bytes, go);
        }
        // (An idle core ends them: each is many small pieces of memory.)
        if (go != 0) share_leave([gone = std::make_shared<decltype(states)>(std::move(states))] {});
    }
    if (!to_idle.empty()) {
        std::vector<OwnedHost> over;
        OwnedHost gone;
        size_t unneeded = 0, kept = 0;
        {
            auto& i = idle();
            std::lock_guard<std::mutex> lock(i.lock);
            for (auto& [host, bytes] : to_idle) {
                if (i.count < IDLE_MOST_LISTS && i.bytes + bytes <= IDLE_MOST_BYTES) {
                    auto& of_kind = i.lists[alloc_kind(host)];
                    of_kind.emplace_back(std::move(host), bytes);
                    i.count += 1;
                    i.bytes += bytes;
                } else {
#ifdef VICIOUS_DIAGNOSTICS
                    mirror::copystat_add(mirror::CopyStat::HostListsOver, 1);
#endif
                    over.push_back(std::move(host));
                }
            }
            unneeded = unneeded_lists(i);
            kept = i.count;
            if (!i.going.empty()) {
                gone = std::move(i.going.back());
                i.going.pop_back();
            }
        }
        if (unneeded != 0)
            logf(Level::Info, TARGET, "command lists: {} that have run were not needed for a minute and go, {} stay idle",
                 unneeded, kept);
        if (gone) share_leave([held = std::make_shared<OwnedHost>(std::move(gone))] {});
        // Lists over the cap are let go outside the lock.
    }
}

void* detached_into_raw(Detached d) { return new Detached(std::move(d)); }
Detached detached_from_raw(void* raw) {
    std::unique_ptr<Detached> d(static_cast<Detached*>(raw));
    return std::move(*d);
}

// ---- the title's waits and bottom-of-pipe writes cut its list

namespace {

// The memory value waits have named, as the 8-byte words they read: a
// bottom-of-pipe value write into one of them ends its host list
// (end_at_write). The title waits for values in slots it keeps for the
// purpose and writes them every frame (its cross-queue fences), so a slot is
// named by the first frame's waits; a write into a slot no wait has named
// yet counts when its flight has run, later than its place, never earlier.
struct Waited {
    std::mutex lock;
    std::unordered_set<uint64_t> words;
};
Waited& waited_words() {
    static Waited* const it = new Waited();
    return *it;
}

// Notes the memory `wait` reads.
void waited_at(const ValueWait& wait) {
    const auto [address, bytes] = wait.place();
    if (address == 0) return;
    auto& w = waited_words();
    std::lock_guard<std::mutex> lock(w.lock);
    for (uint64_t word = uint64_t(address) & ~uint64_t(7); word < uint64_t(address) + bytes; word += 8)
        w.words.insert(word);
}

// Whether a value wait has named any of the `bytes` at `address`.
bool waited(uint64_t address, size_t bytes) {
    auto& w = waited_words();
    std::lock_guard<std::mutex> lock(w.lock);
    if (w.words.empty()) return false;
    for (uint64_t word = address & ~uint64_t(7); word < address + bytes; word += 8)
        if (w.words.count(word)) return true;
    return false;
}

// Whether title list `list` recorded a wait for a memory value: then a
// submission gives it to its queue part by part (detach_parts).
bool waits_in(const List& list) {
    if (!list.gate.empty()) return true;
    return std::any_of(list.earlier.begin(), list.earlier.end(), [](const ListPart& p) { return !p.waits.empty(); });
}

// A wait for a memory value recorded into list `self`: the list is cut there
// (cpp\gpu\queue). On the console the queue runs the list up to the wait,
// stands there until the value is in memory, and runs on; the list's
// bottom-of-pipe writes before the wait are done by then, and other queues
// may be waiting for exactly those. So the recording is cut here: the host
// list so far is closed and kept as a part of its own (ListPart), the
// title's calls record into a new host list from here on, and the wait
// stands before that one. A submission then gives the queue the parts in
// order (detach_parts).
//
// A wait before any work (the first call after a reset, or a wait right
// after another) cuts nothing: it joins the waits before the current host
// list.
//
// The host list after a wait begins with no barrier: what another queue
// wrote before the value, ordered on the console by the signal and the wait
// alone, ran in an earlier `ExecuteCommandLists` call, whose completion
// orders it (barriers.cpp, the module header).
//
// A bottom-of-pipe value write that a queue may wait for ends its host list
// too (end_at_write), so that a waiter goes behind what was recorded before
// the write and nothing after it.
void cut(const void* self, ValueWait wait) {
    waited_at(wait);
    if (!self) return;
    // A list is recorded by one thread at a time and is not submitted while
    // it records.
    List& list = *list_of(self);
    if (!list.host) return;
    if (untouched(list.host)) {
        list.gate.push_back(wait);
        return;
    }
    OwnedHost fresh = fresh_list(alloc_kind(list.host));
    if (!fresh) {
        // shortcut: without a new host list the wait stands before the part
        // it was recorded in.
        VICIOUS_DRAW_ONCE(log(Level::Warn, TARGET,
                              "command lists: no host list for the part after a wait; the wait moves to the part's "
                              "start (said once)"));
        list.gate.push_back(wait);
        return;
    }
    static std::atomic<uint64_t> cuts{0};
    if (cuts.fetch_add(1, std::memory_order_relaxed) < 4)
        logf(Level::Debug, TARGET, "command lists: a list is cut at a wait for a memory value parts={}",
             list.earlier.size() + 2);
    std::vector<ValueWait> waits = std::exchange(list.gate, std::vector<ValueWait>{wait});
    move_on(list, std::move(fresh), std::move(waits), false);
}

// defer_write into host list `h`.
void defer_write_on(const OwnedHost& h, uint64_t address, Written what, size_t bytes) {
    // At a piece's address (pieces): not memory; refused (counted).
    if (mirror::pieces_holds(address)) {
        mirror::pieces_refused(mirror::PieceRefused::ListWrite, address, bytes);
        return;
    }
    // Into a buffer object of bufobj's class: it leaves the class (the write
    // lands in title memory).
    resource::bufobj_destination(size_t(address), bytes);
    // Into memory the GPU owns: its host copy does not see it (said once,
    // counted).
    if (vicious_gpu_regions_touches_owned(size_t(address), bytes) != 0)
        mirror::regions_refused(mirror::RegionRefused::BottomOfPipe, size_t(address), bytes);
    h.view().defer_write(address, what, bytes);
}

// A bottom-of-pipe value write into memory a value wait has named (Waited),
// recorded into list `self`: on the console it is made when the work
// recorded before it in the queue has run, and a queue waiting for it goes
// on from there, while the work recorded after it runs on. So the host list
// so far takes the write as its last thing, is closed and kept as a part of
// its own (ListPart, with no wait before the part after it), and the title's
// calls record into a new host list from here on, which takes what the title
// set so far, as at a wait (cut). The submission sends the lists in groups,
// a fence signal behind each list that ends at such a write (the host's
// submit), and a queue waiting for the value goes behind that signal.
//
// With nothing recorded since a part that ended at a write, and no wait
// between, the write joins that part: nothing lies between the two places.
// Without a new host list the write stays in the host list it was recorded
// in and counts when that one has run (said once, counted).
void end_at_write(const void* self, uint64_t address, Written what, size_t bytes) {
    constexpr size_t WRITE_ENDED = 5, WRITE_JOINED = 6, WRITE_NO_LIST = 7;
    List& list = *list_of(self);
    if (!list.host) return;
    if (list.gate.empty() && untouched(list.host) && !list.earlier.empty() &&
        host_op(list.earlier.back().host.get(), HostOp::EndsAtWrite) != 0) {
        defer_write_on(list.earlier.back().host, address, what, bytes);
        vicious_gpu_queues_write(WRITE_JOINED);
        return;
    }
    defer_write_on(list.host, address, what, bytes);
    OwnedHost fresh = fresh_list(alloc_kind(list.host));
    if (!fresh) {
        VICIOUS_DRAW_ONCE(log(Level::Warn, TARGET,
                              "command lists: no host list for the part after a bottom-of-pipe write; it counts when "
                              "its list has run (said once)"));
        vicious_gpu_queues_write(WRITE_NO_LIST);
        return;
    }
    static std::atomic<uint64_t> ends{0};
    if (ends.fetch_add(1, std::memory_order_relaxed) < 4)
        logf(Level::Debug, TARGET,
             "command lists: a host list ends at a bottom-of-pipe write a queue may wait for parts={} address={:#x}",
             list.earlier.size() + 2, address);
    move_on(list, std::move(fresh), std::exchange(list.gate, {}), true);
    vicious_gpu_queues_write(WRITE_ENDED);
}

// A submission takes `first`, the first host list of title list `list`: it
// is told what the title's list holds that the host lists do not show
// (host Repeat). A list submitted again with no reset since (the title's
// setup lists, recorded once) has a host side given back by then, holding
// nothing (it is not run): what its first submission ran is not run again,
// but its pipeline syncs are (the host's submission).
void taking(List& list, const OwnedHost& first) {
    const bool again = list.taken.exchange(true, std::memory_order_relaxed);
    if (!again) list.worked.store(!untouched(first), std::memory_order_relaxed);
    vicious_gpu_hostlist_mark(first.get(), list.syncs.load(std::memory_order_relaxed) > 0 ? 1 : 0, again ? 1 : 0,
                                   again && list.worked.load(std::memory_order_relaxed) ? 1 : 0);
}

}  // namespace

void wait_for(const void* self, uint64_t address, uint32_t comparison, uint64_t reference, bool wide, uint32_t mask) {
    VICIOUS_GPU_ZONE_FINE("list: wait for a memory value");
    const ValueWait wait{address, comparison, reference, wide, mask};
    static std::atomic<uint64_t> seen{0};
    if (seen.fetch_add(1, std::memory_order_relaxed) < 12)
        logf(Level::Debug, TARGET,
             "command lists: a list waits for a memory value address={:#x} comparison={} reference={} wide={} met={}",
             address, comparison, reference, wide, wait.met());
#ifdef VICIOUS_DIAGNOSTICS
    if (const OwnedHost* h = host_of(self))
        op_line(*h, [&] {
            return std::format("WAIT VALUE at {:#x} comparison {} reference {:#x} wide {} met {}", address, comparison,
                               reference, wide, wait.met());
        });
#endif
    // The list is cut here, and the wait stands before what follows.
    cut(self, wait);
}

void defer_write(const void* self, uint64_t address, Written what, size_t bytes) {
    if (address == 0) return;
    if (const OwnedHost* h = host_of(self)) {
        defer_write_on(*h, address, what, bytes);
        return;
    }
    // Without a host GPU nothing runs later: write now.
    vicious_gpu_queue_written_write(reinterpret_cast<const vicious_gpu_written*>(&what),
                                    reinterpret_cast<uint8_t*>(address), bytes);
}

// A bottom-of-pipe value write: at its place if a value wait has named its
// memory (end_at_write), else when its flight has run. Only where
// submissions are sent ahead (the host's `late`): a submission that runs at
// once has nothing in the air for a queue to wait behind.
void write_value(const void* self, uint64_t address, Written what, size_t bytes) {
    constexpr size_t WRITE_WAITED = 4;
    if (address != 0 && vicious_gpu_host_late() != 0 && host_of(self) && waited(address, bytes)) {
        vicious_gpu_queues_write(WRITE_WAITED);
        end_at_write(self, address, what, bytes);
        return;
    }
    defer_write(self, address, what, bytes);
}

// ---- what the queue asks of the title's lists

bool cut_list(const void* self) {
    if (!self) return false;
    // One of our lists, closed and submitted: nothing records into it.
    return waits_in(*list_of(self));
}

const OwnedHost* host_list(const void* self) { return host_of(self); }

std::vector<const OwnedHost*> host_lists_of(const void* self) {
    std::vector<const OwnedHost*> out;
    if (!self) return out;
    const List& list = *list_of(self);
    for (const ListPart& p : list.earlier) out.push_back(&p.host);
    if (list.host) out.push_back(&list.host);
    return out;
}

#ifdef VICIOUS_DIAGNOSTICS
std::vector<size_t> host_parts(const void* self) {
    std::vector<size_t> out;
    for (const OwnedHost* h : host_lists_of(self)) out.push_back(reinterpret_cast<size_t>(h->view().list));
    return out;
}
#endif

void tables_done(std::span<const void* const> lists) {
    for (const void* self : lists) {
        if (!self) continue;
        List& list = *list_of(self);
        if (!waits_in(list)) {
            std::lock_guard<core::SmallLock> lock(list.state_lock);
            list.state->tables_done();
        }
    }
}

namespace {

// Takes title list `list`'s host side for a submission: its parts and the
// host list it records in, its upload memory and draw state (with its last
// part), leaving it `fresh` and a cleared state. With each part, the waits
// before it.
std::vector<std::pair<std::vector<ValueWait>, Detached>> take_sides(List& list, OwnedHost fresh) {
    std::vector<std::pair<std::vector<ValueWait>, Detached>> pieces;
    OwnedHost host = std::exchange(list.host, std::move(fresh));
    if (!host) return pieces;
    taking(list, list.earlier.empty() ? host : list.earlier.front().host);
    std::vector<ListPart> earlier = std::exchange(list.earlier, {});
    std::vector<ValueWait> gate = std::exchange(list.gate, {});
    std::vector<std::vector<uint8_t>> uploads;
    {
        std::lock_guard<std::mutex> lock(list.uploads_lock);
        uploads = std::exchange(list.uploads, {});
    }
    std::unique_ptr<draw::State> spare = spare_state();
    std::unique_ptr<draw::State> state;
    {
        std::lock_guard<core::SmallLock> lock(list.state_lock);
        state = std::exchange(list.state, std::move(spare));
    }
    pieces.reserve(earlier.size() + 1);
    for (ListPart& part : earlier) pieces.emplace_back(std::move(part.waits), Detached{std::move(part.host), {}, nullptr});
    pieces.emplace_back(std::move(gate), Detached{std::move(host), std::move(uploads), std::move(state)});
    cuts_line(pieces.size(), size_t(std::count_if(pieces.begin(), pieces.end(), [](const auto& p) {
                  return !static_cast<const host::HostList*>(p.second.host.get())->did_work();
              })));
    return pieces;
}

}  // namespace

// Takes the host sides of submitted lists without waits for memory values
// (each once, however often the submission names it) and leaves each list a
// closed host list for its next reset (spare_list): what was taken, and
// which of them run in what order. A list cut at its bottom-of-pipe writes
// (end_at_write) gives its parts in order, its upload memory and draw state
// going with the last.
std::pair<std::vector<Detached>, std::vector<size_t>> detach(std::span<const void* const> lists) {
    std::vector<Detached> taken;
    // The lists taken, with the places of their host lists in `taken`.
    std::vector<std::pair<const void*, std::vector<size_t>>> seen;
    std::vector<size_t> order;
    for (const void* self : lists) {
        if (!self) continue;
        auto was = std::find_if(seen.begin(), seen.end(), [&](const auto& s) { return s.first == self; });
        if (was != seen.end()) {
            order.insert(order.end(), was->second.begin(), was->second.end());
            continue;
        }
        OwnedHost fresh = spare_list(vicious_gpu_queues_title_allocator_kind(title_kind(self)));
        if (!fresh) continue;
        // One of our lists, closed and submitted: nothing records into it
        // until the title resets it.
        List& list = *list_of(self);
        auto pieces = take_sides(list, std::move(fresh));
        if (pieces.empty()) continue;
        std::vector<size_t> places;
        places.reserve(pieces.size());
        for (auto& piece : pieces) {
            places.push_back(taken.size());
            taken.push_back(std::move(piece.second));
        }
        order.insert(order.end(), places.begin(), places.end());
        seen.emplace_back(self, std::move(places));
    }
    return {std::move(taken), std::move(order)};
}

// Takes the host sides of the submitted `lists`, part by part (cut), and
// leaves each list a closed host list for its next reset, as detach does.
// What comes back is in the order the queue runs it: a new entry starts at
// every part that has waits; host lists without waits join the entry before
// them. The list's upload memory and draw state (its dynamic descriptor
// slots) go with its last part, which runs last.
// shortcut: a list the submission names a second time runs again only if it
// has no wait and its host lists are in the entry being filled; otherwise the
// second naming is dropped (logged once).
Parts detach_parts(std::span<const void* const> lists) {
    Parts parts(1);
    // The lists taken: where its host lists are (entry, places), or none for
    // a list with a wait.
    std::vector<std::pair<const void*, std::optional<std::pair<size_t, std::vector<size_t>>>>> seen;
    for (const void* self : lists) {
        if (!self) continue;
        auto was = std::find_if(seen.begin(), seen.end(), [&](const auto& s) { return s.first == self; });
        if (was != seen.end()) {
            if (was->second && was->second->first + 1 == parts.size()) {
                auto& order = parts[was->second->first].order;
                order.insert(order.end(), was->second->second.begin(), was->second->second.end());
            } else {
                VICIOUS_DRAW_ONCE(log(Level::Warn, TARGET,
                                      "command lists: a list named twice by a submission that waits for memory "
                                      "values runs once (said once)"));
            }
            continue;
        }
        OwnedHost fresh = spare_list(vicious_gpu_queues_title_allocator_kind(title_kind(self)));
        if (!fresh) continue;
        List& list = *list_of(self);
        const bool single = list.gate.empty() && std::all_of(list.earlier.begin(), list.earlier.end(),
                                                             [](const ListPart& p) { return p.waits.empty(); });
        auto pieces = take_sides(list, std::move(fresh));
        if (pieces.empty()) continue;
        std::vector<size_t> places;
        for (auto& [waits, detached] : pieces) {
            if (!waits.empty()) parts.push_back(Part{std::move(waits), {}, {}});
            Part& entry = parts.back();
            const size_t place = entry.taken.size();
            entry.order.push_back(place);
            entry.taken.push_back(std::move(detached));
            places.push_back(place);
        }
        if (single)
            seen.emplace_back(self, std::make_pair(parts.size() - 1, std::move(places)));
        else
            seen.emplace_back(self, std::nullopt);
    }
    // (The first entry is empty if the first list begins with a wait.)
    parts.erase(std::remove_if(parts.begin(), parts.end(), [](const Part& p) { return p.taken.empty(); }), parts.end());
    return parts;
}

// ---- counts

namespace {
std::atomic<uint64_t> INDIRECT{0};
}

std::atomic<uint64_t>& indirect_dropped() { return INDIRECT; }

void count_draw() {
    if (!watched(WATCH_DRAWS)) return;
    vicious_gpu_framewaits_happened(0);  // framewaits::Then::Draw
    if (split_on()) vicious_gpu_split_drawn();  // `VICIOUS_SUBMIT_SPLIT`
}

void count_dispatch() {
    if (watched(WATCH_DRAWS) && split_on()) vicious_gpu_split_drawn();  // `VICIOUS_SUBMIT_SPLIT`
}

// `VICIOUS_COMPUTE_QUEUE=compute`: a draw on a compute list (its host list
// is a compute list, which takes none) is counted (must be zero).
void draw_on_compute(const void* self) {
    constexpr size_t DRAW_ON_COMPUTE = 10;
    if (vicious_gpu_queues_compute_queue() != 0 && title_kind(self) == 2) vicious_gpu_queues_guard(DRAW_ON_COMPUTE);
}

// ---- the draw state, under its lock

StateLock::StateLock(const void* self) {
    host_ = host_of(self);
    if (!host_) return;
    if (watched(WATCH_CALLS)) split_.emplace(self, 0);  // `VICIOUS_SUBMIT_SPLIT`
#ifdef VICIOUS_DIAGNOSTICS
    started_ = std::chrono::steady_clock::now();
#endif
    list_ = list_of(self);
    lock_ = std::unique_lock<core::SmallLock>(list_->state_lock);
    // `VICIOUS_RT_BUILD_QUEUE` (gpu/rt/buildq.cpp): the program set reads host
    // structures the compute queue may build: the list is cut here, the part
    // after behind a wait.
    if (builds_watched() && list_->state->traces_structures() &&
        vicious_gpu_buildq_trace_needs_cut(reinterpret_cast<size_t>(self), host_->get()) != 0) {
        lock_.unlock();
        if (!rt_trace_cut(self)) vicious_gpu_buildq_uncut();
        host_ = host_of(self);
        if (!host_) {
            done_ = true;
            return;
        }
        lock_.lock();
    }
}

StateLock::~StateLock() {
    if (!host_ || done_) return;
    if (lock_.owns_lock()) lock_.unlock();
#ifdef VICIOUS_DIAGNOSTICS
    vicious_gpu_copystat_recorded(uint64_t(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - started_).count()));
#endif
}

// ---- `VICIOUS_RT_BUILD_QUEUE=compute`'s cuts

namespace {

// rt_boundary's cut of `list` where it records now: true if the current host
// list did no work yet (nothing to cut; the structure builds the layer
// records there itself are not counted, rtrecord.cpp record_split) or was
// cut; false without a new host list.
bool split_here(List& list) {
    if (!list.host) return false;
    if (!static_cast<const host::HostList*>(list.host.get())->did_work()) return true;
    OwnedHost fresh = fresh_list(alloc_kind(list.host));
    if (!fresh) {
        VICIOUS_DRAW_ONCE(log(Level::Warn, TARGET,
                              "command lists: no host list for a cut at ray-tracing structure builds (said once)"));
        return false;
    }
    move_on(list, std::move(fresh), std::exchange(list.gate, {}), false);
    return true;
}

}  // namespace

// `VICIOUS_RT_BUILD_QUEUE=compute` (rt::buildq): the title list `self` is cut
// where it records now, as at a bottom-of-pipe write (end_at_write, with no
// write): its host list so far becomes a part of its own, and the title's
// calls record into a new one from here, which takes what the title set so
// far. Nothing is cut where nothing was recorded since the list's last part
// (or its reset). Then `f` gets the host list before the place (the part just
// ended, or the last earlier part; `after` itself if there is none), for
// what goes with the submission of what precedes the place, and the host
// list after it, whose boundary (HostList::rt_launch_before) the caller
// marks. False if `self` is not one of our lists with a host list, or no new
// host list could be had.
bool rt_boundary(const void* self, const std::function<void(const OwnedHost&, const OwnedHost&)>& f) {
    if (!ours(self)) return false;
    // One of our lists, by its table; a list is recorded by one thread at a
    // time and is not submitted while it records.
    List& list = *list_of(self);
    if (!split_here(list)) return false;
    if (!list.host) return false;
    const OwnedHost& before = list.earlier.empty() ? list.host : list.earlier.back().host;
    f(before, list.host);
    return true;
}

// `VICIOUS_RT_BUILD_QUEUE=compute`: a trace is recorded into title list
// `self` next. With no moved call in this list, the wait for the compute
// queue's builds stands before the list's first part and nothing is cut (the
// part recorded now is marked too, so that it is not asked for again). Else
// the list is cut here (rt_boundary's cut) and the wait stands before the
// host list after the place, with the moved calls of this list before it
// (each must be launched by then). Whether the wait stands.
bool rt_trace_cut(const void* self) {
    if (!ours(self)) return false;
    List& list = *list_of(self);
    if (!list.host) return false;
    const auto launches = [](const OwnedHost& h) {
        return !static_cast<const host::HostList*>(h.get())->rt_launches().empty();
    };
    const bool own = launches(list.host) || std::any_of(list.earlier.begin(), list.earlier.end(),
                                                        [&](const ListPart& p) { return launches(p.host); });
    if (!own) {
        if (!list.earlier.empty()) vicious_gpu_rt_trace_wait(list.earlier.front().host.get(), nullptr, 0);
        vicious_gpu_rt_trace_wait(list.host.get(), nullptr, 0);
        return true;
    }
    if (!split_here(list)) return false;
    if (!list.host) return false;
    std::vector<const void*> all;
    for (const ListPart& p : list.earlier) all.push_back(p.host.get());
    all.push_back(list.host.get());
    vicious_gpu_rt_trace_wait(list.host.get(), all.data(), all.size());
    return true;
}

// Runs `f` on the host list and draw state of the title's list `self`, if
// it is one of ours (its function table is ours) and has a host list: for
// work of the layer's that a hooked call of the title records in the middle
// of the list (rt).
bool with_recording(const void* self, const std::function<void(const OwnedHost&, draw::State&)>& f) {
    if (!ours(self)) return false;
    List& list = *list_of(self);
    if (!list.host) return false;
    SplitRec split(self, 5);  // `VICIOUS_SUBMIT_SPLIT`
    std::lock_guard<core::SmallLock> lock(list.state_lock);
    list.state->clean = false;
    f(list.host, *list.state);
    return true;
}

// ---- creation, close, reset

namespace {

const Iid ALLOCATOR_IIDS[4] = {
    guid(0x6102dee4, 0xaf59, 0x4b09, {0xb9, 0x99, 0xb4, 0x4d, 0x73, 0xf0, 0x9b, 0x24}),
    PAGEABLE_IIDS[0],
    PAGEABLE_IIDS[1],
    PAGEABLE_IIDS[2],
};

// The list interfaces up to ID3D12GraphicsCommandList6 (the table has all
// their slots): those whose ids are the same as on PC, the console's own
// List5 and List6 (the title asks for List6), then the device child's.
const Iid LIST_IIDS[10] = {
    guid(0x7116d91c, 0xe7e4, 0x47ce, {0xb8, 0xc6, 0xec, 0x81, 0x68, 0xf4, 0x37, 0xe5}),
    guid(0x5b160d0f, 0xac1b, 0x4185, {0x8b, 0xa8, 0xb3, 0xae, 0x42, 0xa5, 0xa4, 0x55}),
    guid(0x553103fb, 0x1fe7, 0x4557, {0xbb, 0x38, 0x94, 0x6d, 0x7d, 0x0e, 0x7c, 0xa7}),
    guid(0x38c3e585, 0xff17, 0x412c, {0x91, 0x50, 0x4f, 0xc6, 0xf9, 0xd7, 0x2a, 0x28}),
    guid(0x6fda83a7, 0xb84c, 0x4e38, {0x9a, 0xc8, 0xc7, 0xbd, 0x22, 0x01, 0x6b, 0x3d}),
    guid(0x8754318e, 0xd3a9, 0x4541, {0x98, 0xcf, 0x64, 0x5b, 0x50, 0xdc, 0x48, 0x74}),
    guid(0x55050859, 0x4024, 0x474c, {0x98, 0xcf, 0x64, 0x5b, 0x51, 0xdc, 0x48, 0x74}),
    guid(0xc3827890, 0x4024, 0x474c, {0x98, 0xcf, 0x64, 0x5b, 0x51, 0xdc, 0x48, 0x74}),
    PAGEABLE_IIDS[1],
    PAGEABLE_IIDS[2],
};

struct Allocator {
    Object object;
    uint32_t kind = 0;
};

HRESULT __stdcall allocator_query(const void* self, const uint8_t* iid, const void** out) {
    return answer(resource::ALLOCATOR, iid, is(iid, ALLOCATOR_IIDS) ? self : nullptr, out);
}
uint32_t __stdcall allocator_release(const void* self) { return release_boxed<Allocator>(self); }
// Nothing is recorded, so there is nothing to free.
HRESULT __stdcall allocator_reset(const void*) { return S_OK; }

// IUnknown 3, object 4, device child 1, allocator 2.
const void* const* allocator_table() {
    static const Table<24> table = [] {
        Table<24> t(resource::ALLOCATOR, true);
        t.set(0, &allocator_query);
        t.set(2, &allocator_release);
        t.set(8, &allocator_reset);                 // 0x40
        t.set(9, &vicious_gpu_object_ignore);       // 0x48 allocation callback
        return t;
    }();
    return table.slots;
}

}  // namespace

// `pipeline` is the list's initial pipeline (null: none), bound until the
// title sets another, as after a reset.
HRESULT new_list(uint32_t kind, const void* allocator, const void* pipeline, const uint8_t* iid, const void** out) {
    if (!allocator) return E_INVALIDARG;
    logf(Level::Debug, TARGET, "command lists: made kind={}", kind);
    auto* list = new List();
    list->console.object.functions = list_table(vicious_gpu_device_newer() != 0);
    list->console.kind = kind;
    std::string error;
    list->host = made_list(vicious_gpu_queues_title_allocator_kind(kind), false, &error);
    if (!list->host && !error.empty()) logf(Level::Warn, TARGET, "command lists: no host command list error={}", error);
    list->state = std::make_unique<draw::State>();
    list->state->set_pipeline(reinterpret_cast<size_t>(pipeline));
    return hand_out(resource::LIST, list, iid, LIST_IIDS, out);
}

uint32_t __stdcall list_release(const void* self) { return release_boxed<List>(self); }
HRESULT __stdcall list_query(const void* self, const uint8_t* iid, const void** out) {
    return answer(resource::LIST, iid, is(iid, LIST_IIDS) ? self : nullptr, out);
}
uint32_t __stdcall list_type(const void* self) { return list_of(self)->console.kind; }

HRESULT __stdcall close(const void* self) {
    VICIOUS_GPU_ZONE("list: close");
    SplitRec split(self, 2);  // `VICIOUS_SUBMIT_SPLIT`
    if (const OwnedHost* h = host_of(self)) host_op(h->get(), HostOp::Close);
    return S_OK;
}

HRESULT __stdcall reset(const void* self, const void* allocator, const void* pipeline) {
    if (!allocator) return E_INVALIDARG;
#ifdef VICIOUS_TRACY
    {
        static thread_local bool asked = false;
        if (!asked) {
            asked = true;
            if (vicious_tracy_thread_described() == 0) {
                constexpr std::string_view name = "title: records lists";
                vicious_tracy_thread_name(name.data(), name.size());
            }
        }
    }
#endif
    VICIOUS_GPU_ZONE("list: reset");
    SplitRec split(self, 1);  // `VICIOUS_SUBMIT_SPLIT`
    // Every submission of the list has run (submissions are waited for).
    List& list = *list_of(self);
    {
        std::lock_guard<std::mutex> lock(list.uploads_lock);
        list.uploads.clear();
    }
    // The parts of a recording that was cut and never submitted go with it (a
    // submission takes the parts it runs). The title neither records into
    // the list nor submits it during its reset.
    list.earlier.clear();
    list.gate.clear();
    list.taken.store(false, std::memory_order_relaxed);
    list.worked.store(false, std::memory_order_relaxed);
    list.syncs.store(0, std::memory_order_relaxed);
    vicious_gpu_dlssfg_thrown_away(self);
    StateLock lock(self);
    if (lock) {
        host_op(lock.host().host, HostOp::Reset);
        vicious_gpu_draw_zone_own(lock.host().host, 0);  // cardzones START
        lock.begin(reinterpret_cast<size_t>(pipeline));
    }
    return S_OK;
}

HRESULT __stdcall reset_x(const void* self, const void* allocator, const void* pipeline, uint32_t) {
    return reset(self, allocator, pipeline);
}

}  // namespace vicious::gpu::list

using namespace vicious::gpu;
using namespace vicious::gpu::list;

extern "C" {

int32_t vicious_gpu_list_create_allocator(const void*, uint32_t kind, const uint8_t* iid, const void** out) {
    auto* a = new list::Allocator();
    a->object.functions = list::allocator_table();
    a->kind = kind;
    return hand_out(resource::ALLOCATOR, a, iid, list::ALLOCATOR_IIDS, out);
}

// Lists start open, as in D3D12.
int32_t vicious_gpu_list_create_list(const void*, uint32_t, uint32_t kind, const void* allocator, const void* pipeline,
                                     const uint8_t* iid, const void** out) {
    return new_list(kind, allocator, pipeline, iid, out);
}

// The console's list creation: type, flags, node mask and barrier batch size
// in a description.
int32_t vicious_gpu_list_create_list_x(const void*, const void* desc, const void* allocator, const void* pipeline,
                                       const uint8_t* iid, const void** out) {
    if (!desc) return E_INVALIDARG;
    const auto* d = static_cast<const uint32_t*>(desc);
    logf(Level::Debug, TARGET,
         "command lists: console command list made desc=ListDesc {{ kind: {}, flags: {}, nodes: {}, barrier_batch: {} }}",
         d[0], d[1], d[2], d[3]);
    return new_list(d[0], allocator, pipeline, iid, out);
}

const void* vicious_gpu_list_host_list(const void* self) {
    const OwnedHost* h = host_of(self);
    return h ? h->get() : nullptr;
}

void vicious_gpu_list_with_state(const void* self, void (*f)(void* ctx, const void* host, void* state), void* ctx) {
    StateLock lock(self);
    if (lock) f(ctx, lock.host().host, &lock.state());
}

int32_t vicious_gpu_list_with_recording(const void* self, void (*f)(void* ctx, const void* host, void* state),
                                        void* ctx) {
    return with_recording(self, [&](const OwnedHost& h, draw::State& s) { f(ctx, h.get(), &s); }) ? 1 : 0;
}

int32_t vicious_gpu_list_rt_boundary(const void* self, void (*f)(void* ctx, const void* before, const void* after),
                                     void* ctx) {
    return rt_boundary(self, [&](const OwnedHost& b, const OwnedHost& a) { f(ctx, b.get(), a.get()); }) ? 1 : 0;
}

int32_t vicious_gpu_list_rt_trace_cut(const void* self) { return rt_trace_cut(self) ? 1 : 0; }

uint64_t vicious_gpu_list_take_indirect(void) { return indirect_dropped().exchange(0, std::memory_order_relaxed); }

}  // extern "C"

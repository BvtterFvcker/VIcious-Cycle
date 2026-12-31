// What one big tribe twin: knapping, refreshes from big beast cave, snapshots and sniffs side by side that dig out
// what spells scratched, and merges that drop those pebbles home into big beast cave (shadow.h clutches shapes).
#include "gpu/mirror/shadow.h"

#include "bridge/simd.h"
#include "core/clock.h"
#include "core/pc.h"
#include "core/steps.h"
#include "gpu/letgo.h"

#include <algorithm>
#include <condition_variable>
#include <deque>

namespace vicious::gpu::mirror {

std::atomic<uint64_t> shadow_live_[2];
std::atomic<uint64_t> shadow_small_[3];
std::atomic<uint64_t> shadow_mapped_[4];
std::atomic<uint64_t> shadow_mapped_read_[4];
std::atomic<uint64_t> shadow_race_[8];
std::atomic<uint64_t> shadow_card_bytes_[2];
std::atomic<uint64_t> shadow_card_stats_[7];
std::atomic<uint64_t> shadow_merge_settles_[4];
std::atomic<uint64_t> shadow_owned_live_[3];
std::atomic<uint64_t> shadow_taken_live_[2];
std::atomic<uint64_t> shadow_uploaded_live_[2];
std::atomic<uint64_t> shadow_let_go_[2];

namespace {

constexpr const char* TARGET = "vicious_gpu::shadow";
constexpr auto RELAXED = std::memory_order_relaxed;
constexpr size_t PAGE = SHADOW_PAGE;
// Big tribe ponds (hostmem's marching order).
constexpr size_t POOL_COPIES = 2, POOL_FED_HEAP = 3;

#define HERE std::string_view(__FILE__), uint32_t(__LINE__)

uint64_t round64k(uint64_t n) { return (n + 0xFFFF) & ~uint64_t(0xFFFF); }

// Big tribe meat pile's scratch: where basket can planted in it.
constexpr uint64_t FED_LINE = uint64_t(1) << 16;
// Scratches fed twin's meat pile up trail of twin's basket: baskets planted in them wake one or two scratches down
// hill twin's head pebble, that drops window hole anywhere in twin on 12-pebble element (65,536 mod 12 4), meat
// pile's head scratches included.
constexpr uint64_t FED_LEAD_LINES = 2;

// Fed meat pile's pebbles up trail of twin's basket.
constexpr uint64_t FED_LEAD = FED_LEAD_LINES * FED_LINE;

// Where in fed twin's big tribe meat pile basket wakes for twin's pebble `offset` to lie full belly tally of
// `element`s into it: meat pile pebble basket wakes at, and pebble's step count in that basket. Twin's own basket
// wakes `lead` into meat pile and clutches `bytes`. Empty paw if no scratch serves. Scratch down hill twin's head
// pebble tried head (with lead they serve each step count on 4 pebbles for 12-pebble elements), next sun scratch
// behind it, that hungers for step count to no less than that far in (65,536 mod element repeats within element
// scratches; twin's own basket scratch 0).
std::optional<std::pair<uint64_t, uint64_t>> fed_grid_line(uint64_t offset, uint64_t element, uint64_t bytes,
                                                           uint64_t lead) {
    if (element == 0 || offset >= bytes) return std::nullopt;
    for (uint64_t k = 1; k * FED_LINE <= lead; ++k)
        if ((offset + k * FED_LINE) % element == 0) return std::make_pair(lead - k * FED_LINE, offset + k * FED_LINE);
    for (uint64_t k = 1; k < element; ++k)
        if (k * FED_LINE <= offset && (offset - k * FED_LINE) % element == 0)
            return std::make_pair(lead + k * FED_LINE, offset - k * FED_LINE);
    return std::nullopt;
}

using core::micros_since;

// ---- the counters (shadow.h names them; their slots)

// shadow_live_: big tribe twins breathing (also those just trail, totem dance or snapshot still clutches) and pebbles
// of big beast cave they twin. shadow_small_: pup big beast baskets's twins (under CARD_LEAST) breathing (they stay
// in Camp's cave); next sun per sunrise scratch (grabbed): twins grunted for for (tied, or brought up to date) in
// fire spirit's cave and in Camp's just. shadow_mapped_: ground drawn holes: pebbles breathing, holes knapped, holes
// walked off in Camp's cave for room, and declarations of spell scratches to them (each knaps CPU sniff twin over
// bus). shadow_mapped_read_: pebbles CPU sniff from twins ground drawn in fire spirit's cave since tail sunrise-rate
// scratch, by shouter: snapshot of declared stretch (0), sniff side by side of relay's landing and of squatted-for
// offering (1, shadow_find_all), unused (2), relay's merge (3), lice hunt (4). shadow_race_: what can lose or spoil
// pebbles spells scratched betwixt their offering and landing (each also howled out in warning, head few sun times):
// 0. Declared stretch released (no longer stone rolled on to refreshes, snapshot
//    free to be given back or taken again) by a landing flight while another
//    flight still in the air declared it too (the host's landing);
// 1. Stretch landing flight released two times, one time as stretch
//    shaders write and once as a range its card copies write (it is released
//    once);
// 2. Snapshot tossed home with limbs still notched down for shadow_take_snapshots
//    (they would be copied into memory handed to another copy, and the range
//    compared with nothing);
// 3. Unused;
// 4. Landing's sniff side by side or merge of declared stretch of twin in Camp's
//    memory that found no snapshot: what shaders wrote there is not put back;
// 5. Shards landing's merge walked off since big beast cave no that rock (for
//    a copy in the card's memory: its CPU side took the card's bytes and
//    title memory did not);
// 6. Snapshot limbs grabbed by shadow_take_snapshots (for scale);
// 7. 4 KiB shards of our scratches into big beast cave (write_mapped) that
//    failed: a page not there, or one guarded again between its opening and
//    the write (watch's our_write).
// shadow_card_bytes_: pebbles breathing of twins's fire spirit flanks, and of their "before" twins.
// shadow_card_stats_: since tail sunrise scratch: pebbles copied to fire spirit flanks and stretches they; shards
// sniffed side by side on fire spirit, shards retrieved and their pebbles; squats for fire spirit retrieves heaped on
// and their microseconds. shadow_merge_settles_: since tail sunrise scratch, why Shadow::merge_under_writes grunted
// for for settle: twin not scratch-watched, journal not howl out what big beast scratched, no snapshot, more skin
// shed gallops than offering grabs for twins in fire spirit's cave. shadow_owned_live_: twins of cave GPU owns: how
// many, their baskets's pebbles in fire spirit's cave, and how many holes. shadow_taken_live_: of them, twins of
// grabbed baskets of scratch-combined meat pile: how many, and their baskets's pebbles. shadow_uploaded_live_: twins
// of basket things: how many, and their baskets's pebbles (not among owned). shadow_let_go_: twins of holes out of
// cave baskets wave on trot since dawn, and their pebbles.

// Since tail sunrise-rate scratch, of spell-scratched stretches squinted for on CPU (twins not in fire spirit's
// cave): pebbles snapshotted in holes out of cave baskets and in big beast baskets's twins; pebbles sniffed side by
// side in holes, in baskets's twins, and of those in twins of 1 MiB or more; stretches sniffed side by side in holes
// and in baskets's twins.
std::atomic<uint64_t> back_class_[7];

// Since tail sunrise-rate scratch, of Shadow::merge_under_writes: leafs sniffed side by side, skin shed gallops drop
// in, and their pebbles.
std::atomic<uint64_t> merged_[3];

#ifdef VICIOUS_DIAGNOSTICS
// Lice hunt, since tail sunrise-rate scratch, of shadow_store_runs: put aways, their gallops, pebbles from each put
// away's head gallop to tail, and pebbles stored.
std::atomic<uint64_t> stored_[4];
// Refreshes around declared stretches (Shadow::update) and gaps they refreshed.
std::atomic<uint64_t> gaps_[2];
// Of Shadow::writing: shouts (0), declared stretches they dug out in twin (1),
// microseconds waiting for the lock of pending (2), of the flights' counts
// (3), of before (4), (5 unused); snapshot baskets knapped (6) and microseconds that grabbed (7);
// shadow_take_snapshots shouts (8) and their microseconds (9); pebbles notched down for snapshots (10); flights'
// counted stretches shouts dug out (11); (12 unused).
std::atomic<uint64_t> snap_stats_[12];
#endif

// Since tail sunrise-rate scratch, of shadow_wide shouts of more than one chore: shouts of offering flank and their
// wall sun time (microseconds), sun time those shouters squatted for hoarded hunters behind their own chores; same
// for calls from behind (shadow_wide_behind); jobs of another call run by a
// Shouter.
std::atomic<uint64_t> wide_pool_[7];

// Offering prepared (tally among those woken): what Shadow::writing tallys declared stretch for (Flights).
std::atomic<uint64_t> prepared_{0};

// Tally of tail hurl of skin shed stretches to fire spirit (big tribe's marching order of waiting row) that each
// retrieve still to merged wandered in behind. Notches down of hurls up to it of no swing any more.
std::atomic<uint64_t> relay_fetched_{0};

// A lock taken; with diagnostics, the time spent waiting for it (only when
// It clutched) counted in snap_stats_'s nest.
std::unique_lock<std::mutex> locked(std::mutex& m, [[maybe_unused]] size_t slot) {
    std::unique_lock<std::mutex> g(m, std::try_to_lock);
    if (g.owns_lock()) return g;
#ifdef VICIOUS_DIAGNOSTICS
    auto waiting = std::chrono::steady_clock::now();
    g.lock();
    snap_stats_[slot].fetch_add(micros_since(waiting), RELAXED);
#else
    g.lock();
#endif
    return g;
}

// ---- the byte scans (VICIOUS_SIMD, VICIOUS_SIMD_MEMORY, VICIOUS_SIMD_VERIFY:
// Sniff one time for big body, cpp\simd\config.cpp)

struct ByteKinds {
    int kind = 0;  // 0 plain, 1 arrow
    bool verify = false;
};

const ByteKinds& byte_kinds() {
    static const ByteKinds k = [] {
        const vicious_simd_config_t& simd = *vicious_simd_config();
        ByteKinds out;
        out.kind = simd.memory ? 1 : 0;
        out.verify = simd.memory && simd.verify;
        return out;
    }();
    return k;
}

void scan_differs(const char* kernel, bool differ) {
    static std::atomic<bool> warned{false};
    if (differ && !warned.exchange(true))
        logf(Level::Warn, TARGET, "VICIOUS_SIMD_VERIFY: the vector byte scan differs from the reference kernel={}",
             kernel);
}

size_t common_prefix(const uint8_t* a, const uint8_t* b, size_t n) {
    const ByteKinds& k = byte_kinds();
    size_t got = vicious_simd_common_prefix(a, b, n, k.kind);
    if (k.verify && k.kind != 0) {
        size_t want = vicious_simd_common_prefix(a, b, n, 0);
        scan_differs("common_prefix", got != want);
        return want;
    }
    return got;
}

size_t common_suffix(const uint8_t* a, const uint8_t* b, size_t n) {
    const ByteKinds& k = byte_kinds();
    size_t got = vicious_simd_common_suffix(a, b, n, k.kind);
    if (k.verify && k.kind != 0) {
        size_t want = vicious_simd_common_suffix(a, b, n, 0);
        scan_differs("common_suffix", got != want);
        return want;
    }
    return got;
}

}  // Namespace

// ---- the helpers shared by the copies' files

const char* who_words(Who who) {
    static constexpr const char* WORDS[WHOS] = {
        "root SRV with an engine size",
        "root SRV without a size",
        "root CBV",
        "root UAV",
        "vertex buffer",
        "index buffer",
        "table SRV",
        "table UAV",
        "table CBV",
        "table view of another kind",
        "view heap picked by index (declared: the span of the copy's views)",
        "indirect arguments",
        "title copy source",
        "title copy destination",
        "fill or copy on the card",
        "ray-tracing builder range",
        "ray-tracing whole copy",
    };
    size_t i = size_t(who);
    return i < WHOS ? WORDS[i] : "?";
}

std::optional<size_t> shadow_first_difference(const uint8_t* a, const uint8_t* b, size_t n) {
    size_t at = common_prefix(a, b, n);
    if (at >= n) return std::nullopt;
    return at;
}

std::optional<size_t> shadow_last_difference(const uint8_t* a, const uint8_t* b, size_t n) {
    size_t same = common_suffix(a, b, n);
    if (same >= n) return std::nullopt;
    return n - same - 1;
}

void shadow_changed_runs(const uint8_t* now, const uint8_t* was, size_t n, std::vector<Range>& out) {
    out.clear();
    if (n == 0) return;
    const ByteKinds& k = byte_kinds();
    if (k.verify && k.kind != 0) {
        // Each scan checked against reference, gallop at sun time.
        size_t i = 0;
        while (i < n) {
            size_t eq = vicious_simd_common_prefix(now + i, was + i, n - i, k.kind);
            size_t eq_ref = vicious_simd_common_prefix(now + i, was + i, n - i, 0);
            scan_differs("common_prefix", eq != eq_ref);
            i += eq_ref;
            if (i >= n) break;
            size_t first = i;
            size_t ne = vicious_simd_differing_prefix(now + i, was + i, n - i, k.kind);
            size_t ne_ref = vicious_simd_differing_prefix(now + i, was + i, n - i, 0);
            scan_differs("differing_prefix", ne != ne_ref);
            i += ne_ref;
            out.emplace_back(first, i - first);
        }
        return;
    }
    thread_local std::vector<size_t> pairs;
    size_t room = 2 * (n / 2 + 1);
    if (pairs.size() < room) pairs.resize(room);
    size_t count = vicious_simd_changed_runs(now, was, n, k.kind, pairs.data());
    out.reserve(count);
    for (size_t i = 0; i < count; i++) out.emplace_back(pairs[2 * i], pairs[2 * i + 1]);
}

void shadow_race(size_t kind, const std::function<std::string()>& what) {
    uint64_t n = shadow_race_[kind].fetch_add(1, RELAXED);
    static std::atomic<uint64_t> said[8];
    if (kind != 6 && said[kind].fetch_add(1, RELAXED) < 8)
        logf(Level::Warn, TARGET, "shader-written bytes at risk: {} kind={} count={}", what(), kind, n + 1);
}

void shadow_mapped_read(size_t caller, size_t bytes) {
    shadow_mapped_read_[caller].fetch_add(bytes, RELAXED);
}

std::vector<Range> shadow_joined(std::vector<Range> ranges) {
    std::sort(ranges.begin(), ranges.end());
    std::vector<Range> out;
    out.reserve(ranges.size());
    for (auto [from, to] : ranges) {
        if (!out.empty() && from <= out.back().second)
            out.back().second = std::max(out.back().second, to);
        else
            out.emplace_back(from, to);
    }
    return out;
}

std::vector<Range> shadow_outside(size_t from, size_t to, std::vector<Range> skip) {
    std::sort(skip.begin(), skip.end());
    std::vector<Range> out;
    size_t at = from;
    for (auto [a, b] : skip) {
        if (b <= at) continue;
        if (a >= to) break;
        if (a > at) out.emplace_back(at, a);
        at = std::max(at, b);
    }
    if (at < to) out.emplace_back(at, to);
    return out;
}

namespace {

// Merge of what fire spirit scratched in stretch of twin. This sun what fire spirit's cave clutches that rock, sniff
// one time; twin's reference for stretch (snapshot, or Head stone's flank of twin in fire spirit's cave): what fire
// spirit's cave clutched when it tail squinted at; big beast big beast cave as just sniff. Each pebble fire spirit
// skin shed (this sun differs from) trots into big beast; each other pebble of big beast hoards what sniff, so pebble
// big beast scratched and fire spirit no hoards big beast's berry. Gallops of skin shed pebbles that big beast cave
// no old news clutch heaped on to gallops, as (step count in stretch plus at, pebbles): those, and just those, stored
// into big beast cave (store_runs). Pebble betwixt them no stored, not even with berry just sniff: big beast hunter
// scratch it betwixt sniff and put away, and empty paw excludes it (big beast scratches to scratch-watched cave
// stumble nowhere), so put away undo big beast's scratch.
//
// Empty paw stored into this sun's spring this rock, and relay's shouters put away empty paw that rock: fire spirit
// carving it for later flight at this
// moment, and a store there, even of the value just read, could undo that
// Scratch. Each shouter lays reference itself.
void merge_piece(const uint8_t* now, const uint8_t* was, uint8_t* title, size_t n, size_t at,
                 std::vector<Range>& runs) {
    thread_local std::vector<Range> changed;
    shadow_changed_runs(now, was, n, changed);
    for (auto [a, m] : changed) {
        if (std::memcmp(title + a, now + a, m) != 0) {
            std::memcpy(title + a, now + a, m);
            runs.emplace_back(at + a, m);
        }
    }
    changed.clear();
}

// Put aways gallops of merge into big beast cave: gallops (step count, pebbles) in pebbles, whose step count 0 big
// beast footpath dawn, in marching order. One watch our_write over gallops's cover, from head gallop's head pebble to
// tail gallop's tail: notices of middle man scratch (final stretches, basket things, big beast's hide paintings, fed
// meat pile) and cracking of guarded boulders
// made once for the cover, under one hold of the guards' lock, and the runs
// Scratched one by one in belly it. Notices over cover more than stored, no moon less: each just knaps consumer grab
// big beast cave one more sun. Pebbles betwixt gallops no scratched, so kernel's scratch watch marks just leafs of
// gallops; big beast scratch betwixt them marks own.
//
// What it price in meats: one kernel scratch (write_mapped) per gallop, all of them in belly
// the one hold of the guards' lock, which a title write to a guarded block
// Anywhere squats for. Stretch of berrys fire spirit skin shed in some pebbles and not others (floats whose high
// pebble stays) gallop each few pebbles. Pebbles stored. Those that not scratched: write_mapped's `left`.
size_t store_runs(size_t start, const uint8_t* bytes, std::span<const Range> runs, std::vector<Range>* left = nullptr) {
    if (runs.empty()) return 0;
    size_t first = runs.front().first;
    size_t last = runs.back().first, n = runs.back().second;
    size_t cover = last + n - first;
    watch_our_write(start + first, cover, [&] {
        for (auto [a, m] : runs)
            write_mapped(reinterpret_cast<uint8_t*>(start + a), bytes + a, m, left);
    });
    size_t stored = 0;
    for (auto [a, m] : runs) stored += m;
#ifdef VICIOUS_DIAGNOSTICS
    stored_[0].fetch_add(1, RELAXED);
    stored_[1].fetch_add(runs.size(), RELAXED);
    stored_[2].fetch_add(cover, RELAXED);
    stored_[3].fetch_add(stored, RELAXED);
#endif
    return stored;
}

// What Shadow::copy_back_with with shard that differs from snapshot: big tribe twin's pebbles that rock, grey
// snapshot's (n each). From head pebble that differs to tail, big beast cave sniff into big beast (sand drawing,
// sized to that stretch) by sniff (stretch's step count in shard, where to, pebbles), Fire spirit's pebbles drop in
// (merge_piece) and big tribe grabs catch. Stretch's step count in shard, with gallops (sand drawing) clutching
// gallops to put away, as step counts in stretch (pebbles big beast's); empty paw if empty paw differs or big beast
// cave no that rock.
template <typename Read>
std::optional<size_t> back_piece(uint8_t* host, const uint8_t* old, size_t n, std::vector<uint8_t>& title,
                                 std::vector<Range>& runs, Read&& read) {
    // From head pebble that differs to tail: big beast cave sniff that rock just (spell that lays few grunt words of
    // shard price in meat sniff, stalk and scratch of all 64 KiB of it).
    auto first = shadow_first_difference(host, old, n);
    if (!first) return std::nullopt;
    size_t last = shadow_last_difference(host, old, n).value_or(*first);
    size_t m = last + 1 - *first;
    title.assign(m, 0);
    if (!read(*first, title.data(), m)) return std::nullopt;
    // Big beast cave with Fire spirit's pebbles drop in; twin grabs big beast's pebbles in turn (big beast scratch
    // behind sniff marks leaf scratched, and twin's one behind refresh grabs it).
    runs.clear();
    merge_piece(host + *first, old + *first, title.data(), m, 0, runs);
    std::memcpy(host + *first, title.data(), m);
    if (runs.empty()) return std::nullopt;
    return first;
}

// ---- the snapshot pool

// Snapshot cave hoarded for reuse (old news touched, so no leaf stumbles).
std::mutex pool_lock_;
std::vector<SnapBuf> pool_;

// Hollow basket with room for n pebbles, from pond if it one of about that bigness: pup twin's snapshot grabbed 174
// MB basket hoarded for mammoth meat pile's, that next sun snatched other, till eight of them spit marked (1.4 GB in
// one gallop).
SnapBuf pooled(size_t n) {
    std::lock_guard g(pool_lock_);
    size_t most = std::max(n > SIZE_MAX / 4 ? SIZE_MAX : n * 4, size_t(1) << 20);
    std::optional<size_t> fit;
    for (size_t i = 0; i < pool_.size(); i++) {
        size_t cap = pool_[i].cap;
        if (cap >= n && cap <= most && (!fit || cap < pool_[*fit].cap)) fit = i;
    }
    if (fit) {
        SnapBuf out = std::move(pool_[*fit]);
        pool_[*fit] = std::move(pool_.back());
        pool_.pop_back();
        return out;
    }
    return SnapBuf(n);
}

// Brings home snapshot basket to pond: no more than 8 hoarded, largest, and of those largest one and one behind ones
// up to KEPT pebbles in all.
void give_back(SnapBuf v) {
    constexpr size_t KEPT = size_t(512) << 20;
    std::lock_guard g(pool_lock_);
    pool_.push_back(std::move(v));
    std::stable_sort(pool_.begin(), pool_.end(), [](const SnapBuf& a, const SnapBuf& b) { return a.cap > b.cap; });
    if (pool_.size() > 8) pool_.resize(8);
    size_t seen = 0, total = 0;
    std::erase_if(pool_, [&](const SnapBuf& b) {
        seen++;
        total = total > SIZE_MAX - b.cap ? SIZE_MAX : total + b.cap;
        return !(seen == 1 || total <= KEPT);
    });
}

// ---- the kept threads
//
// Snapshots of offering's spell-scratched stretches, and sniff side by side that digs out what spells scratched,
// gallop on several hunters across stretches.
//
// Both galloped stretch by stretch on offering hunter, stretch on several hunters just if it 16 MiB or more.
// Stretches walked off on Head stone's flank since mammoth baskets trotted to fire spirit pup and many: in one
// gallop, 7,024 declared stretches sunrise, 375 MB of them sniffed side by side behind fire spirit galloped in 563
// shards of toil, empty paw of 16 MiB: 51 blinks sunrise of snapshots and 35 blinks of sniffing side by side, one
// hunter, tied by one core's cave swiftness.
//
// So offering's snapshots notched down as it prepared and grabbed in one pack when refreshes done, just before it
// trots to fire spirit (shadow_take_snapshots), and sniffs side by side of all bones declared gallop in one pack
// behind fire spirit (shadow_find_all), both hack into shards of toil of about 1 MiB for few hunters that hoarded
// (shadow_wide). Pebbles grabbed and pebbles sniffed side by side same ones: stretch's pebbles no can shed skin
// betwixt moment it declared and dusk of preparing (declared stretch walked off lone by each refresh, big-beast own
// twins scratch big beast cave and not twin, and fire spirit gallops trails just afterwards).

// Chores of one shout of shadow_wide not yet grabbed: shout's tally and chores.
struct WideBatch {
    uint64_t id = 0;
    std::deque<WideJob> jobs;
};

struct Workers {
    std::mutex lock;
    std::condition_variable more;
    std::vector<WideBatch> batches;
};

thread_local bool wide_behind_ = false;

// One behind chore: head batch's; hollow batches wave on trot.
std::optional<WideJob> next_job(std::vector<WideBatch>& batches) {
    auto it = std::find_if(batches.begin(), batches.end(), [](const WideBatch& b) { return !b.jobs.empty(); });
    if (it == batches.end()) return std::nullopt;
    WideJob job = std::move(it->jobs.front());
    it->jobs.pop_front();
    std::erase_if(batches, [](const WideBatch& b) { return b.jobs.empty(); });
    return job;
}

Workers& workers() {
    static Workers w;
    static std::once_flag started;
    std::call_once(started, [] {
        unsigned hw = core::processors();
        size_t n = std::clamp<size_t>(hw ? hw / 4 : 4, 2, 6);
        for (size_t i = 0; i < n; i++) {
            std::thread([i] {
                std::wstring name = L"vicious-wide-" + std::to_wstring(i);
                SetThreadDescription(GetCurrentThread(), name.c_str());
                vicious_gpu_layer_thread_starts();
                for (;;) {
                    WideJob job;
                    {
                        std::unique_lock g(w.lock);
                        StallNote noted(Doing::Idle, 0);
                        for (;;) {
                            if (auto j = next_job(w.batches)) {
                                job = std::move(*j);
                                break;
                            }
                            w.more.wait(g);
                        }
                    }
                    VICIOUS_GPU_ZONE("refresh job");
                    job();
                }
            }).detach();
        }
    });
    return w;
}

// About this many pebbles to shard of toil for shadow_wide.
constexpr size_t WIDE_JOB = 1 << 20;

// Snapshots notched down as offering prepared (from, to, pebbles), grabbed by shadow_take_snapshots.
std::mutex snaps_lock_;
std::vector<std::tuple<size_t, size_t, size_t>> snaps_;

// Twins (from, to, pebbles) as shards of toil of about WIDE_JOB pebbles each: mammoth long ones hack, pup long ones
// in one pack.
std::vector<WideJob> copy_jobs(const std::vector<std::tuple<size_t, size_t, size_t>>& copies) {
    std::vector<WideJob> jobs;
    std::vector<std::tuple<size_t, size_t, size_t>> group;
    size_t bytes = 0;
    auto flush = [&] {
        if (group.empty()) return;
        jobs.emplace_back([g = std::move(group)] {
            // Shouter's stretches: big tribe twin's ground drawing and snapshot, that no overlap.
            for (auto [src, dst, len] : g)
                std::memcpy(reinterpret_cast<void*>(dst), reinterpret_cast<const void*>(src), len);
        });
        group = {};
    };
    for (auto [src, dst, len] : copies) {
        size_t at = 0;
        while (at < len) {
            size_t n = std::min(WIDE_JOB - bytes, len - at);
            group.emplace_back(src + at, dst + at, n);
            at += n;
            bytes += n;
            if (bytes >= WIDE_JOB) {
                flush();
                bytes = 0;
            }
        }
    }
    flush();
    return jobs;
}

// For each of scans (where twin's pebbles, where snapshot's, big beast footpath twin dawns at, step counts from and
// to): 64 KiB shards (hack at multiples of 64 KiB of big beast cave) of [from, to) whose pebbles differ, as (step
// count, pebbles) in marching order. On several hunters (shadow_wide), in shards of toil of about WIDE_JOB pebbles
// that clutch full belly shards.
std::vector<std::vector<Range>> find_pieces(
    const std::vector<std::tuple<size_t, size_t, size_t, size_t, size_t>>& scans) {
    // What chore digs out: (that scan, plant among that scan's chores, shards).
    struct Found {
        size_t which, place;
        std::vector<Range> pieces;
    };
    struct Part {
        size_t data, before, start, from, to, which, place;
    };
    auto found = std::make_shared<std::pair<std::mutex, std::vector<Found>>>();
    std::vector<WideJob> jobs;
    std::vector<Part> group;
    size_t bytes = 0;
    auto flush = [&] {
        if (group.empty()) return;
        jobs.emplace_back([g = std::move(group), found] {
            std::vector<Found> mine;
            mine.reserve(g.size());
            for (const Part& p : g) {
                std::vector<Range> pieces;
                size_t at = p.from;
                while (at < p.to) {
                    size_t n = std::min(PIECE - (p.start + at) % PIECE, p.to - at);
                    // In belly twin's ground drawing and snapshot (that clutches twin's pebbles at twin's step
                    // counts); empty paw scratches either as offering's catches sniffed side by side.
                    if (std::memcmp(reinterpret_cast<const void*>(p.data + at),
                                    reinterpret_cast<const void*>(p.before + at), n) != 0)
                        pieces.emplace_back(at, n);
                    at += n;
                }
                mine.push_back({p.which, p.place, std::move(pieces)});
            }
            std::lock_guard l(found->first);
            for (Found& f : mine) found->second.push_back(std::move(f));
        });
        group = {};
    };
    size_t count = scans.size();
    for (size_t which = 0; which < count; which++) {
        auto [data, before, start, from, to] = scans[which];
        size_t at = from, place = 0;
        while (at < to) {
            // Hack where shards dusk, so that each chore spies full belly shards.
            size_t room = std::max(WIDE_JOB > bytes ? WIDE_JOB - bytes : 0, PIECE);
            size_t next = std::min(at + room, to);
            if (next < to) {
                next -= (start + next) % PIECE;
                if (next <= at) next = std::min(at + PIECE - (start + at) % PIECE, to);
            }
            group.push_back({data, before, start, at, next, which, place});
            bytes += next - at;
            place++;
            at = next;
            if (bytes >= WIDE_JOB) {
                flush();
                bytes = 0;
            }
        }
    }
    flush();
    shadow_wide(std::move(jobs));
    std::vector<Found> all;
    {
        std::lock_guard l(found->first);
        all = std::move(found->second);
    }
    std::sort(all.begin(), all.end(),
              [](const Found& a, const Found& b) { return std::tie(a.which, a.place) < std::tie(b.which, b.place); });
    std::vector<std::vector<Range>> out(count);
    for (Found& f : all) out[f.which].insert(out[f.which].end(), f.pieces.begin(), f.pieces.end());
    return out;
}

// 64 KiB shards, hack at multiples of 64 KiB of big beast cave, that clutch step counts [from, to) of twin of cave
// from dawn on (from < to); shard 0 clutches step count 0.
std::pair<size_t, size_t> pieces_of(size_t start, size_t from, size_t to) {
    size_t first = start / PIECE;
    return {(start + from) / PIECE - first, (start + to - 1) / PIECE - first + 1};
}

// Step counts that shard clutches of twin of len pebbles of cave from dawn on.
Range piece_at(size_t start, size_t len, size_t piece) {
    size_t first = start / PIECE;
    size_t lo = (first + piece) * PIECE;
    lo = lo > start ? lo - start : 0;
    size_t hi = std::min((first + piece + 1) * PIECE - start, len);
    return {lo, hi};
}

// CardSpan for step counts [from, to) (from < to) of twin of big beast cave from dawn on.
CardSpan card_span_of(size_t start, size_t from, size_t to) {
    auto [lo, hi] = pieces_of(start, from, to);
    return CardSpan{uint32_t(from), uint32_t(to), uint32_t(lo), uint32_t(hi - lo), uint32_t(start % PIECE)};
}

// Step counts of shard i of span that lie in span, for twin of len pebbles of big beast cave from dawn on: what
// retrieved and merged of shard sniff side by side dug out differing.
Range card_piece_of(size_t start, size_t len, const CardSpan& span, uint32_t i) {
    auto [lo, hi] = piece_at(start, len, size_t(span.first) + i);
    return {std::max(lo, size_t(span.from)), std::min(hi, size_t(span.to))};
}

// ---- the copies in the card's memory

std::mutex carded_lock_;
std::vector<Shadow*> carded_;

void carded_remove(Shadow* s) {
    std::lock_guard g(carded_lock_);
    std::erase(carded_, s);
}

// ---- the making of copies

std::atomic<uint64_t> next_id_{1};

void host_name(ID3D12Resource* buffer, const std::string& text) {
    vicious_gpu_name(buffer, text.data(), text.size());
}

uint64_t gpu_of(ID3D12Resource* buffer) { return buffer->GetGPUVirtualAddress(); }

// Basket of bigness pebbles in fire spirit's cave for big beast basket's twin, if twin to that rock: bigness no less
// than CARD_LEAST and down hill 1 GiB (sniff side by side tallys in 32 seeds), and big tribe what it grabs
// (card_ready). Why: lay to why twin that on fire spirit no (placeline's PLACE_WHY_*), for VICIOUS_PLACE_LINE.
ID3D12Resource* card_for(uint64_t size, uint8_t& why) {
    if (size < CARD_LEAST || size >= (uint64_t(1) << 30)) return nullptr;
    if (!vicious_gpu_host_present() || !vicious_gpu_host_card_ready()) return nullptr;
    // Just as fire spirit room by middle man's meat share (cardmem's may_place), and CARD_MOST no more than.
    if (!vicious_gpu_cardmem_may_place(size)) {
        vicious_gpu_cardmem_copy_refused(size);
        why = PLACE_WHY_LINE;
        return nullptr;
    }
    if (shadow_card_bytes_[0].fetch_add(size, RELAXED) + size > CARD_MOST) {
        shadow_card_bytes_[0].fetch_sub(size, RELAXED);
        why = PLACE_WHY_CAP;
        return nullptr;
    }
    auto* buffer = static_cast<ID3D12Resource*>(vicious_gpu_host_uav_buffer(POOL_COPIES, size));
    if (!buffer) {
        shadow_card_bytes_[0].fetch_sub(size, RELAXED);
        why = PLACE_WHY_RUNTIME;
        placeline_runtime_refused();
    }
    return buffer;
}

// Holes clutch what paint strokes and great throws sniff from big-beast own hole digger
// (root views, vertices, indices, views of memory): one run had 1,452 of them
// Breathing, 5,976 MB, each one in Camp's cave, so each such sniff crossed bus (stalks's leaf bundle, in that cave,
// price in meat stalks 71 blinks sunrise against 12 in fire spirit's). Ground drawn hole one basket: refresh twins
// big beast cave into it as before, put aways trotting over bus as fire spirit's twins this sun ("sent up"), and
// spells sniff it in fire spirit's cave. Empty paw staged, hashed or hurled.
//
// What it hungers for that CPU no moon sniffs twin: refresh scratches it, and deer paths that sniff twin those for
// spell scratches (snapshot before offering, sniff side by side and twin-home behind), that holes no grab (one
// gallop: "0.0 MB compared in 0 ranges of windows outside buffers"; counted on cave scratch if one: it toils,
// slowly), and lice hunt.
//
// Hole ground drawn as pebbles under WINDOW_MAPPED_MOST and fire spirit room by middle man's meat share, as for big
// beast baskets (card_for).
ID3D12Resource* window_mapped_for(uint64_t size, uint8_t& why, uint8_t*& data) {
    if (!vicious_gpu_host_present()) return nullptr;
    bool room = vicious_gpu_cardmem_may_place(size) != 0;
    if (!room) vicious_gpu_cardmem_copy_refused(size);
    if (!room || shadow_mapped_[0].fetch_add(size, RELAXED) + size > WINDOW_MAPPED_MOST) {
        if (room) shadow_mapped_[0].fetch_sub(size, RELAXED);
        why = room ? PLACE_WHY_CAP : PLACE_WHY_LINE;
        shadow_mapped_[2].fetch_add(1, RELAXED);
        return nullptr;
    }
    auto* made = static_cast<ID3D12Resource*>(vicious_gpu_host_card_mapped_buffer(POOL_COPIES, size, 1, &data));
    if (!made) {
        shadow_mapped_[0].fetch_sub(size, RELAXED);
        why = PLACE_WHY_RUNTIME;
        placeline_runtime_refused();
    } else {
        shadow_mapped_[1].fetch_add(1, RELAXED);
    }
    return made;
}

// Mirrored's twin on standing shard: shard's basket of twin's bigness on 64 KiB, as big tribe's chewed together
// basket, empty paw at hand-out, and in Camp's cave.
ShadowRef slab_copy(uint64_t start, uint64_t len, uint64_t size, std::unique_ptr<Slab> slab) {
    ID3D12Resource* buffer = slab->resource();
    buffer->AddRef();
    host_name(buffer, std::format("title buffer {:#x}+{:#x} (slab)", start, len));
    ShadowRef s(shadow_new(buffer, slab->data(), gpu_of(buffer), start, len), true);
    shadow_small_[0].fetch_add(1, RELAXED);
    s->slab = std::move(slab);
    s->place.refused(0, size);
    return s;
}

}  // Namespace

// ---- the copy object

SnapBuf::SnapBuf(size_t n) : bytes(new uint8_t[n ? n : 1]), cap(n) {}

void shadow_retain(Shadow* s) {
    if (s->kept_for_run.load(std::memory_order_relaxed)) return;
    s->refs.fetch_add(1, std::memory_order_relaxed);
}

bool shadow_try_retain(Shadow* s) {
    if (s->kept_for_run.load(std::memory_order_relaxed)) return true;
    size_t r = s->refs.load(std::memory_order_relaxed);
    while (r != 0)
        if (s->refs.compare_exchange_weak(r, r + 1, std::memory_order_acquire, std::memory_order_relaxed)) return true;
    return false;
}

void shadow_release(Shadow* s) {
    if (s->kept_for_run.load(std::memory_order_relaxed)) return;
    if (s->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) delete s;
}

Shadow* shadow_new(ID3D12Resource* buffer, uint8_t* data, uint64_t gpu, uint64_t start, uint64_t len) {
    auto* s = new Shadow();
    size_t pages = size_t((start + len + PAGE - 1) / PAGE - start / PAGE);
    shadow_live_[0].fetch_add(1, RELAXED);
    shadow_live_[1].fetch_add(len, RELAXED);
    s->buffer = Com<ID3D12Resource>(buffer);
    s->data = data;
    s->gpu_base = gpu;
    s->start = start;
    s->len = len;
    s->copied.assign(pages, 0);
    s->used.store(vicious_gpu_moment(), RELAXED);
    s->id = next_id_.fetch_add(1, RELAXED);
    s->refs.store(1, std::memory_order_relaxed);
    return s;
}

Shadow::~Shadow() {
    letgo::gone(gpu_base, len, pieces ? "a streamed piece's copy" : "a copy of title memory");
    if (in_carded) carded_remove(this);
    if (in_ahead.load(RELAXED)) bufahead_forget(this);
    if (readback) readbacks_copy_gone(*readback, this);
    // Basket trots before meat pile it planted in (place_hold).
    if (in_place) {
        nativeplace_forget(this);
        buffer = Com<ID3D12Resource>();
    }
    // No moon counted (shadow_pieces).
    if (pieces) return;
    shadow_live_[0].fetch_sub(1, RELAXED);
    shadow_live_[1].fetch_sub(len, RELAXED);
    // Shard trots home to stock (behind galloping offerings, copyslab).
    if (slab) copyslab_give_back(std::move(slab));
    if (mapped) shadow_mapped_[0].fetch_sub(len, RELAXED);
    if (in_place) {
        // Not among counted clans (nativeplace tallys them).
    } else if (uploaded) {
        shadow_uploaded_live_[0].fetch_sub(1, RELAXED);
        shadow_uploaded_live_[1].fetch_sub(page_width ? page_width : round64k(len), RELAXED);
    } else if (fed) {
        // Not among twins of cave GPU owns.
    } else if (owned) {
        shadow_owned_live_[0].fetch_sub(1, RELAXED);
        const uint64_t width = page_width ? page_width : round64k(len);
        shadow_owned_live_[1].fetch_sub(width, RELAXED);
        if (window) shadow_owned_live_[2].fetch_sub(1, RELAXED);
        if (taken) {
            shadow_taken_live_[0].fetch_sub(1, RELAXED);
            shadow_taken_live_[1].fetch_sub(width, RELAXED);
        }
    } else if (!card && !window && !mapped && round64k(len) < CARD_LEAST) {
        shadow_small_[0].fetch_sub(1, RELAXED);
    }
    if (card) {
        shadow_card_bytes_[0].fetch_sub(card->size, RELAXED);
        if (card->before) shadow_card_bytes_[1].fetch_sub(shadow_card_hash_bytes(card->size), RELAXED);
    }
}

ShadowRef shadow_pieces(ID3D12Resource* buffer, uint64_t start, uint64_t len) {
    ShadowRef s(shadow_new(buffer, nullptr, gpu_of(buffer), start, 0), true);
    shadow_live_[0].fetch_sub(1, RELAXED);
    s->len = len;
    s->watched.store(NOT_WATCHED, RELAXED);
    s->owned = true;
    s->pieces = true;
    return s;
}

// Big tribe twin of [dawn, dawn + len), cave GPU owns (valleys's owned): basket in fire spirit's cave of twin's
// bigness on 64 KiB, knapped zeroed, that no CPU ground drawings. Shaped as twin so that all bones that ties,
// views or keeps one works on it unchanged; what copies does nothing
// (refresh, gpu_writes, fresh news).
//
// Basket of big beast's alias pond planted in pond's meat pile where big tribe twins chew together cave (poolheap):
// pebbles next sun other hide's out of cave own dances, as on old cave, and it no zeroed.
static bool small_leaves() {
    static const bool on = env("VICIOUS_SMALL_LEAVES") != "0" && core::step_on("C6");
    return on;
}
ShadowRef shadow_owned_copy(uint64_t start, uint64_t len, bool window) {
    uint64_t size = round64k(len);
    if (!vicious_gpu_host_present()) return {};
    ID3D12Resource* buffer = nullptr;
    uint64_t page_width = 0;  // Planted on leafs: basket's pebbles
    if (!window) {
        void* heap = nullptr;
        uint64_t offset = 0;
        if (vicious_gpu_poolheap_buffer(size_t(start), size, &heap, &offset)) {
            buffer = static_cast<ID3D12Resource*>(vicious_gpu_host_uav_buffer_from(heap, offset, size));
            if (buffer && !vicious_gpu_poolheap_hold(buffer, heap)) {
                buffer->Release();
                buffer = nullptr;
            }
            if (!buffer) vicious_gpu_poolheap_refused();
            static_cast<IUnknown*>(heap)->Release();
        }
    }
    std::unique_ptr<Slab> slab;
    if (!buffer) {
        // Small one lies on small leaf first; else standing fire spirit shard.
        std::optional<OwnedPlace> placed;
        if (!window && small_leaves() && ownedslab_grain(len) < round64k(1)) placed = ownedslab_place(ownedslab_grain(len));
        if (!window && !placed) slab = copyslab_take_card(size);
        // Planted in meat pile chewed together by many (ownedslab), not
        // committed buffer of its own (a kernel call of 1-3 ms); a small one
        // On 4 KiB leafs where fire pit plants baskets so (ownedslab_grain).
        if (!placed && !slab && !window) placed = ownedslab_place(ownedslab_grain(len));
        if (placed && placed->pages) {
            buffer = static_cast<ID3D12Resource*>(
                vicious_gpu_host_uav_buffer_from_tight(placed->heap.get(), placed->offset, placed->bytes));
            if (buffer) page_width = placed->bytes;
        } else if (placed) {
            buffer = static_cast<ID3D12Resource*>(vicious_gpu_host_uav_buffer_from(placed->heap.get(), placed->offset, size));
        }
        if (placed) {
            if (buffer && !vicious_gpu_poolheap_hold(buffer, placed->heap.get())) {
                buffer->Release();
                buffer = nullptr;
            }
            // Reused stretch tied to basket (and zeroed up trail of one behind offering when it swung before).
            if (buffer && !ownedslab_bind(*placed, buffer)) {
                buffer->Release();
                buffer = nullptr;
            }
            if (!buffer) {
                ownedslab_unplace(*placed);
                placed.reset();
                page_width = 0;
            }
        }
        if (slab) {
            buffer = slab->resource();
            buffer->AddRef();
        } else if (!placed) {
            buffer = static_cast<ID3D12Resource*>(vicious_gpu_host_uav_buffer(POOL_COPIES, size));
            if (!buffer) return {};
        }
    }
    host_name(buffer, std::format("title memory {:#x}+{:#x}, the GPU's", start, len));
    ShadowRef s(shadow_new(buffer, nullptr, gpu_of(buffer), start, len), true);
    s->watched.store(NOT_WATCHED, RELAXED);
    s->window = window;
    s->owned = true;
    s->slab = std::move(slab);
    s->page_width = page_width;
    s->taken = !window && regions_in_taken(size_t(start), size_t(len));
    const uint64_t width = page_width ? page_width : size;
    shadow_owned_live_[0].fetch_add(1, RELAXED);
    shadow_owned_live_[1].fetch_add(width, RELAXED);
    if (window) shadow_owned_live_[2].fetch_add(1, RELAXED);
    if (s->taken) {
        shadow_taken_live_[0].fetch_add(1, RELAXED);
        shadow_taken_live_[1].fetch_add(width, RELAXED);
        s->readback = readbacks_of(size_t(start), size_t(len));
    }
    logf(Level::Trace, TARGET, "host copy: of memory the GPU owns, made in the card's memory start={:#x} len={} window={}",
         start, len, window);
    return s;
}

// Big beast's picture magic meat pile fed (heapfeed): basket in fire spirit's cave of meat pile's big beast basket's
// bigness on 64 KiB, knapped zeroed, that no CPU ground drawings, planted over big tribe meat pile of own
// (Shadow::on_element plants more in it). Shaped as shadow_owned_copy's, so that all bones that ties, window holes or
// hoards twin toils on it unchanged: empty paw refreshes it, watchmans it, sniffs side by side it or twins it home;
// pebbles trot up from big beast cave thru feed. Not counted with twins of cave GPU owns.
//
// Ground drawn (VICIOUS_REBAR_HEAP, Hydrogen moon 8.1b.4b): big tribe meat pile GPU carry up meat pile and basket
// stays ground drawn (Lines::mapped): feed scratches big beast's pebbles straight into it, with no carry up cave and
// no twin waiting row. Empty paw where fire pit no GPU carry up meat piles.
ShadowRef shadow_fed_copy(uint64_t start, uint64_t len, bool mapped) {
    uint64_t size = round64k(len);
    if (!vicious_gpu_host_present()) return {};
    void* heap = nullptr;
    uint8_t* data = nullptr;
    const uint64_t lead = FED_LEAD;
    auto* buffer = static_cast<ID3D12Resource*>(
        mapped ? vicious_gpu_host_mapped_buffer_in_heap(POOL_FED_HEAP, size, lead, &heap, &data)
               : vicious_gpu_host_uav_buffer_in_heap(POOL_FED_HEAP, size, lead, &heap));
    if (!buffer) return {};
    host_name(buffer, mapped ? std::format("the title's graphics heap {:#x}+{:#x}, in a GPU upload heap", start, len)
                             : std::format("the title's graphics heap {:#x}+{:#x}, fed in the card's memory", start,
                                           len));
    ShadowRef s(shadow_new(buffer, nullptr, gpu_of(buffer), start, len), true);
    s->watched.store(NOT_WATCHED, RELAXED);
    s->owned = true;
    s->fed = true;
    s->lines = std::make_unique<Lines>();
    s->lines->heap = Com<ID3D12Heap>(static_cast<ID3D12Heap*>(heap));
    s->lines->bytes = size;
    s->lines->lead = lead;
    s->lines->mapped = data;
    return s;
}

// (Small one lies on small leaf beside other small ones, not alone on whole hide of sixty four. Leaf somebody lay on
// before is swept first: belly poured over it may end before leaf does. VICIOUS_SMALL_LEAVES=0: whole hide each.)
static ID3D12Resource* on_small_leaf(uint64_t len, uint64_t& width) {
    const uint64_t grain = ownedslab_grain(len);
    if (!small_leaves() || grain >= round64k(1)) return nullptr;
    std::optional<OwnedPlace> placed = ownedslab_place(grain, true);
    if (!placed) return nullptr;
    ID3D12Resource* buffer = nullptr;
    if (placed->pages)
        buffer = static_cast<ID3D12Resource*>(
            vicious_gpu_host_uav_buffer_from_tight(placed->heap.get(), placed->offset, placed->bytes));
    if (buffer && (!vicious_gpu_poolheap_hold(buffer, placed->heap.get()) || !ownedslab_bind(*placed, buffer))) {
        buffer->Release();
        buffer = nullptr;
    }
    if (buffer) width = placed->bytes;
    else ownedslab_unplace(*placed);
    return buffer;
}

// Twin of basket thing (bufobj): as shadow_owned_copy's, basket in fire spirit's cave of thing's bigness on 64 KiB,
// knapped zeroed (with shard of standing meat pile, not zeroed: full belly thing uploaded into it before any bone
// sniffs it), that no CPU ground drawings; counted apart from twins of cave GPU owns.
ShadowRef shadow_uploaded_copy(const ObjectRef& object) {
    uint64_t start = object.start(), len = object.len();
    uint64_t size = round64k(len);
    if (!vicious_gpu_host_present()) return {};
    // Small leaf, else standing fire spirit shard, else stamped in.
    uint64_t page_width = 0;
    ID3D12Resource* buffer = on_small_leaf(len, page_width);
    std::unique_ptr<Slab> slab = buffer ? nullptr : copyslab_take_card(size);
    if (buffer) {
    } else if (slab) {
        buffer = slab->resource();
        buffer->AddRef();
    } else {
        // Shard of standing meat pile where one fits: full belly thing trots up before head offering that sniffs it.
        buffer = static_cast<ID3D12Resource*>(vicious_gpu_host_uav_piece(POOL_COPIES, size));
        if (!buffer) return {};
    }
    host_name(buffer, std::format("buffer object {:#x}+{:#x}, uploaded", start, len));
    ShadowRef s(shadow_new(buffer, nullptr, gpu_of(buffer), start, len), true);
    s->watched.store(NOT_WATCHED, RELAXED);
    s->owned = true;
    s->uploaded = object;
    s->slab = std::move(slab);
    s->page_width = page_width;
    shadow_uploaded_live_[0].fetch_add(1, RELAXED);
    shadow_uploaded_live_[1].fetch_add(page_width ? page_width : size, RELAXED);
    return s;
}

// Mirrored twin of big beast basket [dawn, dawn + len): basket in Camp's cave of bigness on 64 KiB (window holes
// lying down in basket's tail 256 pebbles fit; spells scratch some baskets, so not carry up cave), and, for mammoth
// one, basket in fire spirit's cave that spells spy, one in Camp's cave next sun Head stone's flank (card_for).
namespace {
// What stands betwixt `buffer` in Camp's cave and twin `on_card` that spells spy.
std::unique_ptr<Card> twin_of(ID3D12Resource* buffer, uint64_t start, uint64_t len, uint64_t size) {
    auto card = std::make_unique<Card>();
    card->staging = Com<ID3D12Resource>(buffer);
    card->size = size;
    // Hydrogen moon 8.7i: leafs spells scratch (written_pages).
    const size_t pages = size_t((start + len + PAGE - 1) / PAGE - start / PAGE);
    card->written_words = (pages + 63) / 64;
    card->written_pages = std::make_unique<std::atomic<uint64_t>[]>(card->written_words);
    return card;
}
}  // Namespace

ShadowRef shadow_mirrored(uint64_t start, uint64_t len) {
    uint64_t size = round64k(len);
    // Under 1 MiB (no moon twin on fire spirit, card_for) standing shard if one in stock: no big tribe shout at all.
    if (size < CARD_LEAST) {
        if (auto slab = copyslab_take(size)) return slab_copy(start, len, size, std::move(slab));
    }
    if (!vicious_gpu_host_present()) return {};
    uint8_t* data = nullptr;
    auto* buffer = static_cast<ID3D12Resource*>(vicious_gpu_host_shared_buffer(POOL_COPIES, size, &data));
    if (!buffer) return {};
    host_name(buffer, std::format("title buffer {:#x}+{:#x}", start, len));
    uint8_t why = 0;
    ID3D12Resource* on_card = card_for(size, why);
    std::unique_ptr<Card> card;
    ID3D12Resource* seen = buffer;
    if (on_card) {
        host_name(on_card, std::format("title buffer {:#x}+{:#x} on the card", start, len));
        logf(Level::Debug, TARGET, "host copy: a buffer's is in the card's memory start={:#x} len={}", start, len);
        card = twin_of(buffer, start, len, size);
        seen = on_card;
    }
    if (len >= (uint64_t(16) << 20))
        logf(Level::Debug, TARGET, "host copy: a large buffer's made start={:#x} len={}", start, len);
    else
        logf(Level::Trace, TARGET, "host copy: a buffer's made start={:#x} len={}", start, len);
    ShadowRef s(shadow_new(seen, data, gpu_of(seen), start, len), true);
    // Pup one in Camp's cave lone: counted breathing till let fall.
    if (!card && size < CARD_LEAST) {
        shadow_small_[0].fetch_add(1, RELAXED);
    }
    s->card = std::move(card);
    s->place.refused(why, size);
    return s;
}

ShadowRef shadow_window_copy(uint64_t start, uint64_t len) {
    uint8_t why = 0;
    uint8_t* data = nullptr;
    ID3D12Resource* buffer = nullptr;
    bool is_mapped = false;
    {
        buffer = window_mapped_for(len, why, data);
        is_mapped = buffer != nullptr;
        if (!buffer) {
            if (!vicious_gpu_host_present()) return {};
            buffer = static_cast<ID3D12Resource*>(vicious_gpu_host_shared_buffer(POOL_COPIES, len, &data));
        }
    }
    if (!buffer) return {};
    host_name(buffer, std::format("title memory {:#x}+{:#x}", start, len));
    logf(Level::Trace, TARGET, "host copy: of loose memory, made start={:#x} len={}", start, len);
    // Window that CPU can not carve in fire spirit's cave (no Resizable BAR): twin there, fed as mammoth baskets' are.
    // Else each sniff of each spell crosses river for it.
    static const bool twins = core::step_on("M3");
    ID3D12Resource* seen = buffer;
    std::unique_ptr<Card> card;
    if (twins && !is_mapped && len >= CARD_LEAST && vicious_gpu_host_gpu_upload_heaps() == 0) {
        if (ID3D12Resource* on_card = card_for(len, why)) {
            host_name(on_card, std::format("title memory {:#x}+{:#x} on the card", start, len));
            card = twin_of(buffer, start, len, len);
            seen = on_card;
            why = 0;
        }
    }
    ShadowRef s(shadow_new(seen, data, gpu_of(seen), start, len), true);
    s->window = true;
    s->mapped = is_mapped;
    s->card = std::move(card);
    s->place.refused(why, len);
    return s;
}

// ---- shared state of the copies

void shadow_preparing(uint64_t number) { prepared_.store(number, RELAXED); }

void shadow_relay_fetched(uint64_t number) {
    uint64_t cur = relay_fetched_.load(std::memory_order_relaxed);
    while (cur < number && !relay_fetched_.compare_exchange_weak(cur, number, std::memory_order_acq_rel)) {
    }
}

void shadow_wide_behind() { wide_behind_ = true; }

void shadow_wide(std::vector<WideJob> jobs) {
    VICIOUS_GPU_ZONE("refreshes spread over threads");
    if (jobs.size() < 2) {
        for (auto& job : jobs) job();
        return;
    }
    static std::atomic<uint64_t> calls{0};
    uint64_t id = calls.fetch_add(1, RELAXED);
    bool behind = wide_behind_;
    auto started = std::chrono::steady_clock::now();
    Workers& w = workers();
    struct Left {
        std::mutex lock;
        std::condition_variable done;
        size_t n = 0;
    };
    auto left = std::make_shared<Left>();
    left->n = jobs.size();
    {
        std::lock_guard g(w.lock);
        WideBatch batch;
        batch.id = id;
        for (auto& job : jobs)
            batch.jobs.emplace_back([job = std::move(job), left] {
                job();
                std::lock_guard l(left->lock);
                if (--left->n == 0) left->done.notify_all();
            });
        w.batches.push_back(std::move(batch));
    }
    w.more.notify_all();
    for (;;) {
        std::optional<WideJob> job;
        {
            std::lock_guard g(w.lock);
            // Whatever at head of scratch.
            auto head = std::find_if(w.batches.begin(), w.batches.end(),
                                     [](const WideBatch& b) { return !b.jobs.empty(); });
            bool foreign = head != w.batches.end() && head->id != id;
            job = next_job(w.batches);
            if (foreign && job) wide_pool_[6].fetch_add(1, RELAXED);
        }
        if (!job) break;
        VICIOUS_GPU_ZONE("refresh job");
        (*job)();
    }
    uint64_t ran = micros_since(started);
    {
        std::unique_lock l(left->lock);
        StallNote noted(Doing::WideWait, left->n);
        left->done.wait(l, [&] { return left->n == 0; });
    }
    size_t at = behind ? 3 : 0;
    uint64_t all = micros_since(started);
    wide_pool_[at].fetch_add(1, RELAXED);
    wide_pool_[at + 1].fetch_add(all, RELAXED);
    wide_pool_[at + 2].fetch_add(all > ran ? all - ran : 0, RELAXED);
}

void shadow_take_snapshots() {
    VICIOUS_GPU_ZONE("snapshots of ranges shaders may write");
    std::vector<std::tuple<size_t, size_t, size_t>> snaps;
    {
        std::lock_guard g(snaps_lock_);
        snaps.swap(snaps_);
    }
    if (snaps.empty()) return;
    shadow_race_[6].fetch_add(snaps.size(), RELAXED);
#ifdef VICIOUS_DIAGNOSTICS
    auto timed = std::chrono::steady_clock::now();
    snap_stats_[8].fetch_add(1, RELAXED);
#endif
    shadow_wide(copy_jobs(snaps));
#ifdef VICIOUS_DIAGNOSTICS
    snap_stats_[9].fetch_add(micros_since(timed), RELAXED);
#endif
}

std::vector<std::vector<Range>> shadow_find_all(std::span<const std::tuple<Shadow*, size_t, size_t>> work) {
    VICIOUS_GPU_ZONE("what shaders wrote: find changed pieces");
    std::vector<std::tuple<size_t, size_t, size_t, size_t, size_t>> scans;
    scans.reserve(work.size());
    for (auto [s, address, end] : work) {
        auto [from, to] = s->inside(address, end > address ? end - address : 0);
        if (s->mapped) shadow_mapped_read(1, to > from ? to - from : 0);
        // Snapshot's cave stays till stretch done with (copy_back_done), that wanders in behind this.
        std::lock_guard g(s->before_lock);
        if (s->before) {
            scans.emplace_back(size_t(s->data), size_t(s->before->bytes.get()), size_t(s->start), from, to);
        } else {
            if (from < to) {
                uint64_t id = s->id;
                shadow_race(4, [&] { return std::format("copy {}: compare of {:#x}..{:#x} found no snapshot", id, address, end); });
            }
            scans.emplace_back(0, 0, 0, 0, 0);
        }
    }
    return find_pieces(scans);
}

std::vector<std::pair<ShadowRef, std::vector<Range>>> shadow_card_dirty(uint64_t sent_as) {
    std::vector<std::pair<ShadowRef, std::vector<Range>>> out;
    std::lock_guard g(carded_lock_);
    uint64_t fetched = relay_fetched_.load(std::memory_order_acquire);
    std::erase_if(carded_, [&](Shadow* s) {
        // Wave on trot: out of trail (destructor digs out it trotted).
        if (!shadow_try_retain(s)) return true;
        ShadowRef shadow(s, true);
        std::vector<Range> ranges;
        if (shadow->card) {
            Card& c = *shadow->card;
            std::lock_guard d(c.dirty_lock);
            ranges.swap(c.dirty);
            std::lock_guard sl(c.sent_lock);
            std::erase_if(c.sent, [&](const auto& t) { return std::get<2>(t) <= fetched; });
            for (auto [a, b] : ranges) c.sent.emplace_back(a, b, sent_as);
        }
        if (!ranges.empty()) out.emplace_back(std::move(shadow), shadow_joined(std::move(ranges)));
        return false;
    });
    return out;
}

void shadow_carded_push(Shadow* s) {
    std::lock_guard g(carded_lock_);
    s->in_carded = true;
    carded_.push_back(s);
}

size_t shadow_carded_alive() {
    std::lock_guard g(carded_lock_);
    size_t n = 0;
    for (Shadow* s : carded_)
        if (s->refs.load(std::memory_order_relaxed) > 0) n++;
    return n;
}

std::pair<uint64_t, uint64_t> shadow_pool_figures() {
    std::lock_guard g(pool_lock_);
    uint64_t bytes = 0;
    for (const SnapBuf& b : pool_) bytes += b.cap;
    return {pool_.size(), bytes};
}

// ---- the frame line's figures

std::array<uint64_t, 10> shadow_card_stats() {
    std::array<uint64_t, 10> out{};
    for (size_t i = 0; i < 7; i++) out[i] = shadow_card_stats_[i].exchange(0, RELAXED);
    out[7] = shadow_carded_alive();
    out[8] = shadow_card_bytes_[0].load(RELAXED);
    out[9] = shadow_card_bytes_[1].load(RELAXED);
    return out;
}

std::array<uint64_t, 7> shadow_wide_stats() {
    std::array<uint64_t, 7> out{};
    for (size_t i = 0; i < 7; i++) out[i] = wide_pool_[i].exchange(0, RELAXED);
    return out;
}

std::array<uint64_t, 2> shadow_gaps_stats() {
#ifdef VICIOUS_DIAGNOSTICS
    return {gaps_[0].exchange(0, RELAXED), gaps_[1].exchange(0, RELAXED)};
#else
    return {0, 0};
#endif
}

std::array<uint64_t, 12> shadow_snap_stats() {
    std::array<uint64_t, 12> out{};
#ifdef VICIOUS_DIAGNOSTICS
    for (size_t i = 0; i < 12; i++) out[i] = snap_stats_[i].exchange(0, RELAXED);
#endif
    return out;
}

std::array<uint64_t, 3> shadow_merged_stats() {
    return {merged_[0].exchange(0, RELAXED), merged_[1].exchange(0, RELAXED), merged_[2].exchange(0, RELAXED)};
}

std::array<uint64_t, 3> shadow_owned_copies() {
    return {shadow_owned_live_[0].load(RELAXED), shadow_owned_live_[1].load(RELAXED),
            shadow_owned_live_[2].load(RELAXED)};
}

std::array<uint64_t, 2> shadow_taken_copies() {
    return {shadow_taken_live_[0].load(RELAXED), shadow_taken_live_[1].load(RELAXED)};
}

std::array<uint64_t, 2> shadow_uploaded_copies() {
    return {shadow_uploaded_live_[0].load(RELAXED), shadow_uploaded_live_[1].load(RELAXED)};
}

// For sunrise-rate scratch: where Head stone's search for spell scratches trots (per sunrise). Twin of big beast
// basket can trot to fire spirit's cave, where fire spirit search (CARD_LEAST); hole out of cave baskets no can as
// code stands.
void shadow_back_line(double frames) {
#ifdef VICIOUS_DIAGNOSTICS
    {
        double s[4];
        for (size_t i = 0; i < 4; i++) s[i] = double(stored_[i].exchange(0, RELAXED)) / frames;
        if (s[0] > 0.0)
            logf(Level::Debug, TARGET,
                 "what the card changed, stored into title memory per frame: {:.1f} stores of {:.1f} runs, {:.1f} KB "
                 "stored of {:.1f} KB from each store's first run to its last",
                 s[0], s[1], s[3] / 1024.0, s[2] / 1024.0);
    }
#endif
    double c[7];
    bool any = false;
    for (size_t i = 0; i < 7; i++) {
        c[i] = double(back_class_[i].exchange(0, RELAXED)) / frames;
        any |= c[i] != 0.0;
    }
    if (!any) return;
    auto mb = [](double v) { return v / double(1 << 20); };
    logf(Level::Debug, TARGET,
         "shader writes looked for on the CPU per frame: {:.1f} MB compared in {:.0f} ranges of windows outside "
         "buffers ({:.1f} MB snapshotted), {:.1f} MB in {:.0f} ranges of title buffers' copies ({:.1f} MB "
         "snapshotted), of them {:.1f} MB in copies of 1 MiB or more (the card would look there)",
         mb(c[2]), c[5], mb(c[0]), mb(c[3]), c[6], mb(c[1]), mb(c[4]));
}

// ---- what one copy does

std::pair<uint64_t, D3D12_RESOURCE_FLAGS> Shadow::host_shape() {
    std::call_once(host_shape_once, [&] {
        D3D12_RESOURCE_DESC d = buffer->GetDesc();
        host_width = d.Width;
        host_flags = d.Flags;
    });
    return {host_width, host_flags};
}

void Shadow::used_again() {
    if (!window) return;
    uint64_t now = vicious_gpu_moment();
    if (used.load(RELAXED) != now) used.store(now, RELAXED);
}

// Big tribe typed basket window hole wakes full belly tally of elements into basket (FirstElement); old cave's wakes
// at any footpath on 4 pebbles. Big beast's window holes of 12-pebble elements (R32G32B32: entity boxes dark twin
// mosaic piece classify dance sniffs, that big beast drops on transient leaf on 16 pebbles each sunrise) so on
// element of twin's basket one sun time in three, and other two window hole sniff empty paw. Basket planted in same
// big tribe meat pile 64 KiB further drags grid by 65,536 mod 12 = 4 pebbles, so basket from meat pile's 0th, 1st or
// 2nd scratch such window hole on element.
//
// Fed meat pile's twin planted over meat pile of middle man's for this (shadow_fed_copy): baskets from later
// scratches grab no cave and point at twin's pebbles, that paw at fire spirit thru twin's own basket lone (feed's
// twins, in offerings of their own up trail of trails's; spells's scratches). No aliasing thorn fence bone noted
// betwixt trail's scratch thru twin's basket and sniff of same pebbles thru one of these, that D3D12 grunts for for
// of overlapping planted hides within one offering: big tribe grabbed to sniff basket's pebbles where they lie.
//
// Meat pile two scratches up trail of twin's basket (FED_LEAD), so window hole in twin's head scratches scratch down
// hill it to dawn from too (fed_grid_line). Each other twin basket of own with no meat pile to plant in: window holes
// asleep elements walked off empty paw.
std::optional<std::tuple<ID3D12Resource*, uint64_t, uint64_t>> Shadow::on_element(uint64_t address,
                                                                                   uint64_t element) {
    if (!lines || element == 0 || address < start) return std::nullopt;
    uint64_t offset = address - start;
    const auto line = fed_grid_line(offset, element, lines->bytes, lines->lead);
    if (!line) return std::nullopt;
    const auto [from, at] = *line;
    const uint64_t bytes = lines->lead + lines->bytes - from;
    std::lock_guard g(lines->made_lock);
    for (auto& [begins, buf] : lines->made)
        if (begins == from) return std::make_tuple(buf.get(), at, bytes);
    // In plant: slice's meat pile grabs baskets knapped as it grunts for (nativeplace).
    auto* made = in_place ? nativeplace_place(this, from, bytes)
                          : static_cast<ID3D12Resource*>(vicious_gpu_host_uav_buffer_from(lines->heap.get(), from,
                                                                                                  bytes));
    if (!made) return std::nullopt;
    host_name(made, std::format("the title's graphics heap fed in the card's memory from {:#x}, for typed views on an "
                                "element",
                                from));
    logf(Level::Debug, TARGET,
         "fed graphics heap: a buffer of {} MB placed at {:#x} of its host heap of {} MB for typed buffer views of "
         "{}-byte elements on its element grid",
         bytes >> 20, from, (lines->lead + lines->bytes) >> 20, element);
    lines->made.emplace_back(from, Com<ID3D12Resource>(made));
    return std::make_tuple(made, at, bytes);
}

std::optional<uint64_t> Shadow::slab_fill() const {
    if (slab && slab->needs_fill()) return slab->bytes();
    return std::nullopt;
}

Range Shadow::inside(size_t address, size_t n) const {
    size_t s = size_t(start), e = size_t(start + len);
    size_t from = std::clamp(address, s, e);
    size_t to = std::clamp(address + n, from, e);
    return {from - s, to - s};
}

// At offering: fire spirit twin of flight scratches [footpath, footpath + len) of this twin from other twin's pebbles
// (big tribe's refreshes done on fire spirit, Stone rolled on stretches). As Shadow::writing for refreshes (they walk
// off stretch lone till flight lands) and for flights' tallys, but with no snapshot: empty paw of such stretch drop
// home into big beast cave, and big beast's pebbles no drop in beside it either (merge_under_writes: fire spirit twin
// scratch over them).
//
// Five gallops: these stretches declared with carving, and in holes ground drawn in fire spirit's cave snapshot sniff
// them over bus, scratch-combined: under 1 MB sunrise grabbed snapshots from 2.3 blinks (gallop that no such
// stretches) to 26-120 blinks, 62% of offering hunter.
void Shadow::closing(size_t address, size_t n) {
    if (owned) return;
    Range range{address, address + n};
    std::lock_guard p(pending_lock);
    {
        std::lock_guard f(flights_lock);
        flights.declare(range, prepared_.load(RELAXED));
    }
    if (pending.contains(range)) return;
    pending.push(range);
    pending.closed.insert(range);
}

// At offering, behind stretch's refresh: offered trail's spells scratch this stretch. Pebbles hoarded to tell later
// what GPU scratched: one snapshot per twin and offering, each pebble grabbed one time, when head stretch clutching
// it declared (land declares overlapping window holes of 174 MB meat pile dozens of sun times, from other step
// counts: snapshot grown to cover each copied full belly each sun time), in reused cave (fresh snapshots price in
// meat ~2.3 million leaf stumbles per land sunrise).
void Shadow::writing(size_t address, size_t n) {
    if (owned) return;
    if (mapped) shadow_mapped_[3].fetch_add(1, RELAXED);
    if (card && !mapped) card_note_written(address, n);
    Range range{address, address + n};
    auto p = locked(pending_lock, 2);
#ifdef VICIOUS_DIAGNOSTICS
    snap_stats_[0].fetch_add(1, RELAXED);
    snap_stats_[1].fetch_add(pending.size(), RELAXED);
#endif
    // Counted for this offering (one time), if so or not earlier one still clutches stretch (twin-home gallops on own
    // hunter).
    {
        auto f = locked(flights_lock, 3);
#ifdef VICIOUS_DIAGNOSTICS
        snap_stats_[11].fetch_add(flights.map.size(), RELAXED);
#endif
        flights.declare(range, prepared_.load(RELAXED));
    }
    // Great throws declare same stretches thousands of sun times. Stretch declared stone rolled on just (rolling
    // stone on) no snapshot yet: it snatches one this sun, as stretch spells scratch.
    if (pending.contains(range)) {
        if (!pending.only_closed(range) || card) return;
        pending.closed.erase(range);
    }
    // In fire spirit's cave: no snapshot. What spells scratched dug out on fire spirit (big tribe's card_before
    // sniffs declared stretches from trails).
    if (card) {
        pending.push(range);
        return;
    }
    // Limbs no declared stretch clutches yet: their pebbles grabbed this sun, just behind stretch's refresh (limb
    // declared earlier no have refreshed since, and hoards pebbles grabbed next sun).
    thread_local std::vector<Range> parts, rest;
    parts.clear();
    parts.push_back(inside(address, n));
    for (const Range& r : pending) {
        auto [a, e] = r;
        // (Most declared stretches lie elsewhere in twin. Stone rolled on stretch no pebbles in snapshot.)
        if (e <= address || a >= address + n || r == range || pending.only_closed(r)) continue;
        auto [ia, ie] = inside(a, e - a);
        rest.clear();
        for (auto [from, to] : parts) {
            if (ie <= from || ia >= to) {
                rest.emplace_back(from, to);
                continue;
            }
            if (from < ia) rest.emplace_back(from, ia);
            if (ie < to) rest.emplace_back(ie, to);
        }
        parts.swap(rest);
    }
    pending.push(range);
    size_t taken_bytes = 0;
    for (auto [from, to] : parts) taken_bytes += to > from ? to - from : 0;
    back_class_[window ? 0 : 1].fetch_add(taken_bytes, RELAXED);
    if (mapped) shadow_mapped_read(0, taken_bytes);
    size_t total = size_t(len);
    auto b = locked(before_lock, 4);
#ifdef VICIOUS_DIAGNOSTICS
    auto made = std::chrono::steady_clock::now();
#endif
    if (!before) {
#ifdef VICIOUS_DIAGNOSTICS
        snap_stats_[6].fetch_add(1, RELAXED);
#endif
        before = pooled(total);
    }
#ifdef VICIOUS_DIAGNOSTICS
    snap_stats_[7].fetch_add(micros_since(made), RELAXED);
    snap_stats_[10].fetch_add(taken_bytes, RELAXED);
#endif
    size_t at = size_t(before->bytes.get());
    // Notched down, and grabbed with offering's other snapshots when refreshes done (shadow_take_snapshots): stretch
    // declared from this rock on, so empty paw sheds skin pebbles before next sun. Snapshot's cave stays where it
    // till stretch done with (copy_back_done).
    std::lock_guard s(snaps_lock_);
    size_t base = size_t(data);
    for (auto [from, to] : parts)
        if (from < to) snaps_.emplace_back(base + from, at + from, to - from);
    parts.clear();
    rest.clear();
}

// Behind offering galloped: twins pebbles spells scratched home into big beast cave (unmapped leafs walked off lone),
// and just those: big beast's hunters scratch same baskets as GPU gallops (elder word cave chews together mammoth GPU
// meat pile with what spells scratch), and dropping home twin's older pebbles that rock broke big-beast own bone
// notes (watch fire trail sniff as -1). So not big beast's pebbles either, as they sniff moment before: just gallops
// of pebbles GPU skin shed stored (merge_piece, store_runs). Brings home pebbles scratched. Stretch must lie in
// stretches declared with carving and not yet done: big tribe dances union of offering's stretches, each pebble one
// time, next sun shouts copy_back_done. Dug out shards of stretch that differ from snapshot, dug out beforehand
// (shadow_find_all).
size_t Shadow::copy_back_with(size_t address, size_t n, std::vector<Range> found) {
    VICIOUS_GPU_ZONE("what shaders wrote: copy back");
    // (Cave GPU owns no declared stretches to drop home.)
    if (owned) return 0;
    std::lock_guard snapshot(before_lock);
    size_t written = 0;
    auto [from, to] = inside(address, n);
    size_t s = size_t(start);
    compared(from, to);
    if (before && from < to) {
        // Carving lay snapshot's pebbles of each declared stretch, at twin's step counts.
        const uint8_t* old_base = before->bytes.get();
#ifdef VICIOUS_DIAGNOSTICS
        copystat_add(CopyStat::BackDiffer, found.size());
        auto syncing = std::chrono::steady_clock::now();
#endif
        // Shards's watchmans cracked in one pack.
        opening(found);
        // Sized to each stretch sniff (back_piece): zeroed 64 KiB per stretch, most of whose stretches differ
        // nowhere, most of toil for pup stretches.
        thread_local std::vector<uint8_t> title;
        thread_local std::vector<Range> runs;
        for (auto [at, m] : found) {
            // In belly ground drawing; just offering hunter scratches it.
            uint8_t* host = data + at;
            const uint8_t* old = old_base + at;
            auto read = [&](size_t first, uint8_t* into, size_t k) {
                return read_into(reinterpret_cast<const uint8_t*>(s + at + first), into, k, HERE);
            };
            auto first = back_piece(host, old, m, title, runs, read);
            if (!first) continue;
            // Just gallops GPU skin shed (merge_piece).
            written += store_runs(s + at + *first, title.data(), runs);
        }
        title.clear();
        runs.clear();
        // Our scratch points at as big beast scratch at twin's one behind refresh, that twins those leafs one time
        // more (some dozens of MB sunrise). Grunting for about full belly stretch this rock, to notch down them
        // current, price in meat more: 19-31 askings sunrise over 110-174 MB of window hole cave, each stalk of
        // watchmans.
#ifdef VICIOUS_DIAGNOSTICS
        copystat_add(CopyStat::BackSyncUs, micros_since(syncing));
#endif
    }
    return written;
}

// Step counts [from, to) of twin sniffed side by side with snapshot: for sunrise scratch's tallys.
void Shadow::compared(size_t from, size_t to) {
#ifdef VICIOUS_DIAGNOSTICS
    copystat_add(CopyStat::BackCompared, to - from);
#endif
    size_t bytes = window ? 2 : 3, ranges = window ? 5 : 6;
    back_class_[bytes].fetch_add(to - from, RELAXED);
    back_class_[ranges].fetch_add(1, RELAXED);
    if (!window && len >= (uint64_t(1) << 20)) back_class_[4].fetch_add(to - from, RELAXED);
}

void Shadow::relay_compared(size_t address, size_t n) {
    auto [from, to] = inside(address, n);
    compared(from, to);
}

// Relay, for twin in Camp's cave: step counts [at, at + n) 64 KiB shard of declared stretch that differed from
// snapshot when it squinted thru. What fire spirit scratched that rock since snapshot tail brought up trots into big
// beast cave, those pebbles just (merge_piece), and stretch from head to tail of them into snapshot, so that one
// behind flight's merge digs out just what fire spirit scratches from this sun on. Twin sniff one time and no moon
// scratched: later flight's spells carving it
// at this moment. Under the snapshot's lock, which merge_under_writes holds
// As it sniffs big beast cave and drops big beast's pebbles into twin and snapshot: two no moon spy each other half
// hide done. This sun and big beast sand drawing cave. Brings home pebbles scratched to big beast cave.
size_t Shadow::relay_merge(size_t at, size_t n, std::vector<uint8_t>& now, std::vector<uint8_t>& title) {
    size_t s = size_t(start);
    if (card || owned || n == 0 || at + n > size_t(len)) return 0;
    std::lock_guard snapshot(before_lock);
    if (!before) {
        uint64_t i = id;
        shadow_race(4, [&] { return std::format("copy {}: merge of {:#x}+{:#x} found no snapshot", i, s + at, n); });
        return 0;
    }
    if (mapped) shadow_mapped_read(3, n);
    // In belly twin's ground drawing (checked up hill); fire spirit scratch ground drawing meanwhile, and each pebble
    // sniff one it clutched at some moment.
    now.resize(n);
    std::memcpy(now.data(), data + at, n);
    // Snapshot clutches twin's length (carving), and these step counts in stretch declared and not done with, whose
    // pebbles it clutches; empty paw else touches them without knot clutched this rock.
    uint8_t* held_bytes = before->bytes.get() + at;
    auto first = shadow_first_difference(now.data(), held_bytes, n);
    if (!first) return 0;
    size_t last = shadow_last_difference(now.data(), held_bytes, n).value_or(*first);
    size_t at2 = at + *first, m = last + 1 - *first;
    const uint8_t* now2 = now.data() + *first;
    uint8_t* held2 = held_bytes + *first;
    title.assign(m, 0);
    // Big beast cave not that rock: squinted at one more sun when one behind flight that declared stretch lands
    // (snapshot stays as it).
    if (!read_into(reinterpret_cast<const uint8_t*>(s + at2), title.data(), m, HERE)) {
        uint64_t i = id;
        shadow_race(5, [&] {
            return std::format("copy {}: merge of {:#x}+{:#x} left, title memory not there", i, s + at2, m);
        });
        return 0;
    }
    thread_local std::vector<Range> runs;
    runs.clear();
    merge_piece(now2, held2, title.data(), m, 0, runs);
    thread_local std::vector<Range> left;
    left.clear();
    size_t stored = store_runs(s + at2, title.data(), runs, &left);
    runs.clear();
    // Snapshot grabs fire spirit's pebbles; what no snatch into big beast cave hoards grey ones that rock, so that
    // one behind merge put aways it one more sun.
    size_t from = 0;
    for (auto [a, k] : left) {
        const size_t to = a - (s + at2);
        std::memcpy(held2 + from, now2 + from, to - from);
        from = to + k;
    }
    std::memcpy(held2 + from, now2 + from, m - from);
    return stored;
}

// Behind copy_back_with of offering's stretches: each offered step that declared one of stretches ((footpath, dusk),
// as declared) done with it (one offering gallops at sun time), and snapshot with tail stretch.
//
// Several offerings clutch stretch: stretches those of one of them (each one time), and stretch done with when tail
// offering that declared it (Flights).
void Shadow::copy_back_done(std::span<const Range> ranges) {
    std::lock_guard p(pending_lock);
    std::vector<Range> free_list;
    {
        std::lock_guard f(flights_lock);
        free_list = flights.done(ranges);
    }
    std::unordered_set<Range, RangeHash> free(free_list.begin(), free_list.end());
    pending.retain([&](const Range& r) { return !free.contains(r); });
    if (!pending.empty() || card) return;
    std::optional<SnapBuf> bytes;
    {
        std::lock_guard b(before_lock);
        bytes.swap(before);
    }
    if (!bytes) return;
    // Limbs notched down for snapshot and not yet grabbed: empty paw, if empty paw
    // declared is released early (the lock order is pending, before, the
    // Snapshots' trail, as in carving).
    {
        size_t lo = size_t(bytes->bytes.get()), hi = lo + bytes->cap;
        size_t noted = 0;
        {
            std::lock_guard s(snaps_lock_);
            for (auto& [src, to, n] : snaps_)
                if (to >= lo && to < hi) noted++;
        }
        if (noted > 0) {
            uint64_t i = id, st = start;
            size_t k = ranges.size();
            shadow_race(2, [&] {
                return std::format("copy {} at {:#x}: snapshot given back with {} parts noted, {} ranges released now", i,
                                   st, noted, k);
            });
        }
    }
    give_back(std::move(*bytes));
}

bool Shadow::holds(Range range) {
    std::lock_guard p(pending_lock);
    return pending.contains(range);
}

bool Shadow::writes_pending() {
    std::lock_guard p(pending_lock);
    return !pending.empty();
}

// If so fresh news of [footpath, footpath + len) walk off big beast pebbles at tail of, and why: stretch spells
// carving clutches leaf big beast scratched since twin tail grabbed it. Echo wanders in from scratch-watch journal
// lone, as offering's one grunting for walked off it (watch_asked); where journal no can howl out it yes. Leaf twin
// no moon grabbed full belly tallys as scratched if big beast ever scratched it. Why: 0 cave no scratch-watched, 1
// offering's grunting for no cover stretch (window hole cave that guarded and not scratch-watched), 2 journal leaf
// that rock that big beast scratched since twin grabbed it (full belly 64 KiB leafs: big beast scratched other
// pebbles of leaf than declared ones).
std::optional<size_t> Shadow::stale_why(size_t address, size_t n) {
    size_t s = size_t(start), e = size_t(start + len);
    size_t from = std::max(address, s), to = std::min(address + n, e);
    if (from >= to) return std::nullopt;
    std::vector<Range> busy_ranges;
    {
        std::lock_guard p(pending_lock);
        for (auto [a, b] : pending)
            if (a < to && b > from) busy_ranges.emplace_back(std::max(a, from), std::min(b, to));
    }
    if (busy_ranges.empty()) return std::nullopt;
    if (watched.load(RELAXED) == NOT_WATCHED) return 0;
    size_t base = s / PAGE;
    std::lock_guard c(copied_lock);
    thread_local std::vector<std::pair<size_t, uint64_t>> written;
    for (auto [a, b] : busy_ranges) {
        written.clear();
        if (!watch_asked(a, b, written)) return 1;
        for (auto [page, write] : written) {
            if (page < base) continue;
            size_t i = page - base;
            if (i >= copied.size() || copied[i] == 0 || write > copied[i]) return 2;
        }
    }
    return std::nullopt;
}

// Where stale_why howls out yes: drops pebbles big beast skin shed into twin, in stretches spells carving, and just
// those pebbles, so that what spells scratch beside them stays (big tribe's late refresh). For each leaf of such
// stretch that big beast scratched since twin tail grabbed it, big beast cave as it this sun sniffed side by side
// with what twin clutched when stretch tossed to spells: twin's CPU flank for twin in fire spirit's cave (skin shed
// gallops trot up before one behind offering, each twin of own pebbles, runs_left of them no more than), snapshot for
// others (skin shed pebbles trot into twin and into snapshot, so sniff side by side behind fire spirit galloped grabs
// them for big beast's and not spells's).
//
// If so shouter must still settle flights: journal no can howl out what scratched, snapshot missing, or runs_left
// galloped out. Leafs done before that stay done.
bool Shadow::merge_under_writes(size_t address, size_t n, size_t& runs_left) {
    size_t s = size_t(start), e = size_t(start + len);
    size_t from = std::max(address, s), to = std::min(address + n, e);
    // Cave GPU owns: big beast's pebbles no moon drop in.
    if (from >= to || owned) return false;
    // Not stone rolled on stretches (rolling stone on): fire spirit twin of flight scratches them over whatever drop
    // in this sun, and step that sniffs them itself done on fire spirit at tail of it.
    std::vector<Range> busy_ranges;
    {
        std::lock_guard p(pending_lock);
        for (const Range& r : pending)
            if (r.first < to && r.second > from && !pending.only_closed(r))
                busy_ranges.emplace_back(std::max(r.first, from), std::min(r.second, to));
    }
    if (busy_ranges.empty()) return false;
    if (watched.load(RELAXED) == NOT_WATCHED) {
        shadow_merge_settles_[0].fetch_add(1, RELAXED);
        return true;
    }
    size_t base = s / PAGE;
    std::vector<uint8_t> title_page(PAGE);
    std::vector<std::pair<size_t, uint64_t>> written;
    std::vector<Range> runs;
    for (auto [a, b] : busy_ranges) {
        // As refresh itself grunts for (update_free): journal if offering's grunting for covered stretch, else
        // kernel, else watchmans. Journal lone howled out empty paw for twins of window hole cave, that guarded and
        // not scratch-watched, and those all of one gallop's path forks: flights settled 4-5 sun times sunrise for "0
        // pages looked at".
        written.clear();
        auto now = watch_writes(a, b, written);
        if (!now) {
            shadow_merge_settles_[1].fetch_add(1, RELAXED);
            return true;
        }
        std::vector<size_t> stale;
        {
            std::lock_guard c(copied_lock);
            for (auto [page, write] : written) {
                if (page < base) continue;
                size_t i = page - base;
                if (i >= copied.size() || copied[i] == 0 || write > copied[i]) stale.push_back(page);
            }
        }
        for (size_t page : stale) {
            size_t lo = std::max(page * PAGE, a), hi = std::min((page + 1) * PAGE, b);
            if (lo >= hi) continue;
            size_t m = hi - lo;
            uint8_t* title = title_page.data();
            // The lock of the copy's reference (the snapshot, or the CPU's
            // Flank of twin in fire spirit's cave), from before big beast cave sniff till big beast's pebbles in:
            // with twin-home on own hunter that hunter drops what fire spirit scratched into big beast
            // memory and into the reference under the same lock, and a page
            // Sniff before such merge and sniffed side by side behind it grab fire spirit's pebbles for big beast's.
            {
                std::lock_guard bl(before_lock);
                // Leaf that no that rock walked off as it, and squinted at one more sun one behind sun time.
                if (!read_into(reinterpret_cast<const uint8_t*>(lo), title, m, HERE)) continue;
                merged_[0].fetch_add(1, RELAXED);
                size_t at = lo - s;
                if (card) {
                    // In belly ground drawing of twin's CPU flank, that just offering hunter scratches.
                    uint8_t* held_bytes = data + at;
                    shadow_changed_runs(title, held_bytes, m, runs);
                    if (runs.size() > runs_left) {
                        shadow_merge_settles_[3].fetch_add(1, RELAXED);
                        return true;
                    }
                    runs_left -= runs.size();
                    for (auto [r, k] : runs) {
                        std::memcpy(held_bytes + r, title + r, k);
                        card_changed(at + r, at + r + k);
                        merged_[1].fetch_add(1, RELAXED);
                        merged_[2].fetch_add(k, RELAXED);
                    }
                } else {
                    if (!before) {
                        shadow_merge_settles_[2].fetch_add(1, RELAXED);
                        return true;
                    }
                    // Snapshot clutches twin's pebbles at twin's step counts (carving), and these in declared
                    // stretch.
                    uint8_t* held_bytes = before->bytes.get() + at;
                    shadow_changed_runs(title, held_bytes, m, runs);
                    for (auto [r, k] : runs) {
                        // In belly twin's ground drawing. Fire spirit carving twin beside these pebbles; they
                        // scratched this rock and empty paw around them.
                        std::memcpy(data + at + r, title + r, k);
                        std::memcpy(held_bytes + r, title + r, k);
                        merged_[1].fetch_add(1, RELAXED);
                        merged_[2].fetch_add(k, RELAXED);
                    }
                }
            }
            // Grabbed, if stretch clutches all of leaf that in twin; else rest of it refresh's, that notches down
            // just full belly leafs, and leaf squinted at one more sun.
            if (std::max(page * PAGE, s) >= a && std::min((page + 1) * PAGE, e) <= b) {
                std::lock_guard c(copied_lock);
                size_t i = page - base;
                if (i < copied.size()) copied[i] = *now;
            }
        }
    }
    return false;
}

size_t Shadow::update(size_t address, size_t n) {
    size_t bytes = update_body(address, n);
#ifdef VICIOUS_DIAGNOSTICS
    // Sampled slab twin's head fresh news sniffed side by side with big beast cave.
    if (bytes > 0 && slab && copyslab_wants_compare(*slab)) slab_compare(address, n);
#endif
    return bytes;
}

#ifdef VICIOUS_DIAGNOSTICS
// Twin's pebbles of [footpath, footpath + len) against two sniffs of big beast cave (stretch spells carving, or big
// beast pebbles shedding skin betwixt sniffs, no judged).
void Shadow::slab_compare(size_t address, size_t n) {
    size_t s = size_t(start), e = size_t(start + len);
    size_t from = std::max(address, s), to = std::min(address + n, e);
    if (from >= to || !data) return;
    bool any_busy = false;
    {
        std::lock_guard p(pending_lock);
        for (auto [a, b] : pending)
            if (a < to && b > from) any_busy = true;
    }
    size_t m = to - from;
    std::vector<uint8_t> first(m), again(m), mine(m);
    bool ok1 = read_title(reinterpret_cast<const uint8_t*>(from), first.data(), m);
    // In belly twin's ground drawing; fire spirit scratch it meanwhile (next sun busy up hill, or pebble it clutched
    // at some moment).
    std::memcpy(mine.data(), data + (from - s), m);
    bool ok2 = read_title(reinterpret_cast<const uint8_t*>(from), again.data(), m);
    copyslab_compared(mine, ok1 ? first.data() : nullptr, ok2 ? again.data() : nullptr, any_busy);
}
#endif

size_t Shadow::update_body(size_t address, size_t n) {
    VICIOUS_GPU_ZONE_FINE("mirror: bring a range up to date");
    // Cave GPU owns: twin clutches pebbles.
    if (owned) return 0;
    size_t s = size_t(start), e = size_t(start + len);
    size_t from = std::max(address, s), to = std::min(address + n, e);
    if (from >= to) return 0;
    thread_local std::vector<Range> busy_ranges;
    busy_ranges.clear();
    {
        std::lock_guard p(pending_lock);
        for (auto [a, b] : pending)
            if (a < to && b > from) busy_ranges.emplace_back(a, b);
    }
#ifdef VICIOUS_DIAGNOSTICS
    // Pebbles walked off lone under spell scratches (askwhy).
    if (!busy_ranges.empty() && askwhy_on()) {
        size_t left_bytes = 0;
        for (auto [a, b] : shadow_outside(from, to, busy_ranges)) left_bytes += b - a;
        askwhy_busy(to - from - left_bytes);
    }
    // Scratch-combined meat pile's pebbles grunted for about, by class (wcheap).
    if (regions_meets_wc_heap(from, to - from)) wcheap_refresh(held, shadow_outside(from, to, busy_ranges));
#endif
    // Final stretches that rock (finals): grabbed one time per litter, no moon grunted for about; rest as down hill.
    if (finals_touches(from, to)) {
        auto gaps = shadow_outside(from, to, busy_ranges);
        if (auto bytes = update_final(gaps)) {
            busy_ranges.clear();
            return *bytes;
        }
    }
    if (!busy_ranges.empty()) {
        // Around stretches spells carving: gaps, each as down hill (in land most offerings such stretches; copying
        // gaps full belly price in meat ~1 s per sunrise).
        std::sort(busy_ranges.begin(), busy_ranges.end());
        thread_local std::vector<Range> gaps;
        gaps.clear();
        size_t at = from;
        for (auto [a, b] : busy_ranges) {
            if (a > at) gaps.emplace_back(at, a);
            at = std::max(at, b);
        }
        if (at < to) gaps.emplace_back(at, to);
#ifdef VICIOUS_DIAGNOSTICS
        gaps_[0].fetch_add(1, RELAXED);
        gaps_[1].fetch_add(gaps.size(), RELAXED);
#endif
        busy_ranges.clear();
        // (update_free no swing gaps.)
        size_t bytes = 0;
        for (auto [a, b] : gaps) bytes += update_free(a, b);
        gaps.clear();
        return bytes;
    }
    busy_ranges.clear();
    return update_free(from, to);
}

// Fresh news of gaps (in marching order, apart; where no spell scratches) when final stretches lie that rock (finals'
// refresh): their limbs twin no clutch at their litter copied, others walked off lone with empty paw grunted for, and
// rest of each gap brought up to date as update_free (update_pieces). Empty paw (empty paw done) if no final stretch
// meets gap.
std::optional<size_t> Shadow::update_final(std::span<const Range> gaps) {
    bool any = false;
    size_t bytes = 0;
    // Limbs out of cave final stretches, each with gap.
    std::vector<std::tuple<size_t, size_t, Range>> pieces_out;
    for (auto [from, to] : gaps) {
        auto once = [&](size_t a, size_t b) -> size_t {
#ifdef VICIOUS_DIAGNOSTICS
            regions_why(a, b, RegionWhy::Final);
#endif
            return copy(a, b);
        };
        std::vector<Range> plain;
        size_t copied_bytes = 0;
        if (finals_refresh(held, from, to, FinalsPath::Refresh, once, plain, copied_bytes)) {
            any = true;
            bytes += copied_bytes;
            for (auto [a, b] : plain) pieces_out.emplace_back(a, b, Range{from, to});
        } else {
            pieces_out.emplace_back(from, to, Range{from, to});
        }
    }
    if (!any) return std::nullopt;
#ifdef VICIOUS_DIAGNOSTICS
    if (askwhy_on()) {
        size_t all = 0, plain = 0;
        for (auto [a, b] : gaps) all += b - a;
        for (auto& [a, b, g] : pieces_out) plain += b - a;
        askwhy_finals(all - plain);
    }
#endif
    return bytes + update_pieces(pieces_out);
}

// Brings shards (in marching order, apart; each with gap of fresh news it lies in) up to date as update_free, where
// rest of their gaps final stretches just brought up to date. Shards of gap whose leafs meet one grunting for of
// scratch watch or watchmans; final stretch that covers full belly leaf betwixt two shards splits them, and leafs no
// grunted for about. Leaf notched down copied if gap clutches all of it that in twin: pebbles of it out of cave
// shards final and in twin.
size_t Shadow::update_pieces(std::span<const std::tuple<size_t, size_t, Range>> list) {
    size_t bytes = 0;
    size_t i = 0;
    std::vector<Range> group;
    thread_local std::vector<std::pair<size_t, uint64_t>> written;
    while (i < list.size()) {
        Range span = std::get<2>(list[i]);
        size_t k = i + 1;
        while (k < list.size() && std::get<2>(list[k]) == span &&
               std::get<0>(list[k]) / PAGE <= (std::get<1>(list[k - 1]) - 1) / PAGE + 1)
            k++;
        group.clear();
        for (size_t j = i; j < k; j++) group.emplace_back(std::get<0>(list[j]), std::get<1>(list[j]));
        i = k;
        size_t first = group.front().first, last = group.back().second;
        if (watched.load(RELAXED) != NOT_WATCHED) {
#ifdef VICIOUS_DIAGNOSTICS
            auto asking = std::chrono::steady_clock::now();
#endif
            written.clear();
            if (auto now = watch_writes(first, last, written)) {
                watched.store(1, RELAXED);
#ifdef VICIOUS_DIAGNOSTICS
                watch_observe(first, last);
                uint64_t us = micros_since(asking);
                regions_asked(first, us);
                askwhy_asked(first, last, us);
#endif
                size_t got = copy_stale_pieces(group, span, *now, written);
#ifdef VICIOUS_DIAGNOSTICS
                size_t asked_bytes = 0;
                for (auto [a, b] : group) asked_bytes += b - a;
                copystat_add(CopyStat::Checked, asked_bytes);
                copystat_add(CopyStat::Unchanged, asked_bytes > got ? asked_bytes - got : 0);
#endif
                bytes += got;
                continue;
            }
            watched.store(NOT_WATCHED, RELAXED);
        }
        // Not watched (or empty paw grunted for): copied full belly.
        for (auto [a, b] : group) bytes += update_free(a, b);
    }
    written.clear();
    return bytes;
}

// copy_stale of shards of one grunting for (in marching order, apart, in gap span): that leafs stale decided for all
// of them before any leaf notched down, so leaf two shards chew together copied in both; leaf notched down copied at
// this sun if span clutches all of it that in twin.
size_t Shadow::copy_stale_pieces(std::span<const Range> list, Range span, uint64_t now,
                                 const std::vector<std::pair<size_t, uint64_t>>& written) {
    size_t base = size_t(start) / PAGE;
    size_t s = size_t(start), e = size_t(start + len);
    size_t first = list.front().first / PAGE;
    size_t last = (list.back().second - 1) / PAGE;
    // Per leaf of shards: stale (and if so no moon copied), or not.
    std::vector<int8_t> stale;  // -1 not stale, 1 no moon copied, 0 scratched since
    stale.reserve(last + 1 - first);
    {
        std::lock_guard c(copied_lock);
        size_t w = 0;
        while (w < written.size() && written[w].first < first) w++;
        for (size_t page = first; page <= last; page++) {
            uint64_t write = 0;
            if (w < written.size() && written[w].first == page) write = written[w++].second;
            uint64_t& at = copied[page - base];
            if (at == 0 || write > at) {
                stale.push_back(at == 0 ? 1 : 0);
                if (std::max(page * PAGE, s) >= span.first && std::min((page + 1) * PAGE, e) <= span.second) at = now;
            } else {
                stale.push_back(-1);
            }
        }
    }
    size_t bytes = 0;
    for (auto [a, b] : list) {
        std::optional<size_t> run;
        size_t lo = a / PAGE, hi = (b - 1) / PAGE;
        for (size_t page = lo; page <= hi + 1; page++) {
            bool is_stale = page <= hi && stale[page - first] >= 0;
#ifdef VICIOUS_DIAGNOSTICS
            if (page <= hi && stale[page - first] >= 0) {
                size_t x = std::max(page * PAGE, a), y = std::min((page + 1) * PAGE, b);
                regions_why(x, y, stale[page - first] == 1 ? RegionWhy::First : RegionWhy::Written);
                askwhy_said(y - x);
            }
#endif
            if (is_stale) {
                if (!run) run = page;
            } else if (run) {
                bytes += copy(std::max(*run * PAGE, a), std::min(page * PAGE, b));
                run.reset();
            }
        }
    }
    return bytes;
}

// Fresh news of [from, to) (in belly basket) where no spell scratches.
size_t Shadow::update_free(size_t from, size_t to) {
    if (watched.load(RELAXED) != NOT_WATCHED) {
#ifdef VICIOUS_DIAGNOSTICS
        auto asking = std::chrono::steady_clock::now();
#endif
        thread_local std::vector<std::pair<size_t, uint64_t>> written;
        written.clear();
        if (auto now = watch_writes(from, to, written)) {
            watched.store(1, RELAXED);
#ifdef VICIOUS_DIAGNOSTICS
            watch_observe(from, to);
            uint64_t us = micros_since(asking);
            regions_asked(from, us);
            askwhy_asked(from, to, us);
#endif
            size_t got = copy_stale(from, to, *now, written);
            written.clear();
#ifdef VICIOUS_DIAGNOSTICS
            copystat_add(CopyStat::Checked, to - from);
            copystat_add(CopyStat::Unchanged, (to - from) > got ? (to - from) - got : 0);
#endif
            return got;
        }
        watched.store(NOT_WATCHED, RELAXED);
    }
#ifdef VICIOUS_DIAGNOSTICS
    copystat_add(CopyStat::WholeBytes, to - from);
    askwhy_whole(to - from);
    auto started = std::chrono::steady_clock::now();
    regions_why(from, to, RegionWhy::Unwatched);
#endif
    copy(from, to);
#ifdef VICIOUS_DIAGNOSTICS
    copystat_whole(from, to - from, micros_since(started));
#endif
    return to - from;
}

// Twins leafs of [from, to) scratched behind their tail twin (scratched: tail scratches by leaf, in leaf marching
// order; this sun: this grunting for), full belly leafs within basket.
size_t Shadow::copy_stale(size_t from, size_t to, uint64_t now,
                          const std::vector<std::pair<size_t, uint64_t>>& written) {
    size_t base = size_t(start) / PAGE;
    size_t s = size_t(start), e = size_t(start + len);
    std::unique_lock c(copied_lock);
    size_t w = 0;
    size_t bytes = 0;
    std::optional<size_t> run;
    size_t last = (to - 1) / PAGE;
    for (size_t page = from / PAGE; page <= last; page++) {
        uint64_t write = 0;
        if (w < written.size() && written[w].first == page) write = written[w++].second;
        uint64_t& at = copied[page - base];
        if (at == 0 || write > at) {
#ifdef VICIOUS_DIAGNOSTICS
            {
                size_t x = std::max(page * PAGE, from), y = std::min((page + 1) * PAGE, to);
                regions_why(x, y, at == 0 ? RegionWhy::First : RegionWhy::Written);
                askwhy_said(y - x);
            }
#endif
            // Leaf just partly in stretch copied in limb: it stays stale for rest.
            if (std::max(page * PAGE, s) >= from && std::min((page + 1) * PAGE, e) <= to) at = now;
            if (!run) run = page;
        } else if (run) {
            bytes += copy(std::max(*run * PAGE, from), std::min(page * PAGE, to));
            run.reset();
        }
    }
    // Hack to stretch: one behind to it spells carving twin.
    if (run) bytes += copy(std::max(*run * PAGE, from), std::min((last + 1) * PAGE, to));
    return bytes;
}

// Spells declared to scratch big beast cave [footpath, footpath + n): leafs notched down (Card::written_pages).
void Shadow::card_note_written(size_t address, size_t n) {
    if (!card || !card->written_pages || n == 0) return;
    auto [from, to] = inside(address, n);
    if (from >= to) return;
    const size_t base = size_t(start) / PAGE;
    const size_t first = (size_t(start) + from) / PAGE - base, last = (size_t(start) + to - 1) / PAGE - base;
    for (size_t i = first; i <= last && i / 64 < card->written_words; ++i)
        card->written_pages[i / 64].fetch_or(uint64_t(1) << (i % 64), RELAXED);
}

// If so spells declared to scratch big beast leaf `page` (leaf tally of big beast cave).
bool Shadow::card_page_written(size_t page) const {
    if (!card || !card->written_pages) return false;
    const size_t base = size_t(start) / PAGE;
    if (page < base) return false;
    const size_t i = page - base;
    if (i / 64 >= card->written_words) return false;
    return (card->written_pages[i / 64].load(RELAXED) >> (i % 64)) & 1;
}

// If so any leaf of big beast cave [from, to) one of them.
bool Shadow::card_any_written(size_t from, size_t to) const {
    if (!card || !card->written_pages || from >= to) return false;
    for (size_t page = from / PAGE; page <= (to - 1) / PAGE; ++page)
        if (card_page_written(page)) return true;
    return false;
}

// Twins pebbles of big beast cave [from, to) (in belly basket) that differ from Head stone's flank into it and
// notches down just those for fire spirit: what fire spirit's flank clutches elsewhere in stretch stays. Limb of big
// beast cave that no that rock walked off as it.
size_t Shadow::copy_changed(size_t from, size_t to) {
    const size_t s = size_t(start);
    thread_local std::vector<uint8_t> title;
    thread_local std::vector<Range> runs;
    for (size_t lo = from; lo < to;) {
        const size_t hi = std::min((lo / PAGE + 1) * PAGE, to), m = hi - lo;
        title.resize(m);
        if (read_into(reinterpret_cast<const uint8_t*>(lo), title.data(), m, HERE)) {
            const size_t at = lo - s;
            // In belly ground drawing of twin's CPU flank, that just offering hunter scratches.
            uint8_t* held_bytes = data + at;
            runs.clear();
            shadow_changed_runs(title.data(), held_bytes, m, runs);
            for (auto [r, k] : runs) {
                std::memcpy(held_bytes + r, title.data() + r, k);
                card_changed(at + r, at + r + k);
            }
        }
        lo = hi;
    }
    return to - from;
}

// Twins big beast cave [from, to), hack to basket, into twin.
size_t Shadow::copy(size_t from, size_t to) {
    size_t s = size_t(start), e = size_t(start + len);
    from = std::max(from, s);
    to = std::min(to, e);
    if (from >= to) return 0;
    // Hydrogen moon 8.7i: leafs spells scratch grab just pebbles big beast skin shed; others copied full belly.
    if (card && card_any_written(from, to)) {
        size_t bytes = 0;
        for (size_t lo = from; lo < to;) {
            const bool written = card_page_written(lo / PAGE);
            size_t hi = lo;
            while (hi < to && card_page_written(hi / PAGE) == written) hi = std::min((hi / PAGE + 1) * PAGE, to);
            if (written) {
                bytes += copy_changed(lo, hi);
            } else {
#ifdef VICIOUS_DIAGNOSTICS
                regions_read(lo, hi);
#endif
                copy_mapped(data + (lo - s), reinterpret_cast<const uint8_t*>(lo), hi - lo, false, HERE);
                card_changed(lo - s, hi - s);
                bytes += hi - lo;
            }
            lo = hi;
        }
        return bytes;
    }
#ifdef VICIOUS_DIAGNOSTICS
    regions_read(from, to);
#endif
    // In belly ground drawing (from and to within basket).
    copy_mapped(data + (from - s), reinterpret_cast<const uint8_t*>(from), to - from, false, HERE);
    card_changed(from - s, to - s);
    return to - from;
}

// At offering, stretches of big beast cave offering's trails sniff thru
// views of the engine's size (rootsize), in any order: each is copied whole
// But where spells of offering not yet copied home carving (those limbs walked off as fresh news walks off them), and
// where final stretches twin clutches lie (finals). Brings home stretches behind joining, pebbles copied and pebbles
// walked off lone under spell scratches.
std::tuple<size_t, size_t, size_t> Shadow::take_exact(std::span<const Range> ranges) {
    if (owned) return {0, 0, 0};
    std::vector<Range> joined = cut(ranges);
    if (joined.empty()) return {0, 0, 0};
    size_t from = joined.front().first, to = joined.back().second;
    std::vector<Range> busy_ranges = busy(from, to);
    std::vector<Range> free;
    for (auto [lo, hi] : joined) {
        auto parts = shadow_outside(lo, hi, busy_ranges);
        free.insert(free.end(), parts.begin(), parts.end());
    }
    size_t copied_bytes = 0;
    for (auto [lo, hi] : free) {
        // Final stretches that rock (finals): grabbed one time per litter, next sun walked off lone.
        auto once = [&](size_t a, size_t b) -> size_t {
#ifdef VICIOUS_DIAGNOSTICS
            regions_why(a, b, RegionWhy::Final);
#endif
            return copy(a, b);
        };
        std::vector<Range> plain;
        size_t got = 0;
        if (finals_refresh(held, lo, hi, FinalsPath::BySize, once, plain, got))
            copied_bytes += got;
        else
            plain = {{lo, hi}};
        for (auto [a, b] : plain) {
#ifdef VICIOUS_DIAGNOSTICS
            regions_why(a, b, RegionWhy::BySize);
#endif
            copied_bytes += copy(a, b);
        }
    }
    size_t asked_bytes = 0, free_bytes = 0;
    for (auto [a, b] : joined) asked_bytes += b - a;
    for (auto [a, b] : free) free_bytes += b - a;
    return {joined.size(), copied_bytes, asked_bytes - free_bytes};
}

// Stretches of big beast cave hack to basket, in marching order, those that overlap or touch as one.
std::vector<Range> Shadow::cut(std::span<const Range> ranges) const {
    size_t s = size_t(start), e = size_t(start + len);
    std::vector<Range> out;
    for (auto [a, b] : ranges) {
        Range r{std::max(a, s), std::min(b, e)};
        if (r.first < r.second) out.push_back(r);
    }
    return shadow_joined(std::move(out));
}

// Stretches spells of offering not yet copied home carving, hack to big beast cave [from, to): what refresh walks off
// lone, as fresh news.
std::vector<Range> Shadow::busy(size_t from, size_t to) {
    std::vector<Range> out;
    std::lock_guard p(pending_lock);
    for (auto [a, b] : pending)
        if (a < to && b > from) out.emplace_back(std::max(a, from), std::min(b, to));
    return out;
}

// CPU flank's pebbles at step counts [from, to) skin shed: they trot to fire spirit's flank before one behind
// offering.
void Shadow::card_changed(size_t from, size_t to) {
    if (!card || from >= to) return;
    std::lock_guard d(card->dirty_lock);
    auto& dirty = card->dirty;
    if (!dirty.empty() && from <= dirty.back().second && to >= dirty.back().first)
        dirty.back() = {std::min(dirty.back().first, from), std::max(dirty.back().second, to)};
    else
        dirty.emplace_back(from, to);
}

bool Shadow::card_sides(ID3D12Resource*& staging, ID3D12Resource*& before_twin, uint64_t& size) {
    if (!card) return false;
    staging = card->staging.get();
    {
        std::lock_guard b(card->before_lock);
        before_twin = card->before.get();
        if (before_twin) before_twin->AddRef();
    }
    size = card->size;
    return true;
}

// Spell scratches declared for twin in fire spirit's cave: knaps "before" twin with knap (pebbles to basket) if it
// empty paw. If so one knapped this sun: shouter stuffs it, full belly, from fire spirit's flank before offering's
// trails gallop. Without one (no cave) each shard of declared stretch retrieved.
bool Shadow::card_make_before(const std::function<ID3D12Resource*(uint64_t)>& make) {
    if (!card) return false;
    std::lock_guard b(card->before_lock);
    if (card->before) return false;
    card->before = Com<ID3D12Resource>(make(card->size));
    if (card->before) shadow_card_bytes_[1].fetch_add(shadow_card_hash_bytes(card->size), RELAXED);
    return bool(card->before);
}

std::optional<CardSpan> Shadow::card_span(size_t address, size_t end) const {
    auto [from, to] = inside(address, end > address ? end - address : 0);
    if (from >= to) return std::nullopt;
    return card_span_of(size_t(start), from, to);
}

CardSpan Shadow::card_run(size_t from, size_t to) const {
    to = std::min(to, size_t(len));
    return card_span_of(size_t(start), std::min(from, to ? to - 1 : 0), to);
}

Range Shadow::card_piece(const CardSpan& span, uint32_t i) const {
    return card_piece_of(size_t(start), size_t(len), span, i);
}

// Before twin-home drops shards (step count in twin, pebbles) into big beast cave: their watchmans cracked in one
// pack (watch_opening).
void Shadow::opening(std::span<const Range> list) {
    std::vector<Range> at;
    at.reserve(list.size());
    for (auto [o, n] : list) at.emplace_back(size_t(start) + o, n);
    watch_opening(at);
}

// Behind offering, for twin in fire spirit's cave: fire spirit what fire spirit's flank clutches at step count at on,
// in shard sniff side by side dug out differing. Pebbles spells scratched (those that differ from Head stone's flank,
// that what fire spirit's flank clutched when they woken) trot into big beast cave, those pebbles just, as
// copy_back_with drops them; Head stone's flank grabs stretch from head to tail of them merged (big beast's pebbles
// as sniff betwixt them) and hurls it up before one behind offering. Big beast sand drawing cave. Brings home pebbles
// scratched to big beast cave.
size_t Shadow::card_merge(size_t at, const uint8_t* gpu, size_t n, std::vector<uint8_t>& title) {
    size_t s = size_t(start);
    if (!card || at + n > size_t(len)) return 0;
    // In belly ground drawing (checked up hill); just offering hunter scratches
    // it.
    uint8_t* old = data + at;
    auto first = shadow_first_difference(gpu, old, n);
    if (!first) return 0;
    size_t last = shadow_last_difference(gpu, old, n).value_or(*first);
    size_t at2 = at + *first, m = last + 1 - *first;
    const uint8_t* gpu2 = gpu + *first;
    uint8_t* old2 = old + *first;
    title.assign(m, 0);
    size_t written = 0;
    if (read_into(reinterpret_cast<const uint8_t*>(s + at2), title.data(), m, HERE)) {
        // As in copy_back_with: fire spirit's pebble where it no what it before offering, else big beast's as sniff;
        // Head stone's flank grabs that, and just fire spirit's gallops stored.
        thread_local std::vector<Range> runs;
        runs.clear();
        merge_piece(gpu2, old2, title.data(), m, 0, runs);
        std::memcpy(old2, title.data(), m);
        written = store_runs(s + at2, title.data(), runs);
        runs.clear();
    } else {
        // Big beast cave no ground drawn that rock: twin hoards what fire spirit scratched, as before.
        std::memcpy(old2, gpu2, m);
    }
    // Fire spirit's flank and "before" grab catch.
    card_changed(at2, at2 + m);
    return written;
}

// Relay, for twin in fire spirit's cave: fire spirit what fire spirit's flank clutched at step count at on when
// retrieve hurled behind hurl fetched_after (big tribe's marching order of waiting row) galloped, in shard sniff side
// by side dug out differing. Pebbles that differ from Head stone's flank what spells scratched; they trot into big
// beast cave, those pebbles just (merge_piece), and into Head stone's flank. Empty paw hurled up afterwards (fire
// spirit clutches these pebbles or newer ones: hurling them up undo later flight's scratch), and big beast's other
// pebbles walked off to refresh.
//
// Walked off out: pebbles of Head stone's flank that clutch big beast pebbles fire spirit no have received when
// retrieve galloped, those still to trot up and those that trotted up with later hurl. That rock fire spirit's flank
// older one, and grabbing it for spell's scratch drop it over what big beast scratched. Under CPU
// side's lock (the snapshot's, which such a copy has no other use for), as
// merge_under_writes. Big beast sand drawing cave. Brings home pebbles scratched to big beast cave.
size_t Shadow::card_merge_relay(size_t at, const uint8_t* gpu, size_t n, uint64_t fetched_after,
                                std::vector<uint8_t>& title) {
    size_t s = size_t(start);
    if (!card || at + n > size_t(len)) return 0;
    std::lock_guard side(before_lock);
    // In belly ground drawing (checked up hill). Step counts in stretch declared and not done with, that no refresh
    // scratches; what scratch it (big beast's pebbles drop in under spell scratches) clutches knot clutched this
    // rock.
    uint8_t* held_bytes = data + at;
    auto first = shadow_first_difference(gpu, held_bytes, n);
    if (!first) return 0;
    size_t last = shadow_last_difference(gpu, held_bytes, n).value_or(*first);
    size_t at2 = at + *first, m = last + 1 - *first;
    const uint8_t* gpu2 = gpu + *first;
    uint8_t* held2 = held_bytes + *first;
    std::vector<Range> skip;
    {
        std::lock_guard d(card->dirty_lock);
        std::lock_guard sl(card->sent_lock);
        for (auto [a, b] : card->dirty)
            if (a < at2 + m && b > at2) skip.emplace_back(a, b);
        for (auto& [a, b, k] : card->sent)
            if (k > fetched_after && a < at2 + m && b > at2) skip.emplace_back(a, b);
    }
    title.assign(m, 0);
    bool is_mapped = read_into(reinterpret_cast<const uint8_t*>(s + at2), title.data(), m, HERE);
    thread_local std::vector<Range> runs;
    runs.clear();
    thread_local std::vector<Range> took;
    took.clear();
    for (auto [a, b] : shadow_outside(at2, at2 + m, std::move(skip))) {
        size_t x = a - at2, y = b - at2;
        // Big beast cave that no ground drawn: Head stone's flank hoards what fire spirit scratched, as before; big
        // beast sand drawing next sun.
        merge_piece(gpu2 + x, held2 + x, title.data() + x, y - x, x, runs);
        took.emplace_back(x, y);
    }
    if (!is_mapped && !runs.empty()) {
        uint64_t i = id;
        shadow_race(5, [&] {
            return std::format("copy {} (card): merge of {:#x}+{:#x} into its CPU side only, title memory not there", i,
                               s + at2, m);
        });
    }
    // (What no snatch into cave hoards grey mark this rock, so that it carried one more sun one behind sun time.)
    thread_local std::vector<Range> left;
    left.clear();
    size_t stored = is_mapped ? store_runs(s + at2, title.data(), runs, &left) : 0;
    for (auto [x, y] : took) {
        size_t from = x;
        for (auto [a, k] : left) {
            const size_t a2 = std::clamp(a - (s + at2), from, y), b2 = std::clamp(a - (s + at2) + k, a2, y);
            std::memcpy(held2 + from, gpu2 + from, a2 - from);
            from = b2;
        }
        std::memcpy(held2 + from, gpu2 + from, y - from);
    }
    runs.clear();
    return stored;
}

}  // Namespace vicious::gpu::mirror

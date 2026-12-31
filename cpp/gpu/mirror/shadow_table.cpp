// Stone tables that dig out and hoard big tribe twins: big beast baskets by dawn and hide with their twins one time
// knapped (knapped on head swing, no knot clutched as big tribe knaps them), holes of big beast cave out of cave
// baskets, echos hunter hoards for fed meat pile, carry ups of grabbed baskets and basket things squatting for
// offering, and cave scratch.
#include "gpu/mirror/shadow.h"

#include <chrono>
#include <map>
#include <unordered_map>

#include "bridge/gpurt.h"
#include "core/clock.h"
#include "core/readerslock.h"
#include "core/steps.h"
#include "core/tally.h"

namespace vicious::gpu::mirror {

namespace {

constexpr const char* TARGET = "vicious_gpu::shadow";
constexpr auto RELAXED = std::memory_order_relaxed;
constexpr size_t PAGE = SHADOW_PAGE;
constexpr size_t POOL_COPIES = 2;

uint64_t round16(uint64_t n) { return (n + 15) & ~uint64_t(15); }

void fetch_min(std::atomic<uint64_t>& a, uint64_t v) {
    uint64_t cur = a.load(RELAXED);
    while (v < cur && !a.compare_exchange_weak(cur, v, RELAXED)) {
    }
}

using core::raise_to;

void stage_changed(uint64_t start, uint64_t end) { vicious_gpu_stage_changed(start, end); }

// Big tribe's note_used: moment, stored just if it dragged (most grunts for dig out it notched down).
void note_used(std::atomic<uint64_t>& used) {
    uint64_t now = vicious_gpu_moment();
    if (used.load(RELAXED) != now) used.store(now, RELAXED);
}

// Big tribe's long_ago: if so moment lies no less than blinks blinks and sunrises sunrises home.
bool long_ago(uint64_t moment, uint64_t ms, uint64_t frames) {
    uint64_t now = vicious_gpu_moment();
    uint64_t a = now & 0xffffffff, b = moment & 0xffffffff;
    uint64_t tenths = a > b ? a - b : 0;
    uint64_t fa = now >> 32, fb = moment >> 32;
    return (fa > fb ? fa - fb : 0) >= frames && tenths * 100 >= ms;
}

void trail(const std::string& text) {
    vicious_gpu_host_trail(reinterpret_cast<const uint8_t*>(text.data()), text.size());
}

// ---- the table of title buffers

struct Entry {
    uint64_t end = 0;
    ShadowRef shadow;
    // Basket of scratch-combined meat pile GPU owns (wcheap): twin knapped in fire spirit's cave, no moon from big
    // beast cave.
    bool taken = false;
    // Of such basket: big beast cave clutches pebbles CPU scratched (initial data, scratch knot stone rolled on) that
    // trot up to twin one time it knapped.
    bool upload = false;
    // Basket thing of bufobj, in class or not: as in class twin shadow_uploaded_copy's, knapped at head swing; one
    // time it walked off class, mirrored twin.
    ObjectRef object;
};

using Key = std::pair<uint64_t, size_t>;
using Buffers = std::map<Key, Entry>;

constexpr size_t RESOURCE_MOST = SIZE_MAX;

// Big beast baskets by (dawn footpath, hide), with their twin one time knapped. Sniff by each lookup (shadow_find) of
// each bone noting hunter; scratched where carving registered, removed or reclassed, or twin knapped or wave on trot:
// sniff some 10,000 sun times sunrise by each bone noting hunter, scratched some 50 sun times.
core::ReadersLock buffers_lock_;
Buffers buffers_;

// How many moons stone table of big beast baskets cracked for shed skin.
std::atomic<uint64_t> opened_{0};

// Twins this hunter knapped.
thread_local uint64_t made_here_ = 0;

// Grab of stone table.
template <bool WRITE>
class Table {
public:
    Table() {
        if constexpr (WRITE) {
            buffers_lock_.lock();
            // Under the lock, before anything changes: an answer a thread
            // Hoarded (KeptAnswer) tossed no more.
            opened_.fetch_add(1, std::memory_order_release);
        } else {
            buffers_lock_.lock_shared();
        }
        held_ = true;
    }
    Table(const Table&) = delete;
    Table& operator=(const Table&) = delete;
    ~Table() { unlock(); }
    void unlock() {
        if (!held_) return;
        held_ = false;
        if constexpr (WRITE)
            buffers_lock_.unlock();
        else
            buffers_lock_.unlock_shared();
    }
    Buffers& map() const { return buffers_; }

private:
    bool held_ = false;
};

using TableRead = Table<false>;
using TableWrite = Table<true>;

// Carvings that dawn at or down hill footpath, trotting down, no more than most of them: f(bone key, carving) brings
// home yes to freeze.
template <typename M, typename F>
void down_from(M& map, uint64_t address, size_t most, F&& f) {
    auto it = map.upper_bound(Key{address, RESOURCE_MOST});
    size_t n = 0;
    while (it != map.begin() && n < most) {
        --it;
        n++;
        if (f(it->first, it->second)) return;
    }
}

// Carvings that dawn down hill dusk, trotting down, no more than most of them.
template <typename M, typename F>
void down_below(M& map, uint64_t end, size_t most, F&& f) {
    auto it = map.lower_bound(Key{end, 0});
    size_t n = 0;
    while (it != map.begin() && n < most) {
        --it;
        n++;
        if (f(it->first, it->second)) return;
    }
}

// Carvings that dawn at dawn, any hide.
template <typename M, typename F>
void at_start(M& map, uint64_t start, F&& f) {
    for (auto it = map.lower_bound(Key{start, 0}); it != map.end() && it->first.first == start; ++it)
        if (f(it->first, it->second)) return;
}

// ---- the answers a thread keeps
//
// Echo of lookup hunter hoards: as stone table as it (cracked), each grunt for [footpath, dusk) with from <= footpath
// < till and dusk <= this dusk digs out same basket, whose twin twin, fed meat pile's.
//
// Echo clutches twin (counted on this hunter lone): grunt for it echos grabs tally of hunter's and scratches empty
// paw other hunter sniffs. Twin stone table wave on trot stays with hunter till one behind grunt for no echo meets:
// no more than KEPT twins, with hunter that grunts for no more.
//
// Why span echos alike (holding_span): basket that clutches grunt for head, trotting down from grunt for's footpath
// among baskets that dawn at or down hill it, that dusks at or past grunt for's dusk. From from to till baskets that
// dawn at or down hill footpath same ones in same marching order, and those passed over before holder dusk at or down
// hill from, so they clutch no grunt for that wakes that rock.
struct KeptAnswer {
    uint64_t opened = 0, from = 0, until = 0, end = 0;
    ShadowRef copy;
};

constexpr size_t KEPT = 4;

struct KeptAnswers {
    std::vector<KeptAnswer*> list;
    size_t next = 0;
    ~KeptAnswers() {
        for (KeptAnswer* k : list) delete k;
    }
    // Waves on trot echos stone table's shed skin lain down.
    void retain(uint64_t opened) {
        std::erase_if(list, [&](KeptAnswer* k) {
            if (k->opened == opened) return false;
            delete k;
            return true;
        });
    }
};

thread_local KeptAnswers kept_answers_;

#ifdef VICIOUS_DIAGNOSTICS
// Grunts for for fed meat pile grunted back by hoarded echo, and by stone table.
std::atomic<uint64_t> kept_asks_[2];
// opened_ at tail smoke sign.
std::atomic<uint64_t> opened_seen_{0};
// Twins lookup knapped and wave on trot since other hunter stored one head, or carving skin shed meanwhile.
std::atomic<uint64_t> lost_{0};
#endif

// Hoarded echo of shouting at hunter for [footpath, dusk), if one tosses it.
KeptAnswer* kept(uint64_t address, uint64_t end) {
    uint64_t opened = opened_.load(std::memory_order_acquire);
    for (KeptAnswer* k : kept_answers_.list)
        if (k->opened == opened && k->from <= address && address < k->until && end <= k->end) return k;
    return nullptr;
}

// Shouting at hunter hoards echo, and waves on trot echos stone table's shed skin lain down, with their twins; with
// empty paw lain down and no plant loose, in plant of oldest.
void keep(KeptAnswer* answer) {
    KeptAnswers& a = kept_answers_;
    a.retain(answer->opened);
    if (a.list.size() < KEPT) {
        a.list.push_back(answer);
    } else {
        a.next %= KEPT;
        delete a.list[a.next];
        a.list[a.next] = answer;
        a.next = (a.next + 1) % KEPT;
    }
}

// ---- the windows outside buffers

// Twins of big beast cave out of cave baskets, by (dawn, length).
std::mutex loose_lock_;
std::map<std::pair<uint64_t, uint64_t>, ShadowRef> loose_;

// Big beasts also swing cave out of cave any basket thing as GPU cave (
// title's interface vertices, from its own allocator). Such memory gets
// Twins of aligned holes it touches. Hole empty paw call sounds any more wave on trot (shadow_let_go_idle). Shortcut:
// hole 4 MiB but little of it sniff (cave scratch howls out how much ever grunted for for, and how much ever copied):
// 803 holes clutched 3.3 GB in one gallop's gameplay, and all that ever grunted for for in them lay within 1.6 GB; of
// one gallop's 3,236 MB of holes, 1,988 MB ever copied, and 513 of 782 holes (2,052 MB) grunted for for without
// length, root window hole that sniffs from footpath to hole's dusk. Hack on 256 KiB grid, holes of paint strokes
// that tied other stretches of same cave each copied their stretch: 350 MB copied per sunrise against 120 MB, 7,087
// scratch-watch askings against 2,600, and 5,263 holes (4.5 GB) wave on trot in two minutes against 393 in full belly
// gallop.
constexpr uint64_t WINDOW = 4 << 20;
// Grunt for without length this near to hole's dusk grabs one behind cell too: root window hole sniffs on from
// footpath, and what lay past dusk sniff as zeros (rolling beast's points and directions: black bodywork).
constexpr uint64_t WINDOW_REACH = 64 << 10;

// Hole (dawn, pebbles) of big beast cave for grunt for of [footpath, dusk) on grid of grid pebbles.
std::pair<uint64_t, uint64_t> window_of(uint64_t address, uint64_t end, uint64_t grid) {
    uint64_t start = address & ~(grid - 1);
    uint64_t top = (end + grid - 1) / grid * grid;
    return {start, top - start};
}

// Pebbles holes (dawn, pebbles; in marching order of dawn) lie over, each pebble one time.
template <typename It>
uint64_t cover(It first, It last) {
    uint64_t covered = 0, reached = 0;
    for (; first != last; ++first) {
        auto [start, bytes] = first->first;
        uint64_t end = start + bytes;
        if (end > reached) {
            covered += end - std::max(start, reached);
            reached = end;
        }
    }
    return covered;
}

// ---- the first 64 KiB
//
// Head 64 KiB of footpath space: no moon ground drawn on Holes (nor under Wine), and no big beast cave on old cave.
//
// Grunt for for big beast cave that rock out of cave any basket snatches no twin, nor grunt for out of cave baskets
// whose hole wake that rock (loose): shouter next sun what it for cave with no twin (window hole walked off empty
// paw, corner stone basket unbound, indexed paint stroke let fall), and root never changing stone basket or spell
// hide window hole that rock tied to basket of zeros (shadow_zeros): what empty paw window hole sniffs. Such grunt
// for else knap 4 MiB hole at 0, whose pebbles whatever big tribe from 0x10000 on (on Wine hunter's stone stack,
// sniff thru watchman leaf).
//
// One gallop: hole at 0 refreshed 0.4-3.1 sun times sunrise, each sun time all 4 MiB from 0 (1.6-13 MB sunrise, 1-45
// blinks): just root spell hide window hole brings twin up to date from footpath to twin's dusk (paint stroke's
// root_view), so that root window hole at footpath 0. Grunts for lice hunt named at 0 (lengths 0, 1, 32, 80, 96 and
// 480), at 2 (480) and at 7
// (48).
constexpr uint64_t NULL_PAGE = 0x10000;

#ifdef VICIOUS_DIAGNOSTICS
// Grunts for in head 64 KiB out of cave any basket, by where in our code they knapped (shouter of shadow_find): head
// of each plant howled out with footpath and length, next sun each power of two.
void say_null_ask(uint64_t address, uint64_t len, std::string_view file, uint32_t line) {
    static std::mutex lock;
    static std::vector<std::tuple<const char*, uint32_t, uint64_t>> said;
    uint64_t times = 0;
    {
        std::lock_guard g(lock);
        auto it = std::find_if(said.begin(), said.end(),
                               [&](const auto& s) { return std::get<0>(s) == file.data() && std::get<1>(s) == line; });
        if (it != said.end())
            times = ++std::get<2>(*it);
        else {
            said.emplace_back(file.data(), line, 1);
            times = 1;
        }
    }
    if ((times & (times - 1)) != 0) return;
    logf(Level::Warn, TARGET,
         "host copy: of title memory asked for in the first 64 KiB, or outside buffers where its window would begin "
         "there, none is made address={:#x} len={} times={} asked_at={}:{}",
         address, len, times, file, line);
}
#endif

// ---- where a buffer is found

// Innermost big beast basket clutching [footpath, dusk): as lookup digs out it, among 64 that dawn at or down hill
// footpath.
std::optional<Key> holding(Buffers& map, uint64_t address, uint64_t end) {
    std::optional<Key> out;
    down_from(map, address, 64, [&](const Key& k, const Entry& e) {
        if (e.end >= end) {
            out = k;
            return true;
        }
        return false;
    });
    return out;
}

// Outermost registered big beast basket of picture magic meat pile that clutches basket bone key, as [dawn, dusk):
// meat pile's own big beast basket (big beast's hide over transient pond, sunrise meat piles and ponds), in belly
// that each other basket of meat pile lies. Empty paw if bone key no in picture magic meat pile.
std::optional<std::pair<uint64_t, uint64_t>> heap_buffer(Buffers& map, const Key& key) {
    auto at = map.find(key);
    if (at == map.end()) return std::nullopt;
    uint64_t end = at->second.end;
    if (!regions_in_graphics_heap(size_t(key.first), size_t(end))) return std::nullopt;
    std::optional<std::pair<uint64_t, uint64_t>> best;
    for (auto it = map.begin(); it != map.end() && it->first <= Key{key.first, RESOURCE_MOST}; ++it) {
        uint64_t s = it->first.first, e = it->second.end;
        if (e < end || !regions_in_graphics_heap(size_t(s), size_t(e))) continue;
        if (!best || s < best->first || (s == best->first && e > best->second)) best = std::make_pair(s, e);
    }
    return best;
}

// Clutching, with span of footpaths whose grunts for lying down at or down hill holder's dusk dig out same holder as
// stone table as it (KeptAnswer): from dawn of head basket at or down hill footpath, or furthest dusk of baskets
// passed over if that higher, up to dawn of one behind basket up hill footpath.
std::optional<std::tuple<Key, uint64_t, uint64_t>> holding_span(Buffers& map, uint64_t address, uint64_t end) {
    std::optional<uint64_t> from;
    uint64_t passed = 0;
    std::optional<std::tuple<Key, uint64_t, uint64_t>> out;
    down_from(map, address, 64, [&](const Key& k, const Entry& e) {
        if (!from) from = k.first;
        if (e.end >= end) {
            auto next = map.upper_bound(Key{address, RESOURCE_MOST});
            uint64_t until = next == map.end() ? UINT64_MAX : next->first.first;
            out = std::make_tuple(k, std::max(*from, passed), until);
            return true;
        }
        passed = std::max(passed, e.end);
        return false;
    });
    return out;
}

#ifdef VICIOUS_DIAGNOSTICS
// Lice hunt of shadow_view_extent and of holes out of cave baskets in two meat piles.
namespace padded {

// Window holes dug out by their basket hack to bigness, by pebbles hack (1 to 15); walked off to padded width: not
// basket rounded up to 16 B, window hole's elements past basket's dusk; hack with other basket registered in pebbles
// walked off out; holes out of cave baskets knapped for grunts for in two meat piles.
constexpr size_t CUT = 0, NOT_PADDED = 16, READ_PAST = 17, TAIL_HELD = 18, WINDOWS = 19, N = 20;
std::atomic<uint64_t> counts[N];
std::mutex last_lock;
std::array<uint64_t, N> last{};

using Chain = std::array<uint64_t, WRITERS_DEPTH>;
struct ChainHash {
    size_t operator()(const Chain& c) const noexcept {
        size_t h = 0;
        for (uint64_t f : c) h = h * 0x100000001B3ull ^ std::hash<uint64_t>()(f);
        return h;
    }
};
// Per creation chain of basket hack to (zeros: basket of API's):
// views cut, distinct buffers, the most bytes cut.
struct Site {
    uint64_t views = 0, buffers = 0, most = 0;
};
std::mutex sites_lock;
std::unordered_map<Chain, Site, ChainHash> sites;
// Baskets (dawn, pebbles) hack to so far, no more than BUFFERS_MOST.
std::mutex cut_to_lock;
std::unordered_set<Range, RangeHash> cut_to;
constexpr size_t BUFFERS_MOST = 1 << 16;

void seen(uint64_t base, uint64_t len, uint64_t width, bool padded_, bool inside, bool tail_held,
          const std::optional<Chain>& chain) {
    if (!padded_) {
        counts[NOT_PADDED].fetch_add(1, RELAXED);
        return;
    }
    if (!inside) {
        counts[READ_PAST].fetch_add(1, RELAXED);
        return;
    }
    uint64_t cut = width - len;
    counts[CUT + cut].fetch_add(1, RELAXED);
    if (tail_held) counts[TAIL_HELD].fetch_add(1, RELAXED);
    bool fresh = false;
    {
        std::lock_guard g(cut_to_lock);
        fresh = cut_to.size() < BUFFERS_MOST && cut_to.insert({size_t(base), size_t(len)}).second;
    }
    std::lock_guard g(sites_lock);
    Site& site = sites[chain.value_or(Chain{})];
    site.views++;
    site.buffers += fresh ? 1 : 0;
    site.most = std::max(site.most, cut);
}

void window_made() { counts[WINDOWS].fetch_add(1, RELAXED); }

}  // Namespace padded
#endif

// Pup twins grunted for for this sunrise, by placement (shadow_small_).
void note_small(Shadow* s) {
    if (!s->owned && !s->mapped && ((s->len + 0xFFFF) & ~uint64_t(0xFFFF)) < CARD_LEAST) {
        // Sniff head: most grunts for dig out it notched down (put away each sun time knapped each tying hunter
        // scratch twin's scratch).
        uint64_t frame = frame_current();
        if (s->seen.load(RELAXED) != frame && s->seen.exchange(frame, RELAXED) != frame)
            shadow_small_[s->card ? 1 : 2].fetch_add(1, RELAXED);
    }
}

// ---- the uploads of taken buffers and buffer objects

// Carry ups squatting, and carry up cave they hack from.
std::mutex sends_lock_;
std::vector<OwnedSend> sends_;
// If so sends_ clutch any (grunted for at each offering).
std::atomic<bool> owned_waiting_{false};

// Carry ups of grabbed baskets's pebbles since dawn, by Carry up: tally and pebbles each, next sun those that dug out
// no carry up basket.
std::atomic<uint64_t> owned_uploads_[5];

#ifdef VICIOUS_DIAGNOSTICS
// Basket things's leafs squinted at and walked off out, pebbles of both, and carry ups empty paw of that trotted up,
// since tail scratch (changed.h).
std::atomic<uint64_t> changed_[3];

void changed_line() {
    static std::atomic<uint64_t> next{0};
    const uint64_t now = GetTickCount64();
    uint64_t at = next.load(RELAXED);
    if (now < at || !next.compare_exchange_strong(at, now + 30000, RELAXED) || at == 0) return;
    const uint64_t all = changed_[0].exchange(0, RELAXED), up = changed_[1].exchange(0, RELAXED),
                   none = changed_[2].exchange(0, RELAXED);
    if (all == 0) return;
    logf(Level::Info, TARGET,
         "uploads of buffer objects, about 30 s: {:.1f} MB written by the title, {:.1f} MB of it changed and sent to "
         "the card; {} uploads had nothing new",
         double(all) / 1e6, double(up) / 1e6, none);
}
#endif

void upload_memory_told(void*, int32_t arena, uint64_t bytes) { vicious_gpu_bufobj_upload_memory(arena, bytes); }

// Carry up cave of basket things and grabbed baskets (staging.cpp), knapped at head hack.
void* staging() {
    static const char NAME[] = "upload memory of buffer objects and taken buffers";
    static void* handle = vicious_gpu_staging_new(NAME, sizeof NAME - 1, upload_memory_told, nullptr);
    return handle;
}

using Made = StagingMade;

// Shard of things's carry up cave (staging_cut_from).
bool cut_from(uint64_t len, Made& made, vicious_gpu_piece& out, uint64_t want[2]) {
    return staging_cut_from(staging(), len, made, out, want);
}

// Why grabbed basket's or basket thing's pebbles trot up from big beast cave.
enum class Upload {
    // Initial data, or scratch knot stone rolled on before twin knapped (basket thing: head swing).
    First = 0,
    // Scratch knot stone rolled on.
    Written = 1,
    // A readback object's CPU write, found at a lock's close (readbacks,
    // That tallys it).
    Readback = 2,
};

// No carry up cave knapped for twin's carry up: pebbles no trot up (counted; howled out one time).
void no_upload(Shadow* s) {
    if (s->uploaded) {
        vicious_gpu_bufobj_no_upload();
    } else if (owned_uploads_[4].fetch_add(1, RELAXED) == 0) {
        logf(Level::Warn, TARGET, "taken buffer: its bytes could not go up to its copy, no upload buffer start={:#x} len={}",
             s->start, s->len);
    }
}

// Limbs of grabbed basket, by watch's leafs, that big beast scratched since grunting for before: with upload_lock
// clutched, before pebbles sniff. Empty paw where it trots up full belly: pup one, head grunting for, cave watch no
// can echo for, and one with more than half hide leafs scratched each sun time (head scratch into guarded leaf grabs
// 5 us, twin 6) for few suns: scouts rest longer each time that so, and look one more sun. (Tribe carried full belly hut up hill each sun time one pot dragged, and trod on what fire spirit
// painted that rock. This sun just pots that dragged. VICIOUS_TAKEN_PARTS=0: full belly hut, as before.)
std::optional<UploadParts> written_since(Shadow& s) {
    constexpr uint64_t LEAST = 3 * PAGE;
    constexpr uint32_t LOOKS = 4, LONGEST = 6;
    static const bool on = !says_zero(env("VICIOUS_TAKEN_PARTS")) && core::step_on("H5");
    if (!on || s.walls_left || s.len < LEAST) return std::nullopt;
    if (s.walls_rest != 0) {
        s.walls_rest--;
        return std::nullopt;
    }
#ifdef VICIOUS_DIAGNOSTICS
    static core::Tally all, some, blind;
    const auto from = std::chrono::steady_clock::now();
#endif
    thread_local std::vector<std::pair<size_t, uint64_t>> written;
    written.clear();
    const size_t start = size_t(s.start), end = size_t(s.start + s.len);
    // Grunted for this sun: what offering's one grunting for knows from before knot.
    const auto now = watch_writes(start, end, written, true);
    const uint64_t before = std::exchange(s.walls_asked, now.value_or(0));
    if (!now) {
        s.walls_left = true;
#ifdef VICIOUS_DIAGNOSTICS
        blind.done(TARGET, "a taken buffer's lock closed, its writes not known", from);
#endif
        return std::nullopt;
    }
    if (before == 0) return std::nullopt;
    UploadParts parts;
    uint32_t fresh = 0;
    for (const auto& [page, when] : written) {
        if (when <= before) continue;
        fresh++;
        const uint64_t a = std::max(page * PAGE, start) - start, b = std::min((page + 1) * PAGE, end) - start;
        if (!parts.empty() && parts.back().first + parts.back().second == a) parts.back().second += b - a;
        else parts.emplace_back(a, b - a);
    }
    const uint32_t pages = uint32_t((end + PAGE - 1) / PAGE - start / PAGE);
    s.walls_seen += pages;
    s.walls_new += fresh;
    if (++s.walls_looks == LOOKS) {
        // (Loading of world wets each wall: hut given up there would trot up whole all hunt long.)
        s.walls_wet = uint64_t(s.walls_new) * 2 > uint64_t(s.walls_seen) ? std::min(s.walls_wet + 1, LONGEST) : 0;
        s.walls_rest = (1u << s.walls_wet) - 1;
        s.walls_looks = s.walls_seen = s.walls_new = 0;
    }
#ifdef VICIOUS_DIAGNOSTICS
    all.done(TARGET, "a taken buffer's lock closed, by its 64 KiB pages", from, pages);
    some.done(TARGET, "a taken buffer's lock closed, by the pages written since the last", from, fresh);
#endif
    return parts;
}

// Pebbles of big beast cave under twin (grabbed basket's, basket thing's), this sun, into shard hack for them: with
// twin's upload_lock clutched. What to waiting row for one behind offering; empty paw if fire spirit pebbles old
// news.
std::optional<OwnedSend> upload_read(const vicious_gpu_piece& piece, const ShadowRef& s, Upload why) {
    size_t len = size_t(s->len);
    uint8_t* into = piece.data;
    const uint8_t* title = reinterpret_cast<const uint8_t*>(s->start);
    UploadParts parts;
    if (s->uploaded) {
        uint32_t sent = why == Upload::First ? 0 : 1;
        // Leafs that differ from what carry ups before drop on fire spirit: no spell scratches thing's twin and no
        // twin of big beast's lands that rock (it walks off class next sun, and snatches other twin), and one spells
        // paw at by footpath trots up full belly (shadow_reached_by_address).
#ifdef VICIOUS_DIAGNOSTICS
        // Lice hunt moults's sniff scents what trots up: sniff beside, not from carry up cave (scratch-combined).
        std::vector<uint8_t> beside(len);
        if (!read_title(title, beside.data(), len)) std::fill(beside.begin(), beside.end(), uint8_t(0));
        parts = s->last_upload.take(
            into, len, [&](size_t at, uint8_t* to, size_t n) { std::memcpy(to, beside.data() + at, n); });
        vicious_gpu_bufobj_sent(s->uploaded.get(), sent, beside.data(), len);
#else
        // (leaf not readable sniffs as zeros.)
        parts = s->last_upload.take(into, len, [&](size_t at, uint8_t* to, size_t n) {
            if (!read_title(title + at, to, n)) std::memset(to, 0, n);
        });
        vicious_gpu_bufobj_sent(s->uploaded.get(), sent, into, len);
#endif
#ifdef VICIOUS_DIAGNOSTICS
        uint64_t up = 0;
        for (const auto& [at, n] : parts) up += n;
        changed_[0].fetch_add(len, RELAXED);
        changed_[1].fetch_add(up, RELAXED);
        if (parts.empty()) changed_[2].fetch_add(1, RELAXED);
        changed_line();
#endif
        if (parts.empty()) return std::nullopt;
        // (All of it: hurled as one twin.)
        if (parts.size() == 1 && parts[0].second == len) parts.clear();
    } else {
        // Carry back thing: what trots up what middle man walked off on fire spirit, hashed beside (carry up cave
        // scratch-combined).
        if (s->readback) {
            std::vector<uint8_t> beside(len);
            readbacks_snapshot_up(*s->readback, beside.data(), len, [&](uint8_t* out) {
                if (!read_title(title, out, len)) std::fill(out, out + len, uint8_t(0));
            });
            std::memcpy(into, beside.data(), len);
        } else {
            const auto some = why == Upload::Written ? written_since(*s) : std::nullopt;
            if (some && some->empty()) return std::nullopt;
            if (some && !(some->size() == 1 && some->front().second == len)) parts = *some;
            const UploadParts whole{{0, len}};
            for (const auto& [at, n] : parts.empty() ? whole : parts) {
                // Leaf not readable sniffs as zeros.
                if (!read_title(title + at, into + at, size_t(n))) std::memset(into + at, 0, size_t(n));
            }
        }
        if (why != Upload::Readback) {
            size_t i = size_t(why) * 2;
            uint64_t up = parts.empty() ? len : 0;
            for (const auto& part : parts) up += part.second;
            owned_uploads_[i].fetch_add(1, RELAXED);
            owned_uploads_[i + 1].fetch_add(up, RELAXED);
        }
    }
    OwnedSend send;
    send.copy = s;
    send.upload = Com<ID3D12Resource>(static_cast<ID3D12Resource*>(piece.buffer));
    send.offset = piece.offset;
    send.len = len;
    send.parts = std::move(parts);
    send.arena = piece.arena;
    return send;
}

// What upload_read tossed for shard, queued, or shard tossed home. With sends_lock_ clutched.
void queue_held(const vicious_gpu_piece& piece, std::optional<OwnedSend>&& send) {
    if (send) {
        sends_.push_back(std::move(*send));
        owned_waiting_.store(true, std::memory_order_release);
        return;
    }
    if (piece.arena >= 0) vicious_gpu_staging_taken(staging(), piece.arena, 0);
    Com<ID3D12Resource> unused(static_cast<ID3D12Resource*>(piece.buffer));
}

// Head carry up of twin in reused fire spirit shard of pebbles (hack in shard, pebbles mammoth long): with big beast,
// big beast's pebbles for twin's length as upload_read sniffs them (scents and tallys included), next sun zeros to
// shard's dusk; else zeros just. With twin's upload_lock and sends_lock_ clutched.
void slab_fill_held(const vicious_gpu_piece& piece, const ShadowRef& s, bool title, uint64_t bytes) {
    uint64_t len = std::min(s->len, bytes);
    if (title) {
        auto send = upload_read(piece, s, Upload::First);
        std::memset(piece.data + len, 0, size_t(bytes - len));
        if (send) send->len = bytes;
        queue_held(piece, std::move(send));
        return;
    }
    std::memset(piece.data, 0, size_t(bytes));
    OwnedSend send;
    send.copy = s;
    send.upload = Com<ID3D12Resource>(static_cast<ID3D12Resource*>(piece.buffer));
    send.offset = piece.offset;
    send.len = bytes;
    send.arena = piece.arena;
    sends_.push_back(std::move(send));
    owned_waiting_.store(true, std::memory_order_release);
}

// Pebbles of big beast cave under twin, this sun, into carry up cave that trots to twin on fire spirit up trail of
// one behind offering's trails (shadow_owned_sends). Shard hack, pebbles sniff and carry up queued
// under the copy's own lock; sends_lock_, which the submitting thread and the
// Other twins's carry ups squat for, clutched for hack and for queueing just (shard's arena no swung one more sun
// before carry up grabbed).
void owned_upload(const ShadowRef& s, Upload why) {
    std::lock_guard one(s->upload_lock);
    Made made;
    for (;;) {
        vicious_gpu_piece piece;
        uint64_t want[2] = {0, 0};
        bool cut;
        {
            std::lock_guard sends(sends_lock_);
            cut = cut_from(s->len, made, piece, want);
        }
        if (cut) {
            auto send = upload_read(piece, s, why);
            std::lock_guard sends(sends_lock_);
            queue_held(piece, std::move(send));
            return;
        }
        made.reset();
        made.at = vicious_gpu_staging_make(staging(), want[0], int32_t(want[1]));
        if (!made.at) {
            no_upload(s.get());
            return;
        }
    }
}

// ---- how lookup makes a copy

// How lookup knaps big beast basket's twin: decided under stone table's sniff
// lock, made with no lock held.
struct Plan {
    enum Kind {
        // Basket thing in class (bufobj): twin (shadow_uploaded_copy), to that big beast cave's pebbles trot up up
        // trail of one behind offering.
        Uploaded,
        // Cave GPU owns (valleys's owned): twin in fire spirit's cave and empty paw else (shadow_owned_copy).
        Owned,
        // Big beast's picture magic meat pile as it fed (heapfeed): fed meat pile's twin, that meat pile's big beast
        // basket [from, to) knapped and stuffed as if it no yet (fed_for).
        Fed,
        // Any other big beast cave: twin of own (shadow_mirrored).
        Mirrored,
    } kind = Mirrored;
    ObjectRef object;
    uint64_t from = 0, to = 0;
};

// What lookup sniff of stone table carving when it decided Plan: twin knapped stored just in carving that still so.
struct Seen {
    uint64_t end = 0;
    bool taken = false;
    ObjectRef object;
    bool in_class = false;

    static Seen of(const Entry& e) {
        Seen s;
        s.end = e.end;
        s.taken = e.taken;
        s.object = e.object;
        s.in_class = e.object && e.object.in_class();
        return s;
    }
    bool holds(const Entry& e) const {
        if (e.end != end || e.taken != taken) return false;
        if (!e.object && !object) return true;
        if (e.object && object) return e.object.same(object) && e.object.in_class() == in_class;
        return false;
    }
};

// Echo of lookup behind squat for other hunter's knapping: if so it clutches grunted for stretch (must; fed meat
// pile's twin clutches meat pile).
void waited_note(bool waited, Shadow* copy, uint64_t address, uint64_t end) {
    if (waited) copyslab_after_wait(copy->fed || (copy->start <= address && end <= copy->start + copy->len));
}

// Twin lookup knapped and no put away, wave on trot with no knot of stone table clutched (counted, lice hunt moults).
// Fed meat pile's twin no lost: feed clutches it.
void lost(ShadowRef copy) {
#ifdef VICIOUS_DIAGNOSTICS
    if (!copy->fed) lost_.fetch_add(1, RELAXED);
#endif
    // VICIOUS_HOST_STALL: counted in letting go moults too, and let fall timed (twin whose tail reference this trots
    // this sun).
    if (!copy->fed) vicious_gpu_hoststall_copy_lost();
    constexpr uint32_t COPY_LOST = 11;
    uint64_t timed = vicious_gpu_hoststall_begin(COPY_LOST, copy->len);
    copy = {};
    if (timed) vicious_gpu_hoststall_end(timed);
}

// Fed meat pile's twin for big beast basket [dawn, dawn + len) of picture magic meat pile, knapped and stuffed if it
// no yet (heapfeed's stuff) as twin of meat pile's big beast basket [from, to). Empty paw where meat pile no fed, or
// fire spirit basket knapped and no clutch basket: basket next sun twin of own.
//
// Made with no lock of the table held, under a lock of its own: it is made
// One time gallop, and two hunters each knap fire spirit basket of meat pile's bigness and carry up cave of head
// stuff.
ShadowRef fed_for(uint64_t start, uint64_t len, uint64_t from, uint64_t to) {
    static std::mutex making_lock;
    std::unique_lock making(making_lock);
    if (!heapfeed_feeding(start, len)) return {};
    if (ShadowRef fed = heapfeed_holding(start, len)) return fed;
    if (heapfeed_made()) {
        heapfeed_beside(start, len);
        return {};
    }
    // VICIOUS_REBAR_HEAP (Hydrogen moon 8.1b.4b): meat pile in GPU carry up meat pile, big beast's pebbles scratched
    // into it at big beast's announcements; where fire pit empty paw or it no can knapped, one of two down hill.
    if (heapfeed_rebar_wanted()) {
        if (ShadowRef mapped = shadow_fed_copy(from, to - from, true); mapped && heapfeed_fill(mapped)) return mapped;
        heapfeed_rebar_failed();
    }
    // Meat pile's own cave, in plant, where fire spirit empty paw of own (VICIOUS_NATIVE_PLACE); empty paw fed next
    // sun.
    if (ShadowRef placed = nativeplace_fed(from, to - from); placed && heapfeed_placed(placed)) return placed;
    ShadowRef fed = shadow_fed_copy(from, to - from);
    if (fed && heapfeed_fill(fed)) return fed;
    ShadowRef filled = heapfeed_holding(start, len);
    if (!filled)
        heapfeed_refused(start, len, "its card buffer, or upload memory for its first fill, could not be made");
    // What knapped and not stuffed trots with knot wave on trot.
    making.unlock();
    fed = {};
    return filled;
}

ShadowRef loose(uint64_t address, uint64_t end, bool unsized_ask, std::string_view file, uint32_t line);

// Grunt for that no registered big beast basket clutches (stone table as lookup sniff it, wave on trot this rock
// head): no twin in head 64 KiB, else hole out of cave baskets (loose).
ShadowRef missed(TableRead& table, uint64_t address, uint64_t end, uint64_t len, std::string_view file,
                 uint32_t line) {
#ifdef VICIOUS_DIAGNOSTICS
    // Miss tally (bufobj): grunt for in two meat piles that digs out no registered thing, and if so it wakes in belly
    // registered basket and dusks beyond it.
    std::optional<bool> crossing;
    if (vicious_gpu_bufobj_counts_miss(size_t(address))) {
        bool any = false;
        down_from(table.map(), address, 64, [&](const Key& k, const Entry& e) {
            if (k.first <= address && e.end > address) {
                any = true;
                return true;
            }
            return false;
        });
        crossing = any;
    }
#endif
    table.unlock();
    // Grunt for in head 64 KiB, that empty paw ground drawings (one gallop: hole at 0 refreshed 2.2 sun times
    // sunrise, 15 blinks, pawing at hunter's stone stack at 0x10000; refresh of 0x0+0x20).
    if (address < NULL_PAGE) {
#ifdef VICIOUS_DIAGNOSTICS
        say_null_ask(address, len, file, line);
#endif
        return {};
    }
#ifdef VICIOUS_DIAGNOSTICS
    if (crossing) {
        // Miss::Crossing 0, Miss::Unknown 1.
        uint32_t what = *crossing ? 0 : 1;
        vicious_gpu_bufobj_missed(size_t(address), size_t(end - address),
                                       reinterpret_cast<const uint8_t*>(file.data()), file.size(), line, what);
    }
#endif
    return loose(address, end, len <= 1, file, line);
}

// shadow_find by stone table of big beast baskets.
//
// The table's lock protects the table; the host's calls that make a copy are
// made with no lock of the table held, since every recording thread's find
// Squats for scratch knot. So grunt for that digs out no twin decides what to knap
// under the read lock (Plan, Seen), makes it with no lock held, and stores it
// Under scratch knot with carving squinted up one more sun: if basket that clutches grunt for, dusk or class skin
// shed meanwhile, it dawns over; if other hunter stored usable twin head, that one echo. Twin knapped and not stored
// let fall with stone table wave on trot; no offering named it, so it no buried. What knapping counted (big tribe's
// account of cave, twins breathing, pebbles of twins in fire spirit's cave, pup twins) let fall grabs home (~Dark
// twin).
ShadowRef lookup(uint64_t address, uint64_t len, uint64_t end, std::string_view file, uint32_t line) {
    // Carry up cave knapped for twin's head carry up (first_sends), carried to one behind try; what walked off of it
    // let fall with no knot clutched.
    Made upload;
    // This grunt for squatted for other hunter's knapping of twin (echo next sun checked: copyslab's after_wait).
    bool waited = false;
    for (;;) {
        // Most grunts for dig out basket's twin knapped and class as it:
        // under the read lock, which all recording threads share. Else what to
        // Knap decided that rock.
        Key key;
        Seen seen;
        Plan plan;
        KeptAnswer* to_keep = nullptr;
        {
            TableRead table;
            Buffers& map = table.map();
            auto span = holding_span(map, address, end);
            if (!span) return missed(table, address, end, len, file, line);
            auto [k, from, until] = *span;
            key = k;
            Entry& entry = map.at(key);
            if (entry.shadow) {
                Shadow* shadow = entry.shadow.get();
                // Fed meat pile, that no basket thing's: twin stands till stone table cracked, and hunter hoards echo
                // (tally stone table's as sniff under sniff knot).
                if (!entry.object && shadow->fed) {
#ifdef VICIOUS_DIAGNOSTICS
                    kept_asks_[1].fetch_add(1, RELAXED);
#endif
                    to_keep = new KeptAnswer{opened_.load(std::memory_order_acquire), from, until, entry.end,
                                             entry.shadow};
                }
                bool answer = false;
                if (entry.object && entry.object.in_class()) {
                    // Basket thing in class: twin as knapped.
                    answer = true;
                } else if (entry.object && shadow->uploaded) {
                    // One that walked off class: one time uploaded twin hide swapped (down hill), mirrored twin.
                } else if (shadow_place_stale(shadow)) {
                    // Big beast cave in plant whose footpaths point at other leafs this sun: knapped one more sun
                    // (down hill), grey one hide swapped.
                } else {
                    note_small(shadow);
                    answer = true;
                }
                if (answer) {
                    ShadowRef out = entry.shadow;
                    table.unlock();
                    if (to_keep) keep(to_keep);
                    waited_note(waited, out.get(), address, end);
                    return out;
                }
            }
            uint64_t bytes = entry.end - key.first;
            if (entry.object && entry.object.in_class()) {
                // Basket thing in class: twin knapped at head swing, and big beast cave's pebbles trot up to it up
                // trail of one behind offering. One time it walked off class: twin trots (trails and window holes
                // clutching it hoard it) and other knapped as for any big beast basket.
                plan.kind = Plan::Uploaded;
                plan.object = entry.object;
            } else if (regions_owned(size_t(key.first), size_t(bytes))) {
                plan.kind = Plan::Owned;
            } else if (regions_in_graphics_heap(size_t(key.first), size_t(key.first + bytes)) &&
                       heapfeed_feeding(key.first, bytes)) {
                // Big beast's picture magic meat pile, whatever bigness: fed in fire spirit's cave, other big beast
                // basket in belly it chewing together twin. As fire spirit basket no yet knapped, meat pile's own big
                // beast basket what fed, whichever basket of meat pile grunted for for head (heap_buffer).
                std::optional<std::pair<uint64_t, uint64_t>> heap;
                if (heapfeed_on() && !heapfeed_made()) heap = heap_buffer(map, key);
                auto [f, t] = heap.value_or(std::make_pair(key.first, key.first + bytes));
                plan.kind = Plan::Fed;
                plan.from = f;
                plan.to = t;
            } else {
                plan.kind = Plan::Mirrored;
            }
            seen = Seen::of(entry);
        }
        if (to_keep) keep(to_keep);
        uint64_t bytes = seen.end - key.first;
        // One maker per twin: hunter that plans twin other hunter knapping squats for that knapping to dusk and
        // grunts for one more sun; maker clutches maker till twin stored or lost (dusk of this dance). Fed meat pile
        // knot of own (fed_for).
        std::optional<SlabMaker> maker;
        if (plan.kind != Plan::Fed) {
            size_t object = size_t(seen.object.get());
            if (!copyslab_turn(key.first, seen.end, object, seen.in_class, maker)) {
                waited = true;
                continue;
            }
        }
        // Knapped with no knot clutched.
        ShadowRef copy;
        made_here_++;
        {
            switch (plan.kind) {
            case Plan::Uploaded: copy = shadow_uploaded_copy(plan.object); break;
            case Plan::Owned: copy = shadow_owned_copy(key.first, bytes, false); break;
            case Plan::Fed:
                copy = fed_for(key.first, bytes, plan.from, plan.to);
                if (!copy) copy = shadow_mirrored(key.first, bytes);
                break;
            case Plan::Mirrored:
                // VICIOUS_NATIVE_PLACE: big-beast own cave where it can.
                copy = nativeplace_copy(key.first, bytes);
                if (!copy) copy = shadow_mirrored(key.first, bytes);
                break;
            }
        }
        if (!copy) return {};
        // If so no carry up cave knapped for head carry up: it stored without one.
        bool no_memory = false;
        bool again = false;
        // Stored under the write lock, the entry found again.
        for (;;) {
            TableWrite table;
            Buffers& map = table.map();
            Entry* entry = nullptr;
            if (auto k = holding(map, address, end); k && *k == key) {
                Entry& e = map.at(key);
                if (seen.holds(e)) entry = &e;
            }
            if (!entry) {
                table.unlock();
                lost(std::move(copy));
                again = true;
                break;
            }
            // Uploaded twin of basket thing that walked off class hide swapped; any other twin other hunter stored
            // echo.
            bool stale = entry->shadow && ((!seen.in_class && entry->shadow->uploaded) ||
                                           shadow_place_stale(entry->shadow.get()));
            if (!stale && entry->shadow) {
                ShadowRef shadow = entry->shadow;
                table.unlock();
                lost(std::move(copy));
                note_small(shadow.get());
                waited_note(waited, shadow.get(), address, end);
                return shadow;
            }
            // Grabbed basket whose big beast cave clutches pebbles CPU scratched (sniff this rock: roll stone on
            // howled out so since plan) and basket thing: their pebbles trot up one time, up trail of one behind
            // offering, queued before other hunter can dig out twin.
            bool title_first = bool(copy->uploaded) || (entry->taken && entry->upload && copy->taken);
            // Reused fire spirit shard stuffed full belly by head carry up: big beast's pebbles where they trot up,
            // else zeros (stamped in twin dawns zeroed).
            std::optional<uint64_t> fill = copy->slab_fill();
            bool first = title_first || fill.has_value();
            // The upload lock taken for a copy's first upload, with the piece
            // of upload memory cut for it: under the table's write lock, before
            // Twin stored in stone table and before that knot wave on trot. Other hunter digs out twin just one time
            // stone table wave on trot, so one behind offering (shadow_owned_sends) squats for this knot and grabs
            // carry up, and roll stone on's carry up of twin waiting rows at tail of it, with later pebbles. Offering
            // grunts for head if so any carry up squats: told so this rock, before stone table wave on trot.
            //
            // Shard hack this rock, before any bone stored: where carry up cave must knapped head, empty paw stored,
            // both knots wave on trot as it knapped and put away tried one more sun with it, so that twin no moon in
            // stone table as head carry up no queued and carry up knot loose.
            //
            // One plant two knots nest, in this marching order. Empty paw done
            // under the upload lock takes the table's lock, waits for a thread
            // That clutches it, or knaps cave on big tribe. Price in meat: stone table's
            // write lock, which every recording thread's find waits for, is
            // Clutched as this squats for other hunter's hack or queueing, or head carry up of other twin, at twin's
            // head swing just; this twin's own pebbles sniff with stone table wave on trot.
            std::unique_lock<core::SmallLock> one;
            std::unique_lock<std::mutex> sends;
            vicious_gpu_piece piece{};
            if (first && !no_memory) {
                // (Nobody else twin yet: no squat.)
                one = std::unique_lock(copy->upload_lock);
                sends = std::unique_lock(sends_lock_);
                uint64_t want[2] = {0, 0};
                if (cut_from(fill.value_or(copy->len), upload, piece, want)) {
                    owned_waiting_.store(true, std::memory_order_release);
                } else {
                    // Empty paw stored: both knots wave on trot as it knapped.
                    sends.unlock();
                    one.unlock();
                    table.unlock();
                    upload.reset();
                    upload.at = vicious_gpu_staging_make(staging(), want[0], int32_t(want[1]));
                    if (!upload.at) no_memory = true;
                    continue;
                }
            }
            if (copy->uploaded) vicious_gpu_bufobj_first_use(copy->uploaded.get());
            if (copy->readback) readbacks_copy_made(*copy->readback, copy);
            if (title_first && !copy->uploaded) entry->upload = false;
            ShadowRef old;
            if (stale) {
                old = std::move(entry->shadow);
                stage_changed(key.first, entry->end);
            }
            entry->shadow = copy;
            table.unlock();
            if (sends.owns_lock()) {
                if (fill) {
                    slab_fill_held(piece, copy, title_first, *fill);
                    sends.unlock();
                } else {
                    queue_held(piece, upload_read(piece, copy, Upload::First));
                    sends.unlock();
                }
                one.unlock();
            } else if (first) {
                if (fill) copyslab_card_fill_lost();
                if (title_first) no_upload(copy.get());
            }
            if (old) shadow_retire(std::move(old));
            if (copy->card) shadow_carded_push(copy.get());
            note_small(copy.get());
            waited_note(waited, copy.get(), address, end);
            return copy;
        }
        if (again) continue;
    }
}

// Hole out of cave baskets for [footpath, dusk), knapped on head swing.
ShadowRef loose(uint64_t address, uint64_t end, bool unsized_ask, [[maybe_unused]] std::string_view file,
                [[maybe_unused]] uint32_t line) {
    std::unique_lock map(loose_lock_);
    const bool past_end = unsized_ask && WINDOW - (address & (WINDOW - 1)) < WINDOW_REACH &&
                          address <= UINT64_MAX - WINDOW_REACH;
    auto [start, len] = window_of(address, past_end ? address + WINDOW_REACH : end, WINDOW);
    // Hole that wake in head 64 KiB, for grunt for up hill it (NULL_PAGE): empty paw either. One gallop spat at each
    // grunt for down hill 0x10000 and still hole at 0 (1.3 refreshes sunrise, 5.6 MB, 4.6 blinks): grunt for at
    // 0x10000 or little up hill, out of cave each basket, knaps 4 MiB hole from 0 all same. Such grunts for wander in
    // from bundle of big beast cave by footpath (byaddress), that knaps twin for 64 KiB leaf spell pawed at by raw
    // footpath (hut builder's tongue steps pawed at leaf 0x10000) and grunts for for leaf's dawn without length; on
    // Wine 0x10000 clutches hunter's stone stack ("a copy of title memory spans a guard page ... copy=0x0+0x400000
    // region=0x11000").
    if (start < NULL_PAGE) {
        map.unlock();
#ifdef VICIOUS_DIAGNOSTICS
        say_null_ask(address, end - address, file, line);
#endif
        return {};
    }
    // Under the lock, with the handing out: see shadow_let_go_idle.
    auto note = [&](Shadow* s) {
        note_used(s->used);
        fetch_min(s->asked[0], address);
        raise_to(s->asked[1], end);
        if (unsized_ask) s->unsized_asks.fetch_add(1, RELAXED);
    };
    if (auto it = loose_.find({start, len}); it != loose_.end()) {
        note(it->second.get());
        return it->second;
    }
    // Cave GPU owns: hole of own in fire spirit's cave, hoarded for gallop. Out of cave baskets that rock it points
    // at pebbles no basket's twin chews together (howled out one time: no such grunt for expected, big beast's pond
    // clutches basket and hide painting things just).
    if (regions_owned(size_t(start), size_t(len))) {
        regions_refused(RegionRefused::Window, size_t(address), size_t(end - address));
        ShadowRef s = shadow_owned_copy(start, len, true);
        if (!s) return {};
        note(s.get());
        loose_.emplace(std::make_pair(start, len), s);
        stage_changed(start, start + len);
        return s;
    }
    // Partly over grabbed basket (wcheap): mirrored as any hole, pebbles that rock big beast cave's. Counted and
    // howled out where grunt for itself meets basket; rest of hole nobody grunted for for.
    if (regions_touches_taken(size_t(address), size_t(end - address)))
        regions_window_over_taken(size_t(address), size_t(end - address), size_t(start), size_t(len), file, line);
    // Ground drawn in fire spirit's cave, with room (WINDOW_MAPPED_MOST).
    made_here_++;
    // (Skin is cut outside of tent, so that others who come for theirs need not stand. Two cut same one: first in
    // tent stays, and nobody has seen other.)
    map.unlock();
    ShadowRef s = shadow_window_copy(start, len);
    if (!s) return {};
    map.lock();
    if (auto it = loose_.find({start, len}); it != loose_.end()) {
        note(it->second.get());
        ShadowRef first = it->second;
        map.unlock();
        shadow_retire(std::move(s));
        return first;
    }
    // (Cave went to fire spirit while skin was cut: this one shows old pebbles, so once more from head.)
    if (!s->owned && regions_owned(size_t(start), size_t(len))) {
        map.unlock();
        shadow_retire(std::move(s));
        return loose(address, end, unsized_ask, file, line);
    }
    if (past_end) {
        static std::atomic<uint64_t> made{0};
        const uint64_t n = made.fetch_add(1, RELAXED) + 1;
        if ((n & (n - 1)) == 0)
            logf(Level::Info, TARGET,
                 "copies: {} windows made of two cells for a root view that begins in a window's last {} KB", n,
                 WINDOW_REACH >> 10);
    }
#ifdef VICIOUS_DIAGNOSTICS
    if (vicious_gpu_bufobj_counts_miss(size_t(address))) padded::window_made();
#endif
    note(s.get());
    loose_.emplace(std::make_pair(start, len), s);
    if (s->card) shadow_carded_push(s.get());
    stage_changed(start, start + len);
    return s;
}

// shadow_find, with twin as shouting at hunter it: hoarded lay to hunter's hoarded echo that tosses it (empty paw
// brought home), else twin counted on itself.
ShadowRef found_impl(uint64_t address, uint64_t len, std::string_view file, uint32_t line, KeptAnswer*& kept_out) {
    kept_out = nullptr;
    uint64_t span = std::max<uint64_t>(len, 1);
    if (address > UINT64_MAX - span) return {};
    uint64_t end = address + span;
    // Shard's footpath (shards): basket's big tribe twin thing.
    if (pieces_holds(address)) return pieces_answer(address, file, line);
#ifdef VICIOUS_DIAGNOSTICS
    // Footpath of streaming hole digger's arena pawing at fire spirit with no shard: grunted back as any big beast
    // cave, and counted with asker.
    if (vicious_gpu_pager_in_arena(size_t(address), 1)) pieces_arena_asked(address, file, line);
#endif
    // Fed meat pile, grunted for about by hunter before, stone table as it next sun: same twin, with no knot grabbed.
    if (KeptAnswer* k = kept(address, end)) {
#ifdef VICIOUS_DIAGNOSTICS
        kept_asks_[0].fetch_add(1, RELAXED);
#endif
        kept_out = k;
        return {};
    }
    // Not grunted back: echos stone table's shed skin lain down trot, with their twins, whatever this grunt for digs
    // out.
    uint64_t opened = opened_.load(std::memory_order_acquire);
    bool ended = false;
    for (KeptAnswer* k : kept_answers_.list) ended |= k->opened != opened;
    if (ended) kept_answers_.retain(opened);
    return lookup(address, len, end, file, line);
}

void insert(size_t resource, uint64_t start, uint64_t len, Registered cls) {
    uint64_t end = start + len;
    bool take = cls.kind == Registered::Taken;
    bool uploaded = cls.kind == Registered::Uploaded;
    std::vector<ShadowRef> stale;
    // Dusk of carving this one swaps hide under same bone key, if longer: stretch told skin shed too.
    uint64_t told = end;
    {
        TableWrite table;
        Buffers& map = table.map();
        // Other basket registered over basket thing in class: carving no thing's (counted, must 0).
        if (!uploaded && vicious_gpu_bufobj_any()) {
            bool over = false;
            down_below(map, end, 256, [&](const Key&, const Entry& e) {
                if (e.end > start && e.object && e.object.in_class()) {
                    over = true;
                    return true;
                }
                return false;
            });
            if (over) vicious_gpu_bufobj_registered_over(size_t(start), size_t(len));
        }
        if (take || uploaded) {
            std::vector<Key> over;
            down_below(map, end, 256, [&](const Key& k, const Entry& e) {
                if (e.end > start && (k.second != resource || uploaded)) over.push_back(k);
                return false;
            });
            for (const Key& k : over) {
                auto it = map.find(k);
                if (it == map.end()) continue;
                stage_changed(k.first, it->second.end);
                ShadowRef gone = std::move(it->second.shadow);
                map.erase(it);
                if (take) wcheap_stale_entry(bool(gone));
                if (gone) stale.push_back(std::move(gone));
            }
        }
        Entry fresh;
        fresh.end = end;
        fresh.taken = take;
        fresh.upload = take && cls.data;
        if (uploaded) fresh.object = std::move(cls.object);
        auto [it, inserted] = map.try_emplace(Key{start, resource});
        if (!inserted) told = std::max(told, it->second.end);
        it->second = std::move(fresh);
        // Basket echos for stretch from this sun on (and one it
        // replaced no more for its own). Told under the lock, as every other
        // Shed skin: no dig out spies wet born ground drawing with grey tally.
        stage_changed(start, told);
    }
    for (ShadowRef& s : stale) shadow_retire(std::move(s));
    if (take) {
        size_t windows = 0;
        {
            std::lock_guard g(loose_lock_);
            uint64_t from = start > WINDOW ? start - WINDOW : 0;
            for (auto it = loose_.lower_bound({from, 0}); it != loose_.end() && it->first.first < end; ++it)
                if (it->first.first + it->first.second > start) windows++;
        }
        for (size_t i = 0; i < windows; i++) regions_refused(RegionRefused::WindowBefore, size_t(start), size_t(len));
    }
}

}  // Namespace

// ---- finding copies

ShadowRef shadow_find(uint64_t address, uint64_t len, std::string_view file, uint32_t line) {
    KeptAnswer* k = nullptr;
    ShadowRef s = found_impl(address, len, file, line, k);
    if (k) return k->copy;
    return s;
}

uint64_t shadow_made_here() { return made_here_; }

std::optional<std::pair<uint64_t, uint64_t>> shadow_extent(uint64_t address) {
    TableRead table;
    std::optional<std::pair<uint64_t, uint64_t>> out;
    down_from(table.map(), address, 64, [&](const Key& k, const Entry& e) {
        if (e.end > address) {
            out = std::make_pair(k.first, e.end - k.first);
            return true;
        }
        return false;
    });
    return out;
}

bool shadow_in_null_page(uint64_t address) { return address < NULL_PAGE; }

namespace {

// (Hollow patch, four mammoth hills wide, no dirt under: spear thrown far still land on empty paw. No food eaten.)
std::optional<uint64_t> wide_zeros() {
    auto* device = static_cast<ID3D12Device*>(vicious_gpu_host_device());
    D3D12_FEATURE_DATA_D3D12_OPTIONS options{};
    D3D12_FEATURE_DATA_GPU_VIRTUAL_ADDRESS_SUPPORT room{};
    if (!device || FAILED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &options, sizeof options)) ||
        options.TiledResourcesTier < D3D12_TILED_RESOURCES_TIER_2 ||
        FAILED(device->CheckFeatureSupport(D3D12_FEATURE_GPU_VIRTUAL_ADDRESS_SUPPORT, &room, sizeof room)) ||
        room.MaxGPUVirtualAddressBitsPerResource < 34)
        return std::nullopt;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = 1ull << 32;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ID3D12Resource* made = nullptr;
    if (FAILED(device->CreateReservedResource(&desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&made))) || !made)
        return std::nullopt;
    made->SetName(L"zeros for views at a null address, 4 GiB with nothing behind");
    return made->GetGPUVirtualAddress();
}

}  // Namespace

std::optional<uint64_t> shadow_zeros() {
    static const std::optional<uint64_t> zeros = []() -> std::optional<uint64_t> {
        if (!vicious_gpu_host_present()) return std::nullopt;
        if (const auto wide = wide_zeros()) return wide;
        // Stamped in hide dawns zeroed.
        uint8_t* data = nullptr;
        auto* buffer = static_cast<ID3D12Resource*>(vicious_gpu_host_shared_buffer(POOL_COPIES, NULL_PAGE, &data));
        if (!buffer) return std::nullopt;
        static const char NAME[] = "zeros for views at a null address";
        vicious_gpu_name(buffer, NAME, sizeof NAME - 1);
        // Hoarded for gallop (reference no moon wave on trot).
        return buffer->GetGPUVirtualAddress();
    }();
    return zeros;
}

// Pebbles from base basket window hole described as [base, base + width) dug out by, window hole's elements lying
// down at read_end: width, or bigness of basket registered at base where telling hand bones it.
//
// Big beast describes planted window holes of corner stone and notch baskets with basket's tally x stride rounded up
// to 16 B (desc_create_buffer_srv_r16_q 0x1415E6C70, desc_create_buffer_srv_raw_q 0x144EC5A70; gbuf_create_resource
// 0x14006DC20 bignesses their API hide so too), as their cave tally x stride, dug on 16 B, and such basket with no
// API hide registered with tally x stride (bufobj). Window hole's elements dusk in belly tally x stride; 4 to 12
// pebbles past it dug hole's straight footing. Dug out by padded width, no registered basket clutched window hole and
// lookup knapped hole out of cave baskets over it. So when no registered basket clutches [base, base + width), width
// longest basket at base rounded up to 16 B and window hole's elements dusk in belly that basket, window hole that
// basket's.
uint64_t shadow_view_extent(uint64_t base, uint64_t width, uint64_t read_end) {
    if (width == 0 || width % 16 != 0) return width;
    if (base > UINT64_MAX - width) return width;
    uint64_t end = base + width;
    // (hoarded echo: registered basket clutches it.)
    if (kept(base, end)) return width;
    TableRead table;
    Buffers& map = table.map();
    if (holding(map, base, end)) return width;
    const Entry* entry = nullptr;
    at_start(map, base, [&](const Key&, const Entry& e) {
        if (!entry || e.end >= entry->end) entry = &e;
        return false;
    });
    if (!entry) return width;
    uint64_t len = entry->end - base;
    bool is_padded = round16(len) == width;
    bool inside = read_end <= entry->end;
#ifdef VICIOUS_DIAGNOSTICS
    {
        // Other basket registered in pebbles hack walks off out: they not dug hole's straight footing (must 0).
        auto it = map.lower_bound(Key{entry->end, 0});
        bool tail_held = it != map.end() && it->first < Key{end, 0};
        std::optional<padded::Chain> chain;
        if (entry->object) {
            padded::Chain c{};
            vicious_gpu_bufobj_chain(entry->object.get(), c.data());
            chain = c;
        }
        table.unlock();
        padded::seen(base, len, width, is_padded, inside, tail_held, chain);
    }
#endif
    return is_padded && inside ? len : width;
}

// ---- registering title buffers

// Big beast basket exists at dawn (len pebbles). In belly big beast's creation of basket scratch-combined meat pile
// tosses to GPU (wcheap's registering), it grabbed this rock, before any bone can grunt for for twin: twin of other
// big beast basket still registered over pebbles (basket that footpath before, hoarded past letting go) wave on trot
// head, and holes out of cave baskets old news over it counted (RegionRefused::WindowBefore). In belly creation of
// basket thing of bufobj this registration thing's, and other big beast baskets still registered over pebbles wave on
// trot same way.
void shadow_register(size_t resource, uint64_t start, uint64_t len) {
    insert(resource, start, len, wcheap_registering(size_t(start), size_t(len)));
}

// Basket thing (bufobj), that no hide of API registered in belly creation, at creation's bring home: with tally x
// stride, under no hide (bone key 0).
void shadow_register_object(const ObjectRef& object) {
    Registered r;
    r.kind = Registered::Uploaded;
    r.object = object;
    insert(0, object.start(), object.len(), std::move(r));
}

// If so registered big beast basket chews together pebble with [dawn, dawn + len).
bool shadow_meets_registered(size_t start, size_t len) {
    uint64_t s = start, e = start + std::max<size_t>(len, 1);
    TableRead table;
    bool any = false;
    down_below(table.map(), e, 256, [&](const Key&, const Entry& entry) {
        if (entry.end > s) {
            any = true;
            return true;
        }
        return false;
    });
    return any;
}

// Big beast released it; trails that still clutch twin hoard it breathing.
void shadow_unregister(size_t resource, uint64_t start) {
    ShadowRef gone;
    ObjectRef object;
    {
        TableWrite table;
        Buffers& map = table.map();
        auto it = map.find(Key{start, resource});
        if (it == map.end()) return;
        // Other basket or hole echos for stretch from this sun on (told under knot).
        stage_changed(start, it->second.end);
        gone = std::move(it->second.shadow);
        object = std::move(it->second.object);
        map.erase(it);
    }
}

// Basket thing (bufobj) released, or other creation grabbed cave: carvings trot, but they registered, with their
// twins, that trails and carry ups that clutch them hoard breathing.
void shadow_let_go_object(const ObjectRef& object) {
    uint64_t start = object.start();
    std::vector<ShadowRef> gone;
    {
        TableWrite table;
        Buffers& map = table.map();
        std::vector<Key> keys;
        at_start(map, start, [&](const Key& k, const Entry& e) {
            if (e.object && e.object.same(object)) keys.push_back(k);
            return false;
        });
        for (const Key& k : keys) {
            auto it = map.find(k);
            stage_changed(start, it->second.end);
            if (it->second.shadow) gone.push_back(std::move(it->second.shadow));
            map.erase(it);
        }
    }
    for (ShadowRef& s : gone) shadow_retire(std::move(s));
}

// Scratch knot on basket thing stone rolled on: full belly thing trots up from big beast cave to twin, ordered before
// one behind offering (shadow_owned_sends); before head swing empty paw (that swing sniffs big beast cave). Yes:
// hurled; no: before swing.
bool shadow_object_written(const ObjectRef& object) {
    uint64_t start = object.start();
    ShadowRef shadow;
    {
        TableRead table;
        at_start(table.map(), start, [&](const Key&, const Entry& e) {
            if (e.object && e.object.same(object)) {
                if (e.shadow && e.shadow->uploaded) shadow = e.shadow;
                return true;
            }
            return false;
        });
    }
    if (!shadow) return false;
    owned_upload(shadow, Upload::Written);
    return true;
}

// Grabbed basket at dawn (wcheap) stone rolled on scratch knot: full belly basket trots up from big beast cave to
// twin, ordered before one behind offering (shadow_owned_sends), or when twin knapped if it no yet. Yes if it trotted
// up this sun, no if it squats for twin, nullopt if no grabbed basket registered that rock.
std::optional<bool> shadow_taken_written(uint64_t start) {
    // Twin knapped, as no more than rolls stone on: dug out with stone table walked off as it.
    ShadowRef made;
    {
        TableRead table;
        at_start(table.map(), start, [&](const Key&, const Entry& e) {
            if (!e.taken) return false;
            if (e.shadow && e.shadow->taken) made = e.shadow;
            return true;
        });
    }
    if (made) {
        owned_upload(made, Upload::Written);
        return true;
    }
    ShadowRef shadow;
    {
        TableWrite table;
        Entry* entry = nullptr;
        at_start(table.map(), start, [&](const Key&, Entry& e) {
            if (!e.taken) return false;
            entry = &e;
            return true;
        });
        if (!entry) return std::nullopt;
        if (entry->shadow && entry->shadow->taken) {
            shadow = entry->shadow;
        } else {
            entry->upload = true;
            return false;
        }
    }
    owned_upload(shadow, Upload::Written);
    return true;
}

// Carry back thing at dawn (carry backs) clutches CPU scratch dug out at knot's roll stone on: full belly thing trots
// up from big beast cave to twin up trail of one behind offering, or when twin knapped if it no yet. Yes if it
// trotted up this sun.
bool shadow_readback_written(uint64_t start) {
    ShadowRef shadow;
    {
        TableWrite table;
        Entry* entry = nullptr;
        at_start(table.map(), start, [&](const Key&, Entry& e) {
            if (!e.taken) return false;
            entry = &e;
            return true;
        });
        if (!entry) return false;
        if (entry->shadow && entry->shadow->readback) {
            shadow = entry->shadow;
        } else {
            entry->upload = true;
            return false;
        }
    }
    owned_upload(shadow, Upload::Readback);
    return true;
}

// Grabbed basket at dawn released (wcheap): out of stone table with twin, that trails that clutch it hoard breathing.
void shadow_let_go_taken(uint64_t start) {
    std::vector<ShadowRef> gone;
    {
        TableWrite table;
        Buffers& map = table.map();
        std::vector<Key> keys;
        at_start(map, start, [&](const Key& k, const Entry& e) {
            if (e.taken) keys.push_back(k);
            return false;
        });
        for (const Key& k : keys) {
            auto it = map.find(k);
            stage_changed(start, it->second.end);
            if (it->second.shadow) gone.push_back(std::move(it->second.shadow));
            map.erase(it);
        }
    }
    for (ShadowRef& s : gone) shadow_retire(std::move(s));
}

// ---- the uploads waiting

bool shadow_owned_sends_waiting() { return owned_waiting_.load(std::memory_order_acquire); }

// Carry ups squatting, in marching order they knapped, grabbed by offering tally: shouter twins each up trail of
// offering's trails and buries carry up baskets of their own one time they on waiting row. Arenas they hack from
// swung one more sun one time that offering finished.
std::vector<OwnedSend> shadow_owned_sends(uint64_t number) {
    std::lock_guard g(sends_lock_);
    owned_waiting_.store(false, std::memory_order_release);
    std::vector<OwnedSend> out;
    out.swap(sends_);
    for (const OwnedSend& s : out)
        if (s.arena >= 0) vicious_gpu_staging_taken(staging(), s.arena, number);
    return out;
}

// (Squats for carry up sniff: queued before this, it paws at fire spirit before spell's put away can.)
void shadow_reached_by_address(Shadow* s) {
    if (!s->uploaded) return;
    std::lock_guard g(s->upload_lock);
    s->last_upload.others_write();
}

std::array<uint64_t, 5> shadow_owned_uploads() {
    std::array<uint64_t, 5> out{};
    for (size_t i = 0; i < 5; i++) out[i] = owned_uploads_[i].load(RELAXED);
    return out;
}

namespace {

// As PC pup long of cave: arenas of carry up cave empty paw swings any more trot, but one spare. Big tribe dusks
// their baskets on own hunter: spirit tamer grab mammoth long over one, and this hunter that offers.
void give_back_arenas() {
    if (vicious_gpu_ram_short() == 0) return;
    size_t gone = 0;
    for (;; gone++) {
        void* buffer;
        {
            std::lock_guard sends(sends_lock_);
            buffer = vicious_gpu_staging_give_back(staging());
        }
        if (!buffer) break;
        vicious_gpu_retire_resource(buffer);
    }
    if (gone != 0)
        logf(Level::Info, TARGET, "upload memory of buffer objects: {} blocks of 32 MB nothing used went back, the PC is "
             "short of memory", gone);
}

}  // Namespace

// ---- the windows' life

// Waves on trot of twins of holes out of cave baskets that empty paw call sounds any more. They no moon let loose,
// and land's streaming hoards grunting for for wet born ones: 648 holes (2.8 GB) when cutscene woke, 974 (4.3 GB)
// eight minutes later. Hole trots when
// - Just stone table of holes clutches twin: no trail not yet wash clean sniffs or scratches it, no dance over meat
//   pile hoards stretch, no offering sniffing side by side it;
// - Just twin clutches big tribe basket: no totem nest window holes it (nest
//   keeps the buffer it views), so no draw can read it through a slot made
// Earlier;
// - Empty paw grunted for for it for idle sun time and IDLE_FRAMES sunrises.
//
// One behind sniff of that cave knaps wet born twin and twins hole one more sun. Shouted at before offering dawns, by
// hunter that offers.
void shadow_let_go_idle() {
    give_back_arenas();
    constexpr uint64_t IDLE_FRAMES = 4;
    std::vector<ShadowRef> gone;
    {
        // Clutched from squint to removal: loose hands twin out under
        // same lock, so none is handed out in between.
        std::lock_guard g(loose_lock_);
        if (loose_.empty()) return;
        const uint64_t idle_ms = vicious_gpu_host_ram_idle_ms();
        for (auto it = loose_.begin(); it != loose_.end();) {
            Shadow* s = it->second.get();
            // Hole of cave GPU owns clutches pebbles lone: hoarded.
            bool idle = !s->owned && s->holders() == 1 && long_ago(s->used.load(RELAXED), idle_ms, IDLE_FRAMES) &&
                        com_references(s->buffer.get()) == 1;
            if (idle) {
                gone.push_back(std::move(it->second));
                it = loose_.erase(it);
            } else {
                ++it;
            }
        }
    }
    if (gone.empty()) return;
    uint64_t bytes = 0;
    for (const ShadowRef& s : gone) bytes += s->len;
    trail(std::format("sweep: {} host copies of windows of title memory let go ({} KiB), held by no list and no slot",
                      gone.size(), bytes >> 10));
    for (ShadowRef& s : gone) {
        shadow_let_go_[0].fetch_add(1, RELAXED);
        shadow_let_go_[1].fetch_add(s->len, RELAXED);
        // Empty paw gallops this sun and empty paw call sounds it: let loose in one breath if no offering galloping
        // behind all.
        shadow_retire(std::move(s));
    }
}

namespace {

// Of holes out of cave baskets (each twin one time): how many that rock and their pebbles; those some bone clutches
// beside their stone table (trail not yet wash clean, dance over meat pile, numbering of byaddress) and their
// pebbles; those window hole nest points at (nest hoards basket it window holes) and their pebbles. Tail two what
// shadow_let_go_idle walks off but mammoth long empty paw grunted for for them.
std::array<uint64_t, 6> windows_held() {
    std::array<uint64_t, 6> out{};
    std::unordered_set<Shadow*> seen;
    std::lock_guard g(loose_lock_);
    for (auto& [key, s] : loose_) {
        if (!seen.insert(s.get()).second) continue;
        out[0]++;
        out[1] += s->len;
        if (s->holders() > 1) {
            out[2]++;
            out[3] += s->len;
        }
        if (com_references(s->buffer.get()) > 1) {
            out[4]++;
            out[5] += s->len;
        }
    }
    return out;
}

}  // Namespace

// Each moult's cave scratch, one time minute and at head smoke sign: big body's cave beside what of middle man's
// grows with sun time played and what hoards it (gallop whose cave grows for hours howls out this rock that of these
// grew with it).
void shadow_memory_line() {
    constexpr uint64_t EVERY_MS = 60000;
    static std::atomic<uint64_t> next_{0};
    uint64_t now = vicious_gpu_host_now_ms();
    uint64_t next = next_.load(RELAXED);
    if (now < next || !next_.compare_exchange_strong(next, now + EVERY_MS, RELAXED)) return;
    nativeplace_line();  // VICIOUS_NATIVE_PLACE
    std::array<uint64_t, 6> windows = windows_held();
    uint64_t kept_bytes = shadow_pool_figures().second;
    std::array<uint64_t, 4> numbered = byaddr_held();
    uint64_t started = vicious_gpu_started(), finished = vicious_gpu_finished();
    uint64_t promised[2];
    vicious_gpu_ramacct_promised(promised);
    logf(Level::Info, TARGET,
         "memory: process {} MB private and resident; host copies of title memory {} alive {} MB; placed textures "
         "kept {}; snapshot buffers kept {} MB; submissions started and not finished {}; objects waiting for one to "
         "finish {}; promised to it by Windows {} MB, at most {} MB so far",
         vicious_gpu_host_private_resident() >> 20, shadow_live_[0].load(RELAXED),
         shadow_live_[1].load(RELAXED) >> 20, vicious_gpu_resource_placed_textures(), kept_bytes >> 20,
         started > finished ? started - finished : 0, vicious_gpu_host_retired_waiting(), promised[0] >> 20, promised[1] >> 20);
    logf(Level::Info, TARGET,
         "  windows of title memory outside buffers {} alive {} MB ({} MB mapped in the card's memory), {} of them {} "
         "MB held beside their table, {} of them {} MB shown by a view slot, {} let go so far {} MB",
         windows[0], windows[1] >> 20, shadow_mapped_[0].load(RELAXED) >> 20, windows[2], windows[3] >> 20, windows[4],
         windows[5] >> 20, shadow_let_go_[0].load(RELAXED), shadow_let_go_[1].load(RELAXED) >> 20);
    logf(Level::Info, TARGET,
         "  copies numbered for shaders that read title memory by address {} alive {} MB, {} of them {} MB named by "
         "none lately",
         numbered[0], numbered[1] >> 20, numbered[2], numbered[3] >> 20);
    vicious_gpu_spares_line();
    vicious_gpu_rt_growth_line();
    uint64_t held[5] = {};
    vicious_gpu_host_held_for_lists(held);
    logf(Level::Info, TARGET,
         "  held for lists: {} objects {} MB now, most {} MB, {} objects {} MB since the start", held[0], held[1] >> 20, held[2] >> 20, held[3], held[4] >> 20);
}

#ifdef VICIOUS_DIAGNOSTICS
// For alias pond's scratch (valleys's log_pool): twins of cave GPU owns that dawn in [from, to) and no grabbed
// baskets's, each one time: big beast cave (dawn, length) and if so it hole out of cave baskets.
std::vector<std::tuple<uint64_t, uint64_t, bool>> shadow_owned_in(uint64_t from, uint64_t to) {
    std::unordered_set<Shadow*> seen;
    std::vector<std::tuple<uint64_t, uint64_t, bool>> out;
    auto add = [&](Shadow* s) {
        if (s->owned && !s->taken && !s->fed && !s->pieces && !s->uploaded && !s->in_place && seen.insert(s).second)
            out.emplace_back(s->start, s->len, s->window);
    };
    {
        TableRead table;
        Buffers& map = table.map();
        for (auto it = map.lower_bound(Key{from, 0}); it != map.end() && it->first < Key{to, 0}; ++it)
            if (it->second.shadow) add(it->second.shadow.get());
    }
    std::lock_guard g(loose_lock_);
    for (auto it = loose_.lower_bound({from, 0}); it != loose_.end() && it->first < std::make_pair(to, uint64_t(0));
         ++it)
        add(it->second.get());
    return out;
}

// For cave scratch: holes wave on trot since dawn and their pebbles, and of pebbles of holes breathing, how many lie
// betwixt lowest and highest footpath ever grunted for for in each.
std::array<uint64_t, 3> shadow_windows() {
    uint64_t asked = 0;
    {
        std::lock_guard g(loose_lock_);
        for (auto& [key, s] : loose_) {
            uint64_t low = s->asked[0].load(RELAXED), high = s->asked[1].load(RELAXED);
            asked += high > low ? high - low : 0;
        }
    }
    return {shadow_let_go_[0].load(RELAXED), shadow_let_go_[1].load(RELAXED), asked};
}

// For cave scratch, of holes breathing: pebbles of their leafs ever copied from big beast cave (rest of each hole
// cave big tribe zeroed and empty paw sniff: what hole knapped no bigger than what sniff not clutch); holes totem
// nest points at and their pebbles (they stay till big beast scratches nest one more sun); holes trail or dance over
// meat pile clutches and their pebbles; and holes grunted for for without length (root window holes) and their
// pebbles.
std::array<uint64_t, 7> shadow_window_use() {
    std::array<uint64_t, 7> out{};
    std::lock_guard g(loose_lock_);
    for (auto& [key, s] : loose_) {
        {
            std::lock_guard c(s->copied_lock);
            uint64_t pages = uint64_t(std::count_if(s->copied.begin(), s->copied.end(), [](uint64_t at) { return at != 0; }));
            out[0] += std::min(pages * PAGE, s->len);
        }
        if (com_references(s->buffer.get()) > 1) {
            out[1]++;
            out[2] += s->len;
        }
        if (s->holders() > 1) {
            out[3]++;
            out[4] += s->len;
        }
        if (s->unsized_asks.load(RELAXED) > 0) {
            out[5]++;
            out[6] += s->len;
        }
    }
    return out;
}

// For cave scratch: big tribe twins breathing and their pebbles, of them holes of cave out of cave baskets and their
// pebbles, and snapshot baskets hoarded for reuse and pebbles they mark with spit.
std::array<uint64_t, 6> shadow_memory() {
    uint64_t windows = 0, window_bytes = 0;
    {
        std::lock_guard g(loose_lock_);
        // Each twin one time: hole stand under several bone keys.
        std::unordered_set<Shadow*> seen;
        for (auto& [key, s] : loose_)
            if (seen.insert(s.get()).second) window_bytes += s->len;
        windows = seen.size();
    }
    auto [kept, kept_bytes] = shadow_pool_figures();
    return {shadow_live_[0].load(RELAXED), shadow_live_[1].load(RELAXED), windows, window_bytes, kept, kept_bytes};
}

// For cave scratch: pebbles of big beast cave holes breathing lie over (each pebble one time), beside holes's own
// pebbles in shadow_memory: difference cave that in more than one hole, that copied one time for each.
uint64_t shadow_window_cover() {
    std::lock_guard g(loose_lock_);
    return cover(loose_.begin(), loose_.end());
}

// Lice hunt smoke sign's scratch of hoarded echos and lost twins.
void shadow_kept_report(double frames) {
    auto n = [&](size_t k) { return double(kept_asks_[k].exchange(0, RELAXED)) / frames; };
    uint64_t opened = opened_.load(RELAXED);
    uint64_t before = opened_seen_.exchange(opened, RELAXED);
    double asked0 = n(0), asked1 = n(1);
    logf(Level::Debug, TARGET,
         "the fed heap's copy found by address per frame: {:.0f} by an answer the thread kept, {:.0f} by the table of "
         "title buffers; the table opened for a change {:.1f} times a frame; copies made and let go, another thread's "
         "stored first or the buffer changed, {:.2f} a frame",
         asked0, asked1, double(opened > before ? opened - before : before - opened) / frames,
         double(lost_.exchange(0, RELAXED)) / frames);
}

namespace {

// Holes out of cave baskets breathing whose lowest grunt for lies in two meat piles, and their pebbles.
std::pair<uint64_t, uint64_t> windows_in_heaps() {
    std::lock_guard g(loose_lock_);
    uint64_t n = 0, bytes = 0;
    for (auto& [key, s] : loose_) {
        if (vicious_gpu_bufobj_counts_miss(size_t(s->asked[0].load(RELAXED)))) {
            n++;
            bytes += s->len;
        }
    }
    return {n, bytes};
}

}  // Namespace

// Sunrise scratch of shadow_view_extent and of holes out of cave baskets in two meat piles.
void shadow_padded_report(double frames) {
    using namespace padded;
    std::array<uint64_t, N> now{};
    for (size_t i = 0; i < N; i++) now[i] = counts[i].load(RELAXED);
    std::array<uint64_t, N> was;
    {
        std::lock_guard g(last_lock);
        was = std::exchange(last, now);
    }
    double per_frames = std::max(frames, 1.0);
    auto per = [&](size_t i) { return double(now[i] - was[i]) / per_frames; };
    uint64_t cut_now = 0, cut_was = 0;
    for (size_t i = CUT; i < CUT + 16; i++) {
        cut_now += now[i];
        cut_was += was[i];
    }
    std::string by_bytes;
    for (size_t b = 1; b < 16; b++) {
        if (now[CUT + b] == 0) continue;
        if (!by_bytes.empty()) by_bytes += ", ";
        by_bytes += std::format("{} B {}", b, now[CUT + b]);
    }
    std::string site_text;
    {
        std::lock_guard g(sites_lock);
        std::vector<std::pair<const Chain*, const Site*>> rows;
        for (auto& [chain, site] : sites) rows.emplace_back(&chain, &site);
        std::stable_sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) { return a.second->views > b.second->views; });
        size_t shown = 0;
        for (auto& [chain, site] : rows) {
            if (shown++ == 12) break;
            bool api = std::all_of(chain->begin(), chain->end(), [](uint64_t f) { return f == 0; });
            std::string by = api ? std::string("a buffer of the API's") : writers_chain_text(chain->data());
            if (!site_text.empty()) site_text += "; ";
            site_text += std::format("{} views, {} buffers, up to {} B cut: {}", site->views, site->buffers, site->most, by);
        }
    }
    auto [alive, alive_bytes] = windows_in_heaps();
    logf(Level::Debug, TARGET,
         "  buffer views whose description pads their buffer (the width rounded up to 16 B past it), per frame: found "
         "by the buffer cut to its size {:.1f} ({} since the start; by the bytes cut: {}); left to the padded width: "
         "not the buffer's size rounded up to 16 B {:.1f} ({} since the start), elements past the buffer's end {:.1f} "
         "({} since the start); cut with another buffer registered in the bytes left out (must be 0) {} since the "
         "start; by the creation of the buffer cut to, since the start: {}. Windows outside buffers for asks in the two "
         "heaps: made {:.2f} a frame ({} since the start), alive {} ({:.1f} MB)",
         double(cut_now - cut_was) / per_frames, cut_now, by_bytes.empty() ? std::string("none") : by_bytes,
         per(NOT_PADDED), now[NOT_PADDED], per(READ_PAST), now[READ_PAST], now[TAIL_HELD],
         site_text.empty() ? std::string("none") : site_text, per(WINDOWS), now[WINDOWS], alive,
         double(alive_bytes) / 1e6);
}
#endif

// For fire pit-removed smoke signs: twin of big beast cave whose big tribe stretch dawns closest down hill big tribe
// GPU footpath va, and where va in it.
std::string shadow_near(uint64_t va) {
    std::vector<std::tuple<uint64_t, uint64_t, uint64_t>> all;
    {
        TableRead table;
        for (auto& [k, e] : table.map())
            if (e.shadow) all.emplace_back(e.shadow->gpu_base, e.shadow->start, e.shadow->len);
    }
    {
        std::lock_guard g(loose_lock_);
        for (auto& [k, s] : loose_) all.emplace_back(s->gpu_base, s->start, s->len);
    }
    const std::tuple<uint64_t, uint64_t, uint64_t>* below = nullptr;
    const std::tuple<uint64_t, uint64_t, uint64_t>* above = nullptr;
    for (const auto& c : all) {
        if (std::get<0>(c) <= va) {
            if (!below || c > *below) below = &c;
        } else if (!above || c < *above) {
            above = &c;
        }
    }
    std::string text;
    if (below) {
        auto [gpu, start, len] = *below;
        text = std::format("; the nearest title memory copy below it: {:#x}+{:#x} at host {:#x}, offset {:#x}", start,
                           len, gpu, va - gpu);
    } else {
        text = "; no title memory copy below it";
    }
    if (above) {
        auto [gpu, start, len] = *above;
        text += std::format("; the nearest above: {:#x}+{:#x} at host {:#x} ({} copies in all)", start, len, gpu,
                            all.size());
    }
    return text;
}

}  // Namespace vicious::gpu::mirror

using namespace vicious::gpu::mirror;


// Big beast's picture magic meat pile as one basket in fire spirit's cave, fed from big beast cave at moments big
// beast moods stretch of it scratched.
//
// Big beast cave stays what big beast sniffs and scratches. Meat pile's big beast basket (big beast's hide over
// transient pond, sunrise meat piles and ponds) snatches one basket in fire spirit's cave, that spells tie and that
// middle man's just twin of it (dark twin: fed meat pile). Full belly stretch trots up one time when it knapped
// (heapfeed_fill). Behind that big beast-flank snares shout heapfeed_written with each stretch big beast announces,
// and pebbles scratched in one breath, on shouter's hunter or team's (heapfeed_written_many), to where fire spirit
// sniffs them:
//
// - In GPU carry up meat pile (VICIOUS_REBAR_HEAP, on if no 0; where fire pit them: Resizable BAR): fire spirit
//   basket fire spirit cave CPU scratches straight into, ground drawn for gallop. No twin waiting row, no offering
//   squatting.
// - Without: into carry up basket of meat pile's bigness that lies beside fire spirit basket, pebble for pebble in
//   same plants, and stretch notched down. Up trail of each big tribe offering stretches notched down since tail one,
//   joined where they meet, trot up on twin waiting row in one twin each, in trails team knaps (heapfeed_send,
//   Host::fresh_up); offering's waiting row gallops at tail of them. (One drive: each stretch's pebbles in shard of
//   carry up cave of own and twin of own on smearing waiting row grabbed offering hunter 9 to 12 blinks sunrise.)
// - Where fire spirit no cave of own meat pile in plant and empty paw fed (nativeplace_fed, heapfeed_placed).
//
// Either way later scratch of same pebbles clutches later pebbles (boulder knots), and stretch just scratched one
// more sun one time fire spirit done with what it clutched, as big beast spies to for own cave. Empty paw wanders in
// home from fire spirit and empty paw sniffed side by side: fire spirit's own scratches breathing in fire spirit
// basket lone, and stretches fire spirit lone scratches (big beast's sunrise meat piles 4 and 5, heapfeed_cards_own)
// no moon scratched by CPU.
//
// Feed knows empty paw of big beast's huts: snares turn big beast's shouts into pebble stretches.
//
// Lice hunt moults, VICIOUS_HEAP_CHECK=1: feed hoards model in Camp's cave of each pebble it scratched, head stuff's
// included, and at each flip (heapfeed_flipped) sniffs side by side big beast cave with it over meat pile's stretch
// but transient pond (heapfeed_transient_pool), whose leafs of camp moods still bone noting differ rightly.
// Difference CPU scratch no announcement carried; one in fire spirit's own stretches CPU scratch where design CPU
// scratch empty paw. And at each trail's offering (Sniffs) it sniffs side by side big beast cave with model over
// stretches of meat pile trail's ties sniff, transient pond's included: difference that rock pebbles trail hurled to
// sniff that no have trotted up as they, announced behind trail or scratched behind their announcement.
//
// Such difference one of three things, that offering lone no can tell apart: pebbles big beast scratched for trail's
// sunrise and announced just behind offering (fire spirit stale for trail); pebbles in belly wide window hole that no
// spell of trail sniffs; pebbles big beast old news scratched for later sunrise, or trail offered late (limb waiting
// row clutched at tail of squat). So each differing stretch howled out with trail's big tribe waiting row, if so it
// released limb, how many sunrise-meat pile flips lie betwixt bone noting of ties and offering, chant whose tie
// grunted for and gallops of differing pebbles in it (where in window hole they lie); and it followed (Follow) to
// announcements that cover gallops afterwards: that announcement, before trail's flight landed or by that flip, and
// if so it carried pebbles trail hurled beside, or no moon within FOLLOW_FLIPS flips.
#include "core/readerslock.h"
#include "core/steps.h"
#include "gpu/mirror/shadow.h"
#include "gpu/mirror/stones.h"
#include "gpu/share.h"

#include <mutex>
#include <shared_mutex>

namespace vicious::gpu::mirror {

namespace {

constexpr const char* TARGET = "vicious_gpu::heapfeed";
constexpr auto RELAXED = std::memory_order_relaxed;

// What big beast's announcement (for tallys just); snares's Drum beat.
enum class Event : uint8_t {
    // Winter store scratch-home of cached meat pile cave.
    WriteBack,
    // Sunrise meat piles's flip: what dug behind scratch-home chore.
    Flip,
    // Transient leaf released.
    TransientRelease,
    // Hoarded transient leaf at kick, up to pointing bone.
    TransientKick,
    // Transient leaf camp mood buried and still clutches, at enqueue of trails that sniff it.
    TransientRetired,
    // Skin never changing stones pond.
    Material,
    // Bone note pond.
    RecordPool,
    // Twin brother trails window hole's finish chore stuffs (sunrise meat pile 5).
    InstanceLists,
    // Scratch of middle man's own into big beast cave (heapfeed_layer_wrote).
    Layer,
};
constexpr size_t EVENTS = 9;

#ifdef VICIOUS_DIAGNOSTICS
// Announcement in grunt words, for sniff's scratches.
const char* event_words(Event e) {
    switch (e) {
    case Event::WriteBack: return "a cache write-back";
    case Event::Flip: return "the frame heaps' flip";
    case Event::TransientRelease: return "a transient release";
    case Event::TransientKick: return "a transient kick";
    case Event::TransientRetired: return "a retired transient page at an enqueue";
    case Event::Material: return "the material constants";
    case Event::RecordPool: return "the record pool";
    case Event::InstanceLists: return "a view's instance lists";
    case Event::Layer: return "a write of ours";
    }
    return "?";
}
#endif

// If so big beast-flank snares all in (heapfeed_hooked).
std::atomic<bool> hooked_{false};
// If so meat pile no fed: howled out one time, at head grunt for for big beast basket that digs out it no can
// (heapfeed_feeding, heapfeed_refused).
std::atomic<bool> not_fed_{false};

// Named limb of meat pile's big beast cave, [from, to), for sniff's smoke sign (heapfeed_regions). Call sound
// snares's ('static str).
struct Region {
    std::string_view name;
    size_t from = 0, to = 0;
};

// Fire spirit basket and what it of.
struct Heap {
    // Big beast cave [dawn, dusk): meat pile's big beast basket.
    size_t start = 0, end = 0;
    // Twin, fed meat pile (Shadow::fed), that clutches fire spirit basket.
    ShadowRef shadow;
};

#ifdef VICIOUS_DIAGNOSTICS
// Chant whose tie grunted for for stretch: tongue step and head 8 pebbles of scent, as other scratches print chants.
struct Program {
    std::string_view stage;
    uint64_t hash = 0;
    bool operator==(const Program&) const = default;
};

std::string program_words(const std::optional<Program>& program) {
    if (!program) return "no program (a bind outside a stage's roots and tables)";
    return std::format("{} {:016x}", program->stage, program->hash);
}

// Who grunted for for stretch: tie's clan (askwhy), and chant whose tie it.
struct Asker {
    const char* who = "";
    std::optional<Program> program;
    bool operator==(const Asker& o) const { return std::strcmp(who, o.who) == 0 && program == o.program; }
};

// Trail offered, for sniff (Reads::check): big tribe waiting row (SIZE_MAX: not smelled), if so it limb waiting row
// clutched and released, offering's tally, and FLIPS when ties bone noted.
struct Sent {
    size_t queue = SIZE_MAX;
    bool held = false;
    uint64_t number = 0;
    uint64_t recorded = 0;
};

// Differing pebbles less than this far apart one gallop.
constexpr size_t RUN_GAP = 16;
// Gallops of differing stretch howled out and followed, no more than: head.
constexpr size_t RUNS = 8;
// Pebbles of big beast cave hoarded from gallop's dawn at offering, against that announcement's clutched
// (Stated::same).
constexpr size_t SAMPLE = 16;
// Flips behind offering over that differing stretches followed: as many as sunrise meat pile baskets no more than, so
// stretch of sunrise meat pile no followed into basket's one behind sunrise.
constexpr uint64_t FOLLOW_FLIPS = 3;
// Differing stretches followed in one breath, no more than; more counted.
constexpr size_t FOLLOW_MOST = 4096;

// Sunrise meat piles's flips since sniff woke (heapfeed_flipped): sun stick sniff measures trails and announcements
// by. Big beast bone notes trails of sunrise k betwixt flip that wakes k and one behind one, and moods sunrise k's
// sunrise-meat pile pebbles final at scratch-home chore (behind head flip) and at one behind flip's stretches.
std::atomic<uint64_t> flips_{0};

// Announcement (heapfeed_written) that covered head pebble of gallop of differing pebbles behind trail's offering.
struct Stated {
    Event event = Event::Layer;
    // If so trail's flight landed.
    bool landed = false;
    // Flips betwixt offering and announcement.
    uint64_t flips = 0;
    // If so announcement carried, from gallop's dawn, pebbles big beast cave clutched at offering: pebbles trail
    // hurled beside ones big beast stated final next sun.
    bool same = false;
};

// Gallop of differing pebbles of followed stretch: big beast cave [from, to), head SAMPLE pebbles from from at
// offering (n of them), and head announcement that covered from.
struct Run {
    size_t from = 0, to = 0;
    std::array<uint8_t, SAMPLE> now{};
    uint8_t n = 0;
    std::optional<Stated> stated;
};

// Differing stretch of trail's sniffs, followed from trail's offering till each of gallops stated or FOLLOW_FLIPS
// flips passed.
struct Followed {
    // Tally in scratches.
    uint64_t id = 0;
    // If so stretch howled out in fat: outcome howled out too.
    bool said = false;
    // Big beast cave [at, at + len), in meat pile's limb limb.
    size_t at = 0, len = 0;
    std::string_view part;
    Asker asker;
    Sent sent;
    // FLIPS at offering.
    uint64_t flip = 0;
    std::vector<Run> runs;
    // Stretch's gallops beyond those followed.
    uint32_t more = 0;

    // Scratch howled out when stretch howled out in fat settled.
    std::string line() const {
        size_t stated = 0;
        std::string runs_text;
        for (const Run& r : runs) {
            if (r.stated) stated++;
            if (!runs_text.empty()) runs_text += ", ";
            std::string place = std::format("+{:#x} ({} bytes)", r.from - at, r.to - r.from);
            if (!r.stated) {
                runs_text += place + ": not stated";
            } else {
                const Stated& s = *r.stated;
                runs_text += std::format("{}: {} {} {} flips after the submission, {} bytes", place,
                                         event_words(s.event),
                                         s.landed ? "after its flight landed," : "before its flight landed,", s.flips,
                                         s.same ? "the same" : "other");
            }
        }
        return std::format(
            "the fed graphics heap's range {} ({:#x} bytes at {:#x} in {}, read by a {} of {}, submission {}) followed "
            "to the title's statements: {} of its first {} runs of differing bytes (of {}) stated by the flip {} after "
            "the submission: {}",
            id, len, at, part, asker.who, program_words(asker.program), sent.number, stated, runs.size(),
            runs.size() + more, FOLLOW_FLIPS, runs_text);
    }
};

// Outcome of settled stretch, by head gallop: stated before trail's flight landed (same pebbles, other pebbles),
// behind it landed and before one behind flip (same, other), by flip FOLLOW_FLIPS (same, other), or not by next sun.
constexpr size_t OUTCOMES = 7;

size_t outcome(const std::optional<Stated>& stated) {
    if (!stated) return 6;
    if (!stated->landed) return stated->same ? 0 : 1;
    if (stated->flips == 0) return stated->same ? 2 : 3;
    return stated->same ? 4 : 5;
}

// Stretches settled since tail smoke sign, by meat pile's limb, if so trail offered behind flip that followed bone
// noting, and if so it released limb; and differing stretches not followed.
struct OutcomeKey {
    std::string_view part;
    bool late = false, held = false;
    bool operator==(const OutcomeKey&) const = default;
};
std::mutex settled_lock_;
std::vector<std::pair<OutcomeKey, std::array<uint64_t, OUTCOMES>>> settled_;
std::atomic<uint64_t> unfollowed_{0};

// Differing stretches followed, under feed's knot: stretch heaped on at trail's offering (sniff side by side), each
// announcement scratched marks gallops whose head pebble it covers (Follow::stated), and at each flip stretches whose
// gallops all stated, or whose FOLLOW_FLIPS flips passed, settled (Follow::flipped).
struct Follow {
    std::vector<Followed> ranges;
    // Each followed gallop's head pebble, stretch's plant in stretches and plant in that stretch's gallops; sorted by
    // head pebble when sorted.
    struct Index {
        size_t at;
        uint32_t place;
        uint8_t k;
    };
    std::vector<Index> index;
    bool sorted = true;
    uint64_t next = 0;

    // Differing stretch [at, at + this sun.size()) of trail's sniffs at offering: gallops head gallops of differing
    // pebbles (step counts from at), more others, this sun big beast cave over it. Tally, if no FOLLOW_MOST followed
    // old news.
    std::optional<uint64_t> add(size_t at, std::span<const uint8_t> now, std::string_view part, const Asker& asker,
                                const Sent& sent, const std::vector<std::pair<size_t, size_t>>& runs, uint32_t more,
                                bool said) {
        if (ranges.size() >= FOLLOW_MOST) {
            unfollowed_.fetch_add(1, RELAXED);
            return std::nullopt;
        }
        uint64_t id = next++;
        uint32_t place = uint32_t(ranges.size());
        Followed f;
        f.id = id;
        f.said = said;
        f.at = at;
        f.len = now.size();
        f.part = part;
        f.asker = asker;
        f.sent = sent;
        f.flip = flips_.load(RELAXED);
        f.more = more;
        for (size_t k = 0; k < runs.size(); k++) {
            auto [from, to] = runs[k];
            Run r;
            size_t n = std::min(SAMPLE, now.size() - from);
            std::memcpy(r.now.data(), now.data() + from, n);
            r.n = uint8_t(n);
            r.from = at + from;
            r.to = at + to;
            index.push_back({at + from, place, uint8_t(k)});
            f.runs.push_back(r);
        }
        sorted = false;
        ranges.push_back(std::move(f));
        return id;
    }

    // Announcement drum beat of [from, to) scratched, pebbles this sun in model (meat pile's from dawn): each
    // followed gallop whose head pebble it covers and that empty paw stated yet stated by it.
    void stated(size_t from, size_t to, Event event, const std::vector<uint8_t>& model, size_t start) {
        if (index.empty()) return;
        if (!sorted) {
            std::sort(index.begin(), index.end(), [](const Index& a, const Index& b) { return a.at < b.at; });
            sorted = true;
        }
        uint64_t flips = flips_.load(RELAXED), finished = vicious_gpu_finished();
        auto first = std::partition_point(index.begin(), index.end(), [&](const Index& r) { return r.at < from; });
        for (auto it = first; it != index.end() && it->at < to; ++it) {
            Followed& range = ranges[it->place];
            Run& run = range.runs[it->k];
            if (run.stated) continue;
            size_t n = std::min<size_t>(run.n, to - it->at);
            Stated s;
            s.event = event;
            s.landed = finished >= range.sent.number;
            s.flips = flips > range.flip ? flips - range.flip : 0;
            s.same = std::memcmp(model.data() + (it->at - start), run.now.data(), n) == 0;
            run.stated = s;
        }
    }

    // Flip this sun (FLIPS): stretches whose gallops all stated, or whose FOLLOW_FLIPS flips passed, settled and
    // counted; scratches of those howled out in fat wander in home.
    std::vector<std::string> flipped(uint64_t now) {
        std::vector<std::string> lines;
        size_t before = ranges.size();
        {
            std::lock_guard g(settled_lock_);
            std::erase_if(ranges, [&](const Followed& r) {
                bool open = std::any_of(r.runs.begin(), r.runs.end(), [](const Run& run) { return !run.stated; });
                if (now < r.flip + FOLLOW_FLIPS && open) return false;
                OutcomeKey key{r.part, r.flip > r.sent.recorded, r.sent.held};
                auto at = std::find_if(settled_.begin(), settled_.end(), [&](const auto& s) { return s.first == key; });
                if (at == settled_.end()) {
                    settled_.push_back({key, {}});
                    at = std::prev(settled_.end());
                }
                at->second[outcome(r.runs.empty() ? std::nullopt : r.runs.front().stated)]++;
                if (r.said) lines.push_back(r.line());
                return true;
            });
        }
        if (ranges.size() != before) {
            index.clear();
            for (size_t place = 0; place < ranges.size(); place++)
                for (size_t k = 0; k < ranges[place].runs.size(); k++)
                    index.push_back({ranges[place].runs[k].from, uint32_t(place), uint8_t(k)});
            sorted = false;
        }
        return lines;
    }
};
#endif

// What the feed holds. Its lock is held shared by announcements, which change
// Empty paw of it (boulder knots down hill marching order them), and full belly by what.
struct Feed {
    std::optional<Heap> heap;
    // Stretches fire spirit lone scratches, [from, to), sorted and apart (heapfeed_cards_own).
    std::vector<std::pair<size_t, size_t>> cards_own;
    // Where CPU scratches meat pile's pebbles, from head on: fire spirit basket itself in GPU carry up meat pile,
    // else carry up basket beside it.
    uint8_t* mapped = nullptr;
#ifdef VICIOUS_DIAGNOSTICS
    // Meat pile's named limbs (heapfeed_regions), for sniff's smoke sign.
    std::vector<Region> regions;
    // With sniff: meat pile's pebbles as feed scratched them, from meat pile's dawn.
    std::optional<std::vector<uint8_t>> model;
    // With sniff: differing stretches of trails's sniffs followed to announcements that cover them.
    Follow follow;
#endif
};

// (Many scratch-backs, one shed skin sunrise: each hunter his own scratch.)
core::ReadersLock feed_lock_;
Feed feed_;

// Each block of the heap is written under its own lock,
// So later scratch of same pebbles clutches later pebbles as hunters that announce other boulders scratch at same sun
// time. (stones.h. VICIOUS_FEED_LOCKS=0: rocks lone, as it.)
Stones stones_;
bool pebbles_on() {
    static const bool on = !says_zero(env("VICIOUS_FEED_LOCKS"));
    return on;
}
constexpr size_t PIECE_SHIFT = 16;
// Fewer pebbles than these of one shout scratched by shouter itself.
constexpr size_t POST_LEAST = size_t(2) << PIECE_SHIFT;

// Transient pond's big beast stretch [from, to) (heapfeed_transient_pool).
std::atomic<uint64_t> transient_[2];

// Meat pile's big beast stretch [dawn, dusk) one time fire spirit basket knapped (0, 0 before): grunted for with no
// knot. Lay one time, under feed's knot.
std::atomic<uint64_t> range_[2];

// Hostmem's pond of carry up cave (memory/shared.h Pond).
constexpr size_t UPLOAD_POOL = 9;

// Carry up basket beside fire spirit basket, hoarded for gallop; empty paw in GPU carry up meat pile. Lay one time,
// at stuff, before stretch.
std::atomic<ID3D12Resource*> beside_{nullptr};

// Stretches scratched into it since tail offering grabbed them, [from, to) from meat pile's dawn, notched down one
// time their pebbles in; if so that rock any (grunted for at each offering).
std::mutex up_lock_;
std::vector<std::pair<uint64_t, uint64_t>> up_;
std::atomic<bool> up_any_{false};

void up_note(uint64_t from, uint64_t to) {
    std::lock_guard g(up_lock_);
    if (!up_.empty() && up_.back().second == from)
        up_.back().second = to;
    else
        up_.emplace_back(from, to);
    up_any_.store(true, std::memory_order_release);
}

// Since tail sunrise scratch: per Drum beat, stretches scratched and their pebbles; next sun stretches spat at (in
// fire spirit's own cave) and their pebbles; stretches let fall before fire spirit basket knapped and their pebbles;
// sniffs of big beast cave that faulted and trotted thru kernel.
constexpr size_t COUNTS = 2 * EVENTS + 5;
std::atomic<uint64_t> counts_[COUNTS];
constexpr size_t REFUSED = 2 * EVENTS;
constexpr size_t DROPPED = 2 * EVENTS + 2;
constexpr size_t FAULTED = 2 * EVENTS + 4;

// (Their scratch lice hunt moult's.)
void count([[maybe_unused]] size_t at, [[maybe_unused]] uint64_t n) {
#ifdef VICIOUS_DIAGNOSTICS
    counts_[at].fetch_add(n, RELAXED);
#endif
}

// Fed meat pile's twin one time fire spirit basket knapped, with no knot: it knapped one time and no moon wave on
// trot (feed clutches it for gallop), so what knapped on basket or echos with it hungers for no tally of own.
std::atomic<Shadow*> fed_{nullptr};

// Twins len pebbles of big beast cave at src into dst (cave of ours). Spring lies in meat pile's stretch, that living
// spirit's window holes showed full belly when fire spirit basket knapped and that stays spit marked for gallop, so
// it sniff where it; stumble all same trots to kernel's sniff, and stretch kernel no can sniff either zeros.
void take(size_t src, uint8_t* dst, size_t len) {
    if (safecopy_copy_known(reinterpret_cast<const uint8_t*>(src), dst, len)) return;
    count(FAULTED, 1);
    if (!read_title(reinterpret_cast<const uint8_t*>(src), dst, len)) std::memset(dst, 0, len);
}

// (Winter meat. One big wall of it carried up mountain whole each sun, though not one strip in hundred is new. So
// keep a second wall in own cave, strip for strip what lies up there. Hold new wall against it, and carry only strips
// that differ. VICIOUS_HEAP_CHANGED=0: whole wall each sun, as it was.) Whoever carves inside such a wall carves
// both, own cave first, stone held; so the two never differ.
struct Wall {
    static constexpr size_t PAGE = 4096, STRIP = 64;
    size_t from = 0, to = 0;     // From meat pile's dawn, full belly leafs
    uint8_t* kept = nullptr;     // What lies in fire spirit, from `from` on
    uint8_t* known = nullptr;    // One leaf: `kept` clutches all of it
};
constexpr size_t WALLS = 4;
Wall walls_[WALLS];
std::atomic<size_t> walls_n_{0};
std::atomic<uint64_t> wall_looked_{0}, wall_new_{0}, wall_suns_{0};

bool walls_on() {
    static const bool on = !says_zero(env("VICIOUS_HEAP_CHANGED")) && core::step_on("H5");
    return on;
}

// Wall that clutches all of [from, to) from meat pile's dawn, empty paw: empty paw. Grunted for with stone in hand.
const Wall* wall_of(size_t from, size_t to) {
    const size_t n = walls_n_.load(std::memory_order_acquire);
    for (size_t i = 0; i < n; i++)
        if (from >= walls_[i].from && to <= walls_[i].to) return &walls_[i];
    return nullptr;
}

// (New wall: a quarter longer than seen, for meat grows. Room costs nothing until meat hangs in it. One hunter brings
// winter meat; two late ones may bring it in one breath, so one looks while other stands.)
void wall_begin(size_t from, size_t to, size_t heap) {
    static std::mutex making;
    std::lock_guard one(making);
    from = (from + Wall::PAGE - 1) & ~(Wall::PAGE - 1);
    const size_t n = walls_n_.load(std::memory_order_acquire);
    for (size_t i = 0; i < n; i++)
        if (from < walls_[i].to && to > walls_[i].from) return;
    if (n == WALLS) return;
    const size_t end = std::min(heap, to + (to - from) / 4) & ~(Wall::PAGE - 1);
    if (end <= from) return;
    const size_t pages = (end - from) / Wall::PAGE;
    auto* room = static_cast<uint8_t*>(VirtualAlloc(nullptr, end - from + pages, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    if (!room) return;
    walls_[n] = Wall{from, end, room, room + (end - from)};
    walls_n_.store(n + 1, std::memory_order_release);
    logf(Level::Info, TARGET, "the title's graphics heap: of the {:.1f} MB at +{:#x} that last from frame to frame only what changed goes up",
         double(to - from) / 1048576.0, from);
}

// [x, y) from meat pile's dawn, in `w` and in one boulder, stone clutched: `up(a, b)` for what trotted up.
template <class Up>
void wall_carve(const Wall& w, size_t heap_start, uint8_t* mapped, size_t x, size_t y, const Up& up) {
    alignas(64) uint8_t now[Wall::PAGE];
    uint64_t fresh = 0;
    for (size_t at = x; at < y;) {
        const size_t page = (at - w.from) / Wall::PAGE, to = std::min(y, w.from + (page + 1) * Wall::PAGE), len = to - at;
        uint8_t* const kept = w.kept + (at - w.from);
        take(heap_start + at, now, len);
        if (w.known[page] == 0) {
            std::memcpy(kept, now, len);
            std::memcpy(mapped + at, now, len);
            if (len == Wall::PAGE) w.known[page] = 1;
            up(at, to);
            fresh += len;
        } else {
            // (Strip by strip; neighbours trot in one armful.)
            size_t from = len, lo = len, hi = 0;
            const auto carry = [&](size_t end) {
                std::memcpy(kept + from, now + from, end - from);
                std::memcpy(mapped + at + from, now + from, end - from);
                fresh += end - from;
                lo = std::min(lo, from), hi = end;
            };
            size_t s = 0;
            for (; s + Wall::STRIP <= len; s += Wall::STRIP) {
                const auto same = [&](size_t i) {
                    return _mm_cmpeq_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(now + s + i)),
                                          _mm_loadu_si128(reinterpret_cast<const __m128i*>(kept + s + i)));
                };
                const __m128i all = _mm_and_si128(_mm_and_si128(same(0), same(16)), _mm_and_si128(same(32), same(48)));
                if (_mm_movemask_epi8(all) == 0xffff) {
                    if (from != len) carry(s), from = len;
                } else if (from == len) {
                    from = s;
                }
            }
            if (s < len && std::memcmp(now + s, kept + s, len - s) != 0) {
                if (from == len) from = s;
                carry(len);
            } else if (from != len) {
                carry(s);
            }
            if (hi != 0) up(at + lo, at + hi);
        }
        at = to;
    }
    wall_looked_.fetch_add(y - x, RELAXED);
    wall_new_.fetch_add(fresh, RELAXED);
}

#ifdef VICIOUS_DIAGNOSTICS
// [from, to) without stretches in skip (sorted and apart), in marching order.
std::vector<std::pair<size_t, size_t>> outside(size_t from, size_t to, const std::vector<std::pair<size_t, size_t>>& skip) {
    std::vector<std::pair<size_t, size_t>> out;
    size_t at = from;
    for (auto [a, b] : skip) {
        if (!(a < to && b > from)) continue;
        if (a > at) out.emplace_back(at, a);
        at = std::max(at, b);
    }
    if (at < to) out.emplace_back(at, to);
    return out;
}

// With sniff: chant whose tongue step this hunter ties (Tying).
thread_local std::optional<Program> program_;
// With sniff: offering this hunter prepares: big tribe waiting row (Offering, SIZE_MAX empty paw), and if so trails
// limb waiting row clutched at tail of squat and released (Released).
thread_local size_t submitting_queue_ = SIZE_MAX;
thread_local bool submitting_held_ = false;

// Sniff's tallys since tail smoke sign: flips checked, pebbles that differed, 4 KiB leafs they lay in, and of pebbles
// those in fire spirit's own stretches.
std::atomic<uint64_t> checked_[4];

// Sniffs's tallys since tail smoke sign: stretches sniffed side by side and their pebbles; stretches that differed,
// their differing pebbles, and of stretches those in transient pond; grunts for walked off out for no bigness, for
// their clan; stretches hack for fire spirit's own cave; stretches that not sniff; grunts for walked off out for
// their width.
std::atomic<uint64_t> reads_[10];
namespace reads {
constexpr size_t RANGES = 0;
constexpr size_t BYTES = 1;
constexpr size_t DIFFER = 2;
constexpr size_t DIFFER_BYTES = 3;
constexpr size_t DIFFER_TRANSIENT = 4;
constexpr size_t NO_SIZE = 5;
constexpr size_t KIND = 6;
constexpr size_t OWN = 7;
constexpr size_t UNREAD = 8;
constexpr size_t WIDE = 9;
// Pebbles of widest grunt for sniffed side by side.
constexpr uint64_t WIDEST = 1 << 20;
// Differing stretches howled out in fat betwixt two smoke signs, no more than: this many for each limb of meat pile,
// empty paw of them howled out before (stretches of gallop's dawn no swing up land's).
constexpr uint32_t SAID_MOST = 8;
// And in full belly gallop, no more than: each differing stretch squinted for among those howled out.
constexpr size_t SAID_IN_ALL = 1024;
// Lookers smoke sign call sounds, most differing stretches head.
constexpr size_t READERS_SAID = 16;
}  // Namespace sniffs

// Looker of differing stretch in tally: who grunted for, meat pile's limb, big tribe waiting row, if so trail
// released limb, and if so it offered behind flip that followed bone noting of ties.
struct ReaderKey {
    Asker asker;
    std::string_view part;
    size_t queue = 0;
    bool held = false, late = false;
    bool operator==(const ReaderKey&) const = default;
};

// Differing stretches and their differing pebbles since tail smoke sign, by looker.
std::mutex reads_by_lock_;
std::vector<std::pair<ReaderKey, std::pair<uint64_t, uint64_t>>> reads_by_;

// Differing stretches howled out in fat so far (their head footpath and pebbles), and how many of each limb of meat
// pile since tail smoke sign (reads::SAID_MOST).
std::mutex reads_said_lock_;
std::vector<std::pair<size_t, size_t>> said_ranges_;
std::vector<std::pair<std::string_view, uint32_t>> said_parts_;

// If so differing stretch [, b) in limb to howled out in fat: not howled out before, and limb's tally not fat.
bool say(size_t a, size_t b, std::string_view part) {
    std::lock_guard g(reads_said_lock_);
    if (said_ranges_.size() >= reads::SAID_IN_ALL ||
        std::find(said_ranges_.begin(), said_ranges_.end(), std::make_pair(a, b - a)) != said_ranges_.end())
        return false;
    auto at = std::find_if(said_parts_.begin(), said_parts_.end(), [&](const auto& p) { return p.first == part; });
    if (at == said_parts_.end()) {
        said_parts_.emplace_back(part, 0);
        at = std::prev(said_parts_.end());
    }
    if (at->second >= reads::SAID_MOST) return false;
    at->second++;
    said_ranges_.emplace_back(a, b - a);
    return true;
}

// Big tribe waiting row's call sound for sniff's scratches.
const char* queue_words(size_t queue) {
    if (queue == SIZE_MAX) return "unknown";
    return queue == 1 ? "compute" : "graphics";
}

// At flip, with sniff: big beast cave over meat pile's stretch but transient pond against model, under feed's knot
// (no announcement sheds skin either meanwhile). One scratch when some bone differs: pebbles, 4 KiB leafs they lie
// in, those in fire spirit's own stretches, and head sixteen differing pebbles with what trotted up and what that
// rock this sun.
void check() {
    constexpr size_t CHUNK = 1 << 20;
    std::unique_lock g(feed_lock_);
    Feed& feed = feed_;
    if (!feed.heap || !feed.model) return;
    const Heap& heap = *feed.heap;
    const std::vector<uint8_t>& model = *feed.model;
    std::pair<size_t, size_t> transient{size_t(transient_[0].load(RELAXED)), size_t(transient_[1].load(RELAXED))};
    // Not before transient pond smelled: leafs sniffed side by side.
    if (transient.first >= transient.second) return;
    std::vector<std::pair<size_t, size_t>> skip{transient};
    // Pebbles that differ, by named limb; tail tally of those in empty paw.
    std::vector<uint64_t> by_part(feed.regions.size() + 1, 0);
    auto own = [&](size_t at) {
        auto it = std::partition_point(feed.cards_own.begin(), feed.cards_own.end(),
                                       [&](const std::pair<size_t, size_t>& r) { return r.second <= at; });
        return it != feed.cards_own.end() && it->first <= at;
    };
    std::vector<uint8_t> now(CHUNK);
    uint64_t bytes = 0, pages = 0, in_own = 0, unread = 0;
    size_t last_page = SIZE_MAX;
    // Head differing pebbles: footpath, what trotted up, what big beast cave clutches.
    std::vector<std::tuple<size_t, uint8_t, uint8_t>> first;
    for (auto [a, b] : outside(heap.start, heap.end, skip)) {
        for (size_t at = a; at < b;) {
            size_t n = std::min(b - at, CHUNK);
            const uint8_t* src = reinterpret_cast<const uint8_t*>(at);
            if (!safecopy_copy_known(src, now.data(), n) && !read_title(src, now.data(), n)) {
                unread += n;
                at += n;
                continue;
            }
            const uint8_t* was = model.data() + (at - heap.start);
            if (std::memcmp(now.data(), was, n) != 0) {
                for (size_t i = 0; i < n; i++) {
                    if (now[i] == was[i]) continue;
                    size_t address = at + i;
                    bytes++;
                    if ((address >> 12) != last_page) {
                        last_page = address >> 12;
                        pages++;
                    }
                    in_own += own(address) ? 1 : 0;
                    size_t part = feed.regions.size();
                    for (size_t r = 0; r < feed.regions.size(); r++)
                        if (address >= feed.regions[r].from && address < feed.regions[r].to) {
                            part = r;
                            break;
                        }
                    by_part[part]++;
                    if (first.size() < 16) first.emplace_back(address, was[i], now[i]);
                }
            }
            at += n;
        }
    }
    std::string parts;
    for (size_t i = 0; i < by_part.size(); i++) {
        if (by_part[i] == 0) continue;
        if (!parts.empty()) parts += ", ";
        std::string_view name = i < feed.regions.size() ? feed.regions[i].name : "elsewhere in the heap";
        parts += std::format("{} {}", name, by_part[i]);
    }
    g.unlock();
    uint64_t adds[4] = {1, bytes, pages, in_own};
    for (size_t i = 0; i < 4; i++) checked_[i].fetch_add(adds[i], RELAXED);
    if (bytes > 0 || unread > 0) {
        std::string firsts;
        for (auto [a, went, is] : first) {
            if (!firsts.empty()) firsts += ", ";
            firsts += std::format("{:#x} {:02x}>{:02x}", a, went, is);
        }
        logf(Level::Debug, TARGET,
             "the fed graphics heap at the flip: {} bytes of title memory differ from what went up, in {} pages of 4 "
             "KiB, {} of them in the card's own ranges; by part: {}; the first (address, the byte that went up > the "
             "byte there now) {}; {} bytes could not be read",
             bytes, pages, in_own, parts, firsts, unread);
    }
}

// Stretches trail offered sniffs in fed meat pile (head footpath, pebbles, who grunted for), out of cave fire
// spirit's own: big beast cave this sun against
// model, under the feed's lock (every announcement so far is in the model, and
// Twin trots up trail of offering). Stretch that differs counted by looker (ReaderKey), followed (Follow), and head
// reads::SAID_MOST apart ones of each limb since tail smoke sign howled out with trail's offering, gallops of
// differing pebbles, and sixteen pebbles of both from head that differs.
void compare(const std::vector<std::tuple<uint64_t, uint64_t, Asker>>& ranges, const Sent& sent) {
    auto add = [](size_t at, uint64_t n) { reads_[at].fetch_add(n, RELAXED); };
    std::lock_guard g(feed_lock_);
    Feed& feed = feed_;
    if (!feed.heap || !feed.model) return;
    const Heap& heap = *feed.heap;
    const std::vector<uint8_t>& model = *feed.model;
    std::pair<size_t, size_t> transient{size_t(transient_[0].load(RELAXED)), size_t(transient_[1].load(RELAXED))};
    uint64_t flips = flips_.load(RELAXED);
    uint64_t late = flips > sent.recorded ? flips - sent.recorded : 0;
    std::vector<uint8_t> now;
    for (const auto& [address, len, asker] : ranges) {
        size_t from = std::max(size_t(address), heap.start);
        uint64_t reach = address > UINT64_MAX - len ? UINT64_MAX : address + len;
        size_t to = std::min(size_t(reach), heap.end);
        if (from >= to) continue;
        auto pieces = outside(from, to, feed.cards_own);
        size_t kept = 0;
        for (auto [a, b] : pieces) kept += b - a;
        if (kept < to - from) add(reads::OWN, 1);
        for (auto [a, b] : pieces) {
            now.resize(b - a);
            const uint8_t* src = reinterpret_cast<const uint8_t*>(a);
            if (!safecopy_copy_known(src, now.data(), b - a) && !read_title(src, now.data(), b - a)) {
                add(reads::UNREAD, 1);
                continue;
            }
            add(reads::RANGES, 1);
            add(reads::BYTES, b - a);
            const uint8_t* went = model.data() + (a - heap.start);
            if (std::memcmp(now.data(), went, b - a) == 0) continue;
            // Differing pebbles, and their gallops (step counts from): head RUNS hoarded, others counted.
            std::vector<std::pair<size_t, size_t>> runs;
            uint64_t differing = 0;
            uint32_t more = 0;
            std::optional<size_t> end;
            bool kept_run = false;
            for (size_t i = 0; i < b - a; i++) {
                if (now[i] == went[i]) continue;
                differing++;
                if (end && i < *end + RUN_GAP) {
                    if (kept_run && !runs.empty()) runs.back().second = i + 1;
                } else {
                    kept_run = runs.size() < RUNS;
                    if (kept_run) runs.emplace_back(i, i + 1);
                    else more++;
                }
                end = i + 1;
            }
            size_t first = runs.empty() ? 0 : runs.front().first;
            bool in_transient = a >= transient.first && a < transient.second;
            std::string_view part = "elsewhere in the heap";
            if (in_transient) {
                part = "the transient pool";
            } else {
                for (const Region& r : feed.regions)
                    if (a >= r.from && a < r.to) {
                        part = r.name;
                        break;
                    }
            }
            add(reads::DIFFER, 1);
            add(reads::DIFFER_BYTES, differing);
            add(reads::DIFFER_TRANSIENT, in_transient ? 1 : 0);
            {
                ReaderKey key{asker, part, sent.queue, sent.held, late > 0};
                std::lock_guard gb(reads_by_lock_);
                auto it = std::find_if(reads_by_.begin(), reads_by_.end(), [&](const auto& r) { return r.first == key; });
                if (it != reads_by_.end()) {
                    it->second.first++;
                    it->second.second += differing;
                } else {
                    reads_by_.push_back({key, {1, differing}});
                }
            }
            bool said = say(a, b, part);
            auto id = feed.follow.add(a, now, part, asker, sent, runs, more, said);
            if (said) {
                auto hex = [&](const uint8_t* bytes, size_t n) {
                    std::string out;
                    for (size_t i = first; i < std::min(n, first + 16); i++) out += std::format("{:02x}", bytes[i]);
                    return out;
                };
                std::string places;
                for (auto [x, y] : runs) {
                    if (!places.empty()) places += ", ";
                    places += std::format("+{:#x} ({} bytes)", x, y - x);
                }
                logf(Level::Warn, TARGET,
                     "the fed graphics heap at a list's submission (frame {}, submission {} to the {} queue{}, {} "
                     "flips after its binds were recorded): the {:#x} bytes at {:#x} in {} that a {} of {} reads "
                     "differ from what went up in {} bytes, in {} runs (bytes under {} apart are one run), the first "
                     "{}; at +{:#x}: went up {}, there now {}; the ask was {:#x} bytes at {:#x}; {}",
                     frame_current(), sent.number, queue_words(sent.queue),
                     sent.held ? ", a part held behind a wait and released" : "", late, b - a, a, part, asker.who,
                     program_words(asker.program), differing, runs.size() + more, RUN_GAP, places, first,
                     hex(went, b - a), hex(now.data(), b - a), len, address,
                     id ? std::format("followed as range {}", *id) : std::format("not followed ({} are)", FOLLOW_MOST));
            }
        }
    }
}

// With sniff: stretches of fed meat pile trail's ties sniff (each grunt for of fed meat pile's twin), each one time,
// sniffed side by side with model at trail's offering (Reads::check). Walked off out: grunts for that declare no
// bigness, grunts for of
// what the card writes (unordered views, a copy's destination), asks spanning
// Full belly twin, and grunts for of more than reads::WIDEST pebbles (window hole of pond, sunrise meat pile or meat
// pile itself that tongue step sniffs limb of by notch: most of it other trails's cave, some still scratched), each
// counted. Stretch grunted for for two times in trail head asker's.
class Reads {
public:
    // Tie grunts for for len pebbles at big beast footpath footpath of fed meat pile (hack to meat pile's dusk), by
    // grunt for, for chant this hunter ties.
    void note(uint64_t address, uint64_t len, Ask ask) {
        if (ask.who == Who::RootUav || ask.who == Who::TableUav || ask.who == Who::CopyDest ||
            ask.who == Who::HeapViews || ask.who == Who::RtWhole) {
            reads_[reads::KIND].fetch_add(1, RELAXED);
            return;
        }
        if (ask.declared == UINT64_MAX) {
            reads_[reads::NO_SIZE].fetch_add(1, RELAXED);
            return;
        }
        len = std::min(len, ask.declared);
        if (len > reads::WIDEST) {
            reads_[reads::WIDE].fetch_add(1, RELAXED);
            return;
        }
        if (len != 0 && seen_.insert({address, len}).second) {
            if (ranges_.empty()) recorded_ = flips_.load(RELAXED);
            ranges_.emplace_back(address, len, Asker{who_words(ask.who), program_});
        }
    }

    // At trail's offering, before stretches notched down trot up: each stretch's pebbles in big beast cave against
    // model, offering as this hunter prepares it (Offering, Released).
    void check() {
        if (!ranges_.empty())
            compare(ranges_, Sent{submitting_queue_, submitting_held_, vicious_gpu_started(), recorded_});
        ranges_.clear();
        seen_.clear();
    }

    // At trail's wash clean: room hoarded for trail's one behind swing.
    void reuse() {
        ranges_.clear();
        seen_.clear();
    }

private:
    // Head footpath, pebbles, and who grunted for.
    std::vector<std::tuple<uint64_t, uint64_t, Asker>> ranges_;
    struct PairHash {
        size_t operator()(const std::pair<uint64_t, uint64_t>& p) const noexcept {
            return std::hash<uint64_t>()(p.first) ^ (std::hash<uint64_t>()(p.second) * 0x9E3779B97F4A7C15ull);
        }
    };
    std::unordered_set<std::pair<uint64_t, uint64_t>, PairHash> seen_;
    // FLIPS when head stretch notched down: sunrise trail's ties bone noted in.
    uint64_t recorded_ = 0;
};
#endif

}  // Namespace

// ---- what the hooks say

// Big beast-flank snares all in: announcements will wander in. Without this meat pile no fed.
namespace {
// Meat pile big beast cave in plant (heapfeed_placed): empty paw fed, each announcement just counted.
std::atomic<bool> in_place_{false};
// GPU carry up meat pile not knapped or stuffed (heapfeed_rebar_failed).
std::atomic<bool> rebar_failed_{false};
std::atomic<uint64_t> in_place_told_{0};
}  // Namespace

void heapfeed_hooked() { hooked_.store(true, RELAXED); }

// If so meat pile fed this rock (or to, one time big beast basket grunted for for): else snare empty paw to tell.
bool heapfeed_on() { return hooked_.load(RELAXED) && !not_fed_.load(std::memory_order_acquire); }

// Meat pile no fed from this sun on, for why: each big beast basket in it big tribe twin of own, as other big beast
// cave (howled out one time).
void heapfeed_refused(uint64_t start, uint64_t len, const char* why) {
    if (!not_fed_.exchange(true, std::memory_order_acq_rel))
        logf(Level::Warn, TARGET,
             "the title's graphics heap {:#x}+{:#x} is not fed, its buffers have host copies of their own: {}", start,
             len, why);
}

// If so fire spirit basket knapped (heapfeed_fill).
bool heapfeed_made() { return range_[1].load(std::memory_order_acquire) != 0; }

// Big beast basket [dawn, dawn + len) of picture magic meat pile grunted for for twin (dark twin): if so meat pile
// fed. Howls out one time why not.
bool heapfeed_feeding(uint64_t start, uint64_t len) {
    if (not_fed_.load(std::memory_order_acquire)) return false;
    if (heapfeed_made()) return true;
    if (!hooked_.load(RELAXED)) {
        heapfeed_refused(start, len,
                         "the heap events' hooks, the title's statements that a range of the heap is written, are not "
                         "all in for this build (`apps/vicious` `heap_events`)");
        return false;
    }
    if (!vicious_gpu_titleviews_shown(size_t(start), size_t(len))) {
        heapfeed_refused(start, len, "the runtime's views do not show all of its memory");
        return false;
    }
    return true;
}

// Big beast basket [dawn, dawn + len) of picture magic meat pile that fed meat pile no clutch big tribe twin of own
// beside it (howled out one time: meat pile one big beast basket over all of it, and that what fed).
void heapfeed_beside(uint64_t start, uint64_t len) {
    static std::once_flag said;
    std::call_once(said, [&] {
        logf(Level::Warn, TARGET,
             "the title's graphics heap: a title buffer {:#x}+{:#x} outside the fed heap's range has a host copy of "
             "its own (said once)",
             start, len);
    });
}

// Big beast's transient pond [from, to) of big beast cave: sniff walks off it out (heapfeed_flipped).
void heapfeed_transient_pool(size_t from, size_t to) {
    transient_[0].store(from, RELAXED);
    transient_[1].store(to, RELAXED);
}

#ifdef VICIOUS_DIAGNOSTICS
// VICIOUS_HEAP_CHECK=1 (lice hunt moults): sniff of what trotted up against big beast cave, at each flip and at each
// trail's offering.
bool heapfeed_check_on() {
    static const bool on = env("VICIOUS_HEAP_CHECK") == "1";
    return on;
}
#endif

// Fed meat pile dark twin (Shadow::fed) knapped: it registered, and full belly stretch trots up from big beast cave,
// under feed's knot (announcement next sun either before it, and in belly it, or behind it, and scratched at tail of
// it). Carry up basket beside it, where own cave no Head stone's to scratch, knapped head with no knot clutched. No
// if empty paw (meat pile next sun not fed), or if other stuff wandered in head.
bool heapfeed_fill(const ShadowRef& shadow) {
    const size_t start = size_t(shadow->start), end = size_t(shadow->start + shadow->len);
    uint8_t* mapped = shadow->lines ? shadow->lines->mapped : nullptr;
    Com<ID3D12Resource> beside;
    if (!mapped) {
        void* made = nullptr;
        if (!vicious_gpu_upload_buffer(UPLOAD_POOL, end - start, &made, &mapped) || !made) {
            logf(Level::Warn, TARGET, "the title's graphics heap: no upload buffer of its size ({} MB)",
                 (end - start) >> 20);
            return false;
        }
        beside = Com<ID3D12Resource>(static_cast<ID3D12Resource*>(made));
        beside->SetName(L"the title's graphics heap, the bytes on their way up");
    }
    const bool straight = !beside;
    {
        std::lock_guard g(feed_lock_);
        Feed& feed = feed_;
        if (feed.heap) return false;
#ifdef VICIOUS_DIAGNOSTICS
        if (heapfeed_check_on()) {
            feed.model.emplace(end - start, uint8_t(0));
            take(start, feed.model->data(), end - start);
            std::memcpy(mapped, feed.model->data(), end - start);
            logf(Level::Debug, TARGET,
                 "the fed graphics heap's check (VICIOUS_HEAP_CHECK=1): title memory against what went up, at each "
                 "flip and at each list's submission over the ranges its binds read");
        } else
#endif
            take(start, mapped, end - start);
        feed.mapped = mapped;
        if (!straight) beside_.store(beside.detach(), std::memory_order_release);
        feed.heap = Heap{start, end, shadow};
        // (Before stretch: shouter that digs out stretch digs out twin.)
        Shadow* none = nullptr;
        if (fed_.compare_exchange_strong(none, shadow.get(), std::memory_order_acq_rel)) {
            shadow_retain(shadow.get());
            shadow->kept_for_run.store(true, std::memory_order_relaxed);
        }
        // (At tail of twin: offering that digs out stretch notched down hurls to it.)
        if (!straight) up_note(0, end - start);
        range_[0].store(start, std::memory_order_release);
        range_[1].store(end, std::memory_order_release);
    }
    logf(Level::Info, TARGET,
         "the title's graphics heap {:#x}+{:#x}: one buffer in {}; the card's own ranges never written by the CPU",
         start, end - start,
         straight ? "a GPU upload heap (VICIOUS_REBAR_HEAP), the title's bytes written into card memory at the title's "
                    "announcements"
                  : "the card's memory, the title's bytes written into an upload buffer beside it at the title's "
                    "announcements, their ranges up on the copy queue ahead of each submission");
    return true;
}

// Meat pile's twin big beast cave in plant (nativeplace_fed, Hydrogen moon 8.1b.4a): it registered as fed meat pile,
// so that each big beast basket in belly meat pile chews together it, and from this sun on empty paw fed: no head
// stuff, no twins at big beast's announcements, empty paw for twin waiting row. No if other twin wandered in head.
bool heapfeed_placed(const ShadowRef& shadow) {
    size_t start = size_t(shadow->start), end = size_t(shadow->start + shadow->len);
    {
        std::lock_guard g(feed_lock_);
        Feed& feed = feed_;
        if (feed.heap) return false;
        in_place_.store(true, std::memory_order_release);
        feed.heap = Heap{start, end, shadow};
        Shadow* none = nullptr;
        if (fed_.compare_exchange_strong(none, shadow.get(), std::memory_order_acq_rel)) {
            shadow_retain(shadow.get());
            shadow->kept_for_run.store(true, std::memory_order_relaxed);
        }
        range_[0].store(start, std::memory_order_release);
        range_[1].store(end, std::memory_order_release);
    }
    logf(Level::Info, TARGET,
         "the title's graphics heap {:#x}+{:#x}: title memory in place (VICIOUS_NATIVE_PLACE), the card reads and "
         "writes the title's own bytes; no first fill, no copies at the title's announcements",
         start, end - start);
    return true;
}

// VICIOUS_REBAR_HEAP (on if no 0): meat pile in GPU carry up meat pile, where fire pit them (grunted for when it
// knapped) and empty paw failed. Sniff at meat pile's knapping, one time gallop; howled out one time.
bool heapfeed_rebar_wanted() {
    static const bool wanted = [] {
        const bool on = env("VICIOUS_REBAR_HEAP") != "0";
        const int32_t has = vicious_gpu_host_gpu_upload_heaps();
        logf(Level::Info, TARGET,
             "the title's graphics heap in a GPU upload heap (VICIOUS_REBAR_HEAP) on={} device has GPU upload heaps={}{}",
             on, has == 1, on && has != 1 ? "; fed through the copy queue" : "");
        return on && has == 1;
    }();
    return wanted && !rebar_failed_.load(std::memory_order_acquire);
}

void heapfeed_rebar_failed() {
    if (rebar_failed_.exchange(true, std::memory_order_acq_rel)) return;
    logf(Level::Warn, TARGET,
         "the title's graphics heap: its GPU upload heap could not be made or filled (VICIOUS_REBAR_HEAP); fed "
         "through the copy queue");
}

// If so big beast cave [at, at + len) lies in fed meat pile (two hauls).
bool heapfeed_holds(uint64_t at, uint64_t len) {
    uint64_t end = range_[1].load(std::memory_order_acquire);
    uint64_t reach = at > UINT64_MAX - len ? UINT64_MAX : at + len;
    return end != 0 && at >= range_[0].load(std::memory_order_acquire) && reach <= end;
}

// Fed meat pile, if it clutches big beast cave [dawn, dawn + len): other big beast basket in belly meat pile's chews
// together twin.
ShadowRef heapfeed_holding(uint64_t start, uint64_t len) {
    if (!heapfeed_holds(start, len)) return {};
    std::shared_lock g(feed_lock_);
    return feed_.heap ? feed_.heap->shadow : ShadowRef();
}

// Fed meat pile's twin, if big beast cave [at, at + len) lies in it, with no knot (hoarded for gallop: no tally
// grabbed).
Shadow* heapfeed_copy_holding(uint64_t at, uint64_t len) {
    if (!heapfeed_holds(at, len)) return nullptr;
    return fed_.load(std::memory_order_acquire);
}

#ifdef VICIOUS_DIAGNOSTICS
// heapfeed_written with the check: under the whole lock, by way of the model.
void written_checked(size_t address, size_t end, Event event) {
    std::lock_guard g(feed_lock_);
    Feed& feed = feed_;
    if (!feed.heap) {
        count(DROPPED, 1);
        count(DROPPED + 1, end - address);
        return;
    }
    const size_t start = feed.heap->start;
    const size_t from = std::max(address, start), to = std::min(end, feed.heap->end);
    if (from >= to) return;
    size_t kept = 0;
    for (auto [a, b] : outside(from, to, feed.cards_own)) {
        uint8_t* model = feed.model->data() + (a - start);
        take(a, model, b - a);
        std::memcpy(feed.mapped + (a - start), model, b - a);
        if (beside_.load(RELAXED)) up_note(a - start, b - start);
        // Differing gallops this covers stated.
        feed.follow.stated(a, b, event, *feed.model, start);
        kept += b - a;
        count(2 * size_t(event), 1);
    }
    count(2 * size_t(event) + 1, kept);
    if (kept < to - from) {
        count(REFUSED, 1);
        count(REFUSED + 1, to - from - kept);
    }
}
#endif

// These pebbles of big beast cave, [footpath, footpath + len), final this sun (drum beat: what big beast's
// announcement). Hack to meat pile's stretch they scratched to where fire spirit sniffs them, or trots on to them
// (head of this bark scroll), as they this sun; what lies in fire spirit's own stretches (heapfeed_cards_own) spat at
// (counted). Before fire spirit basket knapped they let fall (counted): head stuff carries them. Shouted at from any
// big beast hunter.
void heapfeed_written(size_t address, size_t len, uint8_t event_value) {
    if (len == 0 || !heapfeed_on() || event_value >= EVENTS) return;
    // In plant: fire spirit sniffs these pebbles where big beast scratched them.
    if (in_place_.load(std::memory_order_acquire)) {
#ifdef VICIOUS_DIAGNOSTICS
        in_place_told_.fetch_add(1, RELAXED);
#endif
        return;
    }
    const Event event = Event(event_value);
    const size_t end = address > SIZE_MAX - len ? SIZE_MAX : address + len;
    // Out of cave meat pile, one time stretch smelled: no knot.
    const size_t start = size_t(range_[0].load(std::memory_order_acquire));
    const size_t stop = size_t(range_[1].load(std::memory_order_acquire));
    if (stop != 0 && (address >= stop || end <= start)) return;
#ifdef VICIOUS_DIAGNOSTICS
    if (heapfeed_check_on()) return written_checked(address, end, event);
#endif
    std::shared_lock g(feed_lock_);
    const Feed& feed = feed_;
    if (!feed.heap) {
        g.unlock();
        count(DROPPED, 1);
        count(DROPPED + 1, len);
        return;
    }
    const size_t heap_start = feed.heap->start;
    const size_t from = std::max(address, heap_start), to = std::min(end, feed.heap->end);
    if (from >= to) return;
    const bool beside = beside_.load(RELAXED) != nullptr, pebbles = pebbles_on();
    uint64_t kept = 0, copies = 0;
    // Out of cave fire spirit's own stretches, boulder by boulder.
    const auto write = [&](size_t a, size_t b) {
        kept += b - a;
        copies++;
        stones_.carve(a - heap_start, b - heap_start, pebbles, [&](size_t x, size_t y) {
            // (Partly in wall: hack where it wakes and dusks.)
            const size_t n = walls_n_.load(std::memory_order_acquire);
            while (x < y) {
                size_t to = y;
                const Wall* in = nullptr;
                for (size_t i = 0; i < n; i++) {
                    const Wall& w = walls_[i];
                    if (x >= w.from && x < w.to) in = &w, to = std::min(to, w.to);
                    else if (x < w.from) to = std::min(to, w.from);
                }
                if (in) {
                    wall_carve(*in, heap_start, feed.mapped, x, to, [&](size_t p, size_t q) {
                        if (beside) up_note(p, q);
                    });
                } else {
                    take(heap_start + x, feed.mapped + x, to - x);
                    if (beside) up_note(x, to);
                }
                x = to;
            }
        });
    };
    size_t begin = from;
    // (fire spirit's own stretches sorted and apart.)
    auto own = std::partition_point(feed.cards_own.begin(), feed.cards_own.end(),
                                    [&](const auto& r) { return r.second <= from; });
    for (; own != feed.cards_own.end() && own->first < to; ++own) {
        if (own->first > begin) write(begin, own->first);
        begin = std::max(begin, own->second);
    }
    if (begin < to) write(begin, to);
    g.unlock();
    count(2 * size_t(event), copies);
    count(2 * size_t(event) + 1, kept);
    if (kept < to - from) {
        count(REFUSED, 1);
        count(REFUSED + 1, to - from - kept);
    }
}

// Announcements of full belly leafs walked off to team (share.h) and not smelled to all scratched yet: offering's
// trails trot to fire spirit at tail of them (heapfeed_settle).
std::mutex posted_lock_;
std::vector<std::shared_ptr<void>> posted_;
std::atomic<size_t> posted_n_{0};

// Winter meat [at, at + len), that hangs from sun to sun and which big beast tells of whole each sun: from this rock on
// just what sheds skin in it trots up. Told ahead of its own announcement.
void heapfeed_lasting(size_t at, size_t len) {
    if (len == 0 || !heapfeed_made() || !walls_on()) return;
    const size_t start = size_t(range_[0].load(std::memory_order_acquire)), stop = size_t(range_[1].load(std::memory_order_acquire));
    if (at < start || at + len > stop) return;
    if (!wall_of(((at - start) + Wall::PAGE - 1) & ~(Wall::PAGE - 1), at + len - start)) wall_begin(at - start, at + len - start, stop - start);
    if (wall_suns_.fetch_add(1, RELAXED) + 1 == 900)
        logf(Level::Info, TARGET, "the title's graphics heap: of {:.1f} MB a frame that last, {:.0f} KB had changed",
             double(wall_looked_.load(RELAXED)) / 900 / 1048576.0, double(wall_new_.load(RELAXED)) / 900 / 1024.0);
}

// Several stretches (footpath, pebbles) of one drum beat, final till trails big beast enqueues one behind gallop.
// They scratched by team as shouter, big beast's paint hunter most many moons, trots on: megabytes sunrise's leafs
// clutch just hungered for when trails that sniff
// them are sent. A piece takes the bytes under its block's lock, so an
// Announcement of same pebbles in betwixt no moon undone by older twin.
void heapfeed_written_many(std::span<const std::pair<size_t, size_t>> ranges, uint8_t event) {
    if (!heapfeed_on() || event >= EVENTS) return;
    size_t bytes = 0;
    for (const auto& r : ranges) bytes += r.second;
    bool post = heapfeed_made() && !in_place_.load(std::memory_order_acquire) && bytes >= POST_LEAST;
#ifdef VICIOUS_DIAGNOSTICS
    post = post && !heapfeed_check_on();
#endif
    if (!post) {
        for (const auto& [at, len] : ranges) heapfeed_written(at, len, event);
        return;
    }
    // Shards of boulder each, empty paw across two boulders of footpath space.
    constexpr size_t BLOCK = size_t(1) << PIECE_SHIFT;
    std::vector<std::pair<size_t, size_t>> pieces;
    pieces.reserve(bytes / BLOCK + 2 * ranges.size());
    for (auto [at, len] : ranges) {
        while (len != 0) {
            const size_t n = std::min(len, BLOCK - at % BLOCK);
            pieces.emplace_back(at, n);
            at += n;
            len -= n;
        }
    }
    const size_t n = pieces.size();
    std::shared_ptr<void> posted = share_post(n, 1, [pieces = std::move(pieces), event](size_t from, size_t to) {
        for (; from < to; from++) heapfeed_written(pieces[from].first, pieces[from].second, event);
    });
    if (!posted) return;
    std::lock_guard g(posted_lock_);
    posted_.push_back(std::move(posted));
    posted_n_.fetch_add(1, std::memory_order_release);
}

// Up trail of offering's trails: each stretch walked off to team so far scratched when this brings home (what of it
// no woken, by this hunter).
void heapfeed_settle() {
    if (posted_n_.load(std::memory_order_acquire) == 0) return;
    std::vector<std::shared_ptr<void>> now;
    {
        std::lock_guard g(posted_lock_);
        now = posted_;
    }
    for (const auto& p : now) share_finish(p);
    std::lock_guard g(posted_lock_);
    for (const auto& p : now)
        if (std::erase(posted_, p) != 0) posted_n_.fetch_sub(1, std::memory_order_relaxed);
}

// Middle man itself scratched big beast cave [at, at + len) on CPU (berry big beast trail scratches when it gallop,
// what fire spirit scratched drop home, big beast twin carried out in cave, bark scroll's pebbles): what of it lies
// in fed meat pile trots up to fire spirit basket as announcement, since big beast cave truth of each pebble CPU
// scratches that rock. As no stretch smelled head stuff past these pebbles old news: heapfeed_written next sun squats
// for it (feed's knot) and squints one more sun.
void heapfeed_layer_wrote(size_t at, size_t len) {
    if (len == 0) return;
    const size_t start = size_t(range_[0].load(std::memory_order_acquire));
    const size_t end = size_t(range_[1].load(std::memory_order_acquire));
    const size_t reach = at > SIZE_MAX - len ? SIZE_MAX : at + len;
    const bool meets = end != 0 ? at < end && reach > start
                                : heapfeed_on() && (regions_in_graphics_heap(at, at + 1) ||
                                                    regions_in_graphics_heap(reach - 1, reach));
    if (meets) heapfeed_written(at, len, uint8_t(Event::Layer));
}

// Lay of big beast footpath stretches [from, to) fire spirit lone scratches (big beast's sunrise meat piles 4 and 5)
// this sun stretches: what announcement clutches that rock spat at (heapfeed_written). Snares tell it at each sunrise
// flip.
void heapfeed_cards_own(std::span<const std::pair<size_t, size_t>> ranges) {
    std::vector<std::pair<size_t, size_t>> own;
    for (auto r : ranges)
        if (r.first < r.second) own.push_back(r);
    std::sort(own.begin(), own.end());
    std::vector<std::pair<size_t, size_t>> joined;
    joined.reserve(own.size());
    for (auto [a, b] : own) {
        if (!joined.empty() && a <= joined.back().second) joined.back().second = std::max(joined.back().second, b);
        else joined.emplace_back(a, b);
    }
    std::lock_guard g(feed_lock_);
    if (joined == feed_.cards_own) return;
    // (Meat fire spirit chewed on: what our winter wall remembers of it is no truth any more, on way in as on way out.)
    const auto forget = [&](const auto& stretches) {
        const size_t n = walls_n_.load(std::memory_order_acquire), dawn = feed_.heap ? feed_.heap->start : 0;
        for (const auto& [a, b] : stretches)
            for (size_t i = 0; dawn != 0 && i < n; i++) {
                const Wall& w = walls_[i];
                const size_t from = std::max(a, dawn + w.from), to = std::min(b, dawn + w.to);
                if (from >= to) continue;
                const size_t first = (from - dawn - w.from) / Wall::PAGE, last = (to - 1 - dawn - w.from) / Wall::PAGE;
                std::memset(w.known + first, 0, last - first + 1);
            }
    };
    forget(feed_.cards_own);
    forget(joined);
    feed_.cards_own = std::move(joined);
}

#ifdef VICIOUS_DIAGNOSTICS
// Meat pile's named limbs this sun named (big beast's sunrise meat piles's baskets and ponds, as snares know them):
// sniff smoke signs pebbles that differ by them. Snares tell it at each sunrise flip.
void heapfeed_regions(std::span<const vicious_gpu_heapfeed_region> named) {
    if (!heapfeed_check_on()) return;
    std::lock_guard g(feed_lock_);
    bool same = feed_.regions.size() == named.size();
    for (size_t i = 0; same && i < named.size(); i++)
        same = feed_.regions[i].from == named[i].from && feed_.regions[i].to == named[i].to;
    if (same) return;
    feed_.regions.clear();
    for (const auto& r : named)
        feed_.regions.push_back({std::string_view(reinterpret_cast<const char*>(r.name), r.name_len), r.from, r.to});
}

// Big beast's sunrise meat piles flipped (behind flip's own heapfeed_written shouts): with sniff, big beast cave
// sniffed side by side with what trotted up, flip counted (FLIPS), and differing stretches of trails's sniffs that
// followed far enough settled (Follow::flipped).
void heapfeed_flipped() {
    vicious_gpu_passrec_flip();
    if (heapfeed_check_on() && heapfeed_on()) {
        check();
        uint64_t flips = flips_.fetch_add(1, RELAXED) + 1;
        std::vector<std::string> lines;
        {
            std::lock_guard g(feed_lock_);
            lines = feed_.follow.flipped(flips);
        }
        for (const std::string& line : lines) logf(Level::Debug, TARGET, "{}", line);
    }
}
#endif

// Fire spirit basket (reference of shouter's), with big beast stretch it of (dawn, pebbles), one time it knapped.
bool heapfeed_card_buffer(ID3D12Resource*& buffer, uint64_t& start, uint64_t& len) {
    std::lock_guard g(feed_lock_);
    if (!feed_.heap) return false;
    buffer = feed_.heap->shadow->buffer.get();
    buffer->AddRef();
    start = feed_.heap->start;
    len = feed_.heap->end - feed_.heap->start;
    return true;
}

// For sunrise scratch, when meat pile fed: per sunrise, stretches scratched and their megabytes by Drum beat, and
// stretches spat at and let fall. (What twin waiting row hurled: big tribe's twin scratch.)
void heapfeed_line(double frames) {
    std::array<uint64_t, COUNTS> c{};
    for (size_t i = 0; i < COUNTS; i++) c[i] = counts_[i].exchange(0, RELAXED);
    if (!heapfeed_made()) return;
    auto n = [&](uint64_t v) { return double(v) / frames; };
    if (in_place_.load(std::memory_order_acquire)) {
        logf(Level::Debug, TARGET,
             "the title's graphics heap in place per frame: {:.1f} announcements of the title's, nothing copied",
             n(in_place_told_.exchange(0, RELAXED)));
        return;
    }
    auto mb = [&](uint64_t v) { return double(v) / 1e6 / frames; };
    auto e = [&](Event ev) { return std::make_pair(n(c[2 * size_t(ev)]), mb(c[2 * size_t(ev) + 1])); };
    auto [w, wm] = e(Event::WriteBack);
    auto [f, fm] = e(Event::Flip);
    auto [r, rm] = e(Event::TransientRelease);
    auto [k, km] = e(Event::TransientKick);
    auto [t, tm] = e(Event::TransientRetired);
    auto [m, mm] = e(Event::Material);
    auto [p, pm] = e(Event::RecordPool);
    auto [i, im] = e(Event::InstanceLists);
    auto [l, lm] = e(Event::Layer);
    logf(Level::Debug, TARGET,
         "the fed graphics heap per frame: {} (MB) at cache write-backs {:.1f} ({:.2f}), the frame heaps' "
         "flip {:.1f} ({:.2f}), transient releases {:.1f} ({:.2f}), transient kicks {:.1f} ({:.2f}), retired transient "
         "pages still held at an enqueue {:.1f} ({:.2f}), the material constants {:.1f} ({:.2f}), the record pool "
         "{:.1f} ({:.2f}), views' instance lists {:.1f} ({:.2f}), writes of ours {:.1f} ({:.2f}); ranges refused in "
         "the card's own memory {:.2f} ({:.3f} MB), dropped before the card buffer was made {:.2f} ({:.3f} MB); reads "
         "of title memory that faulted {:.2f}",
         beside_.load(RELAXED) ? "written into the upload buffer beside it" : "written into card memory (GPU upload heap)", w, wm, f, fm, r, rm, k, km, t, tm, m, mm, p, pm, i, im, l, lm, n(c[REFUSED]), mb(c[REFUSED + 1]),
         n(c[DROPPED]), mb(c[DROPPED + 1]), n(c[FAULTED]));
}

// If so scratched stretches squat for offering (heapfeed_send).
bool heapfeed_queued() { return up_any_.load(std::memory_order_acquire) || vicious_gpu_kept_up_queued() != 0; }

// Up trail of big tribe offering tally's trails: stretches scratched beside fire spirit basket so far trot up on twin
// waiting row, those that meet as one twin. Offering's waiting row trots at tail of them where trails hurled.
void heapfeed_send(uint64_t number) {
    thread_local std::vector<std::pair<uint64_t, uint64_t>> ranges;
    ranges.clear();
    {
        std::lock_guard g(up_lock_);
        up_any_.store(false, std::memory_order_release);
        ranges.swap(up_);
    }
    std::vector<vicious_gpu_copy_up> copies;
    // (Small bundles beside meat pile, keptup.cpp.)
    vicious_gpu_kept_up_take([](const vicious_gpu_copy_up* one, void* ctx) { static_cast<std::vector<vicious_gpu_copy_up>*>(ctx)->push_back(*one); }, &copies);
    const size_t others = copies.size();
    if (ranges.empty()) {
        if (others != 0) vicious_gpu_host_copy_up(number, copies.data(), others);
        return;
    }
    std::sort(ranges.begin(), ranges.end());
    ID3D12Resource* const to = fed_.load(std::memory_order_acquire)->buffer.get();
    ID3D12Resource* const from = beside_.load(std::memory_order_acquire);
    copies.reserve(others + ranges.size());
    for (const auto& [at, end] : ranges) {
        if (copies.size() > others && at <= copies.back().at + copies.back().len) {
            vicious_gpu_copy_up& last = copies.back();
            last.len = std::max(last.at + last.len, end) - last.at;
        } else {
            copies.push_back(vicious_gpu_copy_up{0, to, from, at, at, end - at});
        }
    }
    vicious_gpu_host_copy_up(number, copies.data(), copies.size());
}

#ifdef VICIOUS_DIAGNOSTICS
// Lice hunt smoke sign's scratches of sniff (checked_, reads_, settled_), per sunrise.
void heapfeed_report(double frames) {
    if (!heapfeed_check_on()) return;
    std::array<double, 4> ch{};
    for (size_t i = 0; i < 4; i++) ch[i] = double(checked_[i].exchange(0, RELAXED)) / frames;
    logf(Level::Debug, TARGET,
         "the fed graphics heap's check per frame: {:.2f} flips checked, {:.0f} bytes of title memory differing from "
         "what went up, in {:.1f} pages of 4 KiB, {:.0f} of the bytes in the card's own ranges",
         ch[0], ch[1], ch[2], ch[3]);
    std::array<double, 10> r{};
    for (size_t i = 0; i < 10; i++) r[i] = double(reads_[i].exchange(0, RELAXED)) / frames;
    std::vector<std::pair<ReaderKey, std::pair<uint64_t, uint64_t>>> by;
    {
        std::lock_guard g(reads_by_lock_);
        by.swap(reads_by_);
    }
    std::stable_sort(by.begin(), by.end(), [](const auto& a, const auto& b) { return a.second.first > b.second.first; });
    size_t named = std::min(by.size(), reads::READERS_SAID);
    std::string readers;
    for (size_t i = 0; i < named; i++) {
        const auto& [key, n] = by[i];
        if (!readers.empty()) readers += ", ";
        readers += std::format("a {} of {} in {}, {} queue{}{}: {} ({} bytes)", key.asker.who,
                               program_words(key.asker.program), key.part, queue_words(key.queue),
                               key.held ? ", released parts" : "",
                               key.late ? ", submitted after a flip since their recording" : "", n.first, n.second);
    }
    if (by.size() > named) {
        uint64_t rn = 0, rb = 0;
        for (size_t i = named; i < by.size(); i++) {
            rn += by[i].second.first;
            rb += by[i].second.second;
        }
        if (!readers.empty()) readers += ", ";
        readers += std::format("{} other readers: {} ({} bytes)", by.size() - named, rn, rb);
    }
    size_t said_all = 0;
    {
        std::lock_guard g(reads_said_lock_);
        said_all = said_ranges_.size();
    }
    logf(Level::Debug, TARGET,
         "the fed graphics heap's reads at lists' submissions per frame: {:.1f} ranges ({:.2f} MB) of binds compared "
         "with what went up, {:.2f} differing ({:.1f} bytes), {:.2f} of them in the transient pool; not compared: "
         "{:.1f} asks with no size, {:.1f} of what the card writes or of a whole copy, {:.1f} wider than {} bytes, "
         "{:.2f} ranges cut for the card's own memory, {:.2f} not readable; differing since the last line, by reader "
         "(ranges, not per frame): [{}]; said in full since the start {} (at most {} apart ones of each part between "
         "two lines)",
         r[reads::RANGES], r[reads::BYTES] / 1e6, r[reads::DIFFER], r[reads::DIFFER_BYTES], r[reads::DIFFER_TRANSIENT],
         r[reads::NO_SIZE], r[reads::KIND], r[reads::WIDE], reads::WIDEST, r[reads::OWN], r[reads::UNREAD], readers,
         said_all, reads::SAID_MOST);
    {
        std::lock_guard g(reads_said_lock_);
        said_parts_.clear();
    }
    std::vector<std::pair<OutcomeKey, std::array<uint64_t, OUTCOMES>>> settled;
    {
        std::lock_guard g(settled_lock_);
        settled.swap(settled_);
    }
    std::string settled_text;
    for (const auto& [key, n] : settled) {
        if (!settled_text.empty()) settled_text += "; ";
        settled_text += std::format(
            "{}, lists submitted {}{}: before their flights landed {}/{}, after and before the next flip {}/{}, by "
            "flip {} {}/{}, not stated {}",
            key.part, key.late ? "after a flip since their recording" : "in the frame they were recorded in",
            key.held ? ", released parts" : "", n[0], n[1], n[2], n[3], FOLLOW_FLIPS, n[4], n[5], n[6]);
    }
    logf(Level::Debug, TARGET,
         "the fed graphics heap's differing ranges settled since the last line (ranges, not per frame), by the first "
         "announcement after the submission that covered the first byte of their first run of differing bytes, the "
         "same/other bytes as title memory held there at the submission: [{}]; {} differing ranges not followed",
         settled_text, unfollowed_.exchange(0, RELAXED));
}
#endif

}  // Namespace vicious::gpu::mirror

using namespace vicious::gpu::mirror;

extern "C" {

// Big beast's snares.
void vicious_gpu_heapfeed_hooked(void) { heapfeed_hooked(); }
int32_t vicious_gpu_heapfeed_on(void) { return heapfeed_on() ? 1 : 0; }
// Drum beat: snares's Drum beat by berry (WriteBack 0... Middle man 8).
void vicious_gpu_heapfeed_written(size_t address, size_t len, uint8_t event) { heapfeed_written(address, len, event); }
void vicious_gpu_heapfeed_lasting(size_t at, size_t len) { heapfeed_lasting(at, len); }
// Stretches: n pairs (footpath, pebbles).
void vicious_gpu_heapfeed_written_many(const size_t* ranges, size_t n, uint8_t event) {
    heapfeed_written_many({reinterpret_cast<const std::pair<size_t, size_t>*>(ranges), n}, event);
}
void vicious_gpu_heapfeed_settle(void) { heapfeed_settle(); }
// Stretches: n pairs (from, to).
void vicious_gpu_heapfeed_cards_own(const size_t* ranges, size_t n) {
    heapfeed_cards_own({reinterpret_cast<const std::pair<size_t, size_t>*>(ranges), n});
}
#ifdef VICIOUS_DIAGNOSTICS
void vicious_gpu_heapfeed_regions(const vicious_gpu_heapfeed_region* named, size_t n) { heapfeed_regions({named, n}); }
#endif
void vicious_gpu_heapfeed_transient_pool(size_t from, size_t to) { heapfeed_transient_pool(from, to); }
#ifdef VICIOUS_DIAGNOSTICS
void vicious_gpu_heapfeed_flipped(void) { heapfeed_flipped(); }
#endif

// Middle man's own shouters (paint stroke, totems, trails, waiting rows, passrec, big tribe).
void vicious_gpu_heapfeed_layer_wrote(size_t at, size_t len) { heapfeed_layer_wrote(at, len); }
int32_t vicious_gpu_heapfeed_queued(void) { return heapfeed_queued() ? 1 : 0; }
void vicious_gpu_heapfeed_send(uint64_t number) { heapfeed_send(number); }
void vicious_gpu_heapfeed_line(double frames) { heapfeed_line(frames); }

#ifdef VICIOUS_DIAGNOSTICS

// Sniff's watchmans: each brings home 1 with what before stuffed (sniff on), and dusk drops that home.
int32_t vicious_gpu_heapfeed_binding_stage(const uint8_t* stage, size_t stage_len, const uint8_t* hash, size_t hash_len,
                                           vicious_gpu_heapfeed_program* before) {
    if (!heapfeed_check_on()) return 0;
    *before = vicious_gpu_heapfeed_program{};
    if (program_) {
        before->present = 1;
        before->stage = reinterpret_cast<const uint8_t*>(program_->stage.data());
        before->stage_len = program_->stage.size();
        before->hash = program_->hash;
    }
    uint64_t h = 0;
    if (hash_len >= 16) {
        auto [end, err] = std::from_chars(reinterpret_cast<const char*>(hash), reinterpret_cast<const char*>(hash) + 16,
                                          h, 16);
        if (err != std::errc() || end != reinterpret_cast<const char*>(hash) + 16) h = 0;
    }
    program_ = Program{std::string_view(reinterpret_cast<const char*>(stage), stage_len), h};
    return 1;
}

void vicious_gpu_heapfeed_binding_end(const vicious_gpu_heapfeed_program* before) {
    if (before->present)
        program_ = Program{std::string_view(reinterpret_cast<const char*>(before->stage), before->stage_len), before->hash};
    else
        program_.reset();
}

int32_t vicious_gpu_heapfeed_submitting(size_t queue, size_t* before) {
    if (!heapfeed_check_on()) return 0;
    *before = submitting_queue_;
    submitting_queue_ = queue;
    return 1;
}

void vicious_gpu_heapfeed_submitting_end(size_t before) { submitting_queue_ = before; }

int32_t vicious_gpu_heapfeed_released(int32_t* before) {
    if (!heapfeed_check_on()) return 0;
    *before = submitting_held_ ? 1 : 0;
    submitting_held_ = true;
    return 1;
}

void vicious_gpu_heapfeed_released_end(int32_t before) { submitting_held_ = before != 0; }

// Trail's sniffs of fed meat pile (HostList's fed_reads): knapped at head notch down, let fall with trail.
void* vicious_gpu_heapfeed_reads_new(void) { return new Reads(); }
void vicious_gpu_heapfeed_reads_drop(void* reads) { delete static_cast<Reads*>(reads); }
void vicious_gpu_heapfeed_reads_note(void* reads, uint64_t address, uint64_t len, uint32_t who, uint64_t declared) {
    static_cast<Reads*>(reads)->note(address, len, Ask{Who(who), declared});
}
void vicious_gpu_heapfeed_reads_check(void* reads) { static_cast<Reads*>(reads)->check(); }
void vicious_gpu_heapfeed_reads_reuse(void* reads) { static_cast<Reads*>(reads)->reuse(); }
#endif

}  // Extern "C"

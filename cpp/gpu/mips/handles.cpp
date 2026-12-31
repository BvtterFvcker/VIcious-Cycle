// Mip grips: stone table of grips, their sheds skin and transient baskets, and waiting row of ops for drink dry
// (mips.h howls out what grip
// is).
//
// Sheds skin. Grip's height lay sheds skin just thru shed skin: hand-out's (heights from `first`), or one
// `set_levels` cracks. Each big tribe hide painting of own (book of names's TexHosted, knapped by head that hungers
// for it) of heights from head on, and wet born heights (those grip no clutch before it: all of hand-out's). Sniff of
// shed skin (`read_into`) snatches basket of sniff's bigness; when all pebbles landed, heights of shed skin whose
// pebbles lie full belly in it (by class way of lying's step counts, slice behind slice) detiled into carry up cave
// and their carry ups into shed skin's hide painting queued, on hunter that landed tail pebbles. Shed skin complete
// when it issued and all baskets detiled, and sheds skin of grip complete in marching order they cracked: at
// completion heights it hoards copied on fire spirit from hide painting grip points at, hide painting becomes grip's
// (book of names's carving at grip, texevents_handle_shows), and nests pointing at grip knapped one more sun at one
// behind drink dry, behind twins.
//
// Hide painting per shed skin, where old cave ground drawn leafs into one stretch: big tribe hide painting whose
// heights wander in and trot in plant spit marked (tiled) one, that Direct3D 12 guarantees at this middle man's floor
// just for single 2D hide painting (row of stones or cube with fat chain hungers for tier 4, volume tier 3). One deer
// path serves each clan. Pebbles detiled on CPU: detiling on fire spirit save Head stone's two dance over them, not
// basket.
//
// Completion. Basket's pebbles land in shards (sniff hack into beggings that finish on several diggers in any
// marching order): each begging that call sounds cave in basket howls out so when it dusks (`landed`, with pebbles of
// far camp), and basket complete when each pebble of it landed. Pebble two beggings bring tallys one time, and howled
// out: bignesses howled out heaping on up to basket's no completion, as pebbles no begging scratched yet detiled.
// Storage waiting row scratches begging's status
// entry after that call, so a change is complete, and its copies queued,
// Before big beast's poll can spy sniffs done.
//
// Marching order. Carry ups, fire spirit twins and exchanges one trail in marching order they queued (big tribe's
// mips_send, up trail of offering's trails): shed skin's carry ups wander in before completion, that wanders in
// behind completion of shed skin before it, so fire spirit twin follows spring's carry ups. Till drink dry that hurls
// wet born hide painting's twins, knapping of nest pointing at grip digs out hide painting before it, whose twins up
// trail of each trail hurled since; nest knapped one more sun clutched on grey hide painting till wet born one's
// twins gallop before each trail that can sniff it (texevents_hold). Op whose hide painting no cave yet squats for
// later drink dry, with what moults on it (turn.h, `take`).
//
// Letting go. Bone note trots, and carving with it (texevents_handle_released): nests pointing at hide painting hoard
// it till their trails finished, and hide painting buried when no trail, nest or queued twin clutches it. Baskets of
// released grip hoarded till their pebbles landed, and let fall next sun. Basket's cave no let fall with basket: what
// clutches it basket (till each pebble landed) and each storage begging that call sounds cave in it, from begging's
// enqueue, where far camp grunted for (`destination`, Clutch), to dusk (`landed`, or begging let fall unrun). Boulder
// trots home to pond of boulders with tail of them, so begging still to dawn or still carving no moon scratches cave
// that trotted or other sniff's; and as begging clutches it no other basket knapped at footpath, so begging's dusk
// call sounds own basket.
#include "gpu/mips/table.h"

#include <algorithm>
#include <bit>
#include <format>
#include <iterator>
#include <unordered_set>

#include "bridge/gpumem.h"
#include "core/steps.h"
#include "gpu/descriptor/descriptor.h"
#include "gpu/mips/turn.h"
#include "gpu/share.h"

namespace vicious::gpu::mips {

namespace {

std::mutex g_lock;
// Knapped at head shout and no moon let loose: digger still land pebbles as big body dusks.
Mips* g_table = nullptr;
std::mutex g_ops_lock;

void queue(std::vector<QueuedOp> ops) {
    std::lock_guard g(g_ops_lock);
    auto& q = ops_queue();
    for (QueuedOp& op : ops) q.push_back(std::move(op));
}

// Big tribe hide painting for heights of mip grip's `shape`: described, not knapped yet; empty paw where telling no
// hide painting's.
MipTextureRef for_handle(const TexShape& shape) {
    resource::TexHosted* made = resource::TexHosted::make(shape, resource::TEX_MIP_HANDLE, false);
    if (!made) return nullptr;
    return std::make_shared<const MipTexture>(MipTexture{resource::TexHostedRef(made)});
}

// Cracks shed skin of `r` to heights from `first` on, bringing `brings`: with put away's hide painting of call sound
// if it one (no sniff), else hide painting of own.
void open_change(Store& store, Record& r, uint32_t first, std::pair<uint32_t, uint32_t> brings, const TexShape* shape) {
    std::optional<Name> name;
    if (r.range.content && !r.range.cpu_read) name = Name{r.range.content->path, r.range.content->index, first};
    std::optional<std::pair<MipTextureRef, HashesRef>> found;
    if (shape && name) found = store.find(*name, r.key, r.range.texinfo);
    MipTextureRef hosted;
    HashesRef found_hashes;
    const bool was_found = found.has_value();
    if (found) {
        hosted = found->first;
        found_hashes = found->second;
    } else if (shape) {
        hosted = for_handle(*shape);
    }
    // Hide painting knapped by digger from this sun, that clutches it weakly: that of grip with empty paw to point at
    // meanwhile before others.
    if (!was_found && hosted) (void)vicious_gpu_texmake_ahead(new std::weak_ptr<const MipTexture>(hosted), !r.shown);
    if (!shape) {
        premise(PLACE, [&] {
            return std::format(
                "the layout library knows no console layout of texinfo {:#x}'s description (class {:#x}): its levels "
                "are not uploaded",
                r.range.texinfo, r.range.class_key);
        });
    }
    const uint64_t id = r.next_change;
    r.next_change += 1;
    r.target = first;
    Change c;
    c.id = id;
    c.first = first;
    c.brings = brings;
    c.shape = shape;
    c.hosted = std::move(hosted);
    c.name = name;
    c.found = was_found;
    c.found_hashes = std::move(found_hashes);
    r.changes.push_back(std::move(c));
}

// Heights of `r`'s telling.
uint32_t levels_of(const Record& r) {
    const TexShape* s = resource::texevents_handle_shape(r.key.data(), 0);
    return s ? s->layout.l().desc.mips : 0;
}

// Grip whose pointed at hide painting lacks shards (growth whose sniff failed, head carry up that lacked some) mended
// rather than gaps copied on into each later hide painting of it:
// - 2D grip: one behind sniff that clutches full belly way of lying of shed skin (in plant, not shifted, from dawn)
//   detiled for each height from shed skin's head, not just those it brings, as pointed at hide painting lacks
//   shards, coarser than heights shed skin brings, or earlier shed skin still on way; shed skin grabs those heights
//   as own one time each shard of them in, so empty paw copied from grey one;
// - a volume: its growth brings every level in the same cases, its read
// Clutching them all. Head mend howled out, next sun each 256th.
std::atomic<uint64_t> g_mended{0};

void say_mended(uint64_t handle, std::string_view how) {
    const uint64_t n = g_mended.fetch_add(1, RELAXED) + 1;
    if (n == 1 || n % 256 == 0)
        logf(Level::Info, TARGET, "mips: handle {:#x}'s missing pieces mended ({}); {} so far",
             handle, how, n);
}

// Shed skin that point at hide painting with shards missing where full belly one pointed at this sun, or one fire
// spirit no cave for (`unmade`) where any other: one pointed at stays, and one behind sniff of grip that clutches way
// of lying brings each height (up hill). Head howled out, next sun each 256th.
std::atomic<uint64_t> g_stayed{0};

bool stays_shown(uint64_t handle, const Record& r, bool whole, bool unmade) {
    if (whole || !r.shown) return false;
    if (!r.shown_whole && (!unmade || r.shown->hosted->hosted->unmade())) return false;
    const uint64_t n = g_stayed.fetch_add(1, RELAXED) + 1;
    if (n == 1 || n % 256 == 0)
        logf(Level::Info, TARGET, "mips: handle {:#x} keeps showing the texture it has, the new one {}; {} so far", handle,
             unmade ? "has no card memory" : "lacks pieces", n);
    return true;
}

// If so pointed at hide painting of `r` hungers for heights past `to` brought one more sun: it lacks shards, head
// height coarser than `to`, or shed skin other than `id` still before it.
bool shown_needs_more(const Record& r, uint32_t to, std::optional<uint64_t> id) {
    if (!r.shown_whole || !r.shown || r.shown->first > to) return true;
    if (id) return !r.changes.empty() && r.changes.front().id != *id;
    for (const Change& c : r.changes)
        if (c.first > to) return true;
    return false;
}

// Heights growth of `r` from `before` to `first` brings: those it
// not hold, or, a volume whose shown texture needs more,
// Each height from `first` on.
std::pair<uint32_t, uint32_t> growth_brings(const Record& r, uint32_t first, uint32_t before) {
    if (first < before) {
        const TexShape* s = resource::texevents_handle_shape(r.key.data(), 0);
        if (s && s->layout.l().desc.dimension == 2 && shown_needs_more(r, before, std::nullopt))
            return {first, std::max(levels_of(r), first)};
    }
    return {first, std::max(before, first)};
}

// If so `read_brings` differ from heights `c` brings.
bool may_bring_more(const Record& r, const Change& c, uint64_t offset, size_t len) {
    if (!c.shape || c.found) return false;
    return offset == 0 && uint64_t(len) >= c.shape->layout.l().size && r.range.kind == Kind::InPlace &&
           !r.range.shifted;
}

// Heights landed sniff of shed skin `c` of `r` detiled for: those shed skin brings, or each height from head when
// sniff clutches full belly 2D way of lying and pointed at hide painting hungers for more.
std::pair<uint32_t, uint32_t> read_brings(const Record& r, const Change& c, uint64_t offset, size_t len) {
    if (!c.shape || c.found) return c.brings;
    const vicious_tex_layout_t& layout = c.shape->layout.l();
    if (offset == 0 && uint64_t(len) >= layout.size && r.range.kind == Kind::InPlace && !r.range.shifted &&
        c.brings.first < c.brings.second && c.brings.second < layout.desc.mips && layout.desc.dimension == 1 &&
        shown_needs_more(r, c.brings.second, c.id))
        return {c.first, layout.desc.mips};
    return c.brings;
}

// Heaps on [from, to) to `landed` (basket's shards landed: disjoint stretches, dawn to dusk), joined with those it
// meets or touches: pebbles it heaps on to those covered, and if so it meets pebbles old news landed.
std::pair<size_t, bool> cover(std::map<size_t, size_t>& landed, size_t from, size_t to) {
    std::vector<std::pair<size_t, size_t>> joined;
    auto it = landed.upper_bound(to);
    while (it != landed.begin()) {
        --it;
        if (it->second < from) break;
        joined.emplace_back(it->first, it->second);
    }
    size_t start = from, end = to, before = 0;
    bool twice = false;
    for (auto [s, e] : joined) {
        landed.erase(s);
        twice |= s < to && e > from;
        before += e - s;
        start = std::min(start, s);
        end = std::max(end, e);
    }
    landed[start] = end;
    return {end - start - before, twice};
}

// Shed skin `c` of `handle` complete: heights it hoards copied on fire spirit from hide painting grip points at into
// own, that grip points at from this sun on, and drink dry knaps nests pointing at grip one more sun behind those
// twins. Hide painting enters put away if it clutches each shard of heights; hide painting pointed at before wave on
// trot. One that lacks shards no grab full belly one's plant (stays_shown). Shed skin dug out in put away points at
// hide painting with no twin.
void complete(Store& store, uint64_t handle, Record& r, Change c) {
    if (!c.shape || !c.hosted) return;
    const TexShape* shape = c.shape;
    MipTextureRef hosted = c.hosted;
    if (c.found) {
        if (!c.name) return;
        const Name name = *c.name;
        // Hide painting it points at old news: shed skin's clutch wave on trot.
        if (r.shown && r.shown->hosted == hosted) {
            store.release(name, hosted);
            return;
        }
        exchange(handle, r, c.first, shape, hosted, {}, !r.shown || c.first < r.shown->first);
        if (r.shown_name && r.shown) store.release(*r.shown_name, r.shown->hosted);
        r.shown = Shown{c.first, shape, hosted};
        r.shown_name = name;
        r.shown_whole = true;
        r.shown_hashes = c.found_hashes;
        return;
    }
    const vicious_tex_layout_t& layout = shape->layout.l();
    const uint32_t slices = layout.desc.dimension == 2 ? 1 : layout.slices;
    size_t missing = 0;
    for (uint32_t level = c.brings.first; level < std::min(c.brings.second, layout.desc.mips); level++) {
        for (uint32_t slice = 0; slice < slices; slice++) {
            if (!c.done.contains({level, slice})) missing++;
        }
    }
    if (missing > 0) {
        premise(PLACE, [&] {
            return std::format(
                "handle {:#x}: {} of the (level, slice) pieces of levels {}..{} it brings were in no read whole: not "
                "uploaded",
                handle, missing, c.brings.first, c.brings.second);
        });
    }
    // Heights it clutches old news, with empty paw brought: no shed skin.
    if (c.brings.first == c.brings.second && r.shown && r.shown->first == c.first) return;
    // If so it will clutch each shard of heights, and their scents.
    const bool unmade = hosted->hosted->unmade();
    bool whole = missing == 0 && !unmade;
    Hashes hashes = std::move(c.hashes);
    std::vector<QueuedOp> ops;
    std::vector<uint32_t> kept;
    for (uint32_t l = c.first; l < layout.desc.mips; l++) {
        if (!(l >= c.brings.first && l < c.brings.second)) kept.push_back(l);
    }
    if (!kept.empty()) {
        if (r.shown) {
            const TexShape* old_shape = r.shown->shape;
            const MipTextureRef& old = r.shown->hosted;
            whole &= r.shown_whole;
            std::vector<std::pair<uint32_t, uint32_t>> subresources;
            uint64_t lacking = 0;
            uint64_t bytes = 0;
            for (uint32_t level : kept) {
                for (uint32_t slice = 0; slice < slices; slice++) {
                    const auto from = subresource(*old_shape, *old, level, slice);
                    const auto to = subresource(*shape, *hosted, level, slice);
                    if (from && to) {
                        subresources.emplace_back(*from, *to);
                        const auto f = footprint(hosted->hosted->desc, *to);
                        bytes += f ? f->bytes : 0;
                        if (r.shown_hashes) {
                            if (auto h = r.shown_hashes->find({level, slice}); h != r.shown_hashes->end())
                                hashes[{level, slice}] = h->second;
                        }
                    } else {
                        lacking += 1;
                    }
                }
            }
            if (lacking > 0) {
                whole = false;
                premise(PLACE, [&] {
                    return std::format("handle {:#x}: {} pieces of the levels it keeps are not in its texture", handle,
                                       lacking);
                });
            }
            add(CARD_COPIES, subresources.size());
            add(CARD_BYTES, bytes);
            if (!subresources.empty()) {
                QueuedOp op;
                op.kind = OpKind::Copy;
                op.from = old;
                op.into = hosted;
                op.subresources = std::move(subresources);
                ops.push_back(std::move(op));
            }
        } else {
            whole = false;
            premise(PLACE, [&] {
                std::string list = "[";
                for (size_t i = 0; i < kept.size(); i++) list += std::format("{}{}", i ? ", " : "", kept[i]);
                list += "]";
                return std::format(
                    "handle {:#x} keeps levels {} it never held (its first change brought none): not uploaded", handle,
                    list);
            });
        }
    }
    if (stays_shown(handle, r, whole, unmade)) return;
    exchange(handle, r, c.first, shape, hosted, std::move(ops), !r.shown || c.first < r.shown->first);
    HashesRef kept_hashes = kept_check() ? std::make_shared<const Hashes>(std::move(hashes)) : nullptr;
    std::optional<Name> indexed;
    if (c.name && whole && store.enter(*c.name, r.key, hosted, kept_hashes)) indexed = *c.name;
    if (r.shown_name && r.shown) store.release(*r.shown_name, r.shown->hosted);
    r.shown = Shown{c.first, shape, hosted};
    r.shown_name = indexed;
    r.shown_whole = whole;
    r.shown_hashes = std::move(kept_hashes);
}

}  // Namespace

std::mutex& mips_lock() { return g_lock; }

// Big beast's shouters squatting for stone table's knot this sun.
static std::atomic<uint32_t> g_first_waits{0};
static uint64_t ticks_of_us(uint64_t us) {
    static const uint64_t each = [] {
        LARGE_INTEGER f{};
        QueryPerformanceFrequency(&f);
        return uint64_t(f.QuadPart);
    }();
    return us * each / 1'000'000;
}
static uint64_t ticks_now() {
    LARGE_INTEGER t{};
    QueryPerformanceCounter(&t);
    return uint64_t(t.QuadPart);
}

std::unique_lock<std::mutex> lock_mips_first() {
    std::unique_lock g(mips_lock(), std::try_to_lock);
    if (g.owns_lock()) return g;
    // Sleep price in meats trip thru scheduler with each core busy, clutch few microseconds.
    g_first_waits.fetch_add(1, std::memory_order_relaxed);
    const uint64_t until = ticks_now() + ticks_of_us(150);
    while (!g.try_lock()) {
        if (ticks_now() >= until) {
            g.lock();
            break;
        }
        for (int i = 0; i < 8; i++) YieldProcessor();
    }
    g_first_waits.fetch_sub(1, std::memory_order_relaxed);
    return g;
}

std::unique_lock<std::mutex> lock_mips_if_free() {
    std::unique_lock g(mips_lock(), std::try_to_lock);
    for (int knock = 0; knock < 32 && !g.owns_lock(); knock++) {
        for (int i = 0; i < 8; i++) YieldProcessor();
        (void)g.try_lock();
    }
    return g;
}

std::unique_lock<std::mutex> lock_mips_behind() {
    std::unique_lock g(mips_lock(), std::defer_lock);
    const uint64_t until = ticks_now() + ticks_of_us(100);
    for (;;) {
        if (g_first_waits.load(std::memory_order_relaxed) == 0 && g.try_lock()) return g;
        if (ticks_now() >= until) break;
        for (int i = 0; i < 32; i++) YieldProcessor();
    }
    // (others snatch on meanwhile.)
    g.lock();
    return g;
}

Mips& mips_table() {
    if (!g_table) g_table = new Mips();
    return *g_table;
}

// The table if a call made it (under its lock), else null.
Mips* mips_made() { return g_table; }

std::atomic<uint64_t> g_buffers{0};

Told g_told;

std::optional<Told::Word> told(uint64_t handle, size_t& why) {
    const auto p = parts(handle);
    if (!p || p->second == 0) {
        why = UNKNOWN;
        return std::nullopt;
    }
    const Told::Word w = g_told.of(p->first);
    if (!w.lives() || w.generation() != p->second) {
        why = STALE;
        return std::nullopt;
    }
    return w;
}

Buffers& buffers() {
    static auto* const b = new Buffers;
    return *b;
}

std::mutex& ops_lock() { return g_ops_lock; }

std::vector<QueuedOp>& ops_queue() {
    static auto* q = new std::vector<QueuedOp>();
    return *q;
}

// How mammoth long op squats no more than: next sun hide painting knapped for it, whatever that grabs. And twins of
// one offering past that others squat (carving one down grabs 4 to 10 microseconds, on up to eight hunters in one
// breath).
constexpr uint64_t WAITS_MOST_MS = 1'000;
size_t copies_most() {
    static const size_t most = core::step_on("F4") ? 2048 : 4096;
    return most;
}
// (River that carries hides to fire narrow. 48 mammoth baskets stuff one trip: so basket tallys by weight too, and
// few heavy ones stuff trip as many glow ones.)
constexpr uint64_t TRIP_MOST = uint64_t(48) << 20;

size_t weight_of(const QueuedOp& q) {
    if (q.kind == OpKind::Copy) return q.subresources.size();
    if (q.kind != OpKind::Upload) return 0;
    uint64_t bytes = 0;
    for (const auto& [sub, at] : q.copies) {
        const D3D12_SUBRESOURCE_FOOTPRINT& f = at.Footprint;
        const bool blocks = (f.Format >= DXGI_FORMAT_BC1_TYPELESS && f.Format <= DXGI_FORMAT_BC5_SNORM) ||
                            (f.Format >= DXGI_FORMAT_BC6H_TYPELESS && f.Format <= DXGI_FORMAT_BC7_UNORM_SRGB);
        bytes += uint64_t(f.RowPitch) * (blocks ? (f.Height + 3) / 4 : f.Height) * f.Depth;
    }
    return std::max(q.copies.size(), size_t(bytes / (TRIP_MOST / copies_most())));
}

// Sharper hide painting that squatted `ms` for turn, grip pointing at older one: howled out for all since tail
// scratch, no more than each 30 s.
void sharper_waited(uint64_t now, uint64_t ms) {
    static std::mutex lock;
    static uint64_t count = 0, sum = 0, longest = 0, said = 0;
    std::lock_guard g(lock);
    count++;
    sum += ms;
    longest = std::max(longest, ms);
    if (now - said < 30'000) return;
    logf(Level::Info, TARGET,
         "mips: {} sharper textures waited for their memory or their turn since the last line, {} ms on average, {} ms "
         "at most",
         count, sum / count, longest);
    said = now;
    count = sum = longest = 0;
}

// What drink dries of one sun eat together. Sun that no sets for a while (world hauled in) counts as set after that
// while. (One drink dry digs at a time, under its marching order.)
constexpr uint64_t SUN_MOST_MS = 250;
constexpr uint32_t SUNS_MOST = 3;
struct Share {
    uint64_t sun = 0, since = 0;
    size_t eaten = 0;
    // If so new sun.
    bool turn(uint64_t sun_now, uint64_t now) {
        if (since != 0 && sun == sun_now && now - since < SUN_MOST_MS) return false;
        sun = sun_now;
        since = now;
        eaten = 0;
        return true;
    }
};

Taken take(const Make& make) {
    static Share share;
    // Those that squat, in marching order queued (under waiting row's knot).
    static auto* const waiting = new std::vector<QueuedOp>();
    std::vector<QueuedOp> queued;
    {
        std::lock_guard g(g_ops_lock);
        queued = std::exchange(*waiting, {});
        auto& q = ops_queue();
        if (queued.empty())
            queued.swap(q);
        else
            std::move(q.begin(), q.end(), std::back_inserter(queued));
        q.clear();
    }
    Taken taken;
    if (queued.empty()) return taken;
    const uint64_t now = std::max<uint64_t>(GetTickCount64(), 1);
    static const bool by_sun = core::step_on("F4");
    const size_t most = copies_most();
    const bool dawned = share.turn(frame_now(), now);
    if (!by_sun) share.eaten = 0;
    const auto from_of = [](const QueuedOp& q) -> resource::TexHosted* {
        return q.kind == OpKind::Copy && q.from ? q.from->hosted.get() : nullptr;
    };
    std::vector<Turn> ops;
    ops.reserve(queued.size());
    for (QueuedOp& q : queued) {
        if (dawned && q.waits_since != 0) q.suns++;
        ops.push_back(Turn{q.into->hosted.get(), from_of(q), weight_of(q), q.kind == OpKind::Shows, q.older,
                           q.waits_since != 0 && now - q.waits_since >= WAITS_MOST_MS, by_sun && q.back,
                           by_sun && dawned && q.suns >= SUNS_MOST});
    }
    Turns turns(ops);
    // Their hide paintings. One walked off to digger by drink dry before digger's.
    Textures at_once, fitting;
    {
        std::unordered_set<const void*> seen;
        for (const QueuedOp& q : queued) {
            for (resource::TexHosted* t : {from_of(q), q.into->hosted.get()}) {
                if (!t || !t->not_made_yet() || !seen.insert(t).second) continue;
                if (turns.now(t))
                    at_once.push_back(t);
                else if (!q.asked && (share.eaten < most || q.back))
                    // (Share eaten: it squats anyway, so digger knaps it and not this hunter.)
                    fitting.push_back(t);
            }
        }
    }
    if (!at_once.empty() || !fitting.empty()) make(at_once, fitting);
    const std::vector<bool> waits = turns.waiting(
        ops, most, share.eaten, [](const void* t) { return !static_cast<const resource::TexHosted*>(t)->not_made_yet(); });
    std::vector<QueuedOp> later;
    std::vector<Op>& out = taken.ops;
    out.reserve(queued.size());
    for (size_t i = 0; i < queued.size(); i++) {
        QueuedOp& q = queued[i];
        if (waits[i]) {
            if (q.waits_since == 0) q.waits_since = now;
            if (!q.asked && q.into->hosted->not_made_yet())
                q.asked = vicious_gpu_texmake_ahead(new std::weak_ptr<const MipTexture>(q.into), 1) != 0;
            later.push_back(std::move(q));
            continue;
        }
        if (q.kind == OpKind::Shows && q.waits_since != 0) sharper_waited(now, now - q.waits_since);
        Op op;
        op.kind = q.kind;
        op.into = q.into->hosted;
        if (q.from) op.from = q.from->hosted;
        op.buffer = std::move(q.buffer);
        op.copies = std::move(q.copies);
        op.subresources = std::move(q.subresources);
        op.handle = q.handle;
        out.push_back(std::move(op));
    }
    taken.waiting = later.size();
    if (!later.empty()) {
        std::lock_guard g(g_ops_lock);
        *waiting = std::move(later);
    }
    // (stone table's clutches of others trot this rock: knap-up trail chore digs out hide painting just as stone
    // table clutches it.)
    return taken;
}

// ---- formatting for the lines ----

std::string words_text(const uint32_t* words, size_t n) {
    std::string out = "[";
    for (size_t i = 0; i < n; i++) out += std::format("{}{:x}", i ? ", " : "", words[i]);
    out += "]";
    return out;
}

std::string name_text(const Name& n) {
    return std::format("Name {{ path: {}, index: {}, first: {} }}", n.path, n.index, n.first);
}

// ---- records ----

Record* record_in(std::vector<Slot>& slots, uint64_t handle, size_t& why) {
    const auto p = parts(handle);
    if (!p) {
        why = UNKNOWN;
        return nullptr;
    }
    const auto [index, generation] = *p;
    if (index >= slots.size() || generation == 0) {
        why = UNKNOWN;
        return nullptr;
    }
    Slot& slot = slots[index];
    if (slot.generation != generation || !slot.record) {
        why = STALE;
        return nullptr;
    }
    return &*slot.record;
}

Record* mip_record(Mips& m, uint64_t handle, size_t& why) {
    Record* r = record(m, handle, why);
    if (r && r->loaded) {
        why = OTHER_KIND;
        return nullptr;
    }
    return r;
}

uint64_t insert(Mips& m, Record rec) {
    uint32_t index;
    if (!m.free.empty()) {
        index = m.free.front();
        m.free.pop_front();
    } else if (m.slots.size() < (size_t(1) << INDEX_BITS)) {
        m.slots.push_back(Slot{});
        index = uint32_t(m.slots.size() - 1);
    } else {
        premise(UNKNOWN, [] { return std::string("every handle index is in use: a handle of no record is handed out"); });
        let_go(m.store, rec);
        return HANDLE;
    }
    Slot& slot = m.slots[index];
    slot.record.emplace(std::move(rec));
    g_told.made(index, slot.generation, slot.record->loaded != nullptr);
    return handle_of(index, slot.generation);
}

// Book of names carving walks off with it (under grips's knot: shed skin that completes on digger digs out bone note
// trotted, and points at empty paw at grip one more sun).
void free_handle(Mips& m, uint64_t handle) {
    const auto p = parts(handle);
    if (!p) return;
    const uint32_t index = p->first;
    if (index >= m.slots.size()) return;
    Slot& slot = m.slots[index];
    if (t_after_lock && slot.record) t_after_lock->records.push_back(std::move(*slot.record));
    slot.record.reset();
    g_told.gone(index);
    slot.generation = std::max<uint16_t>(uint16_t(slot.generation + 1), 1);
    m.free.push_back(index);
    resource::texevents_handle_released(handle);
}

void let_go(Store& store, const Record& r) {
    for (const Change& c : r.changes) {
        if (c.found && c.name && c.hosted) store.release(*c.name, c.hosted);
    }
    if (r.shown_name && r.shown) store.release(*r.shown_name, r.shown->hosted);
}

// The registry's entry and the ops under the queue's lock, so a drain takes
// Both or neither (knapping of grip's nests digs out wet born carving). Hide painting no drink dry hurled squats at
// tail of grip's carving till drink dry that grabs these ops hurled them (texevents_handle_shows, handle_sent): that
// drink dry digs out it squatting, as book of names it before ops queued.
void exchange(uint64_t handle, const Record& r, uint32_t first, const TexShape* shape, const MipTextureRef& hosted,
              std::vector<QueuedOp> ops, bool finer) {
    QueuedOp shows;
    shows.kind = OpKind::Shows;
    shows.handle = handle;
    shows.into = hosted;
    ops.push_back(std::move(shows));
    add(EXCHANGED, 1);
    for (QueuedOp& op : ops) op.back = !finer;
    std::lock_guard g(g_ops_lock);
    ops.back().older = resource::texevents_handle_shows(handle, r.key.data(), first, shape, hosted->hosted);
    auto& q = ops_queue();
    for (QueuedOp& op : ops) q.push_back(std::move(op));
}

void advance(Store& store, uint64_t handle, Record& r) {
    while (!r.changes.empty() && r.changes.front().issued && r.changes.front().open == 0) {
        Change c = std::move(r.changes.front());
        r.changes.pop_front();
        complete(store, handle, r, std::move(c));
    }
}

// ---- the front end's calls ----

// Trader tosses basket and howls out same breath "fruit already in" or "go pick". Chief no listen, stalked home thru
// crowd to grunt for one more sun. This sun he hoards grunt word in his ear till one behind basket. (One ear for each
// chief.)
struct Heard {
    uint64_t handle = 0;
    bool wants = true;
};
thread_local Heard t_word;

uint64_t hand_out(const Range& range) {
    add(range.kind == Kind::Whole ? HANDED_WHOLE : HANDED_IN_PLACE, 1);
    const Words key = resource::resource_placed_desc_key(range.desc.data());
    if (!range.content && !range.cpu_read) {
        const size_t texinfo = range.texinfo;
        premise(KEPT_UNNAMED, [&] {
            return std::format("texinfo {:#x} handed out with no name: its textures are not kept", texinfo);
        });
    }
    Record rec;
    rec.range = range;
    rec.key = key;
    rec.target = range.first;
    const uint32_t mips = levels_of(rec);
    const TexShape* const shape = resource::texevents_handle_shape(key.data(), range.first);
    bool wants = true;
    const uint64_t handle = with_mips([&](Mips& m) {
        open_change(m.store, rec, range.first, {range.first, std::max(mips, range.first)}, shape);
        wants = !rec.changes.back().found;
        return insert(m, std::move(rec));
    });
    t_word = handle == HANDLE ? Heard{} : Heard{handle, wants};
    return handle;
}

void set_levels(uint64_t handle, uint32_t first) {
    t_word = {};
    with_mips([&](Mips& m) {
        size_t why = 0;
        Record* r = mip_record(m, handle, why);
        if (!r) return premise(why, [&] { return std::format("set_levels({:#x}, {})", handle, first); });
        const uint32_t before = r->target;
        add(first < before ? GROWN : SHRUNK, 1);
        const std::pair<uint32_t, uint32_t> brings = growth_brings(*r, first, before);
        if (brings.second > std::max(before, first)) say_mended(handle, "a volume's growth brings every level");
        open_change(m.store, *r, first, brings, resource::texevents_handle_shape(r->key.data(), first));
        t_word = {handle, !r->changes.back().found};
    });
}

bool wants_reads(uint64_t handle) {
    if (handle != 0 && t_word.handle == handle) return t_word.wants || kept_check();
    return with_mips([&](Mips& m) {
        size_t why = 0;
        Record* r = mip_record(m, handle, why);
        if (!r) return true;
        const bool found_open = !r->changes.empty() && !r->changes.back().issued && r->changes.back().found;
        return kept_check() || !found_open;
    });
}

void not_read(uint64_t len) {
    add(READS_SAVED, 1);
    add(READ_BYTES_SAVED, len);
}

thread_local AfterLock* t_after_lock = nullptr;

void AfterLock::drop() {
    auto held = std::make_shared<std::pair<std::vector<MipTextureRef>, std::vector<Record>>>(std::move(textures),
                                                                                             std::move(records));
    textures.clear();
    records.clear();
    share_leave([held] {
        held->first.clear();
        held->second.clear();
    });
}

// ---- the blocks reads go into ----
//
// As hide paintings river in, sniffs bring tens of megabytes sunrise. Wet born boulder of that bigness each leaf
// faulted in and zeroed by sky law as pebbles land, so boulder whose sniff done hoarded and grabbed one more sun by
// one behind sniff of bigness, one tossed home tail head. no more than BLOCKS_MOST idle pebbles hoarded, each boulder
// for BLOCK_IDLE_MS no more than and empty paw as PC
// short of memory. No block is made or freed under the pool's lock, and no
// Other knot grabbed under it.

namespace {

constexpr uint64_t BLOCKS_MOST = 128ull << 20;
constexpr uint64_t BLOCK_IDLE_MS = 5'000;
// Boulders of other bignesses knapped and let loose as they wander in: C++ meat pile pup ones' leafs at hand, and
// larger one most of what hoarded.
constexpr size_t BLOCK_LEAST = 64 << 10, BLOCK_LARGEST = 32 << 20;

struct IdleBlock {
    std::unique_ptr<uint8_t[]> at;
    uint64_t since_ms = 0;
};
struct Blocks {
    std::mutex lock;
    // By bigness, one idle longest head.
    std::map<size_t, std::vector<IdleBlock>> idle;
    std::atomic<uint64_t> bytes{0};
};
// (No moon lain down: storage diggers toss boulders home till big body.)
Blocks& blocks() {
    static auto* const b = new Blocks;
    return *b;
}

// Bigness of boulder sniff of `len` pebbles snatches: rounded up to quarter of power of two, so that sniffs of nearly
// same bigness chew together boulders.
size_t block_bytes(size_t len) {
    const size_t step = std::max<size_t>(std::bit_floor(len) / 4, 4096);
    return (len + step - 1) / step * step;
}
bool block_kept(size_t size) { return size >= BLOCK_LEAST && size <= BLOCK_LARGEST; }

}  // Namespace

Memory::Memory(size_t bytes) : len(bytes) {
    const size_t size = block_bytes(bytes);
    if (block_kept(size)) {
        Blocks& b = blocks();
        const auto g = lock_soon(b.lock);
        if (const auto it = b.idle.find(size); it != b.idle.end() && !it->second.empty()) {
            at = std::move(it->second.back().at);
            it->second.pop_back();
            b.bytes.fetch_sub(size, RELAXED);
        }
    }
    if (at) return;
    add(BLOCKS_MADE, 1);
    at = std::make_unique_for_overwrite<uint8_t[]>(size);
}

Memory::~Memory() {
    const size_t size = block_bytes(len);
    if (!block_kept(size)) return;
    Blocks& b = blocks();
    const uint64_t now = GetTickCount64();
    const auto g = lock_soon(b.lock);
    if (b.bytes.load(RELAXED) + size > BLOCKS_MOST) return;  // (freed after the lock, a member of this)
    try {
        b.idle[size].push_back(IdleBlock{std::move(at), now});
        b.bytes.fetch_add(size, RELAXED);
    } catch (const std::bad_alloc&) {
        // (No cave to notch down it: let loose.)
    }
}

uint64_t blocks_idle() { return blocks().bytes.load(RELAXED); }

void blocks_trim() {
    Blocks& b = blocks();
    if (b.bytes.load(RELAXED) == 0) return;
    const uint64_t now = GetTickCount64();
    const bool all = vicious_gpu_ram_short() != 0;
    std::vector<IdleBlock> gone;
    {
        std::lock_guard g(b.lock);
        for (auto& [size, idle] : b.idle) {
            const auto stay = all ? idle.end() : std::find_if(idle.begin(), idle.end(), [&](const IdleBlock& i) {
                return i.since_ms + BLOCK_IDLE_MS > now;
            });
            const auto n = size_t(stay - idle.begin());
            if (n == 0) continue;
            std::move(idle.begin(), stay, std::back_inserter(gone));
            idle.erase(idle.begin(), stay);
            b.bytes.fetch_sub(uint64_t(n) * size, RELAXED);
        }
    }
    if (gone.empty()) return;
    share_leave([held = std::make_shared<std::vector<IdleBlock>>(std::move(gone))] { held->clear(); });
}

// Basket knapped before mips' knot grabbed and drop in under baskets's own, so that cave's knapping clutches up no
// other hunter. Pebbles no zeroed: they squinted at just one time each one of them landed, and basket with failed
// sniff no moon (`landed`). Big beast's paint hunter grunts for for these, hundreds of megabytes' worth in sunrises
// that bring many hide paintings.
uint8_t* read_into(uint64_t handle, uint64_t offset, uint64_t len) {
    // (pointing stick that no empty paw and call sounds no pebble, as dangling one.)
    if (len == 0) return reinterpret_cast<uint8_t*>(uintptr_t(1));
    add(READS, 1);
    add(READ_BYTES, len);
    auto memory = std::make_shared<Memory>(size_t(len));
    std::unique_ptr<Check> check;
    std::optional<uint64_t> change;
    std::optional<Buffer::Plan> plan;
    with_mips([&](Mips& m) {
        size_t why = 0;
        Record* r = mip_record(m, handle, why);
        if (!r) {
            premise(why, [&] { return std::format("read_into({:#x}, {:#x}, {:#x})", handle, offset, len); });
        } else {
            const uint64_t end = offset + len < offset ? UINT64_MAX : offset + len;
            if (end > r->range.size) {
                const uint64_t size = r->range.size;
                premise(PLACE, [&] {
                    return std::format("a read {:#x}+{:#x} of handle {:#x} runs past its range of {:#x} bytes", offset,
                                       len, handle, size);
                });
            }
            Change* c = !r->changes.empty() && !r->changes.back().issued ? &r->changes.back() : nullptr;
            if (c && c->found) {
                // Shed skin grunted back from put away: sniff just for sniff, that shed skin no squat for.
                if (kept_check() && c->name && c->shape && c->hosted) {
                    check = std::make_unique<Check>();
                    check->name = *c->name;
                    check->key = r->key;
                    check->kind = r->range.kind;
                    check->shifted = r->range.shifted;
                    check->first = c->first;
                    check->brings = c->brings;
                    check->shape = c->shape;
                    check->hosted = c->hosted;
                    check->expected = c->found_hashes;
                } else {
                    premise(KEPT_READ, [&] {
                        return std::format("read_into({:#x}, {:#x}, {:#x}) of a change answered from the store", handle,
                                           offset, len);
                    });
                }
            } else if (c) {
                c->open += 1;
                g_told.reads(parts(handle)->first, 1);
                change = c->id;
                if (c->shape && c->hosted && !may_bring_more(*r, *c, offset, size_t(len)))
                    plan = Buffer::Plan{c->shape,          c->hosted,         c->brings, r->range.kind,
                                        r->range.cpu_read, r->range.shifted, c->first,  r->key};
            } else {
                premise(NO_CHANGE, [&] {
                    return std::format("read_into({:#x}, {:#x}, {:#x}) with no change open", handle, offset, len);
                });
            }
        }
    });
    uint8_t* const at = memory->at.get();
    Buffer b;
    b.handle = handle;
    b.change = change;
    b.offset = offset;
    b.memory = std::move(memory);
    b.check = std::move(check);
    b.plan = std::move(plan);
    // (shouter grunts for for sniff one time it `at`: no pebble of it lands before basket in.)
    Buffers& all = buffers();
    const auto g = lock_soon(all.lock);
    all.by_address.insert_or_assign(uintptr_t(at), std::move(b));
    g_buffers.fetch_add(1, RELAXED);
    return at;
}

// Many "all asked" in one visit.
void issued(std::span<const uint64_t> handles) {
    t_word = {};
    with_mips([&](Mips& m) {
        for (const uint64_t handle : handles) {
            size_t why = 0;
            Record* r = mip_record(m, handle, why);
            if (!r) {
                premise(why, [&] { return std::format("issued({:#x})", handle); });
                continue;
            }
            auto it = std::find_if(r->changes.rbegin(), r->changes.rend(), [](const Change& c) { return !c.issued; });
            if (it == r->changes.rend()) {
                premise(NO_CHANGE, [&] { return std::format("issued({:#x}) with no change open", handle); });
                continue;
            }
            it->issued = true;
            advance(m.store, handle, *r);
        }
    });
}

bool reads_pending(uint64_t handle) {
    size_t why = 0;
    const std::optional<Told::Word> w = told(handle, why);
    if (w && !w->loaded()) return w->reads() > 0;
    premise(w ? OTHER_KIND : why, [&] { return std::format("reads_pending({:#x})", handle); });
    return false;
}

static void release_now(uint64_t handle) {
    with_mips([&](Mips& m) {
        size_t why = 0;
        Record* r = mip_record(m, handle, why);
        if (!r) return premise(why, [&] { return std::format("release({:#x})", handle); });
        const bool pending = std::any_of(r->changes.begin(), r->changes.end(), [](const Change& c) { return c.open > 0; });
        if (pending) {
            premise(UNLANDED, [&] {
                return std::format("handle {:#x} released with reads still to land (dropped as they land)", handle);
            });
        }
        add(RELEASED, 1);
        let_go(m.store, *r);
        free_handle(m, handle);
    }, true);
}

// Grips big beast released and helper no have wave on trot yet. Grip's nest tossed out one more sun just one time it
// wave on trot, at other litter.
struct LettingGo {
    std::mutex lock;
    std::vector<uint64_t> handles;
    // Helper at it.
    bool running = false;
};
static LettingGo& letting_go() {
    static auto* const l = new LettingGo;
    return *l;
}

static void let_go_all() {
    LettingGo& l = letting_go();
    std::vector<uint64_t> now;
    for (;;) {
        now.clear();
        {
            std::lock_guard g(l.lock);
            now.swap(l.handles);
            if (now.empty()) {
                l.running = false;
                return;
            }
        }
        for (const uint64_t handle : now) {
            try {
                release_now(handle);
            } catch (const std::exception& e) {
                logf(Level::Error, TARGET, "mips: handle {:#x} not let go: {}", handle, e.what());
            }
        }
    }
}

// Helper waves on grip trot (
// texture back to the store, its views ended, its registry entry removed).
// Big beast's paint hunter letting gos hundreds in sunrises that bring many hide paintings, and empty paw it one
// behind hungers for them trotted.
void release(uint64_t handle) {
    LettingGo& l = letting_go();
    bool start;
    {
        std::lock_guard g(l.lock);
        l.handles.push_back(handle);
        start = !std::exchange(l.running, true);
    }
    if (start) share_leave(let_go_all);
}

std::optional<CpuImage> cpu_image(uint64_t handle) {
    return with_mips([&](Mips& m) -> std::optional<CpuImage> {
        size_t why = 0;
        Record* r = mip_record(m, handle, why);
        if (!r) {
            premise(why, [&] { return std::format("cpu_image({:#x})", handle); });
            return std::nullopt;
        }
        return r->cpu_image;
    });
}

// ---- views ----

void view_of(const uint32_t* resource, const uint32_t* desc, uint64_t slot) {
    VICIOUS_GPU_ZONE_FINE("mips: a view of a handle");
#ifdef VICIOUS_DIAGNOSTICS
    // Lice hunt: premises of window hole.
    const uint64_t handle = uint64_t(desc[10]) | uint64_t(desc[11]) << 32;
    add(VIEWS_DEVICE, 1);
    const uint32_t first = resource::resource_first_mip(desc, 16);
    with_mips([&](Mips& m) {
        size_t why = 0;
        Record* r = record(m, handle, why);
        if (!r) {
            premise(why, [&] { return std::format("a view of {:#x} at slot {:#x}", handle, slot); });
            return;
        }
        if (resource::resource_placed_desc_key(resource) != r->key) {
            const size_t texinfo = r->range.texinfo;
            const uint64_t class_key = r->range.class_key;
            premise(OTHER_DESC, [&] {
                return std::format(
                    "a view of handle {:#x} (texinfo {:#x}, class {:#x}) with description {}, not the handle's {}",
                    handle, texinfo, class_key, words_text(resource, 14), words_text(r->key.data(), 14));
            });
        }
        // Heights down hill those pointed at that shed skin still on way brings: big beast swapped them in before
        // their sniffs landed.
        if (r->shown && first < r->shown->first &&
            std::any_of(r->changes.begin(), r->changes.end(), [&](const Change& c) { return c.first <= first; })) {
            const uint32_t shown = r->shown->first;
            premise(UNLANDED, [&] {
                return std::format(
                    "a view of handle {:#x} from level {}, whose reads have not all landed (shown from {})", handle,
                    first, shown);
            });
        }
    });
#endif
    if (slot != 0) descriptor::descriptor_write_mip_view(slot, descriptor::View::placed(false, resource, desc));
}

// ---- storage requests ----

Into destination(size_t at, size_t len, std::optional<Hold>& hold) {
    if (is_handle(uint64_t(at))) {
        premise(OUTSIDE, [&] { return std::format("a read names {:#x}+{:#x}: a handle, as its destination", at, len); });
        return Into::Refused;
    }
    if (g_buffers.load(RELAXED) == 0) return Into::Title;
    const size_t end = at + len < at ? SIZE_MAX : at + len;
    Buffers& all = buffers();
    const std::optional<Into> found = [&]() -> std::optional<Into> {
        const auto g = lock_soon(all.lock);
        auto& in = all.by_address;
        // Basket at or before `at` that paws at past it, and one that dawns in belly (at, dusk).
        const Buffer* before = nullptr;
        uintptr_t before_at = 0;
        if (auto it = in.upper_bound(at); it != in.begin()) {
            --it;
            if (it->first + it->second.memory->len > at) {
                before = &it->second;
                before_at = it->first;
            }
        }
        // (head carving in [at, dusk), if it dawns behind `at`.)
        const auto next = in.lower_bound(at);
        const bool after = next != in.end() && next->first < end && next->first > at;
        if (before && !after && end <= before_at + before->memory->len) {
            hold = Hold{before->memory, at - before_at, len};
            return Into::Buffer;
        }
        if (!before && !after) return Into::Title;
        return std::nullopt;
    }();
    if (found) return *found;
    premise(OUTSIDE, [&] { return std::format("a read into {:#x}+{:#x} runs past a mip handle's buffer", at, len); });
    return Into::Refused;
}

void landed(Hold hold, bool ok) {
    if (hold.len == 0) return;
    // Basket, one time all pebbles landed, with what shed skin hungers for for detiling (or, sniff for sniff, dug out
    // hide painting).
    struct Work {
        uint64_t id = 0;
        const TexShape* shape = nullptr;
        MipTextureRef hosted;
        std::pair<uint32_t, uint32_t> brings{0, 0};
        bool cpu = false;
        // Way of lying pebbles in (empty paw: no smell) and head height, where it no hide painting's own.
        std::optional<std::pair<std::optional<MipLayout>, uint32_t>> image;
        Kind kind = Kind::Whole;
        bool shifted = false;
        std::unique_ptr<Check> check;
    };
    std::optional<Buffer> b;
    Work work;
    const bool whole = [&]() -> bool {
        Buffers& all = buffers();
        const auto g = lock_soon(all.lock);
        // Clutch hoards cave, so no other basket dawns at footpath: carving that rock, if any, clutch's basket. Empty
        // paw: each pebble of it landed before, all this begging's among them.
        const uintptr_t start = uintptr_t(hold.memory->at.get());
        const size_t from = hold.from, len = hold.len;
        auto it = all.by_address.find(start);
        if (it == all.by_address.end()) {
            premise(OUTSIDE, [&] {
                return std::format(
                    "a request of {:#x} bytes at {:#x} of a buffer at {:#x} landed after all its bytes had", len, from,
                    start);
            });
            return false;
        }
        Buffer& in = it->second;
        const size_t size = in.memory->len;
        if (from + len > size) {
            // (Not by `destination`, that spits at it: pebbles no counted.)
            const uint64_t handle = in.handle;
            premise(OUTSIDE, [&] {
                return std::format("a request of {:#x} bytes at {:#x} of handle {:#x}'s buffer of {:#x} runs past it",
                                   len, from, handle, size);
            });
            return false;
        }
        const auto [added, twice] = cover(in.landed, from, from + len);
        in.covered += added;
        in.failed |= !ok;
        if (twice) {
            const uint64_t handle = in.handle;
            premise(OUTSIDE, [&] {
                return std::format(
                    "a request of {:#x} bytes at {:#x} of handle {:#x}'s buffer of {:#x} brings bytes that had landed "
                    "(requests that overlap): counted once",
                    len, from, handle, size);
            });
        }
        if (in.covered < size) return false;
        b.emplace(std::move(in));
        all.by_address.erase(it);
        g_buffers.fetch_sub(1, RELAXED);
        return true;
    }();
    if (!whole) return;
    const auto planned = [&]() -> bool {
        if (b->failed || b->check || !b->change || !b->plan) return false;
        Buffer::Plan& p = *b->plan;
        work.id = *b->change;
        work.shape = p.shape;
        work.hosted = std::move(p.hosted);
        work.brings = p.brings;
        work.cpu = p.cpu;
        work.kind = p.kind;
        work.shifted = p.shifted;
        if (p.shifted && p.first > 0) work.image.emplace(shifted_layout(p.key, p.first), p.first);
        return true;
    };
    const bool complete_now = planned() || with_mips([&](Mips& m) -> bool {
        const uint64_t handle = b->handle;
        if (b->failed) {
            premise(UNLANDED, [&] {
                return std::format("a read into handle {:#x}'s buffer failed: its levels are not uploaded", handle);
            });
        }
        // Sniff for sniff lone: sniffed side by side if so grip lives or not, with no shed skin to squat for it.
        if (b->check) {
            if (b->failed) {
                b.reset();
                return false;
            }
            work.check = std::move(b->check);
            if (work.check->shifted && work.check->first > 0)
                work.image.emplace(shifted_layout(work.check->key, work.check->first), work.check->first);
            return true;
        }
        size_t why = 0;
        Record* r = record_in(m.slots, handle, why);
        if (!r || !b->change) {
            b.reset();
            return false;
        }
        const uint64_t id = *b->change;
        auto c = std::find_if(r->changes.begin(), r->changes.end(), [&](const Change& x) { return x.id == id; });
        if (c == r->changes.end()) {
            b.reset();
            return false;
        }
        if (c->shape && c->hosted && !b->failed) {
            work.id = id;
            work.shape = c->shape;
            work.hosted = c->hosted;
            work.brings = read_brings(*r, *c, b->offset, b->memory->len);
            work.cpu = r->range.cpu_read;
            work.kind = r->range.kind;
            work.shifted = r->range.shifted;
            if (r->range.shifted && c->first > 0) work.image.emplace(shifted_layout(r->key, c->first), c->first);
            return true;
        }
        // (Empty paw to detile: shed skin trots on without it.)
        c->open -= 1;
        b.reset();
        advance(m.store, handle, *r);
        g_told.reads(parts(handle)->first, -1);
        return false;
    }, true);
    if (!complete_now || !b) return;
    const uint64_t handle = b->handle;
    auto shifted_image = [&](std::optional<std::pair<std::optional<MipLayout>, uint32_t>>& image)
        -> std::optional<std::pair<MipLayout, uint32_t>> {
        if (!image) return std::nullopt;
        if (image->first) return std::pair{*image->first, image->second};
        const uint32_t first = image->second;
        premise(PLACE, [&] {
            return std::format(
                "the layout library knows no console layout of handle {:#x}'s description shifted to level {}: its "
                "read is detiled by the full one",
                handle, first);
        });
        return std::nullopt;
    };
    // Each pebble of it landed.
    const uint8_t* bytes = b->memory->at.get();
    const size_t len = b->memory->len;
    if (work.check) {
        const auto image = shifted_image(work.image);
        const Check& check = *work.check;
        const Detiled d = detile(*check.shape, check.hosted, check.brings, b->offset, bytes, len, false,
                                 image ? &*image : nullptr, DETILED_BYTES, true);
        // (carry up no queued: dug out hide painting stays as it.)
        compare(check, handle, d.hashes);
        return;
    }
    const auto image = shifted_image(work.image);
    Detiled d = detile(*work.shape, work.hosted, work.brings, b->offset, bytes, len, work.cpu,
                       image ? &*image : nullptr, DETILED_BYTES, kept_check());
    if (d.misplaced) {
        const uint64_t offset = b->offset;
        const size_t size = len;
        const vicious_tex_layout_t& l = work.shape->layout.l();
        const auto brings = work.brings;
        premise(PLACE, [&] {
            static constexpr const char* DIMENSIONS[3] = {"Tex1d", "Tex2d", "Tex3d"};
            return std::format(
                "a read {:#x}+{:#x} of handle {:#x} does not hold whole the levels {}..{} it brings where the layout "
                "puts them (size {:#x}, slice size {:#x}, {} slices, {}, thick {}, {} samples): what it does not hold "
                "whole is not uploaded",
                offset, size, handle, brings.first, brings.second, l.size, l.slice_size, l.slices,
                DIMENSIONS[std::min<uint32_t>(l.desc.dimension, 2)], l.thick != 0, l.desc.samples);
        });
    }
    // Basket trots this rock, pebbles in carry up cave: stone table's reference to cave with it, that cave outlives
    // as begging still clutches it.
    b.reset();
    with_mips([&](Mips& m) {
        size_t why = 0;
        Record* r = record_in(m.slots, handle, why);
        if (!r) return;
        // Queued under the handles' lock, before a completion it allows.
        if (d.upload) {
            std::vector<QueuedOp> one;
            one.push_back(std::move(*d.upload));
            queue(std::move(one));
        }
        for (auto& [slice, image] : d.cpu) r->cpu_slices.insert_or_assign(slice, std::move(image));
        if (r->range.cpu_read && !r->cpu_image) r->cpu_image = cpu_image_of(*r, *work.shape);
        auto c = std::find_if(r->changes.begin(), r->changes.end(), [&](const Change& x) { return x.id == work.id; });
        if (c == r->changes.end()) return;
        c->done.insert(d.done.begin(), d.done.end());
        // Heights full belly sniff clutched become shed skin's one time each shard of them in.
        if (work.brings.second > c->brings.second) {
            const vicious_tex_layout_t& l = work.shape->layout.l();
            const uint32_t slices = l.desc.dimension == 2 ? 1 : l.slices;
            bool all = true;
            for (uint32_t level = work.brings.first; all && level < work.brings.second; level++)
                for (uint32_t slice = 0; all && slice < slices; slice++) all = c->done.contains({level, slice});
            if (all) {
                c->brings = work.brings;
                say_mended(handle, "a whole read's levels taken");
            }
        }
        for (const auto& [piece, hash] : d.hashes) c->hashes[piece] = PieceHash{hash, work.kind, work.shifted};
        c->open -= 1;
        advance(m.store, handle, *r);
        g_told.reads(parts(handle)->first, -1);
    }, true);
}

}  // Namespace vicious::gpu::mips

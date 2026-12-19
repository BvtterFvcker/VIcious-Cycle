// Diagnostics of the texture events (`vicious_gpu::texevents`): the check,
// the doubts followed and the frame lines. See texevents.h.
#ifdef VICIOUS_DIAGNOSTICS

#include <chrono>
#include <format>
#include <set>
#include <tuple>

#include "gpu/mirror/shared.h"
#include "gpu/resource/texevents.h"

namespace vicious::gpu::resource {

namespace {

constexpr auto RELAXED = std::memory_order_relaxed;

uint64_t sat_sub(uint64_t a, uint64_t b) { return a > b ? a - b : 0; }

// Frames a doubt is followed before it is said to stand: no later event
// came at the entry's address (or, for an overlap, at either entry's).
constexpr uint64_t DOUBT_WAIT = 120;

// A doubt about an entry (address, the number of its event), and for an
// overlap the other entry; the frame it was found in and what was seen.
struct Doubt {
    size_t kind;
    std::pair<uint64_t, uint64_t> entry;
    std::optional<std::pair<uint64_t, uint64_t>> other;
    uint64_t found;
    std::string seen;
};

using DoubtKey = std::tuple<size_t, std::pair<uint64_t, uint64_t>, std::optional<std::pair<uint64_t, uint64_t>>>;

struct Doubts {
    std::vector<Doubt> open;
    // The open ones and those found standing: a doubt is followed once.
    std::set<DoubtKey> known;
};

std::mutex g_doubts_lock;
Doubts g_doubts;

// Since the start, per kind of doubt: found, settled by a later event at
// the address, settled by the entry leaving (a release), standing after
// DOUBT_WAIT frames, not followed (over the bound); the most frames a
// settled one took; the frames the settled ones took, summed.
constexpr size_t FOLLOW_FOUND = 0, FOLLOW_SUPERSEDED = 1, FOLLOW_LEFT = 2, FOLLOW_STANDING = 3,
                 FOLLOW_UNFOLLOWED = 4, FOLLOW_LONGEST = 5, FOLLOW_TOOK = 6;
std::array<std::array<std::atomic<uint64_t>, 7>, DOUBT_KINDS> g_followed{};

// Doubts followed at once, at most.
constexpr size_t OPEN_BOUND = size_t(1) << 16;

// How an entry stands against a doubt about its event `serial`: still that
// event's (none), or settled: by a later event at its address (true), by
// leaving the registry (false).
std::optional<bool> settled(const TexRegistry& r, std::pair<uint64_t, uint64_t> entry) {
    auto it = r.entries.find(entry.first);
    if (it == r.entries.end()) return false;
    if (it->second.serial == entry.second) return std::nullopt;
    return true;
}

void atomic_most(std::atomic<uint64_t>& a, uint64_t v) {
    uint64_t was = a.load(RELAXED);
    while (was < v && !a.compare_exchange_weak(was, v, RELAXED)) {
    }
}

double ms(uint64_t us, double frames) { return double(us) / 1e3 / frames; }

}  // namespace

void texevents_follow(size_t kind, std::pair<uint64_t, uint64_t> entry,
                      std::optional<std::pair<uint64_t, uint64_t>> other, uint64_t found, std::string seen) {
    std::lock_guard g(g_doubts_lock);
    const DoubtKey key{kind, entry, other};
    if (!g_doubts.known.insert(key).second) return;
    g_followed[kind][FOLLOW_FOUND].fetch_add(1, RELAXED);
    if (g_doubts.open.size() >= OPEN_BOUND) {
        g_doubts.known.erase(key);
        g_followed[kind][FOLLOW_UNFOLLOWED].fetch_add(1, RELAXED);
        return;
    }
    g_doubts.open.push_back(Doubt{kind, entry, other, found, std::move(seen)});
}

std::string texevents_described(const TexRegistry& r, uint64_t address, uint64_t frame) {
    static constexpr const char* KINDS[4] = {"new address", "same address other levels",
                                             "same address another texture", "same texture again"};
    auto it = r.entries.find(address);
    if (it == r.entries.end()) return std::format("{:#x} (no entry)", address);
    const TexEntry& e = it->second;
    std::string key = "[";
    for (size_t i = 0; i < e.key.size(); i++) key += std::format("{}{:x}", i > 0 ? ", " : "", e.key[i]);
    key += "]";
    return std::format("{:#x}+{:#x} (read {:#x}) first level {} of {}, by a {} event {} frames ago (the title's "
                       "return chain {}), description {}",
                       address, e.shape->len, e.shape->size, e.first, e.shape->layout.l().desc.mips, KINDS[e.kind],
                       sat_sub(frame, e.frame), mirror::writers_chain_text(e.chain.data()), key);
}

// Settles the doubts a later event or a release answered, and says the
// first that stood for DOUBT_WAIT frames.
void texevents_settle(uint64_t frame) {
    VICIOUS_GPU_ZONE("texture events: settle");
    constexpr uint64_t SAID_BOUND = 32;
    static std::array<std::atomic<uint64_t>, DOUBT_KINDS> said{};
    std::vector<Doubt> open;
    {
        std::lock_guard g(g_doubts_lock);
        if (g_doubts.open.empty()) return;
        open = std::exchange(g_doubts.open, {});
    }
    TexRegistryLock r;
    std::vector<Doubt> kept;
    kept.reserve(open.size());
    std::vector<DoubtKey> done;
    for (Doubt& doubt : open) {
        std::optional<bool> outcome;
        if (doubt.other && doubt.kind == DOUBT_OVERLAP) {
            // An overlap stands while both entries are there and their
            // ranges meet, whatever events came at their addresses (the
            // same view written again leaves it as it was).
            auto range = [&](uint64_t a) -> std::optional<std::pair<uint64_t, uint64_t>> {
                auto it = r->entries.find(a);
                if (it == r->entries.end()) return std::nullopt;
                return std::pair{a, a + std::max(it->second.shape->len, uint64_t(1))};
            };
            const auto a = range(doubt.entry.first), b = range(doubt.other->first);
            if (a && b) {
                if (a->second <= b->first || b->second <= a->first) outcome = true;
            } else {
                outcome = false;
            }
        } else {
            outcome = settled(*r, doubt.entry);
        }
        const uint64_t took = sat_sub(frame, doubt.found);
        auto& count = g_followed[doubt.kind];
        if (outcome) {
            count[*outcome ? FOLLOW_SUPERSEDED : FOLLOW_LEFT].fetch_add(1, RELAXED);
            atomic_most(count[FOLLOW_LONGEST], took);
            count[FOLLOW_TOOK].fetch_add(took, RELAXED);
            done.emplace_back(doubt.kind, doubt.entry, doubt.other);
        } else if (took >= DOUBT_WAIT) {
            count[FOLLOW_STANDING].fetch_add(1, RELAXED);
            if (said[doubt.kind].fetch_add(1, RELAXED) < SAID_BOUND) {
                static constexpr const char* WHAT[DOUBT_KINDS] = {
                    "an entry's bytes changed after its event and no later event came at its address (a class with no "
                    "event)",
                    "an event named memory an entry of another start holds and neither has had a later event or left (a "
                    "release with no event, or shown ranges that overlap)",
                    "a write of ours landed in an entry's range and it has had no later event (a level shown before its "
                    "bytes, or a release with no event)",
                    "the levels an entry shows were not all there at its read and it has had no later event or release "
                    "(zeros shown where the bytes were missing)",
                };
                logf(Level::Warn, TEXEVENTS_TARGET,
                     "texture events: {}, {} frames on entry={} other={} seen={} frames_since_found={}",
                     WHAT[doubt.kind], DOUBT_WAIT, texevents_described(*r, doubt.entry.first, frame),
                     doubt.other ? texevents_described(*r, doubt.other->first, frame) : std::string(), doubt.seen,
                     took);
            }
        } else {
            kept.push_back(std::move(doubt));
        }
    }
    std::lock_guard g(g_doubts_lock);
    for (const DoubtKey& key : done) g_doubts.known.erase(key);
    // (Found during the settling: after the ones kept.)
    for (Doubt& d : g_doubts.open) kept.push_back(std::move(d));
    g_doubts.open = std::move(kept);
}

// The check's part of a frame: up to CHECK_BYTES_A_FRAME of entries'
// bytes hashed again, each compared with its hash at its upload. A change
// is followed (`texevents_follow`): a later event at the entry's address
// settles it (a creation view written before its bytes, which the
// swap-in's view supersedes); one with none is a class with no event.
void texevents_check(uint64_t frame) {
    VICIOUS_GPU_ZONE("texture events: check");
    constexpr uint64_t CHECK_BYTES_A_FRAME = uint64_t(64) << 20;
    if (!texevents_check_on()) return;
    struct Item {
        uint64_t address;
        const TexShape* shape;
        std::array<uint8_t, 32> hash;
        uint64_t serial;
    };
    std::vector<Item> batch;
    {
        TexRegistryLock r;
        uint64_t sum = 0;
        const uint64_t cursor = r->cursor;
        std::optional<uint64_t> last;
        auto visit = [&](auto from, auto to) {
            for (auto it = from; it != to; ++it) {
                if (sum >= CHECK_BYTES_A_FRAME) return false;
                last = it->first;
                if (it->second.hash) {
                    sum += it->second.shape->size;
                    batch.push_back(Item{it->first, it->second.shape, *it->second.hash, it->second.serial});
                }
            }
            return true;
        };
        const auto split = r->entries.lower_bound(cursor);
        if (visit(split, r->entries.end())) visit(r->entries.begin(), split);
        r->cursor = last ? *last + 1 : 0;
    }
    const auto began = std::chrono::steady_clock::now();
    for (const Item& item : batch) {
        const TexShape& shape = *item.shape;
        const uint8_t* bytes = texevents_read_runs(item.address, shape.size, shape.runs, TexReader::Check, nullptr);
        const std::array<uint8_t, 32> now = texevents_hash_runs(bytes, shape.runs);
        uint64_t hashed = 0;
        for (const TexRun& run : shape.runs) hashed += run.second;
        texevents_add(AT_CHECK_BYTES, hashed);
        if (now == item.hash) continue;
        TexRegistryLock r;
        auto it = r->entries.find(item.address);
        if (it != r->entries.end() && it->second.serial == item.serial) {
            it->second.hash = now;
            std::string seen = std::format("changed {} frames after its event", sat_sub(frame, it->second.frame));
            texevents_follow(DOUBT_CHANGED, {item.address, item.serial}, std::nullopt, frame, std::move(seen));
        }
    }
    texevents_add(AT_CHECK_US, uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
                                            std::chrono::steady_clock::now() - began)
                                            .count()));
}

// The frame lines.
void texevents_report(double frames) {
    texevents_mips_report(frames);
    texevents_waits_report(frames);
    texlevels_report(frames);
    std::array<uint64_t, AT_COUNTS> c{};
    for (size_t i = 0; i < AT_COUNTS; i++) c[i] = g_texevents_frame[i].exchange(0, RELAXED);
    auto per = [&](size_t i) { return double(c[i]) / frames; };
    auto mb = [&](size_t i) { return double(c[i]) / 1e6 / frames; };
    const std::array<size_t, 3> registry = texevents_registry_counts();
    const size_t entries = registry[0], slots = registry[1], handles_waiting = registry[2];
    const auto [waiting, waiting_bytes] = texevents_queue_waiting();
    const double mb_waiting = double(waiting_bytes) / 1e6;
    logf(Level::Debug, TEXEVENTS_TARGET, "  texture events per frame, placed views: new address {:.1f}, same address other levels {:.1f}, "
                                         "same address another texture {:.1f}, same texture again {:.1f}; read and detiled {:.2f} MB by the "
                                         "texture thread in {:.2f} ms, {:.2f} MB by a drain in {:.2f} ms ({:.1f} uploads a drain reached "
                                         "first or over the upload bound), {:.2f} reads thrown away (their memory released meanwhile); {:.2f} "
                                         "ms in events; left to the texture object at their address: {:.1f} of a texture the host writes, "
                                         "{:.1f} of a resource object's memory; no console layout {:.2f}, host texture refused {:.2f}, not "
                                         "detiled {:.2f}; reads of pieces not all there: an entry's by the texture thread {:.2f}, by a drain "
                                         "{:.2f}, a texture object's host copy's {:.2f}, the check's {:.2f}; entries read with bytes of their "
                                         "shown levels not there {:.2f}, {:.3f} MB of them (zeros shown until a later event: followed, the "
                                         "line \"texture events followed\"); views of no memory (address 0: a mip slot's texture before its "
                                         "first levels), no entry, their slots null {:.2f}", per(AT_EVENTS + TEX_NEW), per(AT_EVENTS + TEX_LEVELS),
         per(AT_EVENTS + TEX_OTHER), per(AT_EVENTS + TEX_AGAIN), mb(AT_BYTES_AT_EVENT), ms(c[AT_LATE_US], frames),
         mb(AT_BYTES_AT_DRAIN), ms(c[AT_DRAIN_READ_US], frames), per(AT_DEFERRED), per(AT_READ_RELEASED),
         ms(c[AT_EVENT_US], frames), per(AT_LEFT_HOST_WRITTEN), per(AT_LEFT_CREATED), per(AT_NO_LAYOUT),
         per(AT_REFUSED), per(AT_NOT_DETILED), per(AT_UNREADABLE), per(AT_UNREADABLE + 1), per(AT_UNREADABLE + 2),
         per(AT_UNREADABLE + 3), per(AT_MISSING_READS), mb(AT_MISSING_BYTES), per(AT_NO_MEMORY));
    logf(Level::Debug, TEXEVENTS_TARGET, "  texture events per frame: drains {:.2f} ({:.1f} subresource copies, {:.2f} ms); records made with "
                                         "no host texture: another description {:.1f}, no entry {:.1f} (expected 0 in a settled frame), a mip "
                                         "handle with no texture yet (its creation view) {:.1f} (null by design, not counted with them); "
                                         "views of another first level, clamped to the levels held {:.1f}; events naming memory an entry of "
                                         "another start holds {:.2f}, writes of ours into an entry's range {:.2f} (each followed: the line "
                                         "\"texture events followed\")", per(AT_DRAINS), per(AT_COPIES), ms(c[AT_DRAIN_US], frames),
         per(AT_NO_TEXTURE_OTHER), per(AT_NO_TEXTURE_NONE), per(AT_CREATION_NULL), per(AT_CLAMPED), per(AT_OVERLAPS),
         per(AT_OWN_WRITES));
    auto by = [&](size_t at, size_t n) {
        std::string out;
        for (size_t i = 0; i < n; i++) out += std::format("{}{:.1f}", i > 0 ? "/" : "", per(at + i));
        return out;
    };
    const double flips = double(std::max<uint64_t>(c[AT_FLIPS], 1));
    const std::array<uint64_t, 2> most = texevents_held_most_take();
    logf(Level::Debug, TEXEVENTS_TARGET, "  texture events per frame, host slots made from a record of the registry (by what the slot showed: "
                                         "the same texture/nothing/a texture, the record copied into the slot/another texture/the same "
                                         "texture in place, at other levels or the same (dropped and loaded again)/at another address, at "
                                         "other levels or the same (a fresh range's swap-in)): {}; of them and of the holds begun, written "
                                         "while a list that may run before the new texture's copy was unfinished (the copy not sent, or sent "
                                         "behind a submission not finished: a list could read the texture unfilled; the exposure without "
                                         "holds; the last two are held): {}; written with the copy not sent and nothing running on the card "
                                         "(no list could read it early; the last two held all the same): {}; holds begun again for a later "
                                         "texture {:.2f}; flips {:.1f}, held for {:.1f} submissions (the most {}) and {:.2f} frames (the most "
                                         "{}) on average; binds that found their slot held (the old texture shown, the record naming the new) "
                                         "{:.1f}; given up: the slot made null (its old texture released; made from its record then) {:.2f}, "
                                         "its record copied or of another texture now {:.2f}, of a view not the registry's {:.2f}, the "
                                         "texture left the registry {:.2f}, its record written back to the view shown {:.2f}, nothing made at "
                                         "the drain {:.2f} (expected 0); held now {}; {:.3f} ms of the drain's makings of due slots", by(AT_SLOT_MADE, SHOWED_KINDS), by(AT_EXPOSED, SHOWED_KINDS),
         by(AT_IDLE, SHOWED_KINDS), per(AT_HELD_NEWER), per(AT_FLIPS), double(c[AT_HELD_SUBMISSIONS]) / flips, most[0],
         double(c[AT_HELD_FRAMES]) / flips, most[1], per(AT_HELD_BINDS), per(AT_GIVEN_UP + GAVE_UP_NOTHING),
         per(AT_GIVEN_UP + GAVE_UP_OTHER), per(AT_GIVEN_UP + GAVE_UP_OTHER_VIEW),
         per(AT_GIVEN_UP + GAVE_UP_NO_TEXTURE), per(AT_GIVEN_UP + GAVE_UP_REVERTED),
         per(AT_GIVEN_UP + GAVE_UP_NOT_MADE), texevents_holding(), ms(c[AT_FLIP_US], frames));
    logf(Level::Debug, TEXEVENTS_TARGET, "  texture events per frame, mip handles' textures exchanged before any drain sent them (waiting "
                                         "behind the handle's entry, which makings show until the drain that sends them) {:.2f}: made the "
                                         "entry by that drain {:.2f}, passed over for a later one {:.2f}; makings judged on the entry while "
                                         "one waited {:.2f}; waiting now {}; makings of a volume's view judged the same texture at another "
                                         "residency {:.2f}", per(AT_HANDLE_WAITED), per(AT_HANDLE_SENT),
         per(AT_HANDLE_PASSED), per(AT_HANDLE_MADE_WAITING), handles_waiting, per(AT_VOLUME_SAME));
    logf(Level::Debug, TEXEVENTS_TARGET, "  texture events per frame, slots showing a texture whose memory the title released (the console's "
                                         "slot names it until the title writes the slot): kept on it at the drain {:.2f}; made from a record "
                                         "with a texture while they showed it: at once (another texture) {:.2f}, held on it until the new "
                                         "copy runs first (the same texture) {:.2f}; left on it by a record with no texture yet {:.2f}; made "
                                         "null once the lists sent by then had finished and two frames gone by {:.2f}, of them with a record "
                                         "naming a mip handle the registry has a texture for {:.2f} (expected 0); showing one now {}", per(AT_LINGER_BEGUN), per(AT_LINGER_MADE),
         per(AT_LINGER_MADE + 1), per(AT_LINGER_KEPT), per(AT_NULLED), per(AT_NULLED_NAMING), texevents_lingering());
    const double ended = double(std::max<uint64_t>(c[AT_FREED_ENDED], 1));
    const std::array<uint64_t, 2> freed_most = texevents_freed_most_take();
    const size_t freed_held_now = texevents_freed_now();
    logf(Level::Debug, TEXEVENTS_TARGET, "  texture events per frame, view slots the title freed while they showed a texture of the registry "
                                         "or a released one (shown nothing of it from there on: the next record there is another view's) "
                                         "{:.2f}; slots freed while held on their old texture for a record (among the holds given up for a "
                                         "view not the registry's) {:.2f}; freed slots kept on what they showed until the title's pool has "
                                         "them back: begun {:.2f}, freed again while held {:.2f} (expected 0), ended made null as the slot "
                                         "went back to the pool {:.2f}, held for {:.1f} submissions (the most {}) and {:.2f} frames (the most "
                                         "{}) on average; ended by a view written there while held {:.2f} (expected 0); binds that found "
                                         "their slot so held (the old texture shown) {:.2f}; held now {}", per(AT_FREED_SHOWING), per(AT_FREED_HELD),
         per(AT_FREED_BEGUN), per(AT_FREED_RENEWED), per(AT_FREED_ENDED), double(c[AT_FREED_SUBMISSIONS]) / ended,
         freed_most[0], double(c[AT_FREED_FRAMES]) / ended, freed_most[1], per(AT_FREED_WRITTEN), per(AT_FREED_BINDS),
         freed_held_now);
    const TexHostedCounts h = texevents_hosted_counts();
    auto joined = [](const auto& a) {
        std::string out;
        for (size_t i = 0; i < a.size(); i++) out += std::format("{}{}", i > 0 ? "/" : "", a[i]);
        return out;
    };
    std::string by_size;
    for (size_t i = 0; i < h.by_size.size(); i++)
        by_size += std::format("{}{} ({:.0f} MB)", i > 0 ? ", " : "", h.by_size[i].first,
                               double(h.by_size[i].second) / 1e6);
    logf(Level::Debug, TEXEVENTS_TARGET, "  texture events per frame, releases: chunk releases {:.1f}, pager unmaps {:.1f}, mip handles "
                                         "released {:.1f}; entries removed by all {:.2f}, entries meeting a released range from before it "
                                         "left {:.2f}, queued uploads dropped {:.2f}, slots made null {:.2f}; now {} entries (mip handles' "
                                         "among them), {} slots showing entries, {} host textures alive ({:.1f} MB; by what each takes of its "
                                         "heap, up to 16/32/64/128/256 KiB/1/4 MiB/more: {}), {} uploads waiting ({:.1f} MB); since the start "
                                         "host textures made by new address/other levels/another texture/a mip handle {}, retired {}; made by "
                                         "who needed them first, the texture thread/a drain/a bind or copy making a slot {}, the host had no "
                                         "memory for {}, made with another description than their footprints' {} (expected 0)", per(AT_RELEASES), per(AT_UNMAPS), per(AT_HANDLE_RELEASES),
         per(AT_REMOVED), per(AT_OVERLAP_LEFT), per(AT_DROPPED), per(AT_NULLED), entries, slots, h.alive,
         double(h.alive_bytes) / 1e6, by_size, waiting, mb_waiting, joined(h.made), joined(h.retired),
         joined(h.made_by), h.not_made, h.made_unlike);
    logf(Level::Debug, TEXEVENTS_TARGET, "  texture events per frame, video planes (tex_bink_writeback_frame_planes): write-backs {:.2f}, of "
                                         "them of the same set as the player's last {:.2f}; planes uploaded {:.2f}, into the textures placed "
                                         "views show {:.2f} ({:.2f} MB) and into the title's own objects {:.2f} ({:.2f} MB), {:.2f} ms in the "
                                         "write-backs; planes with no texture at their address {:.2f} (expected 0); textures at a plane not "
                                         "uploaded (no host copy yet, no console layout, or written by the host): placed views' {:.2f}, the "
                                         "title's objects' {:.2f}; write-backs that did nothing: no plane textures of its own (player+408) "
                                         "{:.2f}, not playing (player+452) {:.2f}, set index past the sets {:.2f}", per(AT_VIDEO_WRITEBACKS), per(AT_VIDEO_SAME_SET),
         per(AT_VIDEO_PLANES), per(AT_VIDEO_TEXTURES), mb(AT_VIDEO_BYTES), per(AT_VIDEO_TEXTURES + 1),
         mb(AT_VIDEO_BYTES + 1), ms(c[AT_VIDEO_US], frames), per(AT_VIDEO_NO_TEXTURE), per(AT_VIDEO_LEFT),
         per(AT_VIDEO_LEFT + 1), per(AT_VIDEO_SKIP_NO_TEXTURES), per(AT_VIDEO_SKIP_NOT_PLAYING), per(AT_VIDEO_SKIP_SET));
    auto four = [&](size_t i) {
        return std::format("{:.2f}/{:.2f}/{:.2f}/{:.2f}", per(i), per(i + 1), per(i + 2), per(i + 3));
    };
    logf(Level::Debug, TEXEVENTS_TARGET, "  texture events per frame, texture objects the title fills (created at an address/committed/in a "
                                         "heap/for placed views at an object's memory): created {}; host copies made, filled from memory {} "
                                         "({:.2f} into the title's objects, {:.2f} MB; {:.2f} for placed views, {:.2f} MB; not filled: the "
                                         "title's {:.2f}, placed views' {:.2f}; written by the host {:.2f}); unmaps of textures {:.2f}: of "
                                         "read locks {:.2f}, with no lock mode (not through tex_unlock) of title-filled textures {:.2f} "
                                         "(taken as writes) and of textures the host writes or wrote {:.2f} (expected 0), not the last open "
                                         "map {:.2f}; the last after a lock that may write {:.2f} (of them with older maps kept open {:.2f}): "
                                         "of a texture the host writes or wrote {:.2f} (uploaded into its own host copy at the lock {:.2f}, "
                                         "{:.2f} MB; no host copy yet, its making fills it {:.2f}; not uploaded: no console layout or upload "
                                         "memory {:.2f}, depth or multisampled {:.2f}, no lock mode stated: the count above; of them of a "
                                         "texture the host wrote by a copy {:.2f}, of a texture a list recorded in a write state since its "
                                         "last such upload {:.2f}: a GPU writer's bytes the lock did not write again are replaced), of one "
                                         "not following events {:.2f}, uploaded {:.2f} into the title's objects ({:.2f} MB) and {:.2f} into "
                                         "the textures placed views show ({:.2f} MB), with no host copy (its making fills it) {:.2f}; "
                                         "textures at its memory not uploaded (no host copy yet: its making fills it; no console layout, "
                                         "written by the host, or a texture for placed views that does not follow the object's events): the "
                                         "title's {:.2f}, placed views' {:.2f}; uses of a texture served by its events, video planes included "
                                         "{:.1f}; events a fed texture missed (no upload memory, not detiled) {:.2f} (expected 0)", four(AT_OBJECT_CREATED), four(AT_OBJECT_MADE),
         per(AT_MADE_TEXTURES + 1), mb(AT_MADE_BYTES + 1), per(AT_MADE_TEXTURES), mb(AT_MADE_BYTES),
         per(AT_MADE_LEFT + 1), per(AT_MADE_LEFT), per(AT_MADE_HOST_WROTE), per(AT_UNMAPS_SEEN), per(AT_UNMAP_READ),
         per(AT_UNMAP_NO_MODE), per(AT_UNMAP_NO_MODE + 1), per(AT_UNMAP_NOT_LAST),
         per(AT_UNMAPS_WRITTEN) + per(AT_UNMAP_HOST) + per(AT_UNMAP_NOT_EVENTED), per(AT_UNMAP_KEPT_OPEN),
         per(AT_UNMAP_HOST), per(AT_LOCK_TEXTURES + 1), mb(AT_LOCK_BYTES + 1), per(AT_LOCK_NO_HOST),
         per(AT_LOCK_LEFT + 1), per(AT_LOCK_EXCLUDED), per(AT_LOCK_OF_HOST_WROTE), per(AT_LOCK_GPU_WROTE),
         per(AT_UNMAP_NOT_EVENTED), per(AT_UNMAP_TEXTURES + 1), mb(AT_UNMAP_BYTES + 1), per(AT_UNMAP_TEXTURES),
         mb(AT_UNMAP_BYTES), per(AT_UNMAP_NO_HOST), per(AT_UNMAP_LEFT + 1), per(AT_UNMAP_LEFT), per(AT_SERVED),
         per(AT_EVENT_LOST));
    if (texevents_check_on()) {
        const std::array<uint64_t, 2> changed_all = texevents_changed_all();
        logf(Level::Debug, TEXEVENTS_TARGET, "  texture events checked per frame: {:.1f} MB hashed again in {:.2f} ms on the submitting thread "
                                             "and at uses of fed textures (the check's own cost); video planes checked at a use {:.2f}, changed "
                                             "after their event {:.2f} (expected 0; {} since the start, the first 16 named); other texture "
                                             "objects checked at a use {:.2f}, changed after their event {:.2f} (expected 0: a writer with no "
                                             "event; {} since the start, the first 16 named), not looked at with a map open {:.2f}, over the "
                                             "bytes a frame {:.2f}", mb(AT_CHECK_BYTES), ms(c[AT_CHECK_US], frames),
             per(AT_VIDEO_CHECKED), per(AT_VIDEO_CHANGED), changed_all[0], per(AT_OBJECT_CHECKED),
             per(AT_OBJECT_CHANGED), changed_all[1], per(AT_CHECK_MAPPED), per(AT_CHECK_OVER));
    }
    auto f = [&](size_t k) {
        auto n = [&](size_t i) { return g_followed[k][i].load(RELAXED); };
        const uint64_t settled_now = n(FOLLOW_SUPERSEDED) + n(FOLLOW_LEFT);
        return std::format("found {}, settled by a later event at the address {} or by a release {} (the longest after {} "
                           "frames, {:.1f} on average), standing {} (expected 0), not followed {}", n(FOLLOW_FOUND), n(FOLLOW_SUPERSEDED), n(FOLLOW_LEFT), n(FOLLOW_LONGEST),
                           settled_now > 0 ? double(n(FOLLOW_TOOK)) / double(settled_now) : 0.0, n(FOLLOW_STANDING),
                           n(FOLLOW_UNFOLLOWED));
    };
    size_t open_now;
    {
        std::lock_guard g(g_doubts_lock);
        open_now = g_doubts.open.size();
    }
    logf(Level::Debug, TEXEVENTS_TARGET, "  texture events followed since the start (an entry doubted is settled by a later event at its "
                                         "address or by its release, or stands after {} frames; the first 32 standing of each kind are "
                                         "logged): bytes changed after the event (the check) {}; events naming memory another entry holds "
                                         "(settled when the two ranges no longer meet, or one entry left) {}; writes of ours into an entry "
                                         "{}; shown levels not there at the entry's read (zeros shown until it is settled) {}; {} followed now", DOUBT_WAIT, f(DOUBT_CHANGED), f(DOUBT_OVERLAP),
         f(DOUBT_OWN_WRITE), f(DOUBT_NOT_THERE), open_now);
}

}  // namespace vicious::gpu::resource

#endif

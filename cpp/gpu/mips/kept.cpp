// The kept textures: every complete mip texture on the card by its name.
//
// A mip handle's texture is named by its content (Name): the hash of its mip
// file's path (the file record's +36), the texinfo's index in that file, and
// the first title level it holds; what names the bytes of a level set for
// the whole run. Not the file's index or the texinfo's address (reused after
// an unregister), not the texture's key alone (two files may hold it). The
// name has no kind: a level's texels on the card are the same whichever read
// brought them, whole or in place, shifted or not (the host texture of a
// description and first level is one shape, texevents_handle_shape; the kind
// and `shifted` change only where the read's bytes lie, which the detiling
// undoes). That is a premise, checked by `VICIOUS_KEPT_CHECK`.
//
// The store (under the handles' lock) indexes every complete such texture on
// the card by its name, with its users: the handles that show it and the
// open changes that took it. A texture enters it when a change that made it
// completes with every piece of its levels in it (its own reads and the card
// copies of the levels it keeps, from a texture that was whole too); one of
// a name whose texture a handle shows already is shown, not indexed, and
// retired as before. A texture whose users are gone is kept (the kept
// side): where it was retired before, at its handle's release and when a
// completed change puts another texture in its place. One the host never
// made is not kept; one the title's CPU reads is never named. Loaded handles
// have no name.
//
// Where a change is opened (hand_out, set_levels) the store is asked for the
// name at the change's first level. Found (shown, or kept: the kept one goes
// back to the shown side), the change takes that texture as a user: no
// buffer, no read, no detiling, no upload, no card copy, and it is complete
// when it is issued (in its turn among the handle's changes). The front end
// asks (wants_reads) and makes no storage read for such a change. Not found,
// the change is as before.
//
// The order that makes a found texture safe to show: a texture is in the
// store only once the change that made it completed, and that change queued
// every op that writes the texture before its own exchange, under the
// queue's lock; nothing writes a texture after that. The found change's
// exchange is queued after them, so the drain sends the texture's copies
// (if they are still queued) ahead of the exchange and of the slots it makes
// again; the texture's `sent` is its first drain's, kept (set_sent), so a
// slot made to show a texture drained long ago is not held, and one drained
// in the same submission is held until that submission's lists are behind
// it. A texture shown by two handles is two registry entries of one
// TexHosted (texevents_handle_shows): the card resource and its drain state,
// shared; what is per entry (its slots, their holds and lingers) is the
// registry's, by handle.
//
// The limit. The kept textures are a cache of the card's budget (cardmem):
// they may hold what the target leaves. While the card's use is far under
// the target nothing is dropped, and the host textures' heaps grow as they
// fill (texheap). Near it they stop growing, and the kept side is dropped
// least recently kept first until the heaps' free space is the budget's
// reserve and what the use is past the target less the reserve:
// `free >= use + reserve - target`, so that what is in use and not free
// space fits under the target with the reserve, which the next textures
// take. The measure is the heaps' free space and not the system's figure
// alone, because a dropped texture's piece goes back to its heap and the
// heap stays while a texture is in it: the memory in use does not fall at
// once, and dropping while it is above a limit emptied the store (in a
// driven run with a limit of 15 GB, 3.4 GB of kept textures went in six
// seconds with the use unchanged, and nothing was kept after). Looked at
// once a frame, where a texture is kept or a submission is sent; the bytes
// dropped count as free until their textures can have gone. Nothing a user
// holds is dropped.
#include "gpu/mips/table.h"

#include <algorithm>
#include <format>

#include "bridge/gpumem.h"

namespace vicious::gpu::mips {

namespace {

// cardmem.cpp's counts of kept textures dropped and their bytes.
constexpr size_t CARDMEM_KEPT_DROPPED = 2, CARDMEM_KEPT_DROPPED_BYTES = 3;

uint64_t saturating_sub(uint64_t a, uint64_t b) { return a > b ? a - b : 0; }

// What is kept at most, so streamed-out mips do not hoard the card's memory
// until it overflows and its heaps fragment.
constexpr uint64_t KEPT_MOST = 1024ull << 20;

// The card refused memory (cardrank.cpp): the next trim halves what is kept.
std::atomic<bool> g_refused{false};

// The age passes: as the card's use nears its
// budget, kept textures are dropped by how long they have been kept, before
// the budget's own trim has to drop many at once at the target: from 70 % of
// the budget those kept 60 s and 1,800 frames or more, from 80 % 20 s and 600,
// from 88 % 10 s, over the budget 5 s (a tier is left only 4 points under its
// entry; over the budget is left at the target). Least recently kept first; a
// pass takes at most the bytes back to 4 points under the tier's entry (over
// the budget: to the target, at least to 84 %), and at most 8 textures and
// 64 MB (16 and 128 MB, 32 and 256 MB, 64 and 512 MB going up), once a second
// (twice from 80 %, four times from 88 %). A name dropped and made again
// within 30 s counts back: 4 or more in 10 s, and a quarter of the drops,
// double the ages (up to 4 times), 30 quiet seconds halve them; a texture
// made again after such a drop waits 60 s (15 s over the budget) before it
// goes again. Under the mips' lock, once a frame: no thread, no wait.
struct AgeTier {
    uint64_t entry_pct, idle_ms, idle_frames;
    size_t most;
    uint64_t most_bytes, every_ms;
};
constexpr uint64_t AGE_MB = uint64_t(1) << 20;
constexpr AgeTier AGE_TIERS[5] = {
    {0, 0, 0, 0, 0, 1000},
    {70, 60'000, 1'800, 8, 64 * AGE_MB, 1000},
    {80, 20'000, 600, 16, 128 * AGE_MB, 500},
    {88, 5'000, 150, 32, 256 * AGE_MB, 250},
    {100, 2'000, 60, 64, 512 * AGE_MB, 250},
};
constexpr uint64_t AGE_GAP = 4;
constexpr uint64_t AGE_FLOOR_MS = 10'000, AGE_OVER_FLOOR_MS = 5'000;
constexpr uint64_t AGE_PROTECT_MS = 60'000, AGE_PROTECT_FRAMES = 1'800;
constexpr uint64_t AGE_OVER_PROTECT_MS = 15'000, AGE_OVER_PROTECT_FRAMES = 450;
constexpr uint64_t AGE_STRETCH_MOST = 4, AGE_SOON_MS = 30'000, AGE_EASE_S = 30;
constexpr size_t AGE_WINDOW_S = 10, AGE_DROPPED_MOST = 4096;

// The kept textures that cost a
// visible pop when dropped go last.
// - The budget's trim frees at most the larger of a quarter of the textures'
//   heaps and 256 MB a frame (the rest at the next frames), and drops kept
//   textures of 256 KB or less only once no larger one is left.
// - The age passes drop only fine textures: not the coarse levels
//   (a name whose first level is 2 or more), not volumes, cubes and arrays
//   (read off screen by reflections and probes), not those of 256 KB or less.
constexpr uint64_t SMALL_BYTES = 256ull << 10;
constexpr uint64_t FINE_STEP_LEAST = 256ull << 20;

// Whether a kept texture over SMALL_BYTES is kept from the age passes.
bool kept_not_fine(const Name& name, const Stored& s) {
    if (name.first >= 2) return true;
    if (!s.hosted || !s.hosted->hosted) return false;
    const D3D12_RESOURCE_DESC& d = s.hosted->hosted->desc;
    return d.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D || d.DepthOrArraySize > 1;
}

// Trims let fall head hoarded hide paintings no grip grabbed home, or grabbed home but hoarded more than HOT_MS ago;
// those grabbed home and hoarded lately trot behind them, oldest head. Pebbles hoarded same; just that trot head
// sheds skin: hide painting big beast grunts for for one more sun and one more sun no let fall and knapped anew each
// sun time.
constexpr uint64_t HOT_MS = 60'000;
constexpr size_t HOT_SCAN = 512;

// Of the bytes free in the textures' heaps, those the trim does not count as
// room: free bytes spread over part-used heaps do not all hold the next
// texture. Doubled when the card refused something (at most once a second),
// halved after 20 s without.
constexpr uint64_t ROOM_OFF_LEAST = 64ull << 20, ROOM_OFF_MOST = 1024ull << 20;
constexpr uint64_t ROOM_RAISE_MS = 1'000, ROOM_EASE_MS = 20'000;

// The clock the kept textures age by. It stands still in the pause menu,
// where the title takes none back: what was kept goes on being there as the
// player comes out.
uint64_t age_ms_now() { return vicious_gpu_pager_played_ms(); }

// The look this thread is at; none: its times are not taken.
thread_local LookTimes* t_look = nullptr;

// Adds the time it lives to a part of the look.
class LookPart {
public:
    explicit LookPart(uint64_t LookTimes::*part) : part_(t_look ? &(t_look->*part) : nullptr) {
        if (part_) from_ = std::chrono::steady_clock::now();
    }
    ~LookPart() {
        if (!part_) return;
        const auto lasted = std::chrono::steady_clock::now() - from_;
        *part_ += uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(lasted).count());
    }
    LookPart(const LookPart&) = delete;
    LookPart& operator=(const LookPart&) = delete;

private:
    uint64_t* part_;
    std::chrono::steady_clock::time_point from_{};
};

}  // namespace

// ---- the store ----

// Drops kept textures until `enough`, given each one's bytes, says so or none
// is left: the least recently kept cold one among the first HOT_SCAN, with
// none there the least recently kept. One pass for all of them: what was
// found hot is not looked at again for the next.
template <typename F>
void Store::drop_until(uint64_t frame, F&& enough) {
    const uint64_t now = age_ms_now();
    const auto cold = [&](const Name& name) {
        const auto s = by_name.find(name);
        return s != by_name.end() && (!s->second.taken_back || saturating_sub(now, s->second.kept_ms) >= HOT_MS);
    };
    auto at = kept.begin();
    size_t hot = 0;  // those before `at`, which stay so far
    while (!kept.empty()) {
        uint64_t since = 0;
        if (at == kept.end() || hot == HOT_SCAN) {
            since = kept.begin()->first;
            hot--;
        } else if (cold(at->second)) {
            since = at->first;
            ++at;
        } else {
            ++at;
            hot++;
            continue;
        }
        const auto bytes = drop_at(since, frame);
        if (bytes && enough(*bytes)) return;
    }
}

std::optional<std::pair<MipTextureRef, HashesRef>> Store::find(const Name& name, const Words& key, size_t texinfo) {
    auto miss = [&]() -> std::optional<std::pair<MipTextureRef, HashesRef>> {
        add(NOT_FOUND, 1);
        return std::nullopt;
    };
    auto it = by_name.find(name);
    if (it == by_name.end()) return miss();
    Stored& s = it->second;
    if (s.key != key) {
        const Words other = s.key;
        premise(KEPT_OTHER_DESC, [&] {
            return std::format("{} (texinfo {:#x}) asked for with description {}; the store's is of {}",
                               name_text(name), texinfo, words_text(key.data(), 14), words_text(other.data(), 14));
        });
        return miss();
    }
    if (s.hosted->hosted->unmade()) return miss();
    if (s.users == 0) {
        s.taken_back = true;
        unkeep(s.since, s.bytes);
        add(FROM_KEPT, 1);
    } else {
        add(FROM_SHOWN, 1);
    }
    s.users += 1;
    return std::pair{s.hosted, s.hashes};
}

bool Store::enter(const Name& name, const Words& key, const MipTextureRef& hosted, HashesRef hashes) {
    if (auto it = by_name.find(name); it != by_name.end()) {
        const Stored& s = it->second;
        if (s.users > 0) {
            add(NOT_INDEXED, 1);
            return false;
        }
        unkeep(s.since, s.bytes);
        add(SUPERSEDED, 1);
    }
    Stored s;
    s.hosted = hosted;
    s.key = key;
    s.users = 1;
    s.hashes = std::move(hashes);
    // A name the age passes dropped, made again (back soon within 30 s).
    if (auto d = age.dropped.find(name); d != age.dropped.end()) {
        if (age_ms_now() - d->second <= AGE_SOON_MS) {
            age.second[1] += 1;
            age.minute[2] += 1;
        }
        age.dropped.erase(d);
        s.back = true;
    }
    by_name.insert_or_assign(name, std::move(s));
    return true;
}

void Store::release(const Name& name, const MipTextureRef& hosted) {
    auto it = by_name.find(name);
    if (it == by_name.end() || it->second.hosted != hosted) return;
    Stored& s = it->second;
    s.users = s.users > 0 ? s.users - 1 : 0;
    if (s.users > 0) return;
    const std::optional<uint64_t> bytes = s.hosted->hosted->bytes();
    if (!bytes) {
        by_name.erase(it);
        return;
    }
    tick += 1;
    s.since = tick;
    s.bytes = *bytes;
    s.kept_ms = age_ms_now();
    s.kept_frame = frame_now();
    kept[tick] = name;
    if (*bytes > SMALL_BYTES) larger[s.taken_back ? 1 : 0].insert(tick);
    kept_bytes += *bytes;
    add(KEPT_ENTERED, 1);
    trim();
}

// With no budget reported, nothing is kept. Looked at once a frame, at the
// first call of it: a frame keeps tens of textures and sends tens of
// submissions.
void Store::trim() {
    if (kept.empty()) {
        vicious_gpu_cardmem_kept(0);
        return;
    }
    const uint64_t frame = frame_now();
    if (looked == frame) return;
    looked = frame;
    vicious_gpu_cardmem_kept(kept_bytes);
    const bool refused = g_refused.exchange(false, RELAXED);
    const uint64_t now = age_ms_now();
    if (const uint64_t clock = GetTickCount64(); clock - room_ms >= (refused ? ROOM_RAISE_MS : ROOM_EASE_MS)) {
        room_ms = clock;
        room_off = std::clamp(refused ? room_off * 2 : room_off / 2, ROOM_OFF_LEAST, ROOM_OFF_MOST);
    }
    const uint64_t most = refused ? kept_bytes / 2 : KEPT_MOST;
    {
        const LookPart part(&LookTimes::drop_us);
        if (kept_bytes > most) drop_until(frame, [&](uint64_t) { return kept_bytes <= most; });
    }
    vicious_gpu_figures f{};
    const bool told = [&] {
        const LookPart part(&LookTimes::figures_us);
        return vicious_gpu_cardmem_figures(&f) != 0;
    }();
    if (!told) {
        premise(KEPT_NO_BUDGET,
                [] { return std::string("the system reports no budget for the card's memory: nothing is kept"); });
        drop_until(frame, [](uint64_t) { return false; });
        return;
    }
    uint64_t room[2] = {0, 0}, heaps[2] = {0, 0};
    uint64_t step = FINE_STEP_LEAST;
    bool have_room = false;
    {
        const LookPart part(&LookTimes::figures_us);
        have_room = vicious_gpu_texheap_room(room) != 0;
        if (vicious_gpu_texheap_bytes(heaps) != 0) step = std::max(heaps[0] / 4, FINE_STEP_LEAST);
    }
    // What stands free in the heaps, less what part-used ones cannot take:
    // new textures go there, or move.cpp empties the heaps.
    const uint64_t idle = saturating_sub(room[0], room_off);
    age_trim(frame, f.used < f.budget ? saturating_sub(f.used, idle) : f.used, f.budget, vicious_gpu_cardmem_target(&f));
    const uint64_t finished = vicious_gpu_finished();
    std::erase_if(going, [&](const Going& g) { return !(finished < g.started || frame < g.frame + GOING_FRAMES); });
    uint64_t going_bytes = 0;
    for (const Going& g : going) going_bytes += g.bytes;
    // What is asked: room for the textures to come. The bytes over the target
    // are not: a dropped texture's piece goes back to its heap, and the card
    // gets it only once that heap is empty (move.cpp empties them). With the
    // card full, or the title's pool past its start, they are asked too, and
    // on a full card few of the free bytes count; not in the pause menu, where
    // little new comes and what goes is made again as the player comes out.
    const uint64_t reserve = vicious_gpu_cardmem_reserve(&f);
    const bool playing = !vicious_gpu_pager_in_menu();
    const bool full = playing && vicious_gpu_cardmem_full(&f) != 0;
    uint64_t asked = saturating_sub(f.used + reserve, vicious_gpu_cardmem_target(&f));
    if (!full && !(playing && vicious_gpu_pager_past_start() != 0)) asked = std::min(asked, reserve);
    // (Shape stones sleep over river for want of a bed: hides nobody looks at give theirs.)
    asked += vicious_gpu_heaps_far_asks();
    if (asked == 0 || !have_room) return;
    uint64_t free = (full ? room[1] : std::max(room[1], idle)) + going_bytes;
    const uint64_t goal = std::min(asked, free + step);
    if (free >= goal) return;
    // Larger ones no handle took back lately first, then the other larger
    // ones, then the small ones; least recently kept first in each.
    const LookPart part(&LookTimes::drop_us);
    while (free < goal && !kept.empty()) {
        uint64_t since = kept.begin()->first;
        if (const auto &never = larger[0], &back = larger[1]; !never.empty() || !back.empty()) {
            const Stored* const oldest = back.empty() ? nullptr : kept_at(*back.begin());
            const bool cold = oldest && saturating_sub(now, oldest->kept_ms) >= HOT_MS;
            const bool take_back = never.empty() || (cold && *back.begin() < *never.begin());
            since = take_back ? *back.begin() : *never.begin();
        }
        const auto bytes = drop_at(since, frame);
        if (!bytes) continue;
        free += *bytes;
    }
}

// One pass by age, when its time has come.
void Store::age_trim(uint64_t frame, uint64_t used, uint64_t budget, uint64_t target) {
    const uint64_t now = age_ms_now();
    AgeTrim& a = age;
    // The back-off, once a second.
    if (a.second_ms == 0) a.second_ms = now;
    for (int k = 0; now - a.second_ms >= 1000 && k < int(AGE_WINDOW_S) + 1; ++k) {
        a.second_ms += 1000;
        const uint64_t back_now = a.second[1];
        a.window.push_back({a.second[0], a.second[1]});
        a.second[0] = a.second[1] = 0;
        while (a.window.size() > AGE_WINDOW_S) a.window.pop_front();
        uint64_t let_go = 0, back = 0;
        for (const auto& w : a.window) {
            let_go += w[0];
            back += w[1];
        }
        a.quiet_s = back_now == 0 ? a.quiet_s + 1 : 0;
        if (back >= 4 && back * 4 >= let_go) {
            a.stretch = std::min(a.stretch * 2, AGE_STRETCH_MOST);
        } else if (a.quiet_s >= AGE_EASE_S && a.stretch > 1) {
            a.stretch = std::max<uint64_t>(a.stretch / 2, 1);
            a.quiet_s = 0;
        }
    }
    if (now - a.second_ms >= 1000) a.second_ms = now;
    // The minute's line, when anything went.
    if (a.minute_ms == 0) a.minute_ms = now;
    if (now - a.minute_ms >= 60'000) {
        if (a.minute[0] != 0 || a.minute[2] != 0)
            logf(Level::Info, TARGET,
                 "kept mip textures dropped by age over the last minute: {} ({} MB), {} of their "
                 "names made again within 30 s; tier now {}, ages times {}",
                 a.minute[0], a.minute[1] >> 20, a.minute[2], a.tier, a.stretch);
        a.minute[0] = a.minute[1] = a.minute[2] = 0;
        a.minute_ms = now;
    }
    // Names dropped long enough ago are forgotten.
    if (a.dropped.size() > AGE_DROPPED_MOST)
        std::erase_if(a.dropped, [&](const auto& d) { return now - d.second > AGE_SOON_MS; });
    // The tier, left only AGE_GAP points under its entry.
    if (budget == 0) {
        a.tier = 0;
        return;
    }
    const uint64_t pct = used * 100 / budget;
    uint8_t tier;
    if (used >= budget || (a.tier == 4 && used > target)) {
        tier = 4;
    } else {
        tier = pct >= 88 ? 3 : pct >= 80 ? 2 : pct >= 70 ? 1 : 0;
        const uint8_t held = std::min<uint8_t>(a.tier, 3);
        if (tier < held && pct + AGE_GAP >= AGE_TIERS[held].entry_pct) tier = held;
    }
    a.tier = tier;
    if (tier == 0 || kept.empty() || now < a.next_ms) return;
    const AgeTier& t = AGE_TIERS[tier];
    a.next_ms = now + t.every_ms;
    auto line = [&](uint64_t p) { return saturating_sub(used, budget / 100 * p + budget % 100 * p / 100); };
    const uint64_t goal = tier == 4 ? std::max(saturating_sub(used, target), line(AGE_TIERS[3].entry_pct - AGE_GAP))
                                    : line(t.entry_pct - AGE_GAP);
    if (goal == 0) return;
    const bool over = tier == 4;
    const uint64_t ms = t.idle_ms * a.stretch, frames = t.idle_frames * a.stretch;
    const uint64_t floor_ms = over ? AGE_OVER_FLOOR_MS : AGE_FLOOR_MS;
    const uint64_t protect_ms = over ? AGE_OVER_PROTECT_MS : AGE_PROTECT_MS;
    const uint64_t protect_frames = over ? AGE_OVER_PROTECT_FRAMES : AGE_PROTECT_FRAMES;
    std::vector<std::pair<uint64_t, Name>> chosen;
    uint64_t bytes = 0;
    const LookPart part(&LookTimes::drop_us);
    // Least recently kept first: the first one not old enough ends the scan.
    auto never = larger[0].begin(), back = larger[1].begin();
    while (never != larger[0].end() || back != larger[1].end()) {
        if (bytes >= goal || bytes >= t.most_bytes || chosen.size() >= t.most) break;
        const bool take_back = never == larger[0].end() || (back != larger[1].end() && *back < *never);
        const uint64_t since = take_back ? *back++ : *never++;
        const Stored* const at = kept_at(since);
        if (!at) continue;
        const Stored& st = *at;
        const Name& name = kept.find(since)->second;
        const uint64_t age_ms = saturating_sub(now, st.kept_ms), age_frames = saturating_sub(frame, st.kept_frame);
        if (age_ms < ms || age_frames < frames || age_ms < floor_ms) break;
        if (st.back && (age_ms < protect_ms || age_frames < protect_frames)) continue;
        if (kept_not_fine(name, st)) continue;
        bytes += st.bytes;
        chosen.emplace_back(since, name);
    }
    for (const auto& [since, name] : chosen) {
        const auto dropped = drop_at(since, frame);
        if (!dropped) continue;
        a.dropped.insert_or_assign(name, now);
        a.second[0] += 1;
        a.minute[0] += 1;
        a.minute[1] += *dropped;
    }
}

std::optional<uint64_t> Store::drop_at(uint64_t since, uint64_t frame) {
    const auto k = kept.find(since);
    const auto it = k == kept.end() ? by_name.end() : by_name.find(k->second);
    unkeep(since, it == by_name.end() ? 0 : it->second.bytes);
    if (it == by_name.end()) return std::nullopt;
    if (t_look) t_look->dropped++;
    const Stored s = std::move(it->second);
    if (t_after_lock) t_after_lock->textures.push_back(s.hosted);
    by_name.erase(it);
    going.push_back(Going{vicious_gpu_started(), frame, s.bytes});
    add(DROPPED, 1);
    add(DROPPED_BYTES, s.bytes);
    vicious_gpu_cardmem_add(CARDMEM_KEPT_DROPPED, 1);
    vicious_gpu_cardmem_add(CARDMEM_KEPT_DROPPED_BYTES, s.bytes);
    return s.bytes;
}

void Store::unkeep(uint64_t since, uint64_t bytes) {
    kept.erase(since);
    for (auto& l : larger) l.erase(since);
    kept_bytes = saturating_sub(kept_bytes, bytes);
}

// The one kept at `since`; null: none.
const Stored* Store::kept_at(uint64_t since) const {
    const auto k = kept.find(since);
    if (k == kept.end()) return nullptr;
    const auto s = by_name.find(k->second);
    return s == by_name.end() ? nullptr : &s->second;
}

uint64_t kept_bytes() {
    return with_mips([](Mips& m) { return m.store.kept_bytes; });
}

std::optional<uint64_t> kept_bytes_now() {
    std::unique_lock g(mips_lock(), std::try_to_lock);
    if (!g.owns_lock()) return std::nullopt;
    const Mips* m = mips_made();
    return m ? m->store.kept_bytes : 0;
}

void make_room() {
    g_refused.store(true, RELAXED);
    with_mips([](Mips& m) {
        m.store.looked = UINT64_MAX;
        m.store.trim();
    });
}

LookTimes submission() {
    static const bool listens = [] {
        vicious_gpu_card_listen([](uint32_t event) {
            if (event == VICIOUS_GPU_CARD_REFUSED) g_refused.store(true, RELAXED);
        });
        return true;
    }();
    (void)listens;
    const uint64_t frame = frame_now();
    // A frame's first submission looks (`trim` does nothing at the others).
    // (Meat store door shut: no standing in rain, next hunter of same day looks. Four days nobody looked: wait at door.)
    static std::atomic<uint64_t> looked{UINT64_MAX};
    static std::atomic<bool> one{false};
    constexpr uint64_t DAYS = 4;
    LookTimes times;
    if (looked.load(RELAXED) == frame || one.exchange(true, std::memory_order_acquire)) return times;
    struct Leave {
        ~Leave() { one.store(false, std::memory_order_release); }
    } leave;
    const uint64_t last = looked.load(RELAXED);
    if (last == frame) return times;
    t_look = &times;
    bool seen = true;
    {
        std::optional<LookPart> lock(std::in_place, &LookTimes::lock_us);
        const auto look = [&](Mips& m) {
            lock.reset();
            times.kept = m.store.kept.size();
            m.store.trim();
        };
        if (last == UINT64_MAX || frame - last >= DAYS) with_mips(look);
        else seen = with_mips_if_free(look);
    }
    t_look = nullptr;
    if (!seen) return times;
    looked.store(frame, RELAXED);
    blocks_trim();
    move_step(frame);
    return times;
}

// Diagnostics builds with `VICIOUS_KEPT_CHECK=1` (read once): a change
// answered from the store is still read and detiled as before, and the hash
// of each piece it detiles is compared with the hash of what filled the
// found texture there (Stored::hashes, made at its fill and carried through
// the card copies of the levels a change keeps). The found texture is the
// one shown all the same.
bool kept_check() {
#ifdef VICIOUS_DIAGNOSTICS
    static const bool ON = env("VICIOUS_KEPT_CHECK") == "1";
    return ON;
#else
    return false;
#endif
}

// Counted compared and different, the first few said.
void compare(const Check& check, uint64_t handle, const std::vector<std::pair<Piece, uint64_t>>& hashes) {
    // How many differences are said, each with its piece.
    constexpr uint64_t DIFFERENCES_SAID = 8;
    static std::atomic<uint64_t> differences{0};
    for (const auto& [piece, hash] : hashes) {
        const auto [level, slice] = piece;
        const PieceHash* expected = nullptr;
        if (check.expected) {
            if (auto it = check.expected->find(piece); it != check.expected->end()) expected = &it->second;
        }
        if (!expected) {
            add(CHECK_UNCOMPARED, 1);
            continue;
        }
        add(CHECK_COMPARED, 1);
        if (expected->hash == hash) continue;
        add(CHECK_DIFFERENT, 1);
        auto what = [&] {
            return std::format(
                "{}: level {} slice {} read by handle {:#x} ({}, shifted {}) differs from what filled the found "
                "texture there (read by a handle {}, shifted {})",
                name_text(check.name), level, slice, handle, kind_name(check.kind), check.shifted,
                kind_name(expected->kind), expected->shifted);
        };
        if (differences.fetch_add(1, RELAXED) < DIFFERENCES_SAID)
            logf(Level::Debug, TARGET, "kept mip textures: the check: {}", what());
        premise(KEPT_DIFFERENT, what);
    }
}

}  // namespace vicious::gpu::mips

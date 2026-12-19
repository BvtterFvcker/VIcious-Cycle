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
#include <system_error>
#include <thread>

#include "bridge/gpumem.h"
#include "bridge/gpustall.h"

namespace vicious::gpu::mips {

namespace {

// cardmem.cpp's counts of kept textures dropped and their bytes.
constexpr size_t CARDMEM_KEPT_DROPPED = 2, CARDMEM_KEPT_DROPPED_BYTES = 3;

uint64_t saturating_sub(uint64_t a, uint64_t b) { return a > b ? a - b : 0; }

void raise_to(std::atomic<uint64_t>& at, uint64_t value) {
    uint64_t seen = at.load(RELAXED);
    while (seen < value && !at.compare_exchange_weak(seen, value, RELAXED)) {
    }
}

// `VICIOUS_KEPT_MIPS_MB` (default 1024): a cap on what is kept, so streamed-out
// mips do not hoard the card's memory until it overflows and its heaps
// fragment. Read once.
uint64_t kept_mips_cap() {
    static const uint64_t CAP = (parse_u64(trim_ws(env("VICIOUS_KEPT_MIPS_MB"))).value_or(1024)) << 20;
    return CAP;
}

// When `VICIOUS_KEPT_CAP_MB` was read (the report's start).
std::mutex g_cap_start_lock;
std::optional<std::chrono::steady_clock::time_point> g_cap_start;

std::chrono::steady_clock::time_point cap_start_or(std::chrono::steady_clock::time_point now) {
    std::lock_guard g(g_cap_start_lock);
    if (!g_cap_start) g_cap_start = now;
    return *g_cap_start;
}

void cap_line(bool exit);

void cap_line_at_exit(void*) { cap_line(true); }

void report_thread() {
    SetThreadDescription(GetCurrentThread(), L"vicious-kept-report");
    for (;;) {
        precise_sleep(20'000'000'000ull);
        cap_line(false);
    }
}

// The report's line: the window since the last line per minute, and the
// totals at exit. At exit the store is read only if its lock is free.
void cap_line(bool exit) {
    using Clock = std::chrono::steady_clock;
    using Counts = std::array<uint64_t, C_COUNTS>;
    static std::mutex last_lock;
    static std::optional<std::pair<Counts, Clock::time_point>> last;
    const std::optional<KeptCap>& mode = kept_cap();
    if (!mode) return;
    const auto now = Clock::now();
    const auto start = cap_start_or(now);
    Counts counts{};
    for (size_t i = 0; i < C_COUNTS; i++) counts[i] = g_cap[i].load(RELAXED);
    Counts base{};
    Clock::time_point since = start;
    {
        std::lock_guard g(last_lock);
        if (!exit && last) {
            base = last->first;
            since = last->second;
        }
        last = std::pair{counts, now};
    }
    Counts w{};
    for (size_t i = 0; i < C_COUNTS; i++) w[i] = saturating_sub(counts[i], base[i]);
    const double seconds = now > since ? std::chrono::duration<double>(now - since).count() : 0.0;
    const double minutes = std::max(seconds, 1.0) / 60.0;
    auto per = [&](size_t i) { return double(w[i]) / minutes; };
    auto mb = [&](size_t i) { return double(w[i]) / minutes / 1048576.0; };
    struct Now {
        size_t n;
        uint64_t bytes;
        size_t stored;
    };
    std::optional<Now> now_kept;
    if (exit) {
        std::unique_lock g(mips_lock(), std::try_to_lock);
        if (g.owns_lock()) {
            if (Mips* m = mips_made()) now_kept = Now{m->store.kept.size(), m->store.kept_bytes, m->store.by_name.size()};
        }
    } else {
        now_kept = with_mips(
            [](Mips& m) { return Now{m.store.kept.size(), m.store.kept_bytes, m.store.by_name.size()}; });
    }
    const std::string kept = now_kept ? std::format("{} textures, {} MB ({} shown)", now_kept->n,
                                                    now_kept->bytes >> 20, now_kept->stored - now_kept->n)
                                      : std::string("not read (store busy)");
    const uint64_t answered = w[C_FROM_KEPT] + w[C_FROM_SHOWN] + w[C_NOT_FOUND];
    auto pct = [&](uint64_t a) { return answered == 0 ? 0.0 : 100.0 * double(a) / double(answered); };
    vicious_gpu_figures f{};
    const std::string card =
        vicious_gpu_cardmem_figures(&f) != 0
            ? std::format("used {} MB, budget {} MB, target {} MB, reserve {} MB", f.used >> 20, f.budget >> 20,
                          vicious_gpu_cardmem_target(&f) >> 20, vicious_gpu_cardmem_reserve(&f) >> 20)
            : std::string("not reported");
    uint64_t heap_bytes[2] = {0, 0};
    const std::string heaps = vicious_gpu_texheap_bytes(heap_bytes) != 0
                                  ? std::format("{} MB, {} MB free", heap_bytes[0] >> 20,
                                                saturating_sub(heap_bytes[0], heap_bytes[1]) >> 20)
                                  : std::string("none yet");
    const std::string cap = mode->report ? std::string("report") : std::format("{}", mode->cap >> 20);
    logf(Level::Info, TARGET,
         "kept mip textures (VICIOUS_KEPT_CAP_MB={}){}: now {}; peak {} textures, {} MB; per minute{}: kept entered "
         "{:.1f} ({:.1f} MB), dropped for the budget {:.1f} ({:.1f} MB), dropped_for_cap {:.1f} ({:.1f} MB), kept ones "
         "replaced by a new texture of their name {:.1f}; changes answered from a kept texture {:.1f} ({:.1f} MB, "
         "{:.1f} %), from a shown one {:.1f} ({:.1f} %), not found {:.1f} ({:.1f} %); reads not made {:.1f} ({:.1f} "
         "MB); the card: {}; the host textures' heaps: {}",
         cap, exit ? " at exit" : "", kept, g_cap_peak_count.load(RELAXED), g_cap_peak_bytes.load(RELAXED) >> 20,
         exit ? " since the start" : "", per(C_ENTERED), mb(C_ENTERED_BYTES), per(C_DROPPED_BUDGET),
         mb(C_DROPPED_BUDGET_BYTES), per(C_DROPPED_CAP), mb(C_DROPPED_CAP_BYTES), per(C_SUPERSEDED), per(C_FROM_KEPT),
         mb(C_FROM_KEPT_BYTES), pct(w[C_FROM_KEPT]), per(C_FROM_SHOWN), pct(w[C_FROM_SHOWN]), per(C_NOT_FOUND),
         pct(w[C_NOT_FOUND]), per(C_READS_SAVED), mb(C_READ_BYTES_SAVED), card, heaps);
}

}  // namespace

// ---- switch text ----

std::string trim_ws(std::string_view text) {
    constexpr std::string_view WS = " \t\n\r\f\v";
    const size_t a = text.find_first_not_of(WS);
    if (a == std::string_view::npos) return {};
    const size_t b = text.find_last_not_of(WS);
    return std::string(text.substr(a, b - a + 1));
}

std::string trimmed_lower(std::string_view text) {
    std::string out = trim_ws(text);
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    }
    return out;
}

std::optional<uint64_t> parse_u64(std::string_view text) {
    if (!text.empty() && text[0] == '+') text.remove_prefix(1);
    if (text.empty()) return std::nullopt;
    uint64_t value = 0;
    for (char c : text) {
        if (c < '0' || c > '9') return std::nullopt;
        const uint64_t digit = uint64_t(c - '0');
        if (value > (UINT64_MAX - digit) / 10) return std::nullopt;
        value = value * 10 + digit;
    }
    return value;
}

std::string debug_str(std::string_view text) {
    std::string out = "\"";
    for (char c : text) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            case '\0': out += "\\0"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f) {
                    out += std::format("\\u{{{:x}}}", static_cast<unsigned char>(c));
                } else {
                    out += c;
                }
        }
    }
    out += '"';
    return out;
}

// ---- the store ----

std::optional<std::pair<MipTextureRef, HashesRef>> Store::find(const Name& name, const Words& key, size_t texinfo) {
    auto miss = [&]() -> std::optional<std::pair<MipTextureRef, HashesRef>> {
        add(NOT_FOUND, 1);
        cap_add(C_NOT_FOUND, 1);
        vicious_gpu_texmake_kept_miss();
        order::asked(name, false, 0);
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
        kept.erase(s.since);
        kept_bytes = saturating_sub(kept_bytes, s.bytes);
        add(FROM_KEPT, 1);
        cap_add(C_FROM_KEPT, 1);
        cap_add(C_FROM_KEPT_BYTES, s.bytes);
        order::asked(name, true, s.bytes);
    } else {
        add(FROM_SHOWN, 1);
        cap_add(C_FROM_SHOWN, 1);
    }
    s.users += 1;
    return std::pair{s.hosted, s.hashes};
}

bool Store::enter(const Name& name, const Words& key, const MipTextureRef& hosted, HashesRef hashes,
                  std::optional<TitleSlot> slot) {
    if (auto it = by_name.find(name); it != by_name.end()) {
        const Stored& s = it->second;
        if (s.users > 0) {
            add(NOT_INDEXED, 1);
            return false;
        }
        kept.erase(s.since);
        kept_bytes = saturating_sub(kept_bytes, s.bytes);
        add(SUPERSEDED, 1);
        cap_add(C_SUPERSEDED, 1);
        order::gone(name);
    }
    Stored s;
    s.hosted = hosted;
    s.key = key;
    s.users = 1;
    s.hashes = std::move(hashes);
    s.slot = slot;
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
    kept[tick] = name;
    kept_bytes += *bytes;
    add(KEPT_ENTERED, 1);
    order::kept(name, *bytes, s.slot, kept_bytes);
    if (const std::optional<KeptCap>& cap = kept_cap()) {
        g_cap[C_ENTERED].fetch_add(1, RELAXED);
        g_cap[C_ENTERED_BYTES].fetch_add(*bytes, RELAXED);
        // `VICIOUS_KEPT_CAP_MB=<n>`: least recently kept first while over the
        // cap (with `VICIOUS_KEPT_ORDER=1`, in the title's order).
        if (!cap->report && kept_bytes > cap->cap) {
            const auto [dropped, n] = drop_for(kept_bytes - cap->cap, frame_now());
            g_cap[C_DROPPED_CAP].fetch_add(n, RELAXED);
            g_cap[C_DROPPED_CAP_BYTES].fetch_add(dropped, RELAXED);
        }
        raise_to(g_cap_peak_bytes, kept_bytes);
        raise_to(g_cap_peak_count, kept.size());
    }
    trim();
}

// With no budget reported, nothing is kept. Looked at once a frame, at the
// first call of it: a frame keeps tens of textures and sends tens of
// submissions.
void Store::trim() {
    if (kept.empty()) return;
    const uint64_t frame = frame_now();
    if (looked == frame) return;
    looked = frame;
    while (kept_bytes > kept_mips_cap()) {
        if (!drop_oldest(frame)) break;
    }
    vicious_gpu_figures f{};
    if (vicious_gpu_cardmem_figures(&f) == 0) {
        premise(KEPT_NO_BUDGET,
                [] { return std::string("the system reports no budget for the card's memory: nothing is kept"); });
        while (const auto bytes = drop_oldest(frame)) {
            cap_add(C_DROPPED_BUDGET, 1);
            cap_add(C_DROPPED_BUDGET_BYTES, *bytes);
        }
        return;
    }
    const uint64_t finished = vicious_gpu_finished();
    std::erase_if(going, [&](const Going& g) { return !(finished < g.started || frame < g.frame + GOING_FRAMES); });
    uint64_t going_bytes = 0;
    for (const Going& g : going) going_bytes += g.bytes;
    const uint64_t asked = saturating_sub(f.used + vicious_gpu_cardmem_reserve(&f), vicious_gpu_cardmem_target(&f));
    if (asked == 0) return;
    // At most `VICIOUS_TEX_ROOM_MB` of the heaps' free bytes count.
    uint64_t room[2] = {0, 0};
    if (vicious_gpu_texheap_room(room) == 0) return;
    uint64_t free = room[1] + going_bytes;
    // `VICIOUS_TEX_MAKE=recycle`: parked textures go before kept ones (a kept
    // one saves a read and an upload, a parked one a make).
    while (free < asked) {
        const uint64_t bytes = vicious_gpu_texmake_evict_for_budget();
        if (bytes == 0) break;
        free += bytes;
    }
    if (free < asked) {
        const auto [bytes, n] = drop_for(asked - free, frame);
        cap_add(C_DROPPED_BUDGET, n);
        cap_add(C_DROPPED_BUDGET_BYTES, bytes);
    }
}

// In the title's order with `VICIOUS_KEPT_ORDER=1` and its signals, else (and
// past the order's scan) least recently kept first.
std::pair<uint64_t, uint64_t> Store::drop_for(uint64_t need, uint64_t frame) {
    const auto from = order::begin();
    uint64_t freed = 0, n = 0, ordered = 0, fell_back = 0, requested = 0;
    if (const auto base = order::use_base()) {
        auto at = kept.begin();
        const auto victims = order::victims(
            *base,
            [&](order::Candidate& out) {
                for (; at != kept.end(); ++at) {
                    auto s = by_name.find(at->second);
                    if (s == by_name.end()) continue;
                    out = order::Candidate{at->first, s->second.bytes, s->second.slot, at->second.first};
                    ++at;
                    return true;
                }
                return false;
            },
            need);
        for (const auto& [tier, since] : victims) {
            if (freed >= need) break;
            const auto bytes = drop_at(since, frame, tier);
            if (!bytes) continue;
            freed += *bytes;
            n += 1;
            ordered += 1;
            requested += tier == order::TIER_REQUESTED ? 1 : 0;
        }
    }
    while (freed < need) {
        const auto bytes = drop_oldest(frame);
        if (!bytes) break;
        freed += *bytes;
        n += 1;
        fell_back += ordered > 0 ? 1 : 0;
    }
    order::decided(from, n, ordered, fell_back, requested, kept_bytes);
    return {freed, n};
}

std::optional<uint64_t> Store::drop_oldest(uint64_t frame) {
    if (kept.empty()) return std::nullopt;
    return drop_at(kept.begin()->first, frame, std::nullopt);
}

std::optional<uint64_t> Store::drop_at(uint64_t since, uint64_t frame, std::optional<uint8_t> tier) {
    auto k = kept.find(since);
    if (k == kept.end()) return std::nullopt;
    const Name name = k->second;
    kept.erase(k);
    auto it = by_name.find(name);
    if (it == by_name.end()) return std::nullopt;
    const Stored s = std::move(it->second);
    by_name.erase(it);
    kept_bytes = saturating_sub(kept_bytes, s.bytes);
    going.push_back(Going{vicious_gpu_started(), frame, s.bytes});
    add(DROPPED, 1);
    add(DROPPED_BYTES, s.bytes);
    vicious_gpu_cardmem_add(CARDMEM_KEPT_DROPPED, 1);
    vicious_gpu_cardmem_add(CARDMEM_KEPT_DROPPED_BYTES, s.bytes);
    order::dropped(name, s.bytes, s.slot, tier);
    return s.bytes;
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

void submission() {
    // `VICIOUS_KEPT_ORDER`: the title's starved and pressure bytes, once a frame.
    order::frame_sample(frame_now());
    with_mips([](Mips& m) {
        m.store.trim();
        move_step(m);
    });
}

// ---- `VICIOUS_KEPT_CAP_MB`: the kept textures measured, and capped ----
//
// Unset (or `0`, `off`): nothing here runs, the store is as it is.
// `report`: an INFO line every 20 s and at exit, in every build, with the
// kept textures now and at their peak, what entered and left the kept side
// per minute (dropped for the budget and for the cap, counted apart), what
// the keeping answered (changes answered from a kept texture, from a shown
// one, not found; reads not made), and the card's figures and the host
// textures' heaps. `<n>` (MB): the same, and while the kept bytes are over n
// MB the least recently kept textures are dropped by the same path as the
// budget's, as each texture is kept. A dropped texture's piece goes back to
// its heap (texheap): the card's memory in use falls only when a heap
// empties.

std::array<std::atomic<uint64_t>, C_COUNTS> g_cap{};
std::atomic<uint64_t> g_cap_peak_bytes{0};
std::atomic<uint64_t> g_cap_peak_count{0};

const std::optional<KeptCap>& kept_cap() {
    static const std::optional<KeptCap> SET = []() -> std::optional<KeptCap> {
        if (!env_set("VICIOUS_KEPT_CAP_MB")) return std::nullopt;
        const std::string v = trimmed_lower(env("VICIOUS_KEPT_CAP_MB"));
        KeptCap mode;
        if (v.empty() || v == "0" || v == "off") return std::nullopt;
        if (v == "report") {
            mode.report = true;
        } else {
            const std::optional<uint64_t> mb = parse_u64(v);
            if (!mb || *mb == 0 || *mb >= (uint64_t(1) << 20)) {
                logf(Level::Warn, TARGET, "VICIOUS_KEPT_CAP_MB: not report, a number of MB or 0; off value={}", v);
                return std::nullopt;
            }
            mode.cap = *mb << 20;
        }
        const std::string what =
            mode.report ? std::string("report only")
                        : std::format("kept textures capped at {} MB (least recently kept dropped first)", mode.cap >> 20);
        (void)cap_start_or(std::chrono::steady_clock::now());
        logf(Level::Info, TARGET, "kept mip textures (VICIOUS_KEPT_CAP_MB={}): {}; a line every 20 s and at exit", v,
             what);
        vicious_gpu_stall_on_exit(&cap_line_at_exit, nullptr);
        try {
            std::thread(report_thread).detach();
        } catch (const std::system_error& e) {
            logf(Level::Warn, TARGET,
                 "kept mip textures: the report thread was not started (line at exit only) error={}", e.what());
        }
        return mode;
    }();
    return SET;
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

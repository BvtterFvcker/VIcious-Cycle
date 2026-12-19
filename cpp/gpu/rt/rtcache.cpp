// `VICIOUS_RT_STRUCT_CACHE=report|verify|1|0` (1 unless set): a rehydrate of a
// structure the layer has already built from the same inputs takes the built
// one instead of a full build on the card.
//
// The title loads prebuilt bottom levels (its rehydrate call); the layer
// builds each in full from the description's inputs (`rehydrated`), into a
// range of a slab (Lease) with its positions' copy in the pool (Range). What
// the host builds depends only on: the D3D12 build flags (the title's), each
// geometry's description (its flags, formats, counts, stride, corner swap,
// transform present), each transform's 48 bytes, and the bytes of the vertices
// (with a quantised geometry's 32-byte header) and indices the descriptions
// name. The key (Key, 128 bits, two multiply-xorshift lanes) is made of
// exactly those, with the buffers' addresses left out (a reload elsewhere
// matches), and made cheap by sampling the buffers' bytes: a buffer up to 8 KiB
// whole, else its first and last 4 KiB and 32 runs of 256 bytes spread evenly
// between (at most 16 KiB read per buffer, from title memory). Not keyed
// (counted, built as before): top levels, structures built with `ALLOW_UPDATE`
// (an update would write the shared one), buffers in memory the GPU owns or in
// a piece (their bytes are not in title memory), unreadable descriptions.
//
// `report`: keys are kept as `1` would keep them (same bound and age); the
// rehydrates whose key was kept are counted with their MB (what `1` would not
// build), and of them those whose buffers moved.
// `verify`: as `report`, and each keyed rehydrate also hashes its buffers'
// bytes in full; a kept key whose full hash differs is counted (must be zero:
// the sampled key took two different inputs as one). Everything is still
// built.
// `1`: a rehydrate whose key is kept, and whose structure's build has been sent
// (the list that built it was submitted), maps the kept structure at its name:
// the same slab range, positions copy and compacted size, no card work. A range
// kept here is never built into again in place (Lease::cached).
//
// Bound: `VICIOUS_RT_STRUCT_CACHE_MB` (default 64) of slab ranges and positions
// copies kept; an entry not used for `VICIOUS_RT_STRUCT_CACHE_SECS` (default 30)
// goes, and the least recently used go past the bound. What it displaces: card
// memory of structures the title no longer has loaded (the slabs are ray
// tracing's card memory, the RayTracing pool; the copies hold tiles of the
// reserved positions' pool). When the pool or a slab cannot be had, the whole
// cache is let go first (`relieve`) and the ask made again.
#include "gpu/rt/rt.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cstring>
#include <mutex>
#include <unordered_map>

#include "gpu/mirror/shared.h"
#include "gpu/rt/bvh.h"

namespace vicious::gpu::rt::cache {

namespace {

constexpr std::string_view CACHE_TARGET = "vicious_gpu::rt::cache";

using Clock = std::chrono::steady_clock;

// The kept bytes' bound (`VICIOUS_RT_STRUCT_CACHE_MB`, default 64).
uint64_t bound() {
    static const uint64_t MB = parse_u64(trimmed(env("VICIOUS_RT_STRUCT_CACHE_MB"))).value_or(64);
    return MB << 20;
}

// An entry's age past which it goes (`VICIOUS_RT_STRUCT_CACHE_SECS`, default
// 30).
std::chrono::seconds age() {
    static const uint64_t SECS = parse_u64(trimmed(env("VICIOUS_RT_STRUCT_CACHE_SECS"))).value_or(30);
    return std::chrono::seconds(SECS);
}

// Two multiply-xorshift lanes over 64-bit words.
struct Hasher {
    static constexpr uint64_t K[2] = {0x9E3779B97F4A7C15ull, 0xC2B2AE3D27D4EB4Full};
    uint64_t lanes[2];

    explicit Hasher(uint64_t seed)
        : lanes{seed ^ 0x243F6A8885A308D3ull, std::rotl(seed, 32) ^ 0x13198A2E03707344ull} {}

    void word(uint64_t w) {
        for (size_t i = 0; i < 2; i++) {
            const uint64_t x = (lanes[i] ^ w) * K[i];
            lanes[i] = x ^ (x >> 31) ^ (x << 17);
        }
    }

    void bytes(std::span<const uint8_t> b) {
        size_t at = 0;
        for (; at + 8 <= b.size(); at += 8) {
            uint64_t w = 0;
            std::memcpy(&w, b.data() + at, 8);
            word(w);
        }
        const size_t rest = b.size() - at;
        if (rest != 0) {
            uint64_t w = 0;
            std::memcpy(&w, b.data() + at, rest);
            word(w ^ (uint64_t(rest) << 56));
        }
        word(uint64_t(b.size()));
    }

    Key finish() const { return Key{{lanes[0], lanes[1]}}; }
};

// Why a rehydrate was not keyed: a top level, built with ALLOW_UPDATE, a
// buffer in memory the GPU owns or in a piece, unreadable.
constexpr size_t W_TOP = 0;
constexpr size_t W_UPDATE = 1;
constexpr size_t W_OWNED = 2;
constexpr size_t W_UNREADABLE = 3;

// The counts since the last line.
constexpr size_t K_KEYED = 0;
constexpr size_t K_UNKEYED = 1;  // + a `W_`
constexpr size_t K_MISSES = 5;
constexpr size_t K_HITS = 6;
constexpr size_t K_HIT_BYTES = 7;
constexpr size_t K_HITS_MOVED = 8;
constexpr size_t K_REUSED = 9;
constexpr size_t K_UNSENT = 10;
constexpr size_t K_KEPT = 11;
constexpr size_t K_EVICTED = 12;
constexpr size_t K_AGED = 13;
constexpr size_t K_RELIEVED = 14;
constexpr size_t K_COMPARED = 15;
constexpr size_t K_MISMATCH = 16;
std::atomic<uint64_t> K[17] = {};

void add(size_t at, uint64_t n) { K[at].fetch_add(n, std::memory_order_relaxed); }

// Whether `len` bytes at `at` are title memory a key can read: not in memory
// the GPU owns or in a piece.
std::optional<size_t> unreadable(uint64_t at, uint64_t len) {
    if (len == 0) return std::nullopt;
    if (mirror::pieces_holds(at, len) || mirror::regions_owned(size_t(at), size_t(len))) return W_OWNED;
    return std::nullopt;
}

// `len` bytes at `at` into `h`: whole when `full` or up to 8 KiB, else sampled
// (the first and last 4 KiB, 32 runs of 256 bytes between), each run with its
// offset.
std::optional<size_t> content(Hasher& h, uint64_t at, uint64_t len, bool full) {
    std::vector<uint8_t> buf;
    const auto take = [&](uint64_t from, uint64_t n) -> bool {
        buf.resize(size_t(n));
        if (!host::read_into(reinterpret_cast<const uint8_t*>(at + from), buf)) return false;
        h.word(from);
        h.bytes(buf);
        return true;
    };
    if (full || len <= (8u << 10)) {
        for (uint64_t from = 0; from < len;) {
            const uint64_t n = std::min<uint64_t>(len - from, 64u << 10);
            if (!take(from, n)) return W_UNREADABLE;
            from += n;
        }
    } else {
        if (!take(0, 4u << 10)) return W_UNREADABLE;
        const uint64_t span = len - (8u << 10);
        for (uint64_t k = 0; k < 32; k++) {
            const uint64_t from = (4u << 10) + (span * k / 32) / 256 * 256;
            if (!take(from, std::min<uint64_t>(256, len - (4u << 10) - from))) return W_UNREADABLE;
        }
        if (!take(len - (4u << 10), 4u << 10)) return W_UNREADABLE;
    }
    h.word(len);
    return std::nullopt;
}

struct KeyedOr {
    std::optional<Keyed> keyed;
    size_t why = W_UNREADABLE;
};

KeyedOr key_of(uint64_t d) {
    const auto no = [](size_t w) { return KeyedOr{std::nullopt, w}; };
    const HeaderOr ho = header(d + 8);
    if (!ho.header) return no(W_UNREADABLE);
    const Header& h = *ho.header;
    if (h.top) return no(W_TOP);
    if (h.flags & 0x1) return no(W_UPDATE);
    const bool full = mode() == VERIFY;
    Hasher k(1);
    Hasher f(2);
    Hasher places(3);
    k.word(uint64_t(h.flags));
    k.word(uint64_t(h.count));
    for (uint64_t i = 0; i < uint64_t(std::min(h.count, MOST_GEOMETRIES)); i++) {
        const uint64_t g = h.descs + i * 56;
        std::optional<std::array<uint64_t, 7>> raw = read<std::array<uint64_t, 7>>(g);
        if (!raw) return no(W_UNREADABLE);
        const DescribedOr dd = describe(g, 0);
        if (!dd.described) return no(W_UNREADABLE);
        const Described& desc = *dd.described;
        (*raw)[1] = (*raw)[1] != 0 ? 1 : 0;
        (*raw)[4] = 0;
        (*raw)[5] = 0;
        for (uint64_t w : *raw) k.word(w);
        places.word(desc.ib);
        places.word(desc.vb);
        if (desc.transform != 0) {
            const std::optional<std::array<uint64_t, 6>> t = read<std::array<uint64_t, 6>>(desc.transform);
            if (!t) return no(W_UNREADABLE);
            for (uint64_t w : *t) k.word(w);
        }
        if (desc.vertices > 0) {
            uint64_t len = uint64_t(desc.vertices - 1) * desc.stride + vertex_bytes(desc.vertex_format);
            uint64_t at = desc.vb;
            if (desc.vertex_format == 16) {
                if (desc.vb < HEADER) return no(W_UNREADABLE);
                at = desc.vb - HEADER;
                len += HEADER;
            }
            if (const auto w = unreadable(at, len)) return no(*w);
            if (const auto w = content(k, at, len, false)) return no(*w);
            if (full)
                if (const auto w = content(f, at, len, true)) return no(*w);
        }
        uint64_t indices = 0;
        switch (desc.index_format) {
            case 0:
                break;
            case 57:
                indices = uint64_t(desc.indices) * 2;
                break;
            case 42:
                indices = uint64_t(desc.indices) * 4;
                break;
            default:
                indices = bvh::packed_indices(desc.ib);
                break;
        }
        if (desc.index_format != 0) {
            if (indices == 0) return no(W_UNREADABLE);
            if (const auto w = unreadable(desc.ib, indices)) return no(*w);
            if (const auto w = content(k, desc.ib, indices, false)) return no(*w);
            if (full)
                if (const auto w = content(f, desc.ib, indices, true)) return no(*w);
        }
    }
    Keyed out;
    out.key = k.finish();
    out.places = places.finish().lanes[0];
    if (full) out.full = f.finish();
    return KeyedOr{std::move(out), 0};
}

// What `1` keeps of a structure: what a hit maps, and whether the list that
// built it was submitted.
struct Kept {
    std::shared_ptr<Lease> lease;
    std::shared_ptr<Range> range;
    std::optional<PostSlot> compacted;
    bool compactable = false;
    std::shared_ptr<std::atomic<bool>> sent;
};

// A key kept: the bytes it stands for, when it was last used, its buffers'
// places, its full hash (`verify`), and in `1` the structure.
struct Entry {
    uint64_t bytes = 0;
    Clock::time_point used;
    uint64_t places = 0;
    std::optional<Key> full;
    std::optional<Kept> kept;
};

struct KeyHash {
    size_t operator()(const Key& k) const { return size_t(k.lanes[0] ^ std::rotl(k.lanes[1], 7)); }
};

struct Cache {
    std::unordered_map<Key, Entry, KeyHash> by_key;
    uint64_t bytes = 0;
};

// (never destroyed: the process's end lets nothing go)
std::mutex& CACHE_LOCK = *new std::mutex();
Cache& CACHE = *new Cache();

// The entries not used for `age()`, taken out.
std::vector<Entry> age_out(Cache& c, Clock::time_point now) {
    std::vector<Entry> gone;
    for (auto e = c.by_key.begin(); e != c.by_key.end();) {
        if (now - e->second.used > age()) {
            c.bytes -= e->second.bytes;
            add(K_AGED, 1);
            gone.push_back(std::move(e->second));
            e = c.by_key.erase(e);
        } else {
            ++e;
        }
    }
    return gone;
}

}  // namespace

uint8_t mode() {
    static const uint8_t MODE = [] {
        const std::string text = trimmed(env("VICIOUS_RT_STRUCT_CACHE"));
        uint8_t m = OFF;
        if (text == "0" || text == "off") {
            m = OFF;
        } else if (text.empty()) {
            m = LIVE;
        } else if (text == "report") {
            m = REPORT;
        } else if (text == "verify") {
            m = VERIFY;
        } else if (text == "1" || text == "on") {
            m = LIVE;
        } else {
            logf(Level::Warn, CACHE_TARGET, "VICIOUS_RT_STRUCT_CACHE={} is not report, verify or 1; off", text);
            m = OFF;
        }
        if (m != OFF)
            logf(Level::Info, CACHE_TARGET,
                 "VICIOUS_RT_STRUCT_CACHE: rehydrated structures kept by their inputs mode={} mb={} secs={} (0: off)",
                 host::debug_str(text.empty() ? std::string("1") : text), bound() >> 20, age().count());
        else
            logf(Level::Info, CACHE_TARGET, "VICIOUS_RT_STRUCT_CACHE=0: rehydrated structures built in full each time");
        return m;
    }();
    return MODE;
}

std::optional<Keyed> key(uint64_t d) {
    KeyedOr made = key_of(d);
    if (made.keyed) {
        add(K_KEYED, 1);
        return std::move(made.keyed);
    }
    add(K_UNKEYED + made.why, 1);
    return std::nullopt;
}

std::optional<Hit> look(const Keyed& keyed) {
    const Clock::time_point now = Clock::now();
    std::optional<Hit> hit;
    std::vector<Entry> gone;
    {
        std::lock_guard lock(CACHE_LOCK);
        Cache& c = CACHE;
        gone = age_out(c, now);
        auto e = c.by_key.find(keyed.key);
        if (e == c.by_key.end()) {
            add(K_MISSES, 1);
        } else {
            Entry& entry = e->second;
            entry.used = now;
            if (entry.places != keyed.places) add(K_HITS_MOVED, 1);
            if (entry.full && keyed.full) {
                add(K_COMPARED, 1);
                if (!(*entry.full == *keyed.full)) add(K_MISMATCH, 1);
            }
            if (entry.kept) {
                const Kept& k = *entry.kept;
                if (k.sent->load(std::memory_order_acquire))
                    hit = Hit{k.lease, k.range, k.compacted, k.compactable};
                else
                    add(K_UNSENT, 1);
            }
            add(K_HITS, 1);
            add(K_HIT_BYTES, entry.bytes);
        }
    }
    gone.clear();
    if (hit) add(K_REUSED, 1);
    return hit;
}

void built(const host::HostList& l, uint64_t dest, Keyed keyed, uint64_t result_bytes) {
    const Clock::time_point now = Clock::now();
    std::optional<Kept> kept;
    if (mode() == LIVE) {
        auto m = map();
        auto e = m->find(dest);
        if (e == m->end() || e->second.top || e->second.updatable) return;
        const Structure& s = e->second;
        if (!s.lease) return;
        s.lease->cached.store(true, std::memory_order_relaxed);
        kept = Kept{s.lease, s.range, s.compacted, s.compactable, std::make_shared<std::atomic<bool>>(false)};
    }
    if (kept) {
        std::shared_ptr<std::atomic<bool>> sent = kept->sent;
        l.defer_host([sent] { sent->store(true, std::memory_order_release); });
    }
    const uint64_t bytes =
        kept ? kept->lease->len + (kept->range ? kept->range->len : 0) : result_bytes;
    std::vector<Entry> gone;
    {
        std::lock_guard lock(CACHE_LOCK);
        Cache& c = CACHE;
        Entry entry{bytes, now, keyed.places, keyed.full, std::move(kept)};
        if (auto e = c.by_key.find(keyed.key); e != c.by_key.end()) {
            c.bytes -= e->second.bytes;
            gone.push_back(std::exchange(e->second, std::move(entry)));
        } else {
            c.by_key.emplace(keyed.key, std::move(entry));
        }
        c.bytes += bytes;
        add(K_KEPT, 1);
        while (c.bytes > bound()) {
            auto oldest = c.by_key.end();
            for (auto e = c.by_key.begin(); e != c.by_key.end(); ++e)
                if (oldest == c.by_key.end() || e->second.used < oldest->second.used) oldest = e;
            if (oldest == c.by_key.end()) break;
            c.bytes -= oldest->second.bytes;
            add(K_EVICTED, 1);
            gone.push_back(std::move(oldest->second));
            c.by_key.erase(oldest);
        }
    }
    gone.clear();
}

bool relieve() {
    if (mode() != LIVE) return false;
    std::vector<Entry> gone;
    {
        std::unique_lock lock(CACHE_LOCK, std::try_to_lock);
        if (!lock.owns_lock()) return false;
        Cache& c = CACHE;
        c.bytes = 0;
        for (auto& [_, e] : c.by_key) gone.push_back(std::move(e));
        c.by_key.clear();
    }
    const bool any = std::any_of(gone.begin(), gone.end(), [](const Entry& e) { return e.kept.has_value(); });
    add(K_RELIEVED, gone.size());
    gone.clear();
    return any;
}

void log(double frames) {
    std::array<uint64_t, 17> k{};
    for (size_t i = 0; i < 17; i++) k[i] = K[i].exchange(0, std::memory_order_relaxed);
    const uint8_t m = mode();
    if (m == OFF) return;
    size_t entries = 0;
    uint64_t bytes = 0;
    {
        std::lock_guard lock(CACHE_LOCK);
        entries = CACHE.by_key.size();
        bytes = CACHE.bytes;
    }
    const auto f = [&](size_t i) { return double(k[i]) / std::max(frames, 1.0); };
    logf(Level::Info, CACHE_TARGET,
         "VICIOUS_RT_STRUCT_CACHE={} per frame: rehydrates keyed {:.2f}, not keyed {:.2f} (top level {:.2f}, with "
         "ALLOW_UPDATE {:.2f}, buffers in GPU-owned memory or pieces {:.2f}, unreadable {:.2f}); key kept (a rebuild "
         "{} reuse) {:.2f}, {:.2f} MB, of them the buffers moved {:.2f}; reused {:.2f}, kept but its build not sent "
         "yet {:.2f}; new {:.2f}; let go: past the bound {:.2f}, aged {:.2f}, for room {:.2f}; kept now {} ({:.1f} MB "
         "of {} MB); full hashes compared {:.2f}; must be 0: same key, other inputs {}",
         m == REPORT ? "report" : m == VERIFY ? "verify" : "1", f(K_KEYED),
         f(K_UNKEYED) + f(K_UNKEYED + 1) + f(K_UNKEYED + 2) + f(K_UNKEYED + 3), f(K_UNKEYED + W_TOP),
         f(K_UNKEYED + W_UPDATE), f(K_UNKEYED + W_OWNED), f(K_UNKEYED + W_UNREADABLE),
         m == LIVE ? "taken as" : "that would", f(K_HITS), f(K_HIT_BYTES) / 1048576.0, f(K_HITS_MOVED), f(K_REUSED),
         f(K_UNSENT), f(K_MISSES), f(K_EVICTED), f(K_AGED), f(K_RELIEVED), entries, double(bytes) / 1048576.0,
         bound() >> 20, f(K_COMPARED), k[K_MISMATCH]);
}

}  // namespace vicious::gpu::rt::cache

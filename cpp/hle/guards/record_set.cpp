// VICIOUS_RECSET_CHECK=1|full|poison[,every=<n>] (off by default; read at
// start): a tripwire on the title's own record containers, the structure an
// earlier crash found broken by the title's own compaction. REPORT ONLY: no
// title value is changed; only `poison` writes (into buffers the title is
// freeing, see below).
//
// Frames are the GPU side's count; job names, a write ring and a one-step
// unwind are not in this layer, so the lines say "unknown" / "not kept" for
// them. Failures in our routines are caught (guard); the return pairing (the
// open-operation stack and the return address taken) is done outside the
// catch, so a caught failure never leaves a return unpaired.
//
// The container (0x30 bytes): +8 base, +0x18 type mask (u64, bit = record
// type), +0x20 id mask (bit = id & 31), +0x24 count, +0x26 used, +0x28 cap,
// +0x2a flags (u16 each). Records fill top-down from base + cap; a record
// header is 0x10 bytes: +8 id, +0xe size (u8), +0xf type (u8; 0 = dead). No
// operation takes a lock.
//
// Hooks (all bytes compared with the known build first; on any difference
// nothing is placed): entries of reserve/grow 0x144da2e30, compact
// 0x145296600, clear (the walker) 0x144dd1b90, destroy 0x144db66c0, release
// 0x144dd1ca0, and with `full` push 0x144da2d90; the return of each
// container operation through the loader's after-call stub; the three buffer
// frees (calls of 0x140018ce0) at 0x144da2ea4 (grow), 0x145296726 (compact),
// 0x144db66d1 (destroy).
//
// Two threads. A table of 512 buckets x 8 words (one cache line a bucket)
// keyed by the container's address holds an owner word (container, thread,
// operation, depth): taken by one compare-and-swap at an operation's entry,
// given back by one exchange at its return (the same thread nesting, push >
// reserve > compact or destroy > clear, adds depth). Another thread's word
// found there counts `recset_two_threads` and the first 16 are logged with
// both threads, both operations, both return addresses and the frame. An
// owner word older than 1 s is taken over and counted `stale` (an operation
// left by an exception), not as two threads.
//
// Consistency walk: from base + cap - used, `count` records, each with size
// >= 0x10, type 0..0x24, inside [base, base + cap), a type 0x1a record 0x30
// bytes, and the sizes summing to `used` (count x 0x10 <= used <= cap).
// Where: entry of compact and clear, the grow free site (old buffer, header
// unchanged), return of compact, return of push (`full`, every n-th push a
// thread makes, default every one); at the return of clear and destroy count
// and used must be 0; at release the record must lie in the clearing
// container's records and a type 0x1e record's pointer at +0x10 must be a
// user address (the crash's instruction 0x144dd1cd7 dereferences it). A
// failure counts `recset_inconsistent`; the first 16 are logged and the first
// 4 blocks [base - 0x40, base + cap + 0x40) are saved to the run folder
// (`recset-<pid>-<n>-<addr>.bin`). A live record whose type or id bit is
// missing from the masks is counted `mask odd` (info).
//
// Poison (`poison`, not in `1`/`full`): at the three free sites the old
// buffer [base, base + cap) is filled with 0xFD before the game frees it, so a
// stale reader reads recognisable bytes (type 0xfd fails the walk at once).
//
// Lines: `recset check:` every 5 s and a summary at exit; the crash report
// prints the last 64 events and the counters (record_set_crash_lines).
#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <mutex>
#include <thread>

#include "hle/guards/guards.h"
#include "hle/threadname.h"

namespace vicious::hle::guards {
namespace {

constexpr std::string_view kTarget = "recset";

// ---- the places (RVAs) and their bytes ----

constexpr size_t PUSH = 0x04da'2d90;
constexpr size_t RESERVE = 0x04da'2e30;
constexpr size_t COMPACT = 0x0529'6600;
constexpr size_t CLEAR = 0x04dd'1b90;
constexpr size_t DESTROY = 0x04db'66c0;
constexpr size_t RELEASE = 0x04dd'1ca0;
constexpr size_t FREE = 0x0001'8ce0;
constexpr size_t GROW_FREE = 0x04da'2ea4;
constexpr size_t COMPACT_FREE = 0x0529'6726;
constexpr size_t DESTROY_FREE = 0x04db'66d1;

constexpr uint8_t kPush[] = {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xec,
                             0x28, 0x41, 0x80, 0xc1, 0x10, 0x89, 0xd7, 0x44};
constexpr uint8_t kReserve[] = {0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83,
                                0xec, 0x20, 0x0f, 0xb7, 0x69, 0x26, 0x0f, 0xb7};
constexpr uint8_t kCompact[] = {0x55, 0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41,
                                0x54, 0x56, 0x57, 0x53, 0x48, 0x83, 0xec, 0x18};
constexpr uint8_t kClear[] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xec, 0x20, 0x48,
                              0x89, 0xce, 0x48, 0x8b, 0x09, 0xe8, 0x7e, 0x00};
constexpr uint8_t kDestroy[] = {0x56, 0x48, 0x83, 0xec, 0x20, 0x48, 0x89, 0xce, 0xe8, 0xc3, 0xb4, 0x01, 0x00};
constexpr uint8_t kRelease[] = {0x56, 0x48, 0x83, 0xec, 0x20, 0x0f, 0xb6, 0x41,
                                0x0f, 0x83, 0xc0, 0xef, 0x83, 0xf8, 0x13, 0x77};
constexpr uint8_t kReleaseDec[] = {0xf0, 0xff, 0x49, 0x10};
constexpr uint8_t kGrowFree[] = {0x49, 0x8b, 0x4e, 0x08, 0xe8, 0x37, 0x5e, 0x27, 0xfb, 0x4c, 0x89,
                                 0xf1, 0x49, 0x89, 0x5e, 0x08, 0x66, 0x41, 0x89, 0x7e, 0x28};
constexpr uint8_t kCompactFree[] = {0x48, 0x8b, 0x45, 0x00, 0x4c, 0x8b, 0x30, 0x48, 0x83, 0xec, 0x20, 0x4c,
                                    0x89, 0xf1, 0xe8, 0xb5, 0x25, 0xd8, 0xfa, 0x48, 0x83, 0xc4, 0x20, 0x48,
                                    0x8b, 0x45, 0xf8, 0x48, 0x89, 0x46, 0x08, 0x66, 0x89, 0x7e, 0x28};
constexpr uint8_t kDestroyFree[] = {0x48, 0x8b, 0x4e, 0x08, 0xe8, 0x0a, 0x26, 0x26,
                                    0xfb, 0x66, 0xc7, 0x46, 0x28, 0x00, 0x00};

// Every byte relied on.
const Check kChecks[] = {
    {PUSH, kPush, "push"},
    {RESERVE, kReserve, "reserve/grow"},
    {COMPACT, kCompact, "compact"},
    {CLEAR, kClear, "clear (walker)"},
    {DESTROY, kDestroy, "destroy"},
    {RELEASE, kRelease, "release"},
    {0x04dd'1cd7, kReleaseDec, "release type 0x1e: lock dec [rcx+0x10]"},
    // mov rcx,[r14+8]; call free; mov rcx,r14; mov [r14+8],rbx; mov [r14+0x28],di
    {GROW_FREE - 4, kGrowFree, "grow free"},
    // mov rax,[rbp]; mov r14,[rax]; sub rsp,0x20; mov rcx,r14; call free; add rsp,0x20; mov rax,[rbp-8]; mov [rsi+8],rax; mov [rsi+0x28],di
    {COMPACT_FREE - 14, kCompactFree, "compact free"},
    // mov rcx,[rsi+8]; call free; mov word [rsi+0x28],0
    {DESTROY_FREE - 4, kDestroyFree, "destroy free"},
};

// ---- operations ----

constexpr uint8_t OP_PUSH = 0, OP_RESERVE = 1, OP_COMPACT = 2, OP_CLEAR = 3, OP_DESTROY = 4, OP_RELEASE = 5,
                  OP_FREE_GROW = 6, OP_FREE_COMPACT = 7, OP_FREE_DESTROY = 8;
constexpr size_t NOPS = 9;
constexpr const char* OP_NAMES[NOPS] = {"push",    "reserve", "compact",    "clear",        "destroy",
                                        "release", "free(grow)", "free(compact)", "free(destroy)"};

const char* op_name(uint8_t op) { return op < NOPS ? OP_NAMES[op] : "?"; }

// ---- mode ----

struct Mode {
    bool full = false, poison = false;
    uint32_t every = 1;
};

std::optional<uint32_t> parse_u32(std::string_view s) {
    if (!s.empty() && s[0] == '+') s.remove_prefix(1);
    if (s.empty()) return std::nullopt;
    uint64_t v = 0;
    for (const char c : s) {
        if (c < '0' || c > '9') return std::nullopt;
        v = v * 10 + uint64_t(c - '0');
        if (v > 0xffff'ffffull) return std::nullopt;
    }
    return uint32_t(v);
}

std::optional<Mode> parse(std::string_view raw) {
    const std::string v = trimmed_copy(raw);
    if (v.empty() || v == "0" || v == "off") return std::nullopt;
    Mode m;
    bool any = false;
    size_t i = 0;
    while (i <= v.size()) {
        size_t j = v.find_first_of(",+ ", i);
        if (j == std::string::npos) j = v.size();
        const std::string part = trimmed_copy(std::string_view(v).substr(i, j - i));
        i = j + 1;
        if (part.empty()) continue;
        if (part.rfind("every=", 0) == 0) {
            m.every = std::max<uint32_t>(parse_u32(std::string_view(part).substr(6)).value_or(1), 1);
            continue;
        }
        if (part == "1" || part == "on") any = true;
        else if (part == "full") m.full = any = true;
        else if (part == "poison") m.poison = any = true;
    }
    if (!any) return std::nullopt;
    return m;
}

std::atomic<bool> placed{false}, full_mode{false}, poison_mode{false};
std::atomic<uint32_t> every_n{1};
std::atomic<uint64_t> base_at{0}, size_of_image{0}, stub_at{0};
std::atomic<uint64_t> tsc_rate{3000};

// ---- rare counters ----

std::atomic<uint64_t> two_threads_n{0}, inconsistent_n{0}, mask_odd{0}, stale{0}, untracked{0}, unaligned{0},
    unpaired{0}, free_unmatched{0}, poisoned{0}, poison_bytes{0}, release_other{0}, thread_overflow{0}, distinct{0};
// Two-thread pairs: [this thread's op][the owner's op].
std::atomic<uint32_t> pairs[NOPS][NOPS];
constexpr uint64_t TOLD_MOST = 16;
constexpr size_t SAVES_MOST = 4;
std::mutex saves_lock;
std::vector<std::pair<std::string, std::vector<uint8_t>>> saves;
std::atomic<size_t> saved{0};

// Containers seen: a 2^20-bit map of hashed addresses (approximate).
std::atomic<uint64_t> seen_map[1 << 14];

uint64_t hash(uint64_t c) { return (c >> 3) * 0x9E37'79B9'7F4A'7C15ull; }

void seen(uint64_t c) {
    const uint64_t bit = hash(c) >> 44;
    const size_t w = size_t(bit >> 6);
    const uint64_t b = 1ull << (bit & 63);
    if ((seen_map[w].load(std::memory_order_relaxed) & b) == 0 &&
        (seen_map[w].fetch_or(b, std::memory_order_relaxed) & b) == 0)
        distinct.fetch_add(1, std::memory_order_relaxed);
}

std::string ex(uint64_t a) { return guards::ex(a, base_at.load(std::memory_order_relaxed), size_of_image.load(std::memory_order_relaxed)); }

// ---- per-thread records (written by their thread only) ----

constexpr size_t EVENTS = 64;
constexpr size_t MAX_THREADS = 4096;

struct ThreadRec {
    uint32_t tid = 0;
    uint16_t idx = 0;
    std::atomic<uint64_t> pos{0};
    // (tsc, container, op | exit << 5 | frame << 8)
    std::atomic<uint64_t> ev[EVENTS][3] = {};
    std::atomic<uint64_t> calls[NOPS] = {};
    std::atomic<uint64_t> ticks{0}, walks{0}, pushes{0};
};

std::atomic<ThreadRec*> threads[MAX_THREADS];
std::atomic<size_t> next_idx{0};

void bump(std::atomic<uint64_t>& a, uint64_t n) { a.store(a.load(std::memory_order_relaxed) + n, std::memory_order_relaxed); }

enum class TrackKind : uint8_t { None, Owned, Nested };
struct Track {
    TrackKind kind = TrackKind::None;
    size_t at = 0;
};

struct Frame {
    uint64_t ret;
    uint8_t op;
    uint64_t c;
    Track track;
};

// This thread's open operations; gone (and `tls_gone` set) during the
// thread's end.
struct Tls {
    ThreadRec* me = nullptr;
    std::vector<Frame> open;
    ~Tls();
};
thread_local bool tls_gone = false;
thread_local Tls tls;
Tls::~Tls() { tls_gone = true; }

// This thread's thread-locals are there (not during the thread's end).
bool tls_ok() { return !tls_gone; }

ThreadRec& me() {
    if (tls.me) return *tls.me;
    const size_t i = next_idx.fetch_add(1, std::memory_order_relaxed);
    size_t idx = i;
    if (i >= MAX_THREADS - 1) {
        thread_overflow.fetch_add(1, std::memory_order_relaxed);
        idx = MAX_THREADS - 1;
    }
    // Leaked, never freed.
    auto* rec = new ThreadRec;
    rec->tid = GetCurrentThreadId();
    rec->idx = uint16_t(idx);
    if (i < MAX_THREADS - 1) threads[idx].store(rec, std::memory_order_relaxed);
    tls.me = rec;
    return *rec;
}

void event(ThreadRec& rec, uint8_t op, bool exit, uint64_t c) {
    const uint64_t p = rec.pos.load(std::memory_order_relaxed);
    auto& e = rec.ev[p % EVENTS];
    e[0].store(tsc(), std::memory_order_relaxed);
    e[1].store(c, std::memory_order_relaxed);
    e[2].store(uint64_t(op) | uint64_t(exit) << 5 | (frames_begun() & 0xff'ffff'ffffull) << 8, std::memory_order_relaxed);
    rec.pos.store(p + 1, std::memory_order_relaxed);
}

// ---- owner words ----

constexpr uint64_t KEY_BITS = (1ull << 44) - 1;
constexpr uint64_t DEPTH_ONE = 1ull << 60;
constexpr size_t BUCKETS = 512;

struct alignas(64) Bucket {
    std::atomic<uint64_t> w[8];
};

struct alignas(64) Side {
    std::atomic<uint64_t> ret{0}, ret_slot{0}, job{0}, tsc{0}, frame{0};
    // The rest of the cache line, so each record owns a whole one.
    uint8_t pad[64 - 5 * sizeof(std::atomic<uint64_t>)] = {};
};
static_assert(sizeof(Side) == 64);

Bucket table[BUCKETS];
Side side[BUCKETS * 8];

uint64_t key_of(uint64_t v) { return v & KEY_BITS; }
uint16_t thread_of(uint64_t v) { return uint16_t((v >> 44) & 0xfff); }
uint8_t op_of(uint64_t v) { return uint8_t((v >> 56) & 0xf); }
uint64_t depth_of(uint64_t v) { return v >> 60; }

// The job this thread runs: not known in this layer (0).
uint64_t job_fn() { return 0; }

void write_side(size_t i, uint64_t ret, uint64_t ret_slot) {
    Side& s = side[i];
    s.ret.store(ret, std::memory_order_relaxed);
    s.ret_slot.store(ret_slot, std::memory_order_relaxed);
    s.job.store(job_fn(), std::memory_order_relaxed);
    s.tsc.store(tsc(), std::memory_order_relaxed);
    s.frame.store(frames_begun(), std::memory_order_relaxed);
}

void two_threads(ThreadRec& rec, uint64_t c, uint8_t op, uint64_t ret, uint64_t other, size_t side_at);

// ---- the container ----

struct Head {
    uint64_t base = 0, tmask = 0;
    uint32_t imask = 0;
    uint16_t count = 0, used = 0, cap = 0, flags = 0;
};

Head head_from(const uint8_t* b) {
    Head h;
    std::memcpy(&h.base, b + 8, 8);
    std::memcpy(&h.tmask, b + 0x18, 8);
    std::memcpy(&h.imask, b + 0x20, 4);
    std::memcpy(&h.count, b + 0x24, 2);
    std::memcpy(&h.used, b + 0x26, 2);
    std::memcpy(&h.cap, b + 0x28, 2);
    std::memcpy(&h.flags, b + 0x2a, 2);
    return h;
}

// `c` is a container the game is operating on (mapped).
Head head(uint64_t c) {
    uint8_t b[0x30];
    const volatile uint8_t* p = reinterpret_cast<const volatile uint8_t*>(c);
    for (size_t i = 0; i < sizeof b; ++i) b[i] = p[i];
    return head_from(b);
}

std::string head_text(const Head& h) {
    return "base " + hex(h.base) + " type mask " + hex(h.tmask) + " id mask " + hex(h.imask) + " count " +
           std::to_string(h.count) + " used " + hex(h.used) + " (" + std::to_string(h.used) + ") cap " + hex(h.cap) +
           " flags " + hex(h.flags);
}

enum class BadKind { UsedOverCap, CountOverUsed, BadBase, PastTop, Small, TypeRange, Size1a, Sum, Newest, Left, ReleaseOutside, ReleasePtr };
struct Bad {
    BadKind kind;
    uint64_t value = 0;
};

std::string bad_text(const Bad& b, const Head& h) {
    switch (b.kind) {
    case BadKind::UsedOverCap: return "used > cap";
    case BadKind::CountOverUsed: return "count x 0x10 > used";
    case BadKind::BadBase: return "base not a user address with cap != 0";
    case BadKind::PastTop: return "a record runs past base + cap";
    case BadKind::Small: return "record size " + hex(b.value) + " < 0x10";
    case BadKind::TypeRange: return "record type " + hex(b.value) + " > 0x24";
    case BadKind::Size1a: return "type 0x1a record of size " + hex(b.value) + ", not 0x30";
    case BadKind::Sum:
        return "record sizes sum to " + hex(b.value) + " (" + std::to_string(b.value) + "), used " + hex(h.used) + " (" +
               std::to_string(h.used) + ")";
    case BadKind::Newest:
        return "push returned record " + hex(b.value) + ", newest is base + cap - used = " +
               hex(h.base + uint64_t(h.cap) - uint64_t(h.used));
    case BadKind::Left: return "count / used not 0 after the operation";
    case BadKind::ReleaseOutside: return "release of a record outside the clearing container's records";
    case BadKind::ReleasePtr:
        return "type 0x1e record's pointer at +0x10 is " + hex(b.value) +
               ", not a user address (the crash's dereference)";
    }
    return "?";
}

struct Fail {
    Bad bad;
    uint32_t index;
    uint64_t at;
};

struct Walked {
    std::optional<Fail> fail;
    std::optional<std::pair<uint32_t, uint64_t>> odd;
};

Walked failed(BadKind k, uint64_t v, uint32_t index, uint64_t at) { return {Fail{Bad{k, v}, index, at}, std::nullopt}; }

// The walk over `h`'s records, each read by `rd` (16 bytes at an address
// inside [base, base + cap)). The first failure, and the first live record
// whose type or id bit is missing from the masks.
Walked record_set_walk(const Head& h, const std::function<std::array<uint8_t, 16>(uint64_t)>& rd) {
    if (h.cap == 0) {
        if (h.count == 0 && h.used == 0) return {};
        return failed(BadKind::UsedOverCap, 0, 0, h.base);
    }
    if (h.base < (1ull << 16) || h.base >= (1ull << 47)) return failed(BadKind::BadBase, 0, 0, h.base);
    if (h.used > h.cap) return failed(BadKind::UsedOverCap, 0, 0, h.base);
    if (uint32_t(h.count) * 0x10 > uint32_t(h.used)) return failed(BadKind::CountOverUsed, 0, 0, h.base);
    const uint64_t end = h.base + h.cap;
    const uint64_t start = end - h.used;
    uint64_t pos = start;
    std::optional<std::pair<uint32_t, uint64_t>> odd;
    for (uint32_t i = 0; i < h.count; ++i) {
        if (pos + 0x10 > end) return failed(BadKind::PastTop, 0, i, pos);
        const auto r = rd(pos);
        const uint8_t size = r[0xe], ty = r[0xf];
        if (size < 0x10) return failed(BadKind::Small, size, i, pos);
        if (ty > 0x24) return failed(BadKind::TypeRange, ty, i, pos);
        if (ty == 0x1a && size != 0x30) return failed(BadKind::Size1a, size, i, pos);
        if (pos + size > end) return failed(BadKind::PastTop, 0, i, pos);
        uint32_t id;
        std::memcpy(&id, r.data() + 8, 4);
        if (!odd && ty != 0 && ((h.tmask & (1ull << ty)) == 0 || (h.imask & (1u << (id & 31))) == 0)) odd = std::pair{i, pos};
        pos += size;
    }
    if (pos != end) return {Fail{Bad{BadKind::Sum, pos - start}, uint32_t(h.count), pos}, odd};
    return {std::nullopt, odd};
}

void inconsistent(ThreadRec& rec, uint64_t c, uint8_t op, bool exit, const Head& h, const Fail& f) {
    const uint64_t n = inconsistent_n.fetch_add(1, std::memory_order_relaxed) + 1;
    if (n > TOLD_MOST) return;
    uint8_t owner[0x18];
    std::string owner_text;
    if (safe_read(c - 0x18, owner, sizeof owner)) {
        uint64_t vt;
        uint32_t cnt;
        std::memcpy(&vt, owner, 8);
        std::memcpy(&cnt, owner + 0x10, 4);
        owner_text = "owner (if a member at +0x18) vtable " + ex(vt) + " count " + std::to_string(cnt);
    } else {
        owner_text = "owner unreadable";
    }
    const uint64_t around = (f.at > 32 ? f.at - 32 : 0) & ~uint64_t(15);
    uint8_t bytes[64];
    const std::string bytes_text =
        safe_read(around, bytes, sizeof bytes) ? hex(around) + ": " + hex_bytes(bytes, sizeof bytes) : hex(around) + ": unreadable";
    const uint64_t lo = h.base > 0x40 ? h.base - 0x40 : 0, hi = h.base + h.cap + 0x40;
    std::string saved_text;
    if (h.cap != 0 && saved.fetch_add(1, std::memory_order_relaxed) < SAVES_MOST) {
        std::vector<uint8_t> block(size_t(hi - lo));
        if (safe_read(lo, block.data(), block.size())) {
            char name[96];
            std::snprintf(name, sizeof name, "recset-%lu-%llu-%llx.bin", GetCurrentProcessId(), (unsigned long long)n,
                          (unsigned long long)lo);
            saved_text = "; block " + hex(lo) + ".." + hex(hi) + " saved as " + name + " (by the line thread)";
            std::lock_guard g(saves_lock);
            saves.emplace_back(name, std::move(block));
        }
    }
    const uint64_t job = job_fn();
    const std::string text = "recset check: INCONSISTENT " + std::to_string(n) + " at the " +
                             (exit ? "return of" : "entry of") + " " + op_name(op) + ": container " + hex(c) +
                             " thread " + std::to_string(rec.tid) + " frame " + std::to_string(frames_begun()) +
                             " tsc " + std::to_string(tsc()) + ": " + bad_text(f.bad, h) + " at record " +
                             std::to_string(f.index) + " " + hex(f.at) + "; " + head_text(h) + "; " + owner_text +
                             "; bytes " + bytes_text + "; job fn " + (job == 0 ? std::string("unknown") : ex(job)) +
                             saved_text;
    say(Level::Warn, kTarget, text);
}

void two_threads(ThreadRec& rec, uint64_t c, uint8_t op, uint64_t ret, uint64_t other, size_t side_at) {
    const uint64_t n = two_threads_n.fetch_add(1, std::memory_order_relaxed) + 1;
    const uint8_t oop = op_of(other);
    if (op < NOPS && oop < NOPS) pairs[op][oop].fetch_add(1, std::memory_order_relaxed);
    if (n > TOLD_MOST) return;
    const Side& s = side[side_at];
    const std::atomic<uint64_t>& word = table[side_at / 8].w[side_at % 8];
    const uint64_t oret = s.ret.load(std::memory_order_relaxed), ojob = s.job.load(std::memory_order_relaxed),
                   otsc = s.tsc.load(std::memory_order_relaxed), oframe = s.frame.load(std::memory_order_relaxed);
    // One unwind step up is not in this layer: "unknown" for both.
    const char* ret2 = "unknown";
    const char* oret2 = word.load(std::memory_order_acquire) == other ? "unknown" : "(left meanwhile)";
    uint32_t otid = 0;
    if (thread_of(other) < MAX_THREADS)
        if (const ThreadRec* p = threads[thread_of(other)].load(std::memory_order_relaxed)) otid = p->tid;
    const Head h = head(c);
    const uint64_t job = job_fn();
    const std::string text =
        "recset check: TWO THREADS " + std::to_string(n) + " in container " + hex(c) + " at frame " +
        std::to_string(frames_begun()) + ": thread " + std::to_string(rec.tid) + " entering " + op_name(op) +
        " (returns to " + ex(ret) + ", then " + ret2 + "; job fn " + (job == 0 ? std::string("unknown") : ex(job)) +
        ") while thread " + std::to_string(otid) + " is inside " + op_name(oop) + " since " +
        fixed(double(tsc() - otsc) / double(std::max<uint64_t>(tsc_rate.load(std::memory_order_relaxed), 1)), 1) +
        " us, frame " + std::to_string(oframe) + " (returns to " + ex(oret) + ", then " + oret2 + "; job fn " +
        (ojob == 0 ? std::string("unknown") : ex(ojob)) + "); header " + head_text(h);
    say(Level::Warn, kTarget, text);
}

uint64_t pack(uint64_t c, uint16_t idx, uint8_t op) {
    return ((c >> 3) & KEY_BITS) | (uint64_t(idx) & 0xfff) << 44 | (uint64_t(op) & 0xf) << 56 | DEPTH_ONE;
}

// An operation `op` on container `c` begins on this thread.
Track enter(ThreadRec& rec, uint64_t c, uint8_t op, uint64_t ret, uint64_t ret_slot) {
    if (c == 0 || (c & 7) != 0 || c >= (1ull << 47)) {
        unaligned.fetch_add(1, std::memory_order_relaxed);
        return {};
    }
    const size_t b = size_t(hash(c) >> 55);
    const uint64_t k = (c >> 3) & KEY_BITS;
    auto& bucket = table[b].w;
    for (size_t i = 0; i < 8; ++i) {
        const uint64_t v = bucket[i].load(std::memory_order_acquire);
        if (v != 0 && key_of(v) == k) {
            if (thread_of(v) == rec.idx) {
                if (depth_of(v) < 15) {
                    bucket[i].fetch_add(DEPTH_ONE, std::memory_order_relaxed);
                    return {TrackKind::Nested, b * 8 + i};
                }
                return {};
            }
            const uint64_t age = tsc() - side[b * 8 + i].tsc.load(std::memory_order_relaxed);
            if (age > tsc_rate.load(std::memory_order_relaxed) * 1'000'000) {
                uint64_t expected = v;
                if (bucket[i].compare_exchange_strong(expected, pack(c, rec.idx, op), std::memory_order_acq_rel,
                                                      std::memory_order_relaxed)) {
                    stale.fetch_add(1, std::memory_order_relaxed);
                    write_side(b * 8 + i, ret, ret_slot);
                    return {TrackKind::Owned, b * 8 + i};
                }
                return {};
            }
            two_threads(rec, c, op, ret, v, b * 8 + i);
            return {};
        }
    }
    const uint64_t mine = pack(c, rec.idx, op);
    for (size_t i = 0; i < 8; ++i) {
        uint64_t zero = 0;
        if (bucket[i].compare_exchange_strong(zero, mine, std::memory_order_acq_rel, std::memory_order_relaxed)) {
            write_side(b * 8 + i, ret, ret_slot);
            // Another thread that claimed another word of the bucket for the
            // same container at the same moment.
            for (size_t j = 0; j < 8; ++j) {
                const uint64_t v = bucket[j].load(std::memory_order_acquire);
                if (j != i && v != 0 && key_of(v) == k && thread_of(v) != rec.idx) {
                    two_threads(rec, c, op, ret, v, b * 8 + j);
                    break;
                }
            }
            return {TrackKind::Owned, b * 8 + i};
        }
    }
    untracked.fetch_add(1, std::memory_order_relaxed);
    return {};
}

void leave(const Track& t) {
    switch (t.kind) {
    case TrackKind::None: break;
    case TrackKind::Nested: table[t.at / 8].w[t.at % 8].fetch_sub(DEPTH_ONE, std::memory_order_relaxed); break;
    case TrackKind::Owned: table[t.at / 8].w[t.at % 8].exchange(0, std::memory_order_acq_rel); break;
    }
}

std::array<uint8_t, 16> read16(uint64_t at) {
    std::array<uint8_t, 16> r;
    const volatile uint8_t* p = reinterpret_cast<const volatile uint8_t*>(at);
    for (size_t i = 0; i < 16; ++i) r[i] = p[i];
    return r;
}

// The walk at a check point; a failure counted and (the first 16) told.
void check(ThreadRec& rec, uint64_t c, uint8_t op, bool exit, std::optional<uint64_t> newest) {
    bump(rec.walks, 1);
    const Head h = head(c);
    Walked w;
    if (newest && h.cap != 0 && *newest != h.base + h.cap - h.used)
        w.fail = Fail{Bad{BadKind::Newest, *newest}, 0, *newest};
    else
        // Reads only inside [base, base + cap) of a buffer the game holds for
        // this container (base / cap checked first).
        w = record_set_walk(h, read16);
    if (w.odd && mask_odd.fetch_add(1, std::memory_order_relaxed) < 4) {
        uint8_t b[16] = {};
        safe_read(w.odd->second, b, sizeof b);
        log(Level::Info, kTarget,
            "recset check: (info) container " + hex(c) + " at " + (exit ? "return of" : "entry of") + " " +
                op_name(op) + ": live record " + std::to_string(w.odd->first) + " at " + hex(w.odd->second) +
                " has a type or id bit missing from the masks (" + head_text(h) + "): " + hex_bytes(b, sizeof b));
    }
    if (w.fail) inconsistent(rec, c, op, exit, h, *w.fail);
}

// ---- the routines ----

// `regs` is the thunk's saved registers at the entry of operation `op`.
void entered(Regs* r, uint8_t op) {
    if (!tls_ok()) return;  // a thread ending: the return is not taken
    const uint64_t t0 = tsc();
    const uint64_t c = r->rcx, ret = r->ret;
    const uint64_t ret_slot = uint64_t(&r->ret);
    // Our checks (a failure in them: no owner word, no check; the return is
    // still taken below, so the pairing holds).
    const Track track = guard<Track>("recset check: entry of an operation", [&] {
        ThreadRec& rec = me();
        bump(rec.calls[op], 1);
        seen(c);
        const Track t = enter(rec, c, op, ret, ret_slot);
        event(rec, op, false, c);
        if (op == OP_COMPACT || op == OP_CLEAR) check(rec, c, op, false, std::nullopt);
        bump(rec.ticks, tsc() - t0);
        return t;
    });
    // The pairing, outside the catch: the return is taken only once its
    // frame is on this thread's stack of open operations.
    bool pushed = false;
    try {
        tls.open.push_back(Frame{ret, op, c, track});
        pushed = true;
    } catch (...) {
    }
    if (pushed) r->ret = stub_at.load(std::memory_order_relaxed);
    else leave(track);
}

void e_push(Regs* r) { entered(r, OP_PUSH); }
void e_reserve(Regs* r) { entered(r, OP_RESERVE); }
void e_compact(Regs* r) { entered(r, OP_COMPACT); }
void e_clear(Regs* r) { entered(r, OP_CLEAR); }
void e_destroy(Regs* r) { entered(r, OP_DESTROY); }

// A container operation returned (to the stub): the return address back, the
// return's check, the owner word given back.
void left(uint64_t rax, uint64_t* slot) {
    const uint64_t t0 = tsc();
    if (tls_gone || tls.open.empty()) {
        // Never expected (every entry pushed one): nowhere to go back to.
        unpaired.fetch_add(1, std::memory_order_relaxed);
        const std::string text =
            "recset check: a return reached the stub with no open operation on this thread (unpaired returns 1); ending the process";
        std::fprintf(stderr, "%s\n", text.c_str());
        log(Level::Error, kTarget, text);
        std::abort();
    }
    const Frame f = tls.open.back();
    tls.open.pop_back();
    *slot = f.ret;
    // The owner word is given back whatever the checks do.
    guard("recset check: return of an operation", [&] {
        ThreadRec& rec = me();
        event(rec, f.op, true, f.c);
        switch (f.op) {
        case OP_COMPACT: check(rec, f.c, f.op, true, std::nullopt); break;
        case OP_PUSH: {
            const uint64_t n = rec.pushes.load(std::memory_order_relaxed) + 1;
            rec.pushes.store(n, std::memory_order_relaxed);
            if (n % std::max<uint32_t>(every_n.load(std::memory_order_relaxed), 1) == 0) check(rec, f.c, f.op, true, rax);
            break;
        }
        case OP_CLEAR:
        case OP_DESTROY: {
            // The container this thread just cleared (destroy keeps the object).
            const Head h = head(f.c);
            if (h.count != 0 || h.used != 0) inconsistent(rec, f.c, f.op, true, h, Fail{Bad{BadKind::Left}, 0, h.base});
            break;
        }
        default: break;
        }
        bump(rec.ticks, tsc() - t0);
    });
    leave(f.track);
}

void released(uint64_t rcd) {
    if (!tls_ok()) return;
    const uint64_t t0 = tsc();
    ThreadRec& rec = me();
    bump(rec.calls[OP_RELEASE], 1);
    if (!tls.open.empty() && tls.open.back().op == OP_CLEAR) {
        const uint64_t c = tls.open.back().c;
        const Head h = head(c);
        const uint64_t end = h.base + h.cap, start = end - h.used;
        if (h.cap == 0 || rcd < start || rcd + 0x10 > end) {
            inconsistent(rec, c, OP_RELEASE, false, h, Fail{Bad{BadKind::ReleaseOutside}, 0, rcd});
        } else {
            // Inside the clearing container's records.
            const auto r = read16(rcd);
            if (r[0xf] == 0x1e && rcd + 0x18 <= end) {
                uint64_t p;
                std::memcpy(&p, reinterpret_cast<const void*>(rcd + 0x10), 8);
                if (p < (1ull << 16) || p >= (1ull << 47))
                    inconsistent(rec, c, OP_RELEASE, false, h, Fail{Bad{BadKind::ReleasePtr, p}, 0, rcd});
            }
        }
    } else {
        release_other.fetch_add(1, std::memory_order_relaxed);
    }
    bump(rec.ticks, tsc() - t0);
}

// Entry of release 0x144dd1ca0 (rcx = record).
void e_release(Regs* r) {
    const uint64_t rcd = r->rcx;
    guard("recset check: release entry", [&] { released(rcd); });
}

// Before a buffer free (rcx = old base): the operation it belongs to must be
// this thread's innermost one, its header still naming that buffer.
void free_site(Regs* r, uint8_t kind, uint8_t want) {
    if (!tls_ok()) return;
    const uint64_t t0 = tsc();
    const uint64_t old = r->rcx;
    ThreadRec& rec = me();
    bump(rec.calls[kind], 1);
    if (tls.open.empty() || tls.open.back().op != want) {
        free_unmatched.fetch_add(1, std::memory_order_relaxed);
        bump(rec.ticks, tsc() - t0);
        return;
    }
    const uint64_t c = tls.open.back().c;
    const Head h = head(c);
    if (h.base != old || h.cap == 0) {
        free_unmatched.fetch_add(1, std::memory_order_relaxed);
        bump(rec.ticks, tsc() - t0);
        return;
    }
    event(rec, kind, false, c);
    if (kind == OP_FREE_GROW) check(rec, c, kind, false, std::nullopt);
    if (poison_mode.load(std::memory_order_relaxed)) {
        // The buffer the game frees right after this, [base, base + cap) as
        // its header says; nothing reads it after the free.
        std::memset(reinterpret_cast<void*>(old), 0xFD, h.cap);
        poisoned.fetch_add(1, std::memory_order_relaxed);
        poison_bytes.fetch_add(h.cap, std::memory_order_relaxed);
    }
    bump(rec.ticks, tsc() - t0);
}

void f_grow(Regs* r) { guard("recset check: grow free", [&] { free_site(r, OP_FREE_GROW, OP_RESERVE); }); }
void f_compact(Regs* r) { guard("recset check: compact free", [&] { free_site(r, OP_FREE_COMPACT, OP_COMPACT); }); }
void f_destroy(Regs* r) { guard("recset check: destroy free", [&] { free_site(r, OP_FREE_DESTROY, OP_DESTROY); }); }

// ---- lines ----

struct Sums {
    uint64_t calls[NOPS] = {};
    uint64_t ticks = 0, walks = 0;
};

Sums sums() {
    Sums s;
    const size_t n = std::min(next_idx.load(std::memory_order_relaxed), MAX_THREADS);
    for (size_t i = 0; i < n; ++i) {
        const ThreadRec* r = threads[i].load(std::memory_order_relaxed);
        if (!r) continue;
        for (size_t k = 0; k < NOPS; ++k) s.calls[k] += r->calls[k].load(std::memory_order_relaxed);
        s.ticks += r->ticks.load(std::memory_order_relaxed);
        s.walks += r->walks.load(std::memory_order_relaxed);
    }
    return s;
}

std::string pairs_text() {
    std::string out;
    for (size_t a = 0; a < NOPS; ++a)
        for (size_t b = 0; b < NOPS; ++b) {
            const uint32_t n = pairs[a][b].load(std::memory_order_relaxed);
            if (n == 0) continue;
            if (!out.empty()) out += ", ";
            out += std::string(OP_NAMES[a]) + "/" + OP_NAMES[b] + " " + std::to_string(n);
        }
    return out.empty() ? "-" : out;
}

std::string n_of(const std::atomic<uint64_t>& a) { return std::to_string(a.load(std::memory_order_relaxed)); }

std::string text(const Sums& d, double secs, uint64_t frames) {
    const double s = std::max(secs, 1e-3);
    const auto per_s = [&](uint64_t n) { return fixed(double(n) / s, 0); };
    uint64_t ops = 0;
    for (size_t k = 0; k < 5; ++k) ops += d.calls[k];
    const double tpu = double(std::max<uint64_t>(tsc_rate.load(std::memory_order_relaxed), 1));
    const double hook_ms = double(d.ticks) / tpu / 1e3;
    const double thunk_ms = double(ops + d.calls[OP_RELEASE] + d.calls[6] + d.calls[7] + d.calls[8]) * 0.03 / 1e3;
    const double f = double(std::max<uint64_t>(frames, 1));
    const double per_frame = (hook_ms + thunk_ms) / f;
    return "MUST BE 0: recset_two_threads " + n_of(two_threads_n) + " (this/owner: " + pairs_text() +
           "), recset_inconsistent " + n_of(inconsistent_n) + " | containers seen " + n_of(distinct) + " | ops/s push " +
           per_s(d.calls[OP_PUSH]) + (full_mode.load(std::memory_order_relaxed) ? "" : " (not hooked: full)") +
           " reserve " + per_s(d.calls[OP_RESERVE]) + " compact " + per_s(d.calls[OP_COMPACT]) + " clear " +
           per_s(d.calls[OP_CLEAR]) + " destroy " + per_s(d.calls[OP_DESTROY]) + " release " +
           per_s(d.calls[OP_RELEASE]) + ", frees/s grow " + per_s(d.calls[OP_FREE_GROW]) + " compact " +
           per_s(d.calls[OP_FREE_COMPACT]) + " destroy " + per_s(d.calls[OP_FREE_DESTROY]) + ", walks/s " +
           per_s(d.walks) + " | poisoned " + n_of(poisoned) + " (" +
           fixed(double(poison_bytes.load(std::memory_order_relaxed)) / 1e6, 1) + " MB) | info: mask odd " +
           n_of(mask_odd) + ", stale owners " + n_of(stale) + ", untracked " + n_of(untracked) + ", odd addresses " +
           n_of(unaligned) + ", frees not matched " + n_of(free_unmatched) + ", releases outside a clear " +
           n_of(release_other) + ", threads over table " + n_of(thread_overflow) + ", unpaired returns " +
           n_of(unpaired) + " | cost: hooks " + fixed(hook_ms / s, 3) + " ms/s measured + thunks " +
           fixed(thunk_ms / s, 3) + " ms/s (estimate 0.03 us a call) = " + fixed(per_frame, 4) + " ms a frame over " +
           std::to_string(frames) + " frames (bound 0.1: " + (per_frame < 0.1 ? "under" : "OVER") + ")";
}

std::optional<std::filesystem::path> env_path(const wchar_t* name) {
    const DWORD need = GetEnvironmentVariableW(name, nullptr, 0);
    if (need <= 1) return std::nullopt;
    std::wstring v(need, L'\0');
    const DWORD got = GetEnvironmentVariableW(name, v.data(), need);
    if (got == 0 || got >= need) return std::nullopt;
    v.resize(got);
    return std::filesystem::path(v);
}

std::optional<std::filesystem::path> parent_of(std::optional<std::filesystem::path> p) {
    if (!p || !p->has_parent_path()) return std::nullopt;
    return p->parent_path();
}

std::filesystem::path crash_dir() {
    if (auto p = env_path(L"VICIOUS_CRASH_DIR")) return *p;
    if (auto p = parent_of(env_path(L"VICIOUS_EXIT_WHEN"))) return *p;
    if (auto p = parent_of(env_path(L"VICIOUS_BENCH_CSV"))) return *p;
    std::error_code e;
    auto cwd = std::filesystem::current_path(e);
    return e ? std::filesystem::path() : cwd;
}

void write_saves() {
    std::vector<std::pair<std::string, std::vector<uint8_t>>> taken;
    {
        std::lock_guard g(saves_lock);
        taken.swap(saves);
    }
    for (const auto& [name, bytes] : taken) {
        const std::filesystem::path path = crash_dir() / utf16(name);
        const HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        DWORD wrote = 0;
        DWORD err = 0;
        if (h == INVALID_HANDLE_VALUE) {
            err = GetLastError();
        } else {
            if (!WriteFile(h, bytes.data(), DWORD(bytes.size()), &wrote, nullptr) || wrote != bytes.size())
                err = GetLastError();
            CloseHandle(h);
        }
        if (err == 0)
            log(Level::Warn, kTarget, "recset check: saved " + utf8(path.native()) + " (" + std::to_string(bytes.size()) + " bytes)");
        else
            log(Level::Warn, kTarget, "recset check: " + name + " not saved error=" + os_error_text(err));
    }
}

std::mutex start_lock;
std::optional<std::pair<std::chrono::steady_clock::time_point, uint64_t>> start;

void line_loop() {
    vicious::hle::thread_name("vicious-recset", 14);
    {
        std::lock_guard g(start_lock);
        start = std::pair{std::chrono::steady_clock::now(), frames_begun()};
    }
    Sums last = sums();
    auto t = std::chrono::steady_clock::now();
    uint64_t f0 = frames_begun();
    while (true) {
        std::this_thread::sleep_for(std::chrono::seconds(5));
        write_saves();
        const Sums now = sums();
        Sums d;
        uint64_t any = 0;
        for (size_t k = 0; k < NOPS; ++k) {
            d.calls[k] = now.calls[k] - last.calls[k];
            any += d.calls[k];
        }
        d.ticks = now.ticks - last.ticks;
        d.walks = now.walks - last.walks;
        last = now;
        const uint64_t f1 = frames_begun();
        const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count();
        t = std::chrono::steady_clock::now();
        const uint64_t frames = f1 > f0 ? f1 - f0 : 0;
        f0 = f1;
        if (any == 0 && frames == 0) continue;
        log(Level::Info, kTarget, "recset check: " + fixed(secs, 1) + " s: " + text(d, secs, frames));
    }
}

}  // namespace

// Places the hooks if VICIOUS_RECSET_CHECK is set; nothing otherwise. Only
// for the build the base's hook tables know, and only if every byte relied on
// is as expected. Installed after every other hook of the title's code and
// after record_guard_install. `base` is the mapped title image of `size`
// bytes and no title thread runs yet.
void record_set_install(uintptr_t base, size_t size, bool known_build) {
    const auto mode = parse(env_raw("VICIOUS_RECSET_CHECK").value_or(""));
    if (!mode) return;
    if (!known_build) {
        log(Level::Warn, kTarget, "recset check (VICIOUS_RECSET_CHECK): not a build the hook tables know; nothing placed");
        return;
    }
    if (size < COMPACT + 0x200) {
        log(Level::Warn, kTarget,
            "recset check (VICIOUS_RECSET_CHECK): the image is too small for the places it knows; nothing placed");
        return;
    }
    const auto bad = differences(base, size, kChecks);
    if (!bad.empty()) {
        std::string list;
        for (const auto& b : bad) list += (list.empty() ? "" : "; ") + b;
        say(Level::Error, kTarget,
            "recset check (VICIOUS_RECSET_CHECK): the image's bytes differ from the known build's; nothing placed: " + list);
        return;
    }
    // TSC rate, for ages and costs.
    const uint64_t per_us = tsc_per_us();
    tsc_rate.store(per_us, std::memory_order_relaxed);
    base_at.store(base, std::memory_order_relaxed);
    size_of_image.store(size, std::memory_order_relaxed);
    full_mode.store(mode->full, std::memory_order_relaxed);
    poison_mode.store(mode->poison, std::memory_order_relaxed);
    every_n.store(mode->every, std::memory_order_relaxed);
    vicious_loader_error_t e{};
    uintptr_t stub = 0;
    if (vicious_loader_hook_after_stub(uintptr_t(&left), &stub, &e) != 0) {
        log(Level::Warn, kTarget,
            "recset check (VICIOUS_RECSET_CHECK): no return stub; nothing placed error=" +
                loader_error_text(e.text, std::min(e.len, sizeof e.text), e.os_error));
        return;
    }
    stub_at.store(stub, std::memory_order_relaxed);
    std::vector<std::string> placed_list, failed_list;
    struct Entry {
        size_t rva, n;
        void (*routine)(Regs*);
        const char* what;
        bool want;
    };
    const Entry entries[] = {
        {RESERVE, 5, &e_reserve, "reserve 0x144da2e30", true},
        {COMPACT, 5, &e_compact, "compact 0x145296600", true},
        {CLEAR, 7, &e_clear, "clear 0x144dd1b90", true},
        {DESTROY, 5, &e_destroy, "destroy 0x144db66c0", true},
        {RELEASE, 5, &e_release, "release 0x144dd1ca0", true},
        {PUSH, 5, &e_push, "push 0x144da2d90", mode->full},
    };
    for (const Entry& en : entries) {
        if (!en.want) continue;
        // Inside the image; whole instructions (checked above); no title thread runs.
        uint8_t prologue[8];
        std::memcpy(prologue, reinterpret_cast<const void*>(base + en.rva), en.n);
        vicious_loader_error_t he{};
        if (vicious_loader_hook_entry(base + en.rva, prologue, en.n, uintptr_t(en.routine), &he) == 0)
            placed_list.emplace_back(en.what);
        else
            failed_list.push_back(std::string(en.what) + ": " +
                                  loader_error_text(he.text, std::min(he.len, sizeof he.text), he.os_error));
    }
    struct FreeSite {
        size_t rva;
        void (*routine)(Regs*);
        const char* what;
    };
    const FreeSite frees[] = {
        {GROW_FREE, &f_grow, "grow free 0x144da2ea4"},
        {COMPACT_FREE, &f_compact, "compact free 0x145296726"},
        {DESTROY_FREE, &f_destroy, "destroy free 0x144db66d1"},
    };
    for (const FreeSite& fs : frees) {
        vicious_loader_error_t he{};
        if (vicious_loader_redirect_call(base + fs.rva, base + FREE, uintptr_t(fs.routine), &he) == 0)
            placed_list.emplace_back(fs.what);
        else
            failed_list.push_back(std::string(fs.what) + ": " +
                                  loader_error_text(he.text, std::min(he.len, sizeof he.text), he.os_error));
    }
    placed.store(true, std::memory_order_relaxed);
    const std::string value = std::string(mode->full ? "full" : "1") + (mode->poison ? "+poison" : "") +
                              (mode->every > 1 ? ",every=" + std::to_string(mode->every) : std::string());
    const auto join = [](const std::vector<std::string>& v) {
        std::string out;
        for (const auto& s : v) out += (out.empty() ? "" : "; ") + s;
        return out;
    };
    std::string placed_text;
    for (const auto& s : placed_list) placed_text += (placed_text.empty() ? "" : ", ") + s;
    log(Level::Info, kTarget,
        "recset check (VICIOUS_RECSET_CHECK=" + value + "): image bytes as expected (" +
            std::to_string(std::size(kChecks)) + " places); hooks placed: " + placed_text + "; " +
            (failed_list.empty() ? std::string() : "NOT placed: " + join(failed_list) + "; ") + "TSC " +
            std::to_string(per_us) + " a us; report only" +
            (mode->poison ? ", buffers freed by grow / compact / destroy filled with 0xFD first" : "") +
            "; a `recset check:` line every 5 s");
    std::thread(line_loop).detach();
}

// The end-of-run summary (since the start).
void record_set_at_exit() {
    if (!placed.load(std::memory_order_relaxed)) return;
    write_saves();
    double secs = 1.0;
    uint64_t frames = 1;
    {
        std::lock_guard g(start_lock);
        if (start) {
            secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - start->first).count();
            const uint64_t f = frames_begun();
            frames = f > start->second ? f - start->second : 0;
        }
    }
    log(Level::Info, kTarget, "recset check: summary since start (" + fixed(secs, 0) + " s): " + text(sums(), secs, frames));
}

// For the crash report: the counters, this thread's open operations (their
// real return addresses: the stack walk above shows the return stub for
// them), and the last 64 events.
void record_set_crash_lines(const Line& line) {
    if (!placed.load(std::memory_order_relaxed)) return;
    line("  recset check: two_threads " + n_of(two_threads_n) + " (" + pairs_text() + "), inconsistent " +
         n_of(inconsistent_n) + ", mask odd " + n_of(mask_odd) + ", stale " + n_of(stale) + ", containers seen " +
         n_of(distinct) + ", poisoned " + n_of(poisoned));
    if (!tls_gone) {
        for (const Frame& f : tls.open) {
            uint8_t b[0x30];
            const std::string h = safe_read(f.c, b, sizeof b) ? head_text(head_from(b)) : "header unreadable";
            line("    this thread inside " + std::string(op_name(f.op)) + " of container " + hex(f.c) + " (returns to " +
                 ex(f.ret) + "): " + h);
        }
    }
    struct Ev {
        uint64_t t, c, p;
        uint32_t tid;
    };
    std::vector<Ev> all;
    const size_t n = std::min(next_idx.load(std::memory_order_relaxed), MAX_THREADS);
    for (size_t i = 0; i < n; ++i) {
        const ThreadRec* r = threads[i].load(std::memory_order_relaxed);
        if (!r) continue;
        for (const auto& e : r->ev) {
            const uint64_t t = e[0].load(std::memory_order_relaxed);
            if (t != 0) all.push_back({t, e[1].load(std::memory_order_relaxed), e[2].load(std::memory_order_relaxed), r->tid});
        }
    }
    std::sort(all.begin(), all.end(), [](const Ev& a, const Ev& b) { return a.t > b.t; });
    if (all.size() > EVENTS) all.resize(EVENTS);
    const uint64_t now = tsc();
    const double tpu = double(std::max<uint64_t>(tsc_rate.load(std::memory_order_relaxed), 1));
    line("  recset check: the last " + std::to_string(all.size()) +
         " events (oldest first: us before this report, thread, frame, operation, container):");
    for (auto it = all.rbegin(); it != all.rend(); ++it)
        line("    -" + fixed(double(now - it->t) / tpu, 1) + " us thread " + std::to_string(it->tid) + " frame " +
             std::to_string(it->p >> 8) + " " + ((it->p >> 5 & 1) == 1 ? "return of" : "entry of") + " " +
             op_name(uint8_t(it->p & 31)) + " " + hex(it->c));
}

}  // namespace vicious::hle::guards

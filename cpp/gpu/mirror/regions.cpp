// The title's reservations of memory, with the labels the title gave them.
//
// On the console every reservation says who may touch the memory:
// XMemVirtualAlloc's flags name the processors that reach it (CPU, GPU or
// both) and its protection carries, above the host's bits, the GPU's access
// (none, read-only, read-write), write-combining and coherence. The host has
// no such bits and the runtime drops them when it makes the reservation;
// this table keeps them, by address.
//
// In diagnostics builds it also counts, per reservation, what the layer does
// with the memory: the refreshes asked of its host copies of buffers, the
// bytes read from it into them, the bytes read from it for any purpose
// (textures, compares and diagnostics too), and the bytes fetched back and
// compared after submissions. That is the title's own classification of
// memory set against our copying, logged with the copy statistics.
#include "gpu/mirror/shadow.h"

#include <map>
#include <shared_mutex>
#include <unordered_map>

#include "core/readerslock.h"

namespace vicious::gpu::mirror {

namespace {

constexpr const char* TARGET = "vicious_gpu::regions";

// What is counted per reservation.
enum Count : size_t {
    // Refreshes of a host copy whose range starts here.
    C_REFRESHES = 0,
    // The bytes those refreshes were asked about.
    C_ASKED,
    // Their time in microseconds.
    C_REFRESH_US,
    // Reads of title memory into a buffer's host copy that start here.
    C_READS,
    // Bytes read from here into buffers' host copies.
    C_READ,
    // Reads of title memory for any purpose that start here.
    C_ALL_READS,
    // Bytes read from here for any purpose.
    C_ALL_READ,
    // Ranges compared after a submission that start here.
    C_COMPARES,
    // Bytes of here compared after submissions.
    C_COMPARED,
    // Bytes of those written back into title memory.
    C_WRITTEN_BACK,
    // Microseconds refreshes that start here spent asking the write watch or
    // the guards which pages were written.
    C_ASK_US,
    // Bytes read into buffers' host copies, by RegionWhy (WHYS counts).
    C_WHY,
    // In memory the GPU owns (regions_owned): refreshes of its host copies
    // asked for and not made, and their bytes.
    C_KEPT = 16,
    C_KEPT_BYTES,
    // Shader writes declared on its host copies and not compared or put
    // back, and their bytes.
    C_UNBACKED,
    C_UNBACKED_BYTES,
    // The title's GPU copies with a side here, done on the card between host
    // copies instead of in title memory, and their bytes.
    C_ON_CARD,
    C_ON_CARD_BYTES,
    // Bytes written into title memory here by copies done in title memory
    // (copy_mapped), counted only in memory the GPU owns (copy-backs are
    // C_WRITTEN_BACK).
    C_INTO,
};
constexpr size_t COUNTS = 23;

constexpr size_t WHYS = 5;
constexpr const char* WHY_WORDS[WHYS] = {"never copied before", "said written", "not watched", "a root view by size",
                                         "a final range's one copy"};

using Counters = std::array<std::atomic<uint64_t>, COUNTS>;

struct Region {
    size_t base, len;
    // The allocation type, XMem flags and protection as the title passed
    // them.
    uint32_t kind;
    uint64_t flags;
    uint32_t protect;
    std::unique_ptr<Counters> counts = std::make_unique<Counters>();
};

std::shared_mutex regions_lock;
std::vector<Region> regions_;
// The same counts for memory in no reservation.
Counters outside_;

// How the title reserves its alias pool: XMemVirtualAlloc(0, size,
// MEM_RESERVE | 64 KiB pages, 0x23, 0x2404) (xmem_aliaspool_reserve_va
// 0x145EB1FA0, its only call). Of the title's 23 calls of XMemVirtualAlloc
// no other passes these three: the pager's pool view reserves with 0x23 and
// 0x2004 (GPU read-write, not write-combined), the write-combined heap and
// the graphics heap's region 3 commit, and the latter with flags 0x27.
// Write-combined, GPU read-write memory that only physical pages ever back.
//
// The pool is owned by the GPU: its host copies are the only holders of its
// bytes. The placer maps the same physical pages under resources whose pass
// ranges do not overlap. No CPU write or read of a pool resource's bytes is
// in the title's code, and no resource there gets initial data. Mirrored
// like other title memory, every copy-back into one resource's range marked
// the pages of every resource sharing them as written, and the next refresh
// of each read them again (128 MB a frame, with no write of the title's
// there). A host copy of a range wholly in the pool is a buffer in the
// card's memory with no CPU side: it is never refreshed from title memory,
// shader writes to it are not snapshotted, compared or put back, and the
// title's GPU copies to or from it are done on the card between host copies.
// What still reads or writes pool bytes in title memory is counted per
// reservation (regions_log).
constexpr uint32_t POOL_KIND = 0x20402000;
constexpr uint64_t POOL_FLAGS = 0x23;
constexpr uint32_t POOL_PROTECT = 0x2404;

// Who made a range of the owned table the GPU's.
enum class Owner : uint8_t {
    // An alias pool reservation.
    Pool,
    // A buffer of the write-combined heap taken from its creation to its
    // release (wcheap).
    Taken,
};

// The ranges the GPU owns, by start: (end, who made it the GPU's). They do
// not overlap, so the range an address lies in is the last one starting at
// or below it: a lookup by address, however many buffers are taken. The
// alias pool's reservation alive: the title gives a pool back with
// VirtualFree, which we do not see; its next pool's reservation, or another
// reservation over its addresses, is what says it is gone
// (regions_reserved). Taken buffers come and go with the title's creation
// and release (regions_take, regions_untake).
vicious::core::ReadersLock owned_lock;
std::map<size_t, std::pair<size_t, Owner>> owned_;
// Whether the owned table holds any range (asked first by regions_owned and
// regions_touches_owned, which draws and copies call).
std::atomic<bool> any_owned_{false};
// Whether the owned table holds a taken buffer (asked first by
// regions_touches_taken, which every read of title memory calls): never set
// without the heap's hooks.
std::atomic<bool> any_taken_{false};
// Taken buffers now, and their bytes.
std::atomic<uint64_t> taken_now_[2];
// The frame each taken buffer was taken in, by start: said with what met
// the buffer (taken_met). Locked after owned_lock, never before it.
std::mutex taken_frame_lock;
std::map<size_t, uint64_t> taken_frame_;

// How many of a kind of read of bytes the GPU does not keep in title memory
// are said one by one (regions_stale_read, regions_window_over_taken);
// after them, each one that doubles the count.
constexpr uint64_t SAID_EACH = 16;

struct Met {
    size_t start, end;
    Owner owner;
};

// The ranges of `map` sharing a byte with [at, end), highest first.
template <typename F>
void meeting(const std::map<size_t, std::pair<size_t, Owner>>& map, size_t at, size_t end, F&& f) {
    auto it = map.lower_bound(end);
    while (it != map.begin()) {
        --it;
        if (it->second.first <= at) break;
        if (!f(Met{it->first, it->second.first, it->second.second})) break;
    }
}

size_t end_of(size_t at, size_t len) {
    size_t n = std::max<size_t>(len, 1);
    return at > SIZE_MAX - n ? SIZE_MAX : at + n;
}

bool is_pow2(uint64_t v) { return v != 0 && (v & (v - 1)) == 0; }

// The taken buffers sharing a byte with [at, at + len), for a log line: of
// each its start, its length and the frame it was taken in.
std::string taken_met(size_t at, size_t len) {
    size_t end = end_of(at, len);
    std::shared_lock o(owned_lock);
    std::lock_guard f(taken_frame_lock);
    std::vector<std::string> met;
    meeting(owned_, at, end, [&](const Met& r) {
        if (r.owner == Owner::Taken) {
            auto fr = taken_frame_.find(r.start);
            met.push_back(fr != taken_frame_.end()
                              ? std::format("{:#x}+{:#x} taken in frame {}", r.start, r.end - r.start, fr->second)
                              : std::format("{:#x}+{:#x}", r.start, r.end - r.start));
        }
        return true;
    });
    std::reverse(met.begin(), met.end());
    std::string out;
    for (size_t i = 0; i < met.size(); i++) out += (i ? ", " : "") + met[i];
    return out;
}

// How the title reserves its write-combined heap: XMemVirtualAlloc(0, size,
// MEM_COMMIT | MEM_RESERVE | 2 MiB pages, 0x283, 0x2404) (memtype 2,
// 0x141E1D4D6, its only call; xmem_alloc_from_wc_heap allocates from it).
// Of the title's 23 calls of XMemVirtualAlloc no other passes these three:
// the coherent heaps pass 0x183 and 0x22004, the nocache arena 64 KiB pages
// and 0x42404, the depth targets' private allocations 0x2004, the alias pool
// 64 KiB pages and 0x23. CPU write-combined, GPU read-write memory that the
// title's buffers with cpu_kind 0/1 are allocated from (wcheap).
constexpr uint32_t WC_KIND = 0x20003000;
constexpr uint64_t WC_FLAGS = 0x283;
constexpr uint32_t WC_PROTECT = 0x2404;

bool is_wc(uint32_t kind, uint64_t flags, uint32_t protect) {
    return kind == WC_KIND && flags == WC_FLAGS && protect == WC_PROTECT;
}
bool is_pool(uint32_t kind, uint64_t flags, uint32_t protect) {
    return kind == POOL_KIND && flags == POOL_FLAGS && protect == POOL_PROTECT;
}

// A list of ranges read often and changed seldom, with a flag that says
// whether it holds any (one relaxed load while it is empty).
struct Ranges {
    std::shared_mutex lock;
    std::vector<std::pair<size_t, size_t>> all;
    std::atomic<bool> any{false};

    // Whether all of [at, at + len) lies in one of them; a len of 0 asks
    // about the byte at at.
    bool holds(size_t at, size_t len) {
        if (!any.load(std::memory_order_relaxed)) return false;
        size_t end = end_of(at, len);
        std::shared_lock g(lock);
        for (auto [base, n] : all)
            if (base <= at && end <= base + n) return true;
        return false;
    }
    // Whether any of [at, at + len) lies in one of them.
    bool meets(size_t at, size_t len) {
        if (!any.load(std::memory_order_relaxed)) return false;
        size_t end = end_of(at, len);
        std::shared_lock g(lock);
        for (auto [base, n] : all)
            if (base < end && at < base + n) return true;
        return false;
    }
    // Adds [base, base + len) unless one of them holds it; true if added.
    bool add(size_t base, size_t len) {
        std::unique_lock g(lock);
        for (auto [b, n] : all)
            if (b <= base && base + len <= b + n) return false;
        all.emplace_back(base, len);
        any.store(true, std::memory_order_relaxed);
        return true;
    }
};

// The write-combined heap's reservations.
Ranges wc_heaps_;

// The console's "GPU coherent" label in a reservation's protection. The
// title's coherent heaps (memtypes 0, 4 and 5, its general heap) are made
// with flags 0x183 and protection 0x22004; buffers with cpu_kind 2 or 3 are
// allocated from them.
constexpr uint32_t GPU_COHERENT = 0x20000;
// The reservations whose protection carries GPU_COHERENT.
Ranges coherent_;

// The title's heaps committed at their reservation: the write-combined heap
// and the coherent heaps, each made by one call that reserves and commits
// it read-write (memtype 2, and memtypes 0, 4 and 5, "commit 2 MB"). The
// runtime answers such a call with plain committed memory and maps no view
// into it, the title has no call that changes a protection, and it frees
// them only as it ends: their bytes are readable for the run
// (safecopy_read). The write-combined heap committed as it is used
// (wcdemand) stays one of them: a read outside a live allocation commits
// its page.
Ranges committed_;

// The console's GPU read-only labels: memory the GPU never writes. GPU
// read-only (0x1000), GPU execute (0x4000) and GPU execute-read (0x8000)
// carry no GPU write; any reservation whose GPU bits hold none of the
// write-capable ones (GPU read-write 0x2000, GPU execute-read-write
// 0x10000) is one. A shader write declared into such memory is not one the
// card can make: it is never compared or put back (regions_gpu_read_only).
constexpr uint32_t GPU_READ_ONLY_BITS = 0x1000 | 0x4000 | 0x8000;
constexpr uint32_t GPU_WRITE_BITS = 0x2000 | 0x10000;
Ranges gpu_read_only_;

// The alias pool's reservations the title has made (own): one for each time
// it places the pool, the first and at every frame reset.
std::atomic<uint64_t> pool_placements_{0};

// Reservations told since the start (regions_reserved): what a list taken
// from with_flags is as old as.
std::atomic<uint64_t> reserved_count_{0};

void wc_heap(size_t base, size_t len, uint32_t kind, uint64_t flags, uint32_t protect) {
    if (!is_wc(kind, flags, protect)) return;
    if (!wc_heaps_.add(base, len)) return;
    logf(Level::Debug, TARGET, "write-combined heap: its reservation (its buffers' final ranges) base={:#x} len={:#x}",
         base, len);
}

void coherent(size_t base, size_t len, uint32_t protect) {
    if ((protect & GPU_COHERENT) == 0) return;
    coherent_.add(base, len);
}

void committed_heap(size_t base, size_t len, uint32_t kind, uint64_t flags, uint32_t protect) {
    constexpr uint32_t COMMIT = 0x1000;
    constexpr uint32_t READWRITE = 4;
    bool heap = is_wc(kind, flags, protect) || (protect & GPU_COHERENT) != 0;
    if (!heap || (kind & COMMIT) == 0 || (protect & 0xff) != READWRITE) return;
    committed_.add(base, len);
}

void gpu_read_only(size_t base, size_t len, uint32_t protect) {
    if ((protect & GPU_READ_ONLY_BITS) == 0 || (protect & GPU_WRITE_BITS) != 0) return;
    if (gpu_read_only_.add(base, len)) {
        logf(Level::Debug, TARGET,
             "GPU read-only reservation (shader writes declared into it are not compared or put back) base={:#x} "
             "len={:#x} protection={:#x}",
             base, len, protect);
    }
}

// The owned ranges as they change with a reservation of [base, base + len):
// added if it is the pool's, else, where we chose the address (not a part of
// a reservation the title placed itself), cut out of the pool's ranges: the
// pool that held those addresses was given back. Taken buffers lie in the
// write-combined heap, which is never given back.
void own(size_t base, size_t len, uint32_t kind, uint64_t flags, uint32_t protect, bool title_placed) {
    bool pool = is_pool(kind, flags, protect);
    if (title_placed && !pool) return;
    std::unique_lock g(owned_lock);
    size_t end = base + len;
    if (pool) {
        pool_placements_.fetch_add(1, std::memory_order_relaxed);
        auto it = owned_.upper_bound(base);
        bool held = it != owned_.begin() && end <= std::prev(it)->second.first;
        if (!held) {
            // One pool at a time: the title releases the whole pool before it
            // reserves the next (a frame reset, a rebuild), so the ranges of
            // an earlier one are free addresses by now.
            std::vector<std::pair<size_t, size_t>> gone;
            for (auto& [b, v] : owned_)
                if (v.second == Owner::Pool) gone.emplace_back(b, v.first);
            for (auto [b, e] : gone) {
                owned_.erase(b);
                logf(Level::Debug, TARGET,
                     "alias pool: a reservation of it was given back: the title reserved its next pool base={:#x} "
                     "len={:#x}",
                     b, e - b);
            }
            owned_[base] = {end, Owner::Pool};
            logf(Level::Debug, TARGET, "alias pool: its reservation (its memory is the GPU's) base={:#x} len={:#x}",
                 base, len);
        }
    } else {
        std::vector<std::pair<size_t, size_t>> cut;
        meeting(owned_, base, end, [&](const Met& r) {
            if (r.owner == Owner::Pool) cut.emplace_back(r.start, r.end);
            return true;
        });
        for (auto [b, e] : cut) {
            logf(Level::Debug, TARGET,
                 "alias pool: a reservation of it was given back: another reservation lies over it base={:#x} "
                 "len={:#x} by={:#x}+{:#x}",
                 b, e - b, base, len);
            owned_.erase(b);
            if (b < base) owned_[b] = {base, Owner::Pool};
            if (end < e) owned_[end] = {e, Owner::Pool};
        }
    }
    any_owned_.store(!owned_.empty(), std::memory_order_relaxed);
}

const Region* smallest(const std::vector<Region>& regions, size_t at) {
    const Region* best = nullptr;
    for (const auto& r : regions)
        if (r.base <= at && at - r.base < r.len && (!best || r.len < best->len)) best = &r;
    return best;
}

// The counters of the reservation at lies in, and where the next border of
// any reservation above at is.
std::pair<Counters*, size_t> counters(const std::vector<Region>& regions, size_t at) {
    size_t border = SIZE_MAX;
    for (const auto& r : regions) {
        if (r.base > at) border = std::min(border, r.base);
        if (r.base + r.len > at) border = std::min(border, r.base + r.len);
    }
    const Region* s = smallest(regions, at);
    return {s ? s->counts.get() : &outside_, border};
}

// One event at from with bytes [from, to) split at the borders of the
// reservations.
void count(size_t from, size_t to, size_t event, size_t bytes) {
    std::shared_lock g(regions_lock);
    size_t at = from;
    while (at < to) {
        auto [c, border] = counters(regions_, at);
        if (at == from) (*c)[event].fetch_add(1, std::memory_order_relaxed);
        size_t upto = std::min(border, to);
        (*c)[bytes].fetch_add(upto - at, std::memory_order_relaxed);
        at = upto;
    }
}

// The console's "GPU execute-read" label in a reservation's protection: on
// the graphics heap only the transient pool carries it (R2; the census line
// of reservation 0xce90000+0x1b00000, protection 0x8404). The GPU never
// writes such memory.
constexpr uint32_t GPU_EXECUTE_READ = 0x8000;

// The flags of the title's reservations that make up its graphics heap.
constexpr uint64_t GRAPHICS_HEAP = 0x27;

// What still went through title memory where the GPU owns it, by kind
// (REFUSED_WORDS): left undone, or done as before where nothing else can
// be. Counted in every build, said once each.
std::atomic<uint64_t> refused_[9];

constexpr const char* REFUSED_WORDS[9] = {
    "rectangle lists whose vertices lie in it not drawn",
    "read backs into it not made (a pitch or offset the host cannot copy to)",
    "bottom-of-pipe writes into it made in title memory only",
    "constants in it read from title memory (no room on the card for the list)",
    "title copies over it not made (no host copy)",
    "windows of title memory outside buffers made in it",
    "windows of title memory made partly over a taken buffer (mirrored: their bytes there are title memory's)",
    "windows of title memory already over a buffer when it was taken (mirrored as before)",
    "title copies partly over it made in title memory (a side neither wholly the GPU's nor wholly not)",
};

// Reads of title memory inside taken buffers by the layer (copy_mapped,
// read_into): bytes the GPU no longer keeps there, read all the same by a
// reader with no path to the card. Since the start: reads, bytes; and per
// frame (taken by the frame lines).
std::atomic<uint64_t> stale_[4];

// The stale reads by where in the layer the read was made.
struct StaleAt {
    std::string_view file;
    uint32_t line;
    uint64_t reads, bytes;
};
std::mutex stale_at_lock;
std::vector<StaleAt> stale_at_;

// The console's protection bits in words.
std::string words(uint64_t flags, uint32_t protect) {
    std::vector<const char*> w;
    switch (flags & 3) {
        case 1: w.push_back("reached by the CPU only"); break;
        case 2: w.push_back("reached by the GPU only"); break;
        case 3: w.push_back("reached by both"); break;
        default: w.push_back("reached by neither"); break;
    }
    switch (protect & 0xff) {
        case 1: w.push_back("CPU no access"); break;
        case 2: w.push_back("CPU read-only"); break;
        case 4: w.push_back("CPU read-write"); break;
        default: w.push_back("CPU other"); break;
    }
    static constexpr std::pair<uint32_t, const char*> BITS[] = {
        {0x400, "write-combined"},
        {0x800, "GPU no access"},
        {0x1000, "GPU read-only"},
        {0x2000, "GPU read-write"},
        {0x4000, "GPU execute"},
        {0x8000, "GPU execute-read"},
        {0x10000, "GPU execute-read-write"},
        {0x20000, "GPU coherent"},
        {0x40000, "GPU uncached"},
    };
    for (auto [bit, word] : BITS)
        if (protect & bit) w.push_back(word);
    std::string out;
    for (size_t i = 0; i < w.size(); i++) out += std::string(i ? ", " : "") + w[i];
    return out;
}

std::vector<std::pair<size_t, size_t>> with_flags(uint64_t flags) {
    std::shared_lock g(regions_lock);
    std::vector<std::pair<size_t, size_t>> out;
    for (const auto& r : regions_)
        if (r.flags == flags) out.emplace_back(r.base, r.len);
    return out;
}

// The runtime's way to say what physical pages are mapped where (its
// xmem's vicious_hle_xmem_mapped_pages), given once at its start.
std::atomic<vicious_gpu_mapped_pages_ask> mapped_pages_ask{nullptr};

// Each 64 KiB page of [from, to) a view shows, given to `push`: 1; 0 with
// nothing given while a mapping call holds the runtime's table; -1 with no
// way to ask (the runtime has not started).
int32_t mapped_pages(size_t from, size_t to, void (*push)(void*, size_t, size_t, size_t), void* ctx) {
    const vicious_gpu_mapped_pages_ask ask = mapped_pages_ask.load(std::memory_order_acquire);
    if (!ask) return -1;
    return ask(from, to, push, ctx) != 0 ? 1 : 0;
}

}  // namespace

bool regions_in_wc_heap(size_t at, size_t len) { return wc_heaps_.holds(at, len); }
bool regions_meets_wc_heap(size_t at, size_t len) { return wc_heaps_.meets(at, len); }

std::vector<std::pair<size_t, size_t>> regions_wc_heap_parts(size_t from, size_t to) {
    std::vector<std::pair<size_t, size_t>> parts;
    if (!wc_heaps_.any.load(std::memory_order_relaxed) || from >= to) return parts;
    {
        std::shared_lock g(wc_heaps_.lock);
        for (auto [base, n] : wc_heaps_.all)
            if (base < to && from < base + n) parts.emplace_back(std::max(from, base), std::min(to, base + n));
    }
    std::sort(parts.begin(), parts.end());
    return parts;
}

bool regions_is_wc_heap(uint32_t kind, uint64_t flags, uint32_t protect) { return is_wc(kind, flags, protect); }
bool regions_in_coherent(size_t at, size_t len) { return coherent_.holds(at, len); }
bool regions_in_committed_heap(size_t at, size_t len) { return committed_.holds(at, len); }

bool regions_owned(size_t at, size_t len) {
    if (!any_owned_.load(std::memory_order_relaxed)) return false;
    size_t end = end_of(at, len);
    std::shared_lock g(owned_lock);
    auto it = owned_.upper_bound(at);
    return it != owned_.begin() && end <= std::prev(it)->second.first;
}

Owned regions_owned_of(size_t at, size_t len) {
    if (!any_owned_.load(std::memory_order_relaxed)) return Owned::None;
    const size_t end = end_of(at, len);
    std::shared_lock g(owned_lock);
    // The last range that begins before the end is the one, or the last of
    // several, that meets the bytes.
    auto it = owned_.lower_bound(end);
    if (it == owned_.begin() || std::prev(it)->second.first <= at) return Owned::None;
    it = std::prev(it);
    return it->first <= at && end <= it->second.first ? Owned::All : Owned::Some;
}

bool regions_touches_owned(size_t at, size_t len) {
    if (!any_owned_.load(std::memory_order_relaxed)) return false;
    size_t end = end_of(at, len);
    std::shared_lock g(owned_lock);
    bool any = false;
    meeting(owned_, at, end, [&](const Met&) {
        any = true;
        return false;
    });
    return any;
}

bool regions_touches_taken(size_t at, size_t len) {
    if (!any_taken_.load(std::memory_order_relaxed)) return false;
    size_t end = end_of(at, len);
    std::shared_lock g(owned_lock);
    bool any = false;
    meeting(owned_, at, end, [&](const Met& r) {
        if (r.owner == Owner::Taken) {
            any = true;
            return false;
        }
        return true;
    });
    return any;
}

bool regions_in_taken(size_t at, size_t len) {
    if (!any_taken_.load(std::memory_order_relaxed)) return false;
    size_t end = end_of(at, len);
    std::shared_lock g(owned_lock);
    auto it = owned_.upper_bound(at);
    if (it == owned_.begin()) return false;
    --it;
    return end <= it->second.first && it->second.second == Owner::Taken;
}

std::vector<size_t> regions_taken_meeting(size_t at, size_t len) {
    std::vector<size_t> out;
    if (!any_taken_.load(std::memory_order_relaxed)) return out;
    size_t end = end_of(at, len);
    std::shared_lock g(owned_lock);
    meeting(owned_, at, end, [&](const Met& r) {
        if (r.owner == Owner::Taken) out.push_back(r.start);
        return true;
    });
    return out;
}

bool regions_take(size_t start, size_t len) {
    if (len == 0 || start > SIZE_MAX - len) return false;
    size_t end = start + len;
    std::unique_lock g(owned_lock);
    bool met = false;
    meeting(owned_, start, end, [&](const Met&) {
        met = true;
        return false;
    });
    if (met) return false;
    owned_[start] = {end, Owner::Taken};
    {
        std::lock_guard f(taken_frame_lock);
        taken_frame_[start] = frame_current();
    }
    any_owned_.store(true, std::memory_order_relaxed);
    any_taken_.store(true, std::memory_order_relaxed);
    taken_now_[0].fetch_add(1, std::memory_order_relaxed);
    taken_now_[1].fetch_add(len, std::memory_order_relaxed);
    return true;
}

bool regions_untake(size_t start) {
    std::unique_lock g(owned_lock);
    auto it = owned_.find(start);
    if (it == owned_.end() || it->second.second != Owner::Taken) return false;
    size_t end = it->second.first;
    owned_.erase(it);
    {
        std::lock_guard f(taken_frame_lock);
        taken_frame_.erase(start);
    }
    taken_now_[0].fetch_sub(1, std::memory_order_relaxed);
    taken_now_[1].fetch_sub(end - start, std::memory_order_relaxed);
    any_owned_.store(!owned_.empty(), std::memory_order_relaxed);
    return true;
}

std::array<uint64_t, 2> regions_taken_now() {
    return {taken_now_[0].load(std::memory_order_relaxed), taken_now_[1].load(std::memory_order_relaxed)};
}

std::vector<std::pair<size_t, size_t>> regions_pool_ranges() {
    std::shared_lock g(owned_lock);
    std::vector<std::pair<size_t, size_t>> out;
    for (auto& [s, v] : owned_)
        if (v.second == Owner::Pool) out.emplace_back(s, v.first);
    return out;
}

uint64_t regions_pool_placements() { return pool_placements_.load(std::memory_order_relaxed); }

std::optional<std::pair<size_t, size_t>> regions_pool_range_of(size_t address) {
    std::shared_lock g(owned_lock);
    auto it = owned_.upper_bound(address);
    if (it == owned_.begin()) return std::nullopt;
    --it;
    if (it->second.second != Owner::Pool || address >= it->second.first) return std::nullopt;
    return std::pair{it->first, it->second.first};
}

std::optional<std::vector<MappedPage>> regions_pool_pages(size_t from, size_t to) {
    std::vector<MappedPage> pages;
    int32_t r = mapped_pages(
        from, to,
        [](void* ctx, size_t at, size_t a, size_t b) {
            static_cast<std::vector<MappedPage>*>(ctx)->push_back(MappedPage{at, {a, b}});
        },
        &pages);
    if (r != 1) return std::nullopt;
    return pages;
}

void regions_log_pool(const std::vector<PoolTexture>& textures, const std::vector<PoolResource>& all) {
#ifdef VICIOUS_DIAGNOSTICS
    constexpr size_t PAGE = 64 << 10;
    auto mib = [](uint64_t v) { return double(v) / double(1 << 20); };
    auto pool = regions_pool_ranges();
    if (pool.empty()) {
        log(Level::Debug, TARGET, "memory of the alias pool: no reservation of it alive");
        return;
    }
    size_t reserved = 0;
    for (auto [s, e] : pool) reserved += e - s;
    // The ranges of each kind of host copy, by start, each with the highest
    // end up to it (windows may overlap): an address page lies under one of
    // them if the highest end among those starting before the page's end is
    // past the page's start.
    auto under = [](std::vector<std::pair<size_t, size_t>> ranges) {
        std::sort(ranges.begin(), ranges.end());
        size_t high = 0;
        for (auto& r : ranges) {
            high = std::max(high, r.second);
            r.second = high;
        }
        return ranges;
    };
    auto lies = [](const std::vector<std::pair<size_t, size_t>>& ranges, size_t at) {
        auto it = std::partition_point(ranges.begin(), ranges.end(),
                                       [&](const std::pair<size_t, size_t>& r) { return r.first < at + PAGE; });
        return it != ranges.begin() && std::prev(it)->second > at;
    };
    // Buffers' copies and windows', each as shadow makes it in the card's
    // memory (64 KiB steps).
    uint64_t buffers[4] = {};
    std::vector<std::pair<size_t, size_t>> buffer_ranges, window_ranges;
    static const bool dump = env("VICIOUS_ALIAS_POOL_DUMP") == "1";
    auto round_up = [](uint64_t v, uint64_t m) { return (v + m - 1) / m * m; };
    for (auto [from, to] : pool) {
        for (auto [start, len, window] : shadow_owned_in(from, to)) {
            size_t i = window ? 2 : 0;
            buffers[i]++;
            buffers[i + 1] += round_up(len, PAGE);
            std::pair<size_t, size_t> range{size_t(start), size_t(start + len)};
            (window ? window_ranges : buffer_ranges).push_back(range);
        }
    }
    auto buffer_raw = buffer_ranges;
    buffer_ranges = under(buffer_ranges);
    window_ranges = under(window_ranges);
    std::vector<std::pair<size_t, size_t>> tex;
    uint64_t texture_host = 0, texture_title = 0;
    for (const auto& t : textures) {
        tex.emplace_back(t.start, t.end);
        texture_host += t.host;
        texture_title += t.end - t.start;
    }
    auto texture_ranges = under(tex);
    std::string pages;
    {
        // Asked with no lock of ours held: the runtime calls into the layer
        // under its own lock.
        std::vector<MappedPage> mapped;
        bool any_way = true, known = true;
        for (auto [from, to] : pool) {
            int32_t r = mapped_pages(
                from, to,
                [](void* ctx, size_t at, size_t a, size_t b) {
                    static_cast<std::vector<MappedPage>*>(ctx)->push_back(MappedPage{at, {a, b}});
                },
                &mapped);
            if (r < 0) any_way = false;
            if (r != 1) known = false;
        }
        if (!any_way) {
            pages = "physical pages not known: vicious_hle gave no way to ask";
        } else {
            if (known && dump) {
                // The physical pages by a number of this dump's, in the order
                // of their own names.
                std::vector<std::array<size_t, 2>> names;
                for (const auto& m : mapped) names.push_back(m.page);
                std::sort(names.begin(), names.end());
                names.erase(std::unique(names.begin(), names.end()), names.end());
                std::map<std::array<size_t, 2>, size_t> number;
                for (size_t i = 0; i < names.size(); i++) number[names[i]] = i;
                std::map<size_t, size_t> by_address;
                for (const auto& m : mapped) by_address[m.at] = number[m.page];
                auto line = [&](std::string_view kind, size_t start, size_t end, uint64_t host) {
                    std::string runs;
                    std::optional<std::pair<size_t, size_t>> run;
                    auto close = [&](std::pair<size_t, size_t> r) {
                        if (!runs.empty()) runs += ',';
                        runs += r.first == r.second ? std::to_string(r.first) : std::format("{}-{}", r.first, r.second);
                    };
                    for (auto it = by_address.lower_bound(start & ~(PAGE - 1)); it != by_address.end() && it->first < end;
                         ++it) {
                        size_t page = it->second;
                        if (run && page == run->second + 1) {
                            run->second = page;
                        } else {
                            if (run) close(*run);
                            run = std::pair{page, page};
                        }
                    }
                    if (run) close(*run);
                    logf(Level::Debug, TARGET, "alias pool dump: {} at {:#x} title bytes {} host bytes {} pages {}", kind,
                         start, end - start, host, runs);
                };
                logf(Level::Debug, TARGET, "alias pool dump: begins, {} physical pages, {} textures, {} buffers",
                     names.size(), all.size(), buffer_raw.size());
                for (const auto& r : all) line(resource_kind_name(r.kind), r.start, r.end, r.host);
                for (auto [start, end] : buffer_raw) line("buffer", start, end, round_up(end - start, PAGE));
                log(Level::Debug, TARGET, "alias pool dump: ends");
            }
            // Per address page: under a buffer's copy (1), a texture's (2), a
            // window's (4). Per physical page: how many address pages show
            // it, and the kinds of copy any of them lies under.
            uint64_t by_address[4] = {};
            std::map<std::array<size_t, 2>, std::pair<uint64_t, uint8_t>> physical;
            for (const auto& m : mapped) {
                uint8_t kinds = uint8_t(lies(buffer_ranges, m.at)) | uint8_t(lies(texture_ranges, m.at)) << 1 |
                                uint8_t(lies(window_ranges, m.at)) << 2;
                for (size_t bit = 0; bit < 3; bit++) by_address[bit] += (kinds >> bit) & 1;
                by_address[3] += kinds == 0;
                auto& e = physical[m.page];
                e.first++;
                e.second |= kinds;
            }
            uint64_t shared = 0, most = 0;
            for (auto& [p, v] : physical) {
                if (v.first > 1) shared += v.first;
                most = std::max(most, v.first);
            }
            // Distinct physical pages any of whose address pages lies under a
            // buffer's copy, a texture's, either, a window's, none of these
            // at any address.
            uint64_t d[5] = {};
            for (auto& [p, v] : physical) {
                uint8_t k = v.second;
                d[0] += (k & 1) != 0;
                d[1] += (k & 2) != 0;
                d[2] += (k & 3) != 0;
                d[3] += (k & 4) != 0;
                d[4] += k == 0;
            }
            auto page_mib = [&](uint64_t n) { return mib(n * PAGE); };
            if (!known) {
                pages = "physical pages not known this time: a mapping call held their table";
            } else {
                pages = std::format(
                    "address pages mapped {} ({:.1f} MiB) of {}; distinct physical pages under them {} ({:.1f} MiB); "
                    "address pages whose physical page another address page of the pool shows too {}, the most address "
                    "pages one physical page shows at {}; distinct physical pages any of whose address pages lies under "
                    "a buffer's host copy {} ({:.1f} MiB), a texture's {} ({:.1f} MiB), either {} ({:.1f} MiB), a "
                    "window's {} ({:.1f} MiB), none of these at any address {} ({:.1f} MiB); address pages under a "
                    "buffer's host copy {}, a texture's {}, a window's {}, none {}",
                    mapped.size(), page_mib(mapped.size()), reserved / PAGE, physical.size(), page_mib(physical.size()),
                    shared, most, d[0], page_mib(d[0]), d[1], page_mib(d[1]), d[2], page_mib(d[2]), d[3],
                    page_mib(d[3]), d[4], page_mib(d[4]), by_address[0], by_address[1], by_address[2], by_address[3]);
            }
        }
    }
    std::string ranges;
    for (size_t i = 0; i < pool.size(); i++)
        ranges += std::format("{}{:#x}+{:#x}", i ? ", " : "", pool[i].first, pool[i].second - pool[i].first);
    logf(Level::Debug, TARGET,
         "memory of the alias pool: reserved {} ({:.1f} MiB); host copies of buffers in it {} {:.1f} MiB, of windows "
         "outside buffers {} {:.1f} MiB, of textures {} {:.1f} MiB ({:.1f} MiB of title memory); {}",
         ranges, mib(reserved), buffers[0], mib(buffers[1]), buffers[2], mib(buffers[3]), textures.size(),
         mib(texture_host), mib(texture_title), pages);
#else
    (void)textures;
    (void)all;
#endif
}

void regions_reserved(size_t base, size_t len, uint32_t kind, uint64_t flags, uint32_t protect, bool title_placed) {
    if (len == 0) return;
    reserved_count_.fetch_add(1, std::memory_order_relaxed);
    own(base, len, kind, flags, protect, title_placed);
    wc_heap(base, len, kind, flags, protect);
    coherent(base, len, protect);
    committed_heap(base, len, kind, flags, protect);
    gpu_read_only(base, len, protect);
    std::unique_lock g(regions_lock);
    for (auto& r : regions_) {
        if (r.base == base && r.len == len) {
            r.kind = kind;
            r.flags = flags;
            r.protect = protect;
            return;
        }
    }
    regions_.push_back(Region{base, len, kind, flags, protect});
}

bool regions_in_execute_read(size_t at, size_t len) {
    size_t end = end_of(at, len);
    std::shared_lock g(regions_lock);
    const Region* holder = smallest(regions_, at);
    if (!holder) return false;
    if ((holder->protect & GPU_EXECUTE_READ) == 0 || end > holder->base + holder->len) return false;
    for (const auto& r : regions_)
        if (r.base > at && r.base < end && r.len < holder->len) return false;
    return true;
}

size_t regions_base_of(size_t address) {
    std::shared_lock g(regions_lock);
    const Region* r = smallest(regions_, address);
    return r ? r->base : 0;
}

std::string regions_describe(size_t base) {
    const Region* found = nullptr;
    size_t rbase = 0, rlen = 0;
    uint64_t rflags = 0;
    uint32_t rprotect = 0;
    {
        std::shared_lock g(regions_lock);
        for (const auto& r : regions_)
            if (r.base == base && (!found || r.len < found->len)) found = &r;
        if (!found) return "memory in no reservation";
        rbase = found->base;
        rlen = found->len;
        rflags = found->flags;
        rprotect = found->protect;
    }
    std::string cls;
    if (regions_in_wc_heap(rbase, rlen)) cls = "the write-combined heap";
    else if (regions_owned(rbase, rlen)) cls = "the alias pool";
    else cls = std::format("flags {:#x}, protection {:#x}: {}", rflags, rprotect, words(rflags, rprotect));
    return std::format("reservation {:#x}+{:#x} ({})", rbase, rlen, cls);
}

void regions_refreshed(size_t from, size_t len, uint64_t us) {
    count(from, from + len, C_REFRESHES, C_ASKED);
    std::shared_lock g(regions_lock);
    (*counters(regions_, from).first)[C_REFRESH_US].fetch_add(us, std::memory_order_relaxed);
}

void regions_read(size_t from, size_t to) { count(from, to, C_READS, C_READ); }

void regions_why(size_t from, size_t to, RegionWhy why) {
#ifdef VICIOUS_DIAGNOSTICS
    // The finals' readers: Refresh 1, BySize 2, Once 3.
    vicious_gpu_finals_reading(why == RegionWhy::BySize ? 2 : why == RegionWhy::Final ? 3 : 1);
#endif
    std::shared_lock g(regions_lock);
    size_t at = from;
    while (at < to) {
        auto [c, border] = counters(regions_, at);
        size_t upto = std::min(border, to);
        (*c)[C_WHY + size_t(why)].fetch_add(upto - at, std::memory_order_relaxed);
        at = upto;
    }
}

void regions_asked(size_t from, uint64_t us) {
    std::shared_lock g(regions_lock);
    (*counters(regions_, from).first)[C_ASK_US].fetch_add(us, std::memory_order_relaxed);
}

uint64_t regions_told() { return reserved_count_.load(std::memory_order_relaxed); }

bool regions_in_graphics_heap(size_t at, size_t end) {
    std::shared_lock g(regions_lock);
    // (The table is in no order: once more for each region that led on.)
    for (size_t reached = at;;) {
        const size_t before = reached;
        for (const Region& r : regions_)
            if (r.flags == GRAPHICS_HEAP && r.base <= reached && r.base + r.len > reached) reached = r.base + r.len;
        if (reached >= end) return true;
        if (reached == before) return false;
    }
}

std::vector<std::pair<uint64_t, uint64_t>> regions_graphics_heap() {
    auto regions = with_flags(GRAPHICS_HEAP);
    std::sort(regions.begin(), regions.end());
    std::vector<std::pair<uint64_t, uint64_t>> runs;
    for (auto [base, len] : regions) {
        uint64_t start = base, end = base + len;
        if (!runs.empty() && start <= runs.back().second) runs.back().second = std::max(runs.back().second, end);
        else runs.emplace_back(start, end);
    }
    return runs;
}

void regions_read_any(size_t from, size_t len) {
    count(from, from + len, C_ALL_READS, C_ALL_READ);
#ifdef VICIOUS_DIAGNOSTICS
    vicious_gpu_finals_read(from, len);
#endif
}

void regions_compared(size_t from, size_t len, size_t written) {
    count(from, from + len, C_COMPARES, C_COMPARED);
    std::shared_lock g(regions_lock);
    (*counters(regions_, from).first)[C_WRITTEN_BACK].fetch_add(written, std::memory_order_relaxed);
}

void regions_kept(size_t from, size_t len) { count(from, from + len, C_KEPT, C_KEPT_BYTES); }
void regions_unbacked(size_t from, size_t len) { count(from, from + len, C_UNBACKED, C_UNBACKED_BYTES); }

void regions_on_card(size_t dst, size_t src, size_t len) {
    size_t at = regions_owned(dst, len) ? dst : src;
    count(at, at + len, C_ON_CARD, C_ON_CARD_BYTES);
}

void regions_into(size_t to, size_t len) {
    if (!regions_touches_owned(to, len)) return;
    std::shared_lock g(regions_lock);
    size_t at = to;
    while (at < to + len) {
        auto [c, border] = counters(regions_, at);
        size_t upto = std::min(border, to + len);
        // (Only where the GPU owns the memory: the line is the pool's.)
        if (regions_owned(at, 1)) (*c)[C_INTO].fetch_add(upto - at, std::memory_order_relaxed);
        at = upto;
    }
}

void regions_refused(RegionRefused kind, size_t at, size_t len) {
    if (refused_[size_t(kind)].fetch_add(1, std::memory_order_relaxed) == 0) {
        logf(Level::Warn, TARGET,
             "memory the GPU owns: {} (said once; diagnostics builds count them with the reservations) at={:#x} len={}",
             REFUSED_WORDS[size_t(kind)], at, len);
    }
}

void regions_window_over_taken(size_t at, size_t len, size_t start, size_t bytes, std::string_view file,
                               uint32_t line) {
    uint64_t nth = refused_[size_t(RegionRefused::WindowPart)].fetch_add(1, std::memory_order_relaxed) + 1;
    if (nth <= SAID_EACH || is_pow2(nth)) {
        logf(Level::Error, TARGET,
             "memory the GPU owns: a window of title memory outside buffers is made partly over a buffer the GPU owns: "
             "it shows title memory's bytes there, not what the GPU holds (the first 16 said, then each that doubles "
             "the count) at={:#x} len={} window={:#x}+{:#x} asker={}:{} nth={} frame={} buffers={}",
             at, len, start, bytes, file, line, nth, frame_current(), taken_met(start, bytes));
    }
}

void regions_stale_read(size_t at, size_t len, std::string_view file, uint32_t line) {
    stale_[0].fetch_add(1, std::memory_order_relaxed);
    stale_[1].fetch_add(len, std::memory_order_relaxed);
    stale_[2].fetch_add(1, std::memory_order_relaxed);
    stale_[3].fetch_add(len, std::memory_order_relaxed);
    uint64_t nth;
    {
        std::lock_guard g(stale_at_lock);
        auto it = std::find_if(stale_at_.begin(), stale_at_.end(), [&](const StaleAt& e) {
            return e.file.data() == file.data() && e.line == line;
        });
        if (it != stale_at_.end()) {
            it->reads++;
            it->bytes += len;
            nth = it->reads;
        } else {
            stale_at_.push_back(StaleAt{file, line, 1, len});
            nth = 1;
        }
    }
    if (nth <= SAID_EACH || is_pow2(nth)) {
        logf(Level::Error, TARGET,
             "title memory read inside a buffer the GPU owns: the bytes there are not what the GPU holds (a reader's "
             "first 16 said, then each that doubles its count) at={:#x} len={} reader={}:{} nth={} frame={} buffers={}",
             at, len, file, line, nth, frame_current(), taken_met(at, len));
    }
}

void regions_log(double frames) {
    std::shared_lock g(regions_lock);
    static std::atomic<size_t> table{0};
    if (table.exchange(regions_.size(), std::memory_order_relaxed) != regions_.size()) {
        logf(Level::Debug, TARGET, "  the title's reservations: {} (an address belongs to the smallest that holds it)",
             regions_.size());
        std::vector<const Region*> all;
        for (const auto& r : regions_) all.push_back(&r);
        std::sort(all.begin(), all.end(), [](const Region* a, const Region* b) {
            return a->base != b->base ? a->base < b->base : a->len > b->len;
        });
        for (const Region* r : all) {
            logf(Level::Debug, TARGET,
                 "  reservation {:#x}+{:#x} ({:.1f} MB): allocation type {:#x}, XMem flags {:#x}, protection {:#x} ({})",
                 r->base, r->len, double(r->len) / 1e6, r->kind, r->flags, r->protect, words(r->flags, r->protect));
        }
    }
    using Row = std::array<double, COUNTS>;
    auto take = [&](Counters& c) {
        Row row;
        for (size_t i = 0; i < COUNTS; i++) row[i] = double(c[i].exchange(0, std::memory_order_relaxed)) / frames;
        return row;
    };
    std::vector<std::pair<std::string, Row>> rows;
    for (auto& r : regions_) {
        rows.emplace_back(std::format("{:#x}+{:#x} (flags {:#x}, protection {:#x}: {})", r.base, r.len, r.flags,
                                      r.protect, words(r.flags, r.protect)),
                          take(*r.counts));
    }
    rows.emplace_back("none (memory in no reservation)", take(outside_));
    std::erase_if(rows, [](const auto& row) {
        return std::all_of(row.second.begin(), row.second.end(), [](double v) { return v <= 0.0; });
    });
    std::stable_sort(rows.begin(), rows.end(),
                     [](const auto& a, const auto& b) { return a.second[C_ALL_READ] > b.second[C_ALL_READ]; });
    auto sum = [&](size_t i) {
        double s = 0;
        for (auto& r : rows) s += r.second[i];
        return s;
    };
    logf(Level::Debug, TARGET,
         "  title memory by the title's reservations, per frame: {:.0f} refreshes of buffers' host copies asked about "
         "{:.1f} MB in {:.1f} ms; {:.1f} MB read into those copies in {:.0f} reads; {:.1f} MB read for any purpose in "
         "{:.0f} reads; {:.1f} MB compared after submissions in {:.0f} ranges, {:.2f} MB of it written back (bytes are "
         "split at the reservations' borders; a refresh's time and a range's written-back bytes go where it starts)",
         sum(C_REFRESHES), sum(C_ASKED) / 1e6, sum(C_REFRESH_US) / 1e3, sum(C_READ) / 1e6, sum(C_READS),
         sum(C_ALL_READ) / 1e6, sum(C_ALL_READS), sum(C_COMPARED) / 1e6, sum(C_COMPARES), sum(C_WRITTEN_BACK) / 1e6);
    for (auto& [name, c] : rows) {
        logf(Level::Debug, TARGET,
             "  by reservation {}: {:.0f} refreshes asked about {:.1f} MB in {:.1f} ms; {:.2f} MB read into copies in "
             "{:.0f} reads; {:.2f} MB read for any purpose in {:.0f} reads; {:.2f} MB compared in {:.0f} ranges, {:.3f} "
             "MB written back",
             name, c[C_REFRESHES], c[C_ASKED] / 1e6, c[C_REFRESH_US] / 1e3, c[C_READ] / 1e6, c[C_READS],
             c[C_ALL_READ] / 1e6, c[C_ALL_READS], c[C_COMPARED] / 1e6, c[C_COMPARES], c[C_WRITTEN_BACK] / 1e6);
        double given = 0;
        for (size_t i = 0; i < WHYS; i++) given += c[C_WHY + i];
        if (c[C_READ] > 0.0 || c[C_ASK_US] > 0.0) {
            std::string whys;
            for (size_t i = 0; i < WHYS; i++) {
                if (c[C_WHY + i] <= 0.0) continue;
                if (!whys.empty()) whys += ", ";
                whys += std::format("{} {:.2f} MB", WHY_WORDS[i], c[C_WHY + i] / 1e6);
            }
            logf(Level::Debug, TARGET,
                 "    its refreshes asked what was written for {:.1f} ms; read into copies because: {}; no reason given "
                 "{:.2f} MB",
                 c[C_ASK_US] / 1e3, whys.empty() ? std::string("nothing") : whys,
                 std::max(c[C_READ] - given, 0.0) / 1e6);
        }
        bool owned_any = false;
        for (size_t i = C_KEPT; i <= C_INTO; i++) owned_any |= c[i] > 0.0;
        if (owned_any) {
            logf(Level::Debug, TARGET,
                 "    owned by the GPU: {:.0f} refreshes of its host copies not made ({:.1f} MB asked); {:.0f} ranges "
                 "shaders may write not compared ({:.1f} MB); {:.1f} of the title's copies done on the card between "
                 "host copies ({:.2f} MB); {:.3f} MB written into its title memory by copies done there",
                 c[C_KEPT], c[C_KEPT_BYTES] / 1e6, c[C_UNBACKED], c[C_UNBACKED_BYTES] / 1e6, c[C_ON_CARD],
                 c[C_ON_CARD_BYTES] / 1e6, c[C_INTO] / 1e6);
        }
    }
    g.unlock();
    auto pool = regions_pool_ranges();
    auto copies = shadow_owned_copies();
    std::string refused;
    for (size_t i = 0; i < 9; i++) {
        uint64_t n = refused_[i].load(std::memory_order_relaxed);
        if (n == 0) continue;
        if (!refused.empty()) refused += "; ";
        refused += std::format("{} {}", n, REFUSED_WORDS[i]);
    }
    auto [taken, taken_bytes] = regions_taken_now();
    std::string pool_text;
    for (size_t i = 0; i < pool.size(); i++)
        pool_text += std::format("{}{:#x}+{:#x}", i ? ", " : "", pool[i].first, pool[i].second - pool[i].first);
    logf(Level::Debug, TARGET,
         "  memory the GPU owns: {} alias pool ranges ({}) and {} taken buffers of the write-combined heap ({:.1f} MB); "
         "{} host copies alive in the card's memory ({:.1f} MB), {} of them windows outside buffers; since the start: {}",
         pool.size(), pool_text, taken, double(taken_bytes) / 1e6, copies[0], double(copies[1]) / 1e6, copies[2],
         refused.empty() ? std::string("nothing went through title memory") : refused);
    if (any_taken_.load(std::memory_order_relaxed) || stale_[0].load(std::memory_order_relaxed) > 0) {
        uint64_t frame_reads = stale_[2].exchange(0, std::memory_order_relaxed);
        uint64_t frame_bytes = stale_[3].exchange(0, std::memory_order_relaxed);
        std::vector<StaleAt> readers;
        {
            std::lock_guard s(stale_at_lock);
            readers = stale_at_;
        }
        std::stable_sort(readers.begin(), readers.end(), [](const StaleAt& a, const StaleAt& b) { return a.bytes > b.bytes; });
        std::string by;
        for (size_t i = 0; i < readers.size() && i < 12; i++) {
            by += std::format("{}{}:{} {} reads {:.2f} MB", i ? ", " : "", readers[i].file, readers[i].line,
                              readers[i].reads, double(readers[i].bytes) / 1e6);
        }
        logf(Level::Debug, TARGET,
             "  memory the GPU owns, title memory read inside taken buffers by readers with no path to the card (stale "
             "bytes): per frame {:.1f} reads, {:.3f} MB; since the start {} reads, {:.2f} MB; by reader: {}",
             double(frame_reads) / frames, double(frame_bytes) / 1e6 / frames, stale_[0].load(std::memory_order_relaxed),
             double(stale_[1].load(std::memory_order_relaxed)) / 1e6, readers.empty() ? std::string("none") : by);
    }
}

}  // namespace vicious::gpu::mirror

using namespace vicious::gpu::mirror;

extern "C" {

void vicious_gpu_regions_reserved(size_t base, size_t len, uint32_t kind, uint64_t flags, uint32_t protect,
                                  int32_t title_placed) {
    regions_reserved(base, len, kind, flags, protect, title_placed != 0);
}
int32_t vicious_gpu_regions_is_wc_heap(uint32_t kind, uint64_t flags, uint32_t protect) {
    return regions_is_wc_heap(kind, flags, protect);
}
int32_t vicious_gpu_regions_touches_owned(size_t at, size_t len) { return regions_touches_owned(at, len); }
uint64_t vicious_gpu_regions_pool_placements(void) { return regions_pool_placements(); }
int32_t vicious_gpu_regions_pool_range_of(size_t address, size_t* start, size_t* end) {
    auto r = regions_pool_range_of(address);
    if (!r) return 0;
    *start = r->first;
    *end = r->second;
    return 1;
}
void vicious_gpu_regions_pool_ranges(void (*f)(void*, size_t, size_t), void* ctx) {
    for (auto [s, e] : regions_pool_ranges()) f(ctx, s, e);
}
void vicious_gpu_regions_graphics_heap(void (*f)(void*, size_t, size_t), void* ctx) {
    for (auto [s, e] : regions_graphics_heap()) f(ctx, size_t(s), size_t(e));
}
int32_t vicious_gpu_regions_in_execute_read(size_t at, size_t len) { return regions_in_execute_read(at, len); }
uint64_t vicious_gpu_regions_told(void) { return regions_told(); }
void vicious_gpu_regions_mapped_pages_from(vicious_gpu_mapped_pages_ask ask) {
    vicious_gpu_mapped_pages_ask none = nullptr;
    mapped_pages_ask.compare_exchange_strong(none, ask, std::memory_order_acq_rel);
}
void vicious_gpu_regions_refused(uint32_t kind, size_t at, size_t len) {
    regions_refused(RegionRefused(kind), at, len);
}
void vicious_gpu_regions_on_card(size_t dst, size_t src, size_t len) { regions_on_card(dst, src, len); }

}  // extern "C"

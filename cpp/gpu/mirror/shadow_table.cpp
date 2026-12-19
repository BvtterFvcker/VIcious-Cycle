// The tables that find and keep the host copies: title buffers by start and
// resource with their copies once made (made on first use, no lock held while
// the host makes them), the windows of title memory outside buffers, the
// answers a thread keeps for the fed heap, the uploads of taken buffers and
// buffer objects waiting for a submission, and the memory line.
#include "gpu/mirror/shadow.h"

#include <map>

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

void fetch_max(std::atomic<uint64_t>& a, uint64_t v) {
    uint64_t cur = a.load(RELAXED);
    while (v > cur && !a.compare_exchange_weak(cur, v, RELAXED)) {
    }
}

void stage_changed(uint64_t start, uint64_t end) { vicious_gpu_stage_changed(start, end); }

// host's note_used: the moment, stored only if it moved (most asks find it
// noted).
void note_used(std::atomic<uint64_t>& used) {
    uint64_t now = vicious_gpu_moment();
    if (used.load(RELAXED) != now) used.store(now, RELAXED);
}

// host's long_ago: whether moment lies at least ms milliseconds and frames
// frames back.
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
    // A buffer of the write-combined heap the GPU owns (wcheap): its copy is
    // made in the card's memory, never from title memory.
    bool taken = false;
    // Of such a buffer: title memory holds bytes the CPU wrote (initial
    // data, a write lock closed) that go up to the copy once it is made.
    bool upload = false;
    // A buffer object of bufobj, in its class or not: while in the class its
    // copy is shadow_uploaded_copy's, made at its first use; once it has left
    // the class, a mirrored copy.
    ObjectRef object;
};

using Key = std::pair<uint64_t, size_t>;
using Buffers = std::map<Key, Entry>;

constexpr size_t RESOURCE_MOST = SIZE_MAX;

// Title buffers by (start address, resource), with their copy once made.
// Read by every lookup (shadow_find) of every recording thread; written where
// an entry is registered, removed or reclassed, or its copy is made or let
// go.
std::shared_mutex buffers_lock_;
Buffers buffers_;

// How often the table of title buffers was opened for a change.
std::atomic<uint64_t> opened_{0};

bool table_timed() {
    static const bool on = vicious_gpu_viewhold_table_timed() != 0;
    return on;
}

// A take of the table: the guard, and with VICIOUS_VIEW_HOLD its site and the
// moment it was had, so its holds of 100 us+ are named to a fetch that waited
// behind them (viewhold's table_let_go). Off: the guard alone.
template <bool WRITE>
class Table {
public:
    explicit Table(std::source_location at = std::source_location::current()) {
        if constexpr (WRITE) {
            buffers_lock_.lock();
            // Under the lock, before anything changes: an answer a thread
            // kept (KeptAnswer) is given no more.
            opened_.fetch_add(1, std::memory_order_release);
        } else {
            buffers_lock_.lock_shared();
        }
        held_ = true;
        if (table_timed()) {
            file_ = at.file_name();
            line_ = at.line();
            took_ = std::chrono::steady_clock::now();
            timed_ = true;
        }
    }
    Table(const Table&) = delete;
    Table& operator=(const Table&) = delete;
    ~Table() { unlock(); }
    void unlock() {
        if (!held_) return;
        held_ = false;
        uint64_t ns = timed_ ? uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                            std::chrono::steady_clock::now() - took_)
                                            .count())
                             : 0;
        if constexpr (WRITE)
            buffers_lock_.unlock();
        else
            buffers_lock_.unlock_shared();
        if (timed_)
            vicious_gpu_viewhold_table_let_go(reinterpret_cast<const uint8_t*>(file_), std::strlen(file_),
                                                   line_, WRITE ? 1 : 0, ns);
    }
    Buffers& map() const { return buffers_; }

private:
    bool held_ = false;
    bool timed_ = false;
    const char* file_ = nullptr;
    uint32_t line_ = 0;
    std::chrono::steady_clock::time_point took_;
};

using TableRead = Table<false>;
using TableWrite = Table<true>;

// The entries that start at or below address, going down, at most most of
// them: f(key, entry) returns true to stop.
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

// The entries that start below end, going down, at most most of them.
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

// The entries that start at start, any resource.
template <typename M, typename F>
void at_start(M& map, uint64_t start, F&& f) {
    for (auto it = map.lower_bound(Key{start, 0}); it != map.end() && it->first.first == start; ++it)
        if (f(it->first, it->second)) return;
}

// ---- the answers a thread keeps
//
// An answer of lookup a thread keeps: while the table is as it was (opened),
// every ask [address, end) with from <= address < until and end <= this end
// finds the same buffer, whose copy is copy, the fed heap's.
//
// The answer holds the copy (counted on this thread alone): an ask it answers
// takes a count of the thread's and writes nothing another thread reads. A
// copy the table has let go stays with the thread until its next ask no
// answer meets: at most KEPT copies, with a thread that asks no more.
//
// Why the span answers alike (holding_span): the buffer that holds an ask is
// the first, going down from the ask's address among the buffers that start
// at or below it, that ends at or past the ask's end. From from to until the
// buffers that start at or below the address are the same ones in the same
// order, and those passed over before the holder end at or below from, so
// they hold no ask that begins there.
//
// The draw state borrows an answer's copy (its canonical handle, made at the
// first lend) for as long as its Found lives on this thread (lent); an
// answer let go while lent is freed at its last return (dropped).
struct KeptAnswer {
    uint64_t opened = 0, from = 0, until = 0, end = 0;
    ShadowRef copy;
    const void* arc = nullptr;
    uint32_t lent = 0;
    bool dropped = false;
};

constexpr size_t KEPT = 4;

void answer_free(KeptAnswer* k) {
    if (k->lent > 0) {
        k->dropped = true;
        return;
    }
    if (k->arc) shadow_arc_drop(k->arc);
    delete k;
}

struct KeptAnswers {
    std::vector<KeptAnswer*> list;
    size_t next = 0;
    ~KeptAnswers() {
        for (KeptAnswer* k : list) answer_free(k);
    }
    // Lets go the answers the table's change has ended.
    void retain(uint64_t opened) {
        std::erase_if(list, [&](KeptAnswer* k) {
            if (k->opened == opened) return false;
            answer_free(k);
            return true;
        });
    }
};

thread_local KeptAnswers kept_answers_;

#ifdef VICIOUS_DIAGNOSTICS
// Asks for the fed heap answered by a kept answer, and by the table.
std::atomic<uint64_t> kept_asks_[2];
// opened_ at the last report.
std::atomic<uint64_t> opened_seen_{0};
// Copies lookup made and let go because another thread stored one first, or
// the entry changed meanwhile.
std::atomic<uint64_t> lost_{0};
#endif

// The kept answer of the calling thread for [address, end), if one gives it.
KeptAnswer* kept(uint64_t address, uint64_t end) {
    uint64_t opened = opened_.load(std::memory_order_acquire);
    for (KeptAnswer* k : kept_answers_.list)
        if (k->opened == opened && k->from <= address && address < k->until && end <= k->end) return k;
    return nullptr;
}

// The calling thread keeps answer, and lets go the answers the table's change
// has ended, with their copies; with none ended and no place free, in the
// place of the oldest.
void keep(KeptAnswer* answer) {
    KeptAnswers& a = kept_answers_;
    a.retain(answer->opened);
    if (a.list.size() < KEPT) {
        a.list.push_back(answer);
    } else {
        a.next %= KEPT;
        answer_free(a.list[a.next]);
        a.list[a.next] = answer;
        a.next = (a.next + 1) % KEPT;
    }
}

// ---- the windows outside buffers

// Copies of title memory outside buffers, by (start, length).
std::mutex loose_lock_;
std::map<std::pair<uint64_t, uint64_t>, ShadowRef> loose_;

// Titles also use memory outside any buffer object as GPU memory (the
// title's interface vertices, from its own allocator). Such memory gets
// copies of the aligned windows it touches. A window nothing names any more
// is let go (shadow_let_go_idle).
// shortcut: a window is 4 MiB however little of it is read (the memory line
// says how much was ever asked for, and how much was ever copied): 803
// windows held 3.3 GB in one run's gameplay, and all that was ever asked for
// in them lay within 1.6 GB; of one run's 3,236 MB of windows, 1,988 MB were
// ever copied, and 513 of its 782 windows (2,052 MB) were asked for without a
// length, a root view that reads from its address to the window's end. Cut on
// a 256 KiB grid, windows of draws that bound different ranges of the same
// memory each copied their range: 350 MB copied per frame against 120 MB,
// 7,087 write-watch askings against 2,600, and 5,263 windows (4.5 GB) let go
// in two minutes against 393 in a whole run.
constexpr uint64_t WINDOW = 4 << 20;

// The window (start, bytes) of title memory for an ask of [address, end) on a
// grid of grid bytes.
std::pair<uint64_t, uint64_t> window_of(uint64_t address, uint64_t end, uint64_t grid) {
    uint64_t start = address & ~(grid - 1);
    uint64_t top = (end + grid - 1) / grid * grid;
    return {start, top - start};
}

// The bytes windows (start, bytes; in order of start) lie over, each byte
// once.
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
// The first 64 KiB of the address space: never mapped on Windows (nor under
// Wine), and no title memory on the console.
//
// An ask for title memory there outside any buffer gets no copy, nor an ask
// outside buffers whose window would begin there (loose): the caller then
// does what it does for memory with no copy (a view is left null, a vertex
// buffer unbound, an indexed draw dropped), and a root constant buffer or
// shader resource view there is bound to a buffer of zeros (shadow_zeros):
// what a null view reads. Such an ask would otherwise make the 4 MiB window
// at 0, whose bytes are whatever the host has from 0x10000 on (on Wine a
// thread's stack, read through its guard page).
//
// One run: the window at 0 refreshed 0.4-3.1 times a frame, each time all 4
// MiB from 0 (1.6-13 MB a frame, 1-45 ms): only a root shader resource view
// brings a copy up to date from its address to the copy's end (the draw's
// root_view), so that is a root view at address 0. The asks the diagnostics
// named were at 0 (lengths 0, 1, 32, 80, 96 and 480), at 2 (480) and at 7
// (48).
constexpr uint64_t NULL_PAGE = 0x10000;

// Asks for a copy of memory in the first 64 KiB outside any buffer since the
// start.
std::atomic<uint64_t> null_asks_{0};

#ifdef VICIOUS_DIAGNOSTICS
// Asks in the first 64 KiB outside any buffer, by where in our code they were
// made (the caller of shadow_find): the first of each place said with its
// address and length, then every power of two.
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

// The innermost title buffer holding [address, end): as lookup finds it,
// among the 64 that start at or below address.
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

// The outermost registered title buffer of the graphics heap that holds the
// buffer key, as [start, end): the heap's own title buffer (the title's
// resource over its transient pool, frame heaps and pools), inside which
// every other buffer of the heap lies. None if key is not in the graphics
// heap.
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

// holding, with the span of addresses whose asks ending at or below the
// holder's end find the same holder while the table is as it is
// (KeptAnswer): from the start of the first buffer at or below address, or
// the furthest end of the buffers passed over if that is higher, up to the
// start of the next buffer above address.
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
// Diagnostics of shadow_view_extent and of the windows outside buffers in the
// two heaps.
namespace padded {

// Views found by their buffer cut to its size, by the bytes cut (1 to 15);
// left to the padded width: not the buffer rounded up to 16 B, the view's
// elements past the buffer's end; cut with another buffer registered in the
// bytes left out; windows outside buffers made for asks in the two heaps.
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
// Per creation chain of the buffer cut to (zeros: a buffer of the API's):
// views cut, distinct buffers, the most bytes cut.
struct Site {
    uint64_t views = 0, buffers = 0, most = 0;
};
std::mutex sites_lock;
std::unordered_map<Chain, Site, ChainHash> sites;
// The buffers (start, bytes) cut to so far, at most BUFFERS_MOST.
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

}  // namespace padded
#endif

// Small copies asked for this frame, by placement (shadow_small_).
void note_small(Shadow* s) {
    if (!s->owned && !s->mapped && ((s->len + 0xFFFF) & ~uint64_t(0xFFFF)) < CARD_LEAST) {
        // Read first: most asks find it noted (a store each time made every
        // binding thread write the copy's line).
        uint64_t frame = frame_current();
        if (s->seen.load(RELAXED) != frame && s->seen.exchange(frame, RELAXED) != frame)
            shadow_small_[s->card ? 1 : 2].fetch_add(1, RELAXED);
    }
}

// ---- the uploads of taken buffers and buffer objects

// The uploads waiting, and the upload memory they are cut from.
std::mutex sends_lock_;
std::vector<OwnedSend> sends_;
// Whether sends_ may hold any (asked at every submission).
std::atomic<bool> owned_waiting_{false};

// Uploads of taken buffers' bytes since the start, by Upload: count and bytes
// each, then those that found no upload buffer.
std::atomic<uint64_t> owned_uploads_[5];

void upload_memory_told(void*, int32_t arena, uint64_t bytes) { vicious_gpu_bufobj_upload_memory(arena, bytes); }

// The upload memory of buffer objects and taken buffers (staging.cpp), made
// at the first cut.
void* staging() {
    static const char NAME[] = "upload memory of buffer objects and taken buffers";
    static void* handle = vicious_gpu_staging_new(NAME, sizeof NAME - 1, upload_memory_told, nullptr);
    return handle;
}

using Made = StagingMade;

// A piece of the objects' upload memory (staging_cut_from).
bool cut_from(uint64_t len, Made& made, vicious_gpu_piece& out, uint64_t want[2]) {
    return staging_cut_from(staging(), len, made, out, want);
}

// Why a taken buffer's or a buffer object's bytes go up from title memory.
enum class Upload {
    // Its initial data, or a write lock closed before its copy was made (a
    // buffer object: its first use).
    First = 0,
    // A write lock closed.
    Written = 1,
    // A readback object's CPU write, found at a lock's close (readbacks,
    // which counts it).
    Readback = 2,
};

// No upload memory could be made for the copy's upload: its bytes did not go
// up (counted; said once).
void no_upload(Shadow* s) {
    if (s->uploaded) {
        vicious_gpu_bufobj_no_upload();
    } else if (owned_uploads_[4].fetch_add(1, RELAXED) == 0) {
        logf(Level::Warn, TARGET, "taken buffer: its bytes could not go up to its copy, no upload buffer start={:#x} len={}",
             s->start, s->len);
    }
}

// The bytes of title memory under the copy (a taken buffer's, a buffer
// object's), now, into the piece cut for them, queued for the next
// submission: with sends_lock_ held (the same section that cut the piece).
void upload_held(const vicious_gpu_piece& piece, const ShadowRef& s, Upload why) {
    size_t len = size_t(s->len);
    uint8_t* into = piece.data;
    const uint8_t* title = reinterpret_cast<const uint8_t*>(s->start);
    if (s->uploaded) {
        uint32_t sent = why == Upload::First ? 0 : 1;
#ifdef VICIOUS_DIAGNOSTICS
        // Diagnostics builds' check hashes what goes up: read beside, not
        // from the upload memory (write-combined).
        std::vector<uint8_t> beside(len);
        if (!read_title(title, beside.data(), len)) std::fill(beside.begin(), beside.end(), uint8_t(0));
        std::memcpy(into, beside.data(), len);
        vicious_gpu_bufobj_sent(s->uploaded.get(), sent, beside.data(), len);
#else
        if (!read_title(title, into, len)) std::memset(into, 0, len);
        vicious_gpu_bufobj_sent(s->uploaded.get(), sent, into, len);
#endif
    } else {
        // A readback object: what goes up is what the layer left on the card,
        // hashed beside (the upload memory is write-combined).
        if (s->readback) {
            std::vector<uint8_t> beside(len);
            if (!read_title(title, beside.data(), len)) std::fill(beside.begin(), beside.end(), uint8_t(0));
            std::memcpy(into, beside.data(), len);
            readbacks_sent_up(*s->readback, beside.data(), len);
        } else if (!read_title(title, into, len)) {
            // A page not readable reads as zeros.
            std::memset(into, 0, len);
        }
        if (why != Upload::Readback) {
            size_t i = size_t(why) * 2;
            owned_uploads_[i].fetch_add(1, RELAXED);
            owned_uploads_[i + 1].fetch_add(len, RELAXED);
        }
    }
    OwnedSend send;
    send.copy = s;
    send.upload = Com<ID3D12Resource>(static_cast<ID3D12Resource*>(piece.buffer));
    send.offset = piece.offset;
    send.len = len;
    send.arena = piece.arena;
    sends_.push_back(std::move(send));
    owned_waiting_.store(true, std::memory_order_release);
}

// VICIOUS_COPY_SLABS: the first upload of a copy in a reused card piece of
// bytes (cut in piece, bytes long): with title, the title's bytes for the
// copy's length as upload_held sends them (its hashes and counts included),
// then zeros to the piece's end; else zeros only. With sends_lock_ held.
void slab_fill_held(const vicious_gpu_piece& piece, const ShadowRef& s, bool title, uint64_t bytes) {
    uint64_t len = std::min(s->len, bytes);
    if (title) {
        size_t before = sends_.size();
        upload_held(piece, s, Upload::First);
        std::memset(piece.data + len, 0, size_t(bytes - len));
        if (before < sends_.size()) sends_[before].len = bytes;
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

// The bytes of title memory under the copy, now, into upload memory that goes
// to the copy on the card ahead of the next submission's lists
// (shadow_owned_sends). The piece is cut, the bytes read and the upload queued
// in one section of sends_lock_: a later upload holds later bytes, whichever
// threads make them. Upload memory is made with the lock let go (staging):
// the submitting thread waits for this lock.
void owned_upload(const ShadowRef& s, Upload why) {
    Made made;
    for (;;) {
        std::unique_lock sends(sends_lock_);
        vicious_gpu_piece piece;
        uint64_t want[2] = {0, 0};
        if (cut_from(s->len, made, piece, want)) {
            upload_held(piece, s, why);
            sends.unlock();
            // (Made for another length: dropped unlocked.)
            return;
        }
        sends.unlock();
        made.reset();
        made.at = vicious_gpu_staging_make(staging(), want[0], int32_t(want[1]));
        if (!made.at) {
            no_upload(s.get());
            return;
        }
    }
}

// ---- how lookup makes a copy

// How lookup makes a title buffer's copy: decided under the table's read
// lock, made with no lock held.
struct Plan {
    enum Kind {
        // A buffer object in its class (bufobj): its copy
        // (shadow_uploaded_copy), to which title memory's bytes go up ahead
        // of the next submission.
        Uploaded,
        // Memory the GPU owns (regions' owned): a copy in the card's memory
        // and nothing else (shadow_owned_copy).
        Owned,
        // The title's graphics heap while it is fed (heapfeed): the fed
        // heap's copy, which the heap's title buffer [from, to) is made and
        // filled as if it is not yet (fed_for).
        Fed,
        // Any other title memory: a copy of its own (shadow_mirrored).
        Mirrored,
    } kind = Mirrored;
    ObjectRef object;
    uint64_t from = 0, to = 0;
};

// What lookup read of a table entry when it decided its Plan: the copy made
// is stored only in an entry that is still so.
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

// VICIOUS_ONE_MAKER=1: an answer of lookup after a wait for another thread's
// making (made: this thread made a copy after all), and whether it holds the
// asked range (must; the fed heap's copy holds its heap).
void waited_note(bool waited, Shadow* copy, uint64_t address, uint64_t end, bool made) {
    if (waited) copyslab_after_wait(made, copy->fed || (copy->start <= address && end <= copy->start + copy->len));
}

// A copy lookup made and did not store, let go with no lock of the table held
// (counted, diagnostics builds). The fed heap's copy is not lost: the feed
// holds it. beaten: another thread stored a copy first (else the entry
// changed).
void lost(ShadowRef copy, bool beaten) {
#ifdef VICIOUS_DIAGNOSTICS
    if (!copy->fed) lost_.fetch_add(1, RELAXED);
#endif
    // VICIOUS_HOST_STALL / VICIOUS_ONE_MAKER: counted in release builds too,
    // and the drop timed (a copy whose last reference this is goes now).
    if (!copy->fed) {
        vicious_gpu_hoststall_copy_lost();
        copyslab_copy_lost(beaten);
    }
    constexpr uint32_t COPY_LOST = 11;
    uint64_t timed = vicious_gpu_hoststall_begin(COPY_LOST, copy->len);
    copy = {};
    if (timed) vicious_gpu_hoststall_end(timed);
}

// The fed heap's copy for the title buffer [start, start + len) of the
// graphics heap, made and filled if it is not yet (heapfeed's fill) as the
// copy of the heap's title buffer [from, to). None where the heap is not fed,
// or the card buffer is made and does not hold the buffer: the buffer then
// has a copy of its own.
//
// Made with no lock of the table held, under a lock of its own: it is made
// once a run, and two threads would each make a card buffer of the heap's
// size and the upload memory of its first fill.
ShadowRef fed_for(uint64_t start, uint64_t len, uint64_t from, uint64_t to) {
    static std::mutex making_lock;
    std::unique_lock<std::mutex> making;
    {
        ViewHoldSub t(ViewHold::FedLock);
        making = std::unique_lock(making_lock);
    }
    if (!heapfeed_feeding(start, len)) return {};
    if (ShadowRef fed = heapfeed_holding(start, len)) return fed;
    if (heapfeed_made()) {
        heapfeed_beside(start, len);
        return {};
    }
    // VICIOUS_REBAR_HEAP (Hydrogen phase 8.1b.4b): the heap in a GPU upload
    // heap, the title's bytes written into it at the title's announcements;
    // where the device has none or it cannot be made, as before.
    if (heapfeed_rebar_wanted()) {
        if (ShadowRef mapped = shadow_fed_copy(from, to - from, true); mapped && heapfeed_fill(mapped)) return mapped;
        heapfeed_rebar_failed();
    }
    // VICIOUS_NATIVE_PLACE: the heap's own memory, in place, where it can be;
    // nothing is fed then.
    if (ShadowRef placed = nativeplace_fed(from, to - from); placed && heapfeed_placed(placed)) return placed;
    ShadowRef fed = shadow_fed_copy(from, to - from);
    if (fed && heapfeed_fill(fed)) return fed;
    ShadowRef filled = heapfeed_holding(start, len);
    if (!filled)
        heapfeed_refused(start, len, "its card buffer, or upload memory for its first fill, could not be made");
    // What was made and not filled goes with the lock let go.
    making.unlock();
    fed = {};
    return filled;
}

ShadowRef loose(uint64_t address, uint64_t end, bool unsized_ask, std::string_view file, uint32_t line);

// An ask that no registered title buffer holds (the table as the lookup read
// it, let go here first): no copy in the first 64 KiB, else the window
// outside buffers (loose).
ShadowRef missed(TableRead& table, uint64_t address, uint64_t end, uint64_t len, std::string_view file,
                 uint32_t line) {
#ifdef VICIOUS_DIAGNOSTICS
    // The miss count (bufobj): an ask in the two heaps that finds no
    // registered object, and whether it begins inside a registered buffer and
    // ends beyond it.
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
    // An ask in the first 64 KiB, which nothing maps (one run: a window at 0
    // refreshed 2.2 times a frame, 15 ms, reaching a thread's stack at
    // 0x10000; a refresh of 0x0+0x20).
    if (address < NULL_PAGE) {
#ifdef VICIOUS_DIAGNOSTICS
        say_null_ask(address, len, file, line);
#endif
        null_asks_.fetch_add(1, RELAXED);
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

// shadow_find by the table of title buffers.
//
// The table's lock protects the table; the host's calls that make a copy are
// made with no lock of the table held, since every recording thread's find
// waits for its write lock. So an ask that finds no copy decides what to make
// under the read lock (Plan, Seen), makes it with no lock held, and stores it
// under the write lock with the entry looked up again: if the buffer that
// holds the ask, its end or its class changed meanwhile, it starts over; if
// another thread stored a usable copy first, that one is the answer. A copy
// made and not stored is dropped with the table let go; no submission named
// it, so it is not retired. What its making counted (the host's account of
// its memory, the copies alive, the bytes of copies in the card's memory, the
// small copies) its drop takes back (~Shadow).
ShadowRef lookup(uint64_t address, uint64_t len, uint64_t end, std::string_view file, uint32_t line) {
    // Upload memory made for a copy's first upload (first_sends), carried to
    // the next try; what is left of it is dropped with no lock held.
    Made upload;
    // VICIOUS_ONE_MAKER=1: this ask waited for another thread's making of the
    // copy (its answer is then checked: copyslab's after_wait).
    bool waited = false;
    for (;;) {
        // Most asks find the buffer's copy made and its class as it was:
        // under the read lock, which all recording threads share. Else what to
        // make is decided there.
        Key key;
        Seen seen;
        Plan plan;
        KeptAnswer* to_keep = nullptr;
        {
            std::optional<TableRead> table;
            {
                // (VICIOUS_VIEW_HOLD / VICIOUS_BUFFER_AHEAD: timed; off, none.)
                ViewHoldSub t(ViewHold::TableRead);
                table.emplace(std::source_location::current());
            }
            Buffers& map = table->map();
            auto span = holding_span(map, address, end);
            if (!span) return missed(*table, address, end, len, file, line);
            auto [k, from, until] = *span;
            key = k;
            Entry& entry = map.at(key);
            if (entry.shadow) {
                Shadow* shadow = entry.shadow.get();
                // The fed heap, which is no buffer object's: its copy stands
                // until the table is opened, and the thread keeps the answer
                // (the count is the table's as read under the read lock).
                if (!entry.object && shadow->fed) {
#ifdef VICIOUS_DIAGNOSTICS
                    kept_asks_[1].fetch_add(1, RELAXED);
#endif
                    to_keep = new KeptAnswer{opened_.load(std::memory_order_acquire), from, until, entry.end,
                                             entry.shadow};
                }
                bool answer = false;
                if (entry.object && entry.object.in_class()) {
                    // A buffer object in its class: its copy as made.
                    answer = true;
                } else if (entry.object && shadow->uploaded) {
                    // One that left its class: once its uploaded copy is
                    // replaced (below), the mirrored copy.
                } else if (shadow_place_stale(shadow)) {
                    // Title memory in place whose addresses show other pages
                    // now: made again (below), the old one replaced.
                } else {
                    note_small(shadow);
                    answer = true;
                }
                if (answer) {
                    ShadowRef out = entry.shadow;
                    table->unlock();
                    if (to_keep) keep(to_keep);
                    waited_note(waited, out.get(), address, end, false);
                    return out;
                }
            }
            uint64_t bytes = entry.end - key.first;
            if (entry.object && entry.object.in_class()) {
                // A buffer object in its class: its copy is made at its first
                // use, and title memory's bytes go up to it ahead of the next
                // submission. Once it has left the class: its copy goes (the
                // lists and views holding it keep it) and another is made as
                // for any title buffer.
                plan.kind = Plan::Uploaded;
                plan.object = entry.object;
            } else if (regions_owned(size_t(key.first), size_t(bytes))) {
                plan.kind = Plan::Owned;
            } else if (regions_in_graphics_heap(size_t(key.first), size_t(key.first + bytes)) &&
                       heapfeed_feeding(key.first, bytes)) {
                // The title's graphics heap, whatever the size: fed in the
                // card's memory, another title buffer inside it sharing its
                // copy. While the card buffer is not yet made, the heap's own
                // title buffer is what is fed, whichever buffer of the heap is
                // asked for first (heap_buffer).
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
        // VICIOUS_ONE_MAKER: one maker per copy. With 1, a thread that plans a
        // copy another thread is making waits for that making to end and asks
        // again; the maker holds maker until its copy is stored or lost (the
        // end of this pass). The fed heap has a lock of its own (fed_for).
        std::optional<SlabMaker> maker;
        if (plan.kind != Plan::Fed) {
            size_t object = size_t(seen.object.get());
            if (!copyslab_turn(key.first, seen.end, object, seen.in_class, maker)) {
                waited = true;
                continue;
            }
        }
        // Made with no lock held.
        ShadowRef copy;
        {
            ViewHoldSub t(ViewHold::Create);
            switch (plan.kind) {
            case Plan::Uploaded: copy = shadow_uploaded_copy(plan.object); break;
            case Plan::Owned: copy = shadow_owned_copy(key.first, bytes, false); break;
            case Plan::Fed:
                copy = fed_for(key.first, bytes, plan.from, plan.to);
                if (!copy) copy = shadow_mirrored(key.first, bytes);
                break;
            case Plan::Mirrored:
                // VICIOUS_NATIVE_PLACE: the title's own memory where it can be.
                copy = nativeplace_copy(key.first, bytes);
                if (!copy) copy = shadow_mirrored(key.first, bytes);
                break;
            }
        }
        if (!copy) return {};
        // Whether no upload memory could be made for its first upload: it is
        // stored without one.
        bool no_memory = false;
        bool again = false;
        // Stored under the write lock, the entry found again.
        for (;;) {
            std::optional<TableWrite> table;
            {
                ViewHoldSub t(ViewHold::TableWrite);
                table.emplace(std::source_location::current());
            }
            Buffers& map = table->map();
            Entry* entry = nullptr;
            if (auto k = holding(map, address, end); k && *k == key) {
                Entry& e = map.at(key);
                if (seen.holds(e)) entry = &e;
            }
            if (!entry) {
                table->unlock();
                lost(std::move(copy), false);
                again = true;
                break;
            }
            // An uploaded copy of a buffer object that left its class is
            // replaced; any other copy another thread stored is the answer.
            bool stale = entry->shadow && ((!seen.in_class && entry->shadow->uploaded) ||
                                           shadow_place_stale(entry->shadow.get()));
            if (!stale && entry->shadow) {
                ShadowRef shadow = entry->shadow;
                table->unlock();
                lost(std::move(copy), true);
                note_small(shadow.get());
                waited_note(waited, shadow.get(), address, end, true);
                return shadow;
            }
            // A taken buffer whose title memory holds bytes the CPU wrote (read
            // here: a close may have said so since the plan) and a buffer
            // object: their bytes go up once, ahead of the next submission,
            // queued before another thread can find the copy.
            bool title_first = bool(copy->uploaded) || (entry->taken && entry->upload && copy->taken);
            // VICIOUS_COPY_SLABS: a reused card piece is filled whole by the
            // first upload: the title's bytes where they go up, else zeros (a
            // committed copy starts zeroed).
            std::optional<uint64_t> fill = copy->slab_fill();
            bool first = title_first || fill.has_value();
            // The upload lock taken for a copy's first upload, with the piece
            // of upload memory cut for it: under the table's write lock, before
            // the copy is stored in the table and before that lock is let go.
            // Another thread finds the copy only once the table is let go, so
            // its next submission (shadow_owned_sends) waits for this lock and
            // takes the upload, and a close's upload of the copy queues behind
            // it, with later bytes. A submission asks first whether any upload
            // waits: told so here, before the table is let go.
            //
            // The piece is cut here, before anything is stored: where upload
            // memory must be made first, nothing is stored, both locks are let
            // go while it is made and the store is tried again with it, so
            // that the copy is never in the table while its first upload is not
            // queued and the upload lock is free.
            //
            // The one place the two locks nest, in this order. Nothing done
            // under the upload lock takes the table's lock, waits for a thread
            // that holds it, or makes memory on the host. Its cost: the table's
            // write lock, which every recording thread's find waits for, is
            // held while this waits for an upload under way on another thread
            // (a cut and a read of title memory), at a copy's first use only;
            // this copy's own bytes are read with the table let go.
            std::unique_lock<std::mutex> sends;
            vicious_gpu_piece piece{};
            if (first && !no_memory) {
                sends = std::unique_lock(sends_lock_);
                uint64_t want[2] = {0, 0};
                if (cut_from(fill.value_or(copy->len), upload, piece, want)) {
                    owned_waiting_.store(true, std::memory_order_release);
                } else {
                    // Nothing stored: both locks let go while it is made.
                    sends.unlock();
                    table->unlock();
                    upload.reset();
                    ViewHoldSub t(ViewHold::UploadAlloc);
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
            table->unlock();
            if (sends.owns_lock()) {
                ViewHoldSub t(ViewHold::Copy);
                if (fill) {
                    slab_fill_held(piece, copy, title_first, *fill);
                    sends.unlock();
                    copyslab_card_filled(fill);
                } else {
                    upload_held(piece, copy, Upload::First);
                    sends.unlock();
                }
            } else if (first) {
                if (fill) copyslab_card_filled(std::nullopt);
                if (title_first) no_upload(copy.get());
            }
            if (old) shadow_retire(std::move(old));
            if (copy->card) shadow_carded_push(copy.get());
            placeline_note(copy.get());
            note_small(copy.get());
            waited_note(waited, copy.get(), address, end, true);
            return copy;
        }
        if (again) continue;
    }
}

// The window outside buffers for [address, end), made on first use.
ShadowRef loose(uint64_t address, uint64_t end, bool unsized_ask, [[maybe_unused]] std::string_view file,
                [[maybe_unused]] uint32_t line) {
    std::unique_lock<std::mutex> map;
    {
        ViewHoldSub t(ViewHold::WindowsLock);
        map = std::unique_lock(loose_lock_);
    }
    auto [start, len] = window_of(address, end, WINDOW);
    // A window that would begin in the first 64 KiB, for an ask above it
    // (NULL_PAGE): none either. One run refused every ask below 0x10000 and
    // still had the window at 0 (1.3 refreshes a frame, 5.6 MB, 4.6 ms): an
    // ask at 0x10000 or a little above, outside every buffer, makes the 4 MiB
    // window from 0 all the same. Such asks come from the directory of title
    // memory by address (byaddress), which makes a copy for a 64 KiB page a
    // shader reached by a raw address (the structure builder's stages reached
    // page 0x10000) and asks for the page's start without a length; on Wine
    // 0x10000 holds a thread's stack ("a copy of title memory spans a guard
    // page ... copy=0x0+0x400000 region=0x11000").
    if (start < NULL_PAGE) {
        map.unlock();
#ifdef VICIOUS_DIAGNOSTICS
        say_null_ask(address, end - address, file, line);
#endif
        null_asks_.fetch_add(1, RELAXED);
        return {};
    }
    // Under the lock, with the handing out: see shadow_let_go_idle.
    auto note = [&](Shadow* s) {
        note_used(s->used);
        fetch_min(s->asked[0], address);
        fetch_max(s->asked[1], end);
        if (unsized_ask) s->unsized_asks.fetch_add(1, RELAXED);
    };
    if (auto it = loose_.find({start, len}); it != loose_.end()) {
        note(it->second.get());
        return it->second;
    }
    // Memory the GPU owns: a window of its own in the card's memory, kept for
    // the run. Outside buffers there it shows bytes no buffer's copy shares
    // (said once: no such ask is expected, the title's pool holds buffer and
    // texture objects only).
    if (regions_owned(size_t(start), size_t(len))) {
        regions_refused(RegionRefused::Window, size_t(address), size_t(end - address));
        ShadowRef s = shadow_owned_copy(start, len, true);
        if (!s) return {};
        note(s.get());
        loose_.emplace(std::make_pair(start, len), s);
        stage_changed(start, start + len);
        return s;
    }
    // Partly over a taken buffer (wcheap): mirrored as any window, its bytes
    // there title memory's (counted, and said).
    if (regions_touches_taken(size_t(start), size_t(len)))
        regions_window_over_taken(size_t(address), size_t(end - address), size_t(start), size_t(len), file, line);
    // Mapped in the card's memory, with room (WINDOW_MAPPED_MOST).
    ShadowRef s = shadow_window_copy(start, len);
    if (!s) return {};
#ifdef VICIOUS_DIAGNOSTICS
    if (vicious_gpu_bufobj_counts_miss(size_t(address))) padded::window_made();
#endif
    note(s.get());
    loose_.emplace(std::make_pair(start, len), s);
    stage_changed(start, start + len);
    // Not under the windows' lock: the mover's lock is taken before it.
    map.unlock();
    placeline_note(s.get());
    return s;
}

// shadow_find, with the copy as the calling thread has it: kept set to the
// thread's kept answer that gives it (nothing returned), else the copy
// counted on itself.
ShadowRef found_impl(uint64_t address, uint64_t len, std::string_view file, uint32_t line, KeptAnswer*& kept_out) {
    kept_out = nullptr;
    uint64_t span = std::max<uint64_t>(len, 1);
    if (address > UINT64_MAX - span) return {};
    uint64_t end = address + span;
    // A piece's address (pieces): its buffer's host copy object.
    if (pieces_holds(address, len)) return pieces_answer(address, file, line);
#ifdef VICIOUS_DIAGNOSTICS
    // An address of the streaming allocator's arena reaching the card with no
    // piece: answered as any title memory, and counted with its asker.
    if (vicious_gpu_pager_in_arena(size_t(address), 1)) pieces_arena_asked(address, file, line);
#endif
    // The fed heap, asked about by the thread before, the table as it was
    // then: the same copy, with no lock taken.
    if (KeptAnswer* k = kept(address, end)) {
#ifdef VICIOUS_DIAGNOSTICS
        kept_asks_[0].fetch_add(1, RELAXED);
#endif
        kept_out = k;
        return {};
    }
    // Not answered: the answers the table's change has ended go, with their
    // copies, whatever this ask finds.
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
    // The end of an entry this one replaces under the same key, if longer:
    // its range is told changed too.
    uint64_t told = end;
    {
        TableWrite table;
        Buffers& map = table.map();
        // Another buffer registered over a buffer object in its class: its
        // entry is not the object's (counted, must be 0).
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
        // The buffer answers for its range from now on (and the one it
        // replaced no more for its own). Told under the lock, as every other
        // change is: no find sees the new map with the old count.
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

}  // namespace

// ---- finding copies

ShadowRef shadow_find(uint64_t address, uint64_t len, std::string_view file, uint32_t line) {
    KeptAnswer* k = nullptr;
    ShadowRef s = found_impl(address, len, file, line, k);
    if (k) return k->copy;
    return s;
}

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

std::optional<uint64_t> shadow_zeros() {
    static const std::optional<uint64_t> zeros = []() -> std::optional<uint64_t> {
        // A committed resource starts zeroed.
        if (!vicious_gpu_host_present()) return std::nullopt;
        uint8_t* data = nullptr;
        auto* buffer = static_cast<ID3D12Resource*>(vicious_gpu_host_shared_buffer(POOL_COPIES, NULL_PAGE, &data));
        if (!buffer) return std::nullopt;
        static const char NAME[] = "zeros for views at a null address";
        vicious_gpu_name(buffer, NAME, sizeof NAME - 1);
        // Kept for the run (the reference is never let go).
        return buffer->GetGPUVirtualAddress();
    }();
    return zeros;
}

// The bytes from base a buffer view described as [base, base + width) is
// found by, the view's elements ending at read_end: width, or the size of the
// buffer registered at base where the description pads it.
//
// The title describes the placed views of its vertex and index buffers with
// the buffer's count x stride rounded up to 16 B (desc_create_buffer_srv_r16_q
// 0x1415E6C70, desc_create_buffer_srv_raw_q 0x144EC5A70; gbuf_create_resource
// 0x14006DC20 sizes their API resource so too), while their memory is count x
// stride, allocated on 16 B, and such a buffer with no API resource is
// registered with count x stride (bufobj). The view's elements end inside
// count x stride; the 4 to 12 bytes past it are the allocation's alignment.
// Found by the padded width, no registered buffer held the view and the
// lookup made a window outside buffers over it. So when no registered buffer
// holds [base, base + width), width is the longest buffer at base rounded up
// to 16 B and the view's elements end inside that buffer, the view is that
// buffer's.
uint64_t shadow_view_extent(uint64_t base, uint64_t width, uint64_t read_end) {
    if (width == 0 || width % 16 != 0) return width;
    if (base > UINT64_MAX - width) return width;
    uint64_t end = base + width;
    // (A kept answer: a registered buffer holds it.)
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
        // Another buffer registered in the bytes the cut leaves out: they would
        // not be the allocation's alignment (must be 0).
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

// A title buffer exists at start (len bytes). Inside the title's creation of
// a buffer the write-combined heap gives to the GPU (wcheap's registering),
// it is taken here, before anything can ask for its copy: a copy of another
// title buffer still registered over its bytes (the buffer that had the
// address before, kept past its release) is let go first, and windows outside
// buffers already over it are counted (RegionRefused::WindowBefore). Inside
// the creation of a buffer object of bufobj this registration is the
// object's, and other title buffers still registered over its bytes are let
// go the same way.
void shadow_register(size_t resource, uint64_t start, uint64_t len) {
    insert(resource, start, len, wcheap_registering(size_t(start), size_t(len)));
}

// The buffer object (bufobj), which no resource of the API registered inside
// its creation, at the creation's return: with count x stride, under no
// resource (key 0).
void shadow_register_object(const ObjectRef& object) {
    Registered r;
    r.kind = Registered::Uploaded;
    r.object = object;
    insert(0, object.start(), object.len(), std::move(r));
}

// Whether a registered title buffer shares a byte with [start, start + len).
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

// The title released it; lists that still hold its copy keep it alive.
void shadow_unregister(size_t resource, uint64_t start) {
    ShadowRef gone;
    ObjectRef object;
    {
        TableWrite table;
        Buffers& map = table.map();
        auto it = map.find(Key{start, resource});
        if (it == map.end()) return;
        // Another buffer or a window answers for its range from now on (told
        // under the lock).
        stage_changed(start, it->second.end);
        gone = std::move(it->second.shadow);
        object = std::move(it->second.object);
        map.erase(it);
    }
}

// The buffer object (bufobj) is released, or another creation took its
// memory: its entries go, however they were registered, with their copies,
// which the lists and uploads that hold them keep alive.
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

// A write lock on the buffer object closed: the whole object goes up from
// title memory to its copy, ordered before the next submission
// (shadow_owned_sends); before its first use nothing does (that use reads
// title memory). True: sent; false: before its use.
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

// The taken buffer at start (wcheap) closed a write lock: the whole buffer
// goes up from title memory to its copy, ordered before the next submission
// (shadow_owned_sends), or when the copy is made if it is not yet. True
// if it went up now, false if it waits for the copy, nullopt if no taken
// buffer is registered there.
std::optional<bool> shadow_taken_written(uint64_t start) {
    // Its copy made, as at most closes: found with the table left as it is.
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

// The readback object at start (readbacks) holds a CPU write found at a
// lock's close: the whole object goes up from title memory to its copy ahead
// of the next submission, or when the copy is made if it is not yet. True if
// it went up now.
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

// The taken buffer at start is released (wcheap): out of the table with its
// copy, which the lists that hold it keep alive. Whether one was there.
bool shadow_let_go_taken(uint64_t start) {
    std::vector<ShadowRef> gone;
    bool any = false;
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
            any = true;
            stage_changed(start, it->second.end);
            if (it->second.shadow) gone.push_back(std::move(it->second.shadow));
            map.erase(it);
        }
    }
    for (ShadowRef& s : gone) shadow_retire(std::move(s));
    return any;
}

// ---- the uploads waiting

bool shadow_owned_sends_waiting() { return owned_waiting_.load(std::memory_order_acquire); }

// The uploads waiting, in the order they were made, taken by submission
// number: the caller copies each ahead of the submission's lists and retires
// the upload buffers of their own once they are on the queue. The arenas they
// were cut from are used again once that submission has finished.
std::vector<OwnedSend> shadow_owned_sends(uint64_t number) {
    std::lock_guard g(sends_lock_);
    owned_waiting_.store(false, std::memory_order_release);
    std::vector<OwnedSend> out;
    out.swap(sends_);
    for (const OwnedSend& s : out)
        if (s.arena >= 0) vicious_gpu_staging_taken(staging(), s.arena, number);
    return out;
}

std::array<uint64_t, 5> shadow_owned_uploads() {
    std::array<uint64_t, 5> out{};
    for (size_t i = 0; i < 5; i++) out[i] = owned_uploads_[i].load(RELAXED);
    return out;
}

// ---- the windows' life

// Lets go of the copies of windows outside buffers that nothing names any
// more. They were never freed, and the world's streaming keeps asking for new
// ones: 648 windows (2.8 GB) when the cutscene began, 974 (4.3 GB) eight
// minutes later. A window goes when
// - only the table of windows holds its copy: no list not yet reset reads or
//   writes it, no pass over the heap keeps its range, no submission is
//   comparing it;
// - only the copy holds its host buffer: no descriptor slot views it (a slot
//   keeps the buffer it views), so no draw can read it through a slot made
//   earlier;
// - nothing asked for it for the idle time and IDLE_FRAMES frames.
//
// The next read of that memory makes a new copy and copies the window again.
// Called before a submission starts, by the thread that submits.
void shadow_let_go_idle() {
    // VICIOUS_PLACE_MOVE: once a frame, here (before a submission starts).
    placeline_mover();
    constexpr uint64_t IDLE_FRAMES = 4;
    std::vector<ShadowRef> gone;
    {
        // Held from the look to the removal: loose hands a copy out under the
        // same lock, so none is handed out in between.
        std::lock_guard g(loose_lock_);
        if (loose_.empty()) return;
        uint64_t idle_ms = vicious_gpu_cardmem_card_line_idle_ms(vicious_gpu_host_ram_idle_ms());
        for (auto it = loose_.begin(); it != loose_.end();) {
            Shadow* s = it->second.get();
            // A window of memory the GPU owns holds its bytes alone: kept.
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
        // Nothing runs now and nothing names it: freed at once unless a
        // submission is running after all.
        shadow_retire(std::move(s));
    }
}

namespace {

// Of windows outside buffers (each copy once): how many there are and their
// bytes; those something holds beside their table (a list not yet reset, a
// pass over the heap, a numbering of byaddress) and their bytes; those a view
// slot shows (a slot keeps the buffer it views) and their bytes. The last two
// are what shadow_let_go_idle leaves however long nothing asked for them.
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

}  // namespace

// Every build's memory line, once a minute and at the first report: the
// process's memory beside what of the layer's grows with the time played and
// what keeps it (a run whose memory grows for hours says here which of these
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
    std::array<uint64_t, 6> numbered = byaddr_held();
    uint64_t started = vicious_gpu_started(), finished = vicious_gpu_finished();
    logf(Level::Info, TARGET,
         "memory: process {} MB private and resident; host copies of title memory {} alive {} MB; placed textures "
         "kept {}; snapshot buffers kept {} MB; submissions started and not finished {}; objects waiting for one to "
         "finish {}",
         vicious_gpu_host_private_resident() >> 20, shadow_live_[0].load(RELAXED),
         shadow_live_[1].load(RELAXED) >> 20, vicious_gpu_resource_placed_textures(), kept_bytes >> 20,
         started > finished ? started - finished : 0, vicious_gpu_host_retired_waiting());
    logf(Level::Info, TARGET,
         "  windows of title memory outside buffers {} alive {} MB ({} MB mapped in the card's memory), {} of them {} "
         "MB held beside their table, {} of them {} MB shown by a view slot, {} let go so far {} MB",
         windows[0], windows[1] >> 20, shadow_mapped_[0].load(RELAXED) >> 20, windows[2], windows[3] >> 20, windows[4],
         windows[5] >> 20, shadow_let_go_[0].load(RELAXED), shadow_let_go_[1].load(RELAXED) >> 20);
    logf(Level::Info, TARGET,
         "  copies numbered for shaders that read title memory by address {} alive {} MB, {} of them {} MB named by "
         "none lately, {} held by nothing else let go so far {} MB",
         numbered[0], numbered[1] >> 20, numbered[2], numbered[3] >> 20, numbered[4], numbered[5] >> 20);
}

// For ramacct (VICIOUS_RAM_ACCOUNT) and ramkeep: host copies alive and the
// title bytes they copy, small copies alive, mapped windows' bytes alive /
// made / left in the PC's memory, windows let go and their bytes, and the
// snapshot pool's buffers and bytes.
std::array<uint64_t, 10> shadow_ram_figures() {
    auto [pooled, pool_bytes] = shadow_pool_figures();
    return {shadow_live_[0].load(RELAXED),    shadow_live_[1].load(RELAXED),    shadow_small_[0].load(RELAXED),
            shadow_mapped_[0].load(RELAXED),  shadow_mapped_[1].load(RELAXED),  shadow_mapped_[2].load(RELAXED),
            shadow_let_go_[0].load(RELAXED),  shadow_let_go_[1].load(RELAXED),  pooled,
            pool_bytes};
}

// VICIOUS_RAM_TRIM=1 (ramkeep): the snapshot pool's buffers given back to the
// system (taken out under the pool's lock, freed outside it); the next
// snapshots allocate again. Returns the bytes given back.
uint64_t shadow_ram_trim_pool() { return shadow_pool_trim(); }

#ifdef VICIOUS_DIAGNOSTICS
// For the alias pool's line (regions' log_pool): the copies of memory the GPU
// owns that start in [from, to) and are not taken buffers', each once: its
// title memory (start, length) and whether it is a window outside buffers.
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

// For the memory line: the windows let go since the start and their bytes,
// and of the bytes of the windows alive, how many lie between the lowest and
// the highest address ever asked for in each.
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

// For the memory line, of the windows alive: the bytes of their pages ever
// copied from title memory (the rest of each window is memory the host zeroed
// and nothing read: what a window made no bigger than what is read would not
// hold); the windows a descriptor slot shows and their bytes (they stay until
// the title writes the slot again); the windows a list or a pass over the
// heap holds and their bytes; and the windows asked for without a length
// (root views) and their bytes.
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

// For the memory line: host copies alive and their bytes, of them the windows
// of memory outside buffers and their bytes, and the snapshot buffers kept for
// reuse and the bytes they reserve.
std::array<uint64_t, 6> shadow_memory() {
    uint64_t windows = 0, window_bytes = 0;
    {
        std::lock_guard g(loose_lock_);
        // Each copy once: a window may stand under several keys.
        std::unordered_set<Shadow*> seen;
        for (auto& [key, s] : loose_)
            if (seen.insert(s.get()).second) window_bytes += s->len;
        windows = seen.size();
    }
    auto [kept, kept_bytes] = shadow_pool_figures();
    return {shadow_live_[0].load(RELAXED), shadow_live_[1].load(RELAXED), windows, window_bytes, kept, kept_bytes};
}

// For the memory line: the bytes of title memory the windows alive lie over
// (each byte once), beside the windows' own bytes in shadow_memory: the
// difference is memory that is in more than one window, which is copied once
// for each.
uint64_t shadow_window_cover() {
    std::lock_guard g(loose_lock_);
    return cover(loose_.begin(), loose_.end());
}

// The diagnostics report's line of the kept answers and the lost copies.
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

// The windows outside buffers alive whose lowest ask lies in the two heaps,
// and their bytes.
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

}  // namespace

// The frame line of shadow_view_extent and of the windows outside buffers in
// the two heaps.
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

// ---- VICIOUS_PLACE_MOVE (placeline): a copy left in the PC's memory let go
// from its table, to be made again (on the card) at its next ask, as a copy
// replaced is (lookup's stale copy, shadow_let_go_idle).

// Whether a copy of bytes left in the PC's memory would now be made on the
// card by its caps (CARD_MOST, WINDOW_MAPPED_MOST) and the host (the line is
// the caller's); only plain mirrored copies and windows.
bool shadow_place_can_move(Shadow* copy, uint64_t bytes) {
    if (copy->owned || copy->fed || copy->card || copy->mapped || copy->uploaded || copy->readback) return false;
    if (!vicious_gpu_host_present()) return false;
    if (copy->window) return shadow_mapped_[0].load(RELAXED) + bytes <= WINDOW_MAPPED_MOST;
    return bytes >= CARD_LEAST && bytes < (uint64_t(1) << 30) && vicious_gpu_host_card_ready() &&
           shadow_card_bytes_[0].load(RELAXED) + bytes <= CARD_MOST;
}

// Lets copy go from its table if it is still the copy there: the next ask for
// its memory makes another. Lists and views that hold it keep it (and bring it
// up to date as they asked); the views made on it are made again at their
// next use (stage changed, under the table's lock as lookup and loose call
// it). Whether it was let go.
bool shadow_place_move(Shadow* copy) {
    uint64_t start = copy->start, len = copy->len;
    ShadowRef gone;
    if (copy->window) {
        std::lock_guard g(loose_lock_);
        auto it = loose_.find({start, len});
        if (it == loose_.end() || it->second.get() != copy) return false;
        gone = std::move(it->second);
        loose_.erase(it);
        stage_changed(start, start + len);
        return true;
    }
    TableWrite table;
    Entry* entry = nullptr;
    at_start(table.map(), start, [&](const Key&, Entry& e) {
        if (e.shadow.get() == copy) {
            entry = &e;
            return true;
        }
        return false;
    });
    if (!entry) return false;
    gone = std::move(entry->shadow);
    stage_changed(start, entry->end);
    table.unlock();
    return true;
}

// The copy that stands now for the memory of old (a moved copy), if one was
// made: nothing is made here.
ShadowRef shadow_place_peek(Shadow* old) {
    uint64_t start = old->start, len = old->len;
    if (old->window) {
        std::lock_guard g(loose_lock_);
        auto it = loose_.find({start, len});
        return it == loose_.end() ? ShadowRef() : it->second;
    }
    TableRead table;
    ShadowRef out;
    at_start(table.map(), start, [&](const Key&, const Entry& e) {
        if (e.shadow && e.shadow->start == start && e.shadow->len == len) {
            out = e.shadow;
            return true;
        }
        return false;
    });
    return out;
}

// The sampled compare of a moved copy old with its new copy: up to four pages
// spread over the copy that both copied from title memory and that the title
// wrote after neither copy took them (by the write watch's journal), byte for
// byte (the new copy's CPU side: the staging buffer of a copy on the card,
// the mapped window itself). None: no page can be compared yet (or the memory
// is not write-watched); else (pages compared, pages that differ).
std::optional<std::pair<uint64_t, uint64_t>> shadow_place_compare(Shadow* old, Shadow* fresh) {
    if (old->unwatched() || fresh->unwatched() || !old->data || !fresh->data || fresh->writes_pending())
        return std::nullopt;
    size_t start = size_t(old->start), end = size_t(old->start + old->len);
    size_t base = start / PAGE;
    size_t pages = (end + PAGE - 1) / PAGE - base;
    uint64_t compared = 0, differ = 0;
    std::vector<size_t> sampled;
    for (size_t k = 0; k < 4; k++) {
        size_t page = base + (pages - 1) * k / 3;
        if (sampled.empty() || sampled.back() != page) sampled.push_back(page);
    }
    std::vector<std::pair<size_t, uint64_t>> written;
    for (size_t page : sampled) {
        size_t from = std::max(page * PAGE, start), to = std::min((page + 1) * PAGE, end);
        uint64_t a = 0, b = 0;
        {
            std::scoped_lock l(old->copied_lock, fresh->copied_lock);
            if (page - base < old->copied.size()) a = old->copied[page - base];
            if (page - base < fresh->copied.size()) b = fresh->copied[page - base];
        }
        if (a == 0 || b == 0) continue;
        // The write watch, as every refresh asks it (the journal keeps what it
        // finds for every copy).
        written.clear();
        if (!watch_writes(from, to, written)) continue;
        uint64_t last = 0;
        for (auto [p, w] : written)
            if (p == page) {
                last = w;
                break;
            }
        if (last > std::min(a, b)) continue;
        size_t at = from - start;
        // Both map the whole copy; the CPU side is read, as the snapshot and
        // the compare read it.
        compared++;
        if (std::memcmp(old->data + at, fresh->data + at, to - from) != 0) differ++;
    }
    if (compared == 0) return std::nullopt;
    return std::make_pair(compared, differ);
}

// For device-removed reports: the copy of title memory whose host range
// starts closest below host GPU address va, and where va is in it.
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

}  // namespace vicious::gpu::mirror

using namespace vicious::gpu::mirror;


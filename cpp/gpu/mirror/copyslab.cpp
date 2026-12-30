// Host copies of small title buffers cut from standing heaps, and one maker
// per new copy.
//
// Why: a frame of 100 to 420 ms was a recording thread blocked off the
// processor while it made, at first use, the committed host copy of a small
// title buffer (a committed buffer is the only kind the system hands out
// zeroed). No kernel allocation on a frame thread.
//
// ---- Slabs
//
// Choice: placed buffers in standing heaps, not sub-ranges of large buffers.
// A copy's buffer is bound and viewed at offset 0 everywhere (vertex and
// index views, root views by GPU address, buffer views with FirstElement from
// the title's own offset in the copy, copies of ranges by offset,
// Shadow::host_shape's width bounding views): a sub-range would need its base
// offset added at every one of those places, and a buffer view's FirstElement
// is in elements, so a base offset that is not a multiple of every stride
// used (structured strides of any size, raw views of 16 bytes) cannot be
// expressed at all. A placed buffer is its own resource of exactly today's
// width (the copy's size on 64 KiB), at offset 0, at a 64 KiB-aligned place
// of a heap (the alignment D3D12 places buffers on), so nothing outside
// mirrored changes. Buffers need no aliasing barrier or initialisation
// between submissions (see heaps' Tiles).
//
// - Size classes: whole 64 KiB steps, 64 KiB to 960 KiB (15 classes; a copy
//   of 1 MiB or more may go to the card's memory, shadow's card_for, and
//   is not of these). A piece is a placed buffer of its class's exact size,
//   made once with its heap and mapped once, kept for the run.
// - Heaps of about 4 MiB per class (at least 4 pieces), made by the worker
//   thread vicious-copy-slabs: one per class at start, more when a class's
//   stock falls under a quarter of a heap, up to 256 MB in all.
// - Hand-out (copyslab_take): a free piece popped (no runtime call). A piece
//   given back is zeroed by the worker before it is free again (a committed
//   buffer starts zeroed, and a copy is read where nothing was written); if a
//   class has no zeroed piece, the asking thread zeroes a returned one itself
//   (a memset, no kernel call); with none at all, the copy is committed.
// - Give back (copyslab_give_back, from ~Shadow): through the host's retire,
//   so the piece waits for every submission running at the drop; then it
//   goes to the dirty list only if its resource has no other reference
//   (references = 1: no list, view slot or staged view keeps it); else it is
//   parked and looked at again by the worker, and retired once more when
//   free.
// - Memory type: the PC's (custom heap, write-back CPU pages; shaders read and
//   write it over the bus). These heaps count in the PC's memory shared with
//   the card, not in the card's budget.
// - Copies in the card's memory (copyslab_take_card) have heaps of their own,
//   and get the free piece of the oldest one: what a loading burst filled
//   empties again from the newest on. While the card is near its target such a
//   heap goes back once its pieces lay free for some seconds, as long as the
//   class keeps the free pieces of two others (give_card_heap).
//
// The diagnostics build checks a sample of the pieces for zeroes at hand-out
// and of the copies against the title's bytes after their first update. In
// both builds these are said once if they ever happen: a piece handed to two
// live copies, given back before the submissions it waited for finished, or
// still referenced at hand-out.
//
// ---- One maker
//
// shadow's lookup makes a new copy with no table lock held and drops it if
// another thread stored one first. Here the first thread to plan a copy for
// an entry (start, end, buffer object, class) makes it; another thread that
// plans the same waits until that making ends and asks again (then finds it
// stored). A wait longer than 200 ms gives up and makes. Said once if it ever
// happens: a waiter whose answer does not hold its asked range.
#include "gpu/mirror/shadow.h"

#include <condition_variable>
#include <map>
#include <thread>

namespace vicious::gpu::mirror {

namespace {

constexpr const char* TARGET = "vicious_gpu::copyslab";
constexpr auto RELAXED = std::memory_order_relaxed;

// The standing heaps' bytes at most: the PC's, the card's (pieces in use and
// in stock together).
constexpr uint64_t BOUND = 256ull << 20;
constexpr uint64_t CARD_BOUND = 1024ull << 20;

constexpr uint64_t STEP = 64 << 10;
// Classes 1..=15 (64 KiB to 960 KiB), index class - 1.
constexpr size_t CLASSES = 15;
// About this many bytes a heap.
constexpr uint64_t HEAP_TARGET = 4 << 20;
// hostmem's pool of copies (memory/shared.h Pool::Copies); hoststall's kind
// of a slab heap's making (Kind::SlabHeap) and the slab worker's role
// (C_SLAB_WORKER).
constexpr size_t POOL_COPIES = 2;
constexpr uint32_t HOSTSTALL_SLAB_HEAP = 12;
constexpr uint8_t HOSTSTALL_SLAB_WORKER = 4;

std::optional<size_t> class_of(uint64_t size) {
    if (size == 0 || size % STEP != 0) return std::nullopt;
    size_t c = size_t(size / STEP);
    if (c < 1 || c > CLASSES) return std::nullopt;
    return c - 1;
}

uint64_t class_bytes(size_t i) { return uint64_t(i + 1) * STEP; }

uint64_t pieces_per_heap(size_t i) { return std::max<uint64_t>(HEAP_TARGET / class_bytes(i), 4); }

// What must never happen, said once each.
enum class Fault : size_t { Double, BackEarly, StillReferenced, NotZero, Differs, WrongAnswer, CardMissStock, CardFillLost, COUNT };

void said_once(Fault f, const char* what) {
    static std::atomic<bool> said[size_t(Fault::COUNT)];
    if (!said[size_t(f)].exchange(true, RELAXED)) logf(Level::Error, TARGET, "host copies' slabs: {} (must not happen; said once)", what);
}

// A COM object's references now: an AddRef and a Release leave the count as
// it was, and the Release returns it.
ULONG references(IUnknown* object) {
    object->AddRef();
    return object->Release();
}

void name(void* object, const std::string& text) {
    vicious_gpu_name(object, text.data(), text.size());
}

// The making of a heap, timed by VICIOUS_HOST_STALL.
class HostStall {
public:
    HostStall(uint32_t kind, uint64_t size) : began_(vicious_gpu_hoststall_begin(kind, size)) {}
    ~HostStall() {
        if (began_) vicious_gpu_hoststall_end(began_);
    }
    HostStall(const HostStall&) = delete;
    HostStall& operator=(const HostStall&) = delete;

private:
    uint64_t began_;
};

// ---- pieces

// A standing piece: a placed buffer of its class, mapped.
struct Piece {
    Com<ID3D12Resource> resource;
    // The PC slabs' mapping; null for a card piece (not mapped).
    uint8_t* data = nullptr;
    uint32_t id = 0;
    // A card piece never handed out: its heap was made zeroed. A piece handed
    // out before holds what its last copy left.
    bool fresh = true;
    // A card piece's heap (Slabs::card_heaps).
    uint32_t heap = 0;
};

// Let go with its reference kept: whoever holds it lets it go in time; the
// piece is lost to the stock.
void leave(Piece& p) { (void)p.resource.detach(); }

struct Class {
    // (A card class's free ones: a heap by id, card_first.)
    std::vector<Piece> free, dirty, parked;
};

// The free pieces of a card class, the lowest id first: ids rise from one
// standing heap to the next.
bool later(const Piece& a, const Piece& b) { return a.id > b.id; }
void card_free(Class& c, Piece p) {
    c.free.push_back(std::move(p));
    std::push_heap(c.free.begin(), c.free.end(), later);
}
std::optional<Piece> card_first(Class& c) {
    if (c.free.empty()) return std::nullopt;
    std::pop_heap(c.free.begin(), c.free.end(), later);
    std::optional<Piece> p = std::move(c.free.back());
    c.free.pop_back();
    return p;
}

// A standing heap of the card's.
struct CardHeap {
    Com<ID3D12Heap> heap;  // null once it went
    size_t cls = 0;
    size_t pieces = 0;
    uint64_t bytes = 0;
    // Since when (now_ns) the looks found all its pieces free; 0: not so.
    uint64_t whole_since = 0;
};

struct Slabs {
    std::array<std::mutex, CLASSES> class_locks;
    std::array<Class, CLASSES> classes;
    // Per piece id: handed to a live copy now.
    std::mutex live_lock;
    std::vector<bool> live;
    std::atomic<uint64_t> bytes{0};
    std::atomic<uint64_t> next_id{0};
    // The PC's heaps, kept for the run.
    std::mutex heaps_lock;
    std::vector<Com<ID3D12Heap>> heaps;
    std::condition_variable wake;
    std::mutex wake_lock;
    bool woken = false;
    // The card kinds (Shadow::uploaded_copy, Shadow::owned_copy): pieces in
    // DEFAULT-heap card heaps by class, their bytes, per class whether a copy
    // asked for one (the worker grows only those).
    std::array<std::mutex, CLASSES> card_class_locks;
    std::array<Class, CLASSES> card_classes;
    std::atomic<uint64_t> card_bytes{0};
    // The card's heaps by number, and when they are looked at next: the
    // worker's alone.
    std::vector<CardHeap> card_heaps;
    uint64_t card_look = 0;
    std::array<std::atomic<bool>, CLASSES> card_wanted{};
    // Asks per class (a class other than 64 KiB gets a heap only once asked
    // CARD_RARE_ASKS times: F7 spent 13 heaps of 16 MiB on classes of 1-3
    // copies and ran the 64 KiB class over the bound).
    std::array<std::atomic<uint64_t>, CLASSES> card_asks{};
    // Per class: since when (ns of now_ns, 0 none) the stock is low and the
    // worker was asked for another heap and has not answered.
    std::array<std::atomic<uint64_t>, CLASSES> card_low_since{};
    // The worker is making a card heap of this class now.
    std::array<std::atomic<bool>, CLASSES> card_making{};
    // The card's target refused the last heap asked (cardmem's may_grow).
    std::atomic<bool> card_refused{false};

    std::mutex& lock_of(bool card, size_t i) { return card ? card_class_locks[i] : class_locks[i]; }
    Class& class_of_(bool card, size_t i) { return card ? card_classes[i] : classes[i]; }
};

void worker(Slabs* s);

Slabs* slabs() {
    static Slabs* const s = []() -> Slabs* {
        auto* made = new Slabs();
        try {
            std::thread(worker, made).detach();
        } catch (const std::system_error& e) {
            logf(Level::Warn, TARGET, "host copies' slabs: no worker thread; the copies are committed buffers error={}", e.what());
            delete made;
            return nullptr;
        }
        return made;
    }();
    return s;
}

void nudge(Slabs& s) {
    {
        std::lock_guard g(s.wake_lock);
        s.woken = true;
    }
    s.wake.notify_one();
}

// The pieces' ids up to next_id have a live flag.
void live_grow(Slabs& s) {
    std::lock_guard g(s.live_lock);
    size_t want = size_t(s.next_id.load(RELAXED));
    if (s.live.size() < want) s.live.resize(want, false);
}

// A placed buffer of piece bytes at at in heap, with unordered access, in the
// common state.
Com<ID3D12Resource> place(ID3D12Device* device, ID3D12Heap* heap, uint64_t at, uint64_t piece) {
    D3D12_RESOURCE_DESC rd{};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    rd.Width = piece;
    rd.Height = 1;
    rd.DepthOrArraySize = 1;
    rd.MipLevels = 1;
    rd.SampleDesc = {1, 0};
    rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    ID3D12Resource* r = nullptr;
    // A heap of ours, a piece of it nothing else lies in.
    if (FAILED(device->CreatePlacedResource(heap, at, &rd, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&r))))
        return {};
    return Com<ID3D12Resource>(r);
}

// A heap of class i and its pieces, made on the worker. False if none could
// be made (said once).
bool make_heap(Slabs& s, size_t i) {
    ID3D12Device* device = host_device();
    if (!device) return false;
    uint64_t piece = class_bytes(i);
    uint64_t n = pieces_per_heap(i);
    uint64_t size = piece * n;
    if (s.bytes.load(RELAXED) + size > BOUND) return false;
    D3D12_HEAP_DESC desc{};
    desc.SizeInBytes = size;
    desc.Properties.Type = D3D12_HEAP_TYPE_CUSTOM;
    desc.Properties.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_WRITE_BACK;
    desc.Properties.MemoryPoolPreference = D3D12_MEMORY_POOL_L0;
    desc.Alignment = 0;
    desc.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS;
    HostStall timed(HOSTSTALL_SLAB_HEAP, size);  // VICIOUS_HOST_STALL
    ID3D12Heap* raw = nullptr;
    HRESULT hr = device->CreateHeap(&desc, IID_PPV_ARGS(&raw));
    if (FAILED(hr) || !raw) {
        static std::once_flag said;
        std::call_once(said, [&] {
            logf(Level::Warn, TARGET, "host copies' slabs: a standing heap could not be made (said once) error={:#010x} "
                 "size={}", uint32_t(hr), size);
        });
        return false;
    }
    Com<ID3D12Heap> heap(raw);
    name(heap.get(), std::format("copy slabs, class {} KiB", piece >> 10));
    vicious_gpu_hostmem_heap(POOL_COPIES, heap.get());
    std::vector<Piece> pieces;
    pieces.reserve(size_t(n));
    for (uint64_t k = 0; k < n; k++) {
        Com<ID3D12Resource> r = place(device, heap.get(), k * piece, piece);
        if (!r) break;
        void* data = nullptr;
        // A live buffer in memory the CPU maps, mapped whole, for the run.
        if (FAILED(r->Map(0, nullptr, &data))) break;
        uint32_t id = uint32_t(s.next_id.fetch_add(1, RELAXED));
        pieces.push_back(Piece{std::move(r), static_cast<uint8_t*>(data), id, true});
    }
    if (pieces.empty()) return false;
    live_grow(s);
    {
        std::lock_guard g(s.heaps_lock);
        s.heaps.push_back(std::move(heap));
    }
    s.bytes.fetch_add(size, RELAXED);
    std::lock_guard g(s.class_locks[i]);
    for (Piece& p : pieces) s.classes[i].free.push_back(std::move(p));
    return true;
}

void zero(const Piece& p, uint64_t bytes) {
    // The piece's mapping, bytes long; no copy holds the piece.
    std::memset(p.data, 0, size_t(bytes));
}

// ---- card slabs

// About this many bytes a card heap of the 64 KiB class (nearly all the card
// makes: F7 16,491 of 16,510): its bursts are served from one heap's stock.
// Other classes: about CARD_HEAP_OTHER, at least 4 pieces.
constexpr uint64_t CARD_HEAP_TARGET = 16 << 20;
constexpr uint64_t CARD_HEAP_OTHER = 2 << 20;
// Asks before a class other than 64 KiB gets a heap.
constexpr uint64_t CARD_RARE_ASKS = 16;
// The worker makes at most this many heaps of a class in one turn.
constexpr size_t CARD_HEAPS_A_TURN = 4;
// A low stock the worker has not answered in this long, then run dry on a
// copy: the worker failed (must be zero); sooner, a burst outran it.
constexpr uint64_t CARD_LATE_NS = 250'000'000;
// Pieces placed before they go to the stock together.
constexpr size_t PUBLISH_BATCH = 32;

uint64_t card_pieces_per_heap(size_t i) {
    return i == 0 ? CARD_HEAP_TARGET / class_bytes(0) : std::max<uint64_t>(CARD_HEAP_OTHER / class_bytes(i), 4);
}

uint64_t now_ns() {
    static const auto t0 = std::chrono::steady_clock::now();
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count()) +
           1;
}

// Whether the worker makes heaps of class i: 64 KiB always, another once it
// was asked for often enough.
bool card_grows(const Slabs& s, size_t i) { return i == 0 || s.card_asks[i].load(RELAXED) >= CARD_RARE_ASKS; }

// The stock of class i is low: the worker is asked. The moment is kept from
// when it may answer: a class seldom asked for is not late.
void card_low(Slabs& s, size_t i) {
    uint64_t none = 0;
    if (card_grows(s, i)) s.card_low_since[i].compare_exchange_strong(none, now_ns(), RELAXED);
    nudge(s);
}

// A card heap of class i and its pieces (placed buffers that shaders may
// write, as Host::uav_buffer's), made on the worker: only under the card
// bound and while the card's use stays under its target with it (cardmem's
// may_grow), so it never pushes the kept textures out; past either, copies
// are committed buffers. A heap made without CREATE_NOT_ZEROED starts
// zeroed: its pieces are fresh.
bool make_card_heap(Slabs& s, size_t i) {
    ID3D12Device* device = host_device();
    if (!device) return false;
    uint64_t piece = class_bytes(i);
    uint64_t n = card_pieces_per_heap(i);
    uint64_t size = piece * n;
    if (s.card_bytes.load(RELAXED) + size > CARD_BOUND) return false;
    if (!vicious_gpu_cardmem_may_grow(size)) {
        s.card_refused.store(true, RELAXED);
        return false;
    }
    s.card_refused.store(false, RELAXED);
    D3D12_HEAP_DESC desc{};
    desc.SizeInBytes = size;
    desc.Properties.Type = D3D12_HEAP_TYPE_DEFAULT;
    desc.Alignment = 0;
    desc.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS;
    HostStall timed(HOSTSTALL_SLAB_HEAP, size);  // VICIOUS_HOST_STALL
    ID3D12Heap* raw = nullptr;
    HRESULT hr = device->CreateHeap(&desc, IID_PPV_ARGS(&raw));
    if (FAILED(hr) || !raw) {
        static std::once_flag said;
        std::call_once(said, [&] {
            logf(Level::Warn, TARGET, "host copies' slabs: a card heap could not be made (said once) error={:#010x} "
                 "size={}", uint32_t(hr), size);
        });
        return false;
    }
    Com<ID3D12Heap> heap(raw);
    name(heap.get(), std::format("copy slabs, card, class {} KiB", piece >> 10));
    vicious_gpu_hostmem_heap(POOL_COPIES, heap.get());
    const uint32_t number = uint32_t(s.card_heaps.size());
    s.card_heaps.push_back(CardHeap{heap, i, 0, size});
    s.card_bytes.fetch_add(size, RELAXED);
    // Pieces go to the stock in batches as they are placed (F8: a heap of 256
    // placed pieces took the worker past 250 ms at the load while the class's
    // stock was dry).
    std::vector<Piece> pieces;
    pieces.reserve(PUBLISH_BATCH);
    size_t placed = 0;
    auto publish = [&] {
        if (pieces.empty()) return;
        live_grow(s);
        std::lock_guard g(s.card_class_locks[i]);
        for (Piece& p : pieces) card_free(s.card_classes[i], std::move(p));
        pieces.clear();
    };
    for (uint64_t k = 0; k < n; k++) {
        Com<ID3D12Resource> r = place(device, heap.get(), k * piece, piece);
        if (!r) break;
        uint32_t id = uint32_t(s.next_id.fetch_add(1, RELAXED));
        pieces.push_back(Piece{std::move(r), nullptr, id, true, number});
        placed++;
        if (pieces.size() >= PUBLISH_BATCH) publish();
    }
    publish();
    s.card_heaps[number].pieces = placed;
    return placed != 0;
}

// A piece on its way back: dropped by the host's retire once the submissions
// running at the copy's drop have finished.
struct Back {
    Piece piece;
    size_t cls = 0;
    uint64_t started = 0;
    // A card piece: back to the card stock, not to be zeroed (its next copy's
    // first upload fills it whole).
    bool on_card = false;
};

void back_drop(void* ctx) {
    std::unique_ptr<Back> back(static_cast<Back*>(ctx));
    Slabs* s = slabs();
    if (!s) return;
    if (vicious_gpu_finished() < back->started) {
        said_once(Fault::BackEarly, "a copy slab came back before the submissions it waited for finished");
    }
    Piece p = std::move(back->piece);
    std::lock_guard g(s->lock_of(back->on_card, back->cls));
    Class& c = s->class_of_(back->on_card, back->cls);
    if (references(p.resource.get()) != 1) {
        c.parked.push_back(std::move(p));
        return;
    }
    {
        std::lock_guard l(s->live_lock);
        if (p.id < s->live.size() && s->live[p.id]) {
            s->live[p.id] = false;
        } else {
            said_once(Fault::Double, "a copy slab given back that was not handed out");
        }
    }
    if (back->on_card) {
        p.fresh = false;
        card_free(c, std::move(p));
    } else {
        c.dirty.push_back(std::move(p));
    }
}

// Retired once more: back to the stock once the submissions running now have
// finished (back_drop).
void retire(Piece p, size_t cls, bool on_card) {
    auto* back = new Back{std::move(p), cls, vicious_gpu_started(), on_card};
    vicious_gpu_retire_with(back_drop, back);
}

// Parked pieces of class i (card or not) whose other holders let go: retired
// once more.
void unpark(Slabs& s, bool card, size_t i) {
    std::vector<Piece> go;
    {
        std::lock_guard g(s.lock_of(card, i));
        Class& c = s.class_of_(card, i);
        if (c.parked.empty()) return;
        std::vector<Piece> stay;
        for (Piece& p : c.parked) (references(p.resource.get()) == 1 ? go : stay).push_back(std::move(p));
        c.parked = std::move(stay);
    }
    for (Piece& p : go) {
        retire(std::move(p), i, card);
    }
}

// A card heap's pieces lay free this long before it goes; the heaps are looked
// at once in CARD_LOOK_NS.
constexpr uint64_t CARD_IDLE_NS = 5'000'000'000;
constexpr uint64_t CARD_LOOK_NS = 1'000'000'000;

// The newest card heap of class i whose pieces all lay free for CARD_IDLE_NS
// goes, if the class keeps the free pieces of two heaps without it: the worker
// makes none past the card's target, and a copy that finds no piece is a
// committed buffer, made on a thread that records.
void give_card_heap(Slabs& s, size_t i) {
    std::vector<size_t> in_stock(s.card_heaps.size());
    std::vector<Piece> go;
    go.reserve(size_t(card_pieces_per_heap(i)));
    const uint64_t now = now_ns();
    size_t gone = SIZE_MAX;
    {
        std::lock_guard g(s.card_class_locks[i]);
        auto& stock = s.card_classes[i].free;
        for (const Piece& p : stock) in_stock[p.heap]++;
        for (size_t h = 0; h < s.card_heaps.size(); h++) {
            CardHeap& c = s.card_heaps[h];
            if (!c.heap || c.cls != i) continue;
            if (in_stock[h] != c.pieces) {
                c.whole_since = 0;
                continue;
            }
            if (c.whole_since == 0) c.whole_since = now;
            if (now - c.whole_since >= CARD_IDLE_NS && stock.size() >= c.pieces + 2 * card_pieces_per_heap(i)) gone = h;
        }
        if (gone == SIZE_MAX) return;
        const auto at = std::partition(stock.begin(), stock.end(), [&](const Piece& p) { return p.heap != gone; });
        std::move(at, stock.end(), std::back_inserter(go));
        stock.erase(at, stock.end());
        std::make_heap(stock.begin(), stock.end(), later);
    }
    CardHeap& c = s.card_heaps[gone];
    if (std::any_of(go.begin(), go.end(), [](const Piece& p) { return references(p.resource.get()) != 1; })) {
        said_once(Fault::StillReferenced, "a free copy slab still referenced as its heap was to go (it stays)");
        c.whole_since = 0;
        std::lock_guard g(s.card_class_locks[i]);
        for (Piece& p : go) card_free(s.card_classes[i], std::move(p));
        return;
    }
    // (The buffers before the heap they lie in.)
    go.clear();
    c.heap = {};
    const uint64_t left = s.card_bytes.fetch_sub(c.bytes, RELAXED) - c.bytes;
    logf(Level::Info, TARGET, "host copies' slabs: a card heap of {} MB with nothing in it (class {} KiB) went back; {} MB "
         "in the others", c.bytes >> 20, class_bytes(i) >> 10, left >> 20);
}

#ifdef VICIOUS_DIAGNOSTICS
// Every fifth look: what the card's heaps hold.
void card_line(Slabs& s) {
    static uint32_t looks = 0;
    if (looks++ % 5 != 0) return;
    uint64_t idle = 0, parked = 0;
    size_t whole = 0, heaps = 0;
    std::vector<size_t> in_stock(s.card_heaps.size());
    for (size_t i = 0; i < CLASSES; i++) {
        std::lock_guard g(s.card_class_locks[i]);
        const Class& c = s.card_classes[i];
        idle += c.free.size() * class_bytes(i);
        parked += c.parked.size() * class_bytes(i);
        for (const Piece& p : c.free) in_stock[p.heap]++;
    }
    for (size_t h = 0; h < in_stock.size(); h++) {
        if (!s.card_heaps[h].heap) continue;
        heaps++;
        whole += in_stock[h] == s.card_heaps[h].pieces ? 1 : 0;
    }
    logf(Level::Debug, TARGET, "host copies' slabs: {} card heaps {} MB, {} MB of it free, {} MB waiting to be; {} heaps "
         "with nothing in them", heaps, s.card_bytes.load(RELAXED) >> 20, idle >> 20, parked >> 20, whole);
}
#endif

// The worker's turn for the card classes: parked pieces whose other holders
// let go are retired once more; near the card's target heaps nothing lies in
// go back; a class a copy asked for whose stock is under half a heap gets
// another.
void card_turn(Slabs& s) {
    const uint64_t now = now_ns();
    bool give = false;
    if (now >= s.card_look) {
        s.card_look = now + CARD_LOOK_NS;
        give = !vicious_gpu_cardmem_may_grow(CARD_HEAP_TARGET);
        if (!give)
            for (CardHeap& c : s.card_heaps) c.whole_since = 0;
#ifdef VICIOUS_DIAGNOSTICS
        card_line(s);
#endif
    }
    for (size_t i = 0; i < CLASSES; i++) {
        unpark(s, true, i);
        if (!s.card_wanted[i].load(RELAXED)) continue;
        if (give) give_card_heap(s, i);
        if (!card_grows(s, i)) continue;
        for (size_t t = 0; t < CARD_HEAPS_A_TURN; t++) {
            uint64_t stock = 0;
            {
                std::lock_guard g(s.card_class_locks[i]);
                stock = s.card_classes[i].free.size();
            }
            if (stock >= card_pieces_per_heap(i) / 2) break;
            s.card_making[i].store(true, RELAXED);
            bool made = make_card_heap(s, i);
            s.card_making[i].store(false, RELAXED);
            if (!made) break;
        }
        // Answered: made, or bound / target said no (counted at the miss).
        s.card_low_since[i].store(0, RELAXED);
    }
}

void worker(Slabs* sp) {
    Slabs& s = *sp;
    SetThreadDescription(GetCurrentThread(), L"vicious-copy-slabs");
    vicious_gpu_hoststall_set_role(HOSTSTALL_SLAB_WORKER);
    // Below the frame's threads.
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    // At start: one heap a class.
    for (size_t i = 0; i < CLASSES; i++) make_heap(s, i);
    // The card kinds' 64 KiB class (F7: 16,491 of 16,510 card makes) is stocked
    // at start with two heaps, under bound and the card target: its first
    // makes come at the load in bursts.
    s.card_wanted[0].store(true, RELAXED);
    for (int k = 0; k < 2; k++) {
        s.card_making[0].store(true, RELAXED);
        bool made = make_card_heap(s, 0);
        s.card_making[0].store(false, RELAXED);
        if (!made) break;
    }
    for (;;) {
        {
            std::unique_lock g(s.wake_lock);
            if (!s.woken) s.wake.wait_for(g, std::chrono::milliseconds(50));
            s.woken = false;
        }
        for (size_t i = 0; i < CLASSES; i++) {
            // Zero what was given back.
            std::vector<Piece> dirty;
            {
                std::lock_guard g(s.class_locks[i]);
                dirty.swap(s.classes[i].dirty);
            }
            if (!dirty.empty()) {
                for (const Piece& p : dirty) zero(p, class_bytes(i));
                std::lock_guard g(s.class_locks[i]);
                for (Piece& p : dirty) s.classes[i].free.push_back(std::move(p));
            }
            // Parked pieces whose other holders let go: retired once more.
            unpark(s, false, i);
            // Stock low: another heap.
            uint64_t stock = 0;
            {
                std::lock_guard g(s.class_locks[i]);
                stock = s.classes[i].free.size() + s.classes[i].dirty.size();
            }
            if (stock < pieces_per_heap(i) / 4 + 1) make_heap(s, i);
        }
        card_turn(s);
    }
}

// ---- one maker

struct MakeKey {
    uint64_t start, end;
    size_t object;
    bool in_class;
    bool operator==(const MakeKey&) const = default;
    auto operator<=>(const MakeKey&) const = default;
};

std::mutex making_lock_;
std::map<MakeKey, uint32_t> making_;
std::condition_variable making_done_;

// Keys this thread is making (a nested ask of its own never waits).
thread_local std::vector<MakeKey> mine_;

}  // namespace

// ---- Slab

Slab::Slab(void* piece, size_t cls, bool on_card) : piece_(piece), cls_(cls), on_card_(on_card) {}

Slab::~Slab() { delete static_cast<Piece*>(piece_); }

ID3D12Resource* Slab::resource() const { return static_cast<Piece*>(piece_)->resource.get(); }
uint8_t* Slab::data() const { return piece_ ? static_cast<Piece*>(piece_)->data : nullptr; }
bool Slab::needs_fill() const { return on_card_ && piece_ && !static_cast<Piece*>(piece_)->fresh; }
uint64_t Slab::bytes() const { return class_bytes(cls_); }

// shadow's mirrored, for a copy of size bytes (on 64 KiB) about to be made
// in the PC's memory: a piece if one is in stock (none: a committed one).
std::unique_ptr<Slab> copyslab_take(uint64_t size) {
    std::optional<size_t> cls = class_of(size);
    if (!cls) return nullptr;
    size_t i = *cls;
    Slabs* s = slabs();
    if (!s) return nullptr;
    uint64_t bytes = class_bytes(i);
    std::optional<Piece> piece;
    for (;;) {
        std::optional<Piece> p;
        bool here = false;
        {
            std::lock_guard g(s->class_locks[i]);
            Class& c = s->classes[i];
            if (!c.free.empty()) {
                p = std::move(c.free.back());
                c.free.pop_back();
            } else if (!c.dirty.empty()) {
                p = std::move(c.dirty.back());
                c.dirty.pop_back();
                here = true;
            }
        }
        if (!p) break;
        if (here) {
            // A returned piece not zeroed yet: zeroed here (no kernel call).
            zero(*p, bytes);
        }
        if (references(p->resource.get()) != 1) {
            said_once(Fault::StillReferenced, "a copy slab still referenced when handed out (left out of the stock)");
            leave(*p);
            continue;
        }
        piece = std::move(p);
        break;
    }
    if (!piece) {
        nudge(*s);
        return nullptr;
    }
    {
        std::lock_guard g(s->live_lock);
        if (piece->id < s->live.size()) {
            if (s->live[piece->id]) {
                said_once(Fault::Double, "a copy slab handed to two live copies");
            }
            s->live[piece->id] = true;
        }
    }
    auto slab = std::make_unique<Slab>(new Piece(std::move(*piece)), i, false);
#ifdef VICIOUS_DIAGNOSTICS
    // A sample checked: 1 in 8 for zeroes now, 1 in 16 against the title's
    // bytes after the copy's first update.
    static std::atomic<uint64_t> handed{0};
    const uint64_t n = handed.fetch_add(1, RELAXED);
    // The piece's mapping, bytes long, held by no copy.
    if (n % 8 == 0 && std::any_of(slab->data(), slab->data() + bytes, [](uint8_t b) { return b != 0; }))
        said_once(Fault::NotZero, "a copy slab not zero at hand-out");
    if (n % 16 == 0) slab->compare_.store(true, RELAXED);
#endif
    // Stock under a quarter of a heap: the worker makes more.
    bool low = false;
    {
        std::lock_guard g(s->class_locks[i]);
        low = s->classes[i].free.size() <= pieces_per_heap(i) / 4;
    }
    if (low) nudge(*s);
    return slab;
}

// shadow's uploaded_copy / owned_copy (not a window, not an alias-pool
// placement), about to make a committed card copy of size bytes (on 64 KiB):
// a card piece if one is in stock (none: a committed one). A piece is handed
// out only with no other reference; one that held another copy must be filled
// whole by this copy's first upload (Slab::needs_fill).
std::unique_ptr<Slab> copyslab_take_card(uint64_t size) {
    std::optional<size_t> cls = class_of(size);
    if (!cls) return nullptr;
    size_t i = *cls;
    Slabs* s = slabs();
    if (!s) return nullptr;
    s->card_wanted[i].store(true, RELAXED);
    s->card_asks[i].fetch_add(1, RELAXED);
    std::optional<Piece> piece;
    for (;;) {
        std::optional<Piece> p;
        {
            std::lock_guard g(s->card_class_locks[i]);
            p = card_first(s->card_classes[i]);
        }
        if (!p) break;
        if (references(p->resource.get()) != 1) {
            said_once(Fault::StillReferenced, "a copy slab still referenced when handed out (left out of the stock)");
            leave(*p);
            continue;
        }
        piece = std::move(p);
        break;
    }
    if (!piece) {
        // Past the bound, past the card's target, or a class seldom asked for:
        // committed. A stock run dry by a burst alike; the worker late: said.
        const uint64_t per = class_bytes(i) * card_pieces_per_heap(i);
        const uint64_t low_since = s->card_low_since[i].load(RELAXED), now = now_ns();
        if (s->card_bytes.load(RELAXED) + per <= CARD_BOUND && !s->card_refused.load(RELAXED) &&
            low_since != 0 && now > low_since && now - low_since > CARD_LATE_NS && !s->card_making[i].load(RELAXED))
            said_once(Fault::CardMissStock,
                      "a card copy committed: its class's stock ran dry and the slab worker, not making a heap of it, "
                      "had not answered the low stock in 250 ms (under bound and target)");
        card_low(*s, i);
        return nullptr;
    }
    {
        std::lock_guard g(s->live_lock);
        if (piece->id < s->live.size()) {
            if (s->live[piece->id]) {
                said_once(Fault::Double, "a copy slab handed to two live copies");
            }
            s->live[piece->id] = true;
        }
    }
    bool low = false;
    {
        std::lock_guard g(s->card_class_locks[i]);
        low = s->card_classes[i].free.size() <= card_pieces_per_heap(i) / 2;
    }
    if (low) card_low(*s, i);
    return std::make_unique<Slab>(new Piece(std::move(*piece)), i, true);
}

// A card piece's whole fill could not be queued with the copy's first upload
// (no upload memory).
void copyslab_card_fill_lost() {
    said_once(Fault::CardFillLost, "a reused card slab got no fill (no upload memory): it holds its last copy's bytes");
}

// ~Shadow of a copy that holds slab: back to the stock once nothing else
// holds it and the submissions running then have finished.
//
// The copy's own reference (its buffer) goes only after this, so the piece is
// parked here: the worker retires it (the host's retire, with the submission
// count of that later moment, a superset of the one at the drop) once its
// resource has no reference but the piece's, and the retirement's end puts it
// with the pieces to zero (back_drop).
void copyslab_give_back(std::unique_ptr<Slab> slab) {
    if (!slab || !slab->piece_) return;
    std::unique_ptr<Piece> piece(static_cast<Piece*>(std::exchange(slab->piece_, nullptr)));
    Slabs* s = slabs();
    if (!s) {
        // No stock to go back to: the copy's buffer reference stays with the
        // copy; the piece's own goes with it.
        return;
    }
    size_t i = slab->cls_;
    if (slab->on_card_) {
        {
            std::lock_guard g(s->card_class_locks[i]);
            s->card_classes[i].parked.push_back(std::move(*piece));
        }
        return;
    }
    {
        std::lock_guard g(s->class_locks[i]);
        s->classes[i].parked.push_back(std::move(*piece));
    }
}

#ifdef VICIOUS_DIAGNOSTICS
// Whether this copy's first update is to be compared (once).
bool copyslab_wants_compare(const Slab& slab) {
    return slab.compare_.load(RELAXED) && slab.compare_.exchange(false, RELAXED);
}

// That compare: copy (the copy's bytes) against two reads of the title's
// (first, again; null: not readable, each copy.size() long); busy: shaders
// may be writing the range.
void copyslab_compared(const std::vector<uint8_t>& copy, const uint8_t* first, const uint8_t* again, bool busy) {
    if (busy || !first || !again) return;
    const size_t n = copy.size();
    if (std::memcmp(first, again, n) != 0) return;
    if (std::memcmp(copy.data(), first, n) != 0)
        said_once(Fault::Differs, "a slab copy's bytes differ from the title's after its first update");
}

#endif

// ---- one maker

SlabMaker::~SlabMaker() {
    if (!held_) return;
    MakeKey key{start_, end_, object_, in_class_};
    {
        std::lock_guard g(making_lock_);
        auto it = making_.find(key);
        if (it != making_.end() && --it->second == 0) making_.erase(it);
    }
    for (size_t at = mine_.size(); at-- > 0;) {
        if (mine_[at] == key) {
            mine_.erase(mine_.begin() + ptrdiff_t(at));
            break;
        }
    }
    making_done_.notify_all();
}

// shadow's lookup, about to make a copy of [start, end) (buffer object
// object, 0 none; in_class): true to make it (holding maker, if set, until
// the copy is stored or lost); false when another thread made it meanwhile
// (or tried): ask again.
bool copyslab_turn(uint64_t start, uint64_t end, size_t object, bool in_class, std::optional<SlabMaker>& maker) {
    MakeKey key{start, end, object, in_class};
    if (std::find(mine_.begin(), mine_.end(), key) != mine_.end()) return true;
    std::unique_lock g(making_lock_);
    if (making_.contains(key)) {
        // Wait for that making to end, then ask again.
        const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(200);
        while (making_.contains(key))
            if (making_done_.wait_until(g, until) == std::cv_status::timeout) break;
        if (!making_.contains(key)) return false;
    }
    making_[key]++;
    g.unlock();
    mine_.push_back(key);
    maker.emplace(start, end, object, in_class);
    return true;
}

// lookup returns a copy after a wait: whether it holds the asked range.
void copyslab_after_wait(bool holds) {
    if (!holds) said_once(Fault::WrongAnswer, "a waiter got a copy that does not hold its asked range");
}

// At each present: the slabs and their worker start at the first (heaps made
// off the frame threads, before the world).
void copyslab_frame() {
    static const Slabs* const started = slabs();
    (void)started;
}

}  // namespace vicious::gpu::mirror

using namespace vicious::gpu::mirror;

extern "C" {
void vicious_gpu_copyslab_frame(void) { copyslab_frame(); }
}

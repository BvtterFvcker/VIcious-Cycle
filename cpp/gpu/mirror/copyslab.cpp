// Host copies of small title buffers cut from standing heaps
// (VICIOUS_COPY_SLABS=report|verify|1), and one maker per new copy
// (VICIOUS_ONE_MAKER=report|1). Both off by default; unset, each hook is one
// cached load and today's code runs.
//
// Why (RESEARCH-SUBMIT-STALL-6DEC.md 0, 4; RESEARCH-CNF-ARCHITECTURE-6DEC.md 2
// rule 7, problem 2.3): the 100-420 ms frames are a recording thread blocked
// off the processor while it makes, at first use, the committed host copy of
// a small title buffer (shadow's mirrored -> Host::shared_buffer); the base
// author's rule "no kernel allocation on a frame thread" stops short of
// exactly these copies, because a committed buffer is the only kind the
// system hands out zeroed.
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
//   stays as today). A piece is a placed buffer of its class's exact size,
//   made once with its heap and mapped once, kept for the run.
// - Heaps of about 4 MiB per class (at least 4 pieces), made by the worker
//   thread vicious-copy-slabs: one per class at start, more when a class's
//   stock falls under a quarter of a heap, up to VICIOUS_COPY_SLABS_MB
//   (default 256, 16-4096) in all.
// - Hand-out (copyslab_take): a free piece popped (no runtime call). A piece
//   given back is zeroed by the worker before it is free again (a committed
//   buffer starts zeroed, and a copy is read where nothing was written); if a
//   class has no zeroed piece, the asking thread zeroes a returned one itself
//   (a memset, no kernel call); with none at all, the copy is committed as
//   today (counted: under the bound that is a must-be-zero miss of the stock;
//   over it, said as the bound).
// - Give back (copyslab_give_back, from ~Shadow): through the host's retire,
//   so the piece waits for every submission running at the drop; then it
//   goes to the dirty list only if its resource has no other reference
//   (references = 1: no list, view slot or staged view keeps it); else it is
//   parked and looked at again by the worker, and retired once more when
//   free.
// - Memory type: VICIOUS_COPY_SLABS_MEM=pc (default, today's: custom heap,
//   write-back CPU pages, the PC's memory, shaders read and write) or card (a
//   GPU upload heap: the card's memory, the CPU maps it write-combined; the
//   copy is then marked mapped, as a mapped window is). PC heaps count in the
//   PC's memory shared with the card, not in the card's budget, and displace
//   nothing at the card's target; card heaps count in the card's budget and,
//   at the target, take the place of the kept texture cache first (cardmem's
//   order of giving up).
//
// report: no change; per 5 s and at exit, copies under 1 MiB made by class
// (count, MB), how many on frame threads, alive now by class and MB,
// creations a frame today. verify = 1 plus a zero check of sampled pieces at
// hand-out and a sampled compare of a copy's bytes with the title's after its
// first update. Must be zero: a piece handed to two live copies; a piece
// given back before the submissions it waited for finished; a piece still
// referenced at hand-out; bytes differ; a piece not zero at hand-out; a
// frame-thread kernel create the stock should have served (under the bound).
//
// ---- One maker
//
// shadow's lookup makes a new copy with no table lock held and drops it if
// another thread stored one first. VICIOUS_ONE_MAKER=1 adds a "being made"
// state: the first thread to plan a copy for an entry (start, end, buffer
// object, class) makes it; another thread that plans the same waits until
// that making ends and asks again (then finds it stored). report: no change;
// makes that began while another thread was making the same copy (what 1
// would avoid), and copies lost by reason. Must be zero (1): a waiter whose
// answer does not hold its asked range. A wait longer than 200 ms gives up
// and makes (counted; should be 0).
#include "gpu/mirror/shadow.h"

#include <condition_variable>
#include <map>
#include <thread>

namespace vicious::gpu::mirror {

namespace {

constexpr const char* TARGET = "vicious_gpu::copyslab";
constexpr auto RELAXED = std::memory_order_relaxed;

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

void fetch_max(std::atomic<uint64_t>& a, uint64_t v) {
    uint64_t was = a.load(RELAXED);
    while (v > was && !a.compare_exchange_weak(was, v, RELAXED)) {
    }
}

std::string trimmed_env(const char* name) {
    std::string v = env(name);
    size_t a = v.find_first_not_of(" \t\r\n"), b = v.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : v.substr(a, b - a + 1);
}

uint64_t env_mb(const char* name, uint64_t fallback) {
    std::string v = trimmed_env(name);
    uint64_t n = fallback;
    if (!v.empty() && std::all_of(v.begin(), v.end(), [](char ch) { return ch >= '0' && ch <= '9'; }) &&
        v.size() < 19)
        n = std::stoull(v);
    return std::clamp<uint64_t>(n, 16, 4096) << 20;
}

// ---- switches

// VICIOUS_COPY_SLABS_MEM=card: the slabs in the card's memory the CPU maps.
bool mem_card() {
    static const bool c = trimmed_env("VICIOUS_COPY_SLABS_MEM") == "card";
    return c;
}

uint64_t bound() {
    static const uint64_t b = env_mb("VICIOUS_COPY_SLABS_MB", 256);
    return b;
}

constexpr const char* MODES[4] = {"", "report", "verify", "1"};

// VICIOUS_COPY_SLABS: 0 off, 1 report, 2 verify, 3 live (1).
uint8_t mode() {
    static const uint8_t m = [] {
        std::string v = trimmed_env("VICIOUS_COPY_SLABS");
        uint8_t picked = v == "report" ? 1 : v == "verify" ? 2 : v == "1" ? 3 : 0;
        if (picked != 0)
            logf(Level::Info, TARGET,
                 "VICIOUS_COPY_SLABS={}: host copies under 1 MiB {}; memory {} (VICIOUS_COPY_SLABS_MEM); bound {} MB "
                 "(VICIOUS_COPY_SLABS_MB)",
                 MODES[picked],
                 picked == 1 ? "counted by size class, PC and card kinds (no change)"
                        : "cut from standing heaps by size class, PC copies and card kinds (card heaps under "
                          "VICIOUS_COPY_SLABS_CARD_MB, default 1024, and the card target)",
                 mem_card() ? "card (GPU upload heap)" : "pc (as today)", bound() >> 20);
        return picked;
    }();
    return m;
}

bool live() { return mode() >= 2; }

// VICIOUS_ONE_MAKER: 0 off, 1 report, 2 live (1).
uint8_t one_maker_mode() {
    static const uint8_t m = [] {
        std::string v = trimmed_env("VICIOUS_ONE_MAKER");
        uint8_t picked = v == "report" ? 1 : v == "1" ? 2 : 0;
        if (picked != 0)
            logf(Level::Info, TARGET, "VICIOUS_ONE_MAKER={}: {}", picked == 1 ? "report" : "1",
                 picked == 1 ? "copies made while another thread made the same one counted (no change)"
                        : "one thread makes a new host copy, others wanting it wait for it");
        return picked;
    }();
    return m;
}

// ---- counters

enum class C : size_t {
    // report (and every mode): copies under 1 MiB made (mirrored), on frame
    // threads, their bytes
    Made,
    MadeFrame,
    MadeBytes,
    // live
    Served,
    ServedZeroedHere,
    Committed,
    MissStock,
    OverBound,
    GivenBack,
    Returned,
    Parked,
    Unparked,
    Zeroed,
    HeapsMade,
    HeapBytes,
    // must be zero
    Double,
    BackEarly,
    StillReferenced,
    NotZero,
    Differs,
    // verify's compare
    Compared,
    CompareSkipped,
    TitleMoving,
    ZeroChecked,
    // one maker
    MakesBegun,
    WouldWait,
    Waits,
    WaitNs,
    Avoided,
    MadeAfterWait,
    WaitTimeouts,
    WrongAnswer,
    LostBeaten,
    LostChanged,
    // card kinds, live
    CardServed,
    CardServedFresh,
    CardCommitted,
    CardOverBound,
    CardBudget,
    CardRare,
    CardBurst,
    CardCommittedFrame,
    CardCommittedAhead,
    CardServedFrame,
    CardServedAhead,
    CardHeapsMade,
    CardHeapBytes,
    CardFills,
    CardFillBytes,
    CardReturned,
    CardGivenBack,
    // card kinds, must be zero
    CardMissStock,
    CardFillLost,
};
constexpr size_t CN = size_t(C::CardFillLost) + 1;
using Counts = std::array<uint64_t, CN>;

std::atomic<uint64_t> win_[CN];
std::atomic<uint64_t> run_[CN];
std::atomic<uint64_t> frame_made_{0};
std::atomic<uint64_t> frame_made_max_{0};
// Copies under 1 MiB made by class (report), the window's and the run's, and
// alive now (mirrored, PC memory).
std::atomic<uint64_t> by_class_[2][CLASSES];
std::atomic<uint64_t> alive_[CLASSES];
std::atomic<uint64_t> wait_longest_[2];

inline void add(C c, uint64_t n) {
    win_[size_t(c)].fetch_add(n, RELAXED);
    run_[size_t(c)].fetch_add(n, RELAXED);
}

void said_once(C c, const char* what) {
    if (run_[size_t(c)].load(RELAXED) == 1)
        logf(Level::Error, TARGET, "VICIOUS_COPY_SLABS / VICIOUS_ONE_MAKER: {} (must be zero; said once)", what);
}

// A COM object's references now: an AddRef and a Release leave the count as
// it was, and the Release returns it.
ULONG references(IUnknown* object) {
    object->AddRef();
    return object->Release();
}

bool frame_thread() { return vicious_gpu_hoststall_frame_thread() != 0; }
bool ahead_worker() { return vicious_gpu_hoststall_ahead_worker() != 0; }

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
};

// Let go with its reference kept: whoever holds it lets it go in time; the
// piece is lost to the stock.
void leave(Piece& p) { (void)p.resource.detach(); }

struct Class {
    std::vector<Piece> free, dirty, parked;
};

struct Slabs {
    std::array<std::mutex, CLASSES> class_locks;
    std::array<Class, CLASSES> classes;
    // Per piece id: handed to a live copy now.
    std::mutex live_lock;
    std::vector<bool> live;
    std::atomic<uint64_t> bytes{0};
    std::atomic<uint64_t> next_id{0};
    // Heaps, kept for the run.
    std::mutex heaps_lock;
    std::vector<Com<ID3D12Heap>> heaps;
    std::condition_variable wake;
    std::mutex wake_lock;
    bool woken = false;
    // The worker made its first heap of every class (a stock miss before that
    // is the start's, not counted as must-be-zero).
    std::atomic<bool> ready{false};
    // The card kinds (Shadow::uploaded_copy, Shadow::owned_copy): pieces in
    // DEFAULT-heap card heaps by class, their bytes, per class whether a copy
    // asked for one (the worker grows only those) and whether its first heap
    // is made (a miss before is the class's start, not counted must-be-zero).
    std::array<std::mutex, CLASSES> card_class_locks;
    std::array<Class, CLASSES> card_classes;
    std::atomic<uint64_t> card_bytes{0};
    std::array<std::atomic<bool>, CLASSES> card_wanted{};
    std::array<std::atomic<bool>, CLASSES> card_ready{};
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

bool gpu_upload_supported() {
    ID3D12Device* device = host_device();
    if (!device) return false;
    D3D12_FEATURE_DATA_D3D12_OPTIONS16 options{};
    return SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS16, &options, sizeof options)) &&
           options.GPUUploadHeapSupported;
}

Slabs* slabs() {
    static Slabs* const s = []() -> Slabs* {
        if (!live()) return nullptr;
        if (mem_card() && !gpu_upload_supported()) {
            logf(Level::Warn, TARGET,
                 "VICIOUS_COPY_SLABS_MEM=card: the host has no GPU upload heaps; slabs stay off (copies as today)");
            return nullptr;
        }
        auto* made = new Slabs();
        try {
            std::thread(worker, made).detach();
        } catch (const std::system_error& e) {
            logf(Level::Warn, TARGET, "VICIOUS_COPY_SLABS: no worker thread; slabs stay off error={}", e.what());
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
    if (s.bytes.load(RELAXED) + size > bound()) return false;
    D3D12_HEAP_DESC desc{};
    desc.SizeInBytes = size;
    if (mem_card()) {
        desc.Properties.Type = D3D12_HEAP_TYPE_GPU_UPLOAD;
    } else {
        desc.Properties.Type = D3D12_HEAP_TYPE_CUSTOM;
        desc.Properties.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_WRITE_BACK;
        desc.Properties.MemoryPoolPreference = D3D12_MEMORY_POOL_L0;
    }
    desc.Alignment = 0;
    desc.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS;
    HostStall timed(HOSTSTALL_SLAB_HEAP, size);  // VICIOUS_HOST_STALL
    ID3D12Heap* raw = nullptr;
    HRESULT hr = device->CreateHeap(&desc, IID_PPV_ARGS(&raw));
    if (FAILED(hr) || !raw) {
        static std::once_flag said;
        std::call_once(said, [&] {
            logf(Level::Warn, TARGET, "VICIOUS_COPY_SLABS: a standing heap could not be made (said once) error={:#010x} "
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
    add(C::HeapsMade, 1);
    add(C::HeapBytes, size);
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

// The stock of class i is low: the worker is asked (the moment kept).
void card_low(Slabs& s, size_t i) {
    uint64_t none = 0;
    s.card_low_since[i].compare_exchange_strong(none, now_ns(), RELAXED);
    nudge(s);
}

// VICIOUS_COPY_SLABS_CARD_MB (default 1024, 16-4096): the card heaps' bytes at
// most, pieces in use and in stock together.
uint64_t card_bound() {
    static const uint64_t b = env_mb("VICIOUS_COPY_SLABS_CARD_MB", 1024);
    return b;
}

// A card heap of class i and its pieces (placed buffers that shaders may
// write, as Host::uav_buffer's), made on the worker: only under the card
// bound and while the card's use stays under its target with it (cardmem's
// may_grow), so it never pushes the kept textures out; past either, copies
// are committed as today. A heap made without CREATE_NOT_ZEROED starts
// zeroed: its pieces are fresh.
bool make_card_heap(Slabs& s, size_t i) {
    ID3D12Device* device = host_device();
    if (!device) return false;
    uint64_t piece = class_bytes(i);
    uint64_t n = card_pieces_per_heap(i);
    uint64_t size = piece * n;
    if (s.card_bytes.load(RELAXED) + size > card_bound()) return false;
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
            logf(Level::Warn, TARGET, "VICIOUS_COPY_SLABS: a card heap could not be made (said once) error={:#010x} "
                 "size={}", uint32_t(hr), size);
        });
        return false;
    }
    Com<ID3D12Heap> heap(raw);
    name(heap.get(), std::format("copy slabs, card, class {} KiB", piece >> 10));
    vicious_gpu_hostmem_heap(POOL_COPIES, heap.get());
    {
        std::lock_guard g(s.heaps_lock);
        s.heaps.push_back(heap);
    }
    s.card_bytes.fetch_add(size, RELAXED);
    add(C::CardHeapsMade, 1);
    add(C::CardHeapBytes, size);
    // Pieces go to the stock in batches as they are placed (F8: a heap of 256
    // placed pieces took the worker past 250 ms at the load while the class's
    // stock was dry).
    std::vector<Piece> pieces;
    pieces.reserve(PUBLISH_BATCH);
    bool any = false;
    auto publish = [&] {
        if (pieces.empty()) return;
        live_grow(s);
        std::lock_guard g(s.card_class_locks[i]);
        for (Piece& p : pieces) s.card_classes[i].free.push_back(std::move(p));
        pieces.clear();
    };
    for (uint64_t k = 0; k < n; k++) {
        Com<ID3D12Resource> r = place(device, heap.get(), k * piece, piece);
        if (!r) break;
        uint32_t id = uint32_t(s.next_id.fetch_add(1, RELAXED));
        pieces.push_back(Piece{std::move(r), nullptr, id, true});
        any = true;
        if (pieces.size() >= PUBLISH_BATCH) publish();
    }
    publish();
    return any;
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
        add(C::BackEarly, 1);
        said_once(C::BackEarly, "a copy slab came back before the submissions it waited for finished");
    }
    Piece p = std::move(back->piece);
    std::lock_guard g(s->lock_of(back->on_card, back->cls));
    Class& c = s->class_of_(back->on_card, back->cls);
    if (references(p.resource.get()) != 1) {
        add(C::Parked, 1);
        c.parked.push_back(std::move(p));
        return;
    }
    {
        std::lock_guard l(s->live_lock);
        if (p.id < s->live.size() && s->live[p.id]) {
            s->live[p.id] = false;
        } else {
            add(C::Double, 1);
            said_once(C::Double, "a copy slab given back that was not handed out");
        }
    }
    if (back->on_card) {
        add(C::CardGivenBack, 1);
        p.fresh = false;
        c.free.push_back(std::move(p));
    } else {
        add(C::GivenBack, 1);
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
        add(C::Unparked, 1);
        retire(std::move(p), i, card);
    }
}

// The worker's turn for the card classes: parked pieces whose other holders
// let go are retired once more; a class a copy asked for whose stock is under
// half a heap gets another.
void card_turn(Slabs& s) {
    for (size_t i = 0; i < CLASSES; i++) {
        unpark(s, true, i);
        if (!s.card_wanted[i].load(RELAXED)) continue;
        if (i != 0 && s.card_asks[i].load(RELAXED) < CARD_RARE_ASKS) continue;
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
            s.card_ready[i].store(true, RELAXED);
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
    s.ready.store(true, RELAXED);
    // The card kinds' 64 KiB class (F7: 16,491 of 16,510 card makes) is stocked
    // at start with two heaps, under bound and the card target: its first
    // makes come at the load in bursts.
    s.card_wanted[0].store(true, RELAXED);
    for (int k = 0; k < 2; k++) {
        s.card_making[0].store(true, RELAXED);
        bool made = make_card_heap(s, 0);
        s.card_making[0].store(false, RELAXED);
        if (!made) break;
        s.card_ready[0].store(true, RELAXED);
    }
    size_t heaps = 0;
    {
        std::lock_guard g(s.heaps_lock);
        heaps = s.heaps.size();
    }
    logf(Level::Info, TARGET, "VICIOUS_COPY_SLABS: standing heaps made at start: {:.1f} MB in {} heaps",
         double(s.bytes.load(RELAXED)) / 1048576.0, heaps);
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
                add(C::Zeroed, dirty.size());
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

// ---- card kinds

constexpr const char* CARD_KINDS[3] = {"buffer objects", "owned", "taken"};
// Size classes as class_of's, and one more: 1 MiB or more.
constexpr size_t CARD_CLASSES = CLASSES + 1;

// Per window / run: makes by kind and class, their ns, on frame threads
// (count, ns), placed in the alias pool's heap instead (not made, not
// served), window copies (not served).
struct CardCounts {
    std::atomic<uint64_t> by[2][3][CARD_CLASSES];
    std::atomic<uint64_t> ns[2][3];
    std::atomic<uint64_t> frame[2][2];
    std::atomic<uint64_t> pooled[2];
    std::atomic<uint64_t> window[2];
    std::atomic<uint64_t> longest[2];
};
CardCounts card_;
// Small card copies (under 1 MiB, the kinds above, not pooled, not windows)
// alive now by class, and the most alive at once (by class and, in bytes, in
// all): what a standing stock must hold.
std::atomic<uint64_t> card_alive_[CLASSES];
std::atomic<uint64_t> card_alive_peak_[CLASSES];
std::atomic<uint64_t> card_alive_bytes_{0};
std::atomic<uint64_t> card_alive_bytes_peak_{0};
// Small card makes this frame, the most in a frame (window, run).
std::atomic<uint64_t> card_frame_made_{0};
std::atomic<uint64_t> card_frame_made_max_[2];

void card_live_line(const char* what, const Counts& c) {
    auto g = [&](C x) { return c[size_t(x)]; };
    Slabs* s = slabs();
    if (!s) return;
    size_t free = 0, parked = 0;
    double free_mb = 0;
    for (size_t i = 0; i < CLASSES; i++) {
        std::lock_guard l(s->card_class_locks[i]);
        free += s->card_classes[i].free.size();
        parked += s->card_classes[i].parked.size();
        free_mb += double(s->card_classes[i].free.size() * class_bytes(i));
    }
    free_mb /= 1048576.0;
    uint64_t makes = std::max<uint64_t>(g(C::CardServed) + g(C::CardCommitted), 1);
    logf(Level::Info, TARGET,
         "copy slabs, card kinds (VICIOUS_COPY_SLABS={}) {}: served from card slabs {} ({:.1f} % of the card-kind makes "
         "under 1 MiB; on frame threads {}, on the buffer-ahead worker {}; fresh pieces {}), committed as today {} (on "
         "frame threads {}, on the buffer-ahead worker {}; why: over the card bound {}, the card's target refused a "
         "heap {}, a rare class not asked {} times yet {}, stock ran dry before the worker's next heap {}); fills of "
         "reused pieces queued {} ({:.1f} MB); copies gone {}, back to the stock {}; card heaps made {} ({:.1f} MB); "
         "card slabs hold now {:.1f} MB of {} MB (in stock {} pieces, {:.1f} MB: the card memory they hold beyond "
         "today's committed copies), parked {}; MUST BE ZERO: stock ran dry with the worker 250 ms+ late on its low "
         "stock (under bound and target) {}, reused piece with no fill {}",
         mode() == 2 ? "verify" : "1", what, g(C::CardServed), double(g(C::CardServed)) * 100.0 / double(makes),
         g(C::CardServedFrame), g(C::CardServedAhead), g(C::CardServedFresh), g(C::CardCommitted),
         g(C::CardCommittedFrame), g(C::CardCommittedAhead), g(C::CardOverBound), g(C::CardBudget), CARD_RARE_ASKS,
         g(C::CardRare), g(C::CardBurst), g(C::CardFills), double(g(C::CardFillBytes)) / 1048576.0,
         g(C::CardReturned), g(C::CardGivenBack), g(C::CardHeapsMade), double(g(C::CardHeapBytes)) / 1048576.0,
         double(s->card_bytes.load(RELAXED)) / 1048576.0, card_bound() >> 20, free, free_mb, parked,
         g(C::CardMissStock), g(C::CardFillLost));
}

void card_line(const char* what, size_t w, uint64_t frames, uint64_t made_max) {
    auto take = [&](std::atomic<uint64_t>& a) { return w == 0 ? a.exchange(0, RELAXED) : a.load(RELAXED); };
    uint64_t by[3][CARD_CLASSES] = {};
    uint64_t ns[3] = {};
    for (size_t k = 0; k < 3; k++) {
        for (size_t c = 0; c < CARD_CLASSES; c++) by[k][c] = take(card_.by[w][k][c]);
        ns[k] = take(card_.ns[w][k]);
    }
    uint64_t frame[2] = {take(card_.frame[w][0]), take(card_.frame[w][1])};
    uint64_t pooled = take(card_.pooled[w]), window = take(card_.window[w]), longest = take(card_.longest[w]);
    uint64_t all = 0, small_n = 0, small_bytes = 0;
    for (size_t k = 0; k < 3; k++) {
        for (size_t c = 0; c < CARD_CLASSES; c++) all += by[k][c];
        for (size_t i = 0; i < CLASSES; i++) {
            small_n += by[k][i];
            small_bytes += by[k][i] * class_bytes(i);
        }
    }
    std::string kinds;
    for (size_t k = 0; k < 3; k++) {
        uint64_t n = 0;
        std::string classes;
        for (size_t c = 0; c < CARD_CLASSES; c++) {
            n += by[k][c];
            if (by[k][c] == 0) continue;
            if (!classes.empty()) classes += ' ';
            classes += c == CLASSES ? std::format("1 MiB+ {}", by[k][c])
                                    : std::format("{}K {}", class_bytes(c) >> 10, by[k][c]);
        }
        if (k > 0) kinds += "; ";
        kinds += std::format("{} {} ({:.1f} ms; {})", CARD_KINDS[k], n, double(ns[k]) / 1e6,
                             classes.empty() ? std::string("none") : classes);
    }
    std::string alive;
    for (size_t i = 0; i < CLASSES; i++) {
        uint64_t peak = card_alive_peak_[i].load(RELAXED);
        if (peak == 0) continue;
        if (!alive.empty()) alive += ", ";
        alive += std::format("{}K {} (most {})", class_bytes(i) >> 10, card_alive_[i].load(RELAXED), peak);
    }
    auto mb = [](uint64_t b) { return double(b) / 1048576.0; };
    logf(Level::Info, TARGET,
         "copy slabs, card kinds (VICIOUS_COPY_SLABS) {}: committed card copies made {} ({:.1f} ms, longest {:.3f} ms; "
         "{:.2f} a frame over {} frames, most in one frame {}); of them under 1 MiB (a card slab would serve) {} "
         "({:.1f} MB); on frame threads {} ({:.1f} ms); by kind: {}; not made (alias pool placement) {}, windows (not "
         "served) {}; small card copies alive now {:.1f} MB, most at once {:.1f} MB; alive by class: {}",
         what, all, double(ns[0] + ns[1] + ns[2]) / 1e6, double(longest) / 1e6,
         double(all) / double(std::max<uint64_t>(frames, 1)), frames, made_max, small_n, mb(small_bytes), frame[0],
         double(frame[1]) / 1e6, kinds, pooled, window, mb(card_alive_bytes_.load(RELAXED)),
         mb(card_alive_bytes_peak_.load(RELAXED)), alive.empty() ? std::string("none") : alive);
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

// ---- lines

std::atomic<uint64_t> frames_{0};
std::atomic<uint64_t> frames_run_{0};
std::atomic<uint64_t> run_made_max_{0};

void line(const char* what, const Counts& c, uint64_t frames, const std::array<uint64_t, CLASSES>& by_class,
          uint64_t wait_longest, uint64_t made_max) {
    auto g = [&](C x) { return c[size_t(x)]; };
    auto ms = [](uint64_t ns) { return double(ns) / 1e6; };
    uint8_t m = mode();
    if (m != 0) {
        std::string classes;
        double alive_mb = 0;
        for (size_t i = 0; i < CLASSES; i++) {
            uint64_t alive = alive_[i].load(RELAXED);
            alive_mb += double(alive * class_bytes(i));
            if (by_class[i] == 0 && alive == 0) continue;
            if (!classes.empty()) classes += ", ";
            classes += std::format("{} KiB: made {} ({:.1f} MB), alive {} ({:.1f} MB)", class_bytes(i) >> 10,
                                   by_class[i], double(by_class[i] * class_bytes(i)) / 1048576.0, alive,
                                   double(alive * class_bytes(i)) / 1048576.0);
        }
        alive_mb /= 1048576.0;
        logf(Level::Info, TARGET,
             "copy slabs (VICIOUS_COPY_SLABS={}) {}: host copies under 1 MiB made {} ({:.1f} MB; {:.2f} a frame over {} "
             "frames, most in one frame {}), of them on frame threads {}; alive now (PC memory, mirrored) {:.1f} MB; by "
             "class: {}",
             MODES[m], what, g(C::Made), double(g(C::MadeBytes)) / 1048576.0,
             double(g(C::Made)) / double(std::max<uint64_t>(frames, 1)), frames, made_max, g(C::MadeFrame), alive_mb,
             classes.empty() ? std::string("none") : classes);
        if (m >= 2) {
            uint64_t held = 0;
            size_t heaps = 0, free = 0, dirty = 0, parked = 0;
            if (Slabs* s = slabs()) {
                for (size_t i = 0; i < CLASSES; i++) {
                    std::lock_guard l(s->class_locks[i]);
                    free += s->classes[i].free.size();
                    dirty += s->classes[i].dirty.size();
                    parked += s->classes[i].parked.size();
                }
                held = s->bytes.load(RELAXED);
                std::lock_guard l(s->heaps_lock);
                heaps = s->heaps.size();
            }
            logf(Level::Info, TARGET,
                 "copy slabs (VICIOUS_COPY_SLABS) {}: served from slabs {} (zeroed on the asking thread {}), committed "
                 "as today {} (stock empty on a frame thread under the bound {} (must be zero), over the bound {}); "
                 "copies gone {}, retired by the worker {}, back to the stock {}, still held at the retirement's end "
                 "(parked again) {}, zeroed by the worker {}; heaps made {} ({:.1f} MB); standing now {:.1f} MB of {} MB "
                 "in {} heaps, pieces free {}, to zero {}, parked {}; MUST BE ZERO: handed to two live copies {}, back "
                 "before its submissions finished {}, still referenced at hand-out {}, not zero at hand-out {} (of {} "
                 "checked), bytes differ {} (compared {}, skipped {}, title changing meanwhile {})",
                 what, g(C::Served), g(C::ServedZeroedHere), g(C::Committed), g(C::MissStock), g(C::OverBound),
                 g(C::Returned), g(C::Unparked), g(C::GivenBack), g(C::Parked), g(C::Zeroed), g(C::HeapsMade),
                 double(g(C::HeapBytes)) / 1048576.0, double(held) / 1048576.0, bound() >> 20, heaps, free, dirty,
                 parked, g(C::Double), g(C::BackEarly), g(C::StillReferenced), g(C::NotZero), g(C::ZeroChecked),
                 g(C::Differs), g(C::Compared), g(C::CompareSkipped), g(C::TitleMoving));
            card_live_line(what, c);
        }
    }
    uint8_t om = one_maker_mode();
    if (om != 0) {
        std::string middle =
            om == 1 ? std::format("begun while another thread made the same copy (=1 would wait instead) {}",
                                  g(C::WouldWait))
                    : std::format("waits {} taking {:.3f} ms, longest {:.3f} ms; then found it made (duplicate makes "
                                  "avoided) {}, made it after all {}; waits given up after 200 ms {} (should be 0); "
                                  "MUST BE ZERO: a waiter's copy not holding its range {}",
                                  g(C::Waits), ms(g(C::WaitNs)), ms(wait_longest), g(C::Avoided),
                                  g(C::MadeAfterWait), g(C::WaitTimeouts), g(C::WrongAnswer));
        logf(Level::Info, TARGET,
             "one maker (VICIOUS_ONE_MAKER={}) {}: makes begun {}; {}; copies made and lost: another thread stored one "
             "first {}, the entry changed {}",
             om == 1 ? "report" : "1", what, g(C::MakesBegun), middle, g(C::LostBeaten), g(C::LostChanged));
    }
}

void at_exit() {
    Counts c{};
    for (size_t i = 0; i < CN; i++) c[i] = run_[i].load(RELAXED);
    std::array<uint64_t, CLASSES> by{};
    for (size_t i = 0; i < CLASSES; i++) by[i] = by_class_[1][i].load(RELAXED);
    uint64_t frames = frames_run_.load(RELAXED) + frames_.load(RELAXED);
    uint64_t mm = std::max(run_made_max_.load(RELAXED), frame_made_max_.load(RELAXED));
    line("summary at exit, the whole run", c, frames, by, wait_longest_[1].load(RELAXED), mm);
    if (mode() != 0) card_line("summary at exit, the whole run", 1, frames, card_frame_made_max_[1].load(RELAXED));
}

}  // namespace

// ---- Slab

Slab::Slab(void* piece, size_t cls, bool card, bool on_card, bool compare)
    : piece_(piece), cls_(cls), card_(card), on_card_(on_card), compare_(compare) {}

Slab::~Slab() { delete static_cast<Piece*>(piece_); }

ID3D12Resource* Slab::resource() const { return static_cast<Piece*>(piece_)->resource.get(); }
uint8_t* Slab::data() const { return piece_ ? static_cast<Piece*>(piece_)->data : nullptr; }
bool Slab::needs_fill() const { return on_card_ && piece_ && !static_cast<Piece*>(piece_)->fresh; }
uint64_t Slab::bytes() const { return class_bytes(cls_); }

// shadow's mirrored, for a copy of size bytes (on 64 KiB) about to be made
// in the PC's memory: counted (report), and with the slabs live a piece if
// one is in stock (none: made as today).
std::unique_ptr<Slab> copyslab_take(uint64_t size) {
    uint8_t m = mode();
    if (m == 0) return nullptr;
    std::optional<size_t> cls = class_of(size);
    if (!cls) return nullptr;
    size_t i = *cls;
    add(C::Made, 1);
    add(C::MadeBytes, size);
    bool frame = frame_thread();
    if (frame) add(C::MadeFrame, 1);
    frame_made_.fetch_add(1, RELAXED);
    by_class_[0][i].fetch_add(1, RELAXED);
    by_class_[1][i].fetch_add(1, RELAXED);
    if (m == 1) return nullptr;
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
            add(C::ServedZeroedHere, 1);
        }
        if (references(p->resource.get()) != 1) {
            add(C::StillReferenced, 1);
            said_once(C::StillReferenced, "a copy slab still referenced when handed out (left out of the stock)");
            leave(*p);
            continue;
        }
        piece = std::move(p);
        break;
    }
    if (!piece) {
        add(C::Committed, 1);
        if (s->bytes.load(RELAXED) + bytes * pieces_per_heap(i) > bound())
            add(C::OverBound, 1);
        else if (frame && s->ready.load(RELAXED))
            add(C::MissStock, 1);
        nudge(*s);
        return nullptr;
    }
    {
        std::lock_guard g(s->live_lock);
        if (piece->id < s->live.size()) {
            if (s->live[piece->id]) {
                add(C::Double, 1);
                said_once(C::Double, "a copy slab handed to two live copies");
            }
            s->live[piece->id] = true;
        }
    }
    // verify: sampled zero check (1 in 8; 1 in 64 in write-combined memory).
    uint64_t n = run_[size_t(C::Served)].load(RELAXED);
    bool card = mem_card();
    if (m == 2 && n % (card ? 64 : 8) == 0) {
        add(C::ZeroChecked, 1);
        // The piece's mapping, bytes long, held by no copy.
        const uint8_t* all = piece->data;
        if (std::any_of(all, all + bytes, [](uint8_t b) { return b != 0; })) {
            add(C::NotZero, 1);
            said_once(C::NotZero, "a copy slab not zero at hand-out");
        }
    }
    add(C::Served, 1);
    // Stock under a quarter of a heap: the worker makes more.
    bool low = false;
    {
        std::lock_guard g(s->class_locks[i]);
        low = s->classes[i].free.size() <= pieces_per_heap(i) / 4;
    }
    if (low) nudge(*s);
    return std::make_unique<Slab>(new Piece(std::move(*piece)), i, card, false, m == 2 && n % 16 == 0);
}

// shadow's uploaded_copy / owned_copy (not a window, not an alias-pool
// placement), about to make a committed card copy of size bytes (on 64 KiB):
// a card piece if one is in stock (none: committed as today, counted). A
// piece is handed out only with no other reference; one that held another
// copy must be filled whole by this copy's first upload (Slab::needs_fill).
std::unique_ptr<Slab> copyslab_take_card(uint64_t size) {
    if (!live()) return nullptr;
    std::optional<size_t> cls = class_of(size);
    if (!cls) return nullptr;
    size_t i = *cls;
    Slabs* s = slabs();
    if (!s) return nullptr;
    s->card_wanted[i].store(true, RELAXED);
    s->card_asks[i].fetch_add(1, RELAXED);
    bool frame = frame_thread();
    bool ahead = ahead_worker();
    std::optional<Piece> piece;
    for (;;) {
        std::optional<Piece> p;
        {
            std::lock_guard g(s->card_class_locks[i]);
            Class& c = s->card_classes[i];
            if (!c.free.empty()) {
                p = std::move(c.free.back());
                c.free.pop_back();
            }
        }
        if (!p) break;
        if (references(p->resource.get()) != 1) {
            add(C::StillReferenced, 1);
            said_once(C::StillReferenced, "a copy slab still referenced when handed out (left out of the stock)");
            leave(*p);
            continue;
        }
        piece = std::move(p);
        break;
    }
    if (!piece) {
        // Why it is committed, one reason each.
        add(C::CardCommitted, 1);
        if (frame)
            add(C::CardCommittedFrame, 1);
        else if (ahead)
            add(C::CardCommittedAhead, 1);
        uint64_t per = class_bytes(i) * card_pieces_per_heap(i);
        uint64_t low_since = s->card_low_since[i].load(RELAXED);
        uint64_t now = now_ns();
        if (s->card_bytes.load(RELAXED) + per > card_bound()) {
            add(C::CardOverBound, 1);
        } else if (s->card_refused.load(RELAXED)) {
            add(C::CardBudget, 1);
        } else if (i != 0 && s->card_asks[i].load(RELAXED) < CARD_RARE_ASKS) {
            add(C::CardRare, 1);
        } else if (low_since != 0 && now > low_since && now - low_since > CARD_LATE_NS &&
                   !s->card_making[i].load(RELAXED)) {
            add(C::CardMissStock, 1);
            said_once(C::CardMissStock,
                      "a card copy committed: its class's stock ran dry and the slab worker, not making a heap of it, "
                      "had not answered the low stock in 250 ms (under bound and target)");
        } else {
            // The stock ran dry before the worker's next heap (a burst, the
            // class's first heap, or the worker placing a heap's pieces now).
            add(C::CardBurst, 1);
        }
        card_low(*s, i);
        return nullptr;
    }
    {
        std::lock_guard g(s->live_lock);
        if (piece->id < s->live.size()) {
            if (s->live[piece->id]) {
                add(C::Double, 1);
                said_once(C::Double, "a copy slab handed to two live copies");
            }
            s->live[piece->id] = true;
        }
    }
    add(C::CardServed, 1);
    if (frame)
        add(C::CardServedFrame, 1);
    else if (ahead)
        add(C::CardServedAhead, 1);
    if (piece->fresh) add(C::CardServedFresh, 1);
    bool low = false;
    {
        std::lock_guard g(s->card_class_locks[i]);
        low = s->card_classes[i].free.size() <= card_pieces_per_heap(i) / 2;
    }
    if (low) card_low(*s, i);
    return std::make_unique<Slab>(new Piece(std::move(*piece)), i, false, true, false);
}

// A card piece's whole fill was queued with the copy's first upload (bytes),
// or could not be (no upload memory: must be zero).
void copyslab_card_filled(std::optional<uint64_t> bytes) {
    if (bytes) {
        add(C::CardFills, 1);
        add(C::CardFillBytes, *bytes);
    } else {
        add(C::CardFillLost, 1);
        said_once(C::CardFillLost, "a reused card slab got no fill (no upload memory): it holds its last copy's bytes");
    }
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
        add(C::CardReturned, 1);
        return;
    }
    {
        std::lock_guard g(s->class_locks[i]);
        s->classes[i].parked.push_back(std::move(*piece));
    }
    add(C::Returned, 1);
}

// A small mirrored copy alive (report): size on 64 KiB.
void copyslab_alive(uint64_t size, bool up) {
    if (mode() == 0) return;
    if (std::optional<size_t> i = class_of(size)) {
        if (up)
            alive_[*i].fetch_add(1, RELAXED);
        else
            alive_[*i].fetch_sub(1, RELAXED);
    }
}

// verify: whether this copy's first update is to be compared (once).
bool copyslab_wants_compare(const Slab& slab) {
    return slab.compare_.load(RELAXED) && slab.compare_.exchange(false, RELAXED);
}

// verify's compare: copy (the copy's bytes) against two reads of the title's
// (first, again; null: not readable, each copy.size() long); busy: shaders
// may be writing the range.
void copyslab_compared(const std::vector<uint8_t>& copy, const uint8_t* first, const uint8_t* again, bool busy) {
    if (busy || !first || !again) {
        add(C::CompareSkipped, 1);
        return;
    }
    size_t n = copy.size();
    if (std::memcmp(first, again, n) != 0) {
        add(C::TitleMoving, 1);
        return;
    }
    add(C::Compared, 1);
    if (std::memcmp(copy.data(), first, n) != 0) {
        add(C::Differs, 1);
        said_once(C::Differs, "a slab copy's bytes differ from the title's after its first update");
    }
}

// Whether the card kinds are counted (VICIOUS_COPY_SLABS set at all).
bool copyslab_card_counting() { return mode() != 0; }

// shadow: a committed card copy of kind, size bytes (on 64 KiB), was made in
// ns. Whether it is one a card slab would serve (and is so counted alive
// until copyslab_card_gone).
bool copyslab_card_made(CardKind kind, uint64_t size, uint64_t ns) {
    if (mode() == 0) return false;
    std::optional<size_t> cls = class_of(size);
    size_t c = cls.value_or(CLASSES);
    size_t k = std::min<size_t>(size_t(kind), 2);
    bool frame = frame_thread();
    for (size_t w = 0; w < 2; w++) {
        card_.by[w][k][c].fetch_add(1, RELAXED);
        card_.ns[w][k].fetch_add(ns, RELAXED);
        if (frame) {
            card_.frame[w][0].fetch_add(1, RELAXED);
            card_.frame[w][1].fetch_add(ns, RELAXED);
        }
        fetch_max(card_.longest[w], ns);
    }
    if (!cls) return false;
    size_t i = *cls;
    card_frame_made_.fetch_add(1, RELAXED);
    uint64_t n = card_alive_[i].fetch_add(1, RELAXED) + 1;
    fetch_max(card_alive_peak_[i], n);
    uint64_t b = card_alive_bytes_.fetch_add(size, RELAXED) + size;
    fetch_max(card_alive_bytes_peak_, b);
    return true;
}

// A copy copyslab_card_made said a slab would serve goes.
void copyslab_card_gone(uint64_t size) {
    if (std::optional<size_t> i = class_of(size)) {
        card_alive_[*i].fetch_sub(1, RELAXED);
        card_alive_bytes_.fetch_sub(size, RELAXED);
    }
}

// A copy of memory the GPU owns placed in the alias pool's heap (poolheap),
// or a window's: no committed make, not served.
void copyslab_card_not_served(bool window) {
    if (mode() == 0) return;
    for (size_t w = 0; w < 2; w++) (window ? card_.window[w] : card_.pooled[w]).fetch_add(1, RELAXED);
}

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
    if (one_maker_mode() == 2) making_done_.notify_all();
}

// shadow's lookup, about to make a copy of [start, end) (buffer object
// object, 0 none; in_class): true to make it (holding maker, if set, until
// the copy is stored or lost); false when another thread made it meanwhile
// (or tried): ask again.
bool copyslab_turn(uint64_t start, uint64_t end, size_t object, bool in_class, std::optional<SlabMaker>& maker) {
    uint8_t mode_now = one_maker_mode();
    if (mode_now == 0) return true;
    MakeKey key{start, end, object, in_class};
    if (std::find(mine_.begin(), mine_.end(), key) != mine_.end()) return true;
    add(C::MakesBegun, 1);
    std::unique_lock g(making_lock_);
    if (making_.contains(key)) {
        if (mode_now == 1) {
            add(C::WouldWait, 1);
        } else {
            // Wait for that making to end, then ask again.
            auto began = std::chrono::steady_clock::now();
            auto until = began + std::chrono::milliseconds(200);
            while (making_.contains(key)) {
                if (making_done_.wait_until(g, until) == std::cv_status::timeout) break;
            }
            uint64_t ns = uint64_t(
                std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - began).count());
            add(C::Waits, 1);
            add(C::WaitNs, ns);
            for (auto& w : wait_longest_) fetch_max(w, ns);
            if (!making_.contains(key)) return false;
            add(C::WaitTimeouts, 1);
        }
    }
    making_[key]++;
    g.unlock();
    mine_.push_back(key);
    maker.emplace(start, end, object, in_class);
    return true;
}

// lookup returns a copy after a wait (made: this thread made it after all);
// holds: the copy holds the asked range.
void copyslab_after_wait(bool made, bool holds) {
    add(made ? C::MadeAfterWait : C::Avoided, 1);
    if (!holds) {
        add(C::WrongAnswer, 1);
        said_once(C::WrongAnswer, "VICIOUS_ONE_MAKER: a waiter got a copy that does not hold its asked range");
    }
}

// shadow's lost: a copy made and dropped (beaten: another thread stored one
// first; else the entry changed).
void copyslab_copy_lost(bool beaten) {
    if (one_maker_mode() != 0 || mode() != 0) add(beaten ? C::LostBeaten : C::LostChanged, 1);
}

// ---- lines

// At each present.
void copyslab_frame() {
    if (mode() == 0 && one_maker_mode() == 0) return;
    static std::once_flag at_exit_once;
    std::call_once(at_exit_once, [] {
        on_exit(at_exit);
        // The slabs and their worker start at the first present (heaps made
        // off the frame threads, before the world).
        (void)slabs();
    });
    uint64_t n = frame_made_.exchange(0, RELAXED);
    fetch_max(frame_made_max_, n);
    n = card_frame_made_.exchange(0, RELAXED);
    for (auto& m : card_frame_made_max_) fetch_max(m, n);
    frames_.fetch_add(1, RELAXED);
}

// Every 5 s with the frame-rate line.
void copyslab_report() {
    if (mode() == 0 && one_maker_mode() == 0) return;
    Counts c{};
    for (size_t i = 0; i < CN; i++) c[i] = win_[i].exchange(0, RELAXED);
    uint64_t frames = frames_.exchange(0, RELAXED);
    frames_run_.fetch_add(frames, RELAXED);
    std::array<uint64_t, CLASSES> by{};
    for (size_t i = 0; i < CLASSES; i++) by[i] = by_class_[0][i].exchange(0, RELAXED);
    uint64_t wl = wait_longest_[0].exchange(0, RELAXED);
    uint64_t mm = frame_made_max_.exchange(0, RELAXED);
    fetch_max(run_made_max_, mm);
    line("the last 5 s", c, frames, by, wl, mm);
    if (mode() != 0) card_line("the last 5 s", 0, frames, card_frame_made_max_[0].exchange(0, RELAXED));
}

}  // namespace vicious::gpu::mirror

using namespace vicious::gpu::mirror;

extern "C" {

// The host's and hoststall's calls.
void vicious_gpu_copyslab_frame(void) { copyslab_frame(); }
void vicious_gpu_copyslab_report(void) {
    copyslab_report();
    ownedslab_line();  // VICIOUS_OWNED_SLABS
}
int32_t vicious_gpu_copyslab_card_counting(void) { return copyslab_card_counting() ? 1 : 0; }

}  // extern "C"

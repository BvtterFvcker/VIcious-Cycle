// Textures the GPU writes and the title's CPU reads.
//
// Readback buffers (the buffers part below): one per texture the card writes
// and the title's CPU reads, a readback buffer of the layer's that the
// title's readers read directly, filled by a copy behind each submission that
// wrote the texture (copyback_behind; an item's block, by its copy in the
// title's list). The host keeps what it writes into a texture on the host, so
// the texture's title memory holds what it held before; nothing is landed
// there. The title reaches a buffer two ways:
// - by address: the water's targets and the readback items over a texture the
//   card writes, where the title took the texture's own memory (the front end
//   replaces those functions);
// - by a read Map (copyback_mapped): the textures the title Maps with a read
//   lock (the exposure value targets, the trail map's byte grids, the 1k
//   block), whose Map is answered with the buffer's address in place of the
//   texture's memory.
//
// A read never waits for a copy. The title reads the Mapped targets a frame
// after recording their write, with no fence (the exposure targets and the
// byte grids alternate between two targets, so what it reads on the console
// is the previous write of the same target), and a wait at the Map would hold
// the recording thread until the card finished the frame before.
//
// In diagnostics builds the title's read points judge the buffer they read: a
// read Map, the water's samplers and the query step, whether a copy into it
// had run, or one two frames old or more is still in the air (the check,
// judge_read).
//
// Readback objects (readbacks.cpp): the buffers the title creates with the
// readback mark and a GPU-write bind, in either heap (the readback rings of
// gbuf_readback_create). Each is taken as the GPU's at its creation (wcheap's
// registering): one card buffer, never refreshed, asked about, snapshotted or
// compared. The ranges a list declares written in it (shader writes, copies
// into it: the copy's gpu_writes) are copied behind the submission, in the
// same list as the textures', and land at the title's address once it has
// run. The title's read lock (gbuf_readback_try_lock, 2 to 3 frames after the
// mark, no fence) waits for nothing: it finds the newest copy landed. A lock's
// close compares title memory with what the layer last left there: a CPU write
// (the vfx triangle collection's seed) goes up whole to the card.
//
// ---- the buffers
//
// By address: the water's CPU reads go through the texture's memory on the
// console: the ocean region maps (tex_rtgt_cpu_view_init_q, the query setup's
// fallbacks), the water query targets (tex_water_query_readback_step_q, state
// 3) and the water sets A and B (tex_water_uav_target_create_cpu_view_q).
// Every one of them is one level in the console's plain layout, whose rows are
// aligned to 256 bytes as a copy's rows into a buffer are, so the title's
// readers find each texel in a copy of the level into a buffer where they
// looked for it in the texture's memory. The front end replaces those
// functions whole and retargets the query step's one call; each asks here for
// the texture's buffer by its resource object (copyback_texture_buffer).
//
// By a read Map (Case::ReadMap, copyback_mapped): the textures the title Maps
// with a read lock and reads on the CPU (the exposure value targets, the
// trail map's two byte grids, the 1k block). The Map is answered with the
// texture's buffer in place of its memory. tex_lock adds its layout's offset
// of the subresource to that answer (0 for these: one level, one slice) and
// its readers read rows in order at a 256-byte pitch, the console's plain
// layout, as for the reads by address. They read between Map and Unmap,
// except the trail map's readers, which keep the pointer past the Unmap until
// the same target is locked again two calls later: the buffer is the
// texture's for its life, so the Unmap does nothing to it.
//
// The buffer (Kept): one per texture, in the readback heap, mapped for its
// life and zeros until its first copy; its rows whole (a reader of the last
// row at the row pitch stays inside it). It is filled behind each submission
// whose lists moved the texture into a write state, and once behind the next
// submission for a texture whose host copy existed before its buffer was asked
// for (copyback_behind records the copies in its list behind the runs).
// Nothing is done when the copy has run: no landing, no tiling, no write of
// title memory. A read never waits: what keeps a reader off a buffer whose
// copy has not run is the title's own rule (a ring slot is read two update
// ticks after its write was recorded, a query target two calls of its step
// after its dispatch, a Mapped target a frame or more after its write with no
// fence, as on the console), and the layer lets the title see that its
// submissions ran only once the whole submission has run, the copies behind
// it included (the host: the relay lands a flight at the fence signalled
// behind its last list, then hands the title its bottom-of-pipe values and
// fence signals).
//
// An item's block (copyback_item_block): the readback items the title makes
// over a texture the card writes (the RGBA8 capture target, the studio shot's
// target, any other) read the texture in place, two or three frames after
// their request, through the item's source (+0x18) and getter (+0x38). Such an
// item gets a buffer of the item's size, rows in order at the item's row pitch
// (+0x58), as its copy destination (+0x50) and source; its copy of the item's
// level is recorded in the title's list at the title's
// gctx_copy_from_texture_memory_q (copyback_item_copy, the list's
// copy_into_block), the texture's content at that place in the list, where
// the console's read in place found its content at the read.
//
// Released with its texture (the title's release of the resource object,
// copyback_forget) or with its item (the title's
// tex_readback_item_free_copy_dest_q, copyback_item_free), once no submission
// in flight copies into it (release). Nothing is kept mapped for a pointer the
// title may have kept: the approach keeps no mapping for old code, and a
// reader of a released texture's address faults where it reads, which names
// it.
#include "gpu/mirror/copyback.h"

#include "bridge/gpumem.h"
#include "bridge/gputitlelist.h"
#include "core/clock.h"

#include <deque>
#include <shared_mutex>
#include <unordered_map>

namespace vicious::gpu::mirror {

// An address, or why there is none (a 'static text).
struct Answer {
    size_t address = 0;
    const char* why = nullptr;
    Answer(size_t a) : address(a) {}
    static Answer refused(const char* w) {
        Answer r(0);
        r.why = w;
        return r;
    }
    explicit operator bool() const { return why == nullptr; }
    size_t operator*() const { return address; }
    const char* error() const { return why; }
};

namespace {

constexpr const char* TARGET = "vicious_gpu::copyback";
constexpr const char* TARGET_BUFFERS = "vicious_gpu::copyback::buffers";
constexpr auto RELAXED = std::memory_order_relaxed;

using core::raise_to;

// A host texture of the resource table (its handle, a reference of ours).
class HostTextureRef {
public:
    HostTextureRef() = default;
    // adopt: take over a count the caller holds.
    explicit HostTextureRef(const void* p) : p_(p) {}
    HostTextureRef(const HostTextureRef& o) : p_(o.p_ ? vicious_gpu_host_texture_retain(o.p_) : nullptr) {}
    HostTextureRef(HostTextureRef&& o) noexcept : p_(std::exchange(o.p_, nullptr)) {}
    HostTextureRef& operator=(HostTextureRef o) noexcept {
        std::swap(p_, o.p_);
        return *this;
    }
    ~HostTextureRef() {
        if (p_) vicious_gpu_host_texture_release(p_);
    }
    const void* get() const { return p_; }
    explicit operator bool() const { return p_ != nullptr; }
    // Its texture (borrowed: alive while this is).
    ID3D12Resource* texture() const { return static_cast<ID3D12Resource*>(vicious_gpu_host_texture_resource(p_)); }

private:
    const void* p_ = nullptr;
};

// The resource table's answers about the title's resource object this.
bool is_resource(void* t) { return vicious_gpu_resource_is_resource(t) != 0; }
bool title_fills(void* t) { return vicious_gpu_resource_title_fills(t) != 0; }
bool host_wrote(void* t) { return vicious_gpu_resource_host_wrote(t) != 0; }
HostTextureRef host_copy(void* t) { return HostTextureRef(vicious_gpu_resource_host_copy(t)); }
HostTextureRef host_copy_made(void* t) { return HostTextureRef(vicious_gpu_resource_host_copy_made(t)); }
std::string desc_text(void* t) {
    std::string text;
    vicious_gpu_resource_desc_text(
        t,
        [](void* ctx, const uint8_t* s, size_t n) {
            static_cast<std::string*>(ctx)->assign(reinterpret_cast<const char*>(s), n);
        },
        &text);
    return text;
}

// ---- the read Maps' counts

// Texture Maps seen (copyback_mapped): of a read lock of a texture the host
// writes or wrote; of a read lock of one the title fills that the host never
// wrote (left alone); of a lock that may write; whose out pointer is not a
// lock of tex_lock's for this resource (mode not known, left alone).
constexpr size_t MAP_READ = 0;
constexpr size_t MAP_READ_TITLE = 1;
constexpr size_t MAP_WRITE = 2;
constexpr size_t MAP_NO_LOCK = 3;
// Read Maps of a texture the host writes or wrote: answered with its readback
// buffer; with title memory, as the buffer was refused, or as the lock's
// offset of the subresource is not 0 (a premise).
constexpr size_t MAP_BUFFER = 4;
constexpr size_t MAP_REFUSED = 5;
constexpr size_t MAP_OFFSET = 6;
// The water samplers' calls the check saw (diagnostics), by set; of set B's,
// those of a slot whose written flag is not set (the title reads zeros by its
// own rule).
constexpr size_t WATER_READS = 7;  // + set
constexpr size_t WATER_UNWRITTEN = 9;
constexpr size_t N = 10;

std::atomic<uint64_t> ever_[N];

void add(size_t i, uint64_t n) { ever_[i].fetch_add(n, RELAXED); }

// ---- the buffers

// What the title reads a buffer for: counts only, the mechanism is one.
enum class Case : uint8_t {
    // An ocean region map's CPU view (tex_rtgt_cpu_view_init_q, the query
    // setup's fallbacks).
    RegionMap = 0,
    // A water query target (tex_water_query_readback_step_q).
    QueryTarget = 1,
    // A water set A or B target (tex_water_uav_target_create_cpu_view_q).
    WaterTarget = 2,
    // A readback item's block.
    Item = 3,
    // A texture the title Maps with a read lock (copyback_mapped).
    ReadMap = 4,
};
constexpr size_t CASES = 5;

const char* case_name(Case c) {
    switch (c) {
    case Case::RegionMap: return "RegionMap";
    case Case::QueryTarget: return "QueryTarget";
    case Case::WaterTarget: return "WaterTarget";
    case Case::Item: return "Item";
    case Case::ReadMap: return "ReadMap";
    }
    return "?";
}

// Said once for each Case.
#define VICIOUS_ONCE_BY(case_, ...)                                                        \
    do {                                                                                   \
        static std::once_flag once_[CASES];                                                \
        std::call_once(once_[size_t(case_)], [&] { logf(Level::Warn, TARGET_BUFFERS, __VA_ARGS__); }); \
    } while (0)
#define VICIOUS_ONCE(target, ...)                                                   \
    do {                                                                            \
        static std::once_flag once_;                                                \
        std::call_once(once_, [&] { logf(Level::Warn, target, __VA_ARGS__); });     \
    } while (0)

// The buffers' counts.
namespace bc {
constexpr size_t ASKED = 0;  // + Case
constexpr size_t AGAIN = ASKED + CASES;
constexpr size_t MADE_BY = AGAIN + 1;  // + Case
constexpr size_t MADE_BYTES_BY = MADE_BY + CASES;  // + Case
constexpr size_t MADE = MADE_BYTES_BY + CASES;
constexpr size_t MADE_BYTES = MADE + 1;
constexpr size_t RELEASED = MADE + 2;
constexpr size_t RELEASED_BYTES = MADE + 3;
constexpr size_t REFUSED = MADE + 4;
// Premises, by case: the console's layout of a texture is plain with level
// 0's rows at the buffer's pitch (the readers find texels at the console's);
// the host texture is one subresource (only the first is copied). And an
// item's row pitch below what the host's copy needs (the block's rows are
// then at the host's pitch).
constexpr size_t PITCH_DIFFERS = MADE + 5;  // + Case
constexpr size_t MORE_PARTS = PITCH_DIFFERS + CASES;  // + Case
constexpr size_t ITEM_PITCH = MORE_PARTS + CASES;
constexpr size_t COPIES_BY = ITEM_PITCH + 1;  // + Case
constexpr size_t COPY_BYTES_BY = COPIES_BY + CASES;  // + Case
constexpr size_t FIRST_COPIES = COPY_BYTES_BY + CASES;
constexpr size_t RAN = FIRST_COPIES + 1;
constexpr size_t LATENCY_FRAMES = FIRST_COPIES + 2;
constexpr size_t LATENCY_MOST = FIRST_COPIES + 3;
constexpr size_t NOT_RECORDED = FIRST_COPIES + 4;
constexpr size_t ITEMS = FIRST_COPIES + 5;
constexpr size_t ITEM_COPIES = FIRST_COPIES + 6;
constexpr size_t ITEM_NOT_COPIED = FIRST_COPIES + 7;
constexpr size_t ITEMS_FREED = FIRST_COPIES + 8;
// The check's reads (diagnostics): judged (once a frame per buffer), by case;
// before any copy had run; with a copy sent two frames ago or more not yet
// run; at an address of no buffer.
constexpr size_t READS_BY = FIRST_COPIES + 9;  // + Case
constexpr size_t READ_BEFORE_ANY = READS_BY + CASES;  // + Case
constexpr size_t READ_LATE = READ_BEFORE_ANY + CASES;  // + Case
constexpr size_t READ_NO_BUFFER = READ_LATE + CASES;
constexpr size_t N = READ_NO_BUFFER + 1;
std::atomic<uint64_t> ever[N];
void add(size_t i, uint64_t n) { ever[i].fetch_add(n, RELAXED); }
}  // namespace bc

// A readback buffer of the layer's, mapped from its making to its release.
struct Block {
    Com<ID3D12Resource> buffer;
    // Where it is mapped.
    size_t data = 0;
    uint64_t size = 0;
};

// A buffer of size bytes in the readback heap, mapped, zeroed. A committed
// buffer of its own, not a piece of a heap of ours (the host's
// read_back_buffer): a piece's memory outlives the piece and is handed out
// again, where a reader of a released buffer must find no memory (release).
std::optional<Block> make_block(uint64_t size) {
    ID3D12Device* device = host_device();
    if (!device) return std::nullopt;
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = std::max<uint64_t>(size, 1);
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.SampleDesc = {1, 0};
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ID3D12Resource* raw = nullptr;
    HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST,
                                                 nullptr, IID_PPV_ARGS(&raw));
    if (FAILED(hr) || !raw) {
        VICIOUS_ONCE(TARGET_BUFFERS,
                     "readback buffers: none could be made for a texture the card writes and the CPU reads (said once) "
                     "error={:#010x} size={}",
                     uint32_t(hr), size);
        return std::nullopt;
    }
    Com<ID3D12Resource> buffer(raw);
    vicious_gpu_hostmem_committed(VICIOUS_GPU_POOL_READ_BACK, &heap, buffer.get());
    void* data = nullptr;
    // Our read-back buffer; mapped for its life, so the whole range may be
    // read at any time.
    if (FAILED(buffer->Map(0, nullptr, &data)) || !data) return std::nullopt;
    std::memset(data, 0, size_t(size));
    bc::add(bc::MADE, 1);
    bc::add(bc::MADE_BYTES, size);
    return Block{std::move(buffer), size_t(data), size};
}

// The one place a buffer goes: released once no submission in flight copies
// into it (the host's retire). Its address is no longer memory from then on:
// a buffer of its own, its mapping goes with it (see the top of this file).
void release(Block block) {
    bc::add(bc::RELEASED, 1);
    bc::add(bc::RELEASED_BYTES, block.size);
    vicious_gpu_retire_resource(block.buffer.detach());
}

}  // namespace

// A texture's buffer.
struct Kept {
    Case case_ = Case::RegionMap;
    Com<ID3D12Resource> buffer;
    size_t data = 0;
    uint64_t size = 0;
    // The host texture's subresource 0 in the buffer, at offset 0.
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    // The frames the copies in the air were sent in, oldest first.
    std::mutex in_air_lock;
    std::deque<uint64_t> in_air;
    // The frame the last copy that has run was sent in, plus one (0: none has
    // run).
    std::atomic<uint64_t> ran_sent{0};
    // The frame the check last judged a read of it in, plus one.
    std::atomic<uint64_t> checked{0};
};

// A copy into a texture's readback buffer recorded behind a submission, sent
// in that frame: counted once the submission has run (copyback_ran).
struct TextureBack {
    std::shared_ptr<Kept> kept;
    uint64_t frame = 0;
};

namespace {

// An item's block.
struct ItemBlock {
    Block block;
    size_t resource = 0;
    uint32_t subresource = 0;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    // The footprint's rows (of blocks, for a block format).
    uint32_t rows = 0;
};

using Work = std::vector<std::pair<std::shared_ptr<Kept>, HostTextureRef>>;

struct Kepts {
    std::unordered_map<size_t, std::shared_ptr<Kept>> by_resource;
    // By the buffer's mapped address: what the check finds a reader's pointer
    // in.
    std::unordered_map<size_t, std::shared_ptr<Kept>> by_data;
    // Asked for with a host copy already made (a write sent before the ask),
    // or owed a copy that no list could take: copied once behind the next
    // submission.
    Work first;
    // The blocks of live items, by address.
    std::unordered_map<size_t, ItemBlock> items;
};

std::shared_mutex kept_lock_;
Kepts kept_;

bool in_work(const Work& work, const std::shared_ptr<Kept>& k) {
    return std::any_of(work.begin(), work.end(), [&](const auto& w) { return w.first == k; });
}

Answer make_kept(size_t resource, Case c) {
    void* t = reinterpret_cast<void*>(resource);
    if (!is_resource(t)) return Answer::refused("the texture's resource object is not one of the layer's");
    uint32_t flags = 0, samples = 0;
    if (!vicious_gpu_resource_texture_desc(t, &flags, &samples))
        return Answer::refused("the resource object is no texture, or one at a handle");
    constexpr uint32_t DEPTH = 0x2;
    if ((flags & DEPTH) != 0 || samples > 1) return Answer::refused("a depth or multisampled texture");
    // A host copy made before the ask may hold a write sent before it.
    HostTextureRef before = host_copy_made(t);
    HostTextureRef copy = before ? before : host_copy(t);
    if (!copy) return Answer::refused("no host copy of the texture");
    ID3D12Device* device = host_device();
    if (!device) return Answer::refused("no host");
    D3D12_RESOURCE_DESC d = copy.texture()->GetDesc();
    uint32_t parts = std::max<uint32_t>(d.MipLevels, 1) *
                     (d.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D ? 1 : std::max<uint32_t>(d.DepthOrArraySize, 1));
    if (parts > 1) {
        bc::add(bc::MORE_PARTS + size_t(c), 1);
        VICIOUS_ONCE_BY(c,
                        "a texture the card writes and the CPU reads has more than one subresource: its first alone is "
                        "copied case={} desc={} parts={}",
                        case_name(c), desc_text(t), parts);
    }
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    UINT rows = 0;
    UINT64 total = 0;
    device->GetCopyableFootprints(&d, 0, 1, 0, &footprint, &rows, nullptr, &total);
    if (total == 0 || total == UINT64_MAX) return Answer::refused("no copyable footprint");
    // Every row whole, the last's padding included: a reader may read the last
    // row at the row pitch.
    total = std::max<uint64_t>(total, uint64_t(footprint.Footprint.RowPitch) * rows *
                                          std::max<uint32_t>(footprint.Footprint.Depth, 1));
    // The readers find texels in the console's plain layout, rows at its pitch
    // of level 0: the buffer's rows must be at the same.
    int32_t plain = 0;
    uint64_t console_pitch = 0;
    bool known = vicious_gpu_resource_console_row(t, &plain, &console_pitch) != 0;
    if (!(known && plain && console_pitch == footprint.Footprint.RowPitch)) {
        bc::add(bc::PITCH_DIFFERS + size_t(c), 1);
        std::string console = known ? std::format("Some(({}, {}))", plain != 0, console_pitch) : std::string("None");
        VICIOUS_ONCE_BY(c,
                        "a texture the card writes and the CPU reads is not in the plain layout with rows at its "
                        "buffer's pitch (console: plain, row pitch): its readers find texels elsewhere than the "
                        "console's case={} desc={} console={} buffer={}",
                        case_name(c), desc_text(t), console, footprint.Footprint.RowPitch);
    }
    std::optional<Block> block = make_block(total);
    if (!block) return Answer::refused("no read-back buffer");
    auto k = std::make_shared<Kept>();
    k->case_ = c;
    k->buffer = std::move(block->buffer);
    k->data = block->data;
    k->size = block->size;
    k->footprint = footprint;
    size_t data = k->data;
    {
        std::unique_lock g(kept_lock_);
        auto other = kept_.by_resource.find(resource);
        if (other != kept_.by_resource.end()) {
            // Asked for on two threads at once: the first made stands.
            size_t first = other->second->data;
            g.unlock();
            release(Block{Com<ID3D12Resource>(k->buffer.get(), true), k->data, k->size});
            return first;
        }
        kept_.by_resource[resource] = k;
#ifdef VICIOUS_DIAGNOSTICS
        kept_.by_data[data] = k;
#endif
        if (before) kept_.first.emplace_back(k, copy);
    }
    bc::add(bc::MADE_BY + size_t(c), 1);
    bc::add(bc::MADE_BYTES_BY + size_t(c), total);
    if (enabled(Level::Debug, TARGET_BUFFERS))
        logf(Level::Debug, TARGET_BUFFERS,
             "readback buffers: made for a texture the card writes and the CPU reads resource={} case={} desc={} "
             "bytes={} row_pitch={}",
             resource, case_name(c), desc_text(t), total, footprint.Footprint.RowPitch);
    return data;
}

// The textures read through a buffer that the runs' lists wrote, and each
// asked for since the last submission with a host copy already made.
Work written(const void* const* runs, size_t n) {
    Work work;
    bool any_first = false;
    {
        std::shared_lock g(kept_lock_);
        if (kept_.by_resource.empty()) return work;
        for (size_t r = 0; r < n; r++) {
            std::vector<std::pair<size_t, HostTextureRef>> wrote;
            vicious_gpu_hostlist_wrote(
                runs[r],
                [](void* ctx, size_t resource, const void* texture) {
                    static_cast<std::vector<std::pair<size_t, HostTextureRef>>*>(ctx)->emplace_back(
                        resource, HostTextureRef(texture));
                },
                &wrote);
            for (auto& [resource, copy] : wrote) {
                auto it = kept_.by_resource.find(resource);
                if (it != kept_.by_resource.end() && !in_work(work, it->second))
                    work.emplace_back(it->second, std::move(copy));
            }
        }
        any_first = !kept_.first.empty();
    }
    if (any_first) {
        Work first;
        {
            std::unique_lock g(kept_lock_);
            first.swap(kept_.first);
        }
        std::erase_if(first, [&](const auto& f) { return in_work(work, f.first); });
        bc::add(bc::FIRST_COPIES, first.size());
        for (auto& f : first) work.push_back(std::move(f));
    }
    return work;
}

// Records the copies of work (written) into list: each host texture's
// subresource 0 into its buffer. The textures are in the copy source state
// (copyback_behind's barriers).
void record(ID3D12GraphicsCommandList* list, const Work& work) {
    for (const auto& [k, copy] : work) {
        // An open list; the buffer and the texture are live (the map and the
        // work hold them; a released buffer is retired past this submission).
        D3D12_TEXTURE_COPY_LOCATION dst{};
        dst.pResource = k->buffer.get();
        dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst.PlacedFootprint = k->footprint;
        D3D12_TEXTURE_COPY_LOCATION src{};
        src.pResource = copy.texture();
        src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        src.SubresourceIndex = 0;
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    }
}

// The copies of work were recorded behind a submission sent in frame.
void sent(const Work& work, uint64_t frame) {
    for (const auto& [k, copy] : work) {
        bc::add(bc::COPIES_BY + size_t(k->case_), 1);
        bc::add(bc::COPY_BYTES_BY + size_t(k->case_), k->size);
        std::lock_guard g(k->in_air_lock);
        k->in_air.push_back(frame);
    }
}

// The copies of work were not recorded (no list behind): each is owed behind
// the next submission, while its texture lives.
void not_recorded(const Work& work) {
    bc::add(bc::NOT_RECORDED, work.size());
    std::unique_lock g(kept_lock_);
    for (const auto& [k, copy] : work) {
        bool live = std::any_of(kept_.by_resource.begin(), kept_.by_resource.end(),
                                [&](const auto& e) { return e.second == k; });
        if (live && !in_work(kept_.first, k)) kept_.first.emplace_back(k, copy);
    }
}

// A copy sent in frame has run (its submission's lists have): counted,
// nothing else to do.
void ran(Kept& k, uint64_t frame) {
    {
        std::lock_guard g(k.in_air_lock);
        if (!k.in_air.empty()) k.in_air.pop_front();
    }
    k.ran_sent.store(frame + 1, RELAXED);
    uint64_t now = frame_current();
    uint64_t waited = now > frame ? now - frame : 0;
    bc::add(bc::RAN, 1);
    bc::add(bc::LATENCY_FRAMES, waited);
    raise_to(bc::ever[bc::LATENCY_MOST], waited);
}

#ifdef VICIOUS_DIAGNOSTICS
// The title reads the buffer at address (a reader's pointer: a buffer's
// start): judged once a frame per buffer, as read before any copy into it had
// run, or with a copy sent two frames ago or more not yet run (the title's
// rules read two frames or more after the write).
void judge_read(size_t address) {
    if (address == 0) return;
    std::shared_ptr<Kept> k;
    {
        std::shared_lock g(kept_lock_);
        auto it = kept_.by_data.find(address);
        if (it != kept_.by_data.end()) k = it->second;
    }
    if (!k) {
        bc::add(bc::READ_NO_BUFFER, 1);
        return;
    }
    uint64_t frame = frame_current();
    if (k->checked.exchange(frame + 1, RELAXED) == frame + 1) return;
    size_t c = size_t(k->case_);
    bc::add(bc::READS_BY + c, 1);
    if (k->ran_sent.load(RELAXED) == 0) bc::add(bc::READ_BEFORE_ANY + c, 1);
    std::optional<uint64_t> oldest;
    {
        std::lock_guard g(k->in_air_lock);
        if (!k->in_air.empty()) oldest = k->in_air.front();
    }
    if (oldest && frame >= *oldest + 2) bc::add(bc::READ_LATE + c, 1);
}

// The buffers' frame lines (copyback_report).
void buffers_report(double frames) {
    using namespace bc;
    static std::mutex last_lock;
    static std::array<uint64_t, bc::N> last{};
    std::array<uint64_t, bc::N> e{}, d{};
    for (size_t i = 0; i < bc::N; i++) e[i] = bc::ever[i].load(RELAXED);
    {
        std::lock_guard g(last_lock);
        for (size_t i = 0; i < bc::N; i++) d[i] = e[i] - last[i];
        last = e;
    }
    auto per = [&](size_t i) { return double(d[i]) / frames; };
    auto mb = [&](size_t i) { return double(d[i]) / 1e6 / frames; };
    std::array<uint64_t, CASES> by_case{};
    uint64_t now_bytes = 0;
    {
        std::shared_lock g(kept_lock_);
        for (const auto& [resource, k] : kept_.by_resource) {
            by_case[size_t(k->case_)]++;
            now_bytes += k->size;
        }
        by_case[size_t(Case::Item)] = kept_.items.size();
        for (const auto& [address, b] : kept_.items) now_bytes += b.block.size;
    }
    uint64_t now = 0;
    for (uint64_t v : by_case) now += v;
    auto sum = [&](size_t at) {
        uint64_t s = 0;
        for (size_t c = 0; c < CASES; c++) s += e[at + c];
        return s;
    };
    logf(Level::Debug, TARGET_BUFFERS,
         "  readback buffers of textures the card writes and the CPU reads: now {} ({:.2f} MB): region maps {}, query "
         "targets {}, water set targets {}, item blocks {}, read-Mapped textures {}; made since the start {} ({:.2f} "
         "MB): region maps {}, query targets {}, water set targets {}, item blocks {}, read-Mapped textures {}; "
         "released {} ({:.2f} MB); asked again {}, refused {}; asked by region views {}, the query step {}, water "
         "targets {}, read Maps {}; premises: rows at another pitch than the console's {} (of read-Mapped textures {}), "
         "more than one subresource {} (of read-Mapped textures {}), an item's pitch the host cannot write {}",
         now, double(now_bytes) / 1e6, by_case[0], by_case[1], by_case[2], by_case[3], by_case[4], e[MADE],
         double(e[MADE_BYTES]) / 1e6, e[MADE_BY], e[MADE_BY + 1], e[MADE_BY + 2], e[MADE_BY + 3], e[MADE_BY + 4],
         e[RELEASED], double(e[RELEASED_BYTES]) / 1e6, e[AGAIN], e[REFUSED], e[ASKED], e[ASKED + 1], e[ASKED + 2],
         e[ASKED + 4], sum(PITCH_DIFFERS), e[PITCH_DIFFERS + size_t(Case::ReadMap)], sum(MORE_PARTS),
         e[MORE_PARTS + size_t(Case::ReadMap)], e[ITEM_PITCH]);
    uint64_t ran_n = d[RAN];
    logf(Level::Debug, TARGET_BUFFERS,
         "  readback buffers' copies per frame: region maps {:.1f} ({:.2f} MB), query targets {:.1f} ({:.2f} MB), "
         "water set targets {:.1f} ({:.2f} MB), read-Mapped textures {:.1f} ({:.3f} MB), item blocks in the title's "
         "lists {:.2f} ({:.2f} MB); of them first copies at an ask {:.2f}; not recorded (no list behind) {:.2f}; run "
         "{:.1f}, frames from send to run mean {:.2f} (most since the start {}); items given a block since the start "
         "{}, their copies {}, not recorded {}, freed {}",
         per(COPIES_BY), mb(COPY_BYTES_BY), per(COPIES_BY + 1), mb(COPY_BYTES_BY + 1), per(COPIES_BY + 2),
         mb(COPY_BYTES_BY + 2), per(COPIES_BY + 4), mb(COPY_BYTES_BY + 4), per(COPIES_BY + 3), mb(COPY_BYTES_BY + 3),
         per(FIRST_COPIES), per(NOT_RECORDED), per(RAN),
         ran_n > 0 ? double(d[LATENCY_FRAMES]) / double(ran_n) : 0.0, e[LATENCY_MOST], e[ITEMS], e[ITEM_COPIES],
         e[ITEM_NOT_COPIED], e[ITEMS_FREED]);
    logf(Level::Debug, TARGET_BUFFERS,
         "  readback buffers' reads checked per frame (the water samplers, the query step and the read Maps; once a "
         "frame per buffer): region maps {:.1f}, water set targets {:.1f}, query targets {:.1f}, read-Mapped textures "
         "{:.1f}; of them before any copy had run {:.2f} / {:.2f} / {:.2f} / {:.2f}, with a copy sent two frames ago "
         "or more not yet run {:.2f} / {:.2f} / {:.2f} / {:.2f}; reads at no buffer {:.2f}; since the start before "
         "any copy {} / {} / {} / {}, with a late copy {} / {} / {} / {}",
         per(READS_BY), per(READS_BY + 2), per(READS_BY + 1), per(READS_BY + 4), per(READ_BEFORE_ANY),
         per(READ_BEFORE_ANY + 2), per(READ_BEFORE_ANY + 1), per(READ_BEFORE_ANY + 4), per(READ_LATE),
         per(READ_LATE + 2), per(READ_LATE + 1), per(READ_LATE + 4), per(READ_NO_BUFFER), e[READ_BEFORE_ANY],
         e[READ_BEFORE_ANY + 2], e[READ_BEFORE_ANY + 1], e[READ_BEFORE_ANY + 4], e[READ_LATE], e[READ_LATE + 2],
         e[READ_LATE + 1], e[READ_LATE + 4]);
}
#endif

// The mode of the title's lock this Map of texture resource serves, if out is
// that lock. tex_lock 0x145121690 maps a texture with Map (sub 0, the
// subresource's range, out = the lock itself: r9 = rsi = lock at 0x145121863),
// so out is a rage_tex_lock whose +0x30 is the title's texture, whose +0x20 is
// this resource, and whose +0x3C is the mode the caller set (1 read, 2 write,
// 3 read-write, 4 discard, 5 no-overwrite) [V]. Anything else has no mode here.
std::optional<uint8_t> lock_mode(void* resource, void* out) {
    std::array<uint8_t, 64> lock{};
    if (!out || !read_title(static_cast<const uint8_t*>(out), lock.data(), lock.size())) return std::nullopt;
    size_t object = 0;
    std::memcpy(&object, lock.data() + 0x30, 8);
    if (object == 0) return std::nullopt;
    size_t d3d = 0;
    if (!read_title(reinterpret_cast<const uint8_t*>(object + 0x20), reinterpret_cast<uint8_t*>(&d3d), 8) ||
        d3d != size_t(resource))
        return std::nullopt;
    return lock[0x3C];
}

}  // namespace

// Whether host state state writes the texture: render target, unordered
// access, depth write, copy or resolve destination.
bool copyback_writes(uint32_t state) {
    constexpr uint32_t WRITE_STATES = 0x4 | 0x8 | 0x10 | 0x400 | 0x1000;
    return (state & WRITE_STATES) != 0;
}

// The texture resource (its ID3D12Resource, ours) is read by the title's CPU
// for c: the address of its buffer, made at the first ask (the row pitch and
// rows of the host texture's one level in a copy). Else why there is none:
// the texture is no resource of ours, depth or multisampled, at a handle, or
// has no host copy or buffer.
Answer copyback_texture_buffer(size_t resource, uint8_t case_value) {
    Case c = Case(std::min<uint8_t>(case_value, CASES - 1));
    bc::add(bc::ASKED + size_t(c), 1);
    {
        std::shared_lock g(kept_lock_);
        auto it = kept_.by_resource.find(resource);
        if (it != kept_.by_resource.end()) {
            bc::add(bc::AGAIN, 1);
            return it->second->data;
        }
    }
    auto made = make_kept(resource, c);
    if (!made) bc::add(bc::REFUSED, 1);
    return made;
}

// The title released resource: its buffer goes (release).
void copyback_forget(size_t resource) {
    {
        std::shared_lock g(kept_lock_);
        if (!kept_.by_resource.contains(resource)) return;
    }
    std::shared_ptr<Kept> k;
    {
        std::unique_lock g(kept_lock_);
        auto it = kept_.by_resource.find(resource);
        if (it == kept_.by_resource.end()) return;
        k = std::move(it->second);
        kept_.by_resource.erase(it);
#ifdef VICIOUS_DIAGNOSTICS
        kept_.by_data.erase(k->data);
#endif
        std::erase_if(kept_.first, [&](const auto& f) { return f.first == k; });
    }
    release(Block{Com<ID3D12Resource>(k->buffer.get(), true), k->data, k->size});
}

// Whether texture resource is one the card writes, as an item's block needs
// it: a resource object of ours with console memory (not at a handle),
// neither depth nor multisampled, that the host renders to or writes (a
// target or unordered access flag), or wrote by a copy or resolve, and has a
// host copy. Any other (the title's loaded and mip textures, at handles, which
// the layer's replacements of rows 32 and 35 give their images; the title's
// own fallback textures) is the title's.
bool copyback_card_written(size_t resource) {
    void* t = reinterpret_cast<void*>(resource);
    if (!is_resource(t)) return false;
    uint32_t flags = 0, samples = 0;
    if (!vicious_gpu_resource_texture_desc(t, &flags, &samples)) return false;
    constexpr uint32_t DEPTH = 0x2;
    return (flags & DEPTH) == 0 && samples <= 1 && (!title_fills(t) || host_wrote(t)) && bool(host_copy(t));
}

// A block for an item over card-written texture resource
// (copyback_card_written) of the title's level level and slice slice, rows at
// the item's pitch pitch, at least size bytes: its address. Else why there is
// none.
Answer copyback_item_block(size_t resource, uint32_t level, uint32_t slice, uint32_t pitch,
                                                       uint32_t size) {
    void* t = reinterpret_cast<void*>(resource);
    HostTextureRef copy = host_copy(t);
    if (!copy) return Answer::refused("no host copy of the texture");
    ID3D12Device* device = host_device();
    if (!device) return Answer::refused("no host");
    D3D12_RESOURCE_DESC d = copy.texture()->GetDesc();
    uint32_t mips = std::max<uint32_t>(d.MipLevels, 1);
    uint32_t subresource = d.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D ? level : level + slice * mips;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    UINT rows = 0;
    device->GetCopyableFootprints(&d, subresource, 1, 0, &footprint, &rows, nullptr, nullptr);
    if (footprint.Footprint.RowPitch == 0 || rows == 0)
        return Answer::refused("no copyable footprint of the item's level");
    // Rows in order at the item's pitch, which its getter reads with; a pitch
    // the host's copy cannot write is said, and the host's taken.
    if (pitch >= footprint.Footprint.RowPitch && pitch % D3D12_TEXTURE_DATA_PITCH_ALIGNMENT == 0) {
        footprint.Footprint.RowPitch = pitch;
    } else {
        bc::add(bc::ITEM_PITCH, 1);
        VICIOUS_ONCE(TARGET_BUFFERS,
                     "a readback item's row pitch is not one the host's copy can write: its block's rows are at the "
                     "host's pitch={} host={}",
                     pitch, footprint.Footprint.RowPitch);
    }
    uint64_t bytes = uint64_t(footprint.Footprint.RowPitch) * rows * std::max<uint32_t>(footprint.Footprint.Depth, 1);
    std::optional<Block> block = make_block(std::max<uint64_t>(bytes, size));
    if (!block) return Answer::refused("no read-back buffer");
    size_t data = block->data;
    bc::add(bc::MADE_BY + size_t(Case::Item), 1);
    bc::add(bc::MADE_BYTES_BY + size_t(Case::Item), block->size);
    bc::add(bc::ITEMS, 1);
    std::unique_lock g(kept_lock_);
    kept_.items[data] = ItemBlock{std::move(*block), resource, subresource, footprint, rows};
    return data;
}

// The title records its copy of an item's level at the item's destination
// block, in title list list: the copy of the texture's level into the block,
// recorded there (the list's copy_into_block). False if block is no block of
// ours.
bool copyback_item_copy(size_t list, size_t block) {
    Com<ID3D12Resource> buffer;
    size_t resource = 0;
    uint32_t subresource = 0, rows = 0;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    {
        std::shared_lock g(kept_lock_);
        auto it = kept_.items.find(block);
        if (it == kept_.items.end()) return false;
        buffer = Com<ID3D12Resource>(it->second.block.buffer.get(), true);
        resource = it->second.resource;
        subresource = it->second.subresource;
        footprint = it->second.footprint;
        rows = it->second.rows;
    }
    if (vicious_gpu_list_copy_into_block(reinterpret_cast<const void*>(list), reinterpret_cast<const void*>(resource),
                                         subresource, buffer.get(), &footprint)) {
        bc::add(bc::ITEM_COPIES, 1);
        bc::add(bc::COPIES_BY + size_t(Case::Item), 1);
        bc::add(bc::COPY_BYTES_BY + size_t(Case::Item), uint64_t(footprint.Footprint.RowPitch) * rows);
    } else {
        bc::add(bc::ITEM_NOT_COPIED, 1);
        VICIOUS_ONCE(TARGET_BUFFERS, "a readback item's copy into its block was not recorded resource={}", resource);
    }
    return true;
}

// The title frees an item's copy destination block: the block goes
// (release). False if block is no block of ours.
bool copyback_item_free(size_t block) {
    std::optional<Block> b;
    {
        std::unique_lock g(kept_lock_);
        auto it = kept_.items.find(block);
        if (it == kept_.items.end()) return false;
        b = std::move(it->second.block);
        kept_.items.erase(it);
    }
    bc::add(bc::ITEMS_FREED, 1);
    release(std::move(*b));
    return true;
}

// ---- read Maps

// A Map of texture resource with read range read and out pointer out (the
// resource table's map): the address to hand the title in place of the
// texture's memory, if any.
//
// A read lock (mode 1) of a texture the host writes or wrote is the title's
// statement that its CPU reads what the GPU wrote there: the exposure value
// targets, the trail map's byte grids, the 1k block. It is answered with the
// texture's readback buffer (the buffers, Case::ReadMap), made at the first
// such Map and filled behind each submission that writes the texture, once
// behind the next for a write sent before. tex_lock adds the subresource's
// offset in its layout to the answer, the read range's start (0 for these: one
// level, one slice); a buffer holds subresource 0 at its start, so a Map with
// another offset keeps title memory (counted, said once). A texture the
// buffers refuse keeps title memory too, with no copies (counted, said once
// with the reason). Any other Map is answered with the texture's memory.
void* copyback_mapped(void* resource, const void* read, void* out) {
    constexpr uint8_t READ = 1;
    std::optional<uint8_t> mode = lock_mode(resource, out);
    if (!mode) {
        add(MAP_NO_LOCK, 1);
        return nullptr;
    }
    if (*mode != READ) {
        add(MAP_WRITE, 1);
        return nullptr;
    }
    if (title_fills(resource) && !host_wrote(resource)) {
        add(MAP_READ_TITLE, 1);
        return nullptr;
    }
    add(MAP_READ, 1);
    // The read range's start (D3D12_RANGE::Begin): the offset the title adds to
    // the answer.
    size_t offset = 0;
    if (read && !read_title(static_cast<const uint8_t*>(read), reinterpret_cast<uint8_t*>(&offset), 8)) offset = 0;
    if (offset != 0) {
        add(MAP_OFFSET, 1);
        VICIOUS_ONCE(TARGET,
                     "a read Map of a texture the card writes adds an offset to its answer: answered with title "
                     "memory, which holds no copy of the card's resource={} offset={}",
                     size_t(resource), offset);
        return nullptr;
    }
    auto buffer = copyback_texture_buffer(size_t(resource), uint8_t(Case::ReadMap));
    if (buffer) {
        add(MAP_BUFFER, 1);
#ifdef VICIOUS_DIAGNOSTICS
        judge_read(*buffer);
#endif
        return reinterpret_cast<void*>(*buffer);
    }
    add(MAP_REFUSED, 1);
    const char* why = buffer.error();
    VICIOUS_ONCE(TARGET,
                 "a read Map of a texture the card writes has no readback buffer: answered with title memory, which "
                 "holds no copy of the card's resource={} why={}",
                 size_t(resource), why);
    return nullptr;
}

// ---- the copies

// The list behind submission number of runs (n host lists) that copies each
// texture read through a readback buffer that their lists wrote (and each
// asked for since the last submission) into its buffer, and the readback
// objects' ranges they wrote (readbacks), leaving each texture in the layouts
// it has. Called once the runs' layouts are applied (the host list's
// layouts_submitted), so each host texture's layouts are those the runs leave
// it in. The textures it takes to the copy layout and back go to moved (by
// host copy), for the order between the host queues. The list closed (a
// reference of the caller's), or null.
ID3D12CommandList* copyback_behind(const void* const* runs, size_t n, uint64_t number, void (*moved)(void*, size_t),
                                   void* moved_ctx) {
    if (n == 0) return nullptr;
    const void* last = runs[n - 1];
    // The textures read through a buffer that the runs' lists wrote.
    Work kept = written(runs, n);
    // The readback objects the runs' lists wrote, and the check's compares.
    std::vector<ReadbackSpan> buffer_copies = readbacks_copies(runs, n, number);
    // VICIOUS_ALIAS_SHARE=verify: the alias pool's mirrors and byte compares
    // (the pool heap's bytes), at the end of the same list.
    void* alias = vicious_gpu_poolheap_bytes_behind(runs, n);
    if (kept.empty() && buffer_copies.empty() && !alias) return nullptr;
    uint64_t frame = frame_current();
    // Every host texture copied, once.
    std::vector<const void*> sources;
    for (const auto& [k, copy] : kept)
        if (std::find(sources.begin(), sources.end(), copy.get()) == sources.end()) sources.push_back(copy.get());
    // Behind the runs' lists each is in the layouts they leave it in (the host
    // applied them as it took the lists): taken to where a copy reads it,
    // where those do not hold that, and back.
    std::vector<uint8_t> taken(sources.size(), 0);
    void* brackets = sources.empty()
                         ? nullptr
                         : vicious_gpu_barriers_bracket_copy_source(sources.data(), sources.size(), taken.data());
    for (size_t i = 0; i < sources.size(); i++)
        if (taken[i]) moved(moved_ctx, size_t(sources[i]));
    struct Recording {
        void* brackets;
        const Work* kept;
        const std::vector<ReadbackSpan>* copies;
        void* alias;
    } rec{brackets, &kept, &buffer_copies, alias};
    void* list = vicious_gpu_hostlist_record_behind(
        last,
        [](void* ctx, void* raw) {
            auto* r = static_cast<Recording*>(ctx);
            auto* list = static_cast<ID3D12GraphicsCommandList*>(raw);
            // The textures are live (the runs and the work hold them).
            if (r->brackets) vicious_gpu_barriers_brackets_record(r->brackets, list, 0);
            if (!r->kept->empty()) vicious_gpu_barriers_reads_copied(list, 0);
            record(list, *r->kept);
            if (!r->kept->empty()) vicious_gpu_barriers_reads_copied(list, 1);
            if (r->brackets) vicious_gpu_barriers_brackets_record(r->brackets, list, 1);
            readbacks_record(list, *r->copies);
            if (r->alias) vicious_gpu_poolheap_bytes_record(r->alias, list);
        },
        &rec);
    if (brackets) vicious_gpu_barriers_brackets_drop(brackets);
    if (!list) {
        not_recorded(kept);
        readbacks_not_recorded(buffer_copies);
        if (alias) vicious_gpu_poolheap_bytes_not_recorded(alias);
        return nullptr;
    }
    if (alias) vicious_gpu_poolheap_bytes_recorded(last, alias);
    readbacks_recorded(last, std::move(buffer_copies), frame);
    sent(kept, frame);
    if (!kept.empty()) {
        std::vector<TextureBack*> backs;
        backs.reserve(kept.size());
        for (auto& [k, copy] : kept) backs.push_back(new TextureBack{k, frame});
        // The host list owns them from here (copyback_ran, or dropped).
        vicious_gpu_hostlist_defer_texture_backs(last, reinterpret_cast<void* const*>(backs.data()), backs.size());
    }
    return static_cast<ID3D12CommandList*>(list);
}

// The copies into textures' readback buffers of a submission that has run:
// counted (ran); nothing else is done with them.
void copyback_ran(std::vector<std::unique_ptr<TextureBack>> backs) {
    for (const auto& b : backs) ran(*b->kept, b->frame);
}

#ifdef VICIOUS_DIAGNOSTICS
// ---- the check

// The title reads the readback buffer at address (the buffers): the water
// query step's read of its target.
void copyback_check_read_buffer(size_t address) { judge_read(address); }

// tex_water_region_map_sample_q(query, ..) begins: the views' count is at
// query+12, their addresses at +24 and +120, 32 bytes apart; each a region
// map's readback buffer (the buffers).
void copyback_check_read_views(size_t query) {
    if (query == 0) return;
    // The title's query object, which the sampler reads (read through the
    // guarded copy: a bad pointer judges nothing).
    std::array<uint8_t, 192> q{};
    if (!read_title(reinterpret_cast<const uint8_t*>(query), q.data(), q.size())) return;
    uint32_t count = 0;
    std::memcpy(&count, q.data() + 12, 4);
    count = std::min<uint32_t>(count, 3);
    for (uint32_t k = 0; k < count; k++) {
        for (size_t at : {size_t(24 + 32 * k), size_t(120 + 32 * k)}) {
            size_t address = 0;
            std::memcpy(&address, q.data() + at, 8);
            judge_read(address);
        }
    }
}

// A water sampler of the title's CPU reads the targets at cpus (one slot's:
// set B's ring slot it reads, set A's current and previous slots), each a
// readback buffer (the buffers); written is set B's slot flag (record+0x30 ==
// 1; -1 for set A). Each call is counted; each target judged (judge_read),
// unless the title reads zeros by its own rule. set: A 0 (the shallow-water
// composite, tex_water_query_sample_set_a_q), B 1 (the compressed height
// fields' ring, tex_water_set_b_sample_cpu).
void copyback_check_read_water(uint8_t set, const size_t* cpus, size_t n, int32_t written) {
    add(WATER_READS + (set == 1 ? 1 : 0), 1);
    if (written == 0) {
        add(WATER_UNWRITTEN, 1);
        return;
    }
    for (size_t i = 0; i < n; i++) judge_read(cpus[i]);
}

// ---- the report

// The frame lines (copystat's).
void copyback_report(double frames) {
    static std::mutex last_lock;
    static std::array<uint64_t, N> last{};
    std::array<uint64_t, N> ever{}, d{};
    for (size_t i = 0; i < N; i++) ever[i] = ever_[i].load(RELAXED);
    {
        std::lock_guard g(last_lock);
        for (size_t i = 0; i < N; i++) d[i] = ever[i] - last[i];
        last = ever;
    }
    auto per = [&](size_t i) { return double(d[i]) / frames; };
    logf(Level::Debug, TARGET,
         "  texture Maps per frame: of a read lock of a texture the host writes or wrote {:.2f}: answered with its "
         "readback buffer {:.2f}, with title memory as the buffer was refused {:.2f}, as the lock's offset is not 0 "
         "{:.2f}; of a read lock of one the title fills and the host never wrote, left alone {:.2f}; of a lock that "
         "may write {:.2f}; not through a lock of tex_lock's, mode not known {:.2f}; since the start answered with the "
         "buffer {}, refused {}, an offset {}; the Map waits for no copy (0 ms)",
         per(MAP_READ), per(MAP_BUFFER), per(MAP_REFUSED), per(MAP_OFFSET), per(MAP_READ_TITLE), per(MAP_WRITE),
         per(MAP_NO_LOCK), ever[MAP_BUFFER], ever[MAP_REFUSED], ever[MAP_OFFSET]);
    buffers_report(frames);
    readbacks_report(frames);
    logf(Level::Debug, TARGET,
         "  copies back checked, the CPU water query's samplers per frame: set B (the height fields' ring) {:.1f}, of "
         "them of a slot whose written flag is not set {:.2f} (zeros by the title's rule); set A (the composite) "
         "{:.1f}; since the start {} / {}",
         per(WATER_READS + 1), per(WATER_UNWRITTEN), per(WATER_READS), ever[WATER_READS + 1], ever[WATER_READS]);
}
#endif

}  // namespace vicious::gpu::mirror

using namespace vicious::gpu::mirror;

extern "C" {

// runs: n host lists (`HostList` pointers). moved: called with each
// host texture taken to the copy layout and back (its handle's address). The
// list closed (a reference of the caller's), or null.
void* vicious_gpu_copyback_behind(const void* const* runs, size_t n, uint64_t number, void (*moved)(void*, size_t),
                                  void* moved_ctx) {
    return copyback_behind(runs, n, number, moved, moved_ctx);
}
// A copy recorded behind a submission that was never counted: its list let
// it go.
void vicious_gpu_copyback_back_drop(void* back) { delete static_cast<TextureBack*>(back); }
// The copies of a submission that has run (the host list's backs), taken.
void vicious_gpu_copyback_ran(void* const* backs, size_t n) {
    std::vector<std::unique_ptr<TextureBack>> owned;
    owned.reserve(n);
    for (size_t i = 0; i < n; i++) owned.emplace_back(static_cast<TextureBack*>(backs[i]));
    copyback_ran(std::move(owned));
}
// The address to answer the Map with, or null (title memory).
void* vicious_gpu_copyback_mapped(void* resource, const void* read, void* out) {
    return copyback_mapped(resource, read, out);
}

// 1 with the buffer's address in *out; 0 with why (a 'static text) in *why.
int32_t vicious_gpu_copyback_texture_buffer(size_t resource, uint8_t case_value, size_t* out, const char** why) {
    auto r = copyback_texture_buffer(resource, case_value);
    if (r) {
        *out = *r;
        return 1;
    }
    *why = r.error();
    return 0;
}
void vicious_gpu_copyback_forget(size_t resource) { copyback_forget(resource); }
int32_t vicious_gpu_copyback_card_written(size_t resource) { return copyback_card_written(resource) ? 1 : 0; }
int32_t vicious_gpu_copyback_item_block(size_t resource, uint32_t level, uint32_t slice, uint32_t pitch, uint32_t size,
                                        size_t* out, const char** why) {
    auto r = copyback_item_block(resource, level, slice, pitch, size);
    if (r) {
        *out = *r;
        return 1;
    }
    *why = r.error();
    return 0;
}
int32_t vicious_gpu_copyback_item_copy(size_t list, size_t block) { return copyback_item_copy(list, block) ? 1 : 0; }
int32_t vicious_gpu_copyback_item_free(size_t block) { return copyback_item_free(block) ? 1 : 0; }

#ifdef VICIOUS_DIAGNOSTICS
void vicious_gpu_copyback_check_read_buffer(size_t address) { copyback_check_read_buffer(address); }
void vicious_gpu_copyback_check_read_views(size_t query) { copyback_check_read_views(query); }
void vicious_gpu_copyback_check_read_water(uint8_t set, const size_t* cpus, size_t n, int32_t written) {
    copyback_check_read_water(set, cpus, n, written);
}
#endif

}  // extern "C"

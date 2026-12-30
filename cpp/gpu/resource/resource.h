// Heaps, committed and placed resources, and resource sizes; the title
// textures' host copies; the views of a texture in another format; the
// COM-like objects every module's tables are made of; the display planes;
// and the diagnostics of the textures behind picture faults
// (`vicious_gpu::resource`, `::texture`, `::formatviews`, `::object`,
// `::planes`, `::texlevels`).
//
// Heaps and resources are host memory and a resource's GPU address is its
// CPU address, as on the console; textures also get a host copy, and
// buffers a host copy when a draw reads them (`shadow`).
//
// Other modules hold the host copies and twins made here through handles (`resource::HostTexture`, `Twin`): each C++
// object has at most one handle at a time, made on demand and mirroring
// what never changes; the handle holds one reference of the object.
#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <windows.h>

#include <d3d12.h>
#include <dxgi1_6.h>

#include "gpu/common.h"
#include "gpu/memory/twinroom.h"

#include "bridge/formats.h"
#include "bridge/gpumem.h"
#include "bridge/gpumirror.h"
#include "bridge/gpuresource.h"
#include "core/text.h"

namespace vicious::gpu::resource {

// The layer's common calls and types.
using vicious::gpu::ADAPTER;
using vicious::gpu::answer;
using vicious::gpu::COMMAND_SIGNATURE;
using vicious::gpu::DEVICE;
using vicious::gpu::DXGI_DEVICE;
using vicious::gpu::enabled;
using vicious::gpu::env;
using vicious::gpu::env_set;
using vicious::gpu::FACTORY;
using vicious::gpu::FENCE;
using vicious::gpu::guid;
using vicious::gpu::hand_out;
using vicious::gpu::Iid;
using vicious::gpu::is;
using vicious::gpu::Level;
using vicious::gpu::log;
using vicious::gpu::logf;
using vicious::gpu::MORE_DATA;
using vicious::gpu::NOT_FOUND;
using vicious::gpu::Object;
using vicious::gpu::OUTPUT;
using vicious::gpu::PAGEABLE_IIDS;
using vicious::gpu::release_boxed;
using vicious::gpu::ROOT_SIGNATURE;
using vicious::gpu::Table;

// The object kinds common.h does not name (`object`'s).
constexpr size_t HEAP = 5, RESOURCE = 6, QUEUE = 8, ALLOCATOR = 9, LIST = 10, DESCRIPTOR_HEAP = 11, QUERY_HEAP = 13,
                 PIPELINE = 15;

constexpr std::string_view RESOURCE_TARGET = "vicious_gpu::resource";
constexpr std::string_view TEXTURE_TARGET = "vicious_gpu::texture";
constexpr std::string_view FORMATVIEWS_TARGET = "vicious_gpu::formatviews";

// ---- holders ----

// A COM pointer and the reference it holds.
template <typename T>
class Com {
public:
    Com() = default;
    // Takes over a reference.
    explicit Com(T* p) : p_(p) {}
    Com(const Com& o) : p_(o.p_) {
        if (p_) p_->AddRef();
    }
    Com(Com&& o) noexcept : p_(std::exchange(o.p_, nullptr)) {}
    Com& operator=(Com o) noexcept {
        std::swap(p_, o.p_);
        return *this;
    }
    ~Com() {
        if (p_) p_->Release();
    }
    // A new reference to `p` (borrowed).
    static Com share(T* p) {
        if (p) p->AddRef();
        return Com(p);
    }
    T* get() const { return p_; }
    T* operator->() const { return p_; }
    explicit operator bool() const { return p_ != nullptr; }
    // The address of the pointer: what a handle borrows.
    T* const* slot() const { return &p_; }
    T** put() {
        if (p_) p_->Release();
        p_ = nullptr;
        return &p_;
    }
    T* detach() { return std::exchange(p_, nullptr); }

private:
    T* p_ = nullptr;
};

// A reference to one of this side's counted objects (`retain`, `release`).
template <typename T>
class Ref {
public:
    Ref() = default;
    // Takes over a count.
    explicit Ref(T* p) : p_(p) {}
    Ref(const Ref& o) : p_(o.p_) {
        if (p_) p_->retain();
    }
    Ref(Ref&& o) noexcept : p_(std::exchange(o.p_, nullptr)) {}
    Ref& operator=(Ref o) noexcept {
        std::swap(p_, o.p_);
        return *this;
    }
    ~Ref() {
        if (p_) p_->release();
    }
    static Ref share(T* p) {
        if (p) p->retain();
        return Ref(p);
    }
    T* get() const { return p_; }
    T* operator->() const { return p_; }
    T& operator*() const { return *p_; }
    explicit operator bool() const { return p_ != nullptr; }
    T* take() { return std::exchange(p_, nullptr); }

private:
    T* p_ = nullptr;
};

// ---- the console's descriptions (as the title passes them) ----

struct HeapProperties {
    uint32_t kind, cpu_pages, pool, creation_nodes, visible_nodes;
};

struct HeapDesc {
    uint64_t size;
    HeapProperties properties;
    uint64_t alignment;
    uint32_t flags;
};

struct ResourceDesc {
    uint32_t dimension;
    uint64_t alignment;
    uint64_t width;
    uint32_t height;
    uint16_t depth_or_array_size;
    uint16_t mip_levels;
    uint32_t format;
    uint32_t sample_count;
    uint32_t sample_quality;
    uint32_t layout;
    uint32_t flags;
};

struct AllocationInfo {
    uint64_t size, alignment;
};

struct PlacedFootprint {
    uint64_t offset;
    uint32_t format, width, height, depth, row_pitch;
};

// The newer description (`D3D12_RESOURCE_DESC1`): the plain one's fields, then
// a sampler feedback mip region (width, height, depth), which begins where
// the plain one has its padding: 64 bytes, not the two one after the other.
struct ResourceDesc1 {
    uint32_t dimension;
    uint64_t alignment;
    uint64_t width;
    uint32_t height;
    uint16_t depth_or_array_size;
    uint16_t mip_levels;
    uint32_t format;
    uint32_t sample_count;
    uint32_t sample_quality;
    uint32_t layout;
    uint32_t flags;
    uint32_t mip_region[3];

    ResourceDesc plain() const {
        return ResourceDesc{dimension,    alignment,      width,  height, depth_or_array_size, mip_levels, format,
                            sample_count, sample_quality, layout, flags};
    }
};

// Where one resource goes in `resource_allocation_info2`'s placement.
struct AllocationInfo1 {
    uint64_t offset, alignment, size;
};

static_assert(sizeof(HeapProperties) == 20);
static_assert(sizeof(HeapDesc) == 48);
static_assert(sizeof(ResourceDesc) == 56);
static_assert(sizeof(ResourceDesc) == sizeof(D3D12_RESOURCE_DESC));
static_assert(sizeof(PlacedFootprint) == 32);
static_assert(sizeof(PlacedFootprint) == sizeof(D3D12_PLACED_SUBRESOURCE_FOOTPRINT));
static_assert(sizeof(ResourceDesc1) == 64);
static_assert(sizeof(ResourceDesc1) == sizeof(D3D12_RESOURCE_DESC1));
static_assert(offsetof(ResourceDesc1, flags) == offsetof(D3D12_RESOURCE_DESC1, Flags));
static_assert(offsetof(ResourceDesc1, mip_region) == offsetof(D3D12_RESOURCE_DESC1, SamplerFeedbackMipRegion));
static_assert(sizeof(AllocationInfo1) == 24);

constexpr uint32_t BUFFER = 1;
constexpr uint32_t TEXTURE_3D = 4;

// Where a barrier's range of levels, slices or planes ends: `count` from
// `first`, no further than `most` (a count of all ones is "all that
// remain", from any first).
constexpr uint32_t range_end(uint32_t first, uint32_t count, uint32_t most) {
    return first >= most ? most : first + (count < most - first ? count : most - first);
}
static_assert(range_end(1, UINT32_MAX, 6) == 6 && range_end(1, 2, 6) == 3 && range_end(7, 1, 6) == 6 &&
              range_end(0, 0, 6) == 0);
constexpr uint64_t KIB_64 = 64ull << 10;
constexpr uint64_t MIB_4 = 4ull << 20;

// A description as the words views and records key it by (56 bytes).
using Words = std::array<uint32_t, 14>;
ResourceDesc desc_of_words(const uint32_t* words);
Words words_of_desc(const ResourceDesc& desc);

// The text of a description, a size and an error as the log has them:
// `ResourceDesc { dimension: 3, ... }`,
// `AllocationInfo { size: .., alignment: .. }`,
// `Error { code: HRESULT(0x..), message: ".." }`; `Some(..)` / `None`.
std::string resource_desc_text(const ResourceDesc& d);
std::string resource_desc_option_text(const ResourceDesc* d);
std::string resource_info_text(const AllocationInfo& a);
std::string resource_error_text(HRESULT code);
std::string resource_error_option_text(std::optional<HRESULT> code);
std::string resource_formats_text(const std::vector<uint32_t>& formats);

// ---- resource.cpp: formats, sizes and layouts ----

// The interfaces a heap and a resource answer for (PAGEABLE_IIDS last).
extern const Iid HEAP_IIDS[4];
extern const Iid RESOURCE_IIDS[4];

// Bytes per element and the element's width in texels (4 for block
// compression), by DXGI format number. None for 1-bit and video formats.
// The console adds 116/117 (10-bit float color), 118-120 (16-bit depth
// with 8-bit stencil, two planes: 3 bytes per texel), 189 (signed 10-bit
// color), 190 (two 4-bit channels) and 191 (24/8 color).
std::optional<std::pair<uint64_t, uint64_t>> resource_element(uint32_t format);
// The layout library's description of a texture described by `desc`: the
// description's layout field is `0x100 | swizzle mode`, 1 linear, 0 the
// library's pick. False for none.
bool resource_texture_desc(const ResourceDesc& desc, vicious_tex_texture_desc_t& out);
// A texture's layout in console memory, as the console's layout library
// gives it (`vicious-hle`'s `xg` serves the same).
std::unique_ptr<vicious_tex_texture_t> resource_texture_layout(const ResourceDesc& desc);
// Bytes and alignment a resource takes (`footprint`).
std::optional<AllocationInfo> resource_footprint(const ResourceDesc& desc);
// A format as the host has it: the console's 16-bit depth with stencil
// (and its typeless views) has no PC format: the 24-bit ones stand in.
uint32_t resource_pc_format(uint32_t format);
// The format of a texture the host GPU renders to or writes as unordered
// access, for the title's `format` (stand-ins for formats the host refuses).
uint32_t resource_target_format(uint32_t format);
// The typeless format of a format's family (itself if it has none).
uint32_t resource_family(uint32_t format);
// sRGB formats and their linear twins.
constexpr std::pair<uint32_t, uint32_t> SRGB[3] = {{29, 28}, {91, 87}, {93, 88}};
// Depth formats with their typeless family.
constexpr std::pair<uint32_t, uint32_t> DEPTH_FORMATS[4] = {{20, 19}, {40, 39}, {45, 44}, {55, 53}};
// Mip levels, the full chain for 0.
uint32_t resource_mip_count(const ResourceDesc& desc);
// A footprint's bytes in a buffer: every row pitched but the last.
std::optional<uint64_t> resource_footprint_bytes(const PlacedFootprint& f);
// For a read back through a host buffer: the footprint at offset 0 with its
// rows pitched as the host wants them, then the bytes that buffer needs,
// the bytes of a row, the rows and the title's own pitch.
std::optional<std::pair<PlacedFootprint, std::array<uint64_t, 4>>> resource_footprint_host_rows(
    const PlacedFootprint& f);
// The host's description of the texture the title describes with `desc`.
ResourceDesc resource_host_desc(const ResourceDesc& desc);
// The placed textures' descriptions (words).
Words resource_placed_desc_from(const uint32_t* desc, uint32_t first, uint32_t mips);
bool resource_placed_layout_desc(const uint32_t* desc, vicious_tex_texture_desc_t& out);
std::optional<D3D12_RESOURCE_DESC> resource_placed_host_desc(const uint32_t* desc);
std::optional<uint64_t> resource_placed_bytes(const uint32_t* desc);
Words resource_placed_desc_key(const uint32_t* desc);
std::optional<uint64_t> resource_placed_bytes_from(const uint32_t* desc, uint32_t first);
uint32_t resource_first_mip(const uint32_t* view, size_t len);

// Device methods.
void resource_copyable_footprints(const Object* self, const ResourceDesc* desc, uint32_t first, uint32_t count,
                                  uint64_t base, PlacedFootprint* layouts, uint32_t* rows, uint64_t* row_sizes,
                                  uint64_t* total);
AllocationInfo* resource_allocation_info(AllocationInfo* out, const Object* self, uint32_t visible, uint32_t count,
                                         const ResourceDesc* descs);
AllocationInfo* resource_allocation_info2(AllocationInfo* out, const Object* self, uint32_t visible,
                                          uint32_t count, const ResourceDesc1* descs, AllocationInfo1* each);
HeapProperties* resource_custom_heap_properties(HeapProperties* out, const Object* self, uint32_t nodes,
                                                uint32_t kind);
HRESULT resource_create_heap(const Object* self, const HeapDesc* desc, const uint8_t* iid, const void** out);

// The title's allocator for committed resources' memory.
using AllocRoutine = void* (*)(size_t size, uint64_t attributes);
using FreeRoutine = void (*)(void* at, uint64_t attributes);
void resource_use_allocator(AllocRoutine alloc, FreeRoutine free);

// Zeroed host memory standing in for GPU memory.
class Memory {
public:
    // A committed resource's memory: from the title's allocator if the
    // runtime named one, else our own; zeroed either way.
    static HRESULT for_resource(AllocationInfo info, uint32_t heap_kind, std::unique_ptr<Memory>& out);
    // `size` zeroed bytes aligned to `alignment` (a power of two).
    static HRESULT zeroed(uint64_t size, uint64_t alignment, std::unique_ptr<Memory>& out);
    ~Memory();
    uint8_t* ptr() const { return ptr_; }
    uint64_t address() const { return uint64_t(uintptr_t(ptr_)); }
    std::optional<uint64_t> attributes() const { return attributes_; }
    Memory(const Memory&) = delete;
    Memory& operator=(const Memory&) = delete;

private:
    Memory() = default;
    static HRESULT make(AllocationInfo info, std::unique_ptr<Memory>& out);
    uint8_t* ptr_ = nullptr;
    size_t size_ = 0;
    size_t alignment_ = 0;
    std::optional<uint64_t> attributes_;
};

struct Heap {
    Object object;
    HeapDesc desc;
    std::unique_ptr<Memory> memory;
};
uint32_t resource_heap_release(const void* self);

// ---- resource_host.cpp: host copies and twins ----

// Counts the memory lines read: depth textures with unordered access (made,
// bound as depth, cleared as depth, unordered views refused); colour twins
// alive, depth textures with unordered access left without one, copies
// into depth textures and into twins since the last line; depth planes
// drawn from their twins since the last line and twins lacking what was
// written to the plane; host textures alive and their bytes; host copies of
// title textures made.
extern std::atomic<uint64_t> DEPTH_UNORDERED[4];
extern std::atomic<uint64_t> TWINS[4];
// What the twins alive take on the card.
uint64_t twin_bytes();
extern std::atomic<uint64_t> PLANE_DRAWS[2];
extern std::atomic<uint64_t> HOST_TEXTURES[2];
extern std::atomic<uint64_t> COPIES_MADE;

// A title texture's host copy and the state it is in, or a texture of the
// layer's own (`rest`). Lists that use the texture hold it until they are
// reset.
class HostTexture {
public:
    // The host copy of a title texture, made in host layout `layout`.
    static HostTexture* make(Com<ID3D12Resource> texture, uint32_t layout);
    // A texture of the layer's own that rests in legacy state `rest`.
    static HostTexture* own(Com<ID3D12Resource> texture, uint32_t rest);
    // The host copy of a resource object at a loaded handle (`mips`):
    // its bytes on the card are counted with the handle's texture.
    static HostTexture* at_handle(Com<ID3D12Resource> texture, uint32_t rest);

    void retain() { refs.fetch_add(1, std::memory_order_relaxed); }
    void release();

    // The layout each subresource has after the lists submitted so far, as
    // barrier ranges: the whole texture, or each subresource by its index.
    std::vector<std::pair<std::array<uint32_t, 6>, uint32_t>> layouts() const;
    // A barrier of the title's in a list now submitted leaves the
    // subresources `sub` (a barrier's range) in host layout `layout`.
    void stated(const std::array<uint32_t, 6>& sub, uint32_t layout);
    // A view in one of its castable formats was made of it: counted once.
    void note_cast_view();
    bool title_written() const { return (flags & 0x7) == 0; }
    bool is_fed() const { return fed.load(std::memory_order_relaxed); }
    bool feed() { return fed.exchange(true, std::memory_order_relaxed); }
    void note_list_write() { list_wrote.store(true, std::memory_order_relaxed); }
    bool take_list_write() { return list_wrote.exchange(false, std::memory_order_relaxed); }
    bool castable_to(uint32_t format) const;

    std::atomic<uint32_t> refs{1};
    Com<ID3D12Resource> texture;
    // Its mips, array slices (one for a volume) and planes.
    uint32_t shape[3] = {1, 1, 1};
    // The bytes the host gives it.
    uint64_t bytes = 0;
    // Its resource flags, as made.
    uint32_t flags = 0;
    // Whether its contents come from title memory (`fills`).
    bool filled = false;
    // Its contents went up at one of the title's events since it was made.
    std::atomic<bool> fed{false};
    // The last ExecuteCommandLists call with a list that said nothing of that
    // call uses it again (HostList::letting_go).
    mutable std::atomic<uint64_t> let_go_in{0};
    // Diagnostics: a list recorded it in a write state since its last
    // upload at a lock of a texture the host writes.
    std::atomic<bool> list_wrote{false};
    // The formats outside its family it was made castable to.
    std::vector<uint32_t> casts;
    // A view in one of `casts` was made of it: counted while it lives.
    std::atomic<bool> cast_viewed{false};
    // For a texture of the layer's own: the legacy state it rests in.
    std::optional<uint32_t> rest;
    // last frame + 1 the title had it in a paint layout (barriers)
    std::atomic<uint64_t> painted{0};
    // Render-target views of its mips, made when a discard first clears it
    // (barriers).
    std::once_flag zero_once;
    Com<ID3D12DescriptorHeap> zero_views;

private:
    HostTexture() = default;
    ~HostTexture();
    mutable std::mutex lock_;
    uint32_t all_ = 0;
    std::vector<uint32_t> each_;
};
using HostRef = Ref<HostTexture>;

// The colour twin of a depth texture the title also writes as unordered
// access (and, for one with a stencil plane, the twin of each plane and the
// buffer the stencil plane is copied through).
class Twin {
public:
    void retain() { refs.fetch_add(1, std::memory_order_relaxed); }
    void release();

    std::atomic<uint32_t> refs{1};
    // The colour texture.
    HostRef colour;
    // For a depth texture with a stencil plane: the buffer the stencil
    // plane and its twin are copied through.
    Com<ID3D12Resource> through;
    // The copyable footprints of the stencil plane's mips and slices in
    // `through`.
    std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> through_rows;
    // For a depth texture with a stencil plane: the twin of its depth plane.
    HostRef plane;
    // What its textures take on the card.
    uint64_t bytes = 0;
    // Where it shares memory with the others: what it has of that.
    std::shared_ptr<memory::TwinRoom> room;
    // Diagnostics: `colour` and `plane` were handed out for an unordered
    // access view or barrier since they were made.
    std::atomic<bool> asked[2] = {false, false};

private:
    friend struct TwinMaker;
    Twin() = default;
    ~Twin();
};
using TwinRef = Ref<Twin>;

// What a title texture has on the host: its host copy and, for a depth
// texture shaders also write, the colour twin.
struct Made {
    HostRef host;
    TwinRef twin;
};

// ---- resource_object.cpp: the title's resource objects ----

// A resource's memory: its own, or a range of a heap it holds a reference
// to, memory the title mapped itself, or none (an object at a loaded handle,
// whose handle stands where an address would be).
struct Backing {
    enum Kind : uint8_t { Committed, Placed, Address, Handle } kind = Committed;
    std::unique_ptr<Memory> memory;
    const Object* heap = nullptr;
    uint64_t offset = 0;
    uint8_t* address = nullptr;
    uint64_t handle = 0;
};

// A title texture's host side (`Hosted`).
struct Hosted {
    std::mutex lock;
    // The host copy (and twin) once made.
    // Once `ready` is set it stays as it is until the object goes: read with
    // no lock and lent, not counted (resource_hosted).
    std::optional<Made> made;
    std::atomic<bool> ready{false};
    // The layout and clear value the title created the texture with.
    uint32_t layout = 0;
    std::optional<std::array<uint32_t, 5>> clear;
    // Not made, and not asked for again before this time (resource_ms; 0: not
    // refused, REFUSED_FOR_GOOD: never); the rest before the next asking.
    std::atomic<int64_t> refused_until{0};
    int64_t refused_rest = 0;
    // (How many stand in this hut and work, though its owner may leave: under the lock of all huts.)
    uint32_t looks = 0;
    std::atomic<bool> placed{false};
    std::atomic<bool> evented{false};
    std::atomic<bool> host_written{false};
    std::atomic<bool> locked{false};
    // The formats the title's own castable list names.
    std::vector<uint32_t> casts;
};

struct Resource {
    Object object;
    ResourceDesc desc{};
    HeapProperties heap{};
    uint32_t heap_flags = 0;
    Backing backing;
    Hosted host;
    uint8_t* data() const;
    ~Resource();
};

// How a title texture came to be, for the texture events' counts.
enum class Creation : uint32_t { Address = 0, Committed = 1, Heap = 2, PlacedView = 3 };
std::string_view resource_creation_name(Creation c);

// Why a shader view placed in the memory of a texture the host writes is
// left to the copy.
enum class Left : uint32_t { Shape = 0, NotCastable = 1 };
// The kind of texture object `resource_object_at` found.
enum class ObjectAt : uint32_t { HostWritten = 1, Created = 2 };

// A title texture whose memory starts at an address.
// A look at a texture object of the title's outside its table's lock: until
// it ends the object's memory stays (its destruction waits for it).
class Looked {
public:
    Looked() = default;
    explicit Looked(size_t object) : object_(object) {}
    Looked(Looked&& o) noexcept : object_(std::exchange(o.object_, 0)) {}
    Looked& operator=(Looked&& o) noexcept {
        std::swap(object_, o.object_);
        return *this;
    }
    ~Looked();

private:
    size_t object_ = 0;
};

struct AtAddress {
    const Object* resource;
    bool placed;
    ResourceDesc desc;
    HostRef host;
    Looked look{};
};

Resource& resource_of(const void* self);
bool resource_is_resource(const void* self);
bool resource_fills(const ResourceDesc& desc);
Creation resource_creation(const Object* self);
bool resource_evented(const Object* self);
bool resource_addressed(const Object* self);
const Object* resource_alias_of(const Object* self);
// None: no such pair; else a view of `written` (host copy `host`) or why not.
struct CastAt {
    bool ok;
    Left left;
    const Object* written;
    HostRef host;
};
std::optional<CastAt> resource_cast_at(uint64_t address, const uint32_t* desc, uint32_t format);
bool resource_made_for_views(const Object* self);
bool resource_title_fills(const Object* self);
bool resource_follow_locks(const Object* self);
const char* resource_lock_excluded(const Object* self);
std::string resource_shape(const Object* self);
bool resource_host_waits(const Object* self);
// How many textures the host had no room for and that are asked for again;
// asks again for those whose rest is over.
size_t resource_refusals();
void resource_ask_refused();
bool resource_host_copy_stated(const Object* self);
// Lent: valid while the object lives; whoever keeps it longer counts it.
const Made* resource_hosted(const Object* self, bool make);
ID3D12Resource* const* resource_host_made(const Object* self);
uint64_t resource_placed_textures();
ID3D12Resource* const* resource_host_resource(const Object* self);
HostRef resource_host_copy(const Object* self);
const Made* resource_host_side(const Object* self);
bool resource_host_wrote(const Object* self);
bool resource_note_host_written(const Object* self);
std::optional<bool> resource_host_copy_fed(const Object* self);
HostRef resource_host_copy_made(const Object* self);
std::optional<std::pair<const uint8_t*, ResourceDesc>> resource_texture_memory(const Object* self);
std::optional<std::pair<uint8_t*, uint64_t>> resource_buffer_bytes(const Object* self);
bool resource_stands_in(const Object* self);
bool resource_depth_and_unordered(const Object* self);
ID3D12Resource* const* resource_twin_resource(const Object* self);
ID3D12Resource* const* resource_twin_plane_resource(const Object* self);
std::optional<uint32_t> resource_view_format(const Object* self);
std::vector<AtAddress> resource_textures_at(uint64_t address);
std::optional<ObjectAt> resource_object_at(uint64_t address);
std::string resource_describe_at(uint64_t address, std::optional<const Object*> viewed);
std::optional<Com<ID3D12Resource>> resource_placed_host_texture(const uint32_t* desc);
uint64_t resource_placed_filler_twins();
const Object* resource_texture_at(uint64_t address, const uint32_t* desc);

HRESULT resource_create_committed(const Object* self, const HeapProperties* heap, uint32_t heap_flags,
                                  const ResourceDesc* desc, uint32_t state, const void* clear, const uint8_t* iid,
                                  const void** out);
HRESULT resource_create_committed3(const Object* self, const HeapProperties* heap, uint32_t heap_flags,
                                   const ResourceDesc* desc, uint32_t layout, const void* clear,
                                   const Object* protected_session, uint32_t castable_count,
                                   const uint32_t* castable, const uint8_t* iid, const void** out);
HRESULT resource_create_at_address(const Object* self, uint64_t address, const ResourceDesc* desc, uint32_t layout,
                                   const void* clear, const uint8_t* iid, const void** out);
HRESULT resource_create_placed(const Object* self, const Object* heap, uint64_t offset, const ResourceDesc* desc,
                               uint32_t state, const void* clear, const uint8_t* iid, const void** out);

// ---- resource_host.cpp ----

// The colour twin for a texture described by `desc` whose host copy is
// `depth`, if the title asks for depth and unordered access both.
TwinRef resource_twin_texture(const ResourceDesc& desc, ID3D12Resource* depth, bool unordered);
// A host texture like the title's (`host_texture`): with the formats outside
// its family it is castable to. `title`: the title's own castable list, none
// for a texture made for views placed in memory.
std::optional<std::pair<Com<ID3D12Resource>, std::vector<uint32_t>>> resource_host_texture(
    const ResourceDesc& desc, uint32_t state, const void* clear, const std::vector<uint32_t>* title, size_t at,
    HRESULT* why = nullptr, bool filled_at_once = false);
// Diagnostics: the census of the memory lines (`vicious_gpu_resource_census`).
constexpr const char* RESOURCE_KINDS[4] = {"depth", "render target", "unordered access only", "none of these"};

// The handle of a host copy or twin: the object with a reference of the
// holder's, or null.
const void* host_arc(HostTexture* h);
const void* twin_arc(Twin* t);
// The host device (null before it is made) and its `ID3D12Device10`.
inline ID3D12Device* host_device() { return static_cast<ID3D12Device*>(vicious_gpu_host_device()); }
ID3D12Device10* host_device10();
// Names a host object when names are on (`host::name`).
template <typename F>
void name_host(void* object, F text) {
    if (vicious_gpu_object_names_on() == 0) return;
    std::string t = text();
    vicious_gpu_name(object, t.data(), t.size());
}

// ---- texture.cpp ----

// Brings `placed`, the texture of a view the title placed in the memory of
// `source` in another format, up to date with what the host wrote to
// `source`. False if the copy cannot be made.
bool texture_alias(const void* list, ID3D12GraphicsCommandList* command_list, const Object* placed,
                   const Object* source);
// A host copy or resolve writes `resource`.
void texture_host_written(const Object* resource);
// Diagnostics: a texture the title placed at `address` was made.
void texture_placed_in_host_written(uint64_t address, const uint32_t* desc);
// The title released a resource.
void texture_forget(size_t resource);
// Diagnostics: a use of title texture `resource`, one the title fills.
void texture_used(const Object* resource);
void texture_unfed_line(double frames);
// Diagnostics: whether a host texture's contents are the title's to state.
bool texture_title_written(ID3D12Resource* texture);
// One subresource to detile into upload memory (`texture::Part`,
// `#[repr(C)]`): the title's level and array slice, and where its rows go
// (the footprint's offset is from the upload memory) with their count.
struct TexturePart {
    uint32_t mip, slice;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
    uint32_t rows;
};
static_assert(sizeof(TexturePart) == 48);
// Detiles `parts` of a texture laid out as `view` (a layout as its owner
// holds it: a relocated one has its mips moved) from `tiled` into upload
// memory at `data`. False if one could not be.
bool texture_detile_into(const vicious_tex_view_t* view, const uint8_t* tiled, size_t tiled_len, uint8_t* data,
                         const TexturePart* parts, size_t n);
// Whether `[at, at + len)` is committed memory.
bool texture_committed(const uint8_t* at, size_t len);
// How many bytes of `[at, at + len)` are committed memory.
uint64_t texture_mapped_bytes(const uint8_t* at, size_t len);

// ---- formatviews.cpp ----

// The host device to make castable textures with, if the host casts.
ID3D12Device10* formatviews_casting();
// Whether the pair table casts textures written as `written` to `read`.
bool formatviews_pair(uint32_t written, uint32_t read);
// The formats outside its family a host texture of `format` is made
// castable to.
std::vector<uint32_t> formatviews_casts_for(uint32_t format, uint32_t flags, uint32_t samples,
                                            const uint32_t* title, size_t n);
// Counts (the order of `formatviews::N`'s explicit numbers).
enum class FormatCount : size_t {
    Made = 0,
    Alive,
    AliveBytes,
    AliveViewed,
    NoCap,
    Failed,
    Views,
    LeftShape,
    LeftNotCastable,
    Copies,
    Both,
    OtherFamily,
    SameFamilyOther,
    TitleLists,
};
constexpr size_t FORMAT_COUNTS = 14;
void formatviews_add(FormatCount n, uint64_t by);
void formatviews_sub(FormatCount n, uint64_t by);
void formatviews_both_ways(std::string_view name);
void formatviews_same_family(uint32_t own, uint32_t view);
void formatviews_report(double frames);

// ---- object.cpp ----
// The methods every table shares, interface answers, private data, names,
// and the slots no module fills (`vicious_gpu::object`).

// AddRef: the count after.
uint32_t object_add_ref(const Object* self);
// Release of a static object (never freed): the count after, never below 0.
uint32_t object_release(const Object* self);
// One reference let go of an object that is freed at its last: the count
// before (0: none was held; 1: the caller frees it).
uint32_t object_let_go(const Object* self);
// Answers an interface query (or any call handing out an object): a new
// reference to `found`, or null and E_NOINTERFACE (said); E_POINTER for no
// `out`. The implementation of `answer` (cpp\gpu\common.h).
HRESULT object_answer(size_t kind, const uint8_t* iid, const void* found, const void** out);
// Whether `iid` is one of the `n` ids at `known`.
bool object_is(const uint8_t* iid, const Iid* known, size_t n);
// Hands a new object to the title as one of `known`: `taken` when it was
// handed out (else the caller frees it); S_FALSE for no `out`.
HRESULT object_hand_out(size_t kind, const void* object, const uint8_t* iid, const Iid* known, size_t n,
                        const void** out, bool& taken);
// An object is freed: its private data goes.
void object_forget(const void* self);
HRESULT object_get_private_data(const Object* self, const uint8_t* id, uint32_t* size, uint8_t* data);
// Null data removes the entry.
HRESULT object_set_private_data(const Object* self, const uint8_t* id, uint32_t size, const uint8_t* data);
// Fills a D3D12 table's object methods (slots 3, 4 and 6 of `n`): private
// data and name (setting an interface as private data stays unwritten).
void object_d3d12_object(const void** table, size_t n);
// The name the title gave object `self`, once: for the name of its host
// copy. (Taken, not read: an object that ends with its name still here
// would hand it to the next one made at its address.)
std::optional<std::string> object_title_name(const void* self);
// The object methods' name setter: names reach our log, and the host copy
// made after it where host objects are named.
HRESULT object_set_name(const Object* self, const uint16_t* name);
// The device-child method: the device that made the object, as any of the
// interfaces the device itself answers to.
HRESULT object_parent_device(const Object* self, const uint8_t* iid, const void** out);
// Accepts and ignores (debug-only settings).
HRESULT object_ignore();
// The first `n` slots (up to 160) of a table of kind `kind` that log and
// fail, but AddRef and Release; callers fill in what they have. Tables are
// made longer than the interfaces we know, so that a method a newer title
// adds logs instead of jumping into whatever follows the table.
void object_missing_table(size_t kind, const void** table, size_t n);

// ---- planes.cpp ----
// The display planes of a present, drawn into the window's back buffer
// (`vicious_gpu::planes`).

// Records into `list`, a list of the layer's own, the draw of `plane` over
// all of `back`: `back` a render target of `width` x `height` and `format`,
// `plane` readable by pixel shaders and viewed as `viewed`; blended over
// what `back` holds (`blend`) or in place of it. The draw sets the list's
// descriptor heap, root signature, pipeline, target, viewport, scissor and
// topology and puts none of them back. False if nothing was drawn. `host`:
// the host the caller was given, handed back for its target view.
bool planes_record(const void* host, ID3D12Device* device, ID3D12GraphicsCommandList* list, ID3D12Resource* back,
                   uint32_t width, uint32_t height, DXGI_FORMAT format, ID3D12Resource* plane, DXGI_FORMAT viewed,
                   bool blend);
// Whether a plane of `plane_width` x `plane_height` is drawn into a target
// of `width` x `height` with the area filter (larger either way) rather
// than the stretch.
bool planes_area(uint64_t plane_width, uint32_t plane_height, uint32_t width, uint32_t height);

#ifdef VICIOUS_DIAGNOSTICS
// ---- texlevels.cpp (diagnostics) ----
// The textures behind two picture faults (`vicious_gpu::texlevels`).

// How a bound texture view stands (as `texlevels`' kinds).
// Registry textures: every viewed level's bytes there at its last read; its
// first copy not drained at the bind; no read of it ever had bytes; pages
// of a viewed level not there at its last read. Texture objects the
// title's events feed: fed; fed, with pages not there at its last fill.
constexpr size_t TEXLEVELS_FULL = 0, TEXLEVELS_NOT_DRAINED = 1, TEXLEVELS_NEVER = 2, TEXLEVELS_MISSING = 3,
                 TEXLEVELS_OBJ_FED = 4, TEXLEVELS_OBJ_MISSING = 5;
// A stage bound a view found as `kind`, `clamped` (its first level finer
// than the host texture holds): counted; true when the texture is to be
// named ([`texlevels_row`]).
bool texlevels_bound(size_t kind, bool clamped);
// The named texture's row: the view's levels (first, end), the first the
// host texture holds, the first whose bytes were all there.
void texlevels_row(size_t kind, bool clamped, const vicious_gpu_texlevels_tex& tex, uint32_t first, uint32_t end,
                   uint32_t held, uint32_t present);
// A host slot made at once (`held` false) or held from a registry record
// while a list that may run before the copy was unfinished: counted; true
// when it is to be named ([`texlevels_named`]). `moved`: -1 none, else
// whether the old texture is still in the registry.
bool texlevels_exposed(size_t cls, bool held, int32_t moved, uint8_t before, bool in_flight);
void texlevels_named(size_t cls, std::string_view name);
void texlevels_bind(size_t list, uint64_t handle);
void texlevels_reset(size_t list);
void texlevels_submitted(size_t list, uint64_t number);
bool texlevels_in_flight(uint64_t handle, uint64_t before);
// The two lines, per frame.
void texlevels_report(double frames);
#endif

}  // namespace vicious::gpu::resource

// The title list's barriers, copies, clears, queries and bottom-of-pipe
// writes (list.cpp's, as they were).

#include "gpu/list/titlelist.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cstring>
#include <format>

#include "bridge/gpu.h"
#include "bridge/gpumem.h"
#include "bridge/gpuqueue.h"
#include "bridge/gpurender.h"
#include "bridge/gpurt.h"
#include "gpu/descriptor/descriptor.h"
#include "gpu/host/host.h"
#include "gpu/mirror/shared.h"
#include "gpu/resource/resource.h"
#include "gpu/resource/views.h"

namespace vicious::gpu::list {

using commands::Written;
using commands::WrittenKind;
using resource::Com;

namespace {

const Object* obj(const void* p) { return static_cast<const Object*>(p); }

constexpr uint32_t COPY_DEST = 0x400;
constexpr uint32_t COPY_SOURCE = 0x800;
// hostmem::Pool's Bind.
constexpr uint32_t POOL_BIND = 6;

// A resource barrier as titles pass it: type, flags, then a resource and
// either a subresource and two states (transition) or a second resource
// (aliasing). The same layout as the host's.
struct Barrier {
    uint32_t kind;
    uint32_t flags;
    const void* first;
    uint64_t second;
    uint64_t last;
};
static_assert(sizeof(Barrier) == sizeof(D3D12_RESOURCE_BARRIER));

// A copy location as titles pass it, laid out as the host's: a resource,
// then a subresource index (type 0) or a placed footprint (type 1).
struct CopyLocation {
    const void* resource;
    uint32_t kind;
    resource::PlacedFootprint footprint;
};
static_assert(sizeof(CopyLocation) == sizeof(D3D12_TEXTURE_COPY_LOCATION));
constexpr uint32_t FOOTPRINT = 1;

ID3D12Resource* host_resource(const void* r) {
    ID3D12Resource* const* t = resource::resource_host_resource(obj(r));
    return t ? *t : nullptr;
}

std::string footprint_text(const resource::PlacedFootprint& f) {
    return std::format("PlacedFootprint {{ offset: {}, format: {}, width: {}, height: {}, depth: {}, row_pitch: {} }}",
                       f.offset, f.format, f.width, f.height, f.depth, f.row_pitch);
}

D3D12_RESOURCE_BARRIER transition(ID3D12Resource* resource, D3D12_RESOURCE_STATES before,
                                  D3D12_RESOURCE_STATES after) {
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = resource;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = before;
    b.Transition.StateAfter = after;
    return b;
}

// A buffer of the host's that shaders may write (hostmem pool `pool`).
Com<ID3D12Resource> uav_piece(uint32_t pool, uint64_t size) {
    return Com<ID3D12Resource>(static_cast<ID3D12Resource*>(vicious_gpu_host_uav_piece(pool, size)));
}

// The barrier on host resources, or none if it names a resource the host
// GPU does not have (buffers so far), or is a transition of a texture:
// recorded here as the texture barrier it stands for
// (barriers_title_transition).
std::optional<Barrier> host_barrier(const commands::HostList& list, const Barrier& b) {
    // A title texture's host texture is named by enhanced barriers alone
    // (barriers.cpp): a legacy barrier that names one names no resource on
    // the host, which is every resource. A texture of the layer's own (an
    // object at a loaded handle) is named as it is.
    auto host = [](const void* r) -> std::optional<const void*> {
        auto made = resource::resource_host_side(obj(r));
        if (!made || !made->host) return std::nullopt;
        resource::HostTexture* copy = made->host.get();
        return copy->rest ? static_cast<const void*>(copy->texture.get()) : nullptr;
    };
    switch (b.kind) {
    case 0: {
        // A split barrier's first half: its second half transitions.
        constexpr uint32_t BEGIN_ONLY = 1;
        if (b.flags & BEGIN_ONLY) return std::nullopt;
        if (resource::resource_host_side(obj(b.first)))
            commands::barriers_title_transition(list, reinterpret_cast<size_t>(b.first), uint32_t(b.second),
                                                uint32_t(b.second >> 32), uint32_t(b.last));
        return std::nullopt;
    }
    case 1: {
        Barrier out = b;
        if (b.first) {
            auto h = host(b.first);
            if (!h) return std::nullopt;
            out.first = *h;
        }
        if (b.second != 0) {
            auto h = host(reinterpret_cast<const void*>(b.second));
            if (!h) return std::nullopt;
            out.second = reinterpret_cast<uint64_t>(*h);
        }
        return out;
    }
    case 2: {
        Barrier out = b;
        if (b.first) {
            // A depth texture's unordered access is its colour twin's (the
            // host gives the depth texture none): the barrier is on the
            // texture shaders write, one of the layer's own.
            if (ID3D12Resource* const* twin = resource::resource_twin_resource(obj(b.first)); twin && *twin) {
                out.first = *twin;
            } else {
                auto h = host(b.first);
                if (!h) return std::nullopt;
                out.first = *h;
            }
        }
        return out;
    }
    default:
        return std::nullopt;
    }
}

// An unordered access barrier on every resource: earlier shader writes
// finish before later work reads or writes.
constexpr Barrier UAV_BARRIER{2, 0, nullptr, 0, 0};

// `len` bytes at `offset` of a title buffer, if they are inside it.
uint8_t* buffer_range(const void* buffer, uint64_t offset, uint64_t len) {
    auto bytes = resource::resource_buffer_bytes(obj(buffer));
    if (!bytes) return nullptr;
    const uint64_t end = offset + len;
    if (end < offset) return nullptr;
    if (end > bytes->second) {
        logf(Level::Warn, TARGET, "copies: a range reaches outside its buffer offset={} len={} size={}", offset, len,
             bytes->second);
        return nullptr;
    }
    return bytes->first + offset;
}

// A GPU copy of the title's, `len` bytes from title address `src` to `dst`,
// of which a side is memory the GPU owns (regions_owned), or whose source
// lies in a buffer object of bufobj's class: recorded where the list stands,
// on the card, from the source's host copy into the destination's. A side
// the GPU does not own is handled as a shader's read or write of its copy:
// the source brought up to date from title memory before the lists, the
// destination declared written and put back into title memory after the
// submission. A buffer object's copy holds the object's bytes as they were at
// the recording (its first use uploads them; `tex_cmd_copy`'s staging buffer
// is released right after the copy is recorded). False otherwise: the copy
// is done in title memory at submission, as before.
bool copy_owned(const commands::HostList& list, uint64_t dst, uint64_t src, uint64_t len) {
    const size_t n = size_t(len);
    // A buffer object of the class as the destination leaves it first: the
    // copy then finds its mirrored copy.
    resource::bufobj_destination(size_t(dst), n);
    // The fed heap (heapfeed) as either side: its card buffer holds what the
    // card wrote there, and a copy into it made in title memory would not
    // reach it. A piece (pieces) as either side: its bytes are on the card
    // only.
    const bool owned_side = mirror::regions_owned(size_t(dst), n) || mirror::regions_owned(size_t(src), n) ||
                            mirror::heapfeed_holds(dst, len) || mirror::heapfeed_holds(src, len) ||
                            mirror::pieces_holds(dst) || mirror::pieces_holds(src);
    if (len == 0 || !(owned_side || resource::bufobj_in_one(size_t(src), n))) {
        // Partly over a taken buffer (wcheap): made in title memory, whose
        // bytes there are not the GPU's (counted).
        if (len > 0 && (mirror::regions_touches_taken(size_t(dst), n) || mirror::regions_touches_taken(size_t(src), n)))
            mirror::regions_refused(mirror::RegionRefused::CopyPart, size_t(dst), n);
        return false;
    }
    mirror::ShadowRef from = mirror::shadow_find(src, len, __FILE__, __LINE__);
    mirror::ShadowRef to = mirror::shadow_find(dst, len, __FILE__, __LINE__);
    if (!from || !to || vicious_gpu_host_device() == nullptr) {
        // Only a buffer object's source: done in title memory, which holds
        // its bytes.
        if (!owned_side) return false;
        mirror::regions_refused(mirror::RegionRefused::TitleCopy, size_t(dst), n);
        return true;
    }
    if (from->left(src) < len || to->left(dst) < len) {
        if (!owned_side) return false;
        mirror::regions_refused(mirror::RegionRefused::TitleCopy, size_t(dst), n);
        return true;
    }
    draw::shadow_refresh(list, from.get(), src, len, draw::ask_sized(mirror::Who::CopySource, len));
    draw::shadow_refresh(list, to.get(), dst, len, draw::ask_sized(mirror::Who::CopyDest, len));
    draw::shadow_gpu_writes(list, to.get(), dst, len);
    const uint64_t at = src - from->start, into = dst - to->start;
#ifdef VICIOUS_DIAGNOSTICS
    if (owned_side) {
        vicious_gpu_regions_on_card(size_t(dst), size_t(src), n);
        list.note_op([&] {
            return std::format("title copy {:#x} -> {:#x} ({:#x} bytes) on the card, memory the GPU owns", src, dst,
                               len);
        });
    } else {
        list.note_op([&] {
            return std::format("title copy {:#x} -> {:#x} ({:#x} bytes) on the card, from a buffer object's copy",
                               src, dst, len);
        });
    }
#endif
    commands::barriers_wait(list, commands::Wait::CopyBefore);
    if (from == to) {
        // One buffer: through one of the list's own.
        Com<ID3D12Resource> through = uav_piece(POOL_BIND, len);
        if (!through) {
            mirror::regions_refused(mirror::RegionRefused::TitleCopy, size_t(dst), n);
            return true;
        }
        list.list->CopyBufferRegion(through.get(), 0, from->buffer.get(), at, len);
        const D3D12_RESOURCE_BARRIER b =
            transition(through.get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE);
        list.list->ResourceBarrier(1, &b);
        commands::barriers_wait(list, commands::Wait::CopyBetween);
        list.list->CopyBufferRegion(to->buffer.get(), into, through.get(), 0, len);
        list.keep(through.get());
    } else {
        list.list->CopyBufferRegion(to->buffer.get(), into, from->buffer.get(), at, len);
    }
    commands::barriers_wait(list, commands::Wait::CopyAfter);
    return true;
}

// Whether one of two resources is a target in a stand-in format and the
// other is not (resource_target_format): their texels differ in size, so the
// host cannot copy between them (logged once).
bool unlike(const void* dst, const void* src) {
    const bool differ = resource::resource_stands_in(obj(dst)) != resource::resource_stands_in(obj(src));
    if (differ)
        VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET,
                               "copies: a copy between a stand-in target and title-format texels skipped (said once) "
                               "dst={} src={}",
                               dst, src));
    return differ;
}

void defer_copy(const commands::HostList& list, uint8_t* dst, const uint8_t* src, size_t len, draw::StepFrom from) {
    vicious_gpu_hostlist_defer_copy(list.host, dst, src, len, uint32_t(from));
}

void note_used(ID3D12Resource* texture, const void* resource) {
#ifdef VICIOUS_DIAGNOSTICS
    // A source the title fills holds what its statements put there
    // (diagnostics: a use before any, counted).
    if (resource::texture_title_written(texture)) resource::texture_used(obj(resource));
#else
    (void)texture;
    (void)resource;
#endif
}

// The buffer and offset a buffer-to-texture copy reads `bytes` of title
// memory at `data` from, memory the GPU owns: its host copy, where the offset
// suits a placed footprint (512 bytes); else a buffer of the list's own the
// bytes are first copied into on the card. None (said once) if there is no
// host copy.
std::optional<std::pair<Com<ID3D12Resource>, uint64_t>> owned_footprint_source(const commands::HostList& list,
                                                                             uint64_t data, uint64_t bytes) {
    mirror::ShadowRef shadow = mirror::shadow_find(data, bytes, __FILE__, __LINE__);
    if (!shadow || shadow->left(data) < bytes) {
        mirror::regions_refused(mirror::RegionRefused::TitleCopy, size_t(data), size_t(bytes));
        return std::nullopt;
    }
    draw::shadow_refresh(list, shadow.get(), data, bytes, draw::ask_sized(mirror::Who::CopySource, bytes));
#ifdef VICIOUS_DIAGNOSTICS
    vicious_gpu_regions_on_card(0, size_t(data), size_t(bytes));
#endif
    const uint64_t at = data - shadow->start;
    commands::barriers_wait(list, commands::Wait::CopyBefore);
    if (at % D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT == 0)
        return std::make_pair(Com<ID3D12Resource>::share(shadow->buffer.get()), at);
    Com<ID3D12Resource> through = uav_piece(POOL_BIND, bytes);
    if (!through) {
        mirror::regions_refused(mirror::RegionRefused::TitleCopy, size_t(data), size_t(bytes));
        return std::nullopt;
    }
    // The range lies in the live copy (checked above); `through` is fresh,
    // so in the common state until this copy.
    list.list->CopyBufferRegion(through.get(), 0, shadow->buffer.get(), at, bytes);
    const D3D12_RESOURCE_BARRIER b =
        transition(through.get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list.list->ResourceBarrier(1, &b);
    list.keep(through.get());
    return std::make_pair(std::move(through), uint64_t(0));
}

// Records a texture to buffer copy (a read back) of copy_texture_region into
// `list`, or says why not.
const char* read_back(const commands::HostList& list, CopyLocation dst, uint32_t x, uint32_t y, uint32_t z,
                      CopyLocation src, const uint32_t* source_box) {
    if (dst.kind != FOOTPRINT || src.kind == FOOTPRINT) return "not a texture subresource into a placed footprint";
    if (x != 0 || y != 0 || z != 0) return "a destination corner other than the footprint's";
    if (vicious_gpu_host_device() == nullptr) return "no host";
    auto rows_of = resource::resource_footprint_host_rows(dst.footprint);
    if (!rows_of) return "an unknown format";
    const resource::PlacedFootprint footprint = rows_of->first;
    const auto [size, row, rows, pitch] = rows_of->second;
    // The title's buffer holds every row at its own pitch.
    const uint64_t bytes = pitch * (rows - 1) + row;
    uint8_t* data = buffer_range(dst.resource, dst.footprint.offset, bytes);
    if (!data) return "a destination outside its buffer";
    // A buffer object of bufobj's class there leaves it: the texels go to
    // title memory.
    resource::bufobj_destination(reinterpret_cast<size_t>(data), size_t(bytes));
    ID3D12Resource* texture = host_resource(src.resource);
    if (!texture) return "no host texture";
    const auto* host_box = reinterpret_cast<const D3D12_BOX*>(source_box);
    // Memory the GPU owns: straight into its host copy, on the card, where
    // the title's rows are pitched as the host's and the offset suits a
    // placed footprint; else not made (said once).
    if (mirror::regions_owned(reinterpret_cast<size_t>(data), size_t(bytes))) {
        resource::PlacedFootprint title = dst.footprint;
        title.offset = 0;
        const uint64_t address = reinterpret_cast<uint64_t>(data);
        mirror::ShadowRef copy = mirror::shadow_find(address, bytes, __FILE__, __LINE__);
        const bool same = std::memcmp(&title, &footprint, sizeof title) == 0;
        if (!copy || copy->left(address) < bytes || !same ||
            (address - copy->start) % D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT != 0) {
            mirror::regions_refused(mirror::RegionRefused::Readback, size_t(address), size_t(bytes));
            return "into memory the GPU owns, with rows or an offset the host cannot copy to";
        }
        draw::shadow_refresh(list, copy.get(), address, bytes, draw::ask_sized(mirror::Who::CopyDest, bytes));
        draw::shadow_gpu_writes(list, copy.get(), address, bytes);
#ifdef VICIOUS_DIAGNOSTICS
        vicious_gpu_regions_on_card(size_t(address), 0, size_t(bytes));
#endif
        title.offset = address - copy->start;
        note_used(texture, src.resource);
        uses(list, src.resource, COPY_SOURCE);
        CopyLocation from = src;
        from.resource = texture;
        CopyLocation to = dst;
        to.resource = copy->buffer.get();
        to.footprint = title;
        commands::barriers_wait(list, commands::Wait::CopyBefore);
        // Both locations in the host's layout, naming a live texture and the
        // live host copy, which the list keeps; the footprint lies in the
        // copy (checked above); the box is the title's.
        list.list->CopyTextureRegion(reinterpret_cast<const D3D12_TEXTURE_COPY_LOCATION*>(&to), 0, 0, 0,
                                     reinterpret_cast<const D3D12_TEXTURE_COPY_LOCATION*>(&from), host_box);
        commands::barriers_wait(list, commands::Wait::CopyAfter);
        return nullptr;
    }
    Com<ID3D12Resource> buffer(static_cast<ID3D12Resource*>(vicious_gpu_host_read_back_buffer(size)));
    if (!buffer) return "no read-back buffer";
    note_used(texture, src.resource);
    uses(list, src.resource, COPY_SOURCE);
    CopyLocation from = src;
    from.resource = texture;
    CopyLocation to = dst;
    to.resource = buffer.get();
    to.footprint = footprint;
#ifdef VICIOUS_DIAGNOSTICS
    list.note_op([&] {
        return std::format("read back of {} sub {} into buffer {}+{:#x}: {} rows of {} bytes", src.resource,
                           uint32_t(src.footprint.offset), dst.resource, dst.footprint.offset, rows, row);
    });
#endif
    // Both locations in the host's layout, naming a live texture and our
    // buffer, which the list keeps until it is reset; the box is the
    // title's.
    list.list->CopyTextureRegion(reinterpret_cast<const D3D12_TEXTURE_COPY_LOCATION*>(&to), 0, 0, 0,
                                 reinterpret_cast<const D3D12_TEXTURE_COPY_LOCATION*>(&from), host_box);
    vicious_gpu_hostlist_defer_read_back(list.host, buffer.get(), data, size_t(row), size_t(rows), size_t(pitch));
    return nullptr;
}

// The title wrote a value at the bottom of the pipe (not a timestamp, not a
// query result): listed (diagnostics).
void value_written(const void* self, uint64_t address, uint64_t value) {
    VICIOUS_GPU_ZONE_FINE("list: write a value");
    if (address == 0 || !self) return;
#ifdef VICIOUS_DIAGNOSTICS
    if (const OwnedHost* h = host_of(self))
        op_line(*h, [&] { return std::format("WRITE VALUE at {:#x} value {:#x}", address, value); });
#else
    (void)value;
#endif
}

}  // namespace

// A command of the title's about to be recorded into the list uses title
// texture `resource` in a way that needs legacy state `state`
// (HostList::uses): nothing for a resource with no host texture.
void uses(const commands::HostList& list, const void* resource, uint32_t state) {
    if (auto made = resource::resource_host_side(obj(resource)); made && made->host)
        draw::list_uses(list, reinterpret_cast<size_t>(resource), made->host.get(), state);
}

// Returns the console's barrier "actions" (none).
uint32_t barrier(const void* self, uint32_t count, const void* barriers) {
    VICIOUS_GPU_ZONE_FINE("list: barrier");
    SplitRec split(self, 3);  // `VICIOUS_SUBMIT_SPLIT`
    const OwnedHost* h = host_of(self);
    if (!h || !barriers) return 0;
    const commands::HostList& list = h->view();
    const auto* given = static_cast<const Barrier*>(barriers);
    std::vector<Barrier> host;
    host.reserve(count);
    for (uint32_t i = 0; i < count; i++)
        if (auto b = host_barrier(list, given[i])) host.push_back(*b);
    // Buffers have host copies, not resources the barrier can name: a
    // barrier on one waits for every shader write before it.
    bool buffer = false;
    for (uint32_t i = 0; i < count && !buffer; i++)
        buffer = given[i].kind != 1 && given[i].first && resource::resource_buffer_bytes(obj(given[i].first));
    if (buffer) {
        host.push_back(UAV_BARRIER);
#ifdef VICIOUS_DIAGNOSTICS
        mirror::copystat_add(mirror::CopyStat::WaitsForBuffers, 1);
#endif
    }
    if (!host.empty()) {
        vicious_gpu_hostlist_six_forget(list.host);
#ifdef VICIOUS_DIAGNOSTICS
        commands::barriers_other_barrier(list);
#endif
        commands::barriers_recorded++;
        // The same layout; borrowed resource pointers, never released through
        // this array.
        list.list->ResourceBarrier(UINT(host.size()), reinterpret_cast<const D3D12_RESOURCE_BARRIER*>(host.data()));
    }
    return 0;
}

// Buffer to buffer: both are host memory, copied at submission (on the card
// where a side is memory the GPU owns, copy_owned).
void copy_buffer_region(const void* self, const void* dst, uint64_t dst_offset, const void* src, uint64_t src_offset,
                        uint64_t len) {
    VICIOUS_GPU_ZONE_FINE("list: copy buffer region");
    const OwnedHost* h = host_of(self);
    if (!h) return;
    uint8_t* to = buffer_range(dst, dst_offset, len);
    if (!to) return;
    uint8_t* from = buffer_range(src, src_offset, len);
    if (!from) return;
    if (vicious_gpu_rt_size_copied(h->get(), reinterpret_cast<size_t>(to), reinterpret_cast<size_t>(from), len))
        return;
    if (copy_owned(h->view(), reinterpret_cast<uint64_t>(to), reinterpret_cast<uint64_t>(from), len)) return;
    defer_copy(h->view(), to, from, size_t(len), draw::StepFrom::CopyRegion);
}

// D3D12 copies between textures of one format family; another pair is said
// (its first four, then as they double).
void same_family(DXGI_FORMAT to, DXGI_FORMAT from) {
    if (to == from || resource::resource_family(uint32_t(to)) == resource::resource_family(uint32_t(from))) return;
    static std::atomic<uint64_t> times{0};
    const uint64_t n = times.fetch_add(1, std::memory_order_relaxed) + 1;
    if (n <= 4 || std::has_single_bit(n))
        logf(Level::Warn, TARGET, "copies: a texture copy between two format families, {} to {}: {} so far", uint32_t(from),
             uint32_t(to), n);
}

// Whether a texture copy moves nothing, or puts texels where they are: no
// effect on the console, an error in D3D12.
bool nothing_to_copy(const CopyLocation& dst, uint32_t x, uint32_t y, uint32_t z, const CopyLocation& src,
                     const D3D12_BOX* box) {
    if (box && (box->left >= box->right || box->top >= box->bottom || box->front >= box->back)) return true;
    // (a place that is no footprint begins with its subresource's number)
    if (dst.kind == FOOTPRINT || src.kind == FOOTPRINT || dst.resource != src.resource ||
        uint32_t(dst.footprint.offset) != uint32_t(src.footprint.offset))
        return false;
    return box ? x == box->left && y == box->top && z == box->front : (x | y | z) == 0;
}

void copy_resource(const void* self, const void* dst, const void* src) {
    VICIOUS_GPU_ZONE_FINE("list: copy resource");
    const OwnedHost* h = host_of(self);
    if (!h) return;
    const commands::HostList& list = h->view();
    ID3D12Resource* to = host_resource(dst);
    ID3D12Resource* from = host_resource(src);
    // (onto itself: nothing to do, and D3D12 takes none)
    if (to && to == from) return;
    if (to && from) {
        if (unlike(dst, src)) return;
        same_family(to->GetDesc().Format, from->GetDesc().Format);
        note_used(from, src);
        uses(list, dst, COPY_DEST);
        uses(list, src, COPY_SOURCE);
        resource::texture_host_written(obj(dst));
#ifdef VICIOUS_DIAGNOSTICS
        list.note_op([&] { return std::format("copy resource {} to {}", src, dst); });
#endif
        list.list->CopyResource(to, from);
        return;
    }
    auto a = resource::resource_buffer_bytes(obj(dst));
    auto b = resource::resource_buffer_bytes(obj(src));
    if (a && b) {
        const uint64_t len = std::min(a->second, b->second);
        if (!copy_owned(list, reinterpret_cast<uint64_t>(a->first), reinterpret_cast<uint64_t>(b->first), len))
            defer_copy(list, a->first, b->first, size_t(len), draw::StepFrom::CopyResource);
    }
}

void copy_resource_x(const void* self, const void* dst, const void* src, uint32_t) { copy_resource(self, dst, src); }

// Texture to texture on the GPU; buffer to texture through an upload buffer
// filled at submission; texture to buffer, a read back.
void copy_texture_region(const void* self, const void* dst_at, uint32_t x, uint32_t y, uint32_t z, const void* src_at,
                         const uint32_t* source_box) {
    VICIOUS_GPU_ZONE_FINE("list: copy texture region");
    const OwnedHost* h = host_of(self);
    if (!h || !dst_at || !src_at) return;
    const commands::HostList& list = h->view();
    const CopyLocation dst = *static_cast<const CopyLocation*>(dst_at);
    const CopyLocation src = *static_cast<const CopyLocation*>(src_at);
    ID3D12Resource* to = host_resource(dst.resource);
    if (!to) {
        // Texture to buffer: a read back. The list copies the texels into a
        // host buffer of ours; once it has run they go to the title's buffer
        // (HostList::defer_read_back). The title reads two tiny float targets
        // back every frame (5x1 and 1x1 RGBA32F, 80 and 16 bytes: one run),
        // and read a buffer nobody wrote.
        static std::atomic<uint64_t> copies{0};
        const uint64_t n = copies.fetch_add(1, std::memory_order_relaxed) + 1;
        const char* refused = read_back(list, dst, x, y, z, src, source_box);
        if (n <= 16 || n % 4096 == 0 || refused) {
            static std::atomic<uint64_t> refusals{0};
            if (refused && refusals.fetch_add(1, std::memory_order_relaxed) >= 16) return;
            std::string source = "None";
            if (ID3D12Resource* r = host_resource(src.resource)) {
                const D3D12_RESOURCE_DESC d = r->GetDesc();
                source = std::format("Some(\"{}x{} f{} mips {}\")", d.Width, d.Height, uint32_t(d.Format), d.MipLevels);
            }
            auto bytes = resource::resource_footprint_bytes(dst.footprint);
            logf(Level::Debug, TARGET,
                 "copies: a texture to buffer copy (a read back) copies={} made={} source={} source_kind={} "
                 "destination_kind={} destination_offset={} destination_bytes={}",
                 n, refused ? std::format("Err(\"{}\")", refused) : std::string("Ok(())"), source, src.kind, dst.kind,
                 dst.footprint.offset, bytes ? std::format("Some({})", *bytes) : std::string("None"));
        }
        return;
    }
    if (unlike(dst.resource, src.resource)) return;
    if (nothing_to_copy(dst, x, y, z, src, reinterpret_cast<const D3D12_BOX*>(source_box))) return;
    CopyLocation from = src;
    Com<ID3D12Resource> upload;  // keeps the source alive while this call records it
#ifdef VICIOUS_DIAGNOSTICS
    std::optional<std::pair<uint64_t, uint64_t>> read;
#endif
    if (src.kind == FOOTPRINT) {
        auto bytes = resource::resource_footprint_bytes(src.footprint);
        if (vicious_gpu_host_device() == nullptr || !bytes) return;
        uint8_t* data = buffer_range(src.resource, src.footprint.offset, *bytes);
        if (!data) return;
        uint64_t offset = 0;
        // Memory the GPU owns: from its host copy, on the card.
        if (mirror::regions_owned(reinterpret_cast<size_t>(data), size_t(*bytes))) {
            auto placed = owned_footprint_source(list, reinterpret_cast<uint64_t>(data), *bytes);
            if (!placed) return;
            upload = std::move(placed->first);
            offset = placed->second;
        } else {
            void* buffer = nullptr;
            uint8_t* staging = nullptr;
            if (!vicious_gpu_hostlist_upload(list.host, *bytes, &buffer, &staging)) return;
            upload = Com<ID3D12Resource>(static_cast<ID3D12Resource*>(buffer));
            if (draw::hair_colours(to)) {
                // Read now: by the submission the title may have written the next frame's rows here, and
                // hair would take colours by this frame's places from that frame's rows.
                const uint64_t source = mirror::pieces_readable(reinterpret_cast<uint64_t>(data), mirror::PieceReader::Fill);
                mirror::safecopy_step_begin();
                mirror::copy_mapped(staging, reinterpret_cast<const uint8_t*>(source), size_t(*bytes), false, __FILE__,
                                    __LINE__);
                mirror::safecopy_step_end();
            } else {
                // The list owns this mapped D3D12 upload buffer. Wine can report
                // its address as MEM_FREE, so use the host-upload path.
                draw::list_defer_fill(list, staging, data, size_t(*bytes), draw::StepFrom::FillFootprint);
            }
        }
        from.resource = upload.get();
        from.footprint.offset = offset;
#ifdef VICIOUS_DIAGNOSTICS
        read = std::make_pair(upload->GetGPUVirtualAddress() + offset, *bytes);
#endif
    } else {
        ID3D12Resource* texture = host_resource(src.resource);
        if (!texture) return;
        same_family(to->GetDesc().Format, texture->GetDesc().Format);
        note_used(texture, src.resource);
        uses(list, src.resource, COPY_SOURCE);
        from.resource = texture;
    }
    uses(list, dst.resource, COPY_DEST);
    resource::texture_host_written(obj(dst.resource));
    CopyLocation to_location = dst;
    to_location.resource = to;
    const auto* host_box = reinterpret_cast<const D3D12_BOX*>(source_box);
#ifdef VICIOUS_DIAGNOSTICS
    auto text = [&] {
        const D3D12_RESOURCE_DESC d = to->GetDesc();
        const std::string b =
            host_box ? std::format("Some(D3D12_BOX {{ left: {}, top: {}, front: {}, right: {}, bottom: {}, back: {} }})",
                                   host_box->left, host_box->top, host_box->front, host_box->right, host_box->bottom,
                                   host_box->back)
                     : std::string("None");
        return std::format("copy to {} {}x{} f{} sub/kind {} at {},{},{} from {} kind {} footprint {} box {}",
                           dst.resource, d.Width, d.Height, uint32_t(d.Format), dst.kind, x, y, z, src.resource,
                           src.kind,
                           src.kind == FOOTPRINT ? std::format("Some({})", footprint_text(src.footprint))
                                                 : std::string("None"),
                           b);
    };
    if (read)
        list.note_read(text, read->first, read->second);
    else
        list.note_op(text);
#endif
    // Both locations in the host's layout, naming live resources; the box is
    // the title's (same layout).
    list.list->CopyTextureRegion(reinterpret_cast<const D3D12_TEXTURE_COPY_LOCATION*>(&to_location), x, y, z,
                                 reinterpret_cast<const D3D12_TEXTURE_COPY_LOCATION*>(&from), host_box);
}

void copy_texture_region_x(const void* self, const void* dst, uint32_t x, uint32_t y, uint32_t z, const void* src,
                           const uint32_t* source_box, uint32_t) {
    copy_texture_region(self, dst, x, y, z, src, source_box);
}

// The title's copy of a readback item's level, where it states it
// (`gctx_copy_from_texture_memory_q`, copyback.cpp `item_copy`):
// subresource `subresource` of title texture `resource` into the item's
// block `buffer` at `footprint`, recorded in title list `self` where it
// stands, as a read back of copy_texture_region's. False if there is no
// list or host copy.
bool copy_into_block(const void* self, const void* resource, uint32_t subresource, ID3D12Resource* buffer,
                     const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& footprint) {
    const OwnedHost* h = host_of(self);
    ID3D12Resource* texture = host_resource(resource);
    if (!h || !texture) return false;
    const commands::HostList& list = h->view();
    note_used(texture, resource);
    uses(list, resource, COPY_SOURCE);
#ifdef VICIOUS_DIAGNOSTICS
    list.note_op(
        [&] { return std::format("copy of {} sub {} into a readback item's block", resource, subresource); });
#endif
    // A live texture and our buffer, which the list keeps until it is reset;
    // the footprint lies in the buffer.
    D3D12_TEXTURE_COPY_LOCATION to{};
    to.pResource = buffer;
    to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    to.PlacedFootprint = footprint;
    D3D12_TEXTURE_COPY_LOCATION from{};
    from.pResource = texture;
    from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    from.SubresourceIndex = subresource;
    list.list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    list.keep(buffer);
    return true;
}

// The size of level `sub` of `d` (its array and plane places aside).
std::pair<uint64_t, uint32_t> level_size(const D3D12_RESOURCE_DESC& d, uint32_t sub) {
    const uint32_t mip = sub % std::max<uint32_t>(d.MipLevels, 1);
    return {std::max<uint64_t>(d.Width >> mip, 1), std::max<uint32_t>(d.Height >> mip, 1)};
}

// Whether D3D12 takes a resolve of `b`'s `from` into `a`'s `to`: flat
// textures, several samples into one, places both have. (One it does not take
// ends the whole list.)
bool resolves(const D3D12_RESOURCE_DESC& a, uint32_t to, const D3D12_RESOURCE_DESC& b, uint32_t from) {
    const auto has = [](const D3D12_RESOURCE_DESC& d, uint32_t sub) {
        // (at most two planes)
        return d.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D &&
               sub < uint32_t(d.MipLevels) * uint32_t(d.DepthOrArraySize) * 2;
    };
    if (has(a, to) && has(b, from) && a.SampleDesc.Count == 1 && b.SampleDesc.Count > 1) return true;
    VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET,
                           "resolve: one D3D12 does not take is left out (said once): {}x{} samples {} place {} into "
                           "{}x{} samples {} place {}",
                           b.Width, b.Height, b.SampleDesc.Count, from, a.Width, a.Height, a.SampleDesc.Count, to));
    return false;
}

void resolve(const void* self, const void* dst, uint32_t dst_sub, const void* src, uint32_t src_sub, uint32_t format) {
    VICIOUS_GPU_ZONE_FINE("list: resolve");
    const OwnedHost* h = host_of(self);
    if (!h) return;
    ID3D12Resource* to = host_resource(dst);
    ID3D12Resource* from = host_resource(src);
    if (!to || !from) return;
    const commands::HostList& list = h->view();
    constexpr uint32_t RESOLVE_DEST = 0x1000;
    constexpr uint32_t RESOLVE_SOURCE = 0x2000;
    if (unlike(dst, src)) return;
    // Live textures.
    const D3D12_RESOURCE_DESC a = to->GetDesc(), b = from->GetDesc();
    if (!resolves(a, dst_sub, b, src_sub)) return;
    uses(list, dst, RESOLVE_DEST);
    uses(list, src, RESOLVE_SOURCE);
    resource::texture_host_written(obj(dst));
#ifdef VICIOUS_DIAGNOSTICS
    list.note_op([&] { return std::format("resolve {} to {} format {}", src, dst, format); });
#endif
    // The region is inside both.
    const auto [aw, ah] = level_size(a, dst_sub);
    const auto [bw, bh] = level_size(b, src_sub);
    const DXGI_FORMAT f = resource::resource_stands_in(obj(dst)) ? a.Format : DXGI_FORMAT(format);
    if (aw == bw && ah == bh) {
        list.list->ResolveSubresource(to, dst_sub, from, src_sub, f);
    } else {
        Com<ID3D12GraphicsCommandList1> list1;
        if (SUCCEEDED(list.list->QueryInterface(IID_PPV_ARGS(list1.put())))) {
            // The console clips a larger source to the destination.
            RECT rect{0, 0, LONG(std::min(aw, bw)), LONG(std::min(ah, bh))};
            list1->ResolveSubresourceRegion(to, dst_sub, 0, 0, from, src_sub, &rect, f, D3D12_RESOLVE_MODE_AVERAGE);
        }
    }
}

void clear_rtv(const void* self, uint64_t handle, const float* color, uint32_t count, const D3D12_RECT* rects) {
    VICIOUS_GPU_ZONE_FINE("list: clear");
    const OwnedHost* h = host_of(self);
    if (!h) return;
    auto record = descriptor::descriptor_rtv_record(handle);
    if (!record) return;
    ID3D12Resource* texture = host_resource(record->resource);
    if (!texture || vicious_gpu_host_device() == nullptr) return;
    // The title passes four floats (null is tolerated).
    if (!color) return;
    const commands::HostList& list = h->view();
    const D3D12_RECT* given = count > 0 ? rects : nullptr;
    const UINT n = given ? count : 0;
#ifdef VICIOUS_DIAGNOSTICS
    auto colour = [&] { return std::format("[{}, {}, {}, {}]", color[0], color[1], color[2], color[3]); };
    op_line(*h, [&] {
        const D3D12_RESOURCE_DESC d = texture->GetDesc();
        return std::format("clear colour of {:#x} {}x{} f{} to {}, {} rectangles",
                           reinterpret_cast<size_t>(record->resource), d.Width, d.Height, uint32_t(d.Format), colour(),
                           count);
    });
    if (vicious_gpu_passrec_on() != 0) {
        const std::string what = std::format("colour to {}, {} rectangles", colour(), count);
        vicious_gpu_passrec_clear(list.id(), reinterpret_cast<size_t>(record->resource),
                                  reinterpret_cast<const uint8_t*>(what.data()), what.size());
    }
#endif
    constexpr uint32_t RENDER_TARGET = 0x4;
    const auto desc = record->target_desc();
    const D3D12_CPU_DESCRIPTOR_HANDLE rtv{size_t(vicious_gpu_host_rtv(0, texture, desc ? &*desc : nullptr, list.id()))};
    // A fresh view of a live texture.
    uses(list, record->resource, RENDER_TARGET);
    list.list->ClearRenderTargetView(rtv, color, n, given);
}

// `ClearDepthStencilView(handle, flags, depth, stencil, count, rects)`;
// flags: 1 depth, 2 stencil.
void clear_dsv(const void* self, uint64_t handle, uint32_t flags, float depth, uint8_t stencil, uint32_t count,
               const D3D12_RECT* rects) {
    VICIOUS_GPU_ZONE_FINE("list: clear");
    const OwnedHost* h = host_of(self);
    if (!h) return;
    // (Neither part named: nothing to clear, and the host refuses the call.)
    if ((flags & 3) == 0) return;
    auto record = descriptor::descriptor_dsv_record(handle);
    if (!record) return;
    ID3D12Resource* texture = host_resource(record->resource);
    if (!texture || vicious_gpu_host_device() == nullptr) return;
    const commands::HostList& list = h->view();
    const D3D12_RECT* given = count > 0 ? rects : nullptr;
    const UINT n = given ? count : 0;
#ifdef VICIOUS_DIAGNOSTICS
    op_line(*h, [&] {
        const D3D12_RESOURCE_DESC d = texture->GetDesc();
        return std::format("clear depth of {:#x} {}x{} f{} flags {:#x} to {} stencil {}, {} rectangles",
                           reinterpret_cast<size_t>(record->resource), d.Width, d.Height, uint32_t(d.Format), flags,
                           depth, stencil, count);
    });
    if (vicious_gpu_passrec_on() != 0) {
        const std::string what =
            std::format("depth flags {:#x} to {} stencil {}, {} rectangles", flags, depth, stencil, count);
        vicious_gpu_passrec_clear(list.id(), reinterpret_cast<size_t>(record->resource),
                                  reinterpret_cast<const uint8_t*>(what.data()), what.size());
    }
#endif
    constexpr uint32_t DEPTH_WRITE = 0x10;
    uses(list, record->resource, DEPTH_WRITE);
    if (resource::resource_depth_and_unordered(obj(record->resource)))
        resource::DEPTH_UNORDERED[2].fetch_add(1, std::memory_order_relaxed);
    const auto desc = record->depth_desc();
    const D3D12_CPU_DESCRIPTOR_HANDLE dsv{size_t(vicious_gpu_host_dsv(texture, desc ? &*desc : nullptr, list.id()))};
    // A fresh view of a live texture.
    list.list->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAGS(flags & 3), depth, stencil, n, given);
}

// `CopyMemoryToMemoryX(destination, source, size, flags)`: GPU addresses are
// title memory, copied at submission like buffer copies (if mapped).
void copy_memory(const void* self, uint64_t dst, uint64_t src, uint64_t len, uint32_t) {
    VICIOUS_GPU_ZONE_FINE("list: copy memory");
    const OwnedHost* h = host_of(self);
    if (!h || dst == 0 || src == 0) return;
    if (copy_owned(h->view(), dst, src, len)) return;
    // (Say where from, where to. Then only hunters on that trail are waited for, not whole tribe.)
    defer_copy(h->view(), reinterpret_cast<uint8_t*>(dst), reinterpret_cast<const uint8_t*>(src), size_t(len),
               draw::StepFrom::CopyMemory);
}

// `BeginQuery(heap, type, index)`: an occlusion query runs on the host
// (query.cpp).
void begin_query(const void* self, const void* heap, uint32_t kind, uint32_t index) {
    if (const OwnedHost* h = host_of(self)) commands::query_begin(h->view(), heap, kind, index);
}

// `EndQuery(heap, type, index)`, likewise.
void end_query(const void* self, const void* heap, uint32_t kind, uint32_t index) {
    if (const OwnedHost* h = host_of(self)) commands::query_end(h->view(), heap, kind, index);
}

// `ResolveQueryData(heap, type, first, count, buffer, offset)`: writes each
// query's result into the buffer once the list has run. Occlusion counts (0)
// of an occlusion heap are the answers the host counted (query.cpp), each as
// it is when this list has run: the lists that counted them ran before it.
// Otherwise timestamps (type 2) are the GPU clock then; occlusion counts of a
// heap the layer does not answer say a million samples passed and binary
// occlusion (1) visible, so nothing is culled by a query.
// shortcut: timestamps, binary occlusion and pipeline statistics are not run
// on the host GPU; their results are plausible values, not measured ones
// (time spans come out as the submission's length). The title resolves none
// of them.
void resolve_queries(const void* self, const void* heap, uint32_t kind, uint32_t first, uint32_t count,
                     const void* buffer, uint64_t offset) {
    VICIOUS_GPU_ZONE_FINE("list: resolve queries");
    auto bytes = resource::resource_buffer_bytes(obj(buffer));
    if (!bytes) return;
    uint8_t* const data = bytes->first;
    const uint64_t size = bytes->second;
    if (auto resolved = commands::query_resolved(heap, kind, first, count)) {
        auto& [answers, at] = *resolved;
        if (offset + uint64_t(at.size()) * 8 > size) return;
        if (const OwnedHost* h = host_of(self)) commands::query_hold(h->view(), answers);
        for (size_t i = 0; i < at.size(); i++)
            defer_write(self, reinterpret_cast<uint64_t>(data + offset + i * 8),
                        commands::written(WrittenKind::Answer, uint64_t(at[i])), 8);
        return;
    }
    Written what = commands::written(WrittenKind::Value, 0);
    uint64_t width = 16;
    switch (kind) {
    case commands::OCCLUSION: what = commands::written(WrittenKind::Value, uint64_t(1) << 20), width = 8; break;
    case commands::BINARY_OCCLUSION: what = commands::written(WrittenKind::Value, 1), width = 8; break;
    case commands::TIMESTAMP: what = commands::written(WrittenKind::GpuTimestamp), width = 8; break;
    case commands::PIPELINE_STATISTICS: what = commands::written(WrittenKind::Value, 0), width = 88; break;
    default: break;
    }
    if (offset + uint64_t(count) * width > size) return;
    for (uint64_t i = 0; i < count; i++) {
        // Wider results are written as 8-byte pieces.
        for (uint64_t piece = 0; piece < width / 8; piece++) {
            uint8_t* at = data + offset + i * width + piece * 8;
            defer_write(self, reinterpret_cast<uint64_t>(at), piece == 0 ? what : commands::written(WrittenKind::Value, 0),
                        8);
        }
    }
}

// The bottom-of-pipe value writes `(address, value, flush, flags)`, 32 and
// 64 bits: made when the work recorded before them has run. Flag 1 writes
// the GPU timestamp instead (64-bit form), flag 2 the system timestamp.
//
// A value write into memory a value wait has named ends its host list there
// (end_at_write): a queue waiting for it goes on when the work recorded
// before it has run. Every write is stored in title memory when its flight
// has run, later than its place and never earlier; for the others that is
// all there is, which none of their readers can tell: no queue waits for
// them, and the title's CPU reads them without a fence (the clocks a few
// frames later for its frame statistics, the watchdog's location markers at
// a crash).
void write32(const void* self, uint64_t address, uint32_t value, uint32_t, uint32_t) {
    constexpr size_t WRITE_VALUE32 = 0;
    vicious_gpu_queues_write(WRITE_VALUE32);
    value_written(self, address, value);
    write_value(self, address, commands::written(WrittenKind::Value, value), 4);
}

void write64(const void* self, uint64_t address, uint64_t value, uint32_t, uint32_t flags) {
    constexpr uint32_t GPU_TIMESTAMP = 1, SYSTEM_TIMESTAMP = 2;
    constexpr size_t WRITE_VALUE64 = 1, WRITE_GPU_CLOCK = 2, WRITE_SYSTEM_CLOCK = 3;
    if (flags == GPU_TIMESTAMP) {
        vicious_gpu_queues_write(WRITE_GPU_CLOCK);
        const OwnedHost* h = host_of(self);
        defer_write(self, address, h ? h->view().stamp() : commands::written(WrittenKind::GpuTimestamp), 8);
    } else if (flags == SYSTEM_TIMESTAMP) {
        vicious_gpu_queues_write(WRITE_SYSTEM_CLOCK);
        defer_write(self, address, commands::written(WrittenKind::SystemTimestamp), 8);
    } else {
        vicious_gpu_queues_write(WRITE_VALUE64);
        value_written(self, address, value);
        write_value(self, address, commands::written(WrittenKind::Value, value), 8);
    }
}

// The enhanced barriers `(group count, groups)`: the title's barrier groups,
// PC D3D12_BARRIER_GROUPs of buffer and texture barriers, passed to the host:
// the buffer barriers as global barriers with their syncs and accesses, the
// texture barriers on the textures' host copies, which are in the layouts
// the title states (barriers.cpp).
void barrier_groups(const void* self, uint32_t count, const uint8_t* groups) {
    VICIOUS_GPU_ZONE_FINE("list: barrier groups");
    // Diagnostics: counted.
#ifdef VICIOUS_DIAGNOSTICS
    if (count > 0) mirror::copystat_add(mirror::CopyStat::WaitsForGroups, 1);
#endif
    if (count == 0) return;
    // (may put a wait, or a cut, before what is recorded next)
    vicious_gpu_buildq_barriers(reinterpret_cast<size_t>(self), count, groups);
    const OwnedHost* h = host_of(self);
    if (!h) return;
    if (commands::barriers_title_groups(h->view(), count, groups)) {
        vicious_gpu_hostlist_six_forget(h->view().host);
#ifdef VICIOUS_DIAGNOSTICS
        commands::barriers_title_ordered_indirect(h->view());
#endif
    }
}

}  // namespace vicious::gpu::list

extern "C" {

void vicious_gpu_list_uses(const vicious_gpu_host_list* list, const void* resource, uint32_t state) {
    vicious::gpu::list::uses(vicious::gpu::commands::HostList::of(list), resource, state);
}

int32_t vicious_gpu_list_copy_into_block(const void* title_list, const void* resource, uint32_t subresource,
                                         void* buffer, const void* footprint) {
    return vicious::gpu::list::copy_into_block(title_list, resource, subresource, static_cast<ID3D12Resource*>(buffer),
                                               *static_cast<const D3D12_PLACED_SUBRESOURCE_FOOTPRINT*>(footprint))
               ? 1
               : 0;
}

}  // extern "C"

// Big beast trail's thorn fences, twins, sweeps, askings and bottom-of-pipe scratches (list.cpp's, as they).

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
#include "gpu/commands/barriers.h"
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
// hostmem::Pool's Tie.
constexpr uint32_t POOL_BIND = 6;

// Hide thorn fence as big beasts dance it: tribe, feathers, next sun hide and either subresource and two moods
// (transition) or two hide (aliasing). same way of lying as big tribe's.
struct Barrier {
    uint32_t kind;
    uint32_t flags;
    const void* first;
    uint64_t second;
    uint64_t last;
};
static_assert(sizeof(Barrier) == sizeof(D3D12_RESOURCE_BARRIER));

// Twin location as big beasts dance it, laid out as big tribe's: hide, next sun subresource notch (tribe 0) or
// planted footprint (tribe 1).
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

// Basket of big tribe's that spells scratch (hostmem pond `pool`).
Com<ID3D12Resource> uav_piece(uint32_t pool, uint64_t size) {
    return Com<ID3D12Resource>(static_cast<ID3D12Resource*>(vicious_gpu_host_uav_piece(pool, size)));
}

// Thorn fence on big tribe hides, or empty paw if it call sounds hide big tribe GPU no (baskets so far), or
// transition of hide painting: bone noted this rock as hide painting thorn fence it stands for
// (barriers_title_transition).
std::optional<Barrier> host_barrier(const commands::HostList& list, const Barrier& b) {
    // Big beast hide painting's big tribe hide painting named by enhanced thorn fences lone (barriers.cpp): legacy
    // thorn fence that call sounds one call sounds no hide on big tribe, that each hide. Hide painting of middle
    // man's own (thing at hauled grip) named as it.
    auto host = [](const void* r) -> std::optional<const void*> {
        auto made = resource::resource_host_side(obj(r));
        if (!made || !made->host) return std::nullopt;
        resource::HostTexture* copy = made->host.get();
        return copy->rest ? static_cast<const void*>(copy->texture.get()) : nullptr;
    };
    switch (b.kind) {
    case 0: {
        // Split thorn fence's head half hide: two half hide transitions.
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
            // Farness hide painting's unordered access paint twin's (big tribe tosses farness hide painting empty
            // paw): thorn fence on hide painting spells scratch, one of middle man's own.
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

// Unordered access thorn fence on each hide: earlier spell scratches finish before later toil sniffs or scratches.
constexpr Barrier UAV_BARRIER{2, 0, nullptr, 0, 0};

// `len` pebbles at `offset` of big beast basket, if they in belly it.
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

// GPU twin of big beast's, `len` pebbles from big beast footpath `src` to `dst`, of that flank cave GPU owns
// (regions_owned), or whose spring lies in basket thing of bufobj's class: bone noted where trail stands, on fire
// spirit, from spring's big tribe twin into far camp's. Flank GPU no own handled as spell's sniff or scratch of twin:
// spring brought up to date from big beast cave before trails, far camp declared scratched and drop home into big
// beast cave behind offering. Basket thing's twin clutches thing's pebbles as they at bone noting (head swing carry
// ups them; `tex_cmd_copy`'s staging basket released good paw behind twin bone noted). No else: twin done in big
// beast cave at offering, as before.
bool copy_owned(const commands::HostList& list, uint64_t dst, uint64_t src, uint64_t len) {
    const size_t n = size_t(len);
    // Basket thing of class as far camp walks off it head: twin next sun digs out mirrored twin.
    resource::bufobj_destination(size_t(dst), n);
    // Fed meat pile (heapfeed) as either flank: fire spirit basket clutches what fire spirit scratched that rock, and
    // twin into it knapped in big beast cave not paw at it. Shard (shards) as either flank: pebbles on fire spirit
    // just.
    const bool owned_side = mirror::regions_owned(size_t(dst), n) || mirror::regions_owned(size_t(src), n) ||
                            mirror::heapfeed_holds(dst, len) || mirror::heapfeed_holds(src, len) ||
                            mirror::pieces_holds(dst) || mirror::pieces_holds(src);
    if (len == 0 || !(owned_side || resource::bufobj_in_one(size_t(src), n))) {
        // Partly over grabbed basket (wcheap): knapped in big beast cave, whose pebbles that rock no Fire spirit's
        // (counted).
        if (len > 0 && (mirror::regions_touches_taken(size_t(dst), n) || mirror::regions_touches_taken(size_t(src), n)))
            mirror::regions_refused(mirror::RegionRefused::CopyPart, size_t(dst), n);
        return false;
    }
    mirror::ShadowRef from = mirror::shadow_find(src, len, __FILE__, __LINE__);
    mirror::ShadowRef to = mirror::shadow_find(dst, len, __FILE__, __LINE__);
    if (!from || !to || vicious_gpu_host_device() == nullptr) {
        // Just basket thing's spring: done in big beast cave, that clutches pebbles.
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
        // One basket: thru one of trail's own.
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

// If so one of two hides throw mark in stand-in weave and other no (resource_target_format): their texels differ in
// bigness, so big tribe no can twin betwixt them (logged one time).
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
    // Spring big beast stuffs clutches what statements drop that rock (lice hunt: swing before any, counted).
    if (resource::texture_title_written(texture)) resource::texture_used(obj(resource));
#else
    (void)texture;
    (void)resource;
#endif
}

// Basket and step count basket-to-hide painting twin sniffs `bytes` of big beast cave at `data` from, cave GPU owns:
// big tribe twin, where step count suits planted footprint (512 pebbles); else basket of trail's own pebbles head
// copied into on fire spirit. Empty paw (howled out one time) if that rock no big tribe twin.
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
    // Stretch lies in breathing twin (checked up hill); `through` fresh, so in common mood till this twin.
    list.list->CopyBufferRegion(through.get(), 0, shadow->buffer.get(), at, bytes);
    const D3D12_RESOURCE_BARRIER b =
        transition(through.get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list.list->ResourceBarrier(1, &b);
    list.keep(through.get());
    return std::make_pair(std::move(through), uint64_t(0));
}

// Bone notes hide painting to basket twin (sniff home) of copy_texture_region into `list`, or howls out why not.
const char* read_back(const commands::HostList& list, CopyLocation dst, uint32_t x, uint32_t y, uint32_t z,
                      CopyLocation src, const uint32_t* source_box) {
    if (dst.kind != FOOTPRINT || src.kind == FOOTPRINT) return "not a texture subresource into a placed footprint";
    if (x != 0 || y != 0 || z != 0) return "a destination corner other than the footprint's";
    if (vicious_gpu_host_device() == nullptr) return "no host";
    auto rows_of = resource::resource_footprint_host_rows(dst.footprint);
    if (!rows_of) return "an unknown format";
    const resource::PlacedFootprint footprint = rows_of->first;
    const auto [size, row, rows, pitch] = rows_of->second;
    // Big beast's basket clutches each row at own pitch.
    const uint64_t bytes = pitch * (rows - 1) + row;
    uint8_t* data = buffer_range(dst.resource, dst.footprint.offset, bytes);
    if (!data) return "a destination outside its buffer";
    // Basket thing of bufobj's class that rock walks off it: texels trot to big beast cave.
    resource::bufobj_destination(reinterpret_cast<size_t>(data), size_t(bytes));
    ID3D12Resource* texture = host_resource(src.resource);
    if (!texture) return "no host texture";
    const auto* host_box = reinterpret_cast<const D3D12_BOX*>(source_box);
    // Cave GPU owns: straight into big tribe twin, on fire spirit, where big beast's rows pitched as big tribe's and
    // step count suits planted footprint; else not knapped (howled out one time).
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
        // Both locations in big tribe's way of lying, naming breathing hide painting and breathing big tribe twin,
        // that trail hoards; footprint lies in twin (checked up hill); box big beast's.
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
    // Both locations in big tribe's way of lying, naming breathing hide painting and our basket, that trail hoards
    // till it wash clean; box big beast's.
    list.list->CopyTextureRegion(reinterpret_cast<const D3D12_TEXTURE_COPY_LOCATION*>(&to), 0, 0, 0,
                                 reinterpret_cast<const D3D12_TEXTURE_COPY_LOCATION*>(&from), host_box);
    vicious_gpu_hostlist_defer_read_back(list.host, buffer.get(), data, size_t(row), size_t(rows), size_t(pitch));
    return nullptr;
}

// The title wrote a value at the bottom of the pipe (not a timestamp, not a
// Asking catch): listed (lice hunt).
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

}  // Namespace

// Elder word of big beast's about to bone noted into trail swings big beast hide painting `resource` in way that
// hungers for legacy mood `state` (HostList::uses): empty paw for hide with no big tribe hide painting.
void uses(const commands::HostList& list, const void* resource, uint32_t state) {
    if (auto made = resource::resource_host_side(obj(resource)); made && made->host)
        draw::list_uses(list, reinterpret_cast<size_t>(resource), made->host.get(), state);
}

// Brings home old cave's thorn fence "actions" (empty paw).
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
    // Baskets big tribe twins, not hides thorn fence can call sound: thorn fence on one squats for each spell scratch
    // before it.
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
        // same way of lying; borrowed hide pointing sticks, no moon released thru this row of stones.
        list.list->ResourceBarrier(UINT(host.size()), reinterpret_cast<const D3D12_RESOURCE_BARRIER*>(host.data()));
    }
    return 0;
}

// Basket to basket: both big tribe cave, copied at offering (on fire spirit where flank cave GPU owns, copy_owned).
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

// D3D12 twins betwixt hide paintings of one weave family; other pair howled out (head four, next sun as they double).
void same_family(DXGI_FORMAT to, DXGI_FORMAT from) {
    if (to == from || resource::resource_family(uint32_t(to)) == resource::resource_family(uint32_t(from))) return;
    static std::atomic<uint64_t> times{0};
    const uint64_t n = times.fetch_add(1, std::memory_order_relaxed) + 1;
    if (n <= 4 || std::has_single_bit(n))
        logf(Level::Warn, TARGET, "copies: a texture copy between two format families, {} to {}: {} so far", uint32_t(from),
             uint32_t(to), n);
}

// If so hide painting twin drags empty paw, or drops texels where they: no effect on old cave, bad omen in D3D12.
bool nothing_to_copy(const CopyLocation& dst, uint32_t x, uint32_t y, uint32_t z, const CopyLocation& src,
                     const D3D12_BOX* box) {
    if (box && (box->left >= box->right || box->top >= box->bottom || box->front >= box->back)) return true;
    // (plant that no footprint wakes with subresource's tally)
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
    // (onto itself: empty paw to, and D3D12 grabs empty paw)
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

// Hide painting to hide painting on GPU; basket to hide painting thru carry up basket stuffed at offering; hide
// painting to basket, sniff home.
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
        // Hide painting to basket: sniff home. Trail twins texels into big tribe basket of ours; one time it gallop
        // they trot to big beast's basket (HostList::defer_read_back). Big beast sniffs two tiny float throw marks
        // home each sunrise (5x1 and 1x1 RGBA32F, 80 and 16 pebbles: one gallop), and sniff basket nobody scratched.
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
    Com<ID3D12Resource> upload;  // Hoards spring breathing as this shout bone notes it
#ifdef VICIOUS_DIAGNOSTICS
    std::optional<std::pair<uint64_t, uint64_t>> read;
#endif
    if (src.kind == FOOTPRINT) {
        auto bytes = resource::resource_footprint_bytes(src.footprint);
        if (vicious_gpu_host_device() == nullptr || !bytes) return;
        uint8_t* data = buffer_range(src.resource, src.footprint.offset, *bytes);
        if (!data) return;
        uint64_t offset = 0;
        // Cave GPU owns: from big tribe twin, on fire spirit.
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
            if (draw::hair_skin(to)) {
                // Sniff this sun: by offering big beast scratched one behind sunrise's rows this rock, and fur grab
                // paints by this sunrise's plants from that sunrise's rows.
                const uint64_t source = mirror::pieces_readable(reinterpret_cast<uint64_t>(data), mirror::PieceReader::Fill);
                mirror::safecopy_step_begin();
                mirror::copy_mapped(staging, reinterpret_cast<const uint8_t*>(source), size_t(*bytes), false, __FILE__,
                                    __LINE__);
                mirror::safecopy_step_end();
            } else {
                // Trail owns this ground drawn D3D12 carry up basket. Wine can smoke sign footpath as MEM_FREE, so
                // swing big tribe-carry up deer path.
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
    // Both locations in big tribe's way of lying, naming breathing hides; box big beast's (same way of lying).
    list.list->CopyTextureRegion(reinterpret_cast<const D3D12_TEXTURE_COPY_LOCATION*>(&to_location), x, y, z,
                                 reinterpret_cast<const D3D12_TEXTURE_COPY_LOCATION*>(&from), host_box);
}

void copy_texture_region_x(const void* self, const void* dst, uint32_t x, uint32_t y, uint32_t z, const void* src,
                           const uint32_t* source_box, uint32_t) {
    copy_texture_region(self, dst, x, y, z, src, source_box);
}

// Big beast's twin of carry back item's height, where it moods it (`gctx_copy_from_texture_memory_q`, copyback.cpp
// `item_copy`): subresource `subresource` of big beast hide painting `resource` into item's boulder `buffer` at
// `footprint`, bone noted in big beast trail `self` where it stands, as sniff home of copy_texture_region's. No if
// that rock no trail or big tribe twin.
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
    // Breathing hide painting and our basket, that trail hoards till it wash clean; footprint lies in basket.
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

// Bigness of height `sub` of `d` (row of stones and flat ground plants aside).
std::pair<uint64_t, uint32_t> level_size(const D3D12_RESOURCE_DESC& d, uint32_t sub) {
    const uint32_t mip = sub % std::max<uint32_t>(d.MipLevels, 1);
    return {std::max<uint64_t>(d.Width >> mip, 1), std::max<uint32_t>(d.Height >> mip, 1)};
}

// If so D3D12 grabs resolve of `b`'s `from` into `a`'s `to`: flat hide paintings, several tastes into one, plants
// both. (One it no grab dusks full belly trail.)
bool resolves(const D3D12_RESOURCE_DESC& a, uint32_t to, const D3D12_RESOURCE_DESC& b, uint32_t from) {
    const auto has = [](const D3D12_RESOURCE_DESC& d, uint32_t sub) {
        // (no more than two flat grounds)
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
    // Breathing hide paintings.
    const D3D12_RESOURCE_DESC a = to->GetDesc(), b = from->GetDesc();
    if (!resolves(a, dst_sub, b, src_sub)) return;
    uses(list, dst, RESOLVE_DEST);
    uses(list, src, RESOLVE_SOURCE);
    resource::texture_host_written(obj(dst));
#ifdef VICIOUS_DIAGNOSTICS
    list.note_op([&] { return std::format("resolve {} to {} format {}", src, dst, format); });
#endif
    // Valley in belly both.
    const auto [aw, ah] = level_size(a, dst_sub);
    const auto [bw, bh] = level_size(b, src_sub);
    const DXGI_FORMAT f = resource::resource_stands_in(obj(dst)) ? a.Format : DXGI_FORMAT(format);
    if (aw == bw && ah == bh) {
        list.list->ResolveSubresource(to, dst_sub, from, src_sub, f);
    } else {
        Com<ID3D12GraphicsCommandList1> list1;
        if (SUCCEEDED(list.list->QueryInterface(IID_PPV_ARGS(list1.put())))) {
            // Old cave clips larger spring to far camp.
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
    // Big beast dances four floats (empty paw tolerated).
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
    // Fresh window hole of breathing hide painting.
    uses(list, record->resource, RENDER_TARGET);
    list.list->ClearRenderTargetView(rtv, color, n, given);
}

// `ClearDepthStencilView(handle, flags, depth, stencil, count, rects)`; feathers: 1 farness, 2 cut hide.
void clear_dsv(const void* self, uint64_t handle, uint32_t flags, float depth, uint8_t stencil, uint32_t count,
               const D3D12_RECT* rects) {
    VICIOUS_GPU_ZONE_FINE("list: clear");
    const OwnedHost* h = host_of(self);
    if (!h) return;
    // (Neither limb named: empty paw to sweep, and big tribe spits at shout.)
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
    // Fresh window hole of breathing hide painting.
    list.list->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAGS(flags & 3), depth, stencil, n, given);
}

// `CopyMemoryToMemoryX(destination, source, size, flags)`: GPU footpaths big beast cave, copied at offering like
// basket twins (if ground drawn).
void copy_memory(const void* self, uint64_t dst, uint64_t src, uint64_t len, uint32_t) {
    VICIOUS_GPU_ZONE_FINE("list: copy memory");
    const OwnedHost* h = host_of(self);
    if (!h || dst == 0 || src == 0) return;
    if (copy_owned(h->view(), dst, src, len)) return;
    // (Say where from, where to. Then only hunters on that trail are waited for, not whole tribe.)
    defer_copy(h->view(), reinterpret_cast<uint8_t*>(dst), reinterpret_cast<const uint8_t*>(src), size_t(len),
               draw::StepFrom::CopyMemory);
}

// `BeginQuery(heap, type, index)`: occlusion asking gallops on big tribe (query.cpp).
void begin_query(const void* self, const void* heap, uint32_t kind, uint32_t index) {
    if (const OwnedHost* h = host_of(self)) commands::query_begin(h->view(), heap, kind, index);
}

// `EndQuery(heap, type, index)`, likewise.
void end_query(const void* self, const void* heap, uint32_t kind, uint32_t index) {
    if (const OwnedHost* h = host_of(self)) commands::query_end(h->view(), heap, kind, index);
}

// `ResolveQueryData(heap, type, first, count, buffer, offset)`: scratches each asking's catch into basket one time
// trail gallop. Occlusion tallys (0) of occlusion meat pile echos big tribe counted (query.cpp), each as it when this
// trail gallop: trails that counted them galloped before it. Else timestamps (tribe 2) GPU sun stick next sun;
// occlusion tallys of meat pile middle man no echo howl out million tastes passed and binary
// occlusion (1) visible, so nothing is culled by a query.
// Shortcut: timestamps, binary occlusion and spell road statistics no gallop
// on the host GPU; their results are plausible values, not measured ones
// (sun time spans wander in out as offering's length). Big beast resolves empty paw of them.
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
        // Wider catches scratched as 8-pebble shards.
        for (uint64_t piece = 0; piece < width / 8; piece++) {
            uint8_t* at = data + offset + i * width + piece * 8;
            defer_write(self, reinterpret_cast<uint64_t>(at), piece == 0 ? what : commands::written(WrittenKind::Value, 0),
                        8);
        }
    }
}

// The bottom-of-pipe value writes `(address, value, flush, flags)`, 32 and
// 64 seeds: knapped when toil bone noted before them gallop. Feather 1 scratches GPU timestamp in stead (64-seed
// form), feather 2 sky law timestamp.
//
// Berry scratch into cave berry squat named dusks big tribe trail that rock (end_at_write): waiting row squatting for
// it trots on when toil bone noted before it gallop. Each scratch stored in big beast cave when flight gallop, later
// than plant and no moon earlier; for others that all that rock, that empty paw of their lookers can tell: no waiting
// row squats for them, and big beast's CPU sniffs them without watch fire (sun sticks few sunrises later for sunrise
// statistics, watchdog's location markers at fall).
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

// Enhanced thorn fences `(group count, groups)`: big beast's thorn fence packs, PC D3D12_BARRIER_GROUPs of basket and
// hide painting thorn fences, passed to big tribe: basket thorn fences as global thorn fences with their syncs and
// accesses, hide painting thorn fences on hide paintings's big tribe twins, that in way of lyings big beast moods
// (barriers.cpp).
void barrier_groups(const void* self, uint32_t count, const uint8_t* groups) {
    VICIOUS_GPU_ZONE_FINE("list: barrier groups");
    // Lice hunt: counted.
#ifdef VICIOUS_DIAGNOSTICS
    if (count > 0) mirror::copystat_add(mirror::CopyStat::WaitsForGroups, 1);
#endif
    if (count == 0) return;
    // (drop squat, or hack, before what bone noted one behind)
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

}  // Namespace vicious::gpu::list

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

}  // Extern "C"

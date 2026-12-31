// The title's resource objects (`vicious_gpu::resource`): committed, placed
// and at an address of the title's own; their host side, made at a
// texture's first use; the tables that find a texture by address; and the
// resource methods the title calls.
#include "gpu/resource/resource.h"
#include "core/calltimes.h"
#include "core/looks.h"
#include "gpu/resource/texevents.h"

#include "bridge/gpumips.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <format>
#include <map>
#include <set>

namespace vicious::gpu::resource {

namespace {

// Every title texture alive (not buffers), by address: for the statements
// that find a texture by address after the fact
// (`resource_host_copy_stated`) and the memory line. A texture leaves the
// table before it is freed.
std::mutex textures_lock;
std::set<size_t> textures_alive;
std::condition_variable textures_left;

// (Find hut under the big lock, write "one inside", let big lock go, then do the long work. Whoever burns the hut
// waits at its door, others walk by.)
class Inside {
public:
    explicit Inside(size_t self) {
        std::lock_guard g(textures_lock);
        if (textures_alive.count(self) == 0) return;
        object_ = reinterpret_cast<Resource*>(self);
        object_->host.looks++;
    }
    ~Inside() {
        if (!object_) return;
        std::lock_guard g(textures_lock);
        if (--object_->host.looks == 0) textures_left.notify_all();
    }
    Inside(const Inside&) = delete;
    Inside& operator=(const Inside&) = delete;
    explicit operator bool() const { return object_ != nullptr; }

private:
    Resource* object_ = nullptr;
};

// The textures the host had no room for, asked for again after a rest: 250 ms
// at first, twice as long each time, 4 s at most. What reads one meanwhile
// reads nothing, and its slots wait as for one not made yet
// (`resource_host_waits`). Any other refusal is for good.
constexpr int64_t REFUSED_FOR_GOOD = INT64_MAX;
constexpr int64_t REFUSAL_REST_MS = 250, REFUSAL_REST_MOST_MS = 4000;
std::mutex refusals_lock;
std::map<size_t, int64_t> refusals;  // the object, and when it is asked for again
std::atomic<size_t> refusals_n{0};

int64_t refusal_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

// `self` could not be made, for the reason `why` (called under its lock).
void refused(const Object* self, Hosted& host, HRESULT why) {
    if (why != E_OUTOFMEMORY) {
        host.refused_until.store(REFUSED_FOR_GOOD, std::memory_order_relaxed);
        return;
    }
    host.refused_rest = std::min(host.refused_rest == 0 ? REFUSAL_REST_MS : host.refused_rest * 2, REFUSAL_REST_MOST_MS);
    const int64_t until = refusal_ms() + host.refused_rest;
    host.refused_until.store(until, std::memory_order_relaxed);
    std::lock_guard g(refusals_lock);
    refusals[reinterpret_cast<size_t>(self)] = until;
    refusals_n.store(refusals.size(), std::memory_order_relaxed);
}

// `self` was made after all, or goes.
void refusal_over(const Object* self) {
    std::lock_guard g(refusals_lock);
    refusals.erase(reinterpret_cast<size_t>(self));
    refusals_n.store(refusals.size(), std::memory_order_relaxed);
}

// The title textures the host renders to or writes (targets, depth,
// unordered access), by the address of their memory: what a view the title
// places in that memory in another format shows (`resource_alias_of`). A
// texture leaves the table before it is freed.
std::mutex targets_lock;
std::map<uint64_t, size_t> targets_at;

// Texture objects the title created at an address of its own
// (`resource_create_at_address`), by address while they live. A texture
// leaves the table before it is freed.
std::mutex addressed_lock;
// The objects of `addressed` looked at outside its lock now, once for each
// look (Looked); under that lock.
std::vector<size_t> looked_at;
std::map<uint64_t, std::vector<size_t>> addressed;

// Per bucket of addresses: how many keys of
// `targets_at` and `addressed` fall in it. Raised before a key goes in and
// lowered after it leaves, each under that table's lock; a bucket at zero
// means neither table holds the address, so `resource_object_at` answers
// without taking either lock (most placed views are of streamed textures,
// which lie where no object does).
constexpr size_t OBJECT_BUCKETS = size_t(1) << 16;
std::array<std::atomic<uint32_t>, OBJECT_BUCKETS> object_buckets{};

size_t object_bucket(uint64_t address) { return size_t(((address >> 8) * 0x9E37'79B9'7F4A'7C15ull) >> 48); }

void object_key_in(uint64_t address) { object_buckets[object_bucket(address)].fetch_add(1, std::memory_order_acq_rel); }
void object_key_out(uint64_t address) {
    object_buckets[object_bucket(address)].fetch_sub(1, std::memory_order_acq_rel);
}

// Textures the title placed in its own memory and views without a resource
// object (device 0x230, the title's streamed and interface textures), by
// address and description: a resource at that address, made the first time
// a draw reads one. The resource is kept for the run (views and lists name
// its address), and so is its host texture once made.
using PlacedKey = std::pair<uint64_t, Words>;
std::mutex placed_lock;
std::map<PlacedKey, size_t> placed_textures;

#ifdef VICIOUS_DIAGNOSTICS
// The placed textures asked for with filler words set, as asked (address and
// description): for `placed_twins`. Diagnostics builds only: the filler is
// whatever the title's stack held, so the set has an entry for every value
// it ever saw there and none ever leaves it, and only the memory line reads
// the count.
std::mutex placed_raw_lock;
std::set<PlacedKey> placed_raw;
// Placed textures asked for a second time with other filler words in their
// description: each was a second resource and host copy before the filler
// was left out of the key (`resource_texture_at`).
std::atomic<uint64_t> placed_twins{0};
#endif

// The placed textures at `address`, in key order.
std::vector<size_t> placed_at(uint64_t address) {
    std::vector<size_t> out;
    std::lock_guard g(placed_lock);
    for (auto it = placed_textures.lower_bound(PlacedKey{address, Words{}});
         it != placed_textures.end() && it->first.first == address; ++it)
        out.push_back(it->second);
    return out;
}

const Object* as_object(size_t at) { return reinterpret_cast<const Object*>(at); }
size_t as_key(const void* self) { return reinterpret_cast<size_t>(self); }

const Table<32>& resource_functions();

// What `resource_object_at` says for `address` may be another answer from
// now on (with the title's texture events, and with `formatviews`: a
// view there in another format may be a view of another texture, or of
// none): a staged view of a placed texture there
// (`descriptor::stage`) is made again at its next use.
void object_changed(uint64_t address) { vicious_gpu_resource_stage_changed(address, address + 1); }

// Whether `d` describes a texture of a counted level chain and layers and
// one sample (a level count of 0 asks for a full chain: not counted here).
bool one_texture(const ResourceDesc& d) {
    return d.dimension != BUFFER && d.mip_levels >= 1 && d.depth_or_array_size >= 1 && d.sample_count <= 1;
}

// Whether a texture the host writes, described by `written`, and a view's
// texture placed in its memory, described by `read`, have the same
// dimension, size, levels and layers and uncompressed texels of one width
// (`resource_alias_of`, `resource_cast_at`).
bool same_shape(const ResourceDesc& written, const ResourceDesc& read) {
    constexpr uint32_t DEPTH = 0x2;
    if (!one_texture(written) || written.dimension != read.dimension || written.width != read.width ||
        written.height != read.height || written.mip_levels != read.mip_levels ||
        written.depth_or_array_size != read.depth_or_array_size || (written.flags & DEPTH) != 0 ||
        resource_target_format(written.format) != written.format)
        return false;
    auto e = resource_element(written.format);
    return e && e->second == 1 && e == resource_element(read.format);
}

// Whether placed texture `placed` lies within `size` bytes of its start.
bool within(const Object* placed, uint64_t size) {
    auto f = resource_footprint(resource_of(placed).desc);
    return f && f->size <= size;
}

// A texture object the title fills was created (`kind`): its contents come
// from the title's texture events from now on (`Hosted::evented`). The
// textures `resource_texture_at` made for placed views at the memory of the
// title's own object take theirs from the same events: the creation is the
// first, so those with a host copy are filled now.
void evented_from_creation(const Object* self, Creation kind) {
    if (!self) return;
    Resource& r = resource_of(self);
    if (r.desc.dimension == BUFFER) return;
    texevents_object_created(self, kind);
    if (!resource_fills(r.desc)) return;
    r.host.evented.store(true, std::memory_order_relaxed);
    if (kind != Creation::Address) return;
    uint64_t address = uint64_t(uintptr_t(r.data()));
    auto f = resource_footprint(r.desc);
    uint64_t size = f ? f->size : 0;
    for (size_t p : placed_at(address)) {
        const Object* placed = as_object(p);
        if (!within(placed, size)) continue;
        resource_of(placed).host.evented.store(true, std::memory_order_relaxed);
        if (HostRef host = resource_host_copy_made(placed)) texevents_object_made(placed, host.get());
    }
}

// A resource of the layer's, not yet in any table and not handed out.
Resource* new_resource(const ResourceDesc& desc, const HeapProperties& heap, uint32_t heap_flags, Backing backing,
                       uint32_t layout, const void* clear, const uint32_t* casts, size_t n) {
    auto* r = new Resource();
    r->object.functions = resource_functions().slots;
    r->desc = desc;
    r->heap = heap;
    r->heap_flags = heap_flags;
    r->backing = std::move(backing);
    r->host.layout = layout;
    // The title passes a whole clear value (the format, then color or depth
    // and stencil: 5 words) or null.
    if (clear) {
        std::array<uint32_t, 5> value;
        std::memcpy(value.data(), clear, sizeof value);
        r->host.clear = value;
    }
    r->host.casts.assign(casts, casts + n);
    return r;
}

// The creation methods' own arguments, passed on.
HRESULT hand_out_resource(const ResourceDesc& desc, const HeapProperties& heap, uint32_t heap_flags, Backing backing,
                          uint32_t state, const void* clear, const uint32_t* casts, size_t n, const uint8_t* iid,
                          const void** out) {
    Resource* resource = new_resource(desc, heap, heap_flags, std::move(backing), state, clear, casts, n);
    // The host copy waits for the texture's first use (`Hosted`).
    if (desc.dimension != BUFFER) {
        size_t at = as_key(resource);
        {
            std::lock_guard g(textures_lock);
            textures_alive.insert(at);
        }
        if (!resource_fills(desc)) {
            {
                std::lock_guard g(targets_lock);
                const uint64_t where = uint64_t(uintptr_t(resource->data()));
                if (!targets_at.count(where)) object_key_in(where);
                targets_at.insert_or_assign(where, at);
            }
            object_changed(uint64_t(uintptr_t(resource->data())));
        }
    }
    // A buffer at a piece's address (`pieces`) is no title buffer:
    // binds there are the piece's buffer's.
    if (desc.dimension == BUFFER && vicious_gpu_pieces_holds(uint64_t(uintptr_t(resource->data()))) == 0)
        vicious_gpu_shadow_register(as_key(resource), uint64_t(uintptr_t(resource->data())), desc.width);
    return hand_out(RESOURCE, resource, iid, RESOURCE_IIDS, out);
}

constexpr HeapProperties DEFAULT_HEAP = {1, 0, 0, 1, 1};

// `resource_create_committed` with the title's castable formats (`casts`),
// a texture in `layout` (a `D3D12_BARRIER_LAYOUT`).
HRESULT committed(const HeapProperties* heap_in, uint32_t heap_flags, const ResourceDesc* desc_in, uint32_t layout,
                  const void* clear, const uint32_t* casts, size_t n, const uint8_t* iid, const void** out) {
    if (!heap_in || !desc_in) return E_INVALIDARG;
    HeapProperties heap = *heap_in;
    ResourceDesc desc = *desc_in;
    auto info = resource_footprint(desc);
    if (!info) {
        logf(Level::Warn, RESOURCE_TARGET, "no size for this resource desc={}", resource_desc_text(desc));
        return E_INVALIDARG;
    }
    logf(Level::Trace, RESOURCE_TARGET, "committed resource dimension={} size={} heap={}", desc.dimension, info->size,
         heap.kind);
    std::unique_ptr<Memory> memory;
    if (HRESULT hr = Memory::for_resource(*info, heap.kind, memory); FAILED(hr)) return hr;
    Backing backing;
    backing.kind = Backing::Committed;
    backing.memory = std::move(memory);
    HRESULT made = hand_out_resource(desc, heap, heap_flags, std::move(backing), layout, clear, casts, n, iid, out);
    // On success the title's out pointer holds the resource.
    if (made == S_OK) evented_from_creation(static_cast<const Object*>(*out), Creation::Committed);
    return made;
}

// `resource_create_at_address` at a handle (`mips`).
//
// A mip handle: the title's `tex_create_d3d_resource` asks for an object at
// the texture's memory for a class that is always in place. Such a texture
// has no resource object, like every other mip texture: the title's paths to
// one test for it. Success, with none.
//
// A loaded handle: a resource object whose host copy is the handle's own
// texture, so the title's lists use it (copies, barriers, the states its
// uses need) as any object's. It has no memory: nothing reads or uploads
// one for it (`resource_texture_memory` has none; it counts as written by
// the host, so no sweep takes it), and its GPU address is the handle. The
// handle's texture is the layer's own (`HostTexture::rest`): the title's
// barriers of the object are not passed to it, and it is in its resting
// state when any list that names it runs (its upload's drain goes ahead of
// every list of the submission that first could; `mips` counts a
// layout that writes).
HRESULT at_handle(uint64_t handle, const ResourceDesc& desc, uint32_t layout, const void* clear,
                  const uint8_t* iid, const void** out) {
    Words words = words_of_desc(desc);
    void* texture = nullptr;
    uint32_t rest = 0;
    switch (vicious_gpu_mips_object_asked(handle, words.data(), layout, &texture, &rest)) {
        case 0:
            if (out) *out = nullptr;
            return S_OK;
        case 1: return E_OUTOFMEMORY;
        default: break;
    }
    constexpr uint32_t COMMON = 0;
    Backing backing;
    backing.kind = Backing::Handle;
    backing.handle = handle;
    Resource* resource = new_resource(desc, DEFAULT_HEAP, 0, std::move(backing), COMMON, clear, nullptr, 0);
    HostRef host(HostTexture::at_handle(Com<ID3D12Resource>(static_cast<ID3D12Resource*>(texture)), rest));
    resource->host.made = Made{std::move(host), TwinRef()};
    resource->host.ready.store(true, std::memory_order_release);
    resource->host.host_written.store(true, std::memory_order_relaxed);
    // (Refused, the object is dropped here, and names the handle no more.)
    return hand_out(RESOURCE, resource, iid, RESOURCE_IIDS, out);
}

// ---- the resource methods ----

HRESULT resource_query(const void* self, const uint8_t* iid, const void** out) {
    return answer(RESOURCE, iid, is(iid, RESOURCE_IIDS) ? self : nullptr, out);
}

// The title keeps pointers to resources it has let go. A resource ends at its
// last release, its memory and all it held with it; only the object's own few
// hundred bytes stand empty until 8,192 others have gone, so such a pointer
// finds a resource with nothing in it and never another one.
void rest(Resource* r) {
    static_assert(alignof(Resource) <= __STDCPP_DEFAULT_NEW_ALIGNMENT__);
    static std::array<std::atomic<void*>, 8192> resting{};
    static std::atomic<uint32_t> next{0};
    r->~Resource();
    // (Its table and its count, 0, stay: another release of it does nothing.)
    std::memset(reinterpret_cast<uint8_t*>(r) + sizeof(Object), 0, sizeof(Resource) - sizeof(Object));
    const uint32_t at = next.fetch_add(1, std::memory_order_relaxed) % uint32_t(resting.size());
    if (void* oldest = resting[at].exchange(r, std::memory_order_acq_rel)) ::operator delete(oldest, sizeof(Resource));
}

uint32_t resource_release(const void* self) { return release_boxed<Resource>(self, rest); }

// Memory is always mapped (subresources are not told apart yet); a null
// `out` only asks for residency.
HRESULT map(const void* self, uint32_t, const void* read, uint8_t** out) {
    Resource& r = resource_of(self);
    // An object at a loaded handle has no memory: the title's use of the
    // pointer faults at the instruction that names the reader (said here
    // first, counted).
    if (r.backing.kind == Backing::Handle) {
        vicious_gpu_mips_object_mapped(r.backing.handle);
        if (out) *out = reinterpret_cast<uint8_t*>(uintptr_t(r.backing.handle));
        return S_OK;
    }
    if (out) {
        // A buffer at a piece's address (`pieces`): its system copy.
        uint8_t* data = r.data();
        if (r.desc.dimension == BUFFER && vicious_gpu_pieces_holds(uint64_t(uintptr_t(data))) != 0)
            data = reinterpret_cast<uint8_t*>(
                uintptr_t(vicious_gpu_pieces_readable(uint64_t(uintptr_t(data)), 5 /* Map */)));
        *out = data;
        // A texture's map opens (its Unmap is the event, `texevents`).
        if (r.desc.dimension != BUFFER) texevents_object_mapped(static_cast<const Object*>(self));
        // A read lock of a texture the GPU writes: answered with its readback
        // buffer (`copyback::mapped`).
        if (r.desc.dimension != BUFFER) {
            if (void* buffer = vicious_gpu_copyback_mapped(const_cast<void*>(self), read, out))
                *out = static_cast<uint8_t*>(buffer);
        }
    }
    return S_OK;
}

// A texture's Unmap after a lock that may have written it is the title's
// statement that its memory holds new contents (`texevents`); the
// written range is not used (the title passes none for textures).
void unmap(const void* self, uint32_t, const void*) {
    Resource& r = resource_of(self);
    if (r.desc.dimension != BUFFER && r.backing.kind != Backing::Handle)
        texevents_object_unmapped(static_cast<const Object*>(self));
}

void resource_desc(const void* self, ResourceDesc* out) {
    if (out) *out = resource_of(self).desc;
}

uint64_t gpu_address(const void* self) {
    Resource& r = resource_of(self);
    // (An object at a loaded handle answers with the handle: no title code
    // left standing asks a loaded texture's object for it, and one not found
    // faults on the value.)
    uint64_t at = uint64_t(uintptr_t(r.data()));
    // The console's GPU addresses fit in 40 bits; its ray-tracing builder
    // refuses others (diagnostics: which memory breaks that).
#ifdef VICIOUS_DIAGNOSTICS
    if ((at >> 40) != 0 && r.backing.kind != Backing::Handle) {
        static std::once_flag once[2];
        std::string backing;
        switch (r.backing.kind) {
            case Backing::Committed: {
                auto a = r.backing.memory->attributes();
                backing = std::format("committed, attributes {}", a ? std::format("Some({})", *a) : "None");
                break;
            }
            case Backing::Placed: backing = std::format("placed in a heap at {:#x}", r.backing.offset); break;
            case Backing::Address: backing = "at a title address"; break;
            case Backing::Handle: backing = "at a loaded handle"; break;
        }
        std::call_once(once[r.desc.dimension == BUFFER ? 1 : 0], [&] {
            logf(Level::Warn, RESOURCE_TARGET, "a GPU address above 40 bits address={:#x} backing=\"{}\" desc={}", at,
                 backing, resource_desc_text(r.desc));
        });
    }
#endif
    return at;
}

HRESULT heap_properties(const void* self, HeapProperties* properties, uint32_t* flags) {
    Resource& r = resource_of(self);
    if (properties) *properties = r.heap;
    if (flags) *flags = r.heap_flags;
    return S_OK;
}

// IUnknown 3, object 4, device child 1, resource 10 (7 as on PC, then 3
// console ones).
const Table<32>& resource_functions() {
    static const Table<32> table = [] {
        Table<32> t(RESOURCE, true);
        t.set(0, &resource_query);
        t.set(2, &resource_release);
        t.set(8, vicious::core::calltimes::method<&map, vicious::core::calltimes::Group::Resources>());  // 0x40
        t.set(9, &unmap);            // 0x48
        t.set(10, &resource_desc);   // 0x50
        t.set(11, &gpu_address);     // 0x58
        t.set(14, &heap_properties); // 0x70
        return t;
    }();
    return table;
}

void retire_host(void* h) { static_cast<HostTexture*>(h)->release(); }
void retire_twin(void* t) { static_cast<Twin*>(t)->release(); }

}  // namespace

// ---- the resource object ----

uint8_t* Resource::data() const {
    switch (backing.kind) {
        case Backing::Committed: return backing.memory->ptr();
        // Placement checked the range lies inside the heap.
        case Backing::Placed:
            return reinterpret_cast<const Heap*>(backing.heap)->memory->ptr() + size_t(backing.offset);
        case Backing::Address: return backing.address;
        // Not memory: what the object's GPU address answers.
        case Backing::Handle: return reinterpret_cast<uint8_t*>(uintptr_t(backing.handle));
    }
    return nullptr;
}

Resource::~Resource() {
    size_t self = as_key(this);
    // Out of the table of textures first: whoever looks at the ones in it
    // does so under its lock.
    if (desc.dimension != BUFFER) {
        {
            std::unique_lock g(textures_lock);
            textures_alive.erase(self);
            textures_left.wait(g, [&] { return host.looks == 0; });
        }
        if (host.refused_rest != 0) refusal_over(&object);
        texevents_object_released(&object);
        if (!resource_fills(desc)) {
            std::lock_guard g(targets_lock);
            uint64_t at = uint64_t(uintptr_t(data()));
            auto it = targets_at.find(at);
            if (it != targets_at.end() && it->second == self) {
                targets_at.erase(it);
                object_key_out(at);
                object_changed(at);
            }
        }
        // One the title created at an address (`addressed`; those
        // `resource_texture_at` makes are marked placed).
        if (backing.kind == Backing::Address && !host.placed.load(std::memory_order_relaxed)) {
            std::unique_lock g(addressed_lock);
            uint64_t at = uint64_t(uintptr_t(backing.address));
            auto it = addressed.find(at);
            if (it != addressed.end()) {
                auto& objects = it->second;
                objects.erase(std::remove(objects.begin(), objects.end(), self), objects.end());
                if (objects.empty()) {
                    addressed.erase(it);
                    object_key_out(at);
                    object_changed(at);
                }
            }
            // Out of the table; whoever found it there is done with it first
            // (some microseconds; no longer than 20 ms, should it be this
            // thread itself).
            for (int turn = 0; turn < 40 && std::ranges::find(looked_at, self) != looked_at.end(); turn++) {
                g.unlock();
                if (turn < 20) SwitchToThread(); else Sleep(1);
                g.lock();
            }
        }
    }
    // (First rub name off wall, then take meat. Other way: man reads name, reaches in, no meat, falls in hole.)
    vicious_gpu_resource_descriptor_forget(self);
    std::optional<Made> made;
    {
        std::lock_guard g(host.lock);
        host.refused_until.store(REFUSED_FOR_GOOD, std::memory_order_relaxed);
        host.ready.store(false, std::memory_order_release);
        made = std::move(host.made);
        host.made.reset();
    }
#ifdef VICIOUS_DIAGNOSTICS
    if (made && made->host->refs.load(std::memory_order_acquire) > 1) {
        // Before lists held their textures, this freed a texture that lists
        // not yet run still named (a GPU page fault). (A staged view of the
        // texture not yet let go holds it too, `descriptor::stage`'s
        // `Kept::texture`.)
        static std::atomic<uint64_t> outlived{0};
        uint64_t n = outlived.fetch_add(1, std::memory_order_relaxed) + 1;
        if ((n & (n - 1)) == 0)
            logf(Level::Debug, RESOURCE_TARGET,
                 "a title texture was released while a list not yet reset, or a staged view not yet let go, holds "
                 "its host copy n={} desc={}",
                 n, resource_desc_text(desc));
    }
#endif
    // VICIOUS_RELEASED_SLOTS: the host slots that still show the host copy
    // (or a depth texture's colour twin) are made null a few seconds on.
    if (made) {
        if (made->host && made->host->texture) vicious_gpu_resource_released(made->host->texture.get());
        if (made->twin) {
            if (made->twin->colour && made->twin->colour->texture)
                vicious_gpu_resource_released(made->twin->colour->texture.get());
            if (made->twin->plane && made->twin->plane->texture)
                vicious_gpu_resource_released(made->twin->plane->texture.get());
        }
    }
    // A running submission may still read the host copy (and a depth
    // texture's colour twin), and a list not yet run name it: its memory is a
    // piece of a heap of placed textures where it fits there. Counted at its bytes only where this is its last
    // holder (a list not yet reset holds it as well).
    if (made) {
        const auto last = [](const HostTexture* t) {
            return t && t->refs.load(std::memory_order_relaxed) == 1 ? t->bytes : uint64_t(0);
        };
        const uint64_t host_bytes = last(made->host.get());
        vicious_gpu_retire_with_as(1, host_bytes, &retire_host, made->host.take());
        if (made->twin) {
            const uint64_t twin_bytes =
                made->twin->refs.load(std::memory_order_relaxed) == 1 ? last(made->twin->colour.get()) : uint64_t(0);
            vicious_gpu_retire_with_as(1, twin_bytes, &retire_twin, made->twin.take());
        }
    }
    if (backing.kind == Backing::Address)
        vicious_gpu_resource_pool_gone(self, reinterpret_cast<size_t>(backing.address));
    texture_forget(self);
    vicious_gpu_copyback_forget(self);
    if (desc.dimension == BUFFER) vicious_gpu_shadow_unregister(self, uint64_t(uintptr_t(data())));
    // The title's last Release of an object at a loaded handle: the object
    // names the handle no longer (its host copy, the handle's texture, was
    // retired above with the lists that hold it).
    if (backing.kind == Backing::Handle) vicious_gpu_mips_object_gone(backing.handle);
    // Its memory goes last (a placed resource lets go of its heap).
    if (backing.kind == Backing::Placed && backing.heap) resource_heap_release(backing.heap);
}

Resource& resource_of(const void* self) { return *static_cast<Resource*>(const_cast<void*>(self)); }

// Whether `self` is one of our resources (a pointer the title hands back).
bool resource_is_resource(const void* self) {
    return self && static_cast<const Object*>(self)->functions == resource_functions().slots;
}

// Whether a texture described by `desc` takes its contents from title
// memory: one the host neither renders to nor writes (no target, depth or
// unordered access flag). Its host copy can be made again from that memory;
// any other texture's contents exist on the host alone.
bool resource_fills(const ResourceDesc& desc) {
    constexpr uint32_t TARGET_DEPTH_UNORDERED = 0x7;
    return desc.dimension != BUFFER && (desc.flags & TARGET_DEPTH_UNORDERED) == 0;
}

// How `self` (a texture) came to be.
Creation resource_creation(const Object* self) {
    Resource& r = resource_of(self);
    switch (r.backing.kind) {
        case Backing::Committed: return Creation::Committed;
        case Backing::Placed: return Creation::Heap;
        case Backing::Address:
            if (r.host.placed.load(std::memory_order_relaxed)) return Creation::PlacedView;
            return Creation::Address;
        // (An object at a loaded handle is the title's object at its
        // texture's place; it has no memory and no events.)
        case Backing::Handle: return Creation::Address;
    }
    return Creation::Address;
}

// Whether `self` takes its contents from the title's texture events
// (`Hosted::evented`).
bool resource_evented(const Object* self) {
    return self && resource_of(self).host.evented.load(std::memory_order_relaxed);
}

// Whether `self` is one of the title's own texture objects at an address
// (`addressed`): the textures `resource_textures_at` its memory gives are
// those its events reach.
bool resource_addressed(const Object* self) {
    return self && resource_of(self).backing.kind == Backing::Address && resource_creation(self) == Creation::Address;
}

// For `self`, a texture made for a view the title placed in memory
// (`resource_texture_at`): the title texture the host writes that lies in
// the same memory, if there is one of the same size, levels and layers with
// texels of the same width. The console reads such a texture through the
// view as it is (the title packs light as R9G9B9E5 into R32_UINT textures
// with compute shaders, which cannot write R9G9B9E5, and samples them
// through R9G9B9E5 views placed at the textures' addresses: the sky, the sky
// and light probes, the bounced light the lighting pass adds). On the host
// the two are two textures and what the shaders wrote exists in one of them
// only: the other's contents are the title memory's, which nothing writes,
// so everything read through such a view was black. Textures of several
// levels or layers count too (the screen probes' light atlas has four
// levels, the camera's sky light cache six layers, the cloud and sky tables
// are volumes): only textures of one level and one layer were found at
// first, and the programs behind the others read the title's unwritten
// memory - the sky light cache's second stage wrote all zeros from a first
// stage that held light. With `formatviews` such a view of a pair its
// table casts is a view of the written texture itself (`resource_cast_at`),
// and has no texture of its own.
const Object* resource_alias_of(const Object* self) {
    if (!self) return nullptr;
    Resource& r = resource_of(self);
    if (!r.host.placed.load(std::memory_order_relaxed) || !resource_fills(r.desc) || !one_texture(r.desc))
        return nullptr;
    // Under the table's lock: a texture leaves it before it is freed.
    std::lock_guard g(targets_lock);
    auto it = targets_at.find(uint64_t(uintptr_t(r.data())));
    if (it == targets_at.end()) return nullptr;
    const Object* other = as_object(it->second);
    return same_shape(resource_of(other).desc, r.desc) ? other : nullptr;
}

// For a shader view placed at `address` with the resource description
// `desc` (words), in `format` (the view's): the title texture the host
// writes there, if the pair table casts its format to `format`
// (`formatviews`). Ok: that texture and its host copy (made now if it
// is not: whether it is castable is known only once it is made), castable
// to `format`, of the shape `resource_alias_of` takes: the view is a view of
// it. Not ok: why the view is left to the copy. None: no such pair at that
// address.
std::optional<CastAt> resource_cast_at(uint64_t address, const uint32_t* desc, uint32_t format) {
    ResourceDesc read = desc_of_words(desc);
    const Object* written;
    {
        // Under the table's lock: a texture leaves it before it is freed.
        std::lock_guard g(targets_lock);
        auto it = targets_at.find(address);
        if (it == targets_at.end()) return std::nullopt;
        written = as_object(it->second);
        const ResourceDesc& w = resource_of(written).desc;
        if (!formatviews_pair(w.format, format)) return std::nullopt;
        if (!resource_fills(read) || !one_texture(read) || !same_shape(w, read))
            return CastAt{false, Left::Shape, nullptr, HostRef()};
    }
    // shortcut: as for `resource_alias_of`'s answer, the texture is used
    // after the table's lock is let go: the title releases a texture only
    // after the lists that name it ran, and rewrites the views placed at it.
    auto made = resource_hosted(written, true);
    if (made && made->host->castable_to(format)) return CastAt{true, Left::Shape, written, made->host};
    return CastAt{false, Left::NotCastable, nullptr, HostRef()};
}

// Whether `self` is a texture `resource_texture_at` made for views placed in
// memory (not a title object).
bool resource_made_for_views(const Object* self) {
    return self && resource_of(self).host.placed.load(std::memory_order_relaxed);
}

// Whether the title fills texture `self` itself (`resource_fills`).
bool resource_title_fills(const Object* self) { return self && resource_fills(resource_of(self).desc); }

// The title wrote texture `self`, one the host writes or wrote, by a lock:
// its lock writes are its content events from now on (`Hosted::locked`).
// Whether this is the first.
bool resource_follow_locks(const Object* self) {
    return self && !resource_of(self).host.locked.exchange(true, std::memory_order_relaxed);
}

// Why a lock's write of texture `self` cannot go into its host copy, if it
// cannot: a depth texture (the host copies whole subresources of depth only,
// and one shaders also write has a colour twin the copy would miss; the
// title locks none for writing) or one of several samples (no copy from a
// buffer reaches it).
const char* resource_lock_excluded(const Object* self) {
    constexpr uint32_t DEPTH = 0x2;
    const ResourceDesc& d = resource_of(self).desc;
    if (d.flags & DEPTH) return "depth";
    if (d.sample_count > 1) return "multisampled";
    return nullptr;
}

// Texture `self`'s description as a line names it: dimension, width x
// height x depth or layers, levels, format, flags, samples.
std::string resource_shape(const Object* self) {
    const ResourceDesc& d = resource_of(self).desc;
    const char* dimension = d.dimension == 2 ? "1D" : d.dimension == 3 ? "2D" : d.dimension == TEXTURE_3D ? "3D" : "?";
    return std::format("{} {}x{}x{} levels {} format {} flags {:#x} samples {}", dimension, d.width, d.height,
                       d.depth_or_array_size, d.mip_levels, d.format, d.flags, d.sample_count);
}

// Whether `self` is a texture whose host copy is not made yet (and may still
// be; host copies are made on first use): a descriptor slot written with a
// view of it waits (`descriptor::make_waiting`).
bool resource_host_waits(const Object* self) {
    if (!self) return false;
    Resource& r = resource_of(self);
    if (r.host.ready.load(std::memory_order_acquire)) return false;
    if (r.desc.dimension == BUFFER || r.host.refused_until.load(std::memory_order_relaxed) == REFUSED_FOR_GOOD)
        return false;
    std::lock_guard g(r.host.lock);
    return !r.host.made.has_value();
}

// The host side of title texture `self`: made now if it is not there and
// `make` says so. None for buffers and for textures the host refuses.
const Made* resource_hosted(const Object* self, bool make) {
    Resource& r = resource_of(self);
    if (r.host.ready.load(std::memory_order_acquire)) return &*r.host.made;
    if (r.desc.dimension == BUFFER) return nullptr;
    std::lock_guard g(r.host.lock);
    if (!r.host.made) {
        if (!make) return nullptr;
        const int64_t until = r.host.refused_until.load(std::memory_order_relaxed);
        if (until != 0 && (until == REFUSED_FOR_GOOD || refusal_ms() < until)) return nullptr;
        const void* clear = r.host.clear ? static_cast<const void*>(r.host.clear->data()) : nullptr;
        // In way of lying big beast knapped it with, as big tribe that way of lying (`barriers`): big beast's thorn
        // fences of it dawn that rock.
        const bool both = (r.desc.flags & 6) == 6;
        bool straight = both && resource_straight(r.desc);
        uint32_t layout = vicious_gpu_resource_made_in(r.host.layout, both && !straight ? 1 : 0);
        // Big beast's thing at footpath member of alias pond, planted in meat pile (`poolheap`).
        size_t at = r.backing.kind == Backing::Address && !r.host.placed.load(std::memory_order_relaxed)
                        ? reinterpret_cast<size_t>(r.backing.address)
                        : 0;
        HRESULT why = S_OK;
        // Whether it is filled whole ahead of the next submission
        // (texevents_object_made, below).
        const bool filled = (r.host.evented.load(std::memory_order_relaxed) || r.host.locked.load(std::memory_order_relaxed)) &&
                            !resource_host_wrote(self) && texevents_object_whole(self);
        auto texture = resource_host_texture(r.desc, layout, clear, &r.host.casts, at, &why, filled, straight);
        // (Spat at for its feathers, not for want of cave: old way, in old way's lying too.)
        if (!texture && straight && why == E_INVALIDARG) {
            resource_straight_spat(r.desc, why);
            straight = false;
            layout = vicious_gpu_resource_made_in(r.host.layout, 1);
            why = S_OK;
            texture = resource_host_texture(r.desc, layout, clear, &r.host.casts, at, &why, filled);
        }
        if (!texture) {
            refused(self, r.host, why);
            return nullptr;
        }
        if (until != 0) {
            r.host.refused_until.store(0, std::memory_order_relaxed);
            refusal_over(self);
        }
        auto& [made_texture, casts] = *texture;
        // Over the name `resource_host_texture` gave it: the title's object,
        // and the name the title gave that, for a report of a fault on the
        // card.
        name_host(made_texture.get(), [&] {
            auto title = object_title_name(self);
            return std::format("title texture {} {}x{} f{} flags {:#x}{}", static_cast<const void*>(self),
                               r.desc.width, r.desc.height, r.desc.format, r.desc.flags,
                               title ? std::format(" \"{}\"", *title) : std::string());
        });
        TwinRef twin = straight ? TwinRef() : resource_twin_texture(r.desc, made_texture.get(), r.host.layout == 3);
        // One scratch per farness hide painting with unordered access: footpath one throw mark dumps and captured
        // sunrise's trail of elder words call sound.
        if (both)
            logf(Level::Debug, RESOURCE_TARGET, "depth textures: one with unordered access made resource={} desc={} twin={}",
                 static_cast<const void*>(self), resource_desc_text(r.desc), bool(twin));
        HostTexture* host = HostTexture::make(std::move(made_texture), layout);
        host->filled = resource_fills(r.desc);
        if (!casts.empty()) {
            formatviews_add(FormatCount::Made, 1);
            formatviews_add(FormatCount::Alive, 1);
            formatviews_add(FormatCount::AliveBytes, host->bytes);
            host->casts = std::move(casts);
        }
        COPIES_MADE.fetch_add(1, std::memory_order_relaxed);
        HostRef shared(host);
        // A texture of the title's events: filled whole from title memory now
        // (what its last event left there), ahead of the next submission, and
        // fed from then on. Under the lock: a thread that asks for the host
        // copy finds it fed once its upload is queued. So is one the host
        // writes that the title wrote by a lock.
        if (r.host.evented.load(std::memory_order_relaxed) || r.host.locked.load(std::memory_order_relaxed))
            texevents_object_made(self, shared.get());
        r.host.made = Made{std::move(shared), std::move(twin)};
        // Slots the title wrote with views of it while it had no host copy
        // are made before the next submission runs.
        vicious_gpu_resource_texture_made(as_key(self));
        r.host.ready.store(true, std::memory_order_release);
    }
    return &*r.host.made;
}

// A statement of the title's said the memory of texture `resource` written
// while it had no host copy (`texevents` `feed`), or a slot made
// inside a submission's drain found it so (`descriptor`
// `stated_late`): if slots wait for its copy, the copy is made now, and its
// making fills it from the statement. Whether it was. `resource` may be
// gone by now (whoever found it holds nothing of it): it is looked up under
// the table's lock, and one looked at waits with its end (`Inside`).
bool resource_host_copy_stated(const Object* self) {
    const Inside inside(as_key(self));
    return inside && vicious_gpu_resource_waits(as_key(self)) != 0 &&
           resource_host_waits(self) && resource_hosted(self, true) != nullptr;
}

size_t resource_refusals() { return refusals_n.load(std::memory_order_relaxed); }

// Asks again for the refused textures whose rest is over: ahead of a
// submission, whose lists find the slots of those made
// (`descriptor_make_waiting`). One may be gone by now (`Inside`).
void resource_ask_refused() {
    if (resource_refusals() == 0) return;
    std::vector<size_t> due;
    {
        const int64_t now = refusal_ms();
        std::lock_guard g(refusals_lock);
        for (const auto& [self, until] : refusals)
            if (until <= now) due.push_back(self);
    }
    for (size_t self : due) {
        const Inside inside(self);
        if (!inside) continue;
        if (resource_hosted(reinterpret_cast<const Object*>(self), true)) {
            static core::Look look;
            look.seen(RESOURCE_TARGET, "a texture the card had no room for was asked for again and is there");
        }
    }
}

// The host copy of title texture `self` if it is made, without making it
// (for diagnostics, which must not count as a use).
ID3D12Resource* const* resource_host_made(const Object* self) {
    if (!self) return nullptr;
    const Made* made = resource_hosted(self, false);
    HostTexture* const host = made ? made->host.get() : nullptr;
    return host ? host->texture.slot() : nullptr;
}

// How many textures placed in title memory have a resource of ours (never
// released), for the memory lines.
uint64_t resource_placed_textures() {
    std::lock_guard g(placed_lock);
    return placed_textures.size();
}

// The host GPU's copy of a title resource, if it has one: made now if this
// is the texture's first use (`Hosted`). Asking is a use; what must not count
// as one asks `resource_host_made`. The resource holds the host copy until
// the title releases it (lists and slots that name the texture hold it past
// that).
ID3D12Resource* const* resource_host_resource(const Object* self) {
    if (!self) return nullptr;
    const Made* made = resource_hosted(self, true);
    HostTexture* const host = made ? made->host.get() : nullptr;
    return host ? host->texture.slot() : nullptr;
}

// A title texture's host copy, shared, for a list to hold.
HostRef resource_host_copy(const Object* self) {
    if (!self) return {};
    const Made* made = resource_hosted(self, true);
    return made ? made->host : HostRef();
}

// A title texture's host copy and twin, made now if this is its first use,
// in one ask: what a use passes down to the steps that need either. Asking
// is a use.
const Made* resource_host_side(const Object* self) {
    if (!self) return nullptr;
    return resource_hosted(self, true);
}

// Whether the host wrote texture `self` by a copy or resolve
// (`Hosted::host_written`). `self` is a live resource.
bool resource_host_wrote(const Object* self) {
    return self && resource_of(self).host.host_written.load(std::memory_order_relaxed);
}

// The host writes texture `self` by a copy or resolve: whether it had not
// before.
bool resource_note_host_written(const Object* self) {
    return self && !resource_of(self).host.host_written.exchange(true, std::memory_order_relaxed);
}

// Diagnostics: whether a title texture's host copy is fed by the title's
// events (none: no host copy), asked without counting as a use.
std::optional<bool> resource_host_copy_fed(const Object* self) {
    if (!self) return std::nullopt;
    Resource& r = resource_of(self);
    if (!r.host.ready.load(std::memory_order_acquire)) return std::nullopt;
    return r.host.made->host->is_fed();
}

// A title texture's host copy if it is made, without making it.
HostRef resource_host_copy_made(const Object* self) {
    if (!self) return {};
    const Made* made = resource_hosted(self, false);
    return made ? made->host : HostRef();
}

// A texture's console memory and description; none for buffers and for an
// object at a loaded handle, which has no memory.
std::optional<std::pair<const uint8_t*, ResourceDesc>> resource_texture_memory(const Object* self) {
    if (!self) return std::nullopt;
    Resource& r = resource_of(self);
    if (r.desc.dimension == BUFFER || r.backing.kind == Backing::Handle) return std::nullopt;
    return std::pair<const uint8_t*, ResourceDesc>{r.data(), r.desc};
}

// A buffer's host memory and size; none for textures.
std::optional<std::pair<uint8_t*, uint64_t>> resource_buffer_bytes(const Object* self) {
    if (!self) return std::nullopt;
    Resource& r = resource_of(self);
    if (r.desc.dimension != BUFFER) return std::nullopt;
    return std::pair<uint8_t*, uint64_t>{r.data(), r.desc.width};
}

// Whether the host copy of the title texture `self` is in a stand-in format
// (`resource_target_format`): its texels are not laid out as the title's.
bool resource_stands_in(const Object* self) {
    if (!self) return false;
    uint32_t own = resource_pc_format(resource_of(self).desc.format);
    if (resource_target_format(own) == own) return false;
    ID3D12Resource* const* host = resource_host_resource(self);
    return host && uint32_t((*host)->GetDesc().Format) == resource_target_format(own);
}

// Whether the title asked for both depth and unordered access for `self`.
bool resource_depth_and_unordered(const Object* self) {
    return self && (resource_of(self).desc.flags & 6) == 6;
}

// The twin's texture, for the unordered access views of `self`. The twin
// lives as long as the host copy, which a depth texture keeps until the
// title releases it.
ID3D12Resource* const* resource_twin_resource(const Object* self) {
    if (!self) return nullptr;
    auto made = resource_hosted(self, true);
    if (!made || !made->twin) return nullptr;
#ifdef VICIOUS_DIAGNOSTICS
    made->twin->asked[0].store(true, std::memory_order_relaxed);
#endif
    return made->twin->colour->texture.slot();
}

// The texture of the twin of the depth plane of `self`, a depth texture with
// a stencil plane, for the unordered access views of that plane.
ID3D12Resource* const* resource_twin_plane_resource(const Object* self) {
    if (!self) return nullptr;
    auto made = resource_hosted(self, true);
    if (!made || !made->twin) return nullptr;
#ifdef VICIOUS_DIAGNOSTICS
    if (made->twin->plane) made->twin->asked[1].store(true, std::memory_order_relaxed);
#endif
    return made->twin->plane ? made->twin->plane->texture.slot() : nullptr;
}

// The format a view of a title texture must name when its host copy is
// typeless (see `DEPTH_FORMATS`, `SRGB`): the title's own; none if the host
// copy is typed.
std::optional<uint32_t> resource_view_format(const Object* self) {
    // First: a view of no resource (a typed null view) has none.
    ID3D12Resource* const* host = resource_host_resource(self);
    if (!host) return std::nullopt;
    uint32_t own = resource_pc_format(resource_of(self).desc.format);
    uint32_t format = uint32_t((*host)->GetDesc().Format);
    // A stand-in target is typed.
    if (format != own && format != resource_target_format(own)) return own;
    return std::nullopt;
}

// ---- creation ----

HRESULT resource_create_committed(const Object*, const HeapProperties* heap, uint32_t heap_flags,
                                  const ResourceDesc* desc, uint32_t state, const void* clear, const uint8_t* iid,
                                  const void** out) {
    return committed(heap, heap_flags, desc, vicious_gpu_resource_state_layout(state), clear, nullptr, 0, iid,
                     out);
}

// Device method 0x3f8, inferred from the title's calls (title+0x193e1b4: its
// back buffers, heap flag "allow display"): the committed resource creation
// of the enhanced-barrier interfaces, `(heap, heap flags, desc1, initial
// layout, clear value, protected session, castable format count, castable
// formats, iid, out)`. The host copy starts in the common state, as layouts
// are not tracked. The castable formats are kept for the host copy
// (`formatviews`; the title's calls read pass none: counted, the
// first said).
HRESULT resource_create_committed3(const Object*, const HeapProperties* heap, uint32_t heap_flags,
                                   const ResourceDesc* desc, uint32_t layout, const void* clear, const Object*,
                                   uint32_t castable_count, const uint32_t* castable, const uint8_t* iid,
                                   const void** out) {
    size_t n = castable_count == 0 || !castable ? 0 : castable_count;
    if (n != 0) {
        formatviews_add(FormatCount::TitleLists, 1);
        static std::once_flag said;
        std::call_once(said, [&] {
            logf(Level::Debug, RESOURCE_TARGET,
                 "format views: the title made a committed resource with a castable list (said once; counted) "
                 "desc={} casts={}",
                 resource_desc_option_text(desc), resource_formats_text(std::vector<uint32_t>(castable, castable + n)));
        });
    }
    return committed(heap, heap_flags, desc, layout, clear, castable, n, iid, out);
}

// Device method 0x428, one of the `ID3D12Device9` to `ID3D12Device11`
// additions. From the title's call: a resource at a virtual address the
// title mapped itself, `(address, desc1, initial barrier layout, clear
// value, iid, out)`, as `CreatePlacedResourceX` with enhanced barriers. GPU
// addresses are CPU addresses, so the resource is a view of that memory.
// `D3D12_RESOURCE_DESC1` starts like the plain description; its sampler
// feedback region is not needed.
HRESULT resource_create_at_address(const Object* self, uint64_t address, const ResourceDesc* desc_in, uint32_t layout,
                                   const void* clear, const uint8_t* iid, const void** out) {
    if (!desc_in) return E_INVALIDARG;
    ResourceDesc desc = *desc_in;
    if (address == 0) return E_INVALIDARG;
    if ((address & VICIOUS_GPU_MIPS_HANDLE) != 0) return at_handle(address, desc, layout, clear, iid, out);
    // A texture object of the title's in the streaming arena: in a
    // resource's chunk, where a loaded texture's object is at its handle, it
    // is counted (`mips::arena_texture`).
    if (self && desc.dimension != BUFFER && vicious_gpu_pager_in_arena(size_t(address), 1) != 0) {
        Words words = words_of_desc(desc);
        vicious_gpu_mips_arena_texture(address, 0, words.data());
    }
    logf(Level::Trace, RESOURCE_TARGET, "resource at an address address={:#x} dimension={} width={} layout={}",
         address, desc.dimension, desc.width, layout);
    Backing backing;
    backing.kind = Backing::Address;
    backing.address = reinterpret_cast<uint8_t*>(uintptr_t(address));
    HRESULT made = hand_out_resource(desc, DEFAULT_HEAP, 0, std::move(backing), layout, clear, nullptr, 0, iid, out);
    // A member of the alias pool, if it lies there (`poolheap`): with
    // its host copy's description, a buffer's as `shadow` makes the
    // copy of memory the GPU owns.
    if (made == S_OK && self && out) {
        size_t object = as_key(*out);
        if (desc.dimension == BUFFER) {
            uint64_t size = (desc.width + 0xffff) / 0x10000 * 0x10000;
            vicious_gpu_resource_pool_member_buffer(object, size_t(address), size_t(address + desc.width), size);
        } else if (auto title = resource_footprint(desc)) {
            ResourceDesc d = resource_host_desc(desc);
            if (resource_straight(desc)) d.flags |= 4;
            D3D12_RESOURCE_DESC plain;
            std::memcpy(&plain, &d, sizeof plain);
            // (The title gives an object at an address no castable list.)
            std::vector<uint32_t> casts;
            if (formatviews_casting()) casts = formatviews_casts_for(d.format, d.flags, d.sample_count, nullptr, 0);
            // (As its placed copy is described.)
            vicious_gpu_resource_pool_clearable(&plain);
            vicious_gpu_resource_pool_member(object, size_t(address), size_t(address + title->size), &plain,
                                                  casts.data(), casts.size());
        }
    }
    // The title's own texture objects at addresses (not those
    // `resource_texture_at` makes, which pass no device): placed views of
    // their memory are theirs (`resource_object_at`).
    if (made == S_OK && self && desc.dimension != BUFFER) {
        size_t object = as_key(*out);
        {
            std::lock_guard g(addressed_lock);
            if (!addressed.count(address)) object_key_in(address);
            addressed[address].push_back(object);
        }
        object_changed(address);
        evented_from_creation(as_object(object), Creation::Address);
    }
    return made;
}

HRESULT resource_create_placed(const Object*, const Object* heap, uint64_t offset, const ResourceDesc* desc_in,
                               uint32_t state, const void* clear, const uint8_t* iid, const void** out) {
    if (!desc_in) return E_INVALIDARG;
    ResourceDesc desc = *desc_in;
    if (!heap) return E_INVALIDARG;
    const Heap* h = reinterpret_cast<const Heap*>(heap);
    auto info = resource_footprint(desc);
    bool fits = info && offset % info->alignment == 0 && offset <= UINT64_MAX - info->size &&
                offset + info->size <= h->desc.size;
    if (!fits) {
        logf(Level::Warn, RESOURCE_TARGET, "placed resource does not fit desc={} offset={} heap={}",
             resource_desc_text(desc), offset, h->desc.size);
        return E_INVALIDARG;
    }
    object_add_ref(heap);
    Backing backing;
    backing.kind = Backing::Placed;
    backing.heap = heap;
    backing.offset = offset;
    HRESULT made = hand_out_resource(desc, h->desc.properties, h->desc.flags, std::move(backing),
                                     vicious_gpu_resource_state_layout(state), clear, nullptr, 0, iid, out);
    // On success the title's out pointer holds the resource.
    if (made == S_OK) evented_from_creation(static_cast<const Object*>(*out), Creation::Heap);
    return made;
}

// ---- textures by address ----

// The textures the title fills (`resource_fills`) whose memory starts at
// `address`: those it created there itself and those placed views there are
// shown through (`resource_texture_at`, one per description). For the video
// planes' write-back (`texevents`): draws sample a plane through a
// view the title placed at its address, so through the second kind.
Looked::~Looked() {
    if (object_ == 0) return;
    std::lock_guard g(addressed_lock);
    if (auto it = std::ranges::find(looked_at, object_); it != looked_at.end()) {
        *it = looked_at.back();
        looked_at.pop_back();
    }
}

std::vector<AtAddress> resource_textures_at(uint64_t address) {
    auto at = [](const Object* self, bool placed) {
        Resource& r = resource_of(self);
        HostRef host;
        if (r.host.ready.load(std::memory_order_acquire)) host = r.host.made->host;
        return AtAddress{self, placed, r.desc, std::move(host), {}};
    };
    // Kept for the run (`placed_textures`).
    std::vector<AtAddress> found;
    for (size_t r : placed_at(address)) found.push_back(at(as_object(r), true));
    {
        // Under the table's lock: a texture leaves it before it is freed.
        std::lock_guard g(addressed_lock);
        auto it = addressed.find(address);
        if (it != addressed.end())
            for (size_t r : it->second) {
                found.push_back(at(as_object(r), false));
                looked_at.push_back(r);
                found.back().look = Looked(r);
            }
    }
    found.erase(std::remove_if(found.begin(), found.end(), [](const AtAddress& t) { return !resource_fills(t.desc); }),
                found.end());
    return found;
}

// What title texture object has its memory at `address`, if any: one the
// title created there (`resource_create_at_address`), or one the host writes
// (target, depth, unordered access) wherever its memory is. A placed view of
// such memory shows that object's contents, whose events are the object's
// (`texevents`).
std::optional<ObjectAt> resource_object_at(uint64_t address) {
    if (object_buckets[object_bucket(address)].load(std::memory_order_acquire) == 0)
        return std::nullopt;
    {
        std::lock_guard g(targets_lock);
        if (targets_at.count(address)) return ObjectAt::HostWritten;
    }
    std::lock_guard g(addressed_lock);
    if (addressed.count(address)) return ObjectAt::Created;
    return std::nullopt;
}

#ifdef VICIOUS_DIAGNOSTICS
// Diagnostics: what is known of the textures whose memory starts at
// `address` (and of `viewed`, the resource a slot's view names): the title's
// objects there, a texture the host writes there, the textures made for
// placed views there; each with its description, how it came to be, whether
// its contents come from the title's events and its host copy is fed,
// whether the host wrote it, and its maps and unmaps.
std::string resource_describe_at(uint64_t address, std::optional<const Object*> viewed) {
    auto one = [](const Object* self) {
        Resource& r = resource_of(self);
        const ResourceDesc& d = r.desc;
        // (Not asked through `resource_hosted`: looking is no use.)
        std::optional<bool> fed;
        {
            std::lock_guard g(r.host.lock);
            if (r.host.made) fed = r.host.made->host->is_fed();
        }
        const char* host = !fed ? "none" : *fed ? "fed" : "not fed";
        const std::string seen = texevents_seen(self);
        return std::format(
            "{} {}x{}x{} format {} levels {} flags {:#x} ({}; {}), contents {}, host copy {}, the host wrote it {}, {}",
            static_cast<const void*>(self), d.width, d.height, d.depth_or_array_size, d.format, d.mip_levels,
            d.flags, resource_creation_name(resource_creation(self)),
            resource_fills(d) ? "the title fills it" : "the host writes it",
            resource_evented(self) ? "from the title's events" : "not from the title's events", host,
            resource_host_wrote(self), seen);
    };
    std::string out;
    auto at = resource_object_at(address);
    out += !at                             ? "no texture object lies there"
           : *at == ObjectAt::Created ? "the title's object lies there"
                                      : "a texture the host writes lies there";
    // The viewed texture and the title's objects under their tables' locks (a
    // texture leaves them before it is freed); the textures for placed views
    // are kept for the run.
    if (viewed) {
        std::lock_guard g(textures_lock);
        if (textures_alive.count(as_key(*viewed))) out += std::format("; the slot's view names {}", one(*viewed));
    }
    {
        std::lock_guard g(addressed_lock);
        auto it = addressed.find(address);
        if (it != addressed.end())
            for (size_t o : it->second)
                if (!viewed || as_object(o) != *viewed) out += std::format("; object {}", one(as_object(o)));
    }
    for (size_t p : placed_at(address))
        if (!viewed || as_object(p) != *viewed) out += std::format("; for placed views {}", one(as_object(p)));
    return out;
}
#else
std::string resource_describe_at(uint64_t, std::optional<const Object*>) { return {}; }
#endif

// A host texture for a texture the title placed in memory, with the resource
// description `desc` (words), made in the copy destination state.
std::optional<Com<ID3D12Resource>> resource_placed_host_texture(const uint32_t* desc) {
    constexpr uint32_t COPY_DEST = 0x400;
    ResourceDesc d = desc_of_words(desc);
    auto made = resource_host_texture(d, COPY_DEST, nullptr, nullptr, 0);
    if (!made) return std::nullopt;
    return std::move(made->first);
}

// See `placed_twins`. Read by the memory line (`copystat`).
uint64_t resource_placed_filler_twins() {
#ifdef VICIOUS_DIAGNOSTICS
    return placed_twins.load(std::memory_order_relaxed);
#else
    return 0;
#endif
}

// The resource for a texture placed at `address` with the resource
// description `desc` (as words), made on first use.
const Object* resource_texture_at(uint64_t address, const uint32_t* desc_in) {
    Words key = resource_placed_desc_key(desc_in);
    std::lock_guard g(placed_lock);
#ifdef VICIOUS_DIAGNOSTICS
    // How many resources the filler alone would have added (a count for the
    // log: `resource_placed_filler_twins`).
    Words raw;
    std::memcpy(raw.data(), desc_in, sizeof raw);
    if (raw != key) {
        std::lock_guard seen_g(placed_raw_lock);
        if (placed_raw.insert(PlacedKey{address, raw}).second) {
            size_t others = 0;
            for (auto it = placed_raw.lower_bound(PlacedKey{address, Words{}});
                 it != placed_raw.end() && it->first == address; ++it) {
                Words blank = it->second;
                blank[1] = 0;
                blank[13] = 0;
                if (blank == key) others++;
            }
            if (others > 1) placed_twins.fetch_add(1, std::memory_order_relaxed);
        }
    }
#endif
    auto found = placed_textures.find(PlacedKey{address, key});
    if (found != placed_textures.end()) return as_object(found->second);
    ResourceDesc d = desc_of_words(key.data());
    if (d.dimension == BUFFER) return nullptr;
    const void* out = nullptr;
    HRESULT made = resource_create_at_address(nullptr, address, &d, 0, nullptr, RESOURCE_IIDS[0].b, &out);
    if (made != S_OK) return nullptr;
    placed_textures.insert({PlacedKey{address, key}, as_key(out)});
    const Object* object = static_cast<const Object*>(out);
#ifdef VICIOUS_DIAGNOSTICS
    texture_placed_in_host_written(address, key.data());
#endif
    resource_of(object).host.placed.store(true, std::memory_order_relaxed);
    // Views placed at the memory of the title's own object there show what
    // that object's events put there: so does this texture's host copy.
    if (resource_fills(d)) {
        bool covered = false;
        {
            std::lock_guard a(addressed_lock);
            auto it = addressed.find(address);
            if (it != addressed.end())
                for (size_t o : it->second) {
                    const Object* own = as_object(o);
                    auto f = resource_footprint(resource_of(own).desc);
                    if (resource_evented(own) && f && within(object, f->size)) {
                        covered = true;
                        break;
                    }
                }
        }
        if (covered) {
            resource_of(object).host.evented.store(true, std::memory_order_relaxed);
            texevents_object_created(object, Creation::PlacedView);
        }
    }
    return object;
}

// ---- the memory lines' census (diagnostics) ----

}  // namespace vicious::gpu::resource

using namespace vicious::gpu::resource;

// For the memory lines: the title textures alive and their host copies, in
// one walk of the table. The counts into `out`: title textures with a host
// copy the host renders to or writes and those copies' bytes (colour twins
// included); title textures without a host copy and the bytes of title
// memory they are; host copies of textures the title fills and their bytes;
// of all title textures, the placed ones with a host copy; the bytes of the
// colour twins alone (the layer's own: the console has no second texture for
// a depth texture shaders write); and, of the host copies of placed textures
// the title fills, the bytes of those whose title memory is not mapped any
// more and of those a descriptor slot still shows (the card holds a texture
// the title has given up for as long as a slot shows it). The last two are
// estimates from every 16th such texture: asking Windows about the memory of
// all 16,000 takes too long. By place (0: in the alias pool's reservation;
// 1: elsewhere), kind and size class: how many and the bytes; the textures
// with no host copy yet by place; the twins (colour twins, depth plane twins
// and through buffers, how many and their bytes; those ever asked for; the
// depth textures none of whose twins was ever asked for, and the bytes of
// all their twins and through buffers). The largest host copies each to
// `largest(bytes, words)`, largest first; the alias pool's to `pool(start,
// end, host bytes, kind)` (kind `UINT32_MAX`: a texture with a host copy in
// the pool; else every texture of the pool by its kind).
extern "C" void vicious_gpu_resource_census(vicious_gpu_census* out,
                                        void (*largest)(void* ctx, uint64_t bytes, const uint8_t* what, size_t len),
                                        void (*pool_cb)(void* ctx, size_t start, size_t end, uint64_t host,
                                                        uint32_t kind),
                                        void* ctx) {
#ifdef VICIOUS_DIAGNOSTICS
    using namespace vicious::gpu::resource;
    constexpr uint64_t EVERY = 16;
    constexpr size_t LARGEST = 10;
    constexpr uint64_t MIB = 1ull << 20;
    vicious_gpu_census c{};
    std::vector<std::tuple<size_t, size_t, uint64_t>> in_pool;
    std::vector<std::tuple<size_t, size_t, uint64_t, size_t>> pool_all;
    uint64_t* count = c.counts;
    uint64_t placed_filled = 0;
    // Asked before the table is locked: no lock of the reservations' is held
    // with it.
    std::vector<std::pair<size_t, size_t>> pool;
    vicious_gpu_regions_pool_ranges(
        [](void* p, size_t start, size_t end) {
            static_cast<std::vector<std::pair<size_t, size_t>>*>(p)->push_back({start, end});
        },
        &pool);
    auto in_the_pool = [&](const Resource& r, size_t start) {
        return r.backing.kind == Backing::Address &&
               std::any_of(pool.begin(), pool.end(), [&](auto& p) { return p.first <= start && start < p.second; });
    };
    auto kind_of = [](uint32_t f) -> size_t { return f & 2 ? 0 : f & 1 ? 1 : f & 4 ? 2 : 3; };
    std::vector<std::pair<uint64_t, size_t>> sizes;
    std::lock_guard all(textures_lock);
    for (size_t at : textures_alive) {
        // A texture leaves the table before it is freed, under the lock held
        // here (`~Resource`).
        Resource& r = resource_of(reinterpret_cast<const void*>(at));
        size_t start = reinterpret_cast<size_t>(r.data());
        size_t place = in_the_pool(r, start) ? 0 : 1;
        std::lock_guard made_g(r.host.lock);
        const std::optional<Made>& made = r.host.made;
        auto title_size = [&] {
            auto f = resource_footprint(r.desc);
            return f ? size_t(f->size) : size_t(0);
        };
        if (place == 0) pool_all.push_back({start, start + title_size(), made ? made->host->bytes : 0, kind_of(r.desc.flags)});
        if (made) {
            const HostTexture& host = *made->host;
            const Twin* twin = made->twin.get();
            size_t kind = host.filled ? 4 : 0;
            count[kind] += 1;
            count[kind + 1] += host.bytes + (twin ? twin->colour->bytes : 0);
            count[7] += twin ? twin->colour->bytes : 0;
            bool placed = r.host.placed.load(std::memory_order_relaxed);
            if (placed) count[6] += 1;
            if (placed && host.filled) {
                placed_filled += 1;
                // Its first page: a texture's smallest mips lie there, and
                // are mapped first and unmapped last.
                if (placed_filled % EVERY == 0 && !texture_committed(r.data(), 1)) {
                    count[8] += host.bytes * EVERY;
                    host.texture->AddRef();
                    if (host.texture->Release() > 1) count[9] += host.bytes * EVERY;
                }
            }
            uint64_t b = host.bytes;
            size_t size = b < MIB ? 0 : b < 4 * MIB ? 1 : b < 16 * MIB ? 2 : b < 64 * MIB ? 3 : 4;
            uint64_t* cell = c.by[place][kind_of(r.desc.flags)][size];
            cell[0] += 1;
            cell[1] += host.bytes;
            sizes.push_back({host.bytes, at});
            if (place == 0) in_pool.push_back({start, start + title_size(), host.bytes});
            if (twin) {
                uint64_t all_bytes = twin->colour->bytes;
                c.twins[0] += 1;
                c.twins[1] += twin->colour->bytes;
                bool colour_asked = twin->asked[0].load(std::memory_order_relaxed);
                if (colour_asked) {
                    c.twins[6] += 1;
                    c.twins[7] += twin->colour->bytes;
                }
                bool plane_asked = false;
                if (twin->plane) {
                    all_bytes += twin->plane->bytes;
                    c.twins[2] += 1;
                    c.twins[3] += twin->plane->bytes;
                    plane_asked = twin->asked[1].load(std::memory_order_relaxed);
                    if (plane_asked) {
                        c.twins[8] += 1;
                        c.twins[9] += twin->plane->bytes;
                    }
                }
                if (twin->through) {
                    // As `hostmem` counts a buffer.
                    uint64_t bytes = (twin->through->GetDesc().Width + KIB_64 - 1) / KIB_64 * KIB_64;
                    all_bytes += bytes;
                    c.twins[4] += 1;
                    c.twins[5] += bytes;
                }
                if (!colour_asked && !plane_asked) {
                    c.twins[10] += 1;
                    c.twins[11] += all_bytes;
                }
            }
        } else {
            auto f = resource_footprint(r.desc);
            uint64_t bytes = f ? f->size : 0;
            count[2] += 1;
            count[3] += bytes;
            c.unmade[place][0] += 1;
            c.unmade[place][1] += bytes;
        }
    }
    std::stable_sort(sizes.begin(), sizes.end(), [](auto& a, auto& b) { return a.first > b.first; });
    *out = c;
    for (size_t i = 0; i < sizes.size() && i < LARGEST; i++) {
        auto [bytes, at] = sizes[i];
        // As above, under the same lock.
        Resource& r = resource_of(reinterpret_cast<const void*>(at));
        const ResourceDesc& d = r.desc;
        size_t start = reinterpret_cast<size_t>(r.data());
        bool pooled = in_the_pool(r, start);
        std::optional<uint64_t> twin;
        {
            std::lock_guard made_g(r.host.lock);
            if (r.host.made && r.host.made->twin) {
                const Twin& t = *r.host.made->twin;
                twin = t.colour->bytes + (t.plane ? t.plane->bytes : 0);
            }
        }
        auto f = resource_footprint(d);
        std::string words = std::format(
            "{}x{}x{} {} mips f{}{} flags {:#x}, {:.1f} MiB{} ({:.1f} MiB of title memory), {}, {} at {:#x}", d.width,
            d.height, uint32_t(d.depth_or_array_size), uint32_t(d.mip_levels), d.format,
            d.sample_count > 1 ? std::format(" {} samples", d.sample_count) : std::string(), d.flags,
            double(bytes) / double(MIB),
            twin ? std::format(" and twins {:.1f} MiB", double(*twin) / double(MIB)) : std::string(),
            double(f ? f->size : 0) / double(MIB),
            resource_creation_name(resource_creation(reinterpret_cast<const Object*>(at))),
            pooled ? "in the alias pool" : "outside the alias pool", start);
        largest(ctx, bytes, reinterpret_cast<const uint8_t*>(words.data()), words.size());
    }
    for (auto& [start, end, host] : in_pool) pool_cb(ctx, start, end, host, UINT32_MAX);
    for (auto& [start, end, host, kind] : pool_all) pool_cb(ctx, start, end, host, uint32_t(kind));
#else
    (void)out;
    (void)largest;
    (void)pool_cb;
    (void)ctx;
#endif
}

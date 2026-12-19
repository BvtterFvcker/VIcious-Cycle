// The title textures' host copies (`vicious_gpu::resource`): the host
// textures made for them, the colour twins of depth textures the title also
// writes as unordered access, and the layouts their subresources are left
// in by the lists submitted.
#include "gpu/resource/resource.h"

#include <algorithm>
#include <format>

namespace vicious::gpu::resource {

namespace {

// `barriers::WHOLE`: a barrier's range over every subresource.
constexpr std::array<uint32_t, 6> WHOLE = {0xffffffffu, 0, 0, 0, 0, 0};
// `barriers::LAYOUT_COMMON`.
constexpr uint32_t LAYOUT_COMMON = 0;
// `hostmem::Pool::Textures`.
constexpr uint32_t POOL_TEXTURES = 1;

// VICIOUS_TARGET_RESIDENCY_COMMITTED (on unless `0`): a committed render
// target or depth buffer is asked of the host's residency at high, as the
// alias pool's target heaps are (VICIOUS_TARGET_RESIDENCY, poolheap.cpp): a
// card short of memory pages out what the frames only read before what they
// draw into. Said once, at the first such texture.
bool committed_targets_high() {
    static const bool on = [] {
        const bool v = env("VICIOUS_TARGET_RESIDENCY_COMMITTED") != "0";
        logf(Level::Info, RESOURCE_TARGET,
             "committed render targets and depth buffers resident first (VICIOUS_TARGET_RESIDENCY_COMMITTED) on={}",
             v);
        return v;
    }();
    return on;
}

// Hydrogen phase 8.7b.10: render targets and depth buffers in heaps of their
// own (VICIOUS_TARGET_HEAPS: unset, a start-up probe decides; 1 always; 0
// never): a heap of exactly the size the device states for the target, the
// target placed at its start, its residency priority on the heap. The probe
// makes one committed 2048x2048 half-float target and reads how much of the
// card it took: at one and a half times the stated size or more, the driver
// charges a committed target more than its size, and targets get heaps of
// their own; otherwise committed stays.
bool target_heaps(ID3D12Device10* device) {
    static const bool on = [device] {
        const std::string v = env("VICIOUS_TARGET_HEAPS");
        if (v == "0" || v == "1") {
            logf(Level::Info, RESOURCE_TARGET,
                 "render targets and depth in heaps of their own (VICIOUS_TARGET_HEAPS={}, unset: a probe decides) on={}",
                 v, v == "1");
            return v == "1";
        }
        D3D12_RESOURCE_DESC1 p{};
        p.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        p.Width = 2048;
        p.Height = 2048;
        p.DepthOrArraySize = 1;
        p.MipLevels = 1;
        p.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
        p.SampleDesc.Count = 1;
        p.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
        p.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        D3D12_RESOURCE_ALLOCATION_INFO1 extra{};
        const D3D12_RESOURCE_ALLOCATION_INFO info = device->GetResourceAllocationInfo2(0, 1, &p, &extra);
        uint64_t before[4] = {}, after[4] = {};
        D3D12_HEAP_PROPERTIES hp{};
        hp.Type = D3D12_HEAP_TYPE_DEFAULT;
        Com<ID3D12Resource> probe;
        HRESULT hr = E_FAIL;
        if (vicious_gpu_video_memory(before) != 0) {
            hr = device->CreateCommittedResource3(&hp, D3D12_HEAP_FLAG_NONE, &p, D3D12_BARRIER_LAYOUT_COMMON, nullptr,
                                                  nullptr, 0, nullptr, IID_PPV_ARGS(probe.put()));
        }
        if (FAILED(hr) || !probe || vicious_gpu_video_memory(after) == 0 || info.SizeInBytes == 0 ||
            info.SizeInBytes == UINT64_MAX) {
            logf(Level::Info, RESOURCE_TARGET,
                 "render targets and depth in heaps of their own (VICIOUS_TARGET_HEAPS): the probe gave no figures, "
                 "committed stays on=false");
            return false;
        }
        const uint64_t took = after[1] > before[1] ? after[1] - before[1] : 0;
        probe = Com<ID3D12Resource>();
        const bool more = took >= info.SizeInBytes / 2 * 3;
        logf(Level::Info, RESOURCE_TARGET,
             "render targets and depth in heaps of their own (VICIOUS_TARGET_HEAPS, 0 never, 1 always): the probe's "
             "committed 2048x2048 target took {:.1f} MB of the card for {:.1f} MB stated on={}",
             double(took) / 1048576.0, double(info.SizeInBytes) / 1048576.0, more);
        return more;
    }();
    return on;
}

// The bytes the host allocates for a texture described by `desc`.
uint64_t host_bytes(const D3D12_RESOURCE_DESC& desc) {
    ID3D12Device* device = host_device();
    if (!device) return 0;
    return device->GetResourceAllocationInfo(0, 1, &desc).SizeInBytes;
}

// The mips, array slices (one for a volume) and planes of host texture
// `texture`, of description `desc`.
void shape_of(ID3D12Resource* texture, const D3D12_RESOURCE_DESC& desc, uint32_t (&shape)[3]) {
    D3D12_FEATURE_DATA_FORMAT_INFO info{desc.Format, 1};
    ID3D12Device* device = nullptr;
    if (SUCCEEDED(texture->GetDevice(IID_PPV_ARGS(&device))) && device) {
        if (FAILED(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_INFO, &info, sizeof info))) info.PlaneCount = 1;
        device->Release();
    }
    uint32_t slices = desc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D ? 1u : uint32_t(desc.DepthOrArraySize);
    shape[0] = std::max(uint32_t(desc.MipLevels), 1u);
    shape[1] = std::max(slices, 1u);
    shape[2] = std::max(uint32_t(info.PlaneCount), 1u);
}

// `host::note_texture` (`VICIOUS_NOTE_BUFFERS=1`), by what it is:
// a title's texture object, one made for a texture the title placed in
// memory itself, a depth twin.
enum Noted : uint32_t { NOTED_TEXTURE = 0, NOTED_PLACED = 1, NOTED_TWIN = 2 };
void note_texture(Noted what, ID3D12Resource* texture) { vicious_gpu_resource_note_texture(what, texture); }

void committed_in_textures(const D3D12_HEAP_PROPERTIES& heap, ID3D12Resource* texture) {
    vicious_gpu_hostmem_committed(POOL_TEXTURES, &heap, texture);
}

}  // namespace

ID3D12Device10* host_device10() {
    // Asked once the host is there (the callers ask for the host first).
    static ID3D12Device10* const device = [] {
        ID3D12Device10* d = nullptr;
        if (ID3D12Device* host = host_device()) {
            if (FAILED(host->QueryInterface(IID_PPV_ARGS(&d)))) d = nullptr;
        }
        return d;
    }();
    return device;
}

// ---- host textures ----

HostTexture* HostTexture::make(Com<ID3D12Resource> texture, uint32_t layout) {
    D3D12_RESOURCE_DESC desc = texture->GetDesc();
    uint64_t bytes = host_bytes(desc);
    HOST_TEXTURES[0].fetch_add(1, std::memory_order_relaxed);
    HOST_TEXTURES[1].fetch_add(bytes, std::memory_order_relaxed);
    auto* h = new HostTexture();
    h->all_ = layout;
    shape_of(texture.get(), desc, h->shape);
    h->texture = std::move(texture);
    h->bytes = bytes;
    h->flags = uint32_t(desc.Flags);
    return h;
}

HostTexture* HostTexture::own(Com<ID3D12Resource> texture, uint32_t rest) {
    HostTexture* own = make(std::move(texture), LAYOUT_COMMON);
    own->rest = rest;
    return own;
}

HostTexture* HostTexture::at_handle(Com<ID3D12Resource> texture, uint32_t rest) {
    HostTexture* own = HostTexture::own(std::move(texture), rest);
    HOST_TEXTURES[1].fetch_sub(own->bytes, std::memory_order_relaxed);
    own->bytes = 0;
    return own;
}

void HostTexture::release() {
    if (refs.fetch_sub(1, std::memory_order_acq_rel) == 1) delete this;
}

HostTexture::~HostTexture() {
    HOST_TEXTURES[0].fetch_sub(1, std::memory_order_relaxed);
    HOST_TEXTURES[1].fetch_sub(bytes, std::memory_order_relaxed);
    if (!casts.empty()) {
        formatviews_sub(FormatCount::Alive, 1);
        formatviews_sub(FormatCount::AliveBytes, bytes);
        if (cast_viewed.load(std::memory_order_relaxed)) formatviews_sub(FormatCount::AliveViewed, 1);
    }
}

std::vector<std::pair<std::array<uint32_t, 6>, uint32_t>> HostTexture::layouts() const {
    std::lock_guard g(lock_);
    std::vector<std::pair<std::array<uint32_t, 6>, uint32_t>> out;
    if (each_.empty()) {
        out.push_back({WHOLE, all_});
    } else {
        out.reserve(each_.size());
        for (size_t i = 0; i < each_.size(); i++) out.push_back({{uint32_t(i), 0, 0, 0, 0, 0}, each_[i]});
    }
    return out;
}

void HostTexture::stated(const std::array<uint32_t, 6>& sub, uint32_t layout) {
    uint32_t mips = shape[0], slices = shape[1], planes = shape[2];
    std::lock_guard g(lock_);
    if (sub[1] == 0 && sub[0] == UINT32_MAX) {
        all_ = layout;
        each_.clear();
        return;
    }
    if (each_.empty()) {
        if (all_ == layout) return;
        each_.assign(size_t(mips) * slices * planes, all_);
    }
    if (sub[1] == 0) {
        if (sub[0] < each_.size()) each_[sub[0]] = layout;
    } else {
        for (uint32_t plane = sub[4]; plane < std::min(sub[4] + sub[5], planes); plane++)
            for (uint32_t slice = sub[2]; slice < std::min(sub[2] + sub[3], slices); slice++)
                for (uint32_t mip = sub[0]; mip < std::min(sub[0] + sub[1], mips); mip++)
                    each_[size_t(mip) + size_t(slice) * mips + size_t(plane) * mips * slices] = layout;
    }
    if (std::all_of(each_.begin(), each_.end(), [&](uint32_t l) { return l == layout; })) {
        all_ = layout;
        each_.clear();
    }
}

void HostTexture::note_cast_view() {
    if (!cast_viewed.exchange(true, std::memory_order_relaxed)) formatviews_add(FormatCount::AliveViewed, 1);
}

bool HostTexture::castable_to(uint32_t format) const {
    return std::find(casts.begin(), casts.end(), format) != casts.end();
}

// ---- twins ----

void Twin::release() {
    if (refs.fetch_sub(1, std::memory_order_acq_rel) == 1) delete this;
}

Twin::~Twin() {
    TWINS[0].fetch_sub(1, std::memory_order_relaxed);
}

struct TwinMaker {
    static Twin* make() { return new Twin(); }
};

// The colour twin for a texture described by `desc` whose host copy is
// `depth`, if the title asks for depth and unordered access both and the
// host can copy between the two: the same size, mips and slices in the
// depth format's typeless family (R16 for 16-bit depth, R32 for 32-bit), or
// R8 for the stencil plane of a format that has one, with unordered access
// only. A format with a stencil plane gets a twin for its depth plane too,
// R16 for the console's 16-bit depth-stencil formats and R32 otherwise.
// Without a twin such views stay null.
//
// The console allows both on one texture; the host gives a depth texture no
// unordered access, so shaders write a colour texture of the same size and
// format family instead, and one is copied into the other where the title's
// barriers take the depth texture into the unordered access layout and out
// of it (`barriers`, `HostList::twin_in`, `twin_out`). Its textures
// are the layer's own: they rest in the unordered access state, and each
// copy brackets them in its list. A depth texture with a stencil plane gets
// a twin for each plane (the title's tiled lighting writes each pixel's
// material class into the depth plane and masks into the stencil plane,
// then draws each class with the depth test "equal"): the stencil plane's
// is copied through a buffer, the depth plane's is drawn into the plane by a
// pass of ours (`HostList::twin_out`). Unordered access views of a
// multisampled texture stay null.
TwinRef resource_twin_texture(const ResourceDesc& desc, ID3D12Resource* depth) {
    constexpr uint32_t DEPTH_AND_UNORDERED = 6, UNORDERED = 4, UNORDERED_ACCESS = 0x8;
    // R32 and R16 typeless: the families of the depth formats of one plane.
    constexpr uint32_t ONE_PLANE[2] = {39, 53};
    if (desc.dimension == BUFFER || (desc.flags & DEPTH_AND_UNORDERED) != DEPTH_AND_UNORDERED) return {};
    // R32G8X24 and R24G8 typeless: depth with a stencil plane, whose twin is
    // R8 typeless.
    constexpr uint32_t WITH_STENCIL[2] = {19, 44};
    constexpr uint32_t R8_TYPELESS = 60;
    uint32_t typeless = resource_family(resource_pc_format(desc.format));
    bool stencil = typeless == WITH_STENCIL[0] || typeless == WITH_STENCIL[1];
    bool one_plane = typeless == ONE_PLANE[0] || typeless == ONE_PLANE[1];
    if (!(stencil || one_plane) || desc.sample_count > 1) {
        TWINS[1].fetch_add(1, std::memory_order_relaxed);
        return {};
    }
    ID3D12Device* device = host_device();
    if (!device) return {};
    ResourceDesc d = desc;
    d.layout = 0;
    d.alignment = 0;
    d.flags = UNORDERED;
    d.format = stencil ? R8_TYPELESS : typeless;
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    Com<ID3D12Resource> texture;
    HRESULT made = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE,
                                                   reinterpret_cast<const D3D12_RESOURCE_DESC*>(&d),
                                                   D3D12_RESOURCE_STATES(UNORDERED_ACCESS), nullptr,
                                                   IID_PPV_ARGS(texture.put()));
    if (FAILED(made)) {
        logf(Level::Warn, RESOURCE_TARGET, "no colour twin for a depth texture error={} desc={}",
             planes_error_text(made), resource_desc_text(d));
        texture = Com<ID3D12Resource>();
    }
    if (!texture) {
        TWINS[1].fetch_add(1, std::memory_order_relaxed);
        return {};
    }
    committed_in_textures(heap, texture.get());
    name_host(texture.get(), [&] { return std::format("depth twin {}x{} f{}", d.width, d.height, d.format); });
    note_texture(NOTED_TWIN, texture.get());
    // The buffer a stencil plane and its twin are copied through: as big as
    // the plane's mips and slices laid out for a copy (they follow the depth
    // plane's in the texture's subresources).
    Com<ID3D12Resource> through;
    std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> through_rows;
    if (stencil) {
        D3D12_RESOURCE_DESC of = depth->GetDesc();
        uint32_t planes = uint32_t(of.MipLevels) * uint32_t(of.DepthOrArraySize);
        through_rows.assign(planes, D3D12_PLACED_SUBRESOURCE_FOOTPRINT{});
        uint64_t bytes = 0;
        device->GetCopyableFootprints(&of, planes, planes, 0, through_rows.data(), nullptr, nullptr, &bytes);
        through = Com<ID3D12Resource>(static_cast<ID3D12Resource*>(vicious_gpu_host_uav_buffer(POOL_TEXTURES, bytes)));
        if (!through) {
            TWINS[1].fetch_add(1, std::memory_order_relaxed);
            return {};
        }
    }
    // The twin of the depth plane of a format with a stencil plane: R16
    // typeless (53) for the console's 16-bit depth-stencil formats (118 to
    // 120), whose shaders write 16-bit steps, R32 typeless (39) otherwise.
    HostRef plane;
    if (stencil) {
        d.format = desc.format >= 118 && desc.format <= 120 ? 53u : 39u;
        Com<ID3D12Resource> t;
        HRESULT plane_made = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE,
                                                             reinterpret_cast<const D3D12_RESOURCE_DESC*>(&d),
                                                             D3D12_RESOURCE_STATES(UNORDERED_ACCESS), nullptr,
                                                             IID_PPV_ARGS(t.put()));
        if (FAILED(plane_made)) {
            logf(Level::Warn, RESOURCE_TARGET, "no twin for a depth plane error={} desc={}",
                 planes_error_text(plane_made), resource_desc_text(d));
            t = Com<ID3D12Resource>();
        }
        if (t) {
            committed_in_textures(heap, t.get());
            name_host(t.get(),
                      [&] { return std::format("depth plane twin {}x{} f{}", d.width, d.height, d.format); });
            plane = HostRef(HostTexture::own(std::move(t), UNORDERED_ACCESS));
        }
    }
    TWINS[0].fetch_add(1, std::memory_order_relaxed);
    Twin* twin = TwinMaker::make();
    twin->colour = HostRef(HostTexture::own(std::move(texture), UNORDERED_ACCESS));
    twin->through = std::move(through);
    twin->through_rows = std::move(through_rows);
    twin->plane = std::move(plane);
    return TwinRef(twin);
}

// ---- host textures for title textures ----

// A host texture like the title's: same description, in GPU memory, without
// the console's layout and flags. With the formats outside its family it is
// castable to (`formatviews_casts_for`; `title`: the title's own castable
// list, none for a texture that is never castable: one made for views
// placed in memory). A title texture's is made through `ID3D12Device10` in
// host layout `state` (the title's barriers name it, `barriers`),
// with that list where the host casts, and without it (and none) where it
// does not or refuses it; one made for views placed in memory is the
// layer's own, placed in a heap in legacy state `state`. `at`: the address
// of a title's object at an address (0: none): one in the alias pool is
// placed in the pool's heap where its host copies share memory
// (`poolheap`), else and otherwise committed.
std::optional<std::pair<Com<ID3D12Resource>, std::vector<uint32_t>>> resource_host_texture(
    const ResourceDesc& desc, uint32_t state, const void* clear, const std::vector<uint32_t>* title, size_t at) {
    // (The description it is made with: `resource_host_desc`.)
    if (desc.dimension == BUFFER) return std::nullopt;
    if (!host_device()) return std::nullopt;
    const ResourceDesc d = resource_host_desc(desc);
    constexpr uint32_t TARGET = 1, DEPTH = 2, UNORDERED = 4;
    if ((desc.flags & DEPTH) && (desc.flags & UNORDERED)) DEPTH_UNORDERED[0].fetch_add(1, std::memory_order_relaxed);
    // The clear value names the format too: format, then color or depth and
    // stencil (5 words).
    std::optional<std::array<uint32_t, 5>> clear_value;
    if (clear) {
        std::array<uint32_t, 5> value;
        std::memcpy(value.data(), clear, sizeof value);
        value[0] = resource_pc_format(value[0]);
        if (d.flags & (TARGET | UNORDERED)) value[0] = resource_target_format(value[0]);
        clear_value = value;
    }
    const auto* clear_ptr = clear_value ? reinterpret_cast<const D3D12_CLEAR_VALUE*>(clear_value->data()) : nullptr;
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    // For `host::note_texture`: a title's texture object, or one made
    // for a texture the title placed in memory itself.
    Noted what = title ? NOTED_TEXTURE : NOTED_PLACED;
    auto name = [&](ID3D12Resource* t, bool castable) {
        name_host(t, [&] {
            return std::format("texture {}x{} f{} flags {:#x}{}", d.width, d.height, d.format, d.flags,
                               castable ? " castable" : "");
        });
    };
    D3D12_RESOURCE_DESC plain;
    std::memcpy(&plain, &d, sizeof plain);
    // A texture the title placed (`resource_placed_host_texture`): a piece of
    // a heap that stays (`texheap`), not a committed texture of its
    // own, which the title's streaming would make by the thousand a second.
    if (!title) {
        VICIOUS_GPU_ZONE("host texture: placed in a heap");
        int32_t placed_state = int32_t(vicious_gpu_resource_texture_state(d.flags, state));
        static constexpr std::string_view HERE = __FILE__;
        Com<ID3D12Resource> texture(static_cast<ID3D12Resource*>(
            vicious_gpu_texheap_texture(&plain, placed_state, HERE.data(), HERE.size(), __LINE__)));
        if (!texture) return std::nullopt;
        name(texture.get(), false);
        note_texture(what, texture.get());
        return std::pair{std::move(texture), std::vector<uint32_t>{}};
    }
    ID3D12Device10* device = host_device10();
    if (!device) return std::nullopt;
    std::vector<uint32_t> casts = formatviews_casts_for(d.format, d.flags, d.sample_count, title->data(), title->size());
    if (!casts.empty() && !formatviews_casting()) {
        formatviews_add(FormatCount::NoCap, 1);
        casts.clear();
    }
    D3D12_RESOURCE_DESC1 desc1{};
    desc1.Dimension = plain.Dimension;
    desc1.Alignment = plain.Alignment;
    desc1.Width = plain.Width;
    desc1.Height = plain.Height;
    desc1.DepthOrArraySize = plain.DepthOrArraySize;
    desc1.MipLevels = plain.MipLevels;
    desc1.Format = plain.Format;
    desc1.SampleDesc = plain.SampleDesc;
    desc1.Layout = plain.Layout;
    desc1.Flags = plain.Flags;
    desc1.SamplerFeedbackMipRegion = D3D12_MIP_REGION{};
    bool pooled = false;
    Com<ID3D12Heap> pool_heap;
    uint64_t pool_offset = 0;
    bool in_pool = false;
    // Hydrogen phase 8.7b.10: the heap of its own a target was placed in.
    Com<ID3D12Heap> own_heap;
    if (at != 0) {
        void* h = nullptr;
        // (VICIOUS_ALIAS_CLEARABLE: placed in the pool, a texture with
        // unordered access may be a render target too, as its member is.)
        D3D12_RESOURCE_DESC asked = plain;
        vicious_gpu_resource_pool_clearable(&asked);
        if (vicious_gpu_resource_pool_texture(at, &asked, &h, &pool_offset) != 0) {
            pool_heap = Com<ID3D12Heap>(static_cast<ID3D12Heap*>(h));
            in_pool = true;
            plain.Flags = asked.Flags;
            desc1.Flags = asked.Flags;
        }
    }
    // What a making gives: its error (none on success) and texture.
    struct Making {
        HRESULT hr;
        Com<ID3D12Resource> texture;
        bool ok() const { return SUCCEEDED(hr) && bool(texture); }
    };
    auto make = [&](const std::vector<uint32_t>& with) -> Making {
        std::vector<DXGI_FORMAT> formats;
        formats.reserve(with.size());
        for (uint32_t f : with) formats.push_back(DXGI_FORMAT(f));
        const DXGI_FORMAT* listed = formats.empty() ? nullptr : formats.data();
        if (in_pool) {
            VICIOUS_GPU_ZONE("host texture: CreatePlacedResource2");
            Com<ID3D12Resource> t;
            HRESULT placed = device->CreatePlacedResource2(pool_heap.get(), pool_offset, &desc1,
                                                           D3D12_BARRIER_LAYOUT(state), clear_ptr,
                                                           uint32_t(formats.size()), listed, IID_PPV_ARGS(t.put()));
            if (SUCCEEDED(placed) && t && vicious_gpu_resource_pool_hold(t.get(), pool_heap.get()) != 0) {
                pooled = true;
                return Making{placed, std::move(t)};
            }
            t = Com<ID3D12Resource>();
            vicious_gpu_resource_pool_refused();
            static std::once_flag said;
            std::call_once(said, [&] {
                logf(Level::Warn, RESOURCE_TARGET,
                     "a texture of the alias pool could not be placed in the pool's heap: committed instead (said "
                     "once; counted) error={} desc={} offset={}",
                     resource_error_option_text(FAILED(placed) ? std::optional<HRESULT>(placed) : std::nullopt),
                     resource_desc_text(d), pool_offset);
            });
        }
        constexpr D3D12_RESOURCE_FLAGS TARGETS =
            D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
        if (with.empty() && (desc1.Flags & TARGETS) != 0 && target_heaps(device)) {
            VICIOUS_GPU_ZONE("host texture: a target's own heap");
            D3D12_RESOURCE_ALLOCATION_INFO1 extra{};
            const D3D12_RESOURCE_ALLOCATION_INFO info = device->GetResourceAllocationInfo2(0, 1, &desc1, &extra);
            HRESULT placed = E_FAIL;
            if (info.SizeInBytes != 0 && info.SizeInBytes != UINT64_MAX) {
                D3D12_HEAP_DESC hd{};
                hd.SizeInBytes = info.SizeInBytes;
                hd.Properties = heap;
                hd.Alignment = info.Alignment;
                hd.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_RT_DS_TEXTURES;
                Com<ID3D12Heap> own;
                Com<ID3D12Resource> t;
                placed = device->CreateHeap(&hd, IID_PPV_ARGS(own.put()));
                if (SUCCEEDED(placed)) {
                    placed = device->CreatePlacedResource2(own.get(), 0, &desc1, D3D12_BARRIER_LAYOUT(state), clear_ptr, 0,
                                                           nullptr, IID_PPV_ARGS(t.put()));
                }
                if (SUCCEEDED(placed) && t && vicious_gpu_resource_pool_hold(t.get(), own.get()) != 0) {
                    own_heap = std::move(own);
                    return Making{placed, std::move(t)};
                }
            }
            static std::once_flag said;
            std::call_once(said, [&] {
                logf(Level::Warn, RESOURCE_TARGET,
                     "render targets and depth in heaps of their own: one could not be placed, committed instead (said "
                     "once) error={} desc={}",
                     resource_error_option_text(FAILED(placed) ? std::optional<HRESULT>(placed) : std::nullopt),
                     resource_desc_text(d));
            });
        }
        VICIOUS_GPU_ZONE("host texture: CreateCommittedResource3");
        Com<ID3D12Resource> t;
        HRESULT committed = device->CreateCommittedResource3(&heap, D3D12_HEAP_FLAG_NONE, &desc1,
                                                             D3D12_BARRIER_LAYOUT(state), clear_ptr, nullptr,
                                                             uint32_t(formats.size()), listed, IID_PPV_ARGS(t.put()));
        if (FAILED(committed)) t = Com<ID3D12Resource>();
        return Making{committed, std::move(t)};
    };
    Making made = make(casts);
    if (!casts.empty() && !made.ok()) {
        formatviews_add(FormatCount::Failed, 1);
        static std::once_flag said;
        std::call_once(said, [&] {
            logf(Level::Warn, RESOURCE_TARGET,
                 "format views: the host refused a castable texture; made without the list, its views in another "
                 "format copied into (said once; counted) error={} desc={} casts={}",
                 resource_error_option_text(FAILED(made.hr) ? std::optional<HRESULT>(made.hr) : std::nullopt),
                 resource_desc_text(d), resource_formats_text(casts));
        });
        casts.clear();
        made = make(casts);
    }
    if (made.ok()) {
        // (One placed in the alias pool's heap is counted with the heap.)
        if (!pooled) committed_in_textures(heap, made.texture.get());
        // VICIOUS_TEXTURE_RESIDENCY (cpp\gpu\memory\texheap.cpp): a committed
        // texture the card only reads leaves the card before targets and depth.
        constexpr uint32_t CARD_WRITES = 0x1 | 0x2 | 0x4;
        if (!pooled && (d.flags & CARD_WRITES) == 0 && vicious_gpu_texheap_textures_low() != 0) {
            ID3D12Pageable* pageable = made.texture.get();
            const D3D12_RESIDENCY_PRIORITY low = D3D12_RESIDENCY_PRIORITY_LOW;
            device->SetResidencyPriority(1, &pageable, &low);
        }
        if (!pooled && (d.flags & (TARGET | DEPTH)) != 0 && committed_targets_high()) {
            // (A target in a heap of its own: the priority is the heap's.)
            ID3D12Pageable* pageable =
                own_heap ? static_cast<ID3D12Pageable*>(own_heap.get()) : static_cast<ID3D12Pageable*>(made.texture.get());
            const D3D12_RESIDENCY_PRIORITY high = D3D12_RESIDENCY_PRIORITY_HIGH;
            device->SetResidencyPriority(1, &pageable, &high);
        }
        name(made.texture.get(), !casts.empty());
        note_texture(what, made.texture.get());
        return std::pair{std::move(made.texture), std::move(casts)};
    }
    logf(Level::Warn, RESOURCE_TARGET, "no host texture error={} desc={} layout={}",
         resource_error_option_text(FAILED(made.hr) ? std::optional<HRESULT>(made.hr) : std::nullopt),
         resource_desc_text(d), state);
    return std::nullopt;
}

}  // namespace vicious::gpu::resource

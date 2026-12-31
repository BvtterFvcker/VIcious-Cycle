// Heaps, committed and placed resources, and resource sizes
// (`vicious_gpu::resource`): the descriptions, sizes and layouts of the
// title's resources, the device methods that answer them, the memory a
// resource stands on and the title's heaps.
//
// Heaps and resources are host memory and a resource's GPU address is its
// CPU address, as on the console; textures also get a host copy, and
// buffers a host copy when a draw reads them (`shadow`).
#include "gpu/resource/resource.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cstring>
#include <format>
#include <memory>
#include <mutex>
#include <unordered_map>

#include "core/steps.h"

namespace vicious::gpu::resource {

const Iid HEAP_IIDS[4] = {
    guid(0x6b3b2502, 0x6e51, 0x45b3, {0x90, 0xee, 0x98, 0x84, 0x26, 0x5e, 0x8d, 0xf3}),
    PAGEABLE_IIDS[0],
    PAGEABLE_IIDS[1],
    PAGEABLE_IIDS[2],
};
const Iid RESOURCE_IIDS[4] = {
    guid(0x696442be, 0xa72e, 0x4059, {0xbc, 0x79, 0x5b, 0x5c, 0x98, 0x04, 0x0f, 0xad}),
    PAGEABLE_IIDS[0],
    PAGEABLE_IIDS[1],
    PAGEABLE_IIDS[2],
};

// ---- words and texts ----

ResourceDesc desc_of_words(const uint32_t* words) {
    ResourceDesc d;
    std::memcpy(&d, words, sizeof d);
    return d;
}

Words words_of_desc(const ResourceDesc& desc) {
    Words w{};
    std::memcpy(w.data(), &desc, sizeof desc);
    return w;
}

std::string resource_desc_text(const ResourceDesc& d) {
    return std::format(
        "ResourceDesc {{ dimension: {}, alignment: {}, width: {}, height: {}, depth_or_array_size: {}, mip_levels: {}, "
        "format: {}, sample_count: {}, sample_quality: {}, layout: {}, flags: {} }}",
        d.dimension, d.alignment, d.width, d.height, d.depth_or_array_size, d.mip_levels, d.format, d.sample_count,
        d.sample_quality, d.layout, d.flags);
}

std::string resource_desc_option_text(const ResourceDesc* d) {
    return d ? std::format("Some({})", resource_desc_text(*d)) : std::string("None");
}

std::string resource_info_text(const AllocationInfo& a) {
    return std::format("AllocationInfo {{ size: {}, alignment: {} }}", a.size, a.alignment);
}

namespace {

// A string quoted, as the lines quote one.
std::string quoted(std::string_view s) {
    std::string out = "\"";
    for (char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default: out += c;
        }
    }
    out += '"';
    return out;
}

}  // namespace

std::string resource_error_text(HRESULT code) {
    return std::format("Error {{ code: HRESULT(0x{:08X}), message: {} }}", uint32_t(code),
                       quoted(core::system_message(DWORD(code))));
}

std::string resource_error_option_text(std::optional<HRESULT> code) {
    return code ? std::format("Some({})", resource_error_text(*code)) : std::string("None");
}

std::string resource_formats_text(const std::vector<uint32_t>& formats) {
    std::string out = "[";
    for (size_t i = 0; i < formats.size(); i++) {
        if (i) out += ", ";
        out += std::to_string(formats[i]);
    }
    out += ']';
    return out;
}

// ---- formats, sizes and layouts ----

std::optional<std::pair<uint64_t, uint64_t>> resource_element(uint32_t format) {
    auto in = [&](uint32_t first, uint32_t last) { return format >= first && format <= last; };
    if (in(1, 4)) return std::pair<uint64_t, uint64_t>{16, 1};
    if (in(5, 8)) return std::pair<uint64_t, uint64_t>{12, 1};
    if (in(9, 22)) return std::pair<uint64_t, uint64_t>{8, 1};
    if (in(23, 47) || format == 67 || in(87, 93) || format == 116 || format == 117 || format == 189 || format == 191)
        return std::pair<uint64_t, uint64_t>{4, 1};
    if (in(118, 120)) return std::pair<uint64_t, uint64_t>{3, 1};
    if (in(48, 59) || format == 68 || format == 69 || format == 85 || format == 86 || format == 115)
        return std::pair<uint64_t, uint64_t>{2, 1};
    if (in(60, 65) || format == 190) return std::pair<uint64_t, uint64_t>{1, 1};
    if (in(70, 72) || in(79, 81)) return std::pair<uint64_t, uint64_t>{8, 4};
    if (in(73, 78) || in(82, 84) || in(94, 99)) return std::pair<uint64_t, uint64_t>{16, 4};
    return std::nullopt;
}

bool resource_texture_desc(const ResourceDesc& desc, vicious_tex_texture_desc_t& out) {
    // The swizzle modes the library's pick takes (`Swizzle::LINEAR`,
    // `SW_64KB_Z_X`, `SW_64KB_R_X`, `SW_4KB_S`).
    constexpr uint32_t LINEAR = 0, SW_4KB_S = 5, SW_64KB_Z_X = 24, SW_64KB_R_X = 27;
    constexpr uint32_t TEXTURE_1D = 2, TEXTURE_2D = 3;
    constexpr uint32_t RENDER_TARGET = 1, DEPTH = 2;
    uint32_t dimension;
    switch (desc.dimension) {
        case TEXTURE_1D: dimension = VICIOUS_TEX_1D; break;
        case TEXTURE_2D: dimension = VICIOUS_TEX_2D; break;
        case TEXTURE_3D: dimension = VICIOUS_TEX_3D; break;
        default: return false;
    }
    uint32_t swizzle;
    if (desc.layout == 0 && dimension == VICIOUS_TEX_1D)
        swizzle = LINEAR;
    else if (desc.layout == 0 && (desc.flags & DEPTH) != 0)
        swizzle = SW_64KB_Z_X;
    else if (desc.layout == 0 && (desc.flags & RENDER_TARGET) != 0)
        swizzle = SW_64KB_R_X;
    else if (desc.layout == 0)
        swizzle = SW_4KB_S;
    else if (desc.layout == 1)
        swizzle = LINEAR;
    else if ((desc.layout & ~0xffu) == 0x100)
        swizzle = desc.layout & 0xff;
    else
        return false;
    if (desc.width > UINT32_MAX) return false;
    out = vicious_tex_texture_desc_t{dimension,
                                     uint32_t(desc.width),
                                     desc.height,
                                     uint32_t(desc.depth_or_array_size),
                                     uint32_t(desc.mip_levels),
                                     desc.format,
                                     std::max(desc.sample_count, 1u),
                                     swizzle};
    return true;
}

namespace {

// Texture layouts kept by their whole
// description, in 16 shards of at most 256 each, about 27 MB at most (a full shard starts
// again), each built outside the shard's lock; a layout asked again is
// copied from the shard, and its size and alignment read there with no
// copy. The layout is a function of the description alone.

struct LayoutKey {
    vicious_tex_texture_desc_t d;
    bool operator==(const LayoutKey& o) const { return std::memcmp(&d, &o.d, sizeof d) == 0; }
};
struct LayoutKeyHash {
    size_t operator()(const LayoutKey& k) const {
        uint64_t h = 0xcbf29ce484222325ull;
        const uint32_t* w = reinterpret_cast<const uint32_t*>(&k.d);
        for (size_t i = 0; i < sizeof k.d / 4; i++) h = (h ^ w[i]) * 0x100000001b3ull;
        return size_t(h ^ (h >> 29));
    }
};
static_assert(sizeof(vicious_tex_texture_desc_t) % 4 == 0);

constexpr size_t LAYOUT_SHARDS = 16, LAYOUT_SHARD_MOST = 256;
struct LayoutShard {
    std::mutex lock;
    std::unordered_map<LayoutKey, std::shared_ptr<const vicious_tex_texture_t>, LayoutKeyHash> held;
};
std::array<LayoutShard, LAYOUT_SHARDS>& layout_shards() {
    static auto* shards = new std::array<LayoutShard, LAYOUT_SHARDS>();
    return *shards;
}

// The layout of `d` from the cache, built and kept if it was not there;
// null if it has none.
std::shared_ptr<const vicious_tex_texture_t> cached_layout(const vicious_tex_texture_desc_t& d) {
    const LayoutKey key{d};
    LayoutShard& shard = layout_shards()[LayoutKeyHash{}(key) % LAYOUT_SHARDS];
    {
        std::lock_guard hold(shard.lock);
        if (auto it = shard.held.find(key); it != shard.held.end()) return it->second;
    }
    auto made = std::make_shared<vicious_tex_texture_t>();
    if (vicious_tex_texture_new(&d, made.get()) != VICIOUS_TEX_OK) return nullptr;
    std::lock_guard hold(shard.lock);
    if (shard.held.size() >= LAYOUT_SHARD_MOST) shard.held.clear();
    shard.held.emplace(key, made);
    return made;
}

}  // namespace

std::unique_ptr<vicious_tex_texture_t> resource_texture_layout(const ResourceDesc& desc) {
    vicious_tex_texture_desc_t d;
    if (!resource_texture_desc(desc, d)) return nullptr;
    const std::shared_ptr<const vicious_tex_texture_t> kept = cached_layout(d);
    return kept ? std::make_unique<vicious_tex_texture_t>(*kept) : nullptr;
}

namespace {

bool power_of_two(uint64_t v) { return v != 0 && (v & (v - 1)) == 0; }

// `v` rounded up to a multiple of `m` (non-zero), if it fits.
std::optional<uint64_t> next_multiple(uint64_t v, uint64_t m) {
    uint64_t r = v % m;
    if (r == 0) return v;
    uint64_t add = m - r;
    if (v > UINT64_MAX - add) return std::nullopt;
    return v + add;
}

std::optional<uint64_t> checked_mul(uint64_t a, uint64_t b) {
    if (a != 0 && b > UINT64_MAX / a) return std::nullopt;
    return a * b;
}

}  // namespace

std::optional<AllocationInfo> resource_footprint(const ResourceDesc& desc) {
    if (desc.dimension != BUFFER) {
        std::shared_ptr<const vicious_tex_texture_t> kept;
        vicious_tex_texture_desc_t d;
        if (resource_texture_desc(desc, d)) kept = cached_layout(d);
        const std::unique_ptr<vicious_tex_texture_t> own = kept ? nullptr : resource_texture_layout(desc);
        if (const vicious_tex_texture_t* t = kept ? kept.get() : own.get()) {
            // As the console: the layout's own alignment unless more is asked
            // (4 KiB for 4 KiB modes, where PC says 64 KiB).
            // The title keeps these sizes in its texture tables, and its streaming
            // asserts when they disagree with the streamed layout.
            uint64_t alignment = std::max(desc.alignment, t->alignment);
            if (!power_of_two(alignment)) return std::nullopt;
            auto size = next_multiple(t->size, alignment);
            if (!size) return std::nullopt;
            return AllocationInfo{*size, alignment};
        }
    }
    uint64_t bytes;
    if (desc.dimension == BUFFER) {
        bytes = desc.width;
    } else {
        auto e = resource_element(desc.format);
        if (!e) return std::nullopt;
        auto [element, block] = *e;
        uint64_t depth = desc.dimension == TEXTURE_3D ? uint64_t(desc.depth_or_array_size) : 1;
        uint64_t slices = desc.dimension == TEXTURE_3D ? 1 : uint64_t(desc.depth_or_array_size);
        uint64_t height = desc.height;
        uint32_t mips = resource_mip_count(desc);
        uint64_t chain = 0;
        for (uint32_t mip = 0; mip < std::min(mips, 64u); mip++) {
            uint64_t w = (std::max(desc.width >> mip, uint64_t(1)) + block - 1) / block;
            uint64_t h = (std::max(height >> mip, uint64_t(1)) + block - 1) / block;
            uint64_t d = std::max(depth >> mip, uint64_t(1));
            auto wh = checked_mul(w, h);
            if (!wh) return std::nullopt;
            auto whd = checked_mul(*wh, d);
            if (!whd) return std::nullopt;
            auto one = checked_mul(*whd, element);
            if (!one) return std::nullopt;
            if (chain > UINT64_MAX - *one) return std::nullopt;
            chain += *one;
        }
        auto all = checked_mul(chain, slices);
        if (!all) return std::nullopt;
        auto sampled = checked_mul(*all, uint64_t(std::max(desc.sample_count, 1u)));
        if (!sampled) return std::nullopt;
        bytes = *sampled;
    }
    if (bytes == 0) return std::nullopt;
    uint64_t minimum = desc.sample_count > 1 ? MIB_4 : KIB_64;
    uint64_t alignment = std::max(desc.alignment, minimum);
    if (!power_of_two(alignment)) return std::nullopt;
    auto size = next_multiple(bytes, KIB_64);
    if (!size) return std::nullopt;
    return AllocationInfo{*size, alignment};
}

uint32_t resource_pc_format(uint32_t format) {
    switch (format) {
        case 118: return 45;
        case 119: return 46;
        case 120: return 47;
        default: return format;
    }
}

// The console's GPU renders to and writes the 16-bit colour formats
// B5G5R5A1 (86) and B4G4R4A4 (115), and the title has full-screen targets in
// both; a host that refuses either use (NVIDIA) refused the whole texture,
// so every pass that wrote it drew nothing. There 8-bit RGBA stands in: the
// same channels in the same order, every 4-bit level exact and every 5-bit
// level within 1/510. The console also renders to and writes R9G9B9E5 (67):
// the output of the title's FidelityFX path is such a texture. There 16-bit
// float RGBA stands in: every value of the format is a 16-bit float exactly
// (nine bits of mantissa, from 2^-24 to 65408). The title's pipelines and
// views of such targets name the stand-in too (`resource_view_format`, the
// host view checks).
// shortcut: copies between such a target and a texture the title fills
// itself in the 16-bit format are skipped (`resource_stands_in`); convert
// them if a pass turns out to need one.
uint32_t resource_target_format(uint32_t format) {
    static constexpr std::pair<uint32_t, uint32_t> STAND_INS[3] = {{86, 28}, {115, 28}, {67, 10}};
    size_t i = 0;
    while (i < 3 && STAND_INS[i].first != format) i++;
    if (i == 3) return format;
    static const std::array<bool, 3> refused = [] {
        std::array<bool, 3> out{};
        for (size_t k = 0; k < 3; k++) {
            auto [f, stand_in] = STAND_INS[k];
            ID3D12Device* device = host_device();
            if (!device) {
                out[k] = false;
                continue;
            }
            D3D12_FEATURE_DATA_FORMAT_SUPPORT support{};
            support.Format = DXGI_FORMAT(f);
            HRESULT asked = device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof support);
            uint32_t both = uint32_t(D3D12_FORMAT_SUPPORT1_RENDER_TARGET) |
                            uint32_t(D3D12_FORMAT_SUPPORT1_TYPED_UNORDERED_ACCESS_VIEW);
            bool no = FAILED(asked) || (uint32_t(support.Support1) & both) != both;
            if (no)
                logf(Level::Debug, RESOURCE_TARGET,
                     "formats: the host does not render to this one: another stands in (28: 8-bit RGBA, 10: 16-bit "
                     "float RGBA) format={} stand_in={}",
                     f, stand_in);
            out[k] = no;
        }
        return out;
    }();
    return refused[i] ? STAND_INS[i].second : format;
}

uint32_t resource_family(uint32_t format) {
    static constexpr std::pair<uint32_t, uint32_t> FAMILIES[22] = {
        {1, 4},   {5, 8},   {9, 14},  {15, 18}, {19, 22}, {23, 25}, {27, 32}, {33, 38},
        {39, 43}, {44, 47}, {48, 52}, {53, 59}, {60, 65}, {70, 72}, {73, 75}, {76, 78},
        {79, 81}, {82, 84}, {90, 91}, {92, 93}, {94, 96}, {97, 99},
    };
    if (format == 87) return 90;
    if (format == 88) return 92;
    for (auto [first, last] : FAMILIES)
        if (format >= first && format <= last) return first;
    return format;
}

uint32_t resource_mip_count(const ResourceDesc& desc) {
    uint64_t depth = desc.dimension == TEXTURE_3D ? uint64_t(desc.depth_or_array_size) : 1;
    if (desc.mip_levels != 0) return desc.mip_levels;
    uint64_t largest = std::max({desc.width, uint64_t(desc.height), depth, uint64_t(1)});
    return uint32_t(64 - std::countl_zero(largest));
}

std::optional<uint64_t> resource_footprint_bytes(const PlacedFootprint& f) {
    auto e = resource_element(f.format);
    if (!e) return std::nullopt;
    auto [element, block] = *e;
    uint64_t lines = (uint64_t(f.height) + block - 1) / block * uint64_t(f.depth);
    uint64_t last = (uint64_t(f.width) + block - 1) / block * element;
    return uint64_t(f.row_pitch) * (lines > 0 ? lines - 1 : 0) + last;
}

std::optional<std::pair<PlacedFootprint, std::array<uint64_t, 4>>> resource_footprint_host_rows(
    const PlacedFootprint& f) {
    auto e = resource_element(f.format);
    if (!e) return std::nullopt;
    auto [element, block] = *e;
    uint64_t lines = std::max((uint64_t(f.height) + block - 1) / block * uint64_t(f.depth), uint64_t(1));
    uint64_t row = (uint64_t(f.width) + block - 1) / block * element;
    uint64_t pitch = (std::max(row, uint64_t(1)) + 255) / 256 * 256;
    if (pitch > UINT32_MAX) return std::nullopt;
    PlacedFootprint host = f;
    host.offset = 0;
    host.row_pitch = uint32_t(pitch);
    return std::pair{host, std::array<uint64_t, 4>{pitch * lines, row, lines, uint64_t(f.row_pitch)}};
}

namespace {

constexpr PlacedFootprint NO_FOOTPRINT = {UINT64_MAX, 0, 0, 0, 0, 0};

// One subresource's size in an upload buffer: footprint (offset 0), rows
// and bytes per row. Planes of depth-stencil formats are not told apart.
struct Subresource {
    PlacedFootprint footprint;
    uint32_t rows;
    uint64_t row_size;
};
std::optional<Subresource> subresource(const ResourceDesc& desc, uint32_t index) {
    constexpr uint64_t PITCH = 256;
    if (desc.dimension == BUFFER) {
        if (desc.width > UINT32_MAX) return std::nullopt;
        auto pitched = next_multiple(desc.width, PITCH);
        if (!pitched || *pitched > UINT32_MAX) return std::nullopt;
        PlacedFootprint footprint{0, 0, uint32_t(desc.width), 1, 1, uint32_t(*pitched)};
        if (index != 0) return std::nullopt;
        return Subresource{footprint, 1, desc.width};
    }
    uint32_t mips = resource_mip_count(desc);
    uint32_t slices = desc.dimension == TEXTURE_3D ? 1 : std::max(uint32_t(desc.depth_or_array_size), 1u);
    uint32_t mip = index % mips, slice = index / mips;
    if (slice >= slices) return std::nullopt;
    auto e = resource_element(desc.format);
    if (!e) return std::nullopt;
    auto [element, block] = *e;
    auto up = [](uint64_t v, uint64_t m) { return (v + m - 1) / m * m; };
    // (Shifts past the width wrap, as the release build's did.)
    uint64_t width = up(std::max(desc.width >> (mip & 63), uint64_t(1)), block);
    uint64_t height = up(std::max(uint64_t(desc.height) >> (mip & 63), uint64_t(1)), block);
    uint32_t depth =
        desc.dimension == TEXTURE_3D ? std::max(uint32_t(desc.depth_or_array_size) >> (mip & 31), 1u) : 1;
    uint64_t row_size = width / block * element;
    uint64_t pitch = up(row_size, PITCH);
    if (width > UINT32_MAX || height > UINT32_MAX || pitch > UINT32_MAX || height / block > UINT32_MAX)
        return std::nullopt;
    PlacedFootprint footprint{0, desc.format, uint32_t(width), uint32_t(height), depth, uint32_t(pitch)};
    return Subresource{footprint, uint32_t(height / block), row_size};
}

}  // namespace

// Device method: where each subresource goes in an upload buffer, rows
// 256-byte and subresources 512-byte aligned, as on PC. Unknown sizes give
// the documented all-ones values.
void resource_copyable_footprints(const Object*, const ResourceDesc* desc, uint32_t first, uint32_t count,
                                  uint64_t base, PlacedFootprint* layouts, uint32_t* rows, uint64_t* row_sizes,
                                  uint64_t* total) {
    constexpr uint64_t PLACEMENT = 512;
    uint64_t end = base;
    bool known = desc != nullptr;
    for (uint32_t i = 0; i < count; i++) {
        std::optional<Subresource> one = desc ? subresource(*desc, first + i) : std::nullopt;
        PlacedFootprint layout;
        uint32_t row_count;
        uint64_t row_size;
        if (one) {
            layout = one->footprint;
            layout.offset = (end + PLACEMENT - 1) / PLACEMENT * PLACEMENT;
            uint64_t pitch = layout.row_pitch;
            uint64_t lines = uint64_t(one->rows) * uint64_t(layout.depth);
            end = layout.offset + pitch * (lines > 0 ? lines - 1 : 0) + one->row_size;
            row_count = one->rows;
            row_size = one->row_size;
        } else {
            known = false;
            layout = NO_FOOTPRINT;
            row_count = UINT32_MAX;
            row_size = UINT64_MAX;
        }
        if (layouts) layouts[i] = layout;
        if (rows) rows[i] = row_count;
        if (row_sizes) row_sizes[i] = row_size;
    }
    if (!known)
        logf(Level::Warn, RESOURCE_TARGET, "no footprint for this resource desc={}", resource_desc_option_text(desc));
    if (total) *total = known ? end - base : UINT64_MAX;
}

namespace {

// Resources placed one after another: the whole footprint, telling `each`
// where every resource goes. Unknown sizes give the documented
// `UINT64_MAX`.
template <typename Each>
AllocationInfo place(const ResourceDesc* const* descs, size_t n, Each each) {
    AllocationInfo total{0, KIB_64};
    for (size_t i = 0; i < n; i++) {
        const ResourceDesc& desc = *descs[i];
        auto one = resource_footprint(desc);
        if (!one) {
            logf(Level::Warn, RESOURCE_TARGET, "no size for this resource desc={}", resource_desc_text(desc));
            each(i, AllocationInfo1{UINT64_MAX, 0, UINT64_MAX});
            return AllocationInfo{UINT64_MAX, 0};
        }
        // (asked here: the texts are made before logf looks, on the title's render thread)
        if (enabled(Level::Trace, RESOURCE_TARGET))
            logf(Level::Trace, RESOURCE_TARGET, "allocation info desc={} one={}", resource_desc_text(desc),
                 resource_info_text(*one));
        uint64_t offset = (total.size + one->alignment - 1) / one->alignment * one->alignment;
        each(i, AllocationInfo1{offset, one->alignment, one->size});
        total.size = offset + one->size;
        total.alignment = std::max(total.alignment, one->alignment);
    }
    return total;
}

}  // namespace

// Device method: the footprint of resources placed one after another.
// Returns a 16-byte value, through a hidden first argument. Invalid input
// gives the documented size `UINT64_MAX`.
AllocationInfo* resource_allocation_info(AllocationInfo* out, const Object*, uint32_t, uint32_t count,
                                         const ResourceDesc* descs) {
    std::vector<const ResourceDesc*> all;
    if (descs) {
        all.reserve(count);
        for (uint32_t i = 0; i < count; i++) all.push_back(&descs[i]);
    }
    *out = place(all.data(), all.size(), [](size_t, AllocationInfo1) {});
    return out;
}

// Device method 0x360 (`ID3D12Device8`): `resource_allocation_info` for
// newer descriptions, also telling where each resource goes.
AllocationInfo* resource_allocation_info2(AllocationInfo* out, const Object*, uint32_t, uint32_t count,
                                          const ResourceDesc1* descs, AllocationInfo1* each) {
    std::vector<ResourceDesc> plain;
    std::vector<const ResourceDesc*> all;
    if (descs) {
        plain.reserve(count);
        all.reserve(count);
        for (uint32_t i = 0; i < count; i++) {
            plain.push_back(descs[i].plain());
            all.push_back(&plain.back());
        }
    }
    if (count > 1) {
        static std::atomic<uint64_t> several{0};
        const uint64_t n = several.fetch_add(1, std::memory_order_relaxed) + 1;
        if (std::has_single_bit(n))
            logf(Level::Info, RESOURCE_TARGET, "resources: the sizes of several newer descriptions asked at once count={} of={}",
                 n, count);
    }
    *out = place(all.data(), all.size(), [&](size_t i, AllocationInfo1 info) {
        if (each) each[i] = info;
    });
    return out;
}

// Device method `GetCustomHeapProperties`, returning its struct through a
// hidden first argument: what a standard heap type is as a custom heap.
// Memory is unified and cache-coherent (as the architecture query says), so
// every type is in pool L0, default heaps are not CPU-visible and the others
// are write-back.
HeapProperties* resource_custom_heap_properties(HeapProperties* out, const Object*, uint32_t nodes, uint32_t kind) {
    constexpr uint32_t CUSTOM = 4, NOT_AVAILABLE = 1, WRITE_BACK = 3, L0 = 1;
    nodes = std::max(nodes, 1u);
    uint32_t cpu_pages = kind == 1 ? NOT_AVAILABLE : (kind == 2 || kind == 3) ? WRITE_BACK : 0;
    HeapProperties properties{CUSTOM, cpu_pages, cpu_pages == 0 ? 0u : L0, nodes, nodes};
    if (out) *out = properties;
    return out;
}

// The host's description of the texture the title describes with `desc`:
// what `resource_host_texture` makes it with.
ResourceDesc resource_host_desc(const ResourceDesc& desc) {
    constexpr uint32_t PC_FLAGS = 0xf;  // render target, depth, UAV, no shader access
    ResourceDesc d = desc;
    d.layout = 0;
    d.alignment = 0;
    d.flags &= PC_FLAGS;
    // PC spits at farness throw marks that also unordered-access (old cave allows both; big beast's dark twin ground
    // drawings grunt for for it). Big tribe twin loses unordered access: spells scratch paint twin in stead (`Twin`), save
    // where fire spirit nods at both (`resource_straight`): its knapper tosses feather home on.
    constexpr uint32_t DEPTH = 2, UNORDERED = 4, TARGET = 1, DENY_SHADER_RESOURCE = 8;
    if (d.flags & DEPTH) d.flags &= ~UNORDERED;
    d.format = resource_pc_format(d.format);
    if (d.flags & (TARGET | UNORDERED)) d.format = resource_target_format(d.format);
    if ((d.flags & DENY_SHADER_RESOURCE) == 0) {
        for (auto [f, typeless] : DEPTH_FORMATS)
            if (f == d.format) {
                d.format = typeless;
                break;
            }
    }
    // The host has no sRGB unordered access: such textures are typeless,
    // their unordered access views plain UNORM.
    if (d.flags & UNORDERED) {
        for (auto [srgb, linear] : SRGB) {
            (void)linear;
            if (srgb == d.format) {
                d.format = resource_family(d.format);
                break;
            }
        }
    }
    return d;
}

// ---- depth textures shaders write themselves ----

// Fire spirit's nod, begged once: spells may paint on farness hide (feature 81, two answers, first is for hides of one
// flat ground), and store in all four weaves such hide is painted in. Older living spirit spits at begging: no nod.
std::atomic<bool> g_spat{false};
bool straight_nod() {
    ID3D12Device* device = host_device();
    if (!device || g_spat.load(std::memory_order_relaxed)) return false;
    static const bool nod = [&] {
        constexpr auto PAINT_ON_FARNESS = D3D12_FEATURE(81);
        BOOL answers[2] = {FALSE, FALSE};
        const HRESULT begged = device->CheckFeatureSupport(PAINT_ON_FARNESS, answers, sizeof answers);
        bool stores = true;
        for (DXGI_FORMAT f : {DXGI_FORMAT_R16_UNORM, DXGI_FORMAT_R16_UINT, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32_UINT}) {
            D3D12_FEATURE_DATA_FORMAT_SUPPORT s{f};
            stores = stores && SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &s, sizeof s)) &&
                     (s.Support2 & D3D12_FORMAT_SUPPORT2_UAV_TYPED_STORE) != 0;
        }
        const bool can = SUCCEEDED(begged) && answers[0] != FALSE && stores;
        const bool on = can && core::step_on("H7");
        logf(Level::Info, RESOURCE_TARGET, "depth textures shaders write: {}",
             on ? "straight into them, no copies" : can ? "through a copy (switched off)" : "through a copy, the card or its driver has no other way");
        return on;
    }();
    return nod;
}

bool resource_straight(const ResourceDesc& desc) {
    constexpr uint32_t DEPTH_AND_UNORDERED = 6, DENY_SHADER_RESOURCE = 8, ONE_FLAT_GROUND[2] = {39, 53};
    if (desc.dimension == BUFFER || desc.sample_count > 1 ||
        (desc.flags & (DEPTH_AND_UNORDERED | DENY_SHADER_RESOURCE)) != DEPTH_AND_UNORDERED)
        return false;
    const uint32_t family = resource_family(resource_pc_format(desc.format));
    return (family == ONE_FLAT_GROUND[0] || family == ONE_FLAT_GROUND[1]) && straight_nod();
}

void resource_straight_spat(const ResourceDesc& desc, HRESULT why) {
    if (!g_spat.exchange(true, std::memory_order_relaxed))
        logf(Level::Warn, RESOURCE_TARGET,
             "depth textures shaders write: the card refused one it said it could, through a copy from now on error={} desc={}",
             core::error_text(why), resource_desc_text(desc));
}

// ---- placed textures' descriptions (words) ----

// `desc` (resource description words, of a texture of `mips` levels) with
// its levels from `first` on as the whole texture: width and height halved
// `first` times (at least 1), `first` fewer levels.
Words resource_placed_desc_from(const uint32_t* desc, uint32_t first, uint32_t mips) {
    ResourceDesc d = desc_of_words(desc);
    d.width = std::max(d.width >> std::min(first, 63u), uint64_t(1));
    d.height = std::max(d.height >> std::min(first, 31u), 1u);
    uint32_t levels = mips > first ? mips - first : 0;
    d.mip_levels = uint16_t(std::clamp(levels, 1u, uint32_t(UINT16_MAX)));
    return words_of_desc(d);
}

// The layout library's description of plane 0 of a texture with the
// resource description `desc` (words); false for a buffer or a description
// the layout library does not know (`placed_layout`).
bool resource_placed_layout_desc(const uint32_t* desc, vicious_tex_texture_desc_t& out) {
    ResourceDesc d = desc_of_words(desc);
    if (d.dimension == BUFFER) return false;
    return resource_texture_desc(d, out);
}

// The description `resource_placed_host_texture` makes the host texture of
// `desc` (words) with; none for a buffer's. The host texture's
// subresources and their footprints follow from it alone.
std::optional<D3D12_RESOURCE_DESC> resource_placed_host_desc(const uint32_t* desc) {
    ResourceDesc d = desc_of_words(desc);
    if (d.dimension == BUFFER) return std::nullopt;
    ResourceDesc h = resource_host_desc(d);
    D3D12_RESOURCE_DESC plain;
    std::memcpy(&plain, &h, sizeof plain);
    return plain;
}

// The bytes of title memory a texture with the resource description `desc`
// (as words) takes where the title placed it; none for a buffer and for a
// description without a size.
std::optional<uint64_t> resource_placed_bytes(const uint32_t* desc) {
    ResourceDesc d = desc_of_words(desc);
    if (d.dimension == BUFFER) return std::nullopt;
    auto f = resource_footprint(d);
    if (!f) return std::nullopt;
    return f->size;
}

// Normalizes a placed resource description for keying: words 1 and 13 are
// struct padding (after `dimension`, and at the end) where the title leaves
// uninitialized stack values, so two views of the same texture can differ
// only there.
Words resource_placed_desc_key(const uint32_t* desc) {
    Words key;
    std::memcpy(key.data(), desc, sizeof key);
    key[1] = 0;
    key[13] = 0;
    return key;
}

// The bytes of title memory the mips from `first` on of a texture with the
// resource description `desc` take where the title placed it. A title that
// streams textures describes every mip of them and has memory for the ones
// it streamed in, which a view of it shows: the title puts the next texture
// right behind a 1024x1024 one of which 128x128 is there. (Taken for as long
// as its description, such a texture lay over its neighbours: 109,638 views
// were taken for stale in 8 minutes and showed nothing from then on, and
// 700 KB were read for the 12 KB there.)
std::optional<uint64_t> resource_placed_bytes_from(const uint32_t* desc, uint32_t first) {
    ResourceDesc d = desc_of_words(desc);
    if (first == 0 || d.dimension == BUFFER) return resource_placed_bytes(desc);
    auto whole = resource_placed_bytes(desc);
    if (!whole) return std::nullopt;
    auto t = resource_texture_layout(d);
    if (!t || t->planes != 1) return whole;
    vicious_tex_view_t view{&t->layout[0],
                            {t->pattern[0].x, t->pattern[0].y, t->pattern[0].z},
                            {t->pattern[0].len[0], t->pattern[0].len[1], t->pattern[0].len[2]}};
    uint64_t bytes = vicious_tex_bytes_from(&view, first);
    uint64_t alignment = std::max(t->alignment, uint64_t(1));
    uint64_t rounded = (bytes + alignment - 1) / alignment * alignment;
    return std::min(rounded, *whole);
}

// The first mip a placed texture's view shows. Every view kind with levels
// has it in the same word (2D, 2D array, 3D, cube, cube array), and the
// title's rewrite after a mip swap (`desc_rewrite_texture_srv_mip_range`
// 0x144ECC510) writes it into each: a 2D array view also for a texture of
// one slice (its flag at +69 bit 7).
uint32_t resource_first_mip(const uint32_t* view, size_t len) {
    constexpr uint32_t TEXTURE_2D = 4, TEXTURE_2D_ARRAY = 5, TEXTURE_3D_VIEW = 8, TEXTURE_CUBE = 9,
                       TEXTURE_CUBE_ARRAY = 10;
    if (len < 5) return 0;
    switch (view[1]) {
        case TEXTURE_2D:
        case TEXTURE_2D_ARRAY:
        case TEXTURE_3D_VIEW:
        case TEXTURE_CUBE:
        case TEXTURE_CUBE_ARRAY: return std::min(view[4], 15u);
        default: return 0;
    }
}

// ---- memory ----

namespace {

std::atomic<AllocRoutine> title_alloc{nullptr};
std::atomic<FreeRoutine> title_free{nullptr};
std::once_flag allocator_set;

// Allocation attributes for resource memory: allocator id, page size
// (bits 14-15: 2 MiB pages from 2 MiB up, else 64 KiB), alignment as log2
// (bits 24-28) and memory type (bits 29-32: write-combined for GPU-only
// heaps, cacheable for the CPU-visible ones).
// shortcut: the console runtime's own choice of page size and memory type
// is not known; this is the plausible one.
uint64_t resource_attributes(AllocationInfo info, uint32_t heap_kind) {
    constexpr uint64_t GRAPHICS_ALLOCATOR = 128ull << 16;
    constexpr uint32_t DEFAULT_HEAP = 1;
    uint64_t pages = info.size >= (2ull << 20) ? 2 : 1;
    uint64_t memory = heap_kind == DEFAULT_HEAP ? 1 : 3;
    uint64_t alignment = uint64_t(std::countr_zero(std::max(info.alignment, uint64_t(1))));
    return GRAPHICS_ALLOCATOR | pages << 14 | alignment << 24 | memory << 29;
}

// The process heap's zeroed blocks, as the layer's allocator makes them
// (the system allocator: a block aligned past 16 bytes is made larger and
// keeps the block's own start just below the address handed out).
constexpr size_t MIN_ALIGN = 16;

uint8_t* zeroed_block(size_t size, size_t alignment) {
    HANDLE heap = GetProcessHeap();
    uint8_t* at;
    if (alignment <= MIN_ALIGN) {
        at = static_cast<uint8_t*>(HeapAlloc(heap, HEAP_ZERO_MEMORY, size));
    } else {
        if (size > SIZE_MAX - alignment) return nullptr;
        auto* block = static_cast<uint8_t*>(HeapAlloc(heap, HEAP_ZERO_MEMORY, size + alignment));
        if (!block) return nullptr;
        size_t offset = alignment - (uintptr_t(block) & (alignment - 1));
        at = block + offset;
        reinterpret_cast<uint8_t**>(at)[-1] = block;
    }
    return at;
}

void free_block(uint8_t* at, size_t alignment) {
    HANDLE heap = GetProcessHeap();
    if (alignment <= MIN_ALIGN)
        HeapFree(heap, 0, at);
    else
        HeapFree(heap, 0, reinterpret_cast<uint8_t**>(at)[-1]);
}

}  // namespace

// Committed resources get their memory from the title's general allocator,
// as on the console, where titles hook it to place graphics memory
// themselves (the title places its back buffers in a block of its own and
// checks they fill it). The runtime names it before the device exists.
void resource_use_allocator(AllocRoutine alloc, FreeRoutine free) {
    std::call_once(allocator_set, [&] {
        title_free.store(free);
        title_alloc.store(alloc);
    });
}

HRESULT Memory::for_resource(AllocationInfo info, uint32_t heap_kind, std::unique_ptr<Memory>& out) {
    AllocRoutine alloc = title_alloc.load();
    if (!alloc) return make(info, out);
    if (!power_of_two(info.alignment) || info.size > uint64_t(PTRDIFF_MAX) - (info.alignment - 1))
        return E_INVALIDARG;
    uint64_t attributes = resource_attributes(info, heap_kind);
    auto* ptr = static_cast<uint8_t*>(alloc(size_t(info.size), attributes));
    if (!ptr) return E_OUTOFMEMORY;
    std::memset(ptr, 0, size_t(info.size));
    std::unique_ptr<Memory> m(new Memory());
    m->ptr_ = ptr;
    m->size_ = size_t(info.size);
    m->alignment_ = size_t(info.alignment);
    m->attributes_ = attributes;
    out = std::move(m);
    return S_OK;
}

HRESULT Memory::zeroed(uint64_t size, uint64_t alignment, std::unique_ptr<Memory>& out) {
    return make(AllocationInfo{size, alignment}, out);
}

HRESULT Memory::make(AllocationInfo info, std::unique_ptr<Memory>& out) {
    if (info.size == 0 || !power_of_two(info.alignment) || info.size > uint64_t(PTRDIFF_MAX) - (info.alignment - 1))
        return E_INVALIDARG;
    uint8_t* ptr = zeroed_block(size_t(info.size), size_t(info.alignment));
    if (!ptr) return E_OUTOFMEMORY;
    // The big ones are named in the log: the memory line counts our own
    // allocations by size, and these are the title's memory given out of
    // ours (a heap it made through the device, a descriptor heap).
    if (info.size >= (32ull << 20))
        logf(Level::Debug, RESOURCE_TARGET,
             "memory for the title from our allocator (a heap or a descriptor heap) mb={} at={}", info.size >> 20,
             static_cast<const void*>(ptr));
    std::unique_ptr<Memory> m(new Memory());
    m->ptr_ = ptr;
    m->size_ = size_t(info.size);
    m->alignment_ = size_t(info.alignment);
    out = std::move(m);
    return S_OK;
}

Memory::~Memory() {
    FreeRoutine free = title_free.load();
    if (attributes_ && free)
        free(ptr_, *attributes_);
    else
        free_block(ptr_, alignment_);
}

// ---- heaps ----

namespace {

HRESULT heap_query(const void* self, const uint8_t* iid, const void** out) {
    return answer(HEAP, iid, is(iid, HEAP_IIDS) ? self : nullptr, out);
}

void heap_desc(const void* self, HeapDesc* out) {
    if (out) *out = static_cast<const Heap*>(self)->desc;
}

// IUnknown 3, object 4, device child 1, heap 1.
const Table<24>& heap_functions() {
    static const Table<24> table = [] {
        Table<24> t(HEAP, true);
        t.set(0, &heap_query);
        t.set(2, &resource_heap_release);
        t.set(8, &heap_desc);  // 0x40
        return t;
    }();
    return table;
}

}  // namespace

uint32_t resource_heap_release(const void* self) { return release_boxed<Heap>(self); }

HRESULT resource_create_heap(const Object*, const HeapDesc* desc_in, const uint8_t* iid, const void** out) {
    if (!desc_in) return E_INVALIDARG;
    HeapDesc desc = *desc_in;
    logf(Level::Debug, RESOURCE_TARGET, "heaps: the title makes one size={} kind={} flags={:#x}", desc.size,
         desc.properties.kind, desc.flags);
    if (desc.alignment != 0 && !power_of_two(desc.alignment)) return E_INVALIDARG;
    AllocationInfo info{desc.size, std::max(desc.alignment, KIB_64)};
    std::unique_ptr<Memory> memory;
    if (HRESULT hr = Memory::zeroed(info.size, info.alignment, memory); FAILED(hr)) return hr;
    auto* heap = new Heap{};
    heap->object.functions = heap_functions().slots;
    heap->desc = desc;
    heap->memory = std::move(memory);
    return hand_out(HEAP, heap, iid, HEAP_IIDS, out);
}

// The name a creation has in the logs.
std::string_view resource_creation_name(Creation c) {
    switch (c) {
        case Creation::Address: return "the title's object at an address";
        case Creation::Committed: return "committed";
        case Creation::Heap: return "placed in a heap";
        case Creation::PlacedView: return "made for placed views at an object's memory";
    }
    return "";
}

// The memory lines' counters (resource.h), here beside the rules so the
// rules' own test reaches them.
std::atomic<uint64_t> DEPTH_UNORDERED[4];
std::atomic<uint64_t> TWINS[4];
std::atomic<uint64_t> PLANE_DRAWS[2];
std::atomic<uint64_t> HOST_TEXTURES[2];
std::atomic<uint64_t> COPIES_MADE{0};

namespace {

std::atomic<uint64_t>* counter_of(uint32_t which, uint32_t slot) {
    switch (which) {
        case 0: return slot < 4 ? &DEPTH_UNORDERED[slot] : nullptr;
        case 1: return slot < 4 ? &TWINS[slot] : nullptr;
        case 2: return slot < 2 ? &PLANE_DRAWS[slot] : nullptr;
        case 3: return slot < 2 ? &HOST_TEXTURES[slot] : nullptr;
        case 4: return slot == 0 ? &COPIES_MADE : nullptr;
        default: return nullptr;
    }
}

}  // namespace

}  // namespace vicious::gpu::resource

using namespace vicious::gpu::resource;

// The C exports that need only the rules (formats, sizes, layouts and
// the counters).
extern "C" {

// The memory lines' counters (`which`: depth textures with unordered
// access, twins, depth planes, host textures, host copies made; `op`: load,
// swap, add, subtract). The value before.
uint64_t vicious_gpu_resource_counter(uint32_t which, uint32_t slot, uint32_t op, uint64_t n) {
    std::atomic<uint64_t>* c = counter_of(which, slot);
    if (!c) return 0;
    switch (op) {
        case 0: return c->load(std::memory_order_relaxed);
        case 1: return c->exchange(n, std::memory_order_relaxed);
        case 2: return c->fetch_add(n, std::memory_order_relaxed);
        case 3: return c->fetch_sub(n, std::memory_order_relaxed);
        default: return 0;
    }
}

}  // extern "C"

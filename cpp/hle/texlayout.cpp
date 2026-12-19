// xg_xs.dll: the console's texture layout library. Titles ask it which
// swizzle mode a texture should use, how large it is, where each mip and
// slice lies, and to copy linear data into tiled memory and back. Served
// from the texture layouts of cpp/formats (texture.cpp).
//
// The title imports XGCreateTextureComputer and XGSuggestSwizzleMode and
// calls these computer methods: Release (0x08), the layout (0x10), an
// element's offset (0x30), copies into (0x40) and out of (0x48) a
// subresource, and the 64 KiB tiling (0x50). The other slots log and fail.
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <string>

#include "bridge/formats.h"
#include "hle/common.h"
#include "hle/registry.h"

namespace vicious::hle {
namespace {

constexpr std::string_view kTarget = "xg";

constexpr int32_t S_OK_ = 0;
constexpr int32_t E_NOTIMPL_ = int32_t(0x80004001u);
constexpr int32_t E_FAIL_ = int32_t(0x80004005u);
constexpr int32_t E_INVALIDARG_ = int32_t(0x80070057u);

// D3D12_RESOURCE_DESC, whose layout field carries 0x100 | swizzle mode on
// the console (1 row major, 0 "pick one").
struct ResourceDesc {
    uint32_t dimension;
    uint64_t alignment;
    uint64_t width;
    uint32_t height;
    uint16_t depth_or_array;
    uint16_t mips;
    uint32_t format;
    uint32_t samples;
    uint32_t quality;
    uint32_t layout;
    uint32_t flags;
};
static_assert(sizeof(ResourceDesc) == 0x38);

std::string desc_text(const ResourceDesc& d) {
    return "ResourceDesc { dimension: " + std::to_string(d.dimension) + ", alignment: " + std::to_string(d.alignment) +
           ", width: " + std::to_string(d.width) + ", height: " + std::to_string(d.height) +
           ", depth_or_array: " + std::to_string(d.depth_or_array) + ", mips: " + std::to_string(d.mips) +
           ", format: " + std::to_string(d.format) + ", samples: " + std::to_string(d.samples) +
           ", quality: " + std::to_string(d.quality) + ", layout: " + std::to_string(d.layout) +
           ", flags: " + std::to_string(d.flags) + " }";
}

// A layout error as the log names it.
const char* error_name(int code) {
    switch (code) {
    case VICIOUS_TEX_UNSUPPORTED: return "Unsupported";
    case VICIOUS_TEX_TOO_SMALL: return "TooSmall";
    default: return "Invalid";
    }
}

constexpr uint32_t kSwizzled = 0x100;
constexpr uint32_t kRowMajor = 1;
constexpr uint32_t kAllowRenderTarget = 1;
constexpr uint32_t kAllowDepthStencil = 2;
constexpr uint32_t kTexture1d = 2;
constexpr uint32_t kTexture2d = 3;
constexpr uint32_t kTexture3d = 4;

// Swizzle modes by their hardware number (addrlib's ADDR_SW_* order).
constexpr uint32_t kLinear = 0, kSw256bS = 1, kSw256bD = 2, kSw4kbS = 5, kSw64kbZX = 24, kSw64kbRX = 27;

// The mode the console's library picks for a description: linear for 1D,
// the XOR render and depth modes for targets, else 4 KiB standard
// (.ttpf textures without a mode of their own use it).
//
// shortcut: the rule of the library's older optimal-mode function (any
// size, 2D, 3D and cubes alike); XGSuggestSwizzleMode itself is newer than
// every copy we could check. Revisit if streamed textures come out
// scrambled.
uint32_t suggested(const ResourceDesc& d) {
    if (d.dimension == kTexture1d) return kLinear;
    if (d.flags & kAllowDepthStencil) return kSw64kbZX;
    if (d.flags & kAllowRenderTarget) return kSw64kbRX;
    return kSw4kbS;
}

// (desc, flags, out layout); the title passes flags 0 and puts the result
// in the description's layout field.
int32_t WINAPI XGSuggestSwizzleMode(const ResourceDesc* desc, uint32_t, uint32_t* out) {
    if (!desc || !out) return E_INVALIDARG_;
    *out = kSwizzled | suggested(*desc);
    return S_OK_;
}

constexpr size_t kMips = 15;

struct Computer {
    const void* const* vtable;
    std::atomic<uint32_t> refs;
    ResourceDesc desc;
    uint32_t mips;
    vicious_tex_texture_t texture;

    uint32_t plane_count() const { return std::min<uint32_t>(texture.planes, 2); }
    const vicious_tex_layout_t& layout(uint32_t plane) const { return texture.layout[plane]; }
    uint32_t mip_count(uint32_t plane) const { return std::min<uint32_t>(texture.layout[plane].mip_count, VICIOUS_TEX_MAX_MIPS); }
    // The plane's layout as the walks take it.
    vicious_tex_view_t view(uint32_t plane) const {
        vicious_tex_view_t v{};
        v.layout = &texture.layout[plane];
        const vicious_tex_pattern_t& p = texture.pattern[plane];
        v.pattern[0] = p.x;
        v.pattern[1] = p.y;
        v.pattern[2] = p.z;
        v.pattern_len[0] = std::min<size_t>(p.len[0], VICIOUS_TEX_PATTERN_X);
        v.pattern_len[1] = std::min<size_t>(p.len[1], VICIOUS_TEX_PATTERN_Y);
        v.pattern_len[2] = std::min<size_t>(p.len[2], VICIOUS_TEX_PATTERN_Z);
        return v;
    }
};

extern const void* const kVtable[13];

// The texture of a description, or false (no layout, or more mips than the
// layout struct has room for).
bool make_texture(const ResourceDesc& d, vicious_tex_texture_t& out) {
    uint32_t dimension;
    switch (d.dimension) {
    case kTexture1d: dimension = VICIOUS_TEX_1D; break;
    case kTexture2d: dimension = VICIOUS_TEX_2D; break;
    case kTexture3d: dimension = VICIOUS_TEX_3D; break;
    default: return false;
    }
    uint32_t swizzle;
    if (d.layout == 0) swizzle = suggested(d);
    else if (d.layout == kRowMajor) swizzle = kLinear;
    else if ((d.layout & ~0xffu) == kSwizzled) swizzle = d.layout & 0xff;
    else return false;
    if (d.width > UINT32_MAX) return false;
    const vicious_tex_texture_desc_t td{dimension, uint32_t(d.width), d.height, d.depth_or_array, d.mips, d.format,
                                        std::max<uint32_t>(d.samples, 1), swizzle};
    std::memset(&out, 0, sizeof out);
    if (vicious_tex_texture_new(&td, &out) != VICIOUS_TEX_OK) return false;
    return std::min<uint32_t>(out.layout[0].mip_count, VICIOUS_TEX_MAX_MIPS) <= kMips;
}

int32_t WINAPI XGCreateTextureComputer(const ResourceDesc* desc, Computer** out) {
    if (!desc || !out) return E_INVALIDARG_;
    const ResourceDesc d = *desc;
    auto* c = new Computer{kVtable, {1}, d, 0, {}};
    if (!make_texture(d, c->texture)) {
        delete c;
        log(Level::Warn, kTarget, "texture computer: no layout for the description desc=" + desc_text(d));
        return E_INVALIDARG_;
    }
    if (enabled(Level::Trace, kTarget))
        log(Level::Trace, kTarget,
            "texture computer: made width=" + std::to_string(d.width) + " height=" + std::to_string(d.height) +
                " format=" + std::to_string(d.format) + " layout=" + hex(d.layout) +
                " size=" + std::to_string(c->texture.size));
    c->mips = c->mip_count(0);
    *out = c;
    return S_OK_;
}

// One mip in the layout the title reads (offsets 0x00, 0x08, 0x10 and 0x1c
// are read by the title; the rest follow the library's older public
// shape).
struct MipOut {
    uint64_t size, offset, slice_size;
    uint32_t pitch_texels, pitch_bytes, alignment;
    // Width, height in elements, depth or array size.
    uint32_t padded[3];
    uint32_t elements[2];
    uint32_t texels[2];
    uint32_t depth_or_array, samples, swizzle;
    uint64_t bank_rotation[2];
    uint32_t slice_depth, in_tail;
    // Where a tail mip starts in elements: x bits 0-10, y 11-21.
    uint32_t tail_position;
};

struct PlaneOut {
    // 1 data, 7 depth, 8 stencil (metadata planes are not made).
    uint32_t usage;
    uint64_t size, slice_size, offset, alignment;
    uint32_t element_bytes, standard_mips, tail_mips;
    MipOut mips[kMips];
};

struct LayoutOut {
    uint64_t size, alignment;
    uint32_t mips, planes;
    PlaneOut plane[4];
    uint32_t dimension;
};
static_assert(sizeof(MipOut) == 0x70 && sizeof(PlaneOut) == 0x6c8 && sizeof(LayoutOut) == 0x1b40);

// The mode a tail mip is reported in: the 256-byte one of its kind (3 for
// the render kind, which GFX10 lacks), the depth mode itself.
uint32_t tail_swizzle(uint32_t s) {
    switch (s) {
    case 2: case 6: case 10: case 18: case 22: case 26: return kSw256bD;
    case 23: case 27: return 3;
    case 24: return s;
    default: return kSw256bS;
    }
}

MipOut mip_out(const ResourceDesc& d, const vicious_tex_layout_t& l, size_t i) {
    const vicious_tex_mip_t& m = l.mips[i];
    const uint64_t bpe = l.desc.element_bytes;
    const uint32_t block = l.desc.block;
    const bool three_d = d.dimension == kTexture3d;
    const uint32_t array = std::max<uint32_t>(d.depth_or_array, 1);
    MipOut out{};
    out.pitch_texels = m.pitch * block;
    out.pitch_bytes = m.pitch * l.desc.element_bytes;
    out.padded[0] = m.pitch;
    out.padded[1] = m.rows;
    out.padded[2] = three_d ? m.depth_pitch : array;
    out.elements[0] = m.width;
    out.elements[1] = m.height;
    out.texels[0] = std::max<uint32_t>(uint32_t(d.width >> i), 1);
    out.texels[1] = std::max<uint32_t>(d.height >> i, 1);
    out.depth_or_array = three_d ? m.depth : array;
    out.samples = l.desc.samples;
    out.slice_depth = l.block[2];
    const uint64_t slice = uint64_t(m.pitch) * m.rows * bpe;
    const uint64_t depth = three_d ? m.depth_pitch : 1;
    if (!m.tail) {
        out.offset = m.offset;
        out.slice_size = slice * l.desc.samples;
        out.size = out.slice_size * depth;
        out.alignment = uint32_t(l.alignment);
        out.swizzle = l.desc.swizzle;
    } else {
        out.in_tail = 1;
        out.alignment = 256;
        out.swizzle = tail_swizzle(l.desc.swizzle);
        if (l.thick) {
            // A 3D tail mip is placed by position, not by offset.
            out.slice_size = l.alignment / l.block[2];
            out.tail_position = m.tail_x | m.tail_y << 11;
        } else {
            out.offset = m.tail_offset;
            out.slice_size = slice;
        }
        out.size = out.slice_size * depth;
    }
    return out;
}

uint32_t WINAPI add_ref(Computer* c) { return c->refs.fetch_add(1, std::memory_order_relaxed) + 1; }

uint32_t WINAPI release(Computer* c) {
    const uint32_t left = c->refs.fetch_sub(1, std::memory_order_acq_rel) - 1;
    if (left == 0) delete c;
    return left;
}

int32_t WINAPI layout(Computer* c, LayoutOut* out) {
    if (!out) return E_INVALIDARG_;
    std::memset(out, 0, sizeof *out);
    out->size = c->texture.size;
    out->alignment = c->texture.alignment;
    out->mips = c->mips;
    out->planes = c->plane_count();
    out->dimension = c->desc.dimension;
    // The library calls a depth plane "depth" only beside stencil or
    // without mips.
    const bool depth = (c->desc.flags & kAllowDepthStencil) && (c->plane_count() > 1 || c->mips == 1);
    for (uint32_t i = 0; i < c->plane_count(); ++i) {
        PlaneOut& plane = out->plane[i];
        const vicious_tex_layout_t& l = c->layout(i);
        plane.usage = c->texture.stencil[i] ? 8 : depth ? 7 : 1;
        plane.size = l.size;
        plane.slice_size = l.slice_size;
        plane.offset = c->texture.offset[i];
        plane.alignment = l.alignment;
        plane.element_bytes = l.desc.element_bytes;
        plane.standard_mips = l.first_tail_mip;
        plane.tail_mips = c->mips - l.first_tail_mip;
        const size_t n = std::min<size_t>(c->mip_count(i), kMips);
        for (size_t m = 0; m < n; ++m) plane.mips[m] = mip_out(c->desc, l, m);
    }
    return S_OK_;
}

// The plane's mip and array slice for a subresource index, and the tiled
// bytes and the linear bytes the copy touches.
struct CopyArgs {
    uint32_t mip, slice;
    size_t tiled, linear;
};

bool copy_args(const Computer* c, uint32_t plane, uint32_t subresource, uint32_t row, uint32_t depth, CopyArgs& a) {
    if (plane >= c->plane_count()) return false;
    const vicious_tex_layout_t& l = c->layout(plane);
    a.mip = subresource % c->mips;
    a.slice = subresource / c->mips;
    if (a.mip >= c->mip_count(plane)) return false;
    const vicious_tex_mip_t& m = l.mips[a.mip];
    const size_t bytes = size_t(m.width) * l.desc.element_bytes;
    const size_t depths = m.depth;
    a.linear = (depths - 1) * depth + (size_t(m.height) - 1) * row + bytes;
    a.tiled = size_t(c->texture.offset[plane] + l.size);
    return true;
}

int32_t result(int code) {
    if (code == VICIOUS_TEX_OK) return S_OK_;
    return code == VICIOUS_TEX_UNSUPPORTED ? E_NOTIMPL_ : E_INVALIDARG_;
}

// (tiled base, plane, subresource, linear, row pitch, depth pitch).
int32_t WINAPI copy_into(Computer* c, uint8_t* tiled, uint32_t plane, uint32_t subresource, const uint8_t* linear,
                         uint32_t row, uint32_t depth) {
    CopyArgs a;
    if (!copy_args(c, plane, subresource, row, depth, a)) return E_INVALIDARG_;
    if (!tiled || !linear) return E_INVALIDARG_;
    const size_t offset = size_t(c->texture.offset[plane]);
    const vicious_tex_view_t v = c->view(plane);
    const int r = vicious_tex_walk(&v, linear, a.linear, tiled + offset, a.tiled - offset, a.mip, a.slice, row, depth, 0);
    if (r != VICIOUS_TEX_OK)
        log(Level::Warn, kTarget,
            std::string("texture computer: copy into a texture failed r=Err(") + error_name(r) +
                ") desc=" + desc_text(c->desc) + " subresource=" + std::to_string(subresource));
    return result(r);
}

// (linear, plane, subresource, sample, tiled base, row pitch, depth pitch).
int32_t WINAPI copy_from(Computer* c, uint8_t* linear, uint32_t plane, uint32_t subresource, uint32_t,
                         const uint8_t* tiled, uint32_t row, uint32_t depth) {
    CopyArgs a;
    if (!copy_args(c, plane, subresource, row, depth, a)) return E_INVALIDARG_;
    if (!tiled || !linear) return E_INVALIDARG_;
    const size_t offset = size_t(c->texture.offset[plane]);
    const vicious_tex_view_t v = c->view(plane);
    const int r = vicious_tex_walk(&v, tiled + offset, a.tiled - offset, linear, a.linear, a.mip, a.slice, row, depth, 1);
    if (r != VICIOUS_TEX_OK)
        log(Level::Warn, kTarget,
            std::string("texture computer: copy out of a texture failed r=Err(") + error_name(r) +
                ") desc=" + desc_text(c->desc) + " subresource=" + std::to_string(subresource));
    return result(r);
}

struct PackedMips {
    uint8_t standard, packed;
    uint32_t tiles, start;
};

struct SubresourceTiling {
    uint32_t width;
    uint16_t height, depth;
    uint32_t start;
};

constexpr uint64_t kTile = 64 << 10;

// (total tiles, packed mips, tile shape in texels, in: room / out: count,
// first, subresource tilings), in 64 KiB tiles of plane 0, for 2D 64 KiB
// modes only (others fail, as on the console). The mip tail is the packed
// part, tile 0 of each slice; tilings list the standard mips of every slice
// in turn. With a tail the console's library lists two slices at most and
// zeroes all but the first; so do we (the title reads slice 0 only).
int32_t WINAPI tiling(Computer* c, uint32_t* tiles, PackedMips* packed, uint32_t (*shape)[3], uint32_t* count,
                      uint32_t first, SubresourceTiling* out) {
    const vicious_tex_layout_t& l = c->layout(0);
    if (l.alignment != kTile) return E_FAIL_;
    if (l.thick) return E_NOTIMPL_;
    const uint32_t standard = l.first_tail_mip;
    const bool tail = standard < c->mips;
    uint64_t tail_tiles = 0;
    if (standard == 0) tail_tiles = l.slice_size / kTile;
    else if (standard < c->mips) tail_tiles = l.mips[standard - 1].offset / kTile;
    const uint32_t block = l.desc.block;
    if (tiles) *tiles = uint32_t(l.size / kTile);
    if (packed) *packed = PackedMips{uint8_t(standard), uint8_t(c->mips - standard), uint32_t(tail_tiles), 0};
    if (shape) {
        (*shape)[0] = l.block[0] * block;
        (*shape)[1] = l.block[1] * block;
        (*shape)[2] = l.block[2];
    }
    if (count) {
        const uint32_t slices = tail ? std::min<uint32_t>(l.slices, 2) : l.slices;
        const uint32_t all = standard * slices;
        const uint32_t wanted = std::min(all > first ? all - first : 0, *count);
        for (uint32_t i = 0; i < wanted; ++i) {
            const uint32_t slice = (first + i) / standard, mip = (first + i) % standard;
            const vicious_tex_mip_t& m = l.mips[mip];
            out[i] = tail && slice > 0
                         ? SubresourceTiling{0, 0, 0, 0}
                         : SubresourceTiling{m.pitch / l.block[0], uint16_t(m.rows / l.block[1]), 1,
                                             uint32_t((uint64_t(slice) * l.slice_size + m.offset) / kTile)};
        }
        *count = wanted;
    }
    return S_OK_;
}

// Slot 0x30 (plane, mip, x, y, z or slice, sample, bit position): an
// element's byte offset from the texture's start. The title reads texels of
// a 128x4 4KB_S texture on the CPU through it (title+0x5151c90); an error
// returned as an offset made it read wild memory. 0 if outside.
uint64_t WINAPI element_offset(Computer* c, uint32_t plane, uint32_t mip, uint64_t x, uint32_t y, uint32_t z,
                               uint32_t, uint32_t* bit) {
    if (bit) *bit = 0;
    if (plane >= c->plane_count()) return 0;
    const uint32_t x32 = x > UINT32_MAX ? UINT32_MAX : uint32_t(x);
    const vicious_tex_view_t v = c->view(plane);
    uint64_t at = 0;
    const int r = vicious_tex_offset(&v, mip, x32, y, z, &at);
    if (r == VICIOUS_TEX_OK) return c->texture.offset[plane] + at;
    log(Level::Warn, kTarget,
        std::string("texture computer: texel outside its texture e=") + error_name(r) + " mip=" + std::to_string(mip) +
            " x=" + std::to_string(x32) + " y=" + std::to_string(y) + " z=" + std::to_string(z));
    return 0;
}

// Slots the title does not call: size, alignment, offsets, coordinates,
// view descriptor, tiled-resource query.
int32_t WINAPI unused(Computer* c) {
    log(Level::Warn, kTarget, "texture computer: method not implemented desc=" + desc_text(c->desc));
    return E_NOTIMPL_;
}

const void* const kVtable[13] = {
    reinterpret_cast<const void*>(add_ref),         // 0x00
    reinterpret_cast<const void*>(release),         // 0x08
    reinterpret_cast<const void*>(layout),          // 0x10
    reinterpret_cast<const void*>(unused),          // 0x18 size
    reinterpret_cast<const void*>(unused),          // 0x20 alignment
    reinterpret_cast<const void*>(unused),          // 0x28 mip offset
    reinterpret_cast<const void*>(element_offset),  // 0x30
    reinterpret_cast<const void*>(unused),          // 0x38 element coordinate
    reinterpret_cast<const void*>(copy_into),       // 0x40
    reinterpret_cast<const void*>(copy_from),       // 0x48
    reinterpret_cast<const void*>(tiling),          // 0x50
    reinterpret_cast<const void*>(unused),          // 0x58 view descriptor
    reinterpret_cast<const void*>(unused),          // 0x60 tiled resource?
};

}  // namespace

const Module& xg_module() {
    static const Module m{"xg",
                          {"xg_xs.dll"},
                          {exported("XGCreateTextureComputer", XGCreateTextureComputer),
                           exported("XGSuggestSwizzleMode", XGSuggestSwizzleMode)}};
    return m;
}

}  // namespace vicious::hle

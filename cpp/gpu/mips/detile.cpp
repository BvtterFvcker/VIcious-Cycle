// The detiling of a handle's read: the levels a change brings whose bytes
// lie whole in a transient buffer, detiled into upload memory as uploads
// into the change's texture.
#include "gpu/mips/table.h"

#include <algorithm>
#include <cstring>

#include "vicious_blake3_names.h"
#include "blake3.h"

namespace vicious::gpu::mips {

namespace {

uint64_t next_multiple(uint64_t value, uint64_t of) { return (value + of - 1) / of * of; }

// A hash of a piece detiled into upload memory at `data` (its footprint's
// offset from there): the bytes of its rows, not the rows' padding.
uint64_t piece_hash(const uint8_t* data, const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& f, uint32_t rows,
                    uint64_t row_bytes) {
    blake3_hasher h;
    blake3_hasher_init(&h);
    const size_t pitch = f.Footprint.RowPitch;
    for (size_t row = 0; row < size_t(f.Footprint.Depth) * rows; row++)
        blake3_hasher_update(&h, data + size_t(f.Offset) + row * pitch, size_t(row_bytes));
    uint8_t first[8];
    blake3_hasher_finalize(&h, first, sizeof first);
    uint64_t value = 0;
    std::memcpy(&value, first, sizeof value);
    return value;
}

// One level of one slice to detile: its subresource and its footprint in the
// upload memory.
struct Part {
    uint32_t level, slice, sub;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT f;
    uint32_t rows;
    uint64_t row_bytes;
};

// `layout` as one slice of a buffer that holds `len` bytes of the range's
// image: `relocate` puts the levels where they lie in it.
MipLayout one_slice(const MipLayout& layout, uint64_t len) {
    MipLayout r = layout;
    r.l.slices = 1;
    r.l.slice_size = len;
    r.l.size = len;
    return r;
}

// The levels of `parts`, all of one slice, at their offsets in the buffer,
// which holds the image from `offset` (the others stay as they were, never
// detiled from it). The detiling of a level by `r` reads the level's bytes
// where the full layout's would read them in the image.
void relocate(MipLayout& r, const MipLayout& layout, uint64_t offset, std::span<const Part> parts, uint32_t shift) {
    for (const Part& p : parts)
        r.l.mips[p.level - shift].offset = place(layout, p.level - shift, p.slice).first - offset;
}

}  // namespace

std::optional<MipLayout> placed_layout(const Words& key) {
    vicious_tex_texture_desc_t d{};
    if (!resource::resource_placed_layout_desc(key.data(), d)) return std::nullopt;
    auto t = std::make_shared<vicious_tex_texture_t>();
    if (vicious_tex_texture_new(&d, t.get()) != VICIOUS_TEX_OK || t->planes < 1) return std::nullopt;
    MipLayout out;
    out.l = t->layout[0];
    out.keep = std::move(t);
    return out;
}

// As the title shifts it (its rewrite of a texture view's mip range): the
// width and the height shifted right by `first`, `first` levels fewer.
std::optional<MipLayout> shifted_layout(const Words& key, uint32_t first) {
    Words k = key;
    const uint64_t width = ((uint64_t(k[5]) << 32) | uint64_t(k[4])) >> (first & 0x3F);
    k[4] = uint32_t(width);
    k[5] = uint32_t(width >> 32);
    k[6] >>= first & 0x1F;
    const uint16_t levels = uint16_t(uint16_t(k[7] >> 16) - uint16_t(first));
    k[7] = (k[7] & 0xFFFF) | (uint32_t(levels) << 16);
    return placed_layout(k);
}

std::pair<uint64_t, uint64_t> place(const MipLayout& layout, uint32_t level, uint32_t slice) {
    // (A level the layout does not have lies nowhere: never asked for, as
    // the callers stay under the description's levels.)
    if (level >= layout.levels()) return {UINT64_MAX, UINT64_MAX};
    const vicious_tex_layout_t& l = layout.l;
    const vicious_tex_mip_t& m = l.mips[level];
    const uint64_t start = uint64_t(slice) * l.slice_size + m.offset;
    const uint64_t extent =
        m.tail != 0 ? l.alignment : uint64_t(m.pitch) * uint64_t(m.rows) * uint64_t(l.desc.element_bytes);
    return {start, start + extent};
}

std::optional<uint32_t> subresource(const TexShape& shape, const MipTexture& hosted, uint32_t level, uint32_t slice) {
    const uint32_t base = shape.base, held = shape.held;
    if (level < std::max(held, base)) return std::nullopt;
    const D3D12_RESOURCE_DESC& d = hosted.hosted->desc;
    const uint32_t mips = std::max<uint32_t>(d.MipLevels, 1);
    const uint32_t slices =
        d.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D ? 1 : std::max<uint32_t>(d.DepthOrArraySize, 1);
    if (level - base < mips && slice < slices) return slice * mips + level - base;
    return std::nullopt;
}

std::optional<Footprint> footprint(const D3D12_RESOURCE_DESC& d, uint32_t sub) {
    ID3D12Device* device = resource::host_device();
    if (!device) return std::nullopt;
    Footprint out;
    UINT rows = 0;
    UINT64 row_bytes = 0, bytes = 0;
    device->GetCopyableFootprints(&d, sub, 1, 0, &out.f, &rows, &row_bytes, &bytes);
    if (bytes == UINT64_MAX || bytes == 0) return std::nullopt;
    out.rows = rows;
    out.row_bytes = row_bytes;
    out.bytes = bytes;
    return out;
}

// A buffer that holds the whole image is detiled by the layout as it is,
// whatever its kind (a volume's one level set, read whole). A buffer that
// holds a part of it is cut by the levels' places, for which the layout's
// slices must be the title's: one after the other, every level of a slice in
// it (not 3D, thick or several samples).
Detiled detile(const TexShape& shape, const MipTextureRef& hosted, std::pair<uint32_t, uint32_t> brings,
               uint64_t offset, const uint8_t* bytes, size_t len_bytes, bool cpu,
               const std::pair<MipLayout, uint32_t>* image, size_t count, bool hashes) {
    VICIOUS_GPU_ZONE("mips: detile a read");
    Detiled d;
    MipLayout own;
    if (!image) own = layout_of(shape);
    const MipLayout& layout = image ? image->first : own;
    const uint32_t shift = image ? image->second : 0;
    const vicious_tex_layout_t& l = layout.l;
    const bool three_d = l.desc.dimension == 2;
    const uint64_t len = len_bytes;
    const uint64_t end = offset + len;
    const bool whole = offset == 0 && len >= l.size;
    if (!whole && (l.thick != 0 || three_d || l.desc.samples != 1)) {
        d.misplaced = true;
        return d;
    }
    const uint32_t slices = three_d ? 1 : l.slices;
    std::vector<Piece> pieces;
    for (uint32_t level = std::max(brings.first, shift); level < std::min(brings.second, l.desc.mips + shift);
         level++) {
        for (uint32_t slice = 0; slice < slices; slice++) {
            if (whole) {
                pieces.emplace_back(level, slice);
                continue;
            }
            const auto [a, b] = place(layout, level - shift, slice);
            if (a >= offset && b <= end) {
                pieces.emplace_back(level, slice);
            } else if (a < end && b > offset) {
                d.misplaced = true;
            }
        }
    }
    if (pieces.empty()) {
        d.misplaced = true;
        return d;
    }
    // Each piece's footprint in the upload memory, from its start: one
    // question to the device for a level, the same for each of its slices
    // (the pieces go level by level).
    std::vector<Part> parts;
    parts.reserve(pieces.size());
    uint64_t total = 0;
    std::optional<Footprint> f;
    uint32_t f_of = UINT32_MAX;
    for (const auto& [level, slice] : pieces) {
        const auto sub = subresource(shape, *hosted, level, slice);
        if (!sub) {
            d.misplaced = true;
            continue;
        }
        if (level != f_of) {
            f = footprint(hosted->hosted->desc, *sub);
            f_of = level;
        }
        if (!f) {
            d.misplaced = true;
            continue;
        }
        total = next_multiple(total, PLACEMENT);
        f->f.Offset = total;
        total += f->bytes;
        parts.push_back(Part{level, slice, *sub, f->f, f->rows, f->row_bytes});
    }
    if (parts.empty()) return d;
    std::optional<resource::TexCut> cut = resource::texevents_upload_memory(total);
    if (!cut) {
        add(NO_UPLOAD, 1);
        return d;
    }
    uint8_t* data = cut->data;
    const uint64_t at = cut->offset;
    std::vector<std::pair<uint32_t, D3D12_PLACED_SUBRESOURCE_FOOTPRINT>> copies;
    copies.reserve(parts.size());
    // Slice by slice, each one's levels in their order.
    std::stable_sort(parts.begin(), parts.end(), [](const Part& a, const Part& b) { return a.slice < b.slice; });
    // (The title's slice in the layout as it is; the one slice of a relocated
    // one. Whole reads use the full layout as it is.)
    MipLayout relocated;
    if (!whole) relocated = one_slice(layout, len);
    const MipLayout& r = whole ? layout : relocated;
    std::vector<resource::TexturePart> detile_parts;
    for (size_t from = 0, to = 0; from < parts.size(); from = to) {
        const uint32_t slice = parts[from].slice;
        while (to < parts.size() && parts[to].slice == slice) to++;
        const std::span<const Part> these(parts.data() + from, to - from);
        if (!whole) relocate(relocated, layout, offset, these, shift);
        const uint32_t in_layout = whole ? slice : 0;
        detile_parts.clear();
        for (const Part& p : these) detile_parts.push_back(resource::TexturePart{p.level - shift, in_layout, p.f, p.rows});
        const vicious_tex_view_t v = r.view();
        if (!resource::texture_detile_into(&v, bytes, len_bytes, data, detile_parts.data(), detile_parts.size())) {
            add(NOT_DETILED, 1);
            continue;
        }
        for (const Part& p : these) {
            d.done.emplace_back(p.level, p.slice);
            // The upload memory holds the footprint, written by the detiling
            // just now.
            if (hashes) d.hashes.emplace_back(Piece{p.level, p.slice}, piece_hash(data, p.f, p.rows, p.row_bytes));
            add(count, uint64_t(p.f.Footprint.RowPitch) * uint64_t(p.rows) * uint64_t(p.f.Footprint.Depth));
            copies.emplace_back(p.sub, p.f).second.Offset += at;
        }
        // The title's CPU reads level 0: a plain image of it, tight rows.
        if (cpu && std::any_of(these.begin(), these.end(), [](const Part& p) { return p.level == 0; })) {
            const vicious_tex_mip_t& m = l.mips[0];
            const size_t row_bytes = size_t(m.width) * size_t(l.desc.element_bytes);
            std::vector<uint8_t> plain(row_bytes * size_t(m.height));
            const size_t slice_bytes = plain.size();
            if (vicious_tex_walk(&v, bytes, len_bytes, plain.data(), plain.size(), 0, in_layout, row_bytes, slice_bytes,
                                 1) == VICIOUS_TEX_OK)
                d.cpu.emplace_back(slice, std::move(plain));
        }
    }
    if (!copies.empty()) {
        QueuedOp op;
        op.kind = OpKind::Upload;
        op.into = hosted;
        op.buffer = std::move(cut->buffer);
        op.copies = std::move(copies);
        d.upload = std::move(op);
        d.base = reinterpret_cast<const uint8_t*>(uintptr_t(data) - uintptr_t(at));
    }
    return d;
}

std::optional<CpuImage> cpu_image_of(Record& r, const TexShape& shape) {
    const vicious_tex_layout_t& l = shape.layout.l();
    if (uint32_t(r.cpu_slices.size()) < l.slices) return std::nullopt;
    if (std::min<uint32_t>(l.mip_count, VICIOUS_TEX_MAX_MIPS) == 0) return std::nullopt;
    const vicious_tex_mip_t& m = l.mips[0];
    const auto slices = std::exchange(r.cpu_slices, {});
    auto bytes = std::make_shared<std::vector<uint8_t>>();
    for (const auto& [_, v] : slices) bytes->insert(bytes->end(), v.begin(), v.end());
    CpuImage image;
    image.bytes = std::move(bytes);
    image.width = l.desc.width;
    image.height = l.desc.height;
    image.depth = l.slices;
    image.row_bytes = m.width * l.desc.element_bytes;
    image.rows = m.height;
    return image;
}

}  // namespace vicious::gpu::mips

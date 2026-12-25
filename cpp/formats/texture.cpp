// Texture layouts of the console GPU (RDNA2, GFX10.3): a texture's size and
// alignment, where each mip and array slice starts, the address of each
// element, and copies between tiled memory and linear rows.
//
// Units: an element is a texel, or a 4x4 block of a block-compressed
// format. Mips of one array slice (or one depth slab of a thick 3D texture)
// are stored together, smallest first: the mip tail (the small mips sharing
// one block) at offset 0, mip 0 last.
//
// The algorithm follows AMD's address library (addrlib), as shipped in Mesa
// under src/amd/addrlib: block dimensions, mip placement and mip tails from
// gfx10addrlib.cpp and addrlib2.cpp (ComputeSurfaceInfoMacroTiled,
// ComputeThinBlockDimension, GetMipTailDim, GetMaxNumMipsInTail,
// HwlComputeSurfaceInfoLinear, ComputeSurfaceAddrFromCoordMacroTiled), and
// the 256-byte micro tile patterns in kMicro from gfx10SwizzlePattern.h (the
// RB+ tables, as on RDNA2). addrlib carries this notice:
//
// Copyright (C) 2007-2026 Advanced Micro Devices, Inc. All rights reserved.
// SPDX-License-Identifier: MIT
//
// Permission is hereby granted, free of charge, to any person obtaining a
// copy of this software and associated documentation files (the
// "Software"), to deal in the Software without restriction, including
// without limitation the rights to use, copy, modify, merge, publish,
// distribute, sublicense, and/or sell copies of the Software, and to permit
// persons to whom the Software is furnished to do so, subject to the
// following conditions: the above copyright notice and this permission
// notice shall be included in all copies or substantial portions of the
// Software. THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
// EXPRESS OR IMPLIED.
#include "bridge/formats.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cstdlib>
#include <cstring>
#include <span>
#include <thread>
#include <vector>

namespace {

constexpr uint32_t kMaxMips = 16;
// The largest width, height and depth (or array size) accepted, in texels.
// GFX10's image descriptors hold at most 16384 texels per side, so no
// texture the GPU can use is refused; the bound also keeps every size below
// within u64 (and its u32 steps).
constexpr uint32_t kMaxExtent = 1u << 14;

// 256-byte micro tile dimensions by log2 element size, 2D and 3D.
constexpr uint32_t kBlock256_2d[5][2] = {{16, 16}, {16, 8}, {8, 8}, {8, 4}, {4, 4}};
constexpr uint32_t kBlock256_3d[5][3] = {{8, 4, 8}, {4, 4, 8}, {4, 4, 4}, {4, 2, 4}, {2, 2, 4}};
constexpr uint32_t kBlock1k_3d[5][3] = {{16, 8, 8}, {8, 8, 8}, {8, 8, 4}, {8, 4, 4}, {4, 4, 4}};

// Micro tile (256 bytes) patterns by log2 of the element size: for each
// address bit, the element coordinate bit it takes ("x0", "y1", "z0"...),
// "--" for the bits inside an element. Thin S, thin D, thick S (also the D
// 3D modes). From addrlib's GFX10_SW_256_S_RBPLUS, GFX10_SW_256_D_RBPLUS and
// GFX10_SW_4K_S3_RBPLUS; the larger blocks add bits Y, X (thin) or Y, X, Z
// (thick) in turn.
constexpr const char* kMicro[3][5] = {
    {"x0x1x2x3y0y1y2y3", "--x0x1x2y0y1y2x3", "----x0x1y0y1y2x2", "------x0y0y1x1x2", "--------y0y1x0x1"},
    {"x0x1x2y1y0y2x3y3", "--x0x1x2y0y1y2x3", "----x0x1y0y1x2y2", "------x0y0x1x2y1", "--------x0y0x1y1"},
    {"x0x1z0y0z1y1x2z2", "--x0z0y0z1y1x1z2", "----x0y0z0y1x1z1", "------x0z0y0x1z1", "--------z0y0x0z1"},
};

// log2 of a swizzle mode's block bytes (0 linear); -1 for modes GFX10 lacks.
int block_log2(uint32_t s) {
    switch (s) {
        case 0: return 0;
        case 1: case 2: return 8;
        case 5: case 6: case 21: case 22: case 23: return 12;
        case 9: case 10: case 17: case 18: case 24: case 25: case 26: case 27: return 16;
        default: return -1;
    }
}
bool standard(uint32_t s) { return s == 1 || s == 5 || s == 9 || s == 17 || s == 21 || s == 25; }
bool display(uint32_t s) { return s == 2 || s == 6 || s == 10 || s == 18 || s == 22 || s == 26; }
bool z_order(uint32_t s) { return s == 24; }
// Pipe and bank XOR modes (_T, _X): their addresses need the GPU's pipe configuration.
bool xor_mode(uint32_t s) { return s >= 16; }

bool pow2(uint32_t v) { return v != 0 && (v & (v - 1)) == 0; }
uint32_t div_ceil(uint32_t a, uint32_t b) { return a / b + (a % b != 0); }
uint32_t round_up(uint32_t a, uint32_t b) { return div_ceil(a, b) * b; }
uint64_t round_up64(uint64_t a, uint64_t b) { return (a / b + (a % b != 0)) * b; }

// Elements along one side of mip `mip`, as data and copies see it: texels
// halve rounding down (to at least 1), then round up to whole elements.
uint32_t dim(uint32_t texels, uint32_t mip, uint32_t block) { return div_ceil(std::max(texels >> mip, 1u), block); }

// Elements along one side of mip `mip` for placement (padding, tail,
// offsets): addrlib halves mip 0's elements rounding up, which can be one
// more than dim() for odd sizes.
uint32_t padded_dim(uint32_t texels, uint32_t mip, uint32_t block) {
    return div_ceil(div_ceil(std::max(texels, 1u), block), 1u << mip);
}

// For each axis, the address bit each coordinate bit lands on.
void pattern_bits(int kind, uint32_t element_log2, uint32_t block_log2, std::vector<uint32_t> axes[3]) {
    const char* micro = kMicro[kind][element_log2];
    for (uint32_t bit = 0; bit < 8; ++bit) {
        const char a = micro[2 * bit], i = micro[2 * bit + 1];
        const int axis = a == 'x' ? 0 : a == 'y' ? 1 : a == 'z' ? 2 : -1;
        if (axis < 0) continue;
        const size_t index = size_t(i - '0');
        if (axes[axis].size() <= index) axes[axis].resize(index + 1, 0);
        axes[axis][index] = bit;
    }
    static constexpr int kThin[] = {1, 0}, kThick[] = {1, 0, 2};
    const int* order = kind == 2 ? kThick : kThin;
    const size_t n = kind == 2 ? 3 : 2;
    for (uint32_t bit = 8, k = 0; bit < block_log2; ++bit, ++k) axes[order[k % n]].push_back(bit);
}

// Byte offsets inside a block for coordinates 0..2^bits of one axis.
uint32_t spread(const std::vector<uint32_t>& bits, uint32_t* out, size_t room) {
    const uint32_t count = 1u << bits.size();
    if (count > room) return 0;
    for (uint32_t c = 0; c < count; ++c) {
        uint32_t v = 0;
        for (size_t i = 0; i < bits.size(); ++i) v += ((c >> i) & 1) << bits[i];
        out[c] = v;
    }
    return count;
}

vicious_tex_mip_t mip_of(uint32_t w, uint32_t h, uint32_t d, uint32_t pitch, uint32_t rows, uint32_t depth_pitch) {
    vicious_tex_mip_t m{};
    m.width = w;
    m.height = h;
    m.depth = d;
    m.pitch = pitch;
    m.rows = rows;
    m.depth_pitch = depth_pitch;
    return m;
}

// HwlComputeSurfaceInfoLinear: rows aligned to 256 bytes, mips packed
// smallest first, a 3D texture's depth slices each hold the chain.
void linear(const vicious_tex_desc_t& d, vicious_tex_layout_t& l) {
    const uint64_t bpe = d.element_bytes;
    const uint32_t align = 256 / d.element_bytes;
    const bool three_d = d.dimension == VICIOUS_TEX_3D;
    uint64_t offset = 0;
    for (uint32_t i = d.mips; i-- > 0;) {
        const uint32_t h = padded_dim(d.height, i, d.block);
        const uint32_t pitch = round_up(padded_dim(d.width, i, d.block), align);
        vicious_tex_mip_t m = mip_of(dim(d.width, i, d.block), dim(d.height, i, d.block),
                                     three_d ? dim(d.depth, i, 1) : 1, pitch, h, three_d ? d.depth : 1);
        m.offset = offset;
        l.mips[i] = m;
        offset += uint64_t(pitch) * h * bpe;
    }
    l.mip_count = d.mips;
    l.block[0] = align;
    l.block[1] = l.block[2] = 1;
    l.thick = 0;
    l.slices = d.depth;
    l.slice_size = offset;
    l.size = offset * d.depth;
    l.alignment = 256;
    l.first_tail_mip = d.mips;
}

void tiled(const vicious_tex_desc_t& d, uint32_t block_log2, vicious_tex_layout_t& l, vicious_tex_pattern_t& pattern) {
    const uint32_t element_log2 = uint32_t(std::countr_zero(d.element_bytes));
    const uint64_t bpe = d.element_bytes;
    const uint64_t block_bytes = uint64_t(1) << block_log2;
    const bool three_d = d.dimension == VICIOUS_TEX_3D;
    const bool thick = three_d && (standard(d.swizzle) || display(d.swizzle));
    uint32_t block[3];
    if (thick) {
        // ComputeThickBlockDimension
        const uint32_t amp = (block_log2 - 10) / 3, rest = (block_log2 - 10) % 3;
        const uint32_t* b = kBlock1k_3d[element_log2];
        block[0] = b[0] << amp;
        block[1] = b[1] << (amp + rest / 2);
        block[2] = b[2] << (amp + (rest != 0));
    } else {
        // ComputeThinBlockDimension
        const uint32_t samples_log2 = uint32_t(std::countr_zero(d.samples));
        const uint32_t elements_log2 = block_log2 - element_log2 - samples_log2;
        const bool wide = (samples_log2 & 1) == 0;
        const uint32_t w = (elements_log2 + wide) / 2;
        block[0] = 1u << w;
        block[1] = 1u << (elements_log2 - w);
        block[2] = 1;
    }
    const uint32_t slices = round_up(d.depth, block[2]);
    // Mip depths placed by a thick layout (thin ones store depth as slices).
    auto mip_depth = [&](uint32_t i) { return thick ? padded_dim(d.depth, i, 1) : 1u; };
    auto depth_of = [&](uint32_t i) { return three_d ? dim(d.depth, i, 1) : 1u; };
    auto width = [&](uint32_t i) { return dim(d.width, i, d.block); };
    auto height = [&](uint32_t i) { return dim(d.height, i, d.block); };
    uint32_t first_tail_mip = d.mips;
    uint64_t slice_size = 0;
    uint32_t count = 0;
    if (d.mips == 1) {
        vicious_tex_mip_t m = mip_of(width(0), height(0), depth_of(0), round_up(width(0), block[0]),
                                     round_up(height(0), block[1]), three_d ? slices : 1);
        l.mips[count++] = m;
        slice_size = uint64_t(m.pitch) * m.rows * bpe * d.samples;
    } else {
        // GetMipTailDim: the largest mip the tail takes.
        uint32_t tail_max[3] = {block[0], block[1], block[2]};
        if (thick) {
            switch (block_log2 % 3) {
                case 0: tail_max[1] >>= 1; break;
                case 1: tail_max[0] >>= 1; break;
            }
        } else {
            tail_max[0] >>= 1;
        }
        // GetMaxNumMipsInTail; 256-byte blocks have no tail (ComputeSurfaceInfoMicroTiled).
        const uint32_t effective = thick ? block_log2 - (block_log2 - 8) / 3 : block_log2;
        const uint32_t max_in_tail = effective == 8 ? 0 : effective <= 11 ? 1 + (1u << (effective - 9)) : effective - 4;
        // dsMipmapHtileFix: 8- and 16-bit depth enter the tail as 32-bit.
        uint32_t fixed[2] = {tail_max[0], tail_max[1]};
        if (z_order(d.swizzle) && element_log2 <= 1) {
            const uint32_t* b = kBlock256_2d[element_log2];
            fixed[0] /= b[0] / kBlock256_2d[2][0];
            fixed[1] /= b[1] / kBlock256_2d[2][1];
        }
        uint64_t sizes[kMaxMips] = {};
        for (uint32_t i = 0; i < d.mips; ++i) {
            const uint32_t w = padded_dim(d.width, i, d.block), h = padded_dim(d.height, i, d.block);
            if (w <= fixed[0] && h <= fixed[1] && d.mips - i <= max_in_tail) {
                first_tail_mip = i;
                slice_size += block_bytes / block[2];
                break;
            }
            const uint32_t pitch = round_up(w, block[0]), rows = round_up(h, block[1]);
            const uint32_t depth = round_up(mip_depth(i), block[2]);
            const uint64_t one = uint64_t(pitch) * rows * bpe;
            slice_size += one;
            sizes[i] = one * block[2];
            l.mips[count++] = mip_of(width(i), height(i), depth_of(i), pitch, rows, three_d ? depth : 1);
        }
        // Standard mips from the smallest up, after the tail block.
        uint64_t offset = first_tail_mip < d.mips ? block_bytes : 0;
        for (uint32_t i = first_tail_mip; i-- > 0;) {
            l.mips[i].offset = offset;
            offset += sizes[i];
        }
        uint32_t micro[2];
        if (thick) {
            micro[0] = kBlock256_3d[element_log2][0];
            micro[1] = kBlock256_3d[element_log2][1];
        } else {
            micro[0] = kBlock256_2d[element_log2][0];
            micro[1] = kBlock256_2d[element_log2][1];
        }
        uint32_t pitch = tail_max[0], rows = tail_max[1];
        for (uint32_t i = first_tail_mip; i < d.mips; ++i) {
            const uint32_t m = max_in_tail - 1 - (i - first_tail_mip);
            const uint32_t offset_in = m > 6 ? 16u << m : m << 8;
            // Address bits 8.. of the offset, odd ones x, even ones y.
            auto bits = [&](uint32_t from) {
                uint32_t v = 0;
                for (uint32_t b = 0; b < 6; ++b) v += ((offset_in >> (from + 2 * b)) & 1) << b;
                return v;
            };
            uint32_t x = bits(9), y = bits(8);
            vicious_tex_mip_t mm = mip_of(width(i), height(i), depth_of(i), pitch, rows,
                                          thick ? round_up(mip_depth(i), kBlock256_3d[element_log2][2]) : 1);
            mm.tail = 1;
            mm.tail_offset = offset_in;
            mm.tail_x = x * micro[0];
            mm.tail_y = y * micro[1];
            l.mips[count++] = mm;
            pitch = std::max(pitch >> 1, micro[0]);
            rows = std::max(rows >> 1, micro[1]);
        }
    }
    // Thick layouts store each depth slab's chain together.
    const uint64_t slab = thick ? block[2] : 1;
    slice_size *= slab;
    l.mip_count = count;
    l.block[0] = block[0];
    l.block[1] = block[1];
    l.block[2] = block[2];
    l.thick = thick;
    l.slices = slices / block[2];
    l.slice_size = slice_size;
    l.size = slice_size * l.slices;
    l.alignment = block_bytes;
    l.first_tail_mip = first_tail_mip;
    pattern.len[0] = pattern.len[1] = pattern.len[2] = 0;
    if (!xor_mode(d.swizzle) && d.samples == 1) {
        const int kind = thick ? 2 : display(d.swizzle) ? 1 : 0;
        std::vector<uint32_t> axes[3];
        pattern_bits(kind, element_log2, block_log2, axes);
        pattern.len[0] = spread(axes[0], pattern.x, VICIOUS_TEX_PATTERN_X);
        pattern.len[1] = spread(axes[1], pattern.y, VICIOUS_TEX_PATTERN_Y);
        pattern.len[2] = spread(axes[2], pattern.z, VICIOUS_TEX_PATTERN_Z);
    }
}

// ---- addressing ------------------------------------------------------------------------

bool addressable(const vicious_tex_view_t& v) { return v.layout->desc.swizzle == 0 || v.pattern_len[0] != 0; }

// The slice and the depth inside it for `z` (an array slice or a 3D depth slice).
void split(const vicious_tex_layout_t& l, uint32_t z, uint32_t& slice, uint32_t& inner) {
    if (l.thick) {
        slice = z / l.block[2];
        inner = z % l.block[2];
    } else {
        slice = z;
        inner = 0;
    }
}

// The part of an address that depends on the row (and depth in a thick block).
uint64_t row(const vicious_tex_view_t& v, const vicious_tex_mip_t& m, uint32_t y, uint32_t z) {
    const vicious_tex_layout_t& l = *v.layout;
    // (A tiled block's sides are powers of two.)
    const uint32_t bw = l.block[0], bh = l.block[1];
    const int log2 = std::countr_zero(l.alignment);
    // In the tail the pattern of the shifted position gives the mip's offset inside the tail block.
    y += m.tail ? m.tail_y : 0;
    const uint64_t blocks = uint64_t(y >> std::countr_zero(bh)) * (m.pitch >> std::countr_zero(bw));
    return (blocks << log2) + (v.pattern[1][y & (bh - 1)] | v.pattern[2][z]);
}

// The part of an address that depends on the column.
uint64_t column(const vicious_tex_view_t& v, const vicious_tex_mip_t& m, uint32_t x) {
    const vicious_tex_layout_t& l = *v.layout;
    const uint32_t bw = l.block[0];
    x += m.tail ? m.tail_x : 0;
    return (uint64_t(x >> std::countr_zero(bw)) << std::countr_zero(l.alignment)) + v.pattern[0][x & (bw - 1)];
}

}  // namespace

extern "C" int vicious_tex_layout_new(const vicious_tex_desc_t* desc, vicious_tex_layout_t* out,
                                      vicious_tex_pattern_t* pattern) {
    const vicious_tex_desc_t d = *desc;
    *out = {};
    pattern->len[0] = pattern->len[1] = pattern->len[2] = 0;
    const int log2 = block_log2(d.swizzle);
    if (log2 < 0) return VICIOUS_TEX_INVALID;
    auto in = [](uint32_t v, uint32_t lo, uint32_t hi) { return v >= lo && v <= hi; };
    const uint32_t s = d.swizzle;
    const bool valid = in(d.width, 1, kMaxExtent) && in(d.height, 1, kMaxExtent) && in(d.depth, 1, kMaxExtent) &&
                       in(d.mips, 1, kMaxMips) && pow2(d.element_bytes) && d.element_bytes <= 16 &&
                       (d.block == 1 || d.block == 4) && pow2(d.samples) && d.samples <= 8 &&
                       (d.samples == 1 || (d.dimension == VICIOUS_TEX_2D && d.mips == 1)) &&
                       (d.dimension != VICIOUS_TEX_1D || d.height == 1) &&
                       (d.dimension != VICIOUS_TEX_3D || s == 0 || s == 5 || s == 9 || s == 17 || s == 21 ||
                        (s >= 24 && s <= 27));
    if (!valid) return VICIOUS_TEX_INVALID;
    out->desc = d;
    if (log2 == 0) {
        linear(d, *out);
    } else {
        tiled(d, uint32_t(log2), *out, *pattern);
    }
    return VICIOUS_TEX_OK;
}

extern "C" int vicious_tex_offset(const vicious_tex_view_t* v, uint32_t mip, uint32_t x, uint32_t y, uint32_t z,
                                  uint64_t* out) {
    const vicious_tex_layout_t& l = *v->layout;
    if (mip >= l.mip_count) return VICIOUS_TEX_INVALID;
    const vicious_tex_mip_t& m = l.mips[mip];
    const uint32_t depth = l.desc.dimension == VICIOUS_TEX_3D ? m.depth : l.slices;
    const bool inside = x < m.width && y < m.height && z < depth;
    if (!inside) return VICIOUS_TEX_INVALID;
    if (!addressable(*v)) return VICIOUS_TEX_UNSUPPORTED;
    uint32_t slice, inner;
    split(l, z, slice, inner);
    const uint64_t base = uint64_t(slice) * l.slice_size + m.offset;
    if (l.desc.swizzle == 0) {
        const uint64_t r = uint64_t(y) * m.pitch + x;
        *out = base + r * l.desc.element_bytes;
    } else {
        *out = base + row(*v, m, y, inner) + column(*v, m, x);
    }
    return VICIOUS_TEX_OK;
}

// The bytes from the texture's start that mip `first` and the smaller ones
// take: the smaller a mip, the nearer the start it lies, so a title that
// streams textures has memory for the smaller mips only and another texture
// right behind them. All of the layout where slices follow each other.
extern "C" uint64_t vicious_tex_bytes_from(const vicious_tex_view_t* v, uint32_t first) {
    const vicious_tex_layout_t& l = *v->layout;
    const bool whole = first == 0 || l.slices != 1 || l.thick || l.desc.dimension == VICIOUS_TEX_3D ||
                       l.desc.samples != 1 || first >= l.desc.mips;
    if (whole) return l.size;
    bool any = false;
    uint64_t most = 0;
    for (uint32_t i = first; i < l.mip_count; ++i) {
        const vicious_tex_mip_t& m = l.mips[i];
        const uint64_t end = m.tail ? l.alignment : m.offset + uint64_t(m.pitch) * m.rows * l.desc.element_bytes;
        most = any ? std::max(most, end) : end;
        any = true;
    }
    return std::min(any ? most : l.size, l.size);
}

namespace {

struct Run {
    size_t tiled, linear, len;
};

// VICIOUS_DETILE_THREADS (on unless `0`): a mip of DETILE_SPLIT_BYTES or
// more is detiled by several threads, each with its own band of the linear
// rows (whole tile rows, in order): up to four threads, or the number set
// (1-8). The streaming threads that detile share one allowance of helpers
// (DETILE_HELPERS_BUSY): a detile gets the helpers free when it starts, and
// runs alone on its own thread when there are none. Tiling stays on one
// thread. The GPU side says it once (vicious_tex_detile_threads).
constexpr size_t DETILE_SPLIT_BYTES = size_t(16) << 20;
std::atomic<uint32_t> DETILE_HELPERS_BUSY{0};

uint32_t detile_threads() {
    static const uint32_t threads = [] {
        char* value = nullptr;
        size_t len = 0;
        uint32_t n = 0;
        bool set = false;
        if (_dupenv_s(&value, &len, "VICIOUS_DETILE_THREADS") == 0 && value) {
            set = value[0] != '\0';
            for (const char* c = value; *c >= '0' && *c <= '9' && n < 100; ++c) n = n * 10 + uint32_t(*c - '0');
            std::free(value);
        }
        if (set && n == 0) return 1u;  // `0`: on the calling thread
        if (set) return std::clamp(n, 1u, 8u);
        return std::clamp(std::thread::hardware_concurrency(), 1u, 4u);
    }();
    return threads;
}

// Helpers taken from the shared allowance, as many as are free up to `want`.
uint32_t take_helpers(uint32_t want) {
    const uint32_t limit = detile_threads() - 1;
    uint32_t busy = DETILE_HELPERS_BUSY.load(std::memory_order_relaxed), got = 0;
    do {
        got = std::min(want, busy < limit ? limit - busy : 0u);
        if (got == 0) return 0;
    } while (!DETILE_HELPERS_BUSY.compare_exchange_weak(busy, busy + got, std::memory_order_acq_rel,
                                                         std::memory_order_relaxed));
    return got;
}

template <size_t N>
void copy_runs(const uint8_t* src, uint8_t* dst, const Run* runs, size_t count, size_t tiled_row, size_t linear_row,
               bool detile) {
    for (size_t i = 0; i < count; ++i) {
        const Run& r = runs[i];
        const size_t len = N ? N : r.len;
        if (detile) {
            std::memcpy(dst + linear_row + r.linear, src + tiled_row + r.tiled, len);
        } else {
            std::memcpy(dst + tiled_row + r.tiled, src + linear_row + r.linear, len);
        }
    }
}

// Four rows whose runs of 16 bytes lie one behind another in the tiled bytes,
// as in the console's standard pattern: together one line of memory, which is
// read once here and not once a row. (Two rows at a time, as the display
// pattern would allow, measured slower than one.)
void copy_four_rows(const uint8_t* src, uint8_t* dst, const Run* runs, size_t count, size_t tiled_row, size_t linear_row,
                 size_t row_pitch, bool detile) {
    for (size_t i = 0; i < count; ++i) {
        const Run& r = runs[i];
        const size_t t = tiled_row + r.tiled, l = linear_row + r.linear;
        if (detile) {
            for (size_t k = 0; k < 4; ++k) std::memcpy(dst + l + k * row_pitch, src + t + k * 16, 16);
        } else {
            for (size_t k = 0; k < 4; ++k) std::memcpy(dst + t + k * 16, src + l + k * row_pitch, 16);
        }
    }
}

}  // namespace

// The threads one large detile runs on (1: the calling thread alone).
extern "C" uint32_t vicious_tex_detile_threads(void) { return detile_threads(); }

extern "C" int vicious_tex_walk(const vicious_tex_view_t* v, const uint8_t* src, size_t src_len, uint8_t* dst,
                                size_t dst_len, uint32_t mip, uint32_t slice, size_t row_pitch, size_t depth_pitch,
                                int detile) {
    const vicious_tex_layout_t& l = *v->layout;
    if (mip >= l.mip_count) return VICIOUS_TEX_INVALID;
    const vicious_tex_mip_t& m = l.mips[mip];
    const uint32_t depth = m.depth;
    uint32_t first = slice;
    if (l.desc.dimension == VICIOUS_TEX_3D) {
        if (slice != 0) return VICIOUS_TEX_INVALID;
        first = 0;
    }
    if (first >= l.slices) return VICIOUS_TEX_INVALID;
    if (!addressable(*v)) return VICIOUS_TEX_UNSUPPORTED;
    const size_t n = l.desc.element_bytes;
    const size_t bytes = size_t(m.width) * n;
    // (depth - 1) * depth_pitch + (height - 1) * row_pitch + bytes, checked.
    auto mul = [](size_t a, size_t b, size_t& out) {
        if (a != 0 && b > SIZE_MAX / a) return false;
        out = a * b;
        return true;
    };
    auto add = [](size_t a, size_t b, size_t& out) {
        if (a > SIZE_MAX - b) return false;
        out = a + b;
        return true;
    };
    size_t depth_offset, row_offset, need;
    if (!mul(size_t(depth - 1), depth_pitch, depth_offset) || !mul(size_t(m.height - 1), row_pitch, row_offset) ||
        !add(depth_offset, row_offset, need) || !add(need, bytes, need)) {
        return VICIOUS_TEX_TOO_SMALL;
    }
    const size_t tiled_len = detile ? src_len : dst_len, linear_len = detile ? dst_len : src_len;
    if (tiled_len < size_t(vicious_tex_bytes_from(v, mip)) || linear_len < need || row_pitch < bytes) {
        return VICIOUS_TEX_TOO_SMALL;
    }
    const bool lin = l.desc.swizzle == 0;
    // The row and depth contribute one common base to every column, so the
    // same contiguous runs repeat on every row, including mip tails.
    // (The list keeps its room for the thread's next texture.)
    static thread_local std::vector<Run> kept_runs;
    kept_runs.clear();
    if (!lin) {
        std::vector<Run>& runs = kept_runs;
        size_t first_linear = 0, first_tiled = size_t(column(*v, m, 0));
        for (uint32_t x = 1; x < m.width; ++x) {
            const size_t offset = size_t(column(*v, m, x)), at = size_t(x) * n;
            if (offset != first_tiled + (at - first_linear)) {
                runs.push_back({first_tiled, first_linear, at - first_linear});
                first_tiled = offset;
                first_linear = at;
            }
        }
        runs.push_back({first_tiled, first_linear, bytes - first_linear});
    }
    const std::span<const Run> runs(kept_runs);
    // Every byte any copy touches lies inside both buffers (where it does
    // not, the answer is TooSmall).
    size_t tiled_reach = 0;
    for (const Run& r : runs) tiled_reach = std::max(tiled_reach, r.tiled + r.len);
    // A mip can end partway through the last run: the others are copied as
    // fixed-size chunks when they all have one size and alignment.
    const size_t body = runs.empty() ? 0 : runs.size() - 1;
    size_t chunk = 0;
    if (body > 0) {
        chunk = runs[0].len;
        for (size_t i = 0; i < body && chunk; ++i) {
            if (runs[i].len != chunk || runs[i].tiled % chunk != 0) chunk = 0;
        }
    }
    // One row of depth slice `z` (its slice's start `base`, its depth in a
    // thick block `inner`); false where it reaches past the tiled bytes.
    auto copy_row = [&](uint32_t z, uint32_t y, uint64_t base, uint32_t inner) {
        const size_t linear_row = size_t(z) * depth_pitch + size_t(y) * row_pitch;
        if (lin) {
            const uint64_t tiled_row = base + uint64_t(y) * m.pitch * n;
            if (tiled_row + bytes > tiled_len) return false;
            const Run r{0, 0, bytes};
            copy_runs<0>(src, dst, &r, 1, size_t(tiled_row), linear_row, detile != 0);
        } else {
            const uint64_t tiled_row = base + row(*v, m, y, inner);
            if (tiled_row + tiled_reach > tiled_len) return false;
            const size_t t = size_t(tiled_row);
            if (chunk == 4 && t % 4 == 0) {
                copy_runs<4>(src, dst, runs.data(), body, t, linear_row, detile != 0);
            } else if (chunk == 8 && t % 8 == 0) {
                copy_runs<8>(src, dst, runs.data(), body, t, linear_row, detile != 0);
            } else if (chunk == 16 && t % 16 == 0) {
                copy_runs<16>(src, dst, runs.data(), body, t, linear_row, detile != 0);
            } else if (chunk == 32 && t % 32 == 0) {
                copy_runs<32>(src, dst, runs.data(), body, t, linear_row, detile != 0);
            } else {
                copy_runs<0>(src, dst, runs.data(), body, t, linear_row, detile != 0);
            }
            copy_runs<0>(src, dst, runs.data() + body, 1, t, linear_row, detile != 0);
        }
        return true;
    };
    // Rows y0 to y1 of one depth slice, four together where they share lines
    // of the tiled bytes.
    auto copy_rows = [&](uint32_t z, uint32_t y0, uint32_t y1, uint64_t base, uint32_t inner) {
        for (uint32_t y = y0; y < y1;) {
            if (!lin && chunk == 16 && y % 4 == 0 && y1 - y >= 4) {
                const uint64_t first_row = row(*v, m, y, inner);
                uint32_t rows = 1;
                while (rows < 4 && row(*v, m, y + rows, inner) == first_row + uint64_t(rows) * 16) ++rows;
                if (rows == 4) {
                    const uint64_t tiled_row = base + first_row;
                    if (tiled_row + 3 * 16 + tiled_reach > tiled_len) return false;
                    const size_t t = size_t(tiled_row);
                    const size_t linear_row = size_t(z) * depth_pitch + size_t(y) * row_pitch;
                    copy_four_rows(src, dst, runs.data(), body, t, linear_row, row_pitch, detile != 0);
                    for (uint32_t k = 0; k < 4; ++k)
                        copy_runs<0>(src, dst, runs.data() + body, 1, t + k * 16, linear_row + k * row_pitch, detile != 0);
                    y += 4;
                    continue;
                }
            }
            if (!copy_row(z, y, base, inner)) return false;
            ++y;
        }
        return true;
    };
    // VICIOUS_DETILE_THREADS: a large detile in bands of whole tile rows,
    // one band a thread (the last on this one). Each band writes linear rows
    // of its own: rows apart by row_pitch >= bytes, and slices apart where no
    // slice's rows reach into the next one's (`ordered`).
    const uint32_t bh = lin ? 1u : std::max(l.block[1], 1u);
    const size_t tile_rows = (size_t(m.height) + bh - 1) / bh;
    const size_t units = size_t(depth) * tile_rows;
    const size_t total = size_t(depth) * size_t(m.height) * bytes;
    const bool ordered = depth == 1 || depth_pitch >= size_t(m.height - 1) * row_pitch + bytes;
    const uint32_t helpers = detile != 0 && ordered && total >= DETILE_SPLIT_BYTES && units > 1
                                 ? take_helpers(uint32_t(std::min<size_t>(detile_threads(), units)) - 1)
                                 : 0;
    if (helpers > 0) {
        const size_t workers = size_t(helpers) + 1;
        const size_t per_band = (units + workers - 1) / workers;
        auto band = [&](size_t u0, size_t u1) {
            for (size_t u = u0; u < u1; ++u) {
                const uint32_t z = uint32_t(u / tile_rows);
                const uint32_t y0 = uint32_t(u % tile_rows) * bh, y1 = std::min(m.height, y0 + bh);
                uint32_t s, inner;
                split(l, first + z, s, inner);
                const uint64_t base = uint64_t(s) * l.slice_size + m.offset;
                if (!copy_rows(z, y0, y1, base, inner)) return false;
            }
            return true;
        };
        std::atomic<bool> short_of{false};
        std::vector<std::thread> threads;
        threads.reserve(workers - 1);
        size_t u0 = 0;
        for (; u0 + per_band < units; u0 += per_band) {
            const size_t u1 = u0 + per_band;
            try {
                threads.emplace_back([&, u0, u1] {
                    if (!band(u0, u1)) short_of.store(true, std::memory_order_relaxed);
                });
            } catch (...) {
                // No thread: the band on this one.
                if (!band(u0, u1)) short_of.store(true, std::memory_order_relaxed);
            }
        }
        if (!band(u0, units)) short_of.store(true, std::memory_order_relaxed);
        for (auto& t : threads) t.join();
        DETILE_HELPERS_BUSY.fetch_sub(helpers, std::memory_order_acq_rel);
        return short_of.load(std::memory_order_relaxed) ? VICIOUS_TEX_TOO_SMALL : VICIOUS_TEX_OK;
    }
    for (uint32_t z = 0; z < depth; ++z) {
        uint32_t s, inner;
        split(l, first + z, s, inner);
        const uint64_t base = uint64_t(s) * l.slice_size + m.offset;
        if (!copy_rows(z, 0, m.height, base, inner)) return VICIOUS_TEX_TOO_SMALL;
    }
    return VICIOUS_TEX_OK;
}

// What a DXGI format stores per element: bytes, texels per element side (4
// for block compression), and whether its stencil is a second plane. None
// for 96-bit, 1-bit, packed 4:2:2 and video formats.
extern "C" int vicious_tex_format(uint32_t f, uint32_t* bytes, uint32_t* block, uint32_t* stencil) {
    auto set = [&](uint32_t b, uint32_t k, uint32_t s) {
        *bytes = b;
        *block = k;
        *stencil = s;
        return 1;
    };
    auto in = [f](uint32_t lo, uint32_t hi) { return f >= lo && f <= hi; };
    if (in(1, 4)) return set(16, 1, 0);
    if (in(9, 18)) return set(8, 1, 0);
    if (in(19, 22) || in(44, 47)) return set(4, 1, 1);
    if (in(23, 43) || f == 67 || in(87, 93) || f == 116 || f == 117) return set(4, 1, 0);
    if (in(48, 59) || f == 85 || f == 86 || f == 115) return set(2, 1, 0);
    if (in(118, 120)) return set(2, 1, 1);
    if (in(60, 65)) return set(1, 1, 0);
    if (in(70, 72) || in(79, 81)) return set(8, 4, 0);
    if (in(73, 78) || in(82, 84) || in(94, 99)) return set(16, 4, 0);
    return 0;
}

// Every data plane of a texture (depth, then stencil), placed one after the other.
extern "C" int vicious_tex_texture_new(const vicious_tex_texture_desc_t* desc, vicious_tex_texture_t* out) {
    const vicious_tex_texture_desc_t& t = *desc;
    out->planes = 0;
    uint32_t bytes, block, stencil;
    if (!vicious_tex_format(t.format, &bytes, &block, &stencil)) return VICIOUS_TEX_INVALID;
    const uint32_t depth3d = t.dimension == VICIOUS_TEX_3D ? t.depth_or_array : 1;
    const uint32_t mips =
        t.mips == 0 ? 32 - uint32_t(std::countl_zero(std::max({t.width, t.height, depth3d, 1u}))) : t.mips;
    auto plane = [&](uint32_t element_bytes) {
        vicious_tex_desc_t d{};
        d.dimension = t.dimension;
        d.width = t.width;
        d.height = t.height;
        d.depth = t.depth_or_array;
        d.mips = mips;
        d.element_bytes = element_bytes;
        d.block = block;
        d.samples = std::max(t.samples, 1u);
        d.swizzle = t.swizzle;
        return d;
    };
    vicious_tex_desc_t d = plane(bytes);
    if (int r = vicious_tex_layout_new(&d, &out->layout[0], &out->pattern[0])) return r;
    out->offset[0] = 0;
    out->stencil[0] = 0;
    uint32_t planes = 1;
    if (stencil) {
        d = plane(1);
        if (int r = vicious_tex_layout_new(&d, &out->layout[1], &out->pattern[1])) return r;
        out->offset[1] = round_up64(out->layout[0].size, out->layout[1].alignment);
        out->stencil[1] = 1;
        planes = 2;
    }
    out->planes = planes;
    out->size = out->offset[planes - 1] + out->layout[planes - 1].size;
    out->alignment = std::max(out->layout[0].alignment, planes > 1 ? out->layout[1].alignment : 0);
    return VICIOUS_TEX_OK;
}

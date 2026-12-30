// The console's ray-tracing node test, image_bvh_intersect_ray and
// image_bvh64_intersect_ray, as inline DXIL: the host has no instruction that
// tests one ray against one node of the title's own structures.
//
// shader/bvh/bvh.h says what the instruction computes. The code made here
// does its float operations in a fixed order (DXIL float operations carry no
// fast-math flags, so the host may not reorder or fuse them).
//
// The title's nodes are in title memory, named by address: they are read
// through the host's copies of title memory (Lower::memory), one look in its
// directory per node (two for a 128-byte box node).
//
// Shape of the code, under the instruction's lane guard:
//
//   kind = pointer & 7
//   box (4, 5):  4 child pointers; 24 box floats (kind 5) or 24 halves widened (kind 4);
//                four slab tests; the sorting network
//   triangle (0-3): the id dword, three vertices at the bytes it names; the watertight test
//   other (6, 7): a triangle miss
//
// Each lane reads only the dwords its node's kind needs: 28 for a 32-bit box
// node, 16 for a 16-bit one, 10 for a triangle.
#include <algorithm>
#include <array>
#include <bit>
#include <limits>
#include <optional>
#include <vector>

#include "shader/bvh/bvh.h"
#include "shader/emit/lower.h"

namespace vicious::shader::emit {

namespace nodes = vicious::shader::bvh;

namespace {

// Where the instruction's node is.
struct NodeAt {
    // Buffer: at this byte of a raw buffer of the host. Memory: in title
    // memory, the raw view of the host copy holding the node's first 64 bytes
    // and the node's byte in it, and the node's address (low, high), for the
    // second half of a 128-byte node.
    bool memory = false;
    V handle, byte, low, high;
};

// The ray operands, as floats.
struct Ray {
    V extent;
    std::array<V, 3> origin, direction, inverse;
};

uint32_t bits(float f) { return std::bit_cast<uint32_t>(f); }

// `count` dwords of the node from its byte `base` + `offset` (`base`
// computed, `offset` fixed; none of the node's bytes past 127), read four at
// a time. Bytes from 64 on end in another block (Lower::memory): l.cur is
// where they are.
std::vector<V> node_words(Lower& l, const NodeAt& at, std::optional<V> base, uint32_t offset, uint32_t count) {
    const V undef = l.s.m.undef(l.s.t.i32);
    const V align = l.s.m.i32(4);
    // The second half of a 128-byte node may lie in the next 64 KiB page,
    // which may be in another copy: its own look, made once.
    std::optional<std::pair<V, V>> second;
    std::vector<V> out;
    out.reserve(count);
    for (uint32_t start = 0; start < count; start += 4) {
        const uint32_t n = std::min(count - start, 4u);
        const uint32_t node_byte = offset + 4 * start;
        V handle, byte;
        if (!at.memory || node_byte < 64) {
            handle = at.handle;
            byte = at.byte;
        } else {
            if (!second) {
                const auto [low, high] = l.address_plus(at.low, at.high, 64);
                // Every lane in this block runs the instruction.
                const auto [h, b] = l.memory(low, high, std::nullopt);
                const V k64 = l.s.m.i32(64);
                second = std::pair{h, l.s.m.bin(l.cur, Bin::Sub, b, k64)};
            }
            handle = second->first;
            byte = second->second;
        }
        const size_t c = l.cur;
        if (base) byte = l.s.m.bin(c, Bin::Add, byte, *base);
        const V k = l.s.m.i32(node_byte);
        byte = l.s.m.bin(c, Bin::Add, byte, k);
        const V mask = l.s.m.i8(uint8_t((1u << n) - 1));
        const V r = l.s.op(c, "rawBufferLoad.f32", Attr::ReadOnly, l.s.t.res_ret, 139, {handle, byte, undef, mask, align});
        for (uint32_t q = 0; q < n; ++q) {
            const V f = l.s.m.extract(c, r, q);
            out.push_back(l.as_int(f));
        }
    }
    return out;
}

// The node's title address: the descriptor's base (dword 0 and the low byte
// of dword 1, in 256-byte units) plus (pointer >> 3) << 6.
std::pair<V, V> node_address(Lower& l, V word0, V word1, V pointer, std::optional<V> pointer_high) {
    const size_t c = l.cur;
    const Ty i64t = l.s.m.int_(64);
    const V zero = l.s.m.i32(0);
    const V byte = l.s.m.i32(0xff);
    const V base_high = l.s.m.bin(c, Bin::And, word1, byte);
    V base = l.join64(word0, base_high);
    const V k8 = l.s.m.int_const(i64t, 8);
    base = l.s.m.bin(c, Bin::Shl, base, k8);
    V p = l.join64(pointer, pointer_high.value_or(zero));
    const V k3 = l.s.m.int_const(i64t, 3);
    const V k6 = l.s.m.int_const(i64t, 6);
    p = l.s.m.bin(c, Bin::LShr, p, k3);
    p = l.s.m.bin(c, Bin::Shl, p, k6);
    const V a = l.s.m.bin(c, Bin::Add, base, p);
    l.s.flags |= flags::INT64;
    return l.split64(a);
}

// The box test: four result dwords, the child pointers of the boxes the ray
// enters before its extent (NONE for the others), nearest entry first when
// `sort`, in child order otherwise; a box whose minimum x is NaN is switched
// off. Starts in the current block and leaves l.cur at the block it ends in.
std::array<V, 4> node_boxes(Lower& l, const NodeAt& at, V kind, const Ray& ray, bool sort) {
    const auto children = node_words(l, at, std::nullopt, 0, 4);
    const size_t head = l.cur;
    const V k5 = l.s.m.i32(5);
    const V wide = l.s.m.cmp(head, pred::EQ, kind, k5);
    const size_t wide_block = l.s.m.new_block();
    size_t half_block = l.s.m.new_block();
    const size_t join = l.s.m.new_block();
    l.s.m.terminate(head, Term::cond_br(wide, wide_block, half_block));
    // 32-bit floats: 24 dwords from byte 16.
    l.cur = wide_block;
    const V k16 = l.s.m.i32(16);
    const auto wide_words = node_words(l, at, std::nullopt, 16, 24);
    std::vector<V> floats;
    floats.reserve(24);
    for (const V w : wide_words) floats.push_back(l.as_float(w));
    // The second half's look ends in a block of its own.
    const size_t wide_end = l.cur;
    l.s.m.terminate(wide_end, Term::br(join));
    // 16-bit floats: 24 halves in 12 dwords from byte 16, the low half of a
    // dword first.
    l.cur = half_block;
    const auto half_words = node_words(l, at, std::nullopt, 16, 12);
    half_block = l.cur;
    const Ty f32t = l.s.t.f32;
    std::vector<V> halves;
    halves.reserve(24);
    for (size_t n = 0; n < 24; ++n) {
        V h = half_words[n / 2];
        if (n % 2 == 1) h = l.s.m.bin(half_block, Bin::LShr, h, k16);
        // The conversion reads the low 16 bits.
        halves.push_back(l.s.op(half_block, "legacyF16ToF32", Attr::ReadNone, f32t, 131, {h}));
    }
    l.s.m.terminate(half_block, Term::br(join));
    l.cur = join;
    std::vector<V> coords;
    coords.reserve(24);
    for (size_t n = 0; n < 24; ++n) {
        const V phi = l.s.m.phi(join, f32t);
        l.s.m.set_phi(phi, {{floats[n], wide_end}, {halves[n], half_block}});
        coords.push_back(phi);
    }
    // The inverse direction held finite: an infinite inverse (a direction
    // component of 0) would turn an origin exactly on a box's face into a
    // NaN. (Maximum then minimum: a NaN becomes the lower bound, where a
    // clamp would keep it.)
    const V most = l.s.m.f32(bits(std::numeric_limits<float>::max()));
    const V least = l.s.m.f32(bits(-std::numeric_limits<float>::max()));
    std::array<V, 3> inverse;
    for (size_t a = 0; a < 3; ++a) {
        const V x = l.binary(35, ray.inverse[a], least);
        inverse[a] = l.binary(36, x, most);
    }
    const size_t c = join;
    const V none = l.s.m.i32(nodes::NONE);
    const V infinity = l.s.m.f32(bits(std::numeric_limits<float>::infinity()));
    const V fzero = l.s.m.f32(0);
    // (an infinite origin or direction can pass every slab: such a ray enters no box)
    const V reach = l.s.m.bin(c, Bin::Add, l.size_of_all(ray.origin), l.size_of_all(ray.direction));
    const V finite = l.s.m.cmp(c, pred::OLT, reach, infinity);
    std::array<V, 4> ids{none, none, none, none};
    std::array<V, 4> distances{infinity, infinity, infinity, infinity};
    for (size_t n = 0; n < 4; ++n) {
        const V* bx = &coords[6 * n];
        std::array<V, 3> near{fzero, fzero, fzero}, far{fzero, fzero, fzero};
        for (size_t a = 0; a < 3; ++a) {
            V low = l.s.m.bin(c, Bin::Sub, bx[a], ray.origin[a]);
            low = l.s.m.bin(c, Bin::Mul, low, inverse[a]);
            V high = l.s.m.bin(c, Bin::Sub, bx[3 + a], ray.origin[a]);
            high = l.s.m.bin(c, Bin::Mul, high, inverse[a]);
            near[a] = l.binary(36, low, high);
            far[a] = l.binary(35, low, high);
        }
        V enter = l.binary(35, near[0], near[1]);
        enter = l.binary(35, enter, near[2]);
        V leave = l.binary(36, far[0], far[1]);
        leave = l.binary(36, leave, far[2]);
        const V from = l.binary(35, enter, fzero);
        // Ordered compares: a NaN anywhere is a miss.
        const V through = l.s.m.cmp(c, pred::OGE, leave, from);
        const V before = l.s.m.cmp(c, pred::OLT, enter, ray.extent);
        const V off = l.is_nan_f32(bx[0]);
        V on = l.s.m.bool_(true);
        on = l.s.m.bin(c, Bin::Xor, off, on);
        V hit = l.s.m.bin(c, Bin::And, through, before);
        hit = l.s.m.bin(c, Bin::And, hit, on);
        hit = l.s.m.bin(c, Bin::And, hit, finite);
        ids[n] = l.s.m.select(c, hit, children[n], none);
        distances[n] = l.s.m.select(c, hit, enter, infinity);
    }
    if (sort) {
        constexpr std::array<std::pair<size_t, size_t>, 5> network{{{0, 1}, {2, 3}, {0, 2}, {1, 3}, {1, 2}}};
        for (const auto& [a, b] : network) {
            const V swap = l.s.m.cmp(c, pred::OLT, distances[b], distances[a]);
            const V da = distances[a], db = distances[b];
            distances[a] = l.s.m.select(c, swap, db, da);
            distances[b] = l.s.m.select(c, swap, da, db);
            const V ia = ids[a], ib = ids[b];
            ids[a] = l.s.m.select(c, swap, ib, ia);
            ids[b] = l.s.m.select(c, swap, ia, ib);
        }
    }
    return ids;
}

// The triangle test: four result dwords, made in the current block: the hit
// distance's numerator, the denominator, and the numerators of the weights I
// and J; MISS otherwise. Watertight: the vertices are sheared so the ray runs
// along its largest axis, and the signs of the three edge functions decide,
// so a ray between two triangles that share an edge cannot miss both. Any NaN
// misses, and so does a triangle seen edge-on.
std::array<V, 4> node_triangle(Lower& l, const NodeAt& at, V kind, const Ray& ray) {
    const size_t c = l.cur;
    auto k = [&](uint32_t v) { return l.s.m.i32(v); };
    // The triangle's byte of the dword at byte 60: which of its vertices
    // barycentric I and J weigh.
    V id = node_words(l, at, std::nullopt, 60, 1)[0];
    const V k2 = k(2), k3 = k(3), k12 = k(12), k15 = k(15);
    const V shift = l.s.m.bin(c, Bin::Shl, kind, k3);
    id = l.s.m.bin(c, Bin::LShr, id, shift);
    const V i = l.s.m.bin(c, Bin::And, id, k3);
    V j = l.s.m.bin(c, Bin::LShr, id, k2);
    j = l.s.m.bin(c, Bin::And, j, k3);
    V first = l.s.m.bin(c, Bin::Sub, k3, i);
    first = l.s.m.bin(c, Bin::Sub, first, j);
    first = l.s.m.bin(c, Bin::And, first, k3);
    // The node's vertices the triangle is made of, four bits each.
    const V k0 = k(0), k1 = k(1);
    std::array<V, 4> maps;
    for (uint32_t n = 0; n < 4; ++n) maps[n] = k(nodes::vertex_map(n));
    const V is0 = l.s.m.cmp(c, pred::EQ, kind, k0);
    const V is1 = l.s.m.cmp(c, pred::EQ, kind, k1);
    const V is2 = l.s.m.cmp(c, pred::EQ, kind, k2);
    V map = l.s.m.select(c, is2, maps[2], maps[3]);
    map = l.s.m.select(c, is1, maps[1], map);
    map = l.s.m.select(c, is0, maps[0], map);
    std::vector<std::array<V, 3>> p;
    p.reserve(3);
    for (const V n : {first, i, j}) {
        const V nibble = l.s.m.bin(c, Bin::Shl, n, k2);
        V vertex = l.s.m.bin(c, Bin::LShr, map, nibble);
        vertex = l.s.m.bin(c, Bin::And, vertex, k15);
        const V byte = l.s.m.bin(c, Bin::Mul, vertex, k12);
        const auto words = node_words(l, at, byte, 0, 3);
        // Relative to the ray's origin.
        std::array<V, 3> r;
        for (size_t a = 0; a < 3; ++a) {
            const V f = l.as_float(words[a]);
            r[a] = l.s.m.bin(c, Bin::Sub, f, ray.origin[a]);
        }
        p.push_back(r);
    }
    // The ray's largest axis z, and x and y after it in an order that keeps
    // the winding.
    const V fzero = l.s.m.f32(0);
    std::array<V, 3> size;
    for (size_t a = 0; a < 3; ++a) size[a] = l.unary(6, ray.direction[a]);
    const V xy = l.s.m.cmp(c, pred::OGE, size[0], size[1]);
    const V xz = l.s.m.cmp(c, pred::OGE, size[0], size[2]);
    const V yz = l.s.m.cmp(c, pred::OGE, size[1], size[2]);
    const V z0 = l.s.m.bin(c, Bin::And, xy, xz);
    const V on = l.s.m.bool_(true);
    const V not_xy = l.s.m.bin(c, Bin::Xor, xy, on);
    const V z1 = l.s.m.bin(c, Bin::And, not_xy, yz);
    // Component (kz + n) % 3 of `q`.
    auto pick = [&](const std::array<V, 3>& q, size_t n) {
        const V rest = l.s.m.select(c, z1, q[(1 + n) % 3], q[(2 + n) % 3]);
        return l.s.m.select(c, z0, q[n % 3], rest);
    };
    const V dz = pick(ray.direction, 0);
    const V backwards = l.s.m.cmp(c, pred::OLT, dz, fzero);
    // (x, y, z) of `q`: the two after the largest axis, swapped for a ray that
    // runs backwards along it.
    auto axes = [&](const std::array<V, 3>& q) {
        const V x = pick(q, 1);
        const V y = pick(q, 2);
        const V ax = l.s.m.select(c, backwards, y, x);
        const V ay = l.s.m.select(c, backwards, x, y);
        const V az = pick(q, 0);
        return std::array<V, 3>{ax, ay, az};
    };
    const auto d = axes(ray.direction);
    const V sz = pick(ray.inverse, 0);
    const V sx = l.s.m.bin(c, Bin::Mul, d[0], sz);
    const V sy = l.s.m.bin(c, Bin::Mul, d[1], sz);
    std::array<std::array<V, 3>, 3> sheared;
    for (size_t n = 0; n < 3; ++n) {
        const auto r = axes(p[n]);
        V x = l.s.m.bin(c, Bin::Mul, sx, r[2]);
        x = l.s.m.bin(c, Bin::Sub, r[0], x);
        V y = l.s.m.bin(c, Bin::Mul, sy, r[2]);
        y = l.s.m.bin(c, Bin::Sub, r[1], y);
        const V z = l.s.m.bin(c, Bin::Mul, sz, r[2]);
        sheared[n] = {x, y, z};
    }
    const auto [ax, ay, az] = sheared[0];
    const auto [bx, by, bz] = sheared[1];
    const auto [cx, cy, cz] = sheared[2];
    // p * q - r * s.
    auto cross = [&](V pp, V q, V r, V s) {
        const V a = l.s.m.bin(c, Bin::Mul, pp, q);
        const V b = l.s.m.bin(c, Bin::Mul, r, s);
        return l.s.m.bin(c, Bin::Sub, a, b);
    };
    const V u = cross(cx, by, cy, bx);
    const V v = cross(ax, cy, ay, cx);
    const V w = cross(bx, ay, by, ax);
    auto any = [&](uint8_t pr) {
        V a = l.s.m.cmp(c, pr, u, fzero);
        const V b = l.s.m.cmp(c, pr, v, fzero);
        const V e = l.s.m.cmp(c, pr, w, fzero);
        a = l.s.m.bin(c, Bin::Or, a, b);
        return l.s.m.bin(c, Bin::Or, a, e);
    };
    const V behind = any(pred::OLT);
    const V before = any(pred::OGT);
    const V outside = l.s.m.bin(c, Bin::And, behind, before);
    const V inside = l.s.m.bin(c, Bin::Xor, outside, on);
    V det = l.s.m.bin(c, Bin::Add, v, w);
    det = l.s.m.bin(c, Bin::Add, u, det);
    V t = l.s.m.bin(c, Bin::Mul, u, az);
    V t2 = l.s.m.bin(c, Bin::Mul, v, bz);
    t = l.s.m.bin(c, Bin::Add, t, t2);
    t2 = l.s.m.bin(c, Bin::Mul, w, cz);
    t = l.s.m.bin(c, Bin::Add, t, t2);
    // The distance is not negative: the numerator has the denominator's sign
    // (or is 0). Ordered compares: a denominator of 0 or a NaN is a miss.
    V front = l.s.m.cmp(c, pred::OGT, det, fzero);
    const V front_ahead = l.s.m.cmp(c, pred::OGE, t, fzero);
    front = l.s.m.bin(c, Bin::And, front, front_ahead);
    V back = l.s.m.cmp(c, pred::OLT, det, fzero);
    const V back_ahead = l.s.m.cmp(c, pred::OLE, t, fzero);
    back = l.s.m.bin(c, Bin::And, back, back_ahead);
    const V ahead = l.s.m.bin(c, Bin::Or, front, back);
    const V hit = l.s.m.bin(c, Bin::And, inside, ahead);
    std::array<V, 4> miss;
    for (size_t n = 0; n < 4; ++n) miss[n] = l.s.m.f32(bits(nodes::MISS[n]));
    const std::array<V, 4> out{t, det, v, w};
    std::array<V, 4> result;
    for (size_t n = 0; n < 4; ++n) {
        const V f = l.s.m.select(c, hit, out[n], miss[n]);
        result[n] = l.as_int(f);
    }
    return result;
}

}  // namespace

// image_bvh_intersect_ray and image_bvh64_intersect_ray.
void Lower::bvh(const ir::Inst& inst, size_t b, size_t i) {
    const auto& f = inst.fields;
    if (f.a16 || f.d16 || f.tfe || f.lwe || f.dmask != 0xf)
        throw Refused{"a ray-tracing node test with 16-bit operands or a partial result"};
    const bool wide = inst.name == "image_bvh64_intersect_ray";
    // Operand VGPRs in order: the node pointer (two dwords in the 64-bit
    // form), the ray's extent, origin, direction and inverse direction.
    std::vector<uint8_t> regs;
    for (uint32_t k = 0; k < f.list_len; ++k) {
        const auto& a = f.list[k];
        if (a.kind == VICIOUS_GFX10_OP_VECTOR)
            for (uint8_t d = 0; d < a.b; ++d) regs.push_back(uint8_t(a.a + d));
    }
    if (regs.size() != (wide ? 12u : 11u)) throw Refused{"a ray-tracing node test's operands"};
    if (f.data.kind != VICIOUS_GFX10_OP_VECTOR) throw Refused{"a ray-tracing node test's result"};
    const uint8_t dst = f.data.a;
    const Site site{b, i};
    const auto found = std::find_if(x.res.bvh.begin(), x.res.bvh.end(), [&](const auto& n) { return n.first == site; });
    if (found == x.res.bvh.end()) throw Refused{"an untracked ray-tracing structure"};
    const resource::BvhNodes where = found->second;
    bool sort = true, barycentrics = true;
    if (where.memory) {
        sort = (where.word1 & nodes::BOX_SORT) != 0;
        barycentrics = (where.word3 & nodes::RETURN_BARYCENTRICS) != 0;
    }
    if (!barycentrics) {
        // Mode 0 returns a triangle id and a hit status in the last two
        // dwords; no program of the title asks for it.
        throw Refused{"a ray-tracing structure that returns triangle ids"};
    }
    const auto guard = this->guard(b, i);
    std::vector<V> xs;
    xs.reserve(regs.size());
    for (const uint8_t r : regs) {
        const Value v = inst.read(ir::V(r));
        if (v == ir::kNone) throw Refused{"an unread operand"};
        xs.push_back(i32_of(v));
    }
    const V pointer = xs[0];
    const std::optional<V> pointer_high = wide ? std::optional<V>(xs[1]) : std::nullopt;
    std::vector<V> fl;
    for (size_t k = wide ? 2 : 1; k < xs.size(); ++k) fl.push_back(as_float(xs[k]));
    const Ray ray{fl[0], {fl[1], fl[2], fl[3]}, {fl[4], fl[5], fl[6]}, {fl[7], fl[8], fl[9]}};
    const size_t c = cur;
    NodeAt at;
    if (!where.memory) {
        const auto d = descriptors.find({site, false});
        if (d == descriptors.end() || !d->second) throw Refused{"an untracked ray-tracing structure"};
        const resource::Source* src = d->second;
        const V handle = this->handle(*src, false, {11, 0});
        // (pointer >> 3) << 6 from the buffer's start.
        const V kind_bits = s.m.i32(~7u);
        const V k3 = s.m.i32(3);
        V byte = s.m.bin(c, Bin::And, pointer, kind_bits);
        byte = s.m.bin(c, Bin::Shl, byte, k3);
        // Plus the bytes the host's raw view begins early by, as every raw
        // read through a view from a table or the heap.
        if (const auto shift = view_shift(*src)) byte = shifted(byte, *shift);
        at.memory = false;
        at.handle = handle;
        at.byte = byte;
    } else {
        if (f.rsrc.kind != VICIOUS_GFX10_OP_SCALAR) throw Refused{"a ray-tracing structure descriptor not in SGPRs"};
        const uint8_t code = f.rsrc.a;
        std::array<V, 2> words{pointer, pointer};
        for (uint8_t k = 0; k < 2; ++k) {
            const Value v = inst.read(ir::S(uint8_t(code + k)));
            if (v == ir::kNone) throw Refused{"an unread operand"};
            words[k] = i32_of(v);
        }
        const auto [low, high] = node_address(*this, words[0], words[1], pointer, pointer_high);
        // One look for the node's copy, before the branches: a node is 64
        // bytes on 64, so its first half lies in one 64 KiB page whatever its
        // kind.
        const auto [handle, byte] = memory(low, high, guard);
        at.memory = true;
        at.handle = handle;
        at.byte = byte;
        at.low = low;
        at.high = high;
    }
    const V zero = s.m.i32(0);
    const auto gate = begin_guarded(guard);
    const size_t head = cur;
    const V k4 = s.m.i32(4), k6 = s.m.i32(6), k7 = s.m.i32(7);
    const V kind = s.m.bin(head, Bin::And, pointer, k7);
    const V pair_bits = s.m.bin(head, Bin::And, pointer, k6);
    const V is_box = s.m.cmp(head, pred::EQ, pair_bits, k4);
    const V is_triangle = s.m.cmp(head, pred::IULT, kind, k4);
    const size_t box_block = s.m.new_block();
    const size_t leaf_block = s.m.new_block();
    const size_t triangle_block = s.m.new_block();
    const size_t join = s.m.new_block();
    s.m.terminate(head, Term::cond_br(is_box, box_block, leaf_block));
    s.m.terminate(leaf_block, Term::cond_br(is_triangle, triangle_block, join));
    cur = box_block;
    const auto boxes = node_boxes(*this, at, kind, ray, sort);
    const size_t box_end = cur;
    s.m.terminate(box_end, Term::br(join));
    cur = triangle_block;
    const auto triangle = node_triangle(*this, at, kind, ray);
    const size_t triangle_end = cur;
    s.m.terminate(triangle_end, Term::br(join));
    cur = join;
    // Kinds 6 and 7 (an instance, a procedural primitive): not known what the
    // console returns; the title's programs do not read it.
    std::array<V, 4> other;
    for (size_t n = 0; n < 4; ++n) other[n] = s.m.i32(bits(nodes::MISS[n]));
    const Ty i32t = s.t.i32;
    std::vector<std::pair<V, V>> results;
    results.reserve(4);
    for (size_t k = 0; k < 4; ++k) {
        const V phi = s.m.phi(join, i32t);
        s.m.set_phi(phi, {{boxes[k], box_end}, {triangle[k], triangle_end}, {other[k], leaf_block}});
        results.emplace_back(phi, zero);
    }
    const auto out = end_guarded(gate, results);
    for (size_t k = 0; k < out.size(); ++k) write(inst, ir::V(uint8_t(dst + k)), out[k], guard);
}

}  // namespace vicious::shader::emit

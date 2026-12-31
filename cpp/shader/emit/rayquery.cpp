// The synthetic instructions of the ray-query sites as inline DXIL ray
// queries, and the counting of the sites with a candidate body.
//
// The query of a site without a candidate body, under the instruction's lane
// guard:
//
//   ray valid (t min <= t max, every part of origin and direction finite, a direction at all):
//       q = AllocateRayQuery(flags); TraceRayInline(q, structure, flags, mask, ray)
//       while Proceed(q) {}      (no candidate is ever committed by the program)
//       hit = CommittedStatus(q) == triangle
//       t = CommittedRayT(q)    (when an output gives it)
//       front face, barycentrics, fields, matrix, corners (extended fields)
//   else: a miss
//
// A site with a candidate body is a loop the program's own control flow makes
// (the sites' substitution); each synthetic instruction of it does one step,
// under its lane guard:
//
//   E (Trace):          q = AllocateRayQuery(flags); traced = guard and ray valid;
//                       where traced: TraceRayInline(q, ...)
//   P (Proceed):        flag = traced and Proceed(q)        (in every lane)
//   P' (Candidate):     candidate registers and fields from q's candidate getters -> C
//                       (a body run once per instance: through the per-instance loop)
//   J (Commit):         where the decision register holds a commit value:
//                       CommitNonOpaqueTriangleHit(q)        -> P
//   X' (Committed):     outputs and committed fields from q's committed getters, the
//                       outputs' values at E where it missed -> X
#include <algorithm>
#include <bit>
#include <limits>
#include <optional>
#include <vector>

#include "shader/emit/corners.h"
#include "shader/emit/lower.h"

namespace vicious::shader::emit {

using resource::RootType;
using sites::Meaning;
using sites::Synthetic;
using rayquery::OpenQuery;

namespace {

// The ray flags that force or cull by opacity: a query takes one at most.
constexpr uint32_t OPACITY_FLAGS = sites::FORCE_OPAQUE | sites::FORCE_NON_OPAQUE | 0x40 | sites::CULL_NON_OPAQUE;

// A site's constant ray flags as its query is made with them: triangles only
// (the host's structures hold nothing else), and for a query no candidate of
// which is ever committed (no body, no flags of the lane's own, no opacity flag)
// CULL_NON_OPAQUE: a triangle that is not opaque never becomes its hit either
// way, and culled it does not come back to the program once per candidate.
uint32_t query_flags(const sites::Site& site) {
    uint32_t flags = site.flags | sites::SKIP_PROCEDURAL_PRIMITIVES;
    if (!site.body && !site.lane_flags && (flags & OPACITY_FLAGS) == 0) flags |= sites::CULL_NON_OPAQUE;
    return flags;
}

// The triangle's corner (in the order of its indices) that each of the corner
// loads' elements 0, 3 and 6 (sites::corner) reads: the title's corner order 0x09
// puts its first corner at the second load (element 3), its second at the first,
// its third at the third.
constexpr std::array<size_t, 3> CORNERS = {1, 0, 2};
// Bytes of a triangle in a bottom level's copy: three corners of three floats.
constexpr uint32_t TRIANGLE_BYTES = 36;
// No copy lies past this byte of the pool (all ones names none), and no corner
// is read past the 2 GiB a buffer offset is held under (Shader::op).
constexpr uint32_t COPIES_END = 0x7fff'0000;
constexpr uint32_t LAST_TRIANGLE = 0x7fff'ffc0 - TRIANGLE_BYTES;

// What ray_query gives.
struct Traced {
    // Whether it hit (false in lanes it does not run).
    V hit;
    // The committed t (0 where it did not hit), when the site gives it.
    std::optional<V> t;
    // Where the site gives extended fields: the committed front face and
    // barycentrics, and the committed field registers' dwords in field slot order
    // (false or 0 where it did not hit).
    std::optional<V> front;
    std::optional<std::array<V, 2>> bary;
    std::vector<V> committed;
};

// A site's structure and ray (site_ray).
struct Ray {
    V handle, tmax;
    std::array<V, 3> origin, direction;
    V tmin;
    // As dwords: origin, direction, t min, t max.
    std::array<V, 8> ray;
    // Whether the view heap's slot shows a structure (none for a table's view).
    std::optional<V> shown;
};

Value read_or(const ir::Inst& inst, Reg r, Why why) {
    const Value v = inst.read(r);
    if (v == ir::kNone) throw Refused{why};
    return v;
}

// The hit kind of a triangle hit: 0xFE front face, 0xFF back face.
V hit_kind(Lower& l, size_t c, V front) {
    const V f = l.s.m.i32(0xFE);
    const V k = l.s.m.i32(0xFF);
    return l.s.m.select(c, front, f, k);
}

// The value of output `reg` with this meaning after the query `q`, the
// register's value at E read from `inst`.
V output(Lower& l, const ir::Inst& inst, uint8_t reg, Meaning meaning, const Traced& q) {
    const V one = l.s.m.i32(1);
    const V zero = l.s.m.i32(0);
    const V hit = q.hit;
    const std::optional<V>& t = q.t;
    auto at_e = [&] { return l.i32_of(read_or(inst, ir::V(reg), "an unread output register")); };
    switch (meaning) {
        case Meaning::Hit: return l.s.m.select(l.cur, hit, one, zero);
        case Meaning::Zero: return zero;
        case Meaning::CommittedTOrEntry: {
            const Value e = read_or(inst, ir::V(reg), "an unread committed-t output");
            const V entry = l.i32_of(e);
            if (!t) throw Refused{"a committed-t output without the query's t"};
            const V ti = l.as_int(*t);
            return l.s.m.select(l.cur, hit, ti, entry);
        }
        // (the rest only where the site gives extended fields)
        case Meaning::Instance:
            if (!q.front) break;
            return l.s.m.select(l.cur, hit, one, zero);
        case Meaning::HitKind: {
            if (!q.front) break;
            const V entry = at_e();
            const V kind = hit_kind(l, l.cur, *q.front);
            return l.s.m.select(l.cur, hit, kind, entry);
        }
        case Meaning::BaryI:
        case Meaning::BaryJ: {
            if (!q.bary) break;
            const V entry = at_e();
            const V v = l.as_int((*q.bary)[meaning == Meaning::BaryJ ? 1 : 0]);
            return l.s.m.select(l.cur, hit, v, entry);
        }
        // (the walk's place in its stack: the query leaves it as it was)
        case Meaning::Stack: return at_e();
        default: break;
    }
    throw Refused{"an output a query without a candidate body cannot give"};
}

// Whether the ray is valid (in l.cur): t min <= t max, both numbers; every part
// of origin and direction finite, and a direction at all. Any other hits
// nothing, and can make the host walk the whole structure. And the view heap's
// slot shows a structure: a ray through any other loses the card.
V ray_valid(Lower& l, const Ray& r) {
    const size_t c = l.cur;
    const V runs = l.s.m.cmp(c, pred::OLE, r.tmin, r.tmax);
    const V length = l.size_of_all(r.direction);
    const V leads = l.s.m.cmp(c, pred::OGT, length, l.s.m.f32(0));
    const V all = l.s.m.bin(c, Bin::Add, length, l.size_of_all(r.origin));
    const V finite = l.s.m.cmp(c, pred::OLT, all, l.s.m.f32(std::bit_cast<uint32_t>(std::numeric_limits<float>::infinity())));
    const V whole = l.s.m.bin(c, Bin::And, l.s.m.bin(c, Bin::And, runs, leads), finite);
    return r.shown ? l.s.m.bin(c, Bin::And, whole, *r.shown) : whole;
}

// The ray `r` as it is traced (in l.cur), its validity asked of the title's
// own values first: its t min at least +0. A
// negative or denormal t min makes the ray invalid on the host, where the
// console traces it from 0. Decided on the bits, so a host that flushes
// denormals in compares does the same.
Ray traced_ray(Lower& l, const Ray& r) {
    const size_t c = l.cur;
    // (the t min's dword as the ray's registers hold it)
    const V bits = r.ray[6];
    const V least = l.s.m.i32(0x0080'0000);
    const V low = l.s.m.cmp(c, pred::SLT, bits, least);
    const V zero = l.s.m.f32(0);
    Ray out = r;
    out.tmin = l.s.m.select(c, low, zero, r.tmin);
    return out;
}

// The place of the instruction at console offset `offset`.
std::optional<Site> placed(const Lower& l, size_t offset) {
    for (size_t b = 0; b < l.x.p.blocks.size(); ++b) {
        const auto& insts = l.x.p.blocks[b].insts;
        for (size_t i = 0; i < insts.size(); ++i)
            if (insts[i].machine.offset == offset) return Site{b, i};
    }
    return std::nullopt;
}

// The root parameter slot and table dword of the structure view the scalar
// load at `offset` reads.
std::pair<uint8_t, uint32_t> rtas_view(const Lower& l, size_t offset) {
    const auto at = placed(l, offset);
    if (!at) throw Refused{"a ray-query site's structure view load is gone"};
    const auto it = l.scalar.find(*at);
    if (it == l.scalar.end()) throw Refused{"an untracked structure view load"};
    const resource::Address a = it->second;
    const auto& layout = l.x.native.layout;
    if (a.param >= layout.size()) throw Refused{"a structure view not in a table"};
    const auto rp = layout[a.param];
    if (rp.root != RootType::Table || a.dynamic != ir::kNone || a.offset % 32 != 0)
        throw Refused{"a structure view not at a fixed place of a table"};
    return {rp.slot, a.offset / 4};
}

// A structure view of a table: its number among the program's, and where it is.
struct TableView {
    uint32_t k = 0;
    uint8_t slot = 0;
    uint32_t dword = 0;
};

// The structure view site `s` traces, numbered among the distinct descriptors
// the program's sites trace from tables, in the order of the sites (a program may
// load one descriptor again before each walk; a view from the view heap has no
// number).
TableView table_view(const Lower& l, Synthetic s, const sites::Site& site) {
    const auto all = sites::program_of(s.site);
    if (!all) throw Refused{"a ray-query site not in the table"};
    std::vector<size_t> loads;
    std::vector<std::pair<uint8_t, uint32_t>> views;
    for (const sites::Site& other : all->second) {
        if (other.heap_view() || std::find(loads.begin(), loads.end(), other.view) != loads.end()) continue;
        loads.push_back(other.view);
        const auto view = rtas_view(l, other.view);
        const size_t k = size_t(std::find(views.begin(), views.end(), view) - views.begin());
        if (k >= size_t(sites::RTAS_VIEWS)) throw Refused{"more structure views in a program than structure slots"};
        if (other.view == site.view) return {uint32_t(k), view.first, view.second};
        if (k == views.size()) views.push_back(view);
    }
    throw Refused{"a structure view not among the program's"};
}

// The structure the view of site `s` names. A table's: the host's, bound at
// t<SLOT_RTAS + k> (table_view); the user-data dword tells the host which view
// that is. The view heap's: the host shows each structure the title's heap holds
// at the same place of its own, picked by the index the program computes, and
// says in the list of the views' shifts that the slot shows one (`shown`).
V structure(Lower& l, Synthetic s, const sites::Site& site, std::optional<V>& shown) {
    if (site.heap_view()) {
        const auto at = placed(l, site.view_load());
        if (!at) throw Refused{"a ray-query site's structure view load is gone"};
        const auto it = l.scalar.find(*at);
        const auto& layout = l.x.native.layout;
        if (it == l.scalar.end() || it->second.param >= layout.size() ||
            layout[it->second.param].root != RootType::ResourceHeap)
            throw Refused{"a structure view not from the view heap"};
        const auto& own = l.x.res.waterfall.loads;
        const bool per_lane = std::find(own.begin(), own.end(), *at) != own.end();
        const V index = l.heap_index(*at, 0, false);
        const V word = l.shift_at(index);
        shown = l.s.m.cmp(l.cur, pred::EQ, word, l.s.m.i32(SHOWS_STRUCTURE));
        l.s.flags |= flags::RAYTRACING_TIER_1_1;
        // (shape 16: a ray-tracing structure)
        return l.s.heap_handle(l.cur, index, false, per_lane, {16, 0});
    }
    const TableView v = table_view(l, s, site);
    l.host_word(RootType::Other, sites::USER_RTAS + v.k, v.slot, v.dword);
    return l.s.rtas_handle(uint8_t(sites::SLOT_RTAS + uint8_t(v.k)));
}

// The instance mask of the site's query, as `inst` (at E) reads it: the table's
// constant, or the low byte of the SGPR that holds it (the walk tests that byte).
V query_mask(Lower& l, const ir::Inst& inst, const sites::Site& site) {
    if ((site.mask & sites::MASK_SGPR) == 0) return l.s.m.i32(site.mask);
    const V v = l.i32_of(read_or(inst, ir::S(uint8_t(site.mask)), "an unread instance-mask register"));
    return l.s.m.bin(l.cur, Bin::And, v, l.s.m.i32(0xFF));
}

// TraceRayInline's flags: the constant flags, with the lane-flags register's as
// `inst` (at E) reads it where the site has one.
V trace_flags(Lower& l, const ir::Inst& inst, const sites::Site& site, V constant) {
    if (!site.lane_flags) return constant;
    const V v = l.i32_of(read_or(inst, ir::V(*site.lane_flags), "an unread lane-flags register"));
    return l.s.m.bin(l.cur, Bin::Or, constant, v);
}

// The structure site `s` traces against and its ray, as `inst` (at E) reads
// them.
Ray site_ray(Lower& l, const ir::Inst& inst, Synthetic s, const sites::Site& site) {
    std::optional<V> shown;
    const V handle = structure(l, s, site, shown);
    std::vector<V> bits;
    bits.reserve(8);
    for (const uint16_t r : site.ray) {
        const Value v = read_or(inst, sites::ray_reg(r), "an unread ray register");
        bits.push_back(l.i32_of(v));
    }
    V tmin_bits;
    if (site.tmin.kind == sites::Tmin::Const) {
        tmin_bits = l.s.m.i32(std::bit_cast<uint32_t>(site.tmin.value));
    } else {
        const Value v = read_or(inst, ir::V(site.tmin.reg), "an unread t min register");
        tmin_bits = l.i32_of(v);
    }
    bits.push_back(tmin_bits);
    std::vector<V> x;
    x.reserve(bits.size());
    for (const V b : bits) x.push_back(l.as_float(b));
    Ray r;
    r.handle = handle;
    r.tmax = x[0];
    r.origin = {x[1], x[2], x[3]};
    r.direction = {x[4], x[5], x[6]};
    r.tmin = x[7];
    // (as samples keep it: origin, direction, t min, t max)
    r.ray = {bits[1], bits[2], bits[3], bits[4], bits[5], bits[6], bits[7], bits[0]};
    r.shown = shown;
    return r;
}

std::vector<V> trace_args(V rq, V handle, V flags, V mask, const Ray& r) {
    std::vector<V> args{rq, handle, flags, mask};
    args.insert(args.end(), r.origin.begin(), r.origin.end());
    args.push_back(r.tmin);
    args.insert(args.end(), r.direction.begin(), r.direction.end());
    args.push_back(r.tmax);
    return args;
}

// The field registers' values from the query's getters (`committed`: the
// committed hit's, else the candidate's), in field slot order, in block `c`.
std::vector<V> query_fields(Lower& l, size_t c, V rq, bool committed) {
    const Ty i32t = l.s.t.i32;
    // (Candidate / Committed InstanceID, InstanceContributionToHitGroupIndex,
    // InstanceIndex, GeometryIndex, PrimitiveIndex)
    constexpr std::array<std::pair<uint32_t, uint32_t>, 5> ops = {{{202, 208}, {214, 215}, {201, 207}, {203, 209}, {204, 210}}};
    std::vector<V> out;
    out.reserve(ops.size());
    for (size_t slot = 0; slot < ops.size(); ++slot) {
        const uint32_t op = committed ? ops[slot].second : ops[slot].first;
        V v = l.s.op(c, "rayQuery_StateScalar.i32", Attr::ReadOnly, i32t, op, {rq});
        if (slot == 3) {
            // (the geometry's word holds its index from bit 8)
            const V eight = l.s.m.i32(8);
            v = l.s.m.bin(c, Bin::Shl, v, eight);
        }
        out.push_back(v);
    }
    return out;
}

// The triangle's barycentrics (`committed`: the committed hit's), in block `c`.
std::array<V, 2> query_barycentrics(Lower& l, size_t c, V rq, bool committed) {
    const Ty f32t = l.s.t.f32;
    const uint32_t op = committed ? 194 : 193;
    const V i = l.s.m.i8(0);
    const V j = l.s.m.i8(1);
    const V bi = l.s.op(c, "rayQuery_StateVector.f32", Attr::ReadOnly, f32t, op, {rq, i});
    const V bj = l.s.op(c, "rayQuery_StateVector.f32", Attr::ReadOnly, f32t, op, {rq, j});
    return {bi, bj};
}

// Three object-space corners, as nine floats in the order of the corner loads'
// elements, that stand in for the committed triangle's where the host has no copy
// of them, in block `c`: 0, A and B, where A and B complete the committed
// object-space ray direction's unit vector n to an orthonormal basis with
// A x B = n (Duff et al., "Building an Orthonormal Basis, Revisited", 2017).
// The title's normal from the corners p, q, r its three loads give is
// (p - q) x (r - q), here -A x (B - A) = -n: facing the ray's origin as a front
// face's does, which the title then turns by the hit kind. A direction of no
// length (or not finite) gives three zero corners.
std::array<V, 9> stand_in_corners(Lower& l, size_t c, V rq) {
    auto& m = l.s.m;
    const Ty f32t = l.s.t.f32;
    auto f = [&](float x) { return m.f32(std::bit_cast<uint32_t>(x)); };
    auto mul = [&](V a, V b) { return m.bin(c, Bin::Mul, a, b); };
    auto add = [&](V a, V b) { return m.bin(c, Bin::Add, a, b); };
    const V zero = f(0.0f), one = f(1.0f), minus_one = f(-1.0f);
    // (CommittedObjectRayDirection)
    std::array<V, 3> d;
    for (uint8_t k = 0; k < 3; ++k) {
        const V part = m.i8(k);
        d[k] = l.s.op(c, "rayQuery_StateVector.f32", Attr::ReadOnly, f32t, 212, {rq, part});
    }
    V length2 = mul(d[0], d[0]);
    for (size_t k = 1; k < 3; ++k) length2 = add(length2, mul(d[k], d[k]));
    const V positive = m.cmp(c, pred::OGT, length2, zero);
    const V finite = m.cmp(c, pred::OLT, length2, f(std::numeric_limits<float>::infinity()));
    const V valid = m.bin(c, Bin::And, positive, finite);
    const V least = f(1.0e-30f);
    const V small = m.cmp(c, pred::OLT, length2, least);
    const V safe = m.select(c, small, least, length2);
    // (Rsqrt)
    const V root = l.s.op(c, "unary.f32", Attr::ReadNone, f32t, 25, {safe});
    const V scale = m.select(c, valid, root, zero);
    std::array<V, 3> n;
    for (size_t k = 0; k < 3; ++k) n[k] = mul(m.select(c, valid, d[k], zero), scale);
    // sign = n.z >= 0 ? 1 : -1; a = -1 / (sign + n.z); b = n.x n.y a;
    // A = (1 + sign n.x^2 a, sign b, -sign n.x); B = (b, sign + n.y^2 a, -n.y)
    const V up = m.cmp(c, pred::OGE, n[2], zero);
    const V sign = m.select(c, up, one, minus_one);
    const V under = add(sign, n[2]);
    // (SDiv of floats: fdiv)
    const V a = m.bin(c, Bin::SDiv, minus_one, under);
    const V b = mul(mul(n[0], n[1]), a);
    const V ax = add(one, mul(sign, mul(mul(n[0], n[0]), a)));
    const V ay = mul(sign, b);
    const V az = m.bin(c, Bin::Sub, zero, mul(sign, n[0]));
    const V by = add(sign, mul(mul(n[1], n[1]), a));
    const V bz = m.bin(c, Bin::Sub, zero, n[1]);
    return {zero, zero, zero, ax, ay, az, b, by, bz};
}

// The committed triangle's corners in its bottom level's space, as nine floats
// in the order of the corner loads' elements, where query `rq` hit (from l.cur,
// which only such lanes reach): the host's copy of the bottom level's positions
// (the pool at SLOT_POOL: dword 0 the geometries G, dwords 1 to G each
// geometry's first triangle, dword G + 1 the triangles, then 36 bytes a
// triangle, its corners in the order of its indices), found through the
// instance array of the top level bound to structure view `view`
// (SLOT_INSTANCES: per instance index the copy's byte offset in the pool, all
// ones for none). Where there is none (an instance whose bottom level has no
// copy, a geometry or triangle past the copy's counts) the stand-in corners.
// Nothing is read unless the counts before it say it is in the copy. Ends in a
// block of its own.
std::array<V, 9> committed_corners(Lower& l, V rq, uint32_t view) {
    if (corners_told()) {
        const std::array<V, 9> told = told_corners(l.s, l.cur, rq);
        std::array<V, 9> out;
        for (size_t k = 0; k < 9; ++k) out[k] = told[CORNERS[k / 3] * 3 + k % 3];
        return out;
    }
    auto& m = l.s.m;
    const Ty i32t = l.s.t.i32, f32t = l.s.t.f32;
    const V array = l.s.root_uav_handle(uint8_t(sites::SLOT_INSTANCES + view));
    const V pool = l.s.root_uav_handle(sites::SLOT_POOL);
    const V undef = m.undef(i32t), align = m.i32(4), four = m.i32(4), one = m.i32(1);
    // (`n` floats at byte `at`)
    auto load = [&](size_t c, V handle, V at, uint32_t n) {
        const V mask = m.i8(uint8_t((1u << n) - 1));
        const V r = l.s.op(c, "rawBufferLoad.f32", Attr::ReadOnly, l.s.t.res_ret, 139, {handle, at, undef, mask, align});
        std::vector<V> out;
        for (uint32_t k = 0; k < n; ++k) out.push_back(m.extract(c, r, k));
        return out;
    };
    auto dword = [&](size_t c, V handle, V at) { return m.cast(c, Cast::Bitcast, load(c, handle, at, 1)[0], i32t); };
    // (byte `base` + 4 (`n` + `more`))
    auto word = [&](size_t c, V base, V n, uint32_t more) {
        const V k = m.bin(c, Bin::Add, n, m.i32(more));
        return m.bin(c, Bin::Add, base, m.bin(c, Bin::Mul, k, four));
    };
    const size_t instance = l.cur;
    const size_t header = m.new_block();
    const size_t extent = m.new_block();
    const size_t read = m.new_block();
    const size_t none = m.new_block();
    const size_t join = m.new_block();
    // The copy's offset: the instance array's dword of the committed instance
    // index.
    const V index = l.s.op(instance, "rayQuery_StateScalar.i32", Attr::ReadOnly, i32t, 207, {rq});
    const V copy = dword(instance, array, m.bin(instance, Bin::Mul, index, four));
    const V has = m.cmp(instance, pred::IULT, copy, m.i32(COPIES_END));
    m.terminate(instance, Term::cond_br(has, header, none));
    // Its geometries, the committed one among them.
    const V geometries = dword(header, pool, copy);
    const V geometry = l.s.op(header, "rayQuery_StateScalar.i32", Attr::ReadOnly, i32t, 209, {rq});
    const V in_geometries = m.cmp(header, pred::IULT, geometry, geometries);
    m.terminate(header, Term::cond_br(in_geometries, extent, none));
    // The geometry's first triangle and the end of its own (the next one's
    // first, or the copy's triangles), the committed one among them.
    const V bounds = l.s.op(extent, "rawBufferLoad.f32", Attr::ReadOnly, l.s.t.res_ret, 139,
                            {pool, word(extent, copy, geometry, 1), undef, m.i8(3), align});
    const V first = m.cast(extent, Cast::Bitcast, m.extract(extent, bounds, 0), i32t);
    const V end = m.cast(extent, Cast::Bitcast, m.extract(extent, bounds, 1), i32t);
    const V primitive = l.s.op(extent, "rayQuery_StateScalar.i32", Attr::ReadOnly, i32t, 210, {rq});
    const V triangles = m.bin(extent, Bin::Sub, end, first);
    const V in_triangles = m.cmp(extent, pred::IULT, primitive, triangles);
    // Its corners, after the 4 (G + 2) bytes of the counts.
    const V triangle = m.bin(extent, Bin::Add, first, primitive);
    const V at = m.bin(extent, Bin::Add, word(extent, copy, geometries, 2),
                       m.bin(extent, Bin::Mul, triangle, m.i32(TRIANGLE_BYTES)));
    const V below = m.cmp(extent, pred::IULE, at, m.i32(LAST_TRIANGLE));
    m.terminate(extent, Term::cond_br(m.bin(extent, Bin::And, in_triangles, below), read, none));
    std::array<std::vector<V>, 3> corners;
    for (uint32_t k = 0; k < 3; ++k) corners[k] = load(read, pool, m.bin(read, Bin::Add, at, m.i32(12 * k)), 3);
    m.terminate(read, Term::br(join));
    const std::array<V, 9> stand_in = stand_in_corners(l, none, rq);
    m.terminate(none, Term::br(join));
    l.cur = join;
    std::array<V, 9> out;
    for (size_t k = 0; k < 9; ++k) {
        out[k] = m.phi(join, f32t);
        m.set_phi(out[k], {{corners[CORNERS[k / 3]][k % 3], read}, {stand_in[k], none}});
    }
    return out;
}

// The committed field registers' dwords in field slot order, where query `rq`
// hit (from l.cur, which only such lanes reach): the five, and where the site
// gives extended fields the object-to-world matrix (CommittedObjectToWorld3x4,
// row by row) and the triangle's corners. Ends in l.cur.
std::vector<V> committed_fields(Lower& l, V rq, Synthetic s, const sites::Site& site) {
    std::vector<V> out = query_fields(l, l.cur, rq, true);
    if (!site.extended_fields()) return out;
    if (!site.needs_positions()) {
        out.resize(sites::EXTENDED_FIELD_REGS, l.s.m.i32(0));
        return out;
    }
    std::vector<V> floats;
    for (uint32_t row = 0; row < 3; ++row)
        for (uint8_t column = 0; column < 4; ++column) {
            const V a = l.s.m.i32(row);
            const V b = l.s.m.i8(column);
            floats.push_back(l.s.op(l.cur, "rayQuery_StateMatrix.f32", Attr::ReadOnly, l.s.t.f32, 188, {rq, a, b}));
        }
    for (const V v : committed_corners(l, rq, table_view(l, s, site).k)) floats.push_back(v);
    for (const V v : floats) out.push_back(l.as_int(v));
    return out;
}

// The query of site `s` in the lanes `guard` lets through. Ends in a block of
// its own (l.cur).
Traced ray_query(Lower& l, const ir::Inst& inst, Synthetic s, const sites::Site& site, std::optional<V> guard) {
    const Ray r = site_ray(l, inst, s, site);
    const Ty i1 = l.s.t.i1, i32t = l.s.t.i32, f32t = l.s.t.f32, void_ = l.s.t.void_;
    const V fls = l.s.m.bool_(false);
    const V no_t = l.s.m.f32(0);
    const V flags = l.s.m.i32(query_flags(site));
    const V mask = query_mask(l, inst, site);
    const V lane_flags = trace_flags(l, inst, site, flags);
    const auto gate = l.begin_guarded(guard);
    const size_t c = l.cur;
    const V valid = ray_valid(l, r);
    const Ray traced = traced_ray(l, r);
    const size_t trace = l.s.m.new_block();
    const size_t walk = l.s.m.new_block();
    const size_t done = l.s.m.new_block();
    const size_t join = l.s.m.new_block();
    l.s.m.terminate(c, Term::cond_br(valid, trace, join));
    const V rq = l.s.op(trace, "allocateRayQuery", Attr::NoUnwind, i32t, 178, {flags});
    l.s.op(trace, "rayQuery_TraceRayInline", Attr::NoUnwind, void_, 179,
           trace_args(rq, r.handle, lane_flags, mask, traced));
    l.s.m.terminate(trace, Term::br(walk));
    // The program commits no candidate: nothing to decide between the steps.
    const V more = l.s.op(walk, "rayQuery_Proceed.i1", Attr::NoUnwind, i1, 180, {rq});
    l.s.m.terminate(walk, Term::cond_br(more, walk, done));
    const V status = l.s.op(done, "rayQuery_StateScalar.i32", Attr::ReadOnly, i32t, 184, {rq});
    // (COMMITTED_TRIANGLE_HIT)
    const V one = l.s.m.i32(1);
    const V hit = l.s.m.cmp(done, pred::EQ, status, one);
    // Every committed getter is read only on a hit (ray_committed); a miss takes
    // 0 (a t no use reads, fields as the console's pointer 0 leaves them).
    const bool extended = site.extended_fields();
    std::vector<std::pair<V, V>> got;
    l.cur = done;
    if (site.needs_t() || extended) {
        const auto on_hit = l.begin_guarded(hit);
        // (CommittedRayT)
        if (site.needs_t()) got.emplace_back(l.s.op(l.cur, "rayQuery_StateScalar.f32", Attr::ReadOnly, f32t, 200, {rq}), no_t);
        if (extended) {
            got.emplace_back(l.s.op(l.cur, "rayQuery_StateScalar.i1", Attr::ReadOnly, i1, 192, {rq}), fls);
            for (const V v : query_barycentrics(l, l.cur, rq, true)) got.emplace_back(v, no_t);
            const V zero = l.s.m.i32(0);
            for (const V v : committed_fields(l, rq, s, site)) got.emplace_back(v, zero);
        }
        const std::vector<V> gotten = l.end_guarded(on_hit, got);
        for (size_t k = 0; k < got.size(); ++k) got[k].first = gotten[k];
    }
    const size_t end = l.cur;
    l.s.m.terminate(end, Term::br(join));
    l.cur = join;
    // (each joined with its value where the ray was not traced)
    got.insert(got.begin(), {hit, fls});
    for (auto& [v, none] : got) {
        const V phi = l.s.m.phi(join, l.s.m.type_of(v));
        l.s.m.set_phi(phi, {{v, end}, {none, c}});
        v = phi;
    }
    const auto out = l.end_guarded(gate, got);
    Traced q{out[0], std::nullopt, std::nullopt, std::nullopt, {}};
    size_t next = 1;
    if (site.needs_t()) q.t = out[next++];
    if (extended) {
        q.front = out[next];
        q.bary = std::array<V, 2>{out[next + 1], out[next + 2]};
        q.committed.assign(out.begin() + ptrdiff_t(next + 3), out.end());
    }
    return q;
}

// Adds 1 to cell `cell` of site `s`'s counts, in block `block`.
void body_count(Lower& l, size_t block, Synthetic s, uint32_t cell) {
    const Ty i32t = l.s.t.i32;
    const V h = l.s.root_uav_handle(sites::SLOT_RT_COUNTS);
    const V zero = l.s.m.i32(0);
    const V one = l.s.m.i32(1);
    const V byte = l.s.m.i32((s.site * 4 + cell) * 4);
    const V iu = l.s.m.undef(i32t);
    l.s.op(block, "atomicBinOp.i32", Attr::NoUnwind, i32t, 78, {h, zero, byte, iu, iu, one});
}

// A site with a candidate body, at E: allocates its query and traces the ray
// in the lanes of the guard whose ray is valid; diagnostics builds count them.
void ray_trace(Lower& l, const ir::Inst& inst, size_t b, size_t i, Synthetic s, const sites::Site& site) {
    const auto guard = l.guard(b, i);
    const Ray r = site_ray(l, inst, s, site);
    const Ty i32t = l.s.t.i32, void_ = l.s.t.void_;
    const size_t c = l.cur;
    const V flags = l.s.m.i32(query_flags(site));
    const V mask = query_mask(l, inst, site);
    const V lane_flags = trace_flags(l, inst, site, flags);
    const V rq = l.s.op(c, "allocateRayQuery", Attr::NoUnwind, i32t, 178, {flags});
    const V valid = ray_valid(l, r);
    const Ray ray = traced_ray(l, r);
    const V traced = guard ? l.s.m.bin(c, Bin::And, *guard, valid) : valid;
    const size_t trace = l.s.m.new_block();
    const size_t join = l.s.m.new_block();
    l.s.m.terminate(c, Term::cond_br(traced, trace, join));
    l.s.op(trace, "rayQuery_TraceRayInline", Attr::NoUnwind, void_, 179,
           trace_args(rq, r.handle, lane_flags, mask, ray));
    if (sites::counted()) body_count(l, trace, s, 0);
    l.s.m.terminate(trace, Term::br(join));
    l.cur = join;
    l.ray_queries.insert_or_assign(s.site, OpenQuery{rq, traced, r.ray});
}

// The query of a site with a candidate body (its Trace came first: E
// dominates the loop).
const OpenQuery& open_query(const Lower& l, Synthetic s) {
    const auto it = l.ray_queries.find(s.site);
    if (it == l.ray_queries.end()) throw Refused{"a ray query used before its trace"};
    return it->second;
}

// At the loop head: the proceed flag, 1 where the query has a candidate (in
// the lanes that traced), else 0, in every lane; diagnostics builds count the
// candidates.
void ray_proceed(Lower& l, const ir::Inst& inst, Synthetic s) {
    const OpenQuery q = open_query(l, s);
    const Ty i1 = l.s.t.i1, i32t = l.s.t.i32;
    const size_t c = l.cur;
    const size_t step = l.s.m.new_block();
    const size_t join = l.s.m.new_block();
    l.s.m.terminate(c, Term::cond_br(q.traced, step, join));
    const V more = l.s.op(step, "rayQuery_Proceed.i1", Attr::NoUnwind, i1, 180, {q.rq});
    const V fls = l.s.m.bool_(false);
    std::vector<std::pair<V, size_t>> into{{fls, c}, {more, step}};
    if (sites::counted()) {
        const size_t count = l.s.m.new_block();
        l.s.m.terminate(step, Term::cond_br(more, count, join));
        body_count(l, count, s, 1);
        l.s.m.terminate(count, Term::br(join));
        into.emplace_back(more, count);
    } else {
        l.s.m.terminate(step, Term::br(join));
    }
    l.cur = join;
    const V phi = l.s.m.phi(join, i1);
    l.s.m.set_phi(phi, std::move(into));
    const V flag = l.s.m.cast(join, Cast::ZExt, phi, i32t);
    l.write_placed(inst, s.proceed(), flag, std::nullopt);
}

bool bary(Meaning m) { return m == Meaning::BaryI || m == Meaning::BaryJ; }

// Whether this lane's query has a candidate: the proceed flag Proceed wrote,
// nonzero (in the current block).
V proceeded(Lower& l, const ir::Inst& inst, Synthetic s) {
    const V flag = l.i32_of(read_or(inst, s.proceed(), "an unread proceed flag"));
    const V zero = l.s.m.i32(0);
    return l.s.m.cmp(l.cur, pred::NE, flag, zero);
}

// At P', under the guard: the candidate registers and the candidate's field
// registers.
void ray_candidate(Lower& l, const ir::Inst& inst, size_t b, size_t i, Synthetic s, const sites::Site& site) {
    if (!site.body) throw Refused{"a candidate at a site without a body"};
    const sites::Body& body = *site.body;
    const V rq = open_query(l, s).rq;
    const Ty i1 = l.s.t.i1, f32t = l.s.t.f32;
    const auto guard = l.guard(b, i);
    // Only where this lane's Proceed gave a candidate: the
    // branch into the body keeps EXEC, so finished lanes (and lanes that never
    // traced) run it too, and a candidate getter there reads the instance
    // through an undefined node pointer.
    const V more = proceeded(l, inst, s);
    const auto gate = l.begin_guarded(guard ? l.s.m.bin(l.cur, Bin::And, *guard, more) : more);
    const size_t c = l.cur;
    const V zero = l.s.m.i32(0);
    const V t = l.s.op(c, "rayQuery_StateScalar.f32", Attr::ReadOnly, f32t, 199, {rq});
    const V front = l.s.op(c, "rayQuery_StateScalar.i1", Attr::ReadOnly, i1, 191, {rq});
    std::optional<std::array<V, 2>> bc;
    if (std::any_of(body.candidates.begin(), body.candidates.end(), [](const auto& o) { return bary(o.second); }))
        bc = query_barycentrics(l, c, rq, false);
    std::vector<Reg> regs;
    std::vector<std::pair<V, V>> values;
    for (const auto& [reg, meaning] : body.candidates) {
        V v;
        switch (meaning) {
            case Meaning::T: v = l.as_int(t); break;
            case Meaning::HitKind: v = hit_kind(l, c, front); break;
            case Meaning::Hit:
            case Meaning::Instance: v = l.s.m.i32(1); break;
            case Meaning::BaryI:
            case Meaning::BaryJ:
                if (!bc) throw Refused{"barycentrics not read"};
                v = l.as_int(meaning == Meaning::BaryI ? (*bc)[0] : (*bc)[1]);
                break;
            case Meaning::Zero: v = zero; break;
            case Meaning::Facing: {
                const V plus = l.s.m.f32(std::bit_cast<uint32_t>(1.0f));
                const V minus = l.s.m.f32(std::bit_cast<uint32_t>(-1.0f));
                v = l.as_int(l.s.m.select(c, front, plus, minus));
                break;
            }
            default: throw Refused{"a candidate register the query cannot give"};
        }
        regs.push_back(ir::V(reg));
        values.emplace_back(v, zero);
    }
    const auto fields_regs = s.candidate_fields();
    const auto fields = query_fields(l, c, rq, false);
    for (size_t k = 0; k < std::min(fields_regs.size(), fields.size()); ++k) {
        regs.push_back(fields_regs[k]);
        values.emplace_back(fields[k], zero);
    }
    const auto out = l.end_guarded(gate, values);
    for (size_t k = 0; k < std::min(regs.size(), out.size()); ++k) l.write_placed(inst, regs[k], out[k], guard);
    // The scalar candidates: the instance's pointer 1 (not 0), a node's offset 0
    // (only listed loads' addresses, which the field registers replace, are made
    // of it).
    for (const auto& [reg, meaning] : body.scalars)
        l.write_placed(inst, ir::S(reg), l.s.m.i32(meaning == Meaning::Instance ? 1 : 0), std::nullopt);
}

// At J: CommitNonOpaqueTriangleHit where the decision register holds the
// commit value, under J's guard; diagnostics builds count the commits.
void ray_commit(Lower& l, const ir::Inst& inst, size_t b, size_t i, Synthetic s, const sites::Site& site) {
    if (!site.body) throw Refused{"a commit at a site without a body"};
    const sites::Body& body = *site.body;
    const V rq = open_query(l, s).rq;
    const Ty void_ = l.s.t.void_;
    const auto guard = l.guard(b, i);
    const Value dv = read_or(inst, ir::V(body.decision), "an unread decision register");
    const V d = l.i32_of(dv);
    const size_t c = l.cur;
    const uint8_t p = body.commit.kind == sites::Commit::Eq ? pred::EQ : pred::NE;
    const V want = l.s.m.i32(body.commit.value);
    V yes = l.s.m.cmp(c, p, d, want);
    // (not in lanes whose query had no candidate: they ran the body too)
    yes = l.s.m.bin(c, Bin::And, proceeded(l, inst, s), yes);
    if (guard) yes = l.s.m.bin(c, Bin::And, *guard, yes);
    const size_t commit = l.s.m.new_block();
    const size_t join = l.s.m.new_block();
    l.s.m.terminate(c, Term::cond_br(yes, commit, join));
    l.s.op(commit, "rayQuery_CommitNonOpaqueTriangleHit", Attr::NoUnwind, void_, 182, {rq});
    if (sites::counted()) body_count(l, commit, s, 2);
    l.s.m.terminate(commit, Term::br(join));
    l.cur = join;
}

// A site with a candidate body, at X': where it hit, the lane's sample
// (SAMPLES_AT) if it is among the first: `record` (the ray, the committed
// hit's t, instance index, instance ID, geometry, primitive and front face,
// two dwords 0).
void body_sample(Lower& l, Synthetic s, V hit, const std::vector<V>& record) {
    const Ty i32t = l.s.t.i32, void_ = l.s.t.void_;
    const size_t c = l.cur;
    const uint32_t area = sites::SAMPLES_AT + s.site * sites::SITE_SAMPLES;
    const size_t take = l.s.m.new_block();
    const size_t store = l.s.m.new_block();
    const size_t join = l.s.m.new_block();
    l.s.m.terminate(c, Term::cond_br(hit, take, join));
    const V h = l.s.root_uav_handle(sites::SLOT_RT_COUNTS);
    const V iu = l.s.m.undef(i32t);
    const V zero = l.s.m.i32(0);
    const V one = l.s.m.i32(1);
    const V four = l.s.m.i32(4);
    const V counter = l.s.m.i32(area * 4);
    const V n = l.s.op(take, "atomicBinOp.i32", Attr::NoUnwind, i32t, 78, {h, zero, counter, iu, iu, one});
    const V limit = l.s.m.i32(sites::SAMPLES_KEPT);
    const V room = l.s.m.cmp(take, pred::IULT, n, limit);
    l.s.m.terminate(take, Term::cond_br(room, store, join));
    const V stride = l.s.m.i32(sites::SAMPLE_DWORDS);
    const V first = l.s.m.i32(area + 1);
    V at = l.s.m.bin(store, Bin::Mul, n, stride);
    at = l.s.m.bin(store, Bin::Add, first, at);
    at = l.s.m.bin(store, Bin::Mul, at, four);
    const V mask = l.s.m.i8(0xF);
    const V align = l.s.m.i32(4);
    for (size_t q = 0; q * 4 < record.size(); ++q) {
        const V off = l.s.m.i32(uint32_t(16 * q));
        const V byte = l.s.m.bin(store, Bin::Add, at, off);
        std::vector<V> args{h, byte, iu};
        for (size_t k = q * 4; k < std::min(record.size(), q * 4 + 4); ++k) args.push_back(record[k]);
        args.push_back(mask);
        args.push_back(align);
        l.s.op(store, "rawBufferStore.i32", Attr::NoUnwind, void_, 140, std::move(args));
    }
    l.s.m.terminate(store, Term::br(join));
    l.cur = join;
}

// At X', under the guard: the outputs and the committed field registers from
// the committed hit, in lanes that traced; a miss elsewhere. Diagnostics
// builds count the hits and keep samples of them.
void ray_committed(Lower& l, const ir::Inst& inst, size_t b, size_t i, Synthetic s, const sites::Site& site) {
    const OpenQuery q = open_query(l, s);
    const Ty i1 = l.s.t.i1, i32t = l.s.t.i32, f32t = l.s.t.f32;
    const auto guard = l.guard(b, i);
    const size_t c = l.cur;
    const V run = guard ? l.s.m.bin(c, Bin::And, *guard, q.traced) : q.traced;
    const auto gate = l.begin_guarded(run);
    const size_t d = l.cur;
    const V status = l.s.op(d, "rayQuery_StateScalar.i32", Attr::ReadOnly, i32t, 184, {q.rq});
    // (COMMITTED_TRIANGLE_HIT)
    const V one = l.s.m.i32(1);
    const V hit0 = l.s.m.cmp(d, pred::EQ, status, one);
    // The committed hit's getters only where the query
    // committed a hit: on a miss the committed instance and triangle are
    // undefined, and the instance getters read the instance's node through a
    // pointer that names nothing (a card fault where that address is
    // unmapped). A miss takes the miss values below.
    const auto on_hit = l.begin_guarded(hit0);
    const size_t h = l.cur;
    const V t0 = l.s.op(h, "rayQuery_StateScalar.f32", Attr::ReadOnly, f32t, 200, {q.rq});
    const V front0 = l.s.op(h, "rayQuery_StateScalar.i1", Attr::ReadOnly, i1, 192, {q.rq});
    const bool needs_bary =
        std::any_of(site.outputs.begin(), site.outputs.end(), [](const auto& o) { return bary(o.second); });
    std::optional<std::array<V, 2>> bc;
    if (needs_bary) bc = query_barycentrics(l, h, q.rq, true);
    // (for the samples: the geometry index itself)
    const V geometry0 = l.s.op(h, "rayQuery_StateScalar.i32", Attr::ReadOnly, i32t, 209, {q.rq});
    // (the matrix and the corners may end in a block of their own)
    const auto fields0 = committed_fields(l, q.rq, s, site);
    const V fls = l.s.m.bool_(false);
    const V zero = l.s.m.i32(0);
    const V no_t = l.s.m.f32(0);
    // (each with its miss value: t and barycentrics 0.0, the others 0 or false)
    std::vector<std::pair<V, V>> got{{t0, no_t}, {front0, fls}, {geometry0, zero}};
    if (bc)
        for (const V v : *bc) got.emplace_back(v, no_t);
    for (const V v : fields0) got.emplace_back(v, zero);
    const std::vector<V> gotten = l.end_guarded(on_hit, got);
    std::vector<std::pair<V, V>> values{{hit0, fls}};
    for (size_t k = 0; k < gotten.size(); ++k) values.emplace_back(gotten[k], got[k].second);
    const auto out = l.end_guarded(gate, values);
    const size_t j = l.cur;
    const V hit = out[0];
    const V t = l.as_int(out[1]);
    const V front = out[2];
    const V geometry = out[3];
    const size_t nb = needs_bary ? 2 : 0;
    std::vector<V> bv;
    for (size_t k = 4; k < 4 + nb; ++k) bv.push_back(l.as_int(out[k]));
    std::vector<V> fields;
    for (size_t k = 4 + nb; k < out.size(); ++k) fields.push_back(l.s.m.select(j, hit, out[k], zero));
    const V kind = hit_kind(l, j, front);
    std::vector<Reg> regs;
    std::vector<V> vals;
    for (const auto& [reg, meaning] : site.outputs) {
        auto at_e = [&]() {
            const Value v = read_or(inst, ir::V(reg), "an unread output register");
            return l.i32_of(v);
        };
        V v;
        switch (meaning) {
            case Meaning::Hit:
            case Meaning::Instance: v = l.s.m.select(j, hit, one, zero); break;
            case Meaning::Zero: v = zero; break;
            case Meaning::CommittedTOrEntry: {
                const V e = at_e();
                v = l.s.m.select(j, hit, t, e);
                break;
            }
            case Meaning::HitKind: {
                const V e = at_e();
                v = l.s.m.select(j, hit, kind, e);
                break;
            }
            case Meaning::BaryI:
            case Meaning::BaryJ: {
                const V e = at_e();
                const V bvv = bv[meaning == Meaning::BaryJ ? 1 : 0];
                v = l.s.m.select(j, hit, bvv, e);
                break;
            }
            case Meaning::Stack: v = at_e(); break;
            default: throw Refused{"an output the committed hit cannot give"};
        }
        regs.push_back(ir::V(reg));
        vals.push_back(v);
    }
    for (const Reg r : s.committed_fields()) regs.push_back(r);
    vals.insert(vals.end(), fields.begin(), fields.end());
    if (sites::counted()) {
        const size_t count = l.s.m.new_block();
        const size_t after = l.s.m.new_block();
        l.s.m.terminate(j, Term::cond_br(hit, count, after));
        body_count(l, count, s, 3);
        l.s.m.terminate(count, Term::br(after));
        l.cur = after;
        if (s.site < sites::SAMPLE_SITES) {
            const V front_i = l.s.m.cast(after, Cast::ZExt, front, i32t);
            const V index = fields[2], id = fields[0], primitive = fields[4];
            const V geometry_hit = l.s.m.select(after, hit, geometry, zero);
            const V none = l.s.m.i32(0);
            std::vector<V> record(q.ray.begin(), q.ray.end());
            for (const V v : {t, index, id, geometry_hit, primitive, front_i, none, none}) record.push_back(v);
            body_sample(l, s, hit, record);
        }
    }
    for (size_t k = 0; k < std::min(regs.size(), vals.size()); ++k) l.write_placed(inst, regs[k], vals[k], guard);
}

}  // namespace

// A synthetic instruction of the ray-query sites.
void Lower::synthetic(const ir::Inst& inst, size_t b, size_t i, sites::Synthetic syn) {
    const sites::Site* site = sites::site(syn.site);
    if (!site) throw Refused{"a ray-query site not in the table"};
    // (the candidate body is lowered by now: the two host waves of a 64-lane
    // wave go round its loop on their own, so they cannot meet in it)
    if ((syn.kind == sites::Kind::Commit || syn.kind == sites::Kind::Committed) && halves && !meets.empty()) {
        const std::vector<bool> inside = sites::candidate_loops(x.p);
        for (const size_t m : meets)
            if (m < inside.size() && inside[m]) throw Refused{"a meeting of the two host waves in a ray query's candidate loop"};
    }
    switch (syn.kind) {
        case sites::Kind::Init: {
            const V zero = s.m.i32(0);
            for (const Reg r : syn.spares()) write_placed(inst, r, zero, std::nullopt);
            return;
        }
        case sites::Kind::Query: {
            const auto guard = this->guard(b, i);
            const Traced q = ray_query(*this, inst, syn, *site, guard);
            for (const auto& [reg, meaning] : site->outputs) {
                const V v = output(*this, inst, reg, meaning, q);
                write_placed(inst, ir::V(reg), v, guard);
            }
            const auto fields = syn.committed_fields();
            for (size_t k = 0; k < std::min(fields.size(), q.committed.size()); ++k)
                write_placed(inst, fields[k], q.committed[k], guard);
            return;
        }
        case sites::Kind::Trace: ray_trace(*this, inst, b, i, syn, *site); return;
        case sites::Kind::Proceed: ray_proceed(*this, inst, syn); return;
        case sites::Kind::Candidate: ray_candidate(*this, inst, b, i, syn, *site); return;
        case sites::Kind::Commit: ray_commit(*this, inst, b, i, syn, *site); return;
        case sites::Kind::Committed: ray_committed(*this, inst, b, i, syn, *site); return;
    }
}

}  // namespace vicious::shader::emit

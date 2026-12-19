// The synthetic instructions of the ray-query sites as inline DXIL ray
// queries, and the counting of the sites with a candidate body.
//
// The query of a site without a candidate body, under the instruction's lane
// guard:
//
//   ray valid (no NaN among t min, t max, origin, direction; t min <= t max):
//       q = AllocateRayQuery(flags); TraceRayInline(q, structure, flags, mask, ray)
//       while Proceed(q) {}      (triangles only, all opaque: no candidate to look at)
//       hit = CommittedStatus(q) == triangle
//       t = CommittedRayT(q)    (when an output gives it)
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
//   J (Commit):         where the decision register holds a commit value:
//                       CommitNonOpaqueTriangleHit(q)        -> P
//   X' (Committed):     outputs and committed fields from q's committed getters, the
//                       outputs' values at E where it missed -> X
#include <algorithm>
#include <bit>
#include <optional>
#include <vector>

#include "shader/emit/env.h"
#include "shader/emit/lower.h"

namespace vicious::shader::emit {

using resource::RootType;
using sites::Meaning;
using sites::Synthetic;
using rayquery::OpenQuery;

namespace {

constexpr uint32_t SKIP_TRIANGLES = 0x100;
constexpr uint32_t SKIP_PROCEDURAL_PRIMITIVES = 0x200;

// A site's ray flags as the query is made with them (VICIOUS_RAY_TRIANGLES_ONLY).
uint32_t query_flags(uint32_t flags) {
    if (ray_triangles_only_on() && (flags & SKIP_TRIANGLES) == 0) return flags | SKIP_PROCEDURAL_PRIMITIVES;
    return flags;
}

// What ray_query gives.
struct Traced {
    // Whether it hit (false in lanes it does not run).
    V hit;
    // The committed t (0 where it did not hit), when the site gives it.
    std::optional<V> t;
};

// A site's structure and ray (site_ray).
struct Ray {
    V handle, tmax;
    std::array<V, 3> origin, direction;
    V tmin;
    // As dwords: origin, direction, t min, t max.
    std::array<V, 8> ray;
};

Value read_or(const ir::Inst& inst, Reg r, Why why) {
    const Value v = inst.read(r);
    if (v == ir::kNone) throw Refused{why};
    return v;
}

// The value of output `reg` with this meaning after the query: `hit` and the
// committed t (when the site gives it), the register's value at E read from
// `inst`.
V output(Lower& l, const ir::Inst& inst, uint8_t reg, Meaning meaning, V hit, std::optional<V> t) {
    const V one = l.s.m.i32(1);
    const V zero = l.s.m.i32(0);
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
        default: throw Refused{"an output a query without a candidate body cannot give"};
    }
}

// Whether the ray is valid: every input ordered, t min <= t max (in l.cur).
V ray_valid(Lower& l, V tmin, V tmax, const std::array<V, 3>& origin, const std::array<V, 3>& direction) {
    const size_t c = l.cur;
    V valid = l.s.m.cmp(c, pred::OLE, tmin, tmax);
    for (const auto* part : {&origin, &direction}) {
        for (const V v : *part) {
            const V ordered = l.s.m.cmp(c, pred::ORD, v, v);
            valid = l.s.m.bin(c, Bin::And, valid, ordered);
        }
    }
    return valid;
}

// The ray `r` as it is traced (in l.cur), its validity asked of the title's
// own values first: with VICIOUS_RAY_TMIN_ZERO its t min at least +0. A
// negative or denormal t min makes the ray invalid on the host, where the
// console traces it from 0. Decided on the bits, so a host that flushes
// denormals in compares does the same.
Ray traced_ray(Lower& l, const Ray& r) {
    if (!ray_tmin_zero_on()) return r;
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

// The root parameter slot and table dword of the structure view the scalar
// load at `offset` reads.
std::pair<uint8_t, uint32_t> rtas_view(Lower& l, size_t offset) {
    std::optional<Site> at;
    for (size_t b = 0; b < l.x.p.blocks.size() && !at; ++b) {
        const auto& insts = l.x.p.blocks[b].insts;
        for (size_t i = 0; i < insts.size(); ++i) {
            if (insts[i].machine.offset == offset) {
                at = Site{b, i};
                break;
            }
        }
    }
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

// The structure site `s` traces against and its ray, as `inst` (at E) reads
// them.
Ray site_ray(Lower& l, const ir::Inst& inst, Synthetic s, const sites::Site& site) {
    const auto k = sites::view_slot(s.site);
    if (!k) throw Refused{"a ray-query site not in the table"};
    if (*k >= uint32_t(sites::RTAS_VIEWS)) throw Refused{"more structure views in a program than structure slots"};
    // The structure the site's view names: the host's, bound at
    // t<SLOT_RTAS + k>; the user-data dword tells the host which view that is.
    const auto [slot, dword] = rtas_view(l, site.view);
    l.host_word(RootType::Other, sites::USER_RTAS + *k, slot, dword);
    const V handle = l.s.rtas_handle(uint8_t(sites::SLOT_RTAS + uint8_t(*k)));
    std::vector<V> bits;
    bits.reserve(8);
    for (const uint8_t r : site.ray) {
        const Value v = read_or(inst, ir::V(r), "an unread ray register");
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

// The query of site `s` in the lanes `guard` lets through. Ends in a block of
// its own (l.cur).
Traced ray_query(Lower& l, const ir::Inst& inst, Synthetic s, const sites::Site& site, std::optional<V> guard) {
    const Ray r = site_ray(l, inst, s, site);
    const Ty i1 = l.s.t.i1, i32t = l.s.t.i32, f32t = l.s.t.f32, void_ = l.s.t.void_;
    const V fls = l.s.m.bool_(false);
    const V no_t = l.s.m.f32(0);
    const auto gate = l.begin_guarded(guard);
    const size_t c = l.cur;
    const V valid = ray_valid(l, r.tmin, r.tmax, r.origin, r.direction);
    const Ray traced = traced_ray(l, r);
    const size_t trace = l.s.m.new_block();
    const size_t walk = l.s.m.new_block();
    const size_t done = l.s.m.new_block();
    const size_t join = l.s.m.new_block();
    l.s.m.terminate(c, Term::cond_br(valid, trace, join));
    const V flags = l.s.m.i32(query_flags(site.flags));
    const V rq = l.s.op(trace, "allocateRayQuery", Attr::NoUnwind, i32t, 178, {flags});
    const V mask = l.s.m.i32(site.mask);
    l.s.op(trace, "rayQuery_TraceRayInline", Attr::NoUnwind, void_, 179,
           trace_args(rq, r.handle, flags, mask, traced));
    l.s.m.terminate(trace, Term::br(walk));
    // Every candidate is an opaque triangle: nothing to decide between the steps.
    const V more = l.s.op(walk, "rayQuery_Proceed.i1", Attr::NoUnwind, i1, 180, {rq});
    l.s.m.terminate(walk, Term::cond_br(more, walk, done));
    const V status = l.s.op(done, "rayQuery_StateScalar.i32", Attr::ReadOnly, i32t, 184, {rq});
    // (COMMITTED_TRIANGLE_HIT)
    const V one = l.s.m.i32(1);
    const V hit = l.s.m.cmp(done, pred::EQ, status, one);
    // (CommittedRayT, with the guards read only on a hit as every committed
    // getter: ray_committed; a miss's t is 0.0, which no use reads)
    size_t end = done;
    std::optional<V> t;
    if (site.needs_t()) {
        if (ray_query_guards_on()) {
            const size_t read = l.s.m.new_block();
            const size_t after = l.s.m.new_block();
            l.s.m.terminate(done, Term::cond_br(hit, read, after));
            const V got = l.s.op(read, "rayQuery_StateScalar.f32", Attr::ReadOnly, f32t, 200, {rq});
            l.s.m.terminate(read, Term::br(after));
            const V phi_got = l.s.m.phi(after, f32t);
            l.s.m.set_phi(phi_got, {{got, read}, {no_t, done}});
            end = after;
            t = phi_got;
        } else {
            t = l.s.op(done, "rayQuery_StateScalar.f32", Attr::ReadOnly, f32t, 200, {rq});
        }
    }
    l.s.m.terminate(end, Term::br(join));
    l.cur = join;
    const V phi = l.s.m.phi(join, i1);
    l.s.m.set_phi(phi, {{hit, end}, {fls, c}});
    std::vector<std::pair<V, V>> values{{phi, fls}};
    if (t) {
        const V phi_t = l.s.m.phi(join, f32t);
        l.s.m.set_phi(phi_t, {{*t, end}, {no_t, c}});
        values.emplace_back(phi_t, no_t);
    }
    const auto out = l.end_guarded(gate, values);
    Traced q{out[0], std::nullopt};
    if (t) q.t = out[1];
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
    const V flags = l.s.m.i32(query_flags(site.flags));
    const V rq = l.s.op(c, "allocateRayQuery", Attr::NoUnwind, i32t, 178, {flags});
    const V valid = ray_valid(l, r.tmin, r.tmax, r.origin, r.direction);
    const Ray ray = traced_ray(l, r);
    const V traced = guard ? l.s.m.bin(c, Bin::And, *guard, valid) : valid;
    const size_t trace = l.s.m.new_block();
    const size_t join = l.s.m.new_block();
    l.s.m.terminate(c, Term::cond_br(traced, trace, join));
    const V mask = l.s.m.i32(site.mask);
    l.s.op(trace, "rayQuery_TraceRayInline", Attr::NoUnwind, void_, 179,
           trace_args(rq, r.handle, flags, mask, ray));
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

// The hit kind of a triangle hit: 0xFE front face, 0xFF back face.
V hit_kind(Lower& l, size_t c, V front) {
    const V f = l.s.m.i32(0xFE);
    const V k = l.s.m.i32(0xFF);
    return l.s.m.select(c, front, f, k);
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
    // With the guards only where this lane's Proceed gave a candidate: the
    // branch into the body keeps EXEC, so finished lanes (and lanes that never
    // traced) run it too, and a candidate getter there reads the instance
    // through an undefined node pointer.
    std::optional<V> only = guard;
    if (ray_query_guards_on()) {
        const V more = proceeded(l, inst, s);
        only = guard ? l.s.m.bin(l.cur, Bin::And, *guard, more) : more;
    }
    const auto gate = l.begin_guarded(only);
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
            case Meaning::CommittedTOrEntry: throw Refused{"a candidate register the query cannot give"};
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
    // (with the guards not in lanes whose query had no candidate: they ran
    // the body too)
    if (ray_query_guards_on()) yes = l.s.m.bin(c, Bin::And, proceeded(l, inst, s), yes);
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
    // With the guards the committed hit's getters only where the query
    // committed a hit: on a miss the committed instance and triangle are
    // undefined, and the instance getters read the instance's node through a
    // pointer that names nothing (a card fault where that address is
    // unmapped). A miss takes the miss values below.
    const auto on_hit = l.begin_guarded(ray_query_guards_on() ? std::optional<V>(hit0) : std::nullopt);
    const size_t h = l.cur;
    const V t0 = l.s.op(h, "rayQuery_StateScalar.f32", Attr::ReadOnly, f32t, 200, {q.rq});
    const V front0 = l.s.op(h, "rayQuery_StateScalar.i1", Attr::ReadOnly, i1, 192, {q.rq});
    const bool needs_bary =
        std::any_of(site.outputs.begin(), site.outputs.end(), [](const auto& o) { return bary(o.second); });
    std::optional<std::array<V, 2>> bc;
    if (needs_bary) bc = query_barycentrics(l, h, q.rq, true);
    const auto fields0 = query_fields(l, h, q.rq, true);
    // (for the samples: the geometry index itself)
    const V geometry0 = l.s.op(h, "rayQuery_StateScalar.i32", Attr::ReadOnly, i32t, 209, {q.rq});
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
            case Meaning::T: throw Refused{"an output the committed hit cannot give"};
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
    switch (syn.kind) {
        case sites::Kind::Init: {
            const V zero = s.m.i32(0);
            for (uint8_t k = 0; k < sites::SPARES; ++k) write_placed(inst, ir::V(syn.spare + k), zero, std::nullopt);
            return;
        }
        case sites::Kind::Query: {
            const auto guard = this->guard(b, i);
            const Traced q = ray_query(*this, inst, syn, *site, guard);
            for (const auto& [reg, meaning] : site->outputs) {
                const V v = output(*this, inst, reg, meaning, q.hit, q.t);
                write_placed(inst, ir::V(reg), v, guard);
            }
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

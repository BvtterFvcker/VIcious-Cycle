// A mesh program's own counts in place of the declared maxima: the
// lowering's side (meshcounts.h).
#include "shader/emit/meshcounts.h"

#include <string_view>

namespace vicious::shader::emit {

namespace cell = mesh_report_cell;
using meshexact::MeshExact;

// Whether the count call and the culls wait for the plan's block
// (VICIOUS_MESH_EXACT=1 and a plan that holds). First drops a plan whose
// block lies behind a branch a stripped form left out, or not every lane
// runs.
bool Lower::mesh_exact_live() {
    if (mesh_plan) {
        Why why = nullptr;
        if (mesh_plan->block < inner.size() && inner[mesh_plan->block].has_value())
            why = "gone region";
        else if (!all_lanes(mesh_plan->block))
            why = "not every lane";
        if (why) {
            mesh_plan.reset();
            mesh_class = why;
        }
    }
    return mesh_mode == MeshExact::Live && mesh_plan.has_value();
}

// The count call was made in DXIL block `block`.
void Lower::mesh_counted(size_t block) {
    mesh_call = block;
    mesh_shape.count_calls += 1;
}

// An output write was made in the current block: 0 a vertex output, 1 a
// primitive output, 2 indices.
void Lower::mesh_wrote(uint8_t kind) {
    mesh_writes.push_back(cur);
    switch (kind) {
        case 0:
            mesh_shape.vertex_stores += 1;
            break;
        case 1:
            mesh_shape.primitive_stores += 1;
            break;
        default:
            mesh_shape.index_writes += 1;
    }
}

namespace {

// The report buffer's handle and this group's bucket's first byte, made once
// in the entry block.
std::pair<V, V> mesh_report_at(Lower& l) {
    if (l.mesh_report) return *l.mesh_report;
    const size_t e = l.s.entry;
    const V h = l.s.mesh_report_handle(e);
    const Val group = l.compute_id("groupId.i32", 94, 0);
    if (group.kind != Val::I32) throw ir::Panic{"a group id is a value"};
    const V mask = l.s.m.i32(MESH_REPORT_BUCKETS - 1);
    const V bucket = l.s.m.bin(e, Bin::And, group.v, mask);
    const V bytes = l.s.m.i32(MESH_REPORT_DWORDS * 4);
    const V base = l.s.m.bin(e, Bin::Mul, bucket, bytes);
    l.mesh_report = std::pair{h, base};
    return {h, base};
}

// Adds `value` to cell `c` of this group's bucket, in the current block.
void mesh_add(Lower& l, uint32_t c, V value) {
    const auto [h, base] = mesh_report_at(l);
    const size_t b = l.cur;
    const Ty i32t = l.s.t.i32;
    const V off = l.s.m.i32(c * 4);
    const V at = l.s.m.bin(b, Bin::Add, base, off);
    const V add = l.s.m.i32(0);
    const V iu = l.s.m.undef(i32t);
    l.s.op(b, "atomicBinOp.i32", Attr::NoUnwind, i32t, 78, {h, add, at, iu, iu, value});
}

// Adds 1 to cell `c` where `cond` holds.
void mesh_add_if(Lower& l, V cond, uint32_t c) {
    const auto at = l.begin_guarded(cond);
    const V one = l.s.m.i32(1);
    mesh_add(l, c, one);
    l.end_guarded(at, {});
}

}  // namespace

// At the exit of the plan's block (the current block): the program's own
// counts, clamped to the declared maxima, and what the mode does with them.
void Lower::mesh_counts_at() {
    if (!mesh_plan) return;
    const meshexact::Plan plan = *mesh_plan;
    if (!s.mesh) throw Refused{"mesh counts outside a mesh program"};
    const Mesh mesh = *s.mesh;
    std::optional<V> vr, pr;
    try {
        vr = i32_of(plan.vertices);
    } catch (const Refused&) {
    }
    try {
        pr = i32_of(plan.primitives);
    } catch (const Refused&) {
    }
    if (!vr || !pr) {
        // No value to take: the maxima, as without the switch (the call here
        // with mode 1, where the entry block has none).
        mesh_plan.reset();
        mesh_class = "count value missing";
        if (mesh_mode == MeshExact::Live) {
            const Ty void_ = s.t.void_;
            const V v = s.m.i32(mesh.max_vertices);
            const V p = s.m.i32(mesh.max_primitives);
            const size_t c = cur;
            s.op(c, "setMeshOutputCounts", Attr::NoUnwind, void_, 168, {v, p});
            mesh_counted(c);
            mesh_pre_cull(mesh, p, false);
        } else if (meshexact::counts(mesh_mode)) {
            mesh_fallback_group();
        }
        return;
    }
    const size_t c = cur;
    const V mv = s.m.i32(mesh.max_vertices);
    const V mp = s.m.i32(mesh.max_primitives);
    const V v_in = s.m.cmp(c, pred::IULT, *vr, mv);
    const V v = s.m.select(c, v_in, *vr, mv);
    const V p_in = s.m.cmp(c, pred::IULT, *pr, mp);
    const V p = s.m.select(c, p_in, *pr, mp);
    mesh_counts = std::pair{v, p};
    switch (mesh_mode) {
        case MeshExact::Live: {
            const Ty void_ = s.t.void_;
            s.op(c, "setMeshOutputCounts", Attr::NoUnwind, void_, 168, {v, p});
            mesh_counted(c);
            // the culls of the primitives below the count, before any lane
            // exports its own
            mesh_pre_cull(mesh, p, true);
            break;
        }
        case MeshExact::Report:
        case MeshExact::Verify: {
            const bool verify = mesh_mode == MeshExact::Verify;
            const V flat = mesh_thread();
            const V z = s.m.i32(0);
            const V first = s.m.cmp(cur, pred::EQ, flat, z);
            const auto at = begin_guarded(first);
            const V one = s.m.i32(1);
            mesh_add(*this, cell::GROUPS, one);
            mesh_add(*this, cell::VERTICES, v);
            mesh_add(*this, cell::VERTICES_DECLARED, mv);
            mesh_add(*this, cell::PRIMITIVES, p);
            mesh_add(*this, cell::PRIMITIVES_DECLARED, mp);
            if (verify) {
                const size_t b = cur;
                const V ov = s.m.cmp(b, pred::IUGT, *vr, mv);
                const V opr = s.m.cmp(b, pred::IUGT, *pr, mp);
                V over = s.m.bin(b, Bin::Or, ov, opr);
                over = s.m.cast(b, Cast::ZExt, over, s.t.i32);
                mesh_add(*this, cell::OVER_MAX, over);
            }
            end_guarded(at, {});
            if (verify) {
                // the counts the same in every lane of each host wave
                const size_t b = cur;
                const Ty i1t = s.t.i1;
                const V ev = s.op(b, "waveActiveAllEqual.i32", Attr::NoUnwind, i1t, 115, {*vr});
                const V ep = s.op(b, "waveActiveAllEqual.i32", Attr::NoUnwind, i1t, 115, {*pr});
                const V fl = s.op(b, "waveIsFirstLane", Attr::NoUnwind, i1t, 110, {});
                s.flags |= flags::WAVE_OPS;
                const V t = s.m.bool_(true);
                const V eq = s.m.bin(b, Bin::And, ev, ep);
                const V ne = s.m.bin(b, Bin::Xor, eq, t);
                const V unequal = s.m.bin(b, Bin::And, ne, fl);
                mesh_add_if(*this, unequal, cell::UNEQUAL);
            }
            break;
        }
        case MeshExact::Off:
            break;
    }
}

// Report / verify, a program without a plan: thread 0 counts its group.
void Lower::mesh_fallback_group() {
    const V flat = mesh_thread();
    const V z = s.m.i32(0);
    const V first = s.m.cmp(cur, pred::EQ, flat, z);
    mesh_add_if(*this, first, cell::FALLBACK_GROUPS);
}

// Verify, at a lane's position export (inside its guard): counted if the lane
// is at or past the vertex count.
void Lower::mesh_check_vertex(V flat) {
    if (!mesh_counts) return;
    if (mesh_mode != MeshExact::Verify) return;
    const V past = s.m.cmp(cur, pred::IUGE, flat, mesh_counts->first);
    mesh_add_if(*this, past, cell::CUT_VERTICES);
}

// At a lane's primitive export (inside its guard), `culled` today's cull and
// `indices` the corners: with 1 the cull also of a primitive naming a vertex
// at or past the vertex count; with verify, counted where such a primitive or
// one of a lane at or past the primitive count is not culled. The cull to
// use.
V Lower::mesh_check_primitive(V flat, V culled, std::array<V, 3> indices) {
    if (!mesh_counts) return culled;
    const auto [v, p] = *mesh_counts;
    if (mesh_mode != MeshExact::Live && mesh_mode != MeshExact::Verify) return culled;
    const size_t c = cur;
    V past = s.m.cmp(c, pred::IUGE, indices[0], v);
    for (size_t k = 1; k < 3; ++k) {
        const V at = s.m.cmp(c, pred::IUGE, indices[k], v);
        past = s.m.bin(c, Bin::Or, past, at);
    }
    if (mesh_mode == MeshExact::Live) return s.m.bin(c, Bin::Or, culled, past);
    const V t = s.m.bool_(true);
    const V live = s.m.bin(c, Bin::Xor, culled, t);
    const V cut_indices = s.m.bin(c, Bin::And, live, past);
    const V beyond = s.m.cmp(c, pred::IUGE, flat, p);
    const V cut_primitive = s.m.bin(c, Bin::And, live, beyond);
    mesh_add_if(*this, cut_indices, cell::CUT_INDICES);
    mesh_add_if(*this, cut_primitive, cell::CUT_PRIMITIVES);
    return culled;
}

// Verify (the switch, whatever mode this lowering runs in): what settled()
// compares. None for every other program or mode.
std::optional<meshexact::Shape> Lower::mesh_shape_now() const {
    if (!s.mesh) return std::nullopt;
    const Mesh mesh = *s.mesh;
    if (!mesh_class || meshexact::mesh_exact_setting().first != MeshExact::Verify) return std::nullopt;
    meshexact::Shape shape = mesh_shape;
    shape.outputs = s.outputs;
    shape.prims = s.prims;
    shape.max = {mesh.max_vertices, mesh.max_primitives};
    shape.wave = s.wave_size;
    shape.dominated = false;
    if (mesh_call) {
        std::vector<std::vector<size_t>> succ(s.m.block_count());
        for (size_t b = 0; b < succ.size(); ++b) {
            const auto t = s.m.term(b);
            if (!t) continue;
            if (t->kind == Term::Br)
                succ[b] = {t->t};
            else if (t->kind == Term::CondBr)
                succ[b] = {t->t, t->f};
        }
        shape.dominated = meshexact::dominates_all(succ, s.entry, *mesh_call, mesh_writes);
    }
    return shape;
}

namespace meshcounts {
namespace {

// The maxima form `a` and the exact form `b` of one program agree.
bool alike(const meshexact::Shape& a, const meshexact::Shape& b) {
    return a.count_calls == 1 && b.count_calls == 1 && a.vertex_stores == b.vertex_stores &&
           a.primitive_stores == b.primitive_stores && a.index_writes == b.index_writes && a.outputs == b.outputs &&
           a.prims == b.prims && a.max == b.max && a.wave == b.wave && b.dominated;
}

}  // namespace

void settled(const Parts& parts, const Lowered& l) {
    if (!l.mesh_class) return;
    meshexact::tally(l.mesh_class);
    if (meshexact::mesh_exact() != MeshExact::Verify || std::string_view(l.mesh_class) != "exact") return;
    if (!l.mesh_shape) return;
    const meshexact::Shape& mine = *l.mesh_shape;
    bool same = false;
    try {
        const Lowered other = meshexact::with_mode(MeshExact::Live, [&] { return lower(parts); });
        same = other.mesh_class && std::string_view(other.mesh_class) == "exact" && other.mesh_shape &&
               alike(mine, *other.mesh_shape);
    } catch (const ir::Error&) {
        same = false;
    }
    meshexact::tally_shape(same, by_hash::current_hash());
}

}  // namespace meshcounts
}  // namespace vicious::shader::emit

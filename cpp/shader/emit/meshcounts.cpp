// A mesh program's own counts in place of the declared maxima (meshexact.h):
// the lowering's side. Lower::mesh_counts_at runs at the exit of the plan's
// block, which every lane runs once before any export: it makes the count
// call and the culls there; the exports keep to the counts (export_,
// emit_indices).
#include "shader/emit/lower.h"

namespace vicious::shader::emit {

// Whether the count call and the culls wait for the plan's block. First drops
// a plan whose block lies behind a branch a stripped form left out, or not
// every lane runs.
bool Lower::mesh_exact_live() {
    if (mesh_plan &&
        ((mesh_plan->block < inner.size() && inner[mesh_plan->block].has_value()) || !all_lanes(mesh_plan->block)))
        mesh_plan.reset();
    return mesh_plan.has_value();
}

// At the exit of the plan's block (the current block): the program's own
// counts, clamped to the declared maxima, and the culls.
void Lower::mesh_counts_at() {
    const meshexact::Plan plan = *mesh_plan;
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
    const Ty void_ = s.t.void_;
    const size_t c = cur;
    const V mv = s.m.i32(mesh.max_vertices);
    const V mp = s.m.i32(mesh.max_primitives);
    if (!vr || !pr) {
        // No value to take: the maxima, called here as the entry block has no
        // call.
        mesh_plan.reset();
        s.op(c, "setMeshOutputCounts", Attr::NoUnwind, void_, 168, {mv, mp});
        mesh_pre_cull(mesh, mp, false);
        return;
    }
    const V v_in = s.m.cmp(c, pred::IULT, *vr, mv);
    const V v = s.m.select(c, v_in, *vr, mv);
    const V p_in = s.m.cmp(c, pred::IULT, *pr, mp);
    const V p = s.m.select(c, p_in, *pr, mp);
    mesh_counts = std::pair{v, p};
    s.op(c, "setMeshOutputCounts", Attr::NoUnwind, void_, 168, {v, p});
    // the culls of the primitives below the count, before any lane exports
    // its own
    mesh_pre_cull(mesh, p, true);
}

// At a lane's primitive export (inside its guard), `culled` the cull so far
// and `indices` the corners: the cull also of a primitive naming a vertex at
// or past the program's own vertex count.
V Lower::mesh_check_primitive(V culled, std::array<V, 3> indices) {
    if (!mesh_counts) return culled;
    const V v = mesh_counts->first;
    const size_t c = cur;
    V past = s.m.cmp(c, pred::IUGE, indices[0], v);
    for (size_t k = 1; k < 3; ++k) {
        const V at = s.m.cmp(c, pred::IUGE, indices[k], v);
        past = s.m.bin(c, Bin::Or, past, at);
    }
    return s.m.bin(c, Bin::Or, culled, past);
}

}  // namespace vicious::shader::emit

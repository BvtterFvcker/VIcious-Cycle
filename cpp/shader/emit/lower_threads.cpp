// The lowering's thread ids, mesh setup, lane index, quad reads, live quads,
// first-lane reads and batched lane reads (see lower.h).
#include <algorithm>

#include "shader/emit/lower.h"
#include "shader/emit/notes.h"

namespace vicious::shader::emit {

using ir::Operand;

namespace {

V id_part(Shader& s, size_t e, V f, uint32_t x_, uint32_t y_, uint8_t c) {
    const V xk = s.m.i32(x_);
    const V yk = s.m.i32(y_);
    const V xy = s.m.i32(x_ * y_);
    if (c == 0) return s.m.bin(e, Bin::URem, f, xk);
    if (c == 1) {
        const V t = s.m.bin(e, Bin::UDiv, f, xk);
        return s.m.bin(e, Bin::URem, t, yk);
    }
    return s.m.bin(e, Bin::UDiv, f, xy);
}

}  // namespace

Val Lower::thread_id(uint8_t c) {
    if (!console_lanes && !s.flat_group()) return compute_id("threadIdInGroup.i32", 95, c);
    const auto [tx, ty, tz] = *s.threads;
    const size_t e = s.entry;
    const Ty i32t = s.t.i32;
    if (!console_lanes) {
        const V f = s.op(e, "flattenedThreadIdInGroup.i32", Attr::ReadNone, i32t, 96, {});
        return Val::i32(id_part(s, e, f, tx, ty, c));
    }
    if (halves) {
        const V f = console_thread();
        s.flags |= flags::WAVE_OPS;
        return Val::i32(id_part(s, e, f, tx, ty, c));
    }
    const V flat = s.op(e, "flattenedThreadIdInGroup.i32", Attr::ReadNone, i32t, 96, {});
    const V first = s.op(e, "waveReadLaneFirst.i32", Attr::NoUnwind, i32t, 118, {flat});
    const uint32_t w = *s.wave_size;
    const V mask = s.m.i32(~(w - 1));
    const V base = s.m.bin(e, Bin::And, first, mask);
    const V lane = lane_index();
    const V f = s.m.bin(e, Bin::Add, base, lane);
    s.flags |= flags::WAVE_OPS;
    return Val::i32(id_part(s, e, f, tx, ty, c));
}

void Lower::mesh_prologue(Mesh mesh) {
    const uint32_t threads = (*s.threads)[0];
    if (mesh.topology != 2) throw Refused{"a mesh shader not drawing triangles"};
    if (threads > 128 || mesh.max_vertices > 256 || mesh.max_primitives > 256)
        throw Refused{"a mesh shader beyond the host's limits"};
    auto fits = [&](const Mesh& m) {
        return mesh_output_bytes(s.outputs, s.prims, m.max_vertices, m.max_primitives) <= MESH_OUTPUT_LIMIT;
    };
    if (!fits(mesh)) {
        mesh.max_vertices = std::min(mesh.max_vertices, threads);
        mesh.max_primitives = std::min(mesh.max_primitives, threads);
        s.mesh = mesh;
    }
    notes().mesh_bytes = mesh_output_bytes(s.outputs, s.prims, mesh.max_vertices, mesh.max_primitives);
    if (mesh_exact_live()) return;
    const size_t e = s.entry;
    const Ty void_ = s.t.void_;
    const V v = s.m.i32(mesh.max_vertices);
    const V p = s.m.i32(mesh.max_primitives);
    s.op(e, "setMeshOutputCounts", Attr::NoUnwind, void_, 168, {v, p});
    mesh_pre_cull(mesh, p, false);
}

void Lower::mesh_pre_cull(Mesh mesh, V p, bool always) {
    const uint32_t threads = (*s.threads)[0];
    const Ty void_ = s.t.void_;
    const V flat = mesh_thread();
    const V z = s.m.i32(0);
    const uint32_t t1 = std::max(threads, 1u);
    const uint32_t passes = (mesh.max_primitives + t1 - 1) / t1;
    for (uint32_t pass = 0; pass < passes; ++pass) {
        V index = flat;
        if (pass != 0) {
            const V past = s.m.i32(pass * threads);
            index = s.m.bin(cur, Bin::Add, flat, past);
        }
        std::optional<V> g;
        if (always || (pass + 1) * threads > mesh.max_primitives) g = s.m.cmp(cur, pred::IULT, index, p);
        const auto at = begin_guarded(g);
        s.op(cur, "emitIndices", Attr::NoUnwind, void_, 169, {index, z, z, z});
        end_guarded(at, {});
    }
}

V Lower::mesh_thread() {
    if (flat_) return *flat_;
    const size_t e = s.entry;
    const V f = s.op(e, "flattenedThreadIdInGroup.i32", Attr::ReadNone, s.t.i32, 96, {});
    flat_ = f;
    return f;
}

uint32_t Lower::wave() const { return x.native.wave64 ? 64 : 32; }

V Lower::lane_index() {
    if (s.mesh) {
        const V f = mesh_thread();
        const V m = s.m.i32(wave() - 1);
        return s.m.bin(s.entry, Bin::And, f, m);
    }
    return s.op(cur, "waveGetLaneIndex", Attr::ReadOnly, s.t.i32, 111, {});
}

V Lower::quad_pick(V xv, V src_) {
    s.flags |= flags::WAVE_OPS;
    const size_t c = cur;
    const V three = s.m.i32(3);
    const V q = s.m.bin(c, Bin::And, src_, three);
    V r = xv;
    for (uint32_t n = 0; n < 4; ++n) {
        const V kn = s.m.i32(n);
        const V read = s.op(c, "quadReadLaneAt.i32", Attr::NoUnwind, s.t.i32, 122, {xv, kn});
        const V is = s.m.cmp(c, pred::EQ, q, kn);
        r = s.m.select(c, is, read, r);
    }
    return r;
}

V Lower::quad_read(V xv, std::array<uint32_t, 4> pick) {
    s.flags |= flags::WAVE_OPS;
    const size_t c = cur;
    const Ty i32t = s.t.i32;
    if (std::all_of(pick.begin(), pick.end(), [&](uint32_t q) { return q == pick[0]; })) {
        const V k = s.m.i32(pick[0]);
        return s.op(c, "quadReadLaneAt.i32", Attr::NoUnwind, i32t, 122, {xv, k});
    }
    std::array<uint32_t, 4> by{};
    for (uint32_t p = 0; p < 4; ++p) by[p] = pick[p] ^ p;
    std::array<std::optional<V>, 4> across;
    across[0] = xv;
    for (uint32_t d : by)
        if (!across[d]) {
            const V op = s.m.i8(uint8_t(d - 1));
            across[d] = s.op(c, "quadOp.i32", Attr::NoUnwind, i32t, 123, {xv, op});
        }
    auto read = [&](uint32_t d) { return *across[d]; };
    if (std::all_of(by.begin(), by.end(), [&](uint32_t d) { return d == by[0]; })) return read(by[0]);
    const V pos = quad_position();
    V r = read(by[0]);
    for (uint32_t p = 1; p < 4; ++p)
        if (by[p] != by[0]) {
            const V kp = s.m.i32(p);
            const V is = s.m.cmp(c, pred::EQ, pos, kp);
            r = s.m.select(c, is, read(by[p]), r);
        }
    return r;
}

std::array<V, 3> Lower::quad_lanes(Value v, V xv) {
    s.flags |= flags::WAVE_OPS;
    if (!quad_every) quad_every = all_lane_blocks(x.st);
    const auto ev = *quad_every;
    auto runs = [&](size_t b) { return ev && b < ev->size() && (*ev)[b]; };
    size_t at;
    if (runs(cur_ir)) {
        at = cur;
    } else if (const auto d = def_block.find(v); d == def_block.end()) {
        at = s.entry;
    } else if (runs(d->second)) {
        at = tail[d->second].value_or(cur);
    } else {
        at = cur;
    }
    const Ty i32t = s.t.i32;
    if (at != cur) {
        const auto it = vals.find(v);
        if (it != vals.end() && it->second.kind == Val::I32) xv = it->second.v;
        else if (it != vals.end() && it->second.kind == Val::Bit) xv = s.m.cast(at, Cast::ZExt, it->second.v, i32t);
        else at = cur;
    }
    const V lane = s.op(at, "waveGetLaneIndex", Attr::ReadOnly, i32t, 111, {});
    const V not3 = s.m.i32(~3u);
    const V first = s.m.bin(at, Bin::And, lane, not3);
    std::array<V, 3> r{xv, xv, xv};
    for (uint32_t k = 0; k < 3; ++k) {
        V src_ = first;
        if (k != 0) {
            const V kk = s.m.i32(k);
            src_ = s.m.bin(at, Bin::Or, first, kk);
        }
        r[k] = s.op(at, "waveReadLaneAt.i32", Attr::NoUnwind, i32t, 117, {xv, src_});
    }
    return r;
}

V Lower::quad_position() {
    if (quad_pos) return *quad_pos;
    const size_t e = s.entry;
    const Ty i32t = s.t.i32;
    const V lane = s.op(e, "waveGetLaneIndex", Attr::ReadOnly, i32t, 111, {});
    V pos = s.m.i32(0);
    for (uint32_t n = 1; n < 4; ++n) {
        const V kn = s.m.i32(n);
        const V theirs = s.op(e, "quadReadLaneAt.i32", Attr::NoUnwind, i32t, 122, {lane, kn});
        const V is = s.m.cmp(e, pred::EQ, theirs, lane);
        pos = s.m.select(e, is, kn, pos);
    }
    quad_pos = pos;
    return pos;
}

// Whether an instruction writes memory a pixel program shares with others.
static bool writes_shared(const ir::Inst& inst) {
    const std::string_view name = inst.name;
    if (name.starts_with("ds_")) return !(name.starts_with("ds_read") || name.starts_with("ds_swizzle"));
    if (name.starts_with("image_")) return name.starts_with("image_store") || name.starts_with("image_atomic");
    return name.find("_store_") != name.npos || name.find("_atomic") != name.npos;
}

// Whether every lane outside `mask`, whatever way it takes from the block being lowered, comes to its
// end without a final export and without a write: its pixel is dropped, now as well as then. What such
// a lane's masks hold is followed from block to block: the side a branch sends it to, and at a join
// the mask its way there brings. Not said where the way holds a loop (a mask is another one each
// time round).
bool Lower::dropped_outside(Bool mask) {
    const size_t n = x.p.blocks.size();
    // the blocks from here on, each after every one that leads to it
    std::vector<uint8_t> seen(n, 0);
    std::vector<size_t> order;
    std::vector<std::pair<size_t, size_t>> stack{{cur_ir, 0}};
    seen[cur_ir] = 1;
    while (!stack.empty()) {
        auto& [b, k] = stack.back();
        const auto to = succ_of(x.st, b);
        if (k == to.size()) {
            seen[b] = 2;
            order.push_back(b);
            stack.pop_back();
            continue;
        }
        const size_t next = to[k++];
        if (seen[next] == 1) return false;
        if (seen[next] == 0) {
            seen[next] = 1;
            stack.emplace_back(next, 0);
        }
    }
    structure::Bools bools = x.st.bools;
    std::vector<Bool> facts(n, structure::kFalse);
    facts[cur_ir] = bools.not_(mask);
    for (auto it = order.rbegin(); it != order.rend(); ++it) {
        const size_t b = *it;
        const Bool here = facts[b];
        if (here == structure::kFalse) continue;
        const auto& insts = x.p.blocks[b].insts;
        for (size_t i = 0; i < insts.size(); ++i) {
            const auto e = exports.find(Site{b, i});
            if (!(e != exports.end() && e->second->done) && !writes_shared(insts[i])) continue;
            const auto g = guard_of(x.st, b, i);
            if (!g || bools.and_(here, *g) != structure::kFalse) return false;
        }
        const LaneExit& e = x.st.exits[b];
        auto go = [&](size_t to, Bool f) {
            const auto& block = x.p.blocks[to];
            for (size_t k = 0; k < block.preds.size(); ++k) {
                if (block.preds[k] != b) continue;
                Bool brought = f;
                for (const auto& phi : block.phis)
                    for (const auto& [value, masks] : x.st.phi_masks)
                        if (value == phi.value && k < masks.size() && masks[k] != structure::kNoBool)
                            if (const auto joined = bools.var({AtomKind::Phi, phi.value}))
                                brought = bools.and_(brought, bools.not_(bools.xor_(*joined, masks[k])));
                facts[to] = bools.or_(facts[to], brought);
            }
        };
        if (e.kind == ir::ExitKind::Jump) go(e.taken, here);
        if (e.kind == ir::ExitKind::Branch) {
            go(e.taken, bools.and_(here, e.when));
            go(e.not_taken, bools.and_(here, bools.not_(e.when)));
        }
        if (e.kind == ir::ExitKind::Indirect || bools.overflowed()) return false;
    }
    return true;
}

V Lower::quad_live(Value v) {
    if (const auto it = quad_live_.find(v); it != quad_live_.end()) return it->second;
    const V t = s.m.bool_(true);
    const auto d = def_block.find(v);
    if (!s.pixel || d == def_block.end() || d->second != cur_ir) return t;
    if (!quad_whole) quad_whole = quad_blocks(x.st);
    const auto& whole = *quad_whole;
    const auto lv = ix.masks.find(v);
    if (!(whole && (*whole)[cur_ir]) || lv == ix.masks.end()) {
        if (quad_live_on.insert(v).second) live_quads()[1] += 1;
        return t;
    }
    const size_t c = cur;
    V own = boolean(lv->second, c);
    // A lane outside the mask is dropped here, and runs on as a helper of its quad as it does on the
    // console; the card itself ends the lanes when none is left. No question to the quad.
    if (dropped_outside(lv->second)) {
        const V kill = s.m.bin(c, Bin::Xor, own, t);
        notes().kills = true;
        s.op(c, "discard", Attr::NoUnwind, s.t.void_, 82, {kill});
        live_quads()[0] += 1;
        quad_live_[v] = t;
        return t;
    }
    // Cards whose driver dies on the question: nobody asks, all go on.
    if (kills() != Kills::Ask) {
        went_on();
        live_quads()[0] += 1;
        quad_live_[v] = t;
        return t;
    }
    s.flags |= flags::WAVE_OPS;
    const V helper = s.op(c, "isHelperLane.i1", Attr::ReadOnly, s.t.i1, 221, {});
    const V not_helper = s.m.bin(c, Bin::Xor, helper, t);
    own = s.m.bin(c, Bin::And, own, not_helper);
    own = s.m.cast(c, Cast::ZExt, own, s.t.i32);
    V any = own;
    for (uint32_t n = 0; n < 4; ++n) {
        const V kn = s.m.i32(n);
        const V read = s.op(c, "quadReadLaneAt.i32", Attr::NoUnwind, s.t.i32, 122, {own, kn});
        any = s.m.bin(c, Bin::Or, any, read);
    }
    const V z = s.m.i32(0);
    const V q = s.m.cmp(c, pred::NE, any, z);
    live_quads()[0] += 1;
    quad_live_[v] = q;
    return q;
}

// `first`, a value the wave's lanes gave together, in a lane that covers a pixel; `own` in a helper
// lane. The host's wave operations leave helper lanes out and give them no result to rely on (0 where
// a helper lane is alone): one that waits for its turn in a loop that serves the lanes by the least of
// their cursors, or one lane's value at a time, would never have it. What it computes with its own
// value only feeds the derivatives of its square, which the console takes from its value as well.
V Lower::helper_reads_own(V own, V first) {
    if (!s.pixel) return first;
    const size_t c = cur;
    const V helper = s.op(c, "isHelperLane.i1", Attr::ReadOnly, s.t.i1, 221, {});
    return s.m.select(c, helper, own, first);
}

std::pair<V, V> Lower::first_lane(V xv, std::optional<V> g) {
    const size_t c = cur;
    const Ty i32t = s.t.i32;
    s.flags |= flags::WAVE_OPS;
    const V first = s.op(c, "waveReadLaneFirst.i32", Attr::NoUnwind, i32t, 118, {xv});
    if (!g) return {first, s.m.bool_(true)};
    const Ty four = s.m.named_struct("dx.types.fouri32", {i32t, i32t, i32t, i32t});
    const V r = s.op(c, "waveActiveBallot", Attr::NoUnwind, four, 116, {*g});
    const V lo = s.m.extract(c, r, 0);
    const V hi = s.m.extract(c, r, 1);
    const V z = s.m.i32(0);
    const V k32 = s.m.i32(32);
    const V flo = s.op(c, "unaryBits.i32", Attr::ReadNone, i32t, 32, {lo});
    V fhi = s.op(c, "unaryBits.i32", Attr::ReadNone, i32t, 32, {hi});
    fhi = s.m.bin(c, Bin::Add, fhi, k32);
    const V in_lo = s.m.cmp(c, pred::NE, lo, z);
    const V in_hi = s.m.cmp(c, pred::NE, hi, z);
    const V any = s.m.bin(c, Bin::Or, in_lo, in_hi);
    V lane = s.m.select(c, in_lo, flo, fhi);
    const V me = switches().lane_pairs ? z : s.op(c, "waveGetLaneIndex", Attr::ReadOnly, i32t, 111, {});
    lane = s.m.select(c, any, lane, me);
    const V at = read_lane(xv, lane);
    return {s.m.select(c, any, at, first), any};
}

V Lower::read_lane(V xv, V lane) {
    return s.op(cur, "waveReadLaneAt.i32", Attr::NoUnwind, s.t.i32, 117, {xv, lane});
}

V Lower::lane_reads(const ir::Inst& inst, V xv, V lane) {
    const size_t b = cur_ir;
    if (const auto it = lane_batch.find({b, inst.machine.offset}); it != lane_batch.end()) return it->second;
    const auto [first, per] = *batch_slots;
    const auto& insts = x.p.blocks[b].insts;
    size_t at = insts.size();
    for (size_t k = 0; k < insts.size(); ++k)
        if (&insts[k] == &inst) {
            at = k;
            break;
        }
    std::vector<std::pair<size_t, V>> batch{{inst.machine.offset, xv}};
    const auto saved = std::exchange(src0, std::nullopt);
    for (size_t j = at + 1; j < insts.size(); ++j) {
        if (batch.size() == per) break;
        const auto& q = insts[j];
        bool in_section = false;
        if (const auto sb = sections.find(b); sb != sections.end())
            for (const auto& [st_, sec] : sb->second) in_section |= j >= st_ && j <= sec.end;
        if (q.name != "v_readlane_b32" || in_section) continue;
        std::optional<V> xq, lq;
        try {
            xq = src(q, 0);
        } catch (const Refused&) {
        }
        try {
            lq = src(q, 1);
        } catch (const Refused&) {
        }
        if (xq && lq && *lq == lane) batch.emplace_back(q.machine.offset, *xq);
    }
    src0 = saved;
    const size_t e = s.entry;
    const V thread = console_thread();
    const V six = s.m.i32(6);
    const V w = s.m.bin(e, Bin::LShr, thread, six);
    const V n = s.m.i32(per);
    const V skip = s.m.bin(e, Bin::Mul, w, n);
    const V k0 = s.m.i32(first);
    const V base = s.m.bin(e, Bin::Add, k0, skip);
    const V cl = console_lane();
    const V is = s.m.cmp(cur, pred::EQ, cl, lane);
    const V lds_ = s.lds();
    const auto guarded = begin_guarded(is);
    for (size_t k = 0; k < batch.size(); ++k) {
        const V kk = s.m.i32(uint32_t(k));
        const V index = s.m.bin(cur, Bin::Add, base, kk);
        const V ptr = s.m.element(cur, lds_, index);
        s.m.store(cur, ptr, batch[k].second);
    }
    end_guarded(guarded, {});
    const size_t c = cur;
    group_sync(c);
    V mine = xv;
    for (size_t k = 0; k < batch.size(); ++k) {
        const V kk = s.m.i32(uint32_t(k));
        const V index = s.m.bin(c, Bin::Add, base, kk);
        const V ptr = s.m.element(c, lds_, index);
        const V r = s.m.load(c, ptr);
        lane_batch[{b, batch[k].first}] = r;
        if (k == 0) mine = r;
    }
    group_sync(c);
    return mine;
}

V Lower::float_of(Value v) {
    if (const auto it = floats.find(v); it != floats.end()) return it->second;
    return as_float(i32_of(v));
}

std::vector<V> Lower::vgprs(const ir::Inst& inst, const Operand& op, uint8_t n) {
    if (!is_vector(op)) throw Refused{"a vector operand"};
    std::vector<V> out;
    for (uint8_t k = 0; k < n; ++k) {
        const auto v = read_of(inst, ir::V(uint8_t(op.a + k)));
        if (!v) throw Refused{"an unread operand"};
        out.push_back(i32_of(*v));
    }
    return out;
}

}  // namespace vicious::shader::emit

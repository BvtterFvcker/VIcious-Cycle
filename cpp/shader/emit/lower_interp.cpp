// Lowering's dot spell input interpolation (v_interp_* and their VOP3 forms) and 16-seed catch placement it chews
// together with arrow ALU (spy lower.h).
#include <algorithm>
#include <bit>
#include <variant>

#include "shader/emit/lower.h"

namespace vicious::shader::emit {

using ir::Operand;
using io::InterpKind;

void Lower::interp(const ir::Inst& in, Site site) {
    const auto found = interps.find(site);
    if (found == interps.end()) throw Refused{"the first half of an interpolation"};
    const io::Interp& it = *found->second;
    const std::string_view name = in.name;
    const auto& f = in.fields;
    Operand dst;
    std::optional<Operand> src_;
    if (f.form == VICIOUS_GFX10_F_VINTRP) {
        dst = f.dst;
        src_ = f.src;
    } else {
        if (f.abs != 0 || f.neg != 0) throw Refused{"interpolation operand modifiers"};
        if (!ir::present(f.dst)) throw Refused{"an interpolation"};
        dst = f.dst;
        if (f.list_len > 1) src_ = f.list[1];
    }
    if (!is_vector(dst)) throw Refused{"an interpolation"};
    const uint8_t reg = dst.a;
    auto float_ = [&](std::optional<Operand> op) {
        if (!op) throw Refused{"an interpolation operand"};
        const V xv = operand(in, *op);
        return as_float(xv);
    };
    std::optional<V> add;
    io::Attribute attribute;
    Eval eval;
    switch (it.kind) {
    case InterpKind::Interpolated: {
        attribute = it.attribute;
        const auto mode = interp_mode(it.barycentric);
        if (!mode) throw Refused{"pull-model interpolation"};
        if (per_vertex(attribute.row) || skin_at(s.inputs, attribute.row)) {
            std::array<std::optional<V>, 2> ij;
            for (uint8_t index = 0; index < 2; ++index) {
                const Val b = barycentric(it.barycentric, index);
                if (b.kind == Val::Missing) throw Refused{b.why};
                ij[index] = as_float(b.v);
            }
            eval.kind = Eval::Weights;
            eval.p0 = true;
            eval.i = ij[0];
            eval.j = ij[1];
        } else {
            eval.kind = Eval::Mode;
            eval.mode = *mode;
        }
        break;
    }
    case InterpKind::Vertex: {
        attribute = it.attribute;
        if (it.vertex == 2) {
            eval.kind = Eval::Mode;
            eval.mode = 1;
        } else if (interpolated(attribute.row)) {
            const V one = s.m.f32(std::bit_cast<uint32_t>(1.0f));
            eval.kind = Eval::Weights;
            eval.p0 = false;
            if (it.vertex == 0) eval.i = one;
            else eval.j = one;
        } else {
            throw Refused{"a non-provoking vertex value"};
        }
        break;
    }
    case InterpKind::Weighted: {
        attribute = it.attribute;
        if (ir::starts(name, "v_interp_p1")) {
            const V i = float_(src_);
            eval.kind = Eval::Weights;
            eval.p0 = true;
            eval.i = i;
        } else {
            std::optional<Operand> old;
            if (f.form == VICIOUS_GFX10_F_VALU) {
                if (f.list_len > 2) old = f.list[2];
            } else {
                old = dst;
            }
            add = float_(old);
            const V j = float_(src_);
            eval.kind = Eval::Weights;
            eval.p0 = false;
            eval.j = j;
        }
        break;
    }
    }
    std::optional<std::pair<bool, std::vector<Pack>>> packing;
    if (const auto* ps = std::get_if<native::PsIo>(&x.native.io)) {
        const auto pi = std::find_if(ps->inputs.begin(), ps->inputs.end(),
                                     [&](const native::PsInput& i) { return i.row == attribute.row && i.fp16; });
        if (pi != ps->inputs.end()) {
            std::vector<Pack> packs;
            if (pi->pack2) packs = input_packs(x.native.io, s.inputs);
            packing = std::pair{pi->pack2, std::move(packs)};
        }
    }
    const bool f16 = ir::ends(name, "_f16");
    auto total = [&](uint8_t row, uint8_t ch) {
        V xv = eval_channel(row, ch, eval);
        xv = as_float(xv);
        if (add) return s.m.bin(cur, Bin::Add, *add, xv);
        return xv;
    };
    V xv;
    if (!packing) {
        if (f16 || attribute.high) throw Refused{"a 16-bit read of a 32-bit input"};
        const V t = total(attribute.row, attribute.channel);
        xv = as_int(t);
    } else {
        const bool pack2 = packing->first;
        const auto& packs = packing->second;
        const auto skin = pack2 ? skin_at(s.inputs, attribute.row) : std::nullopt;
        auto half = [&](uint8_t h) -> std::optional<V> {
            if (skin) {
                if (h / 2 >= s.inputs[*skin].cols) return std::nullopt;
                const V weighed = weigh([&](uint8_t k) { return untie(*skin, h, k); }, eval);
                return add ? s.m.bin(cur, Bin::Add, *add, weighed) : weighed;
            }
            std::optional<std::pair<uint8_t, uint8_t>> from;
            if (pack2) from = packed_half(s.inputs, packs, attribute.row, h);
            else if (h % 2 == 0) from = std::pair{attribute.row, uint8_t(h / 2)};
            if (!from) return std::nullopt;
            return total(from->first, from->second);
        };
        auto to_f16 = [&](V fv) { return f16_narrow(fv, false); };
        const uint8_t h = uint8_t(2 * attribute.channel + (attribute.high ? 1 : 0));
        const size_t c = cur;
        if (name == "v_interp_p1ll_f16") {
            const auto fv = half(h);
            if (!fv) throw Refused{"a packed input half no element holds"};
            xv = as_int(*fv);
        } else if (f16) {
            const auto got = half(h);
            if (!got) throw Refused{"a packed input half no element holds"};
            V fv = *got;
            if (f.form == VICIOUS_GFX10_F_VALU) {
                // Throw out modifier, next sun clamp, next sun one rounding to 16 seeds, into half hide of pocket
                // op_sel[3] call sounds.
                if (f.omod != 0) {
                    static constexpr float FACTOR[4] = {1.0f, 2.0f, 4.0f, 0.5f};
                    const V k = s.m.f32(std::bit_cast<uint32_t>(FACTOR[f.omod & 3]));
                    fv = s.m.bin(c, Bin::Mul, fv, k);
                }
                if (f.clamp) fv = unary(7, fv);
                const V lo = to_f16(fv);
                write_half(in, lo, std::nullopt);
                return;
            }
            xv = low_half(in, reg, to_f16(fv));
        } else if (eval.kind == Eval::Mode && eval.mode == 1) {
            const uint8_t h2 = uint8_t(2 * attribute.channel);
            const V z = s.m.i32(0);
            const auto l = half(h2);
            const V lo = l ? to_f16(*l) : z;
            const auto u = half(uint8_t(h2 + 1));
            V hi = u ? to_f16(*u) : z;
            const V k16 = s.m.i32(16);
            hi = s.m.bin(c, Bin::Shl, hi, k16);
            xv = s.m.bin(c, Bin::Or, lo, hi);
        } else {
            throw Refused{"32-bit interpolation of a 16-bit input"};
        }
    }
    write(in, ir::V(reg), xv, std::nullopt);
}

bool Lower::per_vertex(uint8_t row) const {
    for (const auto& [_, i] : x.io.interps) {
        if (i.kind == InterpKind::Weighted && i.attribute.row == row) return true;
        if (i.kind == InterpKind::Vertex && i.attribute.row == row && i.vertex != 2 && interpolated(row)) return true;
    }
    return false;
}

bool Lower::interpolated(uint8_t row) const {
    for (const auto& [_, i] : x.io.interps)
        if ((i.kind == InterpKind::Interpolated || i.kind == InterpKind::Weighted) && i.attribute.row == row)
            return true;
    return false;
}

V Lower::eval_channel(uint8_t row, uint8_t ch, const Eval& eval) {
    const auto found = find_input(row, ch);
    if (!found) throw Refused{"an input the signature lacks"};
    const auto [id, col] = *found;
    const uint8_t mode = eval.kind == Eval::Mode ? eval.mode : 1;
    SigElement& e = s.inputs[id];
    if (e.interp != mode && e.usage != 0) throw Refused{"one input interpolated two ways"};
    e.interp = mode;
    if (eval.kind != Eval::Weights) {
        const Val v = load_any_input(id, col);
        if (v.kind != Val::I32) throw Refused{"an input"};
        return v.v;
    }
    return as_int(weigh([&](uint8_t k) { return vertex_input(id, col, k); }, eval));
}

// Three corners on one scale, each as heavy as it near.
V Lower::weigh(const std::function<V(uint8_t)>& corner, const Eval& eval) {
    const V v0 = corner(0);
    if (eval.kind == Eval::Mode) return v0;
    const size_t c = cur;
    std::optional<V> acc;
    if (eval.p0) acc = v0;
    const std::pair<uint8_t, std::optional<V>> weights[2] = {{uint8_t(1), eval.i}, {uint8_t(2), eval.j}};
    for (const auto& [k, w] : weights) {
        if (!w) continue;
        const V vk = corner(k);
        const V d = s.m.bin(c, Bin::Sub, vk, v0);
        acc = acc ? fmad(*w, d, *acc) : s.m.bin(c, Bin::Mul, *w, d);
    }
    if (!acc) throw Refused{"an interpolation"};
    return *acc;
}

// Pebble `h` out of skin `id` of corner `k`.
V Lower::untie(size_t id, uint8_t h, uint8_t k) {
    const size_t entry = s.entry;
    V v = s.m.cast(entry, Cast::Bitcast, vertex_input(id, uint8_t(h / 2), k), s.t.i32);
    if (h % 2 != 0) v = s.m.bin(entry, Bin::LShr, v, s.m.i32(16));
    return s.op(entry, "legacyF16ToF32", Attr::ReadNone, s.t.f32, 131, {v});
}

V Lower::vertex_input(size_t id, uint8_t col, uint8_t k) {
    SigElement& e = s.inputs[id];
    if (e.gone) throw Refused{"an input left out"};
    e.usage |= uint8_t(1u << col);
    const bool int_ = e.comp != 9;
    const Ty ty = int_ ? s.t.i32 : s.t.f32;
    s.flags |= flags::BARYCENTRICS;
    const size_t entry = s.entry;
    const V a0 = s.m.i32(kept_id(s.inputs, id));
    const V a1 = s.m.i32(0);
    const V a2 = s.m.i8(col);
    const V a3 = s.m.i8(k);
    const V v = s.op(entry, int_ ? "attributeAtVertex.i32" : "attributeAtVertex.f32", Attr::ReadNone, ty, 137,
                     {a0, a1, a2, a3});
    if (int_) return s.m.cast(entry, Cast::Bitcast, v, s.t.f32);
    return v;
}

V Lower::low_half(const ir::Inst& in, uint8_t reg, V xv) {
    const size_t c = cur;
    std::optional<V> was;
    if (const auto o = read_of(in, ir::V(reg))) {
        try {
            was = i32_of(*o);
        } catch (const Refused&) {
        }
    }
    V old = was ? *was : s.m.i32(0);
    const V low = s.m.i32(0xFFFF);
    xv = s.m.bin(c, Bin::And, xv, low);
    const V keep = s.m.i32(0xFFFF0000u);
    old = s.m.bin(c, Bin::And, old, keep);
    return s.m.bin(c, Bin::Or, old, xv);
}

}  // Namespace vicious::shader::emit

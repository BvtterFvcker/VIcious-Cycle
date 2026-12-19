// Whole-wave sections (wave.h): each one simulated on the console's lanes
// with symbolic values.
#include "shader/emit/wave.h"

#include <algorithm>
#include <bit>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "shader/gfx10/isa.h"
#include "shader/resource/resource.h"

namespace vicious::shader::emit::wave {
namespace {

using ir::Value;
using Operand = gfx10::Operand;

std::optional<Op> op_of(std::string_view name) {
    // the low dword of a 64-bit sum (v_add_co_ci_u32 carries into the high
    // one) is the 32-bit sum of the low dwords
    if (name == "v_add_nc_u32" || name == "v_add_co_u32") return Op::AddU;
    if (name == "v_add_f32") return Op::AddF;
    if (name == "v_add_f16") return Op::AddH;
    if (name == "v_min_u32") return Op::MinU;
    if (name == "v_max_u32") return Op::MaxU;
    if (name == "v_min_i32") return Op::MinI;
    if (name == "v_max_i32") return Op::MaxI;
    if (name == "v_min_f32") return Op::MinF;
    if (name == "v_max_f32") return Op::MaxF;
    if (name == "v_or_b32") return Op::Or;
    if (name == "v_and_b32") return Op::And;
    if (name == "v_xor_b32") return Op::Xor;
    return std::nullopt;
}

// Whether `k` leaves the other operand unchanged.
bool identity(Op op, uint32_t k) {
    switch (op) {
        case Op::AddU:
        case Op::AddH:
        case Op::Or:
        case Op::Xor:
        case Op::MaxU:
            return k == 0;
        case Op::AddF:
            return k == 0 || k == 0x80000000u;
        case Op::MinU:
        case Op::And:
            return k == UINT32_MAX;
        case Op::MinI:
            return k == 0x7FFFFFFFu;
        case Op::MaxI:
            return k == 0x80000000u;
        case Op::MinF:
            return k == 0x7F800000u;
        case Op::MaxF:
            return k == 0xFF800000u;
    }
    return false;
}

// Counting a lane twice changes the result.
bool counts(Op op) { return op == Op::AddU || op == Op::AddF || op == Op::AddH || op == Op::Xor; }

// Whether the lane sets `a` and `b` are the two halves of one aligned run of
// lanes: lanes 2k and 2k+1, then two such pairs side by side, and so on up to
// the two halves of the wave. Sums joined only that way form the balanced
// tree over the lanes in their order, whichever of the two a lane adds to the
// other (the addition is commutative).
bool buddies(uint64_t a, uint64_t b) {
    const int n = std::popcount(a);
    if (n != std::popcount(b) || !std::has_single_bit(unsigned(n)) || n == 64) return false;
    const auto run = [&](uint64_t s) -> std::optional<int> {
        const int first = std::countr_zero(s);
        if (first % n == 0 && (s >> first) == (uint64_t(1) << n) - 1) return first;
        return std::nullopt;
    };
    const auto x = run(a), y = run(b);
    if (!x || !y) return false;
    return std::min(*x, *y) % (2 * n) == 0 && (*x > *y ? *x - *y : *y - *x) == n;
}

// A lane's value inside a section. Fields a kind does not use stay zero, so
// == compares only what the kind holds.
//   K       k
//   Own     the lane's own value a of a VGPR value from before the section
//   Uni     a uniform value a from before the section
//   Red     op (none: one lane) over `lanes` of (b ? a : k)
//   Red64F  the low (!high) or high (high) 32 bits of the 64-bit float sum
//           over `lanes` of (c ? f64(a, b) : 0.0)
struct Sym {
    enum Kind : uint8_t { Unknown, K, Own, Uni, Red, Red64F };
    Kind kind = Unknown;
    bool has_op = false;
    Op op = Op::AddU;
    bool high = false;
    uint32_t k = 0;
    Value a = 0, b = 0, c = 0;
    uint64_t lanes = 0;
    bool operator==(const Sym&) const = default;

    static Sym konst(uint32_t v) {
        Sym s;
        s.kind = K;
        s.k = v;
        return s;
    }
    static Sym own(Value v) {
        Sym s;
        s.kind = Own;
        s.a = v;
        return s;
    }
    static Sym uni(Value v) {
        Sym s;
        s.kind = Uni;
        s.a = v;
        return s;
    }
    static Sym red(std::optional<Op> op, Value src, Value mask, uint32_t ident, uint64_t lanes) {
        Sym s;
        s.kind = Red;
        s.has_op = op.has_value();
        s.op = op.value_or(Op::AddU);
        s.a = src;
        s.b = mask;
        s.k = ident;
        s.lanes = lanes;
        return s;
    }
    static Sym red64(Value lo, Value hi, Value mask, uint64_t lanes, bool high) {
        Sym s;
        s.kind = Red64F;
        s.a = lo;
        s.b = hi;
        s.c = mask;
        s.lanes = lanes;
        s.high = high;
        return s;
    }
};

using Lanes = std::vector<Sym>;

struct DppLane {
    uint32_t src;
    bool zero, on;
};

// The lane `l` reads with DPP, whether it reads 0 instead, and whether it
// writes; none for patterns not modelled.
std::optional<DppLane> dpp_lane(const gfx10::Fields& f, uint32_t l) {
    if (f.dpp == VICIOUS_GFX10_DPP_LANES) return DppLane{(l & ~7u) | ((f.dpp_sel >> (3 * (l & 7))) & 7), false, true};
    const uint32_t ctrl = f.dpp_ctrl;
    const uint32_t row = l & ~15u, pos = l & 15, n = ctrl & 15;
    const bool enabled = ((f.row_mask >> ((l >> 4) & 3)) & 1) != 0 && ((f.bank_mask >> ((l >> 2) & 3)) & 1) != 0;
    uint32_t src = 0;
    bool inside = true;
    if (ctrl <= 0xFF)
        src = (l & ~3u) | ((ctrl >> (2 * (l & 3))) & 3);
    else if (ctrl >= 0x101 && ctrl <= 0x10F)
        src = l + n, inside = pos + n < 16;
    else if (ctrl >= 0x111 && ctrl <= 0x11F)
        src = l - n, inside = pos >= n;
    else if (ctrl >= 0x121 && ctrl <= 0x12F)
        src = row | ((pos - n) & 15);
    else if (ctrl == 0x140)
        src = l ^ 15;
    else if (ctrl == 0x141)
        src = l ^ 7;
    else if (ctrl >= 0x150 && ctrl <= 0x15F)
        src = row | n;
    else if (ctrl >= 0x160 && ctrl <= 0x16F)
        src = l ^ n;
    else
        return std::nullopt;
    if (inside) return DppLane{src, false, enabled};
    if (f.bound_ctrl) return DppLane{l, true, enabled};
    return DppLane{l, false, false};
}

Sym combine(Op op, const Sym& a, const Sym& b) {
    if (a.kind == Sym::K && identity(op, a.k)) return b;
    if (b.kind == Sym::K && identity(op, b.k)) return a;
    if (a.kind == Sym::Red && b.kind == Sym::Red && a.a == b.a && a.b == b.b && a.k == b.k && identity(op, a.k) &&
        (!a.has_op || a.op == op) && (!b.has_op || b.op == op) && (!counts(op) || (a.lanes & b.lanes) == 0) &&
        (op != Op::AddH || buddies(a.lanes, b.lanes)))
        return Sym::red(op, a.a, a.b, a.k, a.lanes | b.lanes);
    return Sym{};
}

// The value of a scalar move's or a lane select's constant operand.
std::optional<uint32_t> constant_of(const Operand& o) {
    if (o.kind == VICIOUS_GFX10_OP_CONST) return resource::inline_constant(o.a);
    if (o.kind == VICIOUS_GFX10_OP_LITERAL) return o.value;
    return std::nullopt;
}

std::optional<uint64_t> constant(const ir::Inst& inst) {
    const auto& f = inst.fields;
    if (f.form != VICIOUS_GFX10_F_SOP || f.list_len == 0) return std::nullopt;
    const bool wide = inst.name == "s_mov_b64";
    const Operand& o = f.list[0];
    if (o.kind == VICIOUS_GFX10_OP_SCALAR && o.a == gfx10::kNull) return 0;
    if (o.kind == VICIOUS_GFX10_OP_CONST && o.a >= 128 && o.a <= 208) {
        const auto x = resource::inline_constant(o.a);
        if (!x) return std::nullopt;
        return wide ? uint64_t(int64_t(int32_t(*x))) : uint64_t(*x);
    }
    if (o.kind == VICIOUS_GFX10_OP_CONST && !wide) {
        const auto x = resource::inline_constant(o.a);
        if (!x) return std::nullopt;
        return uint64_t(*x);
    }
    if (o.kind == VICIOUS_GFX10_OP_LITERAL) return uint64_t(o.value);
    return std::nullopt;
}

std::optional<Shape> single(const Sym& s, uint64_t all) {
    Shape sh;
    switch (s.kind) {
        case Sym::K:
            sh.kind = Shape::K;
            sh.k = s.k;
            return sh;
        case Sym::Own:
        case Sym::Uni:
            sh.kind = Shape::Value;
            sh.a = s.a;
            return sh;
        case Sym::Red:
            if (!s.has_op || s.lanes != all) return std::nullopt;
            sh.kind = Shape::Active;
            sh.op = s.op;
            sh.a = s.a;
            sh.b = s.b;
            sh.k = s.k;
            return sh;
        case Sym::Red64F:
            if (s.lanes != all) return std::nullopt;
            sh.kind = Shape::ActiveF64;
            sh.a = s.a;
            sh.b = s.b;
            sh.c = s.c;
            sh.flag = s.high;
            return sh;
        default:
            return std::nullopt;
    }
}

std::optional<Shape> per_lane(const Lanes& lanes, uint64_t all) {
    const Sym& first = lanes[0];
    struct Own {
        Value src, mask;
        uint32_t ident;
        bool operator==(const Own&) const = default;
    };
    const auto own = [](size_t l, const Sym& s) -> std::optional<Own> {
        if (s.kind == Sym::Red && !s.has_op && s.lanes == uint64_t(1) << l) return Own{s.a, s.b, s.k};
        return std::nullopt;
    };
    if (const auto m = own(0, first)) {
        bool every = true;
        for (size_t l = 0; l < lanes.size() && every; ++l) every = own(l, lanes[l]) == m;
        if (every) {
            Shape sh;
            sh.kind = Shape::Masked;
            sh.a = m->src;
            sh.b = m->mask;
            sh.k = m->ident;
            return sh;
        }
    }
    bool same = true;
    for (const Sym& s : lanes) same = same && s == first;
    if (same) return single(first, all);
    // Prefixes: lane l holds lanes 0..l (exclusive) or 0..=l (inclusive).
    struct Meta {
        Value src, mask;
        uint32_t ident;
        bool inclusive;
        bool operator==(const Meta&) const = default;
    };
    std::optional<Meta> meta;
    std::optional<Op> op_found;
    for (size_t l = 0; l < lanes.size(); ++l) {
        const Sym& s = lanes[l];
        const uint64_t below = (uint64_t(1) << l) - 1;
        if (s.kind != Sym::Red) {
            // Lane 0 of an exclusive prefix holds the identity.
            if (s.kind == Sym::K && l == 0) continue;
            return std::nullopt;
        }
        const uint64_t set = s.lanes;
        const bool inclusive = set == (below | uint64_t(1) << l);
        if (!inclusive && set != below) return std::nullopt;
        if (l == 0 && !inclusive) return std::nullopt;
        if (!s.has_op && std::popcount(set) != 1) return std::nullopt;
        const Meta lane_meta{s.a, s.b, s.k, inclusive};
        if (!meta)
            meta = lane_meta;
        else if (!(*meta == lane_meta))
            return std::nullopt;
        if (s.has_op) {
            if (!op_found)
                op_found = s.op;
            else if (*op_found != s.op)
                return std::nullopt;
        }
    }
    if (!meta || !op_found) return std::nullopt;
    const Op op = *op_found;
    if (!identity(op, meta->ident)) return std::nullopt;
    const Sym& l0 = lanes[0];
    const bool start = (l0.kind == Sym::K && !meta->inclusive && l0.k == meta->ident) ||
                       (l0.kind == Sym::Red && meta->inclusive);
    if (!start) return std::nullopt;
    Shape sh;
    sh.kind = Shape::Prefix;
    sh.op = op;
    sh.a = meta->src;
    sh.b = meta->mask;
    sh.k = meta->ident;
    sh.flag = meta->inclusive;
    return sh;
}

// The shape of each value, where every lane agrees on one.
std::unordered_map<Value, Shape> shapes(const std::unordered_map<Value, Lanes>& vec,
                                        const std::unordered_map<Value, Sym>& uni, uint32_t wave) {
    const uint64_t all = wave == 64 ? UINT64_MAX : uint64_t(UINT32_MAX);
    std::unordered_map<Value, Shape> out;
    for (const auto& [v, s] : uni)
        if (const auto sh = single(s, all)) out[v] = *sh;
    for (const auto& [v, lanes] : vec)
        if (const auto sh = per_lane(lanes, all)) out[v] = *sh;
    return out;
}

bool has(const std::vector<Value>& set, Value v) { return std::find(set.begin(), set.end(), v) != set.end(); }

uint32_t reverse_bits(uint32_t v) {
    uint32_t r = 0;
    for (int i = 0; i < 32; ++i) r |= ((v >> i) & 1) << (31 - i);
    return r;
}

std::unordered_map<Value, Shape> simulate(const std::vector<ir::Inst>& insts, size_t from, size_t to, uint32_t wave,
                                          Value saved) {
    const uint64_t all = wave == 64 ? UINT64_MAX : uint64_t(UINT32_MAX);
    uint64_t exec = all;
    std::unordered_map<Value, Lanes> vec;
    std::unordered_map<Value, Sym> uni;
    const Lanes unknown(wave);
    // Masks the section derives from the saved EXEC (s_and with it).
    std::vector<Value> masked{saved};
    for (size_t at = from; at < to; ++at) {
        const ir::Inst& inst = insts[at];
        const std::string_view name = inst.name;
        const auto& f = inst.fields;
        if (inst.write(ir::S(gfx10::kExec)) != ir::kNone) {
            // Constant lane sets (prefix sums); anything else ends what the
            // simulation can follow.
            const auto k = name.starts_with("s_mov_b") ? constant(inst) : std::nullopt;
            if (!k) return shapes(vec, uni, wave);
            exec = (name == "s_mov_b64" ? *k : (exec & ~uint64_t(0xFFFFFFFF)) | (*k & 0xFFFFFFFF)) & all;
            continue;
        }
        if (inst.write(ir::S(gfx10::kExec + 1u)) != ir::kNone) {
            const auto k = name.starts_with("s_mov_b") ? constant(inst) : std::nullopt;
            if (!k) return shapes(vec, uni, wave);
            exec = ((exec & 0xFFFFFFFF) | ((*k & 0xFFFFFFFF) << 32)) & all;
            continue;
        }
        if (f.form == VICIOUS_GFX10_F_SOP) {
            if (name.starts_with("s_and_b")) {
                bool from_saved = false;
                for (uint32_t s = 0; s < f.list_len && !from_saved; ++s) {
                    const Operand& o = f.list[s];
                    if (o.kind != VICIOUS_GFX10_OP_SCALAR) continue;
                    const Value v = inst.read(ir::S(o.a));
                    from_saved = v != ir::kNone && has(masked, v);
                }
                if (from_saved)
                    for (const auto& w : inst.writes)
                        if (ir::is_s(w.first)) {
                            masked.push_back(w.second);
                            break;
                        }
            }
            if (name == "s_mov_b32" && f.dst.kind == VICIOUS_GFX10_OP_SCALAR && f.list_len > 0 &&
                f.dst.a != gfx10::kNull) {
                const Value w = inst.write(ir::S(f.dst.a));
                if (w != ir::kNone) {
                    const Operand& s0 = f.list[0];
                    Sym sym;
                    if (s0.kind == VICIOUS_GFX10_OP_SCALAR && s0.a != gfx10::kNull) {
                        const Value x = inst.read(ir::S(s0.a));
                        if (x != ir::kNone) {
                            const auto it = uni.find(x);
                            sym = it != uni.end() ? it->second : Sym::uni(x);
                        }
                    } else if (s0.kind == VICIOUS_GFX10_OP_CONST) {
                        if (const auto c = resource::inline_constant(s0.a)) sym = Sym::konst(*c);
                    } else if (s0.kind == VICIOUS_GFX10_OP_LITERAL) {
                        sym = Sym::konst(s0.value);
                    }
                    uni[w] = sym;
                }
            }
            for (const auto& w : inst.writes) uni.try_emplace(w.second, Sym{});
            continue;
        }
        if (f.form != VICIOUS_GFX10_F_VALU) {
            for (const auto& w : inst.writes) vec[w.second] = unknown;
            continue;
        }
        const auto lanes = [&](const Operand& op) -> Lanes {
            const auto one = [&](const Sym& s) { return Lanes(wave, s); };
            if (op.kind == VICIOUS_GFX10_OP_VECTOR) {
                const Value x = inst.read(ir::V(op.a));
                if (x == ir::kNone) return one(Sym{});
                if (const auto it = vec.find(x); it != vec.end()) return it->second;
                return one(Sym::own(x));
            }
            if (op.kind == VICIOUS_GFX10_OP_SCALAR && op.a != gfx10::kNull) {
                const Value x = inst.read(ir::S(op.a));
                if (x == ir::kNone) return one(Sym{});
                const auto it = uni.find(x);
                return one(it != uni.end() ? it->second : Sym::uni(x));
            }
            if (op.kind == VICIOUS_GFX10_OP_CONST) {
                const auto c = resource::inline_constant(op.a);
                return one(c ? Sym::konst(*c) : Sym{});
            }
            if (op.kind == VICIOUS_GFX10_OP_LITERAL) return one(Sym::konst(op.value));
            return one(Sym{});
        };
        const auto reg_op = [](uint8_t kind, uint8_t a) {
            Operand o{};
            o.kind = kind;
            o.a = a;
            o.b = 1;
            return o;
        };
        const bool modifiers = f.abs != 0 || f.neg != 0 || f.clamp != 0 || f.omod != 0 || f.has_sdwa != 0;
        if (name == "v_readlane_b32") {
            if (f.dst.kind != VICIOUS_GFX10_OP_SCALAR || f.list_len < 2) continue;
            const auto l = constant_of(f.list[1]);
            const Lanes x = lanes(f.list[0]);
            const Value w = inst.write(ir::S(f.dst.a));
            if (w != ir::kNone) uni[w] = l && *l < x.size() ? x[*l] : Sym{};
            continue;
        }
        if (name == "v_add_f64" && !modifiers && f.dpp == VICIOUS_GFX10_DPP_NONE &&
            f.dst.kind == VICIOUS_GFX10_OP_VECTOR) {
            const uint8_t dreg = f.dst.a;
            const Value dst_lo = inst.write(ir::V(dreg)), dst_hi = inst.write(ir::V(uint8_t(dreg + 1)));
            if (dst_lo != ir::kNone && dst_hi != ir::kNone) {
                const auto pair_lanes = [&](uint32_t s) -> std::optional<std::pair<Lanes, Lanes>> {
                    if (s >= f.list_len) return std::nullopt;
                    const Operand& o = f.list[s];
                    if (o.kind == VICIOUS_GFX10_OP_VECTOR)
                        return std::pair{lanes(reg_op(VICIOUS_GFX10_OP_VECTOR, o.a)),
                                         lanes(reg_op(VICIOUS_GFX10_OP_VECTOR, uint8_t(o.a + 1)))};
                    if (o.kind == VICIOUS_GFX10_OP_SCALAR && o.a != gfx10::kNull)
                        return std::pair{lanes(reg_op(VICIOUS_GFX10_OP_SCALAR, o.a)),
                                         lanes(reg_op(VICIOUS_GFX10_OP_SCALAR, uint8_t(o.a + 1)))};
                    return std::nullopt;
                };
                const Lanes old_lo = lanes(reg_op(VICIOUS_GFX10_OP_VECTOR, dreg));
                const Lanes old_hi = lanes(reg_op(VICIOUS_GFX10_OP_VECTOR, uint8_t(dreg + 1)));
                struct Term {
                    Value lo, hi, mask;
                    uint64_t lanes;
                };
                const auto f64_term = [](const Sym& lo_s, const Sym& hi_s) -> std::optional<Term> {
                    if (lo_s.kind == Sym::Red && hi_s.kind == Sym::Red && !lo_s.has_op && !hi_s.has_op &&
                        lo_s.k == 0 && hi_s.k == 0 && lo_s.b == hi_s.b && lo_s.lanes == hi_s.lanes)
                        return Term{lo_s.a, hi_s.a, lo_s.b, lo_s.lanes};
                    if (lo_s.kind == Sym::Red64F && hi_s.kind == Sym::Red64F && !lo_s.high && hi_s.high &&
                        lo_s.a == hi_s.a && lo_s.b == hi_s.b && lo_s.c == hi_s.c && lo_s.lanes == hi_s.lanes)
                        return Term{lo_s.a, lo_s.b, lo_s.c, lo_s.lanes};
                    return std::nullopt;
                };
                Lanes out_lo = unknown, out_hi = unknown;
                const auto pa = pair_lanes(0), pb = pair_lanes(1);
                if (pa && pb) {
                    for (uint32_t l = 0; l < wave; ++l) {
                        Sym rl, rh;
                        const auto ta = f64_term(pa->first[l], pa->second[l]);
                        const auto tb = f64_term(pb->first[l], pb->second[l]);
                        if (ta && tb && ta->lo == tb->lo && ta->hi == tb->hi && ta->mask == tb->mask &&
                            (ta->lanes & tb->lanes) == 0) {
                            rl = Sym::red64(ta->lo, ta->hi, ta->mask, ta->lanes | tb->lanes, false);
                            rh = Sym::red64(ta->lo, ta->hi, ta->mask, ta->lanes | tb->lanes, true);
                        }
                        const bool on = ((exec >> l) & 1) != 0;
                        out_lo[l] = on ? rl : old_lo[l];
                        out_hi[l] = on ? rh : old_hi[l];
                    }
                }
                vec[dst_lo] = std::move(out_lo);
                vec[dst_hi] = std::move(out_hi);
                continue;
            }
        }
        if (f.dst.kind != VICIOUS_GFX10_OP_VECTOR) {
            for (const auto& w : inst.writes) uni[w.second] = Sym{};
            continue;
        }
        const uint8_t dreg = f.dst.a;
        const Value dst = inst.write(ir::V(dreg));
        if (dst == ir::kNone) continue;
        const Lanes old = lanes(reg_op(VICIOUS_GFX10_OP_VECTOR, dreg));
        // src0 as each lane fetches it (DPP), with the lanes that write.
        std::optional<Lanes> src0;
        if (f.list_len > 0) src0 = lanes(f.list[0]);
        uint64_t writes = exec;
        std::optional<Lanes> fetched;
        if (f.dpp != VICIOUS_GFX10_DPP_NONE && src0) {
            if (exec != all) {
                vec[dst] = unknown;
                continue;
            }
            Lanes got;
            got.reserve(wave);
            bool ok = true;
            for (uint32_t l = 0; l < wave; ++l) {
                const auto d = dpp_lane(f, l);
                if (d && d->src < wave) {
                    got.push_back(d->zero ? Sym::konst(0) : (*src0)[d->src]);
                    if (!d->on) writes &= ~(uint64_t(1) << l);
                } else {
                    ok = false;
                }
            }
            if (ok) fetched = std::move(got);
        } else if (f.dpp == VICIOUS_GFX10_DPP_NONE && src0) {
            fetched = *src0;
        }
        const auto src = [&](uint32_t k) -> std::optional<Lanes> {
            if (k >= f.list_len) return std::nullopt;
            return lanes(f.list[k]);
        };
        Lanes result;
        if (modifiers || !fetched) {
            result = unknown;
        } else if (name == "v_mov_b32") {
            result = *fetched;
        } else if (name == "v_bfrev_b32") {
            result.reserve(wave);
            for (const Sym& s : *fetched) result.push_back(s.kind == Sym::K ? Sym::konst(reverse_bits(s.k)) : Sym{});
        } else if (name == "v_cndmask_b32") {
            const Lanes& a = *fetched;
            Value mask = ir::kNone;
            if (f.list_len > 2 && f.list[2].kind == VICIOUS_GFX10_OP_SCALAR) mask = inst.read(ir::S(f.list[2].a));
            const Lanes b = src(1).value_or(Lanes{});
            result.reserve(wave);
            for (uint32_t l = 0; l < wave; ++l) {
                const bool ok = a[l].kind == Sym::K && l < b.size() && b[l].kind == Sym::Own && mask != ir::kNone &&
                                has(masked, mask);
                result.push_back(ok ? Sym::red(std::nullopt, b[l].a, mask, a[l].k, uint64_t(1) << l) : Sym{});
            }
        } else if (name == "v_permlanex16_b32") {
            // Lanes of each row read the other row of their half; lane i's
            // pick is nibble i of {src2, src1}.
            const Lanes& a = *fetched;
            const auto sel = [&](uint32_t k) -> std::optional<uint32_t> {
                if (k >= f.list_len) return std::nullopt;
                return constant_of(f.list[k]);
            };
            const auto s1 = sel(1), s2 = sel(2);
            if (s1 && s2) {
                const uint64_t s = uint64_t(*s1) | uint64_t(*s2) << 32;
                result.reserve(wave);
                for (uint32_t l = 0; l < wave; ++l) {
                    const uint32_t other = (l & ~31u) | ((l & 16) ^ 16);
                    const auto pick = uint32_t((s >> (4 * (l & 15))) & 15);
                    result.push_back(a[other | pick]);
                }
            } else {
                result = unknown;
            }
        } else if (name == "v_sub_nc_u32") {
            // A prefix sum less the lane's own term: the exclusive one.
            const Lanes& a = *fetched;
            const Lanes b = src(1).value_or(Lanes{});
            const auto sum = [](const Sym& s) { return s.kind == Sym::Red && (!s.has_op || s.op == Op::AddU) && s.k == 0; };
            result.reserve(wave);
            for (uint32_t l = 0; l < wave; ++l) {
                Sym r;
                if (l < b.size() && sum(a[l]) && sum(b[l]) && a[l].a == b[l].a && a[l].b == b[l].b &&
                    (a[l].lanes & b[l].lanes) == b[l].lanes) {
                    const uint64_t rest = a[l].lanes & ~b[l].lanes;
                    r = rest == 0 ? Sym::konst(0) : Sym::red(Op::AddU, a[l].a, a[l].b, 0, rest);
                }
                result.push_back(r);
            }
        } else {
            const auto op = op_of(name);
            const auto b = src(1);
            if (op && b) {
                const Lanes& a = *fetched;
                result.reserve(wave);
                for (uint32_t l = 0; l < wave; ++l) result.push_back(combine(*op, a[l], (*b)[l]));
            } else {
                result = unknown;
            }
        }
        Lanes merged(wave);
        for (uint32_t l = 0; l < wave; ++l) merged[l] = ((writes >> l) & 1) != 0 ? result[l] : old[l];
        vec[dst] = std::move(merged);
    }
    return shapes(vec, uni, wave);
}

uint8_t saved_code(const ir::Inst& inst) {
    const auto& f = inst.fields;
    if (f.form == VICIOUS_GFX10_F_SOP && f.dst.kind == VICIOUS_GFX10_OP_SCALAR) return f.dst.a;
    return gfx10::kNull;
}

}  // namespace

std::map<size_t, Section> sections(const ir::Program& p, size_t block) {
    const auto& insts = p.blocks[block].insts;
    const uint32_t wave = p.wave64 ? 64 : 32;
    std::map<size_t, Section> out;
    size_t i = 0;
    while (i < insts.size()) {
        const ir::Inst& inst = insts[i];
        const auto& f = inst.fields;
        // EXEC becomes every lane: s_or_saveexec -1 or s_nand_saveexec 0.
        int all = -1;
        if (inst.name == "s_or_saveexec_b64" || inst.name == "s_or_saveexec_b32")
            all = 193;
        else if (inst.name == "s_nand_saveexec_b64" || inst.name == "s_nand_saveexec_b32")
            all = 128;
        const bool start = all >= 0 && f.form == VICIOUS_GFX10_F_SOP && f.list_len > 0 &&
                           f.list[0].kind == VICIOUS_GFX10_OP_CONST && f.list[0].a == all;
        Value saved = ir::kNone;
        if (start && f.form == VICIOUS_GFX10_F_SOP && f.dst.kind == VICIOUS_GFX10_OP_SCALAR)
            saved = inst.write(ir::S(f.dst.a));
        if (saved == ir::kNone) {
            ++i;
            continue;
        }
        size_t end = insts.size();
        for (size_t j = i + 1; j < insts.size(); ++j)
            if (insts[j].write(ir::S(gfx10::kExec)) != ir::kNone && insts[j].read(ir::S(saved_code(inst))) == saved) {
                end = j;
                break;
            }
        if (end == insts.size()) break;
        Section sec;
        sec.end = end;
        sec.shapes = simulate(insts, i + 1, end, wave, saved);
        out.emplace(i, std::move(sec));
        i = end + 1;
    }
    return out;
}

}  // namespace vicious::shader::emit::wave

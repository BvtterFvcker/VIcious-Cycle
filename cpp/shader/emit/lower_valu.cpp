// The lowering's vector ALU instructions: the dispatch, DPP lane moves and
// the 32-bit float, conversion, lane and mask operations (see lower.h).
#include <algorithm>
#include <bit>
#include <string_view>
#include <unordered_map>

#include "shader/emit/by_hash.h"
#include "shader/emit/lower.h"
#include "shader/emit/notes.h"

namespace vicious::shader::emit {

using ir::Operand;

namespace {

bool all_free(const Lower& l, const ir::Inst& in) {
    for (const Reg r : made::operands(l.x.p, in)) {
        if (!is_v(r)) continue;
        const auto v = read_of(in, r);
        if (!v || !l.free_.contains(*v)) return false;
    }
    return true;
}

V fbits(Module& m, float v) { return m.f32(std::bit_cast<uint32_t>(v)); }

// ---- the rounded reciprocal

// The largest exponent field rcp_rounded corrects: above it the reciprocal
// is near or below the smallest normal, where a host that flushes denormals
// may return zero.
constexpr uint32_t RCP_EXP_MAX = 251;

// Roundings to a whole number: a reciprocal they read soon after is
// corrected (rcp_quantized).
constexpr std::string_view RCP_QUANTIZERS[] = {
    "v_ceil_f32",    "v_floor_f32",   "v_trunc_f32",       "v_rndne_f32",       "v_fract_f32",
    "v_cvt_u32_f32", "v_cvt_i32_f32", "v_cvt_flr_i32_f32", "v_cvt_rpi_i32_f32",
};

// The most float operations (RCP_CARRIERS) a reciprocal may pass through to
// a rounding and be corrected.
constexpr uint32_t RCP_QUANT_DEPTH = 1;

// Float operations a reciprocal's error carries through on its way to a
// rounding.
constexpr std::string_view RCP_CARRIERS[] = {
    "v_mul_f32",        "v_mul_legacy_f32", "v_mac_f32",   "v_mac_legacy_f32", "v_fmac_f32",
    "v_fmac_legacy_f32", "v_mad_f32",       "v_madak_f32", "v_madmk_f32",      "v_mad_legacy_f32",
    "v_fma_f32",        "v_fmaak_f32",      "v_fmamk_f32", "v_fma_legacy_f32", "v_add_f32",
    "v_sub_f32",        "v_subrev_f32",     "v_min_f32",   "v_max_f32",
};

template <size_t N>
bool listed(const std::string_view (&names)[N], std::string_view name) {
    return std::find(std::begin(names), std::end(names), name) != std::end(names);
}

// Whether `u` copies or selects its operands, or applies bitwise operations
// to them (no float or integer reading of its own, no source modifiers): a
// reciprocal passes through it unchanged to whatever rounds it.
bool passes_through(const ir::Inst& u) {
    const std::string_view name = u.name;
    const auto& f = u.fields;
    if (f.form == VICIOUS_GFX10_F_VALU) {
        if (f.abs != 0 || f.neg != 0 || f.neg_hi != 0 || f.clamp != 0 || f.omod != 0) return false;
        return name == "v_mov_b32" || name == "v_cndmask_b32" || name == "v_readfirstlane_b32" ||
               name == "v_and_b32" || name == "v_or_b32" || name == "v_xor_b32" || name == "v_not_b32" ||
               name == "v_or3_b32" || name == "v_xor3_b32" || name == "v_and_or_b32" || name == "v_bfi_b32";
    }
    if (f.form == VICIOUS_GFX10_F_SOP)
        return name == "s_mov_b32" || name == "s_cmov_b32" || name == "s_cselect_b32" || name == "s_and_b32" ||
               name == "s_andn2_b32" || name == "s_or_b32" || name == "s_orn2_b32" || name == "s_xor_b32" ||
               name == "s_xnor_b32" || name == "s_nand_b32" || name == "s_nor_b32" || name == "s_not_b32";
    return false;
}

// Whether a rounding to a whole number (RCP_QUANTIZERS) reads the
// reciprocal `in` writes after at most RCP_QUANT_DEPTH float multiplies or
// adds (RCP_CARRIERS); moves, selects and phis count none. Only there is a
// quotient one ULP off a whole step off (the title's `ceil(w * rcp(w / 2))`);
// elsewhere it stays one ULP, which is not worth rcp_rounded's cost in every
// shader. Not followed, so left one ULP off where the host is: float
// compares, two carriers or more before the rounding, a clamp (v_med3_f32)
// before it, the reciprocal as v_mac's or v_fmac's accumulator, and a select
// with a modifier on either input.
bool rcp_quantized(const Lower& l, const ir::Inst& in) {
    const Program& p = l.x.p;
    const Readers& r = l.readers;
    std::unordered_map<Value, uint32_t> best;
    std::vector<std::pair<Value, uint32_t>> work;
    for (const auto& w : in.writes)
        if (ir::is_v(w.first)) work.emplace_back(w.second, 0);
    while (!work.empty()) {
        const auto [val, depth] = work.back();
        work.pop_back();
        if (const auto b = best.find(val); b != best.end() && b->second <= depth) continue;
        best[val] = depth;
        if (const auto it = r.phis.find(val); it != r.phis.end())
            for (const Value phi : it->second) work.emplace_back(phi, depth);
        const auto it = r.insts.find(val);
        if (it == r.insts.end()) continue;
        for (const Site& site : it->second) {
            const ir::Inst& u = p.blocks[site.first].insts[site.second];
            const auto operands = ir::operand_reads(u, p.wave64, p.vgprs);
            bool reads = false;
            for (const auto& rd : u.reads)
                if (rd.second == val && std::find(operands.begin(), operands.end(), rd.first) != operands.end()) {
                    reads = true;
                    break;
                }
            if (!reads) continue;
            if (listed(RCP_QUANTIZERS, u.name)) return true;
            uint32_t next;
            if (passes_through(u)) {
                next = depth;
            } else if (listed(RCP_CARRIERS, u.name) && depth < RCP_QUANT_DEPTH) {
                next = depth + 1;
            } else {
                continue;
            }
            for (const auto& w : u.writes)
                if (ir::is_v(w.first) || ir::is_s(w.first)) work.emplace_back(w.second, next);
        }
    }
    return false;
}

// `r`, the host's quotient `1 / a` (within a few ULP), moved to the
// reciprocal rounded to nearest. With `a = ma * 2^i` and `r = mr * 2^j`
// (24-bit mantissas, the hidden bit set), `ma * mr` is near 2^46 or 2^47,
// both multiples of 2^32, so its low 32 bits taken as signed are `d`, the
// product's distance from that power of two, exactly. One ULP of `r` moves
// `d` by `ma`, so `d / ma` (taken as `d` times `r` scaled to `1 / ma`,
// powers of two only) estimates how many ULPs `r` is off; `r` steps back by
// that, rounded, and one check then takes the last step: `r` is the rounded
// reciprocal where `|2d| < ma` (never equal: `1 / a` is not a midpoint).
// The estimate is within a ULP even when `r` sits across a power of two from
// the answer. `a` outside exponents 1 to RCP_EXP_MAX (zero, denormals,
// infinities, NaN, and those whose reciprocal is near or below the smallest
// normal, where the host may flush it) keeps the quotient as it is.
V rcp_rounded(Lower& l, V a, V r) {
    auto& m = l.s.m;
    const size_t c = l.cur;
    const V ab = l.as_int(a);
    const V r0 = l.as_int(r);
    const V frac = m.i32(0x7F'FFFF), hidden = m.i32(0x80'0000);
    const V zero = m.i32(0), one = m.i32(1), k23 = m.i32(23), k255 = m.i32(255);
    V ma = m.bin(c, Bin::And, ab, frac);
    ma = m.bin(c, Bin::Or, ma, hidden);
    V e = m.bin(c, Bin::LShr, ab, k23);
    e = m.bin(c, Bin::And, e, k255);
    const V e1 = m.bin(c, Bin::Sub, e, one);
    const V top = m.i32(RCP_EXP_MAX - 1);
    const V normal = m.cmp(c, pred::IULE, e1, top);
    V mr = m.bin(c, Bin::And, r0, frac);
    mr = m.bin(c, Bin::Or, mr, hidden);
    V d = m.bin(c, Bin::Mul, ma, mr);
    // 1 / ma = |r| * 2^(e - 127) * 2^-23; a's exponent bits as a float are
    // 2^(e - 127).
    const V abs = m.i32(0x7FFF'FFFF), exp = m.i32(0x7F80'0000);
    V inv = m.bin(c, Bin::And, r0, abs);
    inv = l.as_float(inv);
    V scale = m.bin(c, Bin::And, ab, exp);
    scale = l.as_float(scale);
    inv = m.bin(c, Bin::Mul, inv, scale);
    const V ulp = m.f32(0x3400'0000);
    inv = m.bin(c, Bin::Mul, inv, ulp);
    const V df = m.cast(c, Cast::SiToFp, d, l.s.t.f32);
    V off = m.bin(c, Bin::Mul, df, inv);
    off = l.unary(26, off);  // (round to nearest even)
    off = m.cast(c, Cast::FpToSi, off, l.s.t.i32);
    V rb = m.bin(c, Bin::Sub, r0, off);
    mr = m.bin(c, Bin::And, rb, frac);
    mr = m.bin(c, Bin::Or, mr, hidden);
    d = m.bin(c, Bin::Mul, ma, mr);
    const V d2 = m.bin(c, Bin::Shl, d, one);
    const V nma = m.bin(c, Bin::Sub, zero, ma);
    const V high = m.cmp(c, pred::SGT, d2, ma);
    const V down = m.select(c, high, one, zero);
    rb = m.bin(c, Bin::Sub, rb, down);
    const V low = m.cmp(c, pred::SLT, d2, nma);
    const V up = m.select(c, low, one, zero);
    rb = m.bin(c, Bin::Add, rb, up);
    rb = m.select(c, normal, rb, r0);
    return l.as_float(rb);
}

}  // namespace

void Lower::valu(const ir::Inst& in, size_t b, size_t i) {
    const auto& f = in.fields;
    const std::string_view name = in.name;
    const auto& comps = x.res.waterfall.compares;
    if (std::find(comps.begin(), comps.end(), Site{b, i}) != comps.end()) {
        lane(in, true);
        return;
    }
    if (ir::starts(name, "v_cmp_") || ir::starts(name, "v_cmpx_")) {
        const std::string_view rest = name.substr(ir::starts(name, "v_cmp_") ? 6 : 7);
        const bool fr = scalars.compares.contains({b, i}) && all_free(*this, in);
        free_on = fr;
        std::optional<Why> err;
        try {
            if (f.dpp != VICIOUS_GFX10_DPP_NONE) throw Refused{"a compare with DPP"};
            compare(in, rest);
        } catch (const Refused& e) {
            err = e.why;
        }
        free_on = false;
        if (fr && !err && is_scalar(f.dst))
            if (const auto lo = write_of(in, ir::S(f.dst.a))) free_bits.insert(*lo);
        if (err) {
            for (const auto& w : in.writes) lane_fail[w.second] = *err;
            throw Refused{*err};
        }
        return;
    }
    auto g = guard(b, i);
    if (f.dpp != VICIOUS_GFX10_DPP_NONE) {
        const auto [xv, enable] = dpp(in);
        if (g && enable) g = s.m.bin(cur, Bin::And, *g, *enable);
        else if (!g) g = enable;
        src0 = xv;
    }
    free_on = in.writes.size() == 1 && is_v(in.writes[0].first) && scalars.needed.contains(in.writes[0].second) &&
              all_free(*this, in);
    struct Back {
        Lower& l;
        ~Back() {
            l.free_on = false;
            l.src0.reset();
        }
    } back{*this};
    valu_op(in, g);
}

std::pair<V, std::optional<V>> Lower::dpp(const ir::Inst& in) {
    const auto& f = in.fields;
    if (f.list_len == 0 || !is_vector(f.list[0])) throw Refused{"a DPP operand"};
    const auto rv = read_of(in, ir::V(f.list[0].a));
    if (!rv) throw Refused{"a DPP operand"};
    const V xv = i32_of(*rv);
    const bool row = f.dpp == VICIOUS_GFX10_DPP_ROW;
    const uint16_t ctrl = f.dpp_ctrl;
    const bool quad = row && ctrl <= 0xFF;
    const bool mesh_quad = s.mesh.has_value() && quad;
    if (!mesh_quad) cross_lane(quad);
    std::optional<std::array<uint32_t, 4>> pixel_quad;
    if (row && ctrl <= 0xFF && s.pixel) {
        std::array<uint32_t, 4> pick{};
        for (uint32_t p = 0; p < 4; ++p) pick[p] = uint32_t(ctrl) >> (2 * p) & 3;
        pixel_quad = pick;
    }
    if (pixel_quad && row && f.row_mask == 0xF && f.bank_mask == 0xF) return {quad_read(xv, *pixel_quad), std::nullopt};
    const size_t c = cur;
    const V lane = lane_index();
    auto k = [&](uint32_t n) { return s.m.i32(n); };
    const V sixteen_mask = k(~15u);
    const V low = k(15);
    const V rowv = s.m.bin(c, Bin::And, lane, sixteen_mask);
    const V pos = s.m.bin(c, Bin::And, lane, low);
    V src_;
    std::optional<V> inside;
    std::optional<std::pair<uint8_t, uint8_t>> masks;
    bool zero = false;
    if (f.dpp == VICIOUS_GFX10_DPP_LANES) {
        const V seven = k(7);
        const V not7 = k(~7u);
        const V three = k(3);
        const V p = s.m.bin(c, Bin::And, lane, seven);
        const V sh = s.m.bin(c, Bin::Mul, p, three);
        const V sel = k(f.dpp_sel);
        V pick = s.m.bin(c, Bin::LShr, sel, sh);
        pick = s.m.bin(c, Bin::And, pick, seven);
        const V base = s.m.bin(c, Bin::And, lane, not7);
        src_ = s.m.bin(c, Bin::Or, base, pick);
    } else {
        const uint32_t n = ctrl & 15;
        if (ctrl <= 0xFF) {
            const V three = k(3);
            const V one = k(1);
            const V not3 = k(~3u);
            const V p = s.m.bin(c, Bin::And, lane, three);
            const V sh = s.m.bin(c, Bin::Shl, p, one);
            const V perm = k(ctrl);
            V pick = s.m.bin(c, Bin::LShr, perm, sh);
            pick = s.m.bin(c, Bin::And, pick, three);
            const V base = s.m.bin(c, Bin::And, lane, not3);
            src_ = s.m.bin(c, Bin::Or, base, pick);
        } else if ((ctrl >= 0x101 && ctrl <= 0x10F) || (ctrl >= 0x111 && ctrl <= 0x11F)) {
            const V nn = k(n);
            const bool to_left = ctrl < 0x110;
            src_ = s.m.bin(c, to_left ? Bin::Add : Bin::Sub, lane, nn);
            const V bound = to_left ? k(16 - n) : nn;
            inside = s.m.cmp(c, to_left ? pred::IULT : pred::IUGE, pos, bound);
        } else if (ctrl >= 0x121 && ctrl <= 0x12F) {
            const V nn = k(n);
            V t = s.m.bin(c, Bin::Sub, pos, nn);
            t = s.m.bin(c, Bin::And, t, low);
            src_ = s.m.bin(c, Bin::Or, rowv, t);
        } else if (ctrl == 0x140 || ctrl == 0x141) {
            const V m = k(ctrl == 0x140 ? 15 : 7);
            src_ = s.m.bin(c, Bin::Xor, lane, m);
        } else if (ctrl >= 0x150 && ctrl <= 0x15F) {
            const V nn = k(n);
            src_ = s.m.bin(c, Bin::Or, rowv, nn);
        } else if (ctrl >= 0x160 && ctrl <= 0x16F) {
            const V nn = k(n);
            src_ = s.m.bin(c, Bin::Xor, lane, nn);
        } else {
            throw Refused{"a DPP lane pattern"};
        }
        if (f.row_mask != 0xF || f.bank_mask != 0xF) masks = std::pair{f.row_mask, f.bank_mask};
        zero = f.bound_ctrl != 0;
    }
    V r = pixel_quad ? quad_read(xv, *pixel_quad) : mesh_quad ? quad_pick(xv, src_) : read_lane(xv, src_);
    std::optional<V> enable;
    if (inside) {
        if (zero) {
            const V z = k(0);
            r = s.m.select(c, *inside, r, z);
        } else {
            enable = inside;
        }
    }
    if (masks) {
        const V four = k(4);
        const V two = k(2);
        const V three = k(3);
        // Row (16 lanes, 0..3 across the console's 64-lane wave) and bank (4 lanes of a row)
        // write masks, by the console's lane: on a 32-lane host the upper half's lanes are
        // rows 2 and 3 of the mask, not 0 and 1.
        const V row_lane = console_lane();
        V ri = s.m.bin(c, Bin::LShr, row_lane, four);
        ri = s.m.bin(c, Bin::And, ri, three);
        V bi = s.m.bin(c, Bin::LShr, row_lane, two);
        bi = s.m.bin(c, Bin::And, bi, three);
        const V rm = k(masks->first);
        const V bm = k(masks->second);
        const V rb = s.m.bin(c, Bin::LShr, rm, ri);
        const V bb = s.m.bin(c, Bin::LShr, bm, bi);
        V both = s.m.bin(c, Bin::And, rb, bb);
        const V one = k(1);
        const V z = k(0);
        both = s.m.bin(c, Bin::And, both, one);
        const V on = s.m.cmp(c, pred::NE, both, z);
        enable = enable ? s.m.bin(c, Bin::And, *enable, on) : on;
    }
    return {r, enable};
}

void Lower::valu_op(const ir::Inst& in, std::optional<V> g) {
    const auto& v = in.fields;
    const std::string_view name = in.name;
    const size_t c = cur;
    auto fs = [&](size_t k) { return fsrc(in, k); };
    auto ss = [&](size_t k) { return src(in, k); };
    // Source k as bits, its abs and neg modifiers applied as sign-bit moves.
    auto modified_bits = [&](size_t k) {
        // the operand's bits as src reads them, without its refusal of modifiers
        if (k >= v.list_len) throw Refused{"a missing operand"};
        V x;
        if (src0 && k == 0) {
            x = *src0;
        } else {
            x = operand(in, v.list[k]);
            if (const auto sel = sdwa_src(in, k)) x = select_bits(x, sel->first, sel->second);
        }
        if ((v.abs >> k) & 1) x = s.m.bin(c, Bin::And, x, s.m.i32(0x7FFF'FFFFu));
        if ((v.neg >> k) & 1) x = s.m.bin(c, Bin::Xor, x, s.m.i32(0x8000'0000u));
        return x;
    };
    auto float_ = [&](V r) { write_f(in, r, g); };
    auto int_ = [&](V r) { write_i(in, r, g); };
    auto mask_rest = [&] {
        for (const auto& w : in.writes) vals.try_emplace(w.second, Val::missing("a lane mask read as data"));
    };
    auto carry_out = [&](V carry) {
        if (is_scalar(v.carry))
            if (const auto w = write_of(in, ir::S(v.carry.a))) lane_bits[*w] = carry;
    };
    auto first_vector = [&]() -> std::optional<uint8_t> {
        if (v.list_len > 0 && is_vector(v.list[0])) return v.list[0].a;
        return std::nullopt;
    };
    if (valu16(in, name, g)) return;
    if (ir::starts(name, "v_pk_")) {
        packed16(in, name.substr(5), g);
        return;
    }
    if (name == "v_mad_u64_u32") {
        V a = ss(0);
        V b = ss(1);
        const V xv = src64(in, 2);
        const Ty i64t = s.m.int_(64);
        s.flags |= flags::INT64;
        a = s.m.cast(c, Cast::ZExt, a, i64t);
        b = s.m.cast(c, Cast::ZExt, b, i64t);
        const V product = s.m.bin(c, Bin::Mul, a, b);
        const V r = s.m.bin(c, Bin::Add, product, xv);
        const V carry = s.m.cmp(c, pred::IULT, r, xv);
        if (!is_vector(v.dst)) throw Refused{"a 64-bit result"};
        const uint8_t reg = v.dst.a;
        const auto [lo, hi] = split64(r);
        write(in, ir::V(reg), lo, g);
        write(in, ir::V(reg + 1), hi, g);
        carry_out(carry);
        mask_rest();
        return;
    }
    if (name == "v_lshlrev_b64" || name == "v_lshrrev_b64" || name == "v_ashrrev_i64") {
        V n = ss(0);
        const V xv = src64(in, 1);
        const Ty i64t = s.m.int_(64);
        const V k63 = s.m.i32(63);
        n = s.m.bin(c, Bin::And, n, k63);
        n = s.m.cast(c, Cast::ZExt, n, i64t);
        const Bin op = name == "v_lshlrev_b64" ? Bin::Shl : name == "v_lshrrev_b64" ? Bin::LShr : Bin::AShr;
        const V r = s.m.bin(c, op, xv, n);
        if (!is_vector(v.dst)) throw Refused{"a 64-bit result"};
        const uint8_t reg = v.dst.a;
        const auto [lo, hi] = split64(r);
        write(in, ir::V(reg), lo, g);
        write(in, ir::V(reg + 1), hi, g);
        return;
    }
    if (name == "v_cubeid_f32" || name == "v_cubesc_f32" || name == "v_cubetc_f32" || name == "v_cubema_f32") {
        const V xv = fs(0);
        const V y = fs(1);
        const V z = fs(2);
        const V ax = unary(6, xv);
        const V ay = unary(6, y);
        const V az = unary(6, z);
        const V zx = s.m.cmp(c, pred::OGE, az, ax);
        const V zy = s.m.cmp(c, pred::OGE, az, ay);
        const V zmaj = s.m.bin(c, Bin::And, zx, zy);
        const V ymaj = s.m.cmp(c, pred::OGE, ay, ax);
        const V zero = s.m.f32(0);
        auto neg = [&](V t) { return s.m.cmp(c, pred::OLT, t, zero); };
        auto minus = [&](V t) {
            const V zz = s.m.f32(0x80000000u);
            return s.m.bin(c, Bin::Sub, zz, t);
        };
        auto pick = [&](V zv, V yv, V xv2) {
            const V t = s.m.select(c, ymaj, yv, xv2);
            return s.m.select(c, zmaj, zv, t);
        };
        V r;
        if (name == "v_cubeid_f32") {
            const V nz = neg(z);
            const V ny = neg(y);
            const V nx = neg(xv);
            const V f5 = fbits(s.m, 5.0f);
            const V f4 = fbits(s.m, 4.0f);
            const V f3 = fbits(s.m, 3.0f);
            const V f2 = fbits(s.m, 2.0f);
            const V f1 = fbits(s.m, 1.0f);
            const V f0 = fbits(s.m, 0.0f);
            const V zf = s.m.select(c, nz, f5, f4);
            const V yf = s.m.select(c, ny, f3, f2);
            const V xf = s.m.select(c, nx, f1, f0);
            r = pick(zf, yf, xf);
        } else if (name == "v_cubesc_f32") {
            const V nz = neg(z);
            const V nx = neg(xv);
            const V mx = minus(xv);
            const V mz = minus(z);
            const V zf = s.m.select(c, nz, mx, xv);
            const V xf = s.m.select(c, nx, z, mz);
            r = pick(zf, xv, xf);
        } else if (name == "v_cubetc_f32") {
            const V ny = neg(y);
            const V my = minus(y);
            const V mz = minus(z);
            const V yf = s.m.select(c, ny, mz, z);
            r = pick(my, yf, my);
        } else {
            const V t = pick(z, y, xv);
            const V two = fbits(s.m, 2.0f);
            r = s.m.bin(c, Bin::Mul, t, two);
        }
        float_(r);
        return;
    }
    if (name == "v_movrels_b32" || name == "v_movreld_b32" || name == "v_movrelsd_b32") {
        const auto m0v = read_of(in, ir::S(ir::kM0));
        if (!m0v) throw Refused{"M0"};
        const V m0 = i32_of(*m0v);
        const auto sv = first_vector();
        if (!sv || !is_vector(v.dst)) throw Refused{"an M0-relative move"};
        const uint8_t sreg = *sv;
        const uint8_t dreg = v.dst.a;
        const bool indexed_src = name != "v_movreld_b32";
        V value;
        if (indexed_src) {
            V r = s.m.i32(0);
            for (unsigned k = 0; k <= 255u - sreg; ++k) {
                const auto xr = read_of(in, ir::V(sreg + k));
                if (!xr) break;
                const V xv = i32_of(*xr);
                const V kk = s.m.i32(k);
                const V is = s.m.cmp(c, pred::EQ, m0, kk);
                r = s.m.select(c, is, xv, r);
            }
            value = r;
        } else {
            value = ss(0);
        }
        if (name == "v_movrels_b32") {
            int_(value);
            return;
        }
        for (unsigned k = 0; k <= 255u - dreg; ++k) {
            if (!write_of(in, ir::V(dreg + k))) break;
            V old;
            if (const auto o = read_of(in, ir::V(dreg + k))) old = i32_of(*o);
            else old = s.m.i32(0);
            const V kk = s.m.i32(k);
            const V is = s.m.cmp(c, pred::EQ, m0, kk);
            const V xv = s.m.select(c, is, value, old);
            write_placed(in, ir::V(dreg + k), xv, g);
        }
        return;
    }
    if (name == "v_swap_b32") {
        const auto sv = first_vector();
        if (!sv || !is_vector(v.dst)) throw Refused{"v_swap_b32"};
        const uint8_t sreg = *sv;
        const uint8_t dreg = v.dst.a;
        const auto ar = read_of(in, ir::V(dreg));
        if (!ar) throw Refused{"v_swap_b32"};
        const V a = i32_of(*ar);
        const auto br = read_of(in, ir::V(sreg));
        if (!br) throw Refused{"v_swap_b32"};
        const V b = i32_of(*br);
        write_placed(in, ir::V(dreg), b, g);
        if (dreg != sreg) write_placed(in, ir::V(sreg), a, g);
        return;
    }
    if (name == "v_ffbh_u32" || name == "v_ffbh_i32") {
        const V a = ss(0);
        int_(s.op(c, "unaryBits.i32", Attr::ReadNone, s.t.i32, name == "v_ffbh_u32" ? 33 : 34, {a}));
        return;
    }
    if (name == "v_mov_b32") {
        // abs and neg move the sign bit of the bits (a host fabs or fneg may flush a denormal or
        // quiet a signalling NaN); clamp and omod are float operations on the result.
        const V a = modified_bits(0);
        if (v.clamp || v.omod != 0) {
            float_(as_float(a));
            return;
        }
        int_(a);
        return;
    }
    if (name == "v_add_f32" || name == "v_sub_f32" || name == "v_subrev_f32" || name == "v_mul_f32" ||
        name == "v_mul_legacy_f32" || name == "v_max_f32" || name == "v_min_f32") {
        const V a = fs(0);
        const V bb = fs(1);
        V r;
        if (name == "v_add_f32") r = s.m.bin(c, Bin::Add, a, bb);
        else if (name == "v_sub_f32") r = s.m.bin(c, Bin::Sub, a, bb);
        else if (name == "v_subrev_f32") r = s.m.bin(c, Bin::Sub, bb, a);
        else if (name == "v_mul_f32") r = s.m.bin(c, Bin::Mul, a, bb);
        else if (name == "v_mul_legacy_f32") r = legacy_mul(in, a, bb);
        else if (name == "v_max_f32") r = max_min(true, a, bb);
        else r = max_min(false, a, bb);
        float_(r);
        return;
    }
    if (name == "v_fma_f32" || name == "v_fmaak_f32" || name == "v_fmamk_f32") {
        const V a = fs(0);
        const V bb = fs(1);
        const V cc = fs(2);
        float_(fmad(a, bb, cc));
        return;
    }
    if (name == "v_div_scale_f32") {
        const V a = fs(0);
        const V den = fs(1);
        const V num = fs(2);
        const V ai = as_int(a);
        const V ni = as_int(num);
        const V di = as_int(den);
        const V k23 = s.m.i32(23);
        const V k255 = s.m.i32(0xFF);
        const V kabs = s.m.i32(0x7FFFFFFF);
        const V zero = s.m.i32(0);
        const V k23_exp = s.m.i32(23);
        const V k232_exp = s.m.i32(232);
        const V k96 = s.m.i32(96);
        auto exp_of = [&](V t) {
            const V sh = s.m.bin(c, Bin::LShr, t, k23);
            return s.m.bin(c, Bin::And, sh, k255);
        };
        const V e1 = exp_of(ni);
        const V e2 = exp_of(di);
        const V n_abs = s.m.bin(c, Bin::And, ni, kabs);
        const V d_abs = s.m.bin(c, Bin::And, di, kabs);
        const V z1 = s.m.cmp(c, pred::EQ, n_abs, zero);
        const V z2 = s.m.cmp(c, pred::EQ, d_abs, zero);
        const V any_zero = s.m.bin(c, Bin::Or, z1, z2);
        const V s1 = s.m.cmp(c, pred::EQ, e1, k255);
        const V s2 = s.m.cmp(c, pred::EQ, e2, k255);
        const V a12 = s.m.bin(c, Bin::Or, s1, s2);
        const V special = s.m.bin(c, Bin::Or, a12, any_zero);
        const V is_den = s.m.cmp(c, pred::EQ, ai, di);
        const V diff = s.m.bin(c, Bin::Sub, e2, e1);
        const V den_tiny = s.m.cmp(c, pred::IULE, e2, k23_exp);
        const V den_huge = s.m.cmp(c, pred::IUGE, e2, k232_exp);
        const V num_tiny_exp = s.m.cmp(c, pred::IULE, e1, k23_exp);
        const V num_huge = s.m.cmp(c, pred::IUGE, e1, k232_exp);
        V num_gap = s.m.cmp(c, pred::SGE, diff, k96);
        const V t1 = s.m.bool_(true);
        const V not_den_huge = s.m.bin(c, Bin::Xor, den_huge, t1);
        num_gap = s.m.bin(c, Bin::And, num_gap, not_den_huge);
        const V num_tiny = s.m.bin(c, Bin::Or, num_tiny_exp, num_gap);
        const V up_raw = s.m.select(c, is_den, den_tiny, num_tiny);
        const V dn_raw = s.m.select(c, is_den, den_huge, num_huge);
        const V t2 = s.m.bool_(true);
        const V not_special = s.m.bin(c, Bin::Xor, special, t2);
        const V up = s.m.bin(c, Bin::And, up_raw, not_special);
        const V dn = s.m.bin(c, Bin::And, dn_raw, not_special);
        const V x_tiny = s.m.bin(c, Bin::Xor, den_tiny, num_tiny);
        const V x_huge = s.m.bin(c, Bin::Xor, den_huge, num_huge);
        const V uncancelled = s.m.bin(c, Bin::Or, x_tiny, x_huge);
        const V flag_raw = s.m.select(c, is_den, uncancelled, up_raw);
        const V flag = s.m.bin(c, Bin::And, flag_raw, not_special);
        const V k_up = s.m.f32(0x5F800000);
        const V k_dn = s.m.f32(0x1F800000);
        const V a_up = s.m.bin(c, Bin::Mul, a, k_up);
        const V a_dn = s.m.bin(c, Bin::Mul, a, k_dn);
        V r = s.m.select(c, dn, a_dn, a);
        r = s.m.select(c, up, a_up, r);
        const V qnan = s.m.f32(0x7FC00000);
        r = s.m.select(c, any_zero, qnan, r);
        float_(r);
        carry_out(flag);
        mask_rest();
        return;
    }
    if (name == "v_div_fmas_f32") {
        const V a = fs(0);
        const V bb = fs(1);
        const V cc = fs(2);
        std::optional<Bool> m;
        if (const auto vr = read_of(in, ir::S(ir::kVcc)))
            if (const auto it = ix.masks.find(*vr); it != ix.masks.end()) m = it->second;
        if (!m) throw Refused{"v_div_fmas_f32 without VCC"};
        const V vcc = boolean(*m, c);
        const V tmp = fmad(a, bb, cc);
        const V ci = as_int(cc);
        const V k23 = s.m.i32(23);
        const V k255 = s.m.i32(0xFF);
        const V k128 = s.m.i32(128);
        const V sh = s.m.bin(c, Bin::LShr, ci, k23);
        const V ex = s.m.bin(c, Bin::And, sh, k255);
        const V exp_ge = s.m.cmp(c, pred::IUGE, ex, k128);
        const V k_up = s.m.f32(0x5F800000);
        const V k_dn = s.m.f32(0x1F800000);
        const V scale = s.m.select(c, exp_ge, k_up, k_dn);
        const V scaled = s.m.bin(c, Bin::Mul, tmp, scale);
        float_(s.m.select(c, vcc, scaled, tmp));
        return;
    }
    if (name == "v_div_fixup_f32") {
        const V q = fs(0);
        const V den = fs(1);
        const V num = fs(2);
        const V qi = as_int(q);
        const V di = as_int(den);
        const V ni = as_int(num);
        const V ksign = s.m.i32(0x80000000u);
        const V kabs = s.m.i32(0x7FFFFFFF);
        const V kinf = s.m.i32(0x7F800000);
        const V kqnan_bit = s.m.i32(0x00400000);
        const V kneg_qnan = s.m.i32(0xFFC00000u);
        const V zero = s.m.i32(0);
        const V xnd = s.m.bin(c, Bin::Xor, ni, di);
        const V sign = s.m.bin(c, Bin::And, xnd, ksign);
        const V q_abs = s.m.bin(c, Bin::And, qi, kabs);
        const V d_abs = s.m.bin(c, Bin::And, di, kabs);
        const V n_abs = s.m.bin(c, Bin::And, ni, kabs);
        const V q_nan = s.m.cmp(c, pred::IUGT, q_abs, kinf);
        const V d_nan = s.m.cmp(c, pred::IUGT, d_abs, kinf);
        const V n_nan = s.m.cmp(c, pred::IUGT, n_abs, kinf);
        const V d_inf = s.m.cmp(c, pred::EQ, d_abs, kinf);
        const V n_inf = s.m.cmp(c, pred::EQ, n_abs, kinf);
        const V d_zero = s.m.cmp(c, pred::EQ, d_abs, zero);
        const V n_zero = s.m.cmp(c, pred::EQ, n_abs, zero);
        const V both_inf = s.m.bin(c, Bin::And, n_inf, d_inf);
        const V both_zero = s.m.bin(c, Bin::And, n_zero, d_zero);
        const V invalid = s.m.bin(c, Bin::Or, both_inf, both_zero);
        const V make_inf = s.m.bin(c, Bin::Or, n_inf, d_zero);
        const V make_zero = s.m.bin(c, Bin::Or, d_inf, n_zero);
        const V signed_q = s.m.bin(c, Bin::Or, sign, q_abs);
        const V signed_inf = s.m.bin(c, Bin::Or, sign, kinf);
        const V n_qnan = s.m.bin(c, Bin::Or, ni, kqnan_bit);
        const V d_qnan = s.m.bin(c, Bin::Or, di, kqnan_bit);
        V r = s.m.select(c, q_nan, signed_inf, signed_q);
        r = s.m.select(c, make_zero, sign, r);
        r = s.m.select(c, make_inf, signed_inf, r);
        r = s.m.select(c, invalid, kneg_qnan, r);
        r = s.m.select(c, d_nan, d_qnan, r);
        r = s.m.select(c, n_nan, n_qnan, r);
        float_(as_float(r));
        return;
    }
    if (name == "v_fmac_f32" || name == "v_mac_f32" || name == "v_mac_legacy_f32") {
        const V a = fs(0);
        const V bb = fs(1);
        if (!is_vector(v.dst)) throw Refused{"an accumulator"};
        const auto accv = read_of(in, ir::V(v.dst.a));
        if (!accv) throw Refused{"an accumulator"};
        V acc;
        if (const auto it = floats.find(*accv); it != floats.end()) acc = it->second;
        else acc = as_float(i32_of(*accv));
        V r;
        if (name == "v_fmac_f32") {
            r = fmad(a, bb, acc);
        } else if (name == "v_mac_f32") {
            const V m = s.m.bin(c, Bin::Mul, a, bb);
            r = s.m.bin(c, Bin::Add, m, acc);
        } else {
            const V m = legacy_mul(in, a, bb);
            r = s.m.bin(c, Bin::Add, m, acc);
        }
        float_(r);
        return;
    }
    if (name == "v_mad_f32" || name == "v_madak_f32" || name == "v_madmk_f32" || name == "v_mad_legacy_f32") {
        const V a = fs(0);
        const V bb = fs(1);
        const V cc = fs(2);
        const V m = name == "v_mad_legacy_f32" ? legacy_mul(in, a, bb) : s.m.bin(c, Bin::Mul, a, bb);
        float_(s.m.bin(c, Bin::Add, m, cc));
        return;
    }
    if (name == "v_max3_f32" || name == "v_min3_f32" || name == "v_med3_f32") {
        const V a = fs(0);
        const V bb = fs(1);
        const V cc = fs(2);
        V r;
        if (name == "v_max3_f32") {
            const V t = max_min(true, a, bb);
            r = max_min(true, t, cc);
        } else if (name == "v_min3_f32") {
            const V t = max_min(false, a, bb);
            r = max_min(false, t, cc);
        } else {
            r = med3(a, bb, cc);
        }
        float_(r);
        return;
    }
    if (name == "v_rcp_f32" || name == "v_rcp_iflag_f32") {
        // The host's f32 divide is not exact (D3D allows 2.5 ULP; NVIDIA's
        // 1/x is one ULP off for some x). Where a rounding to a whole number
        // reads the reciprocal soon after (rcp_quantized) that ULP can be a
        // whole step: the title takes `ceil(w * rcp(w / 2))` for a scale of
        // 2, which one ULP high makes 3 (1/984 at a 1968 wide render; the
        // water's reflections resolve in 4x4 squares). There the quotient is
        // corrected to the rounded reciprocal (rcp_rounded); about 1 in 90 of
        // the title's reciprocals. v_rcp_iflag_f32 is left as it is: its
        // common use is the unsigned divide's estimate, which the divide
        // corrects itself.
        const V a = fs(0);
        const V one = fbits(s.m, 1.0f);
        V r = s.m.bin(c, Bin::SDiv, one, a);
        if (name == "v_rcp_f32" && rcp_quantized(*this, in)) r = rcp_rounded(*this, a, r);
        float_(r);
        return;
    }
    if (name == "v_rsq_f32" || name == "v_sqrt_f32" || name == "v_log_f32" || name == "v_exp_f32" ||
        name == "v_fract_f32" || name == "v_trunc_f32" || name == "v_floor_f32" || name == "v_ceil_f32" ||
        name == "v_rndne_f32" || name == "v_sin_f32" || name == "v_cos_f32") {
        const V a = fs(0);
        uint32_t op;
        if (name == "v_rsq_f32") op = 25;
        else if (name == "v_sqrt_f32") op = 24;
        else if (name == "v_log_f32") op = 23;
        else if (name == "v_exp_f32") op = 21;
        else if (name == "v_fract_f32") op = 22;
        else if (name == "v_trunc_f32") op = 29;
        else if (name == "v_floor_f32") op = 27;
        else if (name == "v_ceil_f32") op = 28;
        else if (name == "v_rndne_f32") op = 26;
        else if (name == "v_sin_f32") op = 13;
        else op = 12;
        V r;
        if (op == 12 || op == 13) r = trig_turns(a, op == 12);
        else if (op == 22) r = fract(a, 1.0f, std::bit_cast<float>(0x3F7FFFFFu));
        else r = unary(op, a);
        float_(r);
        return;
    }
    if (name == "v_cvt_i32_f32" || name == "v_cvt_u32_f32" || name == "v_cvt_flr_i32_f32" ||
        name == "v_cvt_rpi_i32_f32") {
        V a = fs(0);
        if (name == "v_cvt_rpi_i32_f32") {
            // The floor of the exact x + 0.5: a float addition first rounds values just below
            // 0.5 (0.49999997) up to 1.0 and moves odd integers in [2^23, 2^24) up by one.
            const V h = fbits(s.m, 0.5f);
            const V down = unary(27, a);
            const V frac = s.m.bin(c, Bin::Sub, a, down);
            const V up = s.m.cmp(c, pred::OGE, frac, h);
            const V next = s.m.bin(c, Bin::Add, down, fbits(s.m, 1.0f));
            a = s.m.select(c, up, next, down);
        } else if (name == "v_cvt_flr_i32_f32") {
            a = unary(27, a);
        }
        const Cast op = name == "v_cvt_u32_f32" ? Cast::FpToUi : Cast::FpToSi;
        int_(s.m.cast(c, op, a, s.t.i32));
        return;
    }
    if (name == "v_permlane16_b32" || name == "v_permlanex16_b32") {
        cross_lane(false);
        const V xv = ss(0);
        const V s1 = ss(1);
        const V s2 = ss(2);
        const Ty i32t = s.t.i32;
        const V lane = s.op(c, "waveGetLaneIndex", Attr::ReadOnly, i32t, 111, {});
        const V k15 = s.m.i32(15);
        const V k8 = s.m.i32(8);
        const V k7 = s.m.i32(7);
        const V k2 = s.m.i32(2);
        const V k16 = s.m.i32(16);
        const V not31 = s.m.i32(~31u);
        const V not15 = s.m.i32(~15u);
        const V low = s.m.bin(c, Bin::And, lane, k15);
        const V hi_word = s.m.cmp(c, pred::IUGE, low, k8);
        const V word = s.m.select(c, hi_word, s2, s1);
        const V n = s.m.bin(c, Bin::And, low, k7);
        const V sh = s.m.bin(c, Bin::Shl, n, k2);
        V pick = s.m.bin(c, Bin::LShr, word, sh);
        pick = s.m.bin(c, Bin::And, pick, k15);
        V row;
        if (name == "v_permlanex16_b32") {
            const V half = s.m.bin(c, Bin::And, lane, not31);
            V other = s.m.bin(c, Bin::And, lane, k16);
            other = s.m.bin(c, Bin::Xor, other, k16);
            row = s.m.bin(c, Bin::Or, half, other);
        } else {
            row = s.m.bin(c, Bin::And, lane, not15);
        }
        const V from = s.m.bin(c, Bin::Or, row, pick);
        int_(read_lane(xv, from));
        return;
    }
    if (name == "v_cvt_f32_f64") {
        const auto [lo, hi] = f64_pair(in, 0);
        const V bits = f64_to_f32_bits(lo, hi);
        float_(as_float(bits));
        return;
    }
    if (name == "v_cvt_f32_i32" || name == "v_cvt_f32_u32" || ir::starts(name, "v_cvt_f32_ubyte")) {
        const bool ubyte = ir::starts(name, "v_cvt_f32_ubyte");
        if (!ubyte || (name.size() == 16 && name[15] >= '0' && name[15] <= '3')) {
            V a = ss(0);
            if (ubyte) {
                const V sh = s.m.i32(8 * uint32_t(name[15] - '0'));
                const V ff = s.m.i32(0xff);
                a = s.m.bin(c, Bin::LShr, a, sh);
                a = s.m.bin(c, Bin::And, a, ff);
            }
            const Cast op = name == "v_cvt_f32_i32" ? Cast::SiToFp : Cast::UiToFp;
            float_(s.m.cast(c, op, a, s.t.f32));
            return;
        }
    }
    if (name == "v_fma_mix_f32" || name == "v_fma_mixlo_f16" || name == "v_fma_mixhi_f16") {
        std::vector<V> xs;
        for (uint32_t i = 0; i < 3; ++i) {
            if (i >= v.list_len) throw Refused{"a missing operand"};
            const Operand& op = v.list[i];
            V xv;
            if ((v.opsel_hi >> i & 1) != 0) {
                const V t = f16_operand(in, op);
                V h = t;
                if ((v.opsel >> i & 1) != 0) {
                    const V k16 = s.m.i32(16);
                    h = s.m.bin(c, Bin::LShr, t, k16);
                }
                xv = s.op(c, "legacyF16ToF32", Attr::ReadNone, s.t.f32, 131, {h});
            } else {
                xv = as_float(operand(in, op));
            }
            if ((v.neg_hi >> i & 1) != 0) xv = unary(6, xv);
            if ((v.neg >> i & 1) != 0) {
                const V z = s.m.f32(0x80000000u);
                xv = s.m.bin(c, Bin::Sub, z, xv);
            }
            xs.push_back(xv);
        }
        V r = fmad(xs[0], xs[1], xs[2]);
        if (name == "v_fma_mix_f32") {
            float_(r);
            return;
        }
        if (v.clamp) r = unary(7, r);
        if (!is_vector(v.dst)) throw Refused{"a mixed-precision result"};
        const uint8_t reg = v.dst.a;
        std::optional<V> oldv;
        if (const auto o = read_of(in, ir::V(reg))) {
            try {
                oldv = i32_of(*o);
            } catch (const Refused&) {
            }
        }
        V old = oldv ? *oldv : s.m.i32(0);
        V h = f16_narrow(r, false);
        uint32_t keep;
        if (name == "v_fma_mixhi_f16") {
            const V k16 = s.m.i32(16);
            keep = 0xFFFF;
            h = s.m.bin(c, Bin::Shl, h, k16);
        } else {
            keep = 0xFFFF0000u;
        }
        const V kv = s.m.i32(keep);
        old = s.m.bin(c, Bin::And, old, kv);
        const V xv = s.m.bin(c, Bin::Or, old, h);
        write(in, ir::V(reg), xv, g);
        return;
    }
    if (name == "v_cvt_pkrtz_f16_f32") {
        const V a = fs(0);
        const V bb = fs(1);
        const V lo = f16_short(a, true, false);
        V hi = f16_short(bb, true, false);
        const V sh = s.m.i32(16);
        hi = s.m.bin(c, Bin::Shl, hi, sh);
        int_(s.m.bin(c, Bin::Or, lo, hi));
        return;
    }
    if (name == "v_cvt_f16_f32" && v.opsel == 0) {
        const V a = fs(0);
        V r = f16_narrow(a, false);
        if (!is_vector(v.dst)) throw Refused{"a 16-bit result outside a VGPR"};
        r = low_half(in, v.dst.a, r);
        int_(r);
        return;
    }
    if (name == "v_pack_b32_f16") {
        std::vector<V> halves_;
        for (uint32_t k = 0; k < 2; ++k) {
            if (k >= v.list_len) throw Refused{"a missing operand"};
            V xv = f16_operand(in, v.list[k]);
            if ((v.opsel >> k & 1) != 0) {
                const V k16 = s.m.i32(16);
                xv = s.m.bin(c, Bin::LShr, xv, k16);
            }
            const V mask = s.m.i32((v.abs >> k & 1) != 0 ? 0x7FFF : 0xFFFF);
            xv = s.m.bin(c, Bin::And, xv, mask);
            if ((v.neg >> k & 1) != 0) {
                const V sign = s.m.i32(0x8000);
                xv = s.m.bin(c, Bin::Xor, xv, sign);
            }
            halves_.push_back(xv);
        }
        const V k16 = s.m.i32(16);
        const V hi = s.m.bin(c, Bin::Shl, halves_[1], k16);
        int_(s.m.bin(c, Bin::Or, halves_[0], hi));
        return;
    }
    if (name == "v_cvt_f32_f16" && v.opsel == 0) {
        const V a = ss(0);
        float_(s.op(c, "legacyF16ToF32", Attr::ReadNone, s.t.f32, 131, {a}));
        return;
    }
    if (name == "v_cndmask_b32") {
        static constexpr Why UNTRACKED = "a select on an untracked mask";
        std::optional<Value> mask;
        if (v.list_len > 2 && is_scalar(v.list[2])) mask = read_of(in, ir::S(v.list[2].a));
        std::optional<V> answer;
        if (mask && free_on && free_bits.contains(*mask))
            if (const auto it = lane_bits.find(*mask); it != lane_bits.end()) answer = it->second;
        if (!answer) free_on = false;
        std::optional<Bool> tracked;
        if (mask)
            if (const auto it = ix.masks.find(*mask); it != ix.masks.end()) tracked = it->second;
        V cond;
        if (answer) {
            cond = *answer;
        } else if (tracked) {
            cond = boolean(*tracked, c);
        } else if (mask_data == MaskData::Console) {
            if (local) throw Refused{"a constant lane mask in a half-wave"};
            if (!mask) throw Refused{UNTRACKED};
            V lo;
            try {
                lo = i32_of(*mask);
            } catch (const Refused&) {
                throw Refused{UNTRACKED};
            }
            std::optional<Value> high;
            if (v.list_len > 2 && is_scalar(v.list[2]) && x.native.wave64) {
                high = read_of(in, ir::S(v.list[2].a + 1));
                if (!high) throw Refused{UNTRACKED};
            }
            std::optional<V> hi;
            if (high) {
                try {
                    hi = i32_of(*high);
                } catch (const Refused&) {
                    throw Refused{UNTRACKED};
                }
            }
            cross_lane(false);
            cond = lane_bit(c, lo, hi);
        } else {
            throw Refused{UNTRACKED};
        }
        // abs and neg as sign-bit moves on the bits the select passes through (a host fabs or
        // fneg may flush a denormal or quiet a signalling NaN).
        const V a = modified_bits(0);
        const V bb = modified_bits(1);
        int_(s.m.select(c, cond, bb, a));
        return;
    }
    if (name == "v_add_co_u32" || name == "v_sub_co_u32" || name == "v_subrev_co_u32" || name == "v_add_co_ci_u32" ||
        name == "v_sub_co_ci_u32" || name == "v_subrev_co_ci_u32") {
        V a = ss(0);
        V bb = ss(1);
        if (ir::has(name, "subrev")) std::swap(a, bb);
        std::optional<V> cin;
        if (ir::ends(name, "_ci_u32")) {
            std::optional<Bool> m;
            if (v.list_len > 2 && is_scalar(v.list[2]))
                if (const auto mv = read_of(in, ir::S(v.list[2].a)))
                    if (const auto it = ix.masks.find(*mv); it != ix.masks.end()) m = it->second;
            if (!m) throw Refused{"a carry-in from an untracked mask"};
            cin = boolean(*m, c);
        }
        const auto [r, carry] = add_sub_carry(c, ir::starts(name, "v_add"), a, bb, cin);
        int_(r);
        carry_out(carry);
        mask_rest();
        return;
    }
    if (name == "v_readlane_b32") {
        const V a = ss(0);
        const V lane = ss(1);
        if (mask_data == MaskData::Host && lane.kind != V::Const) s.flags |= flags::WAVE_OPS;
        else cross_lane(false);
        if (exchange) {
            const uint32_t slot = std::get<0>(*exchange);
            if (local && local_any) {
                const V k31 = s.m.i32(31);
                const V here = s.m.bin(cur, Bin::And, lane, k31);
                int_(read_lane(a, here));
                return;
            }
            if (local) throw Refused{"a lane read in a half-wave"};
            if (std::get<1>(*exchange)) {
                int_(read_lane(a, lane));
                return;
            }
            if (!all_lanes(cur_ir)) {
                need(cur_ir);
                throw Refused{"a lane read where not every lane runs"};
            }
            if (batch_slots) {
                int_(lane_reads(in, a, lane));
                return;
            }
            const V cl = console_lane();
            const V is = s.m.cmp(cur, pred::EQ, cl, lane);
            // (A swap of one word: its place is settled with theirs.)
            const V kx = s.m.bin(cur, Bin::Add, exchange_pair(slot), s.m.i32(0));
            const auto at = begin_guarded(is);
            const V lds_ = s.lds();
            const V ptr = s.m.element(cur, lds_, kx);
            s.m.store(cur, ptr, a);
            end_guarded(at, {});
            const size_t c2 = cur;
            const V met = group_sync(c2);
            const V ptr2 = s.m.element(c2, lds_, kx);
            const V r = s.m.load(c2, ptr2);
            swaps.push_back({kx, met, group_sync(c2)});
            notes().swapped += 1;
            ++notes().swaps;
            int_(r);
            return;
        }
        int_(helper_reads_own(a, read_lane(a, lane)));
        return;
    }
    if (name == "v_writelane_b32") {
        const V a = ss(0);
        const V lane = ss(1);
        if (!is_vector(v.dst)) throw Refused{"a lane write"};
        V old;
        if (const auto o = read_of(in, ir::V(v.dst.a))) old = i32_of(*o);
        else old = s.m.i32(0);
        cross_lane(false);
        if (local && !local_any) throw Refused{"a lane write in a half-wave"};
        const V me = console_lane();
        const V is = s.m.cmp(c, pred::EQ, me, lane);
        int_(s.m.select(c, is, a, old));
        return;
    }
    if (name == "v_readfirstlane_b32") {
        const auto& wreads = x.res.waterfall.reads;
        if (!in.writes.empty() &&
            std::find(wreads.begin(), wreads.end(), in.writes[0].second) != wreads.end()) {
            int_(ss(0));
            return;
        }
        const auto fv = first_vector();
        std::optional<Value> first_read;
        if (fv) first_read = read_of(in, ir::V(*fv));
        if (first_read && own_bits_.alike.contains(*first_read)) {
            int_(ss(0));
            return;
        }
        if (made_of.reads.contains(cur_site) && first_read)
            if (const auto it = made.find(*first_read); it != made.end()) {
                int_(it->second);
                return;
            }
        if (scalars.reads.contains({cur_ir, cur_inst}) && first_read)
            if (const auto it = free_.find(*first_read); it != free_.end()) {
                int_(it->second);
                return;
            }
        const V a = ss(0);
        if (fv && halves && !(exchange && !std::get<1>(*exchange)) && !local) half_first(in);
        bool alike = true;
        if (fv) alike = first_read && (alike_ ? alike_->holds(*first_read, cur_ir) : uniform.contains(*first_read));
        if (alike && alike_) {
            int_(a);
            return;
        }
        const auto [mine, any] = first_lane(a, g);
        const bool halves_ = exchange && !std::get<1>(*exchange) && !local;
        V r = mine;
        if (halves_ && !alike) {
            if (!all_lanes(cur_ir)) {
                if (g && loop_ends_on(in.writes[0].second)) {
                    need(cur_ir);
                    throw Refused{"a first-lane read a loop ends on where not every lane runs"};
                }
                half_first(in);
                int_(mine);
                return;
            }
            const size_t c2 = cur;
            if (!g && (shader_opt() & opt::FIRST) != 0) {
                r = exchange_halves(c2, mine).first;
            } else {
                const Ty i32t = s.t.i32;
                const V has = s.m.cast(c2, Cast::ZExt, any, i32t);
                const auto both = exchange_halves(c2, std::vector<V>{has, mine});
                const auto [lo_has, hi_has] = both[0];
                const auto [lo, hi0] = both[1];
                const V z = s.m.i32(0);
                // One select on one condition: the upper half's lane only where the lower half
                // has none in EXEC; with neither half in EXEC the console reads lane 0, the lower
                // half's. Two nested selects (lower ? lo : (upper ? hi : lo)) of the same truth
                // table returned the upper half's lane with both halves empty on NVIDIA's 610.88
                // driver.
                const V lo_none = s.m.cmp(c2, pred::EQ, lo_has, z);
                const V in_hi = s.m.cmp(c2, pred::NE, hi_has, z);
                const V use_hi = s.m.bin(c2, Bin::And, in_hi, lo_none);
                r = s.m.select(c2, use_hi, hi0, lo);
            }
        }
        r = helper_reads_own(a, r);
        int_(r);
        return;
    }
    int_(integer(in, name));
}

}  // namespace vicious::shader::emit

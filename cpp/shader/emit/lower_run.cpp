// Lowering's main circle dance, code stone table, global hauls, full belly-herd slices, inputs and berry lookup (spy
// lower.h).
#include <algorithm>
#include <bit>
#include <string>

#include "shader/emit/env.h"
#include "shader/emit/lower.h"
#include "shader/emit/notes.h"
#include "shader/spill/spill.h"

namespace vicious::shader::emit {

using ir::Operand;

std::optional<uint8_t> interp_mode(io::Barycentric kind) {
    switch (kind) {
    case io::Barycentric::PerspectiveCenter: return uint8_t(2);
    case io::Barycentric::PerspectiveCentroid: return uint8_t(3);
    case io::Barycentric::PerspectiveSample: return uint8_t(6);
    case io::Barycentric::LinearCenter: return uint8_t(4);
    case io::Barycentric::LinearCentroid: return uint8_t(5);
    case io::Barycentric::LinearSample: return uint8_t(7);
    default: return std::nullopt;  // Pull model
    }
}

V Lower::code_dword(V byte) {
    if (!code_table) {
        std::optional<uint32_t> first;
        auto take = [&](const resource::Address& a) {
            if (a.param != resource::kCode) return;
            const uint32_t o = a.offset & ~3u;
            if (!first || o < *first) first = o;
        };
        for (const auto& [site, a] : x.res.scalar) take(a);
        for (const auto& d : x.res.descriptors)
            for (const auto* l : leaves(d.source))
                if (l->kind == resource::SourceKind::Built) take(l->address);
        if (!first) throw Refused{"a code table"};
        size_t end = 0;
        for (const auto& b : x.p.blocks)
            for (const auto& i : b.insts) end = std::max(end, i.machine.offset + 4 * i.machine.words.size());
        const uint32_t code_end = uint32_t(end);
        uint32_t at = *first;
        if (size_t(code_end) < x.native.code.size()) at = std::max(at, code_end & ~3u);
        const auto& code = x.native.code;
        if (at > code.size()) throw Refused{"a code table past the code"};
        std::vector<uint32_t> words;
        for (size_t k = at; k < code.size(); k += 4) {
            uint8_t w[4] = {0, 0, 0, 0};
            for (size_t j = 0; j < 4 && k + j < code.size(); ++j) w[j] = code[k + j];
            words.push_back(uint32_t(w[0]) | uint32_t(w[1]) << 8 | uint32_t(w[2]) << 16 | uint32_t(w[3]) << 24);
        }
        if (words.empty()) throw Refused{"a code table past the code"};
        std::vector<V> elems;
        elems.reserve(words.size());
        for (uint32_t w : words) elems.push_back(s.m.i32(w));
        const Ty arr = s.m.array(uint32_t(words.size()), s.t.i32);
        const V init = s.m.aggregate(arr, elems);
        const V g = s.m.constant_global("code", init);
        code_table = std::tuple{g, at, uint32_t(words.size())};
    }
    const auto [g, base, len] = *code_table;
    const size_t c = cur;
    const V k = s.m.i32(base);
    const V rel = s.m.bin(c, Bin::Sub, byte, k);
    const V two = s.m.i32(2);
    V index = s.m.bin(c, Bin::LShr, rel, two);
    const V last = s.m.i32(len - 1);
    const V over = s.m.cmp(c, pred::IUGT, index, last);
    index = s.m.select(c, over, last, index);
    const V at = s.m.element(c, g, index);
    return s.m.load(c, at);
}

void Lower::flat(const ir::Inst& inst, size_t b, size_t i) {
    const auto& f = inst.fields;
    const std::string_view name = inst.name;
    if (const auto it = scalar.find({b, i}); it != scalar.end() && it->second.param == resource::kMemory)
        return memory_flat(inst, b, i);
    if (!ir::starts(name, "global_load_")) throw Refused{"a global memory write"};
    const std::string_view rest = name.substr(12);
    uint32_t n;
    std::optional<std::pair<uint32_t, bool>> sub;
    if (rest == "dword") n = 1;
    else if (rest == "dwordx2") n = 2;
    else if (rest == "dwordx3") n = 3;
    else if (rest == "dwordx4") n = 4;
    else if (rest == "ubyte") n = 1, sub = std::pair{8u, false};
    else if (rest == "sbyte") n = 1, sub = std::pair{8u, true};
    else if (rest == "ushort") n = 1, sub = std::pair{16u, false};
    else if (rest == "sshort") n = 1, sub = std::pair{16u, true};
    else throw Refused{name.data()};
    const auto it = scalar.find({b, i});
    if (it == scalar.end()) throw Refused{"an untracked global address"};
    const resource::Address a = it->second;
    const auto g = guard(b, i);
    if (!is_vector(f.dst)) throw Refused{"a global load result"};
    const uint8_t reg = f.dst.a;
    const size_t c = cur;
    V off = s.m.i32(a.offset);
    if (a.dynamic != ir::kNone) {
        const V d = i32_of(a.dynamic);
        off = s.m.bin(c, Bin::Add, off, d);
    }
    std::optional<V> h;
    if (a.param != resource::kCode) {
        resource::Source src;
        src.kind = resource::SourceKind::Built;
        src.address = a;
        src.bits = 0;
        if (const auto bias = root_bias(a.param)) off = s.m.bin(c, Bin::Add, off, *bias);
        h = handle(src, false, {11, 0});
    }
    auto dword = [&](V byte) -> V {
        if (!h) return code_dword(byte);
        const size_t c2 = cur;
        const V u = s.m.undef(s.t.i32);
        const V mask = s.m.i8(1);
        const V al = s.m.i32(4);
        const V r = s.op(c2, "rawBufferLoad.f32", Attr::ReadOnly, s.t.res_ret, 139, {*h, byte, u, mask, al});
        const V xv = s.m.extract(c2, r, 0);
        return as_int(xv);
    };
    for (uint32_t k = 0; k < n; ++k) {
        V xv;
        if (!sub) {
            const V four = s.m.i32(4 * k);
            const V at = s.m.bin(c, Bin::Add, off, four);
            xv = dword(at);
        } else {
            const auto [width, is_signed] = *sub;
            const V not3 = s.m.i32(~3u);
            const V three = s.m.i32(3);
            const V at = s.m.bin(c, Bin::And, off, not3);
            const V w = dword(at);
            const V byte = s.m.bin(c, Bin::And, off, three);
            const V sh = s.m.bin(c, Bin::Shl, byte, three);
            xv = s.m.bin(c, Bin::LShr, w, sh);
            const V left_ = s.m.i32(32 - width);
            xv = s.m.bin(c, Bin::Shl, xv, left_);
            xv = s.m.bin(c, is_signed ? Bin::AShr : Bin::LShr, xv, left_);
        }
        write(inst, ir::V(uint8_t(reg + k)), xv, g);
    }
}

void Lower::find_sections() {
    const Program& p = x.p;
    std::unordered_map<Value, std::tuple<size_t, size_t, size_t>> inside;
    for (size_t b = 0; b < p.blocks.size(); ++b) {
        auto found = wave::sections(p, b);
        for (const auto& [start, sec] : found)
            for (size_t i = start + 1; i < sec.end; ++i)
                for (const auto& [r, w] : p.blocks[b].insts[i].writes) inside[w] = {b, start, sec.end};
        if (!found.empty()) sections[b] = std::move(found);
    }
    if (inside.empty()) return;
    for (size_t b = 0; b < p.blocks.size(); ++b) {
        const auto& block = p.blocks[b];
        for (const auto& phi : block.phis)
            for (Value a : phi.args)
                if (inside.contains(a)) section_out.insert(a);
        for (size_t i = 0; i < block.insts.size(); ++i)
            for (const auto& [reg, r] : block.insts[i].reads) {
                const auto it = inside.find(r);
                if (it == inside.end()) continue;
                const auto [sb, start, end] = it->second;
                if (!(sb == b && i > start && i < end)) section_out.insert(r);
            }
    }
}

// If helper finger holds own berry as answer of `shape` (tail of Lower::shape).
static bool own_answer(const wave::Shape& shape) {
    using wave::Op;
    if (shape.kind != wave::Shape::Active) return false;
    switch (shape.op) {
    case Op::MinU: case Op::MaxU: case Op::MinI: case Op::MaxI: case Op::MinF: case Op::MaxF: case Op::And: case Op::Or:
        return true;
    default: return false;
    }
}

bool Lower::by_finger(Value v) const {
    const auto at = def_block.find(v);
    if (at == def_block.end()) return false;
    for (const ir::Inst& i : x.p.blocks[at->second].insts)
        for (const auto& [reg, w] : i.writes)
            if (w == v && is_v(reg)) return true;
    return false;
}

void Lower::helpers_own() {
    if (!s.pixel) return;
    const auto& blocks = x.p.blocks;
    for (size_t b = 0; b < blocks.size(); ++b)
        for (size_t i = 0; i < blocks[b].insts.size(); ++i) {
            const ir::Inst& in = blocks[b].insts[i];
            bool own = in.name == "v_readfirstlane_b32" || in.name == "v_readlane_b32";
            if (const auto a = scalar.find(Site{b, i}); a != scalar.end())
                own |= a->second.param == resource::kCode && a->second.dynamic != ir::kNone && by_finger(a->second.dynamic);
            if (own)
                for (const auto& w : in.writes) helper_own.insert(w.second);
        }
    for (const auto& [b, found] : sections)
        for (const auto& [start, sec] : found)
            for (const auto& [w, sh] : sec.shapes)
                if (section_out.contains(w) && own_answer(sh)) helper_own.insert(w);
}

void Lower::section_inst(size_t b, size_t i, size_t start) {
    static constexpr Why UNKNOWN = "a whole-wave section step the simulation does not follow";
    const auto& inst = x.p.blocks[b].insts[i];
    for (const auto& [r, w] : inst.writes) {
        Val val = Val::missing(UNKNOWN);
        if (section_out.contains(w)) {
            const auto& shapes = sections.at(b).at(start).shapes;
            const auto sh = shapes.find(w);
            const bool own = std::find(own_bits_.totals.begin(), own_bits_.totals.end(), w) != own_bits_.totals.end();
            if (sh != shapes.end()) {
                try {
                    val = Val::i32(shape(sh->second, own));
                } catch (const Refused& e) {
                    val = Val::missing(e.why);
                }
            }
        }
        vals[w] = val;
    }
}

V Lower::shape(const wave::Shape& shape, bool own) {
    using wave::Op;
    Op op{};
    Value src = 0, mask = 0;
    uint32_t ident = 0;
    std::optional<bool> prefix;
    switch (shape.kind) {
    case wave::Shape::K: return s.m.i32(shape.k);
    case wave::Shape::Value: return i32_of(shape.a);
    case wave::Shape::Active: op = shape.op, src = shape.a, mask = shape.b, ident = shape.k; break;
    case wave::Shape::ActiveF64: return active_f64_sum(shape.a, shape.b, shape.c, shape.flag);
    case wave::Shape::Masked: {
        const size_t c = cur;
        const auto m = ix.masks.find(shape.b);
        if (m == ix.masks.end()) throw Refused{"a wave reduction's untracked mask"};
        const V on = boolean(m->second, c);
        const V xv = i32_of(shape.a);
        const V id = s.m.i32(shape.k);
        return s.m.select(c, on, xv, id);
    }
    case wave::Shape::Prefix:
        op = shape.op, src = shape.a, mask = shape.b, ident = shape.k, prefix = shape.flag;
        break;
    }
    const bool minmax = op == Op::MinU || op == Op::MaxU || op == Op::MinI || op == Op::MaxI || op == Op::MinF ||
                        op == Op::MaxF;
    if (mask_data == MaskData::None && (prefix || !minmax)) throw Refused{"a wave reduction in a mesh shader"};
    const size_t c = cur;
    const auto m = ix.masks.find(mask);
    if (m == ix.masks.end()) throw Refused{"a wave reduction's untracked mask"};
    const V on = boolean(m->second, c);
    V xv = i32_of(src);
    const V id = s.m.i32(ident);
    xv = s.m.select(c, on, xv, id);
    s.flags |= flags::WAVE_OPS;
    if (op == Op::AddH) {
        if (prefix) throw Refused{"a wave prefix of an operation other than a sum"};
        return half_sum(xv, id);
    }
    const bool is_float = op == Op::AddF || op == Op::MinF || op == Op::MaxF;
    const Ty i32t = s.t.i32, f32t = s.t.f32;
    const V arg = is_float ? as_float(xv) : xv;
    const Ty ty = is_float ? f32t : i32t;
    const std::string sfx = is_float ? "f32" : "i32";
    V r;
    if ((op == Op::AddU || op == Op::AddF) && prefix) {
        const V k0 = s.m.i8(0);
        const V k1 = s.m.i8(1);
        r = s.op(c, "wavePrefixOp." + sfx, Attr::NoUnwind, ty, 121, {arg, k0, k1});
        if (*prefix) r = s.m.bin(c, Bin::Add, r, arg);
    } else if (prefix) {
        throw Refused{"a wave prefix of an operation other than a sum"};
    } else if (op == Op::Or || op == Op::And || op == Op::Xor) {
        const V k = s.m.i8(op == Op::And ? 0 : op == Op::Or ? 1 : 2);
        r = s.op(c, "waveActiveBit.i32", Attr::NoUnwind, i32t, 120, {arg, k});
    } else {
        uint8_t code, is_unsigned;
        switch (op) {
        case Op::AddU: code = 0, is_unsigned = 1; break;
        case Op::AddF: code = 0, is_unsigned = 0; break;
        case Op::MinU: code = 2, is_unsigned = 1; break;
        case Op::MaxU: code = 3, is_unsigned = 1; break;
        case Op::MinI:
        case Op::MinF: code = 2, is_unsigned = 0; break;
        default: code = 3, is_unsigned = 0;
        }
        const V k = s.m.i8(code);
        const V u = s.m.i8(is_unsigned);
        r = s.op(c, "waveActiveOp." + sfx, Attr::NoUnwind, ty, 119, {arg, k, u});
    }
    const bool own_half = exchange && std::get<1>(*exchange);
    if (local || own_half) {
    } else if (own && !prefix && op == Op::Or && !all_lanes(cur_ir)) {
    } else if (exchange) {
        if (!all_lanes(cur_ir)) {
            need(cur_ir);
            throw Refused{"a wave reduction where not every lane runs"};
        }
        auto bits = [&](V v) { return is_float ? as_int(v) : v; };
        auto back = [&](V v) { return is_float ? as_float(v) : v; };
        if (prefix) {
            const V k0 = s.m.i8(0);
            const V ku = s.m.i8(uint8_t(!is_float));
            const V total = s.op(c, "waveActiveOp." + sfx, Attr::NoUnwind, ty, 119, {arg, k0, ku});
            const V tb = bits(total);
            const size_t c2 = cur;
            V lo = exchange_halves(c2, tb).first;
            lo = back(lo);
            const V cl = console_lane();
            const V k32 = s.m.i32(32);
            const V upper = s.m.cmp(c2, pred::IUGE, cl, k32);
            const V zero = is_float ? s.m.f32(0) : s.m.i32(0);
            const V add = s.m.select(c2, upper, lo, zero);
            r = s.m.bin(c2, Bin::Add, r, add);
        } else {
            const V rb = bits(r);
            const size_t c2 = cur;
            auto [lo, hi] = exchange_halves(c2, rb);
            lo = back(lo);
            hi = back(hi);
            switch (op) {
            case Op::AddU:
            case Op::AddF: r = s.m.bin(c2, Bin::Add, lo, hi); break;
            case Op::Or: r = s.m.bin(c2, Bin::Or, lo, hi); break;
            case Op::And: r = s.m.bin(c2, Bin::And, lo, hi); break;
            case Op::Xor: r = s.m.bin(c2, Bin::Xor, lo, hi); break;
            default: {
                uint32_t code;
                switch (op) {
                case Op::MaxF: code = 35; break;
                case Op::MinF: code = 36; break;
                case Op::MinU: code = 40; break;
                case Op::MaxU: code = 39; break;
                case Op::MinI: code = 38; break;
                default: code = 37;
                }
                r = s.op(c2, "binary." + sfx, Attr::ReadNone, ty, code, {lo, hi});
            }
            }
        }
    }
    const V bits_ = is_float ? as_int(r) : r;
    // Least, most, and and or clutch for one finger lone, so dot herd's helper finger grabs own; sum over herd or
    // before finger no.
    if (!prefix && (minmax || op == Op::And || op == Op::Or)) return helper_reads_own(xv, bits_);
    return bits_;
}

V Lower::active_f64_sum(Value lo_v, Value hi_v, Value mask, bool high) {
    if (mask_data == MaskData::None) throw Refused{"a wave reduction in a mesh shader"};
    const size_t c = cur;
    const auto m = ix.masks.find(mask);
    if (m == ix.masks.end()) throw Refused{"a wave reduction's untracked mask"};
    const V on = boolean(m->second, c);
    V lo = i32_of(lo_v);
    V hi = i32_of(hi_v);
    const V z = s.m.i32(0);
    lo = s.m.select(c, on, lo, z);
    hi = s.m.select(c, on, hi, z);
    s.flags |= flags::WAVE_OPS | flags::DOUBLES;
    const Ty f64t = s.m.double_();
    const Ty i32t = s.t.i32;
    const Ty split_ty = s.m.named_struct("dx.types.splitdouble", {i32t, i32t});
    const V arg = s.op(c, "makeDouble.f64", Attr::ReadNone, f64t, 101, {lo, hi});
    const V k0 = s.m.i8(0);
    const V k0b = s.m.i8(0);
    const V sum = s.op(c, "waveActiveOp.f64", Attr::NoUnwind, f64t, 119, {arg, k0, k0b});
    const V split = s.op(c, "splitDouble.f64", Attr::ReadNone, split_ty, 102, {sum});
    V r_lo = s.m.extract(c, split, 0);
    V r_hi = s.m.extract(c, split, 1);
    if (exchange) {
        if (!all_lanes(cur_ir)) {
            need(cur_ir);
            throw Refused{"a wave reduction where not every lane runs"};
        }
        const auto both = exchange_halves(cur, std::vector<V>{r_lo, r_hi});
        const auto [lo0, lo1] = both[0];
        const auto [hi0, hi1] = both[1];
        const size_t c2 = cur;
        const V d0 = s.op(c2, "makeDouble.f64", Attr::ReadNone, f64t, 101, {lo0, hi0});
        const V d1 = s.op(c2, "makeDouble.f64", Attr::ReadNone, f64t, 101, {lo1, hi1});
        const V total = s.m.bin(c2, Bin::Add, d0, d1);
        const V split2 = s.op(c2, "splitDouble.f64", Attr::ReadNone, split_ty, 102, {total});
        r_lo = s.m.extract(c2, split2, 0);
        r_hi = s.m.extract(c2, split2, 1);
    }
    return high ? r_hi : r_lo;
}

V Lower::add_halves(V a, V b) {
    const size_t c = cur;
    const Ty f32t = s.t.f32;
    const V low = s.m.i32(0xFFFF);
    auto wide = [&](V xv) {
        const V h = s.m.bin(c, Bin::And, xv, low);
        return s.op(c, "legacyF16ToF32", Attr::ReadNone, f32t, 131, {h});
    };
    const V fa = wide(a);
    const V fb = wide(b);
    const V f = s.m.bin(c, Bin::Add, fa, fb);
    return f16_narrow(f, false);
}

V Lower::half_sum(V xv, V ident) {
    static constexpr Why WHERE = "a wave sum of 16-bit floats where not every lane runs";
    if (!s.threads) throw Refused{"a wave sum of 16-bit floats outside compute"};
    const auto threads = *s.threads;
    if ((threads[0] * threads[1] * threads[2]) % 64 != 0)
        throw Refused{"a wave sum of 16-bit floats in a wave that is not full"};
    if (local) throw Refused{"a wave sum of 16-bit floats in a half-wave"};
    bool halves_;
    if (exchange && !std::get<1>(*exchange)) halves_ = true;
    else if (!exchange && s.wave_size == 64u && x.p.wave64) halves_ = false;
    else throw Refused{"a wave sum of 16-bit floats on these waves"};
    bool every_;
    if (halves_) {
        every_ = all_lanes(cur_ir);
    } else {
        const auto all = all_lane_blocks(x.st);
        every_ = all && cur_ir < all->size() && (*all)[cur_ir];
    }
    if (!every_) {
        if (halves_) need(cur_ir);
        // One big tribe herd full belly old cave herd: sum knapped from fingers that gallop.
        if (!halves_ && half_sum_partial_on()) return half_sum_partial(xv, ident);
        throw Refused{WHERE};
    }
    const size_t c = cur;
    const Ty i32t = s.t.i32;
    const V lane = s.op(c, "waveGetLaneIndex", Attr::ReadOnly, i32t, 111, {});
    V sum = xv;
    for (uint32_t step = 0; step < (halves_ ? 5u : 6u); ++step) {
        const V bit = s.m.i32(1u << step);
        const V partner = s.m.bin(c, Bin::Xor, lane, bit);
        const V theirs = read_lane(sum, partner);
        sum = add_halves(sum, theirs);
    }
    const V high = s.m.i32(0xFFFF0000u);
    const V low = s.m.i32(0xFFFF);
    const V zero = s.m.i32(0);
    V first = read_lane(xv, zero);
    first = s.m.bin(c, Bin::And, first, high);
    sum = s.m.bin(c, Bin::And, sum, low);
    const V mine = s.m.bin(c, Bin::Or, first, sum);
    if (!halves_) return mine;
    const auto [lo, hi] = exchange_halves(c, mine);
    const size_t c2 = cur;
    V total = add_halves(lo, hi);
    total = s.m.bin(c2, Bin::And, total, low);
    const V first2 = s.m.bin(c2, Bin::And, lo, high);
    return s.m.bin(c2, Bin::Or, first2, total);
}

// half_sum on big tribe herd of 64 fingers, in boulder that not each finger paws at. Old cave lays each finger and
// tosses fingers that asleep sum's empty paw (`ident`), next sun heaps on finger pairs, pairs of pairs and so on: at
// step k each finger heaps on sum of pack of 2^k fingers beside own.
// lanes of a group hold one value (each adds the same numbers, the operands of
// Addition just swapped), so finger sniffs partner pack's sum from head of fingers that gallops; where empty paw of
// them gallops, that sum zeros heaped on to zeros, empty paw itself. Fingers asleep this rock sniff no berry: finger
// sniff call sounds galloping finger, or finger itself.
V Lower::half_sum_partial(V xv, V ident) {
    const size_t c = cur;
    const Ty i32t = s.t.i32;
    s.flags |= flags::WAVE_OPS;
    const Ty four = s.m.named_struct("dx.types.fouri32", {i32t, i32t, i32t, i32t});
    const V t = s.m.bool_(true);
    const V votes = s.op(c, "waveActiveBallot", Attr::NoUnwind, four, 116, {t});
    const V runs_lo = s.m.extract(c, votes, 0);
    const V runs_hi = s.m.extract(c, votes, 1);
    const V lane = s.op(c, "waveGetLaneIndex", Attr::ReadOnly, i32t, 111, {});
    const V z = s.m.i32(0);
    const V k31 = s.m.i32(31);
    const V k32 = s.m.i32(32);
    V sum = xv;
    for (uint32_t step = 0; step < 6u; ++step) {
        const uint32_t size = 1u << step;
        const V bit = s.m.i32(size);
        const V partner = s.m.bin(c, Bin::Xor, lane, bit);
        // Partner pack's head finger, and galloping fingers of it.
        const V start = s.m.bin(c, Bin::And, partner, s.m.i32(~(size - 1u)));
        const V upper = s.m.cmp(c, pred::IUGE, start, k32);
        const V word = s.m.select(c, upper, runs_hi, runs_lo);
        V group = word;
        if (size < 32u) {
            const V shift = s.m.bin(c, Bin::And, start, k31);
            group = s.m.bin(c, Bin::LShr, word, shift);
            group = s.m.bin(c, Bin::And, group, s.m.i32((1u << size) - 1u));
        }
        const V some = s.m.cmp(c, pred::NE, group, z);
        V first = s.op(c, "unaryBits.i32", Attr::ReadNone, i32t, 32, {group});
        first = s.m.bin(c, Bin::Add, first, start);
        const V at = s.m.select(c, some, first, lane);
        const V read = read_lane(sum, at);
        const V theirs = s.m.select(c, some, read, ident);
        sum = add_halves(sum, theirs);
    }
    // High half hide: finger 0's, as old cave's finger sniff of sum grabs it; empty paw's where finger 0 asleep.
    const V high = s.m.i32(0xFFFF0000u);
    const V low = s.m.i32(0xFFFF);
    const V one = s.m.i32(1);
    const V lane0 = s.m.cmp(c, pred::NE, s.m.bin(c, Bin::And, runs_lo, one), z);
    const V at0 = s.m.select(c, lane0, z, lane);
    V first = read_lane(xv, at0);
    first = s.m.select(c, lane0, first, ident);
    first = s.m.bin(c, Bin::And, first, high);
    sum = s.m.bin(c, Bin::And, sum, low);
    return s.m.bin(c, Bin::Or, first, sum);
}

Lowered Lower::run() {
    const Program& p = x.p;
    halves_only = places_read_as_halves();
    direct_plan();
    if (!every_lane.empty())
        sign_off = sign_off_waits(p, every_lane, [&](Site at) -> const void* {
            const auto d = descriptors.find({at, false});
            return d == descriptors.end() ? nullptr : used_kind(*d->second);
        });
    if (const auto* cs = std::get_if<native::ComputeIo>(&x.native.io); cs && x.native.stage == native::HwStage::Cs)
        landings = stores_land(p, x.st, cs->threads[0] * cs->threads[1] * cs->threads[2] <= (x.native.wave64 ? 64u : 32u));
    const auto land = [&](size_t b, size_t i) {
        const auto at = landings.find({b, i});
        if (at == landings.end()) return;
        close_span();
        notes().waits = true;
        if (at->second) lds_meeting(true);
        else s.op(cur, "barrier", Attr::NoDuplicate, s.t.void_, 80, {s.m.i32(VIEWS_MODE)});
        landings.erase(at);
    };
    const auto order = ir::reverse_postorder(p.blocks);
    for (size_t n = 0; n < order.size(); ++n) rpo[order[n]] = n;
    for (size_t n = 0; n < order.size(); ++n) block_[order[n]] = n == 0 ? s.entry : s.m.new_block();
    if (!left.empty()) {
        for (size_t k = 0; k < left.size(); ++k) {
            const auto& site = left[k];
            for (size_t b = 0; b < p.blocks.size(); ++b) {
                if (!site.region[b]) continue;
                auto later = [&](size_t o) { return rpo[left[o].block] < rpo[site.block]; };
                if (rpo[site.block] != SIZE_MAX && (!inner[b] || later(*inner[b]))) inner[b] = k;
            }
        }
        ways = ir::ways(p);
    }
    cur = s.entry;
    find_sections();
    helpers_own();
    inputs();
    if (s.pixel && switches().quad_mask) {
        size_t position = 0;
        while (s.inputs[position].kind != 3) ++position;  // Declared in constructor
        const V mask = host_word(resource::RootType::Other, USER_QUAD_MASK, 0, 0);
        s.kill_by_quad_mask(s.entry, position, mask);
    }
    if (by_hash::current_lowering().cleared_lds) clear_group_memory();
    if (s.mesh) {
        try {
            mesh_prologue(*s.mesh);
        } catch (const Refused& r) {
            throw unsupported(0, r.why);
        }
        block_[order[0]] = cur;
    }
    for (size_t b : order) {
        cur = *block_[b];
        cur_ir = b;
        std::vector<size_t> preds;
        for (size_t q : p.blocks[b].preds)
            if (block_[q]) preds.push_back(q);
        exported[b] = !preds.empty() && std::all_of(preds.begin(), preds.end(), [&](size_t q) { return exported_out(q); });
        for (size_t i = 0; i < p.blocks[b].phis.size(); ++i) {
            const auto& phi = p.blocks[b].phis[i];
            Val val;
            const auto bd = bad.find(phi.value);
            if (is_s_reg(phi.reg) && (ir::number(phi.reg) == EXEC || ir::number(phi.reg) == EXEC + 1)) {
                val = Val::missing("a lane mask");
            } else if (bd != bad.end()) {
                val = Val::missing(bd->second);
            } else if (phi.reg == ir::kScc) {
                const V v = s.m.phi(cur, s.t.i1);
                data_phis.emplace_back(v, b, i);
                val = Val::bit(v);
            } else {
                const V v = s.m.phi(cur, s.t.i32);
                data_phis.emplace_back(v, b, i);
                val = Val::i32(v);
            }
            if (made_of.makes.contains(phi.value)) {
                const V m = s.m.phi(cur, s.t.i32);
                made_phis.emplace_back(m, b, i);
                made[phi.value] = m;
            }
            vals[phi.value] = val;
            if (scalars.needed.contains(phi.value) && bd == bad.end()) {
                const V v = s.m.phi(cur, s.t.i32);
                free_phis.emplace_back(v, b, i);
                free_[phi.value] = v;
            }
        }
        if (lds_meet && lds_meet->second[b].start) {
            const bool l = b < lds_left.start.size() && lds_left.start[b];
            lds_counts[l] += 1;
            if (!l) lds_meeting();
        }
        size_t i = 0;
        mode16 = round16_[b];
        while (i < p.blocks[b].insts.size()) {
            if (sign_off.reads.contains({b, i})) {
                close_span();
                lds_meeting(true);
                notes().waits = true;
            }
            land(b, i);
            inst(b, i);
            mode16 = round16_after(p.blocks[b].insts[i], mode16);
            std::optional<size_t> end;
            if (const auto sb = sections.find(b); sb != sections.end())
                if (const auto se = sb->second.find(i); se != sb->second.end()) end = se->second.end;
            if (end) {
                close_span();
                for (size_t j = i + 1; j < *end; ++j) {
                    land(b, j);
                    section_inst(b, j, i);
                    mode16 = round16_after(p.blocks[b].insts[j], mode16);
                }
                i = *end;
                continue;
            }
            ++i;
        }
        land(b, i);
        close_span();
        if (mesh_plan && mesh_plan->block == b) {
            try {
                mesh_counts_at();
            } catch (const Refused& r) {
                throw unsupported(0, r.why);
            }
        }
        mask_ok = mask_data == MaskData::Console;
        const bool off = b < sign_off.exit.size() && sign_off.exit[b];
        if (lds_meet && lds_meet->second[b].exit) {
            const bool l = b < lds_left.exit.size() && lds_left.exit[b] && !off;
            lds_counts[l] += 1;
            if (!l) lds_meeting(off);
        } else if (off) {
            lds_meeting(true);
            notes().waits = true;
        }
        if (b < in_step.exit.size() && in_step.exit[b]) {
            lds_meeting();
            notes().waits = true;
        }
        tail[b] = cur;
        exit(b);
    }
    fill_phis();
    settle_left();
    if (!(pending_masks.empty() && made_phis.empty() && data_phis.empty() && free_phis.empty()))
        throw unsupported(0, "a join made after the joins were filled");
    notes().thinned += uint32_t(s.m.settle_swaps(swaps, swap_places, 2 * swap_values));
    if (switches().lane_pairs)
        if (const Why w = s.pair_lanes(MEETING_MODE)) throw unsupported(0, w);
    Lowered out;
    for (const auto& [k, u] : user_reads) out.user_data.push_back(u);
    s.samplers = uint32_t(samplers.size());
    for (const auto& r : s.root_cbvs) out.root_cbvs.push_back(r.first);
    for (const auto& r : s.root_srvs) out.root_srvs.push_back(r.first);
    for (const auto& r : s.root_uavs) out.root_uavs.push_back(r.first);
    out.cmp_samplers = s.cmp_samplers;
    out.wave_size = s.wave_size;
    out.dxil = s.finish();
    out.half_views.assign(half_views.begin(), half_views.end());
    half_views.clear();
    out.half_accesses = half_accesses;
    out.lds_meetings = lds_counts;
    for (const auto& [k, v] : constant_reads) out.constant_reads.emplace_back(k.first, k.second, v.first, v.second);
    out.slot_views.assign(slot_entries.begin(), slot_entries.end());
    slot_entries.clear();
    for (const auto& [place, at] : direct)
        for (const auto& c : at.buffer ? s.table_srvs : s.table_cbvs) {
            if (std::get<0>(c) != at.reg) continue;
            if (at.buffer) out.table_srvs.emplace_back(at.reg, place.first, place.second);
            else out.table_cbvs.emplace_back(at.reg, place.first, place.second, at.end);
        }
    std::sort(out.table_cbvs.begin(), out.table_cbvs.end());
    std::sort(out.table_srvs.begin(), out.table_srvs.end());
    out.samplers = std::move(samplers);
    return out;
}

bool Lower::exported_out(size_t b) const { return exported[b] || has_done_export(b); }

bool Lower::has_done_export(size_t b) const {
    for (size_t i = 0; i < x.p.blocks[b].insts.size(); ++i)
        if (const auto it = exports.find({b, i}); it != exports.end() && it->second->done) return true;
    return false;
}

void Lower::inputs() {
    std::unordered_map<Value, io::Input> io_inputs;
    for (const auto& [v, in] : x.io.inputs) io_inputs[v] = in;
    for (const auto& [reg, v] : x.p.inputs) {
        const auto in = io_inputs.find(v);
        const bool known = in != io_inputs.end();
        Val val;
        if (is_s_reg(reg)) {
            if (params.contains(v)) continue;  // Hauled on head swing
            const uint8_t n = ir::number(reg);
            if (known) val = input(in->second);
            else if (n <= 105 && x.io.initialized_sgprs >= 0 && n >= x.io.initialized_sgprs) val = Val::i32(s.m.i32(0));
            else if (n >= ir::kParked) val = Val::i32(s.m.i32(0));
            else val = Val::missing("a hardware SGPR input");
        } else if (reg == ir::kScc) {
            val = Val::missing("SCC on entry");
        } else {
            if (known && in->second.kind == io::InputKind::Barycentric) continue;
            val = known ? input(in->second) : Val::i32(s.m.i32(0));
        }
        vals[v] = val;
    }
}

Val Lower::input(io::Input in) {
    using K = io::InputKind;
    uint8_t kind, col;
    switch (in.kind) {
    case K::VertexId: kind = 1, col = 0; break;
    case K::InstanceId: kind = 2, col = 0; break;
    case K::Position: kind = 3, col = in.a; break;
    case K::Attribute: {
        const auto f = find_input(in.a, in.b);
        if (!f) return Val::missing("a vertex input the signature lacks");
        return load_input(f->first, f->second);
    }
    case K::Barycentric: return barycentric(io::Barycentric(in.a), in.b);
    case K::PrimitiveId: return Val::missing("the primitive id");
    case K::FrontFace: kind = 13, col = 0; break;
    case K::ThreadIdInGroup: return thread_id(in.a);
    case K::GroupId: {
        const Val id = compute_id("groupId.i32", 94, in.a);
        if (!one_dimensional()) return id;
        const V base = host_word(resource::RootType::Other, USER_GROUP_BASE, 0, 0);
        return Val::i32(s.m.bin(s.entry, Bin::Add, id.v, base));
    }
    case K::GroupInfo: return Val::missing("the thread-group info SGPR");
    case K::MeshGroup: {
        const V g = compute_id("groupId.i32", 94, 0).v;
        const V n = s.m.i32(x.mesh_stride);
        return Val::i32(s.m.bin(s.entry, Bin::Mul, g, n));
    }
    case K::MergedWaveInfo: {
        const V f = mesh_thread();
        const V shift = s.m.i32(uint32_t(std::countr_zero(wave())));
        const V w = s.m.bin(s.entry, Bin::LShr, f, shift);
        const V k24 = s.m.i32(24);
        return Val::i32(s.m.bin(s.entry, Bin::Shl, w, k24));
    }
    default: return Val::missing("a pixel system input");
    }
    uint32_t free_row = 0;
    for (const auto& e : s.inputs)
        if (e.row) free_row = std::max(free_row, *e.row + 1);
    size_t id = SIZE_MAX;
    for (size_t k = 0; k < s.inputs.size(); ++k)
        if (s.inputs[k].kind == kind) {
            id = k;
            break;
        }
    if (id != SIZE_MAX) {
        if (kind != 3 && !s.inputs[id].row) s.inputs[id].row = free_row;
    } else if (kind >= 3) {
        return Val::missing("a pixel system input the signature lacks");
    } else {
        uint32_t row = 0;
        for (const auto& e : s.inputs)
            if (e.row) row = std::max(row, *e.row + 1);
        SigElement e;
        e.name = kind == 1 ? "SV_VertexID" : "SV_InstanceID";
        e.index = 0;
        e.kind = kind;
        e.comp = 5;
        e.interp = 0;
        e.row = row;
        e.col = 0;
        e.cols = 1;
        e.usage = 0;
        e.half = false;
        s.inputs.push_back(e);
        id = s.inputs.size() - 1;
    }
    return load_input(id, col);
}

bool Lower::one_dimensional() const {
    constexpr uint32_t MOST = 20;
    auto reads = [&](uint8_t c) {
        for (const auto& [v, i] : x.io.inputs)
            if (i.kind == io::InputKind::GroupId && i.a == c) return true;
        return false;
    };
    uint32_t words = 0;
    for (const auto& e : x.native.layout) words = std::max(words, uint32_t(e.user_data) + e.sgprs);
    return std::holds_alternative<native::ComputeIo>(x.native.io) && reads(0) && !reads(1) && !reads(2) &&
           words <= MOST && !spill::is_spilled(x.native);
}

Val Lower::compute_id(const char* name, uint32_t opcode, uint8_t c) {
    const size_t entry = s.entry;
    const V cv = s.m.i32(c);
    return Val::i32(s.op(entry, name, Attr::ReadNone, s.t.i32, opcode, {cv}));
}

std::optional<std::pair<size_t, uint8_t>> Lower::find_input(uint8_t row, uint8_t channel) const {
    for (size_t id = 0; id < s.inputs.size(); ++id) {
        const auto& e = s.inputs[id];
        if (!e.row) continue;
        if (*e.row == row && channel >= e.col && channel < e.col + e.cols) return std::pair{id, uint8_t(channel - e.col)};
    }
    return std::nullopt;
}

Val Lower::load_input(size_t id, uint8_t col) {
    if (s.inputs[id].half) return Val::missing("a 16-bit input");
    return load_any_input(id, col);
}

Val Lower::load_any_input(size_t id, uint8_t col) {
    auto& e = s.inputs[id];
    if (e.gone) throw Refused{"an input left out"};
    e.usage = uint8_t(e.usage | 1u << col);
    const bool is_int = e.comp != 9, bit = e.comp == 1;
    const Ty ty = bit ? s.t.i1 : is_int ? s.t.i32 : s.t.f32;
    const char* suffix = bit ? ".i1" : is_int ? ".i32" : ".f32";
    const size_t entry = s.entry;
    const std::vector<V> args{s.m.i32(kept_id(s.inputs, id)), s.m.i32(0), s.m.i8(col), s.m.undef(s.t.i32)};
    const V v = s.op(entry, std::string("loadInput") + suffix, Attr::ReadNone, ty, 4, args);
    if (bit) return Val::i32(s.m.cast(entry, Cast::ZExt, v, s.t.i32));
    if (is_int) return Val::i32(v);
    return Val::i32(s.m.cast(entry, Cast::Bitcast, v, s.t.i32));
}

Val Lower::get(Value v) {
    if (phi_at.contains(v)) read_phis.insert(v);
    if (free_on)
        if (const auto f = free_.find(v); f != free_.end()) return Val::i32(f->second);
    const bool is_mask = ix.is_mask(v);
    const auto it = vals.find(v);
    if ((it == vals.end() || it->second.kind == Val::Missing) && mask_ok && is_mask) return Val::i32(mask_dword(v));
    if (it != vals.end()) {
        if (it->second.kind == Val::Missing) throw Refused{it->second.why};
        return it->second;
    }
    if (const auto pr = params.find(v); pr != params.end()) {
        const Val val = user(pr->second.first, pr->second.second);
        vals[v] = val;
        return val;
    }
    if (const auto loaded = lazy_barycentric(v)) {
        if (*loaded) throw Refused{**loaded};
        return vals.at(v);
    }
    throw Refused{"a value defined after its use"};
}

std::optional<std::optional<Why>> Lower::lazy_barycentric(Value v) {
    for (const auto& [w, i] : x.io.inputs) {
        if (i.kind != io::InputKind::Barycentric || w != v) continue;
        const Val val = barycentric(io::Barycentric(i.a), i.b);
        vals[v] = val;
        if (val.kind == Val::Missing) return std::optional<Why>{val.why};
        return std::optional<Why>{};
    }
    return std::nullopt;
}

Val Lower::barycentric(io::Barycentric kind, uint8_t index) {
    const auto mode = interp_mode(kind);
    if (!mode || index > 1) return Val::missing("pull-model barycentrics");
    auto bary = [](const SigElement& e) { return e.kind == 28; };
    size_t id = SIZE_MAX;
    for (size_t k = 0; k < s.inputs.size(); ++k)
        if (bary(s.inputs[k]) && (s.inputs[k].interp == *mode || s.inputs[k].usage == 0)) {
            id = k;
            break;
        }
    if (id == SIZE_MAX) {
        uint32_t n = 0;
        for (const auto& e : s.inputs) n += bary(e);
        if (n >= 2) return Val::missing("barycentrics of a third interpolation mode");
        SigElement e;
        e.name = "SV_Barycentrics";
        e.index = n;
        e.kind = 28;
        e.comp = 9;
        e.interp = *mode;
        e.row = std::nullopt;
        e.col = 0;
        e.cols = 3;
        e.usage = 0;
        e.half = false;
        s.inputs.push_back(e);
        id = s.inputs.size() - 1;
    }
    auto& e = s.inputs[id];
    if (e.col != 0 || e.cols < 3) return Val::missing("a console barycentrics element without i and j");
    e.row = std::nullopt;
    e.interp = *mode;
    s.flags |= flags::BARYCENTRICS;
    return load_any_input(id, uint8_t(index + 1));
}

V Lower::i32_of(Value v) {
    const Val g = get(v);
    switch (g.kind) {
    case Val::I32: return g.v;
    case Val::Bit: return s.m.cast(cur, Cast::ZExt, g.v, s.t.i32);
    default: throw Refused{g.why};
    }
}

}  // Namespace vicious::shader::emit

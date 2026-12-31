// (Whole tribe of one mesh chant hunts on paper: hunters go stone by stone in packs, part where trail parts, meet where it
// meets again; wall answers with made-up words, same place same word. What they laid down is told: how many points, how
// many faces, each bone at its place. Two chants that lay down same bones for many made-up walls are same chant.)
#pragma once

#include <algorithm>
#include <bit>
#include <bitset>
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

#include "shader/emit/module.h"

namespace vicious::shader::emit {

struct MeshRun {
    using Pack = std::bitset<128>;
    struct Word {
        uint64_t a = 0, b = 0;
    };
    struct TooLong {};

    const Module& m;
    uint32_t lanes, wave;
    uint64_t seed;
    std::vector<Word> values;       // (hunter by hunter)
    std::vector<size_t> came, meet;
    Module::Analysis tree;
    Pack home;                      // (gone home)
    size_t steps = 0;
    uint32_t points = 0, faces = 0;
    bool told = false;
    std::map<std::tuple<uint32_t, uint32_t, uint32_t, uint32_t, uint32_t>, uint64_t> laid;

    MeshRun(const Module& of, uint32_t many, uint64_t s) : m(of), lanes(many), wave(32), seed(s) {
        values.resize(size_t(lanes) * m.insts_.size());
        came.assign(lanes, 0);
        tree = m.analyze();
        const size_t n = m.blocks_.size();
        std::vector<std::vector<size_t>> back(n + 1);
        for (const size_t b : tree.rpo) {
            for (const size_t p : tree.preds[b]) back[b].push_back(p);
            if (successors(m.blocks_[b].term).len == 0) back[n].push_back(b);
        }
        meet = idoms(back, n);
        Pack all;
        for (uint32_t l = 0; l < lanes; ++l) all.set(l);
        walk(all, 0, n, 0);
        std::erase_if(laid, [&](const auto& x) {
            return std::get<4>(x.first) >= (std::get<0>(x.first) == 171 ? points : faces);
        });
    }
    bool operator==(const MeshRun& o) const {
        return told == o.told && points == o.points && faces == o.faces && laid == o.laid;
    }

    static uint64_t mix(uint64_t a, uint64_t b) {
        uint64_t x = a * 0x9E3779B97F4A7C15ull ^ (b + 0x632BE59BD9B4E019ull + (a << 6) + (a >> 2));
        x = (x ^ x >> 30) * 0xBF58476D1CE4E5B9ull;
        x = (x ^ x >> 27) * 0x94D049BB133111EBull;
        return x ^ x >> 31;
    }
    // (Word on wall: often a small number, often a length, sometimes nothing, sometimes scratches.)
    uint32_t word(uint64_t where, uint64_t at) const {
        const uint64_t h = mix(mix(where, at), seed);
        const uint32_t kind = uint32_t(h >> 56), r = uint32_t(h);
        if (kind < 90) return r & 127;
        if (kind < 115) return r & 3;
        if (kind < 180) return std::bit_cast<uint32_t>(float(int32_t(r >> 8) - (1 << 23)) / float(1 << 21));
        if (kind < 200) return (r & 127) | (r >> 8 & 127) << 12;
        if (kind < 215) return 0;
        // (never a length without end: translator takes what is read for a number)
        return (r & 0x7F800000) == 0x7F800000 ? r & ~0x00800000u : r;
    }

    Word& at(uint32_t lane, uint32_t i) { return values[size_t(i) * lanes + lane]; }
    uint64_t of(uint32_t lane, V v) {
        if (v.kind == V::Inst) return at(lane, v.i).a;
        if (const auto k = m.int_k(v)) return k->second;
        if (v.kind != V::Const) return mix(uint64_t(v.kind), v.i);
        const Const& c = m.consts_[v.i].second;
        if (c.kind == Const::Float) return uint64_t(c.x);
        if (c.kind == Const::Aggregate) {
            uint64_t h = 77;
            for (const uint32_t x : c.of) h = mix(h, of(lane, V::constant(x)));
            return h;
        }
        return 0;
    }
    uint64_t trim(Ty ty, uint64_t x) const {
        const TypeDef& t = m.types_[ty.id];
        switch (t.kind) {
        case TypeDef::Int: return t.n >= 64 ? x : x & ((uint64_t(1) << t.n) - 1);
        case TypeDef::Float: return uint32_t(x);
        case TypeDef::Half: return uint16_t(x);
        default: return x;
        }
    }
    static float f(uint64_t x) { return std::bit_cast<float>(uint32_t(x)); }
    static uint64_t u(float x) { return x != x ? 0x7FFFFFFFu : std::bit_cast<uint32_t>(x); }
    static int64_t wide(uint64_t x, uint32_t bits) { return bits >= 64 ? int64_t(x) : int64_t(x << (64 - bits)) >> (64 - bits); }
    static double half(uint64_t x) {
        const int e = int(x >> 10 & 31), s = int(x & 1023);
        const double v = e == 0 ? std::ldexp(s, -24) : e == 31 ? (s ? NAN : INFINITY) : std::ldexp(1024 + s, e - 25);
        return x >> 15 & 1 ? -v : v;
    }

    uint64_t bin(const Op& op, Ty ty, uint64_t a, uint64_t b) const {
        const TypeDef& t = m.types_[ty.id];
        if (t.kind == TypeDef::Float) {
            switch (Bin(op.code)) {
            case Bin::Add: return u(f(a) + f(b));
            case Bin::Sub: return u(f(a) - f(b));
            case Bin::Mul: return u(f(a) * f(b));
            case Bin::SDiv: return u(f(a) / f(b));
            default: return mix(mix(op.code, a), b);
            }
        }
        if (t.kind != TypeDef::Int) return mix(mix(op.code + 100, a), b);
        const uint32_t n = t.n;
        switch (Bin(op.code)) {
        case Bin::Add: return a + b;
        case Bin::Sub: return a - b;
        case Bin::Mul: return a * b;
        case Bin::UDiv: return b ? a / b : ~0ull;
        case Bin::SDiv: return b ? uint64_t(wide(a, n) / (wide(b, n) == -1 ? 1 : wide(b, n)) * (wide(b, n) == -1 ? -1 : 1)) : ~0ull;
        case Bin::URem: return b ? a % b : ~0ull;
        case Bin::Shl: return a << (b & (n - 1));
        case Bin::LShr: return a >> (b & (n - 1));
        case Bin::AShr: return uint64_t(wide(a, n) >> (b & (n - 1)));
        case Bin::And: return a & b;
        case Bin::Or: return a | b;
        case Bin::Xor: return a ^ b;
        }
        return 0;
    }
    bool cmp(uint8_t p, Ty ty, uint64_t a, uint64_t b) const {
        const TypeDef& t = m.types_[ty.id];
        if (p < 32) {
            const double x = t.kind == TypeDef::Half ? half(a) : f(a), y = t.kind == TypeDef::Half ? half(b) : f(b);
            const bool un = x != x || y != y;
            if (un) return p >= 8;
            return (p & 1 && x == y) || (p & 2 && x > y) || (p & 4 && x < y);
        }
        const int64_t s = wide(a, t.n), r = wide(b, t.n);
        switch (p) {
        case pred::EQ: return a == b;
        case pred::NE: return a != b;
        case pred::IUGT: return a > b;
        case pred::IUGE: return a >= b;
        case pred::IULT: return a < b;
        case pred::IULE: return a <= b;
        case pred::SGT: return s > r;
        case pred::SGE: return s >= r;
        case pred::SLT: return s < r;
        default: return s <= r;
        }
    }
    uint64_t cast(const Op& op, Ty from, uint64_t a) const {
        const uint32_t bits = m.types_[from.id].kind == TypeDef::Int ? m.types_[from.id].n : 32;
        const bool fl = m.types_[from.id].kind == TypeDef::Float;
        switch (Cast(op.code)) {
        case Cast::Trunc: case Cast::ZExt: case Cast::Bitcast: return a;
        case Cast::SExt: return uint64_t(wide(a, bits));
        case Cast::FpToUi: if (fl) return !(f(a) > 0) ? 0 : f(a) >= 4294967296.0f ? UINT32_MAX : uint32_t(f(a)); break;
        case Cast::FpToSi:
            if (fl) return f(a) != f(a) ? 0 : uint32_t(int32_t(std::clamp(double(f(a)), -2147483648.0, 2147483647.0)));
            break;
        case Cast::UiToFp: return u(float(a));
        case Cast::SiToFp: return u(float(wide(a, bits)));
        default: break;
        }
        return mix(op.code + 300, a);
    }

    // (What everybody knows how to work out in own head.)
    std::optional<uint64_t> known(int64_t code, const std::vector<uint64_t>& x) const {
        const uint32_t a = x.size() > 0 ? uint32_t(x[0]) : 0, b = x.size() > 1 ? uint32_t(x[1]) : 0, c = x.size() > 2 ? uint32_t(x[2]) : 0;
        switch (code) {
        case 30: { uint32_t r = 0; for (int k = 0; k < 32; ++k) r |= (a >> k & 1) << (31 - k); return r; }
        case 31: return std::popcount(a);
        case 32: return a ? uint32_t(std::countr_zero(a)) : UINT32_MAX;
        case 33: return a ? uint32_t(std::countl_zero(a)) : UINT32_MAX;
        case 37: return uint32_t(std::max(int32_t(a), int32_t(b)));
        case 38: return uint32_t(std::min(int32_t(a), int32_t(b)));
        case 39: return std::max(a, b);
        case 40: return std::min(a, b);
        case 48: case 49: return uint32_t(a * b + c);
        case 51: case 52: {
            const uint32_t n = a & 31, from = b & 31;
            if (n == 0) return 0;
            const uint32_t v = c >> from & (UINT32_MAX >> (32 - n));
            return code == 52 ? v : uint32_t(wide(v, n));
        }
        case 53: {
            const uint32_t n = a & 31, from = b & 31, mask = n ? (UINT32_MAX >> (32 - n)) << from : 0;
            return (c << from & mask) | (uint32_t(x[3]) & ~mask);
        }
        default: return std::nullopt;
        }
    }

    void one(uint32_t lane, uint32_t i) {
        const Inst& inst = m.insts_[i];
        const Op& op = inst.op;
        Word& out = at(lane, i);
        out = {};
        switch (op.kind) {
        case Op::Bin: out.a = bin(op, inst.ty, of(lane, op.a), of(lane, op.b)); break;
        case Op::Cast: out.a = cast(op, m.type_of(op.a), of(lane, op.a)); break;
        case Op::Cmp: out.a = cmp(op.code, m.type_of(op.a), of(lane, op.a), of(lane, op.b)); break;
        case Op::Select: {
            const V from = of(lane, op.a) & 1 ? op.b : op.c;
            out = from.kind == V::Inst ? at(lane, from.i) : Word{of(lane, from), 0};
            break;
        }
        case Op::Extract: {
            const Word w = op.a.kind == V::Inst ? at(lane, op.a.i) : Word{of(lane, op.a), 0};
            out.a = m.types_[inst.ty.id].kind == TypeDef::Half ? word(w.a, w.b + 4 * op.n) & 0x3FFF : word(w.a, w.b + 4 * op.n);
            break;
        }
        case Op::Gep: {
            out.a = of(lane, op.a);
            for (const V v : op.args) out.a = mix(out.a, of(lane, v));
            break;
        }
        case Op::Load: out.a = word(of(lane, op.a), 0); break;
        case Op::Call: call(lane, op, out); break;
        default: break;
        }
        out.a = trim(inst.ty, out.a);
    }
    void call(uint32_t lane, const Op& op, Word& out) {
        std::vector<uint64_t> x;
        for (size_t k = 1; k < op.args.size(); ++k) x.push_back(of(lane, op.args[k]));
        const int64_t code = m.int_value(op.args[0]).value_or(-1);
        switch (code) {
        case 96: out.a = lane; return;
        case 95: out.a = x[0] == 0 ? lane : 0; return;
        case 94: out.a = word(94, x[0]) & 0xFFF; return;
        case 59: out = {mix(59, x[0]), x[1] * 16}; return;
        case 139: out = {mix(139, x[0]), uint32_t(x[1])}; return;
        case 168: points = uint32_t(x[0]), faces = uint32_t(x[1]), told = true; return;
        case 169: laid[{169, 0, 0, 0, uint32_t(x[0])}] = mix(mix(x[1], x[2]), x[3]); return;
        case 171: case 172:
            laid[{uint32_t(code), uint32_t(x[0]), uint32_t(x[1]), uint32_t(x[2]), uint32_t(x[4])}] = clean(m.type_of(op.args[4]), x[3]);
            return;
        default: break;
        }
        const std::string& name = m.funcs_[op.n].name;
        if (name.ends_with(".i32") || name.ends_with(".i64"))
            if (const auto k = known(code, x)) {
                out.a = *k;
                return;
            }
        uint64_t h = uint64_t(code) + 1000;
        for (size_t k = 0; k < x.size(); ++k) h = mix(h, clean(m.type_of(op.args[k + 1]), x[k]));
        out.a = m.funcs_[op.n].does == Effect::Reads ? h : head(h, name);
    }
    // (Nothing with minus painted on it is nothing.)
    uint64_t clean(Ty ty, uint64_t x) const { return x == 0x80000000u && m.types_[ty.id].kind == TypeDef::Float ? 0 : x; }
    // (Sums nobody here can do: some answer, same each time, length where length is asked.)
    static uint64_t head(uint64_t h, const std::string& name) {
        if (name.ends_with(".f32")) return u(float(int32_t(uint32_t(h) >> 8) - (1 << 23)) / float(1 << 21));
        if (name.ends_with(".f16")) return h & 0xBFFF;
        return h;
    }

    void stone(const Pack& on, size_t b) {
        if (++steps > 20000) throw TooLong{};
        const Block& block = m.blocks_[b];
        std::vector<Word> now;
        for (uint32_t l = 0; l < lanes; ++l) {
            if (!on[l]) continue;
            now.clear();
            for (const uint32_t i : block.phis) {
                Word w;
                for (const auto& [v, from] : m.insts_[i].op.incoming)
                    if (from == came[l]) w = v.kind == V::Inst ? at(l, v.i) : Word{of(l, v), 0};
                now.push_back(w);
            }
            for (size_t k = 0; k < now.size(); ++k) at(l, block.phis[k]) = now[k];
        }
        for (const uint32_t i : block.body) {
            const Op& op = m.insts_[i].op;
            if (op.kind == Op::Call && m.int_value(op.args[0]) == 118) {
                for (uint32_t w = 0; w < lanes; w += wave) {
                    std::optional<uint64_t> first;
                    for (uint32_t l = w; l < std::min(w + wave, lanes); ++l) {
                        if (!on[l]) continue;
                        if (!first) first = of(l, op.args[1]);
                        at(l, i) = {*first, 0};
                    }
                }
                continue;
            }
            for (uint32_t l = 0; l < lanes; ++l)
                if (on[l]) one(l, i);
        }
        for (uint32_t l = 0; l < lanes; ++l)
            if (on[l]) came[l] = b;
    }

    void walk(Pack on, size_t b, size_t stop, uint32_t deep) {
        if (deep > 400) throw TooLong{};
        while (b != stop && b != SIZE_MAX && on.any()) {
            stone(on, b);
            const Term& t = *m.blocks_[b].term;
            if (t.kind == Term::Ret) {
                home |= on;
                return;
            }
            if (t.kind == Term::Br) {
                b = t.t;
                continue;
            }
            Pack yes;
            for (uint32_t l = 0; l < lanes; ++l)
                if (on[l] && (of(l, t.cond) & 1)) yes.set(l);
            const Pack no = on & ~yes;
            if (no.none()) {
                b = t.t;
            } else if (yes.none()) {
                b = t.f;
            } else {
                const size_t j = meet[b];
                walk(yes, t.t, j, deep + 1);
                walk(no, t.f, j, deep + 1);
                on &= ~home;
                b = j;
            }
        }
    }
};

}  // namespace vicious::shader::emit

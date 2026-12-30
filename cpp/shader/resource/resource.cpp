// Resource tracking: the tracer (part 1 of the file: values, sums, addresses).
#include <algorithm>
#include <bit>
#include <cstring>
#include <map>
#include <unordered_map>

#include "shader/resource/resource.h"

namespace vicious::shader::resource {

namespace {

using ir::Fields;
using ir::Inst;
using ir::kNone;
using ir::Operand;
using ir::Program;
using ir::Reg;
using ir::S;
using structure::Bool;
using structure::kNoBool;
using structure::LaneExit;

// The reasons an address traces to no root parameter for which the address is
// then taken as it stands (kMemory).
constexpr const char* kRaw[] = {
    "an address not from a root parameter",
    "an address from a root parameter that is no address",
    "an address in an SGPR that is no root parameter",
    "an address loaded from memory",
    "an address from a phi",
};

constexpr size_t kMaxRounds = 64;
constexpr size_t kMaxJoins = 8;
// VGPR values followed for one dword of a descriptor kept per lane.
constexpr size_t kMaxCopies = 64;
constexpr uint32_t kBvhDescriptorType = 8;

// A dword after copy propagation.
struct Term {
    bool constant = false;
    uint32_t x = 0;  // the constant, or the value
    static Term of_const(uint32_t c) { return Term{true, c}; }
    static Term of_value(Value v) { return Term{false, v}; }
    bool operator==(const Term& o) const { return constant == o.constant && x == o.x; }
    bool operator!=(const Term& o) const { return !(*this == o); }
    bool is_value() const { return !constant; }
};

// A 32-bit sum: optional root parameter (as its first dword), constant,
// optional computed term.
struct Sum {
    Value base = kNone;
    uint32_t offset = 0;
    Value dynamic = kNone;
};

// What dword k of a move copies.
struct Moved {
    bool constant = false;
    uint32_t x = 0;
    bool operator==(const Moved& o) const { return constant == o.constant && x == o.x; }
};

// A result or the static reason it failed.
template <class T>
struct Res {
    T value{};
    const char* why = nullptr;
    bool ok() const { return why == nullptr; }
    static Res fail(const char* w) {
        Res r;
        r.why = w;
        return r;
    }
    static Res of(T v) {
        Res r;
        r.value = std::move(v);
        return r;
    }
};

// What lanes are known to satisfy: each Bool where its flag is set, its
// negation where not.
using Known = std::vector<std::pair<Bool, bool>>;

std::optional<uint32_t> lane_of(const Operand& op) {
    if (op.kind == VICIOUS_GFX10_OP_CONST) return inline_constant(op.a);
    if (op.kind == VICIOUS_GFX10_OP_LITERAL) return op.value;
    return std::nullopt;
}

bool plain_valu(const Fields& f) { return f.abs == 0 && f.neg == 0 && !f.has_sdwa && f.dpp == VICIOUS_GFX10_DPP_NONE; }

// What dword `k` of a move's result copies.
std::optional<Moved> copy_source(const Inst& inst, size_t k) {
    if (inst.fields.form != VICIOUS_GFX10_F_SOP) return std::nullopt;
    std::string_view name = inst.name;
    if (name == "s_movk_i32") {
        if (!inst.fields.has_imm) return std::nullopt;
        return Moved{true, uint32_t(int32_t(int16_t(inst.fields.imm)))};
    }
    std::vector<Operand> src = ir::ops(inst.fields);
    if (src.empty()) return std::nullopt;
    const Operand& s = src[0];
    const bool mov = name == "s_mov_b32" || name == "s_mov_b64";
    if (mov && s.kind == VICIOUS_GFX10_OP_SCALAR && s.a != gfx10::kNull) {
        Value v = inst.read(S(uint8_t(s.a + k)));
        if (v == kNone) return std::nullopt;
        return Moved{false, v};
    }
    if (mov && s.kind == VICIOUS_GFX10_OP_SCALAR) return Moved{true, 0};
    if (name == "s_mov_b32" && s.kind == VICIOUS_GFX10_OP_LITERAL) return Moved{true, s.value};
    if (name == "s_mov_b32" && s.kind == VICIOUS_GFX10_OP_CONST) {
        auto c = inline_constant(s.a);
        if (!c) return std::nullopt;
        return Moved{true, *c};
    }
    // shortcut: only the one-operand ways the compiler makes a constant that
    // has no inline form.
    if (name == "s_brev_b32" && s.kind == VICIOUS_GFX10_OP_CONST) {
        auto c = inline_constant(s.a);
        if (!c) return std::nullopt;
        uint32_t x = *c, r = 0;
        for (int i = 0; i < 32; ++i) r |= ((x >> i) & 1u) << (31 - i);
        return Moved{true, r};
    }
    if (name == "s_not_b32" && s.kind == VICIOUS_GFX10_OP_CONST) {
        auto c = inline_constant(s.a);
        if (!c) return std::nullopt;
        return Moved{true, ~*c};
    }
    // 64-bit inline integers are sign-extended.
    if (name == "s_mov_b64" && s.kind == VICIOUS_GFX10_OP_CONST && s.a >= 128 && s.a <= 208) {
        auto low = inline_constant(s.a);
        if (!low) return std::nullopt;
        return Moved{true, k == 0 ? *low : uint32_t(int32_t(*low) >> 31)};
    }
    return std::nullopt;
}

struct Tracer {
    const Program& p;
    const std::vector<RootParam>& layout;
    Stage stage;
    std::vector<std::optional<Site>> defs;
    std::vector<std::optional<Site>> phis;
    std::vector<int32_t> inputs;  // the register per input value; -1 none
    std::vector<Term> origins;
    mutable std::vector<Site> lane_copied;
    const Lanes* lanes;
    std::unordered_map<Value, Bool> lane_masks;
    std::map<std::pair<Value, Value>, Bool> lane_pairs;
    mutable bool read_first_lane = false;
    mutable structure::Meets meets;
    std::vector<size_t> rpo;
    std::optional<size_t> at;
    Bool exec = kNoBool;

    Tracer(const Program& program, const std::vector<RootParam>& l, Stage s, const Lanes* ln)
        : p(program), layout(l), stage(s), lanes(ln) {}

    bool init(ir::Error& error) {
        size_t n = 0;
        auto see = [&](Value v) { n = std::max(n, size_t(v) + 1); };
        for (const auto& i : p.inputs) see(i.second);
        for (const auto& b : p.blocks) {
            for (const auto& phi : b.phis) see(phi.value);
            for (const auto& inst : b.insts)
                for (const auto& w : inst.writes) see(w.second);
        }
        defs.assign(n, std::nullopt);
        phis.assign(n, std::nullopt);
        inputs.assign(n, -1);
        for (const auto& [reg, v] : p.inputs) inputs[v] = reg;
        for (size_t b = 0; b < p.blocks.size(); ++b) {
            for (size_t i = 0; i < p.blocks[b].phis.size(); ++i) phis[p.blocks[b].phis[i].value] = Site{b, i};
            for (size_t i = 0; i < p.blocks[b].insts.size(); ++i)
                for (const auto& w : p.blocks[b].insts[i].writes) defs[w.second] = Site{b, i};
        }
        rpo.assign(p.blocks.size(), SIZE_MAX);
        std::vector<size_t> order = ir::reverse_postorder(p.blocks);
        for (size_t k = 0; k < order.size(); ++k) rpo[order[k]] = k;
        if (lanes) {
            for (const auto& [v, m] : lanes->masks) lane_masks[v] = m;
            for (const auto& [k, m] : lanes->paired_masks) lane_pairs[k] = m;
        }
        return propagate_copies(n, error);
    }

    size_t at_value(Value v) const {
        if (v >= defs.size()) throw ir::Panic{"a value out of range in resource tracking"};
        return v;
    }

    // Optimistic copy propagation: a move's result is its source's origin, a
    // phi's the one origin its arguments agree on.
    bool propagate_copies(size_t n, ir::Error& error) {
        std::vector<std::optional<Term>> o(n);
        for (const auto& i : p.inputs) o[i.second] = Term::of_value(i.second);
        std::vector<size_t> order = ir::reverse_postorder(p.blocks);
        for (size_t round = 0; round < kMaxRounds; ++round) {
            bool changed = false;
            for (size_t b : order) {
                const auto& block = p.blocks[b];
                for (const auto& phi : block.phis) {
                    const Term own = Term::of_value(phi.value);
                    std::optional<Term> first;
                    bool agree = true;
                    for (Value a : phi.args) {
                        const auto& t = o[at_value(a)];
                        if (!t || *t == own) continue;
                        if (!first)
                            first = *t;
                        else if (*t != *first)
                            agree = false;
                    }
                    std::optional<Term> nw;
                    if (first) nw = agree ? *first : own;
                    if (nw && nw != o[phi.value]) {
                        o[phi.value] = nw;
                        changed = true;
                    }
                }
                for (const auto& inst : block.insts) {
                    for (size_t k = 0; k < inst.writes.size(); ++k) {
                        const Value v = inst.writes[k].second;
                        std::optional<Moved> m = copy_source(inst, k);
                        if (!m) m = restored(inst);
                        std::optional<Term> nw;
                        if (!m)
                            nw = Term::of_value(v);
                        else if (m->constant)
                            nw = Term::of_const(m->x);
                        else
                            nw = o[at_value(m->x)];
                        if (nw && nw != o[v]) {
                            o[v] = nw;
                            changed = true;
                        }
                    }
                }
            }
            if (!changed) {
                origins.resize(n);
                for (size_t v = 0; v < n; ++v) origins[v] = o[v] ? *o[v] : Term::of_value(Value(v));
                return true;
            }
        }
        error = ir::unsupported(0, "copies that do not settle");
        return false;
    }

    // Whether some lane can satisfy all of `conditions`.
    bool meet(const Known& conditions) const { return lanes->bools->meet_seen(conditions, meets); }

    const Inst& inst(Site s) const { return p.blocks[s.first].insts[s.second]; }
    const Inst* def(Value v) const {
        const auto& d = defs[at_value(v)];
        return d ? &inst(*d) : nullptr;
    }
    Term origin(Value v) const { return origins[at_value(v)]; }
    bool is_input(Value v) const { return inputs[at_value(v)] >= 0; }

    // The origin of a one-dword operand as `inst` reads it.
    std::optional<Term> term(const Inst& in, const Operand& op) const {
        if (op.kind == VICIOUS_GFX10_OP_SCALAR) {
            if (op.a == gfx10::kNull) return Term::of_const(0);
            Value v = in.read(S(op.a));
            if (v == kNone) return std::nullopt;
            return origin(v);
        }
        if (op.kind == VICIOUS_GFX10_OP_CONST) {
            auto c = inline_constant(op.a);
            if (!c) return std::nullopt;
            return Term::of_const(*c);
        }
        if (op.kind == VICIOUS_GFX10_OP_LITERAL) return Term::of_const(op.value);
        return std::nullopt;
    }

    // Layout index and dword of the root parameter `reg` holds on entry.
    std::optional<std::pair<size_t, uint32_t>> param_of(int32_t reg) const {
        if (reg < 0 || !ir::is_s(Reg(reg))) return std::nullopt;
        const uint32_t code = uint32_t(reg);
        for (size_t i = 0; i < layout.size(); ++i) {
            uint32_t first = user_sgpr(stage, layout[i].user_data);
            if (code < first) continue;
            uint32_t dword = code - first;
            if (dword < layout[i].sgprs) return std::make_pair(i, dword);
        }
        return std::nullopt;
    }

    // The SOP2 operands of `v` if an instruction with one of `names` wrote it.
    template <size_t N>
    const Inst* sop2(Value v, const std::string_view (&names)[N], Term& a, Term& b) const {
        const Inst* in = def(v);
        if (!in) return nullptr;
        bool named = false;
        for (auto n : names) named |= in->name == n;
        if (!named || in->writes.empty() || in->writes[0].second != v) return nullptr;
        if (in->fields.form != VICIOUS_GFX10_F_SOP) return nullptr;
        std::vector<Operand> src = ir::ops(in->fields);
        if (src.empty()) return nullptr;
        auto x = term(*in, src[0]);
        if (!x) return nullptr;
        if (src.size() < 2) return nullptr;
        auto y = term(*in, src[1]);
        if (!y) return nullptr;
        a = *x;
        b = *y;
        return in;
    }

    std::optional<RootIndexedView> root_indexed_view(const Descriptor& d,
                                                     const std::vector<std::pair<Site, Address>>& scalar) const {
        if (d.role != Role::Resource || d.source.kind != SourceKind::Loaded) return std::nullopt;
        const Site load = d.source.load;
        auto it = std::lower_bound(scalar.begin(), scalar.end(), load,
                                   [](const std::pair<Site, Address>& s, const Site& x) { return s.first < x; });
        if (it == scalar.end() || it->first != load) return std::nullopt;
        const Address address = it->second;
        if (address.param >= layout.size()) return std::nullopt;
        const RootParam& base = layout[address.param];
        if (base.root != RootType::Table) return std::nullopt;
        if (address.dynamic == kNone) return std::nullopt;
        const Value dynamic = address.dynamic;
        Value input = dynamic;
        uint8_t shift = 0;
        static constexpr std::string_view kShl[] = {"s_lshl_b32"};
        Term a, b;
        if (sop2(dynamic, kShl, a, b) && a.is_value() && b.constant) {
            input = a.x;
            shift = uint8_t(b.x & 31);
        }
        auto pd = param_of(inputs[at_value(input)]);
        if (!pd) return std::nullopt;
        if (pd->first >= layout.size()) return std::nullopt;
        const RootParam& constant = layout[pd->first];
        if (constant.root != RootType::Constants) return std::nullopt;
        RootIndexedView view;
        view.table_slot = base.slot;
        view.constant_slot = constant.slot;
        view.constant_dword = pd->second;
        view.byte_offset = address.offset + uint32_t(d.source.first) * 4;
        view.shift = shift;
        return view;
    }

    Sum sum(Term t) const {
        if (t.constant) return Sum{kNone, t.x, kNone};
        const Value v = t.x;
        const Sum dynamic{kNone, 0, v};
        if (is_input(v)) {
            auto pd = param_of(inputs[v]);
            if (pd && pd->second == 0) return Sum{v, 0, kNone};
            return dynamic;
        }
        if (getpc(v)) return Sum{v, 0, kNone};
        // Paths that each add an index to a table in the code and meet before
        // one load: the join itself is the computed term.
        Value pc = code_join(v);
        if (pc != kNone) return Sum{pc, 0, v};
        // An address computed in VGPRs and taken from the first lane: the sum
        // of what the lanes hold.
        Value lane = first_lane(v);
        if (lane != kNone) {
            Sum per_lane = sum(vorigin(lane));
            return per_lane.base != kNone || !read_first_lane ? per_lane : dynamic;
        }
        static constexpr std::string_view kAdd[] = {"s_add_u32", "s_add_i32"};
        Term a, b;
        if (!sop2(v, kAdd, a, b)) {
            Term terms[2];
            if (!vadd(v, terms)) return dynamic;
            a = terms[0];
            b = terms[1];
        }
        Sum x = sum(a), y = sum(b);
        if ((x.base != kNone && y.base != kNone) || (x.dynamic != kNone && y.dynamic != kNone)) return dynamic;
        return Sum{x.base != kNone ? x.base : y.base, x.offset + y.offset, x.dynamic != kNone ? x.dynamic : y.dynamic};
    }

    // The two scalars `v` is one of, each read off a first lane: a program of
    // two console lanes in one takes the first lane of the wave this way.
    bool first_of_two(Value v, Term& a, Term& b) const {
        static constexpr std::string_view kPick[] = {"s_cselect_b32"};
        return sop2(v, kPick, a, b) && !a.constant && !b.constant && first_lane(a.x) != kNone &&
               first_lane(b.x) != kNone;
    }

    // For a join `v` whose every incoming value adds to an s_getpc_b64 low
    // dword: the first of those (one level of joins only). The same for the
    // first lane of two.
    Value code_join(Value v) const {
        Term one, other;
        if (first_of_two(v, one, other)) {
            const Value pc = code_base(one.x, 4);
            return pc != kNone && code_base(other.x, 4) != kNone ? pc : kNone;
        }
        const auto& ph = phis[at_value(v)];
        if (!ph) return kNone;
        Value base = kNone;
        for (Value a : p.blocks[ph->first].phis[ph->second].args) {
            Term t = vorigin(a);
            if (t.constant) return kNone;
            if (t.x == v) continue;
            Value pc = code_base(t.x, 4);
            if (pc == kNone) return kNone;
            if (base == kNone) base = pc;
        }
        return base;
    }

    bool code_high(Term t) const { return code_high_in(t, 4); }

    bool code_high_in(Term t, uint32_t depth) const {
        if (t.constant) return false;
        const Value x = t.x;
        const Inst* in = def(x);
        if (in && in->name == "s_getpc_b64" && in->writes.size() > 1 && in->writes[1].second == x) return true;
        if (depth == 0) return false;
        static constexpr std::string_view kAddc[] = {"s_addc_u32"};
        Term a, b;
        return sop2(x, kAddc, a, b) && (code_high_in(a, depth - 1) || code_high_in(b, depth - 1));
    }

    // The s_getpc_b64 low dword among the terms `v` adds up.
    Value code_base(Value v, uint32_t depth) const {
        if (getpc(v)) return v;
        Value lane = first_lane(v);
        if (lane != kNone) {
            Term t = vorigin(lane);
            return t.constant ? kNone : code_base(t.x, depth);
        }
        if (depth == 0 || phis[at_value(v)]) return kNone;
        static constexpr std::string_view kAdd[] = {"s_add_u32", "s_add_i32"};
        Term terms[2];
        if (!sop2(v, kAdd, terms[0], terms[1]) && !vadd(v, terms)) return kNone;
        for (const Term& t : terms) {
            if (t.constant) continue;
            Value r = code_base(t.x, depth - 1);
            if (r != kNone) return r;
        }
        return kNone;
    }

    // `t` is `high` or an s_addc_u32 of it.
    bool is_high(Term t, Value high) const {
        if (t.constant) return false;
        if (t.x == high) return true;
        static constexpr std::string_view kAddc[] = {"s_addc_u32"};
        Term a, b;
        return sop2(t.x, kAddc, a, b) && (a == Term::of_value(high) || b == Term::of_value(high));
    }

    // The VGPR value v_readfirstlane_b32 reads to write the scalar `v`.
    Value first_lane(Value v) const {
        const Inst* in = def(v);
        if (!in || in->name != "v_readfirstlane_b32" || in->writes.empty() || in->writes[0].second != v) return kNone;
        if (in->fields.form != VICIOUS_GFX10_F_VALU || !plain_valu(in->fields)) return kNone;
        std::vector<Operand> src = ir::ops(in->fields);
        if (src.empty() || src[0].kind != VICIOUS_GFX10_OP_VECTOR) return kNone;
        return in->read(ir::V(src[0].a));
    }

    // The s_getpc_b64 writing `lo` as its low dword.
    const Inst* getpc(Value lo) const {
        const Inst* in = def(lo);
        if (in && in->name == "s_getpc_b64" && !in->writes.empty() && in->writes[0].second == lo) return in;
        return nullptr;
    }

    // The operands of a VALU addition writing `v`, through VGPR copies of
    // scalars.
    bool vadd(Value v, Term (&out)[2]) const {
        const Inst* in = def(v);
        if (!in || in->fields.form != VICIOUS_GFX10_F_VALU) return false;
        const Fields& f = in->fields;
        if (!(in->name == "v_add_co_u32" || in->name == "v_add_nc_u32")) return false;
        if (f.dst.kind != VICIOUS_GFX10_OP_VECTOR) return false;
        if (in->write(ir::V(f.dst.a)) != v) return false;
        if (!plain_valu(f)) return false;
        std::vector<Operand> src = ir::ops(f);
        if (src.empty()) return false;
        auto a = vterm(*in, src[0]);
        if (!a) return false;
        if (src.size() < 2) return false;
        auto b = vterm(*in, src[1]);
        if (!b) return false;
        out[0] = *a;
        out[1] = *b;
        return true;
    }

    // The origin of a VALU operand.
    std::optional<Term> vterm(const Inst& in, const Operand& op) const {
        if (op.kind == VICIOUS_GFX10_OP_VECTOR) {
            Value v = in.read(ir::V(op.a));
            if (v == kNone) return std::nullopt;
            return vorigin(v);
        }
        return term(in, op);
    }

    // A VGPR value's origin through v_mov_b32 copies.
    Term vorigin(Value v) const {
        const Inst* in = def(v);
        if (in && in->name == "v_mov_b32" && in->fields.form == VICIOUS_GFX10_F_VALU && plain_valu(in->fields)) {
            std::vector<Operand> src = ir::ops(in->fields);
            if (!src.empty()) {
                auto t = vterm(*in, src[0]);
                if (t) return *t;
            }
        }
        return origin(v);
    }

    // The address of an access that traces to no root parameter: title memory
    // at the address as it stands, in a compute program.
    Res<Address> by_address(const char* why) const {
        bool raw = false;
        for (const char* r : kRaw) raw |= std::strcmp(r, why) == 0;
        if (stage == Stage::Cs && raw) return Res<Address>::of(Address{kMemory, 0, kNone});
        return Res<Address>::fail(why);
    }

    // A global memory address: an SGPR pair plus a VGPR offset, or a VGPR pair.
    Res<Address> flat_address(const Inst& in, const Operand& addr, const Operand& saddr, int16_t offset) const {
        if (addr.kind != VICIOUS_GFX10_OP_VECTOR) return Res<Address>::fail("a global address not in VGPRs");
        const uint8_t reg = addr.a;
        const uint32_t off = uint32_t(int32_t(offset));
        if (saddr.kind == VICIOUS_GFX10_OP_SCALAR && saddr.a != gfx10::kNull) {
            auto word = [&](unsigned k) -> std::optional<Term> {
                Value v = in.read(S(uint8_t(saddr.a + k)));
                if (v == kNone) return std::nullopt;
                return origin(v);
            };
            auto lo = word(0), hi = word(1);
            if (!lo || !hi) return Res<Address>::fail("an address not in SGPRs");
            Value v = in.read(ir::V(reg));
            if (v == kNone) return Res<Address>::fail("a global address");
            Sum extra = sum(vorigin(v));
            if (extra.base != kNone) return Res<Address>::fail("an offset from a root parameter");
            extra.offset += off;
            return address(*lo, *hi, extra);
        }
        auto word = [&](unsigned k) -> std::optional<Term> {
            Value v = in.read(ir::V(uint8_t(reg + k)));
            if (v == kNone) return std::nullopt;
            return vorigin(v);
        };
        auto lo = word(0), hi = word(1);
        if (!lo || !hi) return Res<Address>::fail("a global address");
        return address(*lo, *hi, Sum{kNone, off, kNone});
    }

    // The address `lo` and `hi` hold, plus `extra`.
    Res<Address> address(Term lo, Term hi, Sum extra) const {
        // The high half as the lanes that read through the address hold it,
        // where that is a constant or what a register held on entry.
        {
            Term l = live(hi);
            if (l.constant || is_input(l.x)) hi = l;
        }
        Sum s = sum(lo);
        if (s.dynamic != kNone && extra.dynamic != kNone) return Res<Address>::fail("an address with two computed terms");
        if (s.base == kNone) return Res<Address>::fail(why_no_base(s.dynamic));
        const Value base = s.base;
        if (const Inst* pc = getpc(base)) {
            // A table in the code: the base is the next instruction's offset.
            Value high = pc->writes.size() > 1 ? pc->writes[1].second : kNone;
            if (!high_half(hi, high) && !(high != kNone && carried(hi, high)))
                return Res<Address>::fail("an address with an untracked high half");
            bool joined = s.dynamic != kNone && code_join(s.dynamic) != kNone;
            uint32_t first = joined ? 0 : uint32_t(pc->machine.offset) + 4;
            return Res<Address>::of(
                Address{kCode, first + s.offset + extra.offset, s.dynamic != kNone ? s.dynamic : extra.dynamic});
        }
        if (!is_input(base)) return Res<Address>::fail("an address not from a root parameter");
        auto pd = param_of(inputs[base]);
        if (!pd) return Res<Address>::fail("an address not from a root parameter");
        const size_t param = pd->first;
        Value high = kNone;
        switch (layout[param].root) {
            case RootType::Table:
            case RootType::ResourceHeap:
            case RootType::SamplerHeap:
                break;
            case RootType::Descriptor: {
                Reg h = S(uint8_t(user_sgpr(stage, layout[param].user_data) + 1));
                bool found = false;
                for (const auto& i : p.inputs)
                    if (i.first == h) {
                        high = i.second;
                        found = true;
                        break;
                    }
                if (!found) return Res<Address>::fail("a root descriptor without its high half");
                break;
            }
            default:
                return Res<Address>::fail("an address from a root parameter that is no address");
        }
        // shortcut: with a computed term, a high half that adds anything to the
        // base's is taken as the carry of that term.
        const Value dynamic = s.dynamic != kNone ? s.dynamic : extra.dynamic;
        if (!high_half(hi, high) && !(dynamic != kNone && high != kNone && carried(hi, high)))
            return Res<Address>::fail("an address with an untracked high half");
        return Res<Address>::of(Address{param, s.offset + extra.offset, dynamic});
    }

    // `hi` is `high` (0 for a table), possibly plus a carry.
    bool high_half(Term hi, Value high) const {
        const Term want = high == kNone ? Term::of_const(0) : Term::of_value(high);
        if (hi == want) return true;
        if (hi.constant) return false;
        static constexpr std::string_view kAddc[] = {"s_addc_u32"};
        Term a, b;
        if (!sop2(hi.x, kAddc, a, b)) return false;
        return (a == want && b == Term::of_const(0)) || (b == want && a == Term::of_const(0));
    }

    // `hi` adds something (with carry) to `high`.
    bool carried(Term hi, Value high) const {
        if (hi.constant) return false;
        const Value v = hi.x;
        if (v == high) return true;
        auto high_of = [&](Term t) { return is_high(t, high) || code_high(t); };
        auto valu_carry = [&](const Inst& in, auto&& test) {
            if (in.fields.form != VICIOUS_GFX10_F_VALU || in.name != "v_add_co_ci_u32") return false;
            std::vector<Operand> src = ir::ops(in.fields);
            for (size_t k = 0; k < std::min<size_t>(2, src.size()); ++k) {
                auto t = vterm(in, src[k]);
                if (t && test(*t)) return true;
            }
            return false;
        };
        // A join: every path carries into the table's high half.
        if (const auto& ph = phis[at_value(v)]) {
            for (Value a : p.blocks[ph->first].phis[ph->second].args) {
                Term t = vorigin(a);
                if (t == Term::of_value(v) || high_of(t)) continue;
                if (t.constant) return false;
                Value x = t.x;
                // Computed in VGPRs and taken from the first lane.
                Value lane = first_lane(x);
                if (lane != kNone) {
                    Term y = vorigin(lane);
                    if (y.constant) return false;
                    x = y.x;
                }
                const Inst* in = def(x);
                if (!in || !valu_carry(*in, high_of)) return false;
            }
            return true;
        }
        Value lane = first_lane(v);
        if (lane != kNone) return carried(vorigin(lane), high);
        Term one, other;
        if (first_of_two(v, one, other)) return carried(one, high) && carried(other, high);
        static constexpr std::string_view kAddc[] = {"s_addc_u32"};
        Term a, b;
        if (sop2(v, kAddc, a, b)) return carried(a, high) || carried(b, high);
        const Inst* in = def(v);
        if (!in) return false;
        return valu_carry(*in, [&](Term t) { return carried(t, high); });
    }

    const char* why_no_base(Value dynamic) const {
        if (dynamic == kNone) return "a constant address";
        if (is_input(dynamic)) return "an address in an SGPR that is no root parameter";
        std::vector<Value> ls;
        leaves(dynamic, ls);
        for (Value l : ls) {
            const Inst* in = def(l);
            if (in && in->name == "s_getpc_b64") return "an address relative to the program counter";
        }
        const Inst* in = def(dynamic);
        if (!in) return "an address from a phi";
        if (ir::starts(in->name, "s_load_")) return "an address loaded from memory";
        return "an address not from a root parameter";
    }

    // The terms of the additions that compute `v`.
    void leaves(Value v, std::vector<Value>& out) const {
        static constexpr std::string_view kAdd[] = {"s_add_u32", "s_add_i32"};
        Term a, b;
        if (!sop2(v, kAdd, a, b)) {
            out.push_back(v);
            return;
        }
        for (const Term& t : {a, b})
            if (!t.constant) leaves(t.x, out);
    }

    Res<Address> smem_address(const Inst& in, const Operand& base, int32_t offset, const Operand& soffset) const {
        if (base.kind != VICIOUS_GFX10_OP_SCALAR) return Res<Address>::fail("an address not in SGPRs");
        auto word = [&](unsigned k) -> std::optional<Term> {
            Value v = in.read(S(uint8_t(base.a + k)));
            if (v == kNone) return std::nullopt;
            return origin(v);
        };
        auto lo = word(0), hi = word(1);
        if (!lo || !hi) return Res<Address>::fail("an address not in SGPRs");
        auto st = term(in, soffset);
        if (!st) return Res<Address>::fail("an unknown offset operand");
        Sum extra = sum(*st);
        if (extra.base != kNone) return Res<Address>::fail("an offset from a root parameter");
        extra.offset += uint32_t(offset);
        return address(*lo, *hi, extra);
    }

    // The source of the descriptor operand `op` of `inst`, at `site`.
    Res<Source> descriptor(const Inst& in, const Operand& op, Site site) {
        if (op.kind != VICIOUS_GFX10_OP_SCALAR) return Res<Source>::fail("a descriptor not in SGPRs");
        std::vector<Term> words;
        for (unsigned k = 0; k < op.b; ++k) {
            Value v = in.read(S(uint8_t(op.a + k)));
            if (v == kNone) return Res<Source>::fail("a descriptor not in SGPRs");
            words.push_back(origin(v));
        }
        // Only the lanes that reach the access read the descriptor,
        Known known;
        if (lanes) known.push_back({lanes->reach[site.first], true});
        // and of those only the lanes in EXEC there.
        exec = kNoBool;
        if (lanes && site.first < lanes->guards.size() && site.second < lanes->guards[site.first].size())
            exec = lanes->guards[site.first][site.second];
        std::vector<size_t> joins;
        Res<Source> source = classify(words, joins, known);
        exec = kNoBool;
        return source;
    }

    // The source of a descriptor's words; `joins` are the phi blocks being
    // resolved, `known` holds in every lane that reads them.
    Res<Source> classify(const std::vector<Term>& words, std::vector<size_t>& joins, Known& known) {
        {
            auto r = phi(words, joins, known);
            if (!r.ok()) return Res<Source>::fail(r.why);
            if (r.value) return Res<Source>::of(std::move(*r.value));
        }
        {
            auto r = select(words, joins, known);
            if (!r.ok()) return Res<Source>::fail(r.why);
            if (r.value) return Res<Source>::of(std::move(*r.value));
        }
        auto read = [&](const Term& w) { return w.constant ? kNone : first_lane(w.x); };
        std::vector<Value> sources;
        bool all = true, any = false;
        for (const Term& w : words) {
            Value s = read(w);
            if (s == kNone)
                all = false;
            else
                any = true;
            sources.push_back(s);
        }
        if (all) {
            // One descriptor the code keeps per lane: the lanes agree.
            if (auto s = lane_copies(words)) return Res<Source>::of(std::move(*s));
            // Read from the first active lane, as a waterfall loop does.
            std::vector<Term> per;
            for (Value s : sources) per.push_back(Term::of_value(s));
            return per_lane(per, joins, known);
        }
        if (any) return Res<Source>::fail("a descriptor partly read from the first lane");
        bool consts = true;
        for (const Term& w : words) consts &= w.constant;
        if (consts) {
            Source s;
            s.kind = SourceKind::Constant;
            for (const Term& w : words) s.constant.push_back(w.x);
            return Res<Source>::of(std::move(s));
        }
        if (auto s = loaded(words)) return Res<Source>::of(std::move(*s));
        if (words.size() == 4 && words[2].constant && words[3].constant) {
            Term hi = words[1];
            uint32_t bits = 0;
            while (hi.is_value()) {
                Term x;
                uint32_t more;
                if (!set_bits(hi.x, x, more)) break;
                hi = x;
                bits |= more;
            }
            Res<Address> a = address(words[0], hi, Sum{});
            if (!a.ok()) return Res<Source>::fail(a.why);
            Source s;
            s.kind = SourceKind::Built;
            s.address = a.value;
            s.bits = bits;
            s.words[0] = words[2].x;
            s.words[1] = words[3].x;
            return Res<Source>::of(std::move(s));
        }
        for (const Term& w : words) {
            if (w.constant) continue;
            const Inst* in = def(w.x);
            if (in && ir::starts(in->name, "s_load_")) return Res<Source>::fail("a descriptor changed after loading");
        }
        return Res<Source>::fail("a descriptor neither loaded nor built");
    }

    // The one edge into the join `block` that lanes satisfying `known` can have
    // taken, if the lanes' paths rule out every other. None at loop headers
    // and without the lanes' paths.
    std::optional<size_t> only_edge(size_t block, Known& known) const {
        if (!lanes) return std::nullopt;
        const auto& preds = p.blocks[block].preds;
        if (preds.size() < 2) return std::nullopt;
        for (size_t q : preds)
            if (rpo[q] >= rpo[block]) return std::nullopt;
        std::optional<size_t> only;
        for (size_t j = 0; j < preds.size(); ++j) {
            const size_t q = preds[j];
            const size_t n = known.size();
            known.push_back({lanes->reach[q], true});
            const LaneExit& e = lanes->exits[q];
            if (e.kind == ir::ExitKind::Branch && e.taken != e.not_taken) known.push_back({e.when, e.taken == block});
            bool possible = meet(known);
            known.resize(n);
            if (possible) {
                if (only) return std::nullopt;
                only = j;
            }
        }
        return only;
    }

    // Whether lowering can make a handle for `source` in any block.
    bool anywhere(const Source& source) const {
        switch (source.kind) {
            case SourceKind::Constant:
                return true;
            case SourceKind::Built:
                return source.address.dynamic == kNone;
            case SourceKind::Loaded: {
                const Inst& in = inst(source.load);
                if (in.fields.form != VICIOUS_GFX10_F_SMEM) return false;
                Res<Address> a =
                    smem_address(in, ir::must(in.fields.base), in.fields.offset, ir::must(in.fields.soffset));
                return a.ok() && a.value.dynamic == kNone;
            }
            default:
                return false;
        }
    }

    // `t` as the lanes that reach the access being traced hold it.
    Term live(Term t) const {
        if (!at || !lanes) return t;
        Known known{{lanes->reach[*at], true}};
        for (size_t k = 0; k < kMaxJoins; ++k) {
            if (t.constant) break;
            const auto& ph = phis[at_value(t.x)];
            if (!ph) break;
            auto j = only_edge(ph->first, known);
            if (!j) break;
            t = origin(p.blocks[ph->first].phis[ph->second].args[*j]);
        }
        return t;
    }

    // ---- joins and selects ---------------------------------------------------------

    std::optional<Site> phi_of(const Term& w) const {
        if (w.constant) return std::nullopt;
        return phis[at_value(w.x)];
    }

    // Words that phis of one block join, traced per predecessor (words defined
    // before the join hold on every edge).
    Res<std::optional<Source>> phi(const std::vector<Term>& words, std::vector<size_t>& joins, Known& known) {
        using R = Res<std::optional<Source>>;
        std::optional<size_t> found;
        for (const Term& w : words)
            if (auto s = phi_of(w)) {
                found = s->first;
                break;
            }
        if (!found) return R::of(std::nullopt);
        const size_t block = *found;
        for (const Term& w : words)
            if (auto s = phi_of(w); s && s->first != block) return R::fail("a descriptor joined in several blocks");
        if (std::find(joins.begin(), joins.end(), block) != joins.end())
            return R::fail("a descriptor that changes in a loop");
        // Each level multiplies the sources by the predecessor count.
        if (joins.size() >= kMaxJoins) return R::fail("a descriptor joined too often");
        joins.push_back(block);
        const auto& ph = p.blocks[block].phis;
        auto edge = [&](size_t j) {
            std::vector<Term> out;
            out.reserve(words.size());
            for (const Term& w : words) {
                auto s = phi_of(w);
                out.push_back(s ? origin(ph[s->second].args[j]) : w);
            }
            return out;
        };
        std::vector<Source> args;
        const char* err = nullptr;
        for (size_t j = 0; j < p.blocks[block].preds.size(); ++j) {
            Res<Source> r = classify(edge(j), joins, known);
            if (!r.ok()) {
                err = r.why;
                break;
            }
            args.push_back(std::move(r.value));
        }
        R result;
        if (!err) {
            Source s;
            s.kind = SourceKind::Phi;
            s.block = block;
            s.args = std::move(args);
            result = R::of(std::move(s));
        } else {
            // An edge holds no descriptor. With only one edge the lanes that
            // read the descriptor can have come by, it is what the registers
            // hold on that one, if that can be named where it is read.
            std::optional<size_t> only = only_edge(block, known);
            if (!only) only = only_edge_in_exec(block, known);
            if (only) {
                Res<Source> r = classify(edge(*only), joins, known);
                if (r.ok() && anywhere(r.value))
                    result = R::of(std::move(r.value));
                else
                    result = R::fail(err);
            } else {
                result = R::fail(err);
            }
        }
        joins.pop_back();
        return result;
    }

    // only_edge for the lanes that are also in EXEC at the access being traced.
    std::optional<size_t> only_edge_in_exec(size_t block, Known& known) const {
        if (exec == kNoBool) return std::nullopt;
        const size_t n = known.size();
        known.push_back({exec, true});
        std::optional<size_t> only = only_edge(block, known);
        known.resize(n);
        return only;
    }

    struct Pick {
        Value by;  // the SCC value, or the mask's low dword
        Term set, clear;
    };

    // Words that s_cselect (or s_cmov) picks by one SCC value, traced per
    // outcome (other words are the same for both).
    Res<std::optional<Source>> select(const std::vector<Term>& words, std::vector<size_t>& joins, Known& known) {
        using R = Res<std::optional<Source>>;
        std::vector<std::optional<Pick>> picks;
        picks.reserve(words.size());
        for (const Term& w : words) picks.push_back(w.constant ? std::nullopt : picked(w.x));
        std::optional<Value> scc;
        for (const auto& pk : picks)
            if (pk) {
                scc = pk->by;
                break;
            }
        if (!scc) return R::of(std::nullopt);
        for (const auto& pk : picks)
            if (pk && pk->by != *scc) return R::fail("a descriptor chosen by several conditions");
        // Each level doubles the sources; selects count like joins (a marker
        // no block index reaches).
        if (joins.size() >= kMaxJoins) return R::fail("a descriptor joined too often");
        joins.push_back(SIZE_MAX);
        auto side = [&](bool set) {
            std::vector<Term> out;
            out.reserve(words.size());
            for (size_t i = 0; i < words.size(); ++i)
                out.push_back(picks[i] ? (set ? picks[i]->set : picks[i]->clear) : words[i]);
            return out;
        };
        std::vector<Source> args;
        const char* err = nullptr;
        for (bool set : {true, false}) {
            Res<Source> r = classify(side(set), joins, known);
            if (!r.ok()) {
                err = r.why;
                break;
            }
            args.push_back(std::move(r.value));
        }
        joins.pop_back();
        if (err) return R::fail(err);
        Source s;
        s.kind = SourceKind::Select;
        s.value = *scc;
        s.args = std::move(args);
        return R::of(std::move(s));
    }

    // For `v` written by s_cselect_b32/_b64 or s_cmov_b32/_b64: the SCC it
    // reads and the dword it is when SCC is set, then clear.
    std::optional<Pick> picked(Value v) const {
        const Inst* in = def(v);
        if (!in || in->fields.form != VICIOUS_GFX10_F_SOP) return std::nullopt;
        size_t k = SIZE_MAX;
        for (size_t i = 0; i < in->writes.size(); ++i)
            if (in->writes[i].second == v) {
                k = i;
                break;
            }
        if (k == SIZE_MAX) return std::nullopt;
        bool wide;
        if (in->name == "s_cselect_b32" || in->name == "s_cmov_b32")
            wide = false;
        else if (in->name == "s_cselect_b64" || in->name == "s_cmov_b64")
            wide = true;
        else
            return std::nullopt;
        // A dword of a 32- or 64-bit operand: 64-bit inline integers are
        // sign-extended; 64-bit literals and float constants are not followed.
        auto dword = [&](const Operand& op) -> std::optional<Term> {
            if (op.kind == VICIOUS_GFX10_OP_SCALAR && op.a == gfx10::kNull) return Term::of_const(0);
            if (op.kind == VICIOUS_GFX10_OP_SCALAR) {
                Value x = in->read(S(uint8_t(op.a + k)));
                if (x == kNone) return std::nullopt;
                return origin(x);
            }
            if (op.kind == VICIOUS_GFX10_OP_CONST && !wide) {
                auto c = inline_constant(op.a);
                if (!c) return std::nullopt;
                return Term::of_const(*c);
            }
            if (op.kind == VICIOUS_GFX10_OP_CONST && op.a >= 128 && op.a <= 208) {
                auto low = inline_constant(op.a);
                if (!low) return std::nullopt;
                return Term::of_const(k == 0 ? *low : uint32_t(int32_t(*low) >> 31));
            }
            if (op.kind == VICIOUS_GFX10_OP_LITERAL && !wide) return Term::of_const(op.value);
            return std::nullopt;
        };
        std::vector<Operand> src = ir::ops(in->fields);
        if (src.empty()) return std::nullopt;
        auto set = dword(src[0]);
        if (!set) return std::nullopt;
        std::optional<Term> clear;
        if (ir::starts(in->name, "s_cmov")) {
            if (!ir::present(in->fields.dst)) return std::nullopt;
            clear = dword(in->fields.dst);
        } else {
            if (src.size() < 2) return std::nullopt;
            clear = dword(src[1]);
        }
        if (!clear) return std::nullopt;
        Value scc = in->read(ir::kScc);
        if (scc == kNone) return std::nullopt;
        return Pick{scc, *set, *clear};
    }

    // `v` as some other dword with constant bits set.
    bool set_bits(Value v, Term& x, uint32_t& bits) const {
        static constexpr std::string_view kOr[] = {"s_or_b32"};
        Term a, b;
        if (sop2(v, kOr, a, b)) {
            if (b.constant) {
                x = a;
                bits = b.x;
                return true;
            }
            if (a.constant) {
                x = b;
                bits = a.x;
                return true;
            }
        }
        const Inst* in = def(v);
        if (!in || in->fields.form != VICIOUS_GFX10_F_SOP || in->fields.dst.kind != VICIOUS_GFX10_OP_SCALAR) return false;
        const uint8_t code = in->fields.dst.a;
        std::vector<Operand> src = ir::ops(in->fields);
        if (src.empty()) return false;
        auto t = term(*in, src[0]);
        if (!t) return false;
        if (in->name == "s_bitset1_b32" && t->constant) {
            Value r = in->read(S(code));
            if (r == kNone) return false;
            x = origin(r);
            bits = 1u << (t->x & 31);
            return true;
        }
        return false;
    }

    // ---- per-lane descriptors ------------------------------------------------------

    // The v_readfirstlane_b32 result the scalar load at `load` adds to its
    // address as a table offset (the console's waterfall).
    Value first_lane_offset(Site load) const {
        const Inst& in = inst(load);
        if (in.fields.form != VICIOUS_GFX10_F_SMEM) return kNone;
        read_first_lane = true;
        Res<Address> a = smem_address(in, ir::must(in.fields.base), in.fields.offset, ir::must(in.fields.soffset));
        read_first_lane = false;
        if (!a.ok() || a.value.dynamic == kNone) return kNone;
        Term t = origin(a.value.dynamic);
        if (t.is_value() && first_lane(t.x) != kNone) return t.x;
        return kNone;
    }

    // Whether the descriptor operand `op` of `in` is one the code keeps per
    // lane (lane_copies).
    bool kept_per_lane(const Inst& in, const Operand& op) const {
        if (op.kind != VICIOUS_GFX10_OP_SCALAR) return false;
        std::vector<Term> words;
        for (unsigned k = 0; k < op.b; ++k) {
            Value v = in.read(S(uint8_t(op.a + k)));
            if (v == kNone) return false;
            words.push_back(origin(v));
        }
        return lane_copies(words).has_value();
    }

    // The v_readfirstlane_b32 results the descriptor operand `op` of `in` is,
    // when every dword is one.
    std::optional<std::vector<Value>> first_lane_words(const Inst& in, const Operand& op) const {
        if (op.kind != VICIOUS_GFX10_OP_SCALAR) return std::nullopt;
        std::vector<Value> out;
        for (unsigned k = 0; k < op.b; ++k) {
            Value v = in.read(S(uint8_t(op.a + k)));
            if (v == kNone) return std::nullopt;
            Term t = origin(v);
            if (t.constant || first_lane(t.x) == kNone) return std::nullopt;
            out.push_back(t.x);
        }
        return out;
    }

    // `t` through VGPR copies (of VGPRs or of scalars) and copies.
    Term lane_term(Term t) const {
        for (size_t i = 0; i < kMaxJoins * 2; ++i) {
            if (t.constant) break;
            Term next = vorigin(t.x);
            if (next == t) break;
            t = next;
        }
        return t;
    }

    // Whether `t` is a value each lane holds its own of (one in VGPRs).
    bool varies(Term t) const {
        if (t.constant) return false;
        const Value v = t.x;
        std::optional<Reg> reg;
        if (inputs[at_value(v)] >= 0) {
            reg = Reg(inputs[v]);
        } else if (const auto& ph = phis[v]) {
            reg = p.blocks[ph->first].phis[ph->second].reg;
        } else if (const Inst* in = def(v)) {
            for (const auto& w : in->writes)
                if (w.second == v) {
                    reg = w.first;
                    break;
                }
        }
        return reg && ir::is_v(*reg);
    }

    // lane_term, where every lane in `known` runs each VGPR copy it follows.
    Res<Term> lane_value(Term t, const Known& known) const {
        for (size_t i = 0; i < kMaxJoins * 2; ++i) {
            if (t.constant) break;
            const Value v = t.x;
            Term next = vstep(v);
            if (next == t) break;
            if (varies(t)) {
                if (const auto& site = defs[at_value(v)]) {
                    if (const char* why = runs(*site, known)) return Res<Term>::fail(why);
                }
            }
            t = next;
        }
        return Res<Term>::of(t);
    }

    // One copy of vorigin: what the v_mov_b32 writing `v` reads, or `v`'s
    // origin.
    Term vstep(Value v) const {
        const Inst* in = def(v);
        if (in && in->name == "v_mov_b32" && in->fields.form == VICIOUS_GFX10_F_VALU && plain_valu(in->fields)) {
            std::vector<Operand> src = ir::ops(in->fields);
            if (!src.empty())
                if (auto t = raw(*in, src[0])) return *t;
        }
        return origin(v);
    }

    // A VALU operand as `in` reads it: a VGPR's value itself, other operands'
    // origins.
    std::optional<Term> raw(const Inst& in, const Operand& op) const {
        if (op.kind == VICIOUS_GFX10_OP_VECTOR) {
            Value v = in.read(ir::V(op.a));
            if (v == kNone) return std::nullopt;
            return Term::of_value(v);
        }
        return term(in, op);
    }

    // Fails unless every lane in `known` that reaches the vector instruction at
    // `site` runs it: one with its EXEC bit clear there keeps what the
    // registers held before.
    const char* runs(Site site, const Known& known) const {
        if (!lanes) return nullptr;
        if (site.first >= lanes->guards.size() || site.second >= lanes->guards[site.first].size()) return nullptr;
        const Bool guard = lanes->guards[site.first][site.second];
        if (guard == kNoBool) return nullptr;
        Known skips = known;
        skips.push_back({lanes->reach[site.first], true});
        skips.push_back({guard, false});
        if (meet(skips)) return "a per-lane descriptor written where some lanes may keep the old one";
        return nullptr;
    }

    // The source of descriptor dwords each lane holds its own of: the same in
    // every lane, loaded per lane from memory a heap address points to, or
    // picked per lane between such sources, by a lane mask or by the path the
    // lane took. `known` holds in every lane that accesses them.
    Res<Source> per_lane(const std::vector<Term>& in_words, std::vector<size_t>& joins, Known& known) {
        std::vector<Term> words;
        words.reserve(in_words.size());
        for (const Term& w : in_words) {
            Res<Term> r = lane_value(w, known);
            if (!r.ok()) return Res<Source>::fail(r.why);
            words.push_back(r.value);
        }
        std::optional<Term> lane;
        for (const Term& w : words)
            if (varies(w)) {
                lane = w;
                break;
            }
        if (!lane) return classify(words, joins, known);
        {
            auto r = fetched(words, known);
            if (!r.ok()) return Res<Source>::fail(r.why);
            if (r.value) return Res<Source>::of(std::move(*r.value));
        }
        {
            auto r = lane_select(words, joins, known);
            if (!r.ok()) return Res<Source>::fail(r.why);
            if (r.value) return Res<Source>::of(std::move(*r.value));
        }
        {
            auto r = lane_phi(words, joins, known);
            if (!r.ok()) return Res<Source>::fail(r.why);
            if (r.value) return Res<Source>::of(std::move(*r.value));
        }
        const Value v = lane->x;
        if (inputs[at_value(v)] >= 0) return Res<Source>::fail("a descriptor read from the first lane of an input VGPR");
        const Inst* in = def(v);
        if (!in) return Res<Source>::fail("a descriptor read from the first lane of a phi");
        if (ir::starts(in->name, "ds_read")) return Res<Source>::fail("a descriptor read from the first lane of an LDS read");
        if (ir::starts(in->name, "buffer_load"))
            return Res<Source>::fail("a descriptor read from the first lane of a buffer load");
        if (ir::starts(in->name, "global_load") || ir::starts(in->name, "flat_load"))
            return Res<Source>::fail("a descriptor read from the first lane of a partial or mixed load");
        return Res<Source>::fail("a descriptor read from the first lane of computed VGPRs");
    }

    // The address of the global load at `site`.
    Res<Address> global_address(Site site) const {
        const Inst& in = inst(site);
        if (in.fields.form != VICIOUS_GFX10_F_FLAT) return Res<Address>::fail("a global load");
        return flat_address(in, in.fields.addr, in.fields.saddr, int16_t(in.fields.offset));
    }

    // Dwords of global_load_dword* that line up: `first..` of one load, then
    // the bytes that follow (an image descriptor takes two
    // global_load_dwordx4).
    Res<std::optional<Source>> fetched(const std::vector<Term>& words, const Known& known) const {
        using R = Res<std::optional<Source>>;
        std::vector<std::pair<Site, size_t>> sites;
        for (const Term& w : words) {
            if (w.constant) return R::of(std::nullopt);
            const auto& site = defs[at_value(w.x)];
            if (!site) return R::of(std::nullopt);
            const Inst& in = inst(*site);
            if (!ir::starts(in.name, "global_load_dword")) return R::of(std::nullopt);
            size_t k = 0;
            bool found = false;
            for (const auto& wr : in.writes) {
                if (!ir::is_v(wr.first)) continue;
                if (wr.second == w.x) {
                    found = true;
                    break;
                }
                ++k;
            }
            if (!found) return R::of(std::nullopt);
            sites.push_back({*site, k});
        }
        const Site load = sites[0].first;
        const size_t first = sites[0].second;
        Res<Address> a0 = global_address(load);
        if (!a0.ok()) return R::fail(a0.why);
        for (size_t k = 0; k < sites.size(); ++k) {
            const auto& [site, dword] = sites[k];
            if (const char* why = runs(site, known)) return R::fail(why);
            Res<Address> a = global_address(site);
            if (!a.ok()) return R::fail(a.why);
            const uint32_t want = a0.value.offset + uint32_t(4 * (first + k));
            if (a.value.param != a0.value.param || a.value.dynamic != a0.value.dynamic ||
                a.value.offset + uint32_t(4 * dword) != want)
                return R::fail("a descriptor read from the first lane of loads that do not line up");
        }
        Source s;
        s.kind = SourceKind::Fetched;
        s.load = load;
        s.first = uint8_t(first);
        return R::of(std::move(s));
    }

    // Words that v_cndmask_b32 picks by one lane mask, traced per outcome
    // (other words are the same for both).
    Res<std::optional<Source>> lane_select(const std::vector<Term>& words, std::vector<size_t>& joins, Known& known) {
        using R = Res<std::optional<Source>>;
        std::vector<std::optional<Pick>> picks;
        picks.reserve(words.size());
        for (const Term& w : words) picks.push_back(w.constant ? std::nullopt : lane_picked(w.x));
        std::optional<Value> mask;
        for (const auto& pk : picks)
            if (pk) {
                mask = pk->by;
                break;
            }
        if (!mask) return R::of(std::nullopt);
        for (const auto& pk : picks)
            if (pk && pk->by != *mask) return R::fail("a descriptor chosen per lane by several masks");
        for (size_t i = 0; i < words.size(); ++i) {
            if (words[i].constant || !picks[i]) continue;
            if (const auto& site = defs[at_value(words[i].x)])
                if (const char* why = runs(*site, known)) return R::fail(why);
        }
        if (joins.size() >= kMaxJoins) return R::fail("a descriptor joined too often");
        joins.push_back(SIZE_MAX);
        // Each side holds where the lane's bit of the mask is set, or clear.
        std::optional<Bool> bit;
        if (lanes) {
            auto it = lane_masks.find(*mask);
            if (it != lane_masks.end()) bit = it->second;
        }
        auto side = [&](bool set) {
            std::vector<Term> out;
            out.reserve(words.size());
            for (size_t i = 0; i < words.size(); ++i)
                out.push_back(picks[i] ? (set ? picks[i]->set : picks[i]->clear) : words[i]);
            return out;
        };
        std::vector<Source> args;
        const char* err = nullptr;
        for (bool set : {true, false}) {
            const size_t n = known.size();
            if (bit) known.push_back({*bit, set});
            Res<Source> r = per_lane(side(set), joins, known);
            known.resize(n);
            if (!r.ok()) {
                err = r.why;
                break;
            }
            args.push_back(std::move(r.value));
        }
        joins.pop_back();
        if (err) return R::fail(err);
        Source s;
        s.kind = SourceKind::Lanes;
        s.value = *mask;
        s.args = std::move(args);
        return R::of(std::move(s));
    }

    // For `v` written by a plain v_cndmask_b32: the low dword of the lane mask
    // it reads, and the dword it is where the lane's bit is set (src1), then
    // clear (src0).
    std::optional<Pick> lane_picked(Value v) const {
        const Inst* in = def(v);
        if (!in || in->fields.form != VICIOUS_GFX10_F_VALU) return std::nullopt;
        const Fields& f = in->fields;
        if (f.dst.kind != VICIOUS_GFX10_OP_VECTOR) return std::nullopt;
        if (in->name != "v_cndmask_b32" || in->write(ir::V(f.dst.a)) != v || f.abs != 0 || f.neg != 0 || f.clamp ||
            f.omod != 0 || f.has_sdwa || f.dpp != VICIOUS_GFX10_DPP_NONE)
            return std::nullopt;
        std::vector<Operand> src = ir::ops(f);
        if (src.size() != 3 || src[2].kind != VICIOUS_GFX10_OP_SCALAR) return std::nullopt;
        Value mask = in->read(S(src[2].a));
        if (mask == kNone) return std::nullopt;
        auto set = raw(*in, src[1]);
        if (!set) return std::nullopt;
        auto clear = raw(*in, src[0]);
        if (!clear) return std::nullopt;
        return Pick{mask, *set, *clear};
    }

    // Per-lane words that phis of one block join, as an if/else on a per-lane
    // condition leaves them: traced on each edge into the block that lanes in
    // `known` can take (other words hold on every edge); an edge they cannot
    // take has no source.
    Res<std::optional<Source>> lane_phi(const std::vector<Term>& words, std::vector<size_t>& joins, Known& known) {
        using R = Res<std::optional<Source>>;
        std::optional<size_t> found;
        for (const Term& w : words)
            if (auto s = phi_of(w)) {
                found = s->first;
                break;
            }
        if (!found) return R::of(std::nullopt);
        const size_t block = *found;
        for (const Term& w : words)
            if (auto s = phi_of(w); s && s->first != block) return R::fail("a descriptor joined in several blocks");
        if (std::find(joins.begin(), joins.end(), block) != joins.end())
            return R::fail("a descriptor that changes in a loop");
        const auto& preds = p.blocks[block].preds;
        for (size_t q : preds)
            if (rpo[q] >= rpo[block])
                // shortcut: what a lane holds after some passes is not traced.
                return R::fail("a descriptor read from the first lane of a phi at a loop header");
        if (!lanes) return R::fail("a descriptor read from the first lane of a phi, without the lanes' paths");
        // The other words must be there before the join: defined in a block
        // that dominates it, which (both dominating the access) is one the
        // join does not reach.
        for (const Term& w : words) {
            if (w.constant || phi_of(w)) continue;
            const auto& d = defs[at_value(w.x)];
            if (d && (d->first == block || reaches(block, d->first)))
                return R::fail("a descriptor partly joined by control flow");
        }
        if (joins.size() >= kMaxJoins) return R::fail("a descriptor joined too often");
        joins.push_back(block);
        const auto& ph = p.blocks[block].phis;
        Source out;
        out.kind = SourceKind::LanePhi;
        out.block = block;
        for (size_t j = 0; j < preds.size(); ++j) {
            const size_t q = preds[j];
            const size_t n = known.size();
            known.push_back({lanes->reach[q], true});
            const LaneExit& e = lanes->exits[q];
            if (e.kind == ir::ExitKind::Branch && e.taken != e.not_taken) known.push_back({e.when, e.taken == block});
            const char* err = nullptr;
            std::optional<Source> arg;
            if (meet(known)) {
                std::vector<Term> edge;
                edge.reserve(words.size());
                for (const Term& w : words) {
                    auto s = phi_of(w);
                    edge.push_back(s ? Term::of_value(ph[s->second].args[j]) : w);
                }
                Res<Source> r = per_lane(edge, joins, known);
                if (r.ok())
                    arg = std::move(r.value);
                else
                    err = r.why;
            }
            known.resize(n);
            if (err) {
                joins.pop_back();
                return R::fail(err);
            }
            out.some.push_back(arg.has_value());
            out.args.push_back(arg ? std::move(*arg) : Source{});
        }
        joins.pop_back();
        return R::of(std::move(out));
    }

    // Whether a path leads from block `from` to block `to` (to `from` itself
    // only through a back edge).
    bool reaches(size_t from, size_t to) const {
        std::vector<bool> seen(p.blocks.size(), false);
        std::vector<size_t> stack;
        for (size_t s : p.blocks[from].exit.successors()) stack.push_back(s);
        while (!stack.empty()) {
            const size_t x = stack.back();
            stack.pop_back();
            if (x == to) return true;
            const bool was = seen[x];
            seen[x] = true;
            if (was) continue;
            for (size_t s : p.blocks[x].exit.successors()) stack.push_back(s);
        }
        return false;
    }

    // ---- waterfall loops -----------------------------------------------------------

    // The lane bit of a lane mask by its dwords.
    std::optional<Bool> mask_bits(Value low, Value high) const {
        if (p.wave64 && high == kNone) return std::nullopt;
        if (low == kNone) return std::nullopt;
        if (p.wave64) {
            auto it = lane_pairs.find({low, high});
            if (it == lane_pairs.end()) return std::nullopt;
            return it->second;
        }
        auto it = lane_masks.find(low);
        if (it == lane_masks.end()) return std::nullopt;
        return it->second;
    }

    std::optional<Bool> exec_of(const Inst& in) const {
        return mask_bits(in.read(S(gfx10::kExec)), in.read(S(gfx10::kExec + 1)));
    }

    // Prove a single-block waterfall at the descriptor access. In each
    // iteration the access serves exactly the matching lanes, and the back edge
    // keeps exactly the other lanes active. Otherwise, why not.
    //
    // shortcut: only the accesses are proven. Any other per-lane work in the
    // loop is taken to run once for each lane, as the access does.
    Res<Waterfall> waterfall(size_t b, const std::vector<size_t>& accesses, const std::vector<Value>& reads) const {
        using R = Res<Waterfall>;
        static constexpr const char* kLoop = "a descriptor read from the first lane outside a waterfall loop";
        static constexpr const char* kSplit = "a waterfall loop nested in another or split over blocks";
        static constexpr const char* kSelect = "a waterfall loop whose compares do not select the access's lanes";
        static constexpr const char* kRetry = "a waterfall loop whose retry does not keep the lanes still waiting";
        const size_t access = accesses[0];
        const ir::Block& block = p.blocks[b];
        if (!lanes) return R::fail(kLoop);
        if (block.insts.empty()) return R::fail(kLoop);
        const Inst& exit = block.insts.back();
        if (!(block.exit.kind == ir::ExitKind::Branch && block.exit.a == b && block.exit.b != b) ||
            exit.name != "s_cbranch_execnz")
            return R::fail(kLoop);
        // The reads belong to this loop's own block: a loop around this one is
        // not followed.
        for (Value v : reads) {
            const auto& d = defs[at_value(v)];
            if (!d || d->first != b) return R::fail(kSplit);
        }
        const auto selected = exec_of(block.insts[access]);
        if (!selected) return R::fail(kSelect);
        for (size_t i : accesses)
            if (exec_of(block.insts[i]) != selected) return R::fail(kSelect);
        const auto retry = exec_of(exit);
        if (!retry) return R::fail(kRetry);
        const auto& first = defs[at_value(reads[0])];
        if (!first) return R::fail(kLoop);
        const auto remaining = exec_of(inst(*first));
        if (!remaining) return R::fail(kSelect);
        for (Value v : reads) {
            const auto& d = defs[v];
            if (!d || d->second >= access || exec_of(inst(*d)) != remaining) return R::fail(kSelect);
        }
        const std::pair<Bool, bool> reach{lanes->reach[b], true};
        Waterfall out;
        Known required{{*remaining, true}};
        for (size_t i = 0; i < access; ++i) {
            const Inst& in = block.insts[i];
            if (in.fields.form != VICIOUS_GFX10_F_VALU) continue;
            const Fields& f = in.fields;
            std::string_view ty;
            if (ir::starts(in.name, "v_cmp_eq_"))
                ty = in.name.substr(9);
            else if (ir::starts(in.name, "v_cmpx_eq_"))
                ty = in.name.substr(10);
            else
                continue;
            unsigned dwords;
            if (ty == "u32" || ty == "i32")
                dwords = 1;
            else if (ty == "u64" || ty == "i64")
                dwords = 2;
            else
                continue;
            if (f.abs != 0 || f.neg != 0 || f.has_sdwa || f.dpp != VICIOUS_GFX10_DPP_NONE) continue;
            // The first lane's dwords on one side, the lane's own on the other.
            auto pair = [&](const Operand& a, const Operand& own) -> std::optional<std::vector<Value>> {
                if (a.kind != VICIOUS_GFX10_OP_SCALAR || own.kind != VICIOUS_GFX10_OP_VECTOR) return std::nullopt;
                std::vector<Value> xs;
                for (unsigned k = 0; k < dwords; ++k) {
                    Value r = in.read(S(uint8_t(a.a + k)));
                    if (r == kNone) return std::nullopt;
                    Term t = origin(r);
                    if (t.constant) return std::nullopt;
                    const Value x = t.x;
                    Value lane = in.read(ir::V(uint8_t(own.a + k)));
                    if (lane == kNone) return std::nullopt;
                    const auto& d = defs[at_value(x)];
                    if (!d) return std::nullopt;
                    const size_t read = d->second;
                    if (std::find(reads.begin(), reads.end(), x) == reads.end() || read >= i) return std::nullopt;
                    Value src = first_lane(x);
                    if (src == kNone) return std::nullopt;
                    if (lane_term(Term::of_value(src)) != lane_term(Term::of_value(lane))) return std::nullopt;
                    xs.push_back(x);
                }
                return xs;
            };
            std::vector<Operand> src = ir::ops(f);
            if (src.size() < 2) continue;
            auto xs = pair(src[0], src[1]);
            if (!xs) xs = pair(src[1], src[0]);
            if (!xs) continue;
            uint8_t code;
            if (ir::starts(in.name, "v_cmpx_"))
                code = gfx10::kExec;
            else if (f.dst.kind == VICIOUS_GFX10_OP_SCALAR)
                code = f.dst.a;
            else
                continue;
            const auto matched = mask_bits(in.write(S(code)), in.write(S(uint8_t(code + 1))));
            if (!matched) continue;
            if (meet({reach, {*selected, true}, {*matched, false}})) continue;
            required.push_back({*matched, true});
            out.compares.push_back({b, i});
            for (Value x : *xs)
                if (std::find(out.reads.begin(), out.reads.end(), x) == out.reads.end()) out.reads.push_back(x);
        }
        for (Value v : reads)
            if (std::find(out.reads.begin(), out.reads.end(), v) == out.reads.end()) return R::fail(kSelect);
        if (meet({reach, {*selected, true}, {*remaining, false}})) return R::fail(kSelect);
        // The access must take every match.
        required.push_back(reach);
        required.push_back({*selected, false});
        if (meet(required)) return R::fail(kSelect);
        // The retry must keep exactly the lanes that were eligible but did not
        // perform the access.
        if (meet({reach, {*retry, true}, {*remaining, false}}) || meet({reach, {*retry, true}, {*selected, true}}) ||
            meet({reach, {*remaining, true}, {*selected, false}, {*retry, false}}))
            return R::fail(kRetry);
        return R::of(std::move(out));
    }

    // Whether the image read `name` says itself which level it reads.
    static bool names_level(std::string_view name) {
        if (!ir::starts(name, "image_sample_") && !ir::starts(name, "image_gather4_")) return false;
        for (size_t at = 0; at < name.size();) {
            const size_t end = std::min(name.find('_', at), name.size());
            const std::string_view part = name.substr(at, end - at);
            if (part == "l" || part == "lz") return true;
            at = end + 1;
        }
        return false;
    }

    // Whether the loop of block `b`, proven as `w`, does nothing but serve the
    // samplers of its image reads `accesses`: beside the proof's reads and
    // compares it holds the steps of its masks, scalar loads at places the loop
    // does not change, and those reads, and what it works out by lane ends in
    // it. The samplers are the same in every lane, so the first pass then does
    // the work of all.
    bool only_samplers(size_t b, const std::vector<size_t>& accesses, const Waterfall& w) const {
        const ir::Block& block = p.blocks[b];
        std::vector<Value> own;    // what a pass makes for the lanes it serves
        std::vector<size_t> makers;  // the instructions that make it
        auto is_own = [&](Value v) { return std::find(own.begin(), own.end(), v) != own.end(); };
        auto is_exec = [](Reg r) { return r == S(gfx10::kExec) || r == S(gfx10::kExec + 1); };
        auto takes_own = [&](const Inst& in, uint32_t first, uint32_t count) {
            for (const auto& [r, v] : in.reads)
                if (!is_exec(r) && is_own(v) && !(r >= first && r < first + count)) return true;
            return false;
        };
        for (size_t i = 0; i + 1 < block.insts.size(); ++i) {
            const Inst& in = block.insts[i];
            const Fields& f = in.fields;
            const std::string_view name = in.name;
            bool makes = false;
            if (std::find(accesses.begin(), accesses.end(), i) != accesses.end()) {
                if (!names_level(name) || f.sampler.kind != VICIOUS_GFX10_OP_SCALAR ||
                    takes_own(in, S(f.sampler.a), f.sampler.b))
                    return false;
            } else if (name == "v_readfirstlane_b32") {
                if (in.writes.empty() ||
                    std::find(w.reads.begin(), w.reads.end(), in.writes[0].second) == w.reads.end())
                    return false;
                makes = true;
            } else if (std::find(w.compares.begin(), w.compares.end(), Site{b, i}) != w.compares.end()) {
                makes = true;
            } else if (ir::starts(name, "s_and_") || ir::starts(name, "s_andn2_") || ir::starts(name, "s_xor_")) {
                makes = true;
            } else if (ir::starts(name, "s_load_") || ir::starts(name, "s_buffer_load_")) {
                if (takes_own(in, 0, 0)) return false;
            } else if (!ir::starts(name, "s_waitcnt") && name != "s_nop" && name != "s_inst_prefetch") {
                return false;
            }
            if (!makes) continue;
            makers.push_back(i);
            for (const auto& [r, v] : in.writes) own.push_back(v);
        }
        // (the lanes left when the loop ends are none, however many passes it took)
        std::vector<Value> left;
        for (const Inst& in : block.insts)
            for (const auto& [r, v] : in.writes)
                if (is_own(v) && !is_exec(r)) left.push_back(v);
        const size_t made = left.size();
        auto is_left = [&](Value v, size_t from) {
            return std::find(left.begin() + ptrdiff_t(from), left.end(), v) != left.end();
        };
        // The joins it comes to; a join nobody reads is no use of it, nor is
        // the mask of the lanes still waiting, which the next pass takes on.
        for (bool more = true; more;) {
            more = false;
            for (const ir::Block& x : p.blocks)
                for (const auto& phi : x.phis)
                    if (!is_left(phi.value, 0) &&
                        std::any_of(phi.args.begin(), phi.args.end(), [&](Value v) { return is_left(v, 0); })) {
                        left.push_back(phi.value);
                        more = true;
                    }
        }
        for (size_t x = 0; x < p.blocks.size(); ++x)
            for (size_t i = 0; i < p.blocks[x].insts.size(); ++i) {
                if (x == b && std::find(makers.begin(), makers.end(), i) != makers.end()) continue;
                for (const auto& [r, v] : p.blocks[x].insts[i].reads)
                    if (is_left(v, x == b ? made : 0)) return false;
            }
        return true;
    }

    // ---- loads ---------------------------------------------------------------------

    // Consecutive dwords of one scalar load.
    std::optional<Source> loaded(const std::vector<Term>& words) const {
        if (words.empty() || words[0].constant) return std::nullopt;
        const Value v0 = words[0].x;
        const auto& load = defs[at_value(v0)];
        if (!load) return std::nullopt;
        const Inst& in = inst(*load);
        if (!ir::starts(in.name, "s_load_")) return std::nullopt;
        size_t first = SIZE_MAX;
        for (size_t i = 0; i < in.writes.size(); ++i)
            if (in.writes[i].second == v0) {
                first = i;
                break;
            }
        if (first == SIZE_MAX) return std::nullopt;
        for (size_t k = 0; k < words.size(); ++k) {
            if (first + k >= in.writes.size()) return std::nullopt;
            if (words[k] != Term::of_value(in.writes[first + k].second)) return std::nullopt;
        }
        Source s;
        s.kind = SourceKind::Loaded;
        s.load = *load;
        s.first = uint8_t(first);
        return s;
    }

    static bool same_address(const Address& a, const Address& b) {
        return a.param == b.param && a.offset == b.offset && a.dynamic == b.dynamic;
    }

    // A descriptor the code keeps per lane: every dword of `words` is the first
    // lane (v_readfirstlane_b32) of a VGPR that v_mov_b32 filled from SGPRs.
    // When every scalar those moves copy is the same dword of loads from one
    // constant address, the lanes agree and the descriptor is any of those
    // loads.
    //
    // shortcut: what else the VGPRs held is ignored, and a move is taken to
    // leave either its source or what a move before it wrote; a descriptor read
    // per lane from memory (global_load_*) refuses.
    std::optional<Source> lane_copies(const std::vector<Term>& words) const {
        std::vector<Site> loads;
        std::optional<size_t> first;
        for (size_t k = 0; k < words.size(); ++k) {
            const Term& w = words[k];
            if (w.constant) return std::nullopt;
            std::vector<Term> copies;
            const Value lane = first_lane(w.x);
            if (lane == kNone) return std::nullopt;
            if (!scalar_copies(lane, copies)) return std::nullopt;
            bool found = false;
            for (const Term& c : copies) {
                if (c.constant) continue;
                const auto& site = defs[at_value(c.x)];
                if (!site) continue;
                const Inst& load = inst(*site);
                if (!ir::starts(load.name, "s_load_")) continue;
                // Dword k of the operand is dword `first + k` of each load.
                size_t dword = SIZE_MAX;
                for (size_t i = 0; i < load.writes.size(); ++i)
                    if (load.writes[i].second == c.x) {
                        dword = i;
                        break;
                    }
                if (dword == SIZE_MAX) return std::nullopt;
                if (dword < k) return std::nullopt;
                const size_t f = dword - k;
                if (!first) first = f;
                if (*first != f) return std::nullopt;
                if (std::find(loads.begin(), loads.end(), *site) == loads.end()) loads.push_back(*site);
                found = true;
            }
            if (!found) return std::nullopt;
        }
        auto address = [&](Site site) -> std::optional<Address> {
            const Inst& in = inst(site);
            if (in.fields.form != VICIOUS_GFX10_F_SMEM) return std::nullopt;
            Res<Address> a = smem_address(in, ir::must(in.fields.base), in.fields.offset, ir::must(in.fields.soffset));
            if (!a.ok()) return std::nullopt;
            return a.value;
        };
        if (loads.empty()) return std::nullopt;
        const auto a = address(loads.front());
        if (!a) return std::nullopt;
        if (a->dynamic != kNone) return std::nullopt;
        for (Site l : loads) {
            auto x = address(l);
            if (!x || !same_address(*x, *a)) return std::nullopt;
        }
        // The handle is made where the descriptor is used, from the load's
        // operands: take a load whose base is the root parameter's own SGPR.
        std::sort(loads.begin(), loads.end());
        const Site* load = nullptr;
        for (const Site& l : loads)
            if (base_from_entry(l)) {
                load = &l;
                break;
            }
        if (!load) return std::nullopt;
        lane_copied.insert(lane_copied.end(), loads.begin(), loads.end());
        if (!first) return std::nullopt;
        Source s;
        s.kind = SourceKind::Loaded;
        s.load = *load;
        s.first = uint8_t(*first);
        return s;
    }

    // The scalars (as origins) that v_mov_b32 copies put in VGPR value `v`,
    // through joins, moves between VGPRs and per-lane selects; a move keeps
    // what it wrote over in the lanes it does not run. False if the VGPR may
    // hold something read per lane from memory.
    bool scalar_copies(Value start, std::vector<Term>& out) const {
        std::vector<Value> seen, work{start};
        while (!work.empty()) {
            const Value v = work.back();
            work.pop_back();
            if (std::find(seen.begin(), seen.end(), v) != seen.end()) continue;
            if (seen.size() == kMaxCopies) return false;
            seen.push_back(v);
            if (const auto& ph = phis[at_value(v)]) {
                const auto& args = p.blocks[ph->first].phis[ph->second].args;
                work.insert(work.end(), args.begin(), args.end());
                continue;
            }
            // An entry value, or a number some instruction computed.
            const Inst* in = def(v);
            if (!in) continue;
            if (ir::starts(in->name, "global_load_")) return false;
            if (in->fields.form != VICIOUS_GFX10_F_VALU) continue;
            const Fields& f = in->fields;
            size_t sources;
            if (in->name == "v_mov_b32")
                sources = 1;
            else if (in->name == "v_cndmask_b32")
                sources = 2;
            else
                continue;
            if (f.abs != 0 || f.neg != 0 || f.has_sdwa || f.dpp != VICIOUS_GFX10_DPP_NONE) continue;
            std::vector<Operand> src = ir::ops(f);
            for (size_t s = 0; s < std::min(sources, src.size()); ++s) {
                const Operand& op = src[s];
                if (op.kind == VICIOUS_GFX10_OP_VECTOR) {
                    Value x = in->read(ir::V(op.a));
                    if (x != kNone) work.push_back(x);
                } else if (op.kind == VICIOUS_GFX10_OP_SCALAR && op.a != gfx10::kNull) {
                    Value x = in->read(S(op.a));
                    if (x != kNone) out.push_back(origin(x));
                }
            }
            // Lanes outside EXEC keep the old value.
            if (f.dst.kind == VICIOUS_GFX10_OP_VECTOR) {
                Value x = in->read(ir::V(f.dst.a));
                if (x != kNone) work.push_back(x);
            }
        }
        return true;
    }

    // The load at `site` has a constant offset and takes its base from a root
    // parameter's SGPR through moves alone: a value that exists wherever the
    // descriptor is used.
    bool base_from_entry(Site site) const {
        const Inst& in = inst(site);
        if (in.fields.form != VICIOUS_GFX10_F_SMEM) return false;
        const Operand base = ir::must(in.fields.base);
        const Operand soffset = ir::must(in.fields.soffset);
        if (base.kind != VICIOUS_GFX10_OP_SCALAR) return false;
        if (soffset.kind != VICIOUS_GFX10_OP_SCALAR || soffset.a != gfx10::kNull) return false;
        Value v = in.read(S(base.a));
        if (v == kNone) return false;
        for (;;) {
            if (inputs[at_value(v)] >= 0) return true;
            const Inst* d = def(v);
            if (!d) return false;
            size_t k = SIZE_MAX;
            for (size_t i = 0; i < d->writes.size(); ++i)
                if (d->writes[i].second == v) {
                    k = i;
                    break;
                }
            if (k == SIZE_MAX) return false;
            std::optional<Moved> m = copy_source(*d, k);
            if (!m || m->constant) return false;
            v = m->x;
        }
    }

    // ---- spilled scalars -----------------------------------------------------------

    // For v_readlane_b32 of a constant lane: the SGPR spilled to that lane,
    // found by following the VGPR's v_writelane_b32 writes.
    std::optional<Moved> restored(const Inst& in) const {
        if (in.fields.form != VICIOUS_GFX10_F_VALU || in.name != "v_readlane_b32") return std::nullopt;
        std::vector<Operand> src = ir::ops(in.fields);
        if (src.size() != 2 || src[0].kind != VICIOUS_GFX10_OP_VECTOR) return std::nullopt;
        Value x = in.read(ir::V(src[0].a));
        if (x == kNone) return std::nullopt;
        auto lane = lane_of(src[1]);
        if (!lane) return std::nullopt;
        std::vector<Value> seen;
        std::optional<Moved> out;
        if (!spilled(x, *lane, seen, out)) return std::nullopt;
        return out;
    }

    // What lane `lane` of VGPR value `v` holds: no value for a phi in `seen`
    // (already being resolved); false if not a spilled SGPR.
    bool spilled(Value v, uint32_t lane, std::vector<Value>& seen, std::optional<Moved>& out) const {
        if (const auto& ph = phis[at_value(v)]) {
            if (std::find(seen.begin(), seen.end(), v) != seen.end()) {
                out.reset();
                return true;
            }
            seen.push_back(v);
            std::optional<Moved> found;
            for (Value a : p.blocks[ph->first].phis[ph->second].args) {
                std::optional<Moved> m;
                if (!spilled(a, lane, seen, m)) return false;
                if (m) {
                    if (found && !(*found == *m)) return false;
                    found = m;
                }
            }
            out = found;
            return true;
        }
        const Inst* in = def(v);
        if (!in || in->fields.form != VICIOUS_GFX10_F_VALU) return false;
        const Fields& w = in->fields;
        std::vector<Operand> src = ir::ops(w);
        if (w.dst.kind != VICIOUS_GFX10_OP_VECTOR || src.size() != 2) return false;
        const Operand value = src[0], at_lane = src[1];
        if (in->name != "v_writelane_b32") return false;
        auto l = lane_of(at_lane);
        if (!l) return false;
        if (*l != lane) {
            Value x = in->read(ir::V(w.dst.a));
            if (x == kNone) return false;
            return spilled(x, lane, seen, out);
        }
        if (value.kind == VICIOUS_GFX10_OP_SCALAR && value.a != gfx10::kNull) {
            Value x = in->read(S(value.a));
            if (x == kNone) return false;
            out = Moved{false, x};
            return true;
        }
        if (value.kind == VICIOUS_GFX10_OP_LITERAL) {
            out = Moved{true, value.value};
            return true;
        }
        if (value.kind == VICIOUS_GFX10_OP_CONST) {
            auto c = inline_constant(value.a);
            if (!c) return false;
            out = Moved{true, *c};
            return true;
        }
        return false;
    }
};

}  // namespace

bool track(const ir::Program& p, const std::vector<RootParam>& layout, Stage stage, const Lanes* lanes,
           Resources& out, ir::Error& error) {
    Tracer t(p, layout, stage, lanes);
    if (!t.init(error)) return false;
    out = Resources{};
    for (const auto& [reg, v] : p.inputs)
        if (auto pd = t.param_of(reg)) out.params.emplace_back(v, pd->first, pd->second);
    // Group accesses in the same loop so a shared mask can select several
    // descriptors together.
    std::map<size_t, std::pair<std::vector<size_t>, std::vector<Value>>> first_lane_at;
    // As that, for the samplers the code keeps per lane that are the same in every lane.
    std::map<size_t, std::pair<std::vector<size_t>, std::vector<Value>>> copied_samplers;
    // The console compiler's waterfall reads the first lane's table offset and
    // loads that entry: accesses, offset reads and loads by block.
    struct Offsets {
        std::vector<size_t> accesses;
        std::vector<Value> reads;
        std::vector<Site> loads;
    };
    std::map<size_t, Offsets> offset_at;
    for (size_t b = 0; b < p.blocks.size(); ++b) {
        t.at = b;
        const auto& block = p.blocks[b];
        for (size_t i = 0; i < block.insts.size(); ++i) {
            const Inst& in = block.insts[i];
            const Site site{b, i};
            auto fail = [&](const char* what) {
                error = ir::unsupported(in.machine.offset, what);
                return false;
            };
            std::vector<Value> first_lane, copied;
            std::vector<std::pair<Value, Site>> offset;
            auto descriptor = [&](const Operand& op, Role role) -> const char* {
                Res<Source> source = t.descriptor(in, op, site);
                if (!source.ok()) return source.why;
                // A descriptor the code keeps per lane is the same in every
                // lane: its loop needs no proof, and a sampler's may go (below).
                if (const bool kept = t.kept_per_lane(in, op); !kept || role == Role::Sampler)
                    if (auto words = t.first_lane_words(in, op)) {
                        auto& to = kept ? copied : first_lane;
                        to.insert(to.end(), words->begin(), words->end());
                    }
                if (source.value.kind == SourceKind::Loaded) {
                    const Site load = source.value.load;
                    bool scalar = false;
                    for (const auto& s : out.scalar) scalar |= s.first == load;
                    if (scalar) {
                        Value v = t.first_lane_offset(load);
                        if (v != kNone) offset.push_back({v, load});
                    }
                }
                out.descriptors.push_back(Descriptor{site, role, std::move(source.value)});
                return nullptr;
            };
            const Fields& f = in.fields;
            const char* why = nullptr;
            switch (f.form) {
                case VICIOUS_GFX10_F_IMAGE:
                    if (ir::starts(in.name, "image_bvh")) {
                        // The ray and node test names no texture. A descriptor
                        // whose flag dwords the code sets as numbers and whose
                        // type is a ray-tracing structure is a range of title
                        // memory, and the node's address is among the operands;
                        // any other descriptor must be a resource of the host.
                        auto word = [&](uint8_t k) -> std::optional<Term> {
                            if (f.rsrc.kind != VICIOUS_GFX10_OP_SCALAR || k >= f.rsrc.b) return std::nullopt;
                            Value v = in.read(S(uint8_t(f.rsrc.a + k)));
                            if (v == kNone) return std::nullopt;
                            return t.origin(v);
                        };
                        auto w1 = word(1), w3 = word(3);
                        if (w1 && w3 && w1->constant && w3->constant && (w3->x >> 28) == kBvhDescriptorType) {
                            out.bvh.push_back({site, BvhNodes{true, w1->x, w3->x}});
                        } else {
                            why = descriptor(f.rsrc, Role::Resource);
                            if (why) return fail(why);
                            out.bvh.push_back({site, BvhNodes{}});
                        }
                    } else {
                        why = descriptor(f.rsrc, Role::Resource);
                        if (why) return fail(why);
                        if (ir::present(f.sampler)) {
                            why = descriptor(f.sampler, Role::Sampler);
                            if (why) return fail(why);
                        }
                    }
                    break;
                case VICIOUS_GFX10_F_BUFFER:
                    // Cache invalidations name a buffer's address space but do
                    // not read its descriptor; the host has no cache to drop.
                    if (!ir::ends(in.name, "_inv")) {
                        why = descriptor(f.rsrc, Role::Resource);
                        if (why) return fail(why);
                    }
                    break;
                case VICIOUS_GFX10_F_SMEM:
                    if (ir::starts(in.name, "s_buffer_")) {
                        why = descriptor(ir::must(f.base), Role::Resource);
                        if (why) return fail(why);
                    } else if (ir::has(in.name, "_load_") || ir::has(in.name, "_store_")) {
                        Res<Address> a = t.smem_address(in, ir::must(f.base), f.offset, ir::must(f.soffset));
                        if (!a.ok()) a = t.by_address(a.why);
                        if (!a.ok()) return fail(a.why);
                        out.scalar.push_back({site, a.value});
                    }
                    break;
                case VICIOUS_GFX10_F_FLAT:
                    if (ir::starts(in.name, "global_")) {
                        Res<Address> a = t.flat_address(in, f.addr, f.saddr, int16_t(f.offset));
                        if (!a.ok()) a = t.by_address(a.why);
                        if (!a.ok()) return fail(a.why);
                        out.scalar.push_back({site, a.value});
                    }
                    break;
                default:
                    break;
            }
            if (!first_lane.empty()) {
                auto& [accesses, reads] = first_lane_at[b];
                accesses.push_back(i);
                reads.insert(reads.end(), first_lane.begin(), first_lane.end());
            }
            if (!copied.empty()) {
                auto& [accesses, reads] = copied_samplers[b];
                accesses.push_back(i);
                reads.insert(reads.end(), copied.begin(), copied.end());
            }
            if (!offset.empty()) {
                Offsets& o = offset_at[b];
                o.accesses.push_back(i);
                for (const auto& [v, load] : offset) {
                    o.reads.push_back(v);
                    o.loads.push_back(load);
                }
            }
        }
    }
    // What follows traces no access of one block.
    t.at.reset();
    // The proof needs the per-lane form. Without it nothing is emitted, and its
    // failure is the one to report, so the reads stay unproven here.
    if (!lanes) return true;
    auto unique = [](std::vector<Value>& v) {
        std::sort(v.begin(), v.end());
        v.erase(std::unique(v.begin(), v.end()), v.end());
    };
    for (auto& [block, group] : first_lane_at) {
        auto& [accesses, reads] = group;
        unique(reads);
        Res<Waterfall> proof = t.waterfall(block, accesses, reads);
        if (!proof.ok()) {
            error = ir::unsupported(t.inst({block, accesses[0]}).machine.offset, proof.why);
            return false;
        }
        auto& w = out.waterfall;
        w.compares.insert(w.compares.end(), proof.value.compares.begin(), proof.value.compares.end());
        w.reads.insert(w.reads.end(), proof.value.reads.begin(), proof.value.reads.end());
    }
    // Unproven, an offset read stays the first lane's (one uniform entry),
    // which is what the hardware reads outside a waterfall loop.
    for (auto& [block, o] : offset_at) {
        unique(o.reads);
        Res<Waterfall> proof = t.waterfall(block, o.accesses, o.reads);
        if (proof.ok()) {
            auto& w = out.waterfall;
            w.compares.insert(w.compares.end(), proof.value.compares.begin(), proof.value.compares.end());
            w.reads.insert(w.reads.end(), proof.value.reads.begin(), proof.value.reads.end());
            w.loads.insert(w.loads.end(), o.loads.begin(), o.loads.end());
        }
    }
    // A loop round nothing but such samplers is taken as one pass of all lanes; one that is not
    // shown to be that stays a loop.
    for (auto& [block, group] : copied_samplers) {
        if (first_lane_at.contains(block) || offset_at.contains(block)) continue;
        auto& [accesses, reads] = group;
        unique(reads);
        const Res<Waterfall> proof = t.waterfall(block, accesses, reads);
        if (!proof.ok() || !t.only_samplers(block, accesses, proof.value)) continue;
        auto& w = out.waterfall;
        w.compares.insert(w.compares.end(), proof.value.compares.begin(), proof.value.compares.end());
        w.reads.insert(w.reads.end(), proof.value.reads.begin(), proof.value.reads.end());
    }
    out.lane_copied = std::move(t.lane_copied);
    std::sort(out.lane_copied.begin(), out.lane_copied.end());
    out.lane_copied.erase(std::unique(out.lane_copied.begin(), out.lane_copied.end()), out.lane_copied.end());
    for (const Descriptor& d : out.descriptors)
        if (auto v = t.root_indexed_view(d, out.scalar)) out.root_indexed_views.push_back(*v);
    return true;
}

std::optional<uint32_t> inline_constant(uint8_t code) {
    if (code >= 128 && code <= 192) return uint32_t(code) - 128;
    if (code >= 193 && code <= 208) return uint32_t(192 - int32_t(code));
    switch (code) {
        case 240: return 0x3F000000u;  // 0.5
        case 241: return 0xBF000000u;  // -0.5
        case 242: return 0x3F800000u;  // 1.0
        case 243: return 0xBF800000u;  // -1.0
        case 244: return 0x40000000u;  // 2.0
        case 245: return 0xC0000000u;  // -2.0
        case 246: return 0x40800000u;  // 4.0
        case 247: return 0xC0800000u;  // -4.0
        case 248: return 0x3E22F983u;  // 1/(2*pi)
        default: return std::nullopt;
    }
}

}  // namespace vicious::shader::resource

// (Light under water is kept in baskets, row by row. Each eight by eight hunters come with light for one basket: the one
// their place falls in. Old cave had as many baskets as hunter groups, so each got one. Here lake can be larger or smaller:
// then two groups fill same basket and next one stays with old light from days ago, or nobody comes. So each group now
// fills all baskets from its first edge up to its last one, last not counted; next group's first edge is same sum, so none
// is left and none is filled twice.)
#include <bit>

#include "shader/emit/lower.h"

namespace vicious::shader::emit {

using ir::Operand;

namespace {

// Who made `v`, none if it came in through the door.
const ir::Inst* maker(const ir::Program& p, Value v) {
    for (const auto& block : p.blocks)
        for (const auto& in : block.insts)
            for (const auto& w : in.writes)
                if (w.second == v) return &in;
    return nullptr;
}

// How many baskets this way: number behind `at`, a whole one cut from (how many) times (place).
std::optional<Value> baskets_of(const ir::Program& p, Value at) {
    const ir::Inst* whole = maker(p, at);
    if (!whole || whole->name != "v_cvt_u32_f32" || whole->fields.list_len < 1) return std::nullopt;
    const Operand& from = whole->fields.list[0];
    if (!is_vector(from)) return std::nullopt;
    const auto v = read_of(*whole, ir::V(from.a));
    const ir::Inst* times = v ? maker(p, *v) : nullptr;
    if (!times || (times->name != "v_mul_f32" && times->name != "v_mul_legacy_f32")) return std::nullopt;
    for (uint32_t k = 0; k < times->fields.list_len; ++k) {
        const Operand& o = times->fields.list[k];
        if (is_scalar(o) && o.a != NULL_)
            if (const auto many = read_of(*times, ir::S(o.a))) return many;
    }
    return std::nullopt;
}

// How much of lake one eye covers, across and down: two pebbles at 0x28, picked up before any fork.
std::optional<std::array<Value, 2>> eye_of(const ir::Program& p) {
    if (p.blocks.empty()) return std::nullopt;
    for (const auto& in : p.blocks[0].insts) {
        const auto& f = in.fields;
        if (in.name != "s_buffer_load_dwordx2" || f.offset != 0x28 || !is_scalar(f.data)) continue;
        if (ir::present(f.soffset) && !(is_scalar(f.soffset) && f.soffset.a == NULL_)) continue;
        const Value across = in.write(ir::S(f.data.a)), down = in.write(ir::S(uint8_t(f.data.a + 1)));
        if (across != ir::kNone && down != ir::kNone) return std::array{across, down};
    }
    return std::nullopt;
}

}  // namespace

std::optional<Lower::Baskets> Lower::own_baskets(std::optional<Value> across, std::optional<Value> down) {
    if (!across || !down) return std::nullopt;
    const auto eye = eye_of(x.p);
    const std::array many{baskets_of(x.p, *across), baskets_of(x.p, *down)};
    // (Water told in words nobody here knows: it stays as it was told.)
    if (!eye || !many[0] || !many[1]) return std::nullopt;
    const Ty f32t = s.t.f32, i32t = s.t.i32;
    Baskets own;
    for (uint8_t way = 0; way < 2; ++way) {
        const V group = compute_id("groupId.i32", 94, way).v;
        const V one_eye = float_of((*eye)[way]), count = float_of(*many[way]);
        const size_t c = cur;
        const V eight = s.m.f32(std::bit_cast<uint32_t>(8.0f)), half = s.m.f32(std::bit_cast<uint32_t>(0.5f));
        const V ground = s.m.bin(c, Bin::Mul, one_eye, eight);
        for (size_t end = 0; end < 2; ++end) {
            const V who = end == 0 ? group : s.m.bin(c, Bin::Add, group, s.m.i32(1));
            const V steps = s.m.cast(c, Cast::UiToFp, who, f32t);
            V edge = s.m.bin(c, Bin::Mul, steps, ground);
            edge = s.op(c, "unary.f32", Attr::ReadNone, f32t, 7, {edge});   // not below 0, not past 1
            edge = s.m.bin(c, Bin::Mul, edge, count);
            edge = s.m.bin(c, Bin::Add, edge, half);
            edge = s.op(c, "unary.f32", Attr::ReadNone, f32t, 27, {edge});  // whole one below
            own[way][end] = s.m.cast(c, Cast::FpToUi, edge, i32t);
        }
    }
    return own;
}

BasketRound begin_baskets(Shader& s, size_t c, const std::array<std::array<V, 2>, 2>& own) {
    BasketRound r;
    const V across = s.m.cmp(c, pred::IULT, own[0][0], own[0][1]);
    const V down = s.m.cmp(c, pred::IULT, own[1][0], own[1][1]);
    const V any = s.m.bin(c, Bin::And, across, down);
    r.from = c, r.own = own;
    r.rows = s.m.new_block(), r.inside = s.m.new_block(), r.after = s.m.new_block();
    s.m.terminate(c, Term::cond_br(any, r.rows, r.after));
    r.y = s.m.phi(r.rows, s.t.i32);
    s.m.terminate(r.rows, Term::br(r.inside));
    r.x = s.m.phi(r.inside, s.t.i32);
    return r;
}

size_t end_baskets(Shader& s, const BasketRound& r) {
    const size_t row_end = s.m.new_block();
    const auto step = [&](size_t at, V place, V end, size_t again, size_t out) {
        const V next = s.m.bin(at, Bin::Add, place, s.m.i32(1));
        s.m.terminate(at, Term::cond_br(s.m.cmp(at, pred::IULT, next, end), again, out));
        return next;
    };
    const V next_x = step(r.inside, r.x, r.own[0][1], r.inside, row_end);
    const V next_y = step(row_end, r.y, r.own[1][1], r.rows, r.after);
    s.m.set_phi(r.x, {{r.own[0][0], r.rows}, {next_x, r.inside}});
    s.m.set_phi(r.y, {{r.own[1][0], r.from}, {next_y, row_end}});
    return r.after;
}

}  // namespace vicious::shader::emit

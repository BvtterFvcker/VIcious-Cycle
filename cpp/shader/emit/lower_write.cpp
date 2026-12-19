// The lowering's writes, spans skipped by waves with no lane left, branches
// left out settling, and guarded blocks (see lower.h).
#include <algorithm>
#include <bit>

#include "shader/emit/lower.h"

namespace vicious::shader::emit {

using ir::Operand;

void Lower::open_span(V live) {
    if (span) return;
    const size_t then = s.m.new_block();
    const size_t join = s.m.new_block();
    s.m.terminate(cur, Term::cond_br(live, then, join));
    span = Span{cur, join, {}};
    cur = then;
}

void Lower::close_span() {
    if (!span) return;
    Span sp = std::move(*span);
    span.reset();
    const size_t tl = cur;
    s.m.terminate(tl, Term::br(sp.join));
    cur = sp.join;
    for (const auto& [v, other] : sp.written) {
        const auto it = vals.find(v);
        if (it == vals.end() || it->second.kind == Val::Missing) continue;
        const V inside = it->second.v;
        const Ty ty = s.m.type_of(inside);
        const V phi = s.m.phi(sp.join, ty);
        s.m.set_phi(phi, {{inside, tl}, {other, sp.head}});
        vals[v] = it->second.kind == Val::Bit ? Val::bit(phi) : Val::i32(phi);
        floats.erase(v);
    }
}

void Lower::spanned(const ir::Inst& inst, V live, const std::function<void()>& lower_) {
    open_span(live);
    std::vector<std::tuple<Value, Reg, std::optional<V>>> others;
    for (const auto& [reg, now] : inst.writes) {
        std::optional<Value> old;
        if (is_v(reg)) old = read_of(inst, reg);
        std::optional<V> keep;
        if (old) {
            for (const auto& w : span->written)
                if (w.first == *old) {
                    keep = w.second;
                    break;
                }
            if (!keep)
                if (const auto it = vals.find(*old); it != vals.end() && it->second.kind == Val::I32) keep = it->second.v;
        }
        others.emplace_back(now, reg, keep);
    }
    const size_t before = meets.size();
    std::optional<Why> r;
    try {
        lower_();
    } catch (const Refused& e) {
        r = e.why;
    }
    if (meets.size() != before) throw Refused{"a meeting inside a load that a wave with no lane left skips"};
    for (const auto& [now, reg, keep] : others) {
        const auto it = vals.find(now);
        if (it == vals.end() || it->second.kind == Val::Missing) continue;
        V other;
        if (it->second.kind == Val::Bit) other = s.m.bool_(false);
        else other = keep ? *keep : s.m.i32(0);
        if (span) span->written.emplace_back(now, other);
    }
    if (r) throw Refused{*r};
}

void Lower::settle_left() {
    if (left.empty()) return;
    const Program& p = x.p;
    auto offset = [&](size_t b) {
        return p.blocks[b].insts.empty() ? p.blocks[b].offset : p.blocks[b].insts.back().machine.offset;
    };
    for (const auto& site : left) {
        bool woken = false;
        for (const auto& [xb, i] : x.st.revived) {
            if (!site.region[xb]) continue;
            bool in_section = false;
            if (const auto sb = sections.find(xb); sb != sections.end())
                for (const auto& [start, sec] : sb->second) in_section |= i >= start && i < sec.end;
            if (!in_section) woken = true;
        }
        if (woken || std::find(x.st.leaks.begin(), x.st.leaks.end(), site.block) != x.st.leaks.end())
            throw unsupported(offset(site.block), "a branch left out whose region wakes lanes it had masked");
    }
    std::vector<size_t> more;
    while (true) {
        const size_t before = more.size();
        for (size_t k = 0; k < left.size(); ++k) {
            const auto& site = left[k];
            if (!gone_.contains(k) || ask.contains(site.block) ||
                std::find(more.begin(), more.end(), site.block) != more.end())
                continue;
            bool hits = false;
            for (size_t m : meets) hits |= site.region[m];
            for (size_t m : more) hits |= site.region[m];
            if (hits) more.push_back(site.block);
        }
        if (more.size() == before) break;
    }
    std::vector<size_t> held;
    for (size_t k = 0; k < left.size(); ++k)
        if (gone_.contains(k) && alone(k) && !steady(k, more)) held.push_back(left[k].block);
    if (!more.empty() || !held.empty()) throw Stop::ask(more, held, {});
    const uint32_t group = s.threads ? (*s.threads)[0] * (*s.threads)[1] * (*s.threads)[2] : 0;
    std::vector<size_t> own;
    for (size_t k = 0; k < left.size(); ++k) {
        const size_t site = left[k].block;
        if (group > 64 && group % 64 == 0 && gone_.contains(k) && ask.contains(site) && !wavewise.contains(site) &&
            steady(k, {}))
            own.push_back(site);
    }
    if (!own.empty()) throw Stop::ask({}, {}, own);
}

bool Lower::alone(size_t k) const { return !console_lanes && !together.contains(left[k].block); }

bool Lower::steady(size_t k, const std::vector<size_t>& more) const {
    const Program& p = x.p;
    const size_t n = p.blocks.size();
    const auto& site = left[k];
    const auto& ex = p.blocks[site.block].exit;
    if (ex.kind != ir::ExitKind::Jump) return false;
    const size_t first = ex.a;
    std::vector<size_t> ms;
    for (size_t m : meets)
        if (site.region[m]) ms.push_back(m);
    for (size_t m : more)
        if (site.region[m]) ms.push_back(m);
    for (size_t m : ms) {
        std::vector<bool> seen(n, false);
        std::vector<size_t> stack;
        for (size_t t : p.blocks[m].exit.successors()) stack.push_back(t);
        while (!stack.empty()) {
            const size_t xb = stack.back();
            stack.pop_back();
            if (xb == m) return false;
            if (seen[xb] || !site.region[xb]) continue;
            seen[xb] = true;
            for (size_t t : p.blocks[xb].exit.successors()) stack.push_back(t);
        }
        seen.assign(n, false);
        stack = {first};
        while (!stack.empty()) {
            const size_t xb = stack.back();
            stack.pop_back();
            if (xb == m || seen[xb]) continue;
            if (!site.region[xb] || p.blocks[xb].exit.successors().size() == 0) return false;
            seen[xb] = true;
            for (size_t t : p.blocks[xb].exit.successors()) stack.push_back(t);
        }
    }
    return true;
}

void Lower::set(std::optional<Value> v, Val val) {
    if (v) vals[*v] = val;
}

void Lower::write(const ir::Inst& inst, Reg reg, V xv, std::optional<V> g) {
    if (const auto d = sdwa_dst(inst); d && is_v(reg)) xv = place_bits(inst, reg, xv, d->first, d->second);
    write_placed(inst, reg, xv, g);
}

void Lower::write_placed(const ir::Inst& inst, Reg reg, V xv, std::optional<V> g) {
    const auto now = write_of(inst, reg);
    if (!now) return;
    const bool fr = std::exchange(free_on, false);
    if (fr && is_v(reg)) free_[*now] = xv;
    if (g && is_v(reg)) {
        const V old = kept(inst, reg, false);
        xv = s.m.select(cur, *g, xv, old);
    }
    free_on = fr;
    vals[*now] = Val::i32(xv);
}

V Lower::kept(const ir::Inst& inst, Reg reg, bool is_float) {
    const auto o = read_of(inst, reg);
    const bool was_read = o && read_phis.contains(*o);
    std::optional<V> old;
    if (o) {
        try {
            old = is_float ? float_of(*o) : i32_of(*o);
        } catch (const Refused&) {
        }
    }
    if (!old) old = is_float ? s.m.f32(0) : s.m.i32(0);
    if (o && !was_read) read_phis.erase(*o);
    return *old;
}

std::optional<std::pair<uint8_t, uint8_t>> Lower::sdwa_dst(const ir::Inst& inst) {
    const auto& f = inst.fields;
    if (f.form != VICIOUS_GFX10_F_VALU || !f.has_sdwa || f.dst_sel >= 6) return std::nullopt;
    return std::pair{f.dst_sel, f.dst_unused};
}

V Lower::place_bits(const ir::Inst& inst, Reg reg, V xv, uint8_t sel, uint8_t unused) {
    const size_t c = cur;
    const uint32_t width = sel < 4 ? 8 : 16;
    const uint32_t at = sel < 4 ? 8u * sel : 16u * (sel - 4);
    const V left_ = s.m.i32(32 - width);
    const V t = s.m.bin(c, Bin::Shl, xv, left_);
    const V right = s.m.i32(32 - width - at);
    if (unused == 1) return s.m.bin(c, Bin::AShr, t, right);
    const V field = s.m.bin(c, Bin::LShr, t, right);
    if (unused != 2) return field;
    std::optional<V> old;
    if (const auto o = read_of(inst, reg)) {
        try {
            old = i32_of(*o);
        } catch (const Refused&) {
        }
    }
    if (!old) old = s.m.i32(0);
    const V keep = s.m.i32(~(uint32_t((uint64_t(1) << width) - 1) << at));
    const V o2 = s.m.bin(c, Bin::And, *old, keep);
    return s.m.bin(c, Bin::Or, o2, field);
}

void Lower::write_f(const ir::Inst& inst, V f, std::optional<V> g) {
    const auto& v = inst.fields;
    if (v.omod != 0) {
        static constexpr float FACTOR[] = {1.0f, 2.0f, 4.0f, 0.5f};
        const V c = s.m.f32(std::bit_cast<uint32_t>(FACTOR[v.omod & 3]));
        f = s.m.bin(cur, Bin::Mul, f, c);
    }
    if (v.clamp) f = unary(7, f);
    if (!is_vector(v.dst)) throw Refused{"a float result outside a VGPR"};
    const Reg reg = ir::V(v.dst.a);
    const auto now = write_of(inst, reg);
    const auto d = sdwa_dst(inst);
    if (!g && !d && now) {
        const V xv = as_int(f);
        write(inst, reg, xv, std::nullopt);
        floats[*now] = f;
    } else if (g && !d && now) {
        const bool fr = std::exchange(free_on, false);
        if (fr) free_[*now] = as_int(f);
        const V old = kept(inst, reg, true);
        const V picked = s.m.select(cur, *g, f, old);
        const V xv = as_int(picked);
        free_on = fr;
        vals[*now] = Val::i32(xv);
        floats[*now] = picked;
    } else {
        const V xv = as_int(f);
        write(inst, reg, xv, g);
    }
}

void Lower::write_i(const ir::Inst& inst, V xv, std::optional<V> g) {
    const auto& v = inst.fields;
    if (v.clamp || v.omod != 0) throw Refused{"integer output modifiers"};
    if (is_vector(v.dst)) write(inst, ir::V(v.dst.a), xv, g);
    else if (is_scalar(v.dst)) write(inst, ir::S(v.dst.a), xv, std::nullopt);
    else throw Refused{"a result without a register"};
}

std::optional<std::pair<size_t, size_t>> Lower::begin_guarded(std::optional<V> g) {
    if (!g) return std::nullopt;
    const size_t then = s.m.new_block();
    const size_t join = s.m.new_block();
    s.m.terminate(cur, Term::cond_br(*g, then, join));
    const size_t head = cur;
    cur = then;
    return std::pair{head, join};
}

std::vector<V> Lower::end_guarded(std::optional<std::pair<size_t, size_t>> at,
                                  const std::vector<std::pair<V, V>>& values) {
    std::vector<V> out;
    if (!at) {
        for (const auto& v : values) out.push_back(v.first);
        return out;
    }
    const auto [head, join] = *at;
    const size_t then = cur;
    s.m.terminate(then, Term::br(join));
    cur = join;
    for (const auto& [inside, outside] : values) {
        const Ty ty = s.m.type_of(inside);
        const V phi = s.m.phi(join, ty);
        s.m.set_phi(phi, {{inside, then}, {outside, head}});
        out.push_back(phi);
    }
    return out;
}

void Lower::cross_lane(bool quad) {
    if (s.mesh) throw Refused{"a cross-lane operation in a mesh shader"};
    if (!s.threads && !(quad && s.pixel)) throw Refused{"a cross-lane operation outside compute"};
    s.flags |= flags::WAVE_OPS;
}

}  // namespace vicious::shader::emit

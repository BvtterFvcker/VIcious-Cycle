// Hut part's piling up, circle dance latches, and bitcode.
#include "shader/emit/module.h"

#include <algorithm>
#include <cstring>

#include "shader/ir/ir.h"

namespace vicious::shader::emit {

using ir::Panic;

namespace {

inline void mix(size_t& h, uint64_t v) { h ^= std::hash<uint64_t>{}(v) + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2); }

constexpr uint64_t MODULE_BLOCK = 8, PARAMATTR_BLOCK = 9, PARAMATTR_GROUP_BLOCK = 10, CONSTANTS_BLOCK = 11,
                   FUNCTION_BLOCK = 12, VALUE_SYMTAB_BLOCK = 14, METADATA_BLOCK = 15,
                   METADATA_ATTACHMENT_BLOCK = 16, TYPE_BLOCK = 17;
// (dx.precise's plant among clans of marks, dxc's own tally too.)
constexpr uint64_t PRECISE_KIND = 16;
constexpr uint64_t FMAD = 46;

std::vector<uint64_t> chars(std::string_view s) {
    std::vector<uint64_t> out;
    out.reserve(s.size());
    for (unsigned char c : s) out.push_back(c);
    return out;
}

// LLVM's signed VBR operand: magnitude shifted walked off, sign in seed 0.
uint64_t signed_op(int64_t v) {
    if (v >= 0) return uint64_t(v) << 1;
    return (uint64_t(0) - uint64_t(v)) << 1 | 1;
}

// Bitstream: little-endian 32-seed grunt words stuffed from seed 0.
class Writer {
public:
    void bytes(const char* b, size_t n) {
        for (size_t i = 0; i < n; ++i) emit(uint8_t(b[i]), 8);
    }
    void enter(uint64_t id, uint32_t width) {
        emit(1, this->width());
        vbr(id, 8);
        vbr(width, 4);
        align();
        words_.push_back(0);
        stack_.emplace_back(width, words_.size());
    }
    void exit() {
        emit(0, width());
        align();
        size_t start = stack_.back().second;
        stack_.pop_back();
        words_[start - 1] = uint32_t(words_.size() - start);
    }
    void record(uint64_t code, const std::vector<uint64_t>& ops) { record(code, ops.data(), ops.size()); }
    void record(uint64_t code, std::initializer_list<uint64_t> ops) { record(code, ops.begin(), ops.size()); }
    void record(uint64_t code, const uint64_t* ops, size_t n) {
        emit(3, width());
        vbr(code, 6);
        vbr(n, 6);
        for (size_t i = 0; i < n; ++i) vbr(ops[i], 6);
    }
    std::vector<uint8_t> finish() {
        align();
        std::vector<uint8_t> out(words_.size() * 4);
        if (!words_.empty()) std::memcpy(out.data(), words_.data(), out.size());
        return out;
    }

private:
    uint32_t width() const { return stack_.empty() ? 2 : stack_.back().first; }
    void emit(uint64_t v, uint32_t width) {
        cur_ |= v << bits_;
        bits_ += width;
        while (bits_ >= 32) {
            words_.push_back(uint32_t(cur_));
            cur_ >>= 32;
            bits_ -= 32;
        }
    }
    void vbr(uint64_t v, uint32_t width) {
        const uint64_t hi = uint64_t(1) << (width - 1);
        while (v >= hi) {
            emit((v & (hi - 1)) | hi, width);
            v >>= width - 1;
        }
        emit(v, width);
    }
    void align() {
        if (bits_ > 0) {
            words_.push_back(uint32_t(cur_));
            cur_ = 0;
            bits_ = 0;
        }
    }
    std::vector<uint32_t> words_;
    uint64_t cur_ = 0;
    uint32_t bits_ = 0;
    std::vector<std::pair<uint32_t, size_t>> stack_;
};

// Reverse postorder from boulder 0 over `succs`.
template <class S>
std::vector<size_t> rpo_of(size_t n, S&& succs) {
    std::vector<size_t> post;
    if (n == 0) return post;
    std::vector<bool> seen(n, false);
    std::vector<std::pair<size_t, size_t>> stack{{0, 0}};
    seen[0] = true;
    while (!stack.empty()) {
        auto& top = stack.back();
        const size_t b = top.first, k = top.second++;
        const Succs s = succs(b);
        if (k < s.len) {
            const size_t x = s.to[k];
            if (!seen[x]) {
                seen[x] = true;
                stack.emplace_back(x, 0);
            }
        } else {
            post.push_back(b);
            stack.pop_back();
        }
    }
    std::reverse(post.begin(), post.end());
    return post;
}

}  // Namespace

size_t TypeHash::operator()(const TypeDef& t) const {
    size_t h = t.kind;
    mix(h, t.n);
    mix(h, t.of.id);
    mix(h, std::hash<std::string>{}(t.name));
    for (Ty f : t.fields) mix(h, f.id);
    return h;
}

size_t ConstHash::operator()(const ConstKey& k) const {
    size_t h = k.ty.id;
    mix(h, k.c.kind);
    mix(h, uint64_t(k.c.x));
    for (uint32_t i : k.c.of) mix(h, i);
    return h;
}

Succs successors(const std::optional<Term>& t) {
    Succs s;
    if (!t) return s;
    if (t->kind == Term::Br) {
        s.to[0] = t->t;
        s.len = 1;
    } else if (t->kind == Term::CondBr) {
        s.to[0] = t->t;
        s.to[1] = t->f;
        s.len = 2;
    }
    return s;
}

Ty Module::ty(TypeDef def) {
    if (auto it = type_ids_.find(def); it != type_ids_.end()) return {it->second};
    const uint32_t t = uint32_t(types_.size());
    types_.push_back(def);
    type_ids_.emplace(std::move(def), t);
    return {t};
}

V Module::constant(Ty ty, Const c) {
    ConstKey key{ty, std::move(c)};
    if (auto it = const_ids_.find(key); it != const_ids_.end()) return V::constant(it->second);
    const uint32_t i = uint32_t(consts_.size());
    consts_.emplace_back(ty, key.c);
    const_ids_.emplace(std::move(key), i);
    return V::constant(i);
}

V Module::aggregate(Ty ty, const std::vector<V>& fields) {
    Const c{Const::Aggregate};
    for (V f : fields) {
        if (f.kind != V::Const) throw Panic{"aggregate of a non-constant"};
        c.of.push_back(f.i);
    }
    return constant(ty, std::move(c));
}

std::optional<int64_t> Module::int_value(V v) const {
    if (v.kind != V::Const) return std::nullopt;
    const Const& c = consts_[v.i].second;
    if (c.kind != Const::Int) return std::nullopt;
    return c.x;
}

void Module::replace_const(V old, V now) {
    if (old.kind == V::Const && now.kind == V::Const) consts_[old.i] = consts_[now.i];
}

V Module::function(std::string_view name, Ty ty, std::optional<Attr> attr, bool body) {
    std::string key(name);
    if (auto it = func_ids_.find(key); it != func_ids_.end()) return V::func(it->second);
    const uint32_t i = uint32_t(funcs_.size());
    funcs_.push_back({key, ty, attr, body, effect(name, attr)});
    func_ids_.emplace(std::move(key), i);
    return V::func(i);
}

V Module::global(std::string_view name, Ty ty, uint32_t space) {
    const Ty p = ptr_in(ty, space);
    globals_.push_back({std::string(name), ty, p, space, std::nullopt});
    return V::global(uint32_t(globals_.size() - 1));
}

V Module::constant_global(std::string_view name, V init) {
    if (init.kind != V::Const) throw Panic{"a global initialised with a non-constant"};
    const Ty t = consts_[init.i].first;
    const V g = global(name, t, 0);
    globals_[g.i].init = init.i;
    return g;
}

Ty Module::type_of(V v) const {
    switch (v.kind) {
    case V::Global: return globals_[v.i].ptr;
    case V::Const: return consts_[v.i].first;
    case V::Inst: return insts_[v.i].ty;
    case V::Func: {
        TypeDef p{TypeDef::Ptr, 0, funcs_[v.i].ty};
        auto it = type_ids_.find(p);
        if (it == type_ids_.end()) throw Panic{"function pointer type"};
        return {it->second};
    }
    }
    return {};
}

V Module::push(size_t block, Ty ty, Op op) {
    const uint32_t i = uint32_t(insts_.size());
    insts_.push_back({ty, std::move(op)});
    blocks_[block].body.push_back(i);
    return V::inst(i);
}

V Module::bin(size_t block, Bin op, V a, V b) {
    Op o{Op::Bin, uint8_t(op)};
    o.a = a;
    o.b = b;
    return push(block, type_of(a), std::move(o));
}
V Module::cast(size_t block, Cast op, V v, Ty to) {
    Op o{Op::Cast, uint8_t(op)};
    o.a = v;
    return push(block, to, std::move(o));
}
V Module::cmp(size_t block, uint8_t p, V a, V b) {
    const Ty t = int_(1);
    Op o{Op::Cmp, p};
    o.a = a;
    o.b = b;
    return push(block, t, std::move(o));
}
V Module::select(size_t block, V c, V t, V f) {
    Op o{Op::Select};
    o.a = c;
    o.b = t;
    o.c = f;
    return push(block, type_of(t), std::move(o));
}
V Module::extract(size_t block, V agg, uint32_t index) {
    const TypeDef& d = types_[type_of(agg).id];
    Ty t;
    if (d.kind == TypeDef::Struct) t = d.fields[index];
    else if (d.kind == TypeDef::Array) t = d.of;
    else throw Panic{"extractvalue from a non-aggregate"};
    Op o{Op::Extract};
    o.n = index;
    o.a = agg;
    return push(block, t, std::move(o));
}
V Module::bytes(size_t block, V a, V b, uint32_t sel) {
    // By spring, catch's pebbles each way of dragging tosses: up by 0 to 3 pebbles, down by 1 to 3, and sign of lower
    // and upper half hide.
    uint32_t taken[2][9] = {}, ones = 0;
    for (uint32_t i = 0; i < 4; ++i) {
        const uint32_t pick = sel >> (8 * i) & 0xFF, here = 0xFFu << (8 * i);
        if (pick < 8) taken[pick < 4][i >= pick % 4 ? i - pick % 4 : 3 + pick % 4 - i] |= here;
        else if (pick < 12) taken[pick < 10][7 + pick % 2] |= here;
        else if (pick > 12) ones |= here;
    }
    V r = i32(ones);
    for (const uint32_t of : {0u, 1u})
        for (uint32_t way = 0; way < 9; ++way) {
            if (taken[of][way] == 0) continue;
            V x = of ? b : a;
            uint32_t left = UINT32_MAX;  // Seeds drag can lay
            if (way >= 7) {
                if (way == 7) x = bin(block, Bin::Shl, x, i32(16));
                x = bin(block, Bin::AShr, x, i32(31));
            } else if (way > 3) {
                x = bin(block, Bin::LShr, x, i32(8 * (way - 3)));
                left >>= 8 * (way - 3);
            } else if (way > 0) {
                x = bin(block, Bin::Shl, x, i32(8 * way));
                left <<= 8 * way;
            }
            if (taken[of][way] != left) x = bin(block, Bin::And, x, i32(taken[of][way]));
            r = int_value(r) == 0 ? x : bin(block, Bin::Or, r, x);
        }
    return r;
}

V Module::call(size_t block, V f, std::vector<V> args) {
    if (f.kind != V::Func) throw Panic{"call of a non-function"};
    const Ty ret = types_[funcs_[f.i].ty.id].of;
    Op o{Op::Call};
    o.n = f.i;
    o.args = std::move(args);
    return push(block, ret, std::move(o));
}
V Module::phi(size_t block, Ty ty) {
    const uint32_t i = uint32_t(insts_.size());
    insts_.push_back({ty, Op{Op::Phi}});
    blocks_[block].phis.push_back(i);
    return V::inst(i);
}
V Module::element(size_t block, V p, V index) {
    const TypeDef& pd = types_[type_of(p).id];
    if (pd.kind != TypeDef::Ptr) throw Panic{"element of a non-pointer"};
    const Ty arr = pd.of;
    const uint32_t space = pd.n;
    const TypeDef& ad = types_[arr.id];
    if (ad.kind != TypeDef::Array) throw Panic{"element of a non-array"};
    const Ty elem = ad.of;
    const Ty t = ptr_in(elem, space);
    const V zero = i32(0);
    Op o{Op::Gep};
    o.n = arr.id;
    o.a = p;
    o.args = {zero, index};
    return push(block, t, std::move(o));
}
V Module::load(size_t block, V p) {
    const TypeDef& pd = types_[type_of(p).id];
    if (pd.kind != TypeDef::Ptr) throw Panic{"load from a non-pointer"};
    Op o{Op::Load};
    o.a = p;
    return push(block, pd.of, std::move(o));
}
void Module::store(size_t block, V p, V value) {
    const Ty v = void_();
    Op o{Op::Store};
    o.a = p;
    o.b = value;
    push(block, v, std::move(o));
}
V Module::atomic(size_t block, Rmw op, V p, V value) {
    Op o{Op::AtomicRmw, uint8_t(op)};
    o.a = p;
    o.b = value;
    return push(block, type_of(value), std::move(o));
}
V Module::cmpxchg(size_t block, V p, V expected, V now) {
    const Ty i32t = type_of(now), i1 = int_(1);
    const Ty pair = ty({TypeDef::Struct, 0, {}, {}, {i32t, i1}});
    Op o{Op::CmpXchg};
    o.a = p;
    o.b = expected;
    o.c = now;
    const V r = push(block, pair, std::move(o));
    return extract(block, r, 0);
}
void Module::set_phi(V phi, std::vector<std::pair<V, size_t>> incoming) {
    if (phi.kind != V::Inst) throw Panic{"set_phi of a non-instruction"};
    Op o{Op::Phi};
    o.incoming = std::move(incoming);
    insts_[phi.i].op = std::move(o);
}

Md Module::md_str(std::string_view s) {
    MdDef d{MdDef::Str};
    d.s = std::string(s);
    mds_.push_back(std::move(d));
    return {uint32_t(mds_.size() - 1)};
}
Md Module::md_value(V v) {
    MdDef d{MdDef::Value};
    d.ty = type_of(v);
    d.v = v;
    mds_.push_back(std::move(d));
    return {uint32_t(mds_.size() - 1)};
}
Md Module::md_node(std::vector<std::optional<Md>> ops) {
    MdDef d{MdDef::Node};
    d.ops = std::move(ops);
    mds_.push_back(std::move(d));
    return {uint32_t(mds_.size() - 1)};
}

// Each belly grunt, path fork maybes, and what they sniff, transitively (phi empty paw sniffs walked off out).
std::vector<bool> Module::live() const {
    std::vector<bool> live(insts_.size(), false);
    std::vector<uint32_t> work;
    auto mark = [&](V v) {
        if (v.kind == V::Inst && !live[v.i]) {
            live[v.i] = true;
            work.push_back(v.i);
        }
    };
    for (const Block& b : blocks_) {
        for (uint32_t i : b.body) mark(V::inst(i));
        if (b.term && b.term->kind == Term::CondBr) mark(b.term->cond);
    }
    while (!work.empty()) {
        const uint32_t i = work.back();
        work.pop_back();
        for_each_operand(insts_[i].op, mark);
    }
    return live;
}

void Module::single_latches() {
    split_shared_latches();
    unify_latches();
}

// Boulder branching home to two circle dance head dresses snatches latch of own for outer circle dance.
void Module::split_shared_latches() {
    const Analysis a = analyze();
    for (size_t u : a.rpo) {
        const auto term = blocks_[u].term;
        if (!term || term->kind != Term::CondBr) continue;
        const V c = term->cond;
        const size_t t = term->t, f = term->f;
        if (t == f || !a.dominates(t, u) || !a.dominates(f, u)) continue;
        const bool outer_is_t = a.dominates(t, f);
        const size_t outer = outer_is_t ? t : f;
        const size_t latch = new_block();
        terminate(latch, Term::br(outer));
        const auto phis = blocks_[outer].phis;
        for (uint32_t p : phis)
            if (insts_[p].op.kind == Op::Phi)
                for (auto& x : insts_[p].op.incoming)
                    if (x.second == u) x.second = latch;
        blocks_[u].term = outer_is_t ? Term::cond_br(c, latch, f) : Term::cond_br(c, t, latch);
    }
}

// Circle dance head dress pawed at by two or more home cliffs snatches one latch they all trot thru.
void Module::unify_latches() {
    const Analysis a = analyze();
    for (size_t h : a.rpo) {
        std::vector<size_t> back;
        for (size_t u : a.preds[h])
            if (a.dominates(h, u)) back.push_back(u);
        std::sort(back.begin(), back.end());
        back.erase(std::unique(back.begin(), back.end()), back.end());
        if (back.size() < 2) continue;
        const size_t latch = new_block();
        terminate(latch, Term::br(h));
        const auto phis = blocks_[h].phis;
        for (uint32_t p : phis) {
            const Ty t = insts_[p].ty;
            if (insts_[p].op.kind != Op::Phi) continue;
            const auto incoming = insts_[p].op.incoming;
            std::vector<std::pair<V, size_t>> round, kept;
            for (const auto& x : incoming)
                (std::find(back.begin(), back.end(), x.second) != back.end() ? round : kept).push_back(x);
            if (round.empty()) continue;
            const V first = round.front().first;
            const bool same = std::all_of(round.begin(), round.end(), [&](const auto& x) { return x.first == first; });
            V v = first;
            if (!same) {
                v = phi(latch, t);
                set_phi(v, round);
            }
            kept.emplace_back(v, latch);
            set_phi(V::inst(p), std::move(kept));
        }
        auto to = [&](size_t b) { return b == h ? latch : b; };
        for (size_t u : back) {
            auto& term = blocks_[u].term;
            if (!term) continue;
            if (term->kind == Term::Br) term = Term::br(to(term->t));
            else if (term->kind == Term::CondBr) term = Term::cond_br(term->cond, to(term->t), to(term->f));
        }
    }
}

// Reverse postorder from carving, predecessors, immediate dominators (SIZE_MAX for unreachable boulders).
std::vector<size_t> Module::in_order() const {
    return rpo_of(blocks_.size(), [&](size_t b) { return successors(blocks_[b].term); });
}

Module::Analysis Module::analyze() const {
    const size_t n = blocks_.size();
    auto succs = [&](size_t b) { return successors(blocks_[b].term); };
    Analysis a;
    a.rpo = in_order();
    std::vector<size_t> order(n, SIZE_MAX);
    for (size_t i = 0; i < a.rpo.size(); ++i) order[a.rpo[i]] = i;
    a.preds.assign(n, {});
    for (size_t b : a.rpo)
        for (size_t s : succs(b)) a.preds[s].push_back(b);
    a.idom.assign(n, SIZE_MAX);
    if (n == 0) return a;
    a.idom[0] = 0;
    bool changed = true;
    while (changed) {
        changed = false;
        for (size_t k = 1; k < a.rpo.size(); ++k) {
            const size_t b = a.rpo[k];
            size_t now = SIZE_MAX;
            for (size_t p : a.preds[b]) {
                if (a.idom[p] == SIZE_MAX) continue;
                if (now == SIZE_MAX) {
                    now = p;
                    continue;
                }
                size_t x = p, y = now;
                while (x != y) {
                    while (order[x] > order[y]) x = a.idom[x];
                    while (order[y] > order[x]) y = a.idom[y];
                }
                now = x;
            }
            if (now != a.idom[b]) {
                a.idom[b] = now;
                changed = true;
            }
        }
    }
    return a;
}

// (Two stones and clean empty paw: giver of tallys must not let fall empty paw, it wipes paint asleep.)
bool Module::as_told(const Op& op) const {
    if (op.kind != Op::Call || op.args.size() != 4 || funcs_[op.n].name != "dx.op.tertiary.f32") return false;
    const auto code = int_k(op.args[0]);
    const V z = op.args[3];
    return code && code->second == FMAD && z.kind == V::Const && consts_[z.i].second.kind == Const::Float &&
           consts_[z.i].second.x == 0;
}

void Module::mark_as_told() {
    if (!told_) return;
    for (const Block& b : blocks_)
        for (const uint32_t i : b.body)
            if (as_told(insts_[i].op)) {
                as_told_ = md_node({md_value(i32(1))});
                return;
            }
}

std::vector<uint8_t> Module::write() const {
    Writer w;
    w.bytes("BC\xC0\xDE", 4);
    w.enter(MODULE_BLOCK, 3);
    w.record(1, {1});

    w.enter(PARAMATTR_GROUP_BLOCK, 3);
    const std::vector<std::vector<uint64_t>> groups = {{18, 20}, {18}, {18, 21}, {12, 18}};
    for (size_t g = 0; g < groups.size(); ++g) {
        std::vector<uint64_t> r{g + 1, 0xFFFF'FFFF};
        for (uint64_t k : groups[g]) {
            r.push_back(0);
            r.push_back(k);
        }
        w.record(3, r);
    }
    w.exit();
    w.enter(PARAMATTR_BLOCK, 3);
    for (uint64_t id = 1; id <= 4; ++id) w.record(2, {id});
    w.exit();

    w.enter(TYPE_BLOCK, 4);
    w.record(1, {uint64_t(types_.size())});
    for (const TypeDef& t : types_) {
        switch (t.kind) {
        case TypeDef::Void: w.record(2, {}); break;
        case TypeDef::Float: w.record(3, {}); break;
        case TypeDef::Half: w.record(10, {}); break;
        case TypeDef::Double: w.record(4, {}); break;
        case TypeDef::Int: w.record(7, {uint64_t(t.n)}); break;
        case TypeDef::Ptr: w.record(8, {uint64_t(t.of.id), uint64_t(t.n)}); break;
        case TypeDef::Array: w.record(11, {uint64_t(t.n), uint64_t(t.of.id)}); break;
        case TypeDef::Struct: {
            std::vector<uint64_t> r{0};
            for (Ty f : t.fields) r.push_back(f.id);
            if (t.n) {
                w.record(19, chars(t.name));
                w.record(20, r);
            } else {
                w.record(18, r);
            }
            break;
        }
        case TypeDef::Func: {
            std::vector<uint64_t> r{0, uint64_t(t.of.id)};
            for (Ty p : t.fields) r.push_back(p.id);
            w.record(21, r);
            break;
        }
        }
    }
    w.exit();

    w.record(2, chars("dxil-ms-dx"));
    w.record(3, chars("e-m:e-p:32:32-i1:32-i8:32-i16:32-i32:32-i64:64-f16:32-f32:32-f64:64-n8:16:32:64"));
    const uint64_t first_const = globals_.size() + funcs_.size();
    for (const Global& g : globals_) {
        uint64_t constant = 0, init = 0, linkage = 0;
        if (g.init) {
            constant = 1;
            init = first_const + *g.init + 1;
            linkage = 3;
        }
        w.record(7, {uint64_t(g.ty.id), uint64_t(g.space) << 2 | 2 | constant, init, linkage, 3, 0});
    }
    for (const Func& f : funcs_) {
        const uint64_t attr = f.attr ? uint64_t(*f.attr) : 0;
        w.record(8, {uint64_t(f.ty.id), 0, uint64_t(!f.body), 0, attr, 0, 0, 0, 0, 0, 0, 0, 0, 0});
    }

    const uint32_t globals = uint32_t(globals_.size());
    const uint32_t funcs = globals + uint32_t(funcs_.size());
    w.enter(CONSTANTS_BLOCK, 4);
    std::optional<Ty> current;
    for (const auto& [t, c] : consts_) {
        if (current != t) {
            w.record(1, {uint64_t(t.id)});
            current = t;
        }
        switch (c.kind) {
        case Const::Undef: w.record(3, {}); break;
        case Const::Int: w.record(4, {signed_op(c.x)}); break;
        case Const::Float: w.record(6, {uint64_t(uint32_t(c.x))}); break;
        case Const::Aggregate: {
            std::vector<uint64_t> r;
            for (uint32_t i : c.of) r.push_back(uint64_t(funcs) + i);
            w.record(7, r);
            break;
        }
        }
    }
    w.exit();

    const std::vector<bool> live = this->live();

    // Boulders in reverse postorder; hollow latch folded into one predecessor.
    const size_t n = blocks_.size();
    auto succs = [&](size_t b) { return successors(blocks_[b].term); };
    std::vector<size_t> post = rpo_of(n, succs);
    std::vector<uint64_t> pos(n, UINT64_MAX);
    for (size_t k = 0; k < post.size(); ++k) pos[post[k]] = k;
    std::vector<std::vector<size_t>> preds(n);
    for (size_t b : post)
        for (size_t s : succs(b)) preds[s].push_back(b);
    std::vector<std::optional<std::pair<size_t, size_t>>> fold(n);
    for (size_t b : post) {
        const Block& blk = blocks_[b];
        if (!blk.term || blk.term->kind != Term::Br || !blk.phis.empty() || !blk.body.empty() || preds[b].size() != 1)
            continue;
        const size_t h = blk.term->t, p = preds[b][0];
        if (!(pos[h] < pos[b])) continue;
        const Succs ps = succs(p);
        if (ps.contains(h)) continue;
        bool other_latch = false;
        for (size_t s : ps)
            if (s != b && pos[s] <= pos[p]) other_latch = true;
        if (other_latch) continue;
        fold[b] = std::pair{p, h};
    }
    std::vector<size_t> layout;
    for (size_t b : post)
        if (!fold[b]) layout.push_back(b);
    pos.assign(n, UINT64_MAX);
    for (size_t k = 0; k < layout.size(); ++k) pos[layout[k]] = k;
    auto target = [&](size_t t) { return fold[t] ? pos[fold[t]->second] : pos[t]; };
    auto from = [&](size_t b) { return fold[b] ? pos[fold[b]->first] : pos[b]; };

    const uint32_t base = funcs + uint32_t(consts_.size());
    std::vector<uint32_t> ids(insts_.size(), UINT32_MAX);
    uint32_t next = base;
    auto each_written = [&](const Block& b, auto&& f) {
        for (uint32_t i : b.phis)
            if (live[i]) f(i);
        for (uint32_t i : b.body) f(i);
    };
    for (size_t b : layout)
        each_written(blocks_[b], [&](uint32_t i) {
            if (!is_void(insts_[i].ty)) ids[i] = next++;
        });
    auto abs = [&](V v) -> uint32_t {
        switch (v.kind) {
        case V::Global: return v.i;
        case V::Func: return globals + v.i;
        case V::Const: return funcs + v.i;
        case V::Inst:
            if (ids[v.i] == UINT32_MAX) throw Panic{"use of a void value"};
            return ids[v.i];
        }
        return 0;
    };

    w.enter(METADATA_BLOCK, 3);
    for (const MdDef& m : mds_) {
        switch (m.kind) {
        case MdDef::Str: w.record(1, chars(m.s)); break;
        case MdDef::Value: w.record(2, {uint64_t(m.ty.id), uint64_t(abs(m.v))}); break;
        case MdDef::Node: {
            std::vector<uint64_t> r;
            for (const auto& o : m.ops) r.push_back(o ? uint64_t(o->id) + 1 : 0);
            w.record(3, r);
            break;
        }
        }
    }
    for (const auto& [name, nodes] : named_) {
        w.record(4, chars(name));
        std::vector<uint64_t> r;
        for (Md m : nodes) r.push_back(m.id);
        w.record(10, r);
    }
    w.exit();
    w.enter(METADATA_BLOCK, 3);
    static constexpr const char* kinds[] = {"dbg",          "tbaa",          "prof",
                                            "fpmath",       "range",         "tbaa.struct",
                                            "invariant.load", "alias.scope", "noalias",
                                            "nontemporal",  "llvm.mem.parallel_loop_access",
                                            "nonnull",      "dereferenceable", "dereferenceable_or_null"};
    for (size_t id = 0; id < std::size(kinds); ++id) {
        std::vector<uint64_t> r{id};
        for (uint64_t c : chars(kinds[id])) r.push_back(c);
        w.record(6, r);
    }
    if (as_told_) {
        uint64_t id = std::size(kinds);
        for (const char* kind : {"dx.temp", "dx.dbg.varlayout", "dx.precise"}) {
            std::vector<uint64_t> r{id++};
            for (uint64_t c : chars(kind)) r.push_back(c);
            w.record(6, r);
        }
    }
    w.exit();

    w.enter(VALUE_SYMTAB_BLOCK, 4);
    {
        uint64_t i = 0;
        auto name = [&](const std::string& s) {
            std::vector<uint64_t> r{i++};
            for (uint64_t c : chars(s)) r.push_back(c);
            w.record(1, r);
        };
        for (const Global& g : globals_) name(g.name);
        for (const Func& f : funcs_) name(f.name);
    }
    w.exit();

    w.enter(FUNCTION_BLOCK, 4);
    w.record(1, {uint64_t(layout.size())});
    uint32_t inst_id = base;
    std::vector<uint64_t> r;
    // (Steps counted as they scratched, those that toss empty paw home too, and that of them carry mark.)
    uint64_t step = 0;
    std::vector<uint64_t> told;
    for (size_t bi : layout) {
        const Block& b = blocks_[bi];
        each_written(b, [&](uint32_t i) {
            const Inst& inst = insts_[i];
            if (as_told_ && as_told(inst.op)) told.push_back(step);
            ++step;
            auto rel = [&](V v) -> uint64_t {
                const uint32_t a = abs(v);
                if (a >= inst_id) throw Panic{"forward reference outside a phi"};
                return uint64_t(inst_id - a);
            };
            const Op& op = inst.op;
            switch (op.kind) {
            case Op::Bin: w.record(2, {rel(op.a), rel(op.b), uint64_t(op.code)}); break;
            case Op::Cast: w.record(3, {rel(op.a), uint64_t(inst.ty.id), uint64_t(op.code)}); break;
            case Op::Cmp: w.record(28, {rel(op.a), rel(op.b), uint64_t(op.code)}); break;
            case Op::Select: w.record(29, {rel(op.b), rel(op.c), rel(op.a)}); break;
            case Op::Extract: w.record(26, {rel(op.a), uint64_t(op.n)}); break;
            case Op::Call:
                r.clear();
                r.insert(r.end(), {0, uint64_t(1) << 15, uint64_t(funcs_[op.n].ty.id)});
                r.push_back(rel(V::func(op.n)));
                for (V a : op.args) r.push_back(rel(a));
                w.record(34, r);
                break;
            case Op::Phi:
                r.clear();
                r.push_back(inst.ty.id);
                for (const auto& [v, blk] : op.incoming) {
                    r.push_back(signed_op(int64_t(inst_id) - int64_t(abs(v))));
                    r.push_back(from(blk));
                }
                w.record(16, r);
                break;
            case Op::Gep:
                r.clear();
                r.insert(r.end(), {0, uint64_t(op.n), rel(op.a)});
                for (V x : op.args) r.push_back(rel(x));
                w.record(43, r);
                break;
            case Op::Load: w.record(20, {rel(op.a), uint64_t(inst.ty.id), 3, 0}); break;
            case Op::Store: w.record(44, {rel(op.a), rel(op.b), 3, 0}); break;
            case Op::AtomicRmw: w.record(38, {rel(op.a), rel(op.b), uint64_t(op.code), 0, 6, 1}); break;
            case Op::CmpXchg: w.record(46, {rel(op.a), rel(op.b), rel(op.c), 0, 6, 1, 6, 0}); break;
            }
            if (!is_void(inst.ty)) ++inst_id;
        });
        if (!b.term) throw Panic{"unterminated block"};
        switch (b.term->kind) {
        case Term::Ret: w.record(10, {}); break;
        case Term::Br: w.record(11, {target(b.term->t)}); break;
        case Term::CondBr: {
            const uint32_t a = abs(b.term->cond);
            if (a >= inst_id) throw Panic{"a branch on a later value"};
            w.record(11, {target(b.term->t), target(b.term->f), uint64_t(inst_id - a)});
            break;
        }
        }
        ++step;
    }
    if (!told.empty()) {
        w.enter(METADATA_ATTACHMENT_BLOCK, 3);
        for (const uint64_t at : told) w.record(11, {at, PRECISE_KIND, uint64_t(as_told_->id)});
        w.exit();
    }
    w.exit();
    w.exit();
    return w.finish();
}

std::vector<size_t> idoms(const std::vector<std::vector<size_t>>& succ, size_t root) {
    const size_t n = succ.size();
    std::vector<bool> seen(n, false);
    std::vector<size_t> post;
    std::vector<std::pair<size_t, size_t>> stack{{root, 0}};
    seen[root] = true;
    while (!stack.empty()) {
        auto& top = stack.back();
        const size_t b = top.first, k = top.second++;
        if (k < succ[b].size()) {
            const size_t s = succ[b][k];
            if (!seen[s]) {
                seen[s] = true;
                stack.emplace_back(s, 0);
            }
        } else {
            post.push_back(b);
            stack.pop_back();
        }
    }
    std::reverse(post.begin(), post.end());
    std::vector<size_t> order(n, SIZE_MAX);
    for (size_t i = 0; i < post.size(); ++i) order[post[i]] = i;
    std::vector<std::vector<size_t>> preds(n);
    for (size_t b : post)
        for (size_t s : succ[b]) preds[s].push_back(b);
    std::vector<size_t> idom(n, SIZE_MAX);
    idom[root] = root;
    bool changed = true;
    while (changed) {
        changed = false;
        for (size_t k = 1; k < post.size(); ++k) {
            const size_t b = post[k];
            size_t now = SIZE_MAX;
            for (size_t p : preds[b]) {
                if (idom[p] == SIZE_MAX) continue;
                if (now == SIZE_MAX) {
                    now = p;
                    continue;
                }
                size_t x = p, y = now;
                while (x != y) {
                    while (order[x] > order[y]) x = idom[x];
                    while (order[y] > order[x]) y = idom[y];
                }
                now = x;
            }
            if (now != idom[b]) {
                idom[b] = now;
                changed = true;
            }
        }
    }
    return idom;
}

}  // Namespace vicious::shader::emit

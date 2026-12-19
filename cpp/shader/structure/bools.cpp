// Reduced ordered binary decision diagrams over lane atoms.
#include "shader/structure/bools.h"

#include <algorithm>

#include "shader/ir/ir.h"

namespace vicious::shader::structure {

namespace {

constexpr size_t kMaxNodes = size_t(1) << 21;
// Case splits Bools::meet makes before it gives up.
constexpr size_t kMaxMeet = size_t(1) << 16;
// Conditions Meets keeps; past that, they are searched anew.
constexpr size_t kMaxMeets = size_t(1) << 18;

}  // namespace

uint32_t Table3::find(uint32_t a, uint32_t b, uint32_t c) const {
    if (slots_.empty()) return kEmpty;
    size_t mask = slots_.size() - 1;
    for (size_t i = hash(a, b, c) & mask;; i = (i + 1) & mask) {
        const Slot& s = slots_[i];
        if (s.value == kEmpty) return kEmpty;
        if (s.a == a && s.b == b && s.c == c) return s.value;
    }
}

void Table3::grow() {
    std::vector<Slot> old = std::move(slots_);
    slots_.assign(old.empty() ? 64 : old.size() * 2, Slot{0, 0, 0, kEmpty});
    used_ = 0;
    for (const Slot& s : old)
        if (s.value != kEmpty) insert(s.a, s.b, s.c, s.value);
}

void Table3::insert(uint32_t a, uint32_t b, uint32_t c, uint32_t value) {
    if (2 * (used_ + 1) > slots_.size()) grow();
    size_t mask = slots_.size() - 1;
    for (size_t i = hash(a, b, c) & mask;; i = (i + 1) & mask) {
        Slot& s = slots_[i];
        if (s.value == kEmpty) {
            s = Slot{a, b, c, value};
            ++used_;
            return;
        }
        if (s.a == a && s.b == b && s.c == c) {
            s.value = value;
            return;
        }
    }
}

Bools::Bools() { nodes_ = {Node{kTerminal, kFalse, kFalse}, Node{kTerminal, kTrue, kTrue}}; }

Bools Bools::reversed() const {
    Bools b;
    b.atoms_.assign(atoms_.rbegin(), atoms_.rend());
    b.born_.assign(born_.rbegin(), born_.rend());
    for (size_t v = 0; v < b.atoms_.size(); ++v) b.ids_[b.atoms_[v]] = uint32_t(v);
    return b;
}

Bools Bools::same_nodes() const {
    Bools b;
    b.nodes_ = nodes_;
    b.unique_ = unique_;
    b.atoms_ = atoms_;
    b.born_ = born_;
    b.ids_ = ids_;
    b.overflow_ = overflow_;
    return b;
}

Bool Bools::import(const Bools& other, Bool x, Memo& memo) {
    if (x == kTrue || x == kFalse) return x;
    auto it = memo.find(x);
    if (it != memo.end()) return it->second;
    const Node n = other.nodes_[x];
    Bool lo = import(other, n.lo, memo);
    Bool hi = import(other, n.hi, memo);
    auto id = ids_.find(other.atoms_[n.var]);
    if (id == ids_.end()) throw ir::Panic{"an atom with no variable in the table imported into"};
    uint32_t v = id->second;
    Bool var = mk(v, kFalse, kTrue);
    Bool r = ite(var, hi, lo);
    memo[x] = r;
    return r;
}

bool Bools::node(Bool b, Atom& atom, Bool& lo, Bool& hi) const {
    const Node& n = nodes_[b];
    if (n.var == kTerminal) return false;
    atom = atoms_[n.var];
    lo = n.lo;
    hi = n.hi;
    return true;
}

std::vector<Atom> Bools::support(Bool b) const {
    std::vector<uint32_t> v = vars(b);
    std::sort(v.begin(), v.end());
    std::vector<Atom> out;
    out.reserve(v.size());
    for (uint32_t x : v) out.push_back(atoms_[x]);
    return out;
}

std::vector<uint32_t> Bools::vars(Bool b) const {
    std::unordered_set<Bool> seen;
    std::unordered_set<uint32_t> have;
    std::vector<uint32_t> out;
    std::vector<Bool> stack{b};
    while (!stack.empty()) {
        Bool x = stack.back();
        stack.pop_back();
        const Node n = nodes_[x];
        if (n.var == kTerminal || seen.count(x)) continue;
        seen.insert(x);
        if (have.insert(n.var).second) out.push_back(n.var);
        stack.push_back(n.lo);
        stack.push_back(n.hi);
    }
    return out;
}

Bool Bools::atom(const Atom& atom, size_t born) {
    auto it = ids_.find(atom);
    uint32_t v;
    if (it != ids_.end()) {
        v = it->second;
    } else {
        atoms_.push_back(atom);
        born_.push_back(born);
        v = uint32_t(atoms_.size() - 1);
        ids_.emplace(atom, v);
    }
    return mk(v, kFalse, kTrue);
}

Bool Bools::mk(uint32_t v, Bool lo, Bool hi) {
    if (lo == hi) return lo;
    uint32_t found = unique_.find(v, lo, hi);
    if (found != UINT32_MAX) return found;
    if (nodes_.size() >= kMaxNodes) {
        // The caller fails once it sees the overflow.
        overflow_ = true;
        return kFalse;
    }
    Bool b = Bool(nodes_.size());
    nodes_.push_back(Node{v, lo, hi});
    unique_.insert(v, lo, hi, b);
    return b;
}

void Bools::split(Bool b, uint32_t v, Bool& lo, Bool& hi) const {
    const Node& n = nodes_[b];
    if (n.var == v) {
        lo = n.lo;
        hi = n.hi;
    } else {
        lo = hi = b;
    }
}

Bool Bools::ite(Bool f, Bool g, Bool h) {
    if (f == kTrue || g == h) return g;
    if (f == kFalse) return h;
    if (g == kTrue && h == kFalse) return f;
    uint32_t found = memo_.find(f, g, h);
    if (found != UINT32_MAX) return found;
    uint32_t v = std::min({nodes_[f].var, nodes_[g].var, nodes_[h].var});
    Bool f0, f1, g0, g1, h0, h1;
    split(f, v, f0, f1);
    split(g, v, g0, g1);
    split(h, v, h0, h1);
    Bool lo = ite(f0, g0, h0);
    Bool hi = ite(f1, g1, h1);
    Bool r = mk(v, lo, hi);
    memo_.insert(f, g, h, r);
    return r;
}

bool Bools::meet(const std::vector<std::pair<Bool, bool>>& all) const {
    Meets seen;
    return meet_seen(all, seen);
}

bool Bools::meet_seen(const std::vector<std::pair<Bool, bool>>& all, Meets& seen) const {
    std::vector<uint32_t> work;
    work.reserve(all.size() * 4);
    for (const auto& [b, holds] : all) work.push_back(b << 1 | uint32_t(holds));
    size_t budget = kMaxMeet;
    return meet_in(0, work, budget, seen);
}

// The search for the conditions work[at..] (a node doubled, plus one where it
// must hold), which it takes off `work`: a case split on the top variable,
// with the conditions no lane satisfies kept in `seen`.
bool Bools::meet_in(size_t at, std::vector<uint32_t>& work, size_t& budget, Meets& seen) const {
    // Constants either fail or say nothing.
    size_t kept = at;
    for (size_t i = at; i < work.size(); ++i) {
        uint32_t b = work[i] >> 1;
        bool holds = (work[i] & 1) != 0;
        if (b > kTrue) {
            work[kept++] = work[i];
        } else if ((b == kTrue) != holds) {
            work.resize(at);
            return false;
        }
    }
    work.resize(kept);
    if (kept == at || budget == 0) {
        work.resize(at);
        return true;
    }
    // As a set: neither order nor repeats change the search.
    std::sort(work.begin() + ptrdiff_t(at), work.end());
    size_t end = at + 1;
    for (size_t i = at + 1; i < kept; ++i)
        if (work[i] != work[end - 1]) work[end++] = work[i];
    work.resize(end);
    std::vector<uint32_t> key(work.begin() + ptrdiff_t(at), work.end());
    if (seen.none.count(key)) {
        work.resize(at);
        return false;
    }
    budget -= 1;
    uint32_t v = UINT32_MAX;
    for (size_t i = at; i < end; ++i) v = std::min(v, nodes_[work[i] >> 1].var);
    bool found = false;
    for (bool value : {false, true}) {
        for (size_t i = at; i < end; ++i) {
            Bool lo, hi;
            split(work[i] >> 1, v, lo, hi);
            work.push_back((value ? hi : lo) << 1 | (work[i] & 1));
        }
        if (meet_in(end, work, budget, seen)) {
            found = true;
            break;
        }
    }
    if (!found && seen.none.size() < kMaxMeets) seen.none.insert(std::move(key));
    work.resize(at);
    return found;
}

Bool Bools::forget(Bool b, size_t from, Memo& memo) {
    const Node n = nodes_[b];
    if (n.var == kTerminal) return b;
    auto it = memo.find(b);
    if (it != memo.end()) return it->second;
    Bool lo = forget(n.lo, from, memo);
    Bool hi = forget(n.hi, from, memo);
    Bool r = born_[n.var] >= from ? or_(lo, hi) : mk(n.var, lo, hi);
    memo[b] = r;
    return r;
}

Bool Bools::restrict(Bool b, uint32_t v, bool value, Memo& memo) {
    const Node n = nodes_[b];
    if (n.var == kTerminal || n.var > v) return b;
    if (n.var == v) return value ? n.hi : n.lo;
    auto it = memo.find(b);
    if (it != memo.end()) return it->second;
    Bool l = restrict(n.lo, v, value, memo);
    Bool h = restrict(n.hi, v, value, memo);
    Bool r = mk(n.var, l, h);
    memo[b] = r;
    return r;
}

std::optional<Bool> Bools::var(const Atom& atom) {
    auto it = ids_.find(atom);
    if (it == ids_.end()) return std::nullopt;
    return mk(it->second, kFalse, kTrue);
}

Bool Bools::compose(Bool b, Bool var, Bool f) {
    uint32_t v = nodes_[var].var;
    if (v == kTerminal) return b;
    Memo m1, m2;
    Bool hi = restrict(b, v, true, m1);
    Bool lo = restrict(b, v, false, m2);
    return ite(f, hi, lo);
}

Bool Bools::forget_where_in(Bool b, const std::function<bool(size_t)>& gone, Memo& memo) {
    const Node n = nodes_[b];
    if (n.var == kTerminal) return b;
    auto it = memo.find(b);
    if (it != memo.end()) return it->second;
    Bool lo = forget_where_in(n.lo, gone, memo);
    Bool hi = forget_where_in(n.hi, gone, memo);
    Bool r = gone(born_[n.var]) ? or_(lo, hi) : mk(n.var, lo, hi);
    memo[b] = r;
    return r;
}

Bool Bools::forget_where(Bool b, const std::function<bool(size_t)>& gone) {
    Memo memo;
    return forget_where_in(b, gone, memo);
}

Bool Bools::given(Bool b, Bool known) {
    for (uint32_t v : vars(b)) {
        Bool x = mk(v, kFalse, kTrue);
        Bool nx = not_(x);
        if (implies(known, x)) {
            Memo m;
            b = restrict(b, v, true, m);
        } else if (implies(known, nx)) {
            Memo m;
            b = restrict(b, v, false, m);
        }
    }
    return b;
}

Reordered::Reordered(const Bools& of, bool check) : b_(of.reversed()), check_(check) {}

std::optional<Bool> Reordered::import(const Bools& of, Bool x, bool& wrong) {
    wrong = false;
    Bool r = b_.import(of, x, from_);
    if (b_.overflowed()) return std::nullopt;
    if (check_) {
        if (!back_) back_ = of.same_nodes();
        Bool again = back_->import(b_, r, back_memo_);
        // (a copy too full to finish proves nothing either way)
        if (!back_->overflowed() && again != x) wrong = true;
    }
    return r;
}

}  // namespace vicious::shader::structure

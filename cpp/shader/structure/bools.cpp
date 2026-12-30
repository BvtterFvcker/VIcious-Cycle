// Reduced ordered binary decision diagrams over lane atoms.
#include "shader/structure/bools.h"

#include <algorithm>

#include "shader/ir/ir.h"

namespace vicious::shader::structure {

namespace {

// The most nodes of a table with room for walks, and its nodes for each pair
// of blocks below that.
constexpr size_t kMaxNodes = size_t(1) << NodeTable::kNodeBits;
constexpr size_t kNodesPerPair = 8;
// Case splits Bools::meet makes before it gives up.
constexpr size_t kMaxMeet = size_t(1) << 16;
// Conditions Meets keeps; past that, they are searched anew.
constexpr size_t kMaxMeets = size_t(1) << 18;

}  // namespace

void NodeTable::put(uint64_t h, Bool b) {
    const size_t mask = slots_.size() - 1;
    size_t i = size_t(h) & mask;
    while (slots_[i] != 0) i = (i + 1) & mask;
    slots_[i] = tag_of(h) << kNodeBits | b;
}

void NodeTable::insert_last(const std::vector<Node>& nodes) {
    ++used_;
    if (2 * used_ > slots_.size()) {
        slots_.assign(slots_.empty() ? 1024 : slots_.size() * 4, 0);
        for (size_t b = nodes.size() - used_; b + 1 < nodes.size(); ++b)
            put(hash3(nodes[b].var, nodes[b].lo, nodes[b].hi), Bool(b));
    }
    const Node& n = nodes.back();
    put(hash3(n.var, n.lo, n.hi), Bool(nodes.size() - 1));
}

void NodeTable::clear() {
    std::fill(slots_.begin(), slots_.end(), 0u);
    used_ = 0;
}

void Results::grow() {
    const std::vector<Slot> old = std::move(slots_);
    slots_.assign(old.empty() ? kLeast : std::min(old.size() * 4, kMost), Slot{0, 0, 0, kNone});
    for (const Slot& s : old)
        if (s.value != kNone) slots_[size_t(hash3(s.a, s.b, s.c)) & (slots_.size() - 1)] = s;
}

void Results::clear() { std::fill(slots_.begin(), slots_.end(), Slot{0, 0, 0, kNone}); }

Bools::Bools() { nodes_ = {Node{kTerminal, kFalse, kFalse}, Node{kTerminal, kTrue, kTrue}}; }

void Bools::clear() {
    nodes_.resize(2);
    unique_.clear();
    memo_.clear();
    forced_at_.clear();
    forced_.clear();
    atoms_.clear();
    born_.clear();
    ids_.clear();
    overflow_ = false;
}

void Bools::room_for_walks(size_t blocks) {
    most_ = std::clamp(blocks * blocks * kNodesPerPair, most_, kMaxNodes);
}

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
    b.most_ = most_;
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
    const Node n{v, lo, hi};
    if (const Bool found = unique_.find(nodes_, n)) return found;
    if (nodes_.size() >= most_) {
        // The caller fails once it sees the overflow.
        overflow_ = true;
        return kFalse;
    }
    nodes_.push_back(n);
    unique_.insert_last(nodes_);
    return Bool(nodes_.size() - 1);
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
    if (found != Results::kNone) return found;
    uint32_t v = std::min({nodes_[f].var, nodes_[g].var, nodes_[h].var});
    Bool f0, f1, g0, g1, h0, h1;
    split(f, v, f0, f1);
    split(g, v, g0, g1);
    split(h, v, h0, h1);
    Bool lo = ite(f0, g0, h0);
    Bool hi = ite(f1, g1, h1);
    Bool r = mk(v, lo, hi);
    memo_.insert(f, g, h, r, nodes_.size());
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

Bool Bools::forget(Bool b, size_t from) {
    marks_.start(nodes_.size());
    return forget_in(b, from);
}

Bool Bools::forget_in(Bool b, size_t from) {
    const Node n = nodes_[b];
    if (n.var == kTerminal) return b;
    if (const uint32_t known = marks_.find(b); known != Marks::kNone) return known;
    const Bool lo = forget_in(n.lo, from);
    const Bool hi = forget_in(n.hi, from);
    const Bool r = born_[n.var] >= from ? or_(lo, hi) : mk(n.var, lo, hi);
    marks_.set(b, r);
    return r;
}

Bool Bools::restrict_in(Bool b, uint32_t v, bool value) {
    const Node n = nodes_[b];
    if (n.var == kTerminal || n.var > v) return b;
    if (n.var == v) return value ? n.hi : n.lo;
    if (const uint32_t known = marks_.find(b); known != Marks::kNone) return known;
    const Bool l = restrict_in(n.lo, v, value);
    const Bool h = restrict_in(n.hi, v, value);
    const Bool r = mk(n.var, l, h);
    marks_.set(b, r);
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
    marks_.start(nodes_.size());
    Bool hi = restrict_in(b, v, true);
    marks_.start(nodes_.size());
    Bool lo = restrict_in(b, v, false);
    return ite(f, hi, lo);
}

Bool Bools::forget_where_in(Bool b, const std::function<bool(size_t)>& gone) {
    const Node n = nodes_[b];
    if (n.var == kTerminal) return b;
    if (const uint32_t known = marks_.find(b); known != Marks::kNone) return known;
    const Bool lo = forget_where_in(n.lo, gone);
    const Bool hi = forget_where_in(n.hi, gone);
    const Bool r = gone(born_[n.var]) ? or_(lo, hi) : mk(n.var, lo, hi);
    marks_.set(b, r);
    return r;
}

Bool Bools::forget_where(Bool b, const std::function<bool(size_t)>& gone) {
    marks_.start(nodes_.size());
    return forget_where_in(b, gone);
}

// Where one side of a node cannot be, its variable is the other side's value,
// and what that side decides is decided; where both can, what both decide
// alike. Kept by node: nodes never change.
Bools::Stretch Bools::forced(Bool known) {
    if (known <= kTrue) return {0, 0};
    if (forced_at_.size() < nodes_.size()) forced_at_.resize(nodes_.size());
    if (forced_at_[known].at != UINT32_MAX) return forced_at_[known];
    const Node n = nodes_[known];
    Stretch r;
    if (n.lo == kFalse || n.hi == kFalse) {
        const bool value = n.lo == kFalse;
        const Stretch s = forced(value ? n.hi : n.lo);
        r = {uint32_t(forced_.size()), s.count + 1};
        forced_.push_back(n.var << 1 | uint32_t(value));
        for (uint32_t i = 0; i < s.count; ++i) forced_.push_back(uint32_t(forced_[s.at + i]));
    } else {
        const Stretch lo = forced(n.lo), hi = forced(n.hi);
        r = {uint32_t(forced_.size()), 0};
        for (uint32_t i = 0, k = 0; i < lo.count && k < hi.count;) {
            const uint32_t x = forced_[lo.at + i], y = forced_[hi.at + k];
            if (x == y) forced_.push_back(x);
            i += x >> 1 <= y >> 1;
            k += y >> 1 <= x >> 1;
        }
        r.count = uint32_t(forced_.size()) - r.at;
    }
    forced_at_[known] = r;
    return r;
}

Bool Bools::given_in(Bool b, uint32_t at, uint32_t end) {
    const Node n = nodes_[b];
    if (n.var == kTerminal) return b;
    while (at < end && forced_[at] >> 1 < n.var) ++at;
    if (at == end) return b;
    if (forced_[at] >> 1 == n.var) return given_in((forced_[at] & 1) != 0 ? n.hi : n.lo, at + 1, end);
    if (const uint32_t known = marks_.find(b); known != Marks::kNone) return known;
    const Bool lo = given_in(n.lo, at, end);
    const Bool hi = given_in(n.hi, at, end);
    const Bool r = mk(n.var, lo, hi);
    marks_.set(b, r);
    return r;
}

Bool Bools::given(Bool b, Bool known) {
    if (known == kFalse) {
        // (no lane: every variable is taken as true)
        while (b > kTrue) b = nodes_[b].hi;
        return b;
    }
    const Stretch s = forced(known);
    if (s.count == 0) return b;
    marks_.start(nodes_.size());
    return given_in(b, s.at, s.at + s.count);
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

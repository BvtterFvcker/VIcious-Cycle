// Per-lane booleans: reduced ordered binary decision diagrams over atoms (the
// lane's bit of a compare result, an SCC value, a mask joined at a block...).
// Equal functions are equal nodes.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace vicious::shader::structure {

// A node of Bools.
using Bool = uint32_t;
constexpr Bool kFalse = 0;
constexpr Bool kTrue = 1;
// "No boolean" where one may be absent.
constexpr Bool kNoBool = UINT32_MAX;

// What a variable of Bools stands for.
enum class AtomKind : uint8_t {
    Lane,      // the lane's bit of the compare or carry result in this VALU-written value
    Uniform,   // an SCC value, the same in every lane
    Phi,       // a lane mask joined at a block entry, by its low dword's phi
    Quad,      // s_wqm result: some lane of the quad is in the source mask
    QuadLive,  // some lane of the quad has its bit of this live mask set
    Opaque,    // a mask the pass cannot see into: (low dword, high dword) as read
    Constant,  // a constant mask other than all lanes or none
};

struct Atom {
    AtomKind kind = AtomKind::Lane;
    uint32_t a = 0;  // the value (Opaque: the low dword)
    uint32_t b = 0;  // Opaque: the high dword
    uint64_t c = 0;  // Constant: the mask
    bool operator==(const Atom& o) const { return kind == o.kind && a == o.a && b == o.b && c == o.c; }
};

struct AtomHash {
    size_t operator()(const Atom& x) const {
        uint64_t h = uint64_t(x.kind) * 0x9E3779B97F4A7C15ull;
        h = (h ^ x.a) * 0xFF51AFD7ED558CCDull;
        h = (h ^ x.b) * 0xC4CEB9FE1A85EC53ull;
        h = (h ^ x.c) * 0x9E3779B97F4A7C15ull;
        return size_t(h ^ (h >> 29));
    }
};

struct Node {
    uint32_t var;  // kTerminal for the constants
    Bool lo, hi;
};

inline uint64_t hash3(uint32_t a, uint32_t b, uint32_t c) {
    uint64_t h = (uint64_t(a) * 0x9E3779B97F4A7C15ull) ^ b;
    h = (h * 0xFF51AFD7ED558CCDull) ^ c;
    h *= 0xC4CEB9FE1A85EC53ull;
    return h ^ (h >> 32);
}

// The node with a given variable and results: an open-addressed table of node
// numbers, one word a place, with bits of the hash above the number so that
// few nodes have to be looked at. Exact: it forgets nothing.
class NodeTable {
public:
    static constexpr uint32_t kNodeBits = 25;

    // The node, or 0 where there is none yet.
    Bool find(const std::vector<Node>& nodes, const Node& n) const {
        if (slots_.empty()) return 0;
        const uint64_t h = hash3(n.var, n.lo, n.hi);
        const size_t mask = slots_.size() - 1;
        const uint32_t tag = tag_of(h);
        for (size_t i = size_t(h) & mask;; i = (i + 1) & mask) {
            const uint32_t s = slots_[i];
            if (s == 0) return 0;
            if (s >> kNodeBits != tag) continue;
            const Bool b = s & ((1u << kNodeBits) - 1);
            const Node& m = nodes[b];
            if (m.var == n.var && m.lo == n.lo && m.hi == n.hi) return b;
        }
    }
    // The last of `nodes`, which find did not know.
    void insert_last(const std::vector<Node>& nodes);
    void clear();

private:
    static uint32_t tag_of(uint64_t h) { return uint32_t(h >> (64 - (32 - kNodeBits))); }
    void put(uint64_t h, Bool b);
    std::vector<uint32_t> slots_;
    size_t used_ = 0;
};

// Results already worked out, by three words: one place for each hash, a newer
// result in place of an older one. A result written over is worked out again
// over nodes that all exist, so it is the same node. It grows with the nodes
// up to a size the processor's own cache holds.
class Results {
public:
    static constexpr uint32_t kNone = UINT32_MAX;

    uint32_t find(uint32_t a, uint32_t b, uint32_t c) const {
        if (slots_.empty()) return kNone;
        const Slot& s = slots_[size_t(hash3(a, b, c)) & (slots_.size() - 1)];
        return s.a == a && s.b == b && s.c == c ? s.value : kNone;
    }
    void insert(uint32_t a, uint32_t b, uint32_t c, uint32_t value, size_t nodes) {
        if (nodes > slots_.size() && slots_.size() < kMost) grow();
        slots_[size_t(hash3(a, b, c)) & (slots_.size() - 1)] = Slot{a, b, c, value};
    }
    void clear();

private:
    struct Slot {
        uint32_t a, b, c, value;
    };
    static constexpr size_t kLeast = size_t(1) << 10, kMost = size_t(1) << 16;
    void grow();
    std::vector<Slot> slots_;
};

// A result for each node of one walk, emptied at once.
class Marks {
public:
    static constexpr uint32_t kNone = UINT32_MAX;

    void start(size_t nodes) {
        if (at_.size() < nodes) at_.resize(nodes + nodes / 2, 0);
        if (++walk_ == 0) {
            at_.assign(at_.size(), 0);
            walk_ = 1;
        }
    }
    uint32_t find(Bool b) const { return uint32_t(at_[b] >> 32) == walk_ ? uint32_t(at_[b]) : kNone; }
    void set(Bool b, uint32_t value) { at_[b] = uint64_t(walk_) << 32 | value; }

private:
    std::vector<uint64_t> at_;
    uint32_t walk_ = 0;
};

using Memo = std::unordered_map<Bool, Bool>;

// What Bools::meet found out about one Bools, for its later calls: the
// conditions no lane satisfies.
struct Meets {
    struct Hash {
        size_t operator()(const std::vector<uint32_t>& v) const {
            uint64_t h = 0xcbf29ce484222325ull;
            for (uint32_t x : v) h = (h ^ x) * 0x100000001b3ull;
            return size_t(h);
        }
    };
    std::unordered_set<std::vector<uint32_t>, Hash> none;
};

class Bools {
public:
    static constexpr uint32_t kTerminal = UINT32_MAX;

    Bools();

    // An empty table with a variable for each atom of this one, in the
    // opposite order.
    Bools reversed() const;
    // The nodes and variables of this table, without its memo of results.
    Bools same_nodes() const;
    // `x`, a node of `other`, as a node here (every atom of `other` has a
    // variable here). `memo` holds the nodes of `other` this made before.
    Bool import(const Bools& other, Bool x, Memo& memo);

    // The atom tested at the top of `b` and the results when it is false and
    // true; false for the constants.
    bool node(Bool b, Atom& atom, Bool& lo, Bool& hi) const;
    // The atoms `b` depends on, in variable order.
    std::vector<Atom> support(Bool b) const;

    Bool atom(const Atom& atom, size_t born);
    Bool ite(Bool f, Bool g, Bool h);
    Bool and_(Bool a, Bool b) { return ite(a, b, kFalse); }
    Bool or_(Bool a, Bool b) { return ite(a, kTrue, b); }
    Bool not_(Bool a) { return ite(a, kFalse, kTrue); }
    Bool xor_(Bool a, Bool b) {
        Bool nb = not_(b);
        return ite(a, nb, b);
    }
    bool implies(Bool a, Bool b) {
        Bool nb = not_(b);
        return and_(a, nb) == kFalse;
    }

    // Whether some lane can satisfy every (b, holds) at once: b where holds,
    // its negation where not. Yes when the search grows too large.
    bool meet(const std::vector<std::pair<Bool, bool>>& all) const;
    bool meet_seen(const std::vector<std::pair<Bool, bool>>& all, Meets& seen) const;

    // `b` with every atom born at reverse-postorder index `from` or later
    // existentially quantified.
    Bool forget(Bool b, size_t from);
    // Whether more nodes were asked for than the table holds.
    bool overflowed() const { return overflow_; }
    // The variable of `atom` as a boolean, if any function so far depends on it.
    std::optional<Bool> var(const Atom& atom);
    // `b` with the variable `var` replaced by the function `f`.
    Bool compose(Bool b, Bool var, Bool f);
    // `b` with every atom born at an index for which `gone` holds
    // existentially quantified.
    Bool forget_where(Bool b, const std::function<bool(size_t)>& gone);
    // `b` with each atom that `known` decides replaced by its value.
    Bool given(Bool b, Bool known);

    // As made anew, with its tables' memory kept.
    void clear();
    // Lets this table hold more nodes: some for each pair of the `blocks` of a
    // program that walks a ray structure, whose checks combine the lanes of
    // every walk. It grows only as far as its conditions need.
    void room_for_walks(size_t blocks);

    size_t size() const { return nodes_.size(); }
    const Node& at(Bool b) const { return nodes_[b]; }

private:
    Bool mk(uint32_t v, Bool lo, Bool hi);
    void split(Bool b, uint32_t v, Bool& lo, Bool& hi) const;
    std::vector<uint32_t> vars(Bool b) const;
    bool meet_in(size_t at, std::vector<uint32_t>& work, size_t& budget, Meets& seen) const;
    Bool forget_in(Bool b, size_t from);
    Bool forget_where_in(Bool b, const std::function<bool(size_t)>& gone);
    Bool restrict_in(Bool b, uint32_t v, bool value);
    // What a condition decides: (variable, value) for each it fixes, by
    // variable, as a stretch of forced_.
    struct Stretch {
        uint32_t at = UINT32_MAX, count = 0;
    };
    Stretch forced(Bool known);
    Bool given_in(Bool b, uint32_t at, uint32_t end);

    std::vector<Node> nodes_;
    NodeTable unique_;
    Results memo_;
    Marks marks_;
    std::vector<Stretch> forced_at_;  // by node; at UINT32_MAX: not asked yet
    std::vector<uint32_t> forced_;    // a variable doubled, plus its value
    std::vector<Atom> atoms_;
    // Reverse-postorder index of the block that defines each atom.
    std::vector<size_t> born_;
    std::unordered_map<Atom, uint32_t, AtomHash> ids_;
    // The most nodes this holds before it overflows.
    size_t most_ = size_t(1) << 21;
    bool overflow_ = false;
};

// The lane booleans of a Bools in the opposite variable order, the latest
// atom at the root: the form they are lowered to code from.
class Reordered {
public:
    // An empty table over the atoms of `of`; `check` (diagnostics builds)
    // imports each result back and checks it is the node it came from.
    Reordered(const Bools& of, bool check);
    // `x`, a node of `of`, as a node here; none once this table is full.
    // `wrong` is set when the check finds another function.
    std::optional<Bool> import(const Bools& of, Bool x, bool& wrong);
    const Bools& table() const { return b_; }

private:
    Bools b_;
    Memo from_;
    bool check_;
    std::optional<Bools> back_;
    Memo back_memo_;
};

}  // namespace vicious::shader::structure

// A DXIL module as it is built, and its LLVM 3.7 bitcode (unabbreviated
// records only, as DXIL fixes). Values are symbolic while the module is built
// and numbered when it is written: globals, functions, constants (all at
// module level), then the instructions of the one function with a body in
// block order.
#pragma once

#include <array>
#include <compare>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace vicious::shader::emit {

struct Ty {
    uint32_t id = 0;
    auto operator<=>(const Ty&) const = default;
};

// A value: a global variable, a function, a module constant, or an
// instruction result. Ordered by kind, then index.
struct V {
    enum Kind : uint8_t { Global = 0, Func = 1, Const = 2, Inst = 3 };
    Kind kind = Global;
    uint32_t i = 0;
    auto operator<=>(const V&) const = default;
    static V global(uint32_t i) { return {Global, i}; }
    static V func(uint32_t i) { return {Func, i}; }
    static V constant(uint32_t i) { return {Const, i}; }
    static V inst(uint32_t i) { return {Inst, i}; }
    // Packed in 64 bits (kind high), keeping the order.
    uint64_t packed() const { return uint64_t(kind) << 32 | i; }
};

struct Md {
    uint32_t id = 0;
};

// LLVM binary opcodes (the same codes serve the float forms).
enum class Bin : uint8_t { Add = 0, Sub = 1, Mul = 2, UDiv = 3, SDiv = 4, URem = 5, Shl = 7, LShr = 8, AShr = 9, And = 10, Or = 11, Xor = 12 };
enum class Rmw : uint8_t { Xchg = 0, Add = 1, Sub = 2, And = 3, Or = 5, Xor = 6, Max = 7, Min = 8, UMax = 9, UMin = 10 };
enum class Cast : uint8_t { Trunc = 0, ZExt = 1, SExt = 2, FpToUi = 3, FpToSi = 4, UiToFp = 5, SiToFp = 6, FpTrunc = 7, Bitcast = 11 };

// Function attributes of a dx.op declaration (attribute list ids 1-4).
enum class Attr : uint8_t { ReadNone = 1, NoUnwind = 2, ReadOnly = 3, NoDuplicate = 4 };

// Compare predicates: floats 0-15, integers 32-41. FALSE, TRUE and ONE are
// never emitted (one device removes itself on the first two; one driver reads
// ONE as UNE).
namespace pred {
inline constexpr uint8_t FALSE_ = 0, OEQ = 1, OGT = 2, OGE = 3, OLT = 4, OLE = 5, ONE = 6, ORD = 7, UNO = 8,
                         UEQ = 9, UGT = 10, UGE = 11, ULT = 12, ULE = 13, UNE = 14, TRUE_ = 15, EQ = 32, NE = 33,
                         IUGT = 34, IUGE = 35, IULT = 36, IULE = 37, SGT = 38, SGE = 39, SLT = 40, SLE = 41;
}

struct Term {
    enum Kind : uint8_t { Br = 0, CondBr = 1, Ret = 2 };
    Kind kind = Ret;
    V cond{};
    size_t t = 0, f = 0;
    static Term br(size_t t) { return {Br, V{}, t, 0}; }
    static Term cond_br(V c, size_t t, size_t f) { return {CondBr, c, t, f}; }
    static Term ret() { return {Ret, V{}, 0, 0}; }
};

// Clean-up passes (optimise.cpp).
namespace opt {
inline constexpr uint32_t DEAD = 1, FOLD = 2, REUSE = 4, FACTS = 8, LOADS = 16, FIRST = 32, FIXED = 64;
inline constexpr uint32_t MODULE = DEAD | FOLD | REUSE | FACTS | LOADS | FIXED;
inline constexpr uint32_t ALL = MODULE | FIRST;
}  // namespace opt

// Ways to hold fewer numbers at once (relief.cpp).
// What the instructions a module writes use, of the features a shader
// declares by flag.
struct Usage {
    bool wave_ops = false, int64 = false, typed_uav_loads = false, heap_views = false, heap_samplers = false,
         atomic64 = false;
};

// What a call does besides returning its result.
enum class Effect : uint8_t { Pure, Reads, Lanes, Writes };

struct TypeDef {
    enum Kind : uint8_t { Void, Int, Float, Double, Ptr, Struct, Array, Func, Half };
    Kind kind = Void;
    uint32_t n = 0;          // Int: bits; Ptr: address space; Array: count; Struct: 1 when named
    Ty of{};                 // Ptr: pointee; Array: element; Func: return
    std::string name;        // Struct
    std::vector<Ty> fields;  // Struct: fields; Func: parameters
    bool operator==(const TypeDef&) const = default;
};

struct Const {
    enum Kind : uint8_t { Int, Float, Undef, Aggregate };
    Kind kind = Undef;
    int64_t x = 0;            // Int: value; Float: bits
    std::vector<uint32_t> of; // Aggregate: constant ids
    bool operator==(const Const&) const = default;
};

struct Op {
    enum Kind : uint8_t { Bin, Cast, Cmp, Select, Extract, Call, Phi, Gep, Load, Store, AtomicRmw, CmpXchg };
    Kind kind = Bin;
    uint8_t code = 0;       // Bin, Cast, Cmp (predicate), AtomicRmw
    uint32_t n = 0;         // Extract: index; Call: function; Gep: pointee type
    V a{}, b{}, c{};        // operands in order (Select: cond, t, f; CmpXchg: ptr, expected, new)
    std::vector<V> args;    // Call: arguments; Gep: indices
    std::vector<std::pair<V, size_t>> incoming;  // Phi
};

struct Inst {
    Ty ty;
    Op op;
};

struct Block {
    std::vector<uint32_t> phis, body;
    std::optional<Term> term;
};

struct Global {
    std::string name;
    Ty ty, ptr;
    uint32_t space = 0;
    std::optional<uint32_t> init;
};

struct Func {
    std::string name;
    Ty ty;
    std::optional<Attr> attr;
    bool body = false;
    Effect does = Effect::Writes;
};

struct MdDef {
    enum Kind : uint8_t { Str, Value, Node };
    Kind kind = Str;
    std::string s;
    Ty ty{};
    V v{};
    std::vector<std::optional<Md>> ops;
};

// Calls f with every value op reads, in operand order; map_operands replaces
// each.
template <class F>
void for_each_operand(const Op& op, F&& f) {
    switch (op.kind) {
    case Op::Bin: case Op::Cmp: case Op::Store: case Op::AtomicRmw: f(op.a); f(op.b); break;
    case Op::Cast: case Op::Extract: case Op::Load: f(op.a); break;
    case Op::Select: case Op::CmpXchg: f(op.a); f(op.b); f(op.c); break;
    case Op::Call: for (V v : op.args) f(v); break;
    case Op::Phi: for (const auto& x : op.incoming) f(x.first); break;
    case Op::Gep: f(op.a); for (V v : op.args) f(v); break;
    }
}
template <class F>
void map_operands(Op& op, F&& f) {
    switch (op.kind) {
    case Op::Bin: case Op::Cmp: case Op::Store: case Op::AtomicRmw: op.a = f(op.a); op.b = f(op.b); break;
    case Op::Cast: case Op::Extract: case Op::Load: op.a = f(op.a); break;
    case Op::Select: case Op::CmpXchg: op.a = f(op.a); op.b = f(op.b); op.c = f(op.c); break;
    case Op::Call: for (V& v : op.args) v = f(v); break;
    case Op::Phi: for (auto& x : op.incoming) x.first = f(x.first); break;
    case Op::Gep: op.a = f(op.a); for (V& v : op.args) v = f(v); break;
    }
}

// A block's successors (at most two).
struct Succs {
    size_t to[2] = {0, 0};
    size_t len = 0;
    const size_t* begin() const { return to; }
    const size_t* end() const { return to + len; }
    bool contains(size_t x) const { return (len > 0 && to[0] == x) || (len > 1 && to[1] == x); }
};
Succs successors(const std::optional<Term>& t);

Effect effect(std::string_view name, std::optional<Attr> attr);

// The predicate that holds where `p` does not.
uint8_t opposite(uint8_t p);

// The raw reads join_reads looked at and those left, all programs together.
std::pair<uint64_t, uint64_t> reads_joined();

struct TypeHash {
    size_t operator()(const TypeDef& t) const;
};
struct ConstKey {
    Ty ty;
    Const c;
    bool operator==(const ConstKey&) const = default;
};
struct ConstHash {
    size_t operator()(const ConstKey& k) const;
};

// The error of a rewrite that cannot be made (a static text).
using Why = const char*;

class Module {
public:
    // Types.
    Ty void_() { return ty({TypeDef::Void}); }
    Ty int_(uint32_t bits) { return ty({TypeDef::Int, bits}); }
    Ty float_() { return ty({TypeDef::Float}); }
    Ty double_() { return ty({TypeDef::Double}); }
    Ty half_() { return ty({TypeDef::Half}); }
    Ty ptr(Ty to) { return ty({TypeDef::Ptr, 0, to}); }
    Ty ptr_in(Ty to, uint32_t space) { return ty({TypeDef::Ptr, space, to}); }
    Ty array(uint32_t n, Ty of) { return ty({TypeDef::Array, n, of}); }
    Ty named_struct(std::string_view name, std::vector<Ty> fields) {
        return ty({TypeDef::Struct, 1, {}, std::string(name), std::move(fields)});
    }
    Ty func_ty(Ty ret, std::vector<Ty> params) { return ty({TypeDef::Func, 0, ret, {}, std::move(params)}); }
    const TypeDef& type(Ty t) const { return types_[t.id]; }

    // Constants.
    V int_const(Ty ty, int64_t v) { return constant(ty, {Const::Int, v}); }
    V i32(uint32_t v) { return int_const(int_(32), int64_t(int32_t(v))); }
    V i8(uint8_t v) { return int_const(int_(8), int64_t(int8_t(v))); }
    V bool_(bool v) { return int_const(int_(1), v ? -1 : 0); }
    V f32(uint32_t bits) { return constant(float_(), {Const::Float, int64_t(bits)}); }
    V undef(Ty ty) { return constant(ty, {Const::Undef}); }
    V aggregate(Ty ty, const std::vector<V>& fields);
    std::optional<int64_t> int_value(V v) const;
    void replace_const(V old, V now);
    // The bits of a float constant, or of a 32-bit integer one read as a float.
    std::optional<uint32_t> float_bits(V v) const;
    // Whether `v` is a float the card worked out (a sum, product, divide,
    // root, power, rounding, a number made from an integer), so that a NaN in
    // it has the card's own bits, 0x7FFFFFFF.
    bool worked_out(V v, uint32_t deep = 6) const;

    V function(std::string_view name, Ty ty, std::optional<Attr> attr, bool body);
    V global(std::string_view name, Ty ty, uint32_t space);
    V constant_global(std::string_view name, V init);

    size_t new_block() {
        blocks_.emplace_back();
        return blocks_.size() - 1;
    }
    Ty type_of(V v) const;

    // Instructions, at the end of `block`.
    V bin(size_t block, Bin op, V a, V b);
    V cast(size_t block, Cast op, V v, Ty to);
    V cmp(size_t block, uint8_t p, V a, V b);
    V select(size_t block, V c, V t, V f);
    V extract(size_t block, V agg, uint32_t index);
    // v_perm_b32: each byte of `sel` picks one of the result: 0 to 3 a byte of
    // `b`, 4 to 7 one of `a`, 8 to 11 the sign of a half of `b` or `a`, 12 zero,
    // more 0xFF. The bytes one source moves by the same way are taken together.
    V bytes(size_t block, V a, V b, uint32_t sel);
    V call(size_t block, V f, std::vector<V> args);
    V phi(size_t block, Ty ty);
    V element(size_t block, V ptr, V index);
    V load(size_t block, V ptr);
    void store(size_t block, V ptr, V value);
    V atomic(size_t block, Rmw op, V ptr, V value);
    V cmpxchg(size_t block, V ptr, V expected, V now);
    void set_phi(V phi, std::vector<std::pair<V, size_t>> incoming);
    void terminate(size_t block, Term t) { blocks_[block].term = t; }
    std::optional<Term> term(size_t block) const { return blocks_[block].term; }

    Md md_str(std::string_view s);
    Md md_value(V v);
    Md md_node(std::vector<std::optional<Md>> ops);
    void named_md(std::string_view name, std::vector<Md> nodes) { named_.emplace_back(std::string(name), std::move(nodes)); }

    // Every loop one latch, nothing else changed.
    void single_latches();
    // hoist.cpp: reads of the host's tables that every
    // pass of a loop makes, with what makes their address, moved to the block
    // before the loop; whether any moved.
    bool hoist();
    // hoist.cpp: a read of those tables that a way through the program makes
    // more than once, made once before; whether any was.
    bool gather();
    // copyjoins.cpp: a small meeting place of ways inside a loop made once for each way into it;
    // whether any was. (Two trails, two rocks.)
    bool copy_joins();
    // quad_steps.cpp: a pixel program's texture reads behind a branch that the
    // four pixels of a square take differently, given the steps their
    // coordinates have before it; whether any was.
    bool quad_steps();
    // The steps' operations under the name DXIL has for them, once no pass
    // runs any more that knows them by ours.
    void name_steps();
    std::vector<uint8_t> write() const;

    // meshearly.cpp: a mesh program's vertex outputs stored where they are made, `threads` a group and
    // `vertices` at most; how many moved.
    size_t mesh_early(uint32_t threads, uint32_t vertices);

    // optimise.cpp
    void optimise(uint32_t passes);
    // One clean-up pass, `f`, under its name; whether it changed anything. (A diagnostics build can look
    // at the program after each, or stop after the n-th: passcheck.cpp.)
    template <class F>
    bool pass([[maybe_unused]] const char* name, F&& f) {
#ifdef VICIOUS_DIAGNOSTICS
        if (!pass_allowed()) return false;
        const bool changed = f();
        passed(name, changed);
        return changed;
#else
        return f();
#endif
    }
#ifdef VICIOUS_DIAGNOSTICS
    void passes_begin();
    bool pass_allowed();
    void passed(const char* name, bool changed);
    // What is wrong with the program's form; empty: nothing.
    std::string fault() const;
#endif
    Usage usage() const;
    // plain_mul.cpp: the legacy multiplies' zero tests dropped or narrowed
    // where the plain product is the same for finite data; whether any changed.
    bool plain_muls();
    uint64_t shorter_forms(struct PlainMuls& p, const std::vector<bool>& live, std::vector<std::optional<V>>& repl,
                           uint64_t& gone);
    bool dedup_discards();
    // The program's threads a group and lanes a wave as the host runs it, 0
    // where they are not declared: what its numbers of them stay below.
    std::array<uint32_t, 3> group_threads{};
    uint32_t wave_lanes = 0;
    // A branch whose two sides do the same and go the same way made no branch:
    // what only chose between them is dead then. Whether any was.
    bool same_sides();
    // relief.cpp: inputs, and casts, moved down to where they are used; whether any was. The last pass:
    // the clean-up would undo it.
    bool sink_inputs();
    // A branch on a negated condition made the branch on the condition, its
    // sides exchanged (amd_forms, env.h).
    bool plain_branches();
    // For each instruction, how the heap handles made with it as their index
    // take it: 1 alike in every lane, 2 not, 0 no handle does.
    std::vector<uint8_t> heap_index_kinds() const;
    // join_reads.cpp: neighbouring reads of raw buffers made one read of up
    // to four dwords; whether any was.
    bool join_reads();
    // The reads of its tables' buffers at root SRVs kept to their views, for which each is written at
    // the lower of its offset and the view's word (join_reads.cpp). Once, over the finished code.
    bool fence_reads();
    // pc_forms.cpp: the console's sequences for a divide and a field of low
    // bits made the host's one operation; then, once reads are joined, the
    // bounds on values shown to be within them dropped. Whether any was.
    bool pc_forms();
    bool drop_bounds();
    // The most an integer of up to 32 bits can be, where its making shows it.
    std::optional<uint32_t> most_of(V v);

    // swaps.cpp: whether every lane of the group holds `v`, and the swaps between a console wave's halves
    // given one of `places` places of `words` dwords for their words, without the meeting after their
    // reads where no swap that can come next writes the same place; how many of those went.
    struct Swap {
        V place, met, after;  // the sum whose second part is its place, its meeting, the one after its reads
    };
    bool alike_in_group(V v, uint32_t deep = 12) const;
    size_t settle_swaps(const std::vector<Swap>& swaps, uint32_t places, uint32_t words);

    // lane_pairs.cpp: rewrites a module written for waves of 64 lanes for host
    // waves of 32 whose threads each run console lanes n and n + 32; nullptr
    // when done, else the reason (the module then is not to be written).
    Why pair_lanes(std::optional<std::pair<V, std::pair<uint32_t, uint32_t>>> counter);
    std::optional<int64_t> dx_code(uint32_t i) const;

private:
    friend struct Pairing;
    friend struct Merger;
    friend struct PlainMuls;
    friend struct ReadJoiner;
    friend struct PcForms;
    friend struct Hoist;
    friend struct JoinCopier;
    friend struct Relief;
    friend struct MeshEarly;
    friend struct QuadSteps;
    friend struct ModuleCheck;  // tests/shader/test_translator.cpp

    Ty ty(TypeDef def);
    V constant(Ty ty, Const c);
    bool is_void(Ty t) const { return types_[t.id].kind == TypeDef::Void; }
    V push(size_t block, Ty ty, Op op);
    std::vector<bool> live() const;
    void split_shared_latches();
    void unify_latches();
    struct Analysis {
        std::vector<size_t> rpo;
        std::vector<std::vector<size_t>> preds;
        std::vector<size_t> idom;
        // Whether every way from the entry to block `b` passes block `x`.
        bool dominates(size_t x, size_t b) const {
            while (x != b) {
                if (b == 0 || idom[b] == SIZE_MAX) return false;
                b = idom[b];
            }
            return true;
        }
    };
    Analysis analyze() const;
    // The blocks the entry reaches, each after those on the way to it.
    std::vector<size_t> in_order() const;

    // optimise.cpp
    std::vector<Effect> effects() const;
    std::vector<bool> reached() const;
    std::optional<uint32_t> int_bits(Ty ty) const;
    std::optional<std::pair<uint32_t, uint64_t>> int_k(V v) const;
    V k(Ty ty, uint32_t bits, uint64_t x);
    std::optional<V> simplify(uint32_t i, bool& changed);
    // What the question `asked` comes to where `v` is known to hold, or not to.
    std::optional<bool> implied(V v, bool holds, V asked, uint32_t deep = 4) const;
    Effect klass(const std::vector<Effect>& effects, uint32_t i) const;
    bool stores_to_buffers() const;
    // The class (0 read, 1 written, 2 constants) and slot of the root view
    // `handle` is made for; in another space, its class and register there.
    std::optional<std::pair<uint32_t, uint32_t>> root_view(V handle, uint32_t space = 1) const;
    bool fixed_read(uint32_t i, bool every) const;
    bool merge(uint32_t passes);
    bool prune();
    bool has_effect(const std::vector<Effect>& effects, uint32_t i) const;
    void drop_dead();
    void drop_unused_tables();
    void drop_unused_functions();

    // lane_pairs.cpp
    uint32_t dx_func(std::string_view name, Attr attr, Ty ret, const std::vector<Ty>& params);
    V make(std::vector<uint32_t>& out, Ty ty, Op op);
    bool effect_of(uint32_t i) const;
    Why well_formed() const;

    std::vector<TypeDef> types_;
    std::unordered_map<TypeDef, uint32_t, TypeHash> type_ids_;
    std::vector<std::pair<Ty, Const>> consts_;
    std::unordered_map<ConstKey, uint32_t, ConstHash> const_ids_;
    std::vector<Global> globals_;
    std::vector<Func> funcs_;
    std::unordered_map<std::string, uint32_t> func_ids_;
    std::vector<Inst> insts_;
    std::vector<Block> blocks_;
    std::vector<MdDef> mds_;
    std::vector<std::pair<std::string, std::vector<Md>>> named_;
#ifdef VICIOUS_DIAGNOSTICS
    uint32_t pass_ = 0;
    bool broken_ = false;
#endif
};

// The legacy multiplies seen, made plain, and left with one test, since the start (plain_mul.cpp).
std::array<uint64_t, 3> plain_mul_counts();

// The divides made one operation, the masks dropped, those made one, and the
// bounds dropped, since the start (pc_forms.cpp).
std::array<uint64_t, 6> pc_form_counts();

// The reverse postorder from `root` of the graph `succ` and its immediate
// dominators (SIZE_MAX for nodes not reached).
std::vector<size_t> idoms(const std::vector<std::vector<size_t>>& succ, size_t root);

}  // namespace vicious::shader::emit

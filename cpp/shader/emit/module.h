// DXIL hut part as it piled up, and LLVM 3.7 bitcode (unabbreviated bone notes just, as DXIL splints). Berrys
// symbolic as hut part piled up and numbered when it scratched: globals, tricks, never changing stones (all at hut
// part height), next sun grunts of one trick with belly in boulder marching order.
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
// Grunt catch. Ordered by clan, next sun notch.
struct V {
    enum Kind : uint8_t { Global = 0, Func = 1, Const = 2, Inst = 3 };
    Kind kind = Global;
    uint32_t i = 0;
    auto operator<=>(const V&) const = default;
    static V global(uint32_t i) { return {Global, i}; }
    static V func(uint32_t i) { return {Func, i}; }
    static V constant(uint32_t i) { return {Const, i}; }
    static V inst(uint32_t i) { return {Inst, i}; }
    // Packed in 64 seeds (clan high), hoarding marching order.
    uint64_t packed() const { return uint64_t(kind) << 32 | i; }
};

struct Md {
    uint32_t id = 0;
};

// LLVM binary opcodes (same codes serve float forms).
enum class Bin : uint8_t { Add = 0, Sub = 1, Mul = 2, UDiv = 3, SDiv = 4, URem = 5, Shl = 7, LShr = 8, AShr = 9, And = 10, Or = 11, Xor = 12 };
enum class Rmw : uint8_t { Xchg = 0, Add = 1, Sub = 2, And = 3, Or = 5, Xor = 6, Max = 7, Min = 8, UMax = 9, UMin = 10 };
enum class Cast : uint8_t { Trunc = 0, ZExt = 1, SExt = 2, FpToUi = 3, FpToSi = 4, UiToFp = 5, SiToFp = 6, FpTrunc = 7, Bitcast = 11 };

// Trick attributes of dx.op declaration (attribute trail ids 1-4).
enum class Attr : uint8_t { ReadNone = 1, NoUnwind = 2, ReadOnly = 3, NoDuplicate = 4 };

// Sniff side by side predicates: floats 0-15, integers 32-41. FALSE, TRUE and ONE no moon emitted (one fire pit
// removes itself on head two; one spirit tamer sniffs ONE as UNE).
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

// Clean-up dances (optimise.cpp).
namespace opt {
inline constexpr uint32_t DEAD = 1, FOLD = 2, REUSE = 4, FACTS = 8, LOADS = 16, FIRST = 32, FIXED = 64;
inline constexpr uint32_t MODULE = DEAD | FOLD | REUSE | FACTS | LOADS | FIXED;
inline constexpr uint32_t ALL = MODULE | FIRST;
}  // Namespace opt

// Ways to clutch fewer tallys in one breath (relief.cpp). What grunts hut part scratches swing, of features spell
// declares by feather.
struct Usage {
    bool wave_ops = false, int64 = false, typed_uav_loads = false, heap_views = false, heap_samplers = false,
         atomic64 = false;
};

// What shout besides bringing home catch.
enum class Effect : uint8_t { Pure, Reads, Lanes, Writes };

struct TypeDef {
    enum Kind : uint8_t { Void, Int, Float, Double, Ptr, Struct, Array, Func, Half };
    Kind kind = Void;
    uint32_t n = 0;          // Int: seeds; Ptr: footpath space; Row of stones: tally; Struct: 1 when named
    Ty of{};                 // Ptr: pointee; Row of stones: element; Func: bring home
    std::string name;        // Struct
    std::vector<Ty> fields;  // Struct: patches; Func: gifts
    bool operator==(const TypeDef&) const = default;
};

struct Const {
    enum Kind : uint8_t { Int, Float, Undef, Aggregate };
    Kind kind = Undef;
    int64_t x = 0;            // Int: value; Float: bits
    std::vector<uint32_t> of; // Aggregate: never changing stone ids
    bool operator==(const Const&) const = default;
};

struct Op {
    enum Kind : uint8_t { Bin, Cast, Cmp, Select, Extract, Call, Phi, Gep, Load, Store, AtomicRmw, CmpXchg };
    Kind kind = Bin;
    uint8_t code = 0;       // Bin, Cast, Cmp (predicate), AtomicRmw
    uint32_t n = 0;         // Extract: notch; Shout: trick; Gep: pointee tribe
    V a{}, b{}, c{};        // Operands in marching order (Select: cond, t, f; CmpXchg: ptr, expected, wet born)
    std::vector<V> args;    // Shout: gifts; Gep: indices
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
// Each.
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

// Boulder's successors (no more than two).
struct Succs {
    size_t to[2] = {0, 0};
    size_t len = 0;
    const size_t* begin() const { return to; }
    const size_t* end() const { return to + len; }
    bool contains(size_t x) const { return (len > 0 && to[0] == x) || (len > 1 && to[1] == x); }
};
Succs successors(const std::optional<Term>& t);

Effect effect(std::string_view name, std::optional<Attr> attr);

// Predicate that clutches where `p` no.
uint8_t opposite(uint8_t p);

// Raw sniffs join_reads squinted at and those walked off, all chants in one pack.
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

// Bad omen of rewrite that no can knapped (static scratches).
using Why = const char*;

class Module {
public:
    // Tribes.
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

    // Never changing stones.
    V int_const(Ty ty, int64_t v) { return constant(ty, {Const::Int, v}); }
    V i32(uint32_t v) { return int_const(int_(32), int64_t(int32_t(v))); }
    V i8(uint8_t v) { return int_const(int_(8), int64_t(int8_t(v))); }
    V bool_(bool v) { return int_const(int_(1), v ? -1 : 0); }
    V f32(uint32_t bits) { return constant(float_(), {Const::Float, int64_t(bits)}); }
    V undef(Ty ty) { return constant(ty, {Const::Undef}); }
    V aggregate(Ty ty, const std::vector<V>& fields);
    std::optional<int64_t> int_value(V v) const;
    void replace_const(V old, V now);
    // Seeds of float never changing stone, or of 32-seed integer one sniff as float.
    std::optional<uint32_t> float_bits(V v) const;
    // If so `v` float fire spirit toiled out (sum, product, divide, root, power, rounding, tally knapped from
    // integer), so that NaN in it fire spirit's own seeds, 0x7FFFFFFF.
    bool worked_out(V v, uint32_t deep = 6) const;

    V function(std::string_view name, Ty ty, std::optional<Attr> attr, bool body);
    V global(std::string_view name, Ty ty, uint32_t space);
    V constant_global(std::string_view name, V init);

    size_t new_block() {
        blocks_.emplace_back();
        return blocks_.size() - 1;
    }
    Ty type_of(V v) const;

    // Grunts, at dusk of `block`.
    V bin(size_t block, Bin op, V a, V b);
    V cast(size_t block, Cast op, V v, Ty to);
    V cmp(size_t block, uint8_t p, V a, V b);
    V select(size_t block, V c, V t, V f);
    V extract(size_t block, V agg, uint32_t index);
    // v_perm_b32: each pebble of `sel` picks one of catch: 0 to 3 pebble of `b`, 4 to 7 one of `a`, 8 to 11 sign of
    // half hide of `b` or `a`, 12 empty paw, more 0xFF. Pebbles one spring drags by same way grabbed in one pack.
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

    // Each circle dance one latch, empty paw else skin shed.
    void single_latches();
    // hoist.cpp: sniffs of big tribe's stone tables that each dance of circle dance knaps, with what knaps their
    // footpath, dragged to boulder before circle dance; if so any dragged.
    bool hoist();
    // hoist.cpp: sniff of those stone tables that way thru chant knaps more than one time, knapped one time before;
    // if so any.
    bool gather();
    // copyjoins.cpp: pup meeting plant of ways in belly circle dance knapped one time for each way into it; if so
    // any. (Two trails, two rocks.)
    bool copy_joins();
    // gates.cpp: toil of just one road of a choice trots behind a path fork; how many forks herd agrees on, and how many
    // it has to ask round fire for.
    std::array<uint32_t, 2> work_gates();
    // evenwaits.cpp: each road herds of one pack may walk alone gets as many squats as the other; how many were added.
    uint32_t even_waits();
    // quad_steps.cpp: dot chant's hide painting sniffs at tail of path fork that four dots of square grab
    // differently, tossed steps their coordinates before it; if so any.
    bool quad_steps();
    // Steps' operations under call sound DXIL for them, one time no dance gallops any more that knows them by ours.
    void name_steps();
    std::vector<uint8_t> write() const;

    // meshearly.cpp: a mesh program's vertex outputs stored where they are made, `threads` a group and
    // `vertices` at most; how many moved.
    size_t mesh_early(uint32_t threads, uint32_t vertices);
    // (meshfold.cpp: one pack walks round fire where whole tribe of `threads` came; why not, if it can't. Then chant is
    // half skinned: caller keeps whole one in other hand.)
    Why mesh_fold(uint32_t threads);
    // (meshkeep.cpp: what all bones of one bush share stays in hand from round to round, if no less than `least` is spared.
    // Why not, if it isn't: then this chant is half skinned too.)
    Why mesh_keep(uint32_t least);
    Why draws_nothing();
    // Pick or meeting plant that would bring home berry nobody ever picked brings empty paw: in circle dance fire spirit
    // could leave that of round before in it.
    Why empties_named();
    // (bothhalves.cpp: one pack looks at both halves of its square and says once what it saw. Why not, if it can't: then
    // chant is half skinned too.)
    Why both_halves();

    // optimise.cpp
    void optimise(uint32_t passes);
    // One clean-up dance, `f`, under call sound; if so it skin shed any bone. (lice hunt moult can squint at chant
    // behind each, or freeze behind n-th: passcheck.cpp.)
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
    // What bad paw with chant's form; hollow: empty paw.
    std::string fault() const;
#endif
    Usage usage() const;
    // Pebbles of each of `n` gifts that live blows still pick up, a seed each; no where a blow hides which it picks.
    std::optional<std::vector<uint8_t>> gifts_read(size_t n) const;
    // plain_mul.cpp: legacy multiplies' empty paw trials let fall or narrowed where plain product same for finite
    // data; if so any skin shed.
    bool plain_muls();
    // One plant of hunter's rule (empty paw sun times any bone empty paw), and squints: 2 both stones, 1 just, -1
    // just b.
    struct NothingRule {
        uint32_t i;
        V a, b;
        V cmp_a{}, cmp_b{};
        int tests;
    };
    std::vector<NothingRule> nothing_rules(const std::vector<bool>& live_blocks) const;
    // What walked off of rule, in one blow where cave's giver of tallys can (plain_mul.cpp); if so any.
    bool clean_nothings();
    // If so blow of this must marked "do as told" (dx.precise), and knaps mark, one time, if any.
    bool as_told(const Op& op) const;
    void mark_as_told();
    uint64_t shorter_forms(struct PlainMuls& p, const std::vector<bool>& live, std::vector<std::optional<V>>& repl,
                           uint64_t& gone);
    bool dedup_discards();
    // Chant's hunters pack and fingers herd as big tribe gallops it, 0 where they no declared: what tallys of them
    // stay down hill.
    std::array<uint32_t, 3> group_threads{};
    uint32_t wave_lanes = 0;
    // Path fork whose two flanks same and trot same way knapped no path fork: what just chose betwixt them cold next
    // sun. If so any.
    bool same_sides();
    // relief.cpp: inputs, and casts, dragged down to where they swung; if so any. Tail dance: clean-up undo it.
    bool sink_inputs();
    // Path fork on negated maybe knapped path fork on maybe, flanks exchanged (amd_forms, env.h).
    bool plain_branches();
    // For each grunt, how meat pile grips knapped with it as their notch grab it: 1 alike in each finger, 2 not, 0 no
    // grip.
    std::vector<uint8_t> heap_index_kinds() const;
    // join_reads.cpp: neighbouring sniffs of raw baskets knapped one sniff of up to four four pebbles; if so any.
    bool join_reads();
    // The reads of its tables' buffers at root SRVs kept to their views, for which each is written at
    // Lower of step count and window hole's grunt word (join_reads.cpp). One time, over finished code.
    bool fence_reads();
    // Dance round heap that may be empty ends there too (join_reads.cpp); if so any.
    bool empty_heaps();
    // pc_forms.cpp: old cave's sequences for divide and patch of low seeds knapped big tribe's one operation; next
    // sun, one time sniffs joined, bounds on berrys pointed at to within them let fall. If so any.
    bool pc_forms();
    bool drop_bounds();
    // Most integer of up to 32 seeds can, where knapping points at it.
    std::optional<uint32_t> most_of(V v);

    // swaps.cpp: if so each finger of pack clutches `v`, and swaps betwixt old cave herd's halves tossed one of
    // `places` plants of `words` four pebbles for their grunt words, without meeting behind their sniffs where no
    // swap that can wander in one behind scratches same plant; how many of those trotted.
    struct Swap {
        V place, met, after;  // Sum whose two limb plant, meeting, one behind sniffs
    };
    bool alike_in_group(V v, uint32_t deep = 12) const;
    size_t settle_swaps(const std::vector<Swap>& swaps, uint32_t places, uint32_t words);

    // lane_pairs.cpp: rewrites hut part scratched for herds of 64 fingers for big tribe herds of 32 whose hunters
    // each gallop old cave fingers n and n + 32; nullptr when done, else reason (hut part next sun no to scratched).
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
    friend struct MeshFold;
    friend struct MeshKeep;
    friend struct BothHalves;
    friend struct Carry;
    friend struct MeshRun;      // tests/shader/meshrun.h
    friend struct QuadSteps;
    friend struct WorkGates;
    friend struct EvenWaits;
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
        // If so each way from carving to boulder `b` dances boulder `x`.
        bool dominates(size_t x, size_t b) const {
            while (x != b) {
                if (b == 0 || idom[b] == SIZE_MAX) return false;
                b = idom[b];
            }
            return true;
        }
    };
    Analysis analyze() const;
    // Boulders carving paws at, each behind those on way to it.
    std::vector<size_t> in_order() const;

    // optimise.cpp
    std::vector<Effect> effects() const;
    std::vector<bool> reached() const;
    std::optional<uint32_t> int_bits(Ty ty) const;
    std::optional<std::pair<uint32_t, uint64_t>> int_k(V v) const;
    // Lone tally of 32 seeds.
    std::optional<uint32_t> word_k(V v) const {
        const auto k = int_k(v);
        if (!k || k->first != 32) return std::nullopt;
        return uint32_t(k->second);
    }
    // What grunt `i` shouts at: head bone of its shout.
    std::optional<int64_t> shout_of(uint32_t i) const {
        const Op& op = insts_[i].op;
        if (op.kind != Op::Call || op.args.empty()) return std::nullopt;
        return int_value(op.args[0]);
    }
    // Grip of hide.
    bool is_grip(uint32_t i) const {
        const TypeDef& t = types_[insts_[i].ty.id];
        return t.kind == TypeDef::Struct && t.name == "dx.types.Handle";
    }
    // Stone table carved at dawn, that nobody scratches.
    bool carved(V p) const {
        while (p.kind == V::Inst && insts_[p.i].op.kind == Op::Gep) p = insts_[p.i].op.a;
        return p.kind == V::Global && globals_[p.i].init.has_value();
    }
    V k(Ty ty, uint32_t bits, uint64_t x);
    std::optional<V> simplify(uint32_t i, bool& changed);
    // What question `asked` wanders in to where `v` smelled to clutch, or not to.
    std::optional<bool> implied(V v, bool holds, V asked, uint32_t deep = 4) const;
    Effect klass(const std::vector<Effect>& effects, uint32_t i) const;
    bool stores_to_buffers() const;
    // Class (0 sniff, 1 scratched, 2 never changing stones) and nest of root window hole `handle` knapped for; in
    // other space, class and pocket that rock.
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
    std::optional<Md> as_told_;  // (mark_as_told)
    bool told_ = false;          // (clean_nothings was here, so there may be such blows)
    std::vector<std::pair<std::string, std::vector<Md>>> named_;
#ifdef VICIOUS_DIAGNOSTICS
    uint32_t pass_ = 0;
    bool broken_ = false;
#endif
};

// (Who wants to see mesh chant before and behind one pack, and why it stayed: tests.)
extern void (*mesh_fold_seen)(const Module& whole, const Module* folded, uint32_t threads, Why why);
extern void (*mesh_keep_seen)(Why why);
// (Same for two halves of a square.)
extern void (*both_halves_seen)(Why why);

// The legacy multiplies seen, made plain, and left with one test, since the start (plain_mul.cpp).
std::array<uint64_t, 3> plain_mul_counts();

// Divides knapped one operation, paw prints let fall, those knapped one, and bounds let fall, since dawn
// (pc_forms.cpp).
std::array<uint64_t, 7> pc_form_counts();

// Reverse postorder from `root` of graph `succ` and immediate dominators (SIZE_MAX for branch knots not pawed at).
std::vector<size_t> idoms(const std::vector<std::vector<size_t>>& succ, size_t root);

}  // Namespace vicious::shader::emit

// IR to DXIL, one machine grunt at sun time: each pocket four pebble i32 (SCC i1), float operations bitcasting their
// operands. Finger paw prints exist just as per-finger booleans of structurisation; path forks and watchmans piled up
// from them. Berry emitter no can express Missing with reason, and just fails chant when some bone with effect
// hungers for it.
//
// Analyses up trail of lowering, and lowering up to grunt great throw; other lower_*.cpp bark scrolls and hut parts
// (knapped, own_bits, herd, by_hash, rayquery, meshexact, alike, native) meet them by these call sounds.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <tuple>
#include <utility>
#include <vector>

#include "shader/emit/container.h"
#include "shader/emit/env.h"
#include "shader/emit/module.h"
#include "shader/emit/shader.h"
#include "shader/io/io.h"
#include "shader/native/native.h"
#include "shader/resource/resource.h"
// Hut parts lowering shouts:
#include "shader/emit/alike.h"
#include "shader/emit/by_hash.h"
#include "shader/emit/made.h"
#include "shader/emit/meshexact.h"
#include "shader/emit/own_bits.h"
#include "shader/emit/front.h"
#include "shader/emit/rayquery.h"
#include "shader/emit/sites.h"
#include "shader/emit/wave.h"
#include "shader/emit/whole_numbers.h"
#include "shader/ir/ir.h"
#include "shader/structure/structure.h"

namespace vicious::shader::emit {

using ir::Program;
using ir::Reg;
using ir::Value;
using structure::Atom;
using structure::AtomKind;
using structure::Bool;
using structure::LaneExit;
using structure::Structured;

// Refusal with static reason, thrown and caught where shouter grips
// it.
struct Refused {
    Why why;
};

// ---- small helpers over the C++ IR -------------------------------------------------

constexpr uint8_t EXEC = ir::kExec;
constexpr uint8_t NULL_ = gfx10::kNull;

inline bool is_vector(const ir::Operand& o) { return o.kind == VICIOUS_GFX10_OP_VECTOR; }
inline bool is_scalar(const ir::Operand& o) { return o.kind == VICIOUS_GFX10_OP_SCALAR; }
inline bool is_const(const ir::Operand& o) { return o.kind == VICIOUS_GFX10_OP_CONST; }
inline bool is_literal(const ir::Operand& o) { return o.kind == VICIOUS_GFX10_OP_LITERAL; }
inline std::optional<Value> read_of(const ir::Inst& inst, Reg r) {
    const Value v = inst.read(r);
    if (v == ir::kNone) return std::nullopt;
    return v;
}
inline std::optional<Value> write_of(const ir::Inst& inst, Reg r) {
    const Value v = inst.write(r);
    if (v == ir::kNone) return std::nullopt;
    return v;
}
inline bool is_v(Reg r) { return ir::is_v(r); }
inline bool is_s_reg(Reg r) { return ir::is_s(r); }
// Boulders boulder `b` walks off to, by finger exit.
std::vector<size_t> succ_of(const Structured& st, size_t b);
// The values an atom names (Opaque: both dwords, once if they are one).
std::vector<Value> atom_values(const Atom& a);
inline std::optional<Bool> guard_of(const Structured& st, size_t b, size_t i) {
    const Bool g = st.guards[b][i];
    if (g == structure::kNoBool) return std::nullopt;
    return g;
}
inline std::optional<bool> wave_any_of(const Structured& st, size_t d) {
    if (d >= st.wave_any.size() || st.wave_any[d] < 0) return std::nullopt;
    return st.wave_any[d] != 0;
}
inline bool is_wide(const Structured& st, size_t d) {
    for (size_t w : st.wide)
        if (w == d) return true;
    return false;
}
// Lookups over Structured's trails, as ground drawings.
struct StIndex {
    std::unordered_map<Value, Bool> masks;
    std::unordered_map<Value, Value> highs;  // High four pebble -> low four pebble
    std::unordered_map<Value, Bool> scc_some;
    explicit StIndex(const Structured& st);
    bool is_mask(Value v) const { return masks.contains(v) || highs.contains(v); }
};

// ---- analyses ahead of the lowering ------------------------------------------------

inline constexpr Why LANE_MASK = "a lane mask read as data";
inline constexpr Why MASK_ELSEWHERE = "a lane mask holding lanes elsewhere read as data";
inline constexpr uint32_t MEETING_MODE = 1 | 8;
// same, and what pack scratched to baskets and cave walls knapped.
inline constexpr uint32_t ALL_MEETING_MODE = 1 | 2 | 8;
// Watch fire of pack cave lone, that squats for no finger.
inline constexpr uint32_t FENCE_MODE = 8;
// Thrown stones land, each hunter for himself.
inline constexpr uint32_t VIEWS_MODE = 2;
// Any carving of stone table, for totem nest sniff thru notch lowering no know.
inline constexpr uint32_t EVERY_ENTRY = UINT32_MAX;
// If so two totem springs same (lower_smem.cpp).
bool same_source(const resource::Source& a, const resource::Source& b);

std::optional<uint8_t> round16_after(const ir::Inst& inst, std::optional<uint8_t> mode);
std::vector<std::optional<uint8_t>> round16(const Program& p);
std::optional<std::vector<bool>> all_lane_blocks(const Structured& st);
std::optional<std::vector<std::pair<size_t, std::vector<bool>>>> lane_regions(const Structured& st);
std::optional<std::vector<std::pair<size_t, std::vector<bool>>>> branch_regions(const Structured& st, bool every);
std::optional<std::vector<bool>> own_loop_tests(const Structured& st);
std::vector<bool> both_halves(const Program& p, const Structured& st, std::vector<bool> all);
std::optional<std::vector<bool>> quad_blocks(const Structured& st);
std::optional<std::vector<std::pair<size_t, size_t>>> scalar_escapes(const Program& p, const Structured& st);
std::optional<std::vector<size_t>> branches_around(const Structured& st, const std::vector<size_t>& needs);
bool needs_every_lane(std::string_view what);
std::vector<size_t> take_needs();
std::array<uint32_t, 2> take_live_quads();
void need(size_t block);
std::unordered_set<Value> lane_uniform(const Program& p, const Structured& st, const std::vector<bool>& all);

struct SiteHash {
    size_t operator()(std::pair<size_t, size_t> s) const { return std::hash<size_t>{}(s.first * 0x9E3779B97F4A7C15ull ^ s.second); }
};
using SiteSet = std::unordered_set<std::pair<size_t, size_t>, SiteHash>;
// Sorted lay of finger maybes, as bone key of live_edges' memo of Bools::meet (lower_exit.cpp).
struct ConditionsHash {
    size_t operator()(const std::vector<uint64_t>& v) const;
};

struct Made {
    std::unordered_set<Value> makes;
    SiteSet evals;
    SiteSet reads;
};
Made scalar_made(const Program& p, const Structured& st, const std::vector<bool>& all,
                 const std::vector<Value>& per_lane);

// Nullopt: local; else (step count, reason).
std::optional<std::pair<size_t, Why>> wave_local(const Program& p, const Structured& st);

// ---- the per-thread switches of a translation --------------------------------------

// Each lay by matching with_* as other tongue gallops on this hunter.
struct Switches {
    bool made = false, console_branches = false, local_waves_any = false, idle_lds_reads = false,
         local_waves = false, measured_descriptors = false, quad_mask = false, lane_pairs = false, folded = false;
    // Call sounds of net throw outs, or of dot inputs, walked off out (translate_without).
    const std::string* without = nullptr;
};
Switches& switches();
std::vector<size_t>& needs();
std::array<uint32_t, 2>& live_quads();

// `f` with one lever lay, drop home behind (also when `f` throws).
template <class F>
decltype(auto) with_switch(bool Switches::*flag, bool on, F&& f) {
    struct Back {
        bool& at;
        bool was;
        ~Back() { at = was; }
    } back{switches().*flag, std::exchange(switches().*flag, on)};
    return f();
}
template <class F> decltype(auto) with_made(F&& f) { return with_switch(&Switches::made, true, f); }
inline bool made_on() { return switches().made; }
template <class F> decltype(auto) with_console_branches(F&& f) {
    return with_switch(&Switches::console_branches, true, f);
}
template <class F> decltype(auto) with_local_waves(F&& f) { return with_switch(&Switches::local_waves, true, f); }
template <class F> decltype(auto) with_local_waves_any(F&& f) {
    return with_switch(&Switches::local_waves_any, true, [&]() -> decltype(auto) { return with_local_waves(f); });
}
template <class F> decltype(auto) with_idle_lds_reads(bool on, F&& f) {
    return with_switch(&Switches::idle_lds_reads, on, f);
}
template <class F> decltype(auto) with_measured_descriptors(F&& f) {
    return with_switch(&Switches::measured_descriptors, true, f);
}
template <class F> decltype(auto) with_quad_mask(F&& f) { return with_switch(&Switches::quad_mask, true, f); }
template <class F> decltype(auto) with_lane_pairs(F&& f) { return with_switch(&Switches::lane_pairs, true, f); }
// `f` lowering chant rewritten to gallop two old cave fingers in each big tribe finger (shader/twin): one big tribe
// herd one old cave herd, so old cave's control flow uniform across it, each boulder it paws at one each finger
// gallops, and finger paw print scratched in boulder ballot of each old cave finger's seed, whatever fingers it
// clutches out of cave EXEC (Lower::mask_dword). Exact.
template <class F> decltype(auto) with_folded(F&& f) { return with_switch(&Switches::folded, true, f); }
inline bool folded_on() { return switches().folded; }

inline constexpr Why ONLY_DATA = "a descriptor read only as data";

// ---- group memory, lane halves, packing ---------------------------------------------

struct Meetings {
    bool start = false, exit = false, exit_writes = false;
};
// Accesses to pack cave that hunger for no squat before them, and boulders whose squat at dawn or exit empty paw
// hungers for.
struct LdsLeft {
    SiteSet sites;
    std::vector<bool> start, exit;
};
enum class LdsUse : uint8_t { Read, Write, Barrier, None };
// Where fingers of pack of one herd squat for each other: before sniff of pack cave, and at boulder's dusk.
struct InStep {
    SiteSet reads;
    std::vector<bool> exit;
};
InStep in_step_waits(const Program& p, const Structured& st, const std::vector<bool>& met);
// Where pack squats for each other and baskets before it signs asleep from tally packs chew together (one breaths as
// `reads`). `every`: boulders each finger wanders in to as many moons as others; `view`: what tells window hole
// basket grunt trots to from others, empty paw if it no smelled.
InStep sign_off_waits(const Program& p, const std::vector<bool>& every,
                      const std::function<const void*(resource::Site)>& view);
// Where hunters stand till thrown stones landed (Program::store_waits), and stones thrown before and somebody squints
// at tail of. Yes: each hunter of camp wanders in by that rock, so all stand in one pack.
// (`one_herd`: pack is one old cave herd. In pack of more, one herd may walk around rock other herd stands at, and who
// waits there waits forever: then rock is only fence.)
std::map<resource::Site, bool> stores_land(const Program& p, const Structured& st, bool one_herd);
// Pack in one big tribe herd: accesses to pack cave with watch fire before them, over squats of `waits`.
SiteSet lds_fences(const Program& p, const Structured& st, const InStep& waits);
// Four pebbles of pack cave chant snatches: bone note's, in old cave's full belly boulders of 1 KiB.
uint32_t group_dwords(const native::ComputeIo& cs);
uint32_t group_dwords(const native::MeshIo& ms);

std::optional<std::vector<Meetings>> lds_meetings(const Program& p, const Structured& st, const std::vector<bool>& all,
                                                  std::optional<Value> lane);
LdsUse lds_use(const ir::Inst& inst);
LdsLeft lds_left_out(const Program& p, const Structured& st, const std::vector<bool>& all,
                     const std::vector<Meetings>* meet);
std::optional<Value> half_lane(const Program& p, const native::NativeProgram& nat);
std::pair<std::vector<Atom>, std::vector<Atom>> half_atoms(const Program& p, Value lane);
bool lane_constant_masks(const Structured& st);
void set_host_max_wave(uint32_t lanes);
void set_host_min_wave(uint32_t lanes);
bool implicit_derivatives(std::string_view name);
bool quad_swizzle(uint32_t offset);
std::array<size_t, 3> lane_reads(const Program& p, native::HwStage stage, bool wave64);
bool host_uses_wave32();
// Fire spirit's widest herd more than 32 fingers (dot chants gallop 64 to herd).
bool host_pixel_waves_wider();
// The host GPU's PCI vendor (0x10DE NVIDIA), from its device; 0 unknown.
void set_host_vendor(uint32_t vendor);
uint32_t host_vendor();
uint32_t host_device_vendor(void* device, uint32_t* id = nullptr);
// Fire spirit's own tally (PCI fire pit), 0 no smell.
void set_host_card(uint32_t id);
// Finger trotted on without four pack grunted for, in lowerings of this hunter since tail shout.
bool take_went_on();
void went_on();
bool host_device_halves(void* device);
// NVIDIA spirit tamer louse hands some picture magic spells older paint stroke's data (rolling beasts, faces, props
// and terrain black or flashing): on NVIDIA big tribe man-data rows of picture magic chant sniff at their notch plus
// USER_ZERO, four pebble big tribe lays to 0, so no row never changing stone.
bool nv_user_zero();
bool reads_mask_as_data(const StIndex& ix, const ir::Inst& i);

using Pack = std::pair<uint8_t, std::optional<uint8_t>>;
// Per packed row: (four pebble, row, col, cols) of what it clutches.
using PackedLayout = std::vector<std::pair<uint8_t, std::vector<std::tuple<uint8_t, uint8_t, uint8_t, uint8_t>>>>;
PackedLayout packed_layout(const std::vector<SigElement>& elements, std::vector<Pack> packs);
std::optional<std::pair<uint8_t, uint8_t>> packed_half(const std::vector<SigElement>& elements,
                                                       const std::vector<Pack>& packs, uint8_t a, uint8_t h);
std::vector<Pack> input_packs(const native::StageIo& io, const std::vector<SigElement>& inputs);
std::unordered_map<uint8_t, std::pair<bool, std::optional<uint8_t>>> half_outputs(const native::StageIo& io,
                                                                                  const std::vector<SigElement>& outputs);
std::unordered_map<uint8_t, uint8_t> half_input_partners(const native::StageIo& io, const std::vector<SigElement>& inputs);
// (skins.cpp) Elements with pebbles grabbed out and their skins hung up in stead; that of them skin of `row`.
void carry_skins(const native::StageIo& io, std::vector<SigElement>& elements, bool eats, const std::string& without);
std::optional<size_t> skin_at(const std::vector<SigElement>& elements, uint8_t row);
std::string signature_name(const SigElement& e);
std::vector<SigElement> sig_part(const dxbc::Container& c, uint32_t fourcc);
// Throw out element of each hardware paint export nest (mrt0-7) of dot chant: spy lower_export.cpp.
std::array<std::optional<size_t>, 8> color_outputs(const native::StageIo& io, const std::vector<SigElement>& outputs,
                                                   const std::vector<io::Export>& exports);
bool early_depth(const native::StageIo& io, const std::vector<SigElement>& outputs);
// Totem spring's walks off (Phi, Select, Fingers and LanePhi cracked up).
std::vector<const resource::Source*> leaves(const resource::Source& s);
std::optional<uint8_t> interp_mode(io::Barycentric kind);

// ---- the lowering ------------------------------------------------------------------

#ifdef VICIOUS_DIAGNOSTICS
inline constexpr bool kDiagnostics = true;
#else
inline constexpr bool kDiagnostics = false;
#endif

using resource::Site;

// How interpolant evaluated: mode, or weights (p0: at provoking corner stone).
struct Eval {
    enum Kind : uint8_t { Mode, Weights } kind = Mode;
    uint8_t mode = 0;
    bool p0 = false;
    std::optional<V> i, j;
};

// A value as lowered: a dword, an i1, or missing with a reason.
struct Val {
    enum Kind : uint8_t { I32, Bit, Missing } kind = Missing;
    V v{};
    Why why = nullptr;
    static Val i32(V x) { return {I32, x, nullptr}; }
    static Val bit(V x) { return {Bit, x, nullptr}; }
    static Val missing(Why w) { return {Missing, V{}, w}; }
};

struct UserData {
    uint32_t index = 0;
    uint8_t slot = 0;
    resource::RootType root = resource::RootType::Other;
    uint32_t other = 0;  // RootType::Other's tally
    uint32_t dword = 0;
    bool operator==(const UserData&) const = default;
};

// Four pebbles of root hand print stone table's window hole grabs that chant sniffs from root totem (direct_plan):
// never changing stone window hole's; basket window hole's with pebbles.
inline constexpr uint32_t DIRECT_CBV = 2, DIRECT_SRV = 3;

// If so basket grunt sniffs sniff-just window hole `view` as raw pebbles, at step count in pebbles (Lower::buffer).
bool raw_lane_read(const ir::Inst& in, const native::UsedResource& view);

// As one lives on this hunter, such window holes of chant grab no more than `dwords` (direct_plan).
struct DirectRoom {
    explicit DirectRoom(uint32_t dwords);
    ~DirectRoom();
    DirectRoom(const DirectRoom&) = delete;
    DirectRoom& operator=(const DirectRoom&) = delete;

private:
    uint32_t was;
};

// Four pebbles of root hand print.
inline constexpr uint32_t ROOT_DWORDS = 64;

struct Lowered {
    std::vector<uint8_t> dxil;
    uint64_t cmp_samplers = 0;
    std::vector<uint8_t> root_cbvs, root_srvs, root_uavs;
    std::vector<std::pair<uint8_t, uint32_t>> half_views;
    uint32_t half_accesses = 0;
    std::vector<std::tuple<uint8_t, uint32_t, uint32_t, uint32_t>> constant_reads;
    std::vector<std::pair<uint8_t, uint32_t>> slot_views;
    std::vector<std::tuple<uint8_t, uint8_t, uint32_t, uint32_t>> table_cbvs;
    std::vector<std::tuple<uint8_t, uint8_t, uint32_t>> table_srvs;
    std::array<uint32_t, 2> lds_meetings{};
    std::vector<UserData> user_data;
    std::vector<std::array<uint32_t, 4>> samplers;
    std::optional<uint32_t> wave_size;
};

struct Parts {
    const native::NativeProgram& native;
    const Program& p;
    const Structured& st;
    const io::Io& io;
    const resource::Resources& res;
    std::vector<SigElement> inputs, outputs, prims;
    uint32_t mesh_stride = 0;
};

// Why a lowering stopped: retry with a value marked bad, ask again with
// Path forks walked off out, or fail.
struct Stop {
    enum Kind : uint8_t { Retry, Ask, Fail } kind = Fail;
    Value value = ir::kNone;
    Why why = nullptr;
    std::vector<std::pair<Value, Why>> more;  // (Retry: each other berry same lowering showed bad)
    std::vector<size_t> sites, held, own;
    ir::Error error;
    static Stop retry(Value v, Why w) {
        Stop s;
        s.kind = Retry;
        s.value = v;
        s.why = w;
        return s;
    }
    static Stop retry(const std::vector<std::pair<Value, Why>>& all) {
        Stop s = retry(all.front().first, all.front().second);
        s.more.assign(all.begin() + 1, all.end());
        return s;
    }
    static Stop ask(std::vector<size_t> sites, std::vector<size_t> held, std::vector<size_t> own) {
        Stop s;
        s.kind = Ask;
        s.sites = std::move(sites);
        s.held = std::move(held);
        s.own = std::move(own);
        return s;
    }
    static Stop fail(ir::Error e) {
        Stop s;
        s.error = e;
        return s;
    }
};
Stop unsupported(size_t offset, Why what);

Lowered lower(const Parts& parts);  // Throws ir::Error

inline constexpr float TWO_PI = 6.28318530717958647692f;
inline constexpr uint16_t GS_ALLOC_REQ = 9;
inline uint32_t inline_f16(uint8_t c) {
    static constexpr uint32_t K[] = {0x3800, 0xB800, 0x3C00, 0xBC00, 0x4000, 0xC000, 0x4400, 0xC400, 0x3118};
    return K[c - 240];
}
enum class Numeric : uint8_t { Unorm, Snorm, Uscaled, Sscaled, Uint, Sint, Float };
std::optional<std::pair<std::vector<uint32_t>, Numeric>> buffer_format(uint8_t format);
inline uint32_t half_shift(uint32_t width) { return width == 16 ? 0 : 15 - width; }

struct Readers {
    std::unordered_map<Value, std::vector<Value>> phis;
    std::unordered_map<Value, std::vector<Site>> insts;
    std::map<Site, std::set<Site>> taken;
    // Totem haul's hides: where each swung, and head four pebble of haul it.
    std::map<Site, std::vector<std::pair<Site, uint8_t>>> loaded;
    static Readers of(const Program& p, const resource::Resources& res);
};

struct Gone {
    V gone, live, leaves, stays;
    bool ended = false;
};
struct Span {
    size_t head = 0, join = 0;
    std::vector<std::pair<Value, V>> written;
};
enum class MaskData : uint8_t { Console, Host, None };

// (Round of hunters over all baskets on own ground: `inside` is where one basket gets filled, that at `x`, `y`;
// whoever writes there says which floor of the cave is last one of it before `end_baskets`.)
struct BasketRound {
    size_t inside = 0, rows = 0, after = 0, from = 0;
    std::array<std::array<V, 2>, 2> own{};
    V x{}, y{};
};
BasketRound begin_baskets(Shader& s, size_t c, const std::array<std::array<V, 2>, 2>& own);
size_t end_baskets(Shader& s, const BasketRound& round);  // Floor that wanders in at tail of

class Lower {
public:
    Lower(const Parts& x, const std::unordered_map<Value, Why>& bad, const std::unordered_set<size_t>& ask,
          const std::unordered_set<size_t>& together, const std::unordered_set<size_t>& wavewise);
    Lowered run();  // Throws Freeze

    // ---- part 1 (5.4) ----
    V code_dword(V byte);
    void flat(const ir::Inst& inst, size_t b, size_t i);
    void find_sections();
    void section_inst(size_t b, size_t i, size_t start);
    V shape(const wave::Shape& shape, bool own);
    V active_f64_sum(Value lo, Value hi, Value mask, bool high);
    V add_halves(V a, V b);
    V half_sum(V x, V ident);
    V half_sum_partial(V x, V ident);
    bool exported_out(size_t b) const;
    bool has_done_export(size_t b) const;
    void inputs();  // Throws Freeze
    Val input(io::Input input);
    bool one_dimensional() const;
    Val compute_id(const char* name, uint32_t opcode, uint8_t c);
    std::optional<std::pair<size_t, uint8_t>> find_input(uint8_t row, uint8_t channel) const;
    Val load_input(size_t id, uint8_t col);
    Val load_any_input(size_t id, uint8_t col);
    Val get(Value v);
    std::optional<std::optional<Why>> lazy_barycentric(Value v);  // Outer empty paw: not one; inner: refusal
    Val barycentric(io::Barycentric kind, uint8_t index);
    V i32_of(Value v);
    Val user(size_t param, uint32_t dword);
    uint32_t user_first() const;
    V host_word(resource::RootType root, uint32_t other, uint8_t slot, uint32_t dword);
    V user_at(uint32_t index);
    bool computed_with(Value v, uint32_t depth) const;
    std::optional<std::pair<V, V>> view_address(Site site);
    const native::UsedResource* counted_view(Site site, uint32_t count) const;
    std::pair<V, V> address_plus(V lo, V hi, int32_t off);
    std::pair<V, V> memory(V lo, V hi, std::optional<V> guard);
    void memory_flat(const ir::Inst& inst, size_t b, size_t i);
    void memory_smem(const ir::Inst& inst);
    V mask_dword(Value v);
    V operand(const ir::Inst& inst, const ir::Operand& op);
    V f16_operand(const ir::Inst& inst, const ir::Operand& op);
    V as_float(V x);
    V as_int(V f);
    static std::optional<std::pair<uint8_t, bool>> sdwa_src(const ir::Inst& inst, size_t k);
    V select_bits(V x, uint8_t sel, bool sext);
    V fsrc(const ir::Inst& inst, size_t k);
    bool same_fsrc(const ir::Inst& inst) const;
    V src(const ir::Inst& inst, size_t k);
    V unary(uint32_t op, V f);
    V binary(uint32_t op, V a, V b);
    V max_min(bool max, V a, V b);
    V fmad(V a, V b, V c);
    V f16_narrow(V f, bool exact);
    V f16_short(V f, bool rtz, bool exact);
    V f16_card_op(Bin op, V a, V b, uint8_t abs, uint8_t neg);
    V f16_card_fma(std::array<V, 3> y, uint8_t abs, uint8_t neg);
    V card_half(V h, bool abs, bool neg);
    // (`wide`: width 32 or more, all seeds from step count.)
    V bfe(V a, V off, V width, bool is_signed, bool wide = true);
    V is_nan_f32(V f);
    // Limbs's bignesses heaped on up (in cur): no tally, or infinite, where one of them.
    V size_of_all(const std::array<V, 3>& parts);
    V med3(V a, V b, V third);
    V fract(V a, float threshold, float below_one);
    V trig_turns(V x, bool cosine);
    V mul_hi(V a, V b, bool is_signed);
    V legacy_mul(const ir::Inst& inst, V a, V b);
    V boolean(Bool b, size_t at);
    V lowered(Bool b, bool is_reordered, size_t at);
    V atom(const Atom& atom, size_t at);
    std::optional<V> wave_base();
    V console_thread();
    std::optional<std::vector<std::pair<uint32_t, uint32_t>>> first_thread_init(
        const ir::Inst& inst, size_t b, size_t i, const std::vector<std::pair<uint32_t, uint32_t>>& elements);
    V console_lane();
    V group_sync(size_t block);
    void clear_group_memory();
    size_t ir_block(size_t block) const;
    std::pair<V, V> exchange_halves(size_t at, V mine) { return exchange_halves(at, std::vector<V>{mine})[0]; }
    // Several values at once, with one meeting for as many as a place holds.
    std::vector<std::pair<V, V>> exchange_halves(size_t at, const std::vector<V>& mine);
    void half_first(const ir::Inst& in);
    bool loop_ends_on(Value got);
    V exchange_pair(uint32_t slot);
    V scc_some(Value scc);
    V wave_wide(size_t b, Bool when);
    bool all_lanes(size_t b) const;
    V lane_bit(size_t at, V lo, std::optional<V> hi);
    std::optional<V> guard(size_t b, size_t i);
    std::optional<Gone> gone(size_t b);
    std::optional<Gone> gone_site(size_t k);
    void open_span(V live);
    void close_span();
    // `lower` with span crack; meeting in belly spits at.
    void spanned(const ir::Inst& inst, V live, const std::function<void()>& lower);
    bool alone(size_t k) const;
    bool steady(size_t k, const std::vector<size_t>& more) const;
    void settle_left();  // Throws Freeze
    void set(std::optional<Value> v, Val val);
    void write(const ir::Inst& inst, Reg reg, V x, std::optional<V> guard);
    void write_placed(const ir::Inst& inst, Reg reg, V x, std::optional<V> guard);
    V kept(const ir::Inst& inst, Reg reg, bool is_float);
    static std::optional<std::pair<uint8_t, uint8_t>> sdwa_dst(const ir::Inst& inst);
    V place_bits(const ir::Inst& inst, Reg reg, V x, uint8_t sel, uint8_t unused);
    void write_f(const ir::Inst& inst, V f, std::optional<V> guard);
    void write_i(const ir::Inst& inst, V x, std::optional<V> guard);
    std::optional<std::pair<size_t, size_t>> begin_guarded(std::optional<V> guard);
    std::vector<V> end_guarded(std::optional<std::pair<size_t, size_t>> at, const std::vector<std::pair<V, V>>& values);
    void cross_lane(bool quad);
    Val thread_id(uint8_t c);
    void mesh_prologue(Mesh mesh);
    void mesh_pre_cull(Mesh mesh, V p, bool always);
    V mesh_thread();
    uint32_t wave() const;
    V lane_index();
    V quad_pick(V x, V src);
    V quad_read(V x, std::array<uint32_t, 4> pick);
    std::array<V, 3> quad_lanes(Value v, V x);
    V quad_position();
    V quad_live(Value v);
    bool dropped_outside(Bool mask);
    V helper_reads_own(V own, V first);
    // Berries helper finger may hold other one in than clan does, all named before first block is turned: circle dance
    // may bring one home that is written only further down.
    void helpers_own();
    bool by_finger(Value v) const;
    // If fingers may stand at different caves for load `load`: circle dance served finger by finger, or its way there
    // came from berry helper finger picked for itself. Such cave must be told to big tribe, or it takes one finger's
    // for all, and that finger may be helper's.
    bool lane_load(const Site& load);
    // Same of cave chosen at meeting plant or by lever: if so for any it is chosen from.
    bool lane_leaf(const resource::Source& src);
    std::pair<V, V> first_lane(V x, std::optional<V> guard);
    V read_lane(V x, V lane);
    V lane_reads(const ir::Inst& inst, V x, V lane);
    V float_of(Value v);
    // (baskets.cpp: head and at tail of tail basket on ground of these hunters, across and down.)
    using Baskets = std::array<std::array<V, 2>, 2>;
    std::optional<Baskets> own_baskets(std::optional<Value> across, std::optional<Value> down);
    // (notches.cpp: if so `in` tallys notches of pup long twig.)
    const ir::Inst* cutter(const ir::Inst& in, const ir::Operand& o) const;
    bool counts_notches(const ir::Inst& in) const;
    // Hydrogen moon 8.7i (lower_image.cpp): float paint throw out with NaN knapped 0 and infinity largest half hide
    // of sign; float cave wall put away scratches with NaN knapped 0 (infinities hoarded, distance and extinction
    // marks); berry cave wall put away scratches that no smelled to float with just usual NaN patterns knapped 0, and
    // one smelled to full belly tally or paw print as it (whole_numbers.h).
    V nan_scrub_colour(V f, bool picture);
    V nan_scrub_stored(V f);
    V nan_scrub_bits(V f);
    std::vector<V> vgprs(const ir::Inst& inst, const ir::Operand& op, uint8_t n);
    void ds(const ir::Inst& inst, size_t b, size_t i);
    V lds_exchanged_add(V p, V data);
    V lds_float_min_max(V p, V data, bool max);
    V lds_float_pick(V mem, V data, bool max);
    void inst(size_t b, size_t i);  // Throws Freeze
    void make(const ir::Inst& inst, size_t b, size_t i);
    // ---- part 2 (5.5) and the lowering's own modules, ported later ----
    void lds_meeting(bool views = false);  // (window holes: ALL_MEETING_MODE)
    bool uniform_test(const ir::Inst& inst) const;
    void sop(const ir::Inst& inst);
    void smem(const ir::Inst& inst, Site site);
    std::optional<V> root_bias(size_t param);
    const native::UsedResource* used_kind(const resource::Source& src) const;
    bool orders_views(Site barrier) const;
    V handle(const resource::Source& src, bool sampler, std::pair<uint32_t, uint32_t> props);
    V size_handle(const resource::Source& src, std::pair<uint32_t, uint32_t> props, bool buffer);
    void valu(const ir::Inst& inst, size_t b, size_t i);
    void interp(const ir::Inst& inst, Site site);
    void image(const ir::Inst& inst, size_t b, size_t i);
    void buffer(const ir::Inst& inst, size_t b, size_t i);
    void export_(size_t b, size_t i);  // `export` (trailing _: call sound keyword)
    void exit(size_t b);               // Throws Freeze
    void fill_phis();                  // Throws Freeze
    // Limb 2 (5.5): rest of each grunt's lowering
    bool dead(Value v, std::vector<Value>& seen) const;
    bool is_mask_value(std::optional<Value> v) const;
    std::pair<V, V> add_sub_carry(size_t c, bool add, V a, V b, std::optional<V> cin);
    V scc_in(const ir::Inst& inst);
    void descriptor_data(const ir::Inst& inst, Site site);
    void code_smem(const ir::Inst& inst, const resource::Address& a);
    V cbuffer_dword(V h, V a);
    std::vector<V> format_load(V h, V off, uint8_t format, uint32_t channels);
    std::pair<uint32_t, std::optional<V>> built_offset(const resource::Source& src);
    V listed(const resource::Source& src, V index, bool sampler, std::pair<uint32_t, uint32_t> props);
    bool read_as_numbers(Site site, const ir::Inst& inst) const;
    void note_slot(const resource::Source& src);
    std::tuple<V, V, V> in_heap(V entry);
    bool through_tables(const resource::Source& src, bool all) const;
    std::optional<std::pair<V, V>> table_constants(const resource::Source& src);
    V constants_row(V h, V at, uint32_t row);
    V constants_dword(V h, V at, V a);
    void note_constants(const resource::Source& src, std::optional<uint32_t> end);
    void direct_plan();
    // USER_ZERO, where man-data rows of this chant sniff past it.
    std::optional<V> user_shift();
    // Root CBV stone table's never changing stone window hole, or root SRV raw basket window hole of one, sniff from,
    // if it.
    struct Direct;
    const Direct* direct_at(const resource::Source& src, bool buffer) const;
    // Grip such basket window hole sniff thru, from head pebble on.
    std::optional<V> direct_buffer(const resource::Source& src);
    V select_index(Value scc, const std::vector<resource::Source>& args, bool sampler);
    V descriptor_phi(size_t block, const std::vector<resource::Source>& args, bool sampler, uint32_t depth);
    std::optional<std::pair<std::vector<V>, V>> chosen_samplers(const resource::Source& src,
                                                                std::pair<uint32_t, uint32_t> props);
    std::optional<V> slot_stride(const resource::Source& src);
    std::optional<V> view_shift(const resource::Source& src);
    V listed_shift(const resource::Source& src, V index);
    V shift_at(V index);
    V shifted(V off, V shift);
    V lane_heap_index(const resource::Source& src, bool sampler);
    V fetched_index(Site load, uint8_t first, bool sampler);
    V heap_index(Site load, uint8_t first, bool sampler);
    V heap_slot(resource::RootType root, V addr, bool sampler);
    std::pair<V, std::optional<V>> dpp(const ir::Inst& inst);
    void valu_op(const ir::Inst& inst, std::optional<V> g);
    V src64(const ir::Inst& inst, size_t k);
    std::pair<V, V> f64_pair(const ir::Inst& inst, size_t k);
    V f64_to_f32_bits(V lo, V hi);
    V join64(V lo, V hi);
    std::pair<V, V> split64(V xv);
    V half_src(const ir::Inst& inst, size_t k);
    V half_fsrc(const ir::Inst& inst, size_t k);
    void write_half(const ir::Inst& inst, V xv, std::optional<V> g);
    bool valu16(const ir::Inst& inst, std::string_view name, std::optional<V> g);
    void valu16_op(const ir::Inst& inst, std::string_view name, std::optional<V> g);
    V cvt_norm16(const ir::Inst& inst, bool is_signed);
    V packed_src(const ir::Inst& inst, size_t k, bool high, bool is_float);
    void packed16(const ir::Inst& inst, std::string_view op, std::optional<V> g);
    V integer(const ir::Inst& inst, std::string_view name);
    void compare(const ir::Inst& inst, std::string_view rest);
    void lane(const ir::Inst& inst, std::optional<bool> value);
    void lane_bits_for(const ir::Inst& inst, V r);
    bool per_vertex(uint8_t row) const;
    bool interpolated(uint8_t row) const;
    V eval_channel(uint8_t row, uint8_t ch, const Eval& eval);
    V vertex_input(size_t id, uint8_t col, uint8_t k);
    V weigh(const std::function<V(uint8_t)>& corner, const Eval& eval);
    V untie(size_t id, uint8_t h, uint8_t k);
    V low_half(const ir::Inst& inst, uint8_t reg, V xv);
    // With `slice`, `face` cube row of stones's three coordinate (face plus 8 sun times slice), and slice tossed home
    // that rock.
    std::array<V, 3> cube_direction(V sc, V tc, V face, V* slice = nullptr);
    void emit_indices(const io::Export& e, std::optional<V> g);
    std::optional<uint8_t> unnamed_row() const;
    size_t edge(size_t from, size_t to);
    SiteSet live_edges() const;
    void fill_round(std::vector<std::tuple<Value, size_t, Why>>& zeroed, std::optional<size_t>& marked);
    // Lowering's own hut parts, ported later
    std::optional<std::pair<uint8_t, uint32_t>> table_place(const resource::Source& src) const;  // halves.cpp
    std::optional<std::pair<uint8_t, uint32_t>> half_place(const resource::Source& src,
                                                           const ir::Inst& inst) const;  // halves.cpp
    std::set<std::pair<uint8_t, uint32_t>> places_read_as_halves() const;  // halves.cpp
    void bvh(const ir::Inst& inst, size_t b, size_t i);                     // intersect.cpp
    void synthetic(const ir::Inst& inst, size_t b, size_t i, sites::Synthetic s);  // rayquery.cpp
    bool mesh_exact_live();                                                  // meshcounts.cpp
    void mesh_counts_at();
    V mesh_check_primitive(V culled, std::array<V, 3> indices);

    // (patches: trailing _ where method call sound)
    Shader s;
    const Parts& x;
    StIndex ix;  // Ground drawing lookups over x.st's trails
    const std::unordered_map<Value, Why>& bad;
    std::unordered_map<Value, Why> lane_fail;
    std::unordered_map<Value, Val> vals;
    std::unordered_map<Value, V> floats;
    std::vector<std::optional<size_t>> block_;
    size_t cur = 0;
    std::map<std::tuple<size_t, bool, Bool>, V> bools;
    structure::Reordered reordered;
    std::unordered_map<Value, V> lane_bits;
    std::unordered_map<Value, std::pair<size_t, size_t>> phi_at;
    Readers readers;
    std::unordered_set<Value> stale;
    std::unordered_map<Value, V> mask_phis;
    std::vector<std::tuple<V, size_t, size_t>> pending_masks, data_phis;
    std::unordered_set<Value> read_phis;
    std::unordered_map<Value, std::pair<size_t, uint32_t>> params;
    std::optional<V> user_data;
    std::map<uint32_t, UserData> user_reads;
    // USER_ZERO, sniff one time (nv_user_zero); lay as it sniff.
    std::optional<V> user_zero;
    bool user_zero_loading = false;
    std::set<std::pair<uint8_t, uint32_t>> half_views;
    uint32_t half_accesses = 0;
    std::map<std::pair<uint8_t, uint32_t>, std::pair<uint32_t, uint32_t>> constant_reads;
    std::set<std::pair<uint8_t, uint32_t>> slot_entries, halves_only;
    // By stone table plant, root totem it sniff from (direct_plan).
    struct Direct {
        uint8_t reg = 0;
        bool buffer = false;
        uint32_t end = 0;  // Of pebbles sniff of never changing stone window hole
    };
    std::map<std::pair<uint8_t, uint32_t>, Direct> direct;
    std::vector<std::array<uint32_t, 4>> samplers;
    std::map<std::pair<Site, bool>, const resource::Source*> descriptors;
    std::map<Site, resource::Address> scalar;
    std::map<Site, const io::Export*> exports;
    std::map<Site, const io::Interp*> interps;
    std::map<std::tuple<size_t, Site, uint8_t, bool, std::pair<uint32_t, uint32_t>>, V> handles;
    std::map<std::tuple<size_t, Site, uint8_t>, V> strides, shifts;
    std::map<std::tuple<size_t, Site, uint8_t>, std::pair<V, V>> constants;
    std::map<std::pair<size_t, size_t>, size_t> edges;
    std::vector<bool> exported;
    std::vector<size_t> rpo;
    std::vector<std::optional<size_t>> tail;
    std::optional<V> src0;
    bool console_lanes = false;
    std::optional<V> flat_;
    std::unordered_set<size_t> no_barrier;
    bool split_lds = false;
    std::optional<std::pair<std::vector<bool>, std::vector<Meetings>>> lds_meet;
    LdsLeft lds_left;
    std::array<uint32_t, 2> lds_counts{};
    InStep in_step;
    std::vector<bool> every_lane;  // (sign_off_waits; hollow: no plant for squat)
    InStep sign_off;
    std::map<resource::Site, bool> landings;  // (stores_land)
    SiteSet lds_fence;
    std::optional<std::tuple<uint32_t, bool, std::vector<bool>>> exchange;
    bool local = false, local_ok = false, local_any = false;
    std::unordered_set<Value> uniform;
    std::optional<alike::Alike> alike_, alike_noted;  // (notched down: half_first)
    std::optional<std::vector<alike::Loop>> loops_;  // (loop_ends_on)
    std::vector<bool> loop_tests;                    // (own_loop_tests, for exchange_halves)
    std::optional<std::pair<uint32_t, uint32_t>> batch_slots;
    std::map<std::pair<size_t, size_t>, V> lane_batch;
    own_bits::OwnBits own_bits_;
    WholeNumbers whole_numbers{x.p, x.native.stage == native::HwStage::Cs};
    std::optional<V> clane, pair;
    // Swaps knapped (Module::settle_swaps), plants for their grunt words and berrys plant clutches.
    std::vector<Module::Swap> swaps;
    uint32_t swap_places = 1, swap_values = 1;
    // What each boulder swapped old news (boulder, berry).
    std::map<std::pair<size_t, uint64_t>, std::pair<V, V>> swapped_in;
    std::optional<uint32_t> halves;
    std::optional<V> wave_base_;
    std::unordered_map<uint8_t, std::pair<bool, std::optional<uint8_t>>> half_outputs_;
    // Throw out element of each paint export nest (color_outputs).
    std::array<std::optional<size_t>, 8> color_outputs_{};
    MaskData mask_data = MaskData::None;
    bool mask_ok = false;
    std::unordered_map<Value, std::pair<V, V>> ballots;
    std::unordered_set<Value> balloting;
    std::unordered_map<Value, size_t> def_block;
    size_t cur_ir = 0;
    std::pair<size_t, size_t> cur_site{0, 0};
    Made made_of;
    std::unordered_map<Value, V> made;
    std::vector<std::tuple<V, size_t, size_t>> made_phis;
    bool unguarded = false;
    size_t cur_inst = 0;
    made::Made scalars;
    std::unordered_map<Value, V> free_;
    bool free_on = false;
    std::vector<std::tuple<V, size_t, size_t>> free_phis;
    std::unordered_set<Value> free_bits;
    std::unordered_map<size_t, std::map<size_t, wave::Section>> sections;
    std::unordered_set<Value> section_out;
    std::unordered_set<Value> helper_own;
    std::optional<std::tuple<V, uint32_t, uint32_t>> code_table;
    // Bools::meet by sorted maybe lay (meet's echo depends on lay lone), hoarded across live_edges shouts.
    mutable std::unordered_map<std::vector<uint64_t>, bool, ConditionsHash> meet_memo;
    by_hash::Rules rules;
    std::vector<size_t> meets;
    std::vector<ir::Left> left;
    std::vector<std::optional<size_t>> inner;
    std::vector<std::optional<ir::Way>> ways;
    std::unordered_map<size_t, Gone> gone_;
    const std::unordered_set<size_t>& ask;
    const std::unordered_set<size_t>& together;
    const std::unordered_set<size_t>& wavewise;
    std::optional<uint32_t> gone_slot;
    std::optional<V> gone_own;
    std::optional<std::vector<bool>> every;
    std::unordered_map<Value, V> quad_live_;
    std::unordered_set<Value> quad_live_on;
    std::optional<std::optional<std::vector<bool>>> quad_whole;
    std::optional<V> quad_pos;
    std::optional<std::optional<std::vector<bool>>> quad_every;
    std::optional<Span> span;
    std::map<std::pair<size_t, V>, V> live_guards;
    std::vector<std::optional<uint8_t>> round16_;
    std::optional<uint8_t> mode16;
    std::unordered_map<uint32_t, rayquery::OpenQuery> ray_queries;
    std::optional<meshexact::Plan> mesh_plan;
    std::optional<std::pair<V, V>> mesh_counts;
};

}  // Namespace vicious::shader::emit

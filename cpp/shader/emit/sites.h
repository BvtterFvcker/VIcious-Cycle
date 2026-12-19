// Host ray queries in place of the console compiler's inlined structure walks.
//
// The title's trace programs are D3D12 inline ray tracing compiled for the
// console: each query is a walk of the console's own structure format,
// inlined into the program. The programs listed here by hash have such a walk
// replaced, at decode time, by synthetic instructions that the lowering turns
// into a host ray query on a host structure the layer builds. Everything else
// of the program is translated as before; a program not listed, or one whose
// code does not pass every check (sites.cpp), is translated with its walks.
//
// A site, in the program's console code (byte offsets):
// - E, the block the walk's loop is entered at from outside it, and X, the
//   block the walk leaves to; W, the blocks reachable from E without passing
//   X, is the walk.
// - the node test in W the walk starts at (image_bvh64_intersect_ray, or in
//   the 32-bit form image_bvh_intersect_ray on the top level, with a second
//   one on the bottom level), whose operands name the ray's registers: t max,
//   origin, direction (the walk changes them inside W; at E they hold the ray
//   the query was given);
// - the scalar load of the structure view (an SRV of a ray-tracing structure
//   in a descriptor table) the walk starts from, and the loads outside W of
//   the structure's root pointer (header +48), which become the constant 1: a
//   non-empty root, whose emptiness the host query decides instead;
// - the query's flags, instance mask and t min (a constant, or a register the
//   walk's triangle test reads), read from the walk's code;
// - the registers the code after X reads of what W wrote, each with its
//   meaning;
// - the loads after X of fields of the committed hit's instance and triangle,
//   through the node pointers the walk leaves, each with its field;
// - where the walk runs title code for each non-opaque candidate (a candidate
//   body): the body's first instruction C and the instruction J where the walk
//   takes over again, the register whose value decides a commit and the value
//   (or the value it must not have) that commits, the candidate registers the
//   body reads with their meanings, and the body's loads of the candidate's
//   fields;
// - the other site of a pair: two sites whose committed hits one block after
//   both reads.
//
// Checked against the code before anything is replaced (plan), each by name
// in the reason a program is left as it was. A site without a body becomes
// one query at E. A site with a body becomes a per-lane Proceed loop around
// the body, which stays as it is: E traces the ray, the loop head steps the
// query, the edge into C gives the candidate registers and fields, J commits
// where the decision says so, and the edge out to X gives the committed hit's
// outputs and fields; each listed field load becomes a copy of its field's
// register.
//
// Diagnostics builds substitute as release builds do; a site with a body there
// also counts its lanes, candidates, commits and hits into the counters the
// host reads back (SLOT_RT_COUNTS), and keeps samples of the hits.
//
// The table (sites_table.cpp) holds offsets in the program's code and small
// constants read from it; its comments say in words what the code does.
#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "shader/ir/ir.h"
#include "shader/native/native.h"

namespace vicious::shader::dxbc {
struct Container;
}
namespace vicious::shader::emit::by_hash {
class Feed;
}

namespace vicious::shader::emit::sites {

using ir::Reg;
using ir::Value;

// Off only for the tests' record check, whose record was made by a
// translator without the counters below.
inline std::atomic<bool> counting{true};

// Whether the sites with a candidate body count their lanes, candidates,
// commits and hits and keep samples of the hits (SLOT_RT_COUNTS; diagnostics
// builds).
inline bool counted() {
#ifdef VICIOUS_DIAGNOSTICS
    return counting.load(std::memory_order_relaxed);
#else
    return false;
#endif
}

// D3D12 ray flags.
inline constexpr uint32_t FORCE_OPAQUE = 0x1;
inline constexpr uint32_t FORCE_NON_OPAQUE = 0x2;
inline constexpr uint32_t ACCEPT_FIRST_HIT_AND_END_SEARCH = 0x4;
inline constexpr uint32_t CULL_BACK_FACING_TRIANGLES = 0x10;
inline constexpr uint32_t CULL_FRONT_FACING_TRIANGLES = 0x20;

// What a register holds: after X, of the committed hit; at a candidate
// body's first instruction, of the candidate.
enum class Meaning : uint8_t {
    // The walk's committed node pointer, 0 when it enters the walk and a
    // triangle's pointer after a commit (never 0, its type bit 2 clear): the
    // query gives 1 on a hit, 0 on a miss. Read only by the committed-status
    // test, which gives the same for both, and, where the site lists field
    // loads, as an operand of address arithmetic that ends in listed loads. A
    // candidate's triangle pointer: 1.
    Hit,
    // The instance's pointer: as Hit.
    Instance,
    // The walk's iteration count, 0 when it enters the walk: 0 (the query has
    // no cap). A candidate's: the instance's front-counter-clockwise bit,
    // which a body XORs into a hit kind it is given before that bit: 0, since
    // the query's front face already holds the instance's winding.
    Zero,
    // The walk's t max, which each commit shortens to the committed t: the
    // committed t on a hit, else the register's value at E.
    CommittedTOrEntry,
    // A candidate's t.
    T,
    // D3D12's hit kind, 0xFE for a front face and 0xFF for a back face.
    // Committed: the register's value at E on a miss. A candidate's may be the
    // kind from the denominator's sign alone, where the body XORs the
    // instance's flag in itself from a register that then has Zero.
    HitKind,
    // The barycentrics, the console's I and J over the denominator: bary.x,
    // bary.y. Committed: the register's value at E on a miss.
    BaryI,
    BaryJ,
};

// Whether the query reads the register's value at E (the value it keeps on a
// miss).
bool reads_entry(Meaning m);
// A node pointer: read only by the status test and address arithmetic.
bool pointer(Meaning m);

// A field of the console's structure a listed load reads, and what the query
// gives for it: of the candidate inside a body, of the committed hit after X.
enum class Field : uint8_t {
    // Instance +48: InstanceID in bits 0-23. The mask in bits 24-31 has no
    // ray-query getter: those bits are 0, and every use of the load must
    // clear them.
    InstanceId,
    // Instance +52: the contribution to the hit group index in bits 0-23. The
    // instance flags in bits 24-31 likewise.
    Contribution,
    // Instance +56 or +60: only a base for further listed loads; 0.
    Base,
    // Instance +112: InstanceIndex.
    InstanceIndex,
    // Triangle +48: GeometryIndex << 8. Bit 0 (the geometry's opaque flag on
    // the console) is 0, and every use must clear it.
    Geometry,
    // Triangle +52 or +56, chosen by the node pointer's kind (& 7):
    // PrimitiveIndex.
    Primitive,
};

// Field registers per query (slot).
inline constexpr uint8_t FIELD_REGS = 5;

// Its register among a query's field registers; none: a constant.
std::optional<uint8_t> slot(Field f);
// The bits the query does not give, which no use of the load may keep.
uint32_t unknown(Field f);

// Which values of a body's decision register commit the candidate: this
// value (Eq), or any value but this one (Ne).
struct Commit {
    enum Kind : uint8_t { Eq, Ne } kind = Eq;
    uint32_t value = 0;
    bool operator==(const Commit&) const = default;
};

// A candidate body: the title code the walk runs for a non-opaque
// candidate, kept as it is inside a per-lane Proceed loop. Offsets are of
// instructions; a block is split where one falls inside it.
struct Body {
    // The body's first instruction.
    size_t c = 0;
    // The instruction where the walk takes over again: the select that copies
    // the candidate into the committed registers where the decision register
    // holds the commit value. It and the walk after it go; a
    // CommitNonOpaqueTriangleHit takes its place.
    size_t j = 0;
    // The decision register (a VGPR) and the values of it that commit.
    uint8_t decision = 0;
    Commit commit;
    // The candidate registers the body reads, with their meanings.
    std::vector<std::pair<uint8_t, Meaning>> candidates;
    // The loads through the candidate pointers inside the body.
    std::vector<std::pair<size_t, Field>> loads;
};

// The query's t min: a constant, or a VGPR the walk does not write, which
// the walk's triangle test (the instruction at `test`, in W) compares t
// against: its value at E.
struct Tmin {
    enum Kind : uint8_t { Const, Reg } kind = Const;
    float value = 0.0f;  // Const
    uint8_t reg = 0;     // Reg
    size_t test = 0;     // Reg
    static Tmin constant(float t) { return Tmin{Const, t, 0, 0}; }
    static Tmin reg_at(uint8_t r, size_t at) { return Tmin{Reg, 0.0f, r, at}; }
};

// One query site of a program.
struct Site {
    size_t entry = 0;
    size_t exit = 0;
    // The node test inside W the walk starts at (the top level's in the
    // 32-bit form).
    size_t test = 0;
    // The 32-bit form: the bottom level's node test inside W. None: the
    // 64-bit form, one node test for both levels.
    std::optional<size_t> bottom;
    // The ray as the node test names it: t max, origin x y z, direction x y z
    // (VGPRs).
    std::array<uint8_t, 7> ray{};
    // The s_load_dwordx4 of the structure view.
    size_t view = 0;
    // The loads of the structure's root pointer outside W.
    std::vector<size_t> roots;
    uint32_t flags = 0;
    uint32_t mask = 0;
    Tmin tmin;
    std::vector<std::pair<uint8_t, Meaning>> outputs;
    // The loads of committed fields after X. For a pair, those after both
    // sites, listed with the first.
    std::vector<std::pair<size_t, Field>> loads;
    std::optional<Body> body;
    // The other site of a pair (its place in the program): the two write the
    // same field registers, each under its own lanes.
    std::optional<size_t> pair;

    // Whether `r` is one of the listed outputs.
    bool output(Reg r) const { return meaning(r).has_value(); }
    std::optional<Meaning> meaning(Reg r) const;
    // Whether `r` is one of the body's candidate registers.
    bool candidate(Reg r) const;
    // The registers the query's trace reads besides EXEC: the ray and t min's
    // register.
    std::vector<Reg> ray_inputs() const;
    // The outputs whose value at E the query keeps on a miss.
    std::vector<Reg> entry_outputs() const;
    // Whether the query's committed t is an output.
    bool needs_t() const;
    // The registers the query reads besides EXEC: the ray, t min's register,
    // and the outputs whose value at E it gives on a miss.
    std::vector<Reg> inputs() const;
};

struct Entry {
    uint64_t hash = 0;
    std::vector<Site> sites;
};

// The table (sites_table.cpp).
const std::vector<Entry>& table();

// Programs in the table.
size_t programs();

// Host structure views a program may query: the root SRVs
// SLOT_RTAS..+RTAS_VIEWS.
inline constexpr uint8_t RTAS_VIEWS = 4;
// The root SRV t<SLOT_RTAS + k> in ROOT_CBV_SPACE: the host top-level
// structure for the structure view `k` of the program (`k` the place of a
// site's view load among the distinct view loads of the program's sites,
// view_slot: sites that trace one view share its slot), the one whose table
// slot and dword the user-data dword of kind USER_RTAS + k names (the shader
// does not read the dword).
inline constexpr uint8_t SLOT_RTAS = 248;
// The root UAV u<SLOT_RT_COUNTS>: four dwords per site at the site's ordinal
// in the table times 4 (counter_site), where a site with a candidate body
// (diagnostics builds) counts the lanes that traced, the candidates, the
// commits and the lanes that left with a hit (has_body). A site without one
// counts nothing.
inline constexpr uint8_t SLOT_RT_COUNTS = 252;
// Dwords of the SLOT_RT_COUNTS buffer.
inline constexpr uint32_t RT_COUNTS = 4 * 64;
// Spare VGPRs per site with a candidate body (Synthetic::spares).
inline constexpr uint8_t SPARES = 16;
// The samples of the committed hits, in the SLOT_RT_COUNTS buffer from this
// dword (after the counters and the instance pass's misses): for each of the
// first SAMPLE_SITES sites by ordinal, SITE_SAMPLES dwords: the count of
// lanes that left a site with a candidate body with a hit, then up to
// SAMPLES_KEPT records of SAMPLE_DWORDS, the first such lanes since the host
// last read and cleared the count. A record: origin x y z, direction x y z, t
// min, t max, then of the committed hit t, instance index, instance ID,
// geometry index, primitive index, front face (1 or 0), then two dwords 0 (a
// record is stored in fours).
inline constexpr uint32_t SAMPLES_AT = RT_COUNTS + 4;
inline constexpr uint32_t SAMPLE_SITES = 16;
inline constexpr uint32_t SAMPLE_DWORDS = 16;
inline constexpr uint32_t SAMPLES_KEPT = 16;
inline constexpr uint32_t SITE_SAMPLES = 1 + SAMPLES_KEPT * SAMPLE_DWORDS;
// Dwords of the samples.
inline constexpr uint32_t SAMPLES = SAMPLE_SITES * SITE_SAMPLES;
// RootType::Other code: see SLOT_RTAS.
inline constexpr uint32_t USER_RTAS = 0x105;

// Of the site with ordinal `n` (its counters' place), for the host's report:
// the program's hash, the site's place among the program's sites, the
// program's number of sites, and the site's entry offset.
struct CounterSite {
    uint64_t hash = 0;
    size_t place = 0, count = 0, entry = 0;
};
std::optional<CounterSite> counter_site(size_t n);
// Whether the site with ordinal `n` has a candidate body: only such a site
// has counters and samples in SLOT_RT_COUNTS.
bool has_body(size_t n);
// Sites in the table, all programs.
size_t sites_listed();
// Whether the program with this hash (as logs name it) has sites in the
// table.
bool listed(uint64_t hash);
// Whether the program with this hash has a site with a candidate body: its
// translation counts in diagnostics builds (counted).
bool has_bodies(uint64_t hash);
// The place in the table (below programs()) of the program with this hash.
std::optional<size_t> program(uint64_t hash);
// The hash of the program at place `k` in the table.
std::optional<uint64_t> program_hash(size_t k);
// The site with ordinal `n`.
const Site* site(uint32_t n);
// The structure view of the site with ordinal `n`: the place of its view load
// among the distinct view loads of its program's sites, in table order
// (SLOT_RTAS).
std::optional<uint32_t> view_slot(uint32_t n);
// Whether root SRV `slot` is one of the host structures (SLOT_RTAS).
bool is_rtas_slot(uint8_t slot);
// Of the program's cache key: the sites of the program with this hash as plan
// finds them, every field, and in diagnostics builds the ordinal of its first
// site, which places its counters and samples in the translation. Whether the
// program is listed.
bool feed(uint64_t hash, by_hash::Feed& f);

// What a synthetic instruction does.
enum class Kind : uint8_t {
    // The query, at E: writes the outputs (lanes in EXEC).
    Query,
    // At the program's start (a site with a candidate body): the spare
    // registers 0 in every lane.
    Init,
    // A site with a candidate body, at E: allocates the query and traces the
    // ray in the lanes in EXEC whose ray is valid; writes nothing.
    Trace,
    // At the loop head P: the proceed flag (PROCEED) 1 where the query has a
    // candidate (only in lanes that traced), else 0, in every lane.
    Proceed,
    // At P', the edge into the body: the candidate registers and the
    // candidate's field registers (CANDIDATE_FIELDS).
    Candidate,
    // At J: CommitNonOpaqueTriangleHit where the decision register holds the
    // commit value, under J's guard.
    Commit,
    // At X', the edge out of the loop to X: the committed outputs and the
    // committed field registers (from Synthetic::fields).
    Committed,
};

// A site with a candidate body, among its spare registers: the proceed flag,
// then the candidate's field registers, then the committed hit's (slot order).
inline constexpr uint8_t PROCEED = 0;
inline constexpr uint8_t CANDIDATE_FIELDS = 1;
inline constexpr uint8_t COMMITTED_FIELDS = CANDIDATE_FIELDS + FIELD_REGS;

// A synthetic instruction (Kind) of site `site` (ordinal), with the first of
// its spare registers (spares) and the first of the committed field registers
// it writes (its own, or for the second site of a pair the first site's).
struct Synthetic {
    Kind kind = Kind::Query;
    uint32_t site = 0;
    uint8_t spare = 0;
    uint8_t fields = 0;

    // The synthetic instruction `inst` is, if it is one.
    static std::optional<Synthetic> of(const gfx10::Instruction& inst);
    gfx10::Instruction machine(size_t offset) const;
    // The proceed flag of a site with a candidate body.
    Reg proceed() const { return ir::V(spare + PROCEED); }
    // The candidate's field registers.
    std::vector<Reg> candidate_fields() const;
    // The committed hit's field registers.
    std::vector<Reg> committed_fields() const;
    // The spare registers (SPARES from spare): the proceed flag and the
    // candidate's fields (PROCEED, CANDIDATE_FIELDS), then the committed hit's.
    std::vector<Reg> spares() const;
    // Registers read and written (the IR's effects; a VGPR written is read
    // too, for the lanes that keep it).
    std::pair<std::vector<Reg>, std::vector<Reg>> effects(uint8_t lanes) const;
    // ir::operand_reads: its reads without the old value of a register it
    // only writes.
    std::vector<Reg> operand_reads(uint8_t lanes) const;
    ir::Inst inst(size_t offset, bool wave64) const;
};

// The registers `inst` of `p` reads as operands (a synthetic instruction
// answers for itself; every other one as ir::operand_reads).
std::vector<Reg> operand_reads(const ir::Program& p, const ir::Inst& inst);

// A body's instructions in the program as built: from C (block, index) up to
// J, which is not one of them.
struct Range {
    std::pair<size_t, size_t> c{0, 0};
    std::pair<size_t, size_t> j{0, 0};
    // The blocks holding body instructions (C's and J's among them).
    std::vector<bool> blocks;
    bool contains(size_t b, size_t i) const {
        return blocks[b] && (b != c.first || i >= c.second) && (b != j.first || i < j.second);
    }
    // Whether the phis of block `b` are the body's: C's block is entered from
    // the walk.
    bool phis(size_t b) const { return blocks[b] && b != c.first; }
};

// One site as plan verified it.
struct Planned {
    uint32_t ordinal = 0;
    const Site* site = nullptr;
    // The first of its spare registers.
    uint8_t spare = 0;
    // The first committed field register it writes: its own, or for the
    // second site of a pair the first site's.
    uint8_t fields = 0;
    // Its E and X blocks and its body, in the program as decoded.
    size_t e = 0, x = 0;
    std::optional<Range> body;
    // The scalar register that keeps VCC from E to X' (vcc_keeper).
    std::optional<uint8_t> vcc;
    Synthetic synthetic(Kind kind) const { return Synthetic{kind, ordinal, spare, fields}; }
};

// What plan verified: the sites to substitute.
struct Plan {
    std::vector<Planned> sites;
    // Sites substituted.
    size_t len() const { return sites.size(); }
    // How the sites are substituted, for the log line.
    const char* mode() const;
};

// plan's answer: the plan, or the name of the first check that failed.
using Planning = std::variant<Plan, std::string>;

// The sites of the program with this hash, checked against `p` (the program
// as decoded, without substitution, whose resources `native` describes): none
// when the program is not listed; otherwise the plan, or the name of the
// first check that failed.
std::optional<Planning> plan(uint64_t hash, const native::NativeProgram& native, const ir::Program& p);

// `p` with the substitution plan verified on it, in SSA form anew. False with
// `error` set when the substitution fails.
bool apply(const Plan& plan, const ir::Program& p, ir::Program& out, ir::Error& error);

// `p`, the program in `c`, with its sites substituted when it is listed and
// every check passes; the outcome is logged by program.
std::optional<ir::Program> substituted(const dxbc::Container& c, const native::NativeProgram& native,
                                       const ir::Program& p);
// The same, for the program whose hash (by_hash::hash of its container) is
// `hash`.
std::optional<ir::Program> substituted_hash(uint64_t hash, const native::NativeProgram& native,
                                            const ir::Program& p);

// One line about program `hash` in the log.
void note(uint64_t hash, std::string_view what);

}  // namespace vicious::shader::emit::sites

// (shader.h's emit::is_rtas_slot, the shader builder's question, is defined
// in sites.cpp as sites::is_rtas_slot.)

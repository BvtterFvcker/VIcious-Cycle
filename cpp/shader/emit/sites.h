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
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "shader/ir/ir.h"
#include "shader/native/native.h"
#include "shader/resource/resource.h"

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
inline constexpr uint32_t CULL_NON_OPAQUE = 0x80;
inline constexpr uint32_t SKIP_PROCEDURAL_PRIMITIVES = 0x200;

// The high bit of Site::mask: its low byte names the SGPR that holds the
// instance mask at E (the program picks it at run time) instead of being the
// mask itself.
inline constexpr uint32_t MASK_SGPR = 0x8000'0000;
constexpr uint32_t mask_s(uint8_t reg) { return MASK_SGPR | reg; }

// The bit of an element of Site::ray that makes its low byte name an SGPR: one
// the walk copies into the node test's register just before the test and does
// not write, whose value at E the query takes. (A walk whose ray direction is
// uniform keeps it in scalars and reuses the test's VGPRs between the tests.)
inline constexpr uint16_t RAY_SGPR = 0x100;
constexpr uint16_t ray_s(uint8_t reg) { return uint16_t(RAY_SGPR | reg); }
// The register an element of Site::ray names.
constexpr Reg ray_reg(uint16_t r) { return (r & RAY_SGPR) != 0 ? ir::S(uint8_t(r)) : ir::V(uint8_t(r)); }

// The bit of Site::view of a load that reads the view heap at an index the
// program computes, instead of a table at a fixed place.
inline constexpr size_t HEAP_VIEW = size_t(1) << 31;
constexpr size_t heap(size_t offset) { return HEAP_VIEW | offset; }

// The table's lists (sites_table.cpp holds what they show).
template <class T>
using List = std::span<const T>;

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
    // A scalar candidate register (Body::scalars) holding a part of the
    // candidate instance's node address the walk made: a dword of its node
    // offset (its pointer >> 3 << 6), or a constant the walk masks the view's
    // base with. Read only by address arithmetic that ends in listed loads,
    // which the query's fields replace: 0.
    Offset,
    // An output of a site without a candidate body: the walk's wave stack
    // register, written with v_writelane_b32 (a lane write whatever EXEC is),
    // which the code after X reads across lanes, where the lanes that did not
    // run the walk would show what the console's stack left in them. The
    // query leaves the register as it was at E; in the lanes that run the walk
    // X's code writes it before it reads it (stack_check).
    Stack,
    // A candidate's face before the instance's winding, as the console has it:
    // the reciprocal of the triangle test's denominator, which a body reads
    // only for its sign, in compares with 0 (facing_check), and makes the hit
    // kind from: 1.0 for the query's front face, -1.0 for a back face.
    Facing,
};

// Whether the query reads the register's value at E (the value it keeps on a
// miss).
bool reads_entry(Meaning m);
// A node pointer (or a node offset): read only by the status test and address
// arithmetic.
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
    // Triangle +60: the corners' order in the node, which only makes the
    // corners' addresses: 0x09, the order 0, 1, 2.
    TriangleOrder,
    // Bottom structure header +60, read beside the corners: where its sign bit
    // is set, three exponent bytes that scale them, and in bits 24 to 29 a
    // matrix of a table of the program's own that turns their normal: 0,
    // neither (the host's corners are floats in the bottom level's space).
    Scale,
    // Instance +0 to +47, read as up to four dwords from an element: the
    // instance's object-to-world 3x4 matrix, row by row. Its twelve elements
    // from here (object_to_world). Committed only, after X.
    ObjectToWorld = 0x40,
    // The triangle's corners, read as up to three dwords from an element, nine
    // from here (corner). The query has no getter for them: the host keeps a
    // copy of each bottom level's triangles (rt.h's position pool), from which
    // the committed triangle's come: element 3 its first corner, 0 its second,
    // 6 its third (the title's order 0x09, TriangleOrder). Where there is no
    // copy, three made-up corners stand in whose face is square to the ray
    // (stand_in_corners of rayquery.cpp). Committed only, after X.
    Corner = 0x60,
};
constexpr Field object_to_world(uint8_t k) { return Field(uint8_t(Field::ObjectToWorld) + k); }
constexpr Field corner(uint8_t k) { return Field(uint8_t(Field::Corner) + k); }
// Matrix or corner elements: what only a site that lists them has registers
// for.
constexpr bool extended(Field f) { return f >= Field::ObjectToWorld; }

// Field registers per query (slot): those a candidate body's query has.
inline constexpr uint8_t FIELD_REGS = 5;
// Committed field registers of a site that gives more (Site::extended_fields):
// the five, the matrix's 12 elements and the corners' 9.
inline constexpr uint8_t EXTENDED_FIELD_REGS = 26;

// Its register among a query's field registers; none: a constant (constant_of).
std::optional<uint8_t> slot(Field f);
// The constant a load of a field without a register becomes.
constexpr uint8_t constant_of(Field f) { return f == Field::TriangleOrder ? 0x09 : 0; }
// The bits the query does not give, which no use of the load may keep.
uint32_t unknown(Field f);

// Which values of a body's decision register commit the candidate: this
// value (Eq), or any value but this one (Ne).
struct Commit {
    enum Kind : uint8_t { Eq, Ne } kind = Eq;
    uint32_t value = 0;
    bool operator==(const Commit&) const = default;
};

// A register with its meaning, and a load (its offset) with its field.
using Named = std::pair<uint8_t, Meaning>;
using Load = std::pair<size_t, Field>;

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
    List<Named> candidates;
    // The loads through the candidate pointers inside the body.
    List<Load> loads;
    // The scalar candidate registers the body reads (SGPRs below VCC), with
    // their meanings: in the 32-bit form the walk keeps the candidate's
    // instance in scalars, the whole wave at one instance (Instance, read as
    // not 0, and Offset), and where the body makes a hit kind from the
    // candidate's face, the instance's flags whose counter-clockwise bit it
    // XORs in (Zero).
    List<Named> scalars;
};

// The query's t min: a constant, or a VGPR the walk does not write, which
// the walk's triangle test (the instruction at `test`, in W) compares t
// against: its value at E.
struct Tmin {
    enum Kind : uint8_t { Const, Reg } kind = Const;
    float value = 0.0f;  // Const
    uint8_t reg = 0;     // Reg
    size_t test = 0;     // Reg
    static constexpr Tmin constant(float t) { return Tmin{Const, t, 0, 0}; }
    static constexpr Tmin reg_at(uint8_t r, size_t at) { return Tmin{Reg, 0.0f, r, at}; }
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
    // (VGPRs, or an SGPR the walk copies into the test's VGPR: RAY_SGPR).
    std::array<uint16_t, 7> ray{};
    // The s_load_dwordx4 of the structure view, with HEAP_VIEW where it reads
    // the view heap at a computed index (view_load, heap_view).
    size_t view = 0;
    // The loads of the structure's root pointer outside W.
    List<size_t> roots;
    // The query's constant flags: AllocateRayQuery's, and TraceRayInline's
    // where lane_flags is none.
    uint32_t flags = 0;
    // A VGPR holding ray flags per lane in D3D's encoding (the walk reads it
    // and does not write it): TraceRayInline takes `flags` OR its value at E.
    std::optional<uint8_t> lane_flags;
    uint32_t mask = 0;
    Tmin tmin;
    List<Named> outputs;
    // The loads of committed fields after X. For a group, each load is listed
    // with one of its sites (those at the join after all of them with the
    // first) and takes its address from any of the group's committed pointers.
    List<Load> loads;
    std::optional<Body> body;
    // The other sites of its group (their places in the program), each naming
    // the same group: they write the same committed field registers, each
    // under its own lanes, so that a load at a join of their lanes reads the
    // fields of the site that committed last there. Empty: none.
    List<uint8_t> group;

    // The offset of the view load.
    size_t view_load() const { return view & ~HEAP_VIEW; }
    // Whether the view load reads the view heap at a computed index.
    bool heap_view() const { return (view & HEAP_VIEW) != 0; }
    // Whether a candidate body reads `r` as it was at E: an output that holds
    // what the walk has committed, at a site that accepts the first hit. A
    // commit ends the lane's walk, so its body runs before any commit, when
    // the walk still holds the output's value at E; the substituted program
    // writes the outputs only at X. (Not an output the walk counts in, Zero.)
    bool entry_in_body(Reg r) const;
    // Whether `r` is one of the listed outputs.
    bool output(Reg r) const { return meaning(r).has_value(); }
    std::optional<Meaning> meaning(Reg r) const;
    // Whether `r` is one of the body's candidate registers (vector or scalar).
    bool candidate(Reg r) const;
    // The registers the query's trace reads besides EXEC: the ray, t min's
    // register, the lane-flags register and the mask's.
    std::vector<Reg> ray_inputs() const;
    // The site (at place `k`) and the other sites of its group, in order.
    std::vector<size_t> members(size_t k) const;
    // Whether the site becomes one query at E, without a loop: it has no
    // candidate body, or its flags force every triangle opaque, so that no
    // candidate reaches its body. Such a body is listed only for the checks.
    bool opaque_query() const { return !body || (flags & FORCE_OPAQUE) != 0; }
    // Whether the site's query gives the committed hit's fields beyond the
    // hit, zero and t: one query at E that lists matrix or corner loads, or
    // gives the instance pointer, hit kind or barycentrics (the other sites of
    // a group list no loads: the first lists those after them all); a site
    // whose query runs its body where it or another site of its group lists
    // matrix or corner loads. Its committed field registers are then
    // EXTENDED_FIELD_REGS.
    bool extended_fields() const;
    // Whether it or a site of its group reads the matrix or the corners: only
    // these queries need the position pool and the instance array.
    bool needs_positions() const;
    // Its committed field registers.
    uint8_t committed_field_count() const { return extended_fields() ? EXTENDED_FIELD_REGS : FIELD_REGS; }
    // The outputs whose value at E the query keeps on a miss.
    std::vector<Reg> entry_outputs() const;
    // Whether the query's committed t is an output.
    bool needs_t() const;
    // The registers the query reads besides EXEC: the ray inputs, and the
    // outputs whose value at E it gives on a miss.
    std::vector<Reg> inputs() const;
};

struct Entry {
    uint64_t hash = 0;
    // VGPRs the walks define that the code after X reads only where it wrote
    // them again, by a reason the lane conditions do not follow: the live-out
    // check (check 4) lets them through. Their values after X are no one's.
    List<uint8_t> unread;
    // The v_readfirstlane_b32s in the sites' candidate bodies of a value the
    // lanes the console runs the body with together may not share, which the
    // translation makes each lane's own read of its own value (own_lane_check
    // proves that this is a per-lane form of the program: every use of what
    // such a read gives is a vector instruction's operand, in a lane that ran
    // the read; or the read picks a descriptor, which each lane then loads for
    // itself, and whose dwords only buffer loads in such lanes read as their
    // resource).
    //
    // Why that is the console's program: the lanes in a body together are
    // those whose walks had a candidate at one pass, which the console's walk
    // order over its own structure decides and the host query does not
    // reproduce. A lane's work in the body depends on the other lanes only by
    // its first lanes' reads (check_body refuses every other operation across
    // lanes), so with every such read made the lane's own, each lane does what
    // the console does for it when it runs the body alone, a walk order the
    // console may take as well as any other.
    List<size_t> own_lanes;
    // The loops after X the checks and the translation take pass by pass
    // (unrolled), each by the offset of its head: a loop whose pass count the
    // program fixes, copied once per pass, each copy with what its pass's
    // scalars decide.
    List<size_t> unrolled;
    List<Site> sites;
};

// The table (sites_table.cpp).
List<Entry> table();

// Host structure views a program may query: the root SRVs
// SLOT_RTAS..+RTAS_VIEWS. (A view from the view heap takes no slot.)
inline constexpr uint8_t RTAS_VIEWS = 4;
// The root SRV t<SLOT_RTAS + k> in ROOT_CBV_SPACE: the host top-level
// structure for the structure view `k` of the program (`k` the place of a
// site's view among the distinct views the program's sites trace from tables,
// by their root slot and dword: sites that trace one view share its slot), the
// one whose table slot and dword the user-data dword of kind USER_RTAS + k
// names (the shader does not read the dword).
inline constexpr uint8_t SLOT_RTAS = 248;
// The root UAV u<SLOT_RT_COUNTS>: four dwords per site at the site's ordinal
// in the table times 4 (counter_site), where a site with a candidate body
// (diagnostics builds) counts the lanes that traced, the candidates, the
// commits and the lanes that left with a hit (has_body). A site without one
// counts nothing.
inline constexpr uint8_t SLOT_RT_COUNTS = 252;
// The root UAVs a query with matrix or corner fields reads (Field::Corner):
// u<SLOT_INSTANCES + k>, view k's copy offset in the pool per instance index
// (all ones: none), and u<SLOT_POOL>, the bottom levels' triangles.
inline constexpr uint8_t SLOT_INSTANCES = SLOT_RTAS;
inline constexpr uint8_t SLOT_POOL = 254;
// Dwords of the SLOT_RT_COUNTS buffer.
inline constexpr uint32_t RT_COUNTS = 4 * 512;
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
// The sites of the program holding the site with ordinal `n`, and the ordinal
// of its first.
std::optional<std::pair<uint32_t, List<Site>>> program_of(uint32_t n);
// Adds to `out` what a substituted program `p` makes each lane's own
// (Entry::own_lanes): the values its listed first-lane reads give, and the
// descriptor loads they pick. Nothing for a program without such reads.
void own_lane_reads(const ir::Program& p, resource::Waterfall& out);
// The structure view of the site with ordinal `n` for the host's report: the
// place of its view load among its program's distinct table loads. (The
// lowering numbers the views by the descriptor they name.)
std::optional<uint32_t> view_slot(uint32_t n);
// Whether the program with this hash picks a structure from the view heap: the
// host then keeps the structures the heap shows at each bind, as for a
// replacement with a `heap` line.
bool heap_views(uint64_t hash);
// Whether root SRV `slot` is one of the host structures (SLOT_RTAS).
bool is_rtas_slot(uint8_t slot);
// Of the program's cache key: the sites of the program with this hash as plan
// finds them, every field, and in diagnostics builds the ordinal of its first
// site, which places its counters and samples in the translation. Whether the
// program is listed.
bool feed(uint64_t hash, by_hash::Feed& f);
// If spell `hash` reads corners of struck triangle at any camp place.
bool reads_corners(uint64_t hash);

// What a synthetic instruction does.
enum class Kind : uint8_t {
    // The query, at E: writes the outputs (lanes in EXEC).
    Query,
    // At the program's start (a program with a candidate body), once: its
    // spare registers (the shared ones and every committed field block) 0 in
    // every lane.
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

// The spare registers the sites of a program share: the proceed flag, then the
// candidate's field registers (slot order). The committed field blocks follow
// them (spares_of).
inline constexpr uint8_t PROCEED = 0;
inline constexpr uint8_t CANDIDATE_FIELDS = 1;
inline constexpr uint8_t SHARED_SPARES = CANDIDATE_FIELDS + FIELD_REGS;

// A synthetic instruction (Kind) of site `site` (ordinal), with the first of
// the program's shared spare registers and the first of the committed field
// registers it writes: its group's block where the group has committed field
// loads, else the shared candidate field registers, which nothing reads after
// X' (the next site's P' writes them before its body reads them). For Init,
// `fields` is the number of spare registers from `spare` it sets to 0.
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
    // Of Init: the spare registers it sets, `fields` of them from `spare`.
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
    // The body does scalar work on what it reads of the candidate (scalar
    // loads, v_readfirstlane_b32) in the 32-bit form: on the console the lanes
    // in it are at one instance, so the substitution runs it once for each
    // instance its lanes' candidates are in, the lanes of that instance
    // together (body_loop). In the 64-bit form each lane's walk is at its own
    // instance, and the console runs the body with every lane that has a
    // candidate at once, as the query's loop does.
    bool waterfall = false;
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
    // The first of the program's shared spare registers (SHARED_SPARES).
    uint8_t spare = 0;
    // The first committed field register it writes: its group's block, or
    // where the group lists no committed field load the shared candidate field
    // registers (Synthetic).
    uint8_t fields = 0;
    // Its E and X blocks and its body, in the program as decoded.
    size_t e = 0, x = 0;
    std::optional<Range> body;
    // The scalar register that keeps VCC from E to X' (vcc_keeper).
    std::optional<uint8_t> vcc;
    // For a body run once per instance (Range::waterfall): the scalar
    // registers of its loop (waterfall_sgprs): EXEC saved, the lanes left, the
    // instance, its lanes.
    std::optional<std::array<uint8_t, 4>> waterfall;
    Synthetic synthetic(Kind kind) const { return Synthetic{kind, ordinal, spare, fields}; }
};

// What plan verified: the sites to substitute.
struct Plan {
    std::vector<Planned> sites;
    // Spare VGPRs taken from the first site's Planned::spare (spares_of): 0
    // for a program without a candidate body.
    uint8_t spares = 0;
    // The program the plan is for where that is not the one given: it with the
    // entry's loops taken pass by pass (unrolled).
    std::shared_ptr<const ir::Program> unrolled;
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

// Per block of `p`, a program with its sites substituted: whether it lies in a
// site's candidate loop (the loop of a Proceed). Each lane goes around such a
// loop on its own: two host waves of a console wave may not meet there.
std::vector<bool> candidate_loops(const ir::Program& p);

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

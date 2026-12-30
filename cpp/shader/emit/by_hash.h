// Rules for single programs, keyed by hash: what the general forms cannot
// give a program, and what in its console code justifies the exception. The
// title is never updated, so a program's code never changes and a rule here
// is for good. A rule belongs here when only that program needs it; what many
// programs need is a rule of the translation itself.
//
// Three kinds of rule, each with the key available where it is consulted:
//
// - Replaced code (code_table): a stretch of the program's GFX10 code is
//   swapped for other GFX10 code before the program is decoded (a program may
//   have several such stretches), on a host of 32-lane waves or on every host
//   as the rule says (replace_code, consulted from
//   native::NativeProgram::patched_code, which every translation path builds
//   its IR from). What follows (IR, structurisation, lowering) then treats the
//   program like any other. The key is the length and FNV-1a of the code, the
//   only bytes that path holds.
// - Lowering rules (Rules, rules_table): what the lowering does differently
//   for the program (rules, entered for every form tried). The key is the
//   first 8 bytes of the BLAKE3 hash of the container's DXIL part (the console
//   code and its stage data): the 16 hex digits whose first 8 the translate
//   tool prints as ~code beside a container's #hash.
// - Rules by the program's own hash (Rule, whole_table, the idle LDS reads,
//   and the lowering lists: alike, half-wave LDS, batched lane reads, counted
//   views, chosen samplers, own barriers, ordered views, exchanged adds,
//   stripped gone): a form chosen for the program, or a lowering detail (the
//   lists' analyses are general, the lists say for which programs they are
//   on). The key is the hash a program is known by (hash): the first 16 hex
//   digits of the BLAKE3 of its container, which the saved shaders, the logs
//   and the crash reports name it with.
//
// Containers that differ only around the code share either of the first two
// keys, so such a rule holds for each of them; a rule of the third kind is for
// the one container.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "pipeline/hash.h"
#include "shader/ir/ir.h"

namespace vicious::shader::dxbc {
struct Container;
}

namespace vicious::shader::native {
struct NativeProgram;
}

namespace vicious::shader::emit::by_hash {

// A stretch of one program's code replaced by other code.
struct Code {
    // The key: the length in bytes and the FNV-1a (64-bit) of the program's
    // GFX10 code as stored, which is what is replaced.
    size_t len = 0;
    uint64_t fnv = 0;
    // The bytes replaced, from..to: `words`, then s_nop up to `to`. From `len`
    // on: behind the program's end, for code with no room in its stretch.
    size_t from = 0;
    size_t to = 0;
    // Whether the rule holds on every host, or only on one of 32-lane waves
    // (code that has no form there; a host with the console's waves runs the
    // title's code as it is).
    bool every_host = false;
    std::vector<uint32_t> words;
};

// Registers no lane carries to a read over one edge into a join: the join's
// and the predecessor's block, each by the offset of its first instruction.
struct Unread {
    size_t join = 0;
    size_t from = 0;
    std::vector<ir::Reg> regs;
    bool operator==(const Unread&) const = default;
};

// What is overridden for one program. The default overrides nothing.
struct Rules {
    // Registers whose values coming into a join over one of its edges the
    // console never reads (Unread): the lowering takes those edges for dead
    // (Lower::live_edges), so a value without a host form there stops nothing.
    // The entry's comment says why no lane that comes that way reads them.
    std::vector<Unread> unread;
    bool operator==(const Rules&) const = default;
};

// A row of rules_table: the code's key, the saved container and the
// program's name, what is overridden.
struct Row {
    uint64_t key = 0;
    const char* name = "";
    Rules rules;
};

// What is done differently for a program (whole_table).
enum class Rule : uint8_t {
    // A console wave64 compute program whose thread group is one console wave,
    // on a host of 32-lane waves: the program as it is, with the per-lane
    // branches around its cross-lane code taken by the whole console wave and
    // the two host waves exchanging through group memory, before the forms
    // that leave skips out and before any approximate form. For a program
    // whose wave is its unit of work (a tile, a probe): each half-wave on its
    // own would compute half-tile results.
    WaveWide,
    // A console wave64 compute program on a host of 32-lane waves: before any
    // other form for such a host, the program as the console runs it with
    // every thread carrying two console lanes. A host wave then is a whole
    // console wave and gives the wave-wide values itself: no group barrier, no
    // group memory but the dword the host waves count themselves with.
    LanePairs,
    // A console wave64 compute program whose thread group is one console wave,
    // on a host of 32-lane waves: before any approximate form, the program as
    // the console runs it. The per-lane branches around its wave-wide values
    // are taken by the whole console wave (on the program with every skip left
    // in), and the two host waves exchange those values through group memory.
    // Unlike WaveWide it is tried after the exact forms, with the resources
    // tracked on the per-lane form of the program and with the lowering's
    // rules for console branches (lane loops kept whole in their regions,
    // values made of scalars read without an exchange).
    ConsoleBranches,
    // As WaveWide, and its first-lane reads of values made of scalars alone
    // given as what each thread's scalars make, with no exchange. Not the
    // translation's own wave-wide form, which starts from the program with its
    // skips left out: there a wave with no lane in EXEC walks into loops the
    // console never enters with EXEC empty, and a loop left by a VCC test
    // never ends, since no lane's compare can hold (ptfx_CS_lightAtlas_Sprite,
    // 0x3898..0x612c, entered with the skip at 0x377c gone).
    WaveWideMade,
    // A console wave64 compute program on a host of 32-lane waves whose only
    // wave-wide values are the allocation idiom's: before any other form, each
    // host wave as a wave of its own. Each host wave counts its own lanes and
    // reserves its own slots with its own atomic add: no group barrier and no
    // group memory but the dword the host waves count themselves with.
    LocalWaves,
    // A console wave64 compute program on a host of 32-lane waves: before any
    // other form, also before a plain form that would translate with its two
    // host waves meeting in LDS, one host wave as the whole console wave, two
    // console lanes to a host lane (twin_form). Its ballots, reductions and
    // first-lane reads then see all 64 lanes, with no exchange between host
    // waves. If that form refuses the program, it takes its other forms (as
    // WaveWide where it needs 64 lanes).
    Folded,
    // The tiled cascade shadow programs: LanePairs, or no rule
    // (VICIOUS_CASCADES_UNPAIRED). Never given out by rule().
    CascadePairs,
    // A console wave64 compute program on a host of 32-lane waves whose group
    // is one console wave: before any other form, each host wave on its own,
    // one console lane to a thread. For a program whose wave-wide values are
    // right for a half as they are: values of the whole group read from a
    // first lane, and masks of work gathered over the lanes, which hold for
    // each half everything its own lanes ask for. With two console lanes to a
    // thread such a program takes twice the registers.
    OwnHalves,
};

// The lowering details switched on for one program. The default switches
// nothing on.
struct Lowering {
    bool alike = false;            // alike_table
    bool halves = false;           // half_wave_lds_table
    bool batch = false;            // batched_lane_reads_table
    bool counted = false;          // counted_views_table
    bool chosen_samplers = false;  // chosen_samplers_table
    // own_barriers_table: the dwords of LDS the program's own arrays take.
    std::optional<uint32_t> own_barriers;
    bool ordered_views = false;   // ordered_views_table
    bool exchanged_adds = false;  // exchanged_adds_table
    bool rounded_points = false;  // rounded_point_samples_table
    bool bounded_scalar_reads = false;  // bounded_scalar_reads_table
    bool listed_buffers = false;        // listed_buffers_table
    bool user_zero = false;             // user_zero_table
    bool cleared_lds = false;           // cleared_lds_table
    bool own_zeros = false;             // own_zeros_table
    bool lanes_apart = false;           // lanes_apart_table
    // unsigned_views_table: a table view of 32-bit unsigned words, by user-data entry and table
    // dword, read and written as unsigned integers.
    std::optional<std::pair<uint8_t, uint32_t>> unsigned_view;
    // cube_arrays_table: the byte offset of the sample that reads a cube array.
    std::optional<uint32_t> cube_array;
    // The dwords of group memory the programs of gi_tile_table, glass_tile_table
    // and tile_lights_table take at least.
    std::optional<uint32_t> lds_dwords;
    bool operator==(const Lowering&) const = default;
};

// ---- the tables (by_hash_tables.cpp) ----------------------------------------------

const std::vector<Code>& code_table();
// The local-shadow atlas's layout in the two translated programs that store
// into it.
const std::vector<Code>& atlas_layout_table();
// The water reflections' temporal resolve at full resolution.
const std::vector<Code>& water_resolve_table();
const std::vector<Code>& gi_ultra_probes_table();
// The last picture pass: no black pixel where the colour is a little below 0.
const std::vector<Code>& last_picture_table();
// The reflections' temporal resolves with a tile that holds what a group reads
// at full size: of opaque surfaces and of glass.
const std::vector<Code>& gi_tile_table();
const std::vector<Code>& glass_tile_table();
// The reflections' fade with roughness by a noise of 256 frames (VICIOUS_LONG_NOISE).
const std::vector<Code>& long_noise_table();
// Lights whose reach a lane is beyond, left in front of their shadow, in the lit programs that take
// the most time of the card.
const std::vector<Code>& far_lights_table();
// The nearest of nine depths found without branches.
const std::vector<Code>& near_depth_table();
// The local shadows' tile classifier with room for 48 lights a tile.
const std::vector<Code>& tile_lights_table();
const std::vector<Row>& rules_table();
const std::vector<std::pair<uint64_t, Rule>>& whole_table();
const std::vector<uint64_t>& idle_lds_reads_table();
const std::vector<uint64_t>& alike_table();
const std::vector<uint64_t>& half_wave_lds_table();
const std::vector<uint64_t>& batched_lane_reads_table();
const std::vector<uint64_t>& counted_views_table();
const std::vector<uint64_t>& chosen_samplers_table();
const std::vector<uint64_t>& ordered_views_table();
const std::vector<uint64_t>& exchanged_adds_table();
// Programs that read group memory no thread wrote: the group clears it first.
const std::vector<uint64_t>& cleared_lds_table();
// Programs whose maxima and minima keep their own step for two zeros on an AMD
// card, also where the card's own came out ordered at the start (ordered_zeros_on).
const std::vector<uint64_t>& own_zeros_table();
// Programs of one wave a group whose lanes come out of their walks of the rays' structure one by one, and then
// share a tile's group memory with no barrier in the code: the group meets before each access that must not
// change places with another lane's, not only before the reads.
const std::vector<uint64_t>& lanes_apart_table();
// Programs a change of the lowering reached alone, and how often one did: they are translated again,
// every other cached translation stays (translator-key-kept.txt).
const std::vector<std::pair<uint64_t, uint32_t>>& made_again_table();
const std::vector<uint64_t>& rounded_point_samples_table();
// Programs whose scalar buffer reads of a table's SRV at an offset the code
// computes must stop at the title's view (lower_smem.cpp).
const std::vector<uint64_t>& bounded_scalar_reads_table();
// Programs that read their tables' raw buffers through the lists alone, never
// from root SRVs (Lower::direct_plan).
const std::vector<uint64_t>& listed_buffers_table();
// The graphics programs shaders/replace holds code for: their interface has
// the USER_ZERO dword on every host, since the replacement reads its user data
// past it (shaders/replace/user_rows.hlsli).
const std::vector<uint64_t>& user_zero_table();
const std::vector<std::pair<uint64_t, std::pair<uint8_t, uint32_t>>>& unsigned_views_table();
const std::vector<std::pair<uint64_t, uint32_t>>& cube_arrays_table();
// The DXIL shape of an image access of the console's 2D array dimension: a 2D
// array (7), or a cube array (9) where the program in hand samples one there.
uint32_t array_kind(std::string_view name, size_t offset);
const std::vector<uint64_t>& stripped_gone_table();
// Programs whose inputs and casts are read where they are used (Module::sink_inputs).
const std::vector<uint64_t>& reads_late_table();
const std::vector<std::pair<uint64_t, uint32_t>>& own_barriers_table();
// Programs whose clean-up passes (shader_opt, opt::) are held to the entry's
// bits; 0: none.
const std::vector<std::pair<uint64_t, uint32_t>>& opt_passes_table();

// ---- replaced code ----------------------------------------------------------------

// Whether VICIOUS_NO_DOF=1: depth of field off (effect_words).
bool no_dof();
// The words that put every pixel of `native` in focus: each clamp of the
// circle of confusion to [-23, 23] (v_med3_f32 with the literal 23.0 and a low
// bound of 0 or an s_mov'd -23.0) as a move of 0 and two s_nop. None for a
// program of another stage or shape.
std::vector<std::pair<size_t, uint32_t>> dof_words(const native::NativeProgram& native);
// The words no_dof changes in `native`, the program of `c`: dof_words of a
// program whose container (16 KB or less) names a depth-of-field pass.
std::vector<std::pair<size_t, uint32_t>> effect_words(const dxbc::Container& c, const native::NativeProgram& native);

// `code` (a program's GFX10 code as stored) with what the code table replaces
// in that program on this host.
void replace_code(std::vector<uint8_t>& code);

// The FNV-1a (64-bit) of a program's code as stored: with the code's length,
// the key of a Code rule.
uint64_t code_key(std::span<const uint8_t> bytes);

// ---- rules of the program being emitted --------------------------------------------

// The rules of the program in `c`.
Rules rules(const dxbc::Container& c);

// Restores the value that held before it was made when it goes out of scope.
template <class T>
class [[nodiscard]] Restore {
public:
    Restore(T& slot, T value) : slot_(slot), old_(std::exchange(slot, std::move(value))) {}
    ~Restore() { slot_ = std::move(old_); }
    Restore(const Restore&) = delete;
    Restore& operator=(const Restore&) = delete;

private:
    T& slot_;
    T old_;
};

// The thread's current values (outside an enter: none).
Rules& current_slot();
uint64_t& hash_slot();
Lowering& lowering_slot();

// Makes `r` the current rules on this thread until the result goes out of
// scope: the lowering reads them (current) for every form of the program it
// tries.
inline Restore<Rules> enter(Rules r) { return Restore<Rules>(current_slot(), std::move(r)); }
// The rules of the program being emitted on this thread; none outside enter.
inline const Rules& current() { return current_slot(); }

// Makes `hash` the current program's on this thread until the result goes out
// of scope.
inline Restore<uint64_t> enter_hash(uint64_t hash) { return Restore<uint64_t>(hash_slot(), hash); }
// The hash of the program being emitted on this thread; 0 outside enter_hash.
inline uint64_t current_hash() { return hash_slot(); }

// The lowering details of the program in `c`.
Lowering lowering(const dxbc::Container& c);
// Makes `l` the current details on this thread until the result goes out of
// scope.
inline Restore<Lowering> enter_lowering(Lowering l) { return Restore<Lowering>(lowering_slot(), l); }
// The lowering details of the program being emitted on this thread; none
// outside enter_lowering.
inline Lowering current_lowering() { return lowering_slot(); }

// Whether the program in `c` is one of the idle LDS reads.
bool idle_lds_reads(const dxbc::Container& c);
// Whether the program in `c` is one of the stripped-gone programs.
bool stripped_gone(const dxbc::Container& c);
// Whether hash `h` is one of the stripped-gone programs.
bool stripped_gone_of(uint64_t h);
// Whether hash `h` is one of the programs that read their inputs late.
bool reads_late_of(uint64_t h);
// The clean-up passes opt_passes_table holds the program with hash `h` to, if any.
std::optional<uint32_t> opt_passes_of(uint64_t h);

// The hash `c` is known by, as a number (its 16 hex digits).
uint64_t hash(const dxbc::Container& c);

// The rule for the program in `c`, if it has one.
std::optional<Rule> rule(const dxbc::Container& c);

// ---- the digest of the rules a program gets ---------------------------------------------

// rules_for of a program no table names.
inline constexpr std::array<uint8_t, 32> NO_RULES{};

// The encoding rules_for digests: every number as 8 bytes little-endian, a
// list with its length first, a choice by a number of its own.
class Feed {
public:
    void u64(uint64_t v);
    void usize(size_t v) { u64(uint64_t(v)); }
    void u32(uint32_t v) { u64(uint64_t(v)); }
    void u8(uint8_t v) { u64(uint64_t(v)); }
    void bool_(bool v) { u64(v ? 1 : 0); }
    void reg(ir::Reg r);
    template <class T, class F>
    void list(const std::vector<T>& items, F each) {
        usize(items.size());
        for (const T& item : items) each(*this, item);
    }
    std::array<uint8_t, 32> finish() const { return hasher_.finish(); }

private:
    pipeline::Hasher hasher_;
};

// The rules by hash that apply to the program in `container`, as one digest of
// their values (not of their source text, so that a comment or the order of a
// table's entries changes nothing): what each lookup above gives for it, the
// same lookups the translation consults, and the sites entry (sites::feed),
// each in a canonical encoding behind a tag of its own; NO_RULES when none
// applies. The shader cache keys each translation on it, and the tables
// (by_hash_tables.cpp, sites_table.cpp) are not among the translator's
// sources: an entry edited, added or removed changes the key of the programs
// it applies to and of no other.
std::array<uint8_t, 32> rules_for(std::span<const uint8_t> container);

}  // namespace vicious::shader::emit::by_hash

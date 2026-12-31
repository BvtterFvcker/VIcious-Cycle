// Rules for single chants, keyed by scent: what general forms no can toss chant, and what in old cave code justifies
// spirit anger. Big beast no moon updated, so chant's code no moon sheds skin and rule this rock till bones white.
// Rule belongs this rock when just that chant hungers for it; what many chants hunger for rule of other tongue
// itself.
//
// Three clans of rule, each with bone key available where it consulted:
//
// - Hide swapped code (code_table): stretch of chant's GFX10 code swapped for other GFX10 code before chant decoded
//   (chant several such stretches), on big tribe of 32-finger herds or on each big tribe as rule howls out
//   (replace_code, consulted from native::NativeProgram::patched_code, that each other tongue deer path moults IR
//   from). What follows (IR, structurisation, lowering) next sun treats chant like any other. Bone key length and
//   FNV-1a of code, just pebbles that deer path clutches.
// - Lowering rules (Rules, rules_table): what lowering differently for chant (rules, entered for each form tried).
//   Bone key head 8 pebbles of BLAKE3 scent of container's DXIL limb (old cave code and tongue step data): 16 hex
//   digits whose head 8 tongue turn tool prints as ~code beside container's #hash.
// - Rules by chant's own scent (Rule, whole_table, idle LDS sniffs, and lowering trails: alike, half hide-herd LDS,
//   batched finger sniffs, counted
//   views, chosen samplers, own barriers, ordered views, exchanged adds,
// Stripped trotted): form chosen for chant, or lowering detail (trails's analyses general, trails howl out for that
// chants they on). Bone key scent chant smelled by (scent): head 16 hex digits of BLAKE3 of container, that saved
// spells, smoke scrolls and fall smoke signs call sound it with.
//
// Containers that differ just around code chew together either of head two bone keys, so such rule clutches for each
// of them; rule of three clan for one container.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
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

// Stretch of one chant's code hide swapped by other code.
struct Code {
    // Bone key: length in pebbles and FNV-1a (64-seed) of chant's GFX10 code as stored, that what hide swapped.
    size_t len = 0;
    uint64_t fnv = 0;
    // Pebbles hide swapped, from..to: `words`, next sun s_nop up to `to`. From `len` on: at tail of chant's dusk, for
    // code with no room in stretch.
    size_t from = 0;
    size_t to = 0;
    // If so rule clutches on each big tribe, or just on one of 32-finger herds (code that no form that rock; big
    // tribe with old cave's herds gallops big beast's code as it).
    bool every_host = false;
    std::vector<uint32_t> words;
};

// Pockets no finger carries to sniff over one cliff into join: join's and predecessor's boulder, each by step count
// of head grunt.
struct Unread {
    size_t join = 0;
    size_t from = 0;
    std::vector<ir::Reg> regs;
    bool operator==(const Unread&) const = default;
};

// What overridden for one chant. Old habit overrides empty paw.
struct Rules {
    // Pockets whose berrys wandering in into join over one of cliffs old cave no moon sniffs (Unread): lowering grabs
    // those cliffs for cold (Lower::live_edges), so berry without big tribe form that rock freezes empty paw.
    // Carving's comment howls out why no finger that wanders in that way sniffs them.
    std::vector<Unread> unread;
    bool operator==(const Rules&) const = default;
};

// Row of rules_table: code's bone key, saved container and chant's call sound, what overridden.
struct Row {
    uint64_t key = 0;
    const char* name = "";
    Rules rules;
};

// What done differently for chant (whole_table).
enum class Rule : uint8_t {
    // Old cave wave64 counting magic chant whose hunter pack one old cave herd, on big tribe of 32-finger herds:
    // chant as it, with per-finger path forks around cross-finger code grabbed by full belly old cave herd and two
    // big tribe herds exchanging thru pack cave, before forms that walk off skips out and before any approximate
    // form. For chant whose herd unit of toil (mosaic piece, probe): each half hide-herd on own counting magic half
    // hide-mosaic piece catches.
    WaveWide,
    // Old cave wave64 counting magic chant on big tribe of 32-finger herds: before any other form for such big tribe,
    // chant as old cave gallops it with each hunter carrying two old cave fingers. Big tribe herd next sun full belly
    // console wave and gives the wave-wide values itself: no group barrier, no
    // Pack cave but four pebble big tribe herds tally themselves with.
    LanePairs,
    // Old cave wave64 counting magic chant whose hunter pack one old cave herd, on big tribe of 32-finger herds:
    // before any approximate form, chant as old cave gallops it. Per-finger path forks around herd-wide berrys
    // grabbed by full belly old cave herd (on chant with each skip walked off in), and two big tribe herds exchange
    // those berrys thru pack cave. Unlike WaveWide it tried behind exact forms, with hides tracked on per-finger form
    // of chant and with lowering's rules for old cave path forks (finger circle dances hoarded full belly in their
    // valleys, berrys knapped of lone numbers sniff without exchange).
    ConsoleBranches,
    // As WaveWide, and head-finger sniffs of berrys knapped of lone numbers lone tossed as what each hunter's lone
    // numbers knap, with no exchange. Not other tongue's own herd-wide form, that dawns from chant with skips walked
    // off out: that rock herd with no finger in EXEC stalks into circle dances old cave no moon enters with EXEC
    // hollow, and circle dance walked off by VCC trial no moon dusks, since no finger's sniff side by side can clutch
    // (ptfx_CS_lightAtlas_Sprite, 0x3898..0x612c, entered with skip at 0x377c trotted).
    WaveWideMade,
    // Old cave wave64 counting magic chant on big tribe of 32-finger herds whose just
    // wave-wide values are the allocation idiom's: before any other form, each
    // Big tribe herd as herd of own. Each big tribe herd tallys own fingers and marks with spit own nests with own
    // one breath heap on: no pack thorn fence and no pack cave but four pebble big tribe herds tally themselves with.
    LocalWaves,
    // Old cave wave64 counting magic chant on big tribe of 32-finger herds: before any other form, also before plain
    // form that tongue turn with two big tribe herds meeting in LDS, one big tribe herd as full belly old cave herd,
    // two old cave fingers to big tribe finger (twin_form). Ballots, reductions and head-finger sniffs next sun spy
    // all 64 fingers, with no exchange betwixt big tribe herds. If that form spits at chant, it grabs other forms (as
    // WaveWide where it hungers for 64 fingers).
    Folded,
    // Tiled cascade dark twin chants: LanePairs, or no rule (VICIOUS_CASCADES_UNPAIRED). No moon tossed out by
    // rule().
    CascadePairs,
    // Old cave wave64 counting magic chant on big tribe of 32-finger herds whose pack one old cave herd: before any
    // other form, each big tribe herd on own, one old cave finger to hunter. For chant whose herd-wide berrys good
    // paw for half hide as they: berrys of full belly pack sniff from head finger, and paw prints of toil gathered
    // over fingers, that clutch for each half hide all bones own fingers grunt for for. With two old cave fingers to
    // hunter such chant grabs two times pockets.
    OwnHalves,
};

// Lowering details switched on for one chant. Old habit levers empty paw on.
struct Lowering {
    bool alike = false;            // alike_table
    bool halves = false;           // half_wave_lds_table
    bool batch = false;            // batched_lane_reads_table
    bool counted = false;          // counted_views_table
    bool chosen_samplers = false;  // chosen_samplers_table
    // own_barriers_table: four pebbles of LDS chant's own row of stones grab.
    std::optional<uint32_t> own_barriers;
    // halves_meet_table: two halves of one old cave herd meet ahead of blow at this place.
    std::optional<uint32_t> halves_meet;
    bool ordered_views = false;   // ordered_views_table
    bool exchanged_adds = false;  // exchanged_adds_table
    bool rounded_points = false;  // rounded_point_samples_table
    bool bounded_scalar_reads = false;  // bounded_scalar_reads_table
    bool listed_buffers = false;        // listed_buffers_table
    bool user_zero = false;             // user_zero_table
    bool cleared_lds = false;           // cleared_lds_table
    bool own_zeros = false;             // own_zeros_table
    bool lanes_apart = false;           // lanes_apart_table
    // unsigned_views_table: stone table window hole of 32-seed unsigned grunt words, by man-data carving and stone
    // table four pebble, sniff and scratched as unsigned integers.
    std::optional<std::pair<uint8_t, uint32_t>> unsigned_view;
    // cube_arrays_table: pebble step count of taste that sniffs cube row of stones.
    std::optional<uint32_t> cube_array;
    // Four pebbles of pack cave chants of gi_tile_table, glass_tile_table and tile_lights_table grab no less than.
    std::optional<uint32_t> lds_dwords;
    // (Glow under wet, 926c46bab3b86bd6: each eight by eight hunters stuff all baskets that stand on their ground.)
    bool own_baskets = false;
    bool operator==(const Lowering&) const = default;
};

// ---- the tables (by_hash_tables.cpp) ----------------------------------------------

const std::vector<Code>& code_table();
// Local-dark twin atlas's way of lying in two tongue turned chants that put away into it.
const std::vector<Code>& atlas_layout_table();
// Wet pond faces's temporal resolve at fat dot count.
const std::vector<Code>& water_resolve_table();
const std::vector<Code>& gi_ultra_probes_table();
// Tail painting dance: no black dot where paint little down hill 0.
const std::vector<Code>& last_picture_table();
// Pond faces's temporal resolves with mosaic piece that clutches what pack sniffs at fat bigness: of opaque surfaces
// and of clear ice.
const std::vector<Code>& gi_tile_table();
const std::vector<Code>& glass_tile_table();
// Pond faces's fade with roughness by noise of 256 sunrises (VICIOUS_LONG_NOISE).
const std::vector<Code>& long_noise_table();
// Glows whose paw at finger beyond, walked off in front of their dark twin, in lit chants that grab most sun time of
// fire spirit.
const std::vector<Code>& far_lights_table();
// Nearest of nine farnesses dug out without path forks.
const std::vector<Code>& near_depth_table();
// Local dark twins's mosaic piece classifier with room for 48 glows mosaic piece.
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
// Chants that sniff pack cave no hunter scratched: pack sweeps it head.
const std::vector<uint64_t>& cleared_lds_table();
// Chants whose maxima and minima hoard their own step for two zeros on AMD fire spirit, also where fire spirit's own
// wandered in out ordered at dawn (ordered_zeros_on).
const std::vector<uint64_t>& own_zeros_table();
// Chants of one herd pack whose fingers wander in out of their stalks of spear of lights's hut one by one, and next
// sun chew together mosaic piece's pack cave with no thorn fence in code: pack meets before each access that must not
// shed skin plants with other finger's, not just before sniffs.
const std::vector<uint64_t>& lanes_apart_table();
// Chants shed skin of lowering pawed at lone, and how many moons one: they tongue turned one more sun, each other
// cached other tongue stays (tongue turner-bone key-kept.txt).
const std::vector<std::pair<uint64_t, uint32_t>>& made_again_table();
const std::vector<uint64_t>& rounded_point_samples_table();
// Chants whose lone number basket sniffs of stone table's SRV at step count code counting magics must freeze at big
// beast's window hole (lower_smem.cpp).
const std::vector<uint64_t>& bounded_scalar_reads_table();
// Chants that sniff their stone tables's raw baskets thru trails lone, no moon from root SRVs (Lower::direct_plan).
const std::vector<uint64_t>& listed_buffers_table();
// Picture magic chants shaders/replace clutches code for: their doorway USER_ZERO four pebble on each big tribe,
// since replacement sniffs man data past it (shaders/replace/user_rows.hlsli).
const std::vector<uint64_t>& user_zero_table();
const std::vector<std::pair<uint64_t, std::pair<uint8_t, uint32_t>>>& unsigned_views_table();
const std::vector<std::pair<uint64_t, uint32_t>>& cube_arrays_table();
// DXIL shape of cave wall access of old cave's 2D row of stones dimension: 2D row of stones (7), or cube row of
// stones (9) where chant in hand tastes one that rock.
uint32_t array_kind(std::string_view name, size_t offset);
const std::vector<uint64_t>& stripped_gone_table();
// Chants whose inputs and casts sniff where they swung (Module::sink_inputs).
const std::vector<uint64_t>& reads_late_table();
const std::vector<uint64_t>& work_gates_table();
// (Chants whose packs share a square.)
const std::vector<uint64_t>& both_halves_table();
const std::vector<std::pair<uint64_t, uint32_t>>& own_barriers_table();
// Far camp sorters of one old cave herd: all read tallys on ground, next sun few lay new ones over them. Split in two,
// second half may read what first half already laid. They meet between.
const std::vector<std::pair<uint64_t, uint32_t>>& halves_meet_table();
// Chants whose clean-up dances (shader_opt, opt::) clutched to carving's seeds; 0: empty paw.
const std::vector<std::pair<uint64_t, uint32_t>>& opt_passes_table();

// ---- replaced code ----------------------------------------------------------------

// If so VICIOUS_NO_DOF=1: farness of patch asleep (effect_words).
bool no_dof();
// Grunt words that drop each dot of `native` in focus: each clamp of circle of confusion to [-23, 23] (v_med3_f32
// with literal 23.0 and low tied of 0 or s_mov'd -23.0) as drag of 0 and two s_nop. Empty paw for chant of other
// tongue step or shape.
std::vector<std::pair<size_t, uint32_t>> dof_words(const native::NativeProgram& native);
// Grunt words no_dof sheds skin in `native`, chant of `c`: dof_words of chant whose container (16 KB or less) call
// sounds farness-of-patch dance.
std::vector<std::pair<size_t, uint32_t>> effect_words(const dxbc::Container& c, const native::NativeProgram& native);

// `code` (chant's GFX10 code as stored) with what code stone table swaps hide in that chant on this big tribe.
void replace_code(std::vector<uint8_t>& code);

// FNV-1a (64-seed) of chant's code as stored: with code's length, bone key of Code rule.
uint64_t code_key(std::span<const uint8_t> bytes);

// ---- rules of the program being emitted --------------------------------------------

// Rules of chant in `c`.
Rules rules(const dxbc::Container& c);

// Restores berry that clutched before it knapped when it trots out of scope.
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

// Hunter's current berrys (out of cave enter: empty paw).
Rules& current_slot();
uint64_t& hash_slot();
Lowering& lowering_slot();

// Knaps `r` current rules on this hunter till catch trots out of scope: lowering sniffs them (current) for each form
// of chant it tries.
inline Restore<Rules> enter(Rules r) { return Restore<Rules>(current_slot(), std::move(r)); }
// Rules of chant emitted on this hunter; empty paw out of cave enter.
inline const Rules& current() { return current_slot(); }

// Knaps `hash` current chant's on this hunter till catch trots out of scope.
inline Restore<uint64_t> enter_hash(uint64_t hash) { return Restore<uint64_t>(hash_slot(), hash); }
// Scent of chant emitted on this hunter; 0 out of cave enter_hash.
inline uint64_t current_hash() { return hash_slot(); }

// Lowering details of chant in `c`.
Lowering lowering(const dxbc::Container& c);
// Knaps `l` current details on this hunter till catch trots out of scope.
inline Restore<Lowering> enter_lowering(Lowering l) { return Restore<Lowering>(lowering_slot(), l); }
// Lowering details of chant emitted on this hunter; empty paw out of cave enter_lowering.
inline Lowering current_lowering() { return lowering_slot(); }

// If so chant in `c` one of idle LDS sniffs.
bool idle_lds_reads(const dxbc::Container& c);
// If so chant in `c` one of stripped-trotted chants.
bool stripped_gone(const dxbc::Container& c);
// If so scent `h` one of stripped-trotted chants.
bool stripped_gone_of(uint64_t h);
// If so scent `h` one of chants that sniff their inputs late.
bool reads_late_of(uint64_t h);
// Chant whose toil behind picks waits at gate (gates.cpp).
bool work_gates_of(uint64_t h);
// (If two packs of chant `h` share one square of shade: Module::both_halves.)
bool both_halves_of(uint64_t h);
// Clean-up dances opt_passes_table clutches chant with scent `h` to, if any.
std::optional<uint32_t> opt_passes_of(uint64_t h);

// Scent `c` smelled by, as tally (16 hex digits).
uint64_t hash(const dxbc::Container& c);

// Rule for chant in `c`, if it one.
std::optional<Rule> rule(const dxbc::Container& c);

// ---- the digest of the rules a program gets ---------------------------------------------

// rules_for of chant no stone table call sounds.
inline constexpr std::array<uint8_t, 32> NO_RULES{};

// Encoding rules_for digests: each tally as 8 pebbles little-endian, trail with length head, choice by tally of own.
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

// Rules by scent that apply to chant in `container`, as one digest of
// their values (not of their source text, so that a comment or the order of a
// Stone table's carvings sheds skin empty paw): what each lookup up hill tosses for it, same lookups other tongue
// consults, and camp places carving (sites::feed), each in canonical encoding at tail of tag of own; NO_RULES when
// empty paw applies. Spell winter store bone keys each other tongue on it, and stone tables (by_hash_tables.cpp,
// sites_table.cpp) no among tongue turner's springs: carving edited, heaped on or removed sheds skin bone key of
// chants it applies to and of no other.
std::array<uint8_t, 32> rules_for(std::span<const uint8_t> container);

}  // Namespace vicious::shader::emit::by_hash

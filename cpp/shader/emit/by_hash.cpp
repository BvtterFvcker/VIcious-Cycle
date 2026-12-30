// Rules for single programs, keyed by hash (see by_hash.h); the tables are
// in by_hash_tables.cpp.
#include "shader/emit/by_hash.h"

#include <algorithm>

#include "shader/dxbc/dxbc.h"
#include "shader/emit/env.h"
#include "shader/emit/lower.h"
#include "shader/emit/sites.h"
#include "shader/emit/emit.h"
#include "shader/gfx10/isa.h"
#include "shader/translator.h"

namespace vicious::shader::emit::by_hash {

namespace {

constexpr uint32_t S_NOP = 0xBF80'0000;

// The rules of the code tables for a program's GFX10 code as stored, on this
// host, in the tables' order: a program may have several, each a stretch of
// its own.
std::vector<const Code*> code_rules(std::span<const uint8_t> code) {
    const size_t len = code.size();
    const uint64_t fnv = code_key(code);
    std::vector<const Code*> out;
    auto take = [&](const std::vector<Code>& table) {
        for (const Code& r : table)
            if ((r.every_host || host_uses_wave32()) && r.len == len && r.fnv == fnv) out.push_back(&r);
    };
    take(code_table());
    take(atlas_layout_table());
    take(water_resolve_table());
    take(gi_tile_table());
    take(glass_tile_table());
    if (long_noise_on()) take(long_noise_table());
    take(far_lights_table());
    take(near_depth_table());
    take(tile_lights_table());
    take(gi_ultra_probes_table());
    take(last_picture_table());
    return out;
}

// The first 8 bytes of a BLAKE3 digest as a number (big-endian).
uint64_t first8(std::span<const uint8_t> bytes) {
    pipeline::Hasher h;
    h.update(bytes.data(), bytes.size());
    const auto d = h.finish();
    uint64_t v = 0;
    for (size_t i = 0; i < 8; ++i) v = v << 8 | d[i];
    return v;
}

// The key of the program in `c`: see by_hash.h. nullopt without a DXIL part.
std::optional<uint64_t> key(const dxbc::Container& c) {
    const dxbc::Part* part = c.part(dxbc::DXIL);
    if (!part) return std::nullopt;
    return first8(part->data);
}

bool listed(const std::vector<uint64_t>& l, uint64_t h) { return std::find(l.begin(), l.end(), h) != l.end(); }

bool idle_lds_reads_of(uint64_t h) { return listed(idle_lds_reads_table(), h); }

Lowering lowering_of(uint64_t h) {
    Lowering l;
    l.alike = listed(alike_table(), h);
    l.halves = listed(half_wave_lds_table(), h);
    l.batch = listed(batched_lane_reads_table(), h);
    l.counted = listed(counted_views_table(), h);
    l.chosen_samplers = listed(chosen_samplers_table(), h);
    for (const auto& [k, dwords] : own_barriers_table()) {
        if (k == h) {
            l.own_barriers = dwords;
            break;
        }
    }
    l.ordered_views = listed(ordered_views_table(), h);
    l.exchanged_adds = listed(exchanged_adds_table(), h);
    l.cleared_lds = listed(cleared_lds_table(), h);
    l.lanes_apart = listed(lanes_apart_table(), h);
    l.own_zeros = amd_forms() && listed(own_zeros_table(), h);
    l.rounded_points = listed(rounded_point_samples_table(), h);
    l.bounded_scalar_reads = listed(bounded_scalar_reads_table(), h);
    l.listed_buffers = listed(listed_buffers_table(), h);
    l.user_zero = !nv_user_zero() && listed(user_zero_table(), h);
    // The resolves' larger tile takes 1,025 dwords (gi_tile_table and glass_tile_table).
    if (h == 0x7188'3e40'620a'567aull || h == 0x3499'2f2b'65a7'89a5ull) l.lds_dwords = 1025;
    // 48 weights for each of the tile classifier's 64 lanes (tile_lights_table).
    if (h == 0x2620'6188'6907'2a85ull) l.lds_dwords = 48 * 64;
    for (const auto& [k, place] : unsigned_views_table()) {
        if (k == h) {
            l.unsigned_view = place;
            break;
        }
    }
    for (const auto& [k, offset] : cube_arrays_table()) {
        if (k == h) {
            l.cube_array = offset;
            break;
        }
    }
    return l;
}

std::optional<Rule> rule_of(uint64_t h) {
    for (const auto& [k, r] : whole_table()) {
        if (k != h) continue;
        // VICIOUS_CASCADES_UNPAIRED: the six tiled cascade shadow programs
        // take the forms every other program takes instead. With two console
        // lanes to a host thread the wave-wide values they filter by came out
        // tile by tile as dark blocks on foliage, fences and clothes.
        if (r != Rule::CascadePairs) return r;
        if (cascades_unpaired_on()) return std::nullopt;
        return Rule::LanePairs;
    }
    return std::nullopt;
}

}  // namespace

bool no_dof() {
    static const bool on = [] {
        const auto v = env_var("VICIOUS_NO_DOF");
        return v && *v == "1";
    }();
    return on;
}

std::vector<std::pair<size_t, uint32_t>> dof_words(const native::NativeProgram& native) {
    constexpr uint32_t MAX = 0x41b8'0000;  // 23.0
    constexpr uint32_t MIN = 0xc1b8'0000;  // -23.0
    constexpr uint32_t LITERAL = 0xff, ZERO = 0x80;  // operand codes: a literal, the inline 0
    std::vector<std::pair<size_t, uint32_t>> out;
    if (native.stage != native::HwStage::Ps && native.stage != native::HwStage::Cs) return out;
    std::vector<gfx10::Instruction> insns;
    gfx10::Refusal refusal;
    if (!gfx10::decode(native.code.data(), native.code.size(), insns, refusal)) return out;
    std::vector<uint32_t> lows;
    for (const gfx10::Instruction& i : insns) {
        const std::vector<uint32_t>& w = i.words;
        // s_mov_b32 s<d>, -23.0
        if (w.size() == 2 && w[1] == MIN && (w[0] & 0xff80'ffff) == 0xbe80'03ff) {
            lows.push_back((w[0] >> 16) & 0x7f);
        } else if (w.size() == 3 && w[2] == MAX && (w[0] >> 8) == 0x00d5'5700 && (w[1] >> 27) == 0) {
            // v_med3_f32 without abs, clamp or output modifiers, its high bound the literal
            const uint32_t low = (w[1] >> 9) & 0x1ff, high = (w[1] >> 18) & 0x1ff;
            if (high == LITERAL && (low == ZERO || std::find(lows.begin(), lows.end(), low) != lows.end())) {
                const uint32_t mov = 0x7e00'0200 | ((w[0] & 0xff) << 17) | ZERO;  // v_mov_b32 v<d>, 0
                out.emplace_back(i.offset, mov);
                out.emplace_back(i.offset + 4, S_NOP);
                out.emplace_back(i.offset + 8, S_NOP);
            }
        }
    }
    return out;
}

std::vector<std::pair<size_t, uint32_t>> effect_words(const dxbc::Container& c, const native::NativeProgram& native) {
    if (!no_dof() || c.raw.size() > 16'384) return {};
    static constexpr std::string_view NAMES[] = {"CoC", "DOF", "Composite", "TileDownsample", "Downsample8x8"};
    const std::string_view bytes(reinterpret_cast<const char*>(c.raw.data()), c.raw.size());
    for (const std::string_view name : NAMES)
        if (bytes.find(name) != std::string_view::npos) return dof_words(native);
    return {};
}

void replace_code(std::vector<uint8_t>& code) {
    const auto found = code_rules(code);
    for (const Code* rule : found) {
        if (rule->from >= rule->len && code.size() < rule->to) code.resize(rule->to);
        size_t k = 0;
        for (size_t at = rule->from; at < rule->to; at += 4, ++k) {
            if (at + 4 > code.size()) throw ir::Panic{"a code rule past the program's code"};
            const uint32_t word = k < rule->words.size() ? rule->words[k] : S_NOP;
            for (size_t b = 0; b < 4; ++b) code[at + b] = uint8_t(word >> (8 * b));
        }
    }
}

uint64_t code_key(std::span<const uint8_t> bytes) {
    uint64_t h = 0xcbf2'9ce4'8422'2325ull;
    for (const uint8_t b : bytes) h = (h ^ uint64_t(b)) * 0x0000'0100'0000'01b3ull;
    return h;
}

Rules rules(const dxbc::Container& c) {
    const auto k = key(c);
    if (!k) return Rules{};
    for (const Row& row : rules_table())
        if (row.key == *k) return row.rules;
    return Rules{};
}

Rules& current_slot() {
    thread_local Rules r;
    return r;
}

uint64_t& hash_slot() {
    thread_local uint64_t h = 0;
    return h;
}

Lowering& lowering_slot() {
    thread_local Lowering l;
    return l;
}

uint32_t array_kind(std::string_view name, size_t offset) {
    const auto at = current_lowering().cube_array;
    return at && *at == offset && name == "image_sample_lz" ? 9 : 7;
}

Lowering lowering(const dxbc::Container& c) { return lowering_of(hash(c)); }

bool idle_lds_reads(const dxbc::Container& c) { return idle_lds_reads_of(hash(c)); }

bool stripped_gone(const dxbc::Container& c) { return stripped_gone_of(hash(c)); }

bool stripped_gone_of(uint64_t h) { return listed(stripped_gone_table(), h); }

bool reads_late_of(uint64_t h) { return listed(reads_late_table(), h); }

std::optional<uint32_t> opt_passes_of(uint64_t h) {
    for (const auto& [k, passes] : opt_passes_table())
        if (k == h) return passes;
    return std::nullopt;
}

uint64_t hash(const dxbc::Container& c) { return first8(c.raw); }

std::optional<Rule> rule(const dxbc::Container& c) { return rule_of(hash(c)); }

void Feed::u64(uint64_t v) {
    uint8_t b[8];
    for (size_t i = 0; i < 8; ++i) b[i] = uint8_t(v >> (8 * i));
    hasher_.update(b, 8);
}

void Feed::reg(ir::Reg r) {
    if (r == ir::kScc) {
        u64(1);
    } else if (ir::is_s(r)) {
        u64(0);
        u8(ir::number(r));
    } else {
        u64(2);
        u8(ir::number(r));
    }
}

std::array<uint8_t, 32> rules_for(std::span<const uint8_t> container) {
    std::optional<dxbc::Container> parsed;
    try {
        parsed = dxbc::Container::parse(container);
    } catch (const ir::Error&) {
        return NO_RULES;
    }
    const dxbc::Container& c = *parsed;
    const uint64_t h = hash(c);
    Feed f;
    bool any = false;
    // The Mirrors setting, in the key of the mirror's program alone: a change
    // of it makes that one again.
    if (h == MIRROR_PROGRAM) {
        any = true;
        f.u64(uint64_t(mirror_level()));
    }
    // the code table, by the code of the program translate builds from
    // (NativeProgram::patched_code), on this host
    std::optional<native::NativeProgram> program;
    try {
        program = translated_program(c);
    } catch (const ir::Error&) {
    }
    if (program) {
        for (const Code* rule : code_rules(program->code)) {
            f.u64(1);
            f.usize(rule->len);
            f.u64(rule->fnv);
            f.usize(rule->from);
            f.usize(rule->to);
            f.list(rule->words, [](Feed& g, uint32_t w) { g.u32(w); });
            f.bool_(rule->every_host);
            any = true;
        }
    }
    // the words of the depth of field left out (effect_words)
    if (program && !program->effect_words.empty()) {
        f.u64(5);
        f.list(program->effect_words, [](Feed& g, const std::pair<size_t, uint32_t>& w) {
            g.usize(w.first);
            g.u32(w.second);
        });
        any = true;
    }
    // rules_table, by the code's key
    const Rules r = rules(c);
    if (!(r == Rules{})) {
        f.u64(2);
        f.list(r.unread, [](Feed& g, const Unread& u) {
            g.usize(u.join);
            g.usize(u.from);
            g.list(u.regs, [](Feed& e, ir::Reg reg) { e.reg(reg); });
        });
        any = true;
    }
    // whole_table
    if (const auto rule = rule_of(h)) {
        f.u64(3);
        f.u64(uint64_t(*rule));
        any = true;
    }
    // the lowering lists
    const Lowering l = lowering_of(h);
    if (!(l == Lowering{})) {
        f.u64(4);
        for (const bool on : {l.alike, l.halves, l.batch, l.counted, l.chosen_samplers}) f.bool_(on);
        if (!l.own_barriers) {
            f.u64(0);
        } else {
            f.u64(1);
            f.u32(*l.own_barriers);
        }
        f.bool_(l.ordered_views);
        f.bool_(l.exchanged_adds);
        // Only where set, so every other program keeps its cached translation.
        if (l.rounded_points) f.u64(9);
        // Likewise only where set.
        if (l.bounded_scalar_reads) f.u64(10);
        // Likewise.
        if (l.listed_buffers) f.u64(23);
        // Likewise.
        if (l.unsigned_view) {
            f.u64(11);
            f.u64(l.unsigned_view->first);
            f.u32(l.unsigned_view->second);
        }
        // Likewise.
        if (l.cube_array) {
            f.u64(12);
            f.u32(*l.cube_array);
        }
        // Likewise.
        if (l.lds_dwords) {
            f.u64(14);
            f.u32(*l.lds_dwords);
        }
        // Likewise.
        if (l.user_zero) f.u64(15);
        // Likewise.
        if (l.cleared_lds) f.u64(16);
        // Likewise.
        if (l.own_zeros) f.u64(21);
        // Likewise.
        if (l.lanes_apart) f.u64(24);
        any = true;
    }
    if (idle_lds_reads_of(h)) {
        f.u64(5);
        any = true;
    }
    if (stripped_gone_of(h)) {
        f.u64(6);
        any = true;
    }
    if (reads_late_of(h)) {
        f.u64(25);
        any = true;
    }
    for (const auto& [named, times] : made_again_table())
        if (named == h) {
            f.u64(26);
            f.u32(times);
            any = true;
        }
    // opt_passes_table
    if (const auto passes = opt_passes_of(h)) {
        f.u64(8);
        f.u32(*passes);
        any = true;
    }
    // (tag 7)
    const bool fed = sites::feed(h, f);
    // The code that puts queries in place of the walks, for them alone.
    if (fed)
        for (const uint8_t b : walks_key()) f.u32(b);
    any = any || fed;
    return any ? f.finish() : NO_RULES;
}

}  // namespace vicious::shader::emit::by_hash

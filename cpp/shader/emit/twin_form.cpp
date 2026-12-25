// The twin form (twin_form.h).
#include "shader/emit/twin_form.h"

#include <cstdio>
#include <map>
#include <mutex>
#include <span>
#include <string_view>
#include <unordered_set>

#include "shader/emit/by_hash.h"
#include "shader/emit/front.h"
#include "shader/emit/lower.h"
#include "shader/twin/twin.h"

namespace vicious::shader::emit {

namespace {

// The programs that take the twin form by default: the shadow-mask and
// shadow-ray programs, every variant (hair only, sampled hair, checkerboard,
// ray-traced, each trace resolution), which otherwise split each 8 x 8 tile
// between two host waves: blocky shadows, black hair and dark blotches in
// the mirror. Also the hair tile classification, whose wave is one 8 x 8
// tile: it ORs the tile's hair coverage over the whole wave and lists the
// tile once per wave; split between two host waves each half decides for
// the tile on its own half. Name parts of the title's programs.
constexpr std::string_view kTwinnedByDefault[] = {
    "CS_GenerateShadowMasks",
    "CS_TraceShadowRays",
    "CS_HairTileClassify",
};

// Programs the split forms keep: those that cost less as two host waves than
// in the twin form (the particle light atlas).
constexpr std::string_view kLeftOutByDefault[] = {"lightAtlas"};

// Whether a part of `c` holds one of `texts`.
bool container_holds(const dxbc::Container& c, std::span<const std::string_view> texts) {
    for (const std::string_view text : texts) {
        for (const dxbc::Part& p : c.parts) {
            const auto* at = reinterpret_cast<const char*>(p.data.data());
            const std::string_view data(at, p.data.size());
            if (data.find(text) != std::string_view::npos) return true;
        }
    }
    return false;
}

// Whether an instruction meets the other lanes (LDS beyond a swizzle or a
// permute, a group barrier): a program in the twin form with one takes every
// branch on a lane mask wave-wide.
bool shares_lanes(const ir::Inst& i) {
    if (i.name == "s_barrier") return true;
    return i.fields.form == VICIOUS_GFX10_F_DS &&
           !(i.name.starts_with("ds_swizzle") || i.name.find("permute") != std::string_view::npos);
}

// The branches a program in the twin form takes wave-wide: every branch on a
// lane mask when the program uses LDS or group barriers, else none.
std::unordered_set<size_t> wave_wide_branches(const ir::Program& p, const structure::Structured& st) {
    bool shares = false;
    for (const ir::Block& b : p.blocks)
        for (const ir::Inst& i : b.insts) shares = shares || shares_lanes(i);
    std::unordered_set<size_t> out;
    if (!shares) return out;
    for (size_t b = 0; b < p.blocks.size(); ++b)
        if (b < st.wave_any.size() && st.wave_any[b] >= 0) out.insert(b);
    return out;
}

// Whether the console code sets EXEC to every lane again
// (s_or_saveexec_b64 s[0:1], -1; s_mov_b64 exec, -1): lanes that left come
// back.
bool widens_exec(const native::NativeProgram& native) {
    const std::vector<uint8_t> code = native.patched_code();
    std::vector<gfx10::Instruction> list;
    gfx10::Refusal refusal;
    if (!gfx10::decode(code.data(), code.size(), list, refusal)) return false;
    for (const gfx10::Instruction& i : list) {
        const std::string_view name = gfx10::opcode_name(i.encoding, i.opcode);
        if (name.data() == nullptr || name.empty()) continue;
        const gfx10::Fields f = gfx10::fields(gfx10::view_of(i), true);
        if (f.form != VICIOUS_GFX10_F_SOP) continue;
        // (-1 is the inline constant 193)
        bool minus_one = false;
        for (uint32_t k = 0; k < f.list_len && k < VICIOUS_GFX10_LIST; ++k)
            minus_one = minus_one || (f.list[k].kind == VICIOUS_GFX10_OP_CONST && f.list[k].a == 193);
        const bool into_exec = f.dst.kind == VICIOUS_GFX10_OP_SCALAR && f.dst.a == 126;
        if (minus_one && (name.find("saveexec") != std::string_view::npos || into_exec)) return true;
    }
    return false;
}

// The tally (note_twin).
struct Tally {
    std::mutex lock;
    struct Entry {
        bool taken = false;
        size_t order = 0;
        std::string why;
    };
    std::map<uint64_t, Entry> programs;
};

Tally& tally() {
    static Tally t;
    return t;
}

std::string hex16(uint64_t h) {
    char s[17];
    std::snprintf(s, sizeof s, "%016llx", static_cast<unsigned long long>(h));
    return s;
}

}  // namespace

bool twin_wanted(const dxbc::Container& c) { return container_holds(c, kTwinnedByDefault); }

bool twin_for_split(const dxbc::Container& c) { return !container_holds(c, kLeftOutByDefault); }

HostShader twin_form(const dxbc::Container& c, const native::NativeProgram& native) {
    const twin::Twinned twinned = twin::rewrite(native);
    const native::NativeProgram& f = twinned.program;
    const ir::Program p = front::build(f);
    // The rewritten code's EXEC branches (s_cbranch_execz / _execnz on the
    // console wave's EXEC), which the wave takes together where it must
    // (structure_wide), as the console does: one host wave is one console
    // wave.
    std::unordered_set<size_t> exec_branches;
    for (size_t b = 0; b < p.blocks.size(); ++b) {
        const ir::Block& block = p.blocks[b];
        if (block.exit.kind != ir::ExitKind::Branch || block.insts.empty()) continue;
        const std::string_view last = block.insts.back().name;
        if (last == "s_cbranch_execz" || last == "s_cbranch_execnz") exec_branches.insert(b);
    }
    const auto wide_exec = [&]() -> structure::Structured {
        structure::Structured st = front::structure_wide(p, exec_branches);
        const std::unordered_set<size_t> more = wave_wide_branches(p, st);
        bool subset = true;
        for (const size_t b : more) subset = subset && exec_branches.contains(b);
        if (subset) return st;
        std::unordered_set<size_t> all = exec_branches;
        all.insert(more.begin(), more.end());
        return front::structure_wide(p, all);
    };
    // A lane taken elsewhere by an EXEC branch is gone for the rest of the
    // host's program; a console wave that sets EXEC to every lane again runs
    // it on (widens_exec): such a program takes its EXEC branches wave-wide.
    // So does one whose lanes decide them on conditions over both halves too
    // large to follow.
    const auto structured = [&]() -> structure::Structured {
        if (widens_exec(native)) return wide_exec();
        structure::Structured per_lane;
        try {
            per_lane = front::structure(p);
        } catch (const ir::Error& e) {
            if (e.kind == 1 && e.text == "lane conditions too large") return wide_exec();
            throw;
        }
        // Branches on lane masks are the wave's on the console: all 64 lanes
        // write LDS before any reads it, and every thread of the group
        // reaches a group barrier.
        const std::unordered_set<size_t> wide = wave_wide_branches(p, per_lane);
        if (wide.empty()) return per_lane;
        return front::structure_wide(p, wide);
    };
    std::optional<structure::Structured> st;
    std::optional<ir::Error> st_error;
    try {
        st = structured();
    } catch (const ir::Error& e) {
        st_error = e;
    }
    const resource::Resources res = front::track(p, f, st ? &*st : nullptr);
    const io::Io io = front::raise(p, f);
    if (st_error) throw *st_error;
    return with_folded([&] { return emit(c, f, p, *st, io, res); });
}

void note_twin(uint64_t hash, const ir::Error* refused) {
    Tally& t = tally();
    std::lock_guard g(t.lock);
    auto [it, added] = t.programs.try_emplace(hash);
    if (added) {
        it->second.order = t.programs.size();
        if (refused) it->second.why = error_text(*refused);
    }
    if (!refused) it->second.taken = true;
}

std::optional<std::string> twin_summary() {
    Tally& t = tally();
    std::lock_guard g(t.lock);
    if (t.programs.empty()) return std::nullopt;
    size_t taken = 0, refused = 0;
    const std::pair<const uint64_t, Tally::Entry>* first = nullptr;
    for (const auto& e : t.programs) {
        if (e.second.taken) {
            ++taken;
            continue;
        }
        ++refused;
        if (!first || e.second.order < first->second.order) first = &e;
    }
    std::string line = "wave64 folding: " + std::to_string(taken) + " program" + (taken == 1 ? "" : "s") +
                       " folded (one host wave per console wave, two console lanes per host lane), " +
                       std::to_string(refused) + " refused";
    if (first) line += "; first refused hash=" + hex16(first->first) + ": " + first->second.why;
    return line;
}

}  // namespace vicious::shader::emit

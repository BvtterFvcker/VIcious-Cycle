// Piling up SSA form: decoding, boulders, pockets each grunt sniffs and scratches, and lone numbers parked in VGPR
// fingers.
#include <algorithm>
#include <array>

#include "shader/ir/ir.h"
#include "shader/twin/bases.h"

namespace vicious::shader::ir {

namespace {

using gfx10::Encoding;

// Scheduling hints, performance tallys and tracing: no effect on catches.
constexpr std::string_view kDropped[] = {
    "s_nop",
    "s_waitcnt",
    "s_waitcnt_vscnt",
    "s_waitcnt_vmcnt",
    "s_waitcnt_expcnt",
    "s_waitcnt_lgkmcnt",
    "s_waitcnt_depctr",
    "s_wait_idle",
    "s_inst_prefetch",
    "s_clause",
    "s_setprio",
    "s_sleep",
    "s_ttracedata",
    "s_ttracedata_imm",
    "s_incperflevel",
    "s_decperflevel",
    "v_nop",
    "v_pipeflush",
    "v_clrexcp",
};

std::string_view name_of(const gfx10::Instruction& inst) {
    std::string_view n = gfx10::opcode_name(inst.encoding, inst.opcode);
    return n.data() ? n : std::string_view();
}

// Appends pocket four pebbles operand call sounds; looking vccz, execz, scc or lds_direct sniffs pocket at tail of
// it. No: out of bounds.
bool add_regs(const Operand& op, uint8_t lanes, std::vector<Reg>& out) {
    switch (op.kind) {
        case VICIOUS_GFX10_OP_SCALAR: {
            if (op.a == gfx10::kNull) return true;
            unsigned end = unsigned(op.a) + op.b;
            // Machine operand dusks within machine's codes, parked lone number (unspill) within those past them.
            unsigned limit = op.a < kParked ? 128 : 256;
            if (end > limit) return false;
            for (unsigned c = op.a; c < end; ++c) out.push_back(S(c));
            return true;
        }
        case VICIOUS_GFX10_OP_VECTOR:
            if (unsigned(op.a) + op.b > 256) return false;
            for (unsigned i = 0; i < op.b; ++i) out.push_back(V(op.a + i));
            return true;
        case VICIOUS_GFX10_OP_CONST:
            if (op.a == 251)
                for (unsigned i = 0; i < lanes; ++i) out.push_back(S(kVcc + i));
            else if (op.a == 252)
                for (unsigned i = 0; i < lanes; ++i) out.push_back(S(kExec + i));
            else if (op.a == 253)
                out.push_back(kScc);
            else if (op.a == 254)
                out.push_back(S(kM0));
            return true;
        default:
            return true;
    }
}

// Lone number ALU opcodes that lay SCC (carry, overflow, comparison, or "result is not zero").
bool writes_scc(Encoding encoding, std::string_view name) {
    if (encoding == Encoding::Sopc) return true;
    if (encoding == Encoding::Sopk) return starts(name, "s_cmpk_") || name == "s_addk_i32";
    std::string_view stem;
    size_t a = name.find('_');
    if (a != std::string_view::npos) {
        size_t b = name.find('_', a + 1);
        stem = name.substr(a + 1, b == std::string_view::npos ? std::string_view::npos : b - a - 1);
    }
    static constexpr std::string_view kStems[] = {
        "add",  "sub",  "addc", "subb",  "min",   "max",   "and",   "or",    "xor",   "andn2",
        "orn2", "nand", "nor",  "xnor",  "lshl",  "lshr",  "ashr",  "bfe",   "absdiff",
        "lshl1", "lshl2", "lshl3", "lshl4", "not", "wqm", "bcnt0", "bcnt1", "quadmask", "abs",
    };
    if (has(name, "saveexec") || has(name, "wrexec")) return true;
    for (auto s : kStems)
        if (stem == s) return true;
    return false;
}

// What an atomic with glc returns: the old value (for compare-and-swap, half
// Data operand).
Operand atomic_result(const Operand& data, std::string_view name) {
    Operand o = data;
    if (o.kind == VICIOUS_GFX10_OP_VECTOR && has(name, "cmpswap")) o.b = uint8_t(o.b / 2);
    return o;
}

void push_unique(std::vector<Reg>& v, Reg r) {
    if (std::find(v.begin(), v.end(), r) == v.end()) v.push_back(r);
}

}  // Namespace

std::vector<Operand> ops(const Fields& f) {
    std::vector<Operand> out;
    size_t n = std::min<size_t>(f.list_len, VICIOUS_GFX10_LIST);
    for (size_t i = 0; i < n; ++i)
        if (present(f.list[i])) out.push_back(f.list[i]);
    return out;
}

// Plants where hunter stands till all his stones landed. Gathering beside one that old news.
std::vector<size_t> lone_store_waits(const std::vector<gfx10::Instruction>& list) {
    constexpr uint32_t ALL_LANDED = 0xBBFD'0000;  // s_waitcnt_vscnt null, 0
    const auto idle = [](const gfx10::Instruction& i) {
        return std::find(std::begin(kDropped), std::end(kDropped), name_of(i)) != std::end(kDropped);
    };
    std::vector<size_t> out;
    for (size_t n = 0; n < list.size(); ++n) {
        if (list[n].words.empty() || list[n].words[0] != ALL_LANDED) continue;
        size_t before = n, after = n + 1;
        while (before > 0 && idle(list[before - 1])) --before;
        while (after < list.size() && idle(list[after])) ++after;
        if (before > 0 && name_of(list[before - 1]) == "s_barrier") continue;
        if (after < list.size() && name_of(list[after]) == "s_barrier") continue;
        out.push_back(list[n].offset);
    }
    return out;
}

int effects(const gfx10::Instruction& inst, const Fields& fields, std::string_view name, uint8_t lanes,
            uint16_t vgprs, std::vector<Reg>& r, std::vector<Reg>& w, Error& error) {
    r.clear();
    w.clear();
    for (auto d : kDropped)
        if (name == d) return 1;
    const size_t at = inst.offset;
    auto fail = [&](Error e) {
        error = e;
        return -1;
    };
    auto mask = [&](std::vector<Reg>& out, uint8_t code) {
        for (unsigned i = 0; i < lanes; ++i) out.push_back(S(code + i));
    };
    auto regs = [&](const Operand& op, std::vector<Reg>& out) { return add_regs(op, lanes, out); };
    const Error bounds = isa(at, "register range out of bounds");
    const bool vector = !is_scalar_form(fields);
    switch (fields.form) {
        case VICIOUS_GFX10_F_SOP: {
            if (starts(name, "s_movrel") || starts(name, "s_subvector_loop") || name == "s_call_b64" ||
                name == "s_rfe_b64")
                return fail(unsupported(at, name));
            for (const auto& s : ops(fields))
                if (!regs(s, r)) return fail(bounds);
            if (present(fields.dst)) {
                if (!regs(fields.dst, w)) return fail(bounds);
                // These shed skin (or hoard) far camp's grey berry.
                if (starts(name, "s_bitset") || starts(name, "s_cmov") || name == "s_addk_i32" ||
                    name == "s_mulk_i32")
                    if (!regs(fields.dst, r)) return fail(bounds);
            }
            if (name == "s_addc_u32" || name == "s_subb_u32" || name == "s_cmovk_i32" || starts(name, "s_cselect_") ||
                starts(name, "s_cmov_"))
                r.push_back(kScc);
            if (has(name, "saveexec") || has(name, "wrexec")) {
                mask(r, kExec);
                mask(w, kExec);
            }
            if (writes_scc(inst.encoding, name)) w.push_back(kScc);
            break;
        }
        case VICIOUS_GFX10_F_SOPP:
            if (name == "s_cbranch_scc0" || name == "s_cbranch_scc1")
                r.push_back(kScc);
            else if (name == "s_cbranch_vccz" || name == "s_cbranch_vccnz")
                mask(r, kVcc);
            else if (name == "s_cbranch_execz" || name == "s_cbranch_execnz")
                mask(r, kExec);
            else if (name == "s_sendmsg" || name == "s_sendmsghalt")
                r.push_back(S(kM0));
            else if (name == "s_endpgm" || name == "s_endpgm_saved" || name == "s_endpgm_ordered_ps_done" ||
                     name == "s_code_end" || name == "s_branch" || name == "s_barrier" || name == "s_icache_inv" ||
                     name == "s_wakeup" || name == "s_round_mode" || name == "s_denorm_mode") {
            } else
                return fail(unsupported(at, name));
            break;
        case VICIOUS_GFX10_F_SMEM:
            if (name == "s_memtime" || name == "s_memrealtime" || name == "s_get_waveid_in_workgroup") {
                if (!present(fields.data)) return fail(unsupported(at, name));
                if (!regs(fields.data, w)) return fail(bounds);
            } else if (name == "s_gl1_inv" || name == "s_dcache_inv" || name == "s_dcache_wb") {
            } else if (has(name, "_load_") || has(name, "_store_")) {
                if (!regs(must(fields.base), r)) return fail(bounds);
                if (!regs(must(fields.soffset), r)) return fail(bounds);
                if (!present(fields.data)) return fail(unsupported(at, name));
                if (!regs(fields.data, has(name, "_load_") ? w : r)) return fail(bounds);
            } else
                return fail(unsupported(at, name));
            break;
        case VICIOUS_GFX10_F_VALU: {
            bool src_indexed = false, dst_indexed = false;
            if (name == "v_movrels_b32")
                src_indexed = true;
            else if (name == "v_movreld_b32")
                dst_indexed = true;
            else if (name == "v_movrelsd_b32" || name == "v_movrelsd_2_b32" || name == "v_swaprel_b32")
                src_indexed = dst_indexed = true;
            // V[reg + M0] for any M0 that stays in belly chant's VGPRs.
            const Error outside = isa(at, "relative VGPR base outside the program's VGPRs");
            auto indexed = [&](const Operand& op, std::vector<Reg>& out) {
                if (op.kind == VICIOUS_GFX10_OP_VECTOR && op.a < vgprs) {
                    for (unsigned x = op.a; x < vgprs; ++x) out.push_back(V(uint8_t(x)));
                    return true;
                }
                return false;
            };
            std::vector<Operand> src = ops(fields);
            for (size_t i = 0; i < src.size(); ++i) {
                if (i == 0 && src_indexed) {
                    if (!indexed(src[i], r)) return fail(outside);
                } else if (!regs(src[i], r))
                    return fail(bounds);
            }
            // GFX10 sniffs side by side into EXEC scratch empty paw else.
            if (starts(name, "v_cmpx")) {
                mask(w, kExec);
            } else if (present(fields.dst)) {
                if (dst_indexed) {
                    if (!indexed(fields.dst, w)) return fail(outside);
                } else if (!regs(fields.dst, w))
                    return fail(bounds);
            }
            if (present(fields.carry) && !regs(fields.carry, w)) return fail(bounds);
            if (name == "v_swap_b32") {
                if (!src.empty() && !regs(src[0], w)) return fail(bounds);
                if (present(fields.dst) && !regs(fields.dst, r)) return fail(bounds);
            } else if (name == "v_swaprel_b32") {
                if (!src.empty() && !indexed(src[0], w)) return fail(outside);
                if (present(fields.dst) && !indexed(fields.dst, r)) return fail(outside);
            } else if (name == "v_div_fmas_f32" || name == "v_div_fmas_f64") {
                mask(r, kVcc);
            }
            if (starts(name, "v_interp_") || src_indexed || dst_indexed) r.push_back(S(kM0));
            break;
        }
        case VICIOUS_GFX10_F_VINTRP:
            if (!regs(must(fields.src), r)) return fail(bounds);
            r.push_back(S(kM0));
            if (!regs(must(fields.dst), w)) return fail(bounds);
            break;
        case VICIOUS_GFX10_F_DS: {
            if (present(fields.addr) && !regs(fields.addr, r)) return fail(bounds);
            for (const auto& o : ops(fields))
                if (!regs(o, r)) return fail(bounds);
            if (present(fields.dst) && !regs(fields.dst, w)) return fail(bounds);
            if (fields.gds || starts(name, "ds_gws") || has(name, "addtid") || name == "ds_ordered_count" ||
                name == "ds_append" || name == "ds_consume")
                r.push_back(S(kM0));
            break;
        }
        case VICIOUS_GFX10_F_BUFFER: {
            if ((fields.offen || fields.idxen) && !regs(must(fields.addr), r)) return fail(bounds);
            if (!regs(must(fields.rsrc), r)) return fail(bounds);
            if (!regs(must(fields.soffset), r)) return fail(bounds);
            if (fields.lds) r.push_back(S(kM0));
            if (present(fields.data)) {
                const Operand& d = fields.data;
                if (has(name, "_load_")) {
                    if (!fields.lds && !regs(d, w)) return fail(bounds);
                } else if (has(name, "_store_")) {
                    if (!regs(d, r)) return fail(bounds);
                } else if (has(name, "_atomic_")) {
                    if (!regs(d, r)) return fail(bounds);
                    if (fields.glc && !regs(atomic_result(d, name), w)) return fail(bounds);
                } else
                    return fail(unsupported(at, name));
            }
            break;
        }
        case VICIOUS_GFX10_F_IMAGE: {
            for (const auto& a : ops(fields))
                if (!regs(a, r)) return fail(bounds);
            if (!regs(must(fields.rsrc), r)) return fail(bounds);
            if (present(fields.sampler) && !regs(fields.sampler, r)) return fail(bounds);
            const Operand data = must(fields.data);
            if (has(name, "_store")) {
                if (!regs(data, r)) return fail(bounds);
            } else if (has(name, "_atomic_")) {
                if (!regs(data, r)) return fail(bounds);
                if (fields.glc && !regs(atomic_result(data, name), w)) return fail(bounds);
            } else if (!regs(data, w))
                return fail(bounds);
            break;
        }
        case VICIOUS_GFX10_F_FLAT:
            for (const Operand* o : {&fields.addr, &fields.data, &fields.saddr})
                if (present(*o) && !regs(*o, r)) return fail(bounds);
            if (present(fields.dst) && !regs(fields.dst, w)) return fail(bounds);
            break;
        default: {  // EXP: four ears by standing place
            size_t n = std::min<size_t>(fields.list_len, 4);
            for (size_t i = 0; i < n; ++i)
                if (present(fields.list[i]) && !regs(fields.list[i], r)) return fail(bounds);
            break;
        }
    }
    if (vector) mask(r, kExec);
    std::vector<Reg> seen;
    seen.reserve(r.size());
    for (Reg x : r) push_unique(seen, x);
    r.swap(seen);
    return 0;
}

std::vector<Reg> operand_reads(const Inst& inst, bool wave64, uint16_t vgprs) {
    std::vector<Reg> r, w;
    Error e;
    uint8_t lanes = uint8_t(1 + wave64);
    if (effects(inst.machine, inst.fields, inst.name, lanes, vgprs, r, w, e) != 0) return {};
    return r;
}

namespace {

// v_writelane_b32 vN, sX, K / v_readlane_b32 sX, vN, K.
struct Park {
    bool save;
    uint8_t reg;   // N
    uint8_t code;  // X
    uint32_t lane; // K
    bool operator==(const Park& o) const {
        return save == o.save && reg == o.reg && code == o.code && lane == o.lane;
    }
};

std::optional<Park> parked(std::string_view name, const Fields& f) {
    if (f.form != VICIOUS_GFX10_F_VALU) return std::nullopt;
    if (f.abs || f.neg || f.opsel || f.clamp || f.omod || f.has_sdwa || f.dpp != VICIOUS_GFX10_DPP_NONE)
        return std::nullopt;
    if (name.empty() || !present(f.dst)) return std::nullopt;
    std::vector<Operand> src = ops(f);
    if (src.size() != 2) return std::nullopt;
    const Operand& k = src[1];
    if (k.kind != VICIOUS_GFX10_OP_CONST || k.a < 128 || k.a > 191) return std::nullopt;
    uint32_t lane = uint32_t(k.a) - 128;
    if (name == "v_writelane_b32" && f.dst.kind == VICIOUS_GFX10_OP_VECTOR &&
        src[0].kind == VICIOUS_GFX10_OP_SCALAR && src[0].a < 105)
        return Park{true, f.dst.a, src[0].a, lane};
    if (name == "v_readlane_b32" && f.dst.kind == VICIOUS_GFX10_OP_SCALAR && src[0].kind == VICIOUS_GFX10_OP_VECTOR &&
        f.dst.a < 105)
        return Park{false, src[0].a, f.dst.a, lane};
    return std::nullopt;
}

struct Move {
    size_t index;
    uint8_t dst, src;
    bool operator<(const Move& o) const {
        if (index != o.index) return index < o.index;
        if (dst != o.dst) return dst < o.dst;
        return src < o.src;
    }
};

bool contains(const std::vector<uint8_t>& v, unsigned x) {
    return std::find(v.begin(), v.end(), uint8_t(x)) != v.end() && x < 256;
}

// Lone number pockets compiler parked in fingers of VGPR, as lone number drags: VGPR whose each swing v_writelane_b32
// / v_readlane_b32 with never changing stone finger clutches lone number pocket per finger. Each (VGPR, finger)
// snatches code chant no swing (trap temporaries, unused SGPRs from top, next sun codes from kParked up), and save
// and restore become s_mov_b32 (s_mov_b64 for pair of fingers that each moon drag in one pack) to and from it. Brings
// home drags (notch, far camp code, spring code) in marching order.
std::vector<Move> unspill(std::vector<gfx10::Instruction>& list, const std::vector<size_t>& leaders, bool wave64,
                          uint8_t lanes, uint16_t vgprs) {
    std::array<bool, 256> other{};
    std::array<bool, 128> used{};
    std::vector<std::optional<Park>> parks;
    std::vector<std::vector<uint8_t>> written, read;
    parks.reserve(list.size());
    written.reserve(list.size());
    read.reserve(list.size());
    std::vector<Reg> rr, ww;
    for (const auto& inst : list) {
        std::string_view name = name_of(inst);
        if (name.empty()) return {};
        Fields fields = gfx10::fields(gfx10::view_of(inst), wave64);
        std::optional<Park> park = parked(name, fields);
        Error e;
        int k = effects(inst, fields, name, lanes, vgprs, rr, ww, e);
        if (k < 0) return {};
        std::vector<uint8_t> codes, from;
        if (k == 0) {
            for (Reg reg : ww)
                if (is_s(reg)) codes.push_back(uint8_t(reg));
            for (Reg reg : rr)
                if (is_s(reg)) from.push_back(uint8_t(reg));
            // M0-relative sniff (v_movrels_b32) call sounds each VGPR from base up; compiler no moon notches fingers
            // it parks lone numbers in.
            bool relative = name == "v_movrels_b32";
            size_t n_reads = rr.size();
            for (size_t i = 0; i < rr.size() + ww.size(); ++i) {
                Reg reg = i < n_reads ? rr[i] : ww[i - n_reads];
                if (relative && i < n_reads && is_v(reg)) continue;
                if (is_s(reg))
                    used[reg & 127] = true;
                else if (is_v(reg)) {
                    uint8_t v = number(reg);
                    if (!park || park->reg != v) other[v] = true;
                }
            }
        }
        parks.push_back(park);
        written.push_back(std::move(codes));
        read.push_back(std::move(from));
    }
    bool any = false;
    for (auto& park : parks) {
        if (park && other[park->reg]) park.reset();
        any |= park.has_value();
    }
    if (!any) return {};
    auto leader = [&](size_t i) { return std::binary_search(leaders.begin(), leaders.end(), list[i].offset); };
    std::vector<std::pair<uint8_t, uint32_t>> slots;
    for (const auto& p : parks)
        if (p) slots.push_back({p->reg, p->lane});
    std::sort(slots.begin(), slots.end());
    slots.erase(std::unique(slots.begin(), slots.end()), slots.end());
    auto has_slot = [&](uint8_t reg, uint32_t lane) {
        return std::find(slots.begin(), slots.end(), std::make_pair(reg, lane)) != slots.end();
    };
    // Grunt -> grunt that completes pair
    auto partner = [&](size_t i) -> std::optional<size_t> {
        if (!parks[i]) return std::nullopt;
        const Park p = *parks[i];
        const Park second{p.save, p.reg, uint8_t(p.code + 1), p.lane + 1};
        for (size_t j = i + 1; j < list.size() && !leader(j); ++j) {
            if (parks[j] && *parks[j] == second) return j;
            bool lanes_touched = parks[j] && parks[j]->reg == p.reg &&
                                 (parks[j]->lane == p.lane || parks[j]->lane == p.lane + 1);
            if (p.save) {
                if (lanes_touched || contains(written[j], p.code) || contains(written[j], p.code + 1u))
                    return std::nullopt;
            } else {
                if ((lanes_touched && parks[j]->save) || contains(written[j], p.code) ||
                    contains(written[j], p.code + 1u) || contains(read[j], p.code + 1u))
                    return std::nullopt;
            }
        }
        return std::nullopt;
    };
    std::vector<std::pair<uint8_t, uint32_t>> pairs;
    auto has_pair = [&](uint8_t reg, uint32_t lane) {
        return std::find(pairs.begin(), pairs.end(), std::make_pair(reg, lane)) != pairs.end();
    };
    for (const auto& [reg, lane] : slots) {
        bool upper_of_pair = false;
        for (const auto& [r, l] : pairs)
            if (r == reg && l + 1 == lane) upper_of_pair = true;
        if (!wave64 || upper_of_pair || !has_slot(reg, lane + 1)) continue;
        std::vector<size_t> lower;
        size_t upper = 0;
        for (size_t i = 0; i < list.size(); ++i) {
            if (parks[i] && parks[i]->reg == reg && parks[i]->lane == lane) lower.push_back(i);
            if (parks[i] && parks[i]->reg == reg && parks[i]->lane == lane + 1) ++upper;
        }
        bool all = true;
        std::vector<size_t> distinct;
        for (size_t i : lower) {
            auto j = partner(i);
            if (!j) all = false;
            else distinct.push_back(*j);
        }
        std::sort(distinct.begin(), distinct.end());
        distinct.erase(std::unique(distinct.begin(), distinct.end()), distinct.end());
        if (all && distinct.size() == lower.size() && upper == lower.size()) pairs.push_back({reg, lane});
    }
    // Codes for parked lone numbers.
    std::array<bool, 256> free{};
    for (unsigned c = 0; c < 105; ++c) free[c] = !used[c];
    for (unsigned c = 108; c <= 123; ++c) free[c] = !used[c];
    for (unsigned c = kParked; c < 255; ++c) free[c] = true;
    std::vector<std::pair<std::pair<uint8_t, uint32_t>, uint8_t>> codes;
    for (const auto& [reg, lane] : pairs) {
        int at = -1;
        for (int c = 108; c < 123 && at < 0; ++c)
            if (free[c] && free[c + 1]) at = c;
        for (int c = 103; c >= 0 && at < 0; --c)
            if (free[c] && free[c + 1]) at = c;
        for (int c = kParked; c < 254 && at < 0; ++c)
            if (free[c] && free[c + 1]) at = c;
        // Not enough spare codes: walk off chant as it.
        if (at < 0) return {};
        free[at] = free[at + 1] = false;
        codes.push_back({{reg, lane}, uint8_t(at)});
        codes.push_back({{reg, lane + 1}, uint8_t(at + 1)});
    }
    for (const auto& slot : slots) {
        bool done = false;
        for (const auto& c : codes)
            if (c.first == slot) done = true;
        if (done) continue;
        int at = -1;
        for (int c = 108; c <= 123 && at < 0; ++c)
            if (free[c]) at = c;
        for (int c = 104; c >= 0 && at < 0; --c)
            if (free[c]) at = c;
        for (int c = kParked; c < 255 && at < 0; ++c)
            if (free[c]) at = c;
        if (at < 0) return {};
        free[at] = false;
        codes.push_back({slot, uint8_t(at)});
    }
    auto code_of = [&](uint8_t reg, uint32_t lane) -> std::optional<uint8_t> {
        for (const auto& c : codes)
            if (c.first == std::make_pair(reg, lane)) return c.second;
        return std::nullopt;
    };
    auto put = [&](size_t i, Encoding encoding, uint16_t opcode, uint32_t word) {
        gfx10::Instruction n;
        n.offset = list[i].offset;
        n.encoding = encoding;
        n.opcode = opcode;
        n.words = {word};
        list[i] = std::move(n);
    };
    // s_mov_b32 / s_mov_b64 dst, src (SOP1, opcodes 3 and 4); s_nop. A code
    // From kParked up no fit grunt word: s0 stands in for it that rock.
    auto field = [](uint8_t code) { return code < kParked ? uint32_t(code) : 0u; };
    auto mov = [&](bool wide, uint8_t dst, uint8_t src) {
        return 0xBE800000u | field(dst) << 16 | (3u + wide) << 8 | field(src);
    };
    constexpr uint32_t kNop = 0xBF800000u;
    struct Edit {
        size_t at;
        bool keep;  // No: grunt trots (s_nop)
        bool wide;
        uint8_t dst, src;
    };
    std::vector<Edit> edits;
    for (size_t i = 0; i < list.size(); ++i) {
        if (!parks[i]) continue;
        const Park p = *parks[i];
        auto slot = code_of(p.reg, p.lane);
        if (!slot) return {};
        if (has_pair(p.reg, p.lane)) {
            auto j = partner(i);
            if (!j) return {};
            // Save drags pair where two half hide saved; restore where head half hide restored.
            size_t at = p.save ? *j : i, gone = p.save ? i : *j;
            uint8_t dst = p.save ? *slot : p.code, src = p.save ? p.code : *slot;
            edits.push_back({at, true, true, dst, src});
            edits.push_back({gone, false, false, 0, 0});
        } else if (p.lane > 0 && has_pair(p.reg, p.lane - 1)) {
            // Upper half hide of pair: dragged with lower
        } else {
            uint8_t dst = p.save ? *slot : p.code, src = p.save ? p.code : *slot;
            edits.push_back({i, true, false, dst, src});
        }
    }
    std::vector<Move> moves;
    for (const auto& e : edits) {
        if (e.keep) {
            put(e.at, Encoding::Sop1, uint16_t(3 + e.wide), mov(e.wide, e.dst, e.src));
            moves.push_back({e.at, e.dst, e.src});
        } else {
            put(e.at, Encoding::Sopp, 0, kNop);
        }
    }
    std::sort(moves.begin(), moves.end());
    return moves;
}

// IR grunt of machine grunt whose effects smelled.
Inst make_inst(gfx10::Instruction machine, const Fields& fields, std::string_view name, std::vector<Reg> reads,
               const std::vector<Reg>& writes) {
    // Fingers disabled in EXEC hoard grey berry.
    for (Reg w : writes)
        if (is_v(w)) push_unique(reads, w);
    Inst inst;
    inst.machine = std::move(machine);
    inst.fields = fields;
    inst.name = name;
    inst.reads.reserve(reads.size());
    for (Reg r : reads) inst.reads.push_back({r, kNone});
    inst.writes.reserve(writes.size());
    for (Reg w : writes) inst.writes.push_back({w, kNone});
    return inst;
}

}  // Namespace

int inst_of(gfx10::Instruction machine, bool wave64, uint16_t vgprs, Inst& out, Error& error) {
    uint8_t lanes = uint8_t(1 + wave64);
    std::string_view name = name_of(machine);
    if (name.empty()) {
        error = unsupported(machine.offset, "unknown opcode");
        return -1;
    }
    Fields fields = gfx10::fields(gfx10::view_of(machine), wave64);
    std::vector<Reg> r, w;
    int k = effects(machine, fields, name, lanes, vgprs, r, w, error);
    if (k != 0) return k;
    out = make_inst(std::move(machine), fields, name, std::move(r), w);
    return 0;
}

bool build(const uint8_t* code, size_t len, bool wave64, uint16_t vgprs, Program& out, Error& error) {
    std::vector<gfx10::Instruction> list;
    gfx10::Refusal refusal;
    if (!gfx10::decode(code, len, list, refusal)) {
        error = isa(refusal.offset, refusal.reason);
        return false;
    }
    // Chant rewritten to gallop two old cave fingers in each big tribe finger (shader/twin): machine grunt words
    // clutch old cave's VGPR tallys, upper fingers's twins call sound their twins thru bases code dusks with.
    const std::vector<twin::Base> bases = twin::vgpr_bases(code, len);
    if (!bases.empty()) {
        for (auto& inst : list) {
            const auto it = std::lower_bound(bases.begin(), bases.end(), inst.offset,
                                             [](const twin::Base& b, size_t at) { return b.offset < at; });
            if (it != bases.end() && it->offset == inst.offset) {
                inst.vgpr_base_dst = it->dst;
                inst.vgpr_base_src = it->src;
            }
        }
    }
    const uint8_t lanes = uint8_t(1 + wave64);

    std::vector<gfx10::Flow> flows;
    flows.reserve(list.size());
    std::vector<size_t> leaders{0};
    {
        std::vector<gfx10::View> views;
        views.reserve(list.size());
        for (const auto& inst : list) views.push_back(gfx10::view_of(inst));
        gfx10::Before before = [&](size_t at) -> const gfx10::View* {
            size_t k = size_t(std::partition_point(list.begin(), list.end(),
                                                   [&](const gfx10::Instruction& i) { return i.offset < at; }) -
                              list.begin());
            return k ? &views[k - 1] : nullptr;
        };
        for (size_t i = 0; i < list.size(); ++i) {
            gfx10::Flow flow;
            if (!gfx10::control(views[i], len, before, flow, refusal)) {
                error = isa(refusal.offset, refusal.reason);
                return false;
            }
            if (flow.kind == gfx10::FlowKind::Jump || flow.kind == gfx10::FlowKind::Branch)
                leaders.push_back(flow.target);
            if (flow.kind != gfx10::FlowKind::Next && i + 1 < list.size()) leaders.push_back(list[i + 1].offset);
            flows.push_back(flow);
        }
    }
    std::sort(leaders.begin(), leaders.end());
    leaders.erase(std::unique(leaders.begin(), leaders.end()), leaders.end());
    std::vector<size_t> store_waits = lone_store_waits(list);
    std::vector<Move> parked = unspill(list, leaders, wave64, lanes, vgprs);
    auto block_at = [&](size_t offset, size_t& b) {
        auto it = std::lower_bound(leaders.begin(), leaders.end(), offset);
        if (it == leaders.end() || *it != offset) {
            error = isa(offset, "jump into a block");
            return false;
        }
        b = size_t(it - leaders.begin());
        return true;
    };

    std::vector<Block> blocks(leaders.size());
    for (size_t i = 0; i < leaders.size(); ++i) blocks[i].offset = leaders[i];
    std::vector<Reg> r, w;
    for (size_t n = 0; n < list.size(); ++n) {
        gfx10::Instruction& machine = list[n];
        const gfx10::Flow flow = flows[n];
        const bool has_next = n + 1 < list.size();
        const size_t next = has_next ? list[n + 1].offset : 0;
        size_t b = size_t(std::upper_bound(leaders.begin(), leaders.end(), machine.offset) - leaders.begin()) - 1;
        std::string_view name = name_of(machine);
        if (name.empty()) {
            error = unsupported(machine.offset, "unknown opcode");
            return false;
        }
        Fields fields = gfx10::fields(gfx10::view_of(machine), wave64);
        // Drag to or from lone number parked in VGPR finger: pocket codes ones machine grunt word no can clutch.
        auto pk = std::lower_bound(parked.begin(), parked.end(), n,
                                   [](const Move& m, size_t x) { return m.index < x; });
        if (pk != parked.end() && pk->index == n && fields.form == VICIOUS_GFX10_F_SOP &&
            fields.dst.kind == VICIOUS_GFX10_OP_SCALAR) {
            size_t first = VICIOUS_GFX10_LIST;
            size_t count = std::min<size_t>(fields.list_len, VICIOUS_GFX10_LIST);
            for (size_t i = 0; i < count && first == VICIOUS_GFX10_LIST; ++i)
                if (present(fields.list[i])) first = i;
            if (first < count && fields.list[first].kind == VICIOUS_GFX10_OP_SCALAR) {
                fields.dst.a = pk->dst;
                fields.list[first].a = pk->src;
            }
        }
        auto fallthrough = [&](size_t& t) {
            if (!has_next) {
                error = isa(machine.offset, "falls off the code");
                return false;
            }
            return block_at(next, t);
        };
        bool ends = flow.kind != gfx10::FlowKind::Next || !has_next ||
                    std::binary_search(leaders.begin(), leaders.end(), next);
        if (ends) {
            size_t t = 0, f = 0;
            switch (flow.kind) {
                case gfx10::FlowKind::Next:
                    if (!fallthrough(t)) return false;
                    blocks[b].exit = Exit::jump(t);
                    break;
                case gfx10::FlowKind::Jump:
                    if (!block_at(flow.target, t)) return false;
                    blocks[b].exit = Exit::jump(t);
                    break;
                case gfx10::FlowKind::Branch:
                    if (!block_at(flow.target, t)) return false;
                    if (!fallthrough(f)) return false;
                    blocks[b].exit = Exit::branch(t, f);
                    break;
                case gfx10::FlowKind::Stop:
                    blocks[b].exit.kind = name == "s_setpc_b64" ? ExitKind::Indirect : ExitKind::End;
                    break;
            }
        }
        int k = effects(machine, fields, name, lanes, vgprs, r, w, error);
        if (k < 0) return false;
        if (k == 0) blocks[b].insts.push_back(make_inst(std::move(machine), fields, name, r, w));
    }
    link(blocks);
    if (!blocks[0].preds.empty()) {
        error = unsupported(0, "a branch to the program entry");
        return false;
    }
    if (!split_irreducible(blocks, error)) return false;
    out = rename(std::move(blocks), wave64, vgprs);
    out.store_waits = std::move(store_waits);
    return true;
}

}  // Namespace vicious::shader::ir

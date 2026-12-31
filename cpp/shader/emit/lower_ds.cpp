// The lowering's group-memory and cross-lane DS instructions, its
// instruction dispatch, and values made the same in every lane (see lower.h).
#include <algorithm>
#include <string>

#include "shader/emit/by_hash.h"
#include "shader/emit/lower.h"
#include "shader/emit/notes.h"
#include "shader/emit/sites.h"
#include "shader/resource/resource.h"

namespace vicious::shader::emit {

using ir::Operand;

namespace {

std::string_view trim_end_all(std::string_view s, std::string_view tail) {
    while (ir::ends(s, tail)) s.remove_suffix(tail.size());
    return s;
}

uint32_t width_of(std::string_view n) {
    const size_t u = n.rfind('_');
    const std::string_view last = u == std::string_view::npos ? n : n.substr(u + 1);
    if (last == "b64") return 2;
    if (last == "b96") return 3;
    if (last == "b128") return 4;
    return 1;
}

}  // namespace

// Hydrogen phase 8.7i: a compute program's constant LDS setup that thread 0
// of the group does (`v_cmpx_eq_u32 0, tid.x | tid.y | ...` and then
// `ds_write` of constants at a constant address) when thread 0's own lane
// may have left before it (its pixel off the surface): the stores done by
// thread 0 of the group whatever its lane did, so the other threads never
// read shared memory nobody set (dark 8 x 8 blocks on the water). The
// stores, as (byte offset, value), if the write is that setup.
std::optional<std::vector<std::pair<uint32_t, uint32_t>>> Lower::first_thread_init(
    const ir::Inst& inst, size_t b, size_t i, const std::vector<std::pair<uint32_t, uint32_t>>& elements) {
    const auto* cs = std::get_if<native::ComputeIo>(&x.native.io);
    if (!cs) return std::nullopt;
    const auto& insts = x.p.blocks[b].insts;
    size_t j = SIZE_MAX;
    for (size_t k = i; k-- > 0;)
        if (insts[k].write(ir::S(ir::kExec)) != ir::kNone) {
            j = k;
            break;
        }
    if (j == SIZE_MAX) return std::nullopt;
    const ir::Inst& cmp = insts[j];
    if (cmp.name != "v_cmpx_eq_u32" || cmp.fields.form != VICIOUS_GFX10_F_VALU || cmp.fields.list_len < 2)
        return std::nullopt;
    const auto& s0 = cmp.fields.list[0];
    const auto& s1 = cmp.fields.list[1];
    const auto zero = [](const ir::Operand& o) { return o.kind == VICIOUS_GFX10_OP_CONST && o.a == 128; };
    uint8_t reg = 0;
    if (zero(s0) && s1.kind == VICIOUS_GFX10_OP_VECTOR) reg = s1.a;
    else if (zero(s1) && s0.kind == VICIOUS_GFX10_OP_VECTOR) reg = s0.a;
    else return std::nullopt;
    const ir::Value place = cmp.read(ir::V(reg));
    if (place == ir::kNone) return std::nullopt;
    // The compared value: thread id inputs joined by v_or_b32.
    const auto input = [&](ir::Value v) -> std::optional<uint8_t> {
        for (const auto& in : x.p.inputs)
            if (in.second == v && ir::is_v(in.first) && ir::number(in.first) <= 2) return ir::number(in.first);
        return std::nullopt;
    };
    std::vector<uint8_t> parts;
    std::vector<ir::Value> open{place};
    while (!open.empty()) {
        const ir::Value v = open.back();
        open.pop_back();
        if (const auto c = input(v)) {
            parts.push_back(*c);
            continue;
        }
        const ir::Inst* maker = nullptr;
        for (const auto& blk : x.p.blocks) {
            for (const auto& k : blk.insts)
                for (const auto& w : k.writes)
                    if (w.second == v) maker = &k;
            if (maker) break;
        }
        if (!maker || maker->name != "v_or_b32" || maker->fields.has_sdwa || maker->fields.dpp != VICIOUS_GFX10_DPP_NONE ||
            maker->fields.list_len < 2)
            return std::nullopt;
        for (uint32_t k = 0; k < 2; ++k) {
            const auto& op = maker->fields.list[k];
            if (op.kind != VICIOUS_GFX10_OP_VECTOR) return std::nullopt;
            const ir::Value r = maker->read(ir::V(op.a));
            if (r == ir::kNone) return std::nullopt;
            open.push_back(r);
        }
        if (parts.size() + open.size() > 3) return std::nullopt;
    }
    for (uint8_t c = 0; c < 3; ++c)
        if (cs->threads[c] > 1 && std::find(parts.begin(), parts.end(), c) == parts.end()) return std::nullopt;
    // A VGPR set to a constant by v_mov_b32 between the compare and the write.
    const auto constant = [&](const ir::Operand& op) -> std::optional<uint32_t> {
        if (op.kind != VICIOUS_GFX10_OP_VECTOR) return std::nullopt;
        for (size_t k = i; k-- > j + 1;) {
            if (insts[k].write(ir::V(op.a)) == ir::kNone) continue;
            const auto& mf = insts[k].fields;
            if (insts[k].name != "v_mov_b32" || mf.has_sdwa || mf.dpp != VICIOUS_GFX10_DPP_NONE || mf.list_len < 1)
                return std::nullopt;
            const auto& src = mf.list[0];
            if (src.kind == VICIOUS_GFX10_OP_CONST) return resource::inline_constant(src.a);
            if (src.kind == VICIOUS_GFX10_OP_LITERAL) return src.value;
            return std::nullopt;
        }
        return std::nullopt;
    };
    const auto& f = inst.fields;
    const auto at = constant(f.addr);
    if (!at) return std::nullopt;
    std::vector<std::pair<uint32_t, uint32_t>> out;
    for (size_t e = 0; e < elements.size(); ++e) {
        const auto [off, w] = elements[e];
        if (w != 1 || e >= f.list_len) return std::nullopt;
        const uint64_t bytes = uint64_t(*at) + off;
        if (bytes % 4 != 0 || bytes / 4 >= group_dwords(*cs)) return std::nullopt;
        const auto value = constant(f.list[e]);
        if (!value) return std::nullopt;
        out.emplace_back(uint32_t(bytes), *value);
    }
    if (out.empty()) return std::nullopt;
    return out;
}

namespace {

// The programs whose lanes read the slot right behind the writing lane's branch.
bool hands_slot(uint64_t hash) {
    return hash == 0x888af37a584acf98 ||  // CS_GenerateShadowMasksHairOnly_SampleHairScreenSpace
           hash == 0x47608b6c13152cd1 ||  // CS_GenerateShadowMasksCheckerboard_SampleHairScreenSpace
           hash == 0xeb9a057a81d18c42 ||  // CS_TraceShadowRays_ScreenSpaceOnlyFullRes
           hash == 0xe6ac855a4cddb16d ||  // CS_TraceShadowRays_ScreenSpaceOnlyCheckerboard
           hash == 0x5cf00dc39042edaf ||  // CS_GenerateShadowMasks_Checkerboard_NoHair
           // Torch hunters pass same stone at end of hunt. Nobody waited: square holes in shadow of man by torch.
           hash == 0x0e64f14fae060d04 ||  // CS_TraceShadowRays_Quarter
           hash == 0x96ccb14ef981fd85 ||  // CS_TraceShadowRays_Eighth
           hash == 0x002e93a6cc2aa355 ||  // CS_TraceShadowRays_Half
           hash == 0x07c93bfb77fecebb ||  // CS_TraceShadowRays_Full
           hash == 0xdbdbf36298727135;    // CS_TraceShadowRays_FullAdaptive
}

// The first read of group memory behind a branch in which some lanes wrote it, in
// a program whose group is one console wave and has no `s_barrier` there (a
// console wave runs in step): the lanes meet before it, as below.
bool reads_behind_branch(uint64_t hash, std::string_view name, uint32_t at) {
    // CS_DenoiseShadowMaskLDS, the soft edges of ray-traced local shadows: lanes
    // 0 to 8 write where the 3 x 3 neighbor tiles lie in the atlas, every lane
    // reads it; `at`, the byte offset of the first read (the folded form numbers its
    // instructions anew). Read too early, an 8 x 8 tile is blended with other tiles' values.
    return hash == 0xa7ea75e2653e54d1 && name == "ds_read_u16" && at == 80;
}

}  // namespace

void Lower::ds(const ir::Inst& inst, size_t b, size_t i) {
    const auto& f = inst.fields;
    if (f.gds) throw Refused{"GDS"};
    const std::string_view name = inst.name;
    const auto g = guard(b, i);
    const size_t c = cur;
    const uint32_t offset = uint32_t(f.offset0) | uint32_t(f.offset1) << 8;
    std::optional<uint8_t> dst_reg;
    if (is_vector(f.dst)) dst_reg = f.dst.a;
    const bool has_addr = ir::present(f.addr);
    if (name == "ds_swizzle_b32") {
        const bool quad = quad_swizzle(offset);
        const bool mesh_quad = s.mesh.has_value() && quad;
        if (!mesh_quad) cross_lane(quad);
        if (!has_addr) throw Refused{"a swizzle source"};
        V xv = vgprs(inst, f.addr, 1)[0];
        // A source lane outside EXEC gives 0, not what its register holds. (A pixel program's
        // swizzles read the quad with its helper lanes in EXEC.)
        if (g && !s.pixel) {
            const V z = s.m.i32(0);
            xv = s.m.select(c, *g, xv, z);
        }
        if (s.pixel && quad) {
            std::array<uint32_t, 4> pick{};
            for (uint32_t p = 0; p < 4; ++p) {
                if ((offset & 0x8000) != 0) {
                    pick[p] = offset >> (2 * p) & 3;
                } else {
                    const uint32_t and_ = offset & 3, or_ = offset >> 5 & 3, xor_ = offset >> 10 & 3;
                    pick[p] = ((p & and_) | or_) ^ xor_;
                }
            }
            const V r = quad_read(xv, pick);
            if (!dst_reg) throw Refused{"a swizzle result"};
            write(inst, ir::V(*dst_reg), r, g);
            return;
        }
        const V lane = lane_index();
        auto k = [&](uint32_t v) { return s.m.i32(v); };
        V src_;
        if ((offset & 0x8000) != 0) {
            const V three = k(3);
            const V one = k(1);
            const V sel = s.m.bin(c, Bin::And, lane, three);
            const V sh = s.m.bin(c, Bin::Shl, sel, one);
            const V pattern = k(offset & 0xFF);
            V pick = s.m.bin(c, Bin::LShr, pattern, sh);
            pick = s.m.bin(c, Bin::And, pick, three);
            const V not3 = k(~3u);
            const V base = s.m.bin(c, Bin::And, lane, not3);
            src_ = s.m.bin(c, Bin::Or, base, pick);
        } else {
            const V and_ = k((offset & 0x1F) | ~0x1Fu);
            const V or_ = k(offset >> 5 & 0x1F);
            const V xor_ = k(offset >> 10 & 0x1F);
            V t = s.m.bin(c, Bin::And, lane, and_);
            t = s.m.bin(c, Bin::Or, t, or_);
            src_ = s.m.bin(c, Bin::Xor, t, xor_);
        }
        const V r = mesh_quad ? quad_pick(xv, src_) : read_lane(xv, src_);
        if (!dst_reg) throw Refused{"a swizzle result"};
        write(inst, ir::V(*dst_reg), r, g);
        return;
    }
    if (name == "ds_bpermute_b32") {
        cross_lane(false);
        if (!has_addr) throw Refused{"a permute address"};
        V at = vgprs(inst, f.addr, 1)[0];
        if (f.list_len == 0) throw Refused{"a permute source"};
        V xv = vgprs(inst, f.list[0], 1)[0];
        const V o = s.m.i32(offset);
        at = s.m.bin(c, Bin::Add, at, o);
        const V two = s.m.i32(2);
        V src_ = s.m.bin(c, Bin::LShr, at, two);
        const V k31 = s.m.i32(31);
        src_ = s.m.bin(c, Bin::And, src_, k31);
        if (wave() == 64) {
            const V lane = lane_index();
            const V k32 = s.m.i32(32);
            const V half = s.m.bin(c, Bin::And, lane, k32);
            src_ = s.m.bin(c, Bin::Or, src_, half);
        }
        if (g) {
            const V z = s.m.i32(0);
            xv = s.m.select(c, *g, xv, z);
        }
        const V r = read_lane(xv, src_);
        if (!dst_reg) throw Refused{"a permute result"};
        write(inst, ir::V(*dst_reg), r, g);
        return;
    }
    if (s.lds_dwords == 0) throw Refused{"LDS the program does not allocate"};
    if (!has_addr) throw Refused{"an LDS address"};
    const V a = vgprs(inst, f.addr, 1)[0];
    std::optional<V> idle;
    if (g && switches().idle_lds_reads && ir::starts(name, "ds_read")) idle = g;
    // The ray-traced local shadows' mask programs: one lane takes an atlas slot
    // for its 8 x 8 tile and writes it to group memory in a branch of its own,
    // and every lane reads it behind that branch with no `s_barrier` (a console
    // wave runs in step). A host wave need not have met again there: a lane that
    // reads early gets the slot of another tile or light, and as the branch
    // behind the read asks the whole wave, the tile leaves its shadow out: a flat
    // 8 x 8 block at the edge of a figure. A ballot the read depends on makes the
    // lanes meet, and a fence orders the write before it. No group barrier: the
    // read is in a loop that not every lane of the group is in.
    std::optional<V> met;
    const uint64_t program = by_hash::current_hash();
    if ((name == "ds_read_b32" && hands_slot(program)) ||
        reads_behind_branch(program, name, uint32_t(f.offset0) | uint32_t(f.offset1) << 8)) {
        idle = g;
        const V in = g ? *g : s.m.bool_(true);
        const Ty i32t = s.t.i32;
        const Ty four = s.m.named_struct("dx.types.fouri32", {i32t, i32t, i32t, i32t});
        const V votes = s.op(c, "waveActiveBallot", Attr::NoUnwind, four, 116, {in});
        const V low = s.m.extract(c, votes, 0);
        const V high = s.m.extract(c, votes, 1);
        const V any = s.m.bin(c, Bin::Or, low, high);
        const V z = s.m.i32(0);
        met = s.m.cmp(c, pred::NE, any, z);
        s.flags |= flags::WAVE_OPS;
        const V fence = s.m.i32(FENCE_MODE);
        s.op(c, "barrier", Attr::NoDuplicate, s.t.void_, 80, {fence});
    }
    // A dword past the program's own group memory reads as 0 and takes no write
    // on the console; the host's is undefined there. `in`: whether the place
    // lies inside, none where it always does; a place outside is the first one
    // with `first_instead`, for a read whose value the caller then drops.
    // (Chant carved fatter than its bark says owns whole bigger cave: by_hash::Lowering::lds_dwords.)
    const uint32_t own_dwords = [&]() -> uint32_t {
        if (const auto* cs = std::get_if<native::ComputeIo>(&x.native.io))
            return std::max(group_dwords(*cs), by_hash::current_lowering().lds_dwords.value_or(0));
        if (const auto* ms = std::get_if<native::MeshIo>(&x.native.io)) return group_dwords(*ms);
        return 0;
    }();
    std::optional<V> in;
    auto dword = [&](uint32_t bytes, bool first_instead) {
        const size_t c2 = cur;
        const V o = s.m.i32(bytes);
        const V at = s.m.bin(c2, Bin::Add, a, o);
        const V two = s.m.i32(2);
        V index = s.m.bin(c2, Bin::LShr, at, two);
        if (idle) {
            const V z = s.m.i32(0);
            index = s.m.select(c2, *idle, index, z);
        }
        if (met) {
            // Never the second value: a lane at the ballot is in it.
            const V one = s.m.i32(1);
            index = s.m.select(c2, *met, index, one);
        }
        in.reset();
        if (own_dwords != 0 && s.m.most_of(index).value_or(UINT32_MAX) >= own_dwords) {
            const bool never = index.kind == V::Const;
            const V size = s.m.i32(own_dwords);
            in = never ? s.m.bool_(false) : s.m.cmp(c2, pred::IULT, index, size);
            if (first_instead || never) {
                const V z = s.m.i32(0);
                index = never ? z : s.m.select(c2, *in, index, z);
            }
        }
        const V lds_ = s.lds();
        return s.m.element(c2, lds_, index);
    };
    auto pair_of = [&](std::string_view n) -> std::vector<std::pair<uint32_t, uint32_t>> {
        const uint32_t w = width_of(n);
        const uint32_t scale = 4 * w * (ir::has(n, "st64") ? 64 : 1);
        return {{uint32_t(f.offset0) * scale, w}, {uint32_t(f.offset1) * scale, w}};
    };
    const std::string_view base = trim_end_all(trim_end_all(name, "_hi"), "_d16");
    std::optional<uint32_t> sub;
    if (base == "ds_read_u8" || base == "ds_read_i8" || base == "ds_write_b8") sub = 8;
    else if (base == "ds_read_u16" || base == "ds_read_i16" || base == "ds_write_b16") sub = 16;
    if (sub && !(base == name || (ir::ends(name, "_d16") && ir::starts(base, "ds_read")) || ir::ends(name, "_d16_hi")))
        sub.reset();
    if (sub) {
        const uint32_t bits = *sub;
        const V p = dword(offset, ir::starts(name, "ds_read"));
        const V o = s.m.i32(offset);
        const V at = s.m.bin(c, Bin::Add, a, o);
        const V three = s.m.i32(3);
        const V byte = s.m.bin(c, Bin::And, at, three);
        const V sh = s.m.bin(c, Bin::Shl, byte, three);
        const V mask = s.m.i32((1u << bits) - 1);
        if (ir::starts(name, "ds_read")) {
            if (!dst_reg) throw Refused{"an LDS read result"};
            const uint8_t reg = *dst_reg;
            V w = s.m.load(c, p);
            if (in) {
                const V z = s.m.i32(0);
                w = s.m.select(c, *in, w, z);
            }
            V xv = s.m.bin(c, Bin::LShr, w, sh);
            if (ir::has(base, "_i")) {
                const V k = s.m.i32(32 - bits);
                xv = s.m.bin(c, Bin::Shl, xv, k);
                xv = s.m.bin(c, Bin::AShr, xv, k);
            } else {
                xv = s.m.bin(c, Bin::And, xv, mask);
            }
            if (base != name) {
                V old;
                if (const auto v = read_of(inst, ir::V(reg))) old = i32_of(*v);
                else old = s.m.i32(0);
                const V half = s.m.i32(0xFFFF);
                xv = s.m.bin(c, Bin::And, xv, half);
                V keep;
                if (ir::ends(name, "_hi")) {
                    const V k16 = s.m.i32(16);
                    xv = s.m.bin(c, Bin::Shl, xv, k16);
                    keep = half;
                } else {
                    keep = s.m.i32(0xFFFF0000u);
                }
                old = s.m.bin(c, Bin::And, old, keep);
                xv = s.m.bin(c, Bin::Or, old, xv);
            }
            write(inst, ir::V(reg), xv, g);
        } else {
            if (f.list_len == 0) throw Refused{"an LDS write"};
            V xv = vgprs(inst, f.list[0], 1)[0];
            if (name != base) {
                const V k16 = s.m.i32(16);
                xv = s.m.bin(c, Bin::LShr, xv, k16);
            }
            xv = s.m.bin(c, Bin::And, xv, mask);
            xv = s.m.bin(c, Bin::Shl, xv, sh);
            const V m = s.m.bin(c, Bin::Shl, mask, sh);
            const V ones = s.m.i32(UINT32_MAX);
            const V keep = s.m.bin(c, Bin::Xor, m, ones);
            const auto at2 = begin_guarded(g);
            const auto held = begin_guarded(in);
            s.m.atomic(cur, Rmw::And, p, keep);
            s.m.atomic(cur, Rmw::Or, p, xv);
            end_guarded(held, {});
            end_guarded(at2, {});
        }
        return;
    }
    if (ir::starts(name, "ds_read")) {
        const std::string_view rest = name.substr(7);
        std::vector<std::pair<uint32_t, uint32_t>> elements;
        if (ir::starts(rest, "2")) elements = pair_of(name);
        else if (rest == "_b32" || rest == "_b64" || rest == "_b96" || rest == "_b128") elements = {{offset, width_of(name)}};
        else throw Refused{"an LDS read of bytes or halves"};
        if (!dst_reg) throw Refused{"an LDS read result"};
        uint8_t n = 0;
        for (const auto& [off, w] : elements)
            for (uint32_t k = 0; k < w; ++k) {
                const V p = dword(off + 4 * k, true);
                V xv = s.m.load(cur, p);
                if (in) {
                    const V z = s.m.i32(0);
                    xv = s.m.select(cur, *in, xv, z);
                }
                write(inst, ir::V(uint8_t(*dst_reg + n)), xv, g);
                ++n;
            }
        return;
    }
    if (ir::starts(name, "ds_write")) {
        const std::string_view rest = name.substr(8);
        std::vector<std::pair<uint32_t, uint32_t>> elements;
        if (ir::starts(rest, "2")) elements = pair_of(name);
        else if (rest == "_b32" || rest == "_b64" || rest == "_b96" || rest == "_b128") elements = {{offset, width_of(name)}};
        else throw Refused{"an LDS write of bytes or halves"};
        if (const auto init = first_thread_init(inst, b, i, elements)) {
            const size_t e0 = s.entry;
            V flat;
            if (console_lanes) {
                s.flags |= flags::WAVE_OPS;
                flat = console_thread();
            } else {
                flat = s.op(e0, "flattenedThreadIdInGroup.i32", Attr::ReadNone, s.t.i32, 96, {});
            }
            const V z = s.m.i32(0);
            const V first = s.m.cmp(cur, pred::EQ, flat, z);
            const auto at = begin_guarded(first);
            for (const auto& [bytes, value] : *init) {
                const V index = s.m.i32(bytes / 4);
                const V xv = s.m.i32(value);
                const V lds_ = s.lds();
                const V p = s.m.element(cur, lds_, index);
                s.m.store(cur, p, xv);
            }
            end_guarded(at, {});
            return;
        }
        std::vector<std::pair<uint32_t, V>> stores;
        for (size_t e = 0; e < elements.size(); ++e) {
            const auto [off, w] = elements[e];
            if (e >= f.list_len) throw Refused{"an LDS write"};
            const auto vs = vgprs(inst, f.list[e], uint8_t(w));
            for (size_t k = 0; k < vs.size(); ++k) stores.emplace_back(off + 4 * uint32_t(k), vs[k]);
        }
        const auto at = begin_guarded(g);
        for (const auto& [off, xv] : stores) {
            const V p = dword(off, false);
            const auto held = begin_guarded(in);
            s.m.store(cur, p, xv);
            end_guarded(held, {});
        }
        end_guarded(at, {});
        return;
    }
    if (!ir::starts(name, "ds_")) throw Refused{"an LDS operation"};
    std::string op(name.substr(3));
    if (const size_t r = op.find("_rtn"); r != std::string::npos) op.erase(r, 4);
    std::optional<Rmw> rmw;
    if (op == "add_u32") rmw = Rmw::Add;
    else if (op == "sub_u32") rmw = Rmw::Sub;
    else if (op == "and_b32") rmw = Rmw::And;
    else if (op == "or_b32") rmw = Rmw::Or;
    else if (op == "xor_b32") rmw = Rmw::Xor;
    else if (op == "min_i32") rmw = Rmw::Min;
    else if (op == "max_i32") rmw = Rmw::Max;
    else if (op == "min_u32") rmw = Rmw::UMin;
    else if (op == "max_u32") rmw = Rmw::UMax;
    else if (op == "wrxchg_b32") rmw = Rmw::Xchg;
    else if (op != "cmpst_b32" && op != "max_f32" && op != "min_f32") throw Refused{"an LDS operation"};
    if (f.list_len == 0) throw Refused{"an LDS atomic"};
    const V v0 = vgprs(inst, f.list[0], 1)[0];
    std::optional<V> v1;
    if (f.list_len > 1) v1 = vgprs(inst, f.list[1], 1)[0];
    std::optional<Value> old_val;
    if (dst_reg) old_val = read_of(inst, ir::V(*dst_reg));
    V outside;
    if (old_val) {
        std::optional<V> o;
        try {
            o = i32_of(*old_val);
        } catch (const Refused&) {
        }
        const V zero = s.m.i32(0);  // (made either way)
        outside = o ? *o : zero;
    } else {
        outside = s.m.i32(0);
    }
    const V p = dword(offset, false);
    // (an atomic past the end gives 0)
    const auto kept = [&](std::optional<std::pair<size_t, size_t>> held, V r0) {
        if (!held) return r0;
        const V z = s.m.i32(0);
        return end_guarded(held, {{r0, z}})[0];
    };
    if (op == "max_f32" || op == "min_f32") {
        const auto at = begin_guarded(g);
        const auto held = begin_guarded(in);
        const V r0 = kept(held, lds_float_min_max(p, v0, op == "max_f32"));
        const V r = end_guarded(at, {{r0, outside}})[0];
        if (dst_reg) write(inst, ir::V(*dst_reg), r, std::nullopt);
        return;
    }
    const auto at = begin_guarded(g);
    const auto held = begin_guarded(in);
    V r0;
    if (rmw == Rmw::Add && by_hash::current_lowering().exchanged_adds) {
        r0 = lds_exchanged_add(p, v0);
    } else if (rmw) {
        r0 = s.m.atomic(cur, *rmw, p, v0);
    } else {
        if (!v1) throw Refused{"an LDS compare"};
        r0 = s.m.cmpxchg(cur, p, v0, *v1);
    }
    r0 = kept(held, r0);
    const V r = end_guarded(at, {{r0, outside}})[0];
    if (dst_reg) write(inst, ir::V(*dst_reg), r, std::nullopt);
}

V Lower::lds_exchanged_add(V p, V data) {
    const size_t pre = cur;
    const V init = s.m.load(pre, p);
    const size_t lp = s.m.new_block();
    const size_t ex = s.m.new_block();
    s.m.terminate(pre, Term::br(lp));
    const Ty i32t = s.t.i32;
    const V old = s.m.phi(lp, i32t);
    const V now = s.m.bin(lp, Bin::Add, old, data);
    const V prev = s.m.cmpxchg(lp, p, old, now);
    const V done = s.m.cmp(lp, pred::EQ, prev, old);
    s.m.set_phi(old, {{init, pre}, {prev, lp}});
    s.m.terminate(lp, Term::cond_br(done, ex, lp));
    cur = ex;
    return old;
}

V Lower::lds_float_min_max(V p, V data, bool max) {
    const size_t pre = cur;
    const V init = s.m.load(pre, p);
    const size_t lp = s.m.new_block();
    const size_t ex = s.m.new_block();
    s.m.terminate(pre, Term::br(lp));
    const Ty i32t = s.t.i32;
    const V old = s.m.phi(lp, i32t);
    cur = lp;
    const V now = lds_float_pick(old, data, max);
    const V prev = s.m.cmpxchg(lp, p, old, now);
    const V done = s.m.cmp(lp, pred::EQ, prev, old);
    s.m.set_phi(old, {{init, pre}, {prev, lp}});
    s.m.terminate(lp, Term::cond_br(done, ex, lp));
    cur = ex;
    return old;
}

V Lower::lds_float_pick(V mem, V data, bool max) {
    const size_t c = cur;
    auto k = [&](uint32_t v) { return s.m.i32(v); };
    const V abs_mask = k(0x7FFFFFFF);
    const V inf = k(0x7F800000);
    const V quiet = k(0x400000);
    const V zero = k(0);
    auto nan = [&](V xv) {
        const V m = s.m.bin(c, Bin::And, xv, abs_mask);
        return s.m.cmp(c, pred::IUGT, m, inf);
    };
    auto snan = [&](V xv) {
        const V n = nan(xv);
        const V q = s.m.bin(c, Bin::And, xv, quiet);
        const V sig = s.m.cmp(c, pred::EQ, q, zero);
        return s.m.bin(c, Bin::And, n, sig);
    };
    auto key = [&](V xv) {
        const V k31 = s.m.i32(31);
        const V sign = s.m.bin(c, Bin::AShr, xv, k31);
        const V flip = s.m.bin(c, Bin::And, sign, abs_mask);
        return s.m.bin(c, Bin::Xor, xv, flip);
    };
    const V dk = key(data);
    const V mk = key(mem);
    const V take = s.m.cmp(c, max ? pred::SGT : pred::SLT, dk, mk);
    V r = s.m.select(c, take, data, mem);
    const V dn = nan(data);
    const V mn = nan(mem);
    r = s.m.select(c, mn, data, r);
    const V both = s.m.bin(c, Bin::And, dn, mn);
    const V t = s.m.bool_(true);
    const V not_both = s.m.bin(c, Bin::Xor, both, t);
    const V only_data = s.m.bin(c, Bin::And, dn, not_both);
    r = s.m.select(c, only_data, mem, r);
    const V qm = s.m.bin(c, Bin::Or, mem, quiet);
    const V sm = snan(mem);
    r = s.m.select(c, sm, qm, r);
    const V qd = s.m.bin(c, Bin::Or, data, quiet);
    const V sd = snan(data);
    return s.m.select(c, sd, qd, r);
}

void Lower::inst(size_t b, size_t i) {
    const ir::Inst& in = x.p.blocks[b].insts[i];
    const size_t offset = in.machine.offset;
    cur_inst = i;
    const std::string_view name = in.name;
    cur_site = {b, i};
    local_ok = ir::starts(name, "s_bcnt1_i32_") || ir::starts(name, "s_ff1_i32_") || ir::starts(name, "v_mbcnt_");
    switch (mask_data) {
    case MaskData::Console: mask_ok = true; break;
    case MaskData::Host:
        mask_ok = ir::starts(name, "s_bcnt1_i32_") || ir::starts(name, "s_ff1_i32_") || ir::starts(name, "v_mbcnt_") ||
                  name == "s_cmp_eq_u32" || name == "s_cmp_lg_u32" || name == "s_cmp_eq_u64" || name == "s_cmp_lg_u64";
        break;
    case MaskData::None: mask_ok = uniform_test(in); break;
    }
    const auto form = in.fields.form;
    const bool effect = form == VICIOUS_GFX10_F_EXP || (form == VICIOUS_GFX10_F_FLAT && !ir::starts(name, "global_load_")) ||
                        ir::has(name, "store") || ir::has(name, "atomic") || name == "s_barrier" ||
                        (form == VICIOUS_GFX10_F_DS && !(ir::starts(name, "ds_read") || ir::starts(name, "ds_swizzle") ||
                                                         ir::has(name, "permute")));
    bool load = false;
    if (!left.empty() && !effect) {
        if (form == VICIOUS_GFX10_F_SMEM || form == VICIOUS_GFX10_F_BUFFER || form == VICIOUS_GFX10_F_IMAGE) load = true;
        else if (form == VICIOUS_GFX10_F_FLAT) load = ir::starts(name, "global_load_");
        else if (form == VICIOUS_GFX10_F_DS) load = ir::starts(name, "ds_read");
    }
    std::optional<V> live;
    if (load) {
        std::optional<Gone> gn;
        try {
            gn = gone(b);
        } catch (const Refused& r) {
            throw unsupported(offset, r.why);
        }
        if (gn && !gn->ended) live = gn->live;
    }
    bool lds_barrier = split_lds && form == VICIOUS_GFX10_F_DS &&
                       !(ir::starts(name, "ds_swizzle") || ir::has(name, "permute")) && (!lds_meet || lds_meet->first[b]);
    if (lds_barrier) {
        const bool l = lds_left.sites.contains({b, i});
        lds_counts[l] += 1;
        lds_barrier = !l;
    } else if (in_step.reads.contains({b, i})) {
        lds_barrier = true;
        notes().waits = true;
    }
    const bool fence = !lds_barrier && lds_fence.contains({b, i});
    if (!live || lds_barrier || fence) close_span();
    if (lds_barrier) {
        meets.push_back(b);
        const V mode = s.m.i32(MEETING_MODE);
        const Ty void_ = s.t.void_;
        s.op(cur, "barrier", Attr::NoDuplicate, void_, 80, {mode});
    }
    if (fence) {
        // Another lane of this host wave stored there, or still reads it.
        const V mode = s.m.i32(FENCE_MODE);
        s.op(cur, "barrier", Attr::NoDuplicate, s.t.void_, 80, {mode});
        notes().fences = true;
    }
    auto missing_writes = [&](Why why) {
        for (const auto& [r, v] : in.writes) {
            vals[v] = Val::missing(why);
            floats.erase(v);
        }
    };
    if (live) {
        if (form == VICIOUS_GFX10_F_IMAGE && ir::starts(name, "image_bvh")) {
            try {
                spanned(in, *live, [&] { bvh(in, b, i); });
            } catch (const Refused& r) {
                throw unsupported(offset, r.why);
            }
            return;
        }
        try {
            switch (form) {
            case VICIOUS_GFX10_F_SMEM: spanned(in, *live, [&] { smem(in, {b, i}); }); break;
            case VICIOUS_GFX10_F_IMAGE: spanned(in, *live, [&] { image(in, b, i); }); break;
            case VICIOUS_GFX10_F_BUFFER: spanned(in, *live, [&] { buffer(in, b, i); }); break;
            case VICIOUS_GFX10_F_DS: spanned(in, *live, [&] { ds(in, b, i); }); break;
            default: spanned(in, *live, [&] { flat(in, b, i); }); break;
            }
        } catch (const Refused& r) {
            missing_writes(r.why);
        }
        return;
    }
    if (const auto syn = sites::Synthetic::of(in.machine)) {
        try {
            synthetic(in, b, i, *syn);
        } catch (const Refused& r) {
            throw unsupported(offset, r.why);
        }
        return;
    }
    try {
        if (made_of.evals.contains({b, i})) {
            make(in, b, i);
        } else {
            switch (form) {
            case VICIOUS_GFX10_F_SOP: sop(in); break;
            case VICIOUS_GFX10_F_SOPP:
                if (name == "s_barrier" && no_barrier.contains(b)) break;
                if (name == "s_barrier") {
                    const uint32_t mode = orders_views({b, i}) ? ALL_MEETING_MODE : MEETING_MODE;
                    meets.push_back(b);
                    const V mv = s.m.i32(mode);
                    const Ty void_ = s.t.void_;
                    s.op(cur, "barrier", Attr::NoDuplicate, void_, 80, {mv});
                }
                break;
            case VICIOUS_GFX10_F_SMEM: smem(in, {b, i}); break;
            case VICIOUS_GFX10_F_VALU:
                if (ir::starts(name, "v_interp_")) interp(in, {b, i});
                else valu(in, b, i);
                break;
            case VICIOUS_GFX10_F_VINTRP: interp(in, {b, i}); break;
            case VICIOUS_GFX10_F_IMAGE:
                if (ir::starts(name, "image_bvh")) {
                    try {
                        bvh(in, b, i);
                    } catch (const Refused& r) {
                        throw unsupported(offset, r.why);
                    }
                    return;
                }
                image(in, b, i);
                break;
            case VICIOUS_GFX10_F_BUFFER: buffer(in, b, i); break;
            case VICIOUS_GFX10_F_EXP: export_(b, i); break;
            case VICIOUS_GFX10_F_DS: ds(in, b, i); break;
            case VICIOUS_GFX10_F_FLAT:
                if (ir::starts(name, "global_")) flat(in, b, i);
                else throw Refused{"flat memory"};
                break;
            default: break;
            }
        }
    } catch (const Refused& r) {
        if (effect) throw unsupported(offset, r.why);
        missing_writes(r.why);
    }
}

void Lower::make(const ir::Inst& in, size_t b, size_t i) {
    const auto g = guard(b, i);
    const auto& f = in.fields;
    std::vector<uint8_t> operands;
    if (f.form == VICIOUS_GFX10_F_VALU) {
        for (uint32_t k = 0; k < f.list_len; ++k)
            if (is_vector(f.list[k])) operands.push_back(f.list[k].a);
    } else if (f.form == VICIOUS_GFX10_F_BUFFER && is_vector(f.addr) && (f.offen || f.idxen)) {
        for (uint8_t r = f.addr.a; r < f.addr.a + f.addr.b; ++r) operands.push_back(r);
    } else if (f.form == VICIOUS_GFX10_F_IMAGE) {
        for (uint32_t k = 0; k < f.list_len; ++k)
            if (is_vector(f.list[k]))
                for (uint8_t r = f.list[k].a; r < f.list[k].a + f.list[k].b; ++r) operands.push_back(r);
    }
    std::vector<std::tuple<Value, std::optional<Val>, std::optional<V>>> own;
    for (uint8_t reg : operands) {
        const auto y = read_of(in, ir::V(reg));
        if (!y) continue;
        const auto m = made.find(*y);
        if (m == made.end()) continue;
        if (std::any_of(own.begin(), own.end(), [&](const auto& o) { return std::get<0>(o) == *y; })) continue;
        std::optional<Val> was;
        if (const auto it = vals.find(*y); it != vals.end()) was = it->second;
        vals[*y] = Val::i32(m->second);
        std::optional<V> fl;
        if (const auto it = floats.find(*y); it != floats.end()) {
            fl = it->second;
            floats.erase(it);
        }
        own.emplace_back(*y, was, fl);
    }
    unguarded = true;
    std::optional<Why> r;
    try {
        if (f.form == VICIOUS_GFX10_F_VALU) valu(in, b, i);
        else if (f.form == VICIOUS_GFX10_F_IMAGE) image(in, b, i);
        else buffer(in, b, i);
    } catch (const Refused& e) {
        r = e.why;
    }
    unguarded = false;
    for (const auto& [y, val, fl] : own) {
        if (val) vals[y] = *val;
        else vals.erase(y);
        if (fl) floats[y] = *fl;
        else floats.erase(y);
    }
    if (r) throw Refused{*r};
    for (const auto& [reg, w] : in.writes) {
        const auto it = vals.find(w);
        if (it == vals.end() || it->second.kind != Val::I32) throw Refused{"a value made of scalars without a number"};
        const V xv = it->second.v;
        made[w] = xv;
        if (g) {
            const auto o = read_of(in, reg);
            const bool was_read = o && read_phis.contains(*o);
            std::optional<V> old;
            if (o) {
                try {
                    old = i32_of(*o);
                } catch (const Refused&) {
                }
            }
            if (!old) old = s.m.i32(0);
            if (o && !was_read) read_phis.erase(*o);
            const V v = s.m.select(cur, *g, xv, *old);
            vals[w] = Val::i32(v);
            floats.erase(w);
        }
    }
}

}  // namespace vicious::shader::emit

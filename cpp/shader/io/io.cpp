// I/O raising: inputs, interpolation and exports.
#include "shader/io/io.h"

#include <algorithm>
#include <optional>
#include <unordered_map>

namespace vicious::shader::io {

namespace {

using ir::Fields;
using ir::Inst;
using ir::kNone;
using ir::Operand;
using ir::Program;
using ir::Reg;
using ir::S;
using ir::V;

// The pixel input VGPRs in hardware order: one entry per SPI_PS_INPUT_ADDR
// bit (count, barycentric kind or none).
struct PsVgprs {
    uint8_t count;
    bool barycentric;
    Barycentric kind;
};
constexpr PsVgprs kPsVgprs[16] = {
    {2, true, Barycentric::PerspectiveSample},
    {2, true, Barycentric::PerspectiveCenter},
    {2, true, Barycentric::PerspectiveCentroid},
    {3, true, Barycentric::PerspectivePullModel},
    {2, true, Barycentric::LinearSample},
    {2, true, Barycentric::LinearCenter},
    {2, true, Barycentric::LinearCentroid},
    {1, false, {}},  // line stipple
    {1, false, {}},  // position x
    {1, false, {}},  // y
    {1, false, {}},  // z
    {1, false, {}},  // w
    {1, false, {}},  // front face
    {1, false, {}},  // ancillary
    {1, false, {}},  // sample coverage
    {1, false, {}},  // fixed-point position
};

Input ps_system(size_t bit) {
    switch (bit) {
        case 7: return Input{InputKind::LineStipple};
        case 8:
        case 9:
        case 10:
        case 11: return Input{InputKind::Position, uint8_t(bit - 8)};
        case 12: return Input{InputKind::FrontFace};
        case 13: return Input{InputKind::Ancillary};
        case 14: return Input{InputKind::SampleCoverage};
        default: return Input{InputKind::FixedPosition};
    }
}

// The pixel input VGPRs that `addr` enables, with their meaning.
std::vector<std::pair<uint8_t, Input>> ps_vgprs(uint32_t addr) {
    std::vector<std::pair<uint8_t, Input>> out;
    uint8_t next = 0;
    for (size_t bit = 0; bit < 16; ++bit) {
        if (((addr >> bit) & 1) == 0) continue;
        const PsVgprs& e = kPsVgprs[bit];
        for (uint8_t index = 0; index < e.count; ++index) {
            Input input = e.barycentric ? Input{InputKind::Barycentric, uint8_t(e.kind), index} : ps_system(bit);
            out.push_back({uint8_t(next + index), input});
        }
        next = uint8_t(next + e.count);
    }
    return out;
}

// COMPUTE_PGM_RSRC2's fields.
uint8_t user_sgprs(uint32_t rsrc2) { return uint8_t((rsrc2 >> 1) & 0x1F); }

// The SGPR of each enabled thread-group id component, in order after the user
// SGPRs, then the thread-group info SGPR if enabled (-1: not enabled).
void system_sgprs(uint32_t rsrc2, int (&ids)[3], int& info) {
    uint8_t next = user_sgprs(rsrc2);
    auto take = [&](uint32_t bit) -> int {
        if (((rsrc2 >> bit) & 1) == 0) return -1;
        next = uint8_t(next + 1);
        return uint8_t(next - 1);
    };
    ids[0] = take(7);
    ids[1] = take(8);
    ids[2] = take(9);
    info = take(10);
}

// SGPRs the hardware initializes: the user SGPRs, the enabled system ones,
// then the scratch wave offset when scratch is enabled (bit 0).
uint8_t initialized_sgprs(uint32_t rsrc2) {
    int ids[3], info;
    system_sgprs(rsrc2, ids, info);
    int end = -1;
    for (int s : ids)
        if (s >= 0) end = std::max(end, int(uint8_t(s + 1)));
    if (info >= 0) end = std::max(end, int(uint8_t(info + 1)));
    uint8_t e = end < 0 ? 0 : uint8_t(end);
    return uint8_t(std::max(e, user_sgprs(rsrc2)) + uint8_t(rsrc2 & 1));
}

uint8_t thread_id_vgprs(uint32_t rsrc2) { return uint8_t(((rsrc2 >> 11) & 3) + 1); }

// An interpolation before its attribute is known: no barycentric when i or j
// is computed.
struct Pair {
    bool loaded = false;
    Barycentric barycentric = Barycentric::PerspectiveSample;
    std::vector<Site> first;

    Interp with(const Attribute& attribute) const {
        Interp i;
        i.attribute = attribute;
        if (loaded) {
            i.kind = InterpKind::Interpolated;
            i.barycentric = barycentric;
            i.first = first;
        } else {
            i.kind = InterpKind::Weighted;
        }
        return i;
    }
};

// Records interpolation `pair` at `site`, and its first halves too when they
// evaluate on their own (computed barycentrics).
void push_pair(Io& io, Site site, const Pair& pair, const Attribute& attribute) {
    if (!pair.loaded) {
        for (const Site& f : pair.first) {
            bool have = false;
            for (const auto& [s, _] : io.interps) have |= s == f;
            if (!have) {
                Interp w;
                w.kind = InterpKind::Weighted;
                w.attribute = attribute;
                io.interps.push_back({f, w});
            }
        }
    }
    io.interps.push_back({site, pair.with(attribute)});
}

// A VGPR value's barycentric kind and index, if it is one as loaded.
struct BaryIndex {
    Barycentric kind;
    uint8_t index;
    bool operator==(const BaryIndex& o) const { return kind == o.kind && index == o.index; }
};

// Finds the first halves of interpolations.
struct Halves {
    const Program& p;
    const std::unordered_map<Value, Site>& defs;
    const std::unordered_map<Value, Site>& phis;

    // The interpolation whose second half reads the first half's result `acc`,
    // the barycentric `j`, and attribute `attr`: every first half must read
    // the same attribute channel. With j and every first half's i loaded as
    // one kind's, the pair interpolates with that kind; otherwise each half
    // evaluates on its own (Weighted).
    template <class F>
    const char* pair(const Operand& attr, Value acc, Value j, const F& barycentric, Pair& out) const {
        constexpr const char* kNoFirst = "an interpolation without its first half";
        out = Pair{};
        if (acc == kNone) return kNoFirst;
        std::vector<Value> seen;
        if (const char* why = sites(acc, seen, out.first)) return why;
        std::optional<Barycentric> kind;
        if (auto b = barycentric(j); b && b->index == 1) kind = b->kind;
        for (const Site& s : out.first) {
            const Inst& in = p.blocks[s.first].insts[s.second];
            Operand a;
            Value i;
            if (in.fields.form == VICIOUS_GFX10_F_VINTRP && in.fields.src.kind == VICIOUS_GFX10_OP_VECTOR &&
                in.name == "v_interp_p1_f32") {
                a = in.fields.attr;
                i = in.read(V(in.fields.src.a));
            } else if (in.fields.form == VICIOUS_GFX10_F_VALU && in.name == "v_interp_p1ll_f16") {
                std::vector<Operand> src = ir::ops(in.fields);
                if (src.size() < 2 || src[1].kind != VICIOUS_GFX10_OP_VECTOR) return kNoFirst;
                a = src[0];
                i = in.read(V(src[1].a));
            } else {
                return kNoFirst;
            }
            if (!ir::same(a, attr)) return "interpolation halves of different attributes";
            if (kind) {
                auto b = barycentric(i);
                if (!b || !(*b == BaryIndex{*kind, 0})) kind.reset();
            }
        }
        out.loaded = kind.has_value();
        if (kind) out.barycentric = *kind;
        return nullptr;
    }

    // The instructions `v` comes from, through phis (`seen`: phis on the way;
    // a loop back to one adds nothing).
    const char* sites(Value v, std::vector<Value>& seen, std::vector<Site>& out) const {
        if (auto d = defs.find(v); d != defs.end()) {
            if (std::find(out.begin(), out.end(), d->second) == out.end()) out.push_back(d->second);
            return nullptr;
        }
        auto ph = phis.find(v);
        if (ph == phis.end()) return "an interpolation without its first half";
        if (std::find(seen.begin(), seen.end(), v) == seen.end()) {
            seen.push_back(v);
            for (Value a : p.blocks[ph->second.first].phis[ph->second.second].args)
                if (const char* why = sites(a, seen, out)) return why;
        }
        return nullptr;
    }
};

}  // namespace

bool raise(const Program& p, const StageData& stage, const SyntheticReads& synthetic, Io& out, ir::Error& error) {
    auto unsupported = [&](size_t offset, const char* what) {
        error = ir::unsupported(offset, what);
        return false;
    };
    std::vector<std::pair<Reg, Input>> loaded;
    const std::vector<PsInput>* ps_inputs = nullptr;
    const std::vector<Output>* params = nullptr;
    static const std::vector<PsInput> kNoPs;
    static const std::vector<Output> kNoParams;
    if (stage.io == StageIoKind::Ps && stage.stage == Stage::Ps) {
        // A pixel shader exports no parameters; an empty list never reaches
        // Unread.
        for (const auto& [r, i] : ps_vgprs(stage.input_addr)) loaded.push_back({V(r), i});
        ps_inputs = &stage.ps_inputs;
        params = &kNoParams;
    } else if (stage.io == StageIoKind::Vs && stage.stage == Stage::Vs) {
        loaded = {{V(0), Input{InputKind::VertexId}},
                  {V(2), Input{InputKind::PrimitiveId}},
                  {V(3), Input{InputKind::InstanceId}}};
        for (const VsInput& i : stage.vs_inputs)
            for (uint8_t channel = 0; channel < 4; ++channel)
                if ((i.mask >> channel) & 1)
                    loaded.push_back({V(uint8_t(i.vgpr + channel)), Input{InputKind::Attribute, i.row, channel}});
        ps_inputs = &kNoPs;
        params = &stage.outputs;
    } else if (stage.io == StageIoKind::Cs && stage.stage == Stage::Cs) {
        // Compute: thread ids in v0-v2, group ids and the group info in the
        // SGPRs after the user data.
        int ids[3], info;
        system_sgprs(stage.rsrc2, ids, info);
        for (uint8_t c = 0; c < thread_id_vgprs(stage.rsrc2); ++c)
            loaded.push_back({V(c), Input{InputKind::ThreadIdInGroup, c}});
        for (uint8_t c = 0; c < 3; ++c)
            if (ids[c] >= 0) loaded.push_back({S(uint8_t(ids[c])), Input{InputKind::GroupId, c}});
        if (info >= 0) loaded.push_back({S(uint8_t(info)), Input{InputKind::GroupInfo}});
        ps_inputs = &kNoPs;
        params = &kNoParams;
    } else if (stage.io == StageIoKind::Ms && stage.stage == Stage::Ms) {
        // The group input, and the phis that may carry it past a join.
        std::vector<Value> group;
        for (const auto& i : p.inputs)
            if (i.first == V(5)) group.push_back(i.second);
        auto in_group = [&](Value v) { return std::find(group.begin(), group.end(), v) != group.end(); };
        // No lane is active over the EXEC-zero edge of s_cbranch_execz or
        // _execnz, the same case as a partial-EXEC write below.
        auto no_lanes = [&](size_t q, size_t b) {
            const ir::Block& block = p.blocks[q];
            if (block.insts.empty() || block.exit.kind != ir::ExitKind::Branch) return false;
            const std::string_view last = block.insts.back().name;
            const size_t taken = block.exit.a, not_taken = block.exit.b;
            if (last == "s_cbranch_execz") return taken == b && not_taken != b;
            if (last == "s_cbranch_execnz") return not_taken == b && taken != b;
            return false;
        };
        for (;;) {
            Value next = kNone;
            for (size_t b = 0; b < p.blocks.size() && next == kNone; ++b) {
                for (const auto& f : p.blocks[b].phis) {
                    bool carried = false;
                    const auto& preds = p.blocks[b].preds;
                    for (size_t k = 0; k < std::min(f.args.size(), preds.size()); ++k)
                        if (in_group(f.args[k]) && !no_lanes(preds[k], b)) {
                            carried = true;
                            break;
                        }
                    if (carried && !in_group(f.value)) {
                        next = f.value;
                        break;
                    }
                }
            }
            if (next == kNone) break;
            group.push_back(next);
        }
        // The group input holds the same value in every lane only as the first
        // lane reads it. A write to v5 reads its old value too, which only lanes
        // outside EXEC keep.
        // shortcut: writes that may keep the old v5 in active lanes and
        // partial-EXEC writes pass; check those too if a mesh program writes v5
        // that way.
        for (const auto& block : p.blocks)
            for (const Inst& i : block.insts) {
                Value r = i.read(V(5));
                if (r == kNone || !in_group(r) || i.name == "v_readfirstlane_b32") continue;
                bool per_lane = i.write(V(5)) == kNone;
                if (!per_lane) {
                    std::vector<Reg> reads;
                    if (!synthetic || !synthetic(i, reads)) reads = ir::operand_reads(i, p.wave64, p.vgprs);
                    per_lane = std::find(reads.begin(), reads.end(), V(5)) != reads.end();
                }
                if (per_lane) return unsupported(i.machine.offset, "the mesh group input read per lane");
            }
        loaded = {{V(5), Input{InputKind::MeshGroup}}, {S(3), Input{InputKind::MergedWaveInfo}}};
        ps_inputs = &kNoPs;
        params = &stage.outputs;
    } else {
        return unsupported(0, "I/O of this stage");
    }
    std::vector<std::pair<Value, Input>> inputs;
    for (const auto& [reg, v] : p.inputs)
        for (const auto& l : loaded)
            if (l.first == reg) {
                inputs.push_back({v, l.second});
                break;
            }
    auto input_of = [&](Value v) -> std::optional<Input> {
        for (const auto& i : inputs)
            if (i.first == v) return i.second;
        return std::nullopt;
    };
    auto attribute = [&](const Inst& in, const Operand& attr, Attribute& a) -> const char* {
        if (attr.kind != VICIOUS_GFX10_OP_ATTR) return "an interpolation operand";
        for (const PsInput& i : *ps_inputs)
            if (i.attr == attr.a) {
                a = Attribute{i.usage, i.row, attr.b, attr.high != 0};
                return nullptr;
            }
        (void)in;
        return "an interpolated attribute the stage data does not list";
    };
    // A VGPR value's barycentric kind and index, if it is one as loaded.
    auto barycentric = [&](Value v) -> std::optional<BaryIndex> {
        if (v == kNone) return std::nullopt;
        auto i = input_of(v);
        if (!i || i->kind != InputKind::Barycentric) return std::nullopt;
        return BaryIndex{Barycentric(i->a), i->b};
    };

    out = Io{};
    out.inputs = inputs;
    if (stage.io == StageIoKind::Cs) out.initialized_sgprs = initialized_sgprs(stage.rsrc2);
    std::unordered_map<Value, Site> defs, phis;
    for (size_t b = 0; b < p.blocks.size(); ++b) {
        for (size_t i = 0; i < p.blocks[b].insts.size(); ++i)
            for (const auto& w : p.blocks[b].insts[i].writes) defs[w.second] = Site{b, i};
        for (size_t i = 0; i < p.blocks[b].phis.size(); ++i) phis[p.blocks[b].phis[i].value] = Site{b, i};
    }
    const Halves halves{p, defs, phis};
    for (size_t b = 0; b < p.blocks.size(); ++b) {
        const auto& block = p.blocks[b];
        for (size_t i = 0; i < block.insts.size(); ++i) {
            const Inst& in = block.insts[i];
            const Site site{b, i};
            const size_t at = in.machine.offset;
            const std::string_view name = in.name;
            const Fields& f = in.fields;
            if (f.form == VICIOUS_GFX10_F_VINTRP) {
                Attribute attr;
                if (const char* why = attribute(in, f.attr, attr)) return unsupported(at, why);
                if (name == "v_interp_mov_f32" && f.src.kind == VICIOUS_GFX10_OP_CONST) {
                    Interp interp;
                    interp.kind = InterpKind::Vertex;
                    interp.attribute = attr;
                    interp.vertex = f.src.a;
                    out.interps.push_back({site, interp});
                } else if (name == "v_interp_p1_f32") {
                } else if (name == "v_interp_p2_f32" && f.src.kind == VICIOUS_GFX10_OP_VECTOR) {
                    if (f.dst.kind != VICIOUS_GFX10_OP_VECTOR) return unsupported(at, "an interpolation operand");
                    // The first half's result is this one's old dst.
                    Pair pair;
                    if (const char* why =
                            halves.pair(f.attr, in.read(V(f.dst.a)), in.read(V(f.src.a)), barycentric, pair))
                        return unsupported(at, why);
                    push_pair(out, site, pair, attr);
                } else {
                    return unsupported(at, "an interpolation form");
                }
            } else if (f.form == VICIOUS_GFX10_F_VALU && ir::starts(name, "v_interp_")) {
                if (name == "v_interp_p1ll_f16") {
                } else if (name == "v_interp_p2_f16") {
                    std::vector<Operand> src = ir::ops(f);
                    if (src.empty()) throw ir::Panic{"an f16 interpolation without operands"};
                    Attribute attr;
                    if (const char* why = attribute(in, src[0], attr)) return unsupported(at, why);
                    auto read = [&](size_t k) -> Value {
                        if (k < src.size() && src[k].kind == VICIOUS_GFX10_OP_VECTOR) return in.read(V(src[k].a));
                        return kNone;
                    };
                    Pair pair;
                    if (const char* why = halves.pair(src[0], read(2), read(1), barycentric, pair))
                        return unsupported(at, why);
                    push_pair(out, site, pair, attr);
                } else {
                    return unsupported(at, "an interpolation form");
                }
            } else if (f.form == VICIOUS_GFX10_F_EXP) {
                Target target;
                const uint8_t t = f.target;
                if (t <= 7) {
                    target = Target{TargetKind::Color, t};
                } else if (t == 8) {
                    target = Target{TargetKind::Depth};
                } else if (t == 9) {
                    target = Target{TargetKind::Null};
                } else if (t >= 12 && t <= 16) {
                    target = Target{TargetKind::Position, uint8_t(t - 12)};
                } else if (t == 20) {
                    target = Target{TargetKind::Primitive};
                } else if (t == 32 && params->empty()) {
                    target = Target{TargetKind::Unread};
                } else if (t >= 32 && t <= 63) {
                    // Bit 7: a mesh program's per-primitive output.
                    const Output* o = nullptr;
                    for (const Output& x : *params)
                        if ((x.param & 0x7F) == t - 32) {
                            o = &x;
                            break;
                        }
                    if (!o) return unsupported(at, "a parameter export the stage data does not list");
                    target = Target{(o->param & 0x80) ? TargetKind::PrimitiveParam : TargetKind::Param, 0, o->usage,
                                    o->row};
                } else {
                    return unsupported(at, "an export target");
                }
                Export e;
                e.site = site;
                e.target = target;
                for (size_t c = 0; c < 4; ++c) {
                    const Operand& s = f.list[c];
                    e.values[c] = s.kind == VICIOUS_GFX10_OP_VECTOR ? in.read(V(s.a)) : kNone;
                }
                e.compressed = f.compr != 0;
                e.done = f.done != 0;
                out.exports.push_back(e);
            }
        }
    }
    return true;
}

}  // namespace vicious::shader::io

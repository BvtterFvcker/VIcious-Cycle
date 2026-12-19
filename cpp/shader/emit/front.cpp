// The translator's stages as the entry calls them (front.h).
#include "shader/emit/front.h"

#include <algorithm>
#include <variant>

#include "shader/emit/env.h"
#include "shader/emit/sites.h"
#include "shader/spill/spill.h"

namespace vicious::shader::ir {

namespace {
thread_local bool gone = false;
}

bool gone_on() { return gone; }
void set_gone(bool on) { gone = on; }

bool empty_wave_loops_kept() {
    static const bool on = [] {
        const auto v = emit::env_var("VICIOUS_EMPTY_WAVE_LOOPS");
        return !(v && (*v == "0" || *v == "off"));
    }();
    return on;
}

}  // namespace vicious::shader::ir

namespace vicious::shader::emit::front {

namespace {

thread_local bool live = true;

uint8_t usage_raw(native::Usage u) {
    switch (u.kind) {
        case native::Usage::Generic: return 6;
        case native::Usage::ClipDistance: return 7;
        default: return u.n;
    }
}

// The stage data io::raise reads, from the native program.
io::StageData stage_of(const native::NativeProgram& native) {
    io::StageData s;
    s.stage = native.stage;
    auto outputs = [&](const std::vector<native::VsOutput>& list) {
        for (const auto& o : list) {
            io::Output out;
            out.usage = usage_raw(o.usage);
            out.row = o.row;
            out.param = o.param;
            s.outputs.push_back(out);
        }
    };
    if (const auto* vs = std::get_if<native::VsIo>(&native.io)) {
        s.io = io::StageIoKind::Vs;
        for (const auto& i : vs->inputs) {
            io::VsInput in;
            in.row = i.row;
            in.mask = i.mask;
            in.vgpr = i.vgpr;
            s.vs_inputs.push_back(in);
        }
        outputs(vs->outputs);
    } else if (const auto* ps = std::get_if<native::PsIo>(&native.io)) {
        s.io = io::StageIoKind::Ps;
        s.input_addr = ps->input_addr;
        for (const auto& i : ps->inputs) {
            io::PsInput in;
            in.usage = usage_raw(i.usage);
            in.row = i.row;
            in.attr = i.attr;
            s.ps_inputs.push_back(in);
        }
    } else if (const auto* cs = std::get_if<native::ComputeIo>(&native.io)) {
        s.io = io::StageIoKind::Cs;
        s.rsrc2 = cs->rsrc2;
    } else if (const auto* ms = std::get_if<native::MeshIo>(&native.io)) {
        s.io = io::StageIoKind::Ms;
        outputs(ms->outputs);
    }
    return s;
}

}  // namespace

bool live_quads() { return live; }
void set_live_quads(bool on) { live = on; }

ir::Program build(const native::NativeProgram& native) { return spill::build(native); }

structure::Structured structure(const ir::Program& p) { return structure_wide(p, {}); }

structure::Structured structure_wide(const ir::Program& p, const std::unordered_set<size_t>& wide) {
    std::vector<size_t> blocks(wide.begin(), wide.end());
    std::sort(blocks.begin(), blocks.end());
    structure::Structured out;
    ir::Error error;
    if (!structure::structure_wide(p, blocks, live, out, error)) throw error;
    return out;
}

resource::Resources track(const ir::Program& p, const native::NativeProgram& native,
                          const structure::Structured* lanes) {
    std::optional<resource::Lanes> l;
    if (lanes) {
        resource::Lanes x;
        x.bools = &lanes->bools;
        x.exits = lanes->exits;
        x.guards = lanes->guards;
        x.reach = lanes->reach;
        x.masks = lanes->masks;
        x.paired_masks = lanes->paired_masks;
        l = std::move(x);
    }
    resource::Resources out;
    ir::Error error;
    if (!resource::track(p, native.layout, native.stage, l ? &*l : nullptr, out, error)) throw error;
    return out;
}

io::Io raise(const ir::Program& p, const native::NativeProgram& native) {
    const io::StageData stage = stage_of(native);
    // The lanes of a wave, for the operand reads of the lowering's own
    // instructions.
    const uint8_t lanes = uint8_t(1 + (p.wave64 ? 1 : 0));
    const io::SyntheticReads synthetic = [lanes](const ir::Inst& inst, std::vector<ir::Reg>& regs) {
        const auto s = sites::Synthetic::of(inst.machine);
        if (!s) return false;
        regs = s->operand_reads(lanes);
        return true;
    };
    io::Io out;
    ir::Error error;
    if (!io::raise(p, stage, synthetic, out, error)) throw error;
    return out;
}

std::optional<ir::Program> without_early_outs(const ir::Program& p) {
    return ir::without_early_outs(p, ir::gone_on());
}

std::optional<ir::Program> without_skips(const ir::Program& p, bool deep) {
    return ir::without_skips(p, deep, ir::gone_on());
}

ir::Program thread_edges(const ir::Program& p, const std::vector<std::tuple<size_t, size_t, size_t>>& edges) {
    std::vector<size_t> flat;
    flat.reserve(edges.size() * 3);
    for (const auto& [a, b, c] : edges) {
        flat.push_back(a);
        flat.push_back(b);
        flat.push_back(c);
    }
    ir::Program out;
    ir::Error error;
    if (!ir::thread_edges(p, flat, out, error)) throw error;
    return out;
}

}  // namespace vicious::shader::emit::front

// The switch, under the name sites.cpp declares it by (in structure).
namespace vicious::shader::structure {
bool live_quads_on() { return emit::front::live_quads(); }
}  // namespace vicious::shader::structure

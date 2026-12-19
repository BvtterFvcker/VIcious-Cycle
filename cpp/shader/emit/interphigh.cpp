// VICIOUS_INTERP_HIGH_HALF: the switch and its per-stage tally.
#include "shader/emit/interphigh.h"

#include <map>
#include <mutex>
#include <unordered_set>
#include <vector>

#include "shader/emit/env.h"

namespace vicious::shader::emit::interphigh {

const char* name(InterpHigh m) {
    switch (m) {
        case InterpHigh::Off: return "0";
        case InterpHigh::Report: return "report";
        case InterpHigh::Live: return "1";
    }
    return "0";
}

std::pair<InterpHigh, std::optional<std::string>> parse(const std::optional<std::string>& raw) {
    if (!raw) return {InterpHigh::Off, std::nullopt};
    const std::string v = switch_text(*raw);
    if (v.empty() || v == "0" || v == "off") return {InterpHigh::Off, std::nullopt};
    if (v == "report") return {InterpHigh::Report, std::nullopt};
    if (v == "1" || v == "on") return {InterpHigh::Live, std::nullopt};
    return {InterpHigh::Off, v};
}

const std::pair<InterpHigh, std::optional<std::string>>& interp_high_half_setting() {
    static const std::pair<InterpHigh, std::optional<std::string>> set = parse(env_var("VICIOUS_INTERP_HIGH_HALF"));
    return set;
}

InterpHigh interp_high_half() { return interp_high_half_setting().first; }

namespace {

// Counts by stage: f16 second halves, with op_sel[3], with clamp, with an
// output modifier, reading the attribute's high half; programs scanned,
// programs with a high-half write.
struct Counts {
    uint64_t p2_f16 = 0, dst_high = 0, clamp = 0, omod = 0, attr_high = 0, programs = 0, programs_high = 0;
};

struct Tally {
    std::map<native::HwStage, Counts> by_stage;
    // The programs scanned (by hash): a program translated twice is counted
    // once.
    std::unordered_set<uint64_t> seen;
};

std::mutex tally_lock;
Tally tally;

}  // namespace

void scan(uint64_t hash, native::HwStage stage, const ir::Program& p) {
    if (interp_high_half() == InterpHigh::Off) return;
    std::lock_guard g(tally_lock);
    if (!tally.seen.insert(hash).second) return;
    Counts c;
    c.programs = 1;
    for (const auto& b : p.blocks) {
        for (const auto& inst : b.insts) {
            if (inst.name != "v_interp_p2_f16") continue;
            const auto& v = inst.fields;
            if (v.form != VICIOUS_GFX10_F_VALU) continue;
            c.p2_f16 += 1;
            c.dst_high += ((v.opsel >> 3) & 1) != 0 ? 1 : 0;
            c.clamp += v.clamp ? 1 : 0;
            c.omod += v.omod != 0 ? 1 : 0;
            c.attr_high += (v.list_len > 0 && v.list[0].kind == VICIOUS_GFX10_OP_ATTR && v.list[0].high) ? 1 : 0;
        }
    }
    c.programs_high = c.dst_high > 0 ? 1 : 0;
    Counts& s = tally.by_stage[stage];
    s.p2_f16 += c.p2_f16;
    s.dst_high += c.dst_high;
    s.clamp += c.clamp;
    s.omod += c.omod;
    s.attr_high += c.attr_high;
    s.programs += c.programs;
    s.programs_high += c.programs_high;
}

std::optional<std::string> summary() {
    const InterpHigh mode = interp_high_half();
    if (mode == InterpHigh::Off) return std::nullopt;
    std::vector<std::string> stages;
    {
        std::lock_guard g(tally_lock);
        for (const auto& [stage, c] : tally.by_stage) {
            stages.push_back(std::string(native::stage_name(stage)) + ": programs " + std::to_string(c.programs) +
                             " (with a high-half write " + std::to_string(c.programs_high) + "), v_interp_p2_f16 " +
                             std::to_string(c.p2_f16) + ": op_sel[3] high half " + std::to_string(c.dst_high) +
                             ", clamp " + std::to_string(c.clamp) + ", omod " + std::to_string(c.omod) +
                             ", attribute high half read " + std::to_string(c.attr_high));
        }
    }
    std::string joined;
    if (stages.empty()) {
        joined = "none yet";
    } else {
        for (size_t i = 0; i < stages.size(); ++i) {
            if (i) joined += "; ";
            joined += stages[i];
        }
    }
    return std::string("interp high half (VICIOUS_INTERP_HIGH_HALF=") + name(mode) + ", " +
           (mode == InterpHigh::Live ? "lowered into the op_sel half with clamp and omod"
                                     : "count only, output unchanged") +
           "): programs translated this run by stage: " + joined;
}

}  // namespace vicious::shader::emit::interphigh

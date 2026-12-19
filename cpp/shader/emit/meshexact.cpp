// VICIOUS_MESH_EXACT (meshexact.h): the switch, the count plan and the
// translation-time tally.
#include "shader/emit/meshexact.h"

#include <array>
#include <atomic>
#include <cstdio>
#include <map>
#include <mutex>
#include <string_view>
#include <unordered_map>

#include "shader/emit/env.h"
#include "shader/emit/lower.h"
#include "shader/gfx10/isa.h"

namespace vicious::shader::emit::meshexact {
namespace {

using ir::Value;
using Site = std::pair<size_t, size_t>;

constexpr Why SHAPE = "m0 shape";

// The blocks reached from `from` without entering `avoid` (`from` itself
// counts unless it is `avoid`).
std::vector<bool> reached(const ir::Program& p, size_t from, size_t avoid) {
    std::vector<bool> seen(p.blocks.size(), false);
    if (from == avoid) return seen;
    std::vector<size_t> stack{from};
    seen[from] = true;
    while (!stack.empty()) {
        const size_t b = stack.back();
        stack.pop_back();
        for (const size_t s : p.blocks[b].exit.successors())
            if (s != avoid && !seen[s]) {
                seen[s] = true;
                stack.push_back(s);
            }
    }
    return seen;
}

// Mesh programs lowered, by class: "exact" or the reason the plan failed.
std::mutex tally_lock;
std::map<std::string_view, uint64_t>& classes() {
    static std::map<std::string_view, uint64_t> m;
    return m;
}
// Verify: programs whose two forms were compared, and those that differed.
std::array<std::atomic<uint64_t>, 2> shapes{};
// Verify: the first programs that differed (hashes), for the summary.
std::vector<uint64_t>& mismatched() {
    static std::vector<uint64_t> v;
    return v;
}

}  // namespace

const char* name(MeshExact m) {
    switch (m) {
        case MeshExact::Off:
            return "0";
        case MeshExact::Report:
            return "report";
        case MeshExact::Verify:
            return "verify";
        case MeshExact::Live:
            return "1";
    }
    return "0";
}

const std::pair<MeshExact, std::optional<std::string>>& mesh_exact_setting() {
    static const std::pair<MeshExact, std::optional<std::string>> set = [] {
        const auto raw = env_var("VICIOUS_MESH_EXACT");
        if (!raw) return std::pair<MeshExact, std::optional<std::string>>{MeshExact::Off, std::nullopt};
        const std::string v = switch_text(*raw);
        if (v.empty() || v == "0" || v == "off") return std::pair{MeshExact::Off, std::optional<std::string>{}};
        if (v == "report") return std::pair{MeshExact::Report, std::optional<std::string>{}};
        if (v == "verify") return std::pair{MeshExact::Verify, std::optional<std::string>{}};
        if (v == "1" || v == "on") return std::pair{MeshExact::Live, std::optional<std::string>{}};
        return std::pair{MeshExact::Off, std::optional<std::string>{v}};
    }();
    return set;
}

std::optional<MeshExact>& forced_mode() {
    thread_local std::optional<MeshExact> mode;
    return mode;
}

MeshExact mesh_exact() { return forced_mode().value_or(mesh_exact_setting().first); }

bool forced() { return forced_mode().has_value(); }

Plan plan(const ir::Program& p, const std::unordered_set<size_t>& export_blocks, uint16_t alloc_req) {
    std::vector<Site> requests;
    for (size_t b = 0; b < p.blocks.size(); ++b)
        for (size_t i = 0; i < p.blocks[b].insts.size(); ++i) {
            const ir::Inst& inst = p.blocks[b].insts[i];
            if (inst.name == "s_sendmsg" && inst.fields.form == VICIOUS_GFX10_F_SOPP &&
                (inst.fields.imm & 0xF) == alloc_req)
                requests.push_back({b, i});
        }
    if (requests.size() != 1) throw Refused{"requests"};
    const auto [a, ri] = requests[0];
    std::unordered_map<Value, Site> def;
    for (size_t b = 0; b < p.blocks.size(); ++b)
        for (size_t i = 0; i < p.blocks[b].insts.size(); ++i)
            for (const auto& w : p.blocks[b].insts[i].writes) def[w.second] = {b, i};
    const auto inst_at = [&](Site s) -> const ir::Inst& { return p.blocks[s.first].insts[s.second]; };
    const auto def_inst = [&](Value v) -> const ir::Inst* {
        const auto it = def.find(v);
        return it == def.end() ? nullptr : &inst_at(it->second);
    };
    const auto scalar_src = [&](const ir::Inst& inst, uint32_t k) -> std::optional<Value> {
        const auto& f = inst.fields;
        if (f.form != VICIOUS_GFX10_F_SOP || k >= f.list_len) return std::nullopt;
        const auto& o = f.list[k];
        if (o.kind != VICIOUS_GFX10_OP_SCALAR || o.b != 1) return std::nullopt;
        const Value v = inst.read(ir::S(o.a));
        if (v == ir::kNone) return std::nullopt;
        return v;
    };
    // a value through its plain copies
    const auto moves = [&](Value v) {
        for (int n = 0; n < 64; ++n) {
            const ir::Inst* inst = def_inst(v);
            if (!inst || inst->name != "s_mov_b32") break;
            const auto w = scalar_src(*inst, 0);
            if (!w) break;
            v = *w;
        }
        return v;
    };
    const Value m0 = inst_at({a, ri}).read(ir::S(ir::kM0));
    if (m0 == ir::kNone) throw Refused{SHAPE};
    const ir::Inst* orr = def_inst(moves(m0));
    if (!orr) throw Refused{SHAPE};
    if (orr->name != "s_or_b32") throw Refused{SHAPE};
    const auto s0 = scalar_src(*orr, 0);
    if (!s0) throw Refused{SHAPE};
    const auto s1 = scalar_src(*orr, 1);
    if (!s1) throw Refused{SHAPE};
    const std::array<Value, 2> sides{moves(*s0), moves(*s1)};
    const auto shifted = [&](Value v) -> std::optional<Value> {
        const ir::Inst* inst = def_inst(v);
        if (!inst || inst->fields.form != VICIOUS_GFX10_F_SOP) return std::nullopt;
        const auto& f = inst->fields;
        const bool by_12 = f.list_len > 1 && ((f.list[1].kind == VICIOUS_GFX10_OP_CONST && f.list[1].a == 140) ||
                                              (f.list[1].kind == VICIOUS_GFX10_OP_LITERAL && f.list[1].value == 12));
        if (inst->name != "s_lshl_b32" || !by_12) return std::nullopt;
        const auto w = scalar_src(*inst, 0);
        if (!w) return std::nullopt;
        return moves(*w);
    };
    const auto sh0 = shifted(sides[0]), sh1 = shifted(sides[1]);
    Value vertices, primitives;
    if (!sh0 && sh1) {
        vertices = sides[0];
        primitives = *sh1;
    } else if (sh0 && !sh1) {
        vertices = sides[1];
        primitives = *sh0;
    } else {
        throw Refused{SHAPE};
    }
    // V and P: made outside the request block (not by its instructions, not
    // by its joins)
    for (const Value v : {vertices, primitives}) {
        const auto it = def.find(v);
        bool inside = it != def.end() && it->second.first == a;
        for (const auto& phi : p.blocks[a].phis) inside = inside || phi.value == v;
        if (inside) throw Refused{SHAPE};
    }
    const auto order = ir::reverse_postorder(p.blocks);
    std::vector<size_t> index(p.blocks.size(), SIZE_MAX);
    for (size_t n = 0; n < order.size(); ++n) index[order[n]] = n;
    const auto idom = ir::idoms(p.blocks, order, index);
    const size_t d = idom[a];
    if (d == SIZE_MAX || d == a) throw Refused{"request in the entry"};
    // every block reached from the entry without passing D
    const std::vector<bool> without_d = reached(p, 0, d);
    bool behind = !export_blocks.contains(d);
    for (const size_t e : export_blocks) behind = behind && !without_d[e];
    if (!behind) throw Refused{"export not behind"};
    if (d != 0)
        for (size_t b = 0; b < p.blocks.size(); ++b) {
            const auto k = p.blocks[b].exit.kind;
            if (without_d[b] && (k == ir::ExitKind::End || k == ir::ExitKind::Indirect))
                throw Refused{"not every lane"};
        }
    // D again from its own successors: a loop
    std::vector<bool> again(p.blocks.size(), false);
    std::vector<size_t> stack;
    for (const size_t s : p.blocks[d].exit.successors()) stack.push_back(s);
    while (!stack.empty()) {
        const size_t b = stack.back();
        stack.pop_back();
        if (b == d) throw Refused{"in a loop"};
        if (!again[b]) {
            again[b] = true;
            for (const size_t s : p.blocks[b].exit.successors()) stack.push_back(s);
        }
    }
    return Plan{d, vertices, primitives};
}

bool dominates_all(const std::vector<std::vector<size_t>>& succ, size_t entry, size_t dom,
                   const std::vector<size_t>& blocks) {
    if (dom == entry) return true;
    std::vector<bool> seen(succ.size(), false);
    std::vector<size_t> stack{entry};
    seen[entry] = true;
    while (!stack.empty()) {
        const size_t b = stack.back();
        stack.pop_back();
        for (const size_t s : succ[b])
            if (s != dom && !seen[s]) {
                seen[s] = true;
                stack.push_back(s);
            }
    }
    for (const size_t b : blocks)
        if (b != dom && b < seen.size() && seen[b]) return false;
    return true;
}

void tally(const char* cls) {
    const std::lock_guard<std::mutex> lock(tally_lock);
    ++classes()[cls];
}

void tally_shape(bool same, uint64_t hash) {
    shapes[0].fetch_add(1, std::memory_order_relaxed);
    if (!same) {
        shapes[1].fetch_add(1, std::memory_order_relaxed);
        const std::lock_guard<std::mutex> lock(tally_lock);
        if (mismatched().size() < 8) mismatched().push_back(hash);
    }
}

std::optional<std::string> summary() {
    const MeshExact mode = mesh_exact_setting().first;
    if (mode == MeshExact::Off) return std::nullopt;
    std::map<std::string_view, uint64_t> cls;
    std::vector<uint64_t> mis;
    {
        const std::lock_guard<std::mutex> lock(tally_lock);
        cls = classes();
        mis = mismatched();
    }
    uint64_t total = 0;
    for (const auto& [k, n] : cls) total += n;
    const auto it = cls.find("exact");
    const uint64_t exact = it == cls.end() ? 0 : it->second;
    const double pct = total == 0 ? 0.0 : 100.0 * double(exact) / double(total);
    std::string fallback;
    for (const auto& [k, n] : cls) {
        if (k == "exact") continue;
        if (!fallback.empty()) fallback += ", ";
        fallback += std::string(k) + "=" + std::to_string(n);
    }
    char pct_text[64];
    std::snprintf(pct_text, sizeof pct_text, "%.1f", pct);
    std::string line = std::string("mesh exact (VICIOUS_MESH_EXACT=") + name(mode) +
                       "): mesh programs lowered this run " + std::to_string(total) + ": exact " +
                       std::to_string(exact) + " (" + pct_text + " %), fallback " + std::to_string(total - exact) +
                       " [" + fallback + "]";
    if (mode == MeshExact::Verify) {
        std::string list;
        for (const uint64_t h : mis) {
            char hex[24];
            std::snprintf(hex, sizeof hex, "%016llx", static_cast<unsigned long long>(h));
            if (!list.empty()) list += " ";
            list += hex;
        }
        line += "; forms compared " + std::to_string(shapes[0].load(std::memory_order_relaxed)) +
                ", shape_mismatch " + std::to_string(shapes[1].load(std::memory_order_relaxed)) + " (must be 0)" +
                (list.empty() ? std::string() : " e.g. " + list);
    }
    return line;
}

}  // namespace vicious::shader::emit::meshexact

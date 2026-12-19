// Host ray queries in place of the console compiler's inlined structure walks
// (see sites.h): the table's questions, the synthetic instructions, the
// checks a program passes before its walks are replaced, and the
// replacement.
#include "shader/emit/sites.h"

#include <algorithm>
#include <bit>
#include <cstdio>
#include <functional>
#include <iterator>
#include <map>
#include <set>
#include <unordered_map>
#include <unordered_set>

#include "shader/resource/resource.h"
#include "shader/structure/structure.h"
// the modules the sites call:
#include "shader/emit/by_hash.h"
#include "shader/emit/env.h"

// From made.cpp: `partial`; from front.cpp, under structure's name: the
// switch of the killed lanes that go on with their quad (on outside
// `without_live_quads`).
namespace vicious::shader::emit::made {
bool partial(std::string_view name);
}
namespace vicious::shader::structure {
bool live_quads_on();
}

namespace vicious::shader::emit {

// shader.h's question: whether root SRV `slot` is one of the host structures.
bool is_rtas_slot(uint8_t slot) { return sites::is_rtas_slot(slot); }

}  // namespace vicious::shader::emit

namespace vicious::shader::emit::sites {

using ir::Block;
using ir::Inst;
using ir::Operand;
using ir::Program;
using structure::Atom;
using structure::AtomKind;
using structure::Bool;
using structure::Bools;
using structure::Structured;

namespace {

constexpr Bool FALSE_ = structure::kFalse;
constexpr Bool TRUE_ = structure::kTrue;
const Reg EXEC_REG = ir::S(ir::kExec);

// A check that failed, by name.
struct Failed {
    std::string why;
};
[[noreturn]] void fail(std::string why) { throw Failed{std::move(why)}; }

std::string hex(size_t v) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%#zx", v);
    return v == 0 ? std::string("0x0") : std::string(buf);
}

// The names the reasons print.
std::string reg_name(Reg r) {
    if (r == ir::kScc) return "Scc";
    return (ir::is_v(r) ? "V(" : "S(") + std::to_string(ir::number(r)) + ")";
}
const char* meaning_name(Meaning m) {
    switch (m) {
    case Meaning::Hit: return "Hit";
    case Meaning::Instance: return "Instance";
    case Meaning::Zero: return "Zero";
    case Meaning::CommittedTOrEntry: return "CommittedTOrEntry";
    case Meaning::T: return "T";
    case Meaning::HitKind: return "HitKind";
    case Meaning::BaryI: return "BaryI";
    case Meaning::BaryJ: return "BaryJ";
    }
    return "?";
}
const char* field_name(Field f) {
    switch (f) {
    case Field::InstanceId: return "InstanceId";
    case Field::Contribution: return "Contribution";
    case Field::Base: return "Base";
    case Field::InstanceIndex: return "InstanceIndex";
    case Field::Geometry: return "Geometry";
    case Field::Primitive: return "Primitive";
    }
    return "?";
}
std::string commit_name(Commit c) {
    return std::string(c.kind == Commit::Eq ? "Eq(" : "Ne(") + std::to_string(c.value) + ")";
}
// ShaderError's Display.
std::string error_text(const ir::Error& e) {
    if (e.kind == 1) return "GFX10 code at " + hex(e.offset) + ": " + std::string(e.text);
    return "GFX10 code at " + hex(e.offset) + ": " + std::string(e.text) + " is not supported";
}

// Operand equality (each kind by its own fields).
bool same_operand(const Operand& a, const Operand& b) {
    if (a.kind != b.kind) return false;
    switch (a.kind) {
    case VICIOUS_GFX10_OP_SCALAR:
    case VICIOUS_GFX10_OP_VECTOR: return a.a == b.a && a.b == b.b;
    case VICIOUS_GFX10_OP_CONST: return a.a == b.a;
    case VICIOUS_GFX10_OP_LITERAL: return a.value == b.value;
    case VICIOUS_GFX10_OP_ATTR: return a.a == b.a && a.b == b.b && a.high == b.high;
    default: return true;
    }
}
Operand vector1(uint8_t reg) { return ir::vector(reg, 1); }
Operand const_op(uint8_t code) {
    Operand o{};
    o.kind = VICIOUS_GFX10_OP_CONST;
    o.a = code;
    return o;
}

bool is_form(const Inst& i, uint8_t form) { return i.fields.form == form; }
bool is_valu(const Inst& i) { return is_form(i, VICIOUS_GFX10_F_VALU); }
bool has_dpp(const ir::Fields& f) { return f.dpp != VICIOUS_GFX10_DPP_NONE; }
// A VALU instruction without modifiers (abs, neg, opsel, clamp, omod, SDWA,
// DPP).
bool plain_valu(const ir::Fields& v) {
    return v.abs == 0 && v.neg == 0 && v.opsel == 0 && !v.clamp && v.omod == 0 && !v.has_sdwa && !has_dpp(v);
}
bool starts_any(std::string_view name, std::initializer_list<std::string_view> list) {
    for (auto p : list)
        if (ir::starts(name, p)) return true;
    return false;
}
bool contains(const std::vector<Reg>& regs, Reg r) { return std::find(regs.begin(), regs.end(), r) != regs.end(); }

// `regs` without repeats, in order.
std::vector<Reg> dedup(const std::vector<Reg>& regs) {
    std::vector<Reg> out;
    out.reserve(regs.size());
    for (Reg r : regs)
        if (!contains(out, r)) out.push_back(r);
    return out;
}

const Entry* find_entry(uint64_t hash) {
    for (const Entry& e : table())
        if (e.hash == hash) return &e;
    return nullptr;
}

// The distinct view loads of a program's sites, in table order.
std::vector<size_t> program_views(const std::vector<Site>& sites) {
    std::vector<size_t> views;
    for (const Site& s : sites)
        if (std::find(views.begin(), views.end(), s.view) == views.end()) views.push_back(s.view);
    return views;
}

// The ordinal of the first site of the program with this hash.
uint32_t first_ordinal(uint64_t hash) {
    uint32_t n = 0;
    for (const Entry& e : table()) {
        if (e.hash == hash) break;
        n += uint32_t(e.sites.size());
    }
    return n;
}

uint64_t meaning_code(Meaning m) {
    switch (m) {
    case Meaning::Hit: return 0;
    case Meaning::Instance: return 1;
    case Meaning::Zero: return 2;
    case Meaning::CommittedTOrEntry: return 3;
    case Meaning::T: return 4;
    case Meaning::HitKind: return 5;
    case Meaning::BaryI: return 6;
    case Meaning::BaryJ: return 7;
    }
    return 0;
}
uint64_t field_code(Field x) {
    switch (x) {
    case Field::InstanceId: return 0;
    case Field::Contribution: return 1;
    case Field::Base: return 2;
    case Field::InstanceIndex: return 3;
    case Field::Geometry: return 4;
    case Field::Primitive: return 5;
    }
    return 0;
}

void feed_site(by_hash::Feed& f, const Site& s) {
    auto at = [&](const std::optional<size_t>& a) {
        if (!a) {
            f.u64(0);
        } else {
            f.u64(1);
            f.usize(*a);
        }
    };
    f.usize(s.entry);
    f.usize(s.exit);
    f.usize(s.test);
    at(s.bottom);
    f.usize(s.ray.size());
    for (uint8_t r : s.ray) f.u8(r);
    f.usize(s.view);
    f.usize(s.roots.size());
    for (size_t r : s.roots) f.usize(r);
    f.u32(s.flags);
    f.u32(s.mask);
    if (s.tmin.kind == Tmin::Const) {
        f.u64(0);
        f.u32(std::bit_cast<uint32_t>(s.tmin.value));
    } else {
        f.u64(1);
        f.u8(s.tmin.reg);
        f.usize(s.tmin.test);
    }
    f.usize(s.outputs.size());
    for (const auto& [r, m] : s.outputs) {
        f.u8(r);
        f.u64(meaning_code(m));
    }
    f.usize(s.loads.size());
    for (const auto& [o, x] : s.loads) {
        f.usize(o);
        f.u64(field_code(x));
    }
    if (!s.body) {
        f.u64(0);
    } else {
        const Body& b = *s.body;
        f.u64(1);
        f.usize(b.c);
        f.usize(b.j);
        f.u8(b.decision);
        if (b.commit.kind == Commit::Eq) {
            f.u64(0);
            f.u32(b.commit.value);
        } else {
            f.u64(1);
            f.u32(b.commit.value);
        }
        f.usize(b.candidates.size());
        for (const auto& [r, m] : b.candidates) {
            f.u8(r);
            f.u64(meaning_code(m));
        }
        f.usize(b.loads.size());
        for (const auto& [o, x] : b.loads) {
            f.usize(o);
            f.u64(field_code(x));
        }
    }
    at(s.pair);
}

// The `v_nop` word and the mark after it: an instruction of ours, never
// decoded from code.
constexpr uint32_t VNOP = 0x7E00'0000;
constexpr uint32_t MARK = 0x5254'4851;
constexpr uint32_t KINDS = 7;  // Kind's values, in order

}  // namespace

// ---- the table's questions -----------------------------------------------------------

bool reads_entry(Meaning m) {
    return m == Meaning::CommittedTOrEntry || m == Meaning::HitKind || m == Meaning::BaryI || m == Meaning::BaryJ;
}

bool pointer(Meaning m) { return m == Meaning::Hit || m == Meaning::Instance; }

std::optional<uint8_t> slot(Field f) {
    switch (f) {
    case Field::InstanceId: return uint8_t(0);
    case Field::Contribution: return uint8_t(1);
    case Field::InstanceIndex: return uint8_t(2);
    case Field::Geometry: return uint8_t(3);
    case Field::Primitive: return uint8_t(4);
    case Field::Base: return std::nullopt;
    }
    return std::nullopt;
}

uint32_t unknown(Field f) {
    switch (f) {
    case Field::InstanceId:
    case Field::Contribution: return 0xFF00'0000;
    case Field::Geometry: return 1;
    default: return 0;
    }
}

std::optional<Meaning> Site::meaning(Reg r) const {
    if (!ir::is_v(r)) return std::nullopt;
    const uint8_t v = ir::number(r);
    for (const auto& o : outputs)
        if (o.first == v) return o.second;
    return std::nullopt;
}

bool Site::candidate(Reg r) const {
    if (!ir::is_v(r) || !body) return false;
    for (const auto& c : body->candidates)
        if (c.first == ir::number(r)) return true;
    return false;
}

std::vector<Reg> Site::ray_inputs() const {
    std::vector<Reg> regs;
    for (uint8_t r : ray) regs.push_back(ir::V(r));
    if (tmin.kind == Tmin::Reg) regs.push_back(ir::V(tmin.reg));
    return dedup(regs);
}

std::vector<Reg> Site::entry_outputs() const {
    std::vector<Reg> out;
    for (const auto& o : outputs)
        if (reads_entry(o.second)) out.push_back(ir::V(o.first));
    return out;
}

bool Site::needs_t() const {
    for (const auto& o : outputs)
        if (o.second == Meaning::CommittedTOrEntry) return true;
    return false;
}

std::vector<Reg> Site::inputs() const {
    std::vector<Reg> regs = ray_inputs();
    for (Reg r : entry_outputs()) regs.push_back(r);
    return dedup(regs);
}

size_t programs() { return table().size(); }

std::optional<CounterSite> counter_site(size_t n) {
    size_t k = 0;
    for (const Entry& e : table())
        for (size_t s = 0; s < e.sites.size(); ++s, ++k)
            if (k == n) return CounterSite{e.hash, s, e.sites.size(), e.sites[s].entry};
    return std::nullopt;
}

bool has_body(size_t n) {
    const Site* s = site(uint32_t(n));
    return s && s->body.has_value();
}

size_t sites_listed() {
    size_t n = 0;
    for (const Entry& e : table()) n += e.sites.size();
    return n;
}

bool listed(uint64_t hash) { return find_entry(hash) != nullptr; }

bool has_bodies(uint64_t hash) {
    for (const Entry& e : table()) {
        if (e.hash != hash) continue;
        for (const Site& s : e.sites)
            if (s.body) return true;
    }
    return false;
}

std::optional<size_t> program(uint64_t hash) {
    const auto& t = table();
    for (size_t k = 0; k < t.size(); ++k)
        if (t[k].hash == hash) return k;
    return std::nullopt;
}

std::optional<uint64_t> program_hash(size_t k) {
    const auto& t = table();
    if (k >= t.size()) return std::nullopt;
    return t[k].hash;
}

const Site* site(uint32_t n) {
    size_t k = 0;
    for (const Entry& e : table())
        for (const Site& s : e.sites)
            if (k++ == n) return &s;
    return nullptr;
}

std::optional<uint32_t> view_slot(uint32_t n) {
    uint32_t first = 0;
    for (const Entry& e : table()) {
        const uint32_t len = uint32_t(e.sites.size());
        if (n < first + len) {
            const auto views = program_views(e.sites);
            const size_t view = e.sites[n - first].view;
            for (size_t k = 0; k < views.size(); ++k)
                if (views[k] == view) return uint32_t(k);
            return std::nullopt;
        }
        first += len;
    }
    return std::nullopt;
}

bool is_rtas_slot(uint8_t slot) { return slot >= SLOT_RTAS && slot < SLOT_RTAS + RTAS_VIEWS; }

bool feed(uint64_t hash, by_hash::Feed& f) {
    const Entry* e = find_entry(hash);
    if (!e) return false;
    f.u64(7);
    f.usize(e->sites.size());
    for (const Site& s : e->sites) feed_site(f, s);
    if (counted()) f.u32(first_ordinal(hash));
    return true;
}

// ---- synthetic instructions -----------------------------------------------------------

std::optional<Synthetic> Synthetic::of(const gfx10::Instruction& inst) {
    const auto& w = inst.words;
    if (w.size() != 6 || w[0] != VNOP || w[1] != MARK) return std::nullopt;
    if (w[2] >= KINDS) return std::nullopt;
    return Synthetic{Kind(w[2]), w[3], uint8_t(w[4]), uint8_t(w[5])};
}

gfx10::Instruction Synthetic::machine(size_t offset) const {
    gfx10::Instruction m;
    m.offset = offset;
    m.encoding = gfx10::Encoding::Vop1;
    m.opcode = 0;
    m.words = {VNOP, MARK, uint32_t(kind), site, uint32_t(spare), uint32_t(fields)};
    return m;
}

std::vector<Reg> Synthetic::candidate_fields() const {
    std::vector<Reg> out;
    for (uint8_t k = 0; k < FIELD_REGS; ++k) out.push_back(ir::V(uint8_t(spare + CANDIDATE_FIELDS + k)));
    return out;
}

std::vector<Reg> Synthetic::committed_fields() const {
    std::vector<Reg> out;
    for (uint8_t k = 0; k < FIELD_REGS; ++k) out.push_back(ir::V(uint8_t(fields + k)));
    return out;
}

std::vector<Reg> Synthetic::spares() const {
    std::vector<Reg> out;
    for (uint8_t k = 0; k < SPARES; ++k) out.push_back(ir::V(uint8_t(spare + k)));
    return out;
}

std::pair<std::vector<Reg>, std::vector<Reg>> Synthetic::effects(uint8_t lanes) const {
    const Site* s = sites::site(site);
    if (!s) return {};
    std::vector<Reg> outputs;
    for (const auto& o : s->outputs) outputs.push_back(ir::V(o.first));
    const std::vector<Reg> spare_regs = spares();
    std::vector<Reg> candidates;
    if (s->body)
        for (const auto& c : s->body->candidates) candidates.push_back(ir::V(c.first));
    for (Reg r : candidate_fields()) candidates.push_back(r);
    std::vector<Reg> committed = outputs;
    for (Reg r : committed_fields()) committed.push_back(r);
    auto reads_and = [&](const std::vector<Reg>& w) {
        std::vector<Reg> r = operand_reads(lanes);
        r.insert(r.end(), w.begin(), w.end());
        return r;
    };
    std::vector<Reg> reads, writes;
    switch (kind) {
    case Kind::Query:
        reads = operand_reads(lanes);
        reads.insert(reads.end(), outputs.begin(), outputs.end());
        writes = outputs;
        break;
    // (at the program's start, in every lane: nothing to keep)
    case Kind::Init: writes = spare_regs; break;
    case Kind::Trace:
    case Kind::Commit: reads = operand_reads(lanes); break;
    case Kind::Proceed:
        reads = reads_and({proceed()});
        writes = {proceed()};
        break;
    case Kind::Candidate:
        reads = reads_and(candidates);
        writes = candidates;
        break;
    case Kind::Committed:
        reads = reads_and(committed);
        writes = committed;
        break;
    }
    return {dedup(reads), writes};
}

std::vector<Reg> Synthetic::operand_reads(uint8_t lanes) const {
    const Site* s = sites::site(site);
    if (!s) return {};
    std::vector<Reg> exec;
    for (uint8_t i = 0; i < lanes; ++i) exec.push_back(ir::S(ir::kExec + i));
    auto with_exec = [&](std::vector<Reg> regs) {
        regs.insert(regs.end(), exec.begin(), exec.end());
        return dedup(regs);
    };
    switch (kind) {
    case Kind::Query: return with_exec(s->inputs());
    case Kind::Init: return {};
    case Kind::Trace: return with_exec(s->ray_inputs());
    case Kind::Proceed: return exec;
    // (the proceed flag too: the branch into the body keeps EXEC, so lanes
    // whose query has no candidate run the body; they read and commit
    // nothing)
    case Kind::Candidate:
        if (ray_query_guards_on()) return with_exec({proceed()});
        return exec;
    case Kind::Commit: {
        std::vector<Reg> d;
        if (s->body) d.push_back(ir::V(s->body->decision));
        if (ray_query_guards_on()) d.push_back(proceed());
        return with_exec(d);
    }
    case Kind::Committed: return with_exec(s->entry_outputs());
    }
    return {};
}

Inst Synthetic::inst(size_t offset, bool wave64) const {
    Inst out;
    out.machine = machine(offset);
    out.fields = gfx10::fields(gfx10::view_of(out.machine), wave64);
    out.name = gfx10::opcode_name(out.machine.encoding, out.machine.opcode);
    const auto [reads, writes] = effects(uint8_t(1 + wave64));
    for (Reg r : reads) out.reads.emplace_back(r, ir::kNone);
    for (Reg r : writes) out.writes.emplace_back(r, ir::kNone);
    return out;
}

std::vector<Reg> operand_reads(const Program& p, const Inst& inst) {
    if (const auto s = Synthetic::of(inst.machine)) return s->operand_reads(uint8_t(1 + p.wave64));
    return ir::operand_reads(inst, p.wave64, p.vgprs);
}

const char* Plan::mode() const {
    bool bodies = false;
    for (const Planned& s : sites) bodies |= s.site->body.has_value();
    if (counted() && bodies) return "in place of the walks (with candidate bodies; counted)";
    return "in place of the walks";
}

// ---- the checks ------------------------------------------------------------------------

namespace {

// The program's resources as resource tracking reads its structurisation.
resource::Lanes lanes_of(const Structured& st) {
    resource::Lanes l;
    l.bools = &st.bools;
    l.exits = st.exits;
    l.guards = st.guards;
    l.reach = st.reach;
    l.masks = st.masks;
    l.paired_masks = st.paired_masks;
    return l;
}

// structure::structure: the per-lane form with no wave-wide branch kept.
bool structured(const Program& p, Structured& st, ir::Error& e) {
    return structure::structure_wide(p, {}, structure::live_quads_on(), st, e);
}

// The one block at `offset` (copies of blocks share an offset: then none).
std::optional<size_t> block_at(const Program& p, size_t offset) {
    std::optional<size_t> at;
    for (size_t b = 0; b < p.blocks.size(); ++b) {
        if (p.blocks[b].offset != offset) continue;
        if (at) return std::nullopt;
        at = b;
    }
    return at;
}

// The instruction at `offset`, with its block.
std::optional<std::pair<size_t, const Inst*>> inst_at(const Program& p, size_t offset) {
    for (size_t b = 0; b < p.blocks.size(); ++b)
        for (const Inst& i : p.blocks[b].insts)
            if (i.machine.offset == offset) return std::pair{b, &i};
    return std::nullopt;
}

// The instruction at `offset`, if exactly one has it: (block, index).
std::optional<std::pair<size_t, size_t>> unique_inst(const Program& p, size_t offset) {
    std::optional<std::pair<size_t, size_t>> at;
    for (size_t b = 0; b < p.blocks.size(); ++b)
        for (size_t i = 0; i < p.blocks[b].insts.size(); ++i) {
            if (p.blocks[b].insts[i].machine.offset != offset) continue;
            if (at) return std::nullopt;
            at = std::pair{b, i};
        }
    return at;
}

// The registers of an operand (scalars and VGPRs only).
std::vector<Reg> regs_of(const Operand& op) {
    std::vector<Reg> out;
    if (op.kind == VICIOUS_GFX10_OP_SCALAR)
        for (uint8_t k = 0; k < op.b; ++k) out.push_back(ir::S(uint8_t(op.a + k)));
    else if (op.kind == VICIOUS_GFX10_OP_VECTOR)
        for (uint8_t k = 0; k < op.b; ++k) out.push_back(ir::V(uint8_t(op.a + k)));
    return out;
}

// The value of an integer constant operand.
std::optional<uint32_t> constant(const Operand& op) {
    if (op.kind == VICIOUS_GFX10_OP_CONST && op.a >= 128 && op.a <= 192) return uint32_t(op.a - 128);
    if (op.kind == VICIOUS_GFX10_OP_CONST && op.a >= 193 && op.a <= 208) return uint32_t(192 - int32_t(op.a));
    if (op.kind == VICIOUS_GFX10_OP_LITERAL) return op.value;
    return std::nullopt;
}

// The VGPRs whose old value `inst` reads in the lanes it writes, as the
// lowering reads it: an accumulator (v_fmac_f32, v_mac_*, v_dot*c),
// v_writelane_b32 (the other lanes keep theirs), and a write of part of a
// register (a 16-bit result, an SDWA destination that keeps the other bits, a
// _d16 load). ir::operand_reads leaves them out.
std::vector<Reg> old_reads(const Inst& inst) {
    const std::string_view name = inst.name;
    bool keeps;
    if (is_valu(inst)) {
        const auto& v = inst.fields;
        keeps = ir::has(name, "mac_") || (ir::starts(name, "v_dot") && ir::has(name, "c_")) ||
                name == "v_writelane_b32" ||
                (v.has_sdwa ? (v.dst_sel < 6 && v.dst_unused == 2) : made::partial(name));
    } else {
        keeps = (ir::has(name, "load") || ir::has(name, "read")) && (ir::ends(name, "_d16") || ir::ends(name, "_d16_hi"));
    }
    std::vector<Reg> out;
    if (!keeps) return out;
    for (const auto& w : inst.writes)
        if (ir::is_v(w.first)) out.push_back(w.first);
    return out;
}

// The registers `inst` reads as operands, with the old values of old_reads.
std::vector<Reg> reads_of(const Program& p, const Inst& inst) {
    std::vector<Reg> regs = operand_reads(p, inst);
    for (Reg r : old_reads(inst))
        if (!contains(regs, r)) regs.push_back(r);
    return regs;
}

// The highest VGPR any instruction names.
std::optional<uint8_t> highest_vgpr(const Program& p) {
    std::optional<uint8_t> top;
    for (const auto& b : p.blocks)
        for (const auto& i : b.insts) {
            for (const auto& r : i.reads)
                if (ir::is_v(r.first) && (!top || ir::number(r.first) > *top)) top = ir::number(r.first);
            for (const auto& w : i.writes)
                if (ir::is_v(w.first) && (!top || ir::number(w.first) > *top)) top = ir::number(w.first);
        }
    return top;
}

// The body's instructions.
std::vector<const Inst*> range_insts(const Program& p, const Range& range) {
    std::vector<const Inst*> out;
    for (size_t b = 0; b < p.blocks.size(); ++b)
        for (size_t i = 0; i < p.blocks[b].insts.size(); ++i)
            if (range.contains(b, i)) out.push_back(&p.blocks[b].insts[i]);
    return out;
}

// Whether `inst` makes a lane's value from other lanes': a cross-lane read
// (DPP, lane reads and writes, permutes, a lane count), a lane mask turned
// into a number, a sample whose level of detail comes from neighbouring
// lanes.
bool across_lanes(const Inst& inst) {
    const std::string_view name = inst.name;
    switch (inst.fields.form) {
    case VICIOUS_GFX10_F_VALU:
        return has_dpp(inst.fields) ||
               starts_any(name, {"v_readlane", "v_readfirstlane", "v_writelane", "v_permlane", "v_mbcnt"});
    case VICIOUS_GFX10_F_SOP:
        return starts_any(name, {"s_bcnt", "s_ff0", "s_ff1", "s_flbit", "s_quadmask", "s_wqm", "s_bitreplicate"});
    case VICIOUS_GFX10_F_IMAGE: {
        if (!(ir::starts(name, "image_sample") || ir::starts(name, "image_gather4"))) return false;
        size_t at = 0;
        while (at <= name.size()) {
            size_t end = name.find('_', at);
            if (end == std::string_view::npos) end = name.size();
            const std::string_view t = name.substr(at, end - at);
            if (t == "l" || t == "lz" || t == "d" || t == "cd") return false;
            at = end + 1;
        }
        return true;
    }
    default: return false;
    }
}

// Whether `inst` reads `r` only as the committed-status test reads a node
// pointer: a compare of it with 0 for equality, or its bit 2 (r & 4), which
// is 0 for a committed pointer (a triangle's) and for the query's 1 alike.
// Either gives the same for the walk's pointer and the query's value.
bool status_test(const Inst& inst, Reg r) {
    if (!ir::is_v(r) || !is_valu(inst)) return false;
    const auto& v = inst.fields;
    if (!plain_valu(v)) return false;
    // (inline constants: code 128 + n is n)
    const std::string_view name = inst.name;
    uint8_t code;
    if (name == "v_cmp_eq_u32" || name == "v_cmp_ne_u32" || name == "v_cmpx_eq_u32" || name == "v_cmpx_ne_u32" ||
        name == "v_cmp_eq_i32" || name == "v_cmp_ne_i32" || name == "v_cmpx_eq_i32" || name == "v_cmpx_ne_i32")
        code = 128;
    else if (name == "v_and_b32")
        code = 132;
    else
        return false;
    const Operand self = vector1(ir::number(r));
    const Operand c = const_op(code);
    const auto src = ir::ops(v);
    if (src.size() != 2) return false;
    return (same_operand(src[0], c) && same_operand(src[1], self)) ||
           (same_operand(src[0], self) && same_operand(src[1], c));
}

// The registers whose values an ALU instruction's results carry as data,
// which derivation follows: its sources, except a compare's (its result is a
// lane mask) and a select's condition. None: not an ALU instruction.
std::optional<std::vector<Reg>> data_sources(const Inst& inst) {
    const std::string_view name = inst.name;
    std::vector<Operand> src;
    if (is_valu(inst)) {
        if (ir::starts(name, "v_cmp")) return std::vector<Reg>{};
        src = ir::ops(inst.fields);
        if (name == "v_cndmask_b32" && src.size() > 2) src.resize(2);
    } else if (is_form(inst, VICIOUS_GFX10_F_SOP)) {
        if (ir::starts(name, "s_cmp") || ir::starts(name, "s_bitcmp")) return std::vector<Reg>{};
        src = ir::ops(inst.fields);
    } else {
        return std::nullopt;
    }
    std::vector<Reg> out;
    for (const auto& o : src)
        for (Reg r : regs_of(o)) out.push_back(r);
    return out;
}

// The value register `r` holds at a body's J where the body wrote it on the
// way from C (the value of a write or of a phi of the body's); none where it
// holds what entered C. (A block without a phi of `r` has the same value of
// it from each predecessor.)
std::optional<Value> body_value_at_j(const Program& p, const Range& range, Reg r) {
    size_t b = range.j.first, end = range.j.second;
    for (size_t step = 0; step < p.blocks.size(); ++step) {
        const size_t from = b == range.c.first ? range.c.second : 0;
        const auto& insts = p.blocks[b].insts;
        for (size_t k = std::max(end, from); k > from; --k) {
            const Value v = insts[k - 1].write(r);
            if (v != ir::kNone) return v;
        }
        if (!range.phis(b)) return std::nullopt;
        for (const auto& ph : p.blocks[b].phis)
            if (ph.reg == r) return ph.value;
        if (p.blocks[b].preds.empty()) return std::nullopt;
        b = p.blocks[b].preds.front();
        end = p.blocks[b].insts.size();
    }
    return std::nullopt;
}

}  // namespace

namespace {

// The checks of a site's body (C to J) and its commit ------------------------------------

// J: the walk after J takes the candidate's triangle pointer (its candidate
// register of meaning Hit) by a select whose lane mask is a compare of the
// decision register's value at J with a constant, under J's EXEC; which side
// of the select the candidate is on and the compare's kind give the values
// that commit, which must be the table's. The candidate's pointer is the one
// the edge into the body gives: neither the body nor the walk from J to the
// select writes it.
void commit_check(const Body& body, const Program& p, const Range& range) {
    std::optional<uint8_t> cand_reg;
    for (const auto& c : body.candidates)
        if (c.second == Meaning::Hit) {
            cand_reg = c.first;
            break;
        }
    if (!cand_reg) fail("commit: no candidate triangle pointer");
    const uint8_t cand = *cand_reg;
    const auto [jb, ji] = range.j;
    const auto& insts = p.blocks[jb].insts;
    const Operand self = vector1(cand);
    std::optional<size_t> found;
    for (size_t k = ji; k < insts.size(); ++k) {
        const Inst& inst = insts[k];
        if (inst.name == "v_cndmask_b32" && is_valu(inst)) {
            const auto src = ir::ops(inst.fields);
            bool names = false;
            for (size_t s = 0; s < std::min<size_t>(2, src.size()); ++s) names |= same_operand(src[s], self);
            if (names) {
                found = k;
                break;
            }
        }
        if (inst.write(ir::V(cand)) != ir::kNone || inst.write(EXEC_REG) != ir::kNone)
            fail("commit: J's block writes the candidate pointer or EXEC at " + hex(inst.machine.offset) +
                 " before its select");
    }
    if (!found) fail("commit: no select of the candidate's triangle pointer in J's block from J on");
    const size_t k = *found;
    const Inst& select = insts[k];
    const auto& v = select.fields;
    const auto src = ir::ops(v);
    if (!plain_valu(v) || same_operand(src[0], src[1]))
        fail("commit: the select at " + hex(select.machine.offset) + " is not a plain choice of the candidate's pointer");
    // (true: the candidate where the mask is set)
    const bool on_set = same_operand(src[1], self);
    const Reg mask = src.size() > 2 && src[2].kind == VICIOUS_GFX10_OP_SCALAR ? ir::S(src[2].a) : ir::S(ir::kVcc);
    const Value m = select.read(mask);
    if (m == ir::kNone) fail("commit: the select's mask is not read");
    std::optional<std::pair<size_t, size_t>> at_cmp;
    for (size_t b = 0; b < p.blocks.size() && !at_cmp; ++b)
        for (size_t i = 0; i < p.blocks[b].insts.size(); ++i) {
            bool writes = false;
            for (const auto& w : p.blocks[b].insts[i].writes) writes |= w.second == m;
            if (writes) {
                at_cmp = std::pair{b, i};
                break;
            }
        }
    if (!at_cmp) fail("commit: the mask of the select at " + hex(select.machine.offset) + " is not an instruction's");
    const auto [cb, ci] = *at_cmp;
    const Inst& cmp = p.blocks[cb].insts[ci];
    if (!is_valu(cmp)) fail("commit: the select's mask is not a compare");
    bool eq;
    if (cmp.name == "v_cmp_eq_u32" || cmp.name == "v_cmp_eq_i32")
        eq = true;
    else if (cmp.name == "v_cmp_ne_u32" || cmp.name == "v_cmp_ne_i32")
        eq = false;
    else
        fail("commit: the select's mask comes from " + std::string(cmp.name) + " at " + hex(cmp.machine.offset) +
             ", not an equality compare");
    const Operand d = vector1(body.decision);
    std::optional<uint32_t> value;
    const auto cs = ir::ops(cmp.fields);
    if (cs.size() == 2) {
        if (same_operand(cs[0], d) && plain_valu(cmp.fields))
            value = constant(cs[1]);
        else if (same_operand(cs[1], d) && plain_valu(cmp.fields))
            value = constant(cs[0]);
    }
    if (!value)
        fail("commit: the compare at " + hex(cmp.machine.offset) + " is not of the decision register with a constant");
    // The decision register's value the compare reads is the one at J.
    const Value read = cmp.read(ir::V(body.decision));
    if (read == ir::kNone) fail("commit: the compare does not read the decision register");
    bool at_j;
    if (std::pair{cb, ci} == range.j) {
        at_j = true;
    } else if (cb == jb && ci > ji && ci < k) {
        at_j = true;
        for (size_t x = ji; x < ci; ++x)
            if (insts[x].write(ir::V(body.decision)) != ir::kNone) at_j = false;
    } else {
        at_j = range.contains(cb, ci) && body_value_at_j(p, range, ir::V(body.decision)) == std::optional<Value>{read};
    }
    if (!at_j)
        fail("commit: the compare at " + hex(cmp.machine.offset) + " does not read the decision register's value at J");
    // (the candidate's pointer as the edge into the body gives it)
    for (const Inst* i : range_insts(p, range))
        if (i->write(ir::V(cand)) != ir::kNone) fail("commit: the body writes the candidate's triangle pointer");
    const Commit commit{eq == on_set ? Commit::Eq : Commit::Ne, *value};
    if (!(commit == body.commit))
        fail("commit: the walk commits where the decision register is " + commit_name(commit) + ", the table says " +
             commit_name(body.commit));
}

// The checks of a body: from C to J it is entered only at C and left only to
// J, inside the walk; it holds no node test and no LDS access; it writes its
// decision register and no output register. Its instructions.
Range check_body(const Site& site, const Body& body, const Program& p, const std::vector<bool>& w) {
    // (a block's first instruction may be one the IR drops, s_nop: then the
    // block's start)
    auto at = [&](size_t o) -> std::optional<std::pair<size_t, size_t>> {
        if (const auto u = unique_inst(p, o)) return u;
        if (const auto b = block_at(p, o)) return std::pair{*b, size_t(0)};
        return std::nullopt;
    };
    const auto c0 = at(body.c);
    if (!c0) fail("body: no single instruction or block at C");
    const auto j0 = at(body.j);
    if (!j0) fail("body: no single instruction or block at J");
    const auto c = *c0, j = *j0;
    if (!w[c.first] || !w[j.first]) fail("body: C or J outside the walk");
    if (const auto e = block_at(p, site.entry); e && (*e == c.first || *e == j.first)) fail("body: C or J in E's block");
    std::vector<bool> blocks(p.blocks.size(), false);
    blocks[c.first] = true;
    if (c.first == j.first) {
        if (j.second <= c.second) fail("body: J before C in one block");
    } else {
        std::vector<size_t> work;
        for (size_t s : p.blocks[c.first].exit.successors()) work.push_back(s);
        while (!work.empty()) {
            const size_t b = work.back();
            work.pop_back();
            if (b == c.first) fail("body: a way back to C inside the body");
            if (!blocks[b]) {
                blocks[b] = true;
                if (b != j.first)
                    for (size_t s : p.blocks[b].exit.successors()) work.push_back(s);
            }
        }
        if (!blocks[j.first]) fail("body: J is not reached from C");
        for (size_t b = 0; b < p.blocks.size(); ++b) {
            if (!blocks[b]) continue;
            if (!w[b]) fail("body: it leaves the walk");
            if (b != c.first)
                for (size_t q : p.blocks[b].preds)
                    if (!blocks[q]) fail("body: entered other than at C");
        }
    }
    Range range{c, j, std::move(blocks)};
    const auto insts = range_insts(p, range);
    for (const Inst* inst : insts) {
        const std::string off = hex(inst->machine.offset);
        if (ir::starts(inst->name, "image_bvh")) fail("body: a node test at " + off);
        if (is_form(*inst, VICIOUS_GFX10_F_DS)) fail("body: an LDS access at " + off);
        // (on the host the lanes in a body need not share a candidate, as the
        // console's did)
        if (is_form(*inst, VICIOUS_GFX10_F_SMEM)) fail("body: a scalar load at " + off);
        if (across_lanes(*inst)) fail("body: a cross-lane operation at " + off + " (" + std::string(inst->name) + ")");
        for (const auto& wr : inst->writes)
            if (site.output(wr.first)) fail("body: it writes the output " + reg_name(wr.first) + " at " + off);
    }
    bool decides = false;
    for (const Inst* i : insts) decides |= i->write(ir::V(body.decision)) != ir::kNone;
    if (!decides) fail("body: it does not write its decision register");
    commit_check(body, p, range);
    return range;
}

// The registers a walk's blocks `w` define (phis and instruction writes).
// Where the site has a body: those its part outside the body writes, and VCC,
// which the substituted loop's test writes, unless the substitution keeps VCC
// around the loop (`vcc_kept`, vcc_keeper); not the phis, which join what the
// body left with what came into E (a register only the body writes holds what
// the body left).
std::unordered_set<Reg> walk_defs(const Program& p, const std::vector<bool>& w, const Range* body, bool vcc_kept) {
    std::unordered_set<Reg> defined;
    for (size_t b = 0; b < p.blocks.size(); ++b) {
        if (!w[b]) continue;
        const auto& block = p.blocks[b];
        if (!body)
            for (const auto& ph : block.phis) defined.insert(ph.reg);
        for (size_t i = 0; i < block.insts.size(); ++i)
            if (!body || !body->contains(b, i))
                for (const auto& wr : block.insts[i].writes) defined.insert(wr.first);
    }
    if (body && !vcc_kept) defined.insert(ir::S(ir::kVcc));
    return defined;
}

// For a site with a body whose walk, body included, never writes VCC: the
// scalar register K that keeps VCC from E to X' around the substituted loop,
// whose test writes VCC (body_loop); none where the walk writes VCC itself,
// and the loop's write is one more write of a register the walk defines. K is
// the lowest SGPR (for wave64 the lowest even pair) that the walk outside the
// body writes and the body neither reads nor writes. This is sound: on the
// console VCC at X is VCC at E, and with the moves it is again; K is a
// register the walk defines, so the live-out check already refuses any read
// of it after X, and the body, which neither reads nor writes it, does not see
// or change it.
std::optional<uint8_t> vcc_keeper(const Program& p, const std::vector<bool>& w, const Range& range) {
    const uint8_t n = uint8_t(1 + p.wave64);
    std::vector<Reg> vcc;
    for (uint8_t i = 0; i < n; ++i) vcc.push_back(ir::S(ir::kVcc + i));
    for (size_t b = 0; b < p.blocks.size(); ++b) {
        if (!w[b]) continue;
        for (const Inst& inst : p.blocks[b].insts)
            for (Reg r : vcc)
                if (inst.write(r) != ir::kNone) return std::nullopt;
    }
    const auto body = range_insts(p, range);
    for (const Inst* inst : body)
        for (Reg r : vcc)
            if (inst->read(r) != ir::kNone) fail("VCC: the body reads VCC, which the substituted loop's test writes");
    auto written = [&](Reg r) {
        for (size_t b = 0; b < p.blocks.size(); ++b) {
            if (!w[b]) continue;
            for (size_t i = 0; i < p.blocks[b].insts.size(); ++i)
                if (!range.contains(b, i) && p.blocks[b].insts[i].write(r) != ir::kNone) return true;
        }
        return false;
    };
    auto in_body = [&](Reg r) {
        for (const Inst* inst : body)
            if (inst->read(r) != ir::kNone || inst->write(r) != ir::kNone) return true;
        return false;
    };
    for (uint32_t k = 0; k < ir::kVcc; k += n) {
        bool all = true;
        for (uint32_t r = k; r < k + n && all; ++r) all = written(ir::S(r)) && !in_body(ir::S(r));
        if (all) return uint8_t(k);
    }
    fail("VCC: no scalar register the walk defines and the body leaves alone to keep VCC around the loop");
}

// Checks 1 to 3, the ray and t min registers; the walk's blocks.
std::vector<bool> check_site(const Site& site, const Program& p) {
    const auto e0 = block_at(p, site.entry);
    if (!e0) fail("entry: no single block at E");
    const auto x0 = block_at(p, site.exit);
    if (!x0) fail("exit: no single block at X");
    const size_t e = *e0, x = *x0;
    // W: reachable from E without passing X.
    std::vector<bool> w(p.blocks.size(), false);
    std::vector<size_t> work{e};
    w[e] = true;
    bool reaches_x = false;
    while (!work.empty()) {
        const size_t b = work.back();
        work.pop_back();
        for (size_t s : p.blocks[b].exit.successors()) {
            if (s == x) {
                reaches_x = true;
                continue;
            }
            if (!w[s]) {
                w[s] = true;
                work.push_back(s);
            }
        }
    }
    if (!reaches_x) fail("exit: X is not reached from E");
    // 1. One entry, one exit. A block no path from the program's entry
    // reaches has no edges (an s_nop after a branch, falling into a loop head).
    std::vector<bool> reached(p.blocks.size(), false);
    for (size_t b : ir::reverse_postorder(p.blocks)) reached[b] = true;
    if (!reached[e]) fail("entry: E is not reached from the program's entry");
    for (size_t b = 0; b < p.blocks.size(); ++b) {
        if (!w[b]) continue;
        const auto& block = p.blocks[b];
        if (b != e)
            for (size_t q : block.preds)
                if (!w[q] && reached[q]) fail("one entry: an edge from outside enters the walk past E");
        for (size_t s : block.exit.successors())
            if (!w[s] && s != x) fail("one exit: an edge leaves the walk elsewhere than to X");
    }
    bool outside = false;
    for (size_t q : p.blocks[e].preds) outside |= !w[q] && reached[q];
    if (!outside) fail("entry: E is not entered from outside the walk");
    std::vector<const Inst*> walk;
    for (size_t b = 0; b < p.blocks.size(); ++b)
        if (w[b])
            for (const Inst& i : p.blocks[b].insts) walk.push_back(&i);
    // 2. The node tests: the listed ones, in the listed form.
    std::vector<const Inst*> tests;
    for (const Inst* i : walk)
        if (ir::starts(i->name, "image_bvh")) tests.push_back(i);
    const std::string_view name = site.bottom ? "image_bvh_intersect_ray" : "image_bvh64_intersect_ray";
    const size_t node_dwords = site.bottom ? 1 : 2;
    std::vector<size_t> listed_tests{site.test};
    if (site.bottom) listed_tests.push_back(*site.bottom);
    bool listed_ok = tests.size() == listed_tests.size();
    for (size_t o : listed_tests) {
        bool found = false;
        for (const Inst* t : tests) found |= t->machine.offset == o && t->name == name;
        listed_ok &= found;
    }
    if (!listed_ok) fail("node tests: not exactly the listed ones in the walk, as " + std::string(name));
    const Inst* test = nullptr;
    for (const Inst* t : tests)
        if (t->machine.offset == site.test) {
            test = t;
            break;
        }
    if (!is_form(*test, VICIOUS_GFX10_F_IMAGE)) fail("node tests: not an image instruction");
    std::vector<uint8_t> regs;
    for (const auto& o : ir::ops(test->fields))
        for (Reg r : regs_of(o))
            if (ir::is_v(r)) regs.push_back(ir::number(r));
    if (regs.size() != node_dwords + 10 || !std::equal(site.ray.begin(), site.ray.end(), regs.begin() + ptrdiff_t(node_dwords)))
        fail("ray: the node test names other registers than the listed ones");
    // T min from a register: one the walk does not write, read by the listed
    // test in W.
    if (site.tmin.kind == Tmin::Reg) {
        const Reg reg = ir::V(site.tmin.reg);
        for (const Inst* i : walk)
            if (i->write(reg) != ir::kNone) fail("t min: the walk writes its register");
        bool read = false;
        for (const Inst* i : walk) read |= i->machine.offset == site.tmin.test && i->read(reg) != ir::kNone;
        if (!read) fail("t min: the listed triangle test is not in the walk or does not read it");
    }
    // 3. No store, atomic or export in the walk; LDS writes are its stack, and
    // the exchange that pops it (the top taken, the empty mark put) is the
    // only LDS atomic allowed.
    for (const Inst* inst : walk) {
        const std::string_view n = inst->name;
        const uint8_t form = inst->fields.form;
        const bool memory = form == VICIOUS_GFX10_F_SMEM || form == VICIOUS_GFX10_F_FLAT ||
                            form == VICIOUS_GFX10_F_BUFFER || form == VICIOUS_GFX10_F_IMAGE;
        if (form == VICIOUS_GFX10_F_EXP || (memory && (ir::has(n, "store") || ir::has(n, "atomic"))) || n == "s_sendmsg")
            fail("side effects: the walk stores, exports or sends");
        if (form == VICIOUS_GFX10_F_DS) {
            const bool plain = starts_any(n, {"ds_read", "ds_write", "ds_swizzle", "ds_permute", "ds_bpermute"});
            if (inst->fields.gds || !(plain || n == "ds_wrxchg_rtn_b32"))
                fail("side effects: the walk holds an LDS atomic (" + std::string(n) + ")");
        }
    }
    return w;
}

// Whether EXEC at X is EXEC at E, as the query leaves it: X's first
// instruction sets EXEC from a register without reading it (check 4 then
// covers that register), or every edge from the walk into X carries EXEC as it
// was at E. The latter by a must-analysis over W of the registers that hold
// E's EXEC: a copy carries it, a save of EXEC carries its old value, an AND or
// OR of two such registers is it again; any other write ends it.
bool exec_kept(const Program& p, const std::vector<bool>& w, size_t e, size_t x) {
    const Reg exec = EXEC_REG;
    if (!p.blocks[x].insts.empty()) {
        const Inst& first = p.blocks[x].insts.front();
        if (first.name == "s_mov_b32" && first.write(exec) != ir::kNone && first.read(exec) == ir::kNone) return true;
    }
    auto transfer = [&](std::set<Reg>& held, const Inst& inst) {
        const std::string_view name = inst.name;
        const std::set<Reg> before = held;
        std::vector<std::vector<Reg>> src;
        const bool sop = is_form(inst, VICIOUS_GFX10_F_SOP);
        if (sop)
            for (const auto& o : ir::ops(inst.fields)) src.push_back(regs_of(o));
        auto single = [&](size_t k) -> std::optional<Reg> {
            if (k < src.size() && src[k].size() == 1) return src[k][0];
            return std::nullopt;
        };
        std::optional<Reg> dst;
        if (sop && ir::present(inst.fields.dst)) {
            const auto d = regs_of(inst.fields.dst);
            if (d.size() == 1) dst = d[0];
        }
        auto held_before = [&](std::optional<Reg> r) { return r && before.contains(*r); };
        bool carried;
        if (name == "s_mov_b32")
            carried = held_before(single(0));
        else if (name == "s_and_b32" || name == "s_or_b32")
            carried = held_before(single(0)) && held_before(single(1));
        else if (ir::has(name, "saveexec"))
            carried = before.contains(exec);
        else
            carried = false;
        for (const auto& wr : inst.writes) held.erase(wr.first);
        if (carried && dst) held.insert(*dst);
    };
    const auto order = ir::reverse_postorder(p.blocks);
    // None: not reached yet (every register).
    std::vector<std::optional<std::set<Reg>>> out(p.blocks.size());
    bool changed = true;
    while (changed) {
        changed = false;
        for (size_t b : order) {
            if (!w[b]) continue;
            std::optional<std::set<Reg>> held;
            if (b == e) held = std::set<Reg>{exec};
            for (size_t q : p.blocks[b].preds) {
                if (!w[q] || !out[q]) continue;
                if (!held) {
                    held = *out[q];
                } else {
                    std::set<Reg> both;
                    std::set_intersection(held->begin(), held->end(), out[q]->begin(), out[q]->end(),
                                          std::inserter(both, both.end()));
                    held = std::move(both);
                }
            }
            if (!held) continue;
            for (const Inst& inst : p.blocks[b].insts) transfer(*held, inst);
            if (out[b] != held) {
                out[b] = std::move(held);
                changed = true;
            }
        }
    }
    for (size_t q : p.blocks[x].preds)
        if (w[q] && !(out[q] && out[q]->contains(exec))) return false;
    return true;
}

// The meanings a site may give: a site without a body only the hit, zero and
// the committed t, and no field loads (its query gives no more); a body's
// candidate registers no committed t, and exactly one candidate node pointer
// to the triangle. Each register has one meaning: no output twice, no
// candidate register twice, none both (an output takes its value at E where
// the query misses, and the edge into the body writes the candidate
// registers), and the decision register is no output (the body writes it). It
// may be a candidate register: the body computes the decision from its
// candidates, and J reads the value the body leaves at J (commit_check),
// whatever the register held at C.
void meanings_check(const Site& site) {
    std::optional<Meaning> bad;
    if (!site.body) {
        for (const auto& o : site.outputs)
            if (!(o.second == Meaning::Hit || o.second == Meaning::Zero || o.second == Meaning::CommittedTOrEntry)) {
                bad = o.second;
                break;
            }
    } else {
        for (const auto& o : site.outputs)
            if (o.second == Meaning::T) {
                bad = o.second;
                break;
            }
        if (!bad)
            for (const auto& o : site.body->candidates)
                if (o.second == Meaning::CommittedTOrEntry) {
                    bad = o.second;
                    break;
                }
    }
    if (bad) fail("meanings: " + std::string(meaning_name(*bad)) + " where this site cannot give it");
    if (!site.body && !site.loads.empty()) fail("meanings: field loads at a site without a candidate body");
    auto twice = [](const std::vector<std::pair<uint8_t, Meaning>>& list) {
        for (size_t i = 0; i < list.size(); ++i)
            for (size_t k = 0; k < i; ++k)
                if (list[k].first == list[i].first) return true;
        return false;
    };
    if (twice(site.outputs)) fail("meanings: an output listed twice");
    if (site.body) {
        const Body& body = *site.body;
        if (twice(body.candidates)) fail("meanings: a candidate register listed twice");
        for (const auto& c : body.candidates)
            if (site.output(ir::V(c.first)))
                fail("meanings: v" + std::to_string(c.first) + " is both an output and a candidate register");
        if (site.output(ir::V(body.decision))) fail("meanings: the decision register is an output");
        size_t hits = 0;
        for (const auto& c : body.candidates) hits += c.second == Meaning::Hit;
        if (hits != 1) fail("meanings: not exactly one candidate triangle pointer");
    }
}

// The lane conditions --------------------------------------------------------------------

// Why a check gave up: a condition outgrew the table of Bools, after which
// every condition built is wrong.
constexpr const char* TOO_LARGE = "lane conditions too large";

// The block of a read by an instruction that reads other lanes' registers
// (lane_live_in follows one lane, and such a read sees another lane's value
// wherever that lane is): no write on the reading lane's way ends it, and it
// always counts.
constexpr size_t ANYWHERE = SIZE_MAX;

// The reads that may see a register's value: per block holding such reads,
// the lanes in which one of them still sees it (ANYWHERE for reads of other
// lanes' registers).
using Reads = std::map<size_t, Bool>;
// Live registers with the reads that may see them.
using Live = std::map<Reg, Reads>;
// Lanes per value.
using Of = std::unordered_map<Value, Bool>;

// A site in the program as built: its E and X blocks, and its body's
// instructions.
struct End {
    size_t e = 0, x = 0;
    const Site* site = nullptr;
    std::optional<Range> body;
    // The substitution keeps VCC around the loop (vcc_keeper).
    bool vcc_kept = false;
};

// Whether `inst` reads other lanes' registers: a cross-lane read (v_readlane,
// a first-lane read other than a proven per-lane resource loop's, which the
// lowering makes the lane's own), DPP, a lane permute.
bool other_lanes(const Inst& inst, const std::unordered_set<Value>& own) {
    const std::string_view name = inst.name;
    if (is_valu(inst)) {
        if (has_dpp(inst.fields) || ir::starts(name, "v_readlane") || ir::starts(name, "v_permlane")) return true;
        if (ir::starts(name, "v_readfirstlane")) {
            for (const auto& w : inst.writes)
                if (own.contains(w.second)) return false;
            return true;
        }
        return false;
    }
    if (is_form(inst, VICIOUS_GFX10_F_DS)) return name == "ds_swizzle_b32" || name == "ds_permute_b32" || name == "ds_bpermute_b32";
    return false;
}

// The program's lane conditions as the lowering emits it, on a copy of the
// structuriser's booleans in which the checks build their own.
//
// A condition names lanes by the structuriser's atoms, each a lane's bit of a
// mask that is a function of one SSA value. Outside loops an atom has one
// value per lane, so conditions about one lane at different places can be met
// together. A value defined in a loop has one value per pass: a condition
// carried from one pass to another (over a back edge), or between a pass and
// code outside the loop that does not see that pass (backwards to the code
// before the loop, forwards to the code after it), forgets its atoms born in
// the loop. It then holds for any value of them, so it takes in every lane it
// took in before: that errs toward "live" and "derived", never away from them.
class Lanes {
public:
    const Program& p;
    Bools b;
    // Reverse-postorder index of each block (SIZE_MAX: not reached).
    std::vector<size_t> index;
    // Per block, in predecessor order (the order of its phis' arguments): the
    // predecessor, and whether over its taken edge (the first successor).
    std::vector<std::vector<std::pair<size_t, bool>>> incoming;
    // Per loop header: its loop's blocks, by reverse-postorder index.
    std::unordered_map<size_t, std::vector<bool>> loops;
    // Per block: the headers of the loops holding it.
    std::vector<std::vector<size_t>> within;
    // Per block: its mask joins, each its variable and what each predecessor
    // brings.
    std::vector<std::vector<std::pair<Bool, std::vector<Bool>>>> joins;
    std::vector<std::vector<std::optional<Bool>>> guards;
    std::vector<Bool> reach;
    // Per block closed by a branch on a lane condition: when a lane takes it.
    std::vector<std::optional<Bool>> when;
    // The block defining each value.
    std::unordered_map<Value, size_t> defs;
    // The first-lane reads of the proven per-lane resource loops: each lane's
    // own value (the lowering's).
    std::unordered_set<Value> own;
    // Per block: the site whose walk holds it.
    std::vector<std::optional<size_t>> walk_of;
    // Per site: its walk's blocks, by reverse-postorder index.
    std::vector<std::vector<bool>> walk_sets;

    // The conditions of `st`, the structurised `p`, with the compares of the
    // per-lane resource loops that resource tracking proved (`res`) true in
    // every lane: so the lowering's valu emits them, and each lane that enters
    // such a loop runs its body once and leaves (its retry mask is empty).
    Lanes(const Program& prog, const Structured& st, const resource::Resources* res) : p(prog), b(st.bools) {
        std::vector<Bool> proven;
        if (res) {
            for (Value v : res->waterfall.reads) own.insert(v);
            for (const auto& [blk, i] : res->waterfall.compares) {
                const Inst& inst = p.blocks[blk].insts[i];
                // (the lane atom of a compare names the low dword of the mask
                // it writes)
                std::optional<Value> mask;
                if (ir::starts(inst.name, "v_cmpx")) {
                    const Value v = inst.write(EXEC_REG);
                    if (v != ir::kNone) mask = v;
                } else {
                    for (const auto& w : inst.writes)
                        if (ir::is_s(w.first)) {
                            mask = w.second;
                            break;
                        }
                }
                if (mask)
                    if (const auto var = b.var(Atom{AtomKind::Lane, *mask, 0, 0})) proven.push_back(*var);
            }
        }
        auto lowered = [&](Bool x) {
            for (Bool v : proven) x = b.compose(x, v, TRUE_);
            return x;
        };
        guards.resize(st.guards.size());
        for (size_t blk = 0; blk < st.guards.size(); ++blk)
            for (Bool g : st.guards[blk])
                guards[blk].push_back(g == structure::kNoBool ? std::nullopt : std::optional<Bool>{lowered(g)});
        for (Bool r : st.reach) reach.push_back(lowered(r));
        for (const auto& e : st.exits)
            when.push_back(e.kind == ir::ExitKind::Branch ? std::optional<Bool>{lowered(e.when)} : std::nullopt);
        const size_t n = p.blocks.size();
        for (size_t blk = 0; blk < n; ++blk) {
            const auto& block = p.blocks[blk];
            for (const auto& ph : block.phis) defs[ph.value] = blk;
            for (const auto& i : block.insts)
                for (const auto& w : i.writes) defs[w.second] = blk;
        }
        // (in the order of the joins' values: the same conditions from run to run)
        std::vector<const std::pair<Value, std::vector<Bool>>*> masks;
        for (const auto& m : st.phi_masks) masks.push_back(&m);
        std::sort(masks.begin(), masks.end(), [](auto* a, auto* z) { return a->first < z->first; });
        joins.resize(n);
        for (const auto* m : masks) {
            const auto d = defs.find(m->first);
            const auto var = b.var(Atom{AtomKind::Phi, m->first, 0, 0});
            if (d != defs.end() && var) {
                std::vector<Bool> brought;
                for (Bool x : m->second) brought.push_back(lowered(x));
                joins[d->second].emplace_back(*var, std::move(brought));
            }
        }
        const auto order = ir::reverse_postorder(p.blocks);
        index.assign(n, SIZE_MAX);
        for (size_t i = 0; i < order.size(); ++i) index[order[i]] = i;
        incoming.resize(n);
        for (size_t q = 0; q < n; ++q) {
            const auto succ = p.blocks[q].exit.successors();
            for (size_t k = 0; k < succ.size(); ++k) incoming[succ[k]].emplace_back(q, k == 0);
        }
        // Natural loops: each back edge's header with the blocks that reach
        // the edge's source without passing the header (the graph is
        // reducible: structure).
        for (size_t q : order) {
            for (size_t s : p.blocks[q].exit.successors()) {
                if (index[s] > index[q]) continue;
                auto& set = loops.try_emplace(s, std::vector<bool>(order.size(), false)).first->second;
                set[index[s]] = true;
                std::vector<size_t> work{q};
                while (!work.empty()) {
                    const size_t x = work.back();
                    work.pop_back();
                    if (index[x] == SIZE_MAX || set[index[x]]) continue;
                    set[index[x]] = true;
                    for (size_t pr : p.blocks[x].preds) work.push_back(pr);
                }
            }
        }
        within.resize(n);
        for (size_t blk = 0; blk < n; ++blk) {
            for (const auto& [h, set] : loops)
                if (index[blk] != SIZE_MAX && set[index[blk]]) within[blk].push_back(h);
            std::sort(within[blk].begin(), within[blk].end());
        }
        if (b.overflowed()) fail("lane conditions too large");
        walk_of.assign(n, std::nullopt);
    }

    // The sites' walks (each the blocks of one).
    void set_walks(const std::vector<std::vector<bool>>& walks) {
        size_t reached = 0;
        for (size_t i : index) reached += i != SIZE_MAX;
        walk_sets.clear();
        for (const auto& w : walks) {
            std::vector<bool> set(reached, false);
            for (size_t blk = 0; blk < w.size(); ++blk)
                if (w[blk] && index[blk] != SIZE_MAX) set[index[blk]] = true;
            walk_sets.push_back(std::move(set));
        }
        for (size_t k = 0; k < walks.size(); ++k)
            for (size_t blk = 0; blk < walks[k].size(); ++blk)
                if (walks[k][blk]) walk_of[blk] = k;
        // Which lanes reach code kept outside the walks is said of the program
        // as it is, in part by the walks' conditions, which the substitution
        // takes away: what is left holds for any value of them (a block's
        // reach only ever says which lanes may run it).
        for (size_t blk = 0; blk < reach.size(); ++blk)
            if (!walk_of[blk]) reach[blk] = forget_walks(reach[blk]);
    }

    // `c` with the atoms born in any walk forgotten.
    Bool forget_walks(Bool c) {
        if (c == FALSE_ || c == TRUE_) return c;
        return b.forget_where(c, [&](size_t i) {
            for (const auto& w : walk_sets)
                if (i < w.size() && w[i]) return true;
            return false;
        });
    }

    Bool or_(Bool a, Bool c) { return b.or_(a, c); }
    Bool and_(Bool a, Bool c) { return b.and_(a, c); }
    Bool not_(Bool a) { return b.not_(a); }

    // What holds in a lane that leaves block `q` over its taken edge (`taken`)
    // or the other.
    Bool edge(size_t q, bool taken) {
        const auto& ex = p.blocks[q].exit;
        if (when[q] && ex.kind == ir::ExitKind::Branch && ex.a != ex.b) return taken ? *when[q] : b.not_(*when[q]);
        return TRUE_;
    }

    bool in_loop(size_t h, size_t i) const {
        const auto it = loops.find(h);
        return it != loops.end() && i < it->second.size() && it->second[i];
    }

    // `c` with the atoms born in the loops of `headers` forgotten.
    Bool forget_loops(Bool c, const std::vector<size_t>& headers) {
        if (headers.empty() || c == FALSE_ || c == TRUE_) return c;
        return b.forget_where(c, [&](size_t i) {
            for (size_t h : headers)
                if (in_loop(h, i)) return true;
            return false;
        });
    }

    // `c` with the atoms born in site `k`'s walk, and in the loops of
    // `headers`, forgotten.
    Bool forget_walk(Bool c, size_t k, const std::vector<size_t>& headers) {
        if (c == FALSE_ || c == TRUE_) return c;
        const auto& walk = walk_sets[k];
        return b.forget_where(c, [&](size_t i) {
            if (i < walk.size() && walk[i]) return true;
            for (size_t h : headers)
                if (in_loop(h, i)) return true;
            return false;
        });
    }

    // The headers of the loops holding `from` or `also` and not `to`.
    std::vector<size_t> left(size_t from, std::optional<size_t> also, size_t to) const {
        std::vector<size_t> hs = within[from];
        if (also) hs.insert(hs.end(), within[*also].begin(), within[*also].end());
        std::erase_if(hs, [&](size_t h) {
            return std::find(within[to].begin(), within[to].end(), h) != within[to].end();
        });
        std::sort(hs.begin(), hs.end());
        hs.erase(std::unique(hs.begin(), hs.end()), hs.end());
        return hs;
    }

    // Backwards over the edge into block `s` from its `n`-th predecessor: of
    // the lanes at that predecessor's end, those that go to `s` and for which
    // `c` then holds at `s`.
    Bool carry_back(Bool c, size_t s, size_t n) {
        if (c == FALSE_) return c;
        const auto [q, taken] = incoming[s][n];
        if (index[s] <= index[q]) {
            // back to the previous pass
            c = forget_loops(c, {s});
        } else {
            // A mask joined at `s` is, in a lane that comes from `q`, the one
            // `q` brings.
            for (size_t k = 0; k < joins[s].size(); ++k) {
                const Bool var = joins[s][k].first, f = joins[s][k].second[n];
                c = b.compose(c, var, f);
            }
            // into a loop's first pass from before it
            if (loops.contains(s)) c = forget_loops(c, {s});
        }
        const Bool e = edge(q, taken);
        return b.and_(c, e);
    }

    // Forwards over the same edge: of the lanes at the predecessor's end in
    // which `c` holds (about a value defined in block `d`), those that arrive
    // at `s` over it.
    Bool carry_fwd(Bool c, size_t s, size_t n, std::optional<size_t> d) {
        if (c == FALSE_) return c;
        const auto [q, taken] = incoming[s][n];
        // Out of a walk, which the query replaces: what the walk's code says
        // is gone.
        if (walk_of[q] && walk_of[s] != walk_of[q]) {
            const auto out = left(q, d, s);
            return forget_walk(c, *walk_of[q], out);
        }
        const Bool e = edge(q, taken);
        c = b.and_(c, e);
        const Bool r = reach[q];
        c = b.and_(c, r);
        if (index[s] <= index[q]) {
            // into the next pass
            return forget_loops(c, {s});
        }
        const auto out = left(q, d, s);
        c = forget_loops(c, out);
        for (size_t k = 0; k < joins[s].size(); ++k) {
            const Bool var = joins[s][k].first, f = joins[s][k].second[n];
            const Bool differ = b.xor_(var, f);
            const Bool same = b.not_(differ);
            c = b.and_(c, same);
        }
        return c;
    }

    // `c`, which says in which lanes value `v` is so, where block `u` reads
    // `v`: out of the loops holding its definition and not `u`.
    Bool at_use(Bool c, Value v, size_t u) {
        const auto d = defs.find(v);
        if (d != defs.end() && c != FALSE_) {
            const auto out = left(d->second, std::nullopt, u);
            return forget_loops(c, out);
        }
        return c;
    }

    // Whether some lane can run instruction `i` of block `blk` with `c`
    // holding.
    bool runs(size_t blk, size_t i, Bool c) {
        if (c == FALSE_) return false;
        std::vector<std::pair<Bool, bool>> all{{reach[blk], true}, {c, true}};
        if (guards[blk][i]) all.emplace_back(*guards[blk][i], true);
        return b.meet(all);
    }

    // The lanes in which what `inst` writes to `r` (block `blk`, index `i`)
    // carries what `of` follows, where its new value carries it in `nv`: a
    // vector write under a guard is a choice per lane, the new value in the
    // guard's lanes and the old one in the others; a write that keeps part of
    // the old value or adds into it (old_reads) carries the old value in every
    // lane. Only lanes that reach the block hold what it writes.
    Bool written(const Of& of, const Inst& inst, size_t blk, size_t i, Reg r, Bool nv) {
        auto old = [&]() -> Bool {
            const Value v = inst.read(r);
            if (v == ir::kNone) return FALSE_;
            const auto it = of.find(v);
            if (it == of.end()) return FALSE_;
            return at_use(it->second, v, blk);
        };
        Bool c;
        if (contains(old_reads(inst), r)) {
            const Bool o = old();
            c = b.or_(nv, o);
        } else if (guards[blk][i] && ir::is_v(r)) {
            const Bool g = *guards[blk][i];
            const Bool o = old();
            const Bool ran = b.and_(g, nv);
            const Bool ng = b.not_(g);
            const Bool kept = b.and_(ng, o);
            c = b.or_(ran, kept);
        } else {
            c = nv;
        }
        const Bool r2 = reach[blk];
        return b.and_(c, r2);
    }

    // The lanes in which the registers `data` that `inst` (in block `blk`)
    // reads carry what `of` follows. An instruction that reads other lanes'
    // registers carries it in every lane if any lane's does.
    Bool sources(const Of& of, const Inst& inst, size_t blk, const std::vector<Reg>& data) {
        Bool c = FALSE_;
        for (const auto& [r, v] : inst.reads) {
            const auto it = of.find(v);
            if (it == of.end() || !contains(data, r)) continue;
            const Bool x = at_use(it->second, v, blk);
            c = b.or_(c, x);
        }
        if (c != FALSE_ && other_lanes(inst, own)) return TRUE_;
        return c;
    }

    // The registers among `operands` through which `inst` (in block `blk`)
    // reads a value `of` gives, each with the lanes in which it does: the
    // lanes `of` gives where `inst` reads its own lane's register, every lane
    // where it reads other lanes' (a read across lanes is a read in any lane).
    std::vector<std::pair<Reg, Bool>> used(const Of& of, const Inst& inst, size_t blk, const std::vector<Reg>& operands) {
        const bool anywhere = other_lanes(inst, own);
        std::vector<std::pair<Reg, Bool>> out;
        for (const auto& [r, v] : inst.reads) {
            if (!contains(operands, r)) continue;
            const auto it = of.find(v);
            if (it == of.end() || it->second == FALSE_) continue;
            out.emplace_back(r, anywhere ? TRUE_ : at_use(it->second, v, blk));
        }
        return out;
    }

    // The lanes in which phi `ph` of block `blk` carries what `of` follows.
    Bool phi(const Of& of, size_t blk, const ir::Phi& ph) {
        Bool c = FALSE_;
        for (size_t n = 0; n < ph.args.size(); ++n) {
            const Value a = ph.args[n];
            const auto it = of.find(a);
            if (it == of.end()) continue;
            std::optional<size_t> d;
            if (const auto dd = defs.find(a); dd != defs.end()) d = dd->second;
            const Bool x = carry_fwd(it->second, blk, n, d);
            c = b.or_(c, x);
        }
        return c;
    }
};

// `of` with the lanes `c` added to value `v`'s; whether that changed it.
bool raise(Lanes& lanes, Of& of, Value v, Bool c) {
    if (c == FALSE_) return false;
    const auto it = of.find(v);
    const Bool old = it == of.end() ? FALSE_ : it->second;
    const Bool nv = lanes.or_(old, c);
    if (nv == old) return false;
    of[v] = nv;
    return true;
}

// `r` read in block `at` in the lanes `c`, added to `live`.
void add_read(Lanes& lanes, Live& live, Reg r, size_t at, Bool c) {
    if (c == FALSE_) return;
    Bool& e = live[r].try_emplace(at, FALSE_).first->second;
    e = lanes.or_(e, c);
}

using Skip = std::function<bool(const Inst&, Reg)>;

// lane_live_in over the instructions [from, to) of block `b`, from `now`
// (live after them) to live before them.
void backward(const Program& p, Lanes& lanes, size_t b, size_t from, size_t to, Live& now, const Skip& skip) {
    const auto& block = p.blocks[b];
    for (size_t k = to; k-- > from;) {
        const Inst& inst = block.insts[k];
        const std::optional<Bool> guard = lanes.guards[b][k];
        for (const auto& [r, v] : inst.writes) {
            const auto it = now.find(r);
            if (it == now.end()) continue;
            Reads& reads = it->second;
            if (guard && ir::is_v(r)) {
                // Under a guard, only the guard's lanes have the old value ended.
                const Bool ng = lanes.not_(*guard);
                for (auto& [at, c] : reads)
                    if (at != ANYWHERE) c = lanes.and_(c, ng);
                std::erase_if(reads, [](const auto& e) { return e.second == FALSE_; });
            } else {
                std::erase_if(reads, [](const auto& e) { return e.first != ANYWHERE; });
            }
            if (reads.empty()) now.erase(it);
        }
        const bool anywhere = other_lanes(inst, lanes.own);
        for (Reg r : reads_of(p, inst)) {
            if (skip(inst, r)) continue;
            if (anywhere && ir::is_v(r))
                add_read(lanes, now, r, ANYWHERE, TRUE_);
            else
                add_read(lanes, now, r, b, guard.value_or(TRUE_));
        }
    }
}

// Whether a lane may reach block `e` outside EXEC (the query would then keep
// its outputs' old values in that lane): the guard of E's first vector
// instruction, if no instruction before it writes EXEC; otherwise taken as
// guarded.
bool entry_guarded(const Program& p, const std::vector<std::vector<std::optional<Bool>>>& guards, size_t e) {
    for (size_t k = 0; k < p.blocks[e].insts.size(); ++k) {
        const Inst& inst = p.blocks[e].insts[k];
        if (inst.write(EXEC_REG) != ir::kNone || guards[e][k]) return true;
        const uint8_t form = inst.fields.form;
        if (!(form == VICIOUS_GFX10_F_SOP || form == VICIOUS_GFX10_F_SOPP || form == VICIOUS_GFX10_F_SMEM)) return false;
    }
    return true;
}

// Registers live into each block as one lane runs the program with each walk
// (with its E, X, site and body in `ends`) a query: E reads the query's inputs
// and EXEC and goes to the loop head P; P goes to X', which writes the outputs
// and goes to X, and where the site has a body, to P', which writes the
// candidate registers and goes to the body's first instruction C; the body's
// instruction before J goes back to P, and J reads the decision register.
// Each read that keeps a register live carries the lanes in which it still
// sees the value (at first the read's guard); a vector write under a guard
// takes the guard's lanes out of them, and the read goes when none is left;
// any other write ends it. Carried backwards over an edge, a read keeps the
// lanes that take the edge (Lanes::carry_back). A read for which `skip` holds
// does not count. Each live register comes with its reads (may_read judges
// them). Also, per site, what is live at its body's C.
std::pair<std::vector<Live>, std::vector<Live>> lane_live_in(const Program& p, Lanes& lanes, const std::vector<End>& ends,
                                                             const Skip& skip) {
    auto successors = [&](const std::vector<Live>& live, size_t b) {
        std::vector<std::pair<size_t, bool>> edges;
        const auto& ex = p.blocks[b].exit;
        switch (ex.kind) {
        case ir::ExitKind::Jump: edges = {{ex.a, true}}; break;
        case ir::ExitKind::Branch: edges = {{ex.a, true}, {ex.b, false}}; break;
        case ir::ExitKind::End: break;
        case ir::ExitKind::Indirect: fail("live out: an indirect branch");
        }
        Live now;
        for (const auto& [s, taken] : edges) {
            const auto& in = lanes.incoming[s];
            const auto at = std::find(in.begin(), in.end(), std::pair{b, taken});
            if (at == in.end()) throw ir::Panic{"an edge is an incoming edge"};
            const size_t n = size_t(at - in.begin());
            for (const auto& [r, reads] : live[s])
                for (const auto& [where, c] : reads) {
                    const Bool c2 = where == ANYWHERE ? TRUE_ : lanes.carry_back(c, s, n);
                    add_read(lanes, now, r, where, c2);
                }
        }
        return now;
    };
    std::vector<bool> guarded;
    for (const End& end : ends) guarded.push_back(entry_guarded(p, lanes.guards, end.e));
    // Live at the loop head P of site `k`, as E (from before the loop) and J
    // (over its back edge) see it: what X' and P' leave live, with what the
    // walk's atoms said forgotten.
    auto head = [&](const std::vector<Live>& live, const std::vector<Live>& at_c, size_t k) {
        const End& end = ends[k];
        Live now = live[end.x];
        if (!guarded[k]) std::erase_if(now, [&](const auto& e) { return end.site->output(e.first); });
        if (end.body) {
            for (const auto& [r, reads] : at_c[k])
                if (guarded[k] || !end.site->candidate(r))
                    for (const auto& [where, c] : reads) add_read(lanes, now, r, where, c);
        }
        for (auto& [r, reads] : now)
            for (auto& [where, c] : reads)
                if (where != ANYWHERE) c = lanes.forget_walk(c, k, {});
        return now;
    };
    std::vector<Live> live(p.blocks.size());
    std::vector<Live> at_c(ends.size());
    bool changed = true;
    while (changed) {
        // (past an overflow the conditions are wrong and the loop need not end)
        if (lanes.b.overflowed()) fail(TOO_LARGE);
        changed = false;
        for (size_t b = p.blocks.size(); b-- > 0;) {
            std::optional<size_t> entry_of;
            for (size_t k = 0; k < ends.size(); ++k)
                if (ends[k].e == b) {
                    entry_of = k;
                    break;
                }
            if (entry_of) {
                const size_t k = *entry_of;
                Live now = head(live, at_c, k);
                std::vector<Reg> regs = ends[k].site->inputs();
                regs.push_back(EXEC_REG);
                for (Reg r : regs) add_read(lanes, now, r, b, TRUE_);
                if (now != live[b]) {
                    live[b] = std::move(now);
                    changed = true;
                }
                continue;
            }
            std::optional<size_t> body_of;
            for (size_t k = 0; k < ends.size(); ++k)
                if (ends[k].body && ends[k].body->blocks[b]) {
                    body_of = k;
                    break;
                }
            if (body_of) {
                const size_t k = *body_of;
                const Range& range = *ends[k].body;
                const size_t from = b == range.c.first ? range.c.second : 0;
                size_t to;
                Live now;
                if (b == range.j.first) {
                    now = head(live, at_c, k);
                    const uint8_t decision = ends[k].site->body ? ends[k].site->body->decision : 0;
                    add_read(lanes, now, ir::V(decision), b, TRUE_);
                    to = range.j.second;
                } else {
                    to = p.blocks[b].insts.size();
                    now = successors(live, b);
                }
                backward(p, lanes, b, from, to, now, skip);
                Live& into = b == range.c.first ? at_c[k] : live[b];
                if (now != into) {
                    into = std::move(now);
                    changed = true;
                }
                continue;
            }
            if (lanes.walk_of[b]) continue;
            Live now = successors(live, b);
            backward(p, lanes, b, 0, p.blocks[b].insts.size(), now, skip);
            if (now != live[b]) {
                live[b] = std::move(now);
                changed = true;
            }
        }
    }
    return {std::move(live), std::move(at_c)};
}

// Whether one of `reads` may see a value a lane holds when it enters X: some
// lane can enter X (`xr`: what holds there, with what the walk and the loops
// around X say forgotten) and the read's block with what is left of the
// read's condition holding.
bool may_read(Lanes& lanes, Bool xr, const Reads& reads) {
    for (const auto& [at, c] : reads) {
        if (at == ANYWHERE) return true;
        const Bool r = lanes.reach[at];
        if (lanes.b.meet({{xr, true}, {r, true}, {c, true}})) return true;
    }
    return false;
}

// What holds in every lane entering site `k`'s X (block `x`), for may_read.
Bool x_reach(Lanes& lanes, size_t k, size_t x) {
    const Bool r = lanes.reach[x];
    const auto around = lanes.within[x];
    return lanes.forget_walk(r, k, around);
}

// One step of following `tainted` forward through `block` (phis, then ALU
// results per data_sources); whether anything was added.
bool follow(const Block& block, std::unordered_set<Value>& tainted) {
    bool changed = false;
    for (const auto& ph : block.phis) {
        if (tainted.contains(ph.value)) continue;
        for (Value a : ph.args)
            if (tainted.contains(a)) {
                tainted.insert(ph.value);
                changed = true;
                break;
            }
    }
    for (const Inst& inst : block.insts) {
        const auto data = data_sources(inst);
        if (!data) continue;
        bool reads = false;
        for (const auto& [r, v] : inst.reads) reads |= contains(*data, r) && tainted.contains(v);
        if (reads)
            for (const auto& w : inst.writes) changed |= tainted.insert(w.second).second;
    }
    return changed;
}

// The values the view load at `offset` writes (its descriptor's four dwords).
std::unordered_set<Value> view_words(const Program& p, size_t offset) {
    const auto at = inst_at(p, offset);
    if (!at) fail("no instruction at the view load " + hex(offset));
    const Inst& view = *at->second;
    if (view.name != "s_load_dwordx4") fail("the view load at " + hex(offset) + " is not s_load_dwordx4");
    std::unordered_set<Value> out;
    for (const auto& w : view.writes) out.insert(w.second);
    return out;
}

// A listed load: of a structure's root, or of a field of the committed hit
// (after X) or of the candidate (inside a body).
struct Listed {
    enum Kind : uint8_t { Root, Committed, Candidate } kind = Root;
    Field f = Field::InstanceId;  // Committed, Candidate
    bool operator==(const Listed& o) const { return kind == o.kind && (kind == Root || f == o.f); }
    std::optional<Field> field() const {
        if (kind == Root) return std::nullopt;
        return f;
    }
};

// The listed loads of a program's sites: (offset, site, what).
std::vector<std::tuple<size_t, size_t, Listed>> listed_loads(const std::vector<Site>& sites) {
    std::vector<std::tuple<size_t, size_t, Listed>> out;
    for (size_t k = 0; k < sites.size(); ++k) {
        const Site& site = sites[k];
        for (size_t o : site.roots) out.emplace_back(o, k, Listed{Listed::Root, Field::InstanceId});
        for (const auto& [o, f] : site.loads) out.emplace_back(o, k, Listed{Listed::Committed, f});
        if (site.body)
            for (const auto& [o, f] : site.body->loads) out.emplace_back(o, k, Listed{Listed::Candidate, f});
    }
    return out;
}

// The values the part of a walk outside its body writes to the registers
// `regs`.
std::unordered_set<Value> walk_values(const Program& p, const std::vector<bool>& w, const Range* body,
                                      const std::vector<uint8_t>& regs) {
    std::unordered_set<Value> out;
    auto ours = [&](Reg r) {
        return ir::is_v(r) && std::find(regs.begin(), regs.end(), ir::number(r)) != regs.end();
    };
    for (size_t b = 0; b < p.blocks.size(); ++b) {
        if (!w[b]) continue;
        const auto& block = p.blocks[b];
        if (!body || !body->phis(b))
            for (const auto& ph : block.phis)
                if (ours(ph.reg)) out.insert(ph.value);
        for (size_t i = 0; i < block.insts.size(); ++i) {
            if (body && body->contains(b, i)) continue;
            for (const auto& wr : block.insts[i].writes)
                if (ours(wr.first)) out.insert(wr.second);
        }
    }
    return out;
}

// Whether `inst` reads one of `values` as an operand (a load's old
// destination value is not its address; its address register may be its
// destination).
bool reads_any(const Program& p, const Inst& inst, const std::unordered_set<Value>& values) {
    const auto operands = operand_reads(p, inst);
    for (const auto& [r, v] : inst.reads)
        if (values.contains(v) && contains(operands, r)) return true;
    return false;
}

// The code a substitution keeps, for following values through it: everything
// outside the walks, and the bodies; each walk taken as its query.
struct Kept {
    const Program& p;
    const std::vector<Site>& sites;
    const std::vector<std::vector<bool>>& walks;
    const std::vector<std::optional<Range>>& ranges;
    std::vector<size_t> order;

    bool in_walk(size_t b) const {
        for (const auto& w : walks)
            if (w[b]) return true;
        return false;
    }
    bool inst(size_t b, size_t i) const {
        if (!in_walk(b)) return true;
        for (const auto& r : ranges)
            if (r && r->contains(b, i)) return true;
        return false;
    }
    bool phis(size_t b) const {
        if (!in_walk(b)) return true;
        for (const auto& r : ranges)
            if (r && r->phis(b)) return true;
        return false;
    }

    // The kept instructions, with block and index.
    std::vector<std::pair<size_t, size_t>> insts() const {
        std::vector<std::pair<size_t, size_t>> out;
        for (size_t b : order)
            for (size_t i = 0; i < p.blocks[b].insts.size(); ++i)
                if (inst(b, i)) out.emplace_back(b, i);
        return out;
    }

    // The values a walk, taken as its query, passes on: each value entering E
    // (from outside the walk) in a register the query does not write reaches
    // every write of that register in the walk, and so does, where the site
    // has a body, the value the body leaves in it at J (the query's loop takes
    // it round to the next pass and to X). A candidate register is not passed
    // on: the query writes it before each pass of the body, which reads the
    // candidate there, and check 4 finds that nothing reads it after X. With
    // each value, the lanes in which a value it passes on carries what `of`
    // follows.
    std::vector<std::pair<Value, Bool>> through(Lanes& lanes, const Of& of) const {
        std::vector<std::pair<Value, Bool>> out;
        for (size_t k = 0; k < sites.size(); ++k) {
            const Site& site = sites[k];
            const auto& w = walks[k];
            const auto e0 = block_at(p, site.entry);
            if (!e0) continue;
            const size_t e = *e0;
            const Block& block = p.blocks[e];
            for (const auto& ph : block.phis) {
                const auto m = site.meaning(ph.reg);
                if ((m && !reads_entry(*m)) || site.candidate(ph.reg)) continue;
                Bool c = FALSE_;
                for (size_t n = 0; n < block.preds.size() && n < ph.args.size(); ++n) {
                    const size_t q = block.preds[n];
                    const Value a = ph.args[n];
                    const auto it = of.find(a);
                    if (it == of.end() || w[q]) continue;
                    std::optional<size_t> d;
                    if (const auto dd = lanes.defs.find(a); dd != lanes.defs.end()) d = dd->second;
                    const Bool x = lanes.carry_fwd(it->second, e, n, d);
                    c = lanes.or_(c, x);
                }
                // (round the query's loop from J: what the body's pass said is gone)
                if (ranges[k])
                    if (const auto v = body_value_at_j(p, *ranges[k], ph.reg))
                        if (const auto it = of.find(*v); it != of.end()) {
                            const Bool x = lanes.forget_walk(it->second, k, {});
                            c = lanes.or_(c, x);
                        }
                if (c == FALSE_) continue;
                // (the walk's own values: a body's are its code's, which is kept)
                for (size_t b = 0; b < p.blocks.size(); ++b) {
                    if (!w[b]) continue;
                    const Block& wb = p.blocks[b];
                    if (!phis(b))
                        for (const auto& q : wb.phis)
                            if (q.reg == ph.reg) out.emplace_back(q.value, c);
                    for (size_t i = 0; i < wb.insts.size(); ++i) {
                        if (inst(b, i)) continue;
                        const Value v = wb.insts[i].write(ph.reg);
                        if (v != ir::kNone) out.emplace_back(v, c);
                    }
                }
            }
        }
        return out;
    }

    // The lanes in which each value of the kept code derives from `seeds`,
    // followed forward until nothing changes: through phis (over each edge,
    // the lanes that take it), the data operands of ALU instructions
    // (data_sources), the old value of a vector register written under a
    // guard (in the lanes outside the guard, Lanes::written) and the walks
    // (through). Each condition errs toward "derived": it is the union of
    // what every way to the value gives.
    Of derive(Lanes& lanes, const std::unordered_set<Value>& seeds) const {
        Of of;
        for (Value v : seeds) of[v] = TRUE_;
        bool changed = true;
        // (past an overflow the conditions are wrong and the loop need not
        // end: the caller fails on it)
        while (changed && !lanes.b.overflowed()) {
            changed = false;
            for (size_t b : order) {
                const Block& block = p.blocks[b];
                if (phis(b))
                    for (const auto& ph : block.phis) {
                        const Bool c = lanes.phi(of, b, ph);
                        changed |= raise(lanes, of, ph.value, c);
                    }
                for (size_t i = 0; i < block.insts.size(); ++i) {
                    if (!inst(b, i)) continue;
                    const Inst& in = block.insts[i];
                    const auto data = data_sources(in);
                    const Bool nv = data ? lanes.sources(of, in, b, *data) : FALSE_;
                    for (const auto& [r, w] : in.writes) {
                        const Bool c = lanes.written(of, in, b, i, r, nv);
                        changed |= raise(lanes, of, w, c);
                    }
                }
            }
            for (const auto& [v, c] : through(lanes, of)) changed |= raise(lanes, of, v, c);
        }
        return of;
    }

    // Whether `inst` (block `b`, index `i`) reads as an operand a value `of`
    // gives (a load's old destination value is not its address; its address
    // register may be its destination), where some lane can run it so: in the
    // lanes `of` gives, or in any lane for an instruction that reads other
    // lanes' registers.
    bool reads(Lanes& lanes, const Of& of, size_t b, size_t i) const {
        const Inst& in = p.blocks[b].insts[i];
        const auto operands = operand_reads(p, in);
        Bool c = FALSE_;
        for (const auto& [r, x] : lanes.used(of, in, b, operands)) c = lanes.or_(c, x);
        return lanes.runs(b, i, c);
    }
};

using At = std::map<size_t, std::tuple<size_t, Listed, size_t, size_t>>;

// The uses of the node pointers' values (committed and candidate) and of the
// bases loaded through them (memory_check). What derives from them is
// followed by Kept::derive, each value with the lanes in which it does; a use
// counts only if some lane can run it with that condition holding.
void pointer_uses(const Program& p, const Kept& kept, Lanes& lanes, const At& at,
                  const std::vector<std::unordered_set<Value>>& committed,
                  const std::vector<std::unordered_set<Value>>& candidate, const std::unordered_set<Value>& bases) {
    // Values made from a pointer; those that are not the pointer itself (a
    // copy, or a join with values not made from one); compare results that
    // only choose. Each with its lanes.
    Of made_, inexact, chooser;
    for (const auto& s : committed)
        for (Value v : s) made_[v] = TRUE_;
    for (const auto& s : candidate)
        for (Value v : s) made_[v] = TRUE_;
    for (Value v : bases) made_[v] = TRUE_;
    for (Value v : bases) inexact[v] = TRUE_;
    auto compare = [](const Inst& inst) {
        return ir::starts(inst.name, "v_cmp") || ir::starts(inst.name, "s_cmp") || ir::starts(inst.name, "s_bitcmp");
    };
    auto select_condition = [](const Inst& inst, Reg r) {
        if (inst.name != "v_cndmask_b32") return false;
        const auto d = data_sources(inst);
        return d && !contains(*d, r);
    };
    auto union_ = [&](const std::vector<std::pair<Reg, Bool>>& all) {
        Bool u = FALSE_;
        for (const auto& [r, c] : all) u = lanes.or_(u, c);
        return u;
    };
    bool changed = true;
    while (changed && !lanes.b.overflowed()) {
        changed = false;
        for (size_t b : kept.order) {
            const Block& block = p.blocks[b];
            if (kept.phis(b))
                for (const auto& ph : block.phis) {
                    Bool c = lanes.phi(made_, b, ph);
                    changed |= raise(lanes, made_, ph.value, c);
                    c = lanes.phi(inexact, b, ph);
                    changed |= raise(lanes, inexact, ph.value, c);
                    // (a mask joined from a chooser's lanes chooses in them)
                    c = lanes.phi(chooser, b, ph);
                    changed |= raise(lanes, chooser, ph.value, c);
                }
            for (size_t i = 0; i < block.insts.size(); ++i) {
                if (!kept.inst(b, i)) continue;
                const Inst& inst = block.insts[i];
                const auto operands = reads_of(p, inst);
                const auto read = lanes.used(made_, inst, b, operands);
                std::vector<std::pair<Reg, Bool>> conditions;
                for (const auto& u : lanes.used(chooser, inst, b, operands))
                    if (select_condition(inst, u.first)) conditions.push_back(u);
                const Bool chosen = union_(conditions);
                Bool new_made = FALSE_, new_inexact = FALSE_;
                bool all_status = true, any_other = false, data_read = false;
                for (const auto& [r, c] : read) {
                    const bool st = status_test(inst, r);
                    all_status &= st;
                    any_other |= !st;
                }
                if (const auto d = data_sources(inst))
                    for (const auto& [r, c] : read) data_read |= contains(*d, r);
                if (!read.empty() && compare(inst) && !all_status) {
                    // (a compare's lane bit, where it runs)
                    Bool c = union_(read);
                    if (lanes.guards[b][i]) c = lanes.and_(*lanes.guards[b][i], c);
                    for (const auto& w : inst.writes) changed |= raise(lanes, chooser, w.second, c);
                } else if ((any_other && data_read) || chosen != FALSE_) {
                    // (a copy of the pointer itself is the pointer)
                    const bool copy = inst.name == "v_mov_b32" && is_valu(inst) && !inst.fields.has_sdwa &&
                                      !has_dpp(inst.fields);
                    const Bool all = union_(read);
                    new_made = lanes.or_(all, chosen);
                    Bool not_itself;
                    if (copy) {
                        const auto from = lanes.used(inexact, inst, b, operands);
                        not_itself = union_(from);
                    } else {
                        not_itself = all;
                    }
                    new_inexact = lanes.or_(not_itself, chosen);
                }
                // (a guarded write keeps the old value in the other lanes, made or not)
                for (const auto& [r, w] : inst.writes) {
                    Bool c = lanes.written(made_, inst, b, i, r, new_made);
                    changed |= raise(lanes, made_, w, c);
                    c = lanes.written(inexact, inst, b, i, r, new_inexact);
                    changed |= raise(lanes, inexact, w, c);
                }
            }
        }
        for (const auto& [v, c] : kept.through(lanes, made_)) changed |= raise(lanes, made_, v, c);
        for (const auto& [v, c] : kept.through(lanes, inexact)) changed |= raise(lanes, inexact, v, c);
        for (const auto& [v, c] : kept.through(lanes, chooser)) changed |= raise(lanes, chooser, v, c);
    }
    if (lanes.b.overflowed()) fail(TOO_LARGE);
    for (const auto& [b, i] : kept.insts()) {
        const Inst& inst = p.blocks[b].insts[i];
        const auto operands = reads_of(p, inst);
        const size_t o = inst.machine.offset;
        for (const auto& [r, c] : lanes.used(chooser, inst, b, operands))
            if (!select_condition(inst, r) && lanes.runs(b, i, c))
                fail("a compare of a node pointer's value chooses other than between values: " + reg_name(r) + " at " +
                     hex(o) + " (" + std::string(inst.name) + ")");
        for (const auto& [r, c] : lanes.used(made_, inst, b, operands)) {
            if (!lanes.runs(b, i, c)) continue;
            bool ok;
            if (status_test(inst, r)) {
                const auto u = lanes.used(inexact, inst, b, {r});
                const Bool c2 = u.empty() ? FALSE_ : u.front().second;
                ok = !lanes.runs(b, i, c2);
            } else {
                const auto d = data_sources(inst);
                const auto listed_at = at.find(o);
                ok = compare(inst) || (d && contains(*d, r)) ||
                     (listed_at != at.end() && !(std::get<1>(listed_at->second) == Listed{Listed::Root, Field::InstanceId}));
            }
            if (!ok)
                fail("a node pointer's value is used other than by the status test or as a listed load's address: " +
                     reg_name(r) + " at " + hex(o) + " (" + std::string(inst.name) + ")");
        }
    }
}

// memory_check's last item: no use of a field load keeps bits the query does
// not give.
//
// The loaded value is followed as it is, with the lanes in which each value
// holds it (the load's own value where the load runs): into phis and, in the
// lanes outside its guard, through a vector write under a guard (the old value
// kept), and through the walks (Kept::through); not through any instruction
// that computes from it, each of which is a use. A use counts where some lane
// can run it with the value there.
void unknown_bits(const Program& p, const Kept& kept, Lanes& lanes, const At& at) {
    // (`at` is ordered by offset)
    const auto insts = kept.insts();
    for (const auto& [o, entry] : at) {
        const auto& [site_k, what, b, i] = entry;
        const auto field = what.field();
        if (!field) continue;
        const uint32_t unknown_ = unknown(*field);
        if (unknown_ == 0) continue;
        // (the load's own value holds the field where it runs; elsewhere its old value)
        Of holds;
        bool changed = true;
        while (changed && !lanes.b.overflowed()) {
            changed = false;
            for (size_t blk : kept.order) {
                const Block& block = p.blocks[blk];
                if (kept.phis(blk))
                    for (const auto& ph : block.phis) {
                        const Bool c = lanes.phi(holds, blk, ph);
                        changed |= raise(lanes, holds, ph.value, c);
                    }
                for (size_t k = 0; k < block.insts.size(); ++k) {
                    if (!kept.inst(blk, k)) continue;
                    const Inst& inst = block.insts[k];
                    const Bool nv = (blk == b && k == i) ? TRUE_ : FALSE_;
                    for (const auto& [r, w] : inst.writes) {
                        const Bool c = lanes.written(holds, inst, blk, k, r, nv);
                        changed |= raise(lanes, holds, w, c);
                    }
                }
            }
            for (const auto& [v, c] : kept.through(lanes, holds)) changed |= raise(lanes, holds, v, c);
        }
        if (lanes.b.overflowed()) fail(TOO_LARGE);
        for (const auto& [blk, k] : insts) {
            const Inst& inst = p.blocks[blk].insts[k];
            const auto operands = reads_of(p, inst);
            std::vector<Reg> read;
            for (const auto& [r, c] : lanes.used(holds, inst, blk, operands))
                if (lanes.runs(blk, k, c)) read.push_back(r);
            for (Reg r : read) {
                if (!is_valu(inst))
                    fail("the field load at " + hex(o) + " (" + field_name(*field) + ") is read at " +
                         hex(inst.machine.offset) + " other than by an ALU instruction");
                const auto& valu = inst.fields;
                const auto src = ir::ops(valu);
                auto self = [&](const Operand& op) {
                    const auto regs = regs_of(op);
                    return !regs.empty() && regs.front() == r;
                };
                const bool plain = valu.abs == 0 && valu.neg == 0 && valu.opsel == 0 && !valu.has_sdwa && !has_dpp(valu);
                auto kn = [&](size_t n) -> std::optional<uint32_t> {
                    if (n >= src.size()) return std::nullopt;
                    return constant(src[n]);
                };
                const std::string_view name = inst.name;
                bool drops = false;
                if (plain) {
                    if (name == "v_and_b32" && src.size() == 2 && self(src[0])) {
                        const auto c = constant(src[1]);
                        drops = c && (*c & unknown_) == 0;
                    } else if (name == "v_and_b32" && src.size() == 2 && self(src[1])) {
                        const auto c = constant(src[0]);
                        drops = c && (*c & unknown_) == 0;
                    } else if (name == "v_lshrrev_b32" && src.size() == 2 && self(src[1])) {
                        const auto s = kn(0);
                        drops = s && *s < 32 && (unknown_ >> *s) == 0;
                    } else if (name == "v_bfe_u32" && src.size() == 3 && self(src[0])) {
                        const auto off = kn(1), width = kn(2);
                        drops = off && width && *off < 32 && *width < 32 &&
                                ((unknown_ >> *off) & ((1u << *width) - 1)) == 0;
                    }
                }
                if (!drops)
                    fail("the field load at " + hex(o) + " (" + field_name(*field) + "): its use at " +
                         hex(inst.machine.offset) + " (" + std::string(name) + ") may keep bits the query does not give");
            }
        }
    }
}

// The checks of the structure's memory:
// - each site's walk starts from its listed view: in the 64-bit form the node
//   test's node address, in the 32-bit form its descriptor's base, derives
//   from the view load's words;
// - every memory access in the code kept (outside the walks, and the bodies)
//   whose address derives from a structure view, a node pointer a walk
//   leaves, a candidate's node pointer or a loaded base is a listed load: a
//   root load, a global_load_dword or s_load_dword outside the walks whose
//   address comes from its own site's view; a committed field load, a
//   global_load_dword outside the walks whose address comes from the
//   committed pointers of its site or pair; a candidate field load, a
//   global_load_dword in its site's body whose address comes from the
//   candidate's pointers;
// - a node pointer's value is read only by the committed-status test (the
//   pointer itself, not a value made from it), by address arithmetic, and by
//   compares whose results only choose between values (the condition of a
//   select): what derives from it ends in listed loads' addresses;
// - a field load whose value has bits the query does not give (unknown) is
//   used only by an AND with a constant, a right shift by a constant or a
//   bit-field extract of constants that drops them.
//
// Derives: through phis and the data operands of ALU instructions (a
// compare's result and a select's condition carry nothing), and a walk, taken
// as its query, passes on what enters E in a register it does not give as an
// output.
void memory_check(const Entry& entry, const Program& p, Lanes& lanes, const std::vector<std::vector<bool>>& walks,
                  const std::vector<std::optional<Range>>& ranges) {
    const auto& sites = entry.sites;
    auto inside = [&](size_t b) {
        for (const auto& w : walks)
            if (w[b]) return true;
        return false;
    };
    const auto order = ir::reverse_postorder(p.blocks);
    const Kept kept{p, sites, walks, ranges, order};
    // The view each walk starts from.
    std::vector<std::unordered_set<Value>> views;
    for (const Site& site : sites) {
        const auto words = view_words(p, site.view);
        auto from = words;
        for (;;) {
            bool any = false;
            for (size_t b : order) any |= follow(p.blocks[b], from);
            if (!any) break;
        }
        const auto test_at = inst_at(p, site.test);
        if (!test_at) throw ir::Panic{"checked in check_site"};
        const Inst& test = *test_at->second;
        bool feeds = false;
        if (is_form(test, VICIOUS_GFX10_F_IMAGE) && !site.bottom) {
            size_t taken = 0;
            for (const auto& o : ir::ops(test.fields)) {
                for (Reg r : regs_of(o)) {
                    if (taken == 2) break;
                    ++taken;
                    const Value v = test.read(r);
                    feeds |= v != ir::kNone && from.contains(v);
                }
                if (taken == 2) break;
            }
        } else if (is_form(test, VICIOUS_GFX10_F_IMAGE)) {
            const auto regs = regs_of(test.fields.rsrc);
            if (!regs.empty()) {
                const Value v = test.read(regs.front());
                feeds = v != ir::kNone && from.contains(v);
            }
        }
        if (!feeds)
            fail("the node test at " + hex(site.test) + " does not take its nodes from the view loaded at " + hex(site.view));
        views.push_back(words);
    }
    // The listed loads, each where and what it must be.
    At at;
    for (const auto& [o, k, what] : listed_loads(sites)) {
        const auto bi = unique_inst(p, o);
        if (!bi) fail("no single instruction at the listed load " + hex(o));
        const auto [b, i] = *bi;
        const Inst& load = p.blocks[b].insts[i];
        bool ok;
        switch (what.kind) {
        case Listed::Root: ok = !inside(b) && (load.name == "global_load_dword" || load.name == "s_load_dword"); break;
        case Listed::Committed: ok = !inside(b) && load.name == "global_load_dword"; break;
        default: ok = ranges[k] && ranges[k]->contains(b, i) && load.name == "global_load_dword"; break;
        }
        if (!ok) {
            switch (what.kind) {
            case Listed::Root:
                fail("the root load at " + hex(o) + " is not a global_load_dword or s_load_dword outside the walk");
            case Listed::Committed: fail("the field load at " + hex(o) + " is not a global_load_dword outside the walks");
            default: fail("the candidate's field load at " + hex(o) + " is not a global_load_dword in its body");
            }
        }
        if (what.kind != Listed::Root && !(load.writes.size() == 1 && ir::is_v(load.writes[0].first)))
            fail("the field load at " + hex(o) + " writes other than one VGPR");
        if (!at.emplace(o, std::tuple{k, what, b, i}).second) fail("the load at " + hex(o) + " is listed twice");
    }
    auto loaded = [&](const std::function<bool(size_t, Listed)>& pick) {
        std::unordered_set<Value> out;
        for (const auto& [o, e] : at) {
            const auto& [k, what, b, i] = e;
            if (pick(k, what)) out.insert(p.blocks[b].insts[i].writes[0].second);
        }
        return out;
    };
    // The node pointers: those the walk's part outside the body leaves in the
    // committed outputs, and in the candidate registers.
    auto pointer_regs = [](const std::vector<std::pair<uint8_t, Meaning>>& list) {
        std::vector<uint8_t> out;
        for (const auto& o : list)
            if (pointer(o.second)) out.push_back(o.first);
        return out;
    };
    std::vector<std::unordered_set<Value>> committed, candidate;
    for (size_t k = 0; k < sites.size(); ++k) {
        const Range* r = ranges[k] ? &*ranges[k] : nullptr;
        committed.push_back(walk_values(p, walks[k], r, pointer_regs(sites[k].outputs)));
        const std::vector<uint8_t> regs = sites[k].body ? pointer_regs(sites[k].body->candidates) : std::vector<uint8_t>{};
        candidate.push_back(walk_values(p, walks[k], r, regs));
    }
    const auto bases = loaded([](size_t, Listed what) { return what.field() == std::optional<Field>{Field::Base}; });
    // Every access through an address from the structures is listed: every one
    // some lane can run with its address so derived.
    std::unordered_set<Value> seeds;
    for (const auto& s : views) seeds.insert(s.begin(), s.end());
    for (const auto& s : committed) seeds.insert(s.begin(), s.end());
    for (const auto& s : candidate) seeds.insert(s.begin(), s.end());
    seeds.insert(bases.begin(), bases.end());
    const Of tainted = kept.derive(lanes, seeds);
    if (lanes.b.overflowed()) fail(TOO_LARGE);
    for (const auto& [b, i] : kept.insts()) {
        const Inst& inst = p.blocks[b].insts[i];
        if (!kept.reads(lanes, tainted, b, i)) continue;
        const uint8_t form = inst.fields.form;
        const bool memory = form == VICIOUS_GFX10_F_SMEM || form == VICIOUS_GFX10_F_FLAT ||
                            form == VICIOUS_GFX10_F_BUFFER || form == VICIOUS_GFX10_F_IMAGE || form == VICIOUS_GFX10_F_DS;
        if (memory && !at.contains(inst.machine.offset))
            fail("an unlisted access at " + hex(inst.machine.offset) + " (" + std::string(inst.name) +
                 ") through an address from a structure view or a node pointer");
        if (form == VICIOUS_GFX10_F_EXP) fail("an export at " + hex(inst.machine.offset) + " of a structure address");
    }
    // Each listed load's address from its own site: a root from its view
    // (followed outside the walks), a field from its site's (or pair's)
    // pointers and the bases loaded through them.
    auto group = [&](size_t k) {
        std::vector<size_t> g{k};
        if (sites[k].pair) g.push_back(*sites[k].pair);
        return g;
    };
    for (const auto& [o, e] : at) {
        const auto& [k, what, b, i] = e;
        std::unordered_set<Value> from;
        const char* whose;
        if (what.kind == Listed::Root) {
            from = views[k];
            whose = "view";
        } else if (what.kind == Listed::Committed) {
            const auto g = group(k);
            for (size_t s : g) from.insert(committed[s].begin(), committed[s].end());
            const auto more = loaded([&](size_t s, Listed w) {
                return std::find(g.begin(), g.end(), s) != g.end() && w == Listed{Listed::Committed, Field::Base};
            });
            from.insert(more.begin(), more.end());
            whose = "committed pointers";
        } else {
            from = candidate[k];
            const auto more = loaded([&](size_t s, Listed w) { return s == k && w == Listed{Listed::Candidate, Field::Base}; });
            from.insert(more.begin(), more.end());
            whose = "candidate's pointers";
        }
        bool derived;
        if (what.kind == Listed::Root) {
            for (;;) {
                bool any = false;
                for (size_t blk : order)
                    if (!inside(blk)) any |= follow(p.blocks[blk], from);
                if (!any) break;
            }
            derived = reads_any(p, p.blocks[b].insts[i], from);
        } else {
            const Of d = kept.derive(lanes, from);
            derived = kept.reads(lanes, d, b, i);
        }
        if (!derived) {
            if (what.kind == Listed::Root) fail("the root load at " + hex(o) + " does not take its address from its site's view");
            fail("the load at " + hex(o) + " does not take its address from its site's " + whose);
        }
    }
    pointer_uses(p, kept, lanes, at, committed, candidate, bases);
    unknown_bits(p, kept, lanes, at);
}

// The checks made on the lane conditions of `lanes`: check 4, the reads of the
// node pointers a walk leaves, and memory_check.
void lane_checks(const Entry& entry, const Program& p, Lanes& lanes, const std::vector<std::vector<bool>>& walks,
                 const std::vector<End>& ends, const std::vector<std::optional<Range>>& ranges) {
    // 4. What a walk defines (in a site with a body: its part outside the
    // body) and a lane may read after its X, with every walk a query: only
    // its listed outputs; and what such a walk defines and its body reads:
    // only the candidate registers. EXEC at X is the query's (checked above).
    // The code kept outside the walks runs on the substituted program, where
    // the walks' conditions no longer exist: its guards must not name them
    // (Lanes::set_walks takes them out of its reach).
    for (size_t b = 0; b < p.blocks.size(); ++b) {
        if (lanes.walk_of[b] || lanes.index[b] == SIZE_MAX) continue;
        for (size_t i = 0; i < p.blocks[b].insts.size(); ++i)
            if (const auto g = lanes.guards[b][i]; g && lanes.forget_walks(*g) != *g)
                fail("the code at " + hex(p.blocks[b].insts[i].machine.offset) +
                     " outside the walks runs under a condition a walk makes");
    }
    const Skip none = [](const Inst&, Reg) { return false; };
    const auto [live, at_c] = lane_live_in(p, lanes, ends, none);
    for (size_t k = 0; k < walks.size(); ++k) {
        const End& end = ends[k];
        const Range* body = end.body ? &*end.body : nullptr;
        const auto defined = walk_defs(p, walks[k], body, end.vcc_kept);
        const Bool x = x_reach(lanes, k, end.x);
        for (const auto& [r, reads] : live[end.x])
            if (r != EXEC_REG && defined.contains(r) && !end.site->output(r) && may_read(lanes, x, reads))
                fail("site " + std::to_string(k) + " (E " + hex(end.site->entry) + "): live out: " + reg_name(r) +
                     ", which the walk defines, may be read after X and is not listed");
        if (body) {
            for (const auto& [r, reads] : at_c[k]) {
                bool in_body = false;
                for (const auto& [b, c] : reads) in_body |= b == ANYWHERE || body->blocks[b];
                if (r != EXEC_REG && defined.contains(r) && !end.site->candidate(r) && in_body)
                    fail("site " + std::to_string(k) + " (E " + hex(end.site->entry) + "): live into the body: " +
                         reg_name(r) + ", which the walk defines, is read in the body and is not a candidate register");
            }
        }
    }
    // A node pointer a walk leaves is read after X only by the
    // committed-status test and, in a program that lists field loads, by
    // address arithmetic (memory_check follows where that goes).
    bool fields = false;
    for (const Site& s : entry.sites) fields |= !s.loads.empty() || s.body.has_value();
    std::unordered_set<Reg> pointers;
    for (const Site& s : entry.sites)
        for (const auto& o : s.outputs)
            if (pointer(o.second)) pointers.insert(ir::V(o.first));
    const Skip skip = [&](const Inst& inst, Reg r) {
        if (!pointers.contains(r)) return false;
        if (status_test(inst, r)) return true;
        if (!fields) return false;
        const auto d = data_sources(inst);
        return d && contains(*d, r);
    };
    const auto other = lane_live_in(p, lanes, ends, skip).first;
    for (size_t k = 0; k < ends.size(); ++k) {
        const End& end = ends[k];
        const Site& site = *end.site;
        size_t hits = 0, ts = 0;
        for (const auto& o : site.outputs) {
            hits += o.second == Meaning::Hit;
            ts += o.second == Meaning::CommittedTOrEntry;
        }
        if (hits != 1) fail("site " + std::to_string(k) + " (E " + hex(site.entry) + "): not exactly one hit output");
        if (ts > 1) fail("site " + std::to_string(k) + " (E " + hex(site.entry) + "): more than one committed-t output");
        const Bool x = x_reach(lanes, k, end.x);
        for (const auto& [reg, meaning] : site.outputs) {
            if (!pointer(meaning)) continue;
            const auto it = other[end.x].find(ir::V(reg));
            if (it != other[end.x].end() && may_read(lanes, x, it->second)) {
                const char* what = meaning == Meaning::Hit ? "hit" : "instance";
                fail("site " + std::to_string(k) + " (E " + hex(site.entry) + "): " + what + " output " +
                     reg_name(ir::V(reg)) + " may be read after X other than by the committed-status test");
            }
        }
    }
    try {
        memory_check(entry, p, lanes, walks, ranges);
    } catch (const Failed& f) {
        fail("structure memory: " + f.why);
    }
}

Plan check_all(const Entry& entry, const native::NativeProgram& native, const Program& p) {
    if (p.wave64) fail("a wave64 program (the sites are read for wave32)");
    const uint32_t first = first_ordinal(entry.hash);
    // Spare VGPRs: above every register the program names.
    const auto top = highest_vgpr(p);
    uint16_t spare = std::max<uint16_t>(p.vgprs, top ? uint16_t(*top + 1) : uint16_t(0));
    Structured st;
    ir::Error serr;
    if (!structured(p, st, serr)) fail("structurisation: " + error_text(serr));
    // The resources as the program translates with its walks (its per-lane
    // loops proven there are lowered as one pass). Untracked, none is taken
    // as proven.
    std::optional<resource::Resources> res;
    {
        const resource::Lanes l = lanes_of(st);
        resource::Resources r;
        ir::Error e;
        if (resource::track(p, native.layout, native.stage, &l, r, e)) res = std::move(r);
    }
    std::vector<Planned> sites;
    std::vector<std::vector<bool>> walks;
    std::vector<std::optional<Range>> ranges;
    for (size_t k = 0; k < entry.sites.size(); ++k) {
        const Site& site = entry.sites[k];
        auto at = [&](const std::string& why) {
            return "site " + std::to_string(k) + " (E " + hex(site.entry) + "): " + why;
        };
        std::vector<bool> w;
        std::optional<Range> range;
        std::optional<uint8_t> vcc;
        try {
            w = check_site(site, p);
            meanings_check(site);
        } catch (const Failed& f) {
            fail(at(f.why));
        }
        if (site.pair) {
            const size_t m = *site.pair;
            if (m == k || m >= entry.sites.size() || entry.sites[m].pair != std::optional<size_t>{k})
                fail(at("pair: the other site does not name this one"));
        }
        try {
            if (site.body) range = check_body(site, *site.body, p, w);
            if (range) vcc = vcc_keeper(p, w, *range);
        } catch (const Failed& f) {
            fail(at(f.why));
        }
        walks.push_back(w);
        ranges.push_back(range);
        if (site.body && spare + uint16_t(SPARES) > 256) fail("no spare VGPR for the queries");
        uint8_t fields;
        if (site.pair && *site.pair < k)
            fields = sites[*site.pair].fields;
        else
            fields = uint8_t(uint8_t(spare) + COMMITTED_FIELDS);
        const size_t e = block_at(p, site.entry).value_or(0), x = block_at(p, site.exit).value_or(0);
        sites.push_back(Planned{first + uint32_t(k), &site, uint8_t(spare), fields, e, x, range, vcc});
        spare = uint16_t(spare + SPARES);
    }
    // Two sites must not share blocks.
    for (size_t a = 0; a < walks.size(); ++a)
        for (size_t b = a + 1; b < walks.size(); ++b)
            for (size_t i = 0; i < walks[a].size() && i < walks[b].size(); ++i)
                if (walks[a][i] && walks[b][i])
                    fail("sites " + std::to_string(a) + " and " + std::to_string(b) + ": the walks overlap");
    std::vector<End> ends;
    for (size_t k = 0; k < entry.sites.size(); ++k) {
        const Site& site = entry.sites[k];
        ends.push_back(End{block_at(p, site.entry).value_or(0), block_at(p, site.exit).value_or(0), &site, ranges[k],
                           sites[k].vcc.has_value()});
    }
    // EXEC at X as the query leaves it.
    for (size_t k = 0; k < walks.size(); ++k)
        if (!exec_kept(p, walks[k], ends[k].e, ends[k].x))
            fail("site " + std::to_string(k) + " (E " + hex(ends[k].site->entry) +
                 "): EXEC at X: X does not set it and the walk may leave it other than at E");
    if (program_views(entry.sites).size() > RTAS_VIEWS)
        fail("more structure views than the " + std::to_string(RTAS_VIEWS) + " structure slots");
    Lanes lanes(p, st, res ? &*res : nullptr);
    lanes.set_walks(walks);
    std::optional<std::string> checked;
    try {
        lane_checks(entry, p, lanes, walks, ends, ranges);
    } catch (const Failed& f) {
        checked = f.why;
    }
    // (a condition built after the table of nodes filled up is wrong, and may
    // have let a check pass or fail)
    if (lanes.b.overflowed()) fail(TOO_LARGE);
    if (checked) fail(*checked);
    return Plan{std::move(sites)};
}

// The substitution ---------------------------------------------------------------------------

// What a listed load becomes.
struct Source {
    enum Kind : uint8_t { Const, Reg } kind = Const;
    uint8_t n = 0;
};

// The listed load at `offset` (in every block holding it) replaced by a copy
// of `from` into its destination: v_mov_b32 or s_mov_b32. Nullptr when done,
// else what failed.
const char* replace_load(std::vector<Block>& blocks, size_t offset, Source from, bool wave64, uint16_t vgprs) {
    bool found = false;
    for (Block& block : blocks) {
        for (Inst& inst : block.insts) {
            if (inst.machine.offset != offset) continue;
            found = true;
            uint32_t src;
            if (from.kind == Source::Const && from.n <= 64)
                // (inline constants 0 to 64 are codes 128 to 192)
                src = 128 + uint32_t(from.n);
            else if (from.kind == Source::Reg)
                src = 256 + uint32_t(from.n);
            else
                return "listed load replacement";
            gfx10::Instruction machine;
            machine.offset = offset;
            const std::optional<Reg> dst = inst.writes.empty() ? std::nullopt : std::optional<Reg>{inst.writes.front().first};
            if (dst && ir::is_v(*dst)) {
                // v_mov_b32 v<dst>, src
                machine.encoding = gfx10::Encoding::Vop1;
                machine.opcode = 1;
                machine.words = {0x7E00'0000u | uint32_t(ir::number(*dst)) << 17 | 1u << 9 | src};
            } else if (dst && ir::is_s(*dst) && from.kind == Source::Const && ir::number(*dst) < 106) {
                // s_mov_b32 s<dst>, constant
                machine.encoding = gfx10::Encoding::Sop1;
                machine.opcode = 3;
                machine.words = {0xBE80'0000u | uint32_t(ir::number(*dst)) << 16 | 3u << 8 | src};
            } else {
                return "listed load destination";
            }
            Inst made_inst;
            ir::Error e;
            if (ir::inst_of(std::move(machine), wave64, vgprs, made_inst, e) != 0) return "listed load replacement";
            inst = std::move(made_inst);
        }
    }
    return found ? nullptr : "listed load";
}

// An instruction we encode, checked to decode as `name`.
const char* encoded(std::vector<uint32_t> words, gfx10::Encoding encoding, uint16_t opcode, std::string_view name,
                    size_t offset, bool wave64, uint16_t vgprs, Inst& out) {
    gfx10::Instruction machine;
    machine.offset = offset;
    machine.encoding = encoding;
    machine.opcode = opcode;
    machine.words = std::move(words);
    ir::Error e;
    if (ir::inst_of(std::move(machine), wave64, vgprs, out, e) != 0) return "an instruction the substitution encodes";
    if (out.name != name) return "an instruction the substitution encodes decodes otherwise";
    return nullptr;
}

Block make_block(size_t offset, std::vector<Inst> insts, ir::Exit exit) {
    Block b;
    b.offset = offset;
    b.insts = std::move(insts);
    b.exit = exit;
    return b;
}

// The substitution of a site with a candidate body: E traces the ray and goes
// to the loop head P; P steps the query and, where it has a candidate, goes to
// P' (the candidate's registers) and the body from C; the body goes from J to
// the commit and back to P; where the query is done, P goes to X' (the
// committed hit's registers) and X. The listed field loads become copies of
// the field registers.
const char* body_loop(const Planned& planned, const Range& range, std::vector<Block>& blocks, bool wave64, uint16_t vgprs) {
    const Site& site = *planned.site;
    if (!site.body) return "body";
    const Body& body = *site.body;
    const size_t e = planned.e, x = planned.x;
    const Synthetic s = planned.synthetic(Kind::Candidate);
    for (const auto& [o, field] : site.loads) {
        const auto k = slot(field);
        const Source from = k ? Source{Source::Reg, uint8_t(planned.fields + *k)} : Source{Source::Const, 0};
        if (const char* why = replace_load(blocks, o, from, wave64, vgprs)) return why;
    }
    for (const auto& [o, field] : body.loads) {
        const auto k = slot(field);
        const Source from = k ? Source{Source::Reg, uint8_t(s.spare + CANDIDATE_FIELDS + *k)} : Source{Source::Const, 0};
        if (const char* why = replace_load(blocks, o, from, wave64, vgprs)) return why;
    }
    const size_t n = blocks.size();
    const size_t head = n, cand = n + 1, commit = n + 2, out = n + 3;
    // The body from C to J.
    const auto c = range.c, j = range.j;
    size_t into;
    if (c.second == 0) {
        into = c.first;
    } else {
        const size_t end = c.first == j.first ? j.second : blocks[c.first].insts.size();
        std::vector<Inst> tail(blocks[c.first].insts.begin() + ptrdiff_t(c.second), blocks[c.first].insts.begin() + ptrdiff_t(end));
        const ir::Exit exit = c.first == j.first ? ir::Exit::jump(commit) : blocks[c.first].exit;
        blocks.push_back(make_block(body.c, std::move(tail), exit));
        into = n + 4;
    }
    if (c.second == 0 || c.first != j.first) {
        blocks[j.first].insts.resize(std::min(blocks[j.first].insts.size(), j.second));
        blocks[j.first].exit = ir::Exit::jump(commit);
    }
    // E, P, P', the commit and X'; where the walk never writes VCC, K keeps it
    // from E to X' (s_mov_b32 / s_mov_b64 s<K>, vcc at E, and back at X').
    const uint32_t op = wave64 ? 4 : 3;
    const std::string_view name = wave64 ? "s_mov_b64" : "s_mov_b32";
    const uint32_t vcc = ir::kVcc;
    auto mov = [&](uint32_t dst, uint32_t src, size_t offset, Inst& made_inst) {
        return encoded({0xBE80'0000u | dst << 16 | op << 8 | src}, gfx10::Encoding::Sop1, uint16_t(op), name, offset,
                       wave64, vgprs, made_inst);
    };
    std::vector<Inst> save, restore;
    if (planned.vcc) {
        Inst a, z;
        if (const char* why = mov(uint32_t(*planned.vcc), vcc, site.entry, a)) return why;
        if (const char* why = mov(vcc, uint32_t(*planned.vcc), site.exit, z)) return why;
        save.push_back(std::move(a));
        restore.push_back(std::move(z));
    }
    blocks[e].insts = {planned.synthetic(Kind::Trace).inst(site.entry, wave64)};
    for (auto& i : save) blocks[e].insts.push_back(std::move(i));
    blocks[e].exit = ir::Exit::jump(head);
    const uint32_t flag = uint32_t(planned.synthetic(Kind::Proceed).spare + PROCEED);
    // v_cmp_ne_u32_e32 vcc, 0, v<flag>; s_cbranch_vccz (to X')
    Inst test, branch;
    if (const char* why = encoded({0x7C00'0000u | 0xC5u << 17 | flag << 9 | 128u}, gfx10::Encoding::Vopc, 0xC5,
                                  "v_cmp_ne_u32", site.entry, wave64, vgprs, test))
        return why;
    if (const char* why = encoded({0xBF80'0000u | 6u << 16}, gfx10::Encoding::Sopp, 6, "s_cbranch_vccz", site.entry,
                                  wave64, vgprs, branch))
        return why;
    Inst proceed = planned.synthetic(Kind::Proceed).inst(site.entry, wave64);
    std::vector<Inst> committed{planned.synthetic(Kind::Committed).inst(site.exit, wave64)};
    for (auto& i : restore) committed.push_back(std::move(i));
    std::vector<Block> added;
    added.push_back(make_block(site.entry, {std::move(proceed), std::move(test), std::move(branch)}, ir::Exit::branch(out, cand)));
    added.push_back(make_block(body.c, {s.inst(body.c, wave64)}, ir::Exit::jump(into)));
    added.push_back(make_block(body.j, {planned.synthetic(Kind::Commit).inst(body.j, wave64)}, ir::Exit::jump(head)));
    added.push_back(make_block(site.exit, std::move(committed), ir::Exit::jump(x)));
    // (C's tail, if C was inside its block, after them)
    std::vector<Block> tail(std::make_move_iterator(blocks.begin() + ptrdiff_t(n)), std::make_move_iterator(blocks.end()));
    blocks.resize(n);
    for (auto& b : added) blocks.push_back(std::move(b));
    for (auto& b : tail) blocks.push_back(std::move(b));
    return nullptr;
}

// The spare registers of a site 0 at the program's start.
void init(const Planned& planned, std::vector<Block>& blocks, bool wave64) {
    const Synthetic i = planned.synthetic(Kind::Init);
    const size_t start = blocks[0].offset;
    blocks[0].insts.insert(blocks[0].insts.begin(), i.inst(start, wave64));
}

// Removes the blocks no longer reached from the entry, keeping the others in
// order.
void drop_unreachable(std::vector<Block>& blocks) {
    std::vector<bool> seen(blocks.size(), false);
    std::vector<size_t> work{0};
    seen[0] = true;
    while (!work.empty()) {
        const size_t b = work.back();
        work.pop_back();
        for (size_t s : blocks[b].exit.successors())
            if (!seen[s]) {
                seen[s] = true;
                work.push_back(s);
            }
    }
    std::vector<size_t> renum(blocks.size(), SIZE_MAX);
    size_t n = 0;
    for (size_t b = 0; b < seen.size(); ++b)
        if (seen[b]) renum[b] = n++;
    std::vector<Block> old = std::move(blocks);
    blocks.clear();
    for (size_t b = 0; b < old.size(); ++b) {
        if (!seen[b]) continue;
        Block block = std::move(old[b]);
        if (block.exit.kind == ir::ExitKind::Jump)
            block.exit = ir::Exit::jump(renum[block.exit.a]);
        else if (block.exit.kind == ir::ExitKind::Branch)
            block.exit = ir::Exit::branch(renum[block.exit.a], renum[block.exit.b]);
        blocks.push_back(std::move(block));
    }
}

// apply on the blocks without phis (registers named, values renamed
// afterwards). Nullptr when done, else what failed.
const char* edit(const Plan& plan, std::vector<Block>& blocks, bool wave64, uint16_t vgprs) {
    auto find = [&](size_t offset) -> std::optional<size_t> {
        for (size_t b = 0; b < blocks.size(); ++b)
            if (blocks[b].offset == offset) return b;
        return std::nullopt;
    };
    for (const Planned& planned : plan.sites) {
        const Site& site = *planned.site;
        const auto e = find(site.entry);
        if (!e) return "E";
        const auto x = find(site.exit);
        if (!x) return "X";
        if (planned.body) {
            for (size_t r : site.roots)
                if (const char* why = replace_load(blocks, r, Source{Source::Const, 1}, wave64, vgprs)) return why;
            if (const char* why = body_loop(planned, *planned.body, blocks, wave64, vgprs)) return why;
            init(planned, blocks, wave64);
        } else {
            const Synthetic q = planned.synthetic(Kind::Query);
            blocks[*e].insts.clear();
            blocks[*e].insts.push_back(q.inst(site.entry, wave64));
            blocks[*e].exit = ir::Exit::jump(*x);
            for (size_t r : site.roots)
                if (const char* why = replace_load(blocks, r, Source{Source::Const, 1}, wave64, vgprs)) return why;
        }
    }
    drop_unreachable(blocks);
    return nullptr;
}

// Whether every per-lane resource loop whose compare resource tracking proves
// on `p`, as plan took it, is proven on `q`, `p` with its sites substituted,
// which is the program the lowering emits. Copies of a block share their
// instructions' offsets and need not be proven alike, so every instruction of
// `q` at the offset of a compare proven on `p` must be proven on `q`.
bool loops_kept(const native::NativeProgram& native, const Program& p, const Program& q) {
    auto proven = [&](const Program& prog) -> std::optional<std::set<std::pair<size_t, size_t>>> {
        Structured st;
        ir::Error e;
        if (!structured(prog, st, e)) return std::nullopt;
        const resource::Lanes l = lanes_of(st);
        resource::Resources res;
        if (!resource::track(prog, native.layout, native.stage, &l, res, e)) return std::nullopt;
        return std::set<std::pair<size_t, size_t>>(res.waterfall.compares.begin(), res.waterfall.compares.end());
    };
    const auto before = proven(p);
    if (!before) return true;
    std::set<size_t> offsets;
    for (const auto& [b, i] : *before) offsets.insert(p.blocks[b].insts[i].machine.offset);
    const auto after = proven(q);
    if (!after) return offsets.empty();
    for (size_t b = 0; b < q.blocks.size(); ++b)
        for (size_t i = 0; i < q.blocks[b].insts.size(); ++i)
            if (offsets.contains(q.blocks[b].insts[i].machine.offset) && !after->contains({b, i})) return false;
    return true;
}

}  // namespace

std::optional<Planning> plan(uint64_t hash, const native::NativeProgram& native, const Program& p) {
    const Entry* entry = find_entry(hash);
    if (!entry) return std::nullopt;
    try {
        return Planning{check_all(*entry, native, p)};
    } catch (const Failed& f) {
        return Planning{f.why};
    }
}

bool apply(const Plan& plan, const Program& p, Program& out, ir::Error& error) {
    std::vector<Block> blocks = p.blocks;
    for (Block& block : blocks) block.phis.clear();
    if (const char* what = edit(plan, blocks, p.wave64, p.vgprs)) {
        error = ir::unsupported(0, what);
        return false;
    }
    for (Block& block : blocks) block.preds.clear();
    return ir::rebuilt(std::move(blocks), p.wave64, p.vgprs, out, error);
}

std::optional<Program> substituted(const dxbc::Container& c, const native::NativeProgram& native, const Program& p) {
    return substituted_hash(by_hash::hash(c), native, p);
}

std::optional<Program> substituted_hash(uint64_t hash, const native::NativeProgram& native, const Program& p) {
    auto planning = plan(hash, native, p);
    if (!planning) return std::nullopt;
    if (const auto* why = std::get_if<std::string>(&*planning)) {
        note(hash, "translated with its walks: " + *why);
        return std::nullopt;
    }
    const Plan& pl = std::get<Plan>(*planning);
    Program q;
    ir::Error e;
    if (!apply(pl, p, q, e)) {
        note(hash, "translated with its walks: the substitution: " + error_text(e));
        return std::nullopt;
    }
    if (!loops_kept(native, p, q)) {
        note(hash, "translated with its walks: a per-lane resource loop proven on the program is not proven with the queries");
        return std::nullopt;
    }
    note(hash, std::to_string(pl.len()) + " sites as host ray queries, " + pl.mode());
    return q;
}

void note(uint64_t hash, std::string_view what) {
    std::fprintf(stderr, "RT-HOST %016llx: %.*s\n", static_cast<unsigned long long>(hash), int(what.size()), what.data());
}

}  // namespace vicious::shader::emit::sites

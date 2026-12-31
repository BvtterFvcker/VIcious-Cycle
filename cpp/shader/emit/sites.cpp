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
#include "shader/emit/emit.h"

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
    case Meaning::Offset: return "Offset";
    case Meaning::Stack: return "Stack";
    case Meaning::Facing: return "Facing";
    }
    return "?";
}
const char* field_name(Field f) {
    if (extended(f)) return f < Field::Corner ? "ObjectToWorld" : "Corner";
    switch (f) {
    case Field::InstanceId: return "InstanceId";
    case Field::Contribution: return "Contribution";
    case Field::Base: return "Base";
    case Field::InstanceIndex: return "InstanceIndex";
    case Field::Geometry: return "Geometry";
    case Field::Primitive: return "Primitive";
    case Field::TriangleOrder: return "TriangleOrder";
    case Field::Scale: return "Scale";
    default: break;
    }
    return "?";
}
std::string commit_name(Commit c) {
    return std::string(c.kind == Commit::Eq ? "Eq(" : "Ne(") + std::to_string(c.value) + ")";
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
// Whether `r` is (a register of) EXEC: in a wave64 program, either of its pair.
bool is_exec(const Program& p, Reg r) { return r == EXEC_REG || (p.wave64 && r == ir::S(ir::kExec + 1)); }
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

// The distinct table view loads of a program's sites, in table order.
std::vector<size_t> program_views(List<Site> sites) {
    std::vector<size_t> views;
    for (const Site& s : sites)
        if (!s.heap_view() && std::find(views.begin(), views.end(), s.view) == views.end()) views.push_back(s.view);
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
    for (uint16_t r : s.ray) f.u32(r);
    f.usize(s.view);
    f.usize(s.roots.size());
    for (size_t r : s.roots) f.usize(r);
    f.u32(s.flags);
    f.u32(s.lane_flags ? 0x100u + *s.lane_flags : 0u);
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
        f.u64(uint64_t(m));
    }
    f.usize(s.loads.size());
    for (const auto& [o, x] : s.loads) {
        f.usize(o);
        f.u64(uint64_t(x));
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
            f.u64(uint64_t(m));
        }
        f.usize(b.loads.size());
        for (const auto& [o, x] : b.loads) {
            f.usize(o);
            f.u64(uint64_t(x));
        }
        f.usize(b.scalars.size());
        for (const auto& [r, m] : b.scalars) {
            f.u8(r);
            f.u64(uint64_t(m));
        }
    }
    f.usize(s.group.size());
    for (uint8_t k : s.group) f.u8(k);
}

// The `v_nop` word and the mark after it: an instruction of ours, never
// decoded from code.
constexpr uint32_t VNOP = 0x7E00'0000;
constexpr uint32_t MARK = 0x5254'4851;
constexpr uint32_t KINDS = 7;  // Kind's values, in order

}  // namespace

// ---- the table's questions -----------------------------------------------------------

bool reads_entry(Meaning m) {
    return m == Meaning::CommittedTOrEntry || m == Meaning::HitKind || m == Meaning::BaryI || m == Meaning::BaryJ ||
           m == Meaning::Stack;
}

bool pointer(Meaning m) { return m == Meaning::Hit || m == Meaning::Instance || m == Meaning::Offset; }

std::optional<uint8_t> slot(Field f) {
    if (f >= Field::Corner) return uint8_t(17 + (uint8_t(f) - uint8_t(Field::Corner)));
    if (f >= Field::ObjectToWorld) return uint8_t(5 + (uint8_t(f) - uint8_t(Field::ObjectToWorld)));
    switch (f) {
    case Field::InstanceId: return uint8_t(0);
    case Field::Contribution: return uint8_t(1);
    case Field::InstanceIndex: return uint8_t(2);
    case Field::Geometry: return uint8_t(3);
    case Field::Primitive: return uint8_t(4);
    default: return std::nullopt;
    }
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
    if (!body || r == ir::kScc) return false;
    for (const auto& c : ir::is_v(r) ? body->candidates : body->scalars)
        if (c.first == ir::number(r)) return true;
    return false;
}

bool Site::entry_in_body(Reg r) const {
    if ((flags & ACCEPT_FIRST_HIT_AND_END_SEARCH) == 0) return false;
    const auto m = meaning(r);
    return m && (*m == Meaning::Hit || *m == Meaning::Instance || *m == Meaning::CommittedTOrEntry ||
                 *m == Meaning::HitKind || *m == Meaning::BaryI || *m == Meaning::BaryJ);
}

std::vector<Reg> Site::ray_inputs() const {
    std::vector<Reg> regs;
    for (uint16_t r : ray) regs.push_back(ray_reg(r));
    if (tmin.kind == Tmin::Reg) regs.push_back(ir::V(tmin.reg));
    if (lane_flags) regs.push_back(ir::V(*lane_flags));
    if ((mask & MASK_SGPR) != 0) regs.push_back(ir::S(uint8_t(mask)));
    return dedup(regs);
}

std::vector<size_t> Site::members(size_t k) const {
    std::vector<size_t> g{k};
    g.insert(g.end(), group.begin(), group.end());
    std::sort(g.begin(), g.end());
    g.erase(std::unique(g.begin(), g.end()), g.end());
    return g;
}

bool Site::needs_positions() const {
    const auto positions = [](const Site& s) {
        return std::any_of(s.loads.begin(), s.loads.end(), [](const Load& l) { return extended(l.second); });
    };
    if (positions(*this)) return true;
    if (group.empty()) return false;
    // (the group's other sites, in the entry that holds this one)
    for (const Entry& e : table())
        if (!e.sites.empty() && !std::less<>{}(this, e.sites.data()) && std::less<>{}(this, e.sites.data() + e.sites.size()))
            return std::any_of(group.begin(), group.end(),
                               [&](uint8_t m) { return m < e.sites.size() && positions(e.sites[m]); });
    return false;
}

bool Site::extended_fields() const {
    if (needs_positions()) return true;
    return opaque_query() && std::any_of(outputs.begin(), outputs.end(), [](const Named& o) {
               return o.second == Meaning::Instance || o.second == Meaning::HitKind || o.second == Meaning::BaryI ||
                      o.second == Meaning::BaryJ;
           });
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

std::optional<CounterSite> counter_site(size_t n) {
    size_t k = 0;
    for (const Entry& e : table())
        for (size_t s = 0; s < e.sites.size(); ++s, ++k)
            if (k == n) return CounterSite{e.hash, s, e.sites.size(), e.sites[s].entry};
    return std::nullopt;
}

bool has_body(size_t n) {
    const Site* s = site(uint32_t(n));
    return s && !s->opaque_query();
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
            if (!s.opaque_query()) return true;
    }
    return false;
}

bool heap_views(uint64_t hash) {
    const Entry* e = find_entry(hash);
    return e && std::any_of(e->sites.begin(), e->sites.end(), [](const Site& s) { return s.heap_view(); });
}

std::optional<size_t> program(uint64_t hash) {
    const auto t = table();
    for (size_t k = 0; k < t.size(); ++k)
        if (t[k].hash == hash) return k;
    return std::nullopt;
}

std::optional<uint64_t> program_hash(size_t k) {
    const auto t = table();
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

std::optional<std::pair<uint32_t, List<Site>>> program_of(uint32_t n) {
    uint32_t first = 0;
    for (const Entry& e : table()) {
        const uint32_t len = uint32_t(e.sites.size());
        if (n < first + len) return std::pair{first, e.sites};
        first += len;
    }
    return std::nullopt;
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

bool reads_corners(uint64_t hash) {
    const Entry* e = find_entry(hash);
    return e && std::any_of(e->sites.begin(), e->sites.end(), [](const Site& s) { return s.needs_positions(); });
}

bool feed(uint64_t hash, by_hash::Feed& f) {
    const Entry* e = find_entry(hash);
    if (!e) return false;
    f.u64(8);
    f.usize(e->unread.size());
    for (uint8_t reg : e->unread) f.u8(reg);
    f.usize(e->own_lanes.size());
    for (size_t at : e->own_lanes) f.usize(at);
    f.usize(e->unrolled.size());
    for (size_t at : e->unrolled) f.usize(at);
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
    const Site* s = sites::site(site);
    const uint8_t count = s ? s->committed_field_count() : FIELD_REGS;
    for (uint8_t k = 0; k < count; ++k) out.push_back(ir::V(uint8_t(fields + k)));
    return out;
}

std::vector<Reg> Synthetic::spares() const {
    std::vector<Reg> out;
    for (uint8_t k = 0; k < fields; ++k) out.push_back(ir::V(uint8_t(spare + k)));
    return out;
}

std::pair<std::vector<Reg>, std::vector<Reg>> Synthetic::effects(uint8_t lanes) const {
    const Site* s = sites::site(site);
    if (!s) return {};
    std::vector<Reg> outputs;
    for (const auto& o : s->outputs) outputs.push_back(ir::V(o.first));
    std::vector<Reg> candidates;
    if (s->body) {
        for (const auto& c : s->body->candidates) candidates.push_back(ir::V(c.first));
        for (const auto& c : s->body->scalars) candidates.push_back(ir::S(c.first));
    }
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
    // (a site without a body that gives no more than the hit, zero and t
    // writes no field registers)
    case Kind::Query:
        writes = s->extended_fields() ? committed : outputs;
        reads = reads_and(writes);
        break;
    // (at the program's start, in every lane: nothing to keep)
    case Kind::Init: writes = spares(); break;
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
    case Kind::Candidate: return with_exec({proceed()});
    case Kind::Commit: {
        std::vector<Reg> d;
        if (s->body) d.push_back(ir::V(s->body->decision));
        d.push_back(proceed());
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
    for (const Planned& s : sites) bodies |= !s.site->opaque_query();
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
    // (a scalar pointer, Body::scalars: s_cmp_eq_u32 / s_cmp_lg_u32 with 0)
    if (r != ir::kScc && ir::is_s(r) && is_form(inst, VICIOUS_GFX10_F_SOP)) {
        if (inst.name != "s_cmp_eq_u32" && inst.name != "s_cmp_lg_u32") return false;
        const auto src = ir::ops(inst.fields);
        const Operand self = ir::scalar(ir::number(r), 1), zero = const_op(128);
        return src.size() == 2 && ((same_operand(src[0], self) && same_operand(src[1], zero)) ||
                                   (same_operand(src[0], zero) && same_operand(src[1], self)));
    }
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
    // (a carry in is data)
    if (name == "s_addc_u32" || name == "s_subb_u32") out.push_back(ir::kScc);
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
            // (its two choices, not its mask)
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

// The body reads a candidate register of meaning Facing, as the walk leaves it
// at C, only in ordered compares with 0 (v_cmp_{lt,le,gt,ge}_f32 of it and the
// constant 0, neither modified): only its sign, which the query's 1.0 or -1.0
// gives.
bool sign_compare(const Inst& inst, const std::vector<Reg>& regs) {
    if (!is_valu(inst)) return false;
    const auto& v = inst.fields;
    const std::string_view n = inst.name;
    if (n != "v_cmp_lt_f32" && n != "v_cmp_le_f32" && n != "v_cmp_gt_f32" && n != "v_cmp_ge_f32") return false;
    const auto src = ir::ops(v);
    if (src.size() != 2 || v.neg != 0 || v.abs != 0 || v.has_sdwa || has_dpp(v)) return false;
    auto zero = [](const Operand& o) {
        return (o.kind == VICIOUS_GFX10_OP_CONST && o.a == 128) || (o.kind == VICIOUS_GFX10_OP_LITERAL && o.value == 0);
    };
    auto reg = [&](const Operand& o) {
        const auto rs = regs_of(o);
        return rs.size() == 1 && contains(regs, rs[0]);
    };
    return (zero(src[0]) && reg(src[1])) || (reg(src[0]) && zero(src[1]));
}
void facing_check(const Body& body, const Program& p, const Range& range) {
    std::vector<Reg> facing;
    for (const auto& c : body.candidates)
        if (c.second == Meaning::Facing) facing.push_back(ir::V(c.first));
    if (facing.empty()) return;
    // (the body's own values: made by its instructions or at its phis)
    std::unordered_set<Value> own;
    for (size_t b = 0; b < p.blocks.size(); ++b)
        if (range.phis(b))
            for (const auto& ph : p.blocks[b].phis) own.insert(ph.value);
    for (const Inst* i : range_insts(p, range))
        for (const auto& w : i->writes) own.insert(w.second);
    for (size_t b = 0; b < p.blocks.size(); ++b) {
        // (a phi of the body that merges the value at C with others)
        if (!range.phis(b)) continue;
        for (const auto& ph : p.blocks[b].phis)
            if (contains(facing, ph.reg) && std::any_of(ph.args.begin(), ph.args.end(), [&](Value a) { return !own.contains(a); }))
                fail("body: a phi of the candidate's face");
    }
    for (const Inst* i : range_insts(p, range)) {
        // (a VALU instruction's sources; not a guarded write's old value,
        // which no lane it runs in keeps)
        std::optional<std::vector<Reg>> src;
        if (is_valu(*i)) {
            src.emplace();
            for (const auto& o : ir::ops(i->fields))
                for (Reg r : regs_of(o)) src->push_back(r);
        }
        const bool at_c = std::any_of(i->reads.begin(), i->reads.end(), [&](const auto& rd) {
            return contains(facing, rd.first) && !own.contains(rd.second) && (!src || contains(*src, rd.first));
        });
        if (at_c && !sign_compare(*i, facing))
            fail("body: " + std::string(i->name) + " at " + hex(i->machine.offset) +
                 " reads the candidate's face other than by its sign");
    }
}

// Whether the v_readfirstlane_b32 at instruction 0 of block `b` opens a loop
// over the lanes' values (the console compiler's, as for a descriptor it reads
// only as numbers): the next instruction but s_nop a v_cmpx_eq_u32 of its
// result and the value it read (EXEC then the lanes whose value it is), and the
// block ending in an s_andn2_wrexec of a scalar against itself (EXEC then the
// lanes still waiting) and an s_cbranch_execnz back to its start. In a wave64
// program the masks are pairs.
bool lane_loop(const Program& p, size_t b, const Inst& read) {
    const Block& block = p.blocks[b];
    if (block.insts.size() < 4 || &read != &block.insts[0] || read.writes.empty()) return false;
    const Value value = read.writes[0].second;
    Value own = ir::kNone;
    for (const auto& r : read.reads)
        if (ir::is_v(r.first)) {
            own = r.second;
            break;
        }
    if (own == ir::kNone) return false;
    const Inst* compare = nullptr;
    for (size_t i = 1; i < block.insts.size() && !compare; ++i)
        if (block.insts[i].name != "s_nop") compare = &block.insts[i];
    std::vector<Reg> exec;
    for (uint8_t k = 0; k < 1 + p.wave64; ++k) exec.push_back(ir::S(ir::kExec + k));
    auto reads_value = [](const Inst& i, Value v) {
        return std::any_of(i.reads.begin(), i.reads.end(), [&](const auto& r) { return r.second == v; });
    };
    auto writes_exec = [&](const Inst& i) {
        return std::all_of(exec.begin(), exec.end(), [&](Reg e) { return i.write(e) != ir::kNone; });
    };
    if (!compare || compare->name != "v_cmpx_eq_u32" || !reads_value(*compare, value) || !reads_value(*compare, own) ||
        !writes_exec(*compare))
        return false;
    const size_t n = block.insts.size();
    const Inst &retry = block.insts[n - 2], &branch = block.insts[n - 1];
    if (retry.name != (p.wave64 ? "s_andn2_wrexec_b64" : "s_andn2_wrexec_b32") || !is_form(retry, VICIOUS_GFX10_F_SOP) ||
        !writes_exec(retry))
        return false;
    size_t others = 0;
    for (const auto& r : retry.reads) {
        if (contains(exec, r.first)) continue;
        ++others;
        if (retry.write(r.first) == ir::kNone) return false;
    }
    return others == exec.size() && branch.name == "s_cbranch_execnz" && block.exit.kind == ir::ExitKind::Branch &&
           block.exit.a == b && block.exit.b != b;
}

// The instruction that makes each value.
using Defs = std::unordered_map<Value, std::pair<size_t, size_t>>;
Defs inst_defs(const Program& p) {
    Defs defs;
    for (size_t b = 0; b < p.blocks.size(); ++b)
        for (size_t i = 0; i < p.blocks[b].insts.size(); ++i)
            for (const auto& w : p.blocks[b].insts[i].writes) defs[w.second] = {b, i};
    return defs;
}

// Whether the lanes of mask value `u` are among those of `r`, two values of one
// half of a mask (a wave32 program's mask, or the low or the high half of a
// wave64 program's pair): `u` is `r`, a copy of it, or narrower (what v_cmpx or
// s_and_saveexec leaves in EXEC or saves, an AND with it, an AND-NOT of it),
// each followed in the half `u` is of, back `depth` steps at most.
bool exec_within(const Program& p, const Defs& defs, Value u, Value r, uint32_t depth) {
    if (u == r) return true;
    const auto at = defs.find(u);
    if (depth == 0 || u == ir::kNone || at == defs.end()) return false;
    const Inst& inst = p.blocks[at->second.first].insts[at->second.second];
    const std::string_view name = inst.name;
    auto within = [&](Value x) { return x != ir::kNone && exec_within(p, defs, x, r, depth - 1); };
    // (the half of its mask `u` is: its register's place from the first
    // register the instruction writes the mask to, EXEC or its destination)
    std::optional<uint8_t> written;
    for (const auto& w : inst.writes)
        if (w.second == u && w.first != ir::kScc && ir::is_s(w.first)) written = ir::number(w.first);
    if (!written) return false;
    const bool pair = ir::ends(name, "_b64") || (ir::starts(name, "v_cmpx") && p.wave64);
    const bool sop = is_form(inst, VICIOUS_GFX10_F_SOP);
    uint8_t base;
    if (*written == ir::kExec || *written == ir::kExec + 1)
        base = ir::kExec;
    else if (sop && inst.fields.dst.kind == VICIOUS_GFX10_OP_SCALAR)
        base = inst.fields.dst.a;
    else
        return false;
    const uint8_t half = uint8_t(*written - base);
    if (half > uint8_t(pair)) return false;
    auto operand = [&](size_t n) -> Value {
        if (!sop) return ir::kNone;
        const auto src = ir::ops(inst.fields);
        if (n >= src.size() || src[n].kind != VICIOUS_GFX10_OP_SCALAR || src[n].b != 1 + uint8_t(pair)) return ir::kNone;
        return inst.read(ir::S(src[n].a + half));
    };
    const Reg exec_half = ir::S(ir::kExec + half);
    if ((ir::starts(name, "v_cmpx") && inst.write(exec_half) == u) || name == "s_and_saveexec_b32" || name == "s_and_saveexec_b64")
        return within(inst.read(exec_half));
    if (name == "s_mov_b32" || name == "s_andn2_b32" || name == "s_mov_b64" || name == "s_andn2_b64") return within(operand(0));
    if (name == "s_and_b32" || name == "s_and_b64") return within(operand(0)) || within(operand(1));
    return false;
}

// Whether what `read` (one instruction writing one SGPR) gives is read only as
// the offset of scalar loads (soffset, not their base), and joins no phi.
bool picks_descriptor(const Program& p, const Inst& read) {
    if (read.writes.size() != 1 || read.writes[0].first == ir::kScc || !ir::is_s(read.writes[0].first)) return false;
    const Value value = read.writes[0].second;
    bool used = false;
    for (const Block& block : p.blocks) {
        for (const auto& ph : block.phis)
            if (std::find(ph.args.begin(), ph.args.end(), value) != ph.args.end()) return false;
        for (const Inst& i : block.insts)
            for (const auto& [reg, v] : i.reads) {
                if (v != value) continue;
                used = true;
                if (!is_form(i, VICIOUS_GFX10_F_SMEM) || !ir::starts(i.name, "s_load")) return false;
                const auto offset = regs_of(i.fields.soffset);
                if (offset.size() != 1 || offset[0] != reg || contains(regs_of(i.fields.base), reg)) return false;
            }
    }
    return used;
}

// The first lanes' reads in the body that the entry makes each lane's own
// (Entry::own_lanes). That is a per-lane form of the program, the same in every
// lane where the lanes the console ran the body with together share the value,
// if what the read gives reaches nothing but per-lane work on the lanes that
// ran it: each read is a v_readfirstlane_b32 of one SGPR, whose value only
// vector instructions read, each as an operand of its own lane's (not across
// lanes, not DPP, not a select's or a carry's mask), in the body after the read
// on every way to them, with an EXEC that is the read's or narrower
// (exec_within): every lane that runs a use ran the read. A join that takes the
// value (a phi) must have no use.
//
// Or the read picks a descriptor (picks_descriptor): then each such load in the
// body loads each lane's own entry, and the dwords it loads must reach nothing
// but per-lane work on the lanes that ran the read: each is read only as the
// resource of a buffer load, under the same rules of place and EXEC, and no
// join that takes it is read.
void own_lane_check(const Program& p, const Range& range, List<size_t> own) {
    if (own.empty()) return;
    const Defs defs = inst_defs(p);
    std::vector<Reg> exec_regs;
    for (uint8_t k = 0; k < 1 + p.wave64; ++k) exec_regs.push_back(ir::S(ir::kExec + k));
    for (size_t o : own) {
        const auto where = unique_inst(p, o);
        if (!where || !range.contains(where->first, where->second)) continue;
        const auto [rb, ri] = *where;
        const Inst& read = p.blocks[rb].insts[ri];
        auto at = [&](const std::string& why) { return "body: the lane's own read at " + hex(o) + ": " + why; };
        std::vector<Value> exec;
        for (Reg e : exec_regs) exec.push_back(read.read(e));
        if (std::find(exec.begin(), exec.end(), ir::kNone) != exec.end() || read.writes.size() != 1 ||
            read.writes[0].first == ir::kScc || !ir::is_s(read.writes[0].first) || read.name != "v_readfirstlane_b32")
            fail(at("not a v_readfirstlane_b32 of one SGPR"));
        const Value value = read.writes[0].second;
        // (after the read on every way from C: not reached from C past the
        // read's block)
        auto after = [&](size_t b, size_t i) {
            if (b == rb) return i > ri;
            std::vector<bool> seen(p.blocks.size(), false);
            std::vector<size_t> work{range.c.first};
            while (!work.empty()) {
                const size_t x = work.back();
                work.pop_back();
                if (x == rb || seen[x]) continue;
                seen[x] = true;
                if (x == b) return false;
                for (size_t s : p.blocks[x].exit.successors())
                    if (range.blocks[s]) work.push_back(s);
            }
            return true;
        };
        // (where a use may lie: in the body, after the read, under the read's
        // EXEC or less)
        auto placed = [&](size_t b, size_t i, const Inst& inst) {
            const std::string u = hex(inst.machine.offset);
            if (!range.contains(b, i)) fail(at("read at " + u + ", outside the body"));
            if (!after(b, i)) fail(at("read at " + u + ", which a lane may reach without the read"));
            for (size_t k = 0; k < exec.size(); ++k)
                if (!exec_within(p, defs, inst.read(exec_regs[k]), exec[k], 64))
                    fail(at("read at " + u + " under an EXEC not known within the read's"));
        };
        // A descriptor's pick: the loads it is the offset of, and the dwords
        // they load.
        const bool picks = picks_descriptor(p, read);
        std::unordered_set<Value> dwords;
        auto reads_it = [](const Inst& inst, Value v) {
            return std::any_of(inst.reads.begin(), inst.reads.end(), [&](const auto& r) { return r.second == v; });
        };
        if (picks)
            for (size_t b = 0; b < p.blocks.size(); ++b)
                for (size_t i = 0; i < p.blocks[b].insts.size(); ++i) {
                    const Inst& inst = p.blocks[b].insts[i];
                    if (!reads_it(inst, value)) continue;
                    if (!range.contains(b, i) || !after(b, i))
                        fail(at("the descriptor load at " + hex(inst.machine.offset) + " is not in the body after the read"));
                    for (const auto& w : inst.writes)
                        if (ir::is_s(w.first)) dwords.insert(w.second);
                }
        // (the joins that take it or the dwords: none may be read)
        std::unordered_set<Value> joined;
        std::vector<Value> work(dwords.begin(), dwords.end());
        work.push_back(value);
        while (!work.empty()) {
            const Value v = work.back();
            work.pop_back();
            for (const Block& block : p.blocks)
                for (const auto& ph : block.phis)
                    if (std::find(ph.args.begin(), ph.args.end(), v) != ph.args.end() && joined.insert(ph.value).second)
                        work.push_back(ph.value);
        }
        for (size_t b = 0; b < p.blocks.size(); ++b)
            for (size_t i = 0; i < p.blocks[b].insts.size(); ++i) {
                const Inst& inst = p.blocks[b].insts[i];
                const std::string u = hex(inst.machine.offset);
                std::optional<Reg> dword, itself;
                for (const auto& [reg, v] : inst.reads) {
                    if (joined.contains(v)) fail(at("a join of its value is read at " + u));
                    if (!dword && dwords.contains(v)) dword = reg;
                    if (!itself && v == value) itself = reg;
                }
                // (a descriptor's dwords: a buffer load's resource, nothing
                // else of it)
                if (dword) {
                    const auto& f = inst.fields;
                    bool resource = is_form(inst, VICIOUS_GFX10_F_BUFFER) && !f.lds &&
                                    (ir::starts(inst.name, "buffer_load") || ir::starts(inst.name, "tbuffer_load"));
                    if (resource) {
                        const auto rsrc = regs_of(f.rsrc);
                        std::vector<Reg> other;
                        for (const Operand& op : {f.data, f.addr, f.soffset})
                            for (Reg x : regs_of(op)) other.push_back(x);
                        for (const auto& [reg, v] : inst.reads)
                            if (dwords.contains(v)) resource &= contains(rsrc, reg) && !contains(other, reg);
                    }
                    if (!resource)
                        fail(at("its descriptor's " + reg_name(*dword) + " read at " + u +
                                " other than as a buffer load's resource (" + std::string(inst.name) + ")"));
                    placed(b, i, inst);
                }
                // (the descriptor loads, checked above)
                if (!itself || picks) continue;
                if (!is_valu(inst)) fail(at("read at " + u + " by other than a vector instruction (" + std::string(inst.name) + ")"));
                const auto src = ir::ops(inst.fields);
                const bool masked = inst.name == "v_cndmask_b32" || ir::has(inst.name, "_co_ci_") || ir::starts(inst.name, "v_div_fmas");
                bool operand = std::any_of(src.begin(), src.end(), [&](const Operand& op) { return contains(regs_of(op), *itself); });
                if (masked && src.size() > 2 && contains(regs_of(src[2]), *itself)) operand = false;
                if (across_lanes(inst) || !operand)
                    fail(at("read at " + u + " other than as its own lane's operand (" + std::string(inst.name) + ")"));
                placed(b, i, inst);
            }
    }
}

// A plain buffer load's sources (buffer_load_*, not to LDS, without tfe): its
// descriptor and offset SGPRs, the VGPR of its record index (idxen), and that
// of its byte offset (offen): the same word in every lane where these are.
struct BufferSources {
    std::vector<Reg> scalars, index, offset;
};
std::optional<BufferSources> buffer_sources(const Inst& inst) {
    const auto& f = inst.fields;
    if (!is_form(inst, VICIOUS_GFX10_F_BUFFER) || f.lds || f.tfe || !ir::starts(inst.name, "buffer_load")) return std::nullopt;
    BufferSources s;
    s.scalars = regs_of(f.rsrc);
    for (Reg r : regs_of(f.soffset)) s.scalars.push_back(r);
    const auto addr = regs_of(f.addr);
    // (the index first where it has both)
    if (f.idxen && f.offen) {
        for (size_t k = 0; k < addr.size(); ++k) (k == 0 ? s.index : s.offset).push_back(addr[k]);
    } else if (f.idxen) {
        s.index = addr;
    } else if (f.offen) {
        s.offset = addr;
    }
    return s;
}

// A body run once per instance (Range::waterfall): each v_readfirstlane_b32 in
// it reads a value the same in every lane at one candidate instance, so that
// the first lane of those the host runs it with gives what the console's first
// lane gave. The value read is followed back through ALU instructions (their
// sources and the lane masks they read, not a guarded write's old value) and
// phis; it must end in constants, scalar loads, first lanes' reads, scalar
// candidates, scalars the program starts with, the body's listed loads of the
// candidate instance's fields, and vector candidate registers of the instance
// (its pointer, or Zero). Not the triangle's fields, its t, the ray, or a
// vector value from before the body. The read that opens a loop over the lanes'
// values (lane_loop) needs no value alike in the lanes: each pass serves the
// lanes whose value is the one read. Nor does a read the entry makes each
// lane's own (`own`); but what such a read gives, and a scalar load at an
// offset it gives, is no value of the wave's for the other reads.
//
// A word the body loads from a buffer is followed to its descriptor and offset,
// and to its index or offset VGPRs where it has them. Under a record's index a
// listed load of the candidate triangle's geometry is allowed as well, where
// the read picks a descriptor: one record per geometry of the instance, of
// which the console's first lane reads that of one of the lanes it runs the
// body with at the instance, as the host's does; which one is the lanes' order
// either way.
void first_lane_check(const Site& site, const Body& body, const Program& p, const std::vector<bool>& w, const Range& range,
                      List<size_t> own) {
    // (where each value is made: an instruction, or a phi at SIZE_MAX)
    Defs def = inst_defs(p);
    for (size_t b = 0; b < p.blocks.size(); ++b)
        for (const auto& ph : p.blocks[b].phis) def[ph.value] = {b, SIZE_MAX};
    auto is_own = [&](size_t o) { return std::find(own.begin(), own.end(), o) != own.end(); };
    // (`record`: under a buffer load's index, where the candidate's geometry
    // is allowed too)
    auto instance_load = [&](size_t o, bool record) {
        return std::any_of(body.loads.begin(), body.loads.end(), [&](const Load& l) {
            return l.first == o && (l.second == Field::InstanceId || l.second == Field::Contribution ||
                                    l.second == Field::InstanceIndex || l.second == Field::Base ||
                                    (record && l.second == Field::Geometry));
        });
    };
    auto instance_candidate = [&](Reg r) {
        return ir::is_v(r) && std::any_of(body.candidates.begin(), body.candidates.end(), [&](const Named& c) {
                   return c.first == ir::number(r) && (c.second == Meaning::Instance || c.second == Meaning::Zero);
               });
    };
    // (what the reads the entry makes each lane's own give)
    std::unordered_set<Value> own_values;
    for (size_t o : own)
        if (const auto at = unique_inst(p, o))
            for (const auto& wr : p.blocks[at->first].insts[at->second].writes) own_values.insert(wr.second);
    for (size_t b = 0; b < p.blocks.size(); ++b)
        for (size_t n = 0; n < p.blocks[b].insts.size(); ++n) {
            if (!range.contains(b, n)) continue;
            const Inst& inst = p.blocks[b].insts[n];
            const size_t o = inst.machine.offset;
            if (inst.name != "v_readfirstlane_b32" || lane_loop(p, b, inst) || is_own(o)) continue;
            const std::string read = "body: the first lane's read at " + hex(o);
            struct Step {
                Reg reg;
                Value v;
                bool record;
            };
            std::vector<Step> work;
            for (const auto& [r, v] : inst.reads)
                if (ir::is_v(r)) work.push_back({r, v, false});
            std::set<std::pair<Value, bool>> seen;
            // (a geometry's record read: allowed only where the read picks a
            // descriptor)
            bool geometry = false;
            while (!work.empty()) {
                const auto [reg, v, record] = work.back();
                work.pop_back();
                if (!seen.insert({v, record}).second) continue;
                // (a value the program starts with: a scalar's is the wave's)
                const auto at = def.find(v);
                if (at == def.end()) {
                    if (ir::is_v(reg)) fail(read + " reads a vector value the program starts with");
                    continue;
                }
                const auto [db, di] = at->second;
                const bool phi = di == SIZE_MAX;
                const bool inside = phi ? range.phis(db) : range.contains(db, di);
                if (!inside && site.candidate(reg) && (ir::is_s(reg) || (w[db] && instance_candidate(reg)))) continue;
                if (!inside && ir::is_v(reg))
                    fail(read + " reads " + reg_name(reg) + ", made outside the body, which may differ between lanes at one instance");
                if (phi) {
                    for (const auto& ph : p.blocks[db].phis)
                        if (ph.value == v)
                            for (Value a : ph.args) work.push_back({ph.reg, a, record});
                    continue;
                }
                const Inst& d = p.blocks[db].insts[di];
                // (the scalar loads, and what a first lane's read gives, are
                // the wave's)
                if (inside && instance_load(d.machine.offset, record)) {
                    geometry |= !instance_load(d.machine.offset, false);
                    continue;
                }
                // (not a read the entry makes each lane's own, nor a scalar
                // load at an offset such a read gives)
                bool lanes_own = is_own(d.machine.offset);
                for (const auto& x : d.reads) lanes_own |= own_values.contains(x.second);
                if (ir::is_s(reg) && !lanes_own &&
                    (is_form(d, VICIOUS_GFX10_F_SMEM) || ir::starts(d.name, "v_readfirstlane") || ir::starts(d.name, "v_readlane")))
                    continue;
                if (is_valu(d) && !across_lanes(d)) {
                    // (its sources, the lane masks it reads among them; not a
                    // guarded write's old value, which no lane it runs in keeps)
                    std::vector<Reg> src;
                    for (const auto& op : ir::ops(d.fields))
                        for (Reg r : regs_of(op)) src.push_back(r);
                    for (const auto& [r, x] : d.reads)
                        if (ir::is_v(r) ? contains(src, r) : r != EXEC_REG) work.push_back({r, x, record});
                } else if (is_form(d, VICIOUS_GFX10_F_SOP)) {
                    for (const auto& [r, x] : d.reads)
                        if (r != EXEC_REG) work.push_back({r, x, record});
                } else if (const auto s = inside ? buffer_sources(d) : std::nullopt) {
                    // (a buffer's word: its descriptor and offsets as they are,
                    // its index as a record's)
                    for (const auto& [r, x] : d.reads) {
                        if (contains(s->scalars, r) || contains(s->offset, r)) work.push_back({r, x, record});
                        if (contains(s->index, r)) work.push_back({r, x, true});
                    }
                } else {
                    fail(read + " reads what " + std::string(d.name) + " at " + hex(d.machine.offset) +
                         " makes, which may differ between lanes at one instance");
                }
            }
            if (geometry && !picks_descriptor(p, inst))
                fail(read + " reads a record of the candidate's geometry and is read other than as a scalar load's offset");
        }
}

// A wave64 program's thread group is whole console waves of 64, or one wave of
// 32 threads or fewer. A host whose waves are 32 lanes runs a console wave as
// two host waves that exchange what crosses its halves; a group that ends in a
// part of a console wave past 32 threads has a last wave whose upper half is
// short, which the exchanges would take as a whole one.
void whole_waves(uint32_t threads) {
    if (threads <= 32 || threads % 64 == 0) return;
    fail("wave64: a thread group of " + std::to_string(threads) + " threads ends in a part of a console wave");
}

// The body of a wave64 site, kept inside the per-lane Proceed loop, which each
// lane goes around as often as its query has candidates: two host waves of a
// console wave cannot meet there. So it may hold nothing the two halves would
// have to exchange: no run once per instance, and no first lane's read but
// those of the per-lane resource loops resource tracking proves (`proven`),
// those that open a loop over the lanes' values (lane_loop), and those the
// entry makes each lane's own (`listed`).
void wave64_body_check(const Program& p, const Range& range, const std::vector<Value>& proven, List<size_t> listed) {
    if (range.waterfall) fail("wave64: a body run once per instance");
    for (size_t b = 0; b < p.blocks.size(); ++b)
        for (size_t i = 0; i < p.blocks[b].insts.size(); ++i) {
            const Inst& inst = p.blocks[b].insts[i];
            if (!range.contains(b, i) || inst.name != "v_readfirstlane_b32" || lane_loop(p, b, inst)) continue;
            if (std::find(listed.begin(), listed.end(), inst.machine.offset) != listed.end()) continue;
            if (std::all_of(inst.writes.begin(), inst.writes.end(),
                            [&](const auto& w) { return std::find(proven.begin(), proven.end(), w.second) != proven.end(); }))
                continue;
            fail("wave64: the first lane's read at " + hex(inst.machine.offset) +
                 " in the body is not a per-lane resource loop's nor listed as the lane's own");
        }
}

// The checks of a body: from C to J it is entered only at C and left only to
// J, inside the walk; it holds no node test and no LDS access; it writes its
// decision register and no output register; what it reads across lanes is a
// first lane's read the substitution keeps the meaning of. Its instructions.
Range check_body(const Site& site, const Body& body, const Program& p, const std::vector<bool>& w, List<size_t> own) {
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
    Range range{c, j, std::move(blocks), false};
    // (one query at E runs no body)
    const bool emitted = !site.opaque_query();
    const auto insts = range_insts(p, range);
    bool scalar_work = false;
    for (const Inst* inst : insts) {
        const std::string off = hex(inst->machine.offset);
        if (ir::starts(inst->name, "image_bvh")) fail("body: a node test at " + off);
        if (is_form(*inst, VICIOUS_GFX10_F_DS)) fail("body: an LDS access at " + off);
        const bool smem = is_form(*inst, VICIOUS_GFX10_F_SMEM), first = inst->name == "v_readfirstlane_b32";
        scalar_work |= smem || first;
        if (emitted && smem && ir::has(inst->name, "store")) fail("body: a scalar store at " + off);
        if (emitted && !first && across_lanes(*inst))
            fail("body: a cross-lane operation at " + off + " (" + std::string(inst->name) + ")");
        for (const auto& wr : inst->writes)
            if (site.output(wr.first)) fail("body: it writes the output " + reg_name(wr.first) + " at " + off);
    }
    bool decides = false;
    for (const Inst* i : insts) decides |= i->write(ir::V(body.decision)) != ir::kNone;
    if (!decides) fail("body: it does not write its decision register");
    // (in the 64-bit form the console's walk keeps each lane at its own
    // instance: no instance's)
    range.waterfall = emitted && site.bottom && scalar_work;
    commit_check(body, p, range);
    facing_check(body, p, range);
    if (emitted) own_lane_check(p, range, own);
    if (range.waterfall) first_lane_check(site, body, p, w, range, own);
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
    // (both halves of a wave64 program's VCC)
    if (body && !vcc_kept)
        for (uint8_t k = 0; k < 1 + p.wave64; ++k) defined.insert(ir::S(ir::kVcc + k));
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

// For a body run once per instance: four scalar registers (below VCC) that the
// walk outside the body writes and the body neither reads nor writes, other
// than VCC's keeper `vcc`: the lowest. Sound as vcc_keeper's K is.
std::array<uint8_t, 4> waterfall_sgprs(const Program& p, const std::vector<bool>& w, const Range& range,
                                       std::optional<uint8_t> vcc) {
    std::set<Reg> written, in_body;
    for (size_t b = 0; b < p.blocks.size(); ++b) {
        if (!w[b]) continue;
        for (size_t i = 0; i < p.blocks[b].insts.size(); ++i) {
            const Inst& inst = p.blocks[b].insts[i];
            const bool body = range.contains(b, i);
            for (const auto& wr : inst.writes) (body ? in_body : written).insert(wr.first);
            if (body)
                for (const auto& rd : inst.reads) in_body.insert(rd.first);
        }
    }
    std::array<uint8_t, 4> out{};
    size_t n = 0;
    for (uint8_t k = 0; k < ir::kVcc && n < out.size(); ++k)
        if (vcc != std::optional<uint8_t>{k} && written.contains(ir::S(k)) && !in_body.contains(ir::S(k))) out[n++] = k;
    if (n < out.size()) fail("waterfall: not four scalar registers the walk defines and the body leaves alone");
    return out;
}

// The stack registers a site lists (Meaning::Stack): each one the walk writes
// with v_writelane_b32, and one X's block writes, in its first instruction that
// reads or writes the register or writes EXEC, without reading its old value:
// in the lanes that run the walk what the query leaves in it is never read.
void stack_check(const Site& site, const Program& p, const std::vector<const Inst*>& walk, size_t x) {
    for (const auto& [reg, meaning] : site.outputs) {
        if (meaning != Meaning::Stack) continue;
        const Reg r = ir::V(reg);
        if (std::none_of(walk.begin(), walk.end(),
                         [&](const Inst* i) { return i->name == "v_writelane_b32" && i->write(r) != ir::kNone; }))
            fail("stack: the walk writes no lane of v" + std::to_string(reg));
        bool written = false;
        for (const Inst& i : p.blocks[x].insts) {
            const bool w = i.write(r) != ir::kNone, rd = contains(reads_of(p, i), r), e = i.write(EXEC_REG) != ir::kNone;
            if (!w && !rd && !e) continue;
            written = w && !rd && !e;
            break;
        }
        if (!written) fail("stack: X does not write v" + std::to_string(reg) + " before anything reads it");
    }
}

// Checks 1 to 3, the ray, t min, lane-flags and stack registers; the walk's
// blocks.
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
    if (regs.size() != node_dwords + 10) fail("ray: the node test names other registers than the listed ones");
    auto walk_writes = [&](Reg r) {
        return std::any_of(walk.begin(), walk.end(), [&](const Inst* i) { return i->write(r) != ir::kNone; });
    };
    for (size_t k = 0; k < site.ray.size(); ++k) {
        const uint8_t named = regs[node_dwords + k];
        const uint16_t r = site.ray[k];
        if ((r & RAY_SGPR) == 0) {
            if (named != r) fail("ray: the node test names other registers than the listed ones");
            continue;
        }
        // An SGPR the walk copies into the test's register just before the
        // test, and does not write: its value at E is the one every test reads.
        const Reg s = ir::S(uint8_t(r));
        if (walk_writes(s)) fail("ray: the walk writes a listed scalar ray register");
        const auto at = unique_inst(p, site.test);
        const Inst* last = nullptr;
        for (size_t i = at ? at->second : 0; i-- > 0 && !last;)
            if (p.blocks[at->first].insts[i].write(ir::V(named)) != ir::kNone) last = &p.blocks[at->first].insts[i];
        bool copied = last && last->name == "v_mov_b32" && is_valu(*last) && plain_valu(last->fields);
        if (copied) {
            const auto src = ir::ops(last->fields);
            copied = src.size() == 1 && regs_of(src[0]) == std::vector<Reg>{s};
        }
        if (!copied) fail("ray: a listed scalar ray register is not what the node test's register holds");
    }
    // T min from a register: one the walk does not write, read by the listed
    // test in W.
    if (site.tmin.kind == Tmin::Reg) {
        const Reg reg = ir::V(site.tmin.reg);
        if (walk_writes(reg)) fail("t min: the walk writes its register");
        bool read = false;
        for (const Inst* i : walk) read |= i->machine.offset == site.tmin.test && i->read(reg) != ir::kNone;
        if (!read) fail("t min: the listed triangle test is not in the walk or does not read it");
    }
    // Lane flags from a register: one the walk reads and does not write (its
    // value at E is the one every lane's walk takes).
    if (site.lane_flags) {
        const Reg reg = ir::V(*site.lane_flags);
        if (walk_writes(reg)) fail("lane flags: the walk writes their register");
        if (std::none_of(walk.begin(), walk.end(), [&](const Inst* i) { return i->read(reg) != ir::kNone; }))
            fail("lane flags: the walk does not read their register");
    }
    stack_check(site, p, walk, x);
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
// OR of two such registers is it again; any other write ends it. A wave64
// program's lane masks are register pairs, each named here by its first
// register: a write of either register of a pair ends it, and a write of one
// half of EXEC is no copy of a mask.
bool exec_kept(const Program& p, const std::vector<bool>& w, size_t e, size_t x) {
    const Reg exec = EXEC_REG;
    if (!p.blocks[x].insts.empty()) {
        const Inst& first = p.blocks[x].insts.front();
        bool sets = first.name == (p.wave64 ? "s_mov_b64" : "s_mov_b32");
        for (uint8_t k = 0; k < 1 + p.wave64; ++k)
            sets &= first.write(ir::S(ir::kExec + k)) != ir::kNone && first.read(ir::S(ir::kExec + k)) == ir::kNone;
        if (sets) return true;
    }
    // The first register of a mask operand or destination.
    auto mask = [&](const std::vector<Reg>& regs) -> std::optional<Reg> {
        if (!p.wave64 && regs.size() == 1) return regs[0];
        if (p.wave64 && regs.size() == 2 && ir::is_s(regs[0]) && regs[1] == regs[0] + 1) return regs[0];
        return std::nullopt;
    };
    auto transfer = [&](std::set<Reg>& held, const Inst& inst) {
        const std::string_view name = inst.name;
        const std::set<Reg> before = held;
        std::vector<std::vector<Reg>> src;
        const bool sop = is_form(inst, VICIOUS_GFX10_F_SOP);
        if (sop)
            for (const auto& o : ir::ops(inst.fields)) src.push_back(regs_of(o));
        auto single = [&](size_t k) -> std::optional<Reg> {
            return k < src.size() ? mask(src[k]) : std::nullopt;
        };
        std::optional<Reg> dst;
        if (sop && ir::present(inst.fields.dst)) dst = mask(regs_of(inst.fields.dst));
        auto held_before = [&](std::optional<Reg> r) { return r && before.contains(*r); };
        bool carried;
        if (name == (p.wave64 ? "s_mov_b64" : "s_mov_b32"))
            carried = held_before(single(0));
        else if (name == (p.wave64 ? "s_and_b64" : "s_and_b32") || name == (p.wave64 ? "s_or_b64" : "s_or_b32"))
            carried = held_before(single(0)) && held_before(single(1));
        else if (ir::has(name, "saveexec") && ir::ends(name, p.wave64 ? "_b64" : "_b32"))
            carried = before.contains(exec);
        else
            carried = false;
        for (const auto& wr : inst.writes) {
            held.erase(wr.first);
            // (the pair whose second register it is)
            if (p.wave64 && wr.first != ir::kScc && ir::is_s(wr.first) && wr.first > 0) held.erase(Reg(wr.first - 1));
        }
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

// The meanings a site may give: one query at E (opaque_query) only the hit,
// zero and the committed t (and the stack), and no field loads (its query gives
// no more), unless it gives extended fields: then any committed meaning, and
// field loads; a site whose query runs its body no output t, its body's
// candidate registers no committed t, and exactly one candidate node pointer to
// the triangle; no body lists matrix or corner loads (P' has no registers for
// them). Each register has one meaning: no output twice, no candidate register
// twice, none both (an output takes its value at E where the query misses, and
// the edge into the body writes the candidate registers), and the decision
// register is no output (the body writes it). It may be a candidate register:
// the body computes the decision from its candidates, and J reads the value the
// body leaves at J (commit_check), whatever the register held at C.
void meanings_check(const Site& site) {
    auto bad = [](Meaning m) { fail("meanings: " + std::string(meaning_name(m)) + " where this site cannot give it"); };
    const bool more = site.extended_fields();
    for (const auto& [reg, m] : site.outputs) {
        if (m == Meaning::T || m == Meaning::Facing || m == Meaning::Offset) bad(m);
        if (m == Meaning::Stack && (site.body || more)) bad(m);
        if (!site.body && !more && m != Meaning::Hit && m != Meaning::Zero && m != Meaning::CommittedTOrEntry && m != Meaning::Stack)
            bad(m);
    }
    if (site.opaque_query() && !site.loads.empty() && !more) fail("meanings: field loads at a site without a candidate body");
    auto twice = [](List<Named> list) {
        for (size_t i = 0; i < list.size(); ++i)
            for (size_t k = 0; k < i; ++k)
                if (list[k].first == list[i].first) return true;
        return false;
    };
    if (twice(site.outputs)) fail("meanings: an output listed twice");
    if (site.body) {
        const Body& body = *site.body;
        for (const auto& c : body.candidates)
            if (c.second == Meaning::CommittedTOrEntry || c.second == Meaning::Offset || c.second == Meaning::Stack) bad(c.second);
        if (std::any_of(body.loads.begin(), body.loads.end(), [](const Load& l) { return extended(l.second); }))
            fail("meanings: matrix or corner loads in a candidate body");
        if (twice(body.candidates)) fail("meanings: a candidate register listed twice");
        for (const auto& c : body.candidates)
            if (site.output(ir::V(c.first)))
                fail("meanings: v" + std::to_string(c.first) + " is both an output and a candidate register");
        if (site.output(ir::V(body.decision))) fail("meanings: the decision register is an output");
        size_t hits = 0;
        for (const auto& c : body.candidates) hits += c.second == Meaning::Hit;
        if (hits != 1) fail("meanings: not exactly one candidate triangle pointer");
        if (twice(body.scalars)) fail("meanings: a scalar candidate register listed twice");
        for (const auto& c : body.scalars)
            if ((c.second != Meaning::Instance && c.second != Meaning::Offset && c.second != Meaning::Zero) || c.first >= ir::kVcc)
                fail("meanings: the scalar candidate register s" + std::to_string(c.first) + " (" + meaning_name(c.second) + ")");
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

// The value of the mask v_cndmask_b32 `inst` reads as its condition (a lane
// takes the second operand where its bit is set); none for another
// instruction, or a DPP select.
Value select_mask(const Inst& inst) {
    if (!is_valu(inst) || inst.name != "v_cndmask_b32" || has_dpp(inst.fields)) return ir::kNone;
    const auto src = ir::ops(inst.fields);
    if (src.size() < 3 || src[2].kind != VICIOUS_GFX10_OP_SCALAR || src[2].a == gfx10::kNull) return ir::kNone;
    return inst.read(ir::S(src[2].a));
}

// The values of the v_readlane_b32 whose lane is the first of a mask ANDed with
// EXEC (s_and_b32 sM, x, exec_lo then s_ff1_i32_b32 sL, sM on the lane
// operand's values, in its block, EXEC unchanged since the AND): like
// v_readfirstlane_b32, it reads a lane EXEC holds, so it sees the register as
// that lane's own writes under EXEC left it, not an inactive lane's older
// value. (Where the mask or EXEC is 0 no lane of EXEC is read; the value is then
// the console's junk either way, and the code that reads it runs for no lane.)
// For lane_live_in only: where values are followed the value is still taken as
// any lane's.
std::unordered_set<Value> active_lane_reads(const Program& p) {
    std::unordered_set<Value> out;
    const Operand exec = ir::scalar(ir::kExec, 1);
    for (const Block& block : p.blocks) {
        if (std::none_of(block.insts.begin(), block.insts.end(), [](const Inst& i) { return i.name == "v_readlane_b32"; })) continue;
        // (each value's writer in this block, by index)
        std::unordered_map<Value, size_t> at;
        for (size_t k = 0; k < block.insts.size(); ++k)
            for (const auto& w : block.insts[k].writes) at[w.second] = k;
        auto writer = [&](const Inst& i, const Operand& o) -> std::optional<size_t> {
            if (o.kind != VICIOUS_GFX10_OP_SCALAR || o.b != 1) return std::nullopt;
            const auto f = at.find(i.read(ir::S(o.a)));
            return f == at.end() ? std::nullopt : std::optional<size_t>{f->second};
        };
        for (size_t k = 0; k < block.insts.size(); ++k) {
            const Inst& inst = block.insts[k];
            if (inst.name != "v_readlane_b32") continue;
            const auto src = ir::ops(inst.fields);
            const auto f = src.size() > 1 ? writer(inst, src[1]) : std::nullopt;
            if (!f) continue;
            const Inst& ff1 = block.insts[*f];
            const auto from = ir::ops(ff1.fields);
            if (ff1.name != "s_ff1_i32_b32" || from.size() != 1) continue;
            const auto a = writer(ff1, from[0]);
            if (!a) continue;
            const Inst& mask = block.insts[*a];
            const auto both = ir::ops(mask.fields);
            bool kept = mask.name == "s_and_b32" && std::any_of(both.begin(), both.end(), [&](const Operand& o) { return same_operand(o, exec); });
            for (size_t i = *a + 1; i < k; ++i) kept &= block.insts[i].write(EXEC_REG) == ir::kNone;
            if (kept)
                for (const auto& w : inst.writes) out.insert(w.second);
        }
    }
    return out;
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
    // What the lane reads of active_lane_reads give: a lane of EXEC's.
    std::unordered_set<Value> active;
    // The lane's bit of each select's condition (v_cndmask_b32, wave32), by
    // the value of its mask, where the structuriser knows it or the mask is a
    // constant: a select reads each operand only in the lanes that pick it
    // (pick).
    std::unordered_map<Value, Bool> selects;
    // Per block: the site whose walk holds it.
    std::vector<std::optional<size_t>> walk_of;
    // Per site: its walk's blocks, by reverse-postorder index.
    std::vector<std::vector<bool>> walk_sets;

    // The conditions of `st`, the structurised `p`, with the compares of the
    // per-lane resource loops that resource tracking proved (`res`) true in
    // every lane: so the lowering's valu emits them, and each lane that enters
    // such a loop runs its body once and leaves (its retry mask is empty).
    Lanes(const Program& prog, const Structured& st, const resource::Resources* res) : p(prog), b(st.bools) {
        b.room_for_walks(p.blocks.size());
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
        active = active_lane_reads(p);
        if (!p.wave64) {
            // (a mask written as a constant: no lane's bit, or every lane's)
            std::unordered_map<Value, Bool> constants;
            for (const Block& block : p.blocks)
                for (const Inst& inst : block.insts) {
                    if (inst.name != "s_mov_b32" || !is_form(inst, VICIOUS_GFX10_F_SOP) || inst.writes.empty() ||
                        !ir::is_s(inst.writes[0].first))
                        continue;
                    const auto src = ir::ops(inst.fields);
                    const auto c = src.empty() ? std::nullopt : constant(src[0]);
                    if (c && (*c == 0 || *c == UINT32_MAX)) constants[inst.writes[0].second] = *c == 0 ? FALSE_ : TRUE_;
                }
            std::unordered_map<Value, Bool> masks_of;
            for (const auto& [v, x] : st.masks) masks_of[v] = x;
            for (const Block& block : p.blocks)
                for (const Inst& inst : block.insts) {
                    const Value m = select_mask(inst);
                    if (m == ir::kNone || selects.contains(m)) continue;
                    if (const auto k = masks_of.find(m); k != masks_of.end())
                        selects[m] = lowered(k->second);
                    else if (const auto z = constants.find(m); z != constants.end())
                        selects[m] = z->second;
                }
        }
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

    // The lanes in which select `inst` (in block `blk`) reads register `r` as an
    // operand where it is one of its two operands and not the other, and the
    // select's condition is known (selects): the lanes whose bit of the mask
    // picks it (the second operand where it is set). None: any lane that runs it
    // may read `r`.
    std::optional<Bool> pick(const Inst& inst, size_t blk, Reg r) {
        const Value mask = select_mask(inst);
        const auto m = selects.find(mask);
        if (mask == ir::kNone || m == selects.end()) return std::nullopt;
        const auto src = ir::ops(inst.fields);
        const bool first = contains(regs_of(src[0]), r), second = contains(regs_of(src[1]), r);
        if (first == second) return std::nullopt;
        return at_use(second ? m->second : b.not_(m->second), mask, blk);
    }

    // For a select of a register into itself (v_cndmask_b32 v<d> with v<d> one
    // of its operands): the register, and the lanes that keep its value.
    std::optional<std::pair<Reg, Bool>> keeps(const Inst& inst, size_t blk) {
        if (inst.writes.size() != 1 || !ir::is_v(inst.writes[0].first)) return std::nullopt;
        const auto k = pick(inst, blk, inst.writes[0].first);
        if (!k) return std::nullopt;
        return std::pair{inst.writes[0].first, *k};
    }

    // The lanes in which the registers `data` that `inst` (in block `blk`)
    // reads carry what `of` follows (a select's operand only in the lanes that
    // pick it). An instruction that reads other lanes' registers carries it in
    // every lane if any lane's does.
    Bool sources(const Of& of, const Inst& inst, size_t blk, const std::vector<Reg>& data) {
        Bool c = FALSE_;
        for (const auto& [r, v] : inst.reads) {
            const auto it = of.find(v);
            if (it == of.end() || !contains(data, r)) continue;
            Bool x = at_use(it->second, v, blk);
            if (const auto k = pick(inst, blk, r)) x = b.and_(x, *k);
            c = b.or_(c, x);
        }
        if (c != FALSE_ && other_lanes(inst, own)) return TRUE_;
        return c;
    }

    // The registers among `operands` through which `inst` (in block `blk`)
    // reads a value `of` gives, each with the lanes in which it does: the
    // lanes `of` gives where `inst` reads its own lane's register (a select's
    // operand only in the lanes that pick it), every lane where it reads other
    // lanes' (a read across lanes is a read in any lane).
    std::vector<std::pair<Reg, Bool>> used(const Of& of, const Inst& inst, size_t blk, const std::vector<Reg>& operands) {
        const bool anywhere = other_lanes(inst, own);
        std::vector<std::pair<Reg, Bool>> out;
        for (const auto& [r, v] : inst.reads) {
            if (!contains(operands, r)) continue;
            const auto it = of.find(v);
            if (it == of.end() || it->second == FALSE_) continue;
            if (anywhere) {
                out.emplace_back(r, TRUE_);
                continue;
            }
            Bool c = at_use(it->second, v, blk);
            if (const auto k = pick(inst, blk, r)) c = b.and_(c, *k);
            out.emplace_back(r, c);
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
        // (a select of a register into itself writes it only in the lanes that
        // pick the other operand: the others keep it, and its read of itself
        // passes it on)
        const auto keeps = lanes.keeps(inst, b);
        // (an ALU instruction none of whose results is live reads nothing that
        // matters)
        const bool dead = (is_valu(inst) || is_form(inst, VICIOUS_GFX10_F_SOP)) && !inst.writes.empty() &&
                          std::none_of(inst.writes.begin(), inst.writes.end(), [&](const auto& w) { return now.contains(w.first); });
        for (const auto& [r, v] : inst.writes) {
            const auto it = now.find(r);
            if (it == now.end()) continue;
            std::optional<Bool> in = guard;
            if (keeps && keeps->first == r) {
                const Bool written = lanes.not_(keeps->second);
                in = guard ? lanes.and_(*guard, written) : written;
            }
            Reads& reads = it->second;
            if (in && ir::is_v(r)) {
                // Under a guard, only the guard's lanes have the old value ended.
                const Bool ng = lanes.not_(*in);
                for (auto& [at, c] : reads)
                    if (at != ANYWHERE) c = lanes.and_(c, ng);
                std::erase_if(reads, [](const auto& e) { return e.second == FALSE_; });
            } else {
                std::erase_if(reads, [](const auto& e) { return e.first != ANYWHERE; });
            }
            if (reads.empty()) now.erase(it);
        }
        if (dead) continue;
        // (a read of a lane of EXEC's sees what that lane's last write under the
        // guard left)
        const bool anywhere = other_lanes(inst, lanes.own) && !ir::starts(inst.name, "v_readfirstlane") &&
                              std::none_of(inst.writes.begin(), inst.writes.end(),
                                           [&](const auto& w) { return lanes.active.contains(w.second); });
        for (Reg r : reads_of(p, inst)) {
            if (skip(inst, r) || (keeps && keeps->first == r)) continue;
            if (anywhere && ir::is_v(r)) {
                add_read(lanes, now, r, ANYWHERE, TRUE_);
            } else {
                // (a select reads an operand only in the lanes that pick it)
                Bool c = guard.value_or(TRUE_);
                if (const auto k2 = lanes.pick(inst, b, r)) c = lanes.and_(c, *k2);
                add_read(lanes, now, r, b, c);
            }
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
// any other write ends it. A select whose condition is known reads each
// operand only in the lanes that pick it, and a select of a register into
// itself writes it only in the lanes that pick the other operand (Lanes::pick,
// Lanes::keeps); an ALU instruction none of whose results is live reads nothing
// that is (a value only dead code reads is not live). Carried backwards over an edge, a read keeps the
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
        // (one query at E runs no body: nothing its body reads is read there)
        if (end.body && !end.site->opaque_query()) {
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
                for (uint8_t i = 0; i < 1 + p.wave64; ++i) regs.push_back(ir::S(ir::kExec + i));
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
                    // (the commit at J reads it in J's lanes, as J's instruction
                    // would: a write of it in the body under J's guard ends it)
                    const auto& gs = lanes.guards[b];
                    const Bool at_j = range.j.second < gs.size() ? gs[range.j.second].value_or(TRUE_) : TRUE_;
                    add_read(lanes, now, ir::V(decision), b, at_j);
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
std::vector<std::tuple<size_t, size_t, Listed>> listed_loads(List<Site> sites) {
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
                                      const std::vector<Reg>& regs) {
    std::unordered_set<Value> out;
    auto ours = [&](Reg r) { return contains(regs, r); };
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
    List<Site> sites;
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

// The register `inst` takes a node pointer's kind of, the pointer's low three
// bits (r & 7, a plain v_and_b32): a triangle's pointer has kind 0 to 3 (which
// of a node's triangles), the query's 1 has kind 1.
std::optional<Reg> pointer_kind(const Inst& inst) {
    if (!is_valu(inst) || inst.name != "v_and_b32" || !plain_valu(inst.fields)) return std::nullopt;
    const auto src = ir::ops(inst.fields);
    // (inline constant 7: code 135)
    const Operand seven = const_op(135);
    for (size_t k = 0; k < 2 && src.size() == 2; ++k)
        if (same_operand(src[k], seven) && src[1 - k].kind == VICIOUS_GFX10_OP_VECTOR && src[1 - k].b == 1)
            return ir::V(src[1 - k].a);
    return std::nullopt;
}

// Whether `inst` reads `r` only as a kind test: a plain compare of it with a
// constant whose result is the same for every triangle's kind, 0 to 3
// (pointer_kind), so that the query's pointer gives what the walk's gives.
bool kind_test(const Inst& inst, Reg r) {
    if (!ir::is_v(r) || !is_valu(inst) || !plain_valu(inst.fields)) return false;
    std::string_view name = inst.name;
    if (ir::starts(name, "v_cmpx_"))
        name.remove_prefix(7);
    else if (ir::starts(name, "v_cmp_"))
        name.remove_prefix(6);
    else
        return false;
    const size_t cut = name.find('_');
    if (cut == std::string_view::npos) return false;
    const std::string_view op = name.substr(0, cut), ty = name.substr(cut + 1);
    if (ty != "u32" && ty != "i32") return false;
    const Operand self = vector1(ir::number(r));
    const auto src = ir::ops(inst.fields);
    if (src.size() != 2 || same_operand(src[0], self) == same_operand(src[1], self)) return false;
    const bool first = same_operand(src[0], self);
    const auto k = constant(src[first ? 1 : 0]);
    if (!k) return false;
    // (both operands as the compare takes them, the kind in its place)
    auto result = [&](uint32_t t) -> std::optional<bool> {
        const uint32_t x = first ? t : *k, y = first ? *k : t;
        const bool below = ty == "u32" ? x < y : int32_t(x) < int32_t(y);
        if (op == "eq") return x == y;
        if (op == "ne") return x != y;
        if (op == "lt") return below;
        if (op == "le") return below || x == y;
        if (op == "gt") return !below && x != y;
        if (op == "ge") return !below;
        return std::nullopt;
    };
    const auto at0 = result(0);
    return at0 && result(1) == at0 && result(2) == at0 && result(3) == at0;
}

// What pointer_uses knows of the compares of a register with a constant that
// guard an instruction, where it would otherwise find a use: a lane in which the
// register holds a constant, the same one in every lane that reaches the compare
// by the same path, compares as that constant does. (A use the guard keeps from
// the lanes that hold a pointer's value, by a mark the program writes as a
// constant beside it, is no use.) Only for the programs whose sites give matrix
// or corner fields.
class Facts {
public:
    Facts(const Program& prog, const Kept& kept_, Lanes& lanes_) : p(prog), kept(kept_), lanes(lanes_) {}

    // Lanes::runs, with what the compares guarding instruction `i` of block
    // `blk` are known by.
    bool runs(size_t blk, size_t i, Bool c) {
        if (!lanes.runs(blk, i, c)) return false;
        const Bool k = at(blk, i);
        std::vector<std::pair<Bool, bool>> all{{lanes.reach[blk], true}, {c, true}, {k, true}};
        if (lanes.guards[blk][i]) all.emplace_back(*lanes.guards[blk][i], true);
        return lanes.b.meet(all);
    }

    // What the compares of instruction `i` of block `blk`'s guard and its
    // block's reach are known by, together: true in every lane.
    Bool at(size_t blk, size_t i) {
        std::vector<Atom> atoms;
        if (lanes.guards[blk][i]) atoms = lanes.b.support(*lanes.guards[blk][i]);
        for (const Atom& a : lanes.b.support(lanes.reach[blk])) atoms.push_back(a);
        Bool k = TRUE_;
        for (const Atom& a : atoms)
            if (a.kind == AtomKind::Lane) k = lanes.and_(k, compare(a.a));
        return k;
    }

private:
    const Program& p;
    const Kept& kept;
    Lanes& lanes;
    // Per compare result: what its lane bit is known by.
    std::unordered_map<Value, Bool> known;
    // Per constant: the lanes in which each value is it, and in which it is
    // another.
    std::unordered_map<uint32_t, std::pair<Of, Of>> by_constant;

    // What the lane bit of compare result `v` is known by: where the compare is
    // a plain v_cmp(x)_eq / _ne (u32, i32) of a VGPR with a constant, the bit is
    // the compare's in the lanes in which the VGPR is known to hold the constant
    // or another.
    Bool compare(Value v) {
        if (const auto it = known.find(v); it != known.end()) return it->second;
        const Bool f = compare_fact(v);
        known[v] = f;
        return f;
    }

    Bool compare_fact(Value v) {
        const auto d = lanes.defs.find(v);
        if (d == lanes.defs.end()) return TRUE_;
        const size_t blk = d->second;
        const Inst* inst = nullptr;
        for (const Inst& i : p.blocks[blk].insts)
            for (const auto& w : i.writes)
                if (w.second == v) inst = &i;
        if (!inst || !is_valu(*inst) || !plain_valu(inst->fields)) return TRUE_;
        std::string_view n = inst->name;
        if (ir::starts(n, "v_cmpx_"))
            n.remove_prefix(7);
        else if (ir::starts(n, "v_cmp_"))
            n.remove_prefix(6);
        else
            return TRUE_;
        const bool eq = n == "eq_u32" || n == "eq_i32";
        if (!eq && n != "ne_u32" && n != "ne_i32") return TRUE_;
        const auto src = ir::ops(inst->fields);
        if (src.size() != 2) return TRUE_;
        std::optional<uint32_t> k;
        Value u = ir::kNone;
        for (size_t s = 0; s < 2 && u == ir::kNone; ++s)
            if (src[s].kind == VICIOUS_GFX10_OP_VECTOR && src[s].b == 1 && (k = constant(src[1 - s]))) u = inst->read(ir::V(src[s].a));
        if (u == ir::kNone) return TRUE_;
        const auto& [is_of, other_of] = holding(*k);
        auto of = [&](const Of& m) {
            const auto it = m.find(u);
            return lanes.at_use(it == m.end() ? FALSE_ : it->second, u, blk);
        };
        const Bool is = of(is_of), other = of(other_of);
        const auto bit = lanes.b.var(Atom{AtomKind::Lane, v, 0, 0});
        if (!bit) return TRUE_;
        const Bool yes = eq ? is : other, no = eq ? other : is;
        // (where it is known true the bit is set, where known false it is clear)
        const Bool a = lanes.or_(lanes.not_(yes), *bit);
        const Bool z = lanes.or_(lanes.not_(no), lanes.not_(*bit));
        return lanes.and_(a, z);
    }

    // The lanes in which each value of the kept code holds constant `k`, and
    // those in which it holds another constant: written by a plain v_mov_b32 of a
    // constant or copied.
    const std::pair<Of, Of>& holding(uint32_t k) {
        const auto [slot_, fresh] = by_constant.try_emplace(k);
        if (!fresh) return slot_->second;
        Of is, other;
        auto of = [&](const Of& m, const Inst& inst, size_t b, Reg r) {
            const auto u = lanes.used(m, inst, b, {r});
            return u.empty() ? FALSE_ : u.front().second;
        };
        bool changed = true;
        while (changed && !lanes.b.overflowed()) {
            changed = false;
            for (size_t b : kept.order) {
                const Block& block = p.blocks[b];
                if (kept.phis(b))
                    for (const auto& ph : block.phis) {
                        changed |= raise(lanes, is, ph.value, lanes.phi(is, b, ph));
                        changed |= raise(lanes, other, ph.value, lanes.phi(other, b, ph));
                    }
                for (size_t i = 0; i < block.insts.size(); ++i) {
                    if (!kept.inst(b, i)) continue;
                    const Inst& inst = block.insts[i];
                    Bool new_is = FALSE_, new_other = FALSE_;
                    if (inst.name == "v_mov_b32" && is_valu(inst) && plain_valu(inst.fields)) {
                        const auto src = ir::ops(inst.fields);
                        const auto c = src.empty() ? std::nullopt : constant(src[0]);
                        if (c) {
                            (*c == k ? new_is : new_other) = TRUE_;
                        } else if (!src.empty() && src[0].kind == VICIOUS_GFX10_OP_VECTOR && src[0].b == 1) {
                            new_is = of(is, inst, b, ir::V(src[0].a));
                            new_other = of(other, inst, b, ir::V(src[0].a));
                        }
                    }
                    for (const auto& [r, w] : inst.writes) {
                        changed |= raise(lanes, is, w, lanes.written(is, inst, b, i, r, new_is));
                        changed |= raise(lanes, other, w, lanes.written(other, inst, b, i, r, new_other));
                    }
                }
            }
            for (const auto& [v, c] : kept.through(lanes, is)) changed |= raise(lanes, is, v, c);
            for (const auto& [v, c] : kept.through(lanes, other)) changed |= raise(lanes, other, v, c);
        }
        auto& out = by_constant[k];
        out = {std::move(is), std::move(other)};
        return out;
    }
};

using At = std::map<size_t, std::tuple<size_t, Listed, size_t, size_t>>;

// The uses of the node pointers' values (committed and candidate) and of the
// bases loaded through them (memory_check). What derives from them is
// followed by Kept::derive, each value with the lanes in which it does; a use
// counts only if some lane can run it with that condition holding. With
// `facts` (the programs whose sites give matrix or corner fields) a compare of a
// pointer's kind that no triangle's kind changes reads it as the status test
// does.
void pointer_uses(const Program& p, const Kept& kept, Lanes& lanes, const At& at,
                  const std::vector<std::unordered_set<Value>>& committed,
                  const std::vector<std::unordered_set<Value>>& candidate, const std::unordered_set<Value>& bases,
                  Facts* facts) {
    // Values made from a pointer; those that are not the pointer itself (a
    // copy, or a join with values not made from one); compare results that
    // only choose; and values that are a node pointer's kind where it is the
    // pointer itself. Each with its lanes.
    Of made_, inexact, chooser, kinds;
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
        if (inst.name != "v_cndmask_b32" && !ir::starts(inst.name, "s_cselect")) return false;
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
                for (const auto& ph : block.phis)
                    // (a mask joined from a chooser's lanes chooses in them)
                    for (Of* of : {&made_, &inexact, &chooser, &kinds}) changed |= raise(lanes, *of, ph.value, lanes.phi(*of, b, ph));
            for (size_t i = 0; i < block.insts.size(); ++i) {
                if (!kept.inst(b, i)) continue;
                const Inst& inst = block.insts[i];
                // (no lane runs `inst` against what its guard's compares are
                // known by)
                const Bool known = facts ? facts->at(b, i) : TRUE_;
                const auto operands = reads_of(p, inst);
                const auto read = lanes.used(made_, inst, b, operands);
                std::vector<std::pair<Reg, Bool>> conditions;
                for (const auto& u : lanes.used(chooser, inst, b, operands))
                    if (select_condition(inst, u.first)) conditions.push_back(u);
                const Bool chosen = union_(conditions);
                if (const auto r = facts ? pointer_kind(inst) : std::nullopt) {
                    const Bool all = union_(lanes.used(made_, inst, b, {*r}));
                    const Bool not_itself = union_(lanes.used(inexact, inst, b, {*r}));
                    const Bool nv = lanes.and_(all, lanes.not_(not_itself));
                    for (const auto& [w, v] : inst.writes) changed |= raise(lanes, kinds, v, lanes.written(kinds, inst, b, i, w, nv));
                }
                Bool new_made = FALSE_, new_inexact = FALSE_;
                // (each read a status test, or a kind test of a kind in every
                // lane it is read)
                bool all_tests = true, any_other = false, data_read = false;
                for (const auto& [r, c] : read) {
                    bool test = status_test(inst, r);
                    if (!test && facts && kind_test(inst, r)) {
                        const auto k = lanes.used(kinds, inst, b, {r});
                        test = lanes.and_(c, lanes.not_(k.empty() ? FALSE_ : k.front().second)) == FALSE_;
                    }
                    all_tests &= test;
                    any_other |= !test;
                }
                if (const auto d = data_sources(inst))
                    for (const auto& [r, c] : read) data_read |= contains(*d, r);
                if (!read.empty() && compare(inst) && !all_tests) {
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
                    const Bool not_itself = copy ? union_(lanes.used(inexact, inst, b, operands)) : all;
                    new_inexact = lanes.or_(not_itself, chosen);
                }
                // (a guarded write keeps the old value in the other lanes, made or not)
                new_made = lanes.and_(new_made, known);
                new_inexact = lanes.and_(new_inexact, known);
                for (const auto& [r, w] : inst.writes) {
                    changed |= raise(lanes, made_, w, lanes.written(made_, inst, b, i, r, new_made));
                    changed |= raise(lanes, inexact, w, lanes.written(inexact, inst, b, i, r, new_inexact));
                }
            }
        }
        for (Of* of : {&made_, &inexact, &chooser, &kinds})
            for (const auto& [v, c] : kept.through(lanes, *of)) changed |= raise(lanes, *of, v, c);
    }
    if (lanes.b.overflowed()) fail(TOO_LARGE);
    auto runs = [&](size_t b, size_t i, Bool c) { return facts ? facts->runs(b, i, c) : lanes.runs(b, i, c); };
    for (const auto& [b, i] : kept.insts()) {
        const Inst& inst = p.blocks[b].insts[i];
        const auto operands = reads_of(p, inst);
        const size_t o = inst.machine.offset;
        for (const auto& [r, c] : lanes.used(chooser, inst, b, operands))
            if (!select_condition(inst, r) && runs(b, i, c))
                fail("a compare of a node pointer's value chooses other than between values: " + reg_name(r) + " at " +
                     hex(o) + " (" + std::string(inst.name) + ")");
        for (const auto& [r, c] : lanes.used(made_, inst, b, operands)) {
            if (!runs(b, i, c)) continue;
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

// The unknown bits of the result of `inst` where an operand has the unknown
// bits `unknown_`: for a plain 32-bit integer add or subtract (no clamp: it
// wraps), whose result's bit k comes from the operands' bits 0 to k only, every
// bit from the lowest of them up. None: the instruction is not one of them.
std::optional<uint32_t> low_bits(const Inst& inst, uint32_t unknown_) {
    if (unknown_ == 0 || !plain_valu(inst.fields) || ir::ops(inst.fields).size() != 2) return std::nullopt;
    if (inst.name != "v_add_nc_u32" && inst.name != "v_sub_nc_u32" && inst.name != "v_subrev_nc_u32") return std::nullopt;
    return ~((1u << std::countr_zero(unknown_)) - 1);
}

// memory_check's last item: no use of a field load keeps bits the query does
// not give.
//
// The loaded value is followed as it is, with the lanes in which each value
// holds it (the load's own value where the load runs): into phis and, in the
// lanes outside its guard, through a vector write under a guard (the old value
// kept), and through the walks (Kept::through); not through any instruction
// that computes from it, each of which is a use. A use counts where some lane
// can run it with the value there. A use that drops the unknown bits ends there;
// a right shift of it by a constant keeps those it shifts down, an integer add
// or subtract of it (low_bits) has unknown bits from the lowest of them up, and
// the result of either is followed in turn as the load's is.
void unknown_bits(const Program& p, const Kept& kept, Lanes& lanes, const At& at) {
    // A value to follow: its field's load, the instruction that makes it, and
    // the bits of it the query does not give.
    struct Step {
        size_t load;
        Field field;
        size_t b, i;
        uint32_t unknown_;
    };
    // (`at` is ordered by offset)
    const auto insts = kept.insts();
    std::vector<Step> work;
    for (const auto& [o, entry] : at) {
        const auto& [site_k, what, b, i] = entry;
        // (a body the query does not run, kept by a site for the other checks,
        // gives no field)
        if (what.kind == Listed::Candidate && kept.sites[site_k].opaque_query()) continue;
        if (const auto field = what.field(); field && unknown(*field) != 0) work.push_back({o, *field, b, i, unknown(*field)});
    }
    std::set<std::tuple<size_t, size_t, uint32_t>> seen;
    while (!work.empty()) {
        const auto [o, field, b, i, unknown_] = work.back();
        work.pop_back();
        if (!seen.insert({b, i, unknown_}).second) continue;
        // (the load's own value holds the field where it runs; elsewhere its old value)
        Of holds;
        bool changed = true;
        while (changed && !lanes.b.overflowed()) {
            changed = false;
            for (size_t blk : kept.order) {
                const Block& block = p.blocks[blk];
                if (kept.phis(blk))
                    for (const auto& ph : block.phis) changed |= raise(lanes, holds, ph.value, lanes.phi(holds, blk, ph));
                for (size_t k = 0; k < block.insts.size(); ++k) {
                    if (!kept.inst(blk, k)) continue;
                    const Inst& inst = block.insts[k];
                    const Bool nv = (blk == b && k == i) ? TRUE_ : FALSE_;
                    for (const auto& [r, w] : inst.writes) changed |= raise(lanes, holds, w, lanes.written(holds, inst, blk, k, r, nv));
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
                    fail("the field load at " + hex(o) + " (" + field_name(field) + ") is read at " +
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
                // (the unknown bits of a result that keeps some of them: its
                // uses must drop those)
                std::optional<uint32_t> rest;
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
                        if (!drops && s && *s >= 1 && *s < 32 && inst.writes.size() == 1) rest = unknown_ >> *s;
                    } else if (name == "v_bfe_u32" && src.size() == 3 && self(src[0])) {
                        const auto off = kn(1), width = kn(2);
                        drops = off && width && *off < 32 && *width < 32 &&
                                ((unknown_ >> *off) & ((1u << *width) - 1)) == 0;
                    } else {
                        rest = low_bits(inst, unknown_);
                    }
                }
                if (drops) continue;
                if (rest) {
                    work.push_back({o, field, blk, k, *rest});
                    continue;
                }
                fail("the field load at " + hex(o) + " (" + field_name(field) + "): its use at " +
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
//   committed pointers of its site or group; a candidate field load, a
//   global_load_dword in its site's body whose address comes from the
//   candidate's pointers;
// - a node pointer's value is read only by the committed-status test (the
//   pointer itself, not a value made from it), by address arithmetic, and by
//   compares whose results only choose between values (the condition of a
//   select): what derives from it ends in listed loads' addresses;
// - a field load whose value has bits the query does not give (unknown) is
//   used only by an AND with a constant, a right shift by a constant or a
//   bit-field extract of constants that drops them, there or after further
//   shifts and adds.
//
// Derives: through phis and the data operands of ALU instructions (a
// compare's result and a select's condition carry nothing), and a walk, taken
// as its query, passes on what enters E in a register it does not give as an
// output.
void memory_check(const Entry& entry, const Program& p, Lanes& lanes, const std::vector<std::vector<bool>>& walks,
                  const std::vector<std::optional<Range>>& ranges) {
    const List<Site> sites = entry.sites;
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
        const auto words = view_words(p, site.view_load());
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
            fail("the node test at " + hex(site.test) + " does not take its nodes from the view loaded at " +
                 hex(site.view_load()));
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
        // (a matrix's or corners' elements may be a load of several dwords)
        case Listed::Committed:
            ok = !inside(b) && (load.name == "global_load_dword" ||
                                (extended(what.f) && (load.name == "global_load_dwordx2" || load.name == "global_load_dwordx3" ||
                                                      load.name == "global_load_dwordx4")));
            break;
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
        // One VGPR, or for a matrix's or corners' elements one each, within the
        // 12 or 9.
        size_t width = 1;
        if (what.kind != Listed::Root && extended(what.f))
            width = what.f >= Field::Corner ? 9 - (uint8_t(what.f) - uint8_t(Field::Corner))
                                            : 12 - (uint8_t(what.f) - uint8_t(Field::ObjectToWorld));
        if (what.kind != Listed::Root &&
            (load.writes.empty() || load.writes.size() > width ||
             std::any_of(load.writes.begin(), load.writes.end(), [](const auto& w) { return !ir::is_v(w.first); })))
            fail("the field load at " + hex(o) + " writes other than its field's VGPRs");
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
    auto pointer_regs = [](List<Named> list, bool scalars, std::vector<Reg> out = {}) {
        for (const auto& o : list)
            if (pointer(o.second)) out.push_back(scalars ? ir::S(o.first) : ir::V(o.first));
        return out;
    };
    std::vector<std::unordered_set<Value>> committed, candidate;
    for (size_t k = 0; k < sites.size(); ++k) {
        const Range* r = ranges[k] ? &*ranges[k] : nullptr;
        committed.push_back(walk_values(p, walks[k], r, pointer_regs(sites[k].outputs, false)));
        std::vector<Reg> regs;
        if (sites[k].body) regs = pointer_regs(sites[k].body->scalars, true, pointer_regs(sites[k].body->candidates, false));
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
    // (followed outside the walks), a field from its site's (or group's)
    // pointers and the bases loaded through them.
    for (const auto& [o, e] : at) {
        const auto& [k, what, b, i] = e;
        std::unordered_set<Value> from;
        const char* whose;
        if (what.kind == Listed::Root) {
            from = views[k];
            whose = "view";
        } else if (what.kind == Listed::Committed) {
            const auto g = sites[k].members(k);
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
    // (what compares with constants say, only for the programs whose sites give
    // matrix or corner fields)
    std::optional<Facts> facts;
    if (std::any_of(sites.begin(), sites.end(), [](const Site& s) { return s.extended_fields(); })) facts.emplace(p, kept, lanes);
    pointer_uses(p, kept, lanes, at, committed, candidate, bases, facts ? &*facts : nullptr);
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
        auto unread = [&](Reg r) {
            return ir::is_v(r) && std::find(entry.unread.begin(), entry.unread.end(), ir::number(r)) != entry.unread.end();
        };
        for (const auto& [r, reads] : live[end.x])
            if (!is_exec(p, r) && defined.contains(r) && !end.site->output(r) && !unread(r) && may_read(lanes, x, reads))
                fail("site " + std::to_string(k) + " (E " + hex(end.site->entry) + "): live out: " + reg_name(r) +
                     ", which the walk defines, may be read after X and is not listed");
        if (body) {
            for (const auto& [r, reads] : at_c[k]) {
                bool in_body = false;
                // (an entry's unread register: its reads of other lanes are
                // those after X)
                for (const auto& [b, c] : reads) in_body |= b == ANYWHERE ? !unread(r) : bool(body->blocks[b]);
                if (!is_exec(p, r) && defined.contains(r) && !end.site->candidate(r) && !end.site->entry_in_body(r) && in_body)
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

// Each site's flags and mask are ones a query takes: at most one opacity flag,
// at most one facing culled, a mask of eight bits or an SGPR's.
void check_parameters(const Entry& entry) {
    constexpr uint32_t supported = FORCE_OPAQUE | FORCE_NON_OPAQUE | ACCEPT_FIRST_HIT_AND_END_SEARCH |
                                   CULL_BACK_FACING_TRIANGLES | CULL_FRONT_FACING_TRIANGLES | CULL_NON_OPAQUE |
                                   SKIP_PROCEDURAL_PRIMITIVES;
    for (const Site& s : entry.sites) {
        const uint32_t opacity = s.flags & (FORCE_OPAQUE | FORCE_NON_OPAQUE | CULL_NON_OPAQUE);
        const uint32_t facing = s.flags & (CULL_BACK_FACING_TRIANGLES | CULL_FRONT_FACING_TRIANGLES);
        if ((s.flags & ~supported) != 0 || std::popcount(opacity) > 1 || std::popcount(facing) > 1)
            fail("unsupported ray flags " + hex(s.flags));
        if ((s.mask & ~(MASK_SGPR | 0xFF)) != 0 || ((s.mask & MASK_SGPR) != 0 && uint8_t(s.mask) >= ir::kVcc))
            fail("invalid instance mask " + hex(s.mask));
    }
}

// The groups (Site::group): each names other sites of the program, each of
// which names the same group; where a group lists committed field loads, every
// site of it writes committed field registers, the same number.
void group_check(List<Site> sites) {
    auto writes_fields = [](const Site& s) { return s.body || s.extended_fields(); };
    for (size_t k = 0; k < sites.size(); ++k) {
        const Site& site = sites[k];
        auto at = [&](const char* why) { return "site " + std::to_string(k) + " (E " + hex(site.entry) + "): group: " + why; };
        const auto g = site.members(k);
        if (std::find(site.group.begin(), site.group.end(), k) != site.group.end()) fail(at("it names itself"));
        if (g.size() != site.group.size() + 1) fail(at("a site named twice"));
        if (g.back() >= sites.size()) fail(at("a site the program does not have"));
        bool loads = false, all_write = true;
        for (size_t m : g) {
            if (sites[m].members(m) != g) fail(at("another site of it names another group"));
            if (sites[m].extended_fields() != site.extended_fields()) fail(at("one site gives extended fields and another does not"));
            loads |= !sites[m].loads.empty();
            all_write &= writes_fields(sites[m]);
        }
        if (loads && !all_write) fail(at("committed field loads with a site that writes no field registers"));
    }
}

// The spare VGPRs of a program whose registers end below `base`: for each site
// the first of the committed field registers it writes (Planned::fields), and
// how many registers from `base` the substitution takes. A program with a
// candidate body or extended fields takes SHARED_SPARES from `base`, and each
// group (or lone site) that lists committed field loads or gives extended fields
// a block of its committed_field_count after them; a group that does neither
// writes its committed fields into the shared candidate field registers.
std::pair<std::vector<uint8_t>, uint8_t> spares_of(List<Site> sites, uint16_t base) {
    std::vector<uint8_t> fields(sites.size(), 0);
    if (std::none_of(sites.begin(), sites.end(), [](const Site& s) { return s.body || s.extended_fields(); })) return {fields, 0};
    uint32_t next = base + SHARED_SPARES;
    std::vector<bool> placed(sites.size(), false);
    for (size_t k = 0; k < sites.size(); ++k) {
        if (placed[k]) continue;
        const auto g = sites[k].members(k);
        const bool block = sites[k].extended_fields() ||
                           std::any_of(g.begin(), g.end(), [&](size_t m) { return !sites[m].loads.empty(); });
        const uint32_t start = block ? next : base + CANDIDATE_FIELDS;
        if (block) next += sites[k].committed_field_count();
        for (size_t m : g) {
            fields[m] = uint8_t(start);
            placed[m] = true;
        }
    }
    if (next > 256) fail("no spare VGPR for the queries: " + std::to_string(next - base) + " from v" + std::to_string(base));
    return {std::move(fields), uint8_t(next - base)};
}

// The distinct structure views a program's sites trace from tables: a view
// load's descriptor as resource tracking finds it (its root parameter and byte
// offset: a program that loads one descriptor again before each walk traces one
// view), or, where it is not found at a fixed place, the load itself. The
// lowering numbers them the same way.
size_t view_descriptors(List<Site> sites, const Program& p, const resource::Resources* res) {
    std::set<std::pair<size_t, size_t>> out;
    for (const Site& site : sites) {
        // (a view from the view heap takes no structure slot)
        if (site.heap_view()) continue;
        std::pair<size_t, size_t> key{SIZE_MAX - 1, site.view};
        if (const auto at = unique_inst(p, site.view); at && res)
            for (const auto& [where, a] : res->scalar)
                if (where == *at && a.dynamic == ir::kNone) key = {a.param, a.offset};
        out.insert(key);
    }
    return out.size();
}

// A site's view from the view heap: a descriptor the program picks from it by an
// index it computes, as resource tracking finds the load.
bool picked_from_heap(const Site& site, const native::NativeProgram& native, const Program& p, const resource::Resources* res) {
    const auto at = unique_inst(p, site.view_load());
    if (!at || !res) return false;
    for (const auto& [where, a] : res->scalar)
        if (where == *at)
            return a.dynamic != ir::kNone && a.param < native.layout.size() &&
                   native.layout[a.param].root == resource::RootType::ResourceHeap;
    return false;
}

Plan check_all(const Entry& entry, const native::NativeProgram& native, const Program& p) {
    check_parameters(entry);
    if (const auto* io = std::get_if<native::ComputeIo>(&native.io); io && p.wave64)
        whole_waves(io->threads[0] * io->threads[1] * io->threads[2]);
    const uint32_t first = first_ordinal(entry.hash);
    group_check(entry.sites);
    // Spare VGPRs: above every register the program names.
    const auto top = highest_vgpr(p);
    const uint16_t spare = std::max<uint16_t>(p.vgprs, top ? uint16_t(*top + 1) : uint16_t(0));
    const auto [field_blocks, reserved] = spares_of(entry.sites, spare);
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
        std::optional<std::array<uint8_t, 4>> waterfall;
        try {
            w = check_site(site, p);
            meanings_check(site);
        } catch (const Failed& f) {
            fail(at(f.why));
        }
        try {
            if (site.body) range = check_body(site, *site.body, p, w, entry.own_lanes);
            if (range && !site.opaque_query()) {
                if (p.wave64) wave64_body_check(p, *range, res ? res->waterfall.reads : std::vector<Value>{}, entry.own_lanes);
                vcc = vcc_keeper(p, w, *range);
                if (range->waterfall) waterfall = waterfall_sgprs(p, w, *range, vcc);
            }
        } catch (const Failed& f) {
            fail(at(f.why));
        }
        walks.push_back(w);
        ranges.push_back(range);
        const size_t e = block_at(p, site.entry).value_or(0), x = block_at(p, site.exit).value_or(0);
        sites.push_back(Planned{first + uint32_t(k), &site, uint8_t(spare), field_blocks[k], e, x, range, vcc, waterfall});
    }
    // Each of the lanes' own reads the entry lists is one in a candidate body the
    // lowering emits (own_lane_check has proven it), and not at C, where the
    // substitution puts reads of its own.
    for (size_t o : entry.own_lanes) {
        const auto at = unique_inst(p, o);
        bool inside = false, at_c = false;
        for (size_t k = 0; k < ranges.size(); ++k) {
            inside |= at && ranges[k] && !entry.sites[k].opaque_query() && ranges[k]->contains(at->first, at->second);
            at_c |= entry.sites[k].body && entry.sites[k].body->c == o;
        }
        if (!inside || at_c) fail("the lane's own read listed at " + hex(o) + " is not one in a candidate body");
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
                           // (one query at E writes no VCC)
                           sites[k].vcc.has_value() || site.opaque_query()});
    }
    // EXEC at X as the query leaves it.
    for (size_t k = 0; k < walks.size(); ++k)
        if (!exec_kept(p, walks[k], ends[k].e, ends[k].x))
            fail("site " + std::to_string(k) + " (E " + hex(ends[k].site->entry) +
                 "): EXEC at X: X does not set it and the walk may leave it other than at E");
    if (view_descriptors(entry.sites, p, res ? &*res : nullptr) > RTAS_VIEWS)
        fail("more structure views than the " + std::to_string(RTAS_VIEWS) + " structure slots");
    for (size_t k = 0; k < entry.sites.size(); ++k)
        if (const Site& site = entry.sites[k]; site.heap_view() && !picked_from_heap(site, native, p, res ? &*res : nullptr))
            fail("site " + std::to_string(k) + " (E " + hex(site.entry) + "): the view load at " + hex(site.view_load()) +
                 " is not of a descriptor the program picks from the view heap");
    Lanes lanes(p, st, res ? &*res : nullptr);
    lanes.set_walks(walks);
    // A body run once per instance reads, by each v_readfirstlane_b32, a value
    // alike in every lane it runs in (first_lane_check): each lane's own. So do
    // the reads the entry makes each lane's own, in any body (checked above).
    for (size_t b = 0; b < p.blocks.size(); ++b)
        for (size_t i = 0; i < p.blocks[b].insts.size(); ++i) {
            const Inst& inst = p.blocks[b].insts[i];
            if (inst.name != "v_readfirstlane_b32") continue;
            const bool per_instance = std::any_of(ranges.begin(), ranges.end(), [&](const auto& r) { return r && r->waterfall && r->contains(b, i); });
            if (per_instance || std::find(entry.own_lanes.begin(), entry.own_lanes.end(), inst.machine.offset) != entry.own_lanes.end())
                for (const auto& w : inst.writes) lanes.own.insert(w.second);
        }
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
    return Plan{std::move(sites), reserved, nullptr};
}

// The substitution ---------------------------------------------------------------------------

// What a listed load becomes.
struct Source {
    enum Kind : uint8_t { Const, Reg } kind = Const;
    uint8_t n = 0;
};

// What a listed load of `field` becomes, the query's field registers from
// `fields`.
Source field_source(Field field, uint8_t fields) {
    const auto k = slot(field);
    return k ? Source{Source::Reg, uint8_t(fields + *k)} : Source{Source::Const, constant_of(field)};
}

// The listed load at `offset` (in every block holding it) replaced by a copy
// of `from` into its destination: v_mov_b32 or s_mov_b32; a load of several
// dwords by one copy a dword, of `from` and the registers after it. Nullptr when
// done, else what failed.
const char* replace_load(std::vector<Block>& blocks, size_t offset, Source from, bool wave64, uint16_t vgprs) {
    bool found = false;
    for (Block& block : blocks)
        for (size_t i = 0; i < block.insts.size(); ++i) {
            if (block.insts[i].machine.offset != offset) continue;
            found = true;
            std::vector<Inst> copies;
            for (const auto& [dst, value] : block.insts[i].writes) {
                const size_t n = copies.size();
                uint32_t src;
                if (from.kind == Source::Const && from.n <= 64)
                    // (inline constants 0 to 64 are codes 128 to 192)
                    src = 128 + uint32_t(from.n);
                else if (from.kind == Source::Reg && from.n + n < 256)
                    src = 256 + uint32_t(from.n + n);
                else
                    return "listed load replacement";
                gfx10::Instruction machine;
                machine.offset = offset;
                if (ir::is_v(dst)) {
                    // v_mov_b32 v<dst>, src
                    machine.encoding = gfx10::Encoding::Vop1;
                    machine.opcode = 1;
                    machine.words = {0x7E00'0000u | uint32_t(ir::number(dst)) << 17 | 1u << 9 | src};
                } else if (ir::is_s(dst) && from.kind == Source::Const && ir::number(dst) < 106) {
                    // s_mov_b32 s<dst>, constant
                    machine.encoding = gfx10::Encoding::Sop1;
                    machine.opcode = 3;
                    machine.words = {0xBE80'0000u | uint32_t(ir::number(dst)) << 16 | 3u << 8 | src};
                } else {
                    return "listed load destination";
                }
                Inst made_inst;
                ir::Error e;
                if (ir::inst_of(std::move(machine), wave64, vgprs, made_inst, e) != 0) return "listed load replacement";
                copies.push_back(std::move(made_inst));
            }
            if (copies.empty()) return "listed load destination";
            const auto at = block.insts.erase(block.insts.begin() + ptrdiff_t(i));
            block.insts.insert(at, copies.begin(), copies.end());
            i += copies.size() - 1;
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
//
// A body run once per instance (Planned::waterfall): P' narrows EXEC to the
// lanes with a candidate (EXEC saved) and goes to W; W takes the first lane's
// candidate instance (its index, a candidate field) and the lanes at it into the
// body; after the commit the lanes left go round W again; then EXEC is put back
// and the loop goes on at P.
const char* body_loop(const Planned& planned, const Range& range, std::vector<Block>& blocks, bool wave64, uint16_t vgprs) {
    const Site& site = *planned.site;
    if (!site.body) return "body";
    const Body& body = *site.body;
    const size_t e = planned.e, x = planned.x;
    const Synthetic s = planned.synthetic(Kind::Candidate);
    for (const auto& [o, field] : site.loads) {
        if (const char* why = replace_load(blocks, o, field_source(field, planned.fields), wave64, vgprs)) return why;
    }
    for (const auto& [o, field] : body.loads) {
        if (const char* why = replace_load(blocks, o, field_source(field, uint8_t(s.spare + CANDIDATE_FIELDS)), wave64, vgprs))
            return why;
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
    std::vector<Block> last;
    if (planned.waterfall) {
        if (wave64) return "a body run once per instance in a wave64 program";
        const auto [saved, left, first, at_first] = *planned.waterfall;
        const uint32_t key = 256 + s.spare + CANDIDATE_FIELDS + *slot(Field::InstanceIndex);
        const size_t wf = n + 4 + size_t(c.second != 0), back = wf + 1;
        const char* why = nullptr;
        auto put = [&](std::vector<Inst>& into_, std::vector<uint32_t> words, gfx10::Encoding encoding, uint16_t opcode,
                       std::string_view named, size_t offset) {
            Inst made_inst;
            if (!why) why = encoded(std::move(words), encoding, opcode, named, offset, wave64, vgprs, made_inst);
            into_.push_back(std::move(made_inst));
        };
        const uint32_t exec = ir::kExec;
        // P': s_mov_b32 s<saved>, exec_lo; v_cmpx_ne_u32 exec_lo, 0, v<flag>
        put(added[1].insts, {0xBE80'0300u | uint32_t(saved) << 16 | exec}, gfx10::Encoding::Sop1, 3, "s_mov_b32", body.c);
        put(added[1].insts, {0x7C00'0000u | 0xD5u << 17 | flag << 9 | 128u}, gfx10::Encoding::Vopc, 0xD5, "v_cmpx_ne_u32", body.c);
        added[1].exit = ir::Exit::jump(wf);
        // W: v_readfirstlane_b32 s<first>, v<key>; v_cmp_eq_u32 s<at_first>,
        // s<first>, v<key>; s_and_saveexec_b32 s<left>, s<at_first>
        std::vector<Inst> w_insts;
        put(w_insts, {0x7E00'0400u | uint32_t(first) << 17 | key}, gfx10::Encoding::Vop1, 2, "v_readfirstlane_b32", body.c);
        put(w_insts, {0xD4C2'0000u | uint32_t(at_first), uint32_t(first) | key << 9}, gfx10::Encoding::Vop3, 0xC2, "v_cmp_eq_u32", body.c);
        put(w_insts, {0xBE80'3C00u | uint32_t(left) << 16 | uint32_t(at_first)}, gfx10::Encoding::Sop1, 0x3C, "s_and_saveexec_b32", body.c);
        // After the commit: s_andn2_b32 exec_lo, s<left>, exec_lo;
        // s_cbranch_execnz (to W); s_mov_b32 exec_lo, s<saved>
        put(added[2].insts, {0x8000'0000u | 0x14u << 23 | exec << 16 | exec << 8 | uint32_t(left)}, gfx10::Encoding::Sop2, 0x14, "s_andn2_b32", body.j);
        put(added[2].insts, {0xBF89'0000u}, gfx10::Encoding::Sopp, 9, "s_cbranch_execnz", body.j);
        added[2].exit = ir::Exit::branch(wf, back);
        std::vector<Inst> b_insts;
        put(b_insts, {0xBEFE'0300u | uint32_t(saved)}, gfx10::Encoding::Sop1, 3, "s_mov_b32", body.j);
        if (why) return why;
        last.push_back(make_block(body.c, std::move(w_insts), ir::Exit::jump(into)));
        last.push_back(make_block(body.j, std::move(b_insts), ir::Exit::jump(head)));
    }
    // (C's tail, if C was inside its block, after them)
    std::vector<Block> tail(std::make_move_iterator(blocks.begin() + ptrdiff_t(n)), std::make_move_iterator(blocks.end()));
    blocks.resize(n);
    for (auto& b : added) blocks.push_back(std::move(b));
    for (auto& b : tail) blocks.push_back(std::move(b));
    for (auto& b : last) blocks.push_back(std::move(b));
    return nullptr;
}

// The program's spare registers, `n` from the shared ones, 0 at its start.
void init(const Planned& planned, uint8_t n, std::vector<Block>& blocks, bool wave64) {
    const Synthetic i{Kind::Init, planned.ordinal, planned.spare, n};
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
        for (size_t r : site.roots)
            if (const char* why = replace_load(blocks, r, Source{Source::Const, 1}, wave64, vgprs)) return why;
        if (planned.body && !site.opaque_query()) {
            if (const char* why = body_loop(planned, *planned.body, blocks, wave64, vgprs)) return why;
        } else {
            const Synthetic q = planned.synthetic(Kind::Query);
            // (one query at E lists field loads only where it gives extended
            // fields)
            for (const auto& [o, field] : site.loads)
                if (const char* why = replace_load(blocks, o, field_source(field, planned.fields), wave64, vgprs)) return why;
            blocks[*e].insts.clear();
            blocks[*e].insts.push_back(q.inst(site.entry, wave64));
            blocks[*e].exit = ir::Exit::jump(*x);
        }
    }
    if (plan.spares != 0) init(plan.sites.front(), plan.spares, blocks, wave64);
    drop_unreachable(blocks);
    return nullptr;
}

// Loops taken pass by pass (Entry::unrolled) ------------------------------------------------

// Passes such a loop may take.
constexpr size_t UNROLLED_PASSES = 16;

// A loop to take pass by pass.
struct Passes {
    // Its blocks, the head first.
    std::vector<size_t> blocks;
    size_t latch = 0;
    // The block the latch leaves to.
    size_t out = 0;
    // Per pass: per (block, instruction) of an s_cselect_b32 or a block's
    // closing branch on SCC whose SCC the pass knows, its value.
    std::vector<std::map<std::pair<size_t, size_t>, bool>> known;
};

using Env = std::unordered_map<Value, uint32_t>;

// The value of scalar value `v` (SCC as 0 or 1) where it is fixed: made by
// scalar ALU instructions (moves, adds, shifts, bitwise operations, selects,
// compares) of constants and of the values `env` knows, followed back `depth`
// steps at most.
std::optional<uint32_t> scalar_value(const Program& p, const Defs& defs, Value v, const Env& env, uint32_t depth) {
    if (const auto it = env.find(v); it != env.end()) return it->second;
    const auto d = defs.find(v);
    if (depth == 0 || v == ir::kNone || d == defs.end()) return std::nullopt;
    const Inst& inst = p.blocks[d->second.first].insts[d->second.second];
    if (!is_form(inst, VICIOUS_GFX10_F_SOP)) return std::nullopt;
    const auto src = ir::ops(inst.fields);
    auto arg = [&](size_t n) -> std::optional<uint32_t> {
        if (n >= src.size()) return std::nullopt;
        if (src[n].kind == VICIOUS_GFX10_OP_SCALAR)
            return src[n].b == 1 ? scalar_value(p, defs, inst.read(ir::S(src[n].a)), env, depth - 1) : std::nullopt;
        return constant(src[n]);
    };
    const std::string_view name = inst.name;
    const auto a = arg(0);
    if (!a) return std::nullopt;
    if (inst.write(ir::kScc) == v) {
        const auto c = arg(1);
        if (!c || !ir::starts(name, "s_cmp_")) return std::nullopt;
        const bool u = ir::ends(name, "_u32");
        if (!u && !ir::ends(name, "_i32")) return std::nullopt;
        const std::string_view op = name.substr(6, name.size() - 10);
        const bool below = u ? *a < *c : int32_t(*a) < int32_t(*c), same = *a == *c;
        if (op == "eq") return same;
        if (op == "lg") return !same;
        if (op == "lt") return below;
        if (op == "le") return below || same;
        if (op == "gt") return !below && !same;
        if (op == "ge") return !below;
        return std::nullopt;
    }
    if (name == "s_mov_b32") return a;
    const auto c = arg(1);
    if (name == "s_cselect_b32") {
        const auto scc = scalar_value(p, defs, inst.read(ir::kScc), env, depth - 1);
        if (!scc) return std::nullopt;
        return *scc != 0 ? a : c;
    }
    if (!c) return std::nullopt;
    if (name == "s_add_i32" || name == "s_add_u32") return *a + *c;
    if (name == "s_sub_i32" || name == "s_sub_u32") return *a - *c;
    if (name == "s_mul_i32") return *a * *c;
    if (name == "s_lshl_b32") return *a << (*c & 31);
    if (name == "s_lshr_b32") return *a >> (*c & 31);
    if (name == "s_ashr_i32") return uint32_t(int32_t(*a) >> (*c & 31));
    if (name == "s_and_b32") return *a & *c;
    if (name == "s_or_b32") return *a | *c;
    if (name == "s_xor_b32") return *a ^ *c;
    return std::nullopt;
}

// The loop of `p` whose head is the block at `offset`, with what each of its
// passes knows: a loop with one back edge, from its latch, the only block that
// leaves the loop (one way to the head, the other out, on SCC), entered only at
// its head, and whose pass count the program fixes. Each phi of an SGPR at the
// head that comes in from before the loop with one constant starts known; each
// pass knows the scalars made of known ones and constants, the next pass's phis
// by what comes over the back edge. The latch's SCC must be known in every pass,
// and say "out" within UNROLLED_PASSES.
Passes loop_passes(const Program& p, size_t offset) {
    const auto h0 = block_at(p, offset);
    if (!h0) fail("no one block at the head");
    const size_t h = *h0, n = p.blocks.size();
    const auto order = ir::reverse_postorder(p.blocks);
    std::vector<size_t> index(n, SIZE_MAX);
    for (size_t k = 0; k < order.size(); ++k) index[order[k]] = k;
    std::optional<size_t> latch;
    for (size_t q : p.blocks[h].preds)
        if (index[q] != SIZE_MAX && index[q] >= index[h]) {
            if (latch) fail("not one back edge");
            latch = q;
        }
    if (!latch) fail("not one back edge");
    const size_t l = *latch;
    std::vector<bool> inside(n, false);
    inside[h] = true;
    std::vector<size_t> work{l};
    while (!work.empty()) {
        const size_t x = work.back();
        work.pop_back();
        if (inside[x]) continue;
        inside[x] = true;
        for (size_t q : p.blocks[x].preds) work.push_back(q);
    }
    Passes out;
    out.latch = l;
    out.blocks.push_back(h);
    for (size_t b = 0; b < n; ++b)
        if (inside[b] && b != h) out.blocks.push_back(b);
    std::optional<size_t> leaves;
    for (size_t b : out.blocks) {
        if (b != h)
            for (size_t q : p.blocks[b].preds)
                if (!inside[q]) fail("entered other than at its head");
        for (size_t s : p.blocks[b].exit.successors()) {
            if (inside[s]) continue;
            if (b != l || leaves) fail("left other than from its latch");
            leaves = s;
        }
    }
    if (!leaves) fail("never left");
    out.out = *leaves;
    const Block& end = p.blocks[l];
    if (end.exit.kind != ir::ExitKind::Branch || end.insts.empty()) fail("the latch does not branch");
    // (the SCC that goes round again)
    const std::string_view branch = end.insts.back().name;
    if (branch != "s_cbranch_scc1" && branch != "s_cbranch_scc0") fail("the latch does not branch on SCC");
    const bool again = (branch == "s_cbranch_scc1") == (end.exit.a == h);
    const Defs defs = inst_defs(p);
    const auto& preds = p.blocks[h].preds;
    const size_t back = size_t(std::find(preds.begin(), preds.end(), l) - preds.begin());
    std::vector<const ir::Phi*> phis;
    for (const auto& ph : p.blocks[h].phis)
        if (ir::is_s(ph.reg)) phis.push_back(&ph);
    Env env;
    for (const ir::Phi* ph : phis) {
        std::optional<uint32_t> from;
        bool one = true;
        for (size_t k = 0; k < ph->args.size(); ++k) {
            if (k == back) continue;
            const auto c = scalar_value(p, defs, ph->args[k], {}, 64);
            one &= c && (!from || *from == *c);
            from = c;
        }
        if (one && from) env[ph->value] = *from;
    }
    while (out.known.size() < UNROLLED_PASSES) {
        std::map<std::pair<size_t, size_t>, bool> now;
        for (size_t b : out.blocks) {
            const auto& insts = p.blocks[b].insts;
            for (size_t i = 0; i < insts.size(); ++i) {
                const std::string_view name = insts[i].name;
                const bool closes = i + 1 == insts.size() && p.blocks[b].exit.kind == ir::ExitKind::Branch &&
                                    (name == "s_cbranch_scc0" || name == "s_cbranch_scc1");
                if (name != "s_cselect_b32" && !closes) continue;
                if (const auto scc = scalar_value(p, defs, insts[i].read(ir::kScc), env, 64)) now[{b, i}] = *scc != 0;
            }
        }
        const auto at_latch = now.find({l, end.insts.size() - 1});
        if (at_latch == now.end()) fail("the latch's SCC is not known in every pass");
        const bool scc = at_latch->second;
        out.known.push_back(std::move(now));
        if (scc != again) return out;
        Env next;
        for (const ir::Phi* ph : phis)
            if (const auto c = scalar_value(p, defs, ph->args[back], env, 64)) next[ph->value] = *c;
        env = std::move(next);
    }
    fail("more passes than are taken apart");
}

// `inst`, an s_cselect_b32, as the s_mov_b32 of the operand it picks where SCC is
// `scc`.
const char* picked(const Inst& inst, bool scc, bool wave64, uint16_t vgprs, Inst& out) {
    const auto& words = inst.machine.words;
    if (words.empty()) return "a select taken apart";
    const uint32_t w = words[0], code = scc ? w & 0xFF : w >> 8 & 0xFF;
    std::vector<uint32_t> made_words{0xBE80'0300u | (w >> 16 & 0x7F) << 16 | code};
    // (a literal follows)
    if (code == 255) {
        if (words.size() < 2) return "a select taken apart";
        made_words.push_back(words[1]);
    }
    return encoded(std::move(made_words), gfx10::Encoding::Sop1, 3, "s_mov_b32", inst.machine.offset, wave64, vgprs, out);
}

// The edit of the blocks (without phis) for one loop: a copy per pass, each
// copy's latch going on to the next copy's head and the last copy's out.
const char* unroll_edit(const Passes& passes, std::vector<Block>& blocks, bool wave64, uint16_t vgprs) {
    const size_t count = passes.known.size(), base = blocks.size(), size = passes.blocks.size();
    std::unordered_map<size_t, size_t> place;
    for (size_t k = 0; k < size; ++k) place[passes.blocks[k]] = k;
    // (copy `k` of loop block `b`; copy 0 is the block itself)
    auto copy = [&](size_t k, size_t b) { return k == 0 ? b : base + (k - 1) * size + place.at(b); };
    auto within = [&](size_t k, size_t s) { return place.contains(s) ? copy(k, s) : s; };
    for (size_t k = 1; k < count; ++k)
        for (size_t b : passes.blocks) {
            Block c = blocks[b];
            if (c.exit.kind == ir::ExitKind::Jump)
                c.exit = ir::Exit::jump(within(k, c.exit.a));
            else if (c.exit.kind == ir::ExitKind::Branch)
                c.exit = ir::Exit::branch(within(k, c.exit.a), within(k, c.exit.b));
            blocks.push_back(std::move(c));
        }
    for (size_t k = 0; k < count; ++k) {
        for (const auto& [where, scc] : passes.known[k]) {
            Block& block = blocks[copy(k, where.first)];
            Inst& inst = block.insts[where.second];
            if (inst.name == "s_cselect_b32") {
                Inst made_inst;
                if (const char* why = picked(inst, scc, wave64, vgprs, made_inst)) return why;
                inst = std::move(made_inst);
            } else if (where.first != passes.latch) {
                const size_t to = scc == (inst.name == "s_cbranch_scc1") ? block.exit.a : block.exit.b;
                block.insts.pop_back();
                block.exit = ir::Exit::jump(to);
            }
        }
        // (the latch: on to the next pass's head, or out after the last)
        Block& l = blocks[copy(k, passes.latch)];
        l.insts.pop_back();
        l.exit = ir::Exit::jump(k + 1 < count ? copy(k + 1, passes.blocks[0]) : passes.out);
    }
    return nullptr;
}

// `p` built anew after `change` edited its blocks (registers named, no phis).
bool rebuilt_with(const Program& p, Program& out, ir::Error& error, const std::function<const char*(std::vector<Block>&)>& change) {
    std::vector<Block> blocks = p.blocks;
    for (Block& block : blocks) block.phis.clear();
    if (const char* what = change(blocks)) {
        error = ir::unsupported(0, what);
        return false;
    }
    for (Block& block : blocks) block.preds.clear();
    return ir::rebuilt(std::move(blocks), p.wave64, p.vgprs, out, error);
}

// `p` with each loop the entry lists taken pass by pass; null where it lists
// none. A listed loop is copied once per pass; in each copy, an s_cselect_b32
// whose SCC that pass knows becomes an s_mov_b32 of the operand it picks, and a
// branch on such an SCC a jump. The same program: each pass runs as before, the
// choices it makes on scalars the program fixes made already; the checks then
// follow each pass's values apart (a select on an s_cselect_b32 of EXEC reads
// its operands only in the lanes that pick them, Lanes::pick).
std::shared_ptr<const Program> unrolled(const Entry& entry, const Program& p) {
    std::shared_ptr<Program> q;
    for (size_t head : entry.unrolled) {
        const Program& from = q ? *q : p;
        auto at = [&](const std::string& why) { return "the loop at " + hex(head) + ": " + why; };
        auto next = std::make_shared<Program>();
        ir::Error e;
        try {
            const Passes passes = loop_passes(from, head);
            if (!rebuilt_with(from, *next, e, [&](std::vector<Block>& blocks) { return unroll_edit(passes, blocks, p.wave64, p.vgprs); }))
                fail(error_text(e));
        } catch (const Failed& f) {
            fail(at(f.why));
        }
        q = std::move(next);
    }
    return q;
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
        auto taken = unrolled(*entry, p);
        Plan made_plan = check_all(*entry, native, taken ? *taken : p);
        made_plan.unrolled = std::move(taken);
        return Planning{std::move(made_plan)};
    } catch (const Failed& f) {
        return Planning{f.why};
    }
}

std::vector<bool> candidate_loops(const Program& p) {
    const size_t n = p.blocks.size();
    std::vector<bool> inside(n, false);
    const auto order = ir::reverse_postorder(p.blocks);
    std::vector<size_t> index(n, SIZE_MAX);
    for (size_t k = 0; k < order.size(); ++k) index[order[k]] = k;
    for (size_t h : order) {
        const auto& insts = p.blocks[h].insts;
        if (std::none_of(insts.begin(), insts.end(), [](const Inst& i) {
                const auto s = Synthetic::of(i.machine);
                return s && s->kind == Kind::Proceed;
            }))
            continue;
        inside[h] = true;
        std::vector<bool> seen(n, false);
        // (a back edge: from a block not before P in reverse postorder)
        std::vector<size_t> work;
        for (size_t q : p.blocks[h].preds)
            if (index[q] != SIZE_MAX && index[q] >= index[h]) work.push_back(q);
        while (!work.empty()) {
            const size_t b = work.back();
            work.pop_back();
            if (b == h || seen[b]) continue;
            seen[b] = inside[b] = true;
            for (size_t q : p.blocks[b].preds)
                if (index[q] != SIZE_MAX) work.push_back(q);
        }
    }
    return inside;
}

bool apply(const Plan& plan, const Program& p, Program& out, ir::Error& error) {
    return rebuilt_with(plan.unrolled ? *plan.unrolled : p, out, error,
                        [&](std::vector<Block>& blocks) { return edit(plan, blocks, p.wave64, p.vgprs); });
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
    if (!loops_kept(native, pl.unrolled ? *pl.unrolled : p, q)) {
        note(hash, "translated with its walks: a per-lane resource loop proven on the program is not proven with the queries");
        return std::nullopt;
    }
    note(hash, std::to_string(pl.len()) + " sites as host ray queries, " + pl.mode());
    return q;
}

void own_lane_reads(const Program& p, resource::Waterfall& out) {
    std::optional<Synthetic> walk;
    for (size_t b = 0; b < p.blocks.size() && !walk; ++b)
        for (size_t i = 0; i < p.blocks[b].insts.size() && !walk; ++i) walk = Synthetic::of(p.blocks[b].insts[i].machine);
    if (!walk) return;
    uint32_t first = 0;
    const Entry* entry = nullptr;
    for (const Entry& e : table()) {
        const uint32_t end = first + uint32_t(e.sites.size());
        if (walk->site < end) {
            entry = &e;
            break;
        }
        first = end;
    }
    if (!entry || entry->own_lanes.empty()) return;
    std::unordered_set<Value> picks;
    for (const Block& block : p.blocks)
        for (const Inst& inst : block.insts) {
            if (inst.name != "v_readfirstlane_b32" || inst.writes.size() != 1) continue;
            if (std::find(entry->own_lanes.begin(), entry->own_lanes.end(), inst.machine.offset) == entry->own_lanes.end()) continue;
            out.reads.push_back(inst.writes[0].second);
            if (picks_descriptor(p, inst)) picks.insert(inst.writes[0].second);
        }
    if (picks.empty()) return;
    for (size_t b = 0; b < p.blocks.size(); ++b)
        for (size_t i = 0; i < p.blocks[b].insts.size(); ++i) {
            const Inst& inst = p.blocks[b].insts[i];
            if (std::any_of(inst.reads.begin(), inst.reads.end(), [&](const auto& r) { return picks.contains(r.second); }))
                out.loads.push_back({b, i});
        }
}

void note(uint64_t hash, std::string_view what) {
    std::fprintf(stderr, "RT-HOST %016llx: %.*s\n", static_cast<unsigned long long>(hash), int(what.size()), what.data());
}

}  // namespace vicious::shader::emit::sites

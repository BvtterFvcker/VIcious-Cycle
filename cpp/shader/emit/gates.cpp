// Toil behind a gate.
//
// Old cave's chanter toils out both roads of a choice, next sun keeps one. Toil that serves just road nobody walks is
// toil for vultures: what far lamp throws at dot it never touches, all its weaves drunk for empty paw. So picks of one
// boulder that ask one maybe, and all that feeds just road they would take, trot behind a gate:
//
// - whole herd clutches same maybe: herd walks one road, each road with its own toil behind it;
// - else herd asks round fire if any finger wants road (`waveAnyTrue`). One does: all toil it out and pick as before.
//   None does: all walk past.
//
// Just counting chants. Behind gate goes just what finger can leave undone or do later with same catch: tallys, stones,
// sniffs of baskets and of weaves at height they name. Sniff stays before any scratch that lies betwixt it and gate.
// VICIOUS_STEP_I10=0: no gates.
#include <algorithm>
#include <array>
#include <optional>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "shader/emit/env.h"
#include "shader/emit/module.h"

namespace vicious::shader::emit {

// Gates cost herd a meeting at each: over all chants together that ate what they spared. So just chants fire spirit runs
// quicker with them get them (work_gates_table).
bool work_gates_on() {
    static const bool on = switch_on("VICIOUS_STEP_I10");
    return on;
}

struct WorkGates {
    // Gates in one chant, picks behind one, how far down hill toil is looked for, and boulders past which chant too big.
    static constexpr size_t GATES = 16, PICKS = 16, UPHILL = 192, AHEAD = 96, BOULDERS = 2048;
    static constexpr uint32_t WEAVE = 10, BASKET = 4;
    static constexpr uint32_t NOWHERE = UINT32_MAX;

    Module& m;
    std::vector<Effect> effects = m.effects();
    std::vector<uint32_t> uses = std::vector<uint32_t>(m.insts_.size(), 0);
    // Notch of each bone in belly of boulder in hand.
    std::vector<uint32_t> notch = std::vector<uint32_t>(m.insts_.size(), NOWHERE);

    struct Toil {
        std::vector<uint32_t> bones;
        uint32_t cost = 0, sniffs = 0;
        bool weave = false;
        // If so it pays for gate herd agrees on, and for one it has to ask at.
        bool pays(bool alike) const {
            if (alike) return cost >= 16 && (sniffs || bones.size() >= 10);
            return cost >= 24 && (weave || sniffs >= 3 || bones.size() >= 18);
        }
    };
    struct Gate {
        V maybe;
        bool alike = false;
        // Two roads, nobody asked.
        size_t at = 0;
        std::vector<uint32_t> picks;
        // Toil of road yes and of road no.
        std::array<Toil, 2> roads;
        uint32_t cost = 0;
    };

    // Maybe that herd asked for before it walked into road: no asked there one more sun.
    std::unordered_map<size_t, V> asked_at;

    explicit WorkGates(Module& of) : m(of) {
        for (const Block& b : m.blocks_) {
            for (const auto* list : {&b.phis, &b.body})
                for (const uint32_t i : *list) for_each_operand(m.insts_[i].op, [&](V v) { count(v); });
            if (b.term && b.term->kind == Term::CondBr) count(b.term->cond);
        }
    }

    void count(V v) {
        if (v.kind == V::Inst) ++uses[v.i];
    }

    // Price of bone, if finger may leave it undone.
    std::optional<uint32_t> price(uint32_t i) const {
        const Op& op = m.insts_[i].op;
        switch (op.kind) {
        case Op::Bin: case Op::Cast: case Op::Cmp: case Op::Select: case Op::Extract: return 1;
        case Op::Call: break;
        default: return std::nullopt;
        }
        std::string_view name = m.funcs_[op.n].name;
        if (!name.starts_with("dx.op.")) return std::nullopt;
        name.remove_prefix(6);
        const std::string_view kin = name.substr(0, name.find('.'));
        if (effects[op.n] == Effect::Reads) {
            for (const std::string_view weave : {"textureLoad", "sampleLevel", "sampleCmpLevelZero", "sampleGrad", "textureGather", "textureGatherCmp"})
                if (kin == weave) return WEAVE;
            if (kin == "rawBufferLoad" || kin == "bufferLoad") return BASKET;
            return std::nullopt;
        }
        if (effects[op.n] != Effect::Pure) return std::nullopt;
        const auto code = m.dx_code(i);
        if (!code) return std::nullopt;
        // (Leaning asks neighbours: 83 to 86.)
        if (kin == "unary") return *code >= 83 && *code <= 86 ? std::nullopt : std::optional<uint32_t>(*code >= 12 && *code <= 25 ? 2 : 1);
        if (kin == "cbufferLoadLegacy" || kin == "dot2" || kin == "dot3" || kin == "dot4") return 2;
        if (kin == "tertiary") return name.ends_with("i32") ? 1 : 2;
        for (const std::string_view light : {"createHandleFromBinding", "createHandleFromHeap", "annotateHandle", "getDimensions", "binary",
                                             "unaryBits", "isSpecialFloat", "legacyF16ToF32", "legacyF32ToF16"})
            if (kin == light) return 1;
        return std::nullopt;
    }

    bool light_skin(Ty t) const {
        const auto kind = m.types_[t.id].kind;
        return kind == TypeDef::Int || kind == TypeDef::Float || kind == TypeDef::Half;
    }

    // If so `v` stands before notch `at` of boulder in hand (or in none of its notches).
    bool before(V v, size_t at) const { return v.kind != V::Inst || notch[v.i] == NOWHERE || notch[v.i] < at; }

    // What of `body` before `at` feeds just road `yes` of `picks`.
    Toil toil(const std::vector<uint32_t>& body, size_t at, const std::vector<uint32_t>& picks, V maybe, bool yes) const {
        Toil out;
        std::unordered_map<uint32_t, uint32_t> asked;
        for (const uint32_t p : picks) {
            const Op& op = m.insts_[p].op;
            const V v = yes ? op.b : op.c;
            if (v.kind == V::Inst) ++asked[v.i];
        }
        bool scratched = false;
        for (size_t k = at, left = UPHILL; k-- > 0 && left-- > 0;) {
            const uint32_t i = body[k];
            const Effect does = m.klass(effects, i);
            const auto n = asked.find(i);
            const auto cost = price(i);
            if (cost && n != asked.end() && n->second == uses[i] && V::inst(i) != maybe && !(scratched && does == Effect::Reads)) {
                out.bones.push_back(i);
                out.cost += *cost;
                out.sniffs += *cost >= BASKET;
                out.weave |= *cost >= WEAVE;
                for_each_operand(m.insts_[i].op, [&](V v) {
                    if (v.kind == V::Inst) ++asked[v.i];
                });
            }
            scratched |= does == Effect::Writes;
        }
        std::reverse(out.bones.begin(), out.bones.end());
        return out;
    }

    // Best gate of boulder, if any pays.
    std::optional<Gate> best(size_t b) {
        const std::vector<uint32_t>& body = m.blocks_[b].body;
        for (size_t k = 0; k < body.size(); ++k) notch[body[k]] = uint32_t(k);
        std::optional<Gate> found;
        for (size_t at = 0; at < body.size(); ++at) {
            const Op& head = m.insts_[body[at]].op;
            if (head.kind != Op::Select || head.a.kind != V::Inst) continue;
            if (const auto was = asked_at.find(b); was != asked_at.end() && was->second == head.a) continue;
            Gate g;
            g.maybe = head.a;
            g.at = at;
            // (Later picks of same maybe come along where both their roads stand already.)
            for (size_t k = at; k < std::min(body.size(), at + AHEAD) && g.picks.size() < PICKS; ++k) {
                const Inst& i = m.insts_[body[k]];
                if (i.op.kind == Op::Select && i.op.a == g.maybe && light_skin(i.ty) && before(i.op.b, at) && before(i.op.c, at))
                    g.picks.push_back(body[k]);
            }
            if (g.picks.empty()) continue;
            g.alike = m.alike_in_group(g.maybe);
            for (const bool yes : {true, false}) {
                Toil t = toil(body, at, g.picks, g.maybe, yes);
                if (!t.pays(g.alike)) continue;
                // (Asking herd goes one way: dearer road.)
                if (!g.alike && t.cost <= g.cost) continue;
                g.cost = g.alike ? g.cost + t.cost : t.cost;
                if (!g.alike) g.roads = {};
                g.roads[yes ? 0 : 1] = std::move(t);
            }
            if (g.cost && (!found || g.cost > found->cost)) found = std::move(g);
        }
        for (const uint32_t i : body) notch[i] = NOWHERE;
        return found;
    }

    V add(size_t b, Ty ty, Op op) {
        const V v = m.push(b, ty, std::move(op));
        uses.push_back(0);
        notch.push_back(NOWHERE);
        for_each_operand(m.insts_[v.i].op, [&](V o) { count(o); });
        return v;
    }

    void open(size_t b, Gate g) {
        const size_t join = m.new_block();
        // Belly: before gate, behind it, and what trots onto its roads.
        std::vector<uint32_t> before, behind;
        for (size_t k = 0; k < m.blocks_[b].body.size(); ++k) {
            const uint32_t i = m.blocks_[b].body[k];
            const auto in = [&](const std::vector<uint32_t>& list) { return std::find(list.begin(), list.end(), i) != list.end(); };
            if (in(g.picks) || in(g.roads[0].bones) || in(g.roads[1].bones)) continue;
            (k < g.at ? before : behind).push_back(i);
        }
        m.blocks_[b].body = std::move(before);
        m.blocks_[join].body = std::move(behind);
        const auto tail = m.blocks_[b].term;
        m.blocks_[join].term = tail;
        // (Boulder may trot back to itself: its own meetings too are walked into from join.)
        for (const size_t to : successors(tail))
            for (const uint32_t p : m.blocks_[to].phis)
                for (auto& way : m.insts_[p].op.incoming)
                    if (way.second == b) way.second = join;
        // Each road: its boulder, or straight to join where it carries nothing.
        std::array<size_t, 2> road{b, b};
        for (size_t r = 0; r < 2; ++r)
            if (!g.roads[r].bones.empty()) {
                road[r] = m.new_block();
                m.blocks_[road[r]].body = std::move(g.roads[r].bones);
                m.terminate(road[r], Term::br(join));
            }
        const auto way = [&](size_t r) { return road[r] == b ? join : road[r]; };
        if (g.alike) {
            m.terminate(b, Term::cond_br(g.maybe, way(0), way(1)));
            count(g.maybe);
        } else {
            const size_t r = road[0] != b ? 0 : 1;
            asked_at.emplace(road[r], g.maybe);
            const Ty bit = m.int_(1);
            const V want = r == 0 ? g.maybe : add(b, bit, Op{Op::Bin, uint8_t(Bin::Xor), 0, g.maybe, m.bool_(true)});
            Op ask{Op::Call};
            ask.n = m.dx_func("waveAnyTrue", Attr::NoUnwind, bit, {bit});
            if (effects.size() < m.funcs_.size()) effects = m.effects();
            ask.args = {m.i32(113), want};
            const V any = add(b, bit, std::move(ask));
            m.terminate(b, Term::cond_br(any, road[r], join));
            count(any);
        }
        for (const uint32_t p : g.picks) {
            const Op pick = m.insts_[p].op;
            const Ty ty = m.insts_[p].ty;
            Op meet{Op::Phi};
            if (g.alike) {
                meet.incoming = {{pick.b, road[0]}, {pick.c, road[1]}};
            } else {
                const size_t r = road[0] != b ? 0 : 1;
                meet.incoming = {{add(road[r], ty, pick), road[r]}, {r == 0 ? pick.c : pick.b, b}};
                count(r == 0 ? pick.c : pick.b);
            }
            m.insts_[p].op = std::move(meet);
        }
        m.blocks_[join].phis = std::move(g.picks);
    }

    std::array<uint32_t, 2> put() {
        std::array<uint32_t, 2> made{};
        if (m.blocks_.empty() || m.blocks_.size() > BOULDERS) return made;
        for (size_t b = 0; b < m.blocks_.size() && made[0] + made[1] < GATES; ++b) {
            if (!m.blocks_[b].term) continue;
            if (auto g = best(b)) {
                ++made[g->alike ? 0 : 1];
                open(b, std::move(*g));
            }
        }
        return made;
    }
};

std::array<uint32_t, 2> Module::work_gates() { return WorkGates(*this).put(); }

}  // Namespace vicious::shader::emit

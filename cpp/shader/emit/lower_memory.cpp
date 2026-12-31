// Lowering's analyses of pack cave and finger halves, per-hunter levers, and packing of 16-seed interpolants (spy
// lower.h).
#include <algorithm>
#include <cstdio>
#include <set>

#include "shader/emit/by_hash.h"
#include "shader/emit/env.h"
#include "shader/emit/lower.h"
#include "shader/emit/wave.h"
#include "shader/resource/resource.h"

namespace vicious::shader::emit {

namespace {

using ir::Operand;

std::atomic<uint32_t> HOST_MAX_WAVE{0};
std::atomic<uint32_t> HOST_MIN_WAVE{0};
std::atomic<uint32_t> HOST_VENDOR{0};
std::atomic<uint32_t> HOST_CARD{0};
std::atomic<bool> HOST_HALVES{false};

size_t find_root(std::vector<size_t>& region, size_t b) {
    while (region[b] != b) {
        region[b] = region[region[b]];
        b = region[b];
    }
    return b;
}

struct BoolAtomHash {
    size_t operator()(const std::pair<Bool, Atom>& k) const {
        return structure::AtomHash{}(k.second) ^ (size_t(k.first) * 0x9E3779B97F4A7C15ull);
    }
};
using HoldsMemo = std::unordered_map<std::pair<Bool, Atom>, bool, BoolAtomHash>;

bool holds_only_with(const Structured& st, Bool b, const Atom& a, HoldsMemo& memo) {
    if (b == structure::kFalse) return true;
    if (const auto it = memo.find({b, a}); it != memo.end()) return it->second;
    bool r;
    Atom x;
    Bool lo, hi;
    if (!st.bools.node(b, x, lo, hi)) r = false;
    else if (x == a) r = lo == structure::kFalse;
    else r = holds_only_with(st, lo, a, memo) && holds_only_with(st, hi, a, memo);
    memo[{b, a}] = r;
    return r;
}

}  // Namespace

std::optional<std::vector<Meetings>> lds_meetings(const Program& p, const Structured& st, const std::vector<bool>& all,
                                                  std::optional<Value> lane) {
    const size_t n = st.exits.size();
    std::vector<size_t> region(n);
    for (size_t b = 0; b < n; ++b) region[b] = b;
    for (size_t b = 0; b < n; ++b)
        for (size_t t : succ_of(st, b))
            if (!all[b] && !all[t]) {
                const size_t x = find_root(region, b), y = find_root(region, t);
                region[x] = y;
            }
    std::vector<bool> reads(n, false), writes(n, false);
    for (size_t b = 0; b < std::min(n, p.blocks.size()); ++b) {
        if (all[b]) continue;
        const size_t r = find_root(region, b);
        for (const auto& i : p.blocks[b].insts) {
            const std::string_view name = i.name;
            if (i.fields.form != VICIOUS_GFX10_F_DS || ir::starts(name, "ds_swizzle") || ir::has(name, "permute")) continue;
            if (ir::starts(name, "ds_read")) reads[r] = true;
            else writes[r] = true;
        }
    }
    std::optional<std::pair<std::vector<Atom>, std::vector<Atom>>> halves;
    if (lane) halves = half_atoms(p, *lane);
    HoldsMemo memo;
    for (size_t r = 0; r < n; ++r) {
        if (!(reads[r] && writes[r])) continue;
        std::vector<size_t> blocks;
        for (size_t b = 0; b < n; ++b)
            if (!all[b] && find_root(region, b) == r) blocks.push_back(b);
        bool one_half = false;
        if (blocks.size() == 1 && halves) {
            const size_t b = blocks[0];
            bool skipped = false;
            if (p.blocks[b].preds.size() == 1 && st.exits[b].kind == ir::ExitKind::Jump) {
                const size_t d = p.blocks[b].preds[0], j = st.exits[b].taken;
                const auto sd = succ_of(st, d);
                skipped = all[d] && all[j] && std::find(sd.begin(), sd.end(), j) != sd.end();
            }
            auto only = [&](const std::vector<Atom>& atoms) {
                for (const Atom& a : atoms)
                    if (holds_only_with(st, st.reach[b], a, memo)) return true;
                return false;
            };
            one_half = skipped && (only(halves->first) || only(halves->second));
        }
        if (!one_half) return std::nullopt;
    }
    std::vector<Meetings> meet(n);
    for (size_t b = 0; b < n; ++b)
        for (size_t t : succ_of(st, b)) {
            if (all[b] && !all[t]) {
                const size_t r = find_root(region, t);
                meet[b].exit |= reads[r] || writes[r];
                meet[b].exit_writes |= writes[r];
            } else if (!all[b] && all[t]) {
                const size_t r = find_root(region, b);
                meet[t].start |= reads[r] || writes[r];
            }
        }
    return meet;
}

LdsUse lds_use(const ir::Inst& inst) {
    const std::string_view name = inst.name;
    const auto& f = inst.fields;
    if (f.form == VICIOUS_GFX10_F_DS) {
        if (ir::starts(name, "ds_swizzle") || ir::has(name, "permute")) return LdsUse::None;
        if (ir::starts(name, "ds_read")) return LdsUse::Read;
        return LdsUse::Write;
    }
    if ((f.form == VICIOUS_GFX10_F_BUFFER || f.form == VICIOUS_GFX10_F_FLAT) && f.lds) return LdsUse::Write;
    if (f.form == VICIOUS_GFX10_F_SOPP && name == "s_barrier") return LdsUse::Barrier;
    return LdsUse::None;
}

namespace {

// What fingers to pack cave since they tail squatted for each other.
struct Since {
    // Scratches any two of that shed skin plants: one breaths of one clan that toss empty paw home, or one never
    // changing stone of four equal pebbles scratched into full belly four pebbles.
    using Kind = std::pair<std::string_view, uint32_t>;
    bool reads = false, any = false;  // Some bone sniff; scratched by more than one clan
    std::optional<Kind> only;         // Scratched by this clan lone
    bool wrote() const { return any || only; }
    bool operator==(const Since&) const = default;
    // If so access to stay at tail of these.
    bool before(LdsUse use, const std::optional<Kind>& kind) const {
        return use == LdsUse::Read ? wrote() : reads || any || (only && only != kind);
    }
    void add(LdsUse use, const std::optional<Kind>& kind) {
        if (use == LdsUse::Read) reads = true;
        else write(kind);
    }
    void join(const Since& o) {
        reads |= o.reads;
        if (o.wrote()) write(o.only);
    }

  private:
    void write(const std::optional<Kind>& kind) {
        any = any || !kind || (only && only != kind);
        only = any ? std::nullopt : kind;
    }
};

// Clans of chant's scratches.
class Kinds {
  public:
    Kinds(const Program& p, const Structured& st) : p_(p), st_(st) {
        for (size_t b = 0; b < p.blocks.size(); ++b)
            for (size_t i = 0; i < p.blocks[b].insts.size(); ++i) {
                const ir::Inst& inst = p.blocks[b].insts[i];
                const auto& f = inst.fields;
                if (inst.name != "v_mov_b32" || f.has_sdwa || f.dpp != VICIOUS_GFX10_DPP_NONE || f.list_len != 1 ||
                    inst.writes.size() != 1)
                    continue;
                const auto c = is_literal(f.list[0])  ? std::optional<uint32_t>(f.list[0].value)
                               : is_const(f.list[0]) ? resource::inline_constant(f.list[0].a)
                                                      : std::nullopt;
                if (c && *c == (*c & 0xFF) * 0x01010101u) made_[inst.writes[0].second] = {*c, {b, i}};
            }
    }
    std::optional<Since::Kind> of(size_t b, size_t i) const {
        const ir::Inst& inst = p_.blocks[b].insts[i];
        const std::string_view name = inst.name;
        static constexpr std::string_view ATOMICS[] = {"ds_add_u32", "ds_sub_u32", "ds_and_b32", "ds_or_b32",
                                                       "ds_xor_b32", "ds_min_i32", "ds_max_i32", "ds_min_u32",
                                                       "ds_max_u32"};
        if (std::find(std::begin(ATOMICS), std::end(ATOMICS), name) != std::end(ATOMICS)) return Since::Kind{name, 0};
        const uint32_t dwords = ir::ends(name, "_b32") ? 1 : ir::ends(name, "_b64") ? 2 : 0;
        const auto& f = inst.fields;
        if (!ir::starts(name, "ds_write") || dwords == 0 || f.list_len == 0) return std::nullopt;
        std::optional<uint32_t> value;
        for (uint32_t e = 0; e < f.list_len; ++e)
            for (uint32_t k = 0; k < dwords; ++k) {
                if (!is_vector(f.list[e])) return std::nullopt;
                const auto m = made_.find(inst.read(ir::V(uint8_t(f.list[e].a + k))));
                if (m == made_.end() || (value && *value != m->second.first)) return std::nullopt;
                // (finger drag walked off out clutch what pocket before)
                const auto [mb, mi] = m->second.second;
                const Bool moved = st_.guards[mb][mi];
                if (moved != structure::kNoBool && !(mb == b && moved == st_.guards[b][i])) return std::nullopt;
                value = m->second.first;
            }
        return Since::Kind{"ds_write", *value};
    }

  private:
    const Program& p_;
    const Structured& st_;
    std::unordered_map<Value, std::pair<uint32_t, std::pair<size_t, size_t>>> made_;
};

}  // Namespace

// Old cave herd in two big tribe herds: fingers of both stay in step just where they squat for each other. Squat
// trots before each access that must not shed skin plants with one since tail squat (Since), on any way from chant's
// dawn; other accesses' plants, and valleys's squats empty paw hungers for, named this rock.
LdsLeft lds_left_out(const Program& p, const Structured& st, const std::vector<bool>& all,
                     const std::vector<Meetings>* meet) {
    const size_t n = std::min({p.blocks.size(), st.exits.size(), all.size()});
    auto meet_at = [&](size_t b) { return meet && b < meet->size() ? (*meet)[b] : Meetings{}; };
    auto own = [&](size_t b) { return !meet || all[b]; };
    std::vector<std::unordered_set<size_t>> inside(n);
    for (size_t b = 0; b < n; ++b)
        for (const auto& [start, sec] : wave::sections(p, b))
            for (size_t i = start + 1; i < sec.end; ++i) inside[b].insert(i);
    const Kinds kinds(p, st);
    auto walk = [&](size_t b, Since since, LdsLeft* left) {
        const Meetings m = meet_at(b);
        if (m.start) {
            if (since.wrote()) since = {};
            else if (left) left->start[b] = true;
        }
        const auto& insts = p.blocks[b].insts;
        for (size_t i = 0; i < insts.size(); ++i) {
            const LdsUse use = lds_use(insts[i]);
            if (use == LdsUse::None) continue;
            const bool lowered = !inside[b].contains(i);
            if (use == LdsUse::Barrier) {
                if (lowered && all[b]) since = {};
                continue;
            }
            const auto kind = kinds.of(b, i);
            if (lowered && own(b) && insts[i].fields.form == VICIOUS_GFX10_F_DS) {
                if (since.before(use, kind)) since = {};
                else if (left) left->sites.insert({b, i});
            }
            since.add(use, kind);
        }
        if (m.exit) {
            if (since.wrote() || (since.reads && m.exit_writes)) since = {};
            else if (left) left->exit[b] = true;
        }
        return since;
    };
    std::vector<Since> in(n);
    for (bool again = true; again;) {
        again = false;
        for (size_t b = 0; b < n; ++b) {
            const Since out = walk(b, in[b], nullptr);
            for (size_t t : succ_of(st, b)) {
                if (t >= n) continue;
                Since now = in[t];
                now.join(out);
                again |= now != in[t];
                in[t] = now;
            }
        }
    }
    LdsLeft left;
    left.start.assign(n, false);
    left.exit.assign(n, false);
    for (size_t b = 0; b < n; ++b) walk(b, in[b], &left);
    return left;
}

// Pack of one herd: old cave's fingers gallop in step, so what one scratched other sniffs with one behind grunt, with
// no thorn fence in code. Big tribe promises that just at tail of thorn fence. Squat stand just where each finger
// wanders in as many moons as others (`met`); other boulders grabbed as valleys, whose sniffs squatted for at dusk of
// boulder before them. Scratch squatted for one time, and not for sniff of very same footpath (finger's own plant).
// What scratched in valley and sniff that rock, or in circle dance each finger walks off on own, no plant for squat
// and stays.
InStep in_step_waits(const Program& p, const Structured& st, const std::vector<bool>& met) {
    using At = std::pair<Value, uint32_t>;  // the address's value, and its offset
    const size_t n = std::min({p.blocks.size(), st.exits.size(), met.size()});
    std::vector<std::unordered_set<size_t>> inside(n);
    for (size_t b = 0; b < n; ++b)
        for (const auto& [start, sec] : wave::sections(p, b))
            for (size_t i = start + 1; i < sec.end; ++i) inside[b].insert(i);
    const auto place = [](const ir::Inst& i) {
        const auto& f = i.fields;
        return At{is_vector(f.addr) ? i.read(ir::V(f.addr.a)) : ir::kNone, uint32_t(f.offset0) | uint32_t(f.offset1) << 8};
    };
    const auto another = [](const std::set<At>& written, const At& at) {
        return std::any_of(written.begin(), written.end(), [&](const At& w) { return w != at; });
    };
    const auto reads_too = [](const ir::Inst& i) { return ir::has(i.name, "_rtn"); };
    std::vector<size_t> region(n);
    for (size_t b = 0; b < n; ++b) region[b] = b;
    for (size_t b = 0; b < n; ++b)
        for (size_t t : succ_of(st, b))
            if (t < n && !met[b] && !met[t]) {
                const size_t x = find_root(region, b), y = find_root(region, t);
                region[x] = y;
            }
    std::vector<std::set<At>> read(n);  // (by valley)
    for (size_t b = 0; b < n; ++b) {
        if (met[b]) continue;
        for (const auto& i : p.blocks[b].insts) {
            const LdsUse use = lds_use(i);
            if (use == LdsUse::Read || (use == LdsUse::Write && reads_too(i))) read[find_root(region, b)].insert(place(i));
        }
    }
    // What scratched and not squatted for, at each boulder's dusk.
    std::vector<std::set<At>> out(n);
    const auto walk = [&](size_t b, std::set<At> written, InStep* waits) {
        const auto& insts = p.blocks[b].insts;
        for (size_t i = 0; i < insts.size(); ++i) {
            const LdsUse use = lds_use(insts[i]);
            if (use == LdsUse::None) continue;
            if (use == LdsUse::Barrier) {
                written.clear();
                continue;
            }
            const At at = place(insts[i]);
            if (met[b] && !inside[b].contains(i) && (use == LdsUse::Read || reads_too(insts[i])) && another(written, at)) {
                if (waits) waits->reads.insert({b, i});
                written.clear();
            }
            if (use == LdsUse::Write) written.insert(at);
        }
        if (met[b] && !written.empty()) {
            bool wait = false;
            for (size_t t : succ_of(st, b))
                if (t < n && !met[t])
                    for (const At& at : read[find_root(region, t)]) wait |= another(written, at);
            if (wait) {
                if (waits) waits->exit[b] = true;
                written.clear();
            }
        }
        return written;
    };
    const auto in = [&](size_t b) {
        std::set<At> written;
        for (size_t q : p.blocks[b].preds)
            if (q < n) written.insert(out[q].begin(), out[q].end());
        return written;
    };
    for (bool again = true; again;) {
        again = false;
        for (size_t b = 0; b < n; ++b) {
            const std::set<At> now = walk(b, in(b), nullptr);
            const size_t before = out[b].size();
            out[b].insert(now.begin(), now.end());
            again |= out[b].size() != before;
        }
    }
    InStep waits;
    waits.exit.assign(n, false);
    for (size_t b = 0; b < n; ++b) walk(b, in(b), &waits);
    return waits;
}

// A group in one host wave has no `s_barrier` where the console's lanes run in
// Step: what one finger put aways, others sniff with one behind grunt. Big tribe's herd gallops in step too, but
// spirit tamer marching orders finger's accesses just as far as that finger can tell: sniff of other finger's plant
// trot up trail of put away. Watch fire hoards their marching order. It squats for no finger, so unlike squats up
// hill it stand in path fork or circle dance just some fingers in.
//
// One trots before each access that must not shed skin plants with one knapped since tail watch fire, on any way from
// chant's dawn (Since).
SiteSet lds_fences(const Program& p, const Structured& st, const InStep& waits) {
    const Kinds kinds(p, st);
    const size_t n = std::min(p.blocks.size(), st.exits.size());
    // (full belly-herd slice past head grunt no lowered one by one: watch fire it hungers for stands before one
    // behind access)
    std::vector<std::unordered_set<size_t>> inside(n);
    for (size_t b = 0; b < n; ++b)
        for (const auto& [start, sec] : wave::sections(p, b))
            for (size_t i = start + 1; i < sec.end; ++i) inside[b].insert(i);
    const auto walk = [&](size_t b, Since since, SiteSet* fences) {
        const auto& insts = p.blocks[b].insts;
        for (size_t i = 0; i < insts.size(); ++i) {
            const LdsUse use = lds_use(insts[i]);
            if (use == LdsUse::None) continue;
            const bool lowered = !inside[b].contains(i);
            if (use == LdsUse::Barrier) {
                if (lowered) since = {};
                continue;
            }
            if (waits.reads.contains({b, i})) since = {};
            const auto kind = kinds.of(b, i);
            if (since.before(use, kind) && lowered) {
                if (fences) fences->insert({b, i});
                since = {};
            }
            since.add(use, kind);
        }
        if (b < waits.exit.size() && waits.exit[b]) since = {};
        return since;
    };
    std::vector<Since> in(n);
    for (bool again = true; again;) {
        again = false;
        for (size_t b = 0; b < n; ++b) {
            const Since out = walk(b, in[b], nullptr);
            for (size_t t : succ_of(st, b)) {
                if (t >= n) continue;
                Since now = in[t];
                now.join(out);
                again |= now != in[t];
                in[t] = now;
            }
        }
    }
    SiteSet fences;
    for (size_t b = 0; b < n; ++b) walk(b, in[b], &fences);
    return fences;
}

std::map<resource::Site, bool> stores_land(const Program& p, const Structured& st, bool one_herd) {
    std::map<resource::Site, bool> out;
    if (const auto at = by_hash::current_lowering().halves_meet)
        for (size_t b = 0; b < p.blocks.size(); ++b)
            for (size_t i = 0; i < p.blocks[b].insts.size(); ++i)
                if (p.blocks[b].insts[i].machine.offset == *at) out[{b, i}] = true;
    if (p.store_waits.empty()) return out;
    const auto view = [](const ir::Inst& i) {
        return i.fields.form == VICIOUS_GFX10_F_IMAGE || i.fields.form == VICIOUS_GFX10_F_BUFFER ||
               (i.fields.form == VICIOUS_GFX10_F_FLAT && ir::starts(i.name, "global_"));
    };
    const auto throws = [&](const ir::Inst& i) { return view(i) && (ir::has(i.name, "store") || ir::has(i.name, "atomic")); };
    const auto looks = [&](const ir::Inst& i) { return throws(i) || (view(i) && ir::has(i.name, "load")); };
    const size_t n = p.blocks.size();
    // If so some camp on way from that rock (not that one, but if way wanders in round) `what`.
    const auto on_way = [&](size_t from, const auto& next, const auto& what) {
        std::vector<bool> seen(n, false);
        std::vector<size_t> open;
        const auto go = [&](size_t b) {
            for (size_t t : next(b))
                if (t < n && !seen[t]) seen[t] = true, open.push_back(t);
        };
        for (go(from); !open.empty();) {
            const size_t b = open.back();
            open.pop_back();
            if (std::any_of(p.blocks[b].insts.begin(), p.blocks[b].insts.end(), what)) return true;
            go(b);
        }
        return false;
    };
    const auto back = [&](size_t b) { return p.blocks[b].preds; };
    const auto ahead = [&](size_t b) {
        const auto s = p.blocks[b].exit.successors();
        return std::vector<size_t>(s.begin(), s.end());
    };
    std::vector<size_t> starts;
    for (const auto& b : p.blocks) starts.push_back(b.offset);
    std::sort(starts.begin(), starts.end());
    const auto every = all_lane_blocks(st);
    const auto tests = own_loop_tests(st);
    for (size_t b = 0; b < n; ++b) {
        const auto& insts = p.blocks[b].insts;
        const auto up = std::upper_bound(starts.begin(), starts.end(), p.blocks[b].offset);
        const size_t end = up == starts.end() ? SIZE_MAX : *up;
        for (size_t at : p.store_waits) {
            if (at < p.blocks[b].offset || at >= end) continue;
            const auto here = std::find_if(insts.begin(), insts.end(), [&](const ir::Inst& i) { return i.machine.offset > at; });
            const bool thrown = std::any_of(insts.begin(), here, throws) || on_way(b, back, throws);
            if (!thrown || !(std::any_of(here, insts.end(), looks) || on_way(b, ahead, looks))) continue;
            const bool all = one_herd && every && tests && b < every->size() && (*every)[b] && !(b < tests->size() && (*tests)[b]);
            out[{b, size_t(here - insts.begin())}] |= all;
        }
    }
    return out;
}

// Pack that signs asleep from tally packs chew together: fingers scratch basket, next sun one finger lone grabs pack
// asleep tally in it and tells others thru pack cave what tally; tail pack to sign asleep trots on with what all of
// them scratched. Old cave hurls herd's scratches in their marching order, so pack's knapped before it asleep. Big
// tribe promises that just at tail of squat for fingers and their baskets: one trots before each such one breath
// where each finger wanders in, else at dusk of boulder before it.
InStep sign_off_waits(const Program& p, const std::vector<bool>& every,
                      const std::function<const void*(resource::Site)>& view) {
    using resource::Site;
    const size_t n = std::min(p.blocks.size(), every.size());
    InStep waits;
    waits.exit.assign(n, false);
    const auto writes = [&](Site at) {
        const ir::Inst& i = p.blocks[at.first].insts[at.second];
        return i.fields.form == VICIOUS_GFX10_F_BUFFER && (ir::has(i.name, "store") || ir::has(i.name, "atomic"));
    };
    // If so what one breath tosses home trots into pack cave in boulder.
    const auto told = [&](Site at) {
        const auto& insts = p.blocks[at.first].insts;
        if (!ir::has(insts[at.second].name, "atomic")) return false;
        for (size_t k = at.second + 1; k < insts.size(); ++k) {
            const auto& f = insts[k].fields;
            if (!ir::starts(insts[k].name, "ds_write") || f.list_len == 0 || !is_vector(f.list[0])) continue;
            const Value v = insts[k].read(ir::V(f.list[0].a));
            for (const auto& w : insts[at.second].writes)
                if (w.second == v) return true;
        }
        return false;
    };
    // If so `to` scratched on some way to one breath.
    const auto written = [&](Site at, const void* to) {
        const auto part = [&](size_t b, size_t end) {
            for (size_t i = 0; i < end; ++i)
                if (writes({b, i}) && view({b, i}) == to) return true;
            return false;
        };
        if (part(at.first, at.second)) return true;
        std::vector<bool> seen(p.blocks.size(), false);
        std::vector<size_t> open = p.blocks[at.first].preds;
        while (!open.empty()) {
            const size_t b = open.back();
            open.pop_back();
            if (seen[b]) continue;
            seen[b] = true;
            if (part(b, p.blocks[b].insts.size())) return true;
            open.insert(open.end(), p.blocks[b].preds.begin(), p.blocks[b].preds.end());
        }
        return false;
    };
    for (size_t b = 0; b < n; ++b) {
        const auto& preds = p.blocks[b].preds;
        const bool ahead = !every[b] && preds.size() == 1 && preds[0] < n && every[preds[0]];
        bool open = ahead;     // No scratch since dusk of boulder before
        bool waited = false;  // No scratch but sign-offs since squat
        for (size_t i = 0; i < p.blocks[b].insts.size(); ++i) {
            const Site at{b, i};
            if (!writes(at)) continue;
            if (!told(at)) {
                open = waited = false;
                continue;
            }
            const void* const to = view(at);
            if (waited || !to || !written(at, to)) continue;
            if (every[b]) waits.reads.insert(at);
            else if (open) waits.exit[preds[0]] = true;
            else continue;
            waited = true;
        }
    }
    return waits;
}

// If so pack thorn fence to hoard accesses to scratched window holes in marching order: one before it and one at tail
// of it on some way thru chant, scratch among two. Without such pair it just clutches pack and own cave.
bool Lower::orders_views(Site barrier) const {
    enum : uint8_t { READS = 1, WRITES = 2 };
    const auto& blocks = x.p.blocks;
    const auto use = [&](Site at) -> uint8_t {
        const ir::Inst& in = blocks[at.first].insts[at.second];
        const std::string_view name = in.name;
        const auto form = in.fields.form;
        if (form == VICIOUS_GFX10_F_FLAT) return ir::has(name, "load") ? READS : READS | WRITES;
        if (form != VICIOUS_GFX10_F_IMAGE && form != VICIOUS_GFX10_F_BUFFER) return 0;
        if (ir::has(name, "atomic")) return READS | WRITES;
        if (ir::has(name, "store")) return WRITES;
        if (!ir::has(name, "load")) return 0;
        const auto ds = descriptors.find({at, false});
        const auto* used = ds == descriptors.end() ? nullptr : used_kind(*ds->second);
        return used && used->kind.kind != native::ResourceKind::Uav ? 0 : READS;
    };
    const auto uses = [&](bool behind) {
        uint8_t found = 0;
        const auto part = [&](size_t b, size_t from, size_t to) {
            for (size_t i = from; i < to; ++i) found |= use({b, i});
        };
        std::vector<bool> seen(blocks.size(), false);
        std::vector<size_t> open;
        const auto on = [&](size_t b) {
            if (!behind) open.insert(open.end(), blocks[b].preds.begin(), blocks[b].preds.end());
            else
                for (size_t t : blocks[b].exit.successors()) open.push_back(t);
        };
        if (behind) part(barrier.first, barrier.second + 1, blocks[barrier.first].insts.size());
        else part(barrier.first, 0, barrier.second);
        on(barrier.first);
        while (!open.empty()) {
            const size_t b = open.back();
            open.pop_back();
            if (seen[b]) continue;
            seen[b] = true;
            part(b, 0, blocks[b].insts.size());
            on(b);
        }
        return found;
    };
    const uint8_t before = uses(false), after = uses(true);
    return before && after && ((before | after) & WRITES);
}

uint32_t group_dwords(const native::ComputeIo& cs) {
    // (what lowering drops at tail of it stays within big tribe's 32 KiB)
    static constexpr uint32_t BLOCK = 1024, MOST = 30 * 1024;
    const uint32_t bytes = cs.lds_bytes(), whole = (bytes + BLOCK - 1) / BLOCK * BLOCK;
    return (whole <= MOST ? whole : bytes) / 4;
}

uint32_t group_dwords(const native::MeshIo& ms) {
    static constexpr uint32_t BLOCK = 1024, MOST = 26 * 1024;
    const uint32_t bytes = (ms.lds_bytes + 3) / 4 * 4, whole = (bytes + BLOCK - 1) / BLOCK * BLOCK;
    return (whole <= MOST ? whole : bytes) / 4;
}

std::optional<Value> half_lane(const Program& p, const native::NativeProgram& nat) {
    const auto* cs = std::get_if<native::ComputeIo>(&nat.io);
    if (!cs) return std::nullopt;
    if (!by_hash::current_lowering().halves || !nat.wave64 || cs->threads != std::array<uint32_t, 3>{64, 1, 1})
        return std::nullopt;
    for (const auto& [r, v] : p.inputs)
        if (r == ir::V(0)) return v;
    return std::nullopt;
}

std::pair<std::vector<Atom>, std::vector<Atom>> half_atoms(const Program& p, Value lane) {
    std::vector<Atom> lower, upper;
    for (const auto& block : p.blocks)
        for (const auto& inst : block.insts) {
            const auto& f = inst.fields;
            if (f.form != VICIOUS_GFX10_F_VALU) continue;
            std::string_view rest = inst.name;
            if (ir::starts(rest, "v_cmpx_")) rest.remove_prefix(7);
            else if (ir::starts(rest, "v_cmp_")) rest.remove_prefix(6);
            else continue;
            std::string_view test;
            if (ir::ends(rest, "_u32") || ir::ends(rest, "_i32")) test = rest.substr(0, rest.size() - 4);
            else continue;
            if (f.dpp != VICIOUS_GFX10_DPP_NONE || f.has_sdwa) continue;
            auto k_of = [](const Operand& o) -> std::optional<uint32_t> {
                if (is_const(o)) {
                    const auto c = resource::inline_constant(o.a);
                    if (c && *c < 64) return c;
                    return std::nullopt;
                }
                if (is_literal(o) && o.value < 64) return o.value;
                return std::nullopt;
            };
            auto is_lane = [&](const Operand& o) { return is_vector(o) && inst.read(ir::V(o.a)) == lane; };
            if (f.list_len != 2) continue;
            const Operand &a = f.list[0], &b = f.list[1];
            uint32_t k;
            if (is_lane(b)) {
                const auto ka = k_of(a);
                if (!ka) continue;
                k = *ka;
                if (test == "gt") test = "lt";
                else if (test == "lt") test = "gt";
                else if (test == "ge") test = "le";
                else if (test == "le") test = "ge";
                else if (test == "eq") test = "eq";
                else continue;
            } else if (is_lane(a)) {
                const auto kb = k_of(b);
                if (!kb) continue;
                k = *kb;
            } else {
                continue;
            }
            bool low;
            if (test == "lt" && k <= 32) low = true;
            else if (test == "le" && k <= 31) low = true;
            else if (test == "eq") low = k <= 31;
            else if (test == "gt" && k >= 31) low = false;
            else if (test == "ge" && k >= 32) low = false;
            else continue;
            for (const auto& [r, w] : inst.writes)
                if (is_s_reg(r)) (low ? lower : upper).push_back(Atom{AtomKind::Lane, w});
        }
    return {lower, upper};
}

bool lane_constant_masks(const Structured& st) {
    std::vector<Bool> work;
    for (const auto& row : st.guards)
        for (Bool g : row)
            if (g != structure::kNoBool) work.push_back(g);
    for (const LaneExit& e : st.exits)
        if (e.kind == ir::ExitKind::Branch) work.push_back(e.when);
    std::unordered_set<Bool> seen;
    std::unordered_set<Value> joins;
    while (!work.empty()) {
        const Bool g = work.back();
        work.pop_back();
        if (!seen.insert(g).second) continue;
        for (const Atom& a : st.bools.support(g)) {
            if (a.kind == AtomKind::Opaque || a.kind == AtomKind::Constant) return true;
            if (a.kind == AtomKind::Phi && joins.insert(a.a).second)
                for (const auto& [id, edges] : st.phi_masks)
                    if (id == a.a) {
                        work.insert(work.end(), edges.begin(), edges.end());
                        break;
                    }
        }
    }
    return false;
}

void set_host_max_wave(uint32_t lanes) { HOST_MAX_WAVE.store(lanes, std::memory_order_relaxed); }

void set_host_min_wave(uint32_t lanes) { HOST_MIN_WAVE.store(lanes, std::memory_order_relaxed); }

bool host_takes_wave32() {
    const uint32_t least = HOST_MIN_WAVE.load(std::memory_order_relaxed);
    return least != 0 && least <= 32 && HOST_MAX_WAVE.load(std::memory_order_relaxed) >= 32;
}

bool host_picks_wave_size() { return host_vendor() != 0 && host_vendor() != 0x10DE; }

void set_host_vendor(uint32_t vendor) { HOST_VENDOR.store(vendor, std::memory_order_relaxed); }

uint32_t host_vendor() { return HOST_VENDOR.load(std::memory_order_relaxed); }

bool amd_forms() {
    static const std::optional<bool> asked = [] () -> std::optional<bool> {
        const auto v = env_var("VICIOUS_AMD_FORMS");
        if (!v || v->empty()) return std::nullopt;
        return *v != "0";
    }();
    return asked ? *asked : host_vendor() == 0x1002;
}

void set_host_card(uint32_t id) { HOST_CARD.store(id, std::memory_order_relaxed); }

// RX 6000 and pup ones of clan.
static bool older_amd() {
    const uint32_t id = HOST_CARD.load(std::memory_order_relaxed);
    constexpr uint32_t SMALL[] = {0x1435, 0x1506, 0x163F, 0x164D, 0x164E, 0x1681};
    return host_vendor() == 0x1002 && ((id >= 0x73A0 && id <= 0x73FF && id != 0x73F0) || (id >= 0x7420 && id <= 0x743F) ||
                                       std::find(std::begin(SMALL), std::end(SMALL), id) != std::end(SMALL));
}

Kills kills() {
    static const std::optional<Kills> asked = []() -> std::optional<Kills> {
        const auto v = env_var("VICIOUS_KILLS");
        if (!v) return std::nullopt;
        if (*v == "ask") return Kills::Ask;
        if (*v == "on") return Kills::GoOn;
        if (*v == "leave") return Kills::Leave;
        return std::nullopt;
    }();
    if (asked) return *asked;
    if (!amd_forms()) return Kills::Ask;
    return older_amd() ? Kills::Leave : Kills::GoOn;
}

const std::string& kills_leave() {
    static const std::optional<std::string> asked = []() -> std::optional<std::string> {
        auto v = env_var("VICIOUS_KILLS_LEAVE");
        if (!v || v->empty()) return std::nullopt;
        for (char& c : *v)
            if (c >= 'A' && c <= 'F') c += 'a' - 'A';
        return *v == "none" ? std::string() : *v;
    }();
    static const std::string THREE = "43fc2af1f70920f1,59b1ba494f18c894,c10e7d95d8266d2a", NONE;
    if (asked) return *asked;
    return amd_forms() && older_amd() ? THREE : NONE;
}

bool kills_leave(uint64_t hash) {
    const std::string& names = kills_leave();
    if (names.empty()) return false;
    char t[17];
    std::snprintf(t, sizeof t, "%016llx", static_cast<unsigned long long>(hash));
    return names.find(t) != std::string::npos;
}

static bool& went_on_() {
    thread_local bool on = false;
    return on;
}
void went_on() { went_on_() = true; }
bool take_went_on() { return std::exchange(went_on_(), false); }

void set_host_halves(bool halves) { HOST_HALVES.store(halves, std::memory_order_relaxed); }

bool f16_card() {
    static const std::optional<bool> asked = []() -> std::optional<bool> {
        const auto v = env_var("VICIOUS_F16_CARD");
        if (!v || v->empty()) return std::nullopt;
        return *v != "0";
    }();
    return asked ? *asked : host_vendor() == 0x10DE && HOST_HALVES.load(std::memory_order_relaxed);
}

bool host_pixel_waves_wider() { return HOST_MAX_WAVE.load(std::memory_order_relaxed) > 32; }

bool nv_user_zero() { return host_vendor() == 0x10DE; }

bool implicit_derivatives(std::string_view name) {
    return name == "image_sample" || name == "image_sample_o" || name == "image_sample_cl" || name == "image_sample_b" ||
           name == "image_sample_b_cl";
}

bool quad_swizzle(uint32_t offset) {
    return (offset & 0x8000) != 0 || ((offset & 0x1C) == 0x1C && (offset & 0x380) == 0 && (offset >> 10 & 0x1F) < 4);
}

std::array<size_t, 3> lane_reads(const Program& p, native::HwStage stage, bool wave64) {
    std::array<size_t, 3> n{};
    for (const auto& block : p.blocks)
        for (const auto& inst : block.insts) {
            const std::string_view name = inst.name;
            const auto& f = inst.fields;
            if (stage == native::HwStage::Ps && f.form == VICIOUS_GFX10_F_DS && name == "ds_swizzle_b32") {
                n[0] += quad_swizzle(uint32_t(f.offset0) | uint32_t(f.offset1) << 8);
            } else if (stage == native::HwStage::Ps && f.form == VICIOUS_GFX10_F_VALU) {
                n[0] += f.dpp == VICIOUS_GFX10_DPP_ROW && f.dpp_ctrl <= 0xFF;
            } else if (stage == native::HwStage::Cs && implicit_derivatives(name)) {
                n[1] += 1;
            } else if (stage == native::HwStage::Cs && wave64 && name == "ds_bpermute_b32") {
                n[2] += 1;
            }
        }
    return n;
}

bool host_uses_wave32() {
    if (switches().lane_pairs) return false;
    return HOST_MAX_WAVE.load(std::memory_order_relaxed) == 32;
}

bool reads_mask_as_data(const StIndex& ix, const ir::Inst& i) {
    const auto& f = i.fields;
    const std::string_view name = i.name;
    if (f.form == VICIOUS_GFX10_F_SOP) {
        for (const auto& [r, w] : i.writes)
            if (is_s_reg(r) && ix.is_mask(w)) return false;
    } else if (!(f.form == VICIOUS_GFX10_F_VALU && name != "v_cndmask_b32" && !ir::has(name, "_co_ci_"))) {
        return false;
    }
    for (uint32_t k = 0; k < f.list_len; ++k) {
        const Operand& op = f.list[k];
        if (is_scalar(op) && op.a != NULL_) {
            const auto v = read_of(i, ir::S(op.a));
            if (v && ix.is_mask(*v)) return true;
        }
    }
    return false;
}

PackedLayout packed_layout(const std::vector<SigElement>& elements, std::vector<std::pair<uint8_t, std::optional<uint8_t>>> packs) {
    auto of_row = [&](uint8_t r) {
        std::vector<const SigElement*> of;
        for (const auto& e : elements)
            if (e.row == uint32_t(r)) of.push_back(&e);
        std::stable_sort(of.begin(), of.end(), [](const SigElement* x, const SigElement* y) { return x->col < y->col; });
        return of;
    };
    std::sort(packs.begin(), packs.end());
    packs.erase(std::unique(packs.begin(), packs.end(), [](const auto& x, const auto& y) { return x.first == y.first; }),
                packs.end());
    struct Row {
        uint8_t a, at;
        std::vector<std::tuple<uint8_t, uint8_t, uint8_t, uint8_t>> placed;
    };
    std::vector<Row> layout;
    std::vector<std::tuple<uint8_t, uint8_t, uint8_t>> behind;
    for (const auto& [a, b] : packs) {
        std::vector<std::tuple<uint8_t, uint8_t, uint8_t, uint8_t>> placed;
        uint8_t at = 0;
        if (!of_row(a).empty()) {
            std::vector<uint8_t> rows{a};
            if (b) rows.push_back(*b);
            for (uint8_t r : rows) {
                const auto of = of_row(r);
                if (of.empty()) continue;
                const SigElement* lead = of[0];
                placed.emplace_back(at, r, lead->col, lead->cols);
                at = uint8_t(at + (lead->cols + 1) / 2);
                for (size_t k = 1; k < of.size(); ++k) behind.emplace_back(r, of[k]->col, of[k]->cols);
            }
        }
        layout.push_back({a, at, std::move(placed)});
    }
    std::sort(behind.begin(), behind.end());
    for (const auto& [r, col, cols] : behind) {
        const uint8_t need_ = uint8_t((cols + 1) / 2);
        for (Row& row : layout)
            if (row.at + need_ <= 4) {
                row.placed.emplace_back(row.at, r, col, cols);
                row.at = uint8_t(row.at + need_);
                break;
            }
    }
    PackedLayout out;
    for (auto& row : layout) out.emplace_back(row.a, std::move(row.placed));
    return out;
}

std::optional<std::pair<uint8_t, uint8_t>> packed_half(const std::vector<SigElement>& elements,
                                                       const std::vector<std::pair<uint8_t, std::optional<uint8_t>>>& packs,
                                                       uint8_t a, uint8_t h) {
    const PackedLayout layout = packed_layout(elements, packs);
    for (const auto& [row_a, of] : layout) {
        if (row_a != a) continue;
        for (const auto& [dword, row, col, cols] : of) {
            if (h < 2 * dword) continue;
            const uint8_t k = uint8_t(h - 2 * dword);
            if (k < cols) return std::pair{row, uint8_t(col + k)};
        }
        return std::nullopt;
    }
    return std::nullopt;
}

std::unordered_map<uint8_t, uint8_t> half_input_partners(const native::StageIo& io, const std::vector<SigElement>& inputs) {
    const auto* ps = std::get_if<native::PsIo>(&io);
    if (!ps) return {};
    const auto& entries = ps->inputs;
    std::vector<uint8_t> free;
    for (const auto& e : inputs) {
        if (!(e.half && e.kind == 0) || !e.row || *e.row > 0xFF) continue;
        const uint8_t r = uint8_t(*e.row);
        bool named = false, second = false;
        for (const auto& i : entries) {
            named |= i.row == r;
            second |= i.fp16 && i.pack2 && i.row2 != i.row && i.row2 == r;
        }
        if (!named && !second) free.push_back(r);
    }
    std::sort(free.begin(), free.end());
    free.erase(std::unique(free.begin(), free.end()), free.end());
    std::vector<const native::PsInput*> missing;
    for (const auto& i : entries)
        if (i.fp16 && i.pack2 && i.row2 == i.row) missing.push_back(&i);
    std::stable_sort(missing.begin(), missing.end(), [](const auto* x, const auto* y) { return x->row < y->row; });
    std::unordered_map<uint8_t, uint8_t> partners;
    for (const auto* i : missing) {
        const auto it = std::find_if(free.begin(), free.end(), [&](uint8_t r) { return r > i->row; });
        if (it != free.end()) {
            partners[i->row] = *it;
            free.erase(it);
        }
    }
    return partners;
}

std::vector<std::pair<uint8_t, std::optional<uint8_t>>> input_packs(const native::StageIo& io,
                                                                    const std::vector<SigElement>& inputs) {
    const auto* ps = std::get_if<native::PsIo>(&io);
    if (!ps) return {};
    const auto partners = half_input_partners(io, inputs);
    std::vector<std::pair<uint8_t, std::optional<uint8_t>>> out;
    for (const auto& i : ps->inputs) {
        if (!(i.fp16 && i.pack2)) continue;
        std::optional<uint8_t> b;
        if (i.row2 != i.row) b = i.row2;
        else if (const auto it = partners.find(i.row); it != partners.end()) b = it->second;
        out.emplace_back(i.row, b);
    }
    return out;
}

std::unordered_map<uint8_t, std::pair<bool, std::optional<uint8_t>>> half_outputs(const native::StageIo& io,
                                                                                  const std::vector<SigElement>& outputs) {
    const std::vector<native::VsOutput>* entries;
    if (const auto* vs = std::get_if<native::VsIo>(&io)) entries = &vs->outputs;
    else if (const auto* ms = std::get_if<native::MeshIo>(&io)) entries = &ms->outputs;
    else return {};
    std::vector<const native::VsOutput*> per_vertex;
    for (const auto& o : *entries)
        if ((o.param & 0x80) == 0) per_vertex.push_back(&o);
    std::vector<uint8_t> free;
    for (const auto& e : outputs) {
        if (!(e.half && e.kind == 0) || !e.row || *e.row > 0xFF) continue;
        const uint8_t r = uint8_t(*e.row);
        bool named = false;
        for (const auto* o : per_vertex) named |= o->row == r;
        if (!named) free.push_back(r);
    }
    std::sort(free.begin(), free.end());
    free.erase(std::unique(free.begin(), free.end()), free.end());
    std::vector<const native::VsOutput*> halves;
    for (const auto* o : per_vertex)
        if (o->fp16) halves.push_back(o);
    std::stable_sort(halves.begin(), halves.end(), [](const auto* x, const auto* y) { return x->row < y->row; });
    std::unordered_map<uint8_t, std::pair<bool, std::optional<uint8_t>>> out;
    for (const auto* o : halves) {
        std::optional<uint8_t> b;
        if (o->pack2) {
            const auto it = std::find_if(free.begin(), free.end(), [&](uint8_t r) { return r > o->row; });
            if (it != free.end()) {
                b = *it;
                free.erase(it);
            }
        }
        out[o->row] = {o->pack2, b};
    }
    return out;
}

Stop unsupported(size_t offset, Why what) { return Stop::fail(ir::unsupported(offset, what)); }

bool early_depth(const native::StageIo& io, const std::vector<SigElement>& outputs) {
    constexpr uint32_t DEPTH_BEFORE_SHADER = 1u << 12;
    constexpr uint32_t EXPORTS = 0b111 | 1u << 8;
    const auto* ps = std::get_if<native::PsIo>(&io);
    if (!ps) return false;
    if ((ps->db_shader_control & DEPTH_BEFORE_SHADER) == 0 || (ps->db_shader_control & EXPORTS) != 0) return false;
    for (const auto& o : outputs)
        if (o.kind == 14 || o.kind == 17 || o.kind == 18 || o.kind == 19 || o.kind == 20) return false;
    return true;
}

}  // Namespace vicious::shader::emit

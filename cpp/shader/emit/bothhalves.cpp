// (Sun's shade is painted on squares of eight by eight. Two packs share one square: first looks at upper half, second at lower
// half, and each writes down for whole square what only its half saw. Who writes last is believed, so squares go black or hard.
//
// Now first pack walks both halves, one after other, and second pack stays home. What a round would have written down is kept in
// hand: "some shade" from any hunter, "all dark", "all light" only if all say so, darkest, brightest, widest rim. After second
// round pack puts it together and one hunter writes it, once.)
#include <algorithm>
#include <array>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "shader/emit/carry.h"
#include "shader/emit/env.h"
#include "shader/emit/module.h"

namespace vicious::shader::emit {

namespace {

constexpr int64_t ROW = 59, PAINT = 67, PACK = 94, FIRST = 118, MANY = 119, BITS = 120, ONE = 110, RAY = 178;
constexpr uint32_t SKY = 1, SEEN = 4, SOME = 2, ALL = 16 | 32 | 128;
constexpr uint32_t WHITE = 0x3f800000;

constexpr Why NO_PACK = "both halves: pack's own number is not asked as known";
constexpr Why NO_MARK = "both halves: marks of square are not found";
constexpr Why NO_LIGHT = "both halves: rim is not made as known";
constexpr Why TIED = "both halves: place of a mark hangs on a trail";

}  // namespace

struct BothHalves {
    Module& m;
    Ty i32t = m.int_(32), f32t = m.float_(), i1 = m.int_(1), i8t = m.int_(8);

    struct Mark {
        size_t block;
        uint32_t flags;                 // (blow that writes marks)
        std::optional<uint32_t> rim;    // (blow that writes rim; none: sky)
        V light{}, width{};
    };

    const Op* at(V v) const { return v.kind == V::Inst ? &m.insts_[v.i].op : nullptr; }
    std::optional<int64_t> code(V v) const { return v.kind == V::Inst ? m.dx_code(v.i) : std::nullopt; }
    // (Same bones under other name.)
    V bare(V v) const {
        for (const Op* o = at(v); o && o->kind == Op::Cast && Cast(o->code) == Cast::Bitcast; o = at(v)) v = o->a;
        return v;
    }
    bool nothing(V v) const {
        v = bare(v);
        const auto bits = m.float_bits(v);
        const auto whole = m.int_value(v);
        return (bits && *bits == 0) || (whole && *whole == 0);
    }
    // (Before a word is painted somebody asks "is it a word at all" and paints nothing if not. That asking is taken off.)
    V word(V v) const {
        v = bare(v);
        const Op* o = at(v);
        if (!o || o->kind != Op::Select || !nothing(o->b)) return v;
        const Op* c = at(o->a);
        if (!c || c->kind != Op::Bin || Bin(c->code) != Bin::Or) return v;
        for (V side : {c->a, c->b}) {
            const Op* q = at(side);
            const auto no_word = q && q->kind == Op::Cmp && q->code == pred::EQ ? m.int_value(q->b) : std::nullopt;
            if (no_word != 0x7fc00000 && no_word != 0x7fffffff) return v;
        }
        return bare(o->c);
    }

    // (Whose word is "all of us see same light" about: first hunter calls his light out, each holds own against it.)
    std::optional<V> light_of(V all_same) const {
        std::vector<V> ask{all_same};
        std::unordered_set<uint64_t> seen;
        for (size_t k = 0; k < ask.size() && k < 400; ++k) {
            const Op* o = at(ask[k]);
            if (!o || !seen.insert(ask[k].packed()).second || o->kind == Op::Phi) continue;
            if (o->kind == Op::Cmp)
                for (const auto& [called, own] : {std::pair{bare(o->a), bare(o->b)}, std::pair{bare(o->b), bare(o->a)}})
                    if (code(called) == FIRST && bare(at(called)->args[1]) == own) return own;
            for_each_operand(*o, [&](V v) { ask.push_back(v); });
        }
        return std::nullopt;
    }

    // (Same way of asking once more, in another hut. Trails it can't follow: none.)
    std::optional<V> again(size_t into, V v, std::unordered_map<uint32_t, V>& done, uint32_t deep = 0) {
        if (v.kind != V::Inst) return v;
        if (const auto it = done.find(v.i); it != done.end()) return it->second;
        const Op was = m.insts_[v.i].op;
        if (was.kind == Op::Phi || was.kind == Op::Load || m.effect_of(v.i) || deep > 60) return std::nullopt;
        Op now = was;
        bool all = true;
        map_operands(now, [&](V x) {
            const auto got = again(into, x, done, deep + 1);
            if (!got) all = false;
            return got.value_or(x);
        });
        if (!all) return std::nullopt;
        return done[v.i] = m.push(into, m.insts_[v.i].ty, std::move(now));
    }

    V as(size_t b, V v, Ty to) { return m.type_of(v) == to ? v : m.cast(b, Cast::Bitcast, v, to); }
    V told(size_t b, const char* name, Ty ty, int64_t what, V v, std::vector<uint8_t> how) {
        std::vector<Ty> takes{ty};
        std::vector<V> args{m.i32(uint32_t(what)), v};
        for (uint8_t h : how) takes.push_back(i8t), args.push_back(m.i8(h));
        return m.call(b, V::func(m.dx_func(name, Attr::NoUnwind, ty, takes)), std::move(args));
    }

    Why run() {
        const Module::Analysis before = m.analyze();
        // Who asks for pack's number, and what is added to it.
        // (Packs come in one long row, or in a field: then halves lie under each other.)
        std::vector<uint32_t> packs, rows, rays;
        std::vector<std::pair<size_t, uint32_t>> paints;
        std::optional<V> start;
        for (size_t b : before.rpo)
            for (uint32_t i : m.blocks_[b].body) {
                const auto c = m.dx_code(i);
                if (c == PACK && m.int_value(m.insts_[i].op.args[1]) == 0) packs.push_back(i);
                if (c == PACK && m.int_value(m.insts_[i].op.args[1]) == 1) rows.push_back(i);
                if (c == RAY) rays.push_back(i);
                if (c == PAINT) paints.emplace_back(b, i);
            }
        const bool field = !rows.empty();
        if (field) packs = rows;
        const auto a_pack = [&](V v) { return v.kind == V::Inst && std::ranges::find(packs, v.i) != packs.end(); };
        for (size_t b : before.rpo)
            for (uint32_t i : m.blocks_[b].body) {
                const Op& o = m.insts_[i].op;
                if (field) break;
                if (o.kind != Op::Bin || Bin(o.code) != Bin::Add || a_pack(o.a) == a_pack(o.b)) continue;
                const V other = a_pack(o.a) ? o.b : o.a;
                const Op* e = at(other);
                if (!e || e->kind != Op::Extract || e->n != 3 || code(e->a) != ROW || m.int_value(at(e->a)->args[2]) != 1) continue;
                if (start && !(*start == other)) return NO_PACK;
                start = other;
            }
        if (packs.empty() || (!start && !field)) return NO_PACK;

        // Marks: same word in all four holes, at a place eight times coarser. Rim: "is there one" in second hole.
        std::vector<Mark> marks;
        std::vector<uint32_t> rims;
        const auto coarse = [&](V v) {
            const Op* o = at(v);
            return o && o->kind == Op::Bin && Bin(o->code) == Bin::LShr && m.int_value(o->b) == 3;
        };
        for (const auto& [b, i] : paints) {
            const std::vector<V>& a = m.insts_[i].op.args;
            if (!coarse(a[2]) || !coarse(a[3])) continue;
            if (a[5] == a[6] && a[5] == a[7] && a[5] == a[8]) marks.push_back({b, i, {}});
            else rims.push_back(i);
        }
        for (uint32_t r : rims) {
            const std::vector<V> a = m.insts_[r].op.args;
            Mark* whose = nullptr;
            for (Mark& k : marks)
                if (std::ranges::find(m.blocks_[k.block].body, r) != m.blocks_[k.block].body.end() && !k.rim) whose = &k;
            if (!whose) return NO_MARK;
            const Op* x = at(word(a[5]));
            const Op* y = at(word(a[6]));
            if (!x || !y || x->kind != Op::Select || y->kind != Op::Select || !(x->a == y->a) || !nothing(x->b) || !nothing(y->b))
                return NO_LIGHT;
            const auto light = light_of(x->a);
            if (!light) return NO_LIGHT;
            whose->rim = r, whose->light = *light, whose->width = x->c;
        }
        const auto sky = [](const Mark& k) { return !k.rim; };
        if (rims.empty() || marks.empty()) return NO_MARK;
        for (const Mark& k : marks)
            if (sky(k) && !nothing(m.insts_[k.flags].op.args[5])) return NO_MARK;
        const std::vector<V> flag_words = m.insts_[marks[0].flags].op.args, rim_words = m.insts_[rims[0]].op.args;

        // Old front hut moves back one place: front now asks only which half this pack has.
        const size_t old = m.new_block();
        m.blocks_[old] = std::exchange(m.blocks_[0], {});
        for (size_t b : before.rpo)
            for (uint32_t p : m.blocks_[b == 0 ? old : b].phis)
                for (auto& x : m.insts_[p].op.incoming)
                    if (x.second == 0) x.second = old;
        const size_t home = m.new_block(), round = m.new_block(), latch = m.new_block(), end = m.new_block();
        const size_t say = m.new_block(), say_rim = m.new_block();
        const std::unordered_set<uint32_t> ray_set(rays.begin(), rays.end());
        for (size_t b : before.rpo) {
            std::vector<uint32_t>& body = m.blocks_[b == 0 ? old : b].body;
            std::erase_if(body, [&](uint32_t i) { return ray_set.contains(i); });
        }
        m.blocks_[0].body = rays;
        std::unordered_map<uint32_t, V> asked;
        const V me = *again(0, V::inst(packs[0]), asked);
        const auto from = field ? m.i32(0) : again(0, *start, asked);
        if (!from) return TIED;
        const V half = field ? m.bin(0, Bin::And, me, m.i32(1)) : m.bin(0, Bin::And, m.bin(0, Bin::Add, me, *from), m.i32(2));
        m.terminate(0, Term::cond_br(m.cmp(0, pred::EQ, half, m.i32(0)), round, home));
        m.terminate(home, Term::ret());

        const V k = m.phi(round, i32t);
        const V now = m.bin(round, Bin::Add, me, field ? k : m.bin(round, Bin::Shl, k, m.i32(1)));
        m.terminate(round, Term::br(old));
        const std::unordered_set<uint32_t> pack_set(packs.begin(), packs.end());
        for (size_t b : before.rpo) {
            Block& blk = m.blocks_[b == 0 ? old : b];
            std::erase_if(blk.body, [&](uint32_t i) { return pack_set.contains(i); });
            for (const auto* list : {&blk.phis, &blk.body})
                for (uint32_t i : *list)
                    map_operands(m.insts_[i].op, [&](V v) { return v.kind == V::Inst && pack_set.contains(v.i) ? now : v; });
            if (blk.term->kind == Term::Ret) blk.term = Term::br(latch);
        }
        const V next = m.bin(latch, Bin::Add, k, m.i32(1));
        m.terminate(latch, Term::cond_br(m.cmp(latch, pred::EQ, k, m.i32(0)), round, end));
        m.terminate(end, Term::ret());
        m.set_phi(k, {{m.i32(0), 0}, {next, latch}});

        // What is in hand: place, some, all, darkest, brightest, widest.
        enum { X, Y, ANY, EVERY, DARK, BRIGHT, WIDE, THINGS };
        const std::array<Ty, THINGS> kinds{i32t, i32t, i32t, i32t, f32t, f32t, f32t};
        const std::array<V, THINGS> empty{m.i32(0), m.i32(0), m.i32(0), m.i32(ALL), m.f32(WHITE), m.f32(0), m.f32(0)};
        const std::vector<std::vector<size_t>> preds = m.analyze().preds;
        std::vector<Carry> hand;
        std::array<V, THINGS> held;
        for (size_t t = 0; t < THINGS; ++t) {
            held[t] = m.phi(round, kinds[t]);
            hand.push_back(Carry{m, preds, kinds[t], {}, {}});
            hand[t].starts[round] = held[t];
        }
        // (First which huts fill baskets, then what they had before: a hut may stand behind another one.)
        std::vector<std::array<std::optional<V>, THINGS>> fills(marks.size());
        std::vector<std::vector<uint32_t>> tails(marks.size());
        for (Mark& q : marks) q.block = q.block == 0 ? old : q.block;
        for (size_t n = 0; n < marks.size(); ++n)
            for (size_t o = n + 1; o < marks.size(); ++o)
                if (marks[n].block == marks[o].block) return NO_MARK;
        for (size_t n = 0; n < marks.size(); ++n) {
            const Mark& q = marks[n];
            std::vector<uint32_t>& body = m.blocks_[q.block].body;
            const std::vector<V> f = m.insts_[q.flags].op.args;
            std::erase_if(body, [&](uint32_t i) { return i == q.flags || (q.rim && i == *q.rim); });
            // Slots that stand for what came in; filled when all huts are known.
            const size_t b = q.block;
            fills[n][X] = f[2], fills[n][Y] = f[3];
            if (sky(q)) {
                fills[n][EVERY] = m.i32(0);
            }
            for (size_t t : {X, Y}) hand[t].ends[b] = *fills[n][t];
            if (sky(q)) hand[EVERY].ends[b] = m.i32(0);
            for (size_t t = 0; t < THINGS; ++t) {
                if (hand[t].ends.contains(b)) continue;
                if (sky(q) && t != ANY) continue;
                // (A thought with empty places, last in hut.)
                Op o{t == DARK || t == BRIGHT || t == WIDE ? Op::Select : Op::Bin};
                hand[t].ends[b] = m.push(b, kinds[t], std::move(o));
                tails[n].push_back(uint32_t(t));
            }
        }
        for (size_t n = 0; n < marks.size(); ++n) {
            const Mark& q = marks[n];
            const size_t b = q.block;
            const std::vector<V> f = m.insts_[q.flags].op.args;
            // (Thoughts before empty ones: hut's tail is cut off, filled and put back.)
            std::vector<uint32_t>& body = m.blocks_[b].body;
            std::vector<uint32_t> tail(body.end() - ptrdiff_t(tails[n].size()), body.end());
            body.resize(body.size() - tails[n].size());
            const V flags = sky(q) ? V{} : as(b, word(f[5]), i32t);
            const V light = sky(q) ? V{} : as(b, q.light, f32t);
            const V width = sky(q) ? V{} : as(b, q.width, f32t);
            for (size_t j = 0; j < tails[n].size(); ++j) {
                const uint32_t t = tails[n][j];
                const V had = hand[t].at_start(b);
                Op o = m.insts_[tail[j]].op;
                switch (t) {
                case ANY:
                    o.code = uint8_t(Bin::Or), o.a = had;
                    o.b = sky(q) ? m.i32(SKY) : m.bin(b, Bin::Or, m.bin(b, Bin::And, flags, m.i32(SOME)), m.i32(SEEN));
                    break;
                case EVERY: o.code = uint8_t(Bin::And), o.a = had, o.b = flags; break;
                case DARK: o.a = m.cmp(b, pred::OLT, light, had), o.b = light, o.c = had; break;
                case BRIGHT: o.a = m.cmp(b, pred::OGT, light, had), o.b = light, o.c = had; break;
                default: o.a = m.cmp(b, pred::OGT, width, had), o.b = width, o.c = had; break;
                }
                m.insts_[tail[j]].op = std::move(o);
            }
            std::vector<uint32_t>& back = m.blocks_[b].body;
            back.insert(back.end(), tail.begin(), tail.end());
        }
        std::array<V, THINGS> after;
        for (size_t t = 0; t < THINGS; ++t) {
            after[t] = hand[t].at_start(latch);
            m.set_phi(held[t], {{empty[t], 0}, {after[t], latch}});
        }

        // Pack puts it together; one hunter writes.
        const V any = told(end, "waveActiveBit.i32", i32t, BITS, after[ANY], {1});
        const V every = told(end, "waveActiveBit.i32", i32t, BITS, after[EVERY], {0});
        const V x = told(end, "waveActiveOp.i32", i32t, MANY, after[X], {3, 1});
        const V y = told(end, "waveActiveOp.i32", i32t, MANY, after[Y], {3, 1});
        const V dark = told(end, "waveActiveOp.f32", f32t, MANY, after[DARK], {2, 0});
        const V bright = told(end, "waveActiveOp.f32", f32t, MANY, after[BRIGHT], {3, 0});
        const V wide = told(end, "waveActiveOp.f32", f32t, MANY, after[WIDE], {3, 0});
        const V one = m.call(end, V::func(m.dx_func("waveIsFirstLane", Attr::NoUnwind, i1, {})), {m.i32(uint32_t(ONE))});
        const V write = m.bin(end, Bin::And, one, m.cmp(end, pred::NE, any, m.i32(0)));
        m.terminate(end, Term::cond_br(write, say, home));
        std::unordered_map<uint32_t, V> hands;
        const auto put = [&](size_t b, std::vector<V> words, std::array<V, 4> what) -> bool {
            const auto where = again(b, words[1], hands);
            if (!where) return false;
            words[1] = *where, words[2] = x, words[3] = y;
            for (size_t j = 0; j < 4; ++j) words[5 + j] = what[j];
            Op o = m.insts_[marks[0].flags].op;
            o.args = std::move(words);
            m.push(b, m.void_(), std::move(o));
            return true;
        };
        const V put_word = m.cast(say, Cast::Bitcast, m.bin(say, Bin::Or, every, m.bin(say, Bin::And, any, m.i32(SOME))), f32t);
        if (!put(say, flag_words, {put_word, put_word, put_word, put_word})) return TIED;
        const V seen = m.cmp(say, pred::NE, m.bin(say, Bin::And, any, m.i32(SEEN)), m.i32(0));
        m.terminate(say, Term::cond_br(seen, say_rim, home));
        const V flat = m.cmp(say_rim, pred::OEQ, dark, bright);
        const V rim = m.select(say_rim, flat, m.f32(0), wide), some = m.select(say_rim, flat, m.f32(0), m.f32(WHITE));
        if (!put(say_rim, rim_words, {rim, some, rim, rim})) return TIED;
        m.terminate(say_rim, Term::br(home));
        return m.well_formed();
    }
};

Why Module::both_halves() { return BothHalves{*this}.run(); }

// (VICIOUS_SUN_SQUARES=0: each half marks whole square, as it was.)
bool both_halves_on() {
    static const bool on = switch_set("VICIOUS_STEP_J1") && env_var("VICIOUS_SUN_SQUARES") != "0";
    return on;
}

void (*both_halves_seen)(Why why) = nullptr;

}  // namespace vicious::shader::emit

// As many squats on each road.
//
// Pack of more than one old cave herd: each herd walks its own road at a fork, and old cave asks nobody for it. Here
// each herd is two halves of big tribe, and halves that trade what they clutch squat till all of pack squat. Herd that
// walks around such trade squats fewer times, and its next squat is taken for one some other herd still owes: who
// waits at chant's own fence walks on before all stones lie. So both roads of fork, up to where they meet, get as many
// squats; road that has too few gets those it lacks in small boulder of its own.
//
// One more squat changes no catch. Left alone: rounds that squat each turn (no tally evens them), and roads behind
// which nobody squats any more.
#include <algorithm>
#include <optional>
#include <vector>

#include "shader/emit/module.h"

namespace vicious::shader::emit {

struct EvenWaits {
    static constexpr uint32_t BARRIER = 80, ALL_SQUAT = 1, WITH_CAVE = 1 | 8;
    static constexpr size_t NOWHERE = SIZE_MAX;
    struct Span {
        size_t least = 0, most = 0;
        bool operator==(const Span&) const = default;
        bool one() const { return least == most; }
    };
    struct Lack {
        size_t from, to, much;
    };

    Module& m;
    std::optional<V> grunt = std::nullopt;  // Trick by which chant squats

    bool squats(uint32_t i) const {
        const Op& op = m.insts_[i].op;
        if (op.kind != Op::Call || op.args.size() != 2 || m.int_value(op.args[0]) != int64_t(BARRIER)) return false;
        const auto mode = m.int_value(op.args[1]);
        return mode && (*mode & ALL_SQUAT) != 0;
    }

    std::vector<std::vector<size_t>> next;
    std::vector<size_t> squat_count, meet, order;

    void look() {
        const size_t n = m.blocks_.size();
        next.assign(n, {});
        squat_count.assign(n, 0);
        std::vector<std::vector<size_t>> back(n + 1);
        for (size_t b = 0; b < n; ++b) {
            for (size_t t : successors(m.blocks_[b].term)) {
                if (std::find(next[b].begin(), next[b].end(), t) != next[b].end()) continue;
                next[b].push_back(t);
                back[t].push_back(b);
            }
            if (next[b].empty()) back[n].push_back(b);
            squat_count[b] = size_t(std::count_if(m.blocks_[b].body.begin(), m.blocks_[b].body.end(), [&](uint32_t i) { return squats(i); }));
        }
        // Where all roads from boulder meet again: nest right above it, seen from dusk.
        meet = idoms(back, n);
        order = m.analyze().rpo;
    }

    // Squats from each boulder betwixt `b` and where its roads meet, up to there. Nothing: round that squats is among them.
    std::optional<std::vector<std::optional<Span>>> between(size_t b) const {
        const size_t n = next.size(), end = meet[b];
        if (end == NOWHERE) return std::nullopt;
        std::vector<bool> in(n, false);
        std::vector<size_t> open(next[b]), herd;
        while (!open.empty()) {
            const size_t c = open.back();
            open.pop_back();
            if (c == end || in[c]) continue;
            in[c] = true;
            herd.push_back(c);
            open.insert(open.end(), next[c].begin(), next[c].end());
        }
        if (in[b]) return std::nullopt;
        std::vector<std::optional<Span>> out(n);
        for (size_t turn = 0; turn <= herd.size() + 1; ++turn) {
            bool moved = false;
            for (size_t c : herd) {
                std::optional<Span> now;
                const auto add = [&](Span s) {
                    now = now ? Span{std::min(now->least, s.least), std::max(now->most, s.most)} : s;
                };
                if (next[c].empty()) add({});
                for (size_t t : next[c]) {
                    if (t == end) add({});
                    else if (out[t]) add(*out[t]);
                }
                if (!now) continue;
                now->least += squat_count[c], now->most += squat_count[c];
                if (out[c] != now) out[c] = now, moved = true;
            }
            if (!moved) return out;
        }
        return std::nullopt;
    }

    std::optional<Span> road(const std::vector<std::optional<Span>>& in, size_t b, size_t t) const {
        return t == meet[b] ? Span{} : in[t];
    }

    bool squats_behind(size_t from) const {
        if (from >= next.size()) return false;
        std::vector<bool> seen(next.size(), false);
        std::vector<size_t> open{from};
        while (!open.empty()) {
            const size_t c = open.back();
            open.pop_back();
            if (seen[c]) continue;
            seen[c] = true;
            if (squat_count[c] != 0) return true;
            open.insert(open.end(), next[c].begin(), next[c].end());
        }
        return false;
    }

    // Road of fork `c` with fewer squats than other, if tally of both is known.
    std::optional<Lack> shorter(size_t c) const {
        if (next[c].size() != 2) return std::nullopt;
        const auto in = between(c);
        if (!in) return std::nullopt;
        const auto x = road(*in, c, next[c][0]), y = road(*in, c, next[c][1]);
        if (!x || !y || !x->one() || !y->one() || *x == *y) return std::nullopt;
        return x->least < y->least ? Lack{c, next[c][0], y->least - x->least} : Lack{c, next[c][1], x->least - y->least};
    }

    std::optional<Lack> lack() const {
        for (size_t b : order) {
            if (next[b].size() != 2 || m.alike_in_group(m.blocks_[b].term->cond)) continue;
            const auto in = between(b);
            if (!in) continue;
            const auto x = road(*in, b, next[b][0]), y = road(*in, b, next[b][1]);
            if (!x || !y || (x->one() && *x == *y) || !squats_behind(meet[b])) continue;
            // Smallest fork inside first: only then is tally of outer roads one tally.
            for (auto c = order.rbegin(); c != order.rend(); ++c)
                if (*c == b || (*in)[*c])
                    if (const auto l = shorter(*c)) return l;
        }
        return std::nullopt;
    }

    void fill(const Lack& l) {
        const size_t b = m.new_block();
        for (size_t k = 0; k < l.much; ++k) m.call(b, *grunt, {m.i32(BARRIER), m.i32(WITH_CAVE)});
        m.blocks_[b].term = Term::br(l.to);
        Term& t = *m.blocks_[l.from].term;
        (t.t == l.to ? t.t : t.f) = b;
        for (uint32_t i : m.blocks_[l.to].phis)
            for (auto& [v, from] : m.insts_[i].op.incoming)
                if (from == l.from) from = b;
    }

    uint32_t put() {
        for (const Block& b : m.blocks_)
            for (uint32_t i : b.body)
                if (!grunt && squats(i)) grunt = V{V::Func, m.insts_[i].op.n};
        if (!grunt) return 0;
        uint32_t made = 0;
        for (size_t turn = 0, most = m.blocks_.size(); turn < most; ++turn) {
            look();
            const auto l = lack();
            if (!l) break;
            fill(*l);
            made += uint32_t(l->much);
        }
        return made;
    }
};

uint32_t Module::even_waits() { return EvenWaits{*this}.put(); }

}  // Namespace vicious::shader::emit

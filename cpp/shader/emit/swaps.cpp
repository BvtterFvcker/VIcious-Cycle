// The swaps between a console wave's two halves (Lower::exchange_halves): what need not be swapped, and
// the meetings that can go.
//
// A swap stores each half's values in group memory, meets, and reads both halves'. Its words are written
// again by a later swap, which must not come before a slow thread's reads: a second meeting after the reads
// holds for that. With more than one place for the words, a swap that writes another place than the swaps
// that can be the last before it needs none: its own meeting comes after their reads, and only what follows
// it writes their place again.
#include <algorithm>
#include <optional>
#include <set>
#include <unordered_map>
#include <vector>

#include "shader/emit/module.h"

namespace vicious::shader::emit {

namespace {

constexpr size_t MET = SIZE_MAX;  // a meeting that is no swap's

}  // namespace

// Whether every lane of the group holds `v`: made of constants, the group's number and reads of the views it
// cannot write, at places made of those.
bool Module::alike_in_group(V v, uint32_t deep) const {
    if (v.kind != V::Inst) return v.kind == V::Const || v.kind == V::Global || v.kind == V::Func;
    if (deep == 0) return false;
    const Op& op = insts_[v.i].op;
    const auto all = [&] {
        bool same = true;
        for_each_operand(op, [&](V o) { same = same && alike_in_group(o, deep - 1); });
        return same;
    };
    switch (op.kind) {
    case Op::Bin: case Op::Cast: case Op::Cmp: case Op::Select: case Op::Extract: return all();
    case Op::Call: break;
    default: return false;
    }
    enum : int64_t { CBUFFER = 59, BUFFER = 68, THREAD = 93, GROUP = 94, THREAD_IN = 95, FLAT = 96, LANE = 111,
                     LANES = 112, FIRST = 118, RAW = 139 };
    const auto code = dx_code(v.i);
    if (!code) return false;
    switch (*code) {
    case GROUP: case LANES: return true;
    case THREAD: case THREAD_IN: case FLAT: case LANE: return false;
    case CBUFFER: case FIRST: return all();
    case BUFFER: case RAW: {
        const auto view = op.args.size() > 1 ? root_view(op.args[1]) : std::nullopt;
        return view && view->first != 1 && all();
    }
    default: return funcs_[op.n].does == Effect::Pure && all();
    }
}

size_t Module::settle_swaps(const std::vector<Swap>& swaps, uint32_t places, uint32_t words) {
    const size_t n = swaps.size();
    if (n == 0) return 0;
    std::unordered_map<uint32_t, size_t> met, after;
    for (size_t k = 0; k < n; ++k) {
        met[swaps[k].met.i] = k;
        after[swaps[k].after.i] = k;
    }
    // What each block meets for, in order.
    std::vector<std::vector<size_t>> events(blocks_.size());
    for (size_t b = 0; b < blocks_.size(); ++b)
        for (const uint32_t i : blocks_[b].body) {
            constexpr int64_t BARRIER = 80, GROUP_AND_ITS_MEMORY = 1 | 8;
            if (after.contains(i)) continue;
            if (const auto s = met.find(i); s != met.end()) {
                events[b].push_back(s->second);
            } else if (dx_code(i) == BARRIER) {
                const auto mode = int_value(insts_[i].op.args[1]);
                if (mode && (*mode & GROUP_AND_ITS_MEMORY) == GROUP_AND_ITS_MEMORY) events[b].push_back(MET);
            }
        }
    std::vector<bool> kept(n);
    std::vector<uint32_t> place(n);
    std::vector<std::set<size_t>> before(n);
    for (;;) {
        // The swaps whose reads no meeting has closed yet, where each block is entered.
        std::vector<std::set<size_t>> open(blocks_.size());
        const auto walk = [&](size_t b, auto&& each) {
            std::set<size_t> now = open[b];
            for (const size_t e : events[b]) {
                if (e != MET) each(e, now);
                now.clear();
                if (e != MET && !kept[e]) now.insert(e);
            }
            return now;
        };
        for (bool changed = true; changed;) {
            changed = false;
            for (size_t b = 0; b < blocks_.size(); ++b) {
                const auto out = walk(b, [](size_t, const auto&) {});
                for (const size_t t : successors(blocks_[b].term))
                    for (const size_t s : out) changed |= open[t].insert(s).second;
            }
        }
        for (auto& b : before) b.clear();
        for (size_t b = 0; b < blocks_.size(); ++b)
            walk(b, [&](size_t e, const std::set<size_t>& now) { before[e].insert(now.begin(), now.end()); });
        bool again = false;
        for (size_t k = 0; k < n; ++k)
            if (before[k].contains(k)) kept[k] = again = true;
        if (again) continue;
        // Each a place none of its neighbours has.
        std::vector<std::set<size_t>> near(n);
        for (size_t k = 0; k < n; ++k)
            for (const size_t s : before[k]) {
                near[k].insert(s);
                near[s].insert(k);
            }
        std::vector<bool> placed(n);
        for (size_t k = 0; k < n && !again; ++k) {
            uint32_t taken = 0;
            for (const size_t s : near[k])
                if (placed[s]) taken |= 1u << place[s];
            uint32_t free = 0;
            while (free < places && (taken >> free & 1)) ++free;
            if (free < places) {
                place[k] = free;
                placed[k] = true;
                continue;
            }
            again = true;
            if (!kept[k]) kept[k] = true;
            else for (const size_t s : before[k]) kept[s] = true;
        }
        if (!again) break;
    }
    size_t gone = 0;
    for (size_t k = 0; k < n; ++k) {
        insts_[swaps[k].place.i].op.b = i32(place[k] * words);
        gone += !kept[k];
    }
    for (auto& b : blocks_)
        std::erase_if(b.body, [&](uint32_t i) {
            const auto s = after.find(i);
            return s != after.end() && !kept[s->second];
        });
    return gone;
}

}  // namespace vicious::shader::emit

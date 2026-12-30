// The control-flow graph of the SSA form: order, dominators, one entry per
// loop, renaming, and the stripped forms without early-outs and skips.
#include <algorithm>
#include <array>
#include <unordered_map>
#include <unordered_set>
#include <map>
#include <set>
#include <tuple>

#include "shader/ir/ir.h"

namespace vicious::shader::ir {

namespace {

constexpr size_t kMax = SIZE_MAX;
constexpr size_t kWords = (kRegs + 63) / 64;
using RegSet = std::array<uint64_t, kWords>;

void insert(RegSet& set, Reg reg) { set[reg / 64] |= uint64_t(1) << (reg % 64); }
bool contains(const RegSet& set, Reg reg) { return (set[reg / 64] >> (reg % 64) & 1) != 0; }

// In register order.
std::vector<Reg> members(const RegSet& set) {
    std::vector<Reg> out;
    for (size_t i = 0; i < kRegs; ++i)
        if (contains(set, Reg(i))) out.push_back(Reg(i));
    return out;
}

// `outs` is sorted by register, and holds every register live out.
Value lookup(const std::vector<RegValue>& outs, Reg reg) {
    auto it = std::lower_bound(outs.begin(), outs.end(), reg,
                               [](const RegValue& rv, Reg r) { return rv.first < r; });
    return it != outs.end() && it->first == reg ? it->second : kNone;
}

std::vector<size_t> index_of(const std::vector<size_t>& order, size_t n) {
    std::vector<size_t> index(n, kMax);
    for (size_t i = 0; i < order.size(); ++i) index[order[i]] = i;
    return index;
}

// A loop among the `inside` blocks entered at more than one block, with its
// entries. Loops nested in a single-entry loop are searched with its header
// removed, so one is found whenever the control flow is irreducible.
bool multi_entry_loop(const std::vector<Block>& blocks, const std::vector<bool>& inside, std::vector<bool>& region_out,
                      std::vector<size_t>& entries_out) {
    const size_t n = blocks.size();
    auto reach = [&](size_t from, bool forward) {
        std::vector<bool> seen(n, false);
        std::vector<size_t> stack{from};
        while (!stack.empty()) {
            size_t b = stack.back();
            stack.pop_back();
            auto visit = [&](size_t x) {
                if (inside[x] && !seen[x]) {
                    seen[x] = true;
                    stack.push_back(x);
                }
            };
            if (forward)
                for (size_t s : blocks[b].exit.successors()) visit(s);
            else
                for (size_t p : blocks[b].preds) visit(p);
        }
        return seen;
    };
    std::vector<bool> done(n, false);
    for (size_t v = 0; v < n; ++v) {
        if (!inside[v] || done[v]) continue;
        // Blocks on a cycle through v; v itself only if there is one.
        std::vector<bool> ahead = reach(v, true), behind = reach(v, false);
        std::vector<bool> region(n);
        for (size_t b = 0; b < n; ++b) region[b] = ahead[b] && behind[b];
        if (!region[v]) continue;
        std::vector<size_t> entries;
        for (size_t b = 0; b < n; ++b) {
            if (!region[b]) continue;
            done[b] = true;
        }
        for (size_t b = 0; b < n; ++b) {
            if (!region[b]) continue;
            for (size_t p : blocks[b].preds)
                if (!region[p]) {
                    entries.push_back(b);
                    break;
                }
        }
        if (entries.size() == 1) {
            std::vector<bool> nested = region;
            nested[entries[0]] = false;
            if (multi_entry_loop(blocks, nested, region_out, entries_out)) return true;
        } else if (entries.size() > 1) {
            region_out = std::move(region);
            entries_out = std::move(entries);
            return true;
        }
    }
    return false;
}

// Registers live into and out of each block.
void liveness(const std::vector<Block>& blocks, const std::vector<size_t>& order, std::vector<RegSet>& live_in,
              std::vector<RegSet>& live_out) {
    const RegSet empty{};
    std::vector<RegSet> uses(blocks.size(), empty), defs(blocks.size(), empty);
    for (size_t b = 0; b < blocks.size(); ++b) {
        for (const auto& inst : blocks[b].insts) {
            for (const auto& r : inst.reads)
                if (!contains(defs[b], r.first)) insert(uses[b], r.first);
            for (const auto& w : inst.writes) insert(defs[b], w.first);
        }
    }
    live_in.assign(blocks.size(), empty);
    live_out.assign(blocks.size(), empty);
    bool changed = true;
    while (changed) {
        changed = false;
        for (auto it = order.rbegin(); it != order.rend(); ++it) {
            size_t b = *it;
            RegSet out = empty;
            for (size_t s : blocks[b].exit.successors())
                for (size_t w = 0; w < kWords; ++w) out[w] |= live_in[s][w];
            RegSet inn;
            for (size_t w = 0; w < kWords; ++w) inn[w] = uses[b][w] | (out[w] & ~defs[b][w]);
            if (inn != live_in[b] || out != live_out[b]) {
                live_in[b] = inn;
                live_out[b] = out;
                changed = true;
            }
        }
    }
}

// Phis are placed for every live register at every join; those whose
// arguments are all one value (or the phi itself) are replaced by it.
void remove_trivial_phis(std::vector<Block>& blocks, uint32_t values) {
    std::vector<Value> replaced(values);
    for (uint32_t v = 0; v < values; ++v) replaced[v] = v;
    auto find = [&](Value v) {
        // (a value left unset, in a block nothing reaches)
        if (v >= values) throw Panic{"an unset value in the phi cleanup"};
        while (replaced[v] != v) v = replaced[v];
        return v;
    };
    bool changed = true;
    while (changed) {
        changed = false;
        for (auto& block : blocks) {
            std::vector<Phi> kept;
            kept.reserve(block.phis.size());
            for (auto& phi : block.phis) {
                Value only = kNone;
                bool have = false, keep = false;
                for (Value a : phi.args) {
                    a = find(a);
                    if (a == phi.value || (have && a == only)) continue;
                    if (have) {
                        keep = true;
                        break;
                    }
                    only = a;
                    have = true;
                }
                if (keep || !have) {
                    kept.push_back(std::move(phi));
                    continue;
                }
                replaced[phi.value] = only;
                changed = true;
            }
            block.phis = std::move(kept);
        }
    }
    for (auto& block : blocks) {
        for (auto& phi : block.phis)
            for (auto& a : phi.args) a = find(a);
        for (auto& inst : block.insts)
            for (auto& r : inst.reads) r.second = find(r.second);
    }
}

// The natural loops of a reducible graph: per header, the blocks of its loop.
std::vector<std::pair<size_t, std::vector<bool>>> loops(const std::vector<Block>& blocks) {
    const size_t n = blocks.size();
    std::vector<size_t> order = reverse_postorder(blocks);
    std::vector<size_t> index = index_of(order, n);
    std::vector<std::pair<size_t, std::vector<bool>>> out;
    for (size_t q : order) {
        for (size_t h : blocks[q].exit.successors()) {
            if (index[h] > index[q]) continue;
            size_t k = out.size();
            for (size_t i = 0; i < out.size(); ++i)
                if (out[i].first == h) {
                    k = i;
                    break;
                }
            if (k == out.size()) {
                std::vector<bool> body(n, false);
                body[h] = true;
                out.push_back({h, std::move(body)});
            }
            std::vector<bool>& body = out[k].second;
            std::vector<size_t> stack{q};
            while (!stack.empty()) {
                size_t x = stack.back();
                stack.pop_back();
                if (body[x] || index[x] == kMax) continue;
                body[x] = true;
                for (size_t p : blocks[x].preds) stack.push_back(p);
            }
        }
    }
    return out;
}

// The branches a stripped form left out that must stay branches after all
// (by the offset of the instruction).
std::vector<size_t> unfit(const Program& p) {
    const size_t n = p.blocks.size();
    std::vector<Left> sites = left(p);
    if (sites.empty()) return {};
    std::vector<size_t> order = reverse_postorder(p.blocks);
    std::vector<size_t> index = index_of(order, n);
    std::vector<size_t> idom = idoms(p.blocks, order, index);
    std::vector<std::optional<Way>> way = ways(p);
    std::vector<size_t> bad;
    for (const auto& site : sites) {
        bool behind = true;
        for (size_t x0 = 0; x0 < n && behind; ++x0) {
            if (!site.region[x0]) continue;
            size_t x = x0;
            for (;;) {
                if (x == site.block) break;
                if (idom[x] == x || idom[x] == kMax) {
                    behind = false;
                    break;
                }
                x = idom[x];
            }
        }
        // the ways a wave with no lane left may go, inside the region: no cycle
        auto next = [&](size_t x) {
            std::vector<size_t> all;
            if (way[x] && site.region[way[x]->header])
                all.push_back(way[x]->to);
            else
                for (size_t s : p.blocks[x].exit.successors()) all.push_back(s);
            std::vector<size_t> in;
            for (size_t t : all)
                if (site.region[t]) in.push_back(t);
            return in;
        };
        std::vector<uint8_t> state(n, 0);  // 0 new, 1 on the stack, 2 done
        bool round = false;
        for (size_t start = 0; start < n; ++start) {
            if (!site.region[start] || state[start] != 0) continue;
            std::vector<std::pair<size_t, size_t>> stack{{start, 0}};
            state[start] = 1;
            while (!stack.empty()) {
                auto [x, k] = stack.back();
                stack.back().second += 1;
                std::vector<size_t> nx = next(x);
                if (k < nx.size()) {
                    size_t t = nx[k];
                    if (state[t] == 1)
                        round = true;
                    else if (state[t] == 0) {
                        state[t] = 1;
                        stack.push_back({t, 0});
                    }
                } else {
                    state[x] = 2;
                    stack.pop_back();
                }
            }
        }
        if ((!behind || round) && !p.blocks[site.block].insts.empty())
            bad.push_back(p.blocks[site.block].insts.back().machine.offset);
    }
    return bad;
}

// `p` with the branches closing the blocks of `which` (all s_cbranch_execz)
// left out: each block goes on to what followed the branch, and keeps the
// instruction as the mark of where a wave would have left (with `gone`).
// Branches that turn out unfit are put back, until none is.
std::optional<Program> strip(const Program& p, std::vector<size_t> which, bool gone) {
    for (;;) {
        if (which.empty()) return std::nullopt;
        std::vector<Block> blocks = p.blocks;
        for (size_t b : which) {
            if (blocks[b].exit.kind == ExitKind::Branch) {
                blocks[b].exit = Exit::jump(blocks[b].exit.b);
                // (without the repair the instruction goes, as it always did)
                if (!gone && !blocks[b].insts.empty()) blocks[b].insts.pop_back();
            }
        }
        for (auto& block : blocks) block.phis.clear();
        link(blocks);
        Error e;
        if (!split_irreducible(blocks, e)) return std::nullopt;
        Program stripped = rename(std::move(blocks), p.wave64, p.vgprs);
        if (!gone) return stripped;
        std::vector<size_t> bad = unfit(stripped);
        if (bad.empty()) return stripped;
        size_t before = which.size();
        std::vector<size_t> kept;
        for (size_t b : which) {
            const auto& insts = p.blocks[b].insts;
            if (insts.empty() || std::find(bad.begin(), bad.end(), insts.back().machine.offset) == bad.end())
                kept.push_back(b);
        }
        which = std::move(kept);
        if (which.size() == before) return std::nullopt;
    }
}

// A block that only ends the program.
bool ends_program(const Program& p, size_t b) {
    if (p.blocks[b].exit.kind != ExitKind::End) return false;
    for (const auto& i : p.blocks[b].insts)
        if (i.fields.form != VICIOUS_GFX10_F_SOPP) return false;
    return true;
}

bool closes_with_execz(const Block& b) { return !b.insts.empty() && b.insts.back().name == "s_cbranch_execz"; }

}  // namespace

void link(std::vector<Block>& blocks) {
    for (auto& block : blocks) block.preds.clear();
    for (size_t b = 0; b < blocks.size(); ++b)
        for (size_t s : blocks[b].exit.successors()) blocks[s].preds.push_back(b);
}

std::vector<size_t> reverse_postorder(const std::vector<Block>& blocks) {
    std::vector<size_t> post;
    if (blocks.empty()) return post;
    std::vector<bool> seen(blocks.size(), false);
    post.reserve(blocks.size());
    std::vector<std::pair<size_t, size_t>> stack{{0, 0}};
    seen[0] = true;
    while (!stack.empty()) {
        auto [b, i] = stack.back();
        stack.back().second += 1;
        Successors s = blocks[b].exit.successors();
        if (i < s.size()) {
            if (!seen[s[i]]) {
                seen[s[i]] = true;
                stack.push_back({s[i], 0});
            }
        } else {
            post.push_back(b);
            stack.pop_back();
        }
    }
    std::reverse(post.begin(), post.end());
    return post;
}

std::optional<std::pair<size_t, size_t>> irreducible_edge(const std::vector<Block>& blocks,
                                                          const std::vector<size_t>& order,
                                                          const std::vector<size_t>& index) {
    if (order.empty()) return std::nullopt;
    const size_t entry = order[0];
    std::vector<size_t> idom = idoms(blocks, order, index);
    for (size_t b : order) {
        for (size_t s : blocks[b].exit.successors()) {
            if (index[s] > index[b]) continue;
            size_t d = b;
            while (d != s && d != entry) d = idom[d];
            if (d != s) return std::make_pair(b, s);
        }
    }
    return std::nullopt;
}

std::vector<size_t> idoms(const std::vector<Block>& blocks, const std::vector<size_t>& order,
                          const std::vector<size_t>& index) {
    std::vector<size_t> idom(blocks.size(), kMax);
    if (order.empty()) return idom;
    idom[order[0]] = order[0];
    auto intersect = [&](size_t a, size_t b) {
        while (a != b) {
            while (index[a] > index[b]) a = idom[a];
            while (index[b] > index[a]) b = idom[b];
        }
        return a;
    };
    bool changed = true;
    while (changed) {
        changed = false;
        for (size_t k = 1; k < order.size(); ++k) {
            size_t b = order[k];
            size_t nw = kMax;
            for (size_t q : blocks[b].preds) {
                if (idom[q] == kMax) continue;
                nw = nw == kMax ? q : intersect(q, nw);
            }
            if (idom[b] != nw) {
                idom[b] = nw;
                changed = true;
            }
        }
    }
    return idom;
}

bool split_irreducible(std::vector<Block>& blocks, Error& error) {
    const size_t limit = 4 * blocks.size() + 64;
    for (;;) {
        std::vector<size_t> order = reverse_postorder(blocks);
        std::vector<size_t> index = index_of(order, blocks.size());
        auto edge = irreducible_edge(blocks, order, index);
        if (!edge) return true;
        std::vector<bool> region;
        std::vector<size_t> entries;
        bool found = multi_entry_loop(blocks, std::vector<bool>(blocks.size(), true), region, entries);
        if (!found || blocks.size() >= limit) {
            error = unsupported(blocks[edge->first].offset, "irreducible control flow");
            return false;
        }
        std::stable_sort(entries.begin(), entries.end(), [&](size_t a, size_t b) { return index[a] < index[b]; });
        const size_t header = entries[0], entry = entries[1];

        // What `entry` reaches in the loop before the header, and its copies.
        std::vector<size_t> copy(blocks.size(), kMax);
        std::vector<size_t> copied;
        std::vector<size_t> stack{entry};
        while (!stack.empty()) {
            size_t b = stack.back();
            stack.pop_back();
            if (copy[b] != kMax) continue;
            copy[b] = blocks.size() + copied.size();
            copied.push_back(b);
            for (size_t s : blocks[b].exit.successors())
                if (region[s] && s != header) stack.push_back(s);
        }
        auto retarget = [](Exit& exit, auto&& to) {
            if (exit.kind == ExitKind::Jump)
                exit.a = to(exit.a);
            else if (exit.kind == ExitKind::Branch) {
                exit.a = to(exit.a);
                exit.b = to(exit.b);
            }
        };
        for (size_t b : copied) {
            Block block = blocks[b];
            retarget(block.exit, [&](size_t s) { return copy[s] == kMax ? s : copy[s]; });
            blocks.push_back(std::move(block));
        }
        std::vector<size_t> outside;
        for (size_t p : blocks[entry].preds)
            if (!region[p]) outside.push_back(p);
        for (size_t p : outside) retarget(blocks[p].exit, [&](size_t s) { return s == entry ? copy[entry] : s; });
        link(blocks);
    }
}

Program rename(std::vector<Block> blocks, bool wave64, uint16_t vgprs) {
    std::vector<size_t> order = reverse_postorder(blocks);
    std::vector<RegSet> live_in, live_out;
    liveness(blocks, order, live_in, live_out);
    uint32_t values = 0;
    auto new_value = [&]() { return Value(values++); };
    std::vector<RegValue> inputs;
    std::vector<std::vector<RegValue>> outs(blocks.size());
    std::vector<Value> current(kRegs, kNone);
    for (size_t b : order) {
        std::fill(current.begin(), current.end(), kNone);
        Block& block = blocks[b];
        for (Reg reg : members(live_in[b])) {
            Value v;
            if (block.preds.empty()) {
                v = new_value();
                inputs.push_back({reg, v});
            } else if (block.preds.size() == 1) {
                // A single predecessor comes earlier in reverse postorder.
                v = lookup(outs[block.preds[0]], reg);
            } else {
                v = new_value();
                block.phis.push_back(Phi{reg, v, {}});
            }
            current[reg] = v;
        }
        for (auto& inst : block.insts) {
            for (auto& r : inst.reads) r.second = current[r.first];
            for (auto& w : inst.writes) {
                w.second = new_value();
                current[w.first] = w.second;
            }
        }
        for (Reg reg : members(live_out[b])) outs[b].push_back({reg, current[reg]});
    }
    for (auto& block : blocks)
        for (auto& phi : block.phis) {
            phi.args.clear();
            for (size_t p : block.preds) phi.args.push_back(lookup(outs[p], phi.reg));
        }
    remove_trivial_phis(blocks, values);
    Program p;
    p.wave64 = wave64;
    p.vgprs = vgprs;
    p.blocks = std::move(blocks);
    p.inputs = std::move(inputs);
    return p;
}

bool rebuilt(std::vector<Block> blocks, bool wave64, uint16_t vgprs, Program& out, Error& error) {
    for (auto& block : blocks) block.phis.clear();
    link(blocks);
    if (!split_irreducible(blocks, error)) return false;
    out = rename(std::move(blocks), wave64, vgprs);
    return true;
}

bool thread_edges(const Program& p, const std::vector<size_t>& edges, Program& out, Error& error) {
    std::vector<Block> blocks = p.blocks;
    for (auto& block : blocks) block.phis.clear();
    for (size_t k = 0; k + 3 <= edges.size(); k += 3) {
        const size_t pred = edges[k], join = edges[k + 1], dest = edges[k + 2];
        Block copy = blocks[join];
        copy.exit = Exit::jump(dest);
        const size_t target = blocks.size();
        Exit& e = blocks[pred].exit;
        if (e.kind == ExitKind::Jump)
            e.a = target;
        else if (e.kind == ExitKind::Branch) {
            if (e.a == join) e.a = target;
            if (e.b == join) e.b = target;
        } else {
            throw Panic{"threading an incoming edge"};
        }
        blocks.push_back(std::move(copy));
    }
    link(blocks);
    if (!split_irreducible(blocks, error)) return false;
    out = rename(std::move(blocks), p.wave64, p.vgprs);
    return true;
}

std::optional<Program> without_early_outs(const Program& p, bool gone) {
    std::vector<size_t> which;
    for (size_t b = 0; b < p.blocks.size(); ++b) {
        const Exit& e = p.blocks[b].exit;
        if (e.kind == ExitKind::Branch && ends_program(p, e.a) && closes_with_execz(p.blocks[b])) which.push_back(b);
    }
    return strip(p, std::move(which), gone);
}

namespace {

// Whether a wave that reaches the `s_cbranch_execz` ending block `b` with no
// lane in EXEC, were the skip to `target` left out, would walk into a loop
// it never leaves: the facts "this mask is empty" (EXEC and what is copied
// from it, masks a compare or a narrowing saveexec makes under an empty
// EXEC) and "this SCC is known" are carried along the region from `first`;
// a branch they decide goes one way. A cycle of decided steps never ends;
// so may any cycle when the region reads a lane (v_readfirstlane,
// v_readlane), whose value an empty wave does not have. The console never
// enters such a region with EXEC empty (the skip), and its watchdog ends a
// wave that does.
bool walks_into_endless_loop(const Program& p, size_t b, size_t target, size_t first, const std::vector<bool>& inside) {
    struct State {
        size_t x = 0, from = 0;
        std::set<Value> empty;
        std::map<Value, bool> scc;
        bool operator<(const State& o) const {
            return std::tie(x, from, empty, scc) < std::tie(o.x, o.from, o.empty, o.scc);
        }
        bool operator==(const State& o) const {
            return x == o.x && from == o.from && empty == o.empty && scc == o.scc;
        }
    };
    const auto exec = [](const RegValue& r) { return r.first == S(kExec) || r.first == S(kExec + 1); };
    const auto empty_mask = [](const Inst& inst, const State& st, uint8_t low) {
        bool any = false;
        for (const auto& r : inst.reads) {
            if (r.first != S(low) && r.first != S(low + 1)) continue;
            any = true;
            if (!st.empty.count(r.second)) return false;
        }
        return any;
    };
    if (p.blocks[b].insts.empty()) return false;
    const Inst& branch = p.blocks[b].insts.back();
    State start;
    for (const auto& r : branch.reads)
        if (exec(r)) start.empty.insert(r.second);
    if (start.empty.empty()) return false;
    start.x = first;
    start.from = b;
    // One block on: whether its exit was decided, and the states after it.
    const auto step = [&](State st, std::vector<State>& next) -> bool {
        next.clear();
        const Block& block = p.blocks[st.x];
        size_t at = SIZE_MAX;
        for (size_t k = 0; k < block.preds.size(); ++k)
            if (block.preds[k] == st.from) {
                at = k;
                break;
            }
        std::vector<std::tuple<Value, bool, std::optional<bool>>> merged;
        for (const Phi& phi : block.phis) {
            if (at < phi.args.size()) {
                const Value a = phi.args[at];
                const auto s = st.scc.find(a);
                merged.emplace_back(phi.value, st.empty.count(a) != 0,
                                    s == st.scc.end() ? std::nullopt : std::optional<bool>(s->second));
            } else {
                merged.emplace_back(phi.value, false, std::nullopt);
            }
        }
        const auto set = [](State& s, Value v, bool empty, std::optional<bool> scc) {
            if (empty) s.empty.insert(v);
            else s.empty.erase(v);
            if (scc) s.scc[v] = *scc;
            else s.scc.erase(v);
        };
        for (const auto& [v, empty, scc] : merged) set(st, v, empty, scc);
        for (const Inst& inst : block.insts) {
            const std::string_view name = inst.name;
            const bool none = empty_mask(inst, st, kExec);
            std::vector<bool> empty(inst.writes.size(), false);
            std::optional<bool> scc;
            bool scalars = inst.reads.size() == inst.writes.size();
            for (const auto& r : inst.reads) scalars = scalars && is_s(r.first);
            for (const auto& w : inst.writes) scalars = scalars && is_s(w.first);
            if ((name == "s_mov_b32" || name == "s_mov_b64") && scalars) {
                for (size_t e = 0; e < empty.size(); ++e) empty[e] = st.empty.count(inst.reads[e].second) != 0;
            } else if (none && name.find("saveexec") != std::string_view::npos) {
                const bool narrows = starts(name, "s_and_saveexec") || starts(name, "s_andn1_saveexec");
                for (size_t e = 0; e < empty.size(); ++e) {
                    const RegValue& w = inst.writes[e];
                    empty[e] = is_s(w.first) && (exec(w) ? narrows : true);
                }
                if (narrows) scc = false;
            } else if (none && starts(name, "v_cmp")) {
                std::fill(empty.begin(), empty.end(), true);
            }
            for (size_t e = 0; e < empty.size(); ++e) {
                const RegValue& w = inst.writes[e];
                set(st, w.second, empty[e], w.first == kScc ? scc : std::nullopt);
            }
        }
        const auto on = [&](size_t t, const State& s) {
            if (t == target || !inside[t]) return;
            State n = s;
            n.x = t;
            n.from = st.x;
            next.push_back(std::move(n));
        };
        if (block.exit.kind == ExitKind::Jump) {
            on(block.exit.a, st);
            return true;
        }
        if (block.exit.kind != ExitKind::Branch) return false;
        const size_t taken = block.exit.a, not_taken = block.exit.b;
        std::optional<size_t> decided;
        if (!block.insts.empty()) {
            const Inst& last = block.insts.back();
            const std::string_view n = last.name;
            if (n == "s_cbranch_execz" && empty_mask(last, st, kExec)) decided = taken;
            else if (n == "s_cbranch_execnz" && empty_mask(last, st, kExec)) decided = not_taken;
            else if (n == "s_cbranch_vccz" && empty_mask(last, st, kVcc)) decided = taken;
            else if (n == "s_cbranch_vccnz" && empty_mask(last, st, kVcc)) decided = not_taken;
            else if (n == "s_cbranch_scc0" || n == "s_cbranch_scc1") {
                const Value v = last.read(kScc);
                if (v != kNone)
                    if (const auto s = st.scc.find(v); s != st.scc.end())
                        decided = s->second == (n == "s_cbranch_scc1") ? taken : not_taken;
            }
        }
        if (decided) {
            on(*decided, st);
            return true;
        }
        on(taken, st);
        on(not_taken, st);
        return false;
    };
    // A cycle of decided steps from `start`.
    const auto decided_cycle = [&]() {
        std::set<State> seen;
        std::vector<State> work{start}, next;
        uint32_t budget = 20000;
        while (!work.empty()) {
            State at = std::move(work.back());
            work.pop_back();
            if (!seen.insert(at).second) continue;
            std::vector<State> chain{at};
            for (;;) {
                if (--budget == 0) return false;
                const bool decided = step(at, next);
                if (!decided) {
                    work.insert(work.end(), next.begin(), next.end());
                    break;
                }
                if (next.empty()) break;
                State n = next.front();
                if (std::find(chain.begin(), chain.end(), n) != chain.end()) return true;
                if (!seen.insert(n).second) break;
                chain.push_back(n);
                at = std::move(n);
            }
        }
        return false;
    };
    // Any cycle from `start` (or too many states to tell).
    const auto any_cycle = [&]() {
        std::set<State> visiting, finished;
        std::vector<std::pair<bool, State>> work{{false, start}};
        std::vector<State> next;
        uint32_t budget = 20000;
        while (!work.empty()) {
            auto [leaving, st] = std::move(work.back());
            work.pop_back();
            if (leaving) {
                visiting.erase(st);
                finished.insert(st);
                continue;
            }
            if (finished.count(st)) continue;
            if (budget == 0 || !visiting.insert(st).second) return true;
            --budget;
            step(st, next);
            work.emplace_back(true, st);
            for (State& s : next) work.emplace_back(false, std::move(s));
        }
        return false;
    };
    bool reads_lanes = false;
    for (size_t x = 0; x < p.blocks.size() && !reads_lanes; ++x) {
        if (!inside[x]) continue;
        for (const Inst& i : p.blocks[x].insts)
            if (starts(i.name, "v_readfirstlane") || starts(i.name, "v_readlane")) reads_lanes = true;
    }
    return decided_cycle() || (reads_lanes && any_cycle());
}

}  // namespace

std::optional<Program> without_skips(const Program& p, bool deep, bool gone) {
    const size_t n = p.blocks.size();
    // Scalars moved from register to register are the value they copy.
    std::unordered_map<Value, Value> copy;
    // Values something reads, directly or through joins.
    std::unordered_set<Value> live;
    auto idle = [&](const Inst& inst) {
        std::string_view name = inst.name;
        if (inst.fields.form != VICIOUS_GFX10_F_SOP) return false;
        if (starts(name, "s_setpc") || starts(name, "s_swappc") || starts(name, "s_call") || starts(name, "s_rfe") ||
            starts(name, "s_movrel") || starts(name, "s_subvector"))
            return false;
        for (const auto& w : inst.writes)
            if (live.count(w.second)) return false;
        return true;
    };
    for (const auto& block : p.blocks)
        for (const auto& inst : block.insts) {
            if ((inst.name == "s_mov_b32" || inst.name == "s_mov_b64") && inst.reads.size() == inst.writes.size()) {
                bool scalars = true;
                for (const auto& r : inst.reads) scalars &= is_s(r.first);
                for (const auto& w : inst.writes) scalars &= is_s(w.first);
                if (scalars)
                    for (size_t i = 0; i < inst.writes.size(); ++i) copy[inst.writes[i].second] = inst.reads[i].second;
            }
        }
    bool changed = true;
    while (changed) {
        changed = false;
        for (const auto& block : p.blocks) {
            for (const auto& inst : block.insts)
                if (!idle(inst))
                    for (const auto& r : inst.reads) changed |= live.insert(r.second).second;
            for (const auto& phi : block.phis)
                if (live.count(phi.value))
                    for (Value a : phi.args) changed |= live.insert(a).second;
        }
    }
    auto root = [&](Value v) {
        while (deep) {
            auto it = copy.find(v);
            if (it == copy.end()) break;
            v = it->second;
        }
        return v;
    };
    // The region a skip of `b` to `target` leaves out, if it is a pure skip.
    auto skipped = [&](size_t b, size_t target, size_t first) {
        std::vector<bool> inside(n, false);
        std::vector<size_t> stack{first};
        while (!stack.empty()) {
            size_t x = stack.back();
            stack.pop_back();
            if (x == target || inside[x]) continue;
            if (x == b) return false;  // a loop back to the branch
            inside[x] = true;
            const Exit& e = p.blocks[x].exit;
            if (e.kind == ExitKind::End || e.kind == ExitKind::Indirect) return false;
            for (size_t s : e.successors()) stack.push_back(s);
        }
        // entered only through the branch
        for (size_t x = 0; x < n; ++x) {
            if (!inside[x]) continue;
            for (size_t q : p.blocks[x].preds)
                if (q != b && !inside[q]) return false;
        }
        // Hydrogen phase 8.7i: kept where a wave with no lane would walk into
        // a loop it never leaves.
        if (walks_into_endless_loop(p, b, target, first, inside)) return false;
        // the join sees no scalar the region changed
        const Block& join = p.blocks[target];
        for (const auto& phi : join.phis) {
            bool scalar = phi.reg == kScc || (is_s(phi.reg) && phi.reg != 126 && phi.reg != 127);
            if (!scalar || (deep && !live.count(phi.value))) continue;
            std::vector<Value> before;
            for (size_t k = 0; k < join.preds.size() && k < phi.args.size(); ++k)
                if (join.preds[k] == b) before.push_back(root(phi.args[k]));
            for (size_t k = 0; k < join.preds.size() && k < phi.args.size(); ++k)
                if (inside[join.preds[k]] &&
                    std::find(before.begin(), before.end(), root(phi.args[k])) == before.end())
                    return false;
        }
        if (!deep)
            for (size_t q : join.preds)
                if (q != b && !inside[q]) return false;
        return true;
    };
    std::vector<size_t> which;
    for (size_t b = 0; b < n; ++b) {
        const Exit& e = p.blocks[b].exit;
        if (e.kind != ExitKind::Branch) continue;
        if (closes_with_execz(p.blocks[b]) && (ends_program(p, e.a) || skipped(b, e.a, e.b))) which.push_back(b);
    }
    return strip(p, std::move(which), gone);
}

std::optional<Program> all_meet(const Program& p) {
    const size_t n = p.blocks.size();
    std::optional<size_t> barrier;
    for (size_t b = 0; b < n; ++b)
        for (const Inst& i : p.blocks[b].insts) {
            if (i.name != "s_barrier") continue;
            if (barrier) return std::nullopt;
            barrier = b;
        }
    if (!barrier) return std::nullopt;
    std::vector<size_t> which;
    for (size_t b = 0; b < n; ++b) {
        const Exit& e = p.blocks[b].exit;
        if (e.kind != ExitKind::Branch || !closes_with_execz(p.blocks[b]) || !ends_program(p, e.a)) continue;
        // what the wave with no lane left would then go through
        std::vector<bool> inside(n, false);
        std::vector<size_t> stack{e.b};
        while (!stack.empty()) {
            const size_t x = stack.back();
            stack.pop_back();
            if (x == e.a || inside[x]) continue;
            inside[x] = true;
            for (size_t s : p.blocks[x].exit.successors()) stack.push_back(s);
        }
        if (inside[*barrier] && !inside[b] && !walks_into_endless_loop(p, b, e.a, e.b, inside)) which.push_back(b);
    }
    return strip(p, std::move(which), false);
}

std::vector<std::optional<Way>> ways(const Program& p) {
    const size_t n = p.blocks.size();
    auto all = loops(p.blocks);
    std::vector<size_t> order = reverse_postorder(p.blocks);
    std::vector<size_t> index = index_of(order, n);
    std::vector<size_t> size(all.size());
    for (size_t l = 0; l < all.size(); ++l) size[l] = size_t(std::count(all[l].second.begin(), all[l].second.end(), true));
    // per block: its innermost loop (the first of the smallest)
    std::vector<size_t> inner(n, kMax);
    for (size_t b = 0; b < n; ++b)
        for (size_t l = 0; l < all.size(); ++l)
            if (all[l].second[b] && (inner[b] == kMax || size[l] < size[inner[b]])) inner[b] = l;
    std::vector<std::optional<Way>> out(n);
    for (size_t l = 0; l < all.size(); ++l) {
        const size_t header = all[l].first;
        const std::vector<bool>& body = all[l].second;
        // blocks to the nearest block outside the loop, along edges that go on
        std::vector<size_t> far(n, kMax);
        auto step = [&](size_t from, size_t to) -> size_t {
            if (!body[to]) return 0;
            if (index[to] <= index[from]) return kMax;
            return far[to];
        };
        for (auto it = order.rbegin(); it != order.rend(); ++it) {
            size_t b = *it;
            if (!body[b]) continue;
            Successors s = p.blocks[b].exit.successors();
            if (s.size() == 0) {
                far[b] = kMax;
                continue;
            }
            size_t nearest = kMax;
            for (size_t t : s) nearest = std::min(nearest, step(b, t));
            far[b] = nearest == kMax ? kMax : nearest + 1;
        }
        for (size_t b = 0; b < n; ++b) {
            if (inner[b] != l) continue;
            const Exit& e = p.blocks[b].exit;
            if (e.kind != ExitKind::Branch) continue;
            const size_t taken = e.a, not_taken = e.b;
            const size_t t = step(b, taken), f = step(b, not_taken);
            std::string_view last = p.blocks[b].insts.empty() ? std::string_view() : p.blocks[b].insts.back().name;
            bool masked = false;
            size_t own = 0, d_own = 0, other = 0, d_other = 0;
            if (last == "s_cbranch_execz" || last == "s_cbranch_vccz") {
                masked = true;
                own = taken, d_own = t, other = not_taken, d_other = f;
            } else if (last == "s_cbranch_execnz" || last == "s_cbranch_vccnz") {
                masked = true;
                own = not_taken, d_own = f, other = taken, d_other = t;
            }
            if (masked) {
                if (d_own != kMax)
                    out[b] = Way{own, header, false};
                else if (d_other != kMax)
                    out[b] = Way{other, header, true};
                else
                    out[b] = std::nullopt;
            } else if (t < f) {
                out[b] = Way{taken, header, false};
            } else if (t > f) {
                out[b] = Way{not_taken, header, false};
            } else {
                out[b] = std::nullopt;
            }
        }
    }
    return out;
}

std::vector<Left> left(const Program& p) {
    const size_t n = p.blocks.size();
    std::vector<Left> out;
    for (size_t b = 0; b < n; ++b) {
        const Block& block = p.blocks[b];
        if (block.exit.kind != ExitKind::Jump || block.insts.empty()) continue;
        const Inst& last = block.insts.back();
        if (last.name != "s_cbranch_execz") continue;
        const size_t first = block.exit.a;
        int64_t next = int64_t(last.machine.offset) + 4 * int64_t(last.machine.words.size());
        int64_t target = next + 4 * int64_t(int16_t(uint16_t(last.machine.words.empty() ? 0 : last.machine.words[0])));
        auto at_target = [&](size_t x) { return int64_t(p.blocks[x].offset) == target; };
        Left site;
        site.block = b;
        site.region.assign(n, false);
        std::vector<size_t> stack{first};
        while (!stack.empty()) {
            size_t x = stack.back();
            stack.pop_back();
            if (at_target(x) || site.region[x]) continue;
            site.region[x] = true;
            for (size_t s : p.blocks[x].exit.successors()) stack.push_back(s);
        }
        for (size_t x = 0; x < n; ++x)
            if (at_target(x) && p.blocks[x].exit.kind == ExitKind::End) site.ends = true;
        for (size_t x = 0; x < n; ++x)
            if (at_target(x)) {
                site.to = x;
                break;
            }
        out.push_back(std::move(site));
    }
    return out;
}

}  // namespace vicious::shader::ir

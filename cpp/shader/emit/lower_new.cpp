// The lowering's entry, retry loop and setup (see lower.h).
#include <algorithm>

#include "shader/emit/env.h"
#include "shader/emit/lower.h"
#include "shader/emit/notes.h"

namespace vicious::shader::emit {

std::vector<const resource::Source*> leaves(const resource::Source& s) {
    using K = resource::SourceKind;
    std::vector<const resource::Source*> out;
    switch (s.kind) {
    case K::Phi:
    case K::Select:
    case K::Lanes:
        for (const auto& a : s.args) {
            const auto l = leaves(a);
            out.insert(out.end(), l.begin(), l.end());
        }
        break;
    case K::LanePhi:
        for (size_t k = 0; k < s.args.size(); ++k) {
            if (k < s.some.size() && !s.some[k]) continue;
            const auto l = leaves(s.args[k]);
            out.insert(out.end(), l.begin(), l.end());
        }
        break;
    default: out.push_back(&s);
    }
    return out;
}

Lowered lower(const Parts& parts) {
    std::unordered_map<Value, Why> bad;
    std::unordered_set<size_t> ask, together, wavewise;
    for (uint32_t lowerings = 1;; ++lowerings) {
        live_quads() = {0, 0};
        notes() = {};
        try {
            Lowered l = Lower(parts, bad, ask, together, wavewise).run();
            notes().lowerings = lowerings;
            return l;
        } catch (const Stop& stop) {
            switch (stop.kind) {
            case Stop::Retry:
                if (!bad.emplace(stop.value, stop.why).second) {
                    bad[stop.value] = stop.why;
                    throw ir::unsupported(0, "a phi that does not settle");
                }
                for (const auto& [value, why] : stop.more) bad.emplace(value, why);
                break;
            case Stop::Ask: {
                const size_t before = ask.size() + together.size() + wavewise.size();
                ask.insert(stop.sites.begin(), stop.sites.end());
                together.insert(stop.held.begin(), stop.held.end());
                wavewise.insert(stop.own.begin(), stop.own.end());
                if (ask.size() + together.size() + wavewise.size() == before)
                    throw ir::unsupported(0, "branches left out that do not settle");
                break;
            }
            case Stop::Fail: throw stop.error;
            }
        }
    }
}


std::optional<std::pair<std::vector<uint32_t>, Numeric>> buffer_format(uint8_t format) {
    using enum Numeric;
    static const std::vector<Numeric> NORM{Unorm, Snorm, Uscaled, Sscaled, Uint, Sint};
    static const std::vector<Numeric> ALL{Unorm, Snorm, Uscaled, Sscaled, Uint, Sint, Float};
    static const std::vector<Numeric> WIDE{Uint, Sint, Float};
    static const std::pair<std::vector<uint32_t>, const std::vector<Numeric>*> FAMILIES[14] = {
        {{8}, &NORM},           {{16}, &ALL},
        {{8, 8}, &NORM},        {{32}, &WIDE},
        {{16, 16}, &ALL},       {{11, 11, 10}, &ALL},      // 10_11_11
        {{10, 11, 11}, &ALL},   // 11_11_10
        {{2, 10, 10, 10}, &NORM},  // 10_10_10_2
        {{10, 10, 10, 2}, &NORM},  // 2_10_10_10
        {{8, 8, 8, 8}, &NORM},  {{32, 32}, &WIDE},
        {{16, 16, 16, 16}, &ALL}, {{32, 32, 32}, &WIDE},
        {{32, 32, 32, 32}, &WIDE},
    };
    if (format == 0) return std::nullopt;
    size_t n = format - 1;
    for (const auto& [bits, numerics] : FAMILIES) {
        if (n < numerics->size()) return std::pair{bits, (*numerics)[n]};
        n -= numerics->size();
    }
    return std::nullopt;
}

Readers Readers::of(const Program& p, const resource::Resources& res) {
    Readers r;
    for (size_t b = 0; b < p.blocks.size(); ++b) {
        const auto& block = p.blocks[b];
        for (const auto& phi : block.phis)
            for (Value a : phi.args) r.phis[a].push_back(phi.value);
        for (size_t i = 0; i < block.insts.size(); ++i)
            for (const auto& [reg, v] : block.insts[i].reads) r.insts[v].push_back({b, i});
    }
    std::map<Site, size_t> last;
    for (size_t n = 0; n < res.descriptors.size(); ++n) {
        const auto& d = res.descriptors[n];
        for (const auto* leaf : leaves(d.source)) {
            if (leaf->kind == resource::SourceKind::Loaded || leaf->kind == resource::SourceKind::Fetched)
                r.taken[leaf->load].insert(d.site);
            if (leaf->kind != resource::SourceKind::Loaded || d.role != resource::Role::Resource) continue;
            const auto [at, fresh] = last.try_emplace(leaf->load, n);
            if (!fresh && at->second == n) continue;
            at->second = n;
            r.loaded[leaf->load].emplace_back(d.site, leaf->first);
        }
    }
    return r;
}

namespace {

bool lds_inst(const ir::Inst& i) {
    return i.fields.form == VICIOUS_GFX10_F_DS && !(ir::starts(i.name, "ds_swizzle") || ir::has(i.name, "permute"));
}

uint32_t div_ceil(uint32_t a, uint32_t b) { return (a + b - 1) / b; }

}  // namespace

Lower::Lower(const Parts& x_, const std::unordered_map<Value, Why>& bad_, const std::unordered_set<size_t>& ask_,
             const std::unordered_set<size_t>& together_, const std::unordered_set<size_t>& wavewise_)
    : s(x_.native.stage == native::HwStage::Ps),
      x(x_),
      ix(x_.st),
      bad(bad_),
      reordered(x_.st.bools, kDiagnostics),
      ask(ask_),
      together(together_),
      wavewise(wavewise_) {
    const Program& p = x.p;
    const size_t nb = p.blocks.size();
    for (size_t b = 0; b < nb; ++b)
        for (size_t i = 0; i < p.blocks[b].phis.size(); ++i) phi_at[p.blocks[b].phis[i].value] = {b, i};
    s.inputs = x.inputs;
    s.outputs = x.outputs;
    const bool quad_mask = s.pixel && switches().quad_mask;
    bool has_position = false;
    for (const auto& e : s.inputs) has_position |= e.kind == 3;
    if (quad_mask && !has_position) {
        uint32_t row = 0;
        for (const auto& e : s.inputs)
            if (e.row) row = std::max(row, *e.row + 1);
        SigElement pos;
        pos.name = "SV_Position";
        pos.index = 0;
        pos.kind = 3;
        pos.comp = 9;
        pos.interp = 4;
        pos.row = row;
        pos.col = 0;
        pos.cols = 4;
        pos.usage = 0;
        pos.half = false;
        s.inputs.push_back(pos);
    }
    if (!quad_mask && early_depth(x.native.io, x.outputs)) s.flags |= flags::EARLY_DEPTH;
    s.ordered_views = by_hash::current_lowering().ordered_views;
    auto any_inst = [&](auto&& pred) {
        for (const auto& block : p.blocks)
            for (const auto& i : block.insts)
                if (pred(i)) return true;
        return false;
    };
    const bool writes_uavs = any_inst([](const ir::Inst& i) {
        return (i.fields.form == VICIOUS_GFX10_F_IMAGE || i.fields.form == VICIOUS_GFX10_F_BUFFER) &&
               (ir::has(i.name, "store") || ir::has(i.name, "atomic"));
    });
    // (the console runs a group on one unit with one cache; an AMD card may run
    // it on two, each with its own)
    s.coherent_views = x.native.stage == native::HwStage::Cs && amd_forms() && writes_uavs &&
                       any_inst([](const ir::Inst& i) { return i.name == "s_barrier"; }) &&
                       any_inst([](const ir::Inst& i) {
                           return (i.fields.form == VICIOUS_GFX10_F_IMAGE || i.fields.form == VICIOUS_GFX10_F_BUFFER) &&
                                  ir::has(i.name, "load");
                       });
    std::optional<std::tuple<uint32_t, bool, std::vector<bool>>> exchange_;
    std::optional<alike::Alike> alike_found;
    std::optional<std::pair<uint32_t, uint32_t>> batch;
    if (const auto* cs = std::get_if<native::ComputeIo>(&x.native.io)) {
        s.threads = cs->threads;
        s.lds_dwords = group_dwords(*cs);
        // More group memory than the console gives, for code changed to use it (gi_tile_table).
        if (const auto more = by_hash::current_lowering().lds_dwords) s.lds_dwords = std::max(s.lds_dwords, *more);
        const auto own = by_hash::current_lowering().own_barriers;
        if (own) s.lds_dwords = std::min(s.lds_dwords, *own);
        // (Just where chant brought gatherings of its own along: one of other moult meets as any does.)
        const bool own_barriers =
            own.has_value() && switches().local_waves && any_inst([](const ir::Inst& i) { return i.name == "s_barrier"; });
        console_lanes = any_inst([&](const ir::Inst& i) {
                            const std::string_view n = i.name;
                            return implicit_derivatives(n) || ir::starts(n, "ds_swizzle") || ir::has(n, "permute") ||
                                   ir::starts(n, "v_permlane") || ir::starts(n, "v_mbcnt") || n == "v_readlane_b32" || n == "v_writelane_b32" ||
                                   (i.fields.form == VICIOUS_GFX10_F_VALU && i.fields.dpp != VICIOUS_GFX10_DPP_NONE) ||
                                   reads_mask_as_data(ix, i);
                        }) ||
                        lane_constant_masks(x.st) || !x.st.wide.empty();
        uint32_t wave = x.native.wave64 ? 64 : 32;
        const uint32_t group = cs->threads[0] * cs->threads[1] * cs->threads[2];
        const bool one_wave = group <= wave;
        if (wave == 64 && host_uses_wave32() && (console_lanes || (one_wave && s.lds_dwords > 0))) {
            const bool crosses = any_inst([&](const ir::Inst& i) {
                                     const std::string_view n = i.name;
                                     return ir::starts(n, "v_mbcnt") || n == "v_readlane_b32" ||
                                            n == "v_writelane_b32" || ir::starts(n, "ds_permute") ||
                                            reads_mask_as_data(ix, i);
                                 }) ||
                                 lane_constant_masks(x.st) || !x.st.wide.empty();
            if (!crosses && (s.lds_dwords == 0 || group <= 32)) {
                wave = 32;
            } else {
                if (by_hash::current_lowering().alike) alike_found = alike::find(p, x.st, x.res.waterfall.reads);
                std::optional<std::vector<bool>> every_;
                if (alike_found) every_ = alike_found->all;
                else every_ = all_lane_blocks(x.st);
                // (Each half a wave of its own: a branch on a half's own count parts the halves too.)
                if (every_ && switches().local_waves && group > 32 && s.lds_dwords > 0 && !own_barriers)
                    every_ = both_halves(p, x.st, std::move(*every_));
                if (every_) {
                    std::vector<bool>& all = *every_;
                    auto within = [&](const std::vector<bool>& blocks) {
                        for (size_t b = 0; b < nb; ++b)
                            for (const auto& inst : p.blocks[b].insts)
                                if (lds_inst(inst) && !(b < blocks.size() && blocks[b])) return false;
                        return true;
                    };
                    const bool split = s.lds_dwords > 0 && group > 32;
                    bool lds_ok = !split || within(all);
                    const auto tests = own_loop_tests(x.st).value_or(std::vector<bool>{});
                    std::vector<bool> once(all.size());
                    for (size_t b = 0; b < all.size(); ++b) once[b] = all[b] && !(b < tests.size() && tests[b]);
                    if (split && !own_barriers && !within(once)) {
                        const auto lane = half_lane(p, x.native);
                        if (auto meet = lds_meetings(p, x.st, once, lane)) {
                            lds_meet = std::pair{once, std::move(*meet)};
                            lds_ok = true;
                        } else if (!lds_ok) {
                            if (auto meet2 = lds_meetings(p, x.st, all, lane)) {
                                lds_meet = std::pair{all, std::move(*meet2)};
                                lds_ok = true;
                            }
                        }
                    }
                    if (!lds_ok && !own_barriers)
                        for (size_t b = 0; b < nb; ++b) {
                            if (b < all.size() && all[b]) continue;
                            if (std::any_of(p.blocks[b].insts.begin(), p.blocks[b].insts.end(), lds_inst)) need(b);
                        }
                    if (lds_ok || own_barriers) {
                        wave = 32;
                        split_lds = s.lds_dwords > 0 && group > 32 && !own_barriers;
                        if (split_lds) {
                            if (lds_meet) lds_left = lds_left_out(p, x.st, lds_meet->first, &lds_meet->second);
                            else lds_left = lds_left_out(p, x.st, all, nullptr);
                            every_lane = once;
                        }
                        if (crosses) {
                            const uint32_t lds_at = s.lds_dwords;
                            // (A block that ends a round of a loop the lanes leave on their own is no
                            // place to meet: a half with fewer rounds would be gone while the other
                            // still waits for it there.)
                            exchange_ = std::tuple{lds_at, group <= 32, group <= 32 ? all : once};
                            if (!own_barriers) {
                                const uint32_t waves = div_ceil(group, 64);
                                // (32 KB at most, with room for what else the layer keeps there.)
                                const auto fits = [&](uint32_t places, uint32_t values) {
                                    return lds_at + 2 * places * values * waves + 4 * waves + 64 <= 8192;
                                };
                                swap_values = fits(1, 2) ? 2 : 1;
                                swap_places = fits(3, 2) ? 3 : 1;
                                s.lds_dwords += 2 * swap_places * swap_values * waves;
                            }
                            if (by_hash::current_lowering().batch && group > 32) {
                                uint32_t most = 0;
                                for (const auto& blk : p.blocks) {
                                    uint32_t c = 0;
                                    for (const auto& i : blk.insts) c += i.name == "v_readlane_b32";
                                    most = std::max(most, c);
                                }
                                if (most > 1) {
                                    batch = std::pair{s.lds_dwords, most};
                                    s.lds_dwords += most * div_ceil(group, 64);
                                }
                            }
                        }
                    }
                }
            }
        }
        if (wave == 32 && x.native.wave64) {
            halves = s.lds_dwords;
            s.lds_dwords += 1;
        }
        if (group > 32 && ir::gone_on() && !ir::left(p).empty()) {
            gone_slot = s.lds_dwords;
            s.lds_dwords += div_ceil(group, 32);
        }
        if (console_lanes || (one_wave && s.lds_dwords > 0)) {
            s.wave_size = wave;
        } else if (host_picks_wave_size()) {
            // Card choose width itself. "First lane" then: first of another heap
            // of lanes than the console's, wrong number for all. So its width.
            if (any_inst([](const ir::Inst& i) { return i.name == "v_readfirstlane_b32"; })) {
                if (!(x.native.wave64 && host_uses_wave32())) s.wave_size = wave;
            } else if (amd_forms() && host_takes_wave32() && (cs->lds_bytes() == 0 || !x.native.wave64)) {
                // Nothing here ask for lanes: 32 of them, else AMD take 64, no
                // paired instructions, half the registers each.
                s.wave_size = 32;
            }
        }
        s.tell_group();
        // One host wave to a group: its lanes run in step on the console.
        if (wave == 32 && group > 1 && group <= 32 && cs->lds_bytes() > 0) {
            if (auto met = all_lane_blocks(x.st)) {
                const auto tests = own_loop_tests(x.st).value_or(std::vector<bool>(met->size(), true));
                for (size_t b = 0; b < met->size() && b < tests.size(); ++b)
                    if (tests[b]) (*met)[b] = false;
                in_step = in_step_waits(p, x.st, *met);
                every_lane = std::move(*met);
            }
        }
        // (a pair of lanes in one host thread has fences of its own)
        if (group > 1 && group <= wave && cs->lds_bytes() > 0 && !split_lds && !own_barriers && !switches().lane_pairs)
            lds_fence = lds_fences(p, x.st, in_step);
        // Lanes that no longer run in step: where every lane comes as often as the others, the fences are waits.
        if (by_hash::current_lowering().lanes_apart && !lds_fence.empty())
            for (const auto& at : lds_fence)
                if (at.first < every_lane.size() && every_lane[at.first]) in_step.reads.insert(at);
    }
    if (const auto* ms = std::get_if<native::MeshIo>(&x.native.io)) {
        std::unordered_set<size_t> blocks;
        for (const auto& e : x.io.exports) blocks.insert(e.site.first);
        mesh_plan = meshexact::plan(p, blocks, GS_ALLOC_REQ);
        s.prims = x.prims;
        s.threads = std::array<uint32_t, 3>{ms->threads, 1, 1};
        s.tell_group();
        s.lds_dwords = group_dwords(*ms);
        s.mesh = Mesh{ms->max_vertices, ms->max_primitives, ms->topology};
        const auto order = ir::reverse_postorder(p.blocks);
        std::vector<size_t> index(nb, SIZE_MAX);
        for (size_t n = 0; n < order.size(); ++n) index[order[n]] = n;
        const auto idom = ir::idoms(p.blocks, order, index);
        std::vector<size_t> alloc;
        for (size_t b = 0; b < nb; ++b)
            for (const auto& i : p.blocks[b].insts)
                if (i.name == "s_sendmsg" && i.fields.form == VICIOUS_GFX10_F_SOPP && (i.fields.imm & 0xF) == GS_ALLOC_REQ) {
                    alloc.push_back(b);
                    break;
                }
        for (size_t b : order) {
            size_t d = b;
            bool dominated;
            while (true) {
                if (std::find(alloc.begin(), alloc.end(), d) != alloc.end()) {
                    dominated = true;
                    break;
                }
                if (idom[d] == d || idom[d] == SIZE_MAX) {
                    dominated = false;
                    break;
                }
                d = idom[d];
            }
            if (ms->lds_bytes == 0 || dominated) no_barrier.insert(b);
        }
    }
    const bool lw = switches().local_waves;
    const bool shared = exchange_ && !std::get<1>(*exchange_);  // set, its second field false
    if (shared && !lw) own_bits_ = own_bits::find(p, x.st);
    if (shared && switches().console_branches && !lw) {
        std::vector<Value> per_lane = x.res.waterfall.reads;
        per_lane.insert(per_lane.end(), own_bits_.totals.begin(), own_bits_.totals.end());
        per_lane.insert(per_lane.end(), own_bits_.alike.begin(), own_bits_.alike.end());
        made_of = scalar_made(p, x.st, std::get<2>(*exchange_), per_lane);
    }
    if (shared && !lw && switches().made) scalars = made::find(p, x.st, std::get<2>(*exchange_));
    block_.assign(nb, std::nullopt);
    readers = Readers::of(p, x.res);
    for (const auto& [v, param, dword] : x.res.params) params[v] = {param, dword};
    for (const auto& d : x.res.descriptors) descriptors[{d.site, d.role == resource::Role::Sampler}] = &d.source;
    for (const auto& [site, a] : x.res.scalar) scalar[site] = a;
    for (const auto& e : x.io.exports) exports[e.site] = &e;
    for (const auto& [site, i] : x.io.interps) interps[site] = &i;
    for (const auto& [site, i] : x.io.interps)
        if (i.kind == io::InterpKind::Interpolated)
            for (const Site& f : i.first) interps.emplace(f, &i);
    exported.assign(nb, false);
    rpo.assign(nb, SIZE_MAX);
    tail.assign(nb, std::nullopt);
    local = exchange_.has_value() && lw;
    local_any = switches().local_waves_any;
    if (shared && !lw) uniform = lane_uniform(p, x.st, std::get<2>(*exchange_));
    if (shared && !lw) alike_ = std::move(alike_found);
    if (!lw) batch_slots = batch;
    exchange = std::move(exchange_);
    half_outputs_ = half_outputs(x.native.io, x.outputs);
    color_outputs_ = color_outputs(x.native.io, x.outputs, x.io.exports);
    switch (x.native.stage) {
    case native::HwStage::Cs: mask_data = MaskData::Console; break;
    case native::HwStage::Ps:
    case native::HwStage::Vs: mask_data = MaskData::Host; break;
    default: mask_data = MaskData::None;
    }
    for (size_t b = 0; b < nb; ++b) {
        for (const auto& i : p.blocks[b].insts)
            for (const auto& w : i.writes) def_block[w.second] = b;
        for (const auto& phi : p.blocks[b].phis) def_block[phi.value] = b;
    }
    rules = by_hash::current();
    if (!ir::left(p).empty()) every = all_lane_blocks(x.st);
    if (ir::gone_on()) left = ir::left(p);
    inner.assign(nb, std::nullopt);
    round16_ = round16(p);
    mode16 = uint8_t(0);
}

}  // namespace vicious::shader::emit

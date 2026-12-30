// A bind: the pipeline, root signature, heaps, root arguments and tables of
// a draw or dispatch on the host list, and the pass over the buffer views
// shaders pick from the view heap by index (draw.h).
#include "gpu/draw/draw.h"
#include "gpu/diag/cutcheck.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <format>
#include <functional>
#include <mutex>
#include <thread>
#include <unordered_map>

#include <windows.h>
#include <immintrin.h>

#include "bridge/gpucommands.h"
#include "bridge/gpuhost.h"
#include "bridge/gpurender.h"
#include "bridge/gpurt.h"
#include "core/bothways.h"
#include "core/looks.h"
#include "gpu/commands/barriers.h"
#include "gpu/draw/heappicks.h"
#include "gpu/mirror/shared.h"
#include "gpu/resource/resource.h"
#include "gpu/resource/views.h"
#include "gpu/share.h"

namespace vicious::gpu::draw {

namespace {

constexpr auto RELAXED = std::memory_order_relaxed;
namespace emit = vicious::shader::emit;
namespace sites = vicious::shader::emit::sites;
using vicious::shader::resource::RootType;

const Object* obj(size_t p) { return reinterpret_cast<const Object*>(p); }

#ifdef VICIOUS_DIAGNOSTICS
// descriptor host's buffer_null: why a buffer view is null.
constexpr uint8_t NULL_NO_COPY = 10, NULL_NOT_WRITABLE = 18, NULL_ROOT_OFF_16 = 20;
#endif

// The structure view whose instance array root UAV `slot` is (rt:
// `u<SLOT_INSTANCES + k>`, SLOT_INSTANCES being SLOT_RTAS).
std::optional<size_t> instances_view(uint8_t slot) {
    if (slot < sites::SLOT_RTAS) return std::nullopt;
    const uint32_t k = slot - sites::SLOT_RTAS;
    if (k >= sites::RTAS_VIEWS) return std::nullopt;
    return size_t(k);
}

// The structure views that replacements' `from` lines take theirs from
// (pipeline::shader_replace_structure_sources), and the title structure each
// named at its program's last dispatch (0 before it ran).
struct Sources {
    std::vector<std::pair<std::string, uint8_t>> list;
    std::unique_ptr<std::atomic<uint64_t>[]> last;
};
const Sources& structure_sources() {
    static const Sources s = [] {
        Sources out;
        out.list = pipeline::shader_replace_structure_sources();
        out.last = std::make_unique<std::atomic<uint64_t>[]>(out.list.size());
        for (size_t i = 0; i < out.list.size(); i++) out.last[i].store(0, RELAXED);
        return out;
    }();
    return s;
}

// Program `hash`'s view k named title structure `title` at this dispatch:
// kept for the `from` views that take it.
void structure_noted(std::string_view hash, uint32_t k, uint64_t title) {
    const Sources& s = structure_sources();
    for (size_t i = 0; i < s.list.size(); i++)
        if (s.list[i].second == k && s.list[i].first == hash) s.last[i].store(title, RELAXED);
}

// The title structure a `from` view (source `index`) binds: the one its
// source last named, none before that (the empty top level: every ray misses).
std::optional<uint64_t> structure_from(uint32_t index) {
    const Sources& s = structure_sources();
    if (index >= s.list.size()) return std::nullopt;
    const uint64_t t = s.last[index].load(RELAXED);
    if (t == 0) {
        VICIOUS_DRAW_ONCE(logf(Level::Info, TARGET,
                               "host ray tracing: a replacement's structure view taken from program {} view {} "
                               "binds the empty top level until that program has run",
                               s.list[index].first, s.list[index].second));
        return std::nullopt;
    }
    return t;
}

std::optional<uint64_t> rt_pool() {
    uint64_t gpu = 0;
    if (vicious_gpu_rt_pool(&gpu) == 0) return std::nullopt;
    return gpu;
}

std::optional<uint64_t> rt_counters() {
    uint64_t gpu = 0;
    if (vicious_gpu_rt_counters(&gpu) == 0) return std::nullopt;
    return gpu;
}

// What a pipeline's work goes under (cardzones): its programs, each
// by its name or its stage and hash.
std::string_view pipeline_name(const HostPipeline& p) {
    std::vector<const char*> stages, hashes;
    std::vector<size_t> stage_lens, hash_lens;
    for (const auto& s : p.stages) {
        stages.push_back(s.shader->stage);
        stage_lens.push_back(std::strlen(s.shader->stage));
        hashes.push_back(s.shader->hash.data());
        hash_lens.push_back(s.shader->hash.size());
    }
    // A version flown against the build's (tryout.cpp) keeps its number: its time is its own.
    std::string tried;
    if (const size_t at = p.name.rfind(" try "); at != std::string::npos && !hashes.empty()) {
        tried = std::string(hashes.back(), hash_lens.back()) + p.name.substr(at);
        hashes.back() = tried.data();
        hash_lens.back() = tried.size();
    }
    const char* name = vicious_gpu_cardzones_pipeline_name(p.compute ? 1 : 0, stages.data(), stage_lens.data(),
                                                           hashes.data(), hash_lens.data(), stages.size());
    return name ? std::string_view(name) : std::string_view();
}

// A pipeline's name with its targets (`=all`; else `pipeline_name`).
std::string_view pipeline_at(const HostPipeline& p, const State& state) {
    const std::string_view programs = pipeline_name(p);
    if (vicious_gpu_cardzones_all_kinds() == 0) return programs;
    const vicious_gpu_targets shape = p.compute ? vicious_gpu_targets{} : state.targets_shape();
    bool traces = false;
    for (const auto& s : p.stages) traces |= s.plan.structures || s.walks_listed || s.heap_structures;
    const char* name = vicious_gpu_cardzones_pipeline_at(programs.data(), programs.size(), p.compute ? 1 : 0,
                                                         p.mesh ? 1 : 0, traces ? 1 : 0, &shape);
    return name ? std::string_view(name) : std::string_view();
}

#ifdef VICIOUS_DIAGNOSTICS
// The diagnostics sweep's passes over all of a heap's buffer slots.
constexpr size_t SWEEP_PASSES = 16;

// `VICIOUS_HEAP_SWEEP=1` (or `on`): the diagnostics sweep runs. Read live.
bool heap_sweep_on() {
    std::string v = env("VICIOUS_HEAP_SWEEP");
    const auto b = v.find_first_not_of(" \t"), e = v.find_last_not_of(" \t");
    v = b == std::string::npos ? std::string() : v.substr(b, e - b + 1);
    const bool on = v == "1" || v == "on";
    static std::once_flag said;
    std::call_once(said, [&] {
        logf(Level::Info, TARGET, "buffer views picked by index: the diagnostics sweep is {} (VICIOUS_HEAP_SWEEP=1 runs it)",
             on ? "on" : "off");
    });
    return on;
}
#endif

#ifdef VICIOUS_DIAGNOSTICS
// What a look at a slot no event named found changed, as an index of
// `HEAP_SWEEP_FOUND`: `before` and `now` what was kept of the slot and what
// is, `alive` whether its record names a view now.
std::optional<size_t> unheard(const Picked* before, bool alive, const Picked* now) {
    const Picked::Copy* had = before && before->copy ? &*before->copy : nullptr;
    const Picked::Copy* has = now && now->copy ? &*now->copy : nullptr;
    if (!has && before && !alive) return 0;
    if (had && !has) return 1;
    if (!had && has) return 2;
    if (had && has && had->shadow.get() != has->shadow.get()) return 3;
    if (had && has && (had->from != has->from || had->to != has->to)) return 4;
    return std::nullopt;
}
#endif

// A buffer view's host copy as the bind path asks for it
// (`buffer_copy_watched`): the copy and the title range the view reads there,
// and the title memory whose host copies decide the answer. None for another
// view or an empty range.
struct Watched {
    std::optional<Picked::Copy> found;
    std::pair<uint64_t, uint64_t> watch{};
};
std::optional<Watched> buffer_copy_watched(const descriptor::View& view) {
    auto ask = descriptor::host_copy_ask(view);
    if (!ask) return std::nullopt;
    Watched w;
    w.watch = {ask->watch_start, ask->watch_end};
    if (ask->extent) {
        const auto [base, width] = *ask->extent;
        // (The console is lax: a view may begin past its buffer's end.)
        if (ask->at >= base && ask->at - base < std::max<uint64_t>(width, 1)) {
            if (mirror::ShadowRef s = mirror::shadow_find(base, width)) {
                w.found = Picked::Copy{std::move(s), ask->at, ask->at + ask->len};
                return w;
            }
        }
    }
    if (mirror::ShadowRef s = mirror::shadow_find(ask->at, ask->len))
        w.found = Picked::Copy{std::move(s), ask->at, ask->at + ask->len};
    return w;
}

std::string cut(std::string s, size_t chars) {
    if (s.size() > chars) s.resize(chars);
    return s;
}

}  // namespace

// The bound targets' shape, for a kind's pass label (cardzones,
// `=all`).
vicious_gpu_targets State::targets_shape() const {
    auto desc = [](size_t t) -> std::optional<D3D12_RESOURCE_DESC> {
        ID3D12Resource* const* texture = resource::resource_host_resource(obj(t));
        if (!texture || !*texture) return std::nullopt;
        return (*texture)->GetDesc();
    };
    vicious_gpu_targets shape{};
    for (size_t i = 0; i < targets.size() && i < 8; i++) {
        if (auto d = desc(targets[i])) {
            if (i == 0) {
                shape.width = d->Width;
                shape.height = d->Height;
            }
            shape.formats[i] = int32_t(d->Format);
        }
        shape.count++;
    }
    if (depth != 0) {
        if (auto d = desc(depth)) {
            if (shape.count == 0) {
                shape.width = d->Width;
                shape.height = d->Height;
            }
            shape.has_depth = 1;
            shape.depth = int32_t(d->Format);
        }
    }
    return shape;
}

namespace {
// The two textures of hair colours (none before the first hair resolve). Host textures, compared and
// never followed: one let go since then is only a number here.
std::array<std::atomic<const ID3D12Resource*>, 2> HAIR_COLOURS{};
}  // namespace

bool hair_colours(const ID3D12Resource* texture) {
    return std::any_of(HAIR_COLOURS.begin(), HAIR_COLOURS.end(),
                       [&](const auto& t) { return t.load(RELAXED) == texture; });
}

void State::name_hair_colours() const {
    // Views 31 and 32 of the table of root parameter 0, where all eight resolve programs read them.
    for (size_t i = 0; i < HAIR_COLOURS.size(); ++i) {
        const auto view = table_view(true, 0, uint32_t(31 + i) * 8);
        if (!view || view->kind != descriptor::ViewKind::Shader) continue;
        if (ID3D12Resource* const* host = resource::resource_host_resource(obj(size_t(view->a))))
            if (*host) HAIR_COLOURS[i].store(*host, RELAXED);
    }
}

bool State::bind(const HostList& list, const HostPipeline& p, bool c) {
    VICIOUS_GPU_ZONE_FINE("draw: bind (pipeline, roots, tables)");
    if (const HostPipeline* other = pipeline::tried(p)) return bind_as(list, *other, c);
    // The phone's picture, in a form of its own (phonescreen.cpp).
    if (phone_screen && !c)
        if (const HostPipeline* own = pipeline::pipeline_phone_screen(obj(pipeline), p)) return bind_as(list, *own, c);
    return bind_as(list, p, c);
}

bool State::bind_as(const HostList& list, const HostPipeline& p, bool c) {
    // The pass that gave a depth plane what shaders wrote to its twin
    // (`HostList::twin_out`) left the list with state of its own.
    if (list_pass_state_left(list)) set_again(list);
#ifdef VICIOUS_DIAGNOSTICS
    commands::barriers_program = &p.name;
    if (const pipeline::GraphicsState* g = p.of && !c ? p.of->state() : nullptr) {
        const D3D12_DEPTH_STENCIL_DESC& d = g->depth;
        commands::barriers_keeps_depth = (!d.DepthEnable || d.DepthWriteMask == D3D12_DEPTH_WRITE_MASK_ZERO) &&
                                         (!d.StencilEnable || d.StencilWriteMask == 0);
        // (targets_used names a target once for many pipelines.)
        if (!commands::barriers_keeps_depth && depth != 0 && depth_state == DEPTH_WRITE)
            commands::barriers_used(list, depth, DEPTH_WRITE, commands::Site{__FILE__, __LINE__});
    }
#endif
    ID3D12PipelineState* const pso = p.in_use();
    if (!pso) return false;
    if (c || vicious_gpu_cardzones_times() != 0) {
        // (`VICIOUS_CARD_TIMES=all`: a draw's kind is its pipeline and its
        // targets.)
        const uint64_t key = vicious_gpu_cardzones_draw_key(uint64_t(reinterpret_cast<uintptr_t>(pso)), c ? 1 : 0,
                                                            targets_key);
        zone_mark(list, key, true, [&] { return pipeline_at(p, *this); });
    } else {
        zone_mark(list, targets_key | 2, false, [&] { return targets_name(); });
    }
    ID3D12GraphicsCommandList* l = list.list;
    CAST_USE.clear();
#ifdef VICIOUS_DIAGNOSTICS
    watch_picks(p, c);
#endif
    // Heaps first: a root signature with directly indexed heaps must be set
    // after them.
    if (host_heaps != heaps) {
        ID3D12DescriptorHeap* hs[2] = {};
        UINT n = 0;
        for (size_t h : heaps) {
            if (h == 0) continue;
            if (descriptor::HostHeap* host = descriptor::descriptor_heap(obj(h)).host()) {
                hs[n++] = host->descriptor_heap();
                list_keep_object(list, host->descriptor_heap());
            }
        }
        l->SetDescriptorHeaps(n, hs);
        host_heaps = heaps;
        host_roots = {};
    }
    const size_t root = reinterpret_cast<size_t>(p.root.get());
#ifdef VICIOUS_DIAGNOSTICS
    descriptor::drawstat::add(descriptor::drawstat::BINDS, 1);
    descriptor::drawstat::add(descriptor::drawstat::ROOTS_CHANGED, host_roots[c ? 1 : 0] != root ? 1 : 0);
    descriptor::drawstat::add(descriptor::drawstat::ONLY_CONSTANTS, bound_sets == sets_other && bound_as == &p ? 1 : 0);
    bound_sets = sets_other;
    bound_as = &p;
#endif
    if (host_roots[c ? 1 : 0] != root) {
        if (c)
            l->SetComputeRootSignature(p.root.get());
        else
            l->SetGraphicsRootSignature(p.root.get());
        host_roots[c ? 1 : 0] = root;
        sent.begin(c);
    }
    // By host object: a title pipeline released and another made at its
    // address is another host pipeline (the list keeps the old one).
    if (host_pipeline != reinterpret_cast<size_t>(pso)) {
        if (!p.drawn.load(std::memory_order_relaxed) && !p.drawn.exchange(true, std::memory_order_relaxed))
            pipeline::drawn_first(p);
        pipeline::set_pipeline(l, pso, p.set);
        host_pipeline = reinterpret_cast<size_t>(pso);
        host_offset = {};
        // Hydrogen phase 8.7i: the mirror's indirect light (mirrorlight.cpp).
        mirror_role = 0;
        for (const auto& st : p.stages)
            if (st.shader && st.shader->mirror) mirror_role = st.shader->mirror;
        // The title may release the pipeline before it submits the list.
        list_drew_with(list, p.name, pso, p.root.get());
        if (c) list_card_step(list, p.name);
    }
    // One host pipeline for the sun's shadow maps, each with an offset of its own (pipeline::DepthOffset).
    if (!c) {
        const pipeline::DepthOffset offset = pipeline::pipeline_depth_offset(obj(pipeline));
        if (offset != host_offset) {
            Com<ID3D12GraphicsCommandList9> list9;
            if (SUCCEEDED(l->QueryInterface(IID_PPV_ARGS(list9.put()))))
                list9->RSSetDepthBias(0, std::bit_cast<float>(offset.clamp), std::bit_cast<float>(offset.slope));
            host_offset = offset;
        }
    }
    if (mirror_role == pipeline::HAIR_RESOLVE) name_hair_colours();
    if (c && mirror_role == pipeline::SHADOW_MOTION) note_motion();
    for (const auto& stage : p.stages) {
        const pipeline::Translated& t = stage.translated();
        const auto& plan = stage.plan;
        const std::string& hash = stage.shader->hash;
#ifdef VICIOUS_DIAGNOSTICS
        // With the fed heap's check: what the stage's roots and tables ask of
        // the fed heap is this program's.
        struct FedBinding {
            vicious_gpu_heapfeed_program before{};
            bool on = false;
            ~FedBinding() {
                if (on) vicious_gpu_heapfeed_binding_end(&before);
            }
        } fed;
        fed.on = vicious_gpu_heapfeed_binding_stage(reinterpret_cast<const uint8_t*>(stage.shader->stage),
                                                    std::strlen(stage.shader->stage),
                                                    reinterpret_cast<const uint8_t*>(hash.data()), hash.size(),
                                                    &fed.before) != 0;
        if (plan.memory || plan.structures) vicious_gpu_bvh_walker_bound(hash.data(), hash.size());
#endif
        if (stage.walks_listed) vicious_gpu_rt_walks_bound(hash.data(), hash.size());
        // Structures it picks from the view heap: kept for the list, or the
        // dispatch is dropped before the host side is ready.
        if (stage.heap_structures && vicious_gpu_rt_heap_structures(list.host, hash.data(), hash.size()) == 0)
            return false;
        // A program that reads title memory by address and traces no host
        // structure walks the console's structures, which nothing builds.
        if (plan.memory && !plan.structures) vicious_gpu_rt_walks_unbuilt(hash.data(), hash.size());
        STORES = plan.stores;
#ifdef VICIOUS_DIAGNOSTICS
        resource::nullviews_begin();
#endif
        // A stage that reads a view descriptor through a table reads its view
        // tables through lists (`t<SLOT_TABLES>`).
        std::vector<std::pair<uint8_t, uint32_t>> made = std::move(scratch.made);
        made.clear();
        std::optional<D3D12_GPU_DESCRIPTOR_HANDLE> list_view;
#ifdef VICIOUS_DIAGNOSTICS
        if (diag::CUT_GROUP != 0) {
            const std::string program = program_of(pipeline, &t);
            diag::cut_note(program, diag::CUT_PIPELINE, 0, uint64_t(pipeline));
            if (!c) {
                for (uint32_t i = 0; i < targets.size(); i++)
                    diag::cut_note(program, diag::CUT_TARGETS, i, uint64_t(targets[i]));
                diag::cut_note(program, diag::CUT_TARGETS, 8, uint64_t(depth));
                diag::cut_note(program, diag::CUT_STATE, 0, uint64_t(stencil.value_or(0)) + 1);
                diag::cut_note(program, diag::CUT_STATE, 1,
                               viewports.empty() ? 0 : uint64_t(viewports[0].Width) << 32 | uint32_t(viewports[0].Height));
                diag::cut_note(program, diag::CUT_STATE, 2,
                               scissors.empty() ? 0 : uint64_t(scissors[0].right) << 32 | uint32_t(scissors[0].bottom));
            }
        }
#endif
        if (plan.lists) {
            list_view = table_lists(list, t, plan, c, made);
            if (!list_view) {
                made.clear();
                made.emplace_back(uint8_t(0), UINT32_MAX);
            }
        } else {
#ifdef VICIOUS_DIAGNOSTICS
            if (!plan.table_used.empty()) descriptor::drawstat::add(descriptor::drawstat::LIST_NONE, 1);
#endif
            sampler_tables(list, plan.table_used, c);
        }
#ifdef VICIOUS_DIAGNOSTICS
        resource::nullviews_end(stage.shader->stage, hash);
#endif
        STORES = true;
        if (std::any_of(made.begin(), made.end(), [](const auto& m) { return m.second == UINT32_MAX; })) {
            scratch.made = std::move(made);
            VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET,
                                   "draw: dropped, its tables' lists could not be made (a table nothing described, no "
                                   "scratch memory or no free slot)"));
            return false;
        }
        // What the shader stores through root views and raw addresses is
        // copied back into title memory afterwards.
        const bool writes = plan.stores;
        // Title memory by address: what the shader finds it by.
        std::optional<Ready> memory;
        if (plan.memory) {
            // A shader that stores only through its views declares no copy of
            // title memory by address written.
            memory = memory_ready(list, c, writes && plan.stores_by_address);
            if (!memory) {
                scratch.made = std::move(made);
                VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET,
                                       "draw: dropped, its shader reads title memory by address and no view heap holds "
                                       "its views"));
                return false;
            }
        }
        if (stage.user_data) {
            const auto [param, dwords] = *stage.user_data;
            std::vector<uint32_t> values = std::move(scratch.values);
            values.assign(dwords, 0);
            const auto& roots = roots_ref(c);
            // (Small bag carried on belt. Old way: walk to big hut for each arrow.)
            // VICIOUS_DRAW_RECORD=0: the hut each time, for one whole hunt.
            static const bool belt = !says_zero(env("VICIOUS_DRAW_RECORD"));
            const auto* words = belt ? &plan.words : &t.host.user_data;
#ifdef VICIOUS_DIAGNOSTICS
            if (core::choice_tried() == core::Choice::DrawRecord && !core::choice_new_way()) words = &t.host.user_data;
#endif
            for (const auto& u : *words) {
                if (u.index >= values.size()) continue;
                if (u.root == RootType::Constants && u.slot < roots.size() &&
                    roots[u.slot].kind == Root::Kind::Constants) {
                    const auto& set = roots[u.slot].words;
                    values[u.index] = u.dword < set.size() ? set[u.dword] : 0;
                    continue;
                }
                if (u.root == RootType::Other && u.other == emit::USER_VIEW_BIAS) {
                    values[u.index] = view_bias(roots, upload_blocks, u.slot, &memo);
                    continue;
                }
                if (u.root == RootType::Other) {
                    values[u.index] = host_word(c, u.other, u.slot, u.dword, memory ? &*memory : nullptr);
                    continue;
                }
                if (u.root == RootType::Table) {
                    const auto listed =
                        std::find_if(made.begin(), made.end(), [&](const auto& m) { return m.first == u.slot; });
                    if (listed != made.end()) {
                        values[u.index] = listed->second;
                        continue;
                    }
                }
                values[u.index] = user_value(c, u.slot, uint32_t(u.root), u.dword);
            }
            sent.constants(list, c, param, values.data(), values.size());
            scratch.values = std::move(values);
        }
        scratch.made = std::move(made);
        // The instance arrays of the top levels bound to the structure views
        // (rt).
        std::array<std::optional<uint64_t>, sites::RTAS_VIEWS> arrays{};
        for (const auto& [root_list, srv] : {std::pair{&stage.root_cbvs, false}, std::pair{&stage.root_srvs, true}}) {
            for (const auto& [slot, param] : *root_list) {
                if (srv && slot == emit::SLOT_MEMORY) {
                    // Ours: the directory of title memory by address.
                    if (memory) sent.set(list, c, param, Arg::Srv, memory->directory);
                    continue;
                }
                if (srv && sites::is_rtas_slot(slot)) {
                    // Ours: the host top level of the structure view the
                    // shader's query traces (rt).
                    const uint32_t k = uint32_t(slot - sites::SLOT_RTAS);
                    std::optional<uint64_t> title;
                    if (const auto& at = plan.structure_user[k]) {
                        if (at->first == pipeline::SHADER_REPLACE_FROM_SLOT) {
                            // A replacement's view taken from another
                            // program's (its .views `from` line).
                            title = structure_from(at->second);
                        } else {
                            title = structure_view_address(c, at->first, at->second);
                            if (title && !structure_sources().list.empty()) structure_noted(hash, k, *title);
                        }
                    }
                    uint64_t gpu = 0, array = 0;
                    if (vicious_gpu_rt_structure(list.host, title ? 1 : 0, title.value_or(0), hash.data(),
                                                      hash.size(), k, &gpu, &array) == 0)
                        return false;
                    // (its instance array, from the same look-up, for
                    // `u<SLOT_INSTANCES + k>`)
                    arrays[k] = array;
                    sent.set(list, c, param, Arg::Srv, gpu);
                    continue;
                }
                if (srv && slot == emit::SLOT_TABLES) {
                    // Ours: the stage's table lists, a one-view table of the
                    // scratch chunk that holds them.
                    if (list_view) sent.set(list, c, param, Arg::Table, list_view->ptr);
                    continue;
                }
                if (srv && slot == emit::SLOT_STRIDES) {
                    // Ours, not the title's: the shader picks buffers from the
                    // view heap by an index it computes.
                    if (auto gpu = heap_buffers(list))
                        sent.set(list, c, param, Arg::Srv, *gpu);
                    else {
                        // (No map: give empty field, never leave hand hanging.)
                        VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET, "view heap: a shader picks buffers from one that is not set"));
                        if (!root_srv_at(sent, list, std::nullopt, param, c)) return false;
                    }
                    continue;
                }
                if (srv && slot == emit::SLOT_SHIFTS) {
                    // Ours, not the title's: the bytes each raw buffer view of
                    // the bound view heap begins before the title's view.
                    if (auto gpu = view_shifts(list))
                        sent.set(list, c, param, Arg::Srv, *gpu);
                    else {
                        VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET, "view heap: a shader reads buffers through one that is not set"));
                        if (!root_srv_at(sent, list, std::nullopt, param, c)) return false;
                    }
                    continue;
                }
                const auto& rs = roots_ref(c);
                if (slot >= rs.size() || rs[slot].kind != Root::Kind::View) {
                    const uint8_t s = slot;
                    VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET, "root view: a shader reads one the title did not set slot={}", s));
                    // A root view left unset is undefined: zeros.
                    if (srv && !root_srv_at(sent, list, std::nullopt, param, c)) return false;
                    if (!srv)
                        if (const auto zeros = mirror::shadow_zeros()) sent.set(list, c, param, Arg::Cbv, *zeros);
                    continue;
                }
                const uint64_t address = rs[slot].a, size = rs[slot].b;
#ifdef VICIOUS_DIAGNOSTICS
                if (diag::CUT_GROUP != 0)
                    diag::cut_note(program_of(pipeline, &t), diag::CUT_ROOT, slot, address != 0 ? 1 : 0);
#endif
                if (srv) {
#ifdef VICIOUS_DIAGNOSTICS
                    resource::nullviews_clear();
#endif
                    // The shader adds the bytes a raw view begins early by.
                    const auto gpu = root_srv(list, address, size, plan.is_biased(slot));
                    if (!gpu && !mirror::shadow_in_null_page(address)) {
                        static std::atomic<uint32_t> said{0};
                        if (said.fetch_add(1, std::memory_order_relaxed) < 8)
                            logf(Level::Warn, "vicious_gpu::host",
                                 "root view: a buffer with no host copy, zeros read (the first 8 said) program={} "
                                 "slot={} address={:#x} size={}",
                                 hash, slot, address, size);
                    }
                    if (!root_srv_at(sent, list, gpu, param, c)) return false;
#ifdef VICIOUS_DIAGNOSTICS
                    resource::nullviews_root_made(stage.shader->stage, hash);
#endif
                    continue;
                }
                // A constant buffer view inside a block the list handed out:
                // the block's bytes (on 256 bytes of it only).
                std::optional<uint64_t> gpu;
                if (auto block = upload_view(list, address); block && block->gpu % 256 == 0) gpu = block->gpu;
                if (!gpu) gpu = root_view(list, memo, address, size);
                if (!gpu) {
                    VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET, "root view: constants with no host copy, zeros read"));
                    gpu = mirror::shadow_zeros();
                }
                if (!gpu) continue;
                sent.set(list, c, param, Arg::Cbv, *gpu);
            }
        }
        // The tables' constants and buffers it reads from root descriptors
        // (`direct_constants`, `direct_buffers`, in `table_lists` above).
        if (!stage.table_cbvs.empty() || !stage.table_srvs.empty()) {
            for (const auto& [reg, param] : stage.table_cbvs)
                sent.set(list, c, param, Arg::Cbv, direct_cbv[reg % direct_cbv.size()]);
            for (const auto& [reg, param] : stage.table_srvs)
                sent.set(list, c, param, Arg::Srv, direct_srv[reg % direct_srv.size()]);
            sent.constants(list, c, stage.table_words, direct_words.data(), uint32_t(1 + stage.table_srvs.size()));
        }
        for (const auto& [slot, param] : stage.root_uavs) {
            if (vicious_gpu_rt_is_positions_slot(slot) != 0) {
                // Ours: the positions' pool, or the instance array of the top
                // level bound to structure view k (rt).
                const auto k = instances_view(slot);
                const std::optional<uint64_t> gpu = k ? arrays[*k] : rt_pool();
                if (!gpu) {
                    const uint8_t s = slot;
                    VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET,
                                           "dispatch: dropped, its shader reads positions the host side does not have "
                                           "(or its structure view is not bound) slot={}",
                                           s));
                    return false;
                }
                sent.set(list, c, param, Arg::Uav, *gpu);
                continue;
            }
            if (slot == sites::SLOT_RT_COUNTS) {
                // Ours: comparison mode's counters (rt).
                const auto gpu = rt_counters();
                if (!gpu) return false;
                sent.set(list, c, param, Arg::Uav, *gpu);
                continue;
            }
            if (slot == emit::SLOT_FAULTS) {
                // Ours: where shaders note the pages they found empty.
                if (memory) sent.set(list, c, param, Arg::Uav, memory->faults);
                continue;
            }
            std::optional<uint64_t> address;
            const auto& rs = roots_ref(c);
            if (slot < rs.size() && rs[slot].kind == Root::Kind::View) {
                address = rs[slot].a;
            } else {
                const uint8_t s = slot;
                VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET, "root view: a shader writes through one the title did not set slot={}", s));
            }
#ifdef VICIOUS_DIAGNOSTICS
            resource::nullviews_clear();
#endif
            if (!root_uav(list, address, param, c, writes)) return false;
#ifdef VICIOUS_DIAGNOSTICS
            resource::nullviews_root_made(stage.shader->stage, hash);
#endif
        }
    }
#ifdef VICIOUS_DIAGNOSTICS
    if (CAST_USE.both) resource::formatviews_both_ways(p.name);
#endif
    return true;
}

// Binds a root UAV: a raw unordered access view of the title buffer's host
// copy from `address` on, as a one-view table (a null view without an
// address, without a host copy shaders can write, or at an address not on 16
// bytes). With `writes`, what the shader stored is copied back into title
// memory when the list has run. False if the draw must be dropped.
// shortcut: a root view has no size: the view, the refresh and the copy back
// cover all that is left of the title's buffer.
bool State::root_uav(const HostList& list, std::optional<uint64_t> address, uint32_t param, bool c, bool writes) {
    auto find = [writes](uint64_t a) -> mirror::ShadowRef {
        // A buffer object of the uploaded class the shader writes leaves it
        // before the lookup.
        if (writes) resource::bufobj_shader_writable(size_t(a), 1);
        mirror::ShadowRef s = mirror::shadow_find(a, 1);
        if (!s) return s;
        if ((s->host_shape().second & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS) == 0) {
            VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET, "root UAV: of a buffer whose host copy shaders cannot write"));
            return mirror::ShadowRef();
        }
        return s;
    };
    auto ready = [&](uint64_t a, mirror::Shadow* s) {
        const uint64_t len = s->left(a);
#ifdef VICIOUS_DIAGNOSTICS
        vicious_gpu_rootsize_used(1, a, 0, len, s->left(a));
#endif
        shadow_refresh(list, s, a, len, ask_sizeless(mirror::Who::RootUav));
        if (writes) shadow_gpu_writes(list, s, a, len);
    };
    descriptor::Heap* heap = heaps[0] != 0 ? &descriptor::descriptor_heap(obj(heaps[0])) : nullptr;
    descriptor::HostHeap* host = heap ? heap->host() : nullptr;
    if (!host) {
        VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET, "draw: dropped, a root UAV without a bound view heap"));
        return false;
    }
    const auto key = std::make_pair(reinterpret_cast<size_t>(heap), address.value_or(0));
    uint32_t heap_slot = 0;
    mirror::ShadowRef shadow;
    if (auto it = root_uav_slots.find(key); it != root_uav_slots.end()) {
        heap_slot = it->second.first;
        if (address) shadow = it->second.second;
    } else {
        if (address) shadow = find(*address);
        const auto taken = single(key.first, *host);
        if (!taken) return false;
        heap_slot = *taken;
#ifdef VICIOUS_DIAGNOSTICS
        descriptor::drawstat::add(descriptor::drawstat::SLOTS_ROOT_UAVS, 1);
#endif
        if (shadow) {
            const uint64_t base = shadow->buffer->GetGPUVirtualAddress();
            const uint64_t offset = shadow->gpu(*address) - base;
            // Raw views start on 16 bytes: from the 16 bytes below, and the
            // shader adds the rest to its offsets (USER_VIEW_BIAS).
            const uint64_t bias = offset & 15;
            const uint64_t len = shadow->left(*address);
            host->raw_uav_at(heap_slot, shadow->buffer.get(), offset - bias, len + bias);
        } else {
            host->null_raw_uav_at(heap_slot);
#ifdef VICIOUS_DIAGNOSTICS
            if (address) {
                resource::nullviews_path(resource::NULLVIEWS_PATH_ROOT);
                resource::nullviews_made_null(mirror::shadow_find(*address, 1) ? NULL_NOT_WRITABLE : NULL_NO_COPY);
            }
#endif
        }
        root_uav_slots.emplace(key, RootSlot{heap_slot, shadow});
    }
    if (shadow) ready(*address, shadow.get());
    sent.set(list, c, param, Arg::Table, host->gpu_handle(heap_slot));
    return true;
}

// The host address a root SRV at `address` is bound at (`root_srv_at`): of
// its bytes in a block the list handed out (`UploadBlock`: the block's bytes
// in this host list's upload memory, no copy of title memory, nothing to
// bring up to date), or in the title buffer's host copy, brought up to date
// and held by the list (`refresh_root_srv`); from the 16 bytes below for a
// shader that adds the rest (USER_VIEW_BIAS). None, for zeros: a null
// address, no host copy, or an address not on 16 bytes of a shader that adds
// nothing (its every read would be shifted).
//
// A root descriptor, not a view: the title binds a root SRV at every draw by
// its address alone, and a descriptor is that address in the host copy, with
// no slot taken and no view made for a bind. Nothing bounds the shader's
// reads; the copy reaches to its buffer's end.
// shortcut: a root view has no size; without the engine's (rootsize)
// all that is left of its buffer is brought up to date.
std::optional<uint64_t> State::root_srv(const HostList& list, uint64_t address, uint64_t size, bool biased) {
#ifdef VICIOUS_DIAGNOSTICS
    auto null = [](uint8_t why) {
        resource::nullviews_path(resource::NULLVIEWS_PATH_ROOT);
        resource::nullviews_made_null(why);
    };
#endif
    if (mirror::shadow_in_null_page(address)) return std::nullopt;
    uint64_t gpu = 0, offset = 0;
    if (in_upload_block(address)) {
        auto v = upload_view(list, address);
        if (!v) {
#ifdef VICIOUS_DIAGNOSTICS
            null(NULL_NO_COPY);
#endif
            return std::nullopt;
        }
        gpu = v->gpu;
        offset = v->offset;
    } else {
        mirror::ShadowRef s = memo.find(address, 1, Asker::RootSrv);
        if (!s) {
#ifdef VICIOUS_DIAGNOSTICS
            null(NULL_NO_COPY);
#endif
            return std::nullopt;
        }
        refresh_root_srv(list, s.get(), address, size, s->left(address));
        const uint64_t base = s->buffer->GetGPUVirtualAddress();
        gpu = s->gpu(address);
        offset = gpu - base;
    }
    const uint64_t bias = offset & 15;
    if (biased) return gpu - bias;
    if (bias == 0) return gpu;
    VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET, "root SRV: not on 16 bytes, it reads zeros address={:#x}", address));
#ifdef VICIOUS_DIAGNOSTICS
    null(NULL_ROOT_OFF_16);
#endif
    return std::nullopt;
}

namespace {

// The bound view heap (not the sampler heap).
descriptor::Heap* view_heap(const std::array<size_t, 2>& heaps) {
    for (size_t h : heaps) {
        if (h == 0) continue;
        descriptor::Heap& heap = descriptor::descriptor_heap(obj(h));
        if (!heap.samplers()) return &heap;
    }
    return nullptr;
}

}  // namespace

// For a shader that reads buffers through descriptors from tables or the
// view heap: the GPU address of the bound view heap's table of raw view
// shifts by host slot (SLOT_SHIFTS), held by `list`.
std::optional<uint64_t> State::view_shifts(const HostList& list) {
    const uint64_t id = list.id();
    if (fast_tables[1].answers(id, heaps)) return fast_tables[1].gpu;
    descriptor::Heap* heap = view_heap(heaps);
    if (!heap) return std::nullopt;
    descriptor::HostHeap* host = heap->host();
    if (!host || !host->shifts_resource()) return std::nullopt;
    const uint64_t gpu = host->shifts_gpu;
    fast_tables[1] = {id, heaps, gpu};
    const std::pair<uint64_t, uint64_t> asked{id, gpu};
    if (heap_tables[1] == asked) return gpu;
    heap_tables[1] = asked;
    // The list may outlive the title's heap object, which owns the table.
    ID3D12Resource* buffer = host->shifts_resource();
    if (list_first_use(list, reinterpret_cast<size_t>(buffer))) list.keep(buffer);
    return gpu;
}

// A thread running a render phase the frame waits on (vicious_gpu_draw_
// defer_heap_pass, phasesplit.cpp): its list does not start the frame's pass
// while the last one is at most a frame old, so neither its submission waits
// for the pass nor its thread for the one before.
thread_local bool DEFER_PASS = false;
// Lists of such threads that left the frame's pass to another.
std::atomic<uint64_t> HEAP_PASSES_LEFT{0};

void heap_pass(const HostList& list, descriptor::Heap* heap, descriptor::HostHeap* host, uint64_t frame);

// VICIOUS_SUBMIT_TIMES: the pass's time by part (heap_pass), since the pass
// thread's last line of them.
enum PassPart : size_t { FindSlots, FindMemory, MakeAhead, MakeView, FindCopy, PutBack, HoldCopies, AskItems, AskList, PASS_PARTS };
std::array<std::atomic<uint64_t>, PASS_PARTS> PASS_PART_NS{};
std::atomic<uint64_t> PASS_SLOTS{0}, PASS_COPIES{0}, PASS_CHANGED{0};

// The time since the last call goes to `part`; nothing without the submit
// times.
struct PassClock {
    const bool on = vicious_gpu_place_times() != 0;
    std::chrono::steady_clock::time_point at = on ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    std::array<uint64_t, PASS_PARTS> ns{};
    void to(PassPart part) {
        if (!on) return;
        const auto now = std::chrono::steady_clock::now();
        ns[part] += uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(now - at).count());
        at = now;
    }
    ~PassClock() {
        if (!on) return;
        for (size_t i = 0; i < PASS_PARTS; i++) PASS_PART_NS[i].fetch_add(ns[i], std::memory_order_relaxed);
    }
};

// The line of them: `passes` since the last one, and what lists waited.
void say_pass_parts(uint64_t passes, uint64_t pass_us, uint64_t waits, uint64_t waited_us) {
    if (vicious_gpu_place_times() == 0) return;
    const double n = double(std::max<uint64_t>(1, passes));
    std::array<double, PASS_PARTS> ms{};
    for (size_t i = 0; i < PASS_PARTS; i++) ms[i] = double(PASS_PART_NS[i].exchange(0, std::memory_order_relaxed)) / 1e6 / n;
    logf(Level::Info, "vicious_gpu::submittimes",
         "the heap's buffer views pass (VICIOUS_SUBMIT_TIMES): {} passes, {:.2f} ms each, {:.0f} slots ({:.0f} changed) and {:.0f} copies: "
         "slots found {:.2f} and by memory {:.2f}, made ahead {:.2f}, views {:.2f}, copies found {:.2f}, put back {:.2f}, "
         "held {:.2f}, asks {:.2f}, given to the list {:.2f} (ms); lists waited {} times, {:.1f} ms in all",
         passes, double(pass_us) / 1000.0 / n, double(PASS_SLOTS.exchange(0, std::memory_order_relaxed)) / n,
         double(PASS_CHANGED.exchange(0, std::memory_order_relaxed)) / n,
         double(PASS_COPIES.exchange(0, std::memory_order_relaxed)) / n, ms[0], ms[1], ms[2], ms[3], ms[4], ms[5], ms[6],
         ms[7], ms[8], waits, double(waited_us) / 1000.0);
}

// How long a recording thread waits for a pass before the pass thread is
// raised above the title's threads, until the pass ends: a pass nobody waits
// on, or one that ends soon, takes no core from them and changes no priority.
constexpr std::chrono::microseconds PASS_BOOST_AFTER{500};

// The pass over the heap's buffer views (State::heap_buffers) on a thread of
// its own, not on the recording thread that met it. What it asks of the list
// (refreshes, held copies) goes into the list's deferred work, which runs at
// the submission; the list waits for a pass still running before it is
// submitted, reset or dropped (heap_pass_join). One pass at a time.
class PassThread {
public:
    static PassThread& get() {
        static PassThread* made = new PassThread();
        return *made;
    }

    // Runs `f`, the pass of `list`, once the one before has ended.
    void run(const void* list, std::function<void()> f) {
        std::unique_lock g(lock_);
        done_.wait(g, [&] { return !busy_; });
        busy_ = true;
        job_ = std::move(f);
        PENDING.store(list, std::memory_order_release);
        work_.notify_one();
    }

    // Waits for the pass of `list` if it is running (null: any pass).
    void join(const void* list) {
        std::unique_lock g(lock_);
        if (!busy_ || (list && PENDING.load(std::memory_order_relaxed) != list)) return;
        const auto from = std::chrono::steady_clock::now();
        if (rank_ < THREAD_PRIORITY_ABOVE_NORMAL && !boosted_ && handle_ && !done_.wait_for(g, PASS_BOOST_AFTER, [&] { return !busy_; }) && busy_ &&
            !boosted_ && SetThreadPriority(handle_, THREAD_PRIORITY_ABOVE_NORMAL)) {
            boosted_ = true;
            boosts_++;
        }
        done_.wait(g, [&] { return !busy_; });
        waits_++;
        waited_us_ += uint64_t(
            std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - from).count());
    }

    // The list whose pass runs now (null: none).
    static inline std::atomic<const void*> PENDING{nullptr};

private:
    PassThread() {
        std::thread([this] { loop(); }).detach();
    }

    void loop() {
        SetThreadDescription(GetCurrentThread(), L"vicious heap pass");
        if (rank_ != THREAD_PRIORITY_NORMAL) SetThreadPriority(GetCurrentThread(), rank_);
        {
            HANDLE self = nullptr;
            if (DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &self,
                                THREAD_SET_INFORMATION | THREAD_QUERY_INFORMATION, FALSE, 0)) {
                std::lock_guard g(lock_);
                handle_ = self;
            }
        }
        auto last = std::chrono::steady_clock::now();
        uint64_t passes = 0, pass_us = 0;
        for (;;) {
            std::function<void()> f;
            {
                std::unique_lock g(lock_);
                work_.wait(g, [&] { return job_ != nullptr; });
                f = std::move(job_);
                job_ = nullptr;
            }
            const auto began = std::chrono::steady_clock::now();
            // A pass that throws is said; the lists waiting for it go on.
            try {
                f();
            } catch (const std::exception& e) {
                logf(Level::Error, TARGET, "buffer views picked by index: the pass on its thread failed error={}",
                     e.what());
            } catch (...) {
                logf(Level::Error, TARGET, "buffer views picked by index: the pass on its thread failed");
            }
            // The list was closed while its pass ran: its steps are all here.
            if (const void* list = PENDING.load(std::memory_order_relaxed)) vicious_gpu_hostlist_sum_if_closed(list);
            const auto ended = std::chrono::steady_clock::now();
            passes++;
            pass_us += uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(ended - began).count());
            uint64_t waits = 0, waited = 0, boosts = 0;
            {
                std::lock_guard g(lock_);
                busy_ = false;
                if (boosted_) {
                    SetThreadPriority(GetCurrentThread(), rank_);
                    boosted_ = false;
                }
                PENDING.store(nullptr, std::memory_order_release);
                if (ended - last >= std::chrono::seconds(5)) {
                    waits = std::exchange(waits_, 0);
                    waited = std::exchange(waited_us_, 0);
                    boosts = std::exchange(boosts_, 0);
                }
            }
            done_.notify_all();
            if (ended - last >= std::chrono::seconds(5)) {
                logf(Level::Info, TARGET,
                     "buffer views picked by index, the pass on its own thread since "
                     "the last line: {} passes, {:.1f} ms each; lists that waited for one before their submission, "
                     "reset or drop {} ({:.1f} ms in all); lists of phases the frame waits on that left the pass "
                     "to another {}; passes raised while waited on {}",
                     passes, double(pass_us) / 1000.0 / double(std::max<uint64_t>(1, passes)), waits,
                     double(waited) / 1000.0, HEAP_PASSES_LEFT.exchange(0, RELAXED), boosts);
                say_pass_parts(passes, pass_us, waits, waited);
                last = ended;
                passes = pass_us = 0;
            }
        }
    }

    std::mutex lock_;
    std::condition_variable work_, done_;
    bool busy_ = false;
    std::function<void()> job_;
    uint64_t waits_ = 0, waited_us_ = 0, boosts_ = 0;
    // The pass thread's own handle (for the demand raise), and whether the
    // running pass was raised.
    HANDLE handle_ = nullptr;
    bool boosted_ = false;
    const int rank_ = THREAD_PRIORITY_NORMAL;
};

// Waits for the heap pass of `list` (a C++ host list; null: any) if it runs
// now (host.h).
void heap_pass_join(const void* list) {
    const void* pending = PassThread::PENDING.load(std::memory_order_acquire);
    if (!pending || (list && pending != list)) return;
    PassThread::get().join(list);
}

bool heap_pass_runs(const void* list) { return PassThread::PENDING.load(std::memory_order_acquire) == list; }

// Below this many named slots the pass makes them itself.
constexpr size_t PREMAKE_MIN_SLOTS = 64;

// For a shader that picks buffers from the view heap by an index it computes
// (SM 6.6 dynamic resources): the GPU address of the heap's table of element
// strides, with every buffer view of the heap given its host slot and its
// memory brought up to date when `list` is submitted. Tables tell us which
// views a draw reads; nothing tells us which of the heap's a computed index
// names, so all of them are made ready, once per list.
// shortcut: the buffers are read, not written: what such a shader writes
// through a picked unordered access view stays in the host copy. A list
// refreshes them where it first runs such a shader; title writes recorded
// later in the same list are not seen.
// The buffer views written since this frame's pass over the heap: made here,
// before the list that may pick them goes on. Without it such a slot shows
// nothing, or what it held before, until the next frame's pass: an object that
// just loaded in or changed its parts is black for one frame. Their copies'
// later writes stay the next pass's work, and so do the slots (they stay named).
void heap_premake(descriptor::Heap* heap, descriptor::HostHeap* host, const std::vector<uint32_t>& slots);
void late_views(descriptor::Heap* heap, descriptor::HostHeap* host, bool pass = false) {
    host->make_new_buffers([&](const std::vector<uint32_t>& slots) {
        struct PhaseGuard {
            uint8_t was;
            ~PhaseGuard() { mirror::vm_back(was); }
        } phase{mirror::vm_enter(mirror::Phase::HeapPass)};
        // (Many holes: call tribe. Few: own hands.)
        if (slots.size() >= PREMAKE_MIN_SLOTS)
            heap_premake(heap, host, slots);
        else
            for (uint32_t slot : slots)
                if (const std::optional<uint64_t> handle = heap->handle(slot))
                    host->mirror_by(slot, *handle, descriptor::By::Pass);
        if (pass) return;
        static core::Look LATE;
        LATE.seen(TARGET, "buffer views written after the frame's pass, made before the next list",
                  [&] { return std::format("; {} now", slots.size()); });
    });
}

std::optional<uint64_t> State::heap_buffers(const HostList& list) {
    VICIOUS_GPU_ZONE_FINE("draw: heap buffer views pass");
    const uint64_t id = list.id();
    if (fast_tables[0].answers(id, heaps)) return fast_tables[0].gpu;
    descriptor::Heap* heap = view_heap(heaps);
    if (!heap) return std::nullopt;
    descriptor::HostHeap* host = heap->host();
    if (!host || !host->strides_resource()) return std::nullopt;
    const uint64_t gpu = host->strides_gpu;
    fast_tables[0] = {id, heaps, gpu};
    const std::pair<uint64_t, uint64_t> asked{id, gpu};
    if (heap_tables[0] == asked) return gpu;
    heap_tables[0] = asked;
    ID3D12Resource* strides = host->strides_resource();
    // The list may outlive the title's heap object, which owns the table:
    // every one bound in the list is kept until it has run, a second view
    // heap's bound after the once-per-list pass included.
    if (list_first_use(list, reinterpret_cast<size_t>(strides))) list.keep(strides);
    // One key per list, as textures have: no title resource is there.
    constexpr size_t ONCE = SIZE_MAX - 0x5e;
    if (!list_first_use(list, ONCE)) return gpu;
    // The pass itself once per frame: per list it ran up to 51 times a frame
    // over 81,000 views and 4,100 host copies, 18 s of every frame.
    // shortcut: what the title writes into such buffers between lists of one
    // frame is seen a frame late.
    static std::atomic<uint64_t> FRAME{UINT64_MAX};
    const uint64_t frame = mirror::frame_current();
    if (DEFER_PASS) {
        const uint64_t last = FRAME.load(RELAXED);
        if (last == frame || (last != UINT64_MAX && frame <= last + 1)) {
            HEAP_PASSES_LEFT.fetch_add(1, RELAXED);
            // (Hunter late or not yet up, no matter: new scratches get scratched here. No runner leaves on old ones.)
            late_views(heap, host);
            return gpu;
        }
    }
    if (FRAME.exchange(frame, RELAXED) == frame) {
        late_views(heap, host);
        return gpu;
    }
    PassThread::get().run(list.host, [list, heap, host, frame] { heap_pass(list, heap, host, frame); });
    return gpu;
}

// ---- a burst of views made on the team's threads ----
//
// When the title writes thousands of buffer views at once (a weapon raised:
// its model and the arms'), the pass makes each in turn. `heap_premake`
// makes the named slots ahead of the pass's own loop on the shared team
// (share_out), the pass's thread taking its share; the loop then finds them
// made. It changes nothing the pass decides: the same slots are made the
// same way, before the loop rather than in it.

// Slots a thread takes at a time.
constexpr size_t PREMAKE_CHUNK = 8;

// Makes the buffer views of `slots` of `host` (the host side of `heap`), and
// returns once all are made.
void heap_premake(descriptor::Heap* heap, descriptor::HostHeap* host, const std::vector<uint32_t>& slots) {
    if (slots.size() < PREMAKE_MIN_SLOTS) return;
    share_out(slots.size(), PREMAKE_CHUNK, [&](size_t from, size_t to) {
        struct PhaseGuard {
            uint8_t was;
            ~PhaseGuard() { mirror::vm_back(was); }
        } phase{mirror::vm_enter(mirror::Phase::HeapPass)};
        for (size_t k = from; k < to; k++)
            if (const std::optional<uint64_t> handle = heap->handle(slots[k]))
                host->mirror_by(slots[k], *handle, descriptor::By::Pass);
    });
}

#ifndef VICIOUS_DIAGNOSTICS
// What the pass's loop asks of one named slot: its view, made, and what the
// view reads (none: no view, or no buffer view).
struct Looked {
    std::optional<descriptor::View> view;
    std::optional<Picked> now;
};

// `heap_premake` that also keeps each slot's view and finds its host copy:
// the loop then only compares and puts back. (A copy made meanwhile by
// another slot's making names this one at the next pass, as one made by a
// recording thread during the pass does: the counts are read before it.)
// Empty: the pass does it itself.
std::vector<Looked> heap_look(descriptor::Heap* heap, descriptor::HostHeap* host, const std::vector<uint32_t>& slots) {
    std::vector<Looked> looked;
    if (slots.size() < PREMAKE_MIN_SLOTS) return looked;
    looked.resize(slots.size());
    share_out(slots.size(), PREMAKE_CHUNK, [&](size_t from, size_t to) {
        struct PhaseGuard {
            uint8_t was;
            ~PhaseGuard() { mirror::vm_back(was); }
        } phase{mirror::vm_enter(mirror::Phase::HeapPass)};
        for (size_t k = from; k < to; k++) {
            const std::optional<uint64_t> handle = heap->handle(slots[k]);
            if (!handle) continue;
            Looked& l = looked[k];
            l.view = host->mirror_by(slots[k], *handle, descriptor::By::Pass);
            if (!l.view) continue;
            if (auto watched = buffer_copy_watched(*l.view))
                l.now = Picked{std::move(watched->found), watched->watch, descriptor::descriptor_entry_at(*handle)};
        }
    });
    return looked;
}
#endif

// The pass of State::heap_buffers itself, on the pass thread.
void heap_pass(const HostList& list, descriptor::Heap* heap, descriptor::HostHeap* host, uint64_t frame) {
    const auto started = std::chrono::steady_clock::now();
    // The pass is a phase of its own (vmcalls).
    struct PhaseGuard {
        uint8_t was;
        ~PhaseGuard() { mirror::vm_back(was); }
    } phase{mirror::vm_enter(mirror::Phase::HeapPass)};
    // Per host heap: what each slot's buffer view reads, kept from pass to
    // pass (`Picks`; to look at all 83,000 slots takes 0.1 s at best). A pass
    // looks again at the slots something named since the last one: the title
    // wrote the slot (`HostHeap::buffer_changes`), a release ended its view
    // (`descriptor_ended_in`), or the host copies of its memory changed
    // (`stage_changes_in`). At a heap's first pass, and after more releases
    // or changes than their logs keep, it looks at all of them.
    static std::mutex KEPT_LOCK;
    static std::unordered_map<size_t, Picks> KEPT;
    std::unique_lock kept(KEPT_LOCK);
    PassClock clock;
    Picks& picks = KEPT[reinterpret_cast<size_t>(host)];
    // The counts before anything is resolved: what this pass finds shows
    // every change and release up to them, and a later one names its slots
    // at the next pass.
    const uint64_t seq = descriptor::stage_seq();
    const uint64_t ended = descriptor::descriptor_ended_count();
    auto changes = descriptor::stage_changes_in(picks.seq, seq);
    auto entries = descriptor::descriptor_ended_in(picks.ended, ended);
    late_views(heap, host, true);
    std::vector<uint32_t> slots = host->buffer_changes();
    uint64_t why[5] = {};
    bool all;
    if (picks.passes >= 1 && changes && entries) {
        const size_t written = slots.size();
        for (uint32_t entry : *entries) picks.of_entry(entry, slots);
        const size_t released = slots.size();
        if (!changes->empty()) {
            clock.to(FindSlots);
            picks.of_memory(joined(std::move(*changes)), slots);
            clock.to(FindMemory);
        }
        why[0] = written;
        why[1] = released - written;
        why[2] = slots.size() - released;
        all = false;
    } else {
        const auto every = host->buffer_slots();
        slots.insert(slots.end(), every.begin(), every.end());
        picks.every(slots);
        all = true;
    }
    std::sort(slots.begin(), slots.end());
    slots.erase(std::unique(slots.begin(), slots.end()), slots.end());
    if (all) why[3] = slots.size();
    picks.seq = seq;
    picks.ended = ended;
    picks.passes++;
    // In a diagnostics build, the sweep: a share of the heap's buffer slots
    // at every pass, named or not, so that each is looked at once in
    // `SWEEP_PASSES` passes. It checks the events above: a slot it finds
    // changed that none of them named is counted and said
    // (`HEAP_SWEEP_FOUND`), and brought up to date as a named one is.
#ifdef VICIOUS_DIAGNOSTICS
    const size_t named = slots.size();
    if (!all && heap_sweep_on()) {
        const size_t share = (host->buffer_slot_count() + SWEEP_PASSES - 1) / SWEEP_PASSES;
        const std::vector<uint32_t> swept = host->buffer_slots_from(picks.cursor, share);
        picks.cursor = !swept.empty() && swept.size() == share ? (swept.back() == UINT32_MAX ? UINT32_MAX : swept.back() + 1) : 0;
        for (uint32_t slot : swept)
            if (!std::binary_search(slots.begin(), slots.begin() + named, slot)) slots.push_back(slot);
        why[4] = slots.size() - named;
    }
#endif
    for (size_t i = 0; i < 5; i++) HEAP_PASS_WHY[i].fetch_add(why[i], RELAXED);
    // Whether the device was there before the pass: a view that removes it
    // is named below.
    static std::atomic<bool> GONE{false};
    bool alive = !GONE.load(RELAXED) && !descriptor::host_device_removed();
    // Many named slots (a burst of views the title wrote): made ahead on the
    // helper threads and this one, so the loop below finds them made.
    clock.to(FindSlots);
#ifdef VICIOUS_DIAGNOSTICS
    if (alive && slots.size() >= PREMAKE_MIN_SLOTS) heap_premake(heap, host, slots);
#else
    std::vector<Looked> looked;
    if (alive) looked = heap_look(heap, host, slots);
#endif
    clock.to(MakeAhead);
    size_t moved = 0;
    for (size_t n = 0; n < slots.size(); n++) {
        const uint32_t index = slots[n];
#ifdef VICIOUS_DIAGNOSTICS
        // For a slot of the sweep's share: whether the title wrote it since
        // the pass began, and the counts now. Taken before the look, which may
        // make a copy itself.
        struct Swept {
            bool written;
            uint64_t seq, ended;
        };
        std::optional<Swept> swept;
        if (n >= named)
            swept = Swept{host->buffer_changed(index), descriptor::stage_seq(), descriptor::descriptor_ended_count()};
#endif
        const std::optional<uint64_t> handle = heap->handle(index);
        std::optional<descriptor::View> view;
        std::optional<Picked> now;
#ifndef VICIOUS_DIAGNOSTICS
        if (n < looked.size()) {
            view = std::move(looked[n].view);
            now = std::move(looked[n].now);
        } else
#endif
        if (handle) view = host->mirror_by(index, *handle, descriptor::By::Pass);
        clock.to(MakeView);
        if (view && handle) {
            // Every 64 views while the device lives (a cheap query).
            if (alive && n % 64 == 63) {
                if (auto removed = descriptor::host_device_removed()) {
                    alive = false;
                    GONE.store(true, RELAXED);
                    std::string last;
                    for (size_t k = n - 63; k <= n; k++) {
                        auto h = heap->handle(slots[k]);
                        auto v = h ? descriptor::descriptor_view(*h) : std::nullopt;
                        if (!v) continue;
                        last += "\n    " + cut(std::format("{}: {}", slots[k], descriptor::view_debug(*v)), 200);
                    }
                    logf(Level::Error, TARGET,
                         "host device: removed while buffer views of the heap were made; one of: [{}\n] why={} slot={}",
                         last, *removed, index);
                    vicious_gpu_host_log_removal_context();
                }
            }
            // The copy the slot shows (`buffer_copy`), not the one the view's
            // range alone would find.
#ifndef VICIOUS_DIAGNOSTICS
            if (n >= looked.size())
#endif
            if (auto watched = buffer_copy_watched(*view)) {
#ifdef VICIOUS_DIAGNOSTICS
                if (watched->found && host->shows(index, watched->found->shadow->buffer.get()) == false)
                    HEAP_VIEWS_ELSEWHERE.fetch_add(1, RELAXED);
#endif
                now = Picked{std::move(watched->found), watched->watch, descriptor::descriptor_entry_at(*handle)};
            }
        }
#ifdef VICIOUS_DIAGNOSTICS
        const std::optional<Picked> before = swept ? picks.kept(index) : std::nullopt;
        if (swept && !swept->written) {
            if (auto what = unheard(before ? &*before : nullptr, view.has_value(), now ? &*now : nullptr)) {
                // Named since the pass began, for the next pass: by a change
                // of the copies of its memory, or by a release that ended its
                // view. (A log that lost some counts as naming.)
                std::optional<std::pair<uint64_t, uint64_t>> watches[2];
                if (before) watches[0] = before->watch;
                if (now) watches[1] = now->watch;
                bool changed = true;
                if (auto told = descriptor::stage_changes_in(seq, swept->seq)) {
                    const auto j = joined(std::move(*told));
                    changed = false;
                    for (const auto& w : watches) changed |= w && meets(j, *w);
                }
                bool released = true;
                if (auto gone = descriptor::descriptor_ended_in(ended, swept->ended)) {
                    released = before && before->entry &&
                               std::find(gone->begin(), gone->end(), *before->entry) != gone->end();
                }
                if (!changed && !released) {
                    HEAP_SWEEP_FOUND[*what].fetch_add(1, RELAXED);
                    static std::atomic<uint64_t> said{0};
                    if (said.fetch_add(1, RELAXED) < 32) {
                        static const char* const WHAT[5] = {
                            "its view had ended",
                            "its memory has no copy any more",
                            "its memory has a copy where it had none",
                            "its memory has another copy",
                            "its view reads another range of the same copy",
                        };
                        const std::string text = cut(view ? descriptor::view_debug(*view) : std::string(), 200);
                        const std::string watched =
                            before ? std::format("Some(\"{:#x}..{:#x}\")", before->watch.first, before->watch.second)
                                   : std::string("None");
                        const std::string entry = before && before->entry ? std::format("Some({})", *before->entry)
                                                                          : std::string("None");
                        logf(Level::Warn, TARGET,
                             "buffer views picked by index: the sweep found a slot changed that no event had named "
                             "(the first 32 are said) slot={} found={} watched={} entry={} view={}",
                             index, WHAT[*what], watched, entry, text);
                    }
                }
            }
        }
#endif
        clock.to(FindCopy);
        if (picks.set(index, now ? &*now : nullptr)) moved++;
        clock.to(PutBack);
    }
    // The copies the views read, the list's until it has run: the kept ones
    // are held together (`Picks::held`).
    const uint32_t views = picks.views();
    const std::shared_ptr<const mirror::HeldCopies> held = picks.held();
    vicious_gpu_hostlist_hold_copies(list.host, &held);
    clock.to(HoldCopies);
    // One that is not the layer's own card buffer is brought up to date over
    // the span its views cover, all of them in one batch: one lock of the
    // list's deferred work. Of the layer's own, a buffer object with a write
    // lock open is told (its bytes go up again with the list).
    // Memory that is not write-watched is copied whole by every refresh, at
    // most once a frame. (It was once refreshed only every 120 frames:
    // streamed geometry then drew from stale buffers, and the garbage ended
    // runs.)
    static std::unordered_map<size_t, uint64_t> WHOLE;  // (under KEPT_LOCK)
    std::vector<vicious_gpu_shadow_refresh_item> refreshes;
    std::vector<Picks::Copy>& copies = picks.copies();
    constexpr size_t AHEAD = 12;
    for (size_t i = 0; i < copies.size(); i++) {
        if (i + AHEAD < copies.size()) {
            const Picks::Copy& next = copies[i + AHEAD];
            if (next.shadow) _mm_prefetch(reinterpret_cast<const char*>(&next.shadow->place), _MM_HINT_T0);
            if (next.object) _mm_prefetch(static_cast<const char*>(next.object), _MM_HINT_T0);
        }
        Picks::Copy& c = copies[i];
        if (!c.shadow) continue;
        if (c.owned) {
#ifdef VICIOUS_DIAGNOSTICS
            const bool told = true;  // (its reads of the fed heap are checked)
#else
            const bool told = c.object && static_cast<const resource::BufObject*>(c.object)->lock_open();
            c.shadow->place.asked(mirror::Who::HeapViews);
#endif
            if (told) {
                picks.settle(c);
                shadow_refresh(list, c.shadow.get(), c.from, c.to - c.from, ask_sized(mirror::Who::HeapViews, c.to - c.from));
            }
            continue;
        }
        if (c.shadow->unwatched()) {
            // By the copy's number: a copy made where one let go was has
            // never been refreshed.
            const auto [it, first] = WHOLE.try_emplace(size_t(c.shadow->id), frame);
            if (!first && frame <= it->second) continue;
            it->second = frame;
        }
        picks.settle(c);
        const mirror::Ask ask = ask_sized(mirror::Who::HeapViews, c.to - c.from);
        // (`picks` holds the copy until the call is over.)
        refreshes.push_back(vicious_gpu_shadow_refresh_item{c.shadow.get(), c.from, c.to - c.from, ask.declared,
                                                            uint32_t(ask.who), 0});
    }
    clock.to(AskItems);
    if (!refreshes.empty()) vicious_gpu_shadow_refresh_many(list.host, refreshes.data(), refreshes.size());
    clock.to(AskList);
    PASS_SLOTS.fetch_add(slots.size(), RELAXED);
    PASS_COPIES.fetch_add(picks.copy_count(), RELAXED);
    PASS_CHANGED.fetch_add(moved, RELAXED);
    HEAP_PASS_VIEWS[0].fetch_add(slots.size(), RELAXED);
    HEAP_PASS_VIEWS[1].fetch_add(refreshes.size(), RELAXED);
    HEAP_BUFFER_PASSES.fetch_add(1, RELAXED);
    const auto elapsed = std::chrono::steady_clock::now() - started;
    HEAP_BUFFER_MICROS.fetch_add(uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count()),
                                 RELAXED);
    static std::atomic<uint64_t> LOGGED{0};
    // The first pass and every growth of the set by half.
    const uint64_t seen = LOGGED.load(RELAXED);
    if (uint64_t(views) > seen + seen / 2) {
        LOGGED.store(views, RELAXED);
        logf(Level::Debug, TARGET,
             "buffer views picked by index: those of the heap made ready slots={} views={} copies={} ms={}",
             slots.size(), views, picks.copy_count(),
             std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count());
    }
}

#ifdef VICIOUS_DIAGNOSTICS
// For the frame listing, after a dropped dispatch's line: its group counts
// and the compute root arguments it was recorded with (root constants as hex
// dwords, root views with the title buffer they point into). A program that
// does not translate has no bindings to list; these say which memory it would
// have read and written.
void State::list_dropped_roots(std::array<uint32_t, 3> groups) const {
    auto text = [&] {
        std::string out = std::format("  its roots ({}x{}x{}):", groups[0], groups[1], groups[2]);
        for (size_t slot = 0; slot < compute.size(); slot++) {
            const Root& r = compute[slot];
            switch (r.kind) {
                case Root::Kind::None: break;
                case Root::Kind::Table: out += std::format(" {}=table {:#x}", slot, r.a); break;
                case Root::Kind::Constants: {
                    out += std::format(" {}=constants [", slot);
                    const size_t n = std::min<size_t>(r.words.size(), 48);
                    for (size_t i = 0; i < n; i++) out += std::format("{}{:x}", i ? ", " : "", r.words[i]);
                    out += "]";
                    break;
                }
                case Root::Kind::View: {
                    out += std::format(" {}=view {:#x}", slot, r.a);
                    if (r.b != 0) out += std::format(" of {} bytes", r.b);
                    if (auto e = mirror::shadow_extent(r.a))
                        out += std::format(" in buffer {:#x}+{:#x}", e->first, e->second);
                    else
                        out += " in no buffer";
                    break;
                }
            }
        }
        return out;
    };
    vicious_gpu_capture_op(0, &commands::detail::make_text<decltype(text)>, &text);
}

// A draw, dispatch or indirect execution was recorded into `list`
// (`compute`: with the compute roots). Its unordered access views
// (`view_keys`) are compared with those bound earlier in the host list
// (barriers counts):
// - `indirect`, an indirect execution of the title's record: none when
//   clamped, else the record's range: the record in a view bound earlier in
//   the list, and whether a title barrier ordering execute-indirect stands
//   after the last such bind; or bound nowhere earlier in it.
// - Whether a command that may store bound one of the views earlier in the
//   list with no barrier call since: on the host nothing orders the two (an
//   upper bound).
void State::note_views(const HostList& list, bool c, std::optional<std::optional<std::pair<uint64_t, uint64_t>>> indirect) {
    const auto [calls, ordering] = commands::barriers_epochs(list);
    const uint64_t id = list.id();
    Views v = std::move(views);
    if (v.list != id) {
        v.bound.clear();
        v.indirect = false;
        v.list = id;
    }
    v.keys.clear();
    const bool stores = view_keys(c, v.keys);
    if (indirect) {
        using commands::Execution;
        const bool first = !std::exchange(v.indirect, true);
        Execution e = Execution::Clamped;
        if (*indirect) {
            const auto [at, len] = **indirect;
            const uint64_t end = at + std::max<uint64_t>(len, 1) < at ? UINT64_MAX : at + std::max<uint64_t>(len, 1);
            const ViewKey r{true, at, end};
            std::optional<uint64_t> last;
            for (const auto& b : v.bound)
                if (b.key.meets(r)) last = std::max(last.value_or(0), b.ordering);
            e = last ? (*last < ordering ? Execution::BoundOrdered : Execution::BoundOpen) : Execution::Elsewhere;
        }
        commands::barriers_execution(e, first);
    }
    bool unordered = false;
    for (const auto& k : v.keys)
        for (const auto& b : v.bound)
            if (b.stored == calls && b.key.meets(k)) unordered = true;
    if (unordered) commands::barriers_unordered(indirect.has_value());
    for (const auto& k : v.keys) {
        auto it = std::find_if(v.bound.begin(), v.bound.end(), [&](const BoundView& b) { return b.key == k; });
        if (it != v.bound.end()) {
            it->ordering = ordering;
            if (stores) it->stored = calls;
        } else {
            v.bound.push_back(BoundView{k, ordering, stores ? std::optional<uint64_t>(calls) : std::nullopt});
        }
    }
    views = std::move(v);
}

// The unordered access views the bound pipeline's stages name, into `keys`:
// root views by the title's address and the size its setter stored (4 bytes
// when none), the first view of each table entry the program reads as
// unordered access (buffers by the range they view, textures by resource);
// the layer's own slots and the views a program picks from the heap by index
// are not seen. Whether a stage may store.
bool State::view_keys(bool c, std::vector<ViewKey>& keys) const {
    const HostPipeline* p = pipeline::pipeline_host_pipeline(obj(pipeline));
    if (!p) return false;
    const auto& rs = roots_ref(c);
    auto sat = [](uint64_t a, uint64_t b) { return a + b < a ? UINT64_MAX : a + b; };
    bool stores = false;
    for (const auto& stage : p->stages) {
        const pipeline::Translated& t = stage.translated();
        stores |= t.stores || t.stores_images;
        for (const auto& [slot, _] : stage.root_uavs) {
            if (slot >= sites::SLOT_RTAS) continue;
            if (slot < rs.size() && rs[slot].kind == Root::Kind::View)
                keys.push_back(ViewKey{true, rs[slot].a, sat(rs[slot].a, std::max<uint64_t>(rs[slot].b, 4))});
        }
        for (const auto& u : t.used) {
            if (u.root != pipeline::ROOT_TABLE || u.kind != used_kind::UAV) continue;
            auto view = table_view(c, u.slot, u.table_offset_dwords);
            if (!view) continue;
            if (auto range = descriptor::host_buffer_range(*view)) {
                keys.push_back(ViewKey{true, range->first, sat(range->first, std::max<uint64_t>(range->second, 1))});
                continue;
            }
            if (view->kind == descriptor::ViewKind::Unordered) {
                const size_t r = size_t(view->a);
                auto bytes = resource::resource_buffer_bytes(obj(r));
                if (bytes && !view->has_desc()) {
                    const uint64_t base = uint64_t(reinterpret_cast<uintptr_t>(bytes->first));
                    keys.push_back(ViewKey{true, base, sat(base, std::max<uint64_t>(bytes->second, 1))});
                } else {
                    keys.push_back(ViewKey{false, r, 0});
                }
                continue;
            }
            if (view->kind == descriptor::ViewKind::Placed && view->flags != 0) {
                // (the view's description from word 14 on: its words 10 and 11)
                keys.push_back(ViewKey{false, uint64_t(view->words[24]) | uint64_t(view->words[25]) << 32, 0});
            }
        }
    }
    return stores;
}
#endif

}  // namespace vicious::gpu::draw

extern "C" void vicious_gpu_draw_defer_heap_pass(int32_t on) { vicious::gpu::draw::DEFER_PASS = on != 0; }

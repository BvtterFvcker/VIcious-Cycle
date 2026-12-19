// A bind: the pipeline, root signature, heaps, root arguments and tables of
// a draw or dispatch on the host list, and the pass over the buffer views
// shaders pick from the view heap by index (draw.h).
#include "gpu/draw/draw.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <format>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <unordered_map>

#include <windows.h>

#include "bridge/gpurender.h"
#include "bridge/gpurt.h"
#include "gpu/commands/barriers.h"
#include "gpu/mirror/shared.h"
#include "gpu/resource/resource.h"
#include "gpu/resource/views.h"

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

// `VICIOUS_BATCH_REFRESH` (on unless `0`): the heap pass sends its
// refreshes in one batch. Read live; said at the first pass.
bool batch_refresh_on() {
    std::string v = env("VICIOUS_BATCH_REFRESH");
    const auto b = v.find_first_not_of(" \t\r\n"), e = v.find_last_not_of(" \t\r\n");
    v = b == std::string::npos ? std::string() : v.substr(b, e - b + 1);
    const bool on = v != "0";
    static std::once_flag said;
    std::call_once(said, [&] {
        logf(Level::Info, TARGET, "buffer views picked by index: the pass's refreshes go {} (VICIOUS_BATCH_REFRESH)",
             on ? "in one batch" : "one call each");
    });
    return on;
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

// ---- the pass's kept slots

// What the pass over the buffer views shaders pick by index
// (`State::heap_buffers`) keeps of a title slot from pass to pass.
struct Picked {
    // The host copy the slot's view reads and the range `[from, to)` it reads
    // there; none while its memory has no copy.
    struct Copy {
        mirror::ShadowRef shadow;
        uint64_t from = 0, to = 0;
    };
    std::optional<Copy> copy;
    // The title memory whose host copies decide `copy` (`buffer_copy_watched`).
    std::pair<uint64_t, uint64_t> watch{};
    // The view table's entry the slot's record names, if it names one.
    std::optional<uint32_t> entry;
};

// The views of `Picks`' slots that read one host copy: where they begin and
// end in title memory, each with the number of views there. The span they
// cover is from the lowest beginning to the highest end.
struct Span {
    mirror::ShadowRef shadow;
    std::map<uint64_t, uint32_t> from, to;
};

struct PairHash {
    size_t operator()(const std::pair<uint64_t, uint64_t>& p) const {
        return std::hash<uint64_t>()(p.first * 0x9E3779B97F4A7C15ull ^ p.second);
    }
};

// The pass's slots of one host heap, with what names the ones to look at
// again: a release by the entry of the view it ends, a change of host copies
// by the memory it is told for.
struct Picks {
    uint64_t passes = 0;
    // The counts of copy changes (`stage_seq`) and of ended views
    // (`descriptor_ended_count`) the last pass began at.
    uint64_t seq = 0;
    uint64_t ended = 0;
#ifdef VICIOUS_DIAGNOSTICS
    // Where the sweep's next share begins.
    uint32_t cursor = 0;
#endif
    std::unordered_map<uint32_t, Picked> slots;
    // (entry, slot) of the slots whose record names a table entry.
    std::set<std::pair<uint32_t, uint32_t>> by_entry;
    // The slots of each watched range.
    std::unordered_map<std::pair<uint64_t, uint64_t>, std::set<uint32_t>, PairHash> by_watch;
    // Per host copy that slots' views read (by the copy's address): what they
    // read of it (`Span`). Kept as slots are taken and put: a pass refreshes
    // each copy over the span its views cover.
    std::unordered_map<size_t, Span> spans;
    // The slots whose view reads a copy.
    uint32_t views = 0;

    std::optional<Picked> take(uint32_t slot) {
        auto it = slots.find(slot);
        if (it == slots.end()) return std::nullopt;
        Picked was = std::move(it->second);
        slots.erase(it);
        if (was.entry) by_entry.erase({*was.entry, slot});
        if (was.copy) {
            const size_t key = reinterpret_cast<size_t>(was.copy->shadow.get());
            if (auto s = spans.find(key); s != spans.end()) {
                auto drop = [](std::map<uint64_t, uint32_t>& ends, uint64_t at) {
                    if (auto e = ends.find(at); e != ends.end() && --e->second == 0) ends.erase(e);
                };
                drop(s->second.from, was.copy->from);
                drop(s->second.to, was.copy->to);
                if (s->second.from.empty()) spans.erase(s);
                views--;
            }
        }
        if (auto w = by_watch.find(was.watch); w != by_watch.end()) {
            w->second.erase(slot);
            if (w->second.empty()) by_watch.erase(w);
        }
        return was;
    }

    void put(uint32_t slot, Picked picked) {
        if (picked.entry) by_entry.insert({*picked.entry, slot});
        if (picked.copy) {
            const size_t key = reinterpret_cast<size_t>(picked.copy->shadow.get());
            Span& span = spans[key];
            if (!span.shadow) span.shadow = picked.copy->shadow;
            span.from[picked.copy->from]++;
            span.to[picked.copy->to]++;
            views++;
        }
        by_watch[picked.watch].insert(slot);
        slots[slot] = std::move(picked);
    }

#ifdef VICIOUS_DIAGNOSTICS
    // What a look at a slot no event named found changed, as an index of
    // `HEAP_SWEEP_FOUND`: `before` and `now` what was kept of the slot and
    // what is, `alive` whether its record names a view now.
    static std::optional<size_t> unheard(const Picked* before, bool alive, const Picked* now) {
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
};

// `ranges` in order, those that meet joined.
std::vector<std::pair<uint64_t, uint64_t>> joined(std::vector<std::pair<uint64_t, uint64_t>> ranges) {
    std::sort(ranges.begin(), ranges.end());
    std::vector<std::pair<uint64_t, uint64_t>> out;
    out.reserve(ranges.size());
    for (const auto& [start, end] : ranges) {
        if (!out.empty() && start <= out.back().second)
            out.back().second = std::max(out.back().second, end);
        else
            out.emplace_back(start, end);
    }
    return out;
}

// Whether one of the ranges of `joined` meets `[start, end)`.
bool meets(const std::vector<std::pair<uint64_t, uint64_t>>& joined, std::pair<uint64_t, uint64_t> range) {
    // The first that ends past `start`: they are apart, so in order by their
    // ends too.
    auto it = std::partition_point(joined.begin(), joined.end(), [&](const auto& r) { return r.second <= range.first; });
    return it != joined.end() && it->first < range.second;
}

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

bool State::bind(const HostList& list, const HostPipeline& p, bool c) {
    VICIOUS_GPU_ZONE_FINE("draw: bind (pipeline, roots, tables)");
    // The pass that gave a depth plane what shaders wrote to its twin
    // (`HostList::twin_out`) left the list with state of its own.
    if (list_pass_state_left(list)) set_again(list);
    if (c || vicious_gpu_cardzones_times() != 0) {
        // (`VICIOUS_CARD_TIMES=all`: a draw's kind is its pipeline and its
        // targets.)
        const uint64_t key = vicious_gpu_cardzones_draw_key(uint64_t(reinterpret_cast<uintptr_t>(p.pso.get())), c ? 1 : 0,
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
    if (host_pipeline != reinterpret_cast<size_t>(p.pso.get())) {
        l->SetPipelineState(p.pso.get());
        host_pipeline = reinterpret_cast<size_t>(p.pso.get());
        // Hydrogen phase 8.7i: the mirror's indirect light (mirrorlight.cpp).
        mirror_role = 0;
        for (const auto& st : p.stages)
            if (st.shader && st.shader->mirror) mirror_role = st.shader->mirror;
        list_used_pipeline(list, p.name);
        // The title may release the pipeline before it submits the list.
        list_keep_object(list, p.pso.get());
        list_keep_object(list, p.root.get());
    }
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
        STORES = t.stores;
#ifdef VICIOUS_DIAGNOSTICS
        resource::nullviews_begin();
#endif
        // A stage that reads a view descriptor through a table reads its view
        // tables through lists (`t<SLOT_TABLES>`).
        std::vector<std::pair<uint8_t, uint32_t>> made = std::move(scratch.made);
        made.clear();
        std::optional<D3D12_GPU_DESCRIPTOR_HANDLE> list_view;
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
        const bool writes = t.stores;
        // Title memory by address: what the shader finds it by.
        std::optional<Ready> memory;
        if (plan.memory) {
            // A shader that stores only through its views declares no copy of
            // title memory by address written.
            memory = memory_ready(list, c, writes && t.stores_by_address);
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
            for (const auto& u : t.host.user_data) {
                if (u.index >= values.size()) continue;
                if (u.root == RootType::Other && u.other == emit::USER_VIEW_BIAS) {
                    values[u.index] = view_bias(roots_ref(c), upload_blocks, u.slot,
                                                [&](uint64_t a) { return memo.find(a, 1, Asker::ViewBias); });
                    continue;
                }
                if (u.root == RootType::Other) {
                    values[u.index] = host_word(c, u.other, u.slot, u.dword, memory ? &*memory : nullptr);
                    continue;
                }
                auto listed = std::find_if(made.begin(), made.end(), [&](const auto& m) {
                    return m.first == u.slot && u.root == RootType::Table;
                });
                values[u.index] =
                    listed != made.end() ? listed->second : user_value(c, u.slot, uint32_t(u.root), u.dword);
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
                    else
                        VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET, "view heap: a shader picks buffers from one that is not set"));
                    continue;
                }
                if (srv && slot == emit::SLOT_SHIFTS) {
                    // Ours, not the title's: the bytes each raw buffer view of
                    // the bound view heap begins before the title's view.
                    if (auto gpu = view_shifts(list))
                        sent.set(list, c, param, Arg::Srv, *gpu);
                    else
                        VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET, "view heap: a shader reads buffers through one that is not set"));
                    continue;
                }
                const auto& rs = roots_ref(c);
                if (slot >= rs.size() || rs[slot].kind != Root::Kind::View) {
                    const uint8_t s = slot;
                    VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET, "root view: a shader reads one the title did not set slot={}", s));
                    // A root view left unset is undefined: zeros.
                    if (srv && !root_srv_at(sent, list, std::nullopt, param, c)) return false;
                    continue;
                }
                const uint64_t address = rs[slot].a, size = rs[slot].b;
                if (srv) {
#ifdef VICIOUS_DIAGNOSTICS
                    resource::nullviews_clear();
#endif
                    // The shader adds the bytes a raw view begins early by.
                    const auto gpu = root_srv(list, address, size, plan.is_biased(slot));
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
                if (!gpu) continue;
                sent.set(list, c, param, Arg::Cbv, *gpu);
            }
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
    auto find = [](uint64_t a) -> mirror::ShadowRef {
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
    const auto key = std::make_tuple(reinterpret_cast<size_t>(heap), address.value_or(0), uint64_t(0));
    uint32_t heap_slot = 0;
    mirror::ShadowRef shadow;
    if (auto it = root_uav_slots.find(key); it != root_uav_slots.end()) {
        heap_slot = it->second.first;
        if (address) shadow = it->second.second;
    } else {
        if (address) shadow = find(*address);
        auto taken = host->take_dynamic(1);
        if (!taken) return false;
        heap_slot = *taken;
#ifdef VICIOUS_DIAGNOSTICS
        descriptor::drawstat::add(descriptor::drawstat::SLOTS_ROOT_UAVS, 1);
#endif
        dynamic.emplace_back(std::get<0>(key), heap_slot, 1u);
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

// `VICIOUS_FAST_HEAP_TABLES`: what the cache says before a heap table's
// lookup (renderfast): off; ask (with the cache's answer to compare,
// if it has one); or the cache's answer.
struct Fast {
    enum Kind { Off, Ask, Answer } kind = Off;
    std::optional<uint64_t> value;
};

Fast fast_heap_table(const FastCached& cached, uint64_t id, const std::array<size_t, 2>& heaps) {
    uint64_t answer = 0;
    const uint32_t said = vicious_gpu_renderfast_heap_table(cached.id, cached.heaps[0], cached.heaps[1], cached.gpu, id,
                                                            heaps[0], heaps[1], &answer);
    switch (said) {
        case 0: return Fast{};
        case VICIOUS_GPU_FAST_ASK_HIT: return Fast{Fast::Ask, answer};
        case VICIOUS_GPU_FAST_ANSWER: return Fast{Fast::Answer, answer};
        default: return Fast{Fast::Ask, std::nullopt};
    }
}

void fast_heap_table_fill(FastCached& slot, const Fast& fast, uint64_t id, const std::array<size_t, 2>& heaps,
                          uint64_t gpu) {
    if (fast.kind != Fast::Ask) return;
    vicious_gpu_renderfast_heap_table_fill(fast.value ? 1 : 0, fast.value.value_or(0), id, gpu);
    slot = FastCached{id, heaps, gpu};
}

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
    // `VICIOUS_FAST_HEAP_TABLES` (port; off: nothing): the last answer for
    // this list and these heaps, before the heap lookup.
    const uint64_t id = list.id();
    const Fast fast = fast_heap_table(fast_tables[1], id, heaps);
    if (fast.kind == Fast::Answer) return fast.value;
    descriptor::Heap* heap = view_heap(heaps);
    if (!heap) return std::nullopt;
    descriptor::HostHeap* host = heap->host();
    if (!host || !host->shifts_resource()) return std::nullopt;
    const uint64_t gpu = host->shifts_gpu;
    fast_heap_table_fill(fast_tables[1], fast, id, heaps, gpu);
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

// VICIOUS_HEAP_PASS_THREAD (on unless `0`): the pass over the heap's buffer
// views (State::heap_buffers) on a thread of its own, not on the recording
// thread that met it. What it asks of the list (refreshes, held copies) goes
// into the list's deferred work, which runs at the submission; the list
// waits for a pass still running before it is submitted, reset or dropped
// (heap_pass_join). One pass at a time.
bool heap_pass_thread_on() {
    static const bool on = env("VICIOUS_HEAP_PASS_THREAD") != "0";
    return on;
}

void heap_pass(const HostList& list, descriptor::Heap* heap, descriptor::HostHeap* host, uint64_t frame);

// VICIOUS_HEAP_PASS_PRIORITY: the pass thread's priority.
// - demand (unset): normal, raised only while a recording thread has waited
//   for its pass longer than VICIOUS_HEAP_PASS_BOOST_AFTER_US (500 us; 0: at
//   the wait's start), so a pass nobody waits on, or one that ends soon,
//   never takes a core from the title's job and recording threads and costs
//   no priority change; back to normal when the pass ends.
// - normal / 0: normal at all times.
// - above / 1: above normal at all times.
// VICIOUS_HEAP_PASS_BOOST=highest raises a waited-on pass to highest instead
// of above normal.
enum class PassPriority { Demand, Normal, Above };

PassPriority pass_priority() {
    static const PassPriority p = [] {
        const std::string v = env("VICIOUS_HEAP_PASS_PRIORITY");
        PassPriority out = PassPriority::Demand;
        if (v == "0" || v == "normal" || v == "off") out = PassPriority::Normal;
        else if (v == "1" || v == "above" || v == "on" || v == "always") out = PassPriority::Above;
        logf(Level::Info, TARGET, "buffer views picked by index: the pass thread's priority is {} "
             "(VICIOUS_HEAP_PASS_PRIORITY=demand|normal|above)",
             out == PassPriority::Demand ? "normal, raised while a list waits for it"
             : out == PassPriority::Normal ? "normal" : "above normal");
        return out;
    }();
    return p;
}

// How long a recording thread waits for a pass before the pass thread is
// raised (VICIOUS_HEAP_PASS_BOOST_AFTER_US, 0 to 100000; unset: 500). Raising
// at every wait's start changed the thread's priority twice a pass, many
// times a frame.
std::chrono::microseconds pass_boost_after() {
    static const std::chrono::microseconds after = [] {
        const std::string v = env("VICIOUS_HEAP_PASS_BOOST_AFTER_US");
        long long us = 500;
        if (!v.empty()) {
            char* end = nullptr;
            const long long n = std::strtoll(v.c_str(), &end, 10);
            if (end && *end == '\0' && n >= 0 && n <= 100000) us = n;
            else logf(Level::Warn, TARGET, "VICIOUS_HEAP_PASS_BOOST_AFTER_US={} is not 0 to 100000; 500", v);
        }
        if (pass_priority() == PassPriority::Demand)
            logf(Level::Info, TARGET,
                 "buffer views picked by index: the pass thread raised once a recording thread has waited {} us for "
                 "its pass (VICIOUS_HEAP_PASS_BOOST_AFTER_US, 0: at the wait's start)",
                 us);
        return std::chrono::microseconds(us);
    }();
    return after;
}

int pass_boost_level() {
    static const int level = env("VICIOUS_HEAP_PASS_BOOST") == "highest" ? THREAD_PRIORITY_HIGHEST
                                                                         : THREAD_PRIORITY_ABOVE_NORMAL;
    return level;
}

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
        // A recording thread waits for this pass: once it has waited past the
        // boost's delay, the pass thread runs above the title's threads until
        // the pass ends.
        const auto from = std::chrono::steady_clock::now();
        if (pass_priority() == PassPriority::Demand && !boosted_ && handle_) {
            const auto after = pass_boost_after();
            const bool ended = after.count() != 0 && done_.wait_for(g, after, [&] { return !busy_; });
            if (!ended && busy_ && !boosted_ && SetThreadPriority(handle_, pass_boost_level())) {
                boosted_ = true;
                boosts_++;
            }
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
        {
            HANDLE self = nullptr;
            if (DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &self,
                                THREAD_SET_INFORMATION | THREAD_QUERY_INFORMATION, FALSE, 0)) {
                std::lock_guard g(lock_);
                handle_ = self;
            }
            SetThreadPriority(GetCurrentThread(), pass_priority() == PassPriority::Above
                                                      ? THREAD_PRIORITY_ABOVE_NORMAL
                                                      : THREAD_PRIORITY_NORMAL);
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
            const auto ended = std::chrono::steady_clock::now();
            passes++;
            pass_us += uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(ended - began).count());
            uint64_t waits = 0, waited = 0, boosts = 0;
            {
                std::lock_guard g(lock_);
                busy_ = false;
                if (boosted_) {
                    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);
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
                     "buffer views picked by index, the pass on its own thread (VICIOUS_HEAP_PASS_THREAD=1) since "
                     "the last line: {} passes, {:.1f} ms each; lists that waited for one before their submission, "
                     "reset or drop {} ({:.1f} ms in all); lists of phases the frame waits on that left the pass "
                     "to another {}; passes raised while waited on {}",
                     passes, double(pass_us) / 1000.0 / double(std::max<uint64_t>(1, passes)), waits,
                     double(waited) / 1000.0, HEAP_PASSES_LEFT.exchange(0, RELAXED), boosts);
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
};

// Waits for the heap pass of `list` (a C++ host list; null: any) if it runs
// now (host.h).
void heap_pass_join(const void* list) {
    const void* pending = PassThread::PENDING.load(std::memory_order_acquire);
    if (!pending || (list && pending != list)) return;
    PassThread::get().join(list);
}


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
std::optional<uint64_t> State::heap_buffers(const HostList& list) {
    VICIOUS_GPU_ZONE_FINE("draw: heap buffer views pass");
    const uint64_t id = list.id();
    // `VICIOUS_FAST_HEAP_TABLES` (port; off: nothing): the last answer for
    // this list and these heaps, before the heap lookup.
    const Fast fast = fast_heap_table(fast_tables[0], id, heaps);
    if (fast.kind == Fast::Answer) return fast.value;
    descriptor::Heap* heap = view_heap(heaps);
    if (!heap) return std::nullopt;
    descriptor::HostHeap* host = heap->host();
    if (!host || !host->strides_resource()) return std::nullopt;
    const uint64_t gpu = host->strides_gpu;
    fast_heap_table_fill(fast_tables[0], fast, id, heaps, gpu);
    const std::pair<uint64_t, uint64_t> asked{id, gpu};
    if (heap_tables[0] == asked) return gpu;
    heap_tables[0] = asked;
    ID3D12Resource* strides = host->strides_resource();
    // `VICIOUS_FAST_HEAP_TABLES=1` (the strides tables' lifetime fix): every strides
    // table bound in the list is kept until it has run, a second view heap's
    // bound after the once-per-list pass included.
    bool kept_early = false;
    if (vicious_gpu_renderfast_heap_tables_mode() == 2) {
        if (list_first_use(list, reinterpret_cast<size_t>(strides))) list.keep(strides);
        kept_early = true;
    }
    // One key per list, as textures have: no title resource is there.
    constexpr size_t ONCE = SIZE_MAX - 0x5e;
    if (!list_first_use(list, ONCE)) return gpu;
    // The list may outlive the title's heap object, which owns the table.
    if (!kept_early) list.keep(strides);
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
            return gpu;
        }
    }
    if (FRAME.exchange(frame, RELAXED) == frame) return gpu;
    // VICIOUS_HEAP_PASS_THREAD (on unless `0`): on a thread of its own; the
    // list waits for it before it is submitted, reset or dropped.
    if (heap_pass_thread_on()) {
        const HostList copy = list;
        PassThread::get().run(list.host, [copy, heap, host, frame] { heap_pass(copy, heap, host, frame); });
    } else {
        heap_pass(list, heap, host, frame);
    }
    return gpu;
}

// ---- VICIOUS_HEAP_PASS_HELPERS: a burst of views made on helper threads ----
//
// Every thread that records a draw whose shader picks buffers from the heap
// by index waits for the pass. When the title writes thousands of buffer
// views at once (a weapon raised: its model and the arms'), the pass makes
// each in turn. `heap_premake` makes the named slots ahead of the pass's own
// loop on a few threads that stay (a thread that makes views keeps state of
// its own for the run, so they are made once), the pass's thread taking its
// share; the loop then finds them made. It changes nothing the pass decides:
// the same slots are made the same way, before the loop rather than in it.
// VICIOUS_HEAP_PASS_HELPERS=0 turns it off; a number sets the threads
// (unset: half the logical threads, 2 to 6).

// Below this many named slots the pass makes them itself.
constexpr size_t PREMAKE_MIN_SLOTS = 64;
// Slots a thread takes at a time.
constexpr size_t PREMAKE_CHUNK = 8;

struct PremakeJob {
    descriptor::Heap* heap;
    descriptor::HostHeap* host;
    std::vector<uint32_t> slots;
    std::atomic<size_t> next{0};
    std::atomic<size_t> done{0};
    void work();
};

struct PremakePool {
    std::mutex lock;
    std::shared_ptr<PremakeJob> job;
    std::condition_variable posted;
    std::condition_variable finished;
    size_t threads = 0;
};

size_t premake_helpers() {
    static const size_t n = [] {
        size_t out;
        const std::string v = env("VICIOUS_HEAP_PASS_HELPERS");
        if (v == "0" || v == "off" || v == "false" || v == "no") {
            out = 0;
        } else if (!v.empty() && std::all_of(v.begin(), v.end(), [](char c) { return c >= '0' && c <= '9'; })) {
            out = std::min<size_t>(std::stoul(v.substr(0, 4)), 16);
        } else {
            const size_t cpus = std::max(1u, std::thread::hardware_concurrency());
            out = std::clamp<size_t>(cpus / 2, 2, 6);
        }
        logf(Level::Info, TARGET, "heap buffer views pass: helper threads {} (VICIOUS_HEAP_PASS_HELPERS)", out);
        return out;
    }();
    return n;
}

PremakePool& premake_pool() {
    static PremakePool* p = [] {
        auto* pool = new PremakePool;
        pool->threads = premake_helpers();
        return pool;
    }();
    return *p;
}

void PremakeJob::work() {
    struct PhaseGuard {
        uint8_t was;
        ~PhaseGuard() { mirror::vm_back(was); }
    } phase{mirror::vm_enter(mirror::Phase::HeapPass)};
    const size_t total = slots.size();
    for (;;) {
        const size_t start = next.fetch_add(PREMAKE_CHUNK, std::memory_order_acq_rel);
        if (start >= total) return;
        const size_t end = std::min(start + PREMAKE_CHUNK, total);
        for (size_t k = start; k < end; k++) {
            const uint32_t index = slots[k];
            if (const std::optional<uint64_t> handle = heap->handle(index)) host->mirror(index, *handle, true);
        }
        if (done.fetch_add(end - start, std::memory_order_acq_rel) + (end - start) == total) {
            PremakePool& pool = premake_pool();
            std::lock_guard g(pool.lock);
            pool.finished.notify_all();
        }
    }
}

void premake_start() {
    static std::once_flag started;
    std::call_once(started, [] {
        PremakePool& pool = premake_pool();
        for (size_t n = 0; n < pool.threads; n++) {
            std::thread([n] {
                SetThreadDescription(GetCurrentThread(), std::format(L"vicious heap pass helper {}", n).c_str());
                THREAD_POWER_THROTTLING_STATE keep{};
                keep.Version = THREAD_POWER_THROTTLING_CURRENT_VERSION;
                keep.ControlMask = THREAD_POWER_THROTTLING_EXECUTION_SPEED;
                keep.StateMask = 0;
                SetThreadInformation(GetCurrentThread(), ThreadPowerThrottling, &keep, sizeof keep);
                PremakePool& pool = premake_pool();
                for (;;) {
                    std::shared_ptr<PremakeJob> job;
                    {
                        std::unique_lock g(pool.lock);
                        pool.posted.wait(g, [&] {
                            return pool.job && pool.job->next.load(std::memory_order_acquire) < pool.job->slots.size();
                        });
                        job = pool.job;
                    }
                    job->work();
                }
            }).detach();
        }
    });
}

// Makes the buffer views of `slots` of `host` (the host side of `heap`) on
// the helpers and this thread, and returns once all are made.
void heap_premake(descriptor::Heap* heap, descriptor::HostHeap* host, const std::vector<uint32_t>& slots) {
    if (slots.size() < PREMAKE_MIN_SLOTS || premake_helpers() == 0) return;
    premake_start();
    PremakePool& pool = premake_pool();
    auto job = std::make_shared<PremakeJob>();
    job->heap = heap;
    job->host = host;
    job->slots = slots;
    {
        std::lock_guard g(pool.lock);
        pool.job = job;
    }
    pool.posted.notify_all();
    job->work();
    std::unique_lock g(pool.lock);
    while (job->done.load(std::memory_order_acquire) < job->slots.size())
        pool.finished.wait_for(g, std::chrono::milliseconds(2));
    // Taken down under the lock: a helper looking for work sees none.
    pool.job.reset();
}

// The pass of State::heap_buffers itself (on the recording thread, or the
// pass thread with VICIOUS_HEAP_PASS_THREAD).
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
    Picks& picks = KEPT[reinterpret_cast<size_t>(host)];
    // The counts before anything is resolved: what this pass finds shows
    // every change and release up to them, and a later one names its slots
    // at the next pass.
    const uint64_t seq = descriptor::stage_seq();
    const uint64_t ended = descriptor::descriptor_ended_count();
    auto changes = descriptor::stage_changes_in(picks.seq, seq);
    auto entries = descriptor::descriptor_ended_in(picks.ended, ended);
    std::vector<uint32_t> slots = host->buffer_changes();
    uint64_t why[5] = {};
    bool all;
    if (picks.passes >= 1 && changes && entries) {
        const size_t written = slots.size();
        for (uint32_t entry : *entries) {
            for (auto it = picks.by_entry.lower_bound({entry, 0}); it != picks.by_entry.end() && it->first == entry; ++it)
                slots.push_back(it->second);
        }
        const size_t released = slots.size();
        if (!changes->empty()) {
            const auto told = joined(std::move(*changes));
            for (const auto& [watch, at] : picks.by_watch)
                if (meets(told, watch)) slots.insert(slots.end(), at.begin(), at.end());
        }
        why[0] = written;
        why[1] = released - written;
        why[2] = slots.size() - released;
        all = false;
    } else {
        const auto every = host->buffer_slots();
        slots.insert(slots.end(), every.begin(), every.end());
        for (const auto& [slot, _] : picks.slots) slots.push_back(slot);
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
    if (alive && slots.size() >= PREMAKE_MIN_SLOTS) heap_premake(heap, host, slots);
    for (size_t n = 0; n < slots.size(); n++) {
        const uint32_t index = slots[n];
        std::optional<Picked> before = picks.take(index);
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
        if (handle) view = host->mirror(index, *handle, true);
        std::optional<Picked> now;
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
            if (auto watched = buffer_copy_watched(*view)) {
#ifdef VICIOUS_DIAGNOSTICS
                if (watched->found && host->shows(index, watched->found->shadow->buffer.get()) == false)
                    HEAP_VIEWS_ELSEWHERE.fetch_add(1, RELAXED);
#endif
                now = Picked{std::move(watched->found), watched->watch, descriptor::descriptor_entry_at(*handle)};
            }
        }
#ifdef VICIOUS_DIAGNOSTICS
        if (swept && !swept->written) {
            if (auto what = Picks::unheard(before ? &*before : nullptr, view.has_value(), now ? &*now : nullptr)) {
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
        if (now) picks.put(index, std::move(*now));
    }
    // Per host copy, the span its picked views cover (`Picks`' own).
    const uint32_t views = picks.views;
    struct SpanCopy {
        mirror::ShadowRef shadow;
        uint64_t from, to;
    };
    std::vector<SpanCopy> spans;
    spans.reserve(picks.spans.size());
    for (const auto& [_, span] : picks.spans) {
        if (span.from.empty() || span.to.empty()) continue;
        spans.push_back(SpanCopy{span.shadow, span.from.begin()->first, span.to.rbegin()->first});
    }
    kept.unlock();
    uint64_t bytes = 0;
    for (const auto& s : spans) bytes += s.to - s.from;
    // Memory that is not write-watched is copied whole by every refresh. It
    // was once refreshed only every 120 frames: streamed geometry then drew
    // from stale buffers, and the garbage ended runs. The pass costs some
    // 30 ms a frame this way.
    static std::mutex WHOLE_LOCK;
    static std::unordered_map<size_t, uint64_t> WHOLE;
    std::unique_lock whole(WHOLE_LOCK);
    // `VICIOUS_BATCH_REFRESH` (on unless `0`): the refreshes sent in one batch
    // (one lock of the list's deferred work for the pass); off: a call each.
    const bool batch = batch_refresh_on();
    std::vector<vicious_gpu_shadow_refresh_item> refreshes;
    std::vector<const void*> arcs;
    if (batch) {
        refreshes.reserve(spans.size());
        arcs.reserve(spans.size());
    }
    for (const auto& s : spans) {
        if (s.shadow->unwatched()) {
            // By the copy's number: a copy made where one let go was has
            // never been refreshed.
            const size_t key = size_t(s.shadow->id);
            // At most one whole refresh of it a frame.
            constexpr uint64_t EVERY = 1;
            auto it = WHOLE.find(key);
            if (it != WHOLE.end() && frame < it->second + EVERY) continue;
            WHOLE[key] = frame;
        }
        const mirror::Ask ask = ask_sized(mirror::Who::HeapViews, s.to - s.from);
        if (batch) {
            const void* arc = mirror::shadow_arc(s.shadow.get());
            arcs.push_back(arc);
            refreshes.push_back(vicious_gpu_shadow_refresh_item{s.shadow.get(), arc, s.from, s.to - s.from, ask.declared,
                                                                uint32_t(ask.who), 0});
        } else {
            shadow_refresh(list, s.shadow.get(), s.from, s.to - s.from, ask);
        }
    }
    whole.unlock();
    if (!refreshes.empty()) vicious_gpu_shadow_refresh_many(list.host, refreshes.data(), refreshes.size());
    for (const void* arc : arcs) mirror::shadow_arc_drop(arc);
    HEAP_PASS_VIEWS[0].fetch_add(slots.size(), RELAXED);
    HEAP_PASS_VIEWS[1].fetch_add(spans.size(), RELAXED);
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
             "buffer views picked by index: those of the heap made ready slots={} views={} copies={} mb={} ms={}",
             slots.size(), views, spans.size(), bytes >> 20,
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
            if (u.slot >= rs.size() || rs[u.slot].kind != Root::Kind::Table) continue;
            auto view = descriptor::descriptor_view(rs[u.slot].a + uint64_t(u.table_offset_dwords) * 4);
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

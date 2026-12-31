// Draws, dispatches and indirect executions of the title's lists on the host
// (draw.h).
#include "gpu/draw/draw.h"

#include "core/looks.h"

#include <algorithm>
#include <cstring>
#include <format>
#include <map>
#include <mutex>

#include "bridge/gpucommands.h"
#include "bridge/gpupick.h"
#include "bridge/gpurender.h"
#include "bridge/gputitlelist.h"
#include "gpu/commands/primitive.h"
#include "gpu/mirror/shared.h"
#include "gpu/resource/resource.h"
#include "gpu/diag/flicker.h"
#include "gpu/diag/indirectdrops.h"

namespace vicious::gpu::draw {

namespace {

constexpr auto RELAXED = std::memory_order_relaxed;
namespace emit = vicious::shader::emit;
using vicious::shader::resource::RootType;

const Object* obj(size_t p) { return reinterpret_cast<const Object*>(p); }

// Whether vertices `first..first + count` of `stride` bytes each fit `size`
// bytes, the sum and the product taken without wrapping.
bool vertices_fit(uint32_t first, uint32_t count, uint64_t stride, uint64_t size) {
    const uint64_t last = uint64_t(first) + count;
    if (stride != 0 && last > UINT64_MAX / stride) return false;
    return last * stride <= size;
}

// indirect: what the host runs in one dimension, and the bytes of a record
// of one part of a dispatch with more groups.
constexpr uint32_t PART = 65535;
constexpr uint64_t PART_BYTES = 12;

// The C form of a host list the C++ modules' exports take.
vicious_gpu_host_list c_list(const HostList& list) {
    vicious_gpu_host_list h{};
    h.host = list.host;
    h.list = list.list;
    h.list7 = list.list7;
    h.queries = list.queries;
    h.marks = list.marks;
    return h;
}

#ifdef VICIOUS_DIAGNOSTICS
// After a recorded execution: what passrec copies of what it wrote.
void passrec_after(const HostList& list, void* token) {
    if (!token) return;
    const vicious_gpu_host_list h = c_list(list);
    vicious_gpu_passrec_after(&h, token);
}
#endif

// The thread groups that hold `threads` threads in each dimension of a
// compute pipeline's program: each count divided by the console program's
// group size, rounded up. The host starts every lane of the last group.
std::array<uint32_t, 3> groups_of(const HostPipeline& p, std::array<uint32_t, 3> threads) {
    if (p.stages.empty()) return threads;
    const auto& group = p.stages.front().translated().threads;
    if (!group || (*group)[0] == 0 || (*group)[1] == 0 || (*group)[2] == 0) {
        const std::string name = p.name;
        VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET,
                               "dispatch: counted in threads, of a program without a thread-group size; the counts are "
                               "dispatched as groups pipeline={}",
                               name));
        return threads;
    }
    std::array<uint32_t, 3> out{};
    for (int d = 0; d < 3; d++) out[d] = threads[d] / (*group)[d] + (threads[d] % (*group)[d] != 0 ? 1 : 0);
    return out;
}

// Baskets for far-map twins that wait: spell that comes may need none (depthhands.cpp). Behind it none waits past.
struct Settle {
    const void* list;
    // Spell stands in trail: what it lays anew needs no basket. Else baskets wait on as they were.
    bool ran = false;
    Settle(const State& state, const HostList& of, const HostPipeline& p, const std::array<uint32_t, 3>& groups)
        : list(vicious_gpu_hostlist_twins_held(of.host) ? of.host : nullptr) {
        if (list && !p.stages.empty() && p.stages.front().shader) state.depth_hands(of, p.stages.front().shader->hash, groups);
    }
    ~Settle() {
        if (list) vicious_gpu_hostlist_twin_held(list, nullptr, ran ? 1 : 0);
    }
    Settle(const Settle&) = delete;
    Settle& operator=(const Settle&) = delete;
};

// What a dispatch asks of a compute pipeline's program, kept with the pipeline (HostPipeline::facts).
struct Facts {
    static constexpr uint32_t KNOWN = 1u << 31, BASE = 1u << 30;
    uint32_t bits;

    // Where the program takes the number of its first thread group
    // (USER_GROUP_BASE): the root parameter of its user data and the dword
    // in it.
    std::optional<std::pair<uint32_t, uint32_t>> group_base() const {
        if ((bits & BASE) == 0) return std::nullopt;
        return std::make_pair(bits & 0x3FF, bits >> 10 & 0x3FF);
    }
    // Its place among the programs whose records may ask for more groups
    // than the host runs in one dimension (vicious_gpu_indirect_place).
    uint32_t place() const { return bits >> 20 & 0xFF; }
};

Facts facts(const HostPipeline& p) {
    uint32_t bits = p.facts.load(RELAXED);
    if (bits != 0) return {bits};
    bits = Facts::KNOWN;
    if (p.compute && !p.stages.empty()) {
        const auto& stage = p.stages.front();
        if (stage.user_data) {
            for (const auto& u : stage.translated().host.user_data) {
                if (u.root != RootType::Other || u.other != emit::USER_GROUP_BASE) continue;
                if (stage.user_data->first < 0x400 && u.index < 0x400)
                    bits |= Facts::BASE | stage.user_data->first | uint32_t(u.index) << 10;
                break;
            }
        }
        const std::string& hash = stage.shader->hash;
        bits |= vicious_gpu_indirect_place(hash.data(), hash.size()) << 20;
    }
    // (Every thread works out the same.)
    p.facts.store(bits, RELAXED);
    return {bits};
}

// The host command signature for one argument of `kind` with records
// `stride` bytes apart (no root arguments, so no root signature), made once,
// from the signatures every thread shares.
Com<ID3D12CommandSignature> host_signature_made(uint32_t kind, uint32_t stride) {
    static std::mutex lock;
    static std::vector<std::pair<std::pair<uint32_t, uint32_t>, Com<ID3D12CommandSignature>>> made;
    std::lock_guard g(lock);
    for (const auto& [k, s] : made)
        if (k == std::make_pair(kind, stride)) return s;
    ID3D12Device* device = resource::host_device();
    if (!device) return {};
    D3D12_INDIRECT_ARGUMENT_DESC argument{};
    argument.Type = D3D12_INDIRECT_ARGUMENT_TYPE(kind);
    D3D12_COMMAND_SIGNATURE_DESC desc{};
    desc.ByteStride = stride;
    desc.NumArgumentDescs = 1;
    desc.pArgumentDescs = &argument;
    ID3D12CommandSignature* raw = nullptr;
    const HRESULT hr = device->CreateCommandSignature(&desc, nullptr, IID_PPV_ARGS(&raw));
    if (FAILED(hr) || !raw) {
        VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET, "host command signature: refused error={:#010x} kind={} stride={}",
                               uint32_t(hr), kind, stride));
        return {};
    }
    Com<ID3D12CommandSignature> signature(raw);
#ifdef VICIOUS_DIAGNOSTICS
    vicious_gpu_passes_signature(raw, kind);
#endif
    made.emplace_back(std::make_pair(kind, stride), signature);
    return signature;
}

// Each thread keeps the ones it asked for, for good: the lock is taken at a
// thread's first ask of a kind only. Null if the host refused it.
ID3D12CommandSignature* host_signature(uint32_t kind, uint32_t stride) {
    struct Mine {
        uint32_t kind, stride;
        Com<ID3D12CommandSignature> signature;
    };
    thread_local std::vector<Mine> mine;
    for (const Mine& m : mine)
        if (m.kind == kind && m.stride == stride) return m.signature.get();
    Com<ID3D12CommandSignature> s = host_signature_made(kind, stride);
    if (!s) return nullptr;
    return mine.emplace_back(Mine{kind, stride, std::move(s)}).signature.get();
}

#ifdef VICIOUS_DIAGNOSTICS
// Indirect dispatches of programs with a group base executed as made, by
// their bound (indirect: 0 CPU's caps, 1 writer's groups, 2 screen's
// tiles, 3 unread), and those split, by program.
std::atomic<uint64_t> BASED[4];
std::mutex SPLIT_LOCK;
std::map<std::string, uint64_t> SPLIT_BY;

// An indirect dispatch of a program with a group base, executed as made by
// its count's bound (`exempt`), or split (`split`, its pipeline).
void note_based(std::optional<int32_t> exempt, const HostPipeline* split) {
    if (exempt && *exempt >= 0 && *exempt < 4) BASED[*exempt].fetch_add(1, RELAXED);
    if (split) {
        const std::string hash = split->stages.empty() ? std::string("?") : split->stages.front().shader->hash;
        std::lock_guard g(SPLIT_LOCK);
        SPLIT_BY[hash]++;
    }
}
#endif

// The water reflections' temporal resolve (CS_TemporalResolve2_Water) takes the
// water tiling's two dispatch records, four groups a tile at full resolution
// and one a tile at half. The title dispatches it from the half-resolution
// record at either resolution, so at global illumination ultra (which traces
// the water at the frame's size) it ran too few groups and the water had no
// reflection. Its full-resolution record lies 64 bytes before. Taken there
// when the traced reflection it reads (table entry 104 of slot 1) is as wide
// as the target it writes (entry 128): its own test of full resolution. (The
// translator's part is the code rule of the same program, by_hash_tables.cpp.)

// How far back the water resolve's dispatch record lies (64 bytes or 0) for
// pipeline `p` of `state`.
uint64_t water_resolve_back(const HostPipeline& p, const State& state) {
    constexpr std::string_view RESOLVE = "9a33a94e28209a2f";
    if (p.stages.empty() || !p.stages.front().shader) return 0;
    const std::string& hash = p.stages.front().shader->hash;
    if (hash.size() != RESOLVE.size() ||
        !std::equal(hash.begin(), hash.end(), RESOLVE.begin(), [](char a, char b) {
            return (a >= 'A' && a <= 'Z' ? char(a - 'A' + 'a') : a) == b;
        }))
        return 0;
    const pipeline::Translated& t = p.stages.front().translated();
    const auto width = [&](uint32_t offset) -> std::optional<uint64_t> {
        for (const auto& u : t.used) {
            if (u.root != pipeline::ROOT_TABLE || u.slot != 1 || u.table_offset_dwords != offset) continue;
            const auto view = state.table_view(true, u.slot, offset);
            if (!view || (view->kind != descriptor::ViewKind::Shader && view->kind != descriptor::ViewKind::Unordered))
                return std::nullopt;
            const void* r = reinterpret_cast<const void*>(uintptr_t(view->a));
            if (!resource::resource_is_resource(r)) return std::nullopt;
            const resource::ResourceDesc& d = resource::resource_of(r).desc;
            constexpr uint32_t BUFFER = 1;
            if (d.dimension == BUFFER) return std::nullopt;
            return d.width;
        }
        return std::nullopt;
    };
    const auto traced = width(104);
    const auto written = width(128);
    if (!traced || !written || *traced != *written) return 0;
    static std::atomic<bool> said{false};
    if (!said.exchange(true, RELAXED))
        logf(Level::Info, TARGET,
             "water reflections: the temporal resolve at full resolution dispatched from its full-resolution record");
    return 64;
}

}  // namespace

#ifdef VICIOUS_DIAGNOSTICS
// The split lines: indirect dispatches of programs with a group base,
// executed as made or in parts, and the check of those executed as made, per
// frame.
void split_report(double frames) {
    double b[4];
    for (int i = 0; i < 4; i++) b[i] = double(BASED[i].exchange(0, RELAXED)) / frames;
    std::vector<std::pair<std::string, uint64_t>> by;
    {
        std::lock_guard g(SPLIT_LOCK);
        by.assign(SPLIT_BY.begin(), SPLIT_BY.end());
        SPLIT_BY.clear();
    }
    std::sort(by.begin(), by.end(), [](const auto& x, const auto& y) { return x.second != y.second ? x.second > y.second : x.first < y.first; });
    uint64_t total = 0;
    for (const auto& [_, n] : by) total += n;
    const double split = double(total) / frames;
    std::string most;
    for (size_t i = 0; i < by.size() && i < 16; i++)
        most += std::format("{}{} {:.1f}", i ? ", " : "", by[i].first, double(by[i].second) / frames);
    logf(Level::Debug, TARGET,
         "  indirect dispatches of programs that take their first group's number, per frame: {:.1f} executed as the "
         "title made them ({:.1f} bounded by the CPU's caps, {:.1f} by their writer's groups, {:.1f} by the screen's "
         "tiles, {:.1f} with no bound read and nothing read that passes the limit); {:.1f} executed in two parts "
         "through our clamp pass ({} programs), by program, most first: {}",
         b[0] + b[1] + b[2] + b[3], b[0], b[1], b[2], b[3], split, by.size(), most);
    const uint64_t over = vicious_gpu_indirect_exempt_asked[0].exchange(0, RELAXED);
    const uint64_t largest = vicious_gpu_indirect_exempt_asked[1].exchange(0, RELAXED);
    const uint64_t tag = vicious_gpu_indirect_exempt_asked[2].exchange(0, RELAXED);
    logf(Level::Debug, TARGET,
         "  indirect records executed as made that asked more than 65,535 groups in a dimension (must be 0; a "
         "program that does belongs in indirect.cpp OVER): {:.1f} per frame; the most groups in x one asked: {}; a "
         "program one of them was of: {}",
         double(over) / frames, largest, over == 0 ? std::string("none") : std::format("{:08x}", tag));
}
#endif

// Runs a dispatch on the host. `threads`: x, y and z count threads
// (`DispatchX` with the hardware's USE_THREAD_DIMENSIONS), else thread
// groups.
void State::dispatch(const HostList& list, uint32_t x, uint32_t y, uint32_t z, bool threads) {
    // The console's structure builder never runs (bvh): reached only
    // with its calls not hooked.
    if (pipeline::pipeline_is_builder(obj(pipeline))) {
        count_dropped();
        VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET,
                               "ray-tracing structure builder: a stage of the console's is dispatched (its calls are "
                               "not hooked), not run"));
#ifdef VICIOUS_DIAGNOSTICS
        pipeline::pipeline_note_why_of(obj(pipeline),
                                       "a stage of the console's ray-tracing structure builder, which never runs");
#endif
        return;
    }
    const HostPipeline* p = pipeline::pipeline_host_pipeline(obj(pipeline));
    if (!p) {
        const size_t at = pipeline;
        VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET, "dispatch: dropped, no host pipeline pipeline={:#x}", at));
        count_dropped();
        vicious_gpu_indirect_left_out();
#ifdef VICIOUS_DIAGNOSTICS
        pipeline::pipeline_note_drop(obj(pipeline));
        list_dropped_roots({x, y, z});
#endif
        return;
    }
    if (!p->compute) {
        VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET, "dispatch: dropped, with a graphics pipeline"));
        return;
    }
    // (The pass over the sun's shadow mask takes the list's compute state: the
    // program that reads the mask is bound again behind it, softshadow.cpp.)
    const std::array<uint32_t, 3> asked{x, y, z};
    const std::array<uint32_t, 3> groups = threads ? groups_of(*p, asked) : asked;
    Settle settle(*this, list, *p, groups);
    if (!bind(list, *p, true) ||
        (mirror_role == pipeline::SHADOW_READ && soften_shadows(list) && !bind(list, *p, true))) {
        count_dropped();
        vicious_gpu_indirect_left_out();
        return;
    }
#ifdef VICIOUS_DIAGNOSTICS
    diag::flicker_draw(list.id(), p, p->name);
#endif
    mirror::placeline_drawn();
    x = groups[0];
    y = groups[1];
    z = groups[2];
#ifdef VICIOUS_DIAGNOSTICS
    if (threads) {
        auto all = [](const std::array<uint32_t, 3>& n) { return uint64_t(n[0]) * n[1] * n[2]; };
        vicious_gpu_list_note_dispatch_x(all(asked), all(groups));
    }
    list.note_op([&] { return op_text(std::format("dispatch {}x{}x{}", x, y, z), true); });
    draw_bytes(list, std::nullopt);
    void* recorded = record_before(list, true, [&] { return std::format("dispatch {}x{}x{}", x, y, z); });
#else
    list_note_program(list, [&] { return program_text("dispatch"); });
#endif
    const auto base = facts(*p).group_base();
    if (std::max({base ? 0 : x, y, z}) > PART)
        VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET, "dispatch: {}x{}x{} groups, past what the host runs in one dimension", x, y, z));
    if (base && x > PART) {
        // More than the host runs in one dimension: in parts.
        const auto [param, dword] = *base;
        for (uint32_t at = 0; at < x; at += PART) {
            list.list->SetComputeRoot32BitConstant(param, at, dword);
            list.list->Dispatch(std::min(x - at, PART), y, z);
        }
        list.list->SetComputeRoot32BitConstant(param, 0, dword);
        sent.forget(true, param);
    } else {
        list.list->Dispatch(x, y, z);
    }
    // Hydrogen phase 8.7i: the room's light for the mirror (mirrorlight.cpp).
    if (mirror_role == pipeline::MIRROR_RADIANCE) radiance_after_dispatch(list, *p);
    settle.ran = true;
    if (mirror_role == pipeline::RAYS_JOINED) ray_guides(list);
    if (mirror_role == pipeline::WATER_LIT || mirror_role == pipeline::GLASS_LIT) ray_guides_before(list, mirror_role == pipeline::WATER_LIT);
    if (mirror_role == pipeline::FOG_MADE || mirror_role == pipeline::FOG_TILES_MADE)
        even_fog(list, mirror_role == pipeline::FOG_TILES_MADE);
    if (mirror_role == pipeline::WATER_LIT) calm_water(list);
    // The wait after its program, if it has one.
    if (!p->stages.empty() && p->stages.front().shader)
        commands::barriers_after_dispatch(list, p->stages.front().shader->hash);
#ifdef VICIOUS_DIAGNOSTICS
    passrec_after(list, recorded);
    note_views(list, true, std::nullopt);
#endif
    count_dispatched();
}

void State::dispatch_mesh(const HostList& list, uint32_t x, uint32_t y, uint32_t z) {
    if (masked_out()) return;
#ifdef VICIOUS_DIAGNOSTICS
    trace("mesh", x, 0);
#endif
    bool ran = prepare_for(list, false, true);
    if (ran) {
        // The newer interface the host list keeps (asked for where it has none).
        ID3D12GraphicsCommandList6* const kept = list.list7;
        ID3D12GraphicsCommandList6* l6 = kept;
        if (l6 || (SUCCEEDED(list.list->QueryInterface(IID_PPV_ARGS(&l6))) && l6)) {
#ifdef VICIOUS_DIAGNOSTICS
            list.note_op([&] { return op_text(std::format("mesh {} {} {}", x, y, z), false); });
            draw_bytes(list, std::nullopt);
            auto cells = cells_before(list);
            void* recorded = record_before(list, false, [&] { return std::format("mesh {} {} {}", x, y, z); });
#else
            list_note_program(list, [&] { return program_text("mesh"); });
#endif
#ifdef VICIOUS_DIAGNOSTICS
            const auto pick = pick_begin(list);
#endif
            l6->DispatchMesh(x, y, z);
            if (!kept) l6->Release();
#ifdef VICIOUS_DIAGNOSTICS
            pick_end(list, pick, std::format("mesh {} {} {}", x, y, z));
            passrec_after(list, recorded);
            cells_after(list, std::move(cells));
            note_views(list, false, std::nullopt);
#endif
            count_drawn();
        } else {
            ran = false;
        }
    }
    queried(list, ran);
    if (!ran) {
        count_dropped();
#ifdef VICIOUS_DIAGNOSTICS
        dropped(pipeline);
#endif
    }
}

#ifdef VICIOUS_DIAGNOSTICS
std::optional<uint32_t> State::pick_begin(const HostList& list) const {
    if (vicious_gpu_pick_counting() == 0) return std::nullopt;
    D3D12_RECT one{0, 0, 1, 1};
    if (!viewports.empty()) {
        const D3D12_VIEWPORT& v = viewports.front();
        const LONG x = LONG(v.TopLeftX + v.Width * 0.5f), y = LONG(v.TopLeftY + v.Height * 0.5f);
        one = D3D12_RECT{x, y, x + 1, y + 1};
    }
    const std::vector<D3D12_RECT> cut(std::max<size_t>(scissors.size(), 1), one);
    draw::scissors(list, cut.data(), cut.size());
    sent_known &= uint8_t(~SENT_SCISSORS);
    const int32_t i = vicious_gpu_pick_begin(list.list);
    if (i < 0) {
        pick_end(list, std::nullopt, {});
        return std::nullopt;
    }
    return uint32_t(i);
}

void State::pick_end(const HostList& list, std::optional<uint32_t> pick, std::string kind) const {
    if (vicious_gpu_pick_counting() == 0 && !pick) return;
    if (pick) {
        const std::string what = op_text(std::move(kind), false);
        vicious_gpu_pick_end(list.list, int32_t(*pick), what.data(), what.size());
    }
    // The title's scissors back (a whole one where it set none).
    if (!scissors.empty()) {
        draw::scissors(list, scissors.data(), scissors.size());
    } else {
        const std::vector<D3D12_RECT> whole(1, D3D12_RECT{0, 0, 16384, 16384});
        draw::scissors(list, whole.data(), whole.size());
    }
}
#endif

void State::draw(const HostList& list, uint32_t vertices, uint32_t instances, uint32_t first, uint32_t first_instance) {
    if (masked_out()) return;
#ifdef VICIOUS_DIAGNOSTICS
    trace("draw", vertices, first);
#endif
    const bool ready = prepare(list, false);
    // A pipeline with the rectangle geometry stage draws the title's vertices
    // as they are; one whose vertex replacement makes each rectangle from six
    // vertices draws six for each three, from the matching first vertex; any
    // other gets its rectangles expanded.
    const bool six = topology == RECTANGLES && six_rects();
    const bool rects = topology == RECTANGLES && !completes_rects() && !six;
    const bool ran = ready && (!rects || rectangles(list, vertices, first));
    // (the expansion set vertex buffers of its own on the host list)
    if (rects) vertex_lost();
    if (ran) {
        // Rectangles were expanded into their own vertex buffers.
        uint32_t count = vertices, from = first;
        if (rects) {
            count = vertices / 3 * 6;
            from = 0;
            // (Such a pipeline would make its corners from the vertex number
            // alone, and six numbers from 0 are not its rectangle.)
            const HostPipeline* p = pipeline::pipeline_host_pipeline(obj(pipeline));
            if (p && std::none_of(p->inputs.begin(), p->inputs.end(), [](const auto& e) { return !e.per_instance; })) {
                static core::Look BARE;
                BARE.seen(TARGET, "a rectangle whose pipeline reads nothing for each point",
                          [&] { return std::format(" vertices={} first={}", vertices, first); });
            }
        } else if (six) {
            count = vertices / 3 * 6;
            from = first / 3 * 6;
        }
#ifdef VICIOUS_DIAGNOSTICS
        list.note_op([&] { return op_text(std::format("draw {}x{}", count, instances), false); });
        draw_bytes(list, std::nullopt);
        auto cells = cells_before(list);
        void* recorded = record_before(list, false, [&] {
            return std::format("draw {}x{} from {} instance {}", count, instances, from, first_instance);
        });
        const auto pick = pick_begin(list);
#else
        list_note_program(list, [&] { return program_text("draw"); });
#endif
        list.list->DrawInstanced(count, instances, from, first_instance);
#ifdef VICIOUS_DIAGNOSTICS
        pick_end(list, pick, std::format("draw {}x{}", count, instances));
#endif
        // `VICIOUS_CARD_TIMES=all`: a full-screen triangle counted.
        if (count == 3 && instances == 1 && vicious_gpu_cardzones_all_kinds() != 0)
            vicious_gpu_cardzones_triangle(vicious_gpu_hostlist_zones(list.host), count, instances);
        // Hydrogen phase 8.7i: the mirror's indirect light (mirrorlight.cpp).
        if (mirror_role == pipeline::MIRROR_GBUFFER || mirror_role == pipeline::MIRROR_LIGHT) mirror_after_draw(list);
#ifdef VICIOUS_DIAGNOSTICS
        passrec_after(list, recorded);
        cells_after(list, std::move(cells));
        note_views(list, false, std::nullopt);
#endif
        count_drawn();
    }
    queried(list, ran);
    if (!ran) {
        count_dropped();
#ifdef VICIOUS_DIAGNOSTICS
        dropped(pipeline);
#endif
    }
}

// A title draw on `list`, recorded on the host if `ran`: the title's
// occlusion queries open there note it (query), with the host
// pipeline's depth, stencil and blend state and the targets it drew into
// (diagnostics).
void State::queried(const HostList& list, bool ran) const {
#ifndef VICIOUS_DIAGNOSTICS
    if (commands::query_open(list)) commands::query_drawn(list, ran, {});
#else
    commands::query_drawn(list, ran, [&]() -> std::string {
        const HostPipeline* p = pipeline::pipeline_host_pipeline(obj(pipeline));
        if (!p || !ran) return "not drawn";
        return std::format("{}; {} colour targets, depth target {}", p->state.empty() ? std::string("no state") : p->state,
                           targets.size(), depth != 0);
    });
#endif
}

// Whether the bound pipeline completes rectangles itself, in the geometry
// stage rectangle pipelines get (`HostPipeline::rects`).
bool State::completes_rects() const {
    const HostPipeline* p = pipeline::pipeline_host_pipeline(obj(pipeline));
    return p && p->rects;
}

// Whether the bound pipeline's vertex replacement makes each rectangle from
// six vertices (`HostPipeline::rects_six`).
bool State::six_rects() const {
    const HostPipeline* p = pipeline::pipeline_host_pipeline(obj(pipeline));
    return p && p->rects_six;
}

// Binds vertex buffers holding the rectangles of vertices `first..first +
// count` as triangles, made when the list is submitted.
bool State::rectangles(const HostList& list, uint32_t count, uint32_t first) {
    const HostPipeline* p = pipeline::pipeline_host_pipeline(obj(pipeline));
    if (!p) return false;
    const uint64_t rects = count / 3;
    for (uint32_t slot = 0; slot < 32; slot++) {
        std::vector<commands::PrimitiveElement> elements;
        for (const auto& e : p->inputs)
            if (e.slot == slot && !e.per_instance) elements.push_back(commands::PrimitiveElement{e.offset, e.format});
        if (elements.empty()) continue;
        const VertexView v = vertex[slot];
        const uint64_t stride = v.stride;
        const uint64_t from_title = v.address + uint64_t(first) * stride;
        const uint64_t n_bytes = rects * 3 * stride;
        const bool fits = vertices_fit(first, count, stride, uint64_t(v.size));
        // The scratch's view gives its size in 32 bits: a larger one would be
        // cut short there, and is refused.
        const bool scratch_fits = rects * 6 * stride <= uint64_t(UINT32_MAX);
        if (v.address == 0 || stride == 0 || !fits || !scratch_fits ||
            !mirror::shadow_find(from_title, n_bytes)) {
            const uint32_t s = slot;
            VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET, "rectangles: vertices outside their buffer, not drawn slot={}", s));
            return false;
        }
        // Vertices in memory the GPU owns: title memory there holds nothing
        // (said once, counted).
        if (vicious_gpu_regions_touches_owned(size_t(from_title), size_t(n_bytes)) != 0) {
            vicious_gpu_regions_refused(VICIOUS_DRAW_REFUSED_RECTS, size_t(from_title), size_t(n_bytes));
            return false;
        }
        auto scratch_at = list_scratch(list, rects * 6 * stride);
        if (!scratch_at) return false;
        const uint64_t gpu = scratch_at->first;
        uint8_t* to = scratch_at->second;
        // A piece's address is not memory: its system copy is read
        // (pieces).
        const uint64_t from = mirror::pieces_readable(from_title, mirror::PieceReader::Rects);
        // No live piece behind a piece's address: nothing to read.
        if (mirror::pieces_holds(from)) {
            const uint32_t s = slot;
            VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET,
                                   "rectangles: vertices at a piece's address with no piece, not drawn slot={}", s));
            return false;
        }
        // A piece's system copy lies in the streaming allocator's arena,
        // whose blocks' pages are decommitted at their release (pager),
        // which nothing orders with the submission that reads them.
        const bool system_copy = from != from_title;
        const size_t n = size_t(rects), st = size_t(stride);
        list_defer_host_read(list, reinterpret_cast<const uint8_t*>(from), n * 3 * st,
                             [from, to, n, st, system_copy, elements = std::move(elements)] {
                                 // The vertices are read in place, at submission: no change
                                 // of mapping under the read (watch).
                                 const uint64_t reading = vicious_gpu_watch_reading_begin(size_t(from), n * 3 * st);
                                 if (system_copy) {
                                     // A piece's system copy may be gone by now: copied with a
                                     // read that fails instead of faulting. Gone, the vertices
                                     // are zeros: triangles of no area, nothing drawn.
                                     std::vector<uint8_t> src(n * 3 * st);
                                     if (mirror::safecopy_copy_known(reinterpret_cast<const uint8_t*>(from), src.data(),
                                                                     src.size())) {
                                         commands::primitive_expand_rects(src.data(), src.size(), to, n * 6 * st, st,
                                                                          elements.data(), elements.size());
                                     } else {
                                         std::memset(to, 0, n * 6 * st);
                                         mirror::pieces_rects_gone();
                                     }
                                 } else {
                                     // The vertices lie in a title buffer (checked when
                                     // recorded).
                                     commands::primitive_expand_rects(reinterpret_cast<const uint8_t*>(from), n * 3 * st,
                                                                      to, n * 6 * st, st, elements.data(),
                                                                      elements.size());
                                 }
                                 vicious_gpu_watch_reading_end(reading);
                             });
        const D3D12_VERTEX_BUFFER_VIEW view{gpu, UINT(rects * 6 * stride), v.stride};
        list.list->IASetVertexBuffers(slot, 1, &view);
    }
    return true;
}

void State::draw_indexed(const HostList& list, uint32_t indices, uint32_t instances, uint32_t first, int32_t base,
                         uint32_t first_instance) {
    if (masked_out()) return;
#ifdef VICIOUS_DIAGNOSTICS
    trace("indexed", indices, first);
#endif
    // Indexed rectangles are drawn by the rectangle geometry stage alone
    // (nothing expands them on the CPU).
    const bool lost = topology == RECTANGLES && !completes_rects();
    if (lost) VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET, "rectangles: indexed ones not drawn"));
    const bool ran = !lost && prepare(list, true);
    if (ran) {
#ifdef VICIOUS_DIAGNOSTICS
        list.note_op([&] { return op_text(std::format("indexed {}x{}", indices, instances), false); });
        draw_bytes(list, std::nullopt);
        auto cells = cells_before(list);
        void* recorded = record_before(list, false, [&] {
            return std::format("indexed {}x{} from {} base {} instance {}", indices, instances, first, base,
                               first_instance);
        });
        const auto pick = pick_begin(list);
#else
        list_note_program(list, [&] { return program_text("indexed"); });
#endif
        list.list->DrawIndexedInstanced(indices, instances, first, base, first_instance);
#ifdef VICIOUS_DIAGNOSTICS
        pick_end(list, pick, std::format("indexed {}x{}", indices, instances));
#endif
        // Hydrogen phase 8.7i: the mirror's indirect light (mirrorlight.cpp).
        if (mirror_role == pipeline::MIRROR_GBUFFER || mirror_role == pipeline::MIRROR_LIGHT) mirror_after_draw(list);
#ifdef VICIOUS_DIAGNOSTICS
        passrec_after(list, recorded);
        cells_after(list, std::move(cells));
        note_views(list, false, std::nullopt);
#endif
        count_drawn();
    }
    queried(list, ran);
    if (!ran) {
        count_dropped();
#ifdef VICIOUS_DIAGNOSTICS
        dropped(pipeline);
#endif
    }
}

// Indirect execution of a one-argument signature of `kind` (PC numbering: 0
// draw, 1 indexed draw, 2 dispatch, 10 mesh dispatch) with records `stride`
// bytes apart at title address `arguments`, and the record count at
// `counter` if the title gives one (0: none): the GPU reads them from the
// buffer's host copy, where earlier dispatches may have written them. False
// if it cannot run on the host.
bool State::execute_indirect(const HostList& list, uint32_t kind, uint32_t stride, uint32_t max, uint64_t arguments,
                             uint64_t counter_at) {
    if (pipeline::pipeline_is_builder(obj(pipeline))) {
#ifdef VICIOUS_DIAGNOSTICS
        diag::indirect_left_out(kind, std::format("pipeline {:#x}", pipeline), "it builds ray tracing structures");
#endif
        return false;
    }
    constexpr uint32_t DRAW = 0, INDEXED = 1, DISPATCH = 2, MESH = 10;
    // (done: nothing of it exists)
    if (kind != DISPATCH && masked_out()) return true;
    auto why = [&](const std::string& what) {
        // (Throw that no gallop: tallies it should scratch for next ones stay old bones.)
        if (kind == DISPATCH) vicious_gpu_indirect_left_out();
#ifdef VICIOUS_DIAGNOSTICS
        pipeline::pipeline_note_why_of(nullptr, std::format("indirect kind {}: {}", kind, what));
        const HostPipeline* const of = pipeline::pipeline_host_pipeline(obj(pipeline));
        diag::indirect_left_out(kind, of ? of->name : "no pipeline", what);
#else
        (void)what;
#endif
    };
    const HostPipeline* p = pipeline::pipeline_host_pipeline(obj(pipeline));
    if (!p) {
#ifdef VICIOUS_DIAGNOSTICS
        pipeline::pipeline_note_drop(obj(pipeline));
        diag::indirect_left_out(kind, std::format("pipeline {:#x}", pipeline), pipeline::pipeline_missing(obj(pipeline)));
#endif
        if (kind == DISPATCH) vicious_gpu_indirect_left_out();
        return false;
    }
    // Indirect rectangles are completed by the pipeline's geometry stage: the
    // arguments stay the title's, three vertices a rectangle. They cannot be
    // expanded on the CPU, which does not know their count.
    // shortcut: in a pipeline without that stage, a rectangle with no
    // per-vertex inputs is drawn as its first triangle (three vertices, half
    // of it), and one with vertex buffers is not drawn. A pipeline whose
    // vertex replacement makes each rectangle from six vertices gets its draw
    // records copied with six vertices for each three (indirect).
    const bool six = p->rects_six && kind == DRAW && topology == RECTANGLES;
    const bool per_vertex = std::any_of(p->inputs.begin(), p->inputs.end(), [](const auto& e) { return !e.per_instance; });
    const bool made_rects = !p->rects && !p->rects_six && kind == DRAW && topology == RECTANGLES && !per_vertex;
    if (made_rects)
        VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET, "rectangles: indirect ones without vertex inputs drawn as their first triangle"));
    bool matches_kind = false;
    switch (kind) {
        case DRAW:
        case INDEXED:
            matches_kind = (topology != RECTANGLES || made_rects || p->rects || six) && !p->compute && !p->mesh;
            break;
        case MESH: matches_kind = !p->compute && p->mesh; break;
        case DISPATCH: matches_kind = p->compute; break;
        default: break;
    }
    if (!matches_kind) {
        why(std::format("pipeline mismatch (compute {}, mesh {}, topology {})", p->compute, p->mesh, topology));
        return false;
    }
    // The water reflections' resolve at full
    // resolution, from its record 64 bytes back (water_resolve_back).
    if (kind == DISPATCH && max == 1 && counter_at == 0) arguments -= water_resolve_back(*p, *this);
    const uint64_t len = uint64_t(stride) * std::max<uint32_t>(max, 1);
    mirror::ShadowRef args = memo.find(arguments, len, Asker::Indirect);
    if (!args) {
        why("arguments outside title buffers");
        return false;
    }
    mirror::ShadowRef counter;
    if (counter_at != 0) {
        counter = memo.find(counter_at, 4, Asker::Indirect);
        if (!counter) {
            why("count outside title buffers");
            return false;
        }
    }
    ID3D12CommandSignature* signature = nullptr;
    if (kind == DRAW || kind == INDEXED || kind == DISPATCH || kind == MESH) signature = host_signature(kind, stride);
    if (!signature) {
        why("no host signature");
        return false;
    }
    const uint64_t offset = arguments - args->start;
    // A dispatch by a program that takes the number of its first group, which
    // may have more groups than the host runs in one dimension: in parts if
    // its program's record can pass that (indirect says no), else as
    // the title made it.
    std::optional<std::pair<uint32_t, uint32_t>> based;
    std::optional<int32_t> exempt;
    uint32_t place = 0;
    if (kind == DISPATCH && max == 1 && counter_at == 0) {
        const Facts f = facts(*p);
        based = f.group_base();
        place = f.place();
        if (based && vicious_gpu_indirect_in_parts(place) == 0 && vicious_gpu_indirect_doubted() == 0) {
#ifdef VICIOUS_DIAGNOSTICS
            const std::string& hash = p->stages.front().shader->hash;
            exempt = vicious_gpu_indirect_bounded(hash.data(), hash.size());
#else
            exempt = 0;
#endif
        }
    }
    ID3D12CommandSignature* part_signature = nullptr;
    if (based && !exempt) part_signature = host_signature(DISPATCH, uint32_t(PART_BYTES));
    const bool parts = based && !exempt && part_signature;
    shadow_refresh(list, args.get(), arguments, len, ask_sized(mirror::Who::Indirect, len));
    if (counter) shadow_refresh(list, counter.get(), counter_at, 4, ask_sized(mirror::Who::Indirect, 4));
    // The title's own record is executed where it is, in its host copy: an
    // indirect execution as the title made it. By the title's ordering a
    // record holds what its writer put there when it is executed, and the
    // title bounds nothing itself. Records executed in parts are clamped: a
    // clamp binds a compute pipeline of its own and copies clamped active
    // records into a place of a scratch buffer.
    // (A rectangle draw's record may have been made with an earlier one's.)
    bool unclamped = !parts && !six;
    const vicious_gpu_host_list h = c_list(list);
    // (A scratch buffer the clamp gives is a count of ours, held here; the
    // list holds it until it has run.)
    Com<ID3D12Resource> clamped;
    ID3D12Resource* bounded = nullptr;
    uint64_t at = 0;
    bool ok = true;
    uint32_t pieces = 0;
    if (parts) {
        pieces = vicious_gpu_indirect_parts(place);
        void* dst = nullptr;
        ok = vicious_gpu_indirect_bound_split(&h, args->buffer.get(), offset, pieces, &dst, &at) != 0;
        clamped = Com<ID3D12Resource>(static_cast<ID3D12Resource*>(dst));
        bounded = clamped.get();
    } else if (six) {
        void* dst = nullptr;
        const int32_t made = vicious_gpu_indirect_six_rects(&h, args->buffer.get(), offset, stride, max,
                                                            counter ? counter->buffer.get() : nullptr,
                                                            counter ? counter_at - counter->start : 0, &dst, &at);
        ok = made != 0;
        unclamped = made == 2;
        clamped = Com<ID3D12Resource>(static_cast<ID3D12Resource*>(dst));
        bounded = clamped.get();
    } else {
        bounded = args->buffer.get();
        at = offset;
    }
    if (!ok || !bounded) {
        why("not bounded (no clamp, or arguments not 4-byte aligned)");
        return false;
    }
#ifdef VICIOUS_DIAGNOSTICS
    note_based(exempt, parts ? p : nullptr);
    // Whether a record executed as made by its count's bound asks more than
    // the host runs.
    bool checked = false;
    if (exempt) {
        uint32_t tag = UINT32_MAX;
        if (!p->stages.empty()) {
            const std::string& hash = p->stages.front().shader->hash;
            if (hash.size() >= 8) {
                uint32_t v = 0;
                bool hex = true;
                for (size_t i = 0; i < 8; i++) {
                    const char ch = hash[i];
                    const int d = ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10 : ch >= 'A' && ch <= 'F' ? ch - 'A' + 10 : -1;
                    if (d < 0) {
                        hex = false;
                        break;
                    }
                    v = v << 4 | uint32_t(d);
                }
                if (hex) tag = v;
            }
        }
        checked = vicious_gpu_indirect_record_check(&h, bounded, at, tag) != 0;
    }
#else
    const bool checked = false;
#endif
    // (A clamp or a check bound its own compute pipeline and root.)
    if (!unclamped || checked) {
        host_pipeline = 0;
        host_roots[1] = 0;
    }
    bool ran = false;
    switch (kind) {
        case DRAW:
        case INDEXED: ran = prepare(list, kind == INDEXED); break;
        case MESH: ran = prepare_for(list, false, true); break;
        case DISPATCH: {
            // (Packs known to card alone: spell that lays all anew still gets its basket.)
            const Settle settle(*this, list, *p, {0, 0, 0});
            ran = bind(list, *p, true);
            break;
        }
        default: break;
    }
    if (!ran) {
        why("prepare failed");
        return false;
    }
    if (kind == DISPATCH) mirror::placeline_drawn();
#ifdef VICIOUS_DIAGNOSTICS
    if (kind == DISPATCH) diag::flicker_draw(list.id(), p, p->name);
#endif
#ifdef VICIOUS_DIAGNOSTICS
    list.note_op([&] {
        return op_text(std::format("indirect kind {} max {} at {:#x}", kind, max, arguments), kind == DISPATCH);
    });
    {
        ByteView bytes;
        bytes.label = "indirect arguments";
        bytes.address = arguments;
        bytes.len = len;
        bytes.note = std::format("kind {}, {} record(s) of {} bytes, as the execution reads them", kind, max, stride);
        if (parts) {
            bytes.refused = "clamped into the scratch buffer in parts: not read";
        } else {
            bytes.buffer = bounded;
            bytes.at = at;
            bytes.copy = std::format("copy {} {}", args->id, args->placement());
            bytes.host_len = len;
        }
        draw_bytes(list, std::move(bytes));
    }
    decltype(cells_before(list)) cells{};
    if (kind != DISPATCH) cells = cells_before(list);
    void* recorded = record_before(list, kind == DISPATCH, [&] {
        return std::format("indirect kind {} max {} stride {} at {:#x}{}", kind, max, stride, arguments,
                           parts ? " in parts" : "");
    });
    const auto pick = kind == DISPATCH ? std::optional<uint32_t>{} : pick_begin(list);
#else
    list_note_program(list, [&] { return program_text("indirect"); });
#endif
    if (parts) {
        const auto [param, dword] = *based;
        for (uint32_t piece = 0; piece < pieces; piece++) {
            list.list->SetComputeRoot32BitConstant(param, piece * PART, dword);
            list.list->ExecuteIndirect(part_signature, 1, bounded, at + uint64_t(piece) * PART_BYTES, nullptr, 0);
        }
        list.list->SetComputeRoot32BitConstant(param, 0, dword);
        sent.forget(true, param);
    } else {
        list.list->ExecuteIndirect(signature, max, bounded, at, counter ? counter->buffer.get() : nullptr,
                                   counter ? counter_at - counter->start : 0);
    }
#ifdef VICIOUS_DIAGNOSTICS
    pick_end(list, pick, std::format("indirect kind {} max {}", kind, max));
    passrec_after(list, recorded);
    cells_after(list, std::move(cells));
    note_views(list, kind == DISPATCH,
               parts ? std::optional<std::optional<std::pair<uint64_t, uint64_t>>>(std::nullopt)
                     : std::optional<std::optional<std::pair<uint64_t, uint64_t>>>(std::make_pair(arguments, len)));
#endif
    if (kind == DISPATCH) {
        if (mirror_role == pipeline::FOG_MADE || mirror_role == pipeline::FOG_TILES_MADE)
            even_fog(list, mirror_role == pipeline::FOG_TILES_MADE);
        if (mirror_role == pipeline::WATER_LIT) calm_water(list);
        if (mirror_role == pipeline::RAYS_JOINED) ray_guides(list);
        if (mirror_role == pipeline::WATER_LIT || mirror_role == pipeline::GLASS_LIT)
            ray_guides_before(list, mirror_role == pipeline::WATER_LIT);
        // The wait after its program, if it has one.
        if (!p->stages.empty() && p->stages.front().shader)
            commands::barriers_after_dispatch(list, p->stages.front().shader->hash);
        count_dispatched();
    } else {
        count_drawn();
    }
    return true;
}

}  // namespace vicious::gpu::draw

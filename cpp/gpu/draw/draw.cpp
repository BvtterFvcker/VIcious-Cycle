// The draw state: its counters and lines, the host copies its draws find,
// its setters, the targets and the input buffers (draw.h).
#include "gpu/draw/draw.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <format>
#include <mutex>
#include <unordered_set>

#include "bridge/gpurender.h"
#include "bridge/gpurt.h"
#include "gpu/commands/barriers.h"
#include "gpu/mirror/shared.h"
#include "gpu/resource/resource.h"
#include "gpu/diag/flicker.h"

// The heap pass's counters under their C names (gpudraw.h; the diagnostics
// ones are there in every build).
extern "C" {
std::atomic<uint64_t> vicious_gpu_draw_heap_buffer_passes{0};
std::atomic<uint64_t> vicious_gpu_draw_heap_buffer_micros{0};
std::atomic<uint64_t> vicious_gpu_draw_heap_pass_views[2];
std::atomic<uint64_t> vicious_gpu_draw_heap_pass_why[5];
std::atomic<uint64_t> vicious_gpu_draw_heap_sweep_found[5];
std::atomic<uint64_t> vicious_gpu_draw_heap_views_elsewhere{0};
}

namespace vicious::gpu::draw {

namespace {

constexpr auto RELAXED = std::memory_order_relaxed;

const Object* obj(size_t p) { return reinterpret_cast<const Object*>(p); }

// The draws and dispatches run on the host, each recording thread's on a cache
// line of its own (threads past the lines share them).
struct alignas(64) Ran {
    std::atomic<uint64_t> drawn{0}, dispatched{0};
};
std::array<Ran, 64> RAN;
Ran& ran_here() {
    static std::atomic<size_t> next{0};
    thread_local Ran& mine = RAN[next.fetch_add(1, RELAXED) % RAN.size()];
    return mine;
}
std::atomic<uint64_t> DROPPED{0};

#ifdef VICIOUS_DIAGNOSTICS
std::mutex FRAME_LOCK;
std::vector<std::string> FRAME;

// The quad sample mask's counts (`quad_report`): per frame, masks set, of
// them not all enabled, of those put back by a pipeline set before a draw
// used them, and of those a draw used; draws with a mask other than their
// pipeline's by the pixels of the quad it enables (none, then 1 to 4); of
// those drawn with the variant, drawn whole, and with a pixel of only some
// of its samples; draws not recorded (no pixel). Since the start: pixel
// programs' variants translated, of programs the console depth-tests before
// they run, of those storing through views; variant pipelines made, of them
// given a pixel stage.
enum QuadN : size_t {
    Q_SET,
    Q_SET_OTHER,
    Q_RESET_UNUSED,
    Q_USED_SETS,
    Q_PIXELS0,
    Q_PIXELS1,
    Q_PIXELS2,
    Q_PIXELS3,
    Q_PIXELS4,
    Q_VARIANT,
    Q_WHOLE,
    Q_PARTIAL,
    Q_SKIPPED,
    Q_TRANSLATED,
    Q_TRANSLATED_FIRST,
    Q_TRANSLATED_FIRST_STORES,
    Q_MADE,
    Q_MADE_STAGE,
};
std::atomic<uint64_t> QUAD[18];

void quad_count(size_t n, uint64_t by) { QUAD[n].fetch_add(by, RELAXED); }

// Each distinct quad sample mask value, the first time it is set (at most
// 1,024 of them).
void quad_value_seen(uint64_t mask) {
    static std::mutex lock;
    static std::unordered_set<uint64_t> seen;
    std::lock_guard g(lock);
    if (seen.size() < 1024 && seen.insert(mask).second) {
        std::string fields;
        for (int i = 0; i < 4; i++) {
            if (i) fields += ' ';
            fields += std::format("{:#06x}", (mask >> (16 * i)) & 0xffff);
        }
        logf(Level::Debug, TARGET,
             "quad sample mask: first set: {:#018x} (by pixel of the quad, x even y even, x odd y even, x even y "
             "odd, x odd y odd: {}) frame={}",
             mask, fields, mirror::frame_current());
    }
}
#endif

}  // namespace

// ---- counters

#ifdef VICIOUS_DIAGNOSTICS
std::atomic<uint64_t> UPLOAD_VIEWS[2];
std::atomic<uint64_t> INPUT_SETS[2];
#endif

thread_local bool STORES = true;
#ifdef VICIOUS_DIAGNOSTICS
thread_local CellsRead CELLS_READ;
#endif
thread_local CastUse CAST_USE;

uint64_t drawn() {
    uint64_t n = 0;
    for (const Ran& r : RAN) n += r.drawn.load(RELAXED);
    return n;
}
uint64_t dispatched() {
    uint64_t n = 0;
    for (const Ran& r : RAN) n += r.dispatched.load(RELAXED);
    return n;
}
uint64_t take_dropped() { return DROPPED.exchange(0, RELAXED); }
uint64_t dropped_now() { return DROPPED.load(RELAXED); }
void count_drawn() { ran_here().drawn.fetch_add(1, RELAXED); }
void count_dispatched() { ran_here().dispatched.fetch_add(1, RELAXED); }
void count_dropped() { DROPPED.fetch_add(1, RELAXED); }

#ifdef VICIOUS_DIAGNOSTICS
void dropped(size_t pipeline) {
    pipeline::pipeline_note_drop(obj(pipeline));
    std::lock_guard g(FRAME_LOCK);
    if (!FRAME.empty()) FRAME.back() += " DROPPED";
}

void trace_frame(std::string line) {
    std::lock_guard g(FRAME_LOCK);
    // (At most 256 lines a frame.)
    if (FRAME.size() < 256) FRAME.push_back(std::move(line));
}

std::vector<std::string> take_frame() {
    std::lock_guard g(FRAME_LOCK);
    return std::exchange(FRAME, {});
}

void quad_variant_translated(bool first, bool stores) {
    quad_count(Q_TRANSLATED, 1);
    if (first) {
        quad_count(Q_TRANSLATED_FIRST, 1);
        if (stores) quad_count(Q_TRANSLATED_FIRST_STORES, 1);
    }
}

void quad_variant_made(bool stage) {
    quad_count(Q_MADE, 1);
    if (stage) quad_count(Q_MADE_STAGE, 1);
}

void quad_report(double frames) {
    auto take = [&](size_t n) { return double(QUAD[n].exchange(0, RELAXED)) / frames; };
    const double set = take(Q_SET), other = take(Q_SET_OTHER), reset = take(Q_RESET_UNUSED), used = take(Q_USED_SETS);
    const double p0 = take(Q_PIXELS0), p1 = take(Q_PIXELS1), p2 = take(Q_PIXELS2), p3 = take(Q_PIXELS3),
                 p4 = take(Q_PIXELS4);
    const double variant = take(Q_VARIANT), whole = take(Q_WHOLE), partial = take(Q_PARTIAL),
                 skipped = take(Q_SKIPPED);
    auto total = [&](size_t n) { return QUAD[n].load(RELAXED); };
    logf(Level::Debug, TARGET,
         "  quad sample mask, per frame: {:.1f} set ({:.1f} not all enabled, {:.1f} of those used by a draw, "
         "{:.1f} put back by a pipeline set before any draw used them); draws with a mask other than their "
         "pipeline's: {:.1f} by the pixels of the quad enabled: 1 {:.1f}, 2 {:.1f}, 3 {:.1f}, 4 (fewer samples) "
         "{:.1f}, none {:.1f} (drawn for their stores); {:.1f} drawn with the variant, {:.1f} drawn whole (its "
         "variant not made yet, or none), {:.1f} with a pixel of only some of its samples enabled (drawn as all "
         "of them); {:.1f} draws not recorded (no pixel enabled); since the start: {} pixel programs' variants "
         "translated ({} of programs the console depth-tests before they run, {} of those storing through views, "
         "which the variant runs for pixels the depth test rejects), {} variant pipelines made ({} given a pixel "
         "stage)",
         set, other, used, reset, p0 + p1 + p2 + p3 + p4, p1, p2, p3, p4, p0, variant, whole, partial, skipped,
         total(Q_TRANSLATED), total(Q_TRANSLATED_FIRST), total(Q_TRANSLATED_FIRST_STORES), total(Q_MADE),
         total(Q_MADE_STAGE));
}

void window_report(double frames) {
    split_report(frames);
    quad_report(frames);
    const uint64_t views = UPLOAD_VIEWS[0].exchange(0, RELAXED);
    const uint64_t bytes = UPLOAD_VIEWS[1].exchange(0, RELAXED);
    if (views > 0) {
        logf(Level::Debug, TARGET,
             "  root views inside a block their list handed out (the list's allocation method): {:.1f} a frame, "
             "{:.3f} MB a frame of blocks shown from the list's upload memory, no copy of title memory",
             double(views) / frames, double(bytes) / 1e6 / frames);
    }
}

void input_report(double frames) {
    auto n = [&](size_t k) { return double(INPUT_SETS[k].exchange(0, RELAXED)) / frames; };
    logf(Level::Debug, TARGET,
         "vertex and index buffers per frame: draws that set one on their host list {:.0f}, draws whose buffers it "
         "had {:.0f}",
         n(0), n(1));
}

void repeat_differs(const char* what, uint64_t at, uint64_t note) {
    descriptor::drawstat::add(descriptor::drawstat::REPEAT_DIFFERENT, 1);
    static std::atomic<uint64_t> said{0};
    if (said.fetch_add(1, RELAXED) < 16) {
        logf(Level::Warn, TARGET,
             "bind path check: {} was skipped as a repeat but its list does not have it (the first 16 are said) "
             "at={:#x} note={}",
             what, at, note);
    }
}

void resolved_check(const char* asker, const char* cache, uint64_t address, uint64_t len, uint64_t stamp,
                    std::optional<std::pair<uint64_t, uint64_t>> range, const mirror::Shadow* kept, uint64_t kept_at,
                    uint64_t kept_len, const mirror::Shadow* fresh, uint64_t fresh_at, uint64_t fresh_len) {
    namespace ds = descriptor::drawstat;
    ds::add(ds::CHECK_COMPARED, 1);
    const bool same = kept && fresh ? kept == fresh && kept_at == fresh_at && kept_len == fresh_len : !kept && !fresh;
    if (same) return;
    // A change told since the stamp that could account for it: the kept
    // answer may be one a change on another thread replaced meanwhile. None:
    // a change of the answer was not told (the premise of the kept answers).
    const uint64_t now = range ? descriptor::stage_seq() : descriptor::stage_buffers_seq();
    const bool told = range ? descriptor::stage_met_since(stamp, range->first, range->second) : now != stamp;
    ds::add(told ? ds::CHECK_DIFFERENT_TOLD : ds::CHECK_DIFFERENT, 1);
    static std::atomic<uint64_t> said{0};
    if (said.fetch_add(1, RELAXED) < 16) {
        auto copy = [](const mirror::Shadow* s, uint64_t a, uint64_t l) -> std::string {
            if (!s) return "none";
            return std::format("copy {} of {:#x}+{:#x} ({}), read {:#x}+{:#x}", s->id, s->start, s->len,
                               s->placement(), a, l);
        };
        logf(Level::Warn, TARGET,
             "bind path check: {} kept for {} another host copy than a find gives now: kept {}, found {} (the first "
             "16 are said) address={:#x} len={} stamp={} now={} told={}",
             cache, asker, copy(kept, kept_at, kept_len), copy(fresh, fresh_at, fresh_len), address, len, stamp, now,
             told);
    }
}

std::string program_of(size_t pipeline, const pipeline::Translated* t) {
    if (const HostPipeline* p = pipeline::pipeline_host_pipeline(obj(pipeline))) {
        for (const auto& s : p->stages)
            if (&s.translated() == t) return s.shader->hash;
    }
    return "?";
}
#endif

const char* asker_words(Asker asker) {
    switch (asker) {
        case Asker::Vertex: return "a vertex buffer";
        case Asker::Index: return "an index buffer";
        case Asker::RootCbv: return "a root constant view";
        case Asker::RootSrv: return "a root shader resource view";
        case Asker::ViewBias: return "a root view's bias";
        case Asker::Constants: return "a table's constant view";
        case Asker::Indirect: return "indirect arguments or count";
        case Asker::TableView: return "a table's buffer view";
    }
    return "?";
}

std::string root_name(uint32_t root) {
    switch (root) {
        case 0: return "Constants";
        case 1: return "Descriptor";
        case 2: return "Table";
        case 3: return "ImmediateSampler";
        case 4: return "ResourceHeap";
        case 5: return "SamplerHeap";
        default: return std::format("Other({})", root - 6);
    }
}

std::optional<uint64_t> structure_view(const descriptor::View& view) {
    if (vicious_gpu_bvh_hooked() == 0) return std::nullopt;
    if (view.kind != descriptor::ViewKind::Shader || view.flags == 0 || view.words[1] != 11) return std::nullopt;
    const uint64_t at = uint64_t(view.words[4]) | uint64_t(view.words[5]) << 32;
    if (at == 0) return std::nullopt;
    return at;
}

// ---- the copies a list's draws find

void Memo::clear() {
    if (filled > 0) {
        for (auto& s : slots) s = Slot{};
        filled = 0;
    }
}

mirror::ShadowRef Memo::find(uint64_t address, uint64_t len, Asker asker) {
#ifdef VICIOUS_DIAGNOSTICS
    namespace ds = descriptor::drawstat;
#else
    (void)asker;
#endif
    // Bytes of the fed heap: its one copy, which every title buffer in the
    // heap answers with and no change replaces (`fed_bytes`): no lookup,
    // nothing kept.
    if (mirror::Shadow* fed = mirror::heapfeed_copy_holding(address, len)) {
#ifdef VICIOUS_DIAGNOSTICS
        ds::add(ds::RESOLVED_FED, 1);
        if (ds::sampled()) {
            const uint64_t stamp = descriptor::stage_buffers_seq();
            mirror::ShadowRef fresh = mirror::shadow_find(address, len);
            resolved_check(asker_words(asker), "the fed heap", address, len, stamp, std::nullopt, fed, address, len,
                           fresh.get(), address, len);
        }
#endif
        return mirror::ShadowRef(fed);
    }
    // Before the find: a change it does not see moves the count after.
    const uint64_t s = descriptor::stage_buffers_seq();
    const uint64_t now_frame = mirror::frame_current();
    if (s != seq || now_frame != frame) {
        clear();
        seq = s;
        frame = now_frame;
    }
    if (slots.empty()) slots.resize(SLOTS);
    const uint64_t h = (address ^ address >> 17 ^ std::rotl(len, 29)) * 0x9E3779B97F4A7C15ull;
    const size_t i = size_t(h >> 58) % SLOTS;
    Slot& at = slots[i];
    if (at.shadow && at.address == address && at.len == len) {
#ifdef VICIOUS_DIAGNOSTICS
        ds::add(ds::RESOLVED_MEMO, 1);
        if (ds::sampled()) {
            mirror::ShadowRef fresh = mirror::shadow_find(address, len);
            resolved_check(asker_words(asker), "the draw state's memo", address, len, seq, std::nullopt,
                           at.shadow.get(), address, len, fresh.get(), address, len);
        }
#endif
        at.shadow->used_again();
        return at.shadow;
    }
#ifdef VICIOUS_DIAGNOSTICS
    ds::add(asker == Asker::RootSrv ? ds::FIND_ROOT_SRV : ds::FINDS + size_t(asker), 1);
#endif
    mirror::ShadowRef found = mirror::shadow_find(address, len);
    if (found) {
        if (!at.shadow) filled++;
        at = Slot{address, len, found};
    }
    return found;
}

void Scratch::clear() {
    values.clear();
    made.clear();
    addresses.clear();
    constants.clear();
    rtvs.clear();
    words.clear();
    starts.clear();
    selected.clear();
    viewed.clear();
}

void CastUse::clear() {
    written.clear();
#ifdef VICIOUS_DIAGNOSTICS
    read.clear();
    both = false;
#endif
}

bool CastUse::read_of(size_t texture) {
    const bool w = std::find(written.begin(), written.end(), texture) != written.end();
#ifdef VICIOUS_DIAGNOSTICS
    read.push_back(texture);
    both |= w;
#endif
    return w;
}

void CastUse::wrote(size_t texture) {
    written.push_back(texture);
#ifdef VICIOUS_DIAGNOSTICS
    if (!read.empty() && std::find(read.begin(), read.end(), texture) != read.end()) both = true;
#endif
}

// ---- the root arguments the host list has

void Sent::begin(bool compute) {
    for (auto& h : had[compute ? 1 : 0]) h.kind = 0;
}

void Sent::forget(bool compute, uint32_t param) {
    auto& v = had[compute ? 1 : 0];
    if (param < v.size()) v[param].kind = 0;
}

Had& Sent::at(bool compute, uint32_t param) {
    auto& v = had[compute ? 1 : 0];
    if (v.size() <= param) v.resize(size_t(param) + 1);
    return v[param];
}

void Sent::set(const HostList& list, bool compute, uint32_t param, Arg kind, uint64_t value) {
    using descriptor::FillCount;
    const bool table = kind == Arg::Table;
    Had& h = at(compute, param);
    // (What lies behind a view that is read is promised to stay as it is from
    // the set to the draw: after a barrier the list may have written it, and
    // the view is set again.)
    const uint64_t recorded = kind == Arg::Srv || kind == Arg::Cbv ? commands::barriers_recorded : 0;
    if (h.kind == uint8_t(kind) && h.value == value && h.recorded == recorded) {
        descriptor::tablefill_add(table ? FillCount::RootTablesSame : FillCount::RootViewsSame, 1);
        return;
    }
    h.recorded = recorded;
    h.kind = uint8_t(kind);
    h.value = value;
    descriptor::tablefill_add(table ? FillCount::RootTables : FillCount::RootViews, 1);
    ID3D12GraphicsCommandList* l = list.list;
    switch (kind) {
        case Arg::Srv:
            compute ? l->SetComputeRootShaderResourceView(param, value) : l->SetGraphicsRootShaderResourceView(param, value);
            break;
        case Arg::Cbv:
            compute ? l->SetComputeRootConstantBufferView(param, value) : l->SetGraphicsRootConstantBufferView(param, value);
            break;
        case Arg::Uav:
            compute ? l->SetComputeRootUnorderedAccessView(param, value)
                    : l->SetGraphicsRootUnorderedAccessView(param, value);
            break;
        case Arg::Table:
            compute ? l->SetComputeRootDescriptorTable(param, D3D12_GPU_DESCRIPTOR_HANDLE{value})
                    : l->SetGraphicsRootDescriptorTable(param, D3D12_GPU_DESCRIPTOR_HANDLE{value});
            break;
        case Arg::Constants: break;  // constants are set whole (Sent::constants)
    }
}

void Sent::constants(const HostList& list, bool compute, uint32_t param, const uint32_t* values, size_t n) {
    using descriptor::FillCount;
    Had& h = at(compute, param);
    // From the first that is another to the last.
    size_t from = 0, to = n;
    if (h.kind == uint8_t(Arg::Constants) && h.words.size() == n) {
        while (from < n && values[from] == h.words[from]) ++from;
        if (from == n) {
            descriptor::tablefill_add(FillCount::RootConstantsSame, 1);
            return;
        }
        while (values[to - 1] == h.words[to - 1]) --to;
        std::copy(values + from, values + to, h.words.begin() + ptrdiff_t(from));
    } else {
        h.kind = uint8_t(Arg::Constants);
        h.words.assign(values, values + n);
    }
    descriptor::tablefill_add(FillCount::RootConstants, 1);
    if (compute)
        list.list->SetComputeRoot32BitConstants(param, UINT(to - from), values + from, UINT(from));
    else
        list.list->SetGraphicsRoot32BitConstants(param, UINT(to - from), values + from, UINT(from));
}

// ---- root views

// The host address of a root constant buffer view: its buffer's host copy,
// or for a constant buffer not 256-byte aligned there (the console needs 16)
// a copy in upload memory.
// shortcut: a root view has no size; constant buffers are taken as 64 KiB
// (cut at their buffer's end). `size`: what the engine's setter stored for
// the view (0: nothing).
std::optional<uint64_t> root_view(const HostList& list, Memo& memo, uint64_t address, uint64_t size) {
    // A root view at a null address: a buffer of zeros, what a null view
    // reads, and no copy of the memory from 0 on.
    if (mirror::shadow_in_null_page(address)) return mirror::shadow_zeros();
    mirror::ShadowRef shadow = memo.find(address, 1, Asker::RootCbv);
    if (!shadow) return std::nullopt;
    const uint64_t len = std::min<uint64_t>(shadow->left(address), 1 << 16);
    const uint64_t gpu = shadow->gpu(address);
    // Who asks: with the engine's size, it is what the reader may read.
    const mirror::Ask ask = size != 0 ? ask_sized(mirror::Who::RootCbv, size) : ask_sizeless(mirror::Who::RootCbv);
    if (gpu % 256 == 0) {
        shadow_refresh(list, shadow.get(), address, len, ask);
        return gpu;
    }
    // Memory the GPU owns: from its host copy, on the card where the list
    // stands.
    if (shadow->owned_only()) {
        shadow_refresh(list, shadow.get(), address, len, ask);
        if (auto g = list_card_constants(list, shadow.get(), address, len)) {
            vicious_gpu_card_constants_add(6);
            return *g;
        }
        vicious_gpu_regions_refused(VICIOUS_DRAW_REFUSED_CONSTANTS, size_t(address), size_t(len));
    }
    auto scratch = list_constant_view(list, len);
    if (!scratch) return std::nullopt;
    list_defer_fill(list, scratch->data, reinterpret_cast<const uint8_t*>(address), size_t(len), StepFrom::FillRoot);
    return scratch->gpu;
}

// The user-data dword `USER_VIEW_BIAS` of the root view at `slot` of
// `roots`: the bytes it begins past 16 in the host copy its address has (asked
// of `memo` where a bind has one), or in a block of `blocks` the list handed out (on 16 bytes in
// title memory and in the list's upload memory alike).
// shortcut: found again here, not taken from the list's slot.
uint32_t view_bias(const std::vector<Root>& roots, const std::vector<UploadBlock>& blocks, uint8_t slot,
                   Memo* memo) {
    if (slot >= roots.size() || roots[slot].kind != Root::Kind::View) return 0;
    const uint64_t address = roots[slot].a;
    for (const auto& b : blocks)
        if (b.start <= address && address - b.start < b.len) return uint32_t(address & 15);
    const mirror::ShadowRef s = memo ? memo->find(address, 1, Asker::ViewBias) : mirror::shadow_find(address, 1);
    if (!s) return 0;
    const uint64_t base = s->buffer->GetGPUVirtualAddress();
    return uint32_t((s->gpu(address) - base) & 15);
}

// Brings a root shader resource view at `address` in `shadow` up to date for
// a draw: with a `size` from the engine's setter (rootsize) that many
// bytes, copied whole at submission with nothing asked of the guards; without
// one `len` bytes from there, as root views always were. Counted either way
// (diagnostics).
void refresh_root_srv(const HostList& list, mirror::Shadow* shadow, uint64_t address, uint64_t size, uint64_t len) {
    const uint64_t left = shadow->left(address);
    if (size != 0) {
        const uint64_t n = std::min(size, left);
#ifdef VICIOUS_DIAGNOSTICS
        vicious_gpu_rootsize_used(0, address, size, n, left);
        vicious_gpu_finals_view_bound(size_t(address), size_t(n));
#endif
        shadow_refresh_exact(list, shadow, address, n, ask_sized(mirror::Who::RootSrvSized, size));
        return;
    }
#ifdef VICIOUS_DIAGNOSTICS
    vicious_gpu_rootsize_used(0, address, size, len, left);
#endif
    shadow_refresh(list, shadow, address, len, ask_sizeless(mirror::Who::RootSrv));
}

// Binds host address `gpu` as the root SRV at `param`, or with none the
// buffer of zeros: what a null view reads. False if there is nothing to bind.
bool root_srv_at(Sent& sent, const HostList& list, std::optional<uint64_t> gpu, uint32_t param, bool compute) {
    if (!gpu) gpu = mirror::shadow_zeros();
    if (!gpu) return false;
    sent.set(list, compute, param, Arg::Srv, *gpu);
    return true;
}

// ---- fixed-function state, straight onto the host list

void viewports(const HostList& list, const D3D12_VIEWPORT* v, size_t n) { list.list->RSSetViewports(UINT(n), v); }

void scissors(const HostList& list, const D3D12_RECT* rects, size_t n) { list.list->RSSetScissorRects(UINT(n), rects); }

void blend_factor(const HostList& list, const float* factor) {
    // (None given means one, and a driver may read it without looking.)
    static constexpr float ONE[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    list.list->OMSetBlendFactor(factor ? factor : ONE);
}

void stencil_ref(const HostList& list, uint32_t reference) {
#ifdef VICIOUS_DIAGNOSTICS
    capture_op(list, [&] { return std::format("STENCIL REF {:#x}", reference); });
#endif
    list.list->OMSetStencilRef(reference);
}

void depth_bounds(const HostList& list, float min, float max) {
#ifdef VICIOUS_DIAGNOSTICS
    capture_op(list, [&] { return std::format("DEPTH BOUNDS {}..{}", pipeline::f32_debug(min), pipeline::f32_debug(max)); });
#endif
    if (vicious_gpu_host_depth_bounds() == 0) return;
    ID3D12GraphicsCommandList1* l1 = nullptr;
    if (SUCCEEDED(list.list->QueryInterface(IID_PPV_ARGS(&l1))) && l1) {
        l1->OMSetDepthBounds(min, max);
        l1->Release();
    }
}

// ---- the state

State::~State() {
    descriptor::descriptor_release_dynamic(dynamic);
}

void State::reset(size_t p) {
    if (!clean) clear();
    clean = false;
    pipeline = p;
}

// What dropping it and taking a new state did, keeping the containers'
// capacity: the dynamic slots given back first, as the destructor does, then
// each field in the order of its declaration.
void State::clear() {
    descriptor::descriptor_release_dynamic(dynamic);
    pipeline = 0;
    traces_known = 0;
    phone_near = 0;
    phone_screen = false;
    heaps = {};
    graphics.clear();
    compute.clear();
    vertex = {};
    index = {};
    targets.clear();
    depth = 0;
    targets_key = 0;
    depth_state = 0;
    targets_noted.reset();
    topology = 0;
    topology_set = false;
    target_handles.clear();
    depth_handle = 0;
    targets_set = false;
    target_views.clear();
    depth_view.reset();
    viewports.clear();
    scissors.clear();
    blend.reset();
    stencil.reset();
    depth_bounds.reset();
    sent_list = nullptr;
    sent_known = 0;
    quad_mask.reset();
    quad_classed.reset();
    quad_bits = 0;
#ifdef VICIOUS_DIAGNOSTICS
    quad_unused = false;
    views.reuse();
#endif
    host_pipeline = 0;
    host_roots = {};
    host_heaps = {};
    heap_tables = {};
    fast_tables = {};
    dynamic.clear();
    held.clear();
    live.end();
    seen.clear();
    root_uav_slots.clear();
    // (Kept with their vectors' room: a list reset forgets them.)
    for (auto& slots : table_slots)
        for (auto& s : slots) s.forget();
    for (auto& tables : bound)
        for (auto& b : tables) b.forget();
    for (auto& [k, b] : persistent) {
        b->reuse();
        if (built_pool.size() < BUILT_POOL_MOST) built_pool.push_back(std::move(b));
    }
    persistent.clear();
    if (lent) lent->reuse();
    singles.first = 0;
    singles.second.clear();
    list_views.clear();
    word_room = {};
    constant_slots.clear();
#ifdef VICIOUS_DIAGNOSTICS
    seen_kept.clear();
#endif
    own_cache_list = 0;
    own_tables.clear();
    slot_views.forget();
    tables_gone = false;
    upload_blocks.clear();
    part = 0;
    scratch.clear();
    memo.clear();
    inputs_drop();
    clean = true;
}

// The host list has other vertex buffers than the title's, or none.
void State::vertex_lost() {
    vertex_key.reset();
    vertex_known = 0;
}

// The host list has none of the vertex buffers nor the index buffer.
void State::inputs_lost() {
    vertex_lost();
    index_key.reset();
    index_view.reset();
}

void State::inputs_drop() {
    inputs_lost();
    for (InputCopy& c : vertex_copies) c.shadow = {};
    index_copy.shadow = {};
    spring_paths.forget();
}

size_t State::kept_bytes() const {
    const auto of = [](const auto& v) { return v.capacity() * sizeof(v[0]); };
    // (An emptied map keeps its buckets, two pointers each.)
    const auto buckets = [](const auto& m) { return m.bucket_count() * 2 * sizeof(void*); };
    const auto bits = [&](const Bits& b) { return of(b.words) + of(b.set_words); };
    const auto built = [](const std::unique_ptr<Built>& b) { return b ? sizeof(Built) + b->room() : 0; };
    size_t n = sizeof(State) + of(graphics) + of(compute) + of(targets) + of(target_handles) + of(target_views) +
               of(viewports) + of(scissors) + of(dynamic) + of(held) + of(built_pool) + of(singles.second) +
               of(upload_blocks) + of(memo.slots);
    n += of(scratch.values) + of(scratch.made) + of(scratch.addresses) + of(scratch.constants) + of(scratch.rtvs) +
         of(scratch.words) + of(scratch.starts) + of(scratch.selected);
    n += bits(seen.named) + bits(seen.read) + bits(seen.write) + bits(seen.texture) + bits(seen.owned_read) +
         bits(seen.owned_write) + bits(seen.object_read);
    n += buckets(root_uav_slots) + buckets(persistent) + buckets(list_views) + buckets(constant_slots) +
         buckets(own_tables);
    for (const auto& had : sent.had) {
        n += of(had);
        for (const Had& h : had) n += of(h.words);
    }
    for (const auto& slots : table_slots) {
        n += of(slots);
        for (const SlotTable& s : slots) n += built(s.built);
    }
    for (const auto& tables : bound)
        for (const BoundTable& b : tables) n += b.bytes();
    for (const auto& b : built_pool) n += built(b);
    n += built(lent);
    if (entry_cache.slots) n += sizeof(*entry_cache.slots);
    return n;
}

// The list handed `[at, at + len)` out to the title (list.cpp,
// `allocate_upload`).
void State::upload_block(uint64_t at, uint64_t len) {
    if (len > 0) upload_blocks.push_back(UploadBlock{at, len, std::nullopt});
}

bool State::in_upload_block(uint64_t address) const {
    for (const auto& b : upload_blocks)
        if (b.start <= address && address - b.start < b.len) return true;
    return false;
}

// For a root view at `address` inside a block the list handed out: the
// buffer of `list`'s upload memory that holds the block's bytes, the offset
// of `address` there, its host GPU address and the bytes of the block from
// there on. The bytes are filled when the list is submitted, once per block
// and host list.
std::optional<UploadView> State::upload_view(const HostList& list, uint64_t address) {
    UploadBlock* block = nullptr;
    for (auto& b : upload_blocks)
        if (b.start <= address && address - b.start < b.len) {
            block = &b;
            break;
        }
    if (!block) return std::nullopt;
    if (!block->copy) {
        auto v = list_scratch_view(list, block->len);
        if (!v) return std::nullopt;
        list_defer_fill(list, v->data, reinterpret_cast<const uint8_t*>(block->start), size_t(block->len),
                        StepFrom::FillUpload);
        block->copy = UploadBlock::Copy{Com<ID3D12Resource>::share(v->buffer), v->offset, v->gpu};
    }
    const uint64_t into = address - block->start;
#ifdef VICIOUS_DIAGNOSTICS
    UPLOAD_VIEWS[0].fetch_add(1, RELAXED);
    UPLOAD_VIEWS[1].fetch_add(block->len - into, RELAXED);
#endif
    return UploadView{block->copy->buffer, block->copy->offset + into, block->copy->gpu + into, block->len - into};
}

// The title's topology; console-only ones become host lists (see
// primitive).
void State::set_topology(const HostList& list, uint32_t t) {
    if (fixed_kept(list, SENT_TOPOLOGY, topology_set && topology == t)) return;
    topology = t;
    topology_set = true;
    uint32_t host = t;
    if (t == RECTANGLES) {
        host = 4;
    } else if (t == TRIANGLE_FAN || t == LINE_LOOP || t == QUADS || t == QUAD_STRIP) {
        VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET, "topology: a console topology is drawn as a triangle list topology={}", t));
        host = 4;
    }
    list.list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY(host));
}

bool State::look_traces() const {
    const HostPipeline* p = pipeline::pipeline_host_pipeline(obj(pipeline));
    if (!p) return false;  // (not made: asked again)
    traces_known = 1;
    for (const auto& s : p->stages)
        if (s.heap_structures || s.plan.structures) traces_known = 2;
    return traces_known == 2;
}

// Whether the pipeline being set draws the phone's picture: a lit screen's, set
// soon after the phone's body in the same list.
void State::note_phone(size_t p) {
    const pipeline::PhonePart what = pipeline::pipeline_phone_part(obj(p));
    phone_screen = what == pipeline::PhonePart::Screen && phone_near != 0;
    if (what == pipeline::PhonePart::Body) {
        phone_near = pipeline::PHONE_REACH;
    } else if (phone_near != 0) {
        phone_near--;
    }
}

void State::set_pipeline(size_t p) {
#ifdef VICIOUS_DIAGNOSTICS
    if (p != pipeline) sets_other++;
#endif
    pipeline = p;
    traces_known = 0;
    if (pipeline::PHONE_SCREENS.load(std::memory_order_relaxed)) note_phone(p);
    // A pipeline set puts its own sample mask back on the four pixels of the
    // quad.
#ifdef VICIOUS_DIAGNOSTICS
    if (std::exchange(quad_unused, false)) quad_count(Q_RESET_UNUSED, 1);
#endif
    quad_mask.reset();
    quad_classed.reset();
}

// The title's quad sample mask (slot 142, vt+0x470): sixteen bits of sample
// enables for each pixel of a 2 x 2 quad, from the low bits up the pixels at
// (x even, y even), (x odd, y even), (x even, y odd) and (x odd, y odd) of the
// window. In place of the pipeline's sample mask until the next pipeline set.
// (The order of the four is inferred from the hardware's layout of these
// masks, not read in code.)
void State::set_quad_mask(uint64_t mask) {
    quad_mask = mask;
    quad_classed.reset();
#ifdef VICIOUS_DIAGNOSTICS
    quad_count(Q_SET, 1);
    if (mask != UINT64_MAX) {
        quad_count(Q_SET_OTHER, 1);
        quad_unused = true;
    }
    quad_value_seen(mask);
#endif
}

// What the quad sample mask does to a draw with `p`.
Quad State::quad_class(const HostPipeline& p) {
    if (!quad_mask) return Quad{};
    // The mask and the pipeline's samples and sample mask say it all: kept
    // until the title sets either.
    const size_t key = reinterpret_cast<size_t>(&p);
    if (quad_classed && quad_classed->first == key) return quad_classed->second;
    const Quad q = quad_class_of(*quad_mask, p);
    quad_classed = std::make_pair(key, q);
    return q;
}

Quad State::quad_class_of(uint64_t mask, const HostPipeline& p) {
    // Only the target's samples count: bit 0 alone for one sample.
    const uint32_t all = p.samples >= 16 ? 0xffffu : (1u << p.samples) - 1;
    uint32_t fields[4];
    for (int i = 0; i < 4; i++) fields[i] = uint32_t(mask >> (16 * i)) & all;
    bool same = true;
    for (uint32_t f : fields) same &= f == (p.sample_mask & all);
    if (same) return Quad{};
    uint32_t pixels = 0;
    bool partial = false;
    for (int i = 0; i < 4; i++) {
        pixels |= uint32_t(fields[i] != 0) << i;
        partial |= fields[i] != 0 && fields[i] != all;
    }
    return Quad{false, pixels, partial};
}

// A draw with the bound pipeline whose quad sample mask enables no pixel and
// whose first stage stores nothing: it is not recorded (no pixel of it
// exists, and its vertices leave nothing behind).
bool State::masked_out() {
    if (!quad_mask) return false;
    const HostPipeline* p = pipeline::pipeline_host_pipeline(obj(pipeline));
    if (!p) return false;
    const Quad q = quad_class(*p);
    const bool stores = !p->stages.empty() && (p->stages.front().translated().stores || p->stages.front().translated().stores_images);
    const bool out = !q.whole && q.pixels == 0 && !stores;
#ifdef VICIOUS_DIAGNOSTICS
    if (out) {
        quad_count(Q_SKIPPED, 1);
        quad_used();
    }
#endif
    return out;
}

// The host pipeline a draw with `p`, the bound pipeline's, runs with: its
// quad mask variant (waited for while it is being made) when the quad sample
// mask leaves out pixels of the quad, with their bits for its pixel stage;
// `p` itself otherwise, and when the variant cannot be made (drawn whole, as
// without the mask).
const HostPipeline& State::quad_pipeline(const HostPipeline& p) {
#ifdef VICIOUS_DIAGNOSTICS
    if (quad_mask) quad_used();
#endif
    const Quad q = quad_class(p);
    if (q.whole) return p;
#ifdef VICIOUS_DIAGNOSTICS
    quad_count(Q_PIXELS0 + size_t(std::popcount(q.pixels)), 1);
    if (q.partial) quad_count(Q_PARTIAL, 1);
#endif
    const HostPipeline* v = pipeline::pipeline_quad_pipeline(obj(pipeline));
    // (the same geometry stage, or none, as the draw was checked for)
    if (v && v->rects == p.rects && v->rects_six == p.rects_six && v->mesh == p.mesh) {
#ifdef VICIOUS_DIAGNOSTICS
        quad_count(Q_VARIANT, 1);
#endif
        quad_bits = q.pixels;
        return *v;
    }
#ifdef VICIOUS_DIAGNOSTICS
    quad_count(Q_WHOLE, 1);
#endif
    return p;
}

#ifdef VICIOUS_DIAGNOSTICS
void State::quad_used() {
    if (std::exchange(quad_unused, false)) quad_count(Q_USED_SETS, 1);
}
#endif

void State::set_heaps(const size_t* hs, size_t n) {
#ifdef VICIOUS_DIAGNOSTICS
    sets_other++;
#endif
    heaps = {};
    fast_tables = {};
    for (size_t i = 0; i < n; i++) {
        if (hs[i] == 0) continue;
        const bool samplers = descriptor::descriptor_heap(obj(hs[i])).samplers();
        heaps[samplers ? 1 : 0] = hs[i];
    }
}

namespace {
void set_root(std::vector<Root>& roots, uint32_t slot, Root root) {
    if (roots.size() <= slot) roots.resize(size_t(slot) + 1);
    roots[slot] = std::move(root);
}
}  // namespace

// The title binds the view table at `handle` at root parameter `slot`: the
// slot takes what describes it (tablefill). A table the thread has
// just filled is a new table with that fill's layout, whatever the slot had.
// With no fill before it, the address the slot had last is the table it had
// (the title binds a table again with no fill only within the list it filled
// it in) and nothing changes; another address is a persistent table's or
// nothing described it, and a slot nothing described asks again at its next
// bind.
void State::set_table(bool c, uint32_t slot, uint64_t handle) {
#ifdef VICIOUS_DIAGNOSTICS
    sets_other++;
#endif
    auto& slots = table_slots[c ? 1 : 0];
    if (slots.size() <= slot) slots.resize(size_t(slot) + 1);
    SlotTable& at = slots[slot];
    const bool ask_unfilled = at.table != handle || at.described.kind == descriptor::Described::None;
    if (auto layout = descriptor::tablefill_noted(handle)) {
        // (Whether the list of an earlier fill stands: a build from it. One
        // no stage read between leaves it as it was.)
        at.built->prior |= at.built->made;
        at.table = handle;
        at.described = descriptor::Described{descriptor::Described::Transient, *layout};
        at.built->made = false;
    } else if (ask_unfilled) {
        at.table = handle;
        at.described = descriptor::tablefill_unfilled(handle);
        at.built->made = false;
    }
    Root r;
    r.kind = Root::Kind::Table;
    r.a = handle;
    set_root(roots(c), slot, std::move(r));
}

// A state flush of the title's binds one of its context's four tables at a
// root parameter: the views bound as they are now (`BoundTable::take`), or
// the table as the last flush had it. A list that stands for the same records
// stands on, but for constants whose bytes were taken at its making
// (`Built::loose`).
void State::bind_table(bool c, const vicious_gpu_flush_table& flushed) {
#ifdef VICIOUS_DIAGNOSTICS
    sets_other++;
#endif
    const size_t of = flushed.index & 3;
    BoundTable& table = bound[c ? 1 : 0][of];
    if (!flushed.again) {
        table.take(flushed);
        descriptor::tablefill_add(descriptor::FillCount::Fills, 1);
    }
    auto& slots = table_slots[c ? 1 : 0];
    if (slots.size() <= flushed.parameter) slots.resize(size_t(flushed.parameter) + 1);
    SlotTable& at = slots[flushed.parameter];
    const descriptor::Described described{descriptor::Described::Bound, table.layout};
    const bool same = at.described == described && at.table == table.address() && at.of == of &&
                      at.changes == table.changes;
    if (!same || (!flushed.again && at.built->loose)) {
        at.built->prior |= at.built->made;
        at.built->made = false;
        at.table = table.address();
        at.described = described;
        at.of = uint8_t(of);
        at.count = table.count;
        at.changes = table.changes;
    }
    Root r;
    r.kind = Root::Kind::Table;
    r.a = table.address();
    set_root(roots(c), flushed.parameter, std::move(r));
}

std::optional<descriptor::View> State::table_view(bool c, size_t slot, uint32_t dword) const {
    const auto& rs = roots_ref(c);
    if (slot >= rs.size() || rs[slot].kind != Root::Kind::Table) return std::nullopt;
    const auto& slots = table_slots[c ? 1 : 0];
    if (slot < slots.size() && slots[slot].described.kind == descriptor::Described::Bound &&
        slots[slot].table == rs[slot].a && dword / 8 >= slots[slot].count)
        return std::nullopt;
    return descriptor::descriptor_view(rs[slot].a + uint64_t(dword) * 4);
}

void State::set_view(bool c, uint32_t slot, uint64_t address, uint64_t size) {
#ifdef VICIOUS_DIAGNOSTICS
    sets_other++;
#endif
    Root r;
    r.kind = Root::Kind::View;
    r.a = address;
    r.b = size;
    set_root(roots(c), slot, std::move(r));
}

void State::set_constants(bool c, uint32_t slot, const uint32_t* values, size_t n, uint32_t offset) {
    auto& rs = roots(c);
    if (slot >= rs.size() || rs[slot].kind != Root::Kind::Constants) {
        Root r;
        r.kind = Root::Kind::Constants;
        set_root(rs, slot, std::move(r));
    }
    auto& w = rs[slot].words;
    const size_t end = size_t(offset) + n;
    if (w.size() < end) w.resize(end, 0);
    std::copy(values, values + n, w.begin() + offset);
}

void State::set_vertex_buffer(size_t slot, const VertexView& view) {
    if (slot >= vertex.size() || std::memcmp(&vertex[slot], &view, sizeof view) == 0) return;
    vertex[slot] = view;
    vertex_found &= ~(1u << slot);
}

void State::set_vertex_buffers(uint32_t start, const VertexView* given, size_t n) {
    for (size_t i = 0; i < n; i++) set_vertex_buffer(start + i, given[i]);
}

void State::clear_vertex_buffers(uint32_t start, uint32_t count) {
    for (size_t i = start; i < vertex.size() && i < size_t(start) + count; i++) set_vertex_buffer(i, VertexView{});
}

void State::set_index_buffer(const IndexView* view) {
    const IndexView given = view ? *view : IndexView{};
    if (std::memcmp(&index, &given, sizeof given) == 0) return;
    index = given;
    index_key.reset();
}

// Render targets and depth, set on the host list at once.
void State::set_targets(const HostList& list, const uint64_t* handles, size_t n, uint64_t d) {
    if (!resource::host_device()) return;
    target_handles.assign(handles, handles + n);
    depth_handle = d;
    targets_set = true;
    target_views.clear();
    for (size_t i = 0; i < n; i++) {
        if (auto record = descriptor::descriptor_rtv_record(handles[i])) {
            target_views.push_back(*record);
        } else {
            const uint64_t h = handles[i];
            VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET, "render target: no recorded view handle={:#x}", h));
        }
    }
    depth_view = descriptor::descriptor_dsv_record(d);
    if (depth_view && resource::resource_depth_and_unordered(static_cast<const Object*>(depth_view->resource)))
        resource::DEPTH_UNORDERED[1].fetch_add(1, RELAXED);
    note_surfaces();
    targets_viewed(list);
}

// The targets the title set last, set on `list`: host views of the views its
// handles named then.
void State::targets_viewed(const HostList& list) {
    if (!resource::host_device()) return;
#ifdef VICIOUS_DIAGNOSTICS
    CELLS_READ = CellsRead{};
#endif
    targets_noted.reset();
    targets.clear();
    std::vector<D3D12_CPU_DESCRIPTOR_HANDLE> rtvs = std::move(scratch.rtvs);
    rtvs.clear();
    for (const auto& record : target_views) {
        const Object* resource = static_cast<const Object*>(record.resource);
        ID3D12Resource* const* texture = resource::resource_host_resource(resource);
        if (!texture || !*texture) {
            // A typed null view (or a target without a host copy) still takes
            // its slot: left out, the next live target would move into it and
            // the pixel shader's outputs reach the wrong targets.
            // shortcut: a view without a description or a format has no null
            // view to stand for it and is left out, as before.
            auto desc = record.target_desc();
            if (desc && desc->Format != 0 && desc->ViewDimension != 0)
                rtvs.push_back(D3D12_CPU_DESCRIPTOR_HANDLE{vicious_gpu_host_rtv(uint32_t(rtvs.size()), nullptr, &*desc, 0)});
            continue;
        }
        targets.push_back(reinterpret_cast<size_t>(record.resource));
#ifdef VICIOUS_DIAGNOSTICS
        vicious_gpu_capture_note_target(record.resource);
#endif
        auto desc = record.target_desc();
        rtvs.push_back(D3D12_CPU_DESCRIPTOR_HANDLE{
            vicious_gpu_host_rtv(uint32_t(rtvs.size()), *texture, desc ? &*desc : nullptr, list.id())});
    }
    depth = 0;
    depth_state = DEPTH_WRITE;
    std::optional<D3D12_CPU_DESCRIPTOR_HANDLE> dsv;
    if (depth_view) {
        ID3D12Resource* const* texture = resource::resource_host_resource(static_cast<const Object*>(depth_view->resource));
        if (texture && *texture) {
            depth = reinterpret_cast<size_t>(depth_view->resource);
            auto desc = depth_view->depth_desc();
            depth_state = draw::depth_state(*texture, desc ? &*desc : nullptr);
#ifdef VICIOUS_DIAGNOSTICS
            vicious_gpu_capture_note_target(depth_view->resource);
#endif
            dsv = D3D12_CPU_DESCRIPTOR_HANDLE{vicious_gpu_host_dsv(*texture, desc ? &*desc : nullptr, list.id())};
        }
    }
    uint64_t key = uint64_t(depth);
    for (size_t t : targets) key = std::rotl(key, 17) ^ uint64_t(t);
    targets_key = key << 2 | 2;
    list.list->OMSetRenderTargets(UINT(rtvs.size()), rtvs.empty() ? nullptr : rtvs.data(), FALSE,
                                  dsv ? &*dsv : nullptr);
    scratch.rtvs = std::move(rtvs);
}

// The bound targets for a zone's name (cardzones): the size of the
// first one's texture (the depth texture's with none), and how many there
// are.
std::string State::targets_name() const {
    const size_t first = !targets.empty() ? targets.front() : depth;
    ID3D12Resource* const* texture = first ? resource::resource_host_resource(obj(first)) : nullptr;
    if (!texture || !*texture) return "draws, no target";
    const D3D12_RESOURCE_DESC desc = (*texture)->GetDesc();
    const char* with_depth = depth != 0 ? " and depth" : "";
    switch (targets.size()) {
        case 0: return std::format("draws {}x{}, depth only", desc.Width, desc.Height);
        case 1: return std::format("draws {}x{}, 1 target{}", desc.Width, desc.Height, with_depth);
        default: return std::format("draws {}x{}, {} targets{}", desc.Width, desc.Height, targets.size(), with_depth);
    }
}

// Viewports, scissors, the blend factor and the stencil reference: set on
// the host list at once, and kept for `replay`.
// Whether the list has the state `bit` names as asked already: not sent
// again then.
bool State::fixed_kept(const HostList& list, uint8_t bit, bool same) const {
    if (sent_list != list.list) {
        sent_list = list.list;
        sent_known = 0;
    }
    if (same && (sent_known & bit)) return true;
    sent_known |= bit;
    return false;
}

void State::set_viewports(const HostList& list, const D3D12_VIEWPORT* v, size_t n) {
    const bool same = viewports.size() == n && (n == 0 || std::memcmp(viewports.data(), v, n * sizeof *v) == 0);
    if (fixed_kept(list, SENT_VIEWPORTS, same)) return;
    viewports.assign(v, v + n);
    draw::viewports(list, v, n);
}

void State::set_scissors(const HostList& list, const D3D12_RECT* rects, size_t n) {
    const bool same = scissors.size() == n && (n == 0 || std::memcmp(scissors.data(), rects, n * sizeof *rects) == 0);
    if (fixed_kept(list, SENT_SCISSORS, same)) return;
    scissors.assign(rects, rects + n);
    draw::scissors(list, rects, n);
}

void State::set_blend_factor(const HostList& list, const float* factor) {
    const bool same = factor ? blend && std::memcmp(blend->data(), factor, sizeof(float) * 4) == 0 : !blend;
    if (fixed_kept(list, SENT_BLEND, same)) return;
    if (factor)
        blend = std::array<float, 4>{factor[0], factor[1], factor[2], factor[3]};
    else
        blend.reset();
    draw::blend_factor(list, factor);
}

void State::set_stencil_ref(const HostList& list, uint32_t reference) {
    if (fixed_kept(list, SENT_STENCIL, stencil && *stencil == reference)) return;
    stencil = reference;
    draw::stencil_ref(list, reference);
}

void State::set_depth_bounds(const HostList& list, float min, float max) {
    const std::array<float, 2> bounds{min, max};
    if (fixed_kept(list, SENT_DEPTH_BOUNDS, depth_bounds && std::memcmp(depth_bounds->data(), bounds.data(), sizeof bounds) == 0))
        return;
    depth_bounds = bounds;
    draw::depth_bounds(list, min, max);
}

// Work of the layer's recorded on the host list set its own compute root
// signature and pipeline (rt): the next dispatch sets the title's
// again.
void State::host_compute_lost() {
    host_pipeline = 0;
    host_roots[1] = 0;
}

// `list` is a new host list that continues the title's list (it was cut at a
// wait for a memory value, list::cut): a new host list has nothing
// set, so what the title set so far is set again. The pipeline, the root
// signatures and the heaps are set by the next draw or dispatch; root
// arguments, vertex and index buffers are set by every draw anyway. The
// dynamic descriptor slots and the lists that name them stay: the parts
// before the cut have not run yet, and they are given back when the title's
// list has run or is reset.
void State::replay(const HostList& list) {
    clean = false;
    vicious_gpu_draw_zone_own(list.host, VICIOUS_DRAW_ZONE_START);
    part++;
    for (auto& b : upload_blocks) b.copy.reset();
    set_again(list);
}

// Something not of ours recorded into `list` and left it in a state of its
// own (NGX, dlss): as for a new list, the next draw or dispatch sets
// the heaps, root signatures and pipeline, and the fixed-function state the
// title set is set again.
void State::after_foreign(const HostList& list) { set_again(list); }

// The host list has none of the state the title set: the pipeline, root
// signatures and heaps are set by the next bind, the rest here.
void State::set_again(const HostList& list) {
    host_pipeline = 0;
    host_roots = {};
    host_heaps = {};
    inputs_lost();
    // Everything set again below: nothing of it counts as on the list yet.
    sent_list = list.list;
    sent_known = 0;
    // A compute list takes none of the graphics state below (targets,
    // viewports, scissors, blend factor, stencil reference, depth bounds,
    // topology): the title's compute lists on the host's compute queue
    // (VICIOUS_COMPUTE_QUEUE=compute). The values stay kept for the next
    // graphics list.
    if (list.list && list.list->GetType() != D3D12_COMMAND_LIST_TYPE_DIRECT) return;
    if (topology_set) set_topology(list, topology);
    if (targets_set) {
        targets_viewed(list);
    } else {
        // The title set none: none of ours stays set (the depth target of the
        // pass that draws a twin into its depth plane).
        list.list->OMSetRenderTargets(0, nullptr, FALSE, nullptr);
    }
    if (!viewports.empty()) {
        draw::viewports(list, viewports.data(), viewports.size());
        sent_known |= SENT_VIEWPORTS;
    }
    if (!scissors.empty()) {
        std::vector<D3D12_RECT> rects = std::move(scissors);
        set_scissors(list, rects.data(), rects.size());
    }
    if (blend) {
        draw::blend_factor(list, blend->data());
        sent_known |= SENT_BLEND;
    }
    if (stencil) {
        draw::stencil_ref(list, *stencil);
        sent_known |= SENT_STENCIL;
    }
    if (depth_bounds) {
        draw::depth_bounds(list, (*depth_bounds)[0], (*depth_bounds)[1]);
        sent_known |= SENT_DEPTH_BOUNDS;
    }
}

// The user-data value of a root argument, as translated shaders read it: a
// table's byte offset in its heap, a constant's value.
uint32_t State::user_value(bool c, uint8_t slot, uint32_t root, uint32_t dword) const {
    const auto& rs = roots_ref(c);
    const Root* r = slot < rs.size() ? &rs[slot] : nullptr;
    if (r && r->kind == Root::Kind::Table && root == 2) {
        if (descriptor::Heap* heap = heap_of(r->a)) return uint32_t(r->a - heap->start);
        const uint64_t handle = r->a;
        VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET, "descriptor table: outside the bound heaps, read as 0 handle={:#x}", handle));
        return 0;
    }
    if (r && r->kind == Root::Kind::Constants && root == 0) return dword < r->words.size() ? r->words[dword] : 0;
    // The host's own (`host_word`): no root argument.
    if (root >= 6) return 0;
    VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET,
                           "root argument: a shader reads one the title did not set, it reads 0 slot={} root={}", slot,
                           root_name(root)));
    return 0;
}

// The title address of the ray-tracing structure the view at dword `dword` of
// the descriptor table of root parameter `slot` names.
std::optional<uint64_t> State::structure_view_address(bool c, uint8_t slot, uint32_t dword) const {
    auto view = table_view(c, slot, dword);
    if (!view) return std::nullopt;
    return structure_view(*view);
}

// A user-data dword the host computes for a translated shader
// (USER_MEMORY_BASE, USER_VIEW_ADDRESS...).
uint32_t State::host_word(bool c, uint32_t kind, uint8_t slot, uint32_t dword, const Ready* memory) const {
    namespace emit = vicious::shader::emit;
    // Set between the parts of a large dispatch (`group_base`).
    if (kind == emit::USER_GROUP_BASE) return 0;
    // Added to every user-data row on NVIDIA (USER_ZERO).
    if (kind == emit::USER_ZERO) return 0;
    // The pixels of the quad the draw enables (`quad_pipeline`).
    if (kind == emit::USER_QUAD_MASK) return quad_bits;
    if (kind == emit::USER_MEMORY_BASE) return memory ? memory->base : 0;
    if (kind == emit::USER_VIEW_BIAS) {
        // (`view_bias`; a bind takes it with the list's memo, `bind`.)
        return view_bias(roots_ref(c), upload_blocks, slot, nullptr);
    }
    if (kind - emit::sites::USER_RTAS < uint32_t(emit::sites::RTAS_VIEWS)) {
        // The host structure view a ray query traces (`bind` binds it); the
        // shader does not read the dword.
        return 0;
    }
    if (kind != emit::USER_VIEW_ADDRESS && kind != emit::USER_VIEW_ADDRESS + 1) {
        VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET, "host value: a shader reads one this build does not know, it reads 0 kind={}", kind));
        return 0;
    }
    // The title address of the buffer view at that dword of the table, or of
    // the ray-tracing structure a view names (the passes that walk structures
    // read the view's address dwords as numbers).
    const std::optional<descriptor::View> view = table_view(c, slot, dword);
    uint64_t address = 0;
    if (view) {
        if (auto range = descriptor::host_buffer_range(*view))
            address = range->first;
        else if (auto at = structure_view(*view))
            address = *at;
    }
    if (address == 0) {
        VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET,
                               "buffer view address: a shader takes it of a view that is not there, it reads 0 slot={} "
                               "dword={} view={}",
                               slot, dword, view ? "Some(..)" : "None"));
    }
    return kind == emit::USER_VIEW_ADDRESS ? uint32_t(address) : uint32_t(address >> 32);
}

// For a shader that reads title memory by address (memory): its
// directory, fault notes and view slots, with the pages of the root views the
// list has set made ready.
std::optional<Ready> State::memory_ready(const HostList& list, bool c, bool writes) {
    if (heaps[0] == 0) return std::nullopt;
    descriptor::HostHeap* heap = descriptor::descriptor_heap(obj(heaps[0])).host();
    if (!heap) return std::nullopt;
    std::vector<uint64_t> addresses = std::move(scratch.addresses);
    std::vector<uint32_t> constants = std::move(scratch.constants);
    addresses.clear();
    constants.clear();
    for (const auto& r : roots_ref(c)) {
        if (r.kind == Root::Kind::View)
            addresses.push_back(r.a);
        else if (r.kind == Root::Kind::Constants)
            constants.insert(constants.end(), r.words.begin(), r.words.end());
    }
    vicious_gpu_byaddr_ready_out out{};
    const bool ok = vicious_gpu_byaddr_ready(list.host, heap, addresses.data(), addresses.size(), constants.data(),
                                             constants.size(), writes ? 1 : 0, &out) != 0;
    scratch.addresses = std::move(addresses);
    scratch.constants = std::move(constants);
    if (!ok) return std::nullopt;
    return Ready{out.directory, out.faults, out.base};
}

// The bound heap holding `handle`.
descriptor::Heap* State::heap_of(uint64_t handle) const {
    for (size_t h : heaps) {
        if (h == 0) continue;
        descriptor::Heap& heap = descriptor::descriptor_heap(obj(h));
        if (heap.index(handle)) return &heap;
    }
    return nullptr;
}

// Brings the host list up to date for a draw; false if the draw cannot run
// on the host.
bool State::prepare(const HostList& list, bool indexed) { return prepare_for(list, indexed, false); }

// As `prepare`, for draws (`mesh` false) or mesh dispatches.
bool State::prepare_for(const HostList& list, bool indexed, bool mesh) {
    const HostPipeline* found = pipeline::pipeline_host_pipeline(obj(pipeline));
    if (!found) return false;
    if (found->compute || found->mesh != mesh) {
        VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET,
                               "draw: a draw or mesh dispatch with another kind of pipeline is dropped mesh={}", mesh));
        return false;
    }
    if (found->rects && topology != RECTANGLES) {
        // Its geometry stage would turn each triangle into a rectangle.
        VICIOUS_DRAW_ONCE(logf(Level::Warn, TARGET, "rectangle pipeline: drawn with another topology"));
    }
    const HostPipeline& p = quad_pipeline(*found);
    if (!bind(list, p, false)) return false;
    if (!input_buffers(list, p.slots, indexed)) return false;
    targets_used(list);
#ifdef VICIOUS_DIAGNOSTICS
    {
        uint64_t key = 0xcbf29ce484222325ull;
        auto mix = [&](uint64_t v) {
            for (int i = 0; i < 8; i++) {
                key ^= (v >> (8 * i)) & 0xff;
                key *= 0x100000001b3ull;
            }
        };
        mix(target_handles.size());
        for (uint64_t h : target_handles) mix(h);
        mix(depth_handle);
        commands::barriers_drawn(list, key);
        diag::flicker_draw(list.id(), &p, p.name);
    }
#endif
    // VICIOUS_PLACE_LINE: a draw whose bindings are set.
    mirror::placeline_drawn();
    return true;
}

// The vertex buffers the pipeline's input layout reads (`slots`) and, for an
// indexed draw, the index buffer, on the host list, each brought up to date
// when the list is submitted. Only a buffer the title set to another, or whose
// host copy may have moved since (`InputKey`), is looked up again, and only a
// view the host list does not have is set; the others note their use of the
// copies. False if the index buffer has no host copy (the draw is dropped).
bool State::input_buffers(const HostList& list, uint32_t slots, bool indexed) {
    ID3D12GraphicsCommandList* l = list.list;
    const auto used = [&](const InputCopy& c, mirror::Who who) {
        if (c.shadow) shadow_used_by(list, c.shadow.get(), c.address, c.len, ask_sized(who, c.len));
    };
    // Before the finds: a change they do not see moves the count after.
    const InputKey now{list_refresh_key(list), descriptor::stage_buffers_seq(), mirror::frame_current()};
    if (vertex_key != now) {
        vertex_key = now;
        vertex_found = 0;
    }
    for (uint32_t left = slots & vertex_found; left != 0; left &= left - 1)
        used(vertex_copies[std::countr_zero(left)], mirror::Who::Vertex);
    uint32_t anew = 0;  // the slots whose view the list does not have
    for (uint32_t left = slots & ~vertex_found; left != 0; left &= left - 1) {
        const uint32_t slot = uint32_t(std::countr_zero(left)), bit = 1u << slot;
        const VertexView v = vertex[slot];
        D3D12_VERTEX_BUFFER_VIEW view{};
        mirror::ShadowRef shadow;
        if (v.address != 0 && v.size != 0) shadow = memo.find(v.address, v.size, Asker::Vertex);
        if (shadow) {
            shadow_refresh(list, shadow.get(), v.address, v.size, ask_sized(mirror::Who::Vertex, v.size));
            view = D3D12_VERTEX_BUFFER_VIEW{shadow->gpu(v.address), v.size, v.stride};
        }
        // (One without a host copy is asked again by the next draw.)
        if (shadow || v.address == 0 || v.size == 0) vertex_found |= bit;
        vertex_copies[slot] = InputCopy{std::move(shadow), v.address, v.size};
        if ((vertex_known & bit) != 0 && std::memcmp(&vertex_views[slot], &view, sizeof view) == 0) continue;
        vertex_views[slot] = view;
        vertex_known |= bit;
        anew |= bit;
    }
    if (anew != 0) {
        // One call from the first to the last of them; what lies between and
        // is not known is set to none.
        const uint32_t from = uint32_t(std::countr_zero(anew)), to = 32 - uint32_t(std::countl_zero(anew));
        for (uint32_t slot = from; slot < to; slot++) {
            if ((vertex_known & (1u << slot)) == 0) vertex_views[slot] = {};
            vertex_known |= 1u << slot;
        }
        l->IASetVertexBuffers(from, to - from, &vertex_views[from]);
    }
    bool index_set = false;
    if (indexed && index_key == now) {
        used(index_copy, mirror::Who::Index);
    } else if (indexed) {
        index_key.reset();
        mirror::ShadowRef shadow = memo.find(index.address, index.size, Asker::Index);
        if (!shadow) return false;
        shadow_refresh(list, shadow.get(), index.address, index.size, ask_sized(mirror::Who::Index, index.size));
        const D3D12_INDEX_BUFFER_VIEW view{shadow->gpu(index.address), index.size, DXGI_FORMAT(index.format)};
        index_set = !index_view || std::memcmp(&*index_view, &view, sizeof view) != 0;
        if (index_set) l->IASetIndexBuffer(&view);
        index_view = view;
        index_copy = InputCopy{std::move(shadow), index.address, index.size};
        index_key = now;
    }
#ifdef VICIOUS_DIAGNOSTICS
    INPUT_SETS[anew == 0 && !index_set ? 1 : 0].fetch_add(1, RELAXED);
#endif
    return true;
}

// The render targets and the depth texture noted as the draw uses them
// (`HostList::uses`: the title's barriers have them in the layouts it needs),
// unless the list's last uses are as the last note of these targets left
// them.
void State::targets_used(const HostList& list) {
    constexpr uint32_t RENDER_TARGET = 0x4;
    const uint32_t ds = depth == 0 ? 0 : depth_state;
    if (targets_noted && targets_noted->first == list_uses_key(list) && targets_noted->second == ds) {
#ifdef VICIOUS_DIAGNOSTICS
        descriptor::drawstat::add(descriptor::drawstat::TARGETS_SKIPPED, 1);
        if (descriptor::drawstat::sampled()) check_targets(list, RENDER_TARGET, ds);
#endif
        return;
    }
    auto uses = [&](size_t t, uint32_t state) {
        if (auto made = resource::resource_host_side(obj(t))) list_uses(list, t, made->host.get(), state);
    };
    for (size_t t : targets) uses(t, RENDER_TARGET);
    if (depth != 0) uses(depth, ds);
    targets_noted = std::make_pair(list_uses_key(list), ds);
#ifdef VICIOUS_DIAGNOSTICS
    descriptor::drawstat::add(descriptor::drawstat::TARGETS_NOTED, 1);
#endif
}

#ifdef VICIOUS_DIAGNOSTICS
// At skipped notes: each target and the depth texture looked up in the list's
// last uses; one whose last use is another than the draw's counted, the first
// 16 said.
void State::check_targets(const HostList& list, uint32_t target_state, uint32_t ds) const {
    namespace dst = descriptor::drawstat;
    std::vector<std::pair<size_t, uint32_t>> wanted;
    for (size_t t : targets) wanted.emplace_back(t, target_state);
    if (depth != 0) wanted.emplace_back(depth, ds);
    for (const auto& [t, state] : wanted) {
        resource::HostRef copy = resource::resource_host_copy_made(obj(t));
        if (!copy) continue;
        dst::add(dst::TARGETS_COMPARED, 1);
        const uint32_t want = host_use_class(host_legal_for(copy->flags, state));
        const std::optional<uint32_t> found = list_last_use(list, copy.get());
        if (found == want) continue;
        dst::add(dst::TARGETS_DIFFERENT, 1);
        static std::atomic<uint64_t> said{0};
        if (said.fetch_add(1, RELAXED) < 16) {
            const auto key = list_uses_key(list);
            logf(Level::Warn, TARGET,
                 "bind path check: a draw skipped the note of its targets with a target last used otherwise (the "
                 "first 16 are said) texture={:#x} wanted={:#x} found={} key=({}, {})",
                 t, want, found ? std::format("Some({})", *found) : std::string("None"), key.first, key.second);
        }
    }
}
#endif

}  // namespace vicious::gpu::draw

// Host ray tracing: what the host side needs, made once; the positions' pool;
// the counts (rt.h, retranslated; rt.h says what the module does).
#include "gpu/rt/rt.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <format>
#include <mutex>
#include <unordered_map>

#include "bridge/gpu.h"
#include "bridge/gpumem.h"
#include "gpu/host/sidecar.h"
#include "gpu/memory/shared.h"
#include "gpu/rt/buildq.h"
#include "gpu/rt/bvh.h"

namespace vicious::gpu::rt {




std::string trimmed(std::string v) {
    while (!v.empty() && isspace(uint8_t(v.back()))) v.pop_back();
    size_t from = 0;
    while (from < v.size() && isspace(uint8_t(v[from]))) from++;
    return v.substr(from);
}

std::optional<uint64_t> parse_u64(std::string_view text) {
    if (!text.empty() && text.front() == '+') text.remove_prefix(1);
    if (text.empty()) return std::nullopt;
    uint64_t value = 0;
    for (char c : text) {
        if (c < '0' || c > '9') return std::nullopt;
        const uint64_t digit = uint64_t(c - '0');
        if (value > (UINT64_MAX - digit) / 10) return std::nullopt;
        value = value * 10 + digit;
    }
    return value;
}

// ---- the reserved buffers ----

std::shared_ptr<Sparse> Sparse::make(uint64_t size, uint64_t chunk, D3D12_RESOURCE_STATES state, Class cls) {
    uint64_t id = 0;
    void* resource = nullptr;
    uint64_t width = 0;
    const int32_t made =
        vicious_gpu_sparse_new(size, chunk, int32_t(state), size_t(cls), &id, &resource, &width);
    if (made == 0 || resource == nullptr) return nullptr;
    // (the call's reference is ours)
    return std::make_shared<Sparse>(id, Com<ID3D12Resource>(static_cast<ID3D12Resource*>(resource)));
}

Sparse::~Sparse() { vicious_gpu_sparse_drop(id_); }

std::unique_ptr<Span> Span::of(const std::shared_ptr<Sparse>& sparse, uint64_t at, uint64_t len) {
    uint32_t first = 0;
    uint32_t last = 0;
    if (vicious_gpu_sparse_span(sparse->id(), at, len, &first, &last) == 0) return nullptr;
    return std::make_unique<Span>(sparse, first, last);
}

Span::~Span() { vicious_gpu_sparse_release(sparse_->id(), first_, last_); }

std::array<uint64_t, 9> sparse_counts(Class cls) {
    std::array<uint64_t, 9> n{};
    vicious_gpu_sparse_counts(size_t(cls), n.data());
    return n;
}

// ---- the switches' lines ----

namespace {

// The pool's size, VICIOUS_RT_POSITIONS_MB (MiB, 1 to 4095: a pool offset is a
// dword), default POOL_MB. The triangles alive are not known before a run
// counts them; the report says the pool's most used.
uint64_t pool_bytes() {
    uint64_t mb = POOL_MB;
    if (const std::optional<uint64_t> v = parse_u64(trimmed(env("VICIOUS_RT_POSITIONS_MB")));
        v && *v >= 1 && *v < 4096)
        mb = *v;
    return mb << 20;
}

}  // namespace

std::optional<size_t> instances_view(uint8_t slot) {
    if (slot < SLOT_INSTANCES) return std::nullopt;
    const uint8_t k = uint8_t(slot - SLOT_INSTANCES);
    if (k >= shader::emit::sites::RTAS_VIEWS) return std::nullopt;
    return size_t(k);
}

bool is_positions_slot(uint8_t slot) { return slot == SLOT_POOL || instances_view(slot).has_value(); }

// ---- the counts ----

std::atomic<uint64_t> TIER{0};
std::atomic<uint64_t> C[C_ALL] = {};
std::atomic<uint64_t> MET_AT_OPEN{0};
std::atomic<uint64_t> P[PROGRAMS][4] = {};
std::atomic<uint64_t> SCRATCH_MOST{0};
std::atomic<uint64_t> POS[10] = {};

namespace {

#ifdef VICIOUS_DIAGNOSTICS
// (never destroyed: the process's end lets nothing go)
host::Locked<std::vector<std::pair<std::string, std::array<uint64_t, 3>>>>& DECLARED =
    *new host::Locked<std::vector<std::pair<std::string, std::array<uint64_t, 3>>>>();
#endif

}  // namespace

#ifdef VICIOUS_DIAGNOSTICS
host::Locked<std::vector<std::pair<std::string, std::array<uint64_t, 3>>>>::Guard declared() {
    return DECLARED.lock();
}
#endif

const char* refusal_name(Refusal r) {
    switch (r) {
        case Refusal::VertexFormat: return "vertex format";
        case Refusal::IndexFormat: return "index format";
        case Refusal::Alignment: return "alignment";
        case Refusal::NoCopy: return "no host copy";
        case Refusal::Procedural: return "procedural";
        case Refusal::Layout: return "array of pointers";
        case Refusal::Unreadable: return "unreadable";
        case Refusal::Header: return "format 16 header";
    }
    return "unreadable";
}

void refused(Refusal r) { add(C_REFUSED + size_t(r)); }
void zero(Refusal r) { add(C_PREBUILD_ZERO + size_t(r)); }

std::optional<size_t> program_of(std::string_view hash) {
    if (hash.empty() || hash.size() > 16) return std::nullopt;
    uint64_t h = 0;
    for (char c : hash) {
        uint64_t d = 0;
        if (c >= '0' && c <= '9')
            d = uint64_t(c - '0');
        else if (c >= 'a' && c <= 'f')
            d = uint64_t(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F')
            d = uint64_t(c - 'A' + 10);
        else
            return std::nullopt;
        h = (h << 4) | d;
    }
    return shader::emit::sites::program(h);
}

void count(std::string_view hash, size_t what) {
    if (const std::optional<size_t> k = program_of(hash); k && *k < PROGRAMS) {
        P[*k][what].fetch_add(1, std::memory_order_relaxed);
        return;
    }
#ifdef VICIOUS_DIAGNOSTICS
    if (what < 3) {
        auto d = DECLARED.lock();
        auto e = std::find_if(d->begin(), d->end(), [&](const auto& x) { return x.first == hash; });
        if (e != d->end()) {
            e->second[what] += 1;
        } else {
            std::array<uint64_t, 3> n{};
            n[what] = 1;
            d->emplace_back(std::string(hash), n);
        }
    }
#endif
}

// ---- the pool ----

std::optional<uint64_t> Runs::take(uint64_t len) {
    auto e = std::find_if(free.begin(), free.end(), [&](const auto& r) { return r.second >= len; });
    if (e == free.end()) return std::nullopt;
    const uint64_t at = e->first;
    const uint64_t left = e->second;
    free.erase(e);
    if (left > len) free.emplace(at + len, left - len);
    return at;
}

void Runs::give(uint64_t at, uint64_t len) {
    uint64_t from = at;
    uint64_t n = len;
    auto after = free.lower_bound(at);
    if (after != free.begin()) {
        auto before = std::prev(after);
        if (before->first + before->second == at) {
            from = before->first;
            n += before->second;
            free.erase(before);
        }
    }
    if (auto next = free.find(at + len); next != free.end()) {
        n += next->second;
        free.erase(next);
    }
    free.emplace(from, n);
}

namespace {

host::Locked<std::optional<Pool>>& POOL = *new host::Locked<std::optional<Pool>>();

// The first free range of `len` bytes (a multiple of 16).
std::shared_ptr<Range> pool_take(Pool& p, uint64_t len, uint64_t triangles, bool array) {
    const std::optional<uint64_t> at = p.free.take(len);
    if (!at) return nullptr;
    p.used += len;
    p.most = std::max(p.most, p.used);
    if (array) {
        p.arrays += 1;
        p.array_bytes += len;
    } else {
        p.copies += 1;
        p.copy_bytes += len;
        p.triangles += triangles;
    }
    return std::make_shared<Range>(*at, len, triangles, array);
}

std::shared_ptr<Range> allocate_once(uint64_t len, uint64_t triangles, bool array) {
    len = (std::max<uint64_t>(len, 16) + 15) / 16 * 16;
    std::shared_ptr<Range> r;
    std::shared_ptr<Sparse> sparse;
    {
        auto p = POOL.lock();
        if (!p->has_value()) return nullptr;
        r = pool_take(**p, len, triangles, array);
        sparse = (*p)->sparse;
    }
    // (a range refused here drops, outside the pool's lock, and gives its
    // bytes back)
    if (r && sparse) {
        r->span = Span::of(sparse, r->at, r->len);
        if (!r->span) r.reset();
    }
    if (!r) POS[array ? X_ARRAYS_REFUSED : X_REFUSED].fetch_add(1, std::memory_order_relaxed);
    return r;
}

}  // namespace

Range::~Range() {
    auto p = POOL.lock();
    if (!p->has_value()) return;
    Pool& pool = **p;
    pool.free.give(at, len);
    pool.used -= len;
    if (array) {
        pool.arrays -= 1;
        pool.array_bytes -= len;
    } else {
        pool.copies -= 1;
        pool.copy_bytes -= len;
        pool.triangles -= triangles;
    }
    // (the span goes after the pool's lock: the reserved pool's lock comes
    // after this module's)
    std::unique_ptr<Span> s = std::move(span);
    p.unlock();
}

host::Locked<std::optional<Pool>>::Guard ranges() { return POOL.lock(); }

std::shared_ptr<Range> allocate(uint64_t len, uint64_t triangles, bool array) {
    // (VICIOUS_RT_STRUCT_CACHE=1: without room, what the cache keeps goes
    // first, and the ask is made again)
    std::shared_ptr<Range> r = allocate_once(len, triangles, array);
    if (!r && cache::relieve()) r = allocate_once(len, triangles, array);
    return r;
}

uint32_t triangles_of(const D3D12_RAYTRACING_GEOMETRY_DESC& d) {
    // (triangle descriptions: `geometry` makes only those)
    const D3D12_RAYTRACING_GEOMETRY_TRIANGLES_DESC& t = d.Triangles;
    if (t.VertexCount == 0 || t.VertexBuffer.StartAddress == 0) return 0;
    if (t.IndexFormat == DXGI_FORMAT_UNKNOWN) return t.VertexCount / 3;
    return t.IndexCount / 3;
}

std::pair<uint64_t, uint64_t> copy_len(std::span<const D3D12_RAYTRACING_GEOMETRY_DESC> geometries) {
    uint64_t triangles = 0;
    for (const auto& g : geometries) triangles += triangles_of(g);
    return {4 * (uint64_t(geometries.size()) + 2) + 36 * triangles, triangles};
}

// ---- buffers ----

// Whether ray-tracing structures are asked of the host's residency at high
// (`VICIOUS_RT_RESIDENCY`, on unless 0).
bool structures_resident_on() {
    static const bool ON = trimmed(env("VICIOUS_RT_RESIDENCY")) != "0";
    return ON;
}

Com<ID3D12Resource> buffer(uint64_t size, D3D12_RESOURCE_STATES state, std::string_view what, Here at) {
    const host::Host* h = host::host();
    if (!h) return {};
    const uint64_t width = (std::max<uint64_t>(size, 256) + 255) / 256 * 256;
    // A piece of a heap of ours (heaps.cpp): a build writes its structure and
    // uses its scratch as it likes, and the decoded inputs and instance arrays
    // are written before the build reads them.
    const std::string_view file = at.file_name();
    if (ID3D12Resource* made = memory::heaps_buffer(h->device.get(), memory::HeapKind::Card, memory::Pool::RayTracing,
                                                    width, state, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                                                    file.data(), file.size(), at.line())) {
        Com<ID3D12Resource> b(made);
        host::note_buffer(what, b.get(), size);
        return b;
    }
    vicious_gpu_made_at(what.data(), what.size(), file.data(), file.size(), at.line(), size);
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = width;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.SampleDesc = {1, 0};
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    ID3D12Resource* made = nullptr;
    const HRESULT hr = h->device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr,
                                                          __uuidof(ID3D12Resource), reinterpret_cast<void**>(&made));
    if (SUCCEEDED(hr) && made) {
        Com<ID3D12Resource> b(made);
        memory::committed(memory::Pool::RayTracing, heap, b.get());
        host::note_buffer(what, b.get(), size);
        // Structures resident first, as in a heap of ours (VICIOUS_RT_RESIDENCY).
        if (state == D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE && structures_resident_on()) {
            Com<ID3D12Device1> device1;
            if (SUCCEEDED(h->device->QueryInterface(IID_PPV_ARGS(device1.put())))) {
                ID3D12Pageable* pageable = b.get();
                const D3D12_RESIDENCY_PRIORITY high = D3D12_RESIDENCY_PRIORITY_HIGH;
                device1->SetResidencyPriority(1, &pageable, &high);
            }
        }
        return b;
    }
    add(C_NO_MEMORY);
    logf(Level::Warn, TARGET, "host ray tracing: no buffer error={} size={}", host::error_text(hr), size);
    return {};
}

namespace {

// Spare transient buffers (at most 32, 64 MiB).
struct TransientSpares {
    std::vector<Transient> spare;
    uint64_t bytes = 0;
};
host::Locked<TransientSpares>& TRANSIENT_SPARES = *new host::Locked<TransientSpares>();
constexpr size_t TRANSIENT_MOST = 32;
constexpr uint64_t TRANSIENT_BYTES = 64ull << 20;

void give_back(Transient* t) {
    {
        auto s = TRANSIENT_SPARES.lock();
        if (s->spare.size() < TRANSIENT_MOST && s->bytes + t->cap <= TRANSIENT_BYTES) {
            s->bytes += t->cap;
            s->spare.push_back(std::move(*t));
        }
    }
    delete t;
}

}  // namespace

namespace {

struct ShapeHash {
    size_t operator()(const std::vector<uint64_t>& k) const noexcept {
        uint64_t h = 0;
        for (const uint64_t w : k) h = ((h << 5) | (h >> 59) ^ w) * 0x517cc1b727220a95ull;
        return size_t(h);
    }
};

struct Memo {
    std::unordered_map<std::vector<uint64_t>, std::array<uint64_t, 3>, ShapeHash> answers;
    bool full = false;
};
host::Locked<Memo>& MEMO = *new host::Locked<Memo>();
constexpr size_t MEMO_MOST = size_t(1) << 15;
// The device's prebuild answers asked so far (shapes not kept, or new).
std::atomic<uint64_t> PREBUILD_ASKS{0};

// The shape of `in`, all the prebuild reads but the addresses' values (only
// whether each is set), false where it cannot be told (another layout, not
// triangles).
bool shape_of(const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS& in, std::vector<uint64_t>& k) {
    k.clear();
    if (in.DescsLayout != D3D12_ELEMENTS_LAYOUT_ARRAY) return false;
    const uint64_t head = (uint64_t(uint32_t(in.Type)) << 32) | uint32_t(in.Flags);
    if (in.Type == D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL) {
        k.push_back(head);
        k.push_back((uint64_t(in.NumDescs) << 1) | (in.InstanceDescs != 0 ? 1 : 0));
        return true;
    }
    if (in.NumDescs > 0 && !in.pGeometryDescs) return false;
    k.reserve(2 + 4 * size_t(in.NumDescs));
    k.push_back(head);
    k.push_back(uint64_t(in.NumDescs) << 1);
    for (uint32_t i = 0; i < in.NumDescs; ++i) {
        const D3D12_RAYTRACING_GEOMETRY_DESC& g = in.pGeometryDescs[i];
        if (g.Type != D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES) return false;
        const D3D12_RAYTRACING_GEOMETRY_TRIANGLES_DESC& t = g.Triangles;
        k.push_back((uint64_t(uint32_t(g.Flags)) << 32) | (uint64_t(t.Transform3x4 != 0) << 2) |
                    (uint64_t(t.IndexBuffer != 0) << 1) | uint64_t(t.VertexBuffer.StartAddress != 0));
        k.push_back((uint64_t(uint32_t(t.IndexFormat)) << 32) | uint32_t(t.VertexFormat));
        k.push_back((uint64_t(t.IndexCount) << 32) | t.VertexCount);
        k.push_back(t.VertexBuffer.StrideInBytes);
    }
    return true;
}

}  // namespace

void prebuild_info(ID3D12Device5* device, const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS& in,
                   D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO* info) {
    static const bool on = trimmed(env("VICIOUS_RT_PREBUILD_MEMO")) != "0";
    thread_local std::vector<uint64_t> key;
    const bool keyed = on && shape_of(in, key);
    if (keyed) {
        auto m = MEMO.lock();
        if (!m->full)
            if (auto e = m->answers.find(key); e != m->answers.end()) {
                info->ResultDataMaxSizeInBytes = e->second[0];
                info->ScratchDataSizeInBytes = e->second[1];
                info->UpdateScratchDataSizeInBytes = e->second[2];
                return;
            }
    }
    device->GetRaytracingAccelerationStructurePrebuildInfo(&in, info);
    PREBUILD_ASKS.fetch_add(1, std::memory_order_relaxed);
    if (!keyed) return;
    bool now_full = false;
    {
        auto m = MEMO.lock();
        if (m->full) return;
        if (m->answers.size() >= MEMO_MOST) {
            m->full = true;
            m->answers = {};
            now_full = true;
        } else {
            m->answers.emplace(key, std::array<uint64_t, 3>{info->ResultDataMaxSizeInBytes, info->ScratchDataSizeInBytes,
                                                            info->UpdateScratchDataSizeInBytes});
        }
    }
    if (now_full)
        logf(Level::Warn, TARGET,
             "host ray tracing: the prebuild answers kept reached {} shapes; let go, the device asked each time",
             MEMO_MOST);
}

uint64_t prebuild_asks() { return PREBUILD_ASKS.load(std::memory_order_relaxed); }

std::shared_ptr<Transient> transient(uint64_t size, std::string_view what) {
    const uint64_t need = (std::max<uint64_t>(size, 256) + 255) / 256 * 256;
    static const bool pooled = trimmed(env("VICIOUS_RT_TRANSIENT_POOL")) != "0";
    if (!pooled) {
        Com<ID3D12Resource> b = buffer(need, D3D12_RESOURCE_STATE_COMMON, what);
        if (!b) return nullptr;
        return std::make_shared<Transient>(Transient{std::move(b), need});
    }
    {
        // The smallest spare that holds it, no more than four times its size.
        auto s = TRANSIENT_SPARES.lock();
        const uint64_t most = std::max<uint64_t>(need * 4, 256 << 10);
        size_t best = s->spare.size();
        for (size_t i = 0; i < s->spare.size(); ++i)
            if (s->spare[i].cap >= need && s->spare[i].cap <= most &&
                (best == s->spare.size() || s->spare[i].cap < s->spare[best].cap))
                best = i;
        if (best < s->spare.size()) {
            Transient t = std::move(s->spare[best]);
            s->spare.erase(s->spare.begin() + ptrdiff_t(best));
            s->bytes -= t.cap;
            return std::shared_ptr<Transient>(new Transient(std::move(t)), give_back);
        }
    }
    // Up to 32 MiB in powers of two from 64 KiB, so that spares fit later
    // calls; larger ones are made to size and not kept.
    const bool keep = need <= (32ull << 20);
    uint64_t cap = need;
    if (keep) {
        cap = 64 << 10;
        while (cap < need) cap <<= 1;
    }
    Com<ID3D12Resource> b = buffer(cap, D3D12_RESOURCE_STATE_COMMON, what);
    if (!b) return nullptr;
    if (!keep) return std::make_shared<Transient>(Transient{std::move(b), cap});
    return std::shared_ptr<Transient>(new Transient{std::move(b), cap}, give_back);
}

namespace {

// The empty top level, built on a list of ours and run now.
Com<ID3D12Resource> make_empty(const host::Host& h, ID3D12Device5* device) {
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs{};
    inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
    inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info{};
    device->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &info);
    Com<ID3D12Resource> structure = buffer(info.ResultDataMaxSizeInBytes,
                                           D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE,
                                           "ray tracing structure");
    if (!structure) return {};
    Com<ID3D12Resource> scratch = buffer(std::max<uint64_t>(info.ScratchDataSizeInBytes, 256),
                                         D3D12_RESOURCE_STATE_UNORDERED_ACCESS, "ray tracing scratch");
    if (!scratch) return {};
    host::name(structure.get(), [] { return std::string("host ray tracing: the empty top level"); });
    auto made = h.new_list();
    if (!std::holds_alternative<std::unique_ptr<host::HostList>>(made)) return {};
    std::unique_ptr<host::HostList> list = std::move(std::get<std::unique_ptr<host::HostList>>(made));
    ID3D12GraphicsCommandList4* l4 = nullptr;
    if (FAILED(list->list->QueryInterface(__uuidof(ID3D12GraphicsCommandList4), reinterpret_cast<void**>(&l4))) ||
        !l4)
        return {};
    const Com<ID3D12GraphicsCommandList4> held(l4);
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC desc{};
    desc.DestAccelerationStructureData = structure->GetGPUVirtualAddress();
    desc.Inputs = inputs;
    desc.SourceAccelerationStructureData = 0;
    desc.ScratchAccelerationStructureData = scratch->GetGPUVirtualAddress();
    l4->BuildRaytracingAccelerationStructure(&desc, 0, nullptr);
    list->keep(scratch.get());
    list->close();
    const host::HostList* runs[] = {list.get()};
    h.execute(runs);
    return structure;
}

// The pool (in unordered access for good: it is written on some lists and
// read on others, on both queues, and no list knows at its recording what
// state another left it in; a buffer is promoted to it from the common state
// at its first use in a list) and its passes. The pool is a reserved buffer
// (Sparse, chunks of POOL_CHUNK): a run uses what its triangles need of it,
// and its offsets stay where they are. Where one cannot be made it is made
// whole.
std::optional<Copies> make_copies(ID3D12Device* device, uint64_t size) {
    std::optional<Pass> triangles = pass(device, "triangle positions", TRIANGLES, TRIANGLES_ROOT);
    if (!triangles) return std::nullopt;
    std::optional<Pass> copy = pass(device, "copies of positions", COPY, COPY_ROOT);
    if (!copy) return std::nullopt;
    std::optional<Pass> instances = pass(device, "instances with their copies", INSTANCES, INSTANCES_ROOT);
    if (!instances) return std::nullopt;
    constexpr std::string_view WHAT = "ray tracing positions' pool";
    std::shared_ptr<Sparse> sparse =
        Sparse::make(size, POOL_CHUNK, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, Class::Positions);
    Com<ID3D12Resource> pool;
    if (sparse) {
        host::note_buffer(WHAT, sparse->resource().get(), size);
        pool = sparse->resource();
    } else {
        vicious_gpu_sparse_whole(size_t(Class::Positions));
        pool = buffer(size, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, WHAT);
        if (!pool) return std::nullopt;
    }
    host::name(pool.get(), [] { return std::string("host ray tracing: the positions' pool"); });
    const uint64_t gpu = pool->GetGPUVirtualAddress();
    POOL.lock()->emplace(size, std::move(sparse));
    Copies c;
    c.pool = std::move(pool);
    c.gpu = gpu;
    c.triangles = std::move(*triangles);
    c.copy = std::move(*copy);
    c.instances = std::move(*instances);
    return c;
}

std::optional<Ready> make_ready() {
    VICIOUS_GPU_ZONE("ray tracing: set-up");
    const host::Host* h = host::host();
    if (!h) return std::nullopt;
    D3D12_FEATURE_DATA_D3D12_OPTIONS5 options{};
    const HRESULT asked = h->device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &options, sizeof(options));
    const uint64_t tier = SUCCEEDED(asked) ? uint64_t(options.RaytracingTier) : 0;
    TIER.store(tier, std::memory_order_relaxed);
    logf(Level::Info, TARGET, "host ray tracing: the device's ray-tracing tier tier={}.{}", tier / 10, tier % 10);
    if (tier < uint64_t(D3D12_RAYTRACING_TIER_1_1)) {
        logf(Level::Warn, TARGET,
             "host ray tracing: needs tier 1.1 (inline ray queries, the tier-1.1 vertex formats)");
        return std::nullopt;
    }
    ID3D12Device5* d5 = nullptr;
    if (FAILED(h->device->QueryInterface(__uuidof(ID3D12Device5), reinterpret_cast<void**>(&d5))) || !d5)
        return std::nullopt;
    Com<ID3D12Device5> device(d5);
    std::optional<Pass> decode = pass(h->device.get(), "packed indices", DECODE, DECODE_ROOT);
    if (!decode) return std::nullopt;
    std::optional<Pass> positions = pass(h->device.get(), "quantised positions", POSITIONS, DECODE_ROOT);
    if (!positions) return std::nullopt;
    const uint64_t size = pool_bytes();
    std::optional<Copies> copies = make_copies(h->device.get(), size);
    if (!copies) {
        logf(Level::Warn, TARGET,
             "host ray tracing: the positions' pool or passes could not be made (its size: "
             "VICIOUS_RT_POSITIONS_MB) mb={}",
             size >> 20);
        return std::nullopt;
    }
    logf(Level::Info, TARGET, "host ray tracing: on, the triangles' positions are copied into a pool mb={}",
         size >> 20);
    const uint32_t dwords = COUNTS_DWORDS;
    // Only diagnostics builds read the counts on the CPU; elsewhere they are
    // a root view the shaders add to, so they live in the card's own memory
    // and the passes' atomics do not cross the bus
    // (`VICIOUS_RT_COUNTS_SHARED=1`: the CPU-visible buffer, as before).
    Com<ID3D12Resource> counts;
    [[maybe_unused]] uint8_t* data = nullptr;
#ifndef VICIOUS_DIAGNOSTICS
    const bool shared_counts = trimmed(env("VICIOUS_RT_COUNTS_SHARED")) == "1";
    logf(Level::Info, TARGET, "host ray tracing: the passes' counters in {} (VICIOUS_RT_COUNTS_SHARED)",
         shared_counts ? "CPU-visible memory" : "the card's own memory");
    if (!shared_counts) {
        // (a committed buffer in the card's memory starts zeroed)
        counts = h->uav_buffer(memory::Pool::RayTracing, uint64_t(dwords) * 4);
        if (!counts) return std::nullopt;
    } else
#endif
    {
        auto shared = h->shared_buffer(memory::Pool::RayTracing, uint64_t(dwords) * 4);
        if (!shared) return std::nullopt;
        counts = std::move(shared->first);
        data = shared->second;
        std::memset(data, 0, size_t(dwords) * 4);
    }
    host::name(counts.get(), [] { return std::string("host ray tracing counts"); });
    Com<ID3D12Resource> empty = make_empty(*h, device.get());
    if (!empty) return std::nullopt;
    Ready r;
    r.device = std::move(device);
    r.decode = std::move(*decode);
    r.positions = std::move(*positions);
    r.empty = std::move(empty);
    r.counts = std::move(counts);
#ifdef VICIOUS_DIAGNOSTICS
    r.counts_data = data;
#endif
    r.copies = std::move(*copies);
    return r;
}

host::Once<std::optional<Ready>>& READY = *new host::Once<std::optional<Ready>>();

}  // namespace

const Ready* ready() {
    if (!bvh::hooked()) return nullptr;
    const std::optional<Ready>& r = READY.get_or_init([] {
        std::optional<Ready> made = make_ready();
        if (!made)
            logf(Level::Warn, TARGET,
                 "host ray tracing: off, the title's build, rehydrate and copy calls make no structures, and the "
                 "dispatches of the programs translated with host queries are dropped");
        return made;
    });
    return r ? &*r : nullptr;
}

const Ready* made() {
    const std::optional<Ready>* r = READY.get();
    return r && *r ? &**r : nullptr;
}

}  // namespace vicious::gpu::rt

// ---- the per-frame lines of the build queue and the cache (every build;
// each only with its switch) ----

extern "C" void vicious_gpu_rt_log_switches(double frames) {
    vicious::gpu::rt::buildq::log(frames);
    vicious::gpu::rt::cache::log(frames);
}

extern "C" int32_t vicious_gpu_rt_is_positions_slot(uint8_t slot) {
    return vicious::gpu::rt::is_positions_slot(slot) ? 1 : 0;
}

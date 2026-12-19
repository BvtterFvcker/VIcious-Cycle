// The host's passes and memory of its own: the pass that draws a depth plane's twin into the plane and
// the twins' copies, the switches that name host objects, the lists'
// scratch chunks, the root signatures and shaders of the compare of copies
// in the card's memory, and a list's deferred work.
#include "gpu/host/host.h"

#include <d3dcompiler.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <filesystem>
#include <fstream>

#include "bridge/core.h"
#include "core/steps.h"

namespace vicious::gpu::host {

// ---- the pass that draws a depth plane's twin into the plane ----

namespace {

// The pass's root signature and pipeline for one kind of twin and one depth
// format.
struct PlanePipeline {
    Com<ID3D12RootSignature> root;
    Com<ID3D12PipelineState> pipeline;
};

// What the pass draws with: the heap of its views of twins, and per kind of
// twin (16-bit steps or floats) and depth format the root signature and
// pipeline, made when first needed (none: the host refused).
struct PlanePass {
    Com<ID3D12DescriptorHeap> views;
    size_t cpu = 0;
    uint64_t gpu = 0;
    uint32_t step = 0;
    std::atomic<uint32_t> next{0};
    Locked<std::vector<std::tuple<bool, int32_t, std::optional<PlanePipeline>>>> made;

    std::optional<PlanePipeline> pipeline(bool steps, DXGI_FORMAT format);
    static std::variant<PlanePipeline, HostError> make(bool steps, DXGI_FORMAT format);
};

PlanePass* plane_pass() {
    static PlanePass* const pass = []() -> PlanePass* {
        const Host* h = host();
        if (!h) return nullptr;
        const auto kind = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        D3D12_DESCRIPTOR_HEAP_DESC desc{kind, PLANE_VIEWS, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
        Com<ID3D12DescriptorHeap> views;
        if (FAILED(h->device->CreateDescriptorHeap(&desc, IID_PPV_ARGS(views.put())))) return nullptr;
        auto* p = new PlanePass();
        p->cpu = views->GetCPUDescriptorHandleForHeapStart().ptr;
        p->gpu = views->GetGPUDescriptorHandleForHeapStart().ptr;
        p->step = h->device->GetDescriptorHandleIncrementSize(kind);
        p->views = std::move(views);
        return p;
    }();
    return pass;
}

std::optional<PlanePipeline> PlanePass::pipeline(bool steps, DXGI_FORMAT format) {
    auto guard = made.lock();
    for (const auto& [s, f, p] : *guard) {
        if (s == steps && f == int32_t(format)) return p;
    }
    std::optional<PlanePipeline> out;
    auto result = make(steps, format);
    if (auto* p = std::get_if<PlanePipeline>(&result)) {
        out = std::move(*p);
    } else {
        logf(Level::Warn, TARGET,
             "depth planes: no pipeline to draw one from its twin; such planes stay as they are error={} steps={} "
             "format={}",
             std::get<HostError>(result).text(), steps, int32_t(format));
    }
    guard->emplace_back(steps, int32_t(format), out);
    return out;
}

std::variant<PlanePipeline, HostError> PlanePass::make(bool steps, DXGI_FORMAT format) {
    const Host* h = host();
    if (!h) return HostError{};
    ID3D12Device* device = h->device.get();
    auto vs = compile(PLANE_CORNERS, "corner", "vs_5_1");
    if (auto* e = std::get_if<HostError>(&vs)) return *e;
    auto ps = compile(steps ? PLANE_STEPS : PLANE_FLOATS, "plane", "ps_5_1");
    if (auto* e = std::get_if<HostError>(&ps)) return *e;
    const auto& vs_bytes = std::get<std::vector<uint8_t>>(vs);
    const auto& ps_bytes = std::get<std::vector<uint8_t>>(ps);
    D3D12_DESCRIPTOR_RANGE range{};
    range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    range.NumDescriptors = 1;
    range.BaseShaderRegister = 0;
    range.RegisterSpace = 0;
    range.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;
    D3D12_ROOT_PARAMETER param{};
    param.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    param.DescriptorTable.NumDescriptorRanges = 1;
    param.DescriptorTable.pDescriptorRanges = &range;
    param.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    auto root = root_signature_from_params(device, std::span(&param, 1));
    if (auto* e = std::get_if<HostError>(&root)) return *e;
    PlanePipeline out;
    out.root = std::move(std::get<Com<ID3D12RootSignature>>(root));
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
    desc.pRootSignature = out.root.get();
    desc.VS = {vs_bytes.data(), vs_bytes.size()};
    desc.PS = {ps_bytes.data(), ps_bytes.size()};
    desc.SampleMask = UINT32_MAX;
    desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    desc.RasterizerState.DepthClipEnable = TRUE;
    // Every texel is written; stencil stays off.
    desc.DepthStencilState.DepthEnable = TRUE;
    desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    desc.DSVFormat = format;
    desc.SampleDesc = {1, 0};
    const HRESULT hr = device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(out.pipeline.put()));
    if (FAILED(hr)) return HostError{hr, {}};
    return out;
}

}  // namespace

std::variant<std::vector<uint8_t>, HostError> compile(std::string_view source, const char* entry, const char* target) {
    Com<ID3DBlob> code;
    Com<ID3DBlob> errors;
    const HRESULT hr = D3DCompile(source.data(), source.size(), "vicious", nullptr, nullptr, entry, target, 0, 0,
                                  code.put(), errors.put());
    if (FAILED(hr)) {
        if (errors) {
            const std::string text(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize());
            logf(Level::Warn, TARGET, "shaders of ours: one did not compile: {}", text);
        }
        return HostError{hr, {}};
    }
    if (!code) return HostError{};
    const auto* bytes = static_cast<const uint8_t*>(code->GetBufferPointer());
    return std::vector<uint8_t>(bytes, bytes + code->GetBufferSize());
}

void record_plane_pass(ID3D12GraphicsCommandList* list, ID3D12Resource* depth, ID3D12Resource* plane) {
    const Host* h = host();
    PlanePass* pass = plane_pass();
    if (!h || !pass) return;
    const D3D12_RESOURCE_DESC of = depth->GetDesc();
    const D3D12_RESOURCE_DESC twin = plane->GetDesc();
    // An R16 typeless twin (53) holds steps, read as R16_UINT (57); an R32
    // typeless one floats, read as R32_FLOAT (41). The depth view names the
    // depth-stencil format of the texture's family (44: 45, 19: 20).
    const bool steps = int32_t(twin.Format) == 53;
    DXGI_FORMAT format = of.Format;
    if (int32_t(of.Format) == 44) format = DXGI_FORMAT(45);
    if (int32_t(of.Format) == 19) format = DXGI_FORMAT(20);
    std::optional<PlanePipeline> made = pass->pipeline(steps, format);
    if (!made) return;
    const uint32_t slices = of.DepthOrArraySize;
    const uint32_t mips = of.MipLevels;
    if (slices == 0 || mips == 0) return;
    // The invariant heap, root signature, pipeline and topology are bound
    // once before the (slice, mip) loop.
    ID3D12DescriptorHeap* heaps[] = {pass->views.get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetGraphicsRootSignature(made->root.get());
    list->SetPipelineState(made->pipeline.get());
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY(4));
    for (uint32_t slice = 0; slice < slices; slice++) {
        for (uint32_t mip = 0; mip < mips; mip++) {
            const uint32_t slot = pass->next.fetch_add(1, std::memory_order_relaxed) % PLANE_VIEWS;
            D3D12_SHADER_RESOURCE_VIEW_DESC view{};
            view.Format = DXGI_FORMAT(steps ? 57 : 41);
            view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
            view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            view.Texture2DArray.MostDetailedMip = mip;
            view.Texture2DArray.MipLevels = 1;
            view.Texture2DArray.FirstArraySlice = slice;
            view.Texture2DArray.ArraySize = 1;
            D3D12_DEPTH_STENCIL_VIEW_DESC target_desc{};
            target_desc.Format = format;
            target_desc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2DARRAY;
            target_desc.Texture2DArray.MipSlice = mip;
            target_desc.Texture2DArray.FirstArraySlice = slice;
            target_desc.Texture2DArray.ArraySize = 1;
            const D3D12_CPU_DESCRIPTOR_HANDLE target = h->dsv(depth, &target_desc);
            const uint32_t width = uint32_t(std::max<uint64_t>(of.Width >> mip, 1));
            const uint32_t height = std::max<uint32_t>(of.Height >> mip, 1);
            const D3D12_CPU_DESCRIPTOR_HANDLE cpu{pass->cpu + size_t(slot * pass->step)};
            const D3D12_GPU_DESCRIPTOR_HANDLE gpu{pass->gpu + uint64_t(slot * pass->step)};
            h->device->CreateShaderResourceView(plane, &view, cpu);
            shows_wrote(cpu.ptr, plane, "as a pass's view of a plane");
            list->SetGraphicsRootDescriptorTable(0, gpu);
            list->OMSetRenderTargets(0, nullptr, FALSE, &target);
            const D3D12_VIEWPORT viewport{0.0f, 0.0f, float(width), float(height), 0.0f, 1.0f};
            list->RSSetViewports(1, &viewport);
            const RECT scissor{0, 0, LONG(width), LONG(height)};
            list->RSSetScissorRects(1, &scissor);
            list->DrawInstanced(3, 1, 0, 0);
            resource::PLANE_DRAWS[0].fetch_add(1, std::memory_order_relaxed);
        }
    }
}

void record_twin_copy(ID3D12GraphicsCommandList* list, const resource::HostTexture& depth_texture,
                      const resource::Twin& twin, const std::array<uint32_t, 6>& sub, bool colour) {
    const bool whole = sub == barriers_whole();
    const uint32_t mips = depth_texture.shape[0];
    const uint32_t slices = depth_texture.shape[1];
    ID3D12Resource* depth = depth_texture.texture.get();
    ID3D12Resource* from = colour ? depth : twin.colour->texture.get();
    ID3D12Resource* to = colour ? twin.colour->texture.get() : depth;
    resource::TWINS[2 + (colour ? 1 : 0)].fetch_add(1, std::memory_order_relaxed);
    // The depth plane's twin is not given the plane (that is a pass the
    // other way: the plane read by a shader, the twin as its target). The
    // twin then lacks what draws and clears wrote to the plane since shaders
    // last wrote the twin; in the title nothing writes that plane but the
    // twin's pass, so the twin lacks nothing. Counted.
    if (colour && twin.plane) resource::PLANE_DRAWS[1].fetch_add(1, std::memory_order_relaxed);
    auto subresource = [](ID3D12Resource* texture, uint32_t index) {
        D3D12_TEXTURE_COPY_LOCATION at{};
        at.pResource = texture;
        at.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        at.SubresourceIndex = index;
        return at;
    };
    if (!twin.through) {
        if (whole) {
            list->CopyResource(to, from);
        } else if (sub[1] == 0) {
            const auto dst = subresource(to, sub[0]);
            const auto src = subresource(from, sub[0]);
            list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        } else {
            for (uint32_t slice = sub[2]; slice < std::min(sub[2] + sub[3], slices); slice++) {
                for (uint32_t mip = sub[0]; mip < std::min(sub[0] + sub[1], mips); mip++) {
                    const uint32_t index = mip + slice * mips;
                    const auto dst = subresource(to, index);
                    const auto src = subresource(from, index);
                    list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
                }
            }
        }
        return;
    }
    // A stencil plane and its twin: each mip and slice of the plane goes into
    // the buffer, laid out as the host lays the plane out for copies, and
    // from the buffer into the other texture, whole subresources both times.
    // In the depth texture the stencil plane's subresources follow the depth
    // plane's; the twin has the one plane.
    ID3D12Resource* through = twin.through.get();
    const auto& rows = twin.through_rows;
    const uint32_t planes = uint32_t(rows.size());
    if (planes == 0) return;
    const uint32_t first_from = colour ? planes : 0;
    const uint32_t first_to = colour ? 0 : planes;
    auto placed = [&](const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& row) {
        D3D12_TEXTURE_COPY_LOCATION at{};
        at.pResource = through;
        at.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        at.PlacedFootprint = row;
        return at;
    };
    const auto common = D3D12_RESOURCE_STATE_COMMON, source = D3D12_RESOURCE_STATE_COPY_SOURCE,
               dest = D3D12_RESOURCE_STATE_COPY_DEST;
    // The buffer was made as big as these footprints, and rests in the
    // common state between copies.
    D3D12_RESOURCE_BARRIER barrier = transition(through, common, dest);
    list->ResourceBarrier(1, &barrier);
    for (uint32_t i = 0; i < planes; i++) {
        const auto dst = placed(rows[i]);
        const auto src = subresource(from, first_from + i);
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    }
    barrier = transition(through, dest, source);
    list->ResourceBarrier(1, &barrier);
    for (uint32_t i = 0; i < planes; i++) {
        const auto dst = subresource(to, first_to + i);
        const auto src = placed(rows[i]);
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    }
    barrier = transition(through, source, common);
    list->ResourceBarrier(1, &barrier);
}

// ---- switches that name and time host objects ----

namespace {

// The mark a lost card leaves in the data folder: the next session runs with
// device-removed data (DRED) on, once.
constexpr wchar_t DRED_NEXT[] = L"dred-next-session.txt";

// Whether a switch's value is 0 (spaces left out).
bool says_zero(std::string v) {
    std::erase_if(v, [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; });
    return v == "0";
}

std::filesystem::path data_folder() {
    char buf[1024];
    const size_t n = vicious_core_dir(2, buf, sizeof buf);
    if (n == 0 || n > sizeof buf) return {};
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(buf), n));
}

// VICIOUS_DRED_AFTER_LOSS: a lost card turns DRED on for the next session,
// which runs slower with it. The diagnostics build: on unless 0; the release
// build: only when set to something other than 0.
bool after_loss_on() {
#ifdef VICIOUS_DIAGNOSTICS
    static const bool on = !says_zero(env("VICIOUS_DRED_AFTER_LOSS"));
#else
    static const bool on = env_set("VICIOUS_DRED_AFTER_LOSS") && !says_zero(env("VICIOUS_DRED_AFTER_LOSS"));
#endif
    return on;
}

}  // namespace

// Device-removed data (breadcrumbs and the faulting address in the report of
// a lost card): VICIOUS_D3D12_DRED set turns it on (0: off); unset, it is on
// only in the session after one that lost the card (its mark, taken once).
bool dred_on() {
    static const bool on = [] {
        if (env_set("VICIOUS_D3D12_DRED")) return !says_zero(env("VICIOUS_D3D12_DRED"));
        if (!after_loss_on()) return false;
        const std::filesystem::path dir = data_folder();
        if (dir.empty()) return false;
        std::error_code ec;
        if (!std::filesystem::remove(dir / DRED_NEXT, ec) || ec) return false;
        logf(Level::Info, TARGET,
             "DRED on for this session: the card was lost in the last one; a lost card's report names the commands "
             "it stood in (VICIOUS_D3D12_DRED=0 keeps it off)");
        return true;
    }();
    return on;
}

void leave_dred_mark() {
    if (!after_loss_on() || env_set("VICIOUS_D3D12_DRED")) return;
    static std::atomic<bool> left{false};
    if (left.exchange(true)) return;
    const std::filesystem::path dir = data_folder();
    if (dir.empty()) return;
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    std::ofstream f(dir / DRED_NEXT, std::ios::binary | std::ios::trunc);
    f << "the card was lost; the next session runs with device-removed data on\n";
    if (!f)
        logf(Level::Warn, TARGET, "device removal: the mark that turns DRED on for the next session was not written");
    else
        logf(Level::Info, TARGET, "device removal: the next session runs with DRED on, once");
}

std::atomic<uint64_t> MESH_GROUPS[2] = {};
std::atomic<uint64_t> BUDGET_SPENT[2] = {};
std::atomic<uint64_t> CLAMP_NOTES[2] = {};

#ifdef VICIOUS_DIAGNOSTICS
bool timing() {
    static const bool on = env_set("VICIOUS_GPU_TIMING");
    return on;
}

bool timing_run() { return timing(); }

std::string heap_kind(ID3D12Resource* resource) {
    D3D12_HEAP_PROPERTIES heap{};
    if (FAILED(resource->GetHeapProperties(&heap, nullptr))) return "heap unknown (reserved?)";
    switch (int32_t(heap.Type)) {
        case 1: return "default";
        case 2: return "upload (PC memory)";
        case 3: return "readback (PC memory)";
        case 5: return "gpu-upload (card memory)";
        case 4: {
            const char* pool = "pool unknown";
            if (int32_t(heap.MemoryPoolPreference) == 1) pool = "L0 (PC memory)";
            if (int32_t(heap.MemoryPoolPreference) == 2) pool = "L1 (card memory)";
            const char* page = "unknown";
            switch (int32_t(heap.CPUPageProperty)) {
                case 1: page = "not-available"; break;
                case 2: page = "write-combine"; break;
                case 3: page = "write-back"; break;
                default: break;
            }
            return std::format("custom {} cpu-page {}", pool, page);
        }
        default: return std::format("type {}", int32_t(heap.Type));
    }
}
#endif

namespace {

// NVIDIA's Aftermath wants names (a build with the aftermath feature).
bool aftermath_wanted() {
#ifdef VICIOUS_AFTERMATH
    return vicious_gpu_aftermath_wanted() != 0;
#else
    return false;
#endif
}

}  // namespace

bool names_on() {
    static const bool on = dred_on() || aftermath_wanted() || env_set("VICIOUS_NAME_OBJECTS");
    return on;
}

void name_text(IUnknown* object, const std::string& text) {
    Com<ID3D12Object> named;
    if (FAILED(object->QueryInterface(IID_PPV_ARGS(named.put())))) return;
    std::wstring wide;
    if (!text.empty()) {
        const int n = MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0);
        wide.resize(size_t(n));
        MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), wide.data(), n);
    }
    named->SetName(wide.c_str());
}

// ---- a host list's count ----

Counted::Counted() {
    ALIVE[0].fetch_add(1, std::memory_order_relaxed);
    LISTS[3].fetch_add(1, std::memory_order_relaxed);
}

void Counted::used() {
    if (fresh.exchange(false, std::memory_order_relaxed)) LISTS[3].fetch_sub(1, std::memory_order_relaxed);
}

Counted::~Counted() {
    ALIVE[0].fetch_sub(1, std::memory_order_relaxed);
    used();
}

// ---- the lists' scratch chunks ----

Scratch::~Scratch() { give_chunks(std::move(chunks)); }

std::atomic<uint64_t> SCRATCH_ON_CARD[2] = {};

namespace {

// Scratch chunks no list holds.
Locked<Spare<Chunk>> SPARE;

}  // namespace

std::optional<std::pair<Com<ID3D12Resource>, uint8_t*>> scratch_buffer(const Host& h, uint64_t size,
                                                                        std::source_location at) {
    if (auto made = h.card_mapped_buffer(Pool::Bind, size)) {
        made_at("card-mapped buffer", size, at);
        SCRATCH_ON_CARD[0].fetch_add(1, std::memory_order_relaxed);
        SCRATCH_ON_CARD[1].fetch_add(size, std::memory_order_relaxed);
        return made;
    }
    return h.upload_buffer(Pool::Bind, size);
}

std::atomic<uint64_t> BIND_TRIMMED[6] = {};

namespace {
std::atomic<int8_t> TIGHT{-1};
std::atomic<uint64_t> SCRATCH_TRIM_MS{0};
}  // namespace

// The newest version's 8 GB work: bind memory kept spare is card memory
// doing nothing, and a card Windows gives under 10 GiB has none to spare.
// There at most 32 MiB of list scratch and of list constants are kept spare
// (elsewhere 128 MiB, and every slab), spares no list took for two of the
// 5-second lines are let go, and a list's indirect arguments go once it
// recorded no indirect execution for as long (hostlist.cpp).
bool bind_tight() {
    const int8_t known = TIGHT.load(std::memory_order_relaxed);
    if (known >= 0) return known == 1;
    if (!core::step_on("8.7s", "VICIOUS_BIND_TRIM", "bind scratch trimmed on cards Windows gives under 10 GiB")) {
        TIGHT.store(0, std::memory_order_relaxed);
        return false;
    }
    const std::optional<memory::Figures> f = memory::figures();
    if (!f || f->budget == 0) return false;  // not known yet: asked again
    const bool tight = f->budget < (10ull << 30);
    if (TIGHT.exchange(tight ? 1 : 0, std::memory_order_relaxed) < 0)
        logf(Level::Info, TARGET,
             "bind scratch (VICIOUS_BIND_TRIM): Windows gives this program {} MiB of the card: {}", f->budget >> 20,
             tight ? "spares kept to 32 MiB each, unused ones let go after 10 s"
                   : "10 GiB or more, spares kept as before");
    return tight;
}

uint64_t bind_spare_most(uint64_t usual) { return bind_tight() ? std::min<uint64_t>(usual, 32ull << 20) : usual; }

std::optional<Chunk> take_chunk(const Host& h, uint64_t size, std::source_location at) {
    if (auto chunk = SPARE.lock()->take(size)) {
        ALIVE[3].fetch_sub(1, std::memory_order_relaxed);
        ALIVE[4].fetch_sub(size, std::memory_order_relaxed);
        ALIVE[5].fetch_add(1, std::memory_order_relaxed);
        return chunk;
    }
    auto made = scratch_buffer(h, size, at);
    if (!made) return std::nullopt;
    auto& [buffer, data] = *made;
    name(buffer.get(), [] { return std::string("list scratch"); });
    Chunk chunk;
    chunk.gpu = buffer->GetGPUVirtualAddress();
    D3D12_HEAP_PROPERTIES heap{};
    chunk.card = SUCCEEDED(buffer->GetHeapProperties(&heap, nullptr)) && int32_t(heap.Type) == 5;  // GPU_UPLOAD
    chunk.data = size_t(data);
    chunk.buffer = std::move(buffer);
    ALIVE[1].fetch_add(1, std::memory_order_relaxed);
    ALIVE[2].fetch_add(size, std::memory_order_relaxed);
    return chunk;
}

void give_chunks(std::vector<std::pair<Chunk, uint64_t>> chunks) {
    if (chunks.empty()) return;
    std::vector<Chunk> freed;
    {
        const uint64_t now = memory::ms_since_start();
        const uint64_t most = bind_spare_most(SPARE_MOST);
        auto spare = SPARE.lock();
        // Spares no list took for BIND_COLD_MS, looked for once a second.
        const uint64_t last = SCRATCH_TRIM_MS.load(std::memory_order_relaxed);
        if (bind_tight() && now >= last + 1'000 && now > BIND_COLD_MS) {
            SCRATCH_TRIM_MS.store(now, std::memory_order_relaxed);
            for (auto& [chunk, size] : spare->cold(now - BIND_COLD_MS)) {
                ALIVE[1].fetch_sub(1, std::memory_order_relaxed);
                ALIVE[2].fetch_sub(size, std::memory_order_relaxed);
                ALIVE[3].fetch_sub(1, std::memory_order_relaxed);
                ALIVE[4].fetch_sub(size, std::memory_order_relaxed);
                BIND_TRIMMED[0].fetch_add(1, std::memory_order_relaxed);
                BIND_TRIMMED[1].fetch_add(size, std::memory_order_relaxed);
                freed.push_back(std::move(chunk));
            }
        }
        for (auto& [chunk, size] : chunks) {
            if (auto back = spare->give(std::move(chunk), size, most, now)) {
                ALIVE[1].fetch_sub(1, std::memory_order_relaxed);
                ALIVE[2].fetch_sub(size, std::memory_order_relaxed);
                freed.push_back(std::move(*back));
            } else {
                ALIVE[3].fetch_add(1, std::memory_order_relaxed);
                ALIVE[4].fetch_add(size, std::memory_order_relaxed);
            }
        }
    }
    // Freed outside the lock.
    freed.clear();
}

// ---- copies in the card's memory: root signatures and the fetch ----

Locked<std::optional<CardWork>> CARD_WORK;

D3D12_ROOT_PARAMETER root_param_constants(uint32_t shader_register, uint32_t num_32bit_values) {
    D3D12_ROOT_PARAMETER p{};
    p.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    p.Constants.ShaderRegister = shader_register;
    p.Constants.RegisterSpace = 0;
    p.Constants.Num32BitValues = num_32bit_values;
    p.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    return p;
}

D3D12_ROOT_PARAMETER root_param_descriptor(D3D12_ROOT_PARAMETER_TYPE parameter_type, uint32_t shader_register) {
    D3D12_ROOT_PARAMETER p{};
    p.ParameterType = parameter_type;
    p.Descriptor.ShaderRegister = shader_register;
    p.Descriptor.RegisterSpace = 0;
    p.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    return p;
}

std::variant<Com<ID3D12RootSignature>, HostError> root_signature_from_params(
    ID3D12Device* device, std::span<const D3D12_ROOT_PARAMETER> params) {
    D3D12_ROOT_SIGNATURE_DESC desc{};
    desc.NumParameters = uint32_t(params.size());
    desc.pParameters = params.data();
    desc.NumStaticSamplers = 0;
    desc.pStaticSamplers = nullptr;
    desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_NONE;
    Com<ID3DBlob> blob;
    HRESULT hr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, blob.put(), nullptr);
    if (FAILED(hr)) return HostError{hr, {}};
    if (!blob) return HostError{};
    Com<ID3D12RootSignature> root;
    hr = device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(root.put()));
    if (FAILED(hr)) return HostError{hr, {}};
    return root;
}

std::variant<Com<ID3D12RootSignature>, HostError> card_compare_root_signature(ID3D12Device* device) {
    const D3D12_ROOT_PARAMETER params[] = {
        root_param_constants(0, 6),
        root_param_descriptor(D3D12_ROOT_PARAMETER_TYPE_SRV, 0),
        root_param_descriptor(D3D12_ROOT_PARAMETER_TYPE_UAV, 0),
        root_param_descriptor(D3D12_ROOT_PARAMETER_TYPE_UAV, 1),
    };
    return root_signature_from_params(device, params);
}

std::variant<Com<ID3D12RootSignature>, HostError> card_fetch_root_signature(ID3D12Device* device) {
    const D3D12_ROOT_PARAMETER params[] = {
        root_param_constants(0, 8),
        root_param_descriptor(D3D12_ROOT_PARAMETER_TYPE_SRV, 0),
        root_param_descriptor(D3D12_ROOT_PARAMETER_TYPE_UAV, 0),
        root_param_descriptor(D3D12_ROOT_PARAMETER_TYPE_UAV, 1),
        root_param_descriptor(D3D12_ROOT_PARAMETER_TYPE_UAV, 2),
    };
    return root_signature_from_params(device, params);
}

bool inflight_fetch() { return late(); }

uint32_t inflight_slots(uint64_t bytes) {
    const uint64_t wanted = std::clamp<uint64_t>(bytes >> 16, 1, uint64_t(1) << 15);
    return uint32_t(1) << (63 - std::countl_zero(wanted));
}

size_t inflight_piece_from(const mirror::CardSpan& span, uint32_t i) {
    size_t lo = size_t(span.first + i) * 65536;
    lo = lo > size_t(span.skew) ? lo - size_t(span.skew) : 0;
    return lo & ~size_t(15);
}

bool inflight_gets_slot(uint32_t k, uint32_t floor, uint32_t slots) { return uint32_t(k - floor) < slots; }

std::atomic<uint64_t> CARD_PASSES[3] = {};

// ---- a list's deferred work ----

void Deferred::hold_upload(Com<ID3D12Resource> buffer, uint64_t size) {
    ALIVE[6].fetch_add(1, std::memory_order_relaxed);
    ALIVE[7].fetch_add(size, std::memory_order_relaxed);
    upload_bytes += size;
    uploads.push_back(std::move(buffer));
}

void Deferred::clear() {
    ALIVE[6].fetch_sub(uploads.size(), std::memory_order_relaxed);
    ALIVE[7].fetch_sub(upload_bytes, std::memory_order_relaxed);
    reuse(copies);
    reuse(uploads);
    upload_bytes = 0;
    reuse(kept);
    reuse(kept_ids);
    reuse(copies_held);
    reuse(held);
    reuse(refreshed);
    reuse(textures);
    reuse(writes);
    reuse(backs);
    reuse(wrote);
    reuse(texture_backs);
    reuse(readbacks);
    reuse(readback_backs);
    budget_zeroed = false;
    indirect_used = 0;
    reuse(open_uses);
    at_close.reuse();
#ifdef VICIOUS_DIAGNOSTICS
    heap_constants.reuse();
    fed_reads.reuse();
#endif
    ends_at_write = false;
    rt_boundary.clear();
}

Deferred::~Deferred() {
    ALIVE[6].fetch_sub(uploads.size(), std::memory_order_relaxed);
    ALIVE[7].fetch_sub(upload_bytes, std::memory_order_relaxed);
}

}  // namespace vicious::gpu::host

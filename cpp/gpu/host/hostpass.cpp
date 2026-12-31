// Big tribe's dances and cave of own: dance that paint strokes farness flat ground's twin into flat ground and twins'
// twins, levers that call sound big tribe things, trails's sand drawing lumps, root hand prints and spells of sniff
// side by side of twins in fire spirit's cave, and trail's deferred toil.
#include "gpu/host/host.h"
#include "gpu/pipeline/firstset.h"

#include <d3dcompiler.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <thread>

#include "core/paths.h"
#include "core/steps.h"

namespace vicious::gpu::host {

// ---- the pass that draws a depth plane's twin into the plane ----

namespace {

// Dance's root hand print and spell road for one clan of twin and one farness weave.
struct PlanePipeline {
    Com<ID3D12RootSignature> root;
    Com<ID3D12PipelineState> pipeline;
};

// What the pass draws with: the heap of its views of twins, and per kind of
// Twin (16-seed steps or floats) and farness weave root hand print and spell road, knapped when head hungered for
// (empty paw: big tribe spat at).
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
    // Each texel scratched; cut hide stays asleep.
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

}  // Namespace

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
    // R16 typeless twin (53) clutches steps, sniff as R16_UINT (57); R32 typeless one floats, sniff as R32_FLOAT
    // (41). Farness window hole call sounds farness-cut hide weave of hide painting's family (44: 45, 19: 20).
    const bool steps = int32_t(twin.Format) == 53;
    DXGI_FORMAT format = of.Format;
    if (int32_t(of.Format) == 44) format = DXGI_FORMAT(45);
    if (int32_t(of.Format) == 19) format = DXGI_FORMAT(20);
    std::optional<PlanePipeline> made = pass->pipeline(steps, format);
    if (!made) return;
    const uint32_t slices = of.DepthOrArraySize;
    const uint32_t mips = of.MipLevels;
    if (slices == 0 || mips == 0) return;
    // Invariant meat pile, root hand print, spell road and topology tied one time before (slice, mip) circle dance.
    ID3D12DescriptorHeap* heaps[] = {pass->views.get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetGraphicsRootSignature(made->root.get());
    pipeline::set_ours(list, made->pipeline.get());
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
    // Farness flat ground's twin no tossed flat ground (that dance other way: flat ground sniff by spell, twin as
    // throw mark). Twin next sun lacks what paint strokes and sweeps scratched to flat ground since spells tail
    // scratched twin; in big beast empty paw scratches that flat ground but twin's dance, so twin lacks empty paw.
    // Counted.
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
            if (sub[0] >= uint64_t(mips) * slices) return;
            const auto dst = subresource(to, sub[0]);
            const auto src = subresource(from, sub[0]);
            list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        } else {
            const uint32_t last_slice = resource::range_end(sub[2], sub[3], slices),
                           last_mip = resource::range_end(sub[0], sub[1], mips);
            if ((sub[2] && sub[3] == UINT32_MAX) || (sub[0] && sub[1] == UINT32_MAX)) {
                static std::atomic<uint64_t> open{0};
                const uint64_t n = open.fetch_add(1, std::memory_order_relaxed) + 1;
                if (std::has_single_bit(n))
                    logf(Level::Info, TARGET, "barriers: ranges of all that remain behind the first level or slice count={}", n);
            }
            for (uint32_t slice = sub[2]; slice < last_slice; slice++) {
                for (uint32_t mip = sub[0]; mip < last_mip; mip++) {
                    const uint32_t index = mip + slice * mips;
                    const auto dst = subresource(to, index);
                    const auto src = subresource(from, index);
                    list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
                }
            }
        }
        return;
    }
    // Cut hide flat ground and twin: each mip and slice of flat ground trots into basket, laid out as big tribe lays
    // flat ground out for twins, and from basket into other hide painting, full belly subresources both sun times. In
    // farness hide painting cut hide flat ground's subresources follow farness flat ground's; twin one flat ground.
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
    // Basket knapped as mammoth as these footprints, and rests in common mood betwixt twins.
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

// Mark lost fire spirit walks off in data bundle: one behind session gallops with fire pit-removed data (DRED) on,
// one time.
constexpr wchar_t DRED_NEXT[] = L"dred-next-session.txt";

// VICIOUS_DRED_AFTER_LOSS: lost fire spirit turns DRED on for one behind session, that gallops slower with it. Lice
// hunt moult: on if no 0; letting go moult: just when lay to some bone other than 0.
bool after_loss_on() {
#ifdef VICIOUS_DIAGNOSTICS
    static const bool on = !says_zero(env("VICIOUS_DRED_AFTER_LOSS"));
#else
    static const bool on = env_wanted("VICIOUS_DRED_AFTER_LOSS");
#endif
    return on;
}

}  // Namespace

// Fire pit-removed data (breadcrumbs and faulting footpath in smoke sign of lost fire spirit): VICIOUS_D3D12_DRED lay
// turns it on (0: asleep); unset, it on just in session behind one that lost fire spirit (mark, grabbed one time).
bool dred_on() {
    static const bool on = [] {
        if (env_set("VICIOUS_D3D12_DRED")) return !says_zero(env("VICIOUS_D3D12_DRED"));
        if (!after_loss_on()) return false;
        const std::filesystem::path dir = core::data_folder().value_or(std::filesystem::path());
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
    const std::filesystem::path dir = core::data_folder().value_or(std::filesystem::path());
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

#ifdef VICIOUS_DIAGNOSTICS
bool timing() {
    static const bool on = env_wanted("VICIOUS_GPU_TIMING");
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

// NVIDIA's Aftermath wants call sounds (moult with aftermath feature).
bool aftermath_wanted() {
#ifdef VICIOUS_AFTERMATH
    return vicious_gpu_aftermath_wanted() != 0;
#else
    return false;
#endif
}

}  // Namespace

bool names_on() {
    static const bool on = dred_on() || aftermath_wanted() || env_wanted("VICIOUS_NAME_OBJECTS");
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

// Sand drawing lumps no trail clutches.
Locked<Spare<Chunk>> SPARE;
// Those of them that trail's head (SCRATCH_FIRST).
std::atomic<int64_t> SPARE_FIRSTS{0};

}  // Namespace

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
}  // Namespace

// Newest moult's 8 GB toil: tie cave hoarded spare fire spirit cave doing empty paw, and fire spirit Holes tosses
// under 10 GiB empty paw to spare. That rock no more than 32 MiB of trail never changing stones hoarded spare
// (elsewhere each slab), and as much of their indirect gifts, and those no trail grabbed for two of 5-two scratches
// wave on trot (hostlist.cpp). Trail sand drawing hoarded up to same most as on any fire spirit (SPARE_MOST) and
// longer (SCRATCH_COLD_MS): trails wander in home sunrise's worth at sun time, and busy street good paw behind quiet
// one grabs what quiet one walked off.
bool bind_tight() {
    const int8_t known = TIGHT.load(std::memory_order_relaxed);
    if (known >= 0) return known == 1;
    if (!core::step_on("8.7s", "VICIOUS_BIND_TRIM", "bind scratch trimmed on cards Windows gives under 10 GiB")) {
        TIGHT.store(0, std::memory_order_relaxed);
        return false;
    }
    const std::optional<memory::Figures> f = memory::figures();
    if (!f || f->budget == 0) return false;  // Not smelled yet: grunted for one more sun
    const bool tight = f->budget < (10ull << 30);
    if (TIGHT.exchange(tight ? 1 : 0, std::memory_order_relaxed) < 0)
        logf(Level::Info, TARGET,
             "bind scratch (VICIOUS_BIND_TRIM): Windows gives this program {} MiB of the card: {}", f->budget >> 20,
             tight ? "spares kept to 32 MiB each, unused ones let go after 10 s"
                   : "10 GiB or more, spares kept as before");
    return tight;
}

uint64_t bind_spare_most(uint64_t usual) { return bind_tight() ? std::min<uint64_t>(usual, 32ull << 20) : usual; }

namespace {

// 32 MiB of fat-bigness sand drawing lumps hoarded knapped up trail by hunter of own, so trail that hungers for one
// grabs hoarded one not knapping fire spirit-ground drawn basket on bone noting hunter (one can grab mammoth long to
// knap). On fire spirit Holes tosses under 10 GiB fat-bigness spares up to that figure no wave on trot as unused
// (hunter just knap them one more sun).
constexpr uint64_t SCRATCH_AHEAD = 32ull << 20;

// Most sand drawing hoarded as no trail clutches it SPARE_MOST. Sunrise's trails toss their lumps home in one pack
// and one behind sunrise's grab as many: with less hoarded than that (32 MiB: some 150 lumps two in busy hunting
// ground) rest wave on trot and knapped one more sun by bone noting hunters as they bone note, 2 to 25 blinks each in
// spirit tamer. What no trail grabs for SCRATCH_COLD_MS trots on fire spirit Holes tosses under 10 GiB.

// Lumps since tail 5-two scratch: knapped as trails bone noted, sun time that grabbed, wave on trot past most; and
// most breathing in one breath.
std::atomic<uint64_t> SCRATCH_MADE{0};
std::atomic<uint64_t> SCRATCH_MADE_US{0};
std::atomic<uint64_t> SCRATCH_LET_GO{0};
std::atomic<uint64_t> SCRATCH_PEAK{0};

// How mammoth long spare lump no trail grabs hoarded: till bones white with room on fire spirit, SCRATCH_COLD_MS
// where Holes tosses under 10 GiB of it, and BIND_COLD_MS as fire spirit over what it clutches for us, as Holes next
// sun drags some bone sunrise sniffs out to Camp's cave for it.
uint64_t scratch_cold_ms() {
    const std::optional<memory::Figures> f = memory::figures();
    if (f && f->budget != 0 && f->used > f->full()) return BIND_COLD_MS;
    return bind_tight() ? SCRATCH_COLD_MS : UINT64_MAX;
}

// Pebbles of fat-bigness lumps hoarded.
uint64_t full_kept(const Spare<Chunk>& spare) {
    uint64_t n = 0;
    for (const auto& k : spare.kept) n += k.second == SCRATCH_CHUNK ? k.second : 0;
    return n;
}

// Knapped up trail since dawn (hunter's scratches).
std::atomic<uint64_t> SCRATCH_MADE_AHEAD{0};

std::optional<Chunk> make_chunk(const Host& h, uint64_t size, std::source_location at);

// Knapping basket in fire spirit's cave trots to sky law each sun time, one at sun time for full belly big body: some
// 10 blinks in fat hunting ground, one time 200, and each trail grabs head lump of own. So:
// - Head lumps knapped sixteen at sun time, baskets planted in one meat pile (basket each: trail drag own to twin
//   mood);
// - Hunter of own hoards FIRSTS_LOW of them spare;
// - Where empty paw spare, trail grabs one of mark with spit in Camp's cave (RESERVE_FIRSTS head ones, RESERVE_FULLS
//   fat ones, one meat pile knapped at dawn), so no bone noting hunter knaps one as that rock one.
constexpr uint64_t FIRSTS_A_HEAP = SCRATCH_CHUNK / SCRATCH_FIRST;
constexpr int64_t FIRSTS_LOW = 32;
constexpr size_t RESERVE_FIRSTS = 32;
constexpr size_t RESERVE_FULLS = 6;
Locked<Spare<Chunk>> RESERVE;
// Lumps grabbed from mark with spit since tail 5-two scratch.
std::atomic<uint64_t> SCRATCH_RESERVED{0};
// Stock hunter's wake (drum beat, lay when head lump wanted and few or empty paw spare).
HANDLE STOCK_WAKE = CreateEventW(nullptr, FALSE, FALSE, nullptr);

// Lumps of bignesses named, planted one behind other in one wet born meat pile, in fire spirit's cave or Camp's;
// empty paw if that rock no such meat pile.
std::vector<Chunk> placed_chunks(const Host& h, std::span<const uint64_t> sizes, bool card) {
    std::vector<Chunk> out;
    uint64_t bytes = 0;
    for (const uint64_t size : sizes) bytes += size;
    Com<ID3D12Heap> heap;
    if (card) {
        if (FAILED(card_heap(h.device.get(), Pool::Bind, bytes, heap))) return out;
    } else {
        // (Not carry up meat pile, whose baskets no twin scratch: trail's stuffs at tail of flights trot into lumps,
        // HostList::prelude.)
        D3D12_HEAP_DESC desc{};
        desc.SizeInBytes = bytes;
        desc.Properties.Type = D3D12_HEAP_TYPE_CUSTOM;
        desc.Properties.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_WRITE_COMBINE;
        desc.Properties.MemoryPoolPreference = D3D12_MEMORY_POOL_L0;
        desc.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS;
        if (FAILED(h.device->CreateHeap(&desc, IID_PPV_ARGS(heap.put()))) || !heap) return out;
        vicious_gpu_hostmem_heap(size_t(Pool::Bind), heap.get());
    }
    uint64_t from = 0;
    for (const uint64_t size : sizes) {
        D3D12_RESOURCE_DESC buffer{};
        buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        buffer.Width = size;
        buffer.Height = buffer.DepthOrArraySize = buffer.MipLevels = 1;
        buffer.SampleDesc = {1, 0};
        buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        Chunk c;
        void* data = nullptr;
        const HRESULT hr = h.device->CreatePlacedResource(
            heap.get(), from, &buffer, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(c.buffer.put()));
        if (FAILED(hr) || !c.buffer || FAILED(c.buffer->Map(0, nullptr, &data)) || !data) break;
        name(c.buffer.get(), [] { return std::string("list scratch"); });
        c.heap = heap;
        c.data = size_t(data);
        c.gpu = c.buffer->GetGPUVirtualAddress();
        c.card = card;
        c.reserve = !card;
        out.push_back(std::move(c));
        from += size;
    }
    if (card) {
        SCRATCH_ON_CARD[0].fetch_add(out.size(), std::memory_order_relaxed);
        SCRATCH_ON_CARD[1].fetch_add(from, std::memory_order_relaxed);
    }
    return out;
}

// Spare lump of `size` pebbles, if that rock one.
std::optional<Chunk> take_spare(uint64_t size) {
    auto chunk = SPARE.lock()->take(size);
    if (!chunk) return std::nullopt;
    ALIVE[3].fetch_sub(1, std::memory_order_relaxed);
    ALIVE[4].fetch_sub(size, std::memory_order_relaxed);
    ALIVE[5].fetch_add(1, std::memory_order_relaxed);
    if (size == SCRATCH_FIRST && SPARE_FIRSTS.fetch_sub(1, std::memory_order_relaxed) == FIRSTS_LOW)
        SetEvent(STOCK_WAKE);
    return chunk;
}

// Meat pile of head lumps more among spare ones; no if empty paw knapped.
bool stock_firsts(const Host& h) {
    const std::vector<uint64_t> sizes(FIRSTS_A_HEAP, SCRATCH_FIRST);
    std::vector<Chunk> made = placed_chunks(h, sizes, true);
    if (made.empty()) return false;
    const uint64_t now = memory::ms_since_start();
    auto spare = SPARE.lock();
    for (Chunk& c : made) {
        // (Grunted for for, so hoarded whatever most.)
        spare->give(std::move(c), SCRATCH_FIRST, UINT64_MAX, now);
        SPARE_FIRSTS.fetch_add(1, std::memory_order_relaxed);
        for (const size_t i : {size_t(1), size_t(3)}) {
            ALIVE[i].fetch_add(1, std::memory_order_relaxed);
            ALIVE[i + 1].fetch_add(SCRATCH_FIRST, std::memory_order_relaxed);
        }
    }
    return true;
}

// Stock's hunter, woken at head lump not dug out spare: mark with spit, next sun spare head lumps and
// SCRATCH_AHEAD's.
void scratch_ahead_start() {
    static std::once_flag once;
    std::call_once(once, [] {
        std::thread([] {
            SetThreadDescription(GetCurrentThread(), L"vicious scratch ahead");
            bool reserved = false;
            for (;;) {
                WaitForSingleObject(STOCK_WAKE, 100);
                const Host* h = host();
                if (!h) continue;
                if (!reserved) {
                    reserved = true;
                    std::vector<uint64_t> sizes(RESERVE_FIRSTS, SCRATCH_FIRST);
                    sizes.insert(sizes.end(), RESERVE_FULLS, SCRATCH_CHUNK);
                    std::vector<Chunk> made = placed_chunks(*h, sizes, false);
                    logf(Level::Debug, TARGET,
                         "list scratch: a reserve of {} chunks in the PC's memory for lists that find none spare, {} "
                         "first chunks kept spare in the card's",
                         made.size(), FIRSTS_LOW);
                    auto reserve = RESERVE.lock();
                    for (size_t i = 0; i < made.size(); i++) reserve->give(std::move(made[i]), sizes[i], UINT64_MAX);
                }
                while (SPARE_FIRSTS.load(std::memory_order_relaxed) < FIRSTS_LOW &&
                       vicious_gpu_cardmem_may_place(SCRATCH_CHUNK) != 0 && stock_firsts(*h)) {
                }
                while (full_kept(*SPARE.lock()) < SCRATCH_AHEAD) {
                    auto chunk = make_chunk(*h, SCRATCH_CHUNK, std::source_location::current());
                    if (!chunk) break;
                    auto back = SPARE.lock()->give(std::move(*chunk), SCRATCH_CHUNK, SPARE_MOST,
                                                   memory::ms_since_start());
                    if (back) {
                        // Trails tossed home enough meanwhile: wave on it trot.
                        ALIVE[1].fetch_sub(1, std::memory_order_relaxed);
                        ALIVE[2].fetch_sub(SCRATCH_CHUNK, std::memory_order_relaxed);
                        break;
                    }
                    ALIVE[3].fetch_add(1, std::memory_order_relaxed);
                    ALIVE[4].fetch_add(SCRATCH_CHUNK, std::memory_order_relaxed);
                    const uint64_t made = SCRATCH_MADE_AHEAD.fetch_add(1, std::memory_order_relaxed) + 1;
                    if (made == 1 || made % 50 == 0)
                        logf(Level::Debug, TARGET, "list scratch: {} chunks made ahead so far",
                             made);
                }
            }
        }).detach();
    });
}

}  // Namespace

std::optional<Chunk> take_chunk(const Host& h, uint64_t size, std::source_location at) {
    if (auto chunk = take_spare(size)) return chunk;
    scratch_ahead_start();
    if (auto chunk = RESERVE.lock()->take(size)) {
        SCRATCH_RESERVED.fetch_add(1, std::memory_order_relaxed);
        SetEvent(STOCK_WAKE);
        return chunk;
    }
    const auto began = std::chrono::steady_clock::now();
    std::optional<Chunk> chunk;
    if (size == SCRATCH_FIRST) {
        // One hunter knaps meat pile of them, those at tail of it grab theirs of it.
        static std::mutex one;
        std::lock_guard held(one);
        chunk = take_spare(size);
        if (!chunk && stock_firsts(h)) chunk = take_spare(size);
    }
    if (!chunk) chunk = make_chunk(h, size, at);
    SCRATCH_MADE.fetch_add(1, std::memory_order_relaxed);
    SCRATCH_MADE_US.fetch_add(
        uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - began).count()),
        std::memory_order_relaxed);
    return chunk;
}

void scratch_line() {
    const auto mb = [](uint64_t b) { return double(b) / 1048576.0; };
    atomic_raise(SCRATCH_PEAK, ALIVE[2].load(std::memory_order_relaxed));
    logf(Level::Debug, TARGET,
         "list scratch since the last line: {} chunks made while lists recorded ({:.1f} ms in "
         "all), {} taken from the reserve in the PC's memory, {} let go past the most kept; {:.1f} MiB alive, {:.1f} MiB "
         "of it spare ({} first chunks), {:.1f} MiB at the most so far",
         SCRATCH_MADE.exchange(0, std::memory_order_relaxed),
         double(SCRATCH_MADE_US.exchange(0, std::memory_order_relaxed)) / 1000.0,
         SCRATCH_RESERVED.exchange(0, std::memory_order_relaxed),
         SCRATCH_LET_GO.exchange(0, std::memory_order_relaxed), mb(ALIVE[2].load(std::memory_order_relaxed)),
         mb(ALIVE[4].load(std::memory_order_relaxed)), SPARE_FIRSTS.load(std::memory_order_relaxed),
         mb(SCRATCH_PEAK.load(std::memory_order_relaxed)));
}

namespace {

// Wet born sand drawing lump of `size` pebbles, counted breathing.
std::optional<Chunk> make_chunk(const Host& h, uint64_t size, std::source_location at) {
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

}  // Namespace

void give_chunks(std::vector<std::pair<Chunk, uint64_t>> chunks) {
    if (chunks.empty()) return;
    std::vector<Chunk> freed;
    {
        const uint64_t now = memory::ms_since_start();
        const uint64_t most = SPARE_MOST;
        // Spares no trail grabbed for as, squinted for one time two.
        uint64_t last = SCRATCH_TRIM_MS.load(std::memory_order_relaxed);
        const bool look =
            now >= last + 1'000 && SCRATCH_TRIM_MS.compare_exchange_strong(last, now, std::memory_order_relaxed);
        const uint64_t cold = look ? scratch_cold_ms() : UINT64_MAX;
        auto spare = SPARE.lock();
        if (now > cold) {
            for (auto& [chunk, size] : spare->cold(now - cold)) {
                const bool first = size == SCRATCH_FIRST;
                if (first) SPARE_FIRSTS.fetch_sub(1, std::memory_order_relaxed);
                // What stock's hunter just knap one more sun stays.
                if (first ? SPARE_FIRSTS.load(std::memory_order_relaxed) < FIRSTS_LOW + int64_t(FIRSTS_A_HEAP)
                          : size == SCRATCH_CHUNK && full_kept(*spare) < SCRATCH_AHEAD) {
                    if (first) SPARE_FIRSTS.fetch_add(1, std::memory_order_relaxed);
                    spare->give(std::move(chunk), size, UINT64_MAX, now);
                    continue;
                }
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
            if (chunk.reserve) {
                RESERVE.lock()->give(std::move(chunk), size, UINT64_MAX);
                continue;
            }
            if (size == SCRATCH_FIRST) SPARE_FIRSTS.fetch_add(1, std::memory_order_relaxed);
            if (auto back = spare->give(std::move(chunk), size, most, now)) {
                if (size == SCRATCH_FIRST) SPARE_FIRSTS.fetch_sub(1, std::memory_order_relaxed);
                ALIVE[1].fetch_sub(1, std::memory_order_relaxed);
                ALIVE[2].fetch_sub(size, std::memory_order_relaxed);
                SCRATCH_LET_GO.fetch_add(1, std::memory_order_relaxed);
                freed.push_back(std::move(*back));
            } else {
                ALIVE[3].fetch_add(1, std::memory_order_relaxed);
                ALIVE[4].fetch_add(size, std::memory_order_relaxed);
            }
        }
    }
    // Wave on trot on big tribe's own hunter: basket's dusk in spirit tamer grab mammoth long, and this hunter that
    // bone notes or lands.
    if (!freed.empty()) retire(std::move(freed));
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
    reuse(sets_held);
    reuse(held);
    reuse(refreshed);
    reuse(textures);
    reuse(writes);
    reuse(backs);
    reuse(wrote);
    reuse(texture_backs);
    reuse(readbacks);
    reuse(readback_backs);
    indirect_used = 0;
    six.clear();
    reuse(open_uses);
    at_close.reuse();
#ifdef VICIOUS_DIAGNOSTICS
    heap_constants.reuse();
    fed_reads.reuse();
#endif
    ends_at_write = false;
    rt_boundary.clear();
    sums_.clear();
}

Deferred::~Deferred() {
    ALIVE[6].fetch_sub(uploads.size(), std::memory_order_relaxed);
    ALIVE[7].fetch_sub(upload_bytes, std::memory_order_relaxed);
}

}  // Namespace vicious::gpu::host

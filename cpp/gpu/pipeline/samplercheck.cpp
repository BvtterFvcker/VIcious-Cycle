// A look at the start: do kept pipelines still read through the right samplers?
//
// On an NVIDIA card a compiled pipeline holds the places its fixed samplers
// have in a table of the device's (host.cpp, SAMPLER_ORDER). They are made
// first and in one order in every run; a program that is in the process before
// the layer, an overlay or a mod, can make some of its own ahead of them, and
// every kept pipeline then reads through a neighbour's: blotchy skin, broken
// textures, blocky shadows, and nothing reports an error.
//
// One small program that reads a tiny picture through every sampler of the
// table is kept on disk as the pipelines are. It runs once, beside the same
// program with the samplers in a heap, where no place is taken for granted.
// Where the two differ the log names the samplers. Nothing else changes: this
// says how often it happens. VICIOUS_SAMPLER_CHECK=0 leaves it out.
#include "gpu/pipeline/shared.h"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include "bridge/gpuresource.h"
#include "gpu/host/host.h"
#include "gpu/resource/resource.h"

namespace vicious::gpu::pipeline {

namespace {

using resource::Com;

constexpr const char* TARGET = "vicious_gpu::pipeline::host";
constexpr uint32_t SIDE = 8, LEVELS = 4, READS = 4, ROW = 256;
constexpr UINT64 ANSWERS = 4096;
// A program of this kind has places for sixteen samplers.
constexpr size_t PART = 16;

// The program for `samplers`: four reads through each, chosen so that the way
// it filters, wraps and picks its level all show.
std::string program(const std::vector<D3D12_STATIC_SAMPLER_DESC>& samplers) {
    std::string text = "Texture2D<float> T : register(t0);\nRWByteAddressBuffer Out : register(u0);\n";
    std::string body;
    for (size_t i = 0; i < samplers.size(); ++i) {
        const bool compares = (uint32_t(samplers[i].Filter) >> 7 & 3) == 1;
        text += std::format("{} S{} : register(s{});\n", compares ? "SamplerComparisonState" : "SamplerState", i, i);
        const size_t to = i * READS * 4;
        body += compares ? std::format("Out.Store4({1}, asuint(float4(T.SampleCmpLevelZero(S{0}, float2(1.3, -0.4), 0.5), "
                                       "T.SampleCmpLevelZero(S{0}, float2(0.41, 0.37), 0.3), T.SampleCmpLevelZero(S{0}, "
                                       "float2(-0.2, 0.63), 0.6), T.SampleCmpLevelZero(S{0}, float2(0.9, 1.2), 0.4))));\n", i, to)
                         : std::format("Out.Store4({1}, asuint(float4(T.SampleLevel(S{0}, float2(1.3, -0.4), 0.6), "
                                       "T.SampleGrad(S{0}, float2(0.41, 0.37), float2(0.5, 0), float2(0, 0.06)), "
                                       "T.SampleLevel(S{0}, float2(-0.2, 0.63), 1.3), T.SampleGrad(S{0}, float2(0.9, 1.2), "
                                       "float2(0.2, 0), float2(0, 0.2)))));\n", i, to);
    }
    return text + "[numthreads(1, 1, 1)] void main() {\n" + body + "}\n";
}

void bytes_into(void* ctx, const uint8_t* bytes, size_t len) { static_cast<std::vector<uint8_t>*>(ctx)->assign(bytes, bytes + len); }

// The root signature: the picture, the answers, and the samplers fixed or in a heap.
Com<ID3D12RootSignature> root_of(ID3D12Device* device, const std::vector<D3D12_STATIC_SAMPLER_DESC>& samplers, bool fixed) {
    D3D12_DESCRIPTOR_RANGE picture{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 0};
    const UINT number = UINT(samplers.size());
    const D3D12_DESCRIPTOR_RANGE of_samplers{D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER, number, 0, 0, 0};
    std::vector<D3D12_STATIC_SAMPLER_DESC> placed = samplers;
    for (UINT k = 0; k < number; ++k) placed[k].ShaderRegister = k, placed[k].RegisterSpace = 0;
    D3D12_ROOT_PARAMETER p[3]{};
    p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    p[0].DescriptorTable = {1, &picture};
    p[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    p[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    p[2].DescriptorTable = {1, &of_samplers};
    D3D12_ROOT_SIGNATURE_DESC d{};
    d.NumParameters = fixed ? 2 : 3;
    d.pParameters = p;
    d.NumStaticSamplers = fixed ? number : 0;
    d.pStaticSamplers = fixed ? placed.data() : nullptr;
    Com<ID3DBlob> blob;
    Com<ID3D12RootSignature> root;
    if (SUCCEEDED(D3D12SerializeRootSignature(&d, D3D_ROOT_SIGNATURE_VERSION_1, blob.put(), nullptr)))
        device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(root.put()));
    return root;
}

struct Check {
    Com<ID3D12Device> device;
    std::vector<D3D12_STATIC_SAMPLER_DESC> samplers;
    std::vector<uint8_t> code;
    Com<ID3D12RootSignature> fixed, loose;
    Com<ID3D12DescriptorHeap> views, heap;
    Com<ID3D12Resource> picture, up, answers;
    ID3D12CommandQueue* queue = nullptr;  // cave's own fire, never dig new
    Com<ID3D12CommandAllocator> allocator;
    Com<ID3D12GraphicsCommandList> list;
    Com<ID3D12Fence> fence;

    bool buffer(UINT64 bytes, D3D12_HEAP_TYPE where, D3D12_RESOURCE_FLAGS flags, Com<ID3D12Resource>& out) {
        D3D12_HEAP_PROPERTIES h{};
        h.Type = where;
        if (where == D3D12_HEAP_TYPE_CUSTOM) h.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_WRITE_BACK, h.MemoryPoolPreference = D3D12_MEMORY_POOL_L0;
        D3D12_RESOURCE_DESC d{};
        d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        d.Width = bytes;
        d.Height = d.DepthOrArraySize = d.MipLevels = 1;
        d.SampleDesc.Count = 1;
        d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        d.Flags = flags;
        return SUCCEEDED(device->CreateCommittedResource(&h, D3D12_HEAP_FLAG_NONE, &d, where == D3D12_HEAP_TYPE_UPLOAD ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COMMON,
                                                         nullptr, IID_PPV_ARGS(out.put())));
    }

    bool ready() {
        const std::string text = program(samplers);
        int32_t failed = 0;
        if (vicious_gpu_planes_compile(text.data(), text.size(), "main", "cs_5_1", bytes_into, &code, &failed) == 0) return false;
        fixed = root_of(device.get(), samplers, true);
        loose = root_of(device.get(), samplers, false);
        D3D12_RESOURCE_DESC d{};
        d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        d.Width = d.Height = SIDE;
        d.DepthOrArraySize = 1;
        d.MipLevels = LEVELS;
        d.Format = DXGI_FORMAT_R16_UNORM;
        d.SampleDesc.Count = 1;
        D3D12_HEAP_PROPERTIES card{};
        card.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_DESCRIPTOR_HEAP_DESC of_views{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0},
            of_samplers{D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, UINT(samplers.size()), D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
        if (!fixed || !loose || FAILED(device->CreateCommittedResource(&card, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(picture.put()))) ||
            !buffer(UINT64(ROW) * SIDE * LEVELS, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_FLAG_NONE, up) ||
            !buffer(ANSWERS * 2, D3D12_HEAP_TYPE_CUSTOM, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, answers) ||
            FAILED(device->CreateDescriptorHeap(&of_views, IID_PPV_ARGS(views.put()))) || FAILED(device->CreateDescriptorHeap(&of_samplers, IID_PPV_ARGS(heap.put()))) ||
            FAILED(device->CreateCommandAllocator(host::queues::compute_type(), IID_PPV_ARGS(allocator.put()))) ||
            FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(fence.put()))))
            return false;
        uint8_t* to = nullptr;
        if (FAILED(up->Map(0, nullptr, reinterpret_cast<void**>(&to)))) return false;
        for (uint32_t level = 0; level < LEVELS; ++level)
            for (uint32_t y = 0; y < SIDE; ++y)
                for (uint32_t x = 0; x < SIDE; ++x) {
                    const uint16_t v = uint16_t((x * 7 + y * 13 + level * 29 + 1) * 40503u >> 3);
                    std::memcpy(to + (level * SIDE + y) * ROW + x * 2, &v, 2);
                }
        up->Unmap(0, nullptr);
        device->CreateShaderResourceView(picture.get(), nullptr, views->GetCPUDescriptorHandleForHeapStart());
        const UINT step = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER);
        for (size_t i = 0; i < samplers.size(); ++i) {
            const D3D12_STATIC_SAMPLER_DESC& s = samplers[i];
            const float edge = s.BorderColor == D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE ? 1.0f : 0.0f;
            const D3D12_SAMPLER_DESC own{s.Filter, s.AddressU, s.AddressV, s.AddressW, s.MipLODBias, s.MaxAnisotropy, s.ComparisonFunc,
                                         {edge, edge, edge, s.BorderColor == D3D12_STATIC_BORDER_COLOR_TRANSPARENT_BLACK ? 0.0f : 1.0f}, s.MinLOD, s.MaxLOD};
            device->CreateSampler(&own, {heap->GetCPUDescriptorHandleForHeapStart().ptr + i * step});
        }
        return true;
    }

    HRESULT pipeline(ID3D12RootSignature* root, const std::vector<uint8_t>& kept, Com<ID3D12PipelineState>& out) const {
        D3D12_COMPUTE_PIPELINE_STATE_DESC d{};
        d.pRootSignature = root;
        d.CS = {code.data(), code.size()};
        d.CachedPSO = {kept.empty() ? nullptr : kept.data(), kept.size()};
        return device->CreateComputePipelineState(&d, IID_PPV_ARGS(out.put()));
    }

    // Both forms run; how many samplers they read differently through, by place; none: the card did not answer.
    std::optional<std::vector<size_t>> differ(ID3D12PipelineState* with_fixed, ID3D12PipelineState* with_loose) {
        list = {};
        allocator->Reset();
        if (FAILED(device->CreateCommandList(0, host::queues::compute_type(), allocator.get(), nullptr, IID_PPV_ARGS(list.put())))) return std::nullopt;
        if (!filled) {
            for (UINT level = 0; level < LEVELS; ++level) {
                D3D12_TEXTURE_COPY_LOCATION to{}, from{};
                to.pResource = picture.get();
                to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
                to.SubresourceIndex = level;
                from.pResource = up.get();
                from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
                from.PlacedFootprint = {UINT64(level) * SIDE * ROW, {DXGI_FORMAT_R16_UNORM, SIDE >> level, SIDE >> level, 1, ROW}};
                list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
            }
            D3D12_RESOURCE_BARRIER read{};
            read.Transition = {picture.get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE};
            list->ResourceBarrier(1, &read);
            filled = true;
        }
        ID3D12DescriptorHeap* const both[] = {views.get(), heap.get()};
        list->SetDescriptorHeaps(2, both);
        for (int k = 0; k < 2; ++k) {
            list->SetComputeRootSignature(k ? loose.get() : fixed.get());
            list->SetPipelineState(k ? with_loose : with_fixed);
            list->SetComputeRootDescriptorTable(0, views->GetGPUDescriptorHandleForHeapStart());
            list->SetComputeRootUnorderedAccessView(1, answers->GetGPUVirtualAddress() + ANSWERS * k);
            if (k) list->SetComputeRootDescriptorTable(2, heap->GetGPUDescriptorHandleForHeapStart());
            list->Dispatch(1, 1, 1);
        }
        if (FAILED(list->Close())) return std::nullopt;
        ID3D12CommandList* const run[] = {list.get()};
        queue->ExecuteCommandLists(1, run);
        if (FAILED(queue->Signal(fence.get(), ++stamp)) || FAILED(fence->SetEventOnCompletion(stamp, nullptr))) return std::nullopt;
        const uint8_t* got = nullptr;
        const D3D12_RANGE all{0, SIZE_T(ANSWERS * 2)}, none{0, 0};
        if (FAILED(answers->Map(0, &all, reinterpret_cast<void**>(const_cast<uint8_t**>(&got))))) return std::nullopt;
        std::vector<size_t> others;
        for (size_t i = 0; i < samplers.size(); ++i) {
            std::array<float, READS> a, b;
            std::memcpy(a.data(), got + i * sizeof a, sizeof a);
            std::memcpy(b.data(), got + ANSWERS + i * sizeof b, sizeof b);
            for (size_t k = 0; k < READS; ++k)
                if (!(std::abs(a[k] - b[k]) < 1.0f / 512.0f)) {
                    others.push_back(i);
                    break;
                }
        }
        answers->Unmap(0, &none);
        return others;
    }
    bool filled = false;
    UINT64 stamp = 0;
};

// The samplers from `first` on, a program's worth: the places read through others; none: no answer.
struct Part {
    std::vector<size_t> others;
    bool had = false;
};
std::optional<Part> part(ID3D12Device* device, ID3D12CommandQueue* queue, std::vector<D3D12_STATIC_SAMPLER_DESC> samplers, size_t first) {
    uint64_t name = 0xcbf29ce484222325ull;
    for (const D3D12_STATIC_SAMPLER_DESC& s : samplers) {
        uint8_t bytes[offsetof(D3D12_STATIC_SAMPLER_DESC, ShaderRegister)];
        std::memcpy(bytes, &s, sizeof bytes);
        for (const uint8_t b : bytes) name = (name ^ b) * 0x100000001b3ull;
    }
    const std::filesystem::path file = *blobs_dir() / std::format(L"sampler-check-{:016x}.bin", name);
    Check c;
    c.device = Com<ID3D12Device>::share(device);
    c.queue = queue;
    c.samplers = std::move(samplers);
    if (!c.ready()) return std::nullopt;
    Part out;
    Com<ID3D12PipelineState> kept, loose;
    std::vector<uint8_t> blob;
    out.had = read_file(file, blob, nullptr) && !blob.empty() && SUCCEEDED(c.pipeline(c.fixed.get(), blob, kept)) && kept;
    if (!out.had && FAILED(c.pipeline(c.fixed.get(), {}, kept))) return std::nullopt;
    if (FAILED(c.pipeline(c.loose.get(), {}, loose))) return std::nullopt;
    const auto others = c.differ(kept.get(), loose.get());
    if (!others) return std::nullopt;
    for (const size_t i : *others) out.others.push_back(first + i);
    // (Only what is right is kept for the next run.)
    Com<ID3DBlob> own;
    if (out.had || !others->empty() || FAILED(kept->GetCachedBlob(own.put())) || !own) return out;
    std::string error;
    write_file(file, {std::span(static_cast<const uint8_t*>(own->GetBufferPointer()), own->GetBufferSize())}, error);
    return out;
}

void run(ID3D12Device* device, const std::vector<D3D12_STATIC_SAMPLER_DESC>& samplers) {
    // Cave still go up? Sit. Whole cave stand first (this ask sleep till then), then sniff.
    const host::Host* cave = host::host();
    if (!cave) return;
    ID3D12CommandQueue* const fire = cave->queues[host::queues::COMPUTE].get();
    if (!fire) return;
    // (The folder of kept pipelines is named a moment after the device is made.)
    for (int i = 0; i < 100 && !blobs_dir(); ++i) Sleep(100);
    if (!blobs_dir()) return;
    const auto began = std::chrono::steady_clock::now();
    std::string places;
    size_t wrong = 0;
    bool had = true;
    for (size_t from = 0; from < samplers.size(); from += PART) {
        const size_t to = (std::min)(samplers.size(), from + PART);
        const auto got = part(device, fire, {samplers.begin() + from, samplers.begin() + to}, from);
        if (!got) return logf(Level::Info, TARGET, "static samplers: the look at a kept pipeline's got no answer");
        had &= got->had;
        wrong += got->others.size();
        for (const size_t i : got->others) places += std::format(" {}", i);
    }
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - began).count();
    if (wrong == 0) return logf(Level::Info, TARGET, "static samplers: a {} pipeline reads through the right ones, all {} ({} ms)", had ? "kept" : "new", samplers.size(), ms);
    logf(Level::Warn, TARGET,
         "static samplers: a {} pipeline reads through other ones at {} of {} places ({}): a program that is in the game's process, an "
         "overlay or a mod, made its own first. Textures and shadows can look wrong in this run",
         had ? "kept" : "new", wrong, samplers.size(), places.substr(1));
}

}  // namespace

// `samplers`: those just made on `device`, in their order.
void sampler_check(ID3D12Device* device, std::vector<D3D12_STATIC_SAMPLER_DESC> samplers) {
    // Big cook day: no sniff. Second fire dug next to first fire = sky fall blue, three time.
    if (env("VICIOUS_SAMPLER_CHECK") == "0" || samplers.empty() || prepare_only()) return;
    std::thread([device = Com<ID3D12Device>::share(device), samplers = std::move(samplers)] {
        SetThreadDescription(GetCurrentThread(), L"vicious sampler check");
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        run(device.get(), samplers);
    }).detach();
}

}  // namespace vicious::gpu::pipeline

// The driver's own programs that build ray tracing structures, run once before
// the world.
//
// AMD's driver compiles them at their first use, one for each kind of build.
// On a first start with an empty driver cache that first use is in the middle
// of a frame with rays, which then waits so long that Windows takes the card
// back. Here every kind goes once while the game still loads: small and large
// shapes, each form of corners and indices, a shape that is refitted, one that
// is shrunk, one that is moved, and the lists of shapes above them. Nothing of
// it is kept.
//
// By itself on AMD's cards; VICIOUS_RT_WARM_BUILDS=1 or 0 says it for any.
#include "gpu/rt/rt.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <memory>
#include <thread>
#include <variant>
#include <vector>

#include "bridge/translator.h"
#include "gpu/rt/toldcorners.h"

namespace vicious::gpu::rt {

namespace {

using Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS;
constexpr Flags SHRUNK = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE |
                         D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_COMPACTION;
constexpr Flags REFIT = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD |
                        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_UPDATE;
constexpr Flags TRACED = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
constexpr Flags QUICK = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD;
constexpr uint32_t MANY_TRIANGLES = 16384, MANY_SHAPES = 4096;

struct Form {
    DXGI_FORMAT format;
    uint32_t stride;
};
constexpr Form FORMS[] = {{DXGI_FORMAT_R32G32B32_FLOAT, 12},    {DXGI_FORMAT_R16G16B16A16_FLOAT, 8},
                          {DXGI_FORMAT_R16G16B16A16_SNORM, 8},  {DXGI_FORMAT_R32G32_FLOAT, 8},
                          {DXGI_FORMAT_R16G16_FLOAT, 4},        {DXGI_FORMAT_R16G16_SNORM, 4}};
constexpr DXGI_FORMAT INDICES[] = {DXGI_FORMAT_UNKNOWN, DXGI_FORMAT_R16_UINT, DXGI_FORMAT_R32_UINT};

struct Work {
    const host::Host& h;
    host::HostList& list;
    ID3D12GraphicsCommandList4* l4;
    ID3D12Device5* device;
    uint32_t builds = 0;
    bool failed = false;

    // `n` corners of small triangles in rows, in the form `f`.
    uint64_t corners(const Form& f, uint32_t n) {
        std::vector<uint8_t> bytes(size_t(n) * f.stride);
        for (uint32_t i = 0; i < n; ++i) {
            const uint32_t t = i / 3, k = i % 3;
            const float at[3] = {float(t % 128) / 64.0f - 1.0f + (k == 1 ? 0.008f : 0.0f),
                                 float(t / 128 % 128) / 64.0f - 1.0f + (k == 2 ? 0.008f : 0.0f), 0.5f};
            uint8_t* const to = bytes.data() + size_t(i) * f.stride;
            if (f.format == DXGI_FORMAT_R32G32B32_FLOAT || f.format == DXGI_FORMAT_R32G32_FLOAT) {
                std::memcpy(to, at, f.stride);
                continue;
            }
            // (Halves here lie between 0.5 and 1, where their bits follow the value.)
            const bool half = f.format == DXGI_FORMAT_R16G16B16A16_FLOAT || f.format == DXGI_FORMAT_R16G16_FLOAT;
            for (uint32_t c = 0; c < f.stride / 2; ++c) {
                const float v = c < 3 ? at[c] : 0.0f;
                const uint16_t word = half ? uint16_t(0x3800 + uint32_t((v + 1.0f) * 0.49f * 1024.0f)) : uint16_t(int16_t(v * 32000.0f));
                std::memcpy(to + c * 2, &word, 2);
            }
        }
        return up(bytes);
    }

    uint64_t numbers(DXGI_FORMAT form, uint32_t n) {
        const size_t each = form == DXGI_FORMAT_R16_UINT ? 2 : 4;
        std::vector<uint8_t> bytes(n * each);
        for (uint32_t i = 0; i < n; ++i) std::memcpy(bytes.data() + i * each, &i, each);
        return up(bytes);
    }

    uint64_t up(const std::vector<uint8_t>& bytes) {
        auto made = h.shared_buffer(memory::Pool::RayTracing, std::max<uint64_t>(bytes.size(), 256));
        if (!made) return failed = true, 0;
        std::memcpy(made->second, bytes.data(), bytes.size());
        list.keep(made->first.get());
        return made->first->GetGPUVirtualAddress();
    }

    D3D12_RAYTRACING_GEOMETRY_DESC shape(const Form& f, DXGI_FORMAT index, uint32_t triangles) {
        // (Two bytes count to 65,535: a larger shape has its corners named again.)
        const uint32_t n = std::min(triangles * 3, 65535u);
        D3D12_RAYTRACING_GEOMETRY_DESC d{};
        d.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
        d.Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
        auto& t = d.Triangles;
        t.VertexFormat = f.format;
        t.VertexCount = n;
        t.VertexBuffer = {corners(f, n), f.stride};
        t.IndexFormat = index;
        if (index != DXGI_FORMAT_UNKNOWN) {
            t.IndexCount = n;
            t.IndexBuffer = numbers(index, n);
        }
        return d;
    }

    // One build behind a barrier; the structure's address, 0 when the card has no room for it.
    uint64_t build(const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS& in, uint64_t onto = 0) {
        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info{};
        const bool told = told_prebuild(device, in, &info);
        if (!told) device->GetRaytracingAccelerationStructurePrebuildInfo(&in, &info);
        const std::shared_ptr<Transient> scratch =
            transient(std::max<uint64_t>(onto ? info.UpdateScratchDataSizeInBytes : info.ScratchDataSizeInBytes, 256), "ray tracing scratch");
        const uint64_t to = onto ? onto : room(info.ResultDataMaxSizeInBytes);
        if (!scratch || !to || info.ResultDataMaxSizeInBytes == 0) return failed = true, 0;
        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC d{};
        d.DestAccelerationStructureData = to;
        d.SourceAccelerationStructureData = onto;
        d.ScratchAccelerationStructureData = scratch->resource->GetGPUVirtualAddress();
        d.Inputs = in;
        if (!told || !told_build(l4, d, nullptr)) l4->BuildRaytracingAccelerationStructure(&d, 0, nullptr);
        list.hold(host::Retired::of(std::shared_ptr<Transient>(scratch)));
        wait();
        ++builds;
        return to;
    }

    uint64_t room(uint64_t bytes) {
        Com<ID3D12Resource> made = buffer(bytes, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE, "ray tracing structure");
        if (!made) return failed = true, 0;
        list.keep(made.get());
        return made->GetGPUVirtualAddress();
    }

    void wait() {
        D3D12_RESOURCE_BARRIER all{};
        all.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        l4->ResourceBarrier(1, &all);
    }

    uint64_t shapes(const std::vector<D3D12_RAYTRACING_GEOMETRY_DESC>& of, Flags flags, uint64_t onto = 0) {
        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS in{};
        in.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
        in.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
        in.Flags = onto ? flags | D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PERFORM_UPDATE : flags;
        in.NumDescs = UINT(of.size());
        in.pGeometryDescs = of.data();
        return build(in, onto);
    }

    void above(uint64_t shape_at, uint32_t n, Flags flags) {
        std::vector<uint8_t> bytes(size_t(n) * sizeof(D3D12_RAYTRACING_INSTANCE_DESC));
        for (uint32_t i = 0; i < n; ++i) {
            D3D12_RAYTRACING_INSTANCE_DESC d{};
            d.Transform[0][0] = d.Transform[1][1] = d.Transform[2][2] = 1.0f;
            d.Transform[0][3] = float(i % 64) * 3.0f;
            d.Transform[1][3] = float(i / 64) * 3.0f;
            d.InstanceMask = 0xFF;
            d.AccelerationStructure = shape_at;
            std::memcpy(bytes.data() + i * sizeof d, &d, sizeof d);
        }
        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS in{};
        in.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
        in.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
        in.Flags = flags;
        in.NumDescs = n;
        in.InstanceDescs = up(bytes);
        if (!failed) build(in);
    }

    void copied(uint64_t from, const std::vector<D3D12_RAYTRACING_GEOMETRY_DESC>& of, Flags flags,
                D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE how) {
        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS in{};
        in.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
        in.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
        in.Flags = flags;
        in.NumDescs = UINT(of.size());
        in.pGeometryDescs = of.data();
        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info{};
        if (!told_prebuild(device, in, &info)) device->GetRaytracingAccelerationStructurePrebuildInfo(&in, &info);
        const uint64_t to = room(info.ResultDataMaxSizeInBytes);
        if (!to) return;
        l4->CopyRaytracingAccelerationStructure(to, from, how);
        wait();
        ++builds;
    }

    void all() {
        std::vector<D3D12_RAYTRACING_GEOMETRY_DESC> each;
        for (const Form& f : FORMS)
            for (const DXGI_FORMAT index : INDICES) each.push_back(shape(f, index, 1));
        const std::vector<D3D12_RAYTRACING_GEOMETRY_DESC> one{shape(FORMS[0], DXGI_FORMAT_R16_UINT, 1)},
            many{shape(FORMS[0], DXGI_FORMAT_R16_UINT, MANY_TRIANGLES)};
        if (failed) return;
        const std::vector<D3D12_RAYTRACING_GEOMETRY_DESC>* const sets[] = {&one, &many, &each};
        for (const auto* const of : sets) {
            const uint64_t shrunk = shapes(*of, SHRUNK), refit = shapes(*of, REFIT);
            if (failed) return;
            shapes(*of, REFIT, refit);
            copied(shrunk, *of, SHRUNK, D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE_COMPACT);
            copied(shrunk, *of, SHRUNK, D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE_CLONE);
            if (of != &one || failed) continue;
            for (const Flags flags : {TRACED, QUICK})
                for (const uint32_t n : {1u, MANY_SHAPES}) above(shrunk, n, flags);
        }
    }
};

void run() {
    const host::Host* const h = host::host();
    ID3D12Device5* d5 = nullptr;
    if (!h || FAILED(h->device->QueryInterface(__uuidof(ID3D12Device5), reinterpret_cast<void**>(&d5))) || !d5) return;
    const Com<ID3D12Device5> device(d5);
    auto made = h->new_list();
    if (!std::holds_alternative<std::unique_ptr<host::HostList>>(made)) return;
    const std::unique_ptr<host::HostList> list = std::move(std::get<std::unique_ptr<host::HostList>>(made));
    ID3D12GraphicsCommandList4* l4 = nullptr;
    if (FAILED(list->list->QueryInterface(__uuidof(ID3D12GraphicsCommandList4), reinterpret_cast<void**>(&l4))) || !l4) return;
    const Com<ID3D12GraphicsCommandList4> held(l4);
    const auto began = std::chrono::steady_clock::now();
    Work w{*h, *list, l4, device.get()};
    w.all();
    list->close();
    const host::HostList* const runs[] = {list.get()};
    h->execute(runs);
    // (Said as the host's: a release log leaves this area's own lines out.)
    logf(w.failed ? Level::Warn : Level::Info, "vicious_gpu::host",
         "host ray tracing: the driver's own programs for structures are asked for before the world: {} builds in {} ms{}", w.builds,
         std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - began).count(),
         w.failed ? "; no memory for the rest" : "");
}

}  // namespace

void warm_builds() {
    const std::string v = env("VICIOUS_RT_WARM_BUILDS");
    if (v == "0" || (v != "1" && vicious_translator_host_vendor() != 0x1002)) return;
    static std::atomic<bool> begun{false};
    if (begun.exchange(true, std::memory_order_relaxed)) return;
    std::thread([] {
        SetThreadDescription(GetCurrentThread(), L"vicious ray tracing builders");
        run();
    }).detach();
}

}  // namespace vicious::gpu::rt

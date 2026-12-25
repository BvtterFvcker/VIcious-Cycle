// NVIDIA's NGX as its core library gives it: the functions, and the parameter
// maps called through their table of virtual functions (dlss.cpp sets it up;
// DLSS's upscaling and neural rendering, neural.cpp, both go through it).
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

namespace vicious::gpu::present::nvngx {

// NVSDK_NGX_Parameter: a C++ object, its virtual function table first.
struct Params {
    const uintptr_t* vtable;
};

// The core's exports (__cdecl, the Win64 convention).
using GetParams = uint32_t (*)(Params** out);
using DestroyParams = uint32_t (*)(Params* params);
using CreateFeature = uint32_t (*)(void* list, int32_t feature, Params* params, void** handle);
using EvaluateFeature = uint32_t (*)(void* list, const void* handle, const Params* params, const void* progress);
using ReleaseFeature = uint32_t (*)(void* handle);

// NVSDK_NGX_SUCCEED.
inline bool succeeded(uint32_t result) { return (result & 0xFFF0'0000) != 0xBAD0'0000; }

// Where each Set and Get overload of NVSDK_NGX_Parameter is in its table.
// Declared: Set for u64, f32, f64, u32, i32, D3D11, D3D12, pointer, the same
// eight Get, then Reset. MSVC places the overloads of one name in reverse
// order of declaration; which layout the core has is found at start (probe).
struct Layout {
    size_t set_u32;
    size_t set_i32;
    size_t set_f32;
    size_t set_d3d12;
    size_t get_u32;
    size_t get_i32;
    size_t get_f32;
    const char* name;
};

// A parameter map of NGX's and the layout of its table.
struct Map {
    Params* params;
    Layout layout;

    // (A live map from the core; its table has 17 entries and every index
    // here is below that.)
    uintptr_t slot(size_t index) const { return params->vtable[index]; }

    void set_u32(const char* name, uint32_t value) const {
        reinterpret_cast<void (*)(Params*, const char*, uint32_t)>(slot(layout.set_u32))(params, name, value);
    }
    void set_i32(const char* name, int32_t value) const {
        reinterpret_cast<void (*)(Params*, const char*, int32_t)>(slot(layout.set_i32))(params, name, value);
    }
    void set_f32(const char* name, float value) const {
        reinterpret_cast<void (*)(Params*, const char*, float)>(slot(layout.set_f32))(params, name, value);
    }
    // NGX holds no reference to the resource.
    void set_resource(const char* name, void* value) const {
        reinterpret_cast<void (*)(Params*, const char*, void*)>(slot(layout.set_d3d12))(params, name, value);
    }
    // A plain pointer, a function's among them (the Set at the table's near or
    // far end, by the layout).
    void set_pointer(const char* name, void* value) const {
        reinterpret_cast<void (*)(Params*, const char*, void*)>(slot(layout.set_d3d12 == 1 ? 0 : 7))(params, name, value);
    }
    // A Get overload into eight bytes (wider than any of the kinds read).
    std::optional<uint64_t> get(size_t index, const char* name) const {
        uint64_t out = 0;
        const uint32_t result =
            reinterpret_cast<uint32_t (*)(const Params*, const char*, uint64_t*)>(slot(index))(params, name, &out);
        if (!succeeded(result)) return std::nullopt;
        return out;
    }
    std::optional<int32_t> get_i32(const char* name) const {
        const auto v = get(layout.get_i32, name);
        if (!v) return std::nullopt;
        return int32_t(uint32_t(*v));
    }
    std::optional<uint32_t> get_u32(const char* name) const {
        const auto v = get(layout.get_u32, name);
        if (!v) return std::nullopt;
        return uint32_t(*v);
    }
};

// The core's functions and what init gave.
struct Ngx {
    GetParams allocate;
    DestroyParams destroy;
    CreateFeature create;
    EvaluateFeature evaluate;
    ReleaseFeature release;
    Layout layout;
    uint32_t preset;
};

}  // namespace vicious::gpu::present::nvngx

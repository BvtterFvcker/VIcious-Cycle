// The device titles get from device creation, laid out as their inlined
// code expects: the object header, then device fields. Its table starts
// like the PC device interface (IUnknown, the object methods, then the
// device methods in PC order); console additions follow. Methods we have
// not written log their table offset and fail, so a run shows what to
// write next.
#include "gpu/common.h"

#include <algorithm>

namespace vicious::gpu {
extern const Iid DXGI_DEVICE_IIDS[3];
bool device_is(const uint8_t* iid);
const void* device_object();
const void* dxgi_device();
void frame_methods(const void** table);
HRESULT fence_create(const void*, uint64_t initial, uint32_t flags, const uint8_t* iid, const void** out);
HRESULT root_create(const void*, uint32_t, const uint8_t* blob, size_t size, const uint8_t* iid, const void** out);
HRESULT signature_create(const void*, const void* desc, const void*, const uint8_t* iid, const void** out);
}  // namespace vicious::gpu

extern "C" {
// The device interface id (the same as on PC). Titles also import it as
// data.
const uint8_t vicious_gpu_device_iid[16] = {0xf1, 0x19, 0x98, 0x18, 0xb6, 0x1d, 0x57, 0x4b,
                                            0xbe, 0x54, 0x18, 0x21, 0x33, 0x9b, 0x85, 0xf7};
}

namespace {

using namespace vicious::gpu;
constexpr std::string_view TARGET = "vicious_gpu::device";

// What D3D returns when none of the requested feature levels is supported.
constexpr HRESULT UNSUPPORTED = int32_t(0x887A0004u);

// The levels the device answers to, as on PC: ID3D12Device1 to
// ID3D12Device8, and ID3D12Device11, which the title creates its device
// as. Each level's table is the one before plus its methods.
constexpr Iid LEVEL_IIDS[9] = {
    guid(0x77acce80, 0x638e, 0x4e65, {0x88, 0x95, 0xc1, 0xf2, 0x33, 0x86, 0x86, 0x3e}),
    guid(0x30baa41e, 0xb15b, 0x475c, {0xa0, 0xbb, 0x1a, 0xf5, 0xc5, 0xb6, 0x43, 0x28}),
    guid(0x81dadc15, 0x2bad, 0x4392, {0x93, 0xc5, 0x10, 0x13, 0x45, 0xc4, 0xaa, 0x98}),
    guid(0xe865df17, 0xa9ee, 0x46f9, {0xa4, 0x63, 0x30, 0x98, 0x31, 0x5a, 0xa2, 0xe5}),
    guid(0x8b4f173b, 0x2fea, 0x4b80, {0x8f, 0x58, 0x43, 0x07, 0x19, 0x1a, 0xb9, 0x5d}),
    guid(0xc70b221b, 0x40e4, 0x4a17, {0x89, 0xaf, 0x02, 0x5a, 0x07, 0x27, 0xa6, 0xdc}),
    guid(0x5c014b53, 0x68a1, 0x4b9b, {0x8b, 0xd1, 0xdd, 0x60, 0x46, 0xb9, 0x35, 0x8b}),
    guid(0x728f1fa2, 0xea11, 0x4a9f, {0x9b, 0x52, 0x9b, 0x42, 0xa4, 0x84, 0xd5, 0xc9}),
    guid(0x5405c344, 0xd457, 0x444e, {0xb4, 0xdd, 0x23, 0x66, 0xe4, 0x5a, 0xee, 0x39}),
};

// The interface version these layouts were checked against (2.4). Both
// Minecraft (March 2022) and the title (April 2026) pass it.
constexpr uint32_t CHECKED_VERSION = 0x00020004;

// Feature level 12_2, what the console hardware supports.
constexpr uint32_t HIGHEST_FEATURE_LEVEL = 0xc200;

struct Device {
    Object object;
    // GPU address of a null constant buffer; none yet.
    uint64_t null_constant_buffer = 0;
    // Byte 0 non-zero: calls the title would otherwise inline come to the
    // table. The rest is reserved.
    uint32_t out_of_line[16] = {1};
};
static_assert(sizeof(Device) == 0x58);

// One device per process, as on the console.
Device g_device;

// Set when the title creates the device as ID3D12Device11. Its lists and
// queues then have the newer layouts (two more methods each), although the
// interface version stays 2.4.
// shortcut: the creation interface is the only sign of the newer layouts
// we have (the title, April 2026, versus Minecraft, March 2022); look for
// a better one if a title breaks the rule.
std::atomic<bool> g_newer{false};

std::string guid_text(const uint8_t* g) {
    uint32_t a = uint32_t(g[0]) | uint32_t(g[1]) << 8 | uint32_t(g[2]) << 16 | uint32_t(g[3]) << 24;
    uint16_t b = uint16_t(g[4] | g[5] << 8), c = uint16_t(g[6] | g[7] << 8);
    std::string d;
    for (int i = 8; i < 16; i++) d += std::format("{:02x}", g[i]);
    return std::format("{:08x}-{:04x}-{:04x}-{}-{}", a, b, c, d.substr(0, 4), d.substr(4));
}

// The device, or its DXGI side.
HRESULT query_interface(const void* self, const uint8_t* iid, const void** out) {
    const void* found = nullptr;
    if (device_is(iid))
        found = self;
    else if (is(iid, DXGI_DEVICE_IIDS))
        found = dxgi_device();
    return answer(DEVICE, iid, found, out);
}

uint32_t node_count(const void*) {
    return 1;
}

// Feature query 2: the highest of the requested feature levels we support.
struct FeatureLevels {
    uint32_t count;
    const uint32_t* requested;
    uint32_t highest;
};

// Feature query 0, what an RDNA 2 GPU reports. The console's layout has
// one field more than PC's (index 11).
constexpr uint32_t OPTIONS[16] = {
    1,   // double-precision shader operations
    1,   // output-merger logic operations
    2,   // minimum precision: 16-bit
    3,   // tiled resources tier
    3,   // resource binding tier
    1,   // stencil reference from pixel shaders
    1,   // typed UAV loads of more formats
    1,   // rasterizer-ordered views
    3,   // conservative rasterization tier
    40,  // GPU address bits per resource
    0,   // 64 KiB standard swizzle
    0,   // console-only field
    0,   // cross-node sharing tier
    0,   // cross-adapter row-major textures
    1,   // viewport and render target index from any stage
    2,   // resource heap tier
};

HRESULT feature_levels(void* data) {
    auto* query = static_cast<FeatureLevels*>(data);
    if (!query->requested) return E_INVALIDARG;
    bool any = false;
    uint32_t level = 0;
    for (uint32_t i = 0; i < query->count; i++) {
        uint32_t l = query->requested[i];
        if (l <= HIGHEST_FEATURE_LEVEL && (!any || l > level)) {
            level = l;
            any = true;
        }
    }
    if (!any) return UNSUPPORTED;
    query->highest = level;
    return S_OK;
}

HRESULT check_feature_support(const void*, uint32_t feature, void* data, uint32_t size) {
    constexpr uint32_t OPTIONS_QUERY = 0, ARCHITECTURE = 1, FEATURE_LEVELS = 2, FORMAT_SUPPORT = 3, MULTISAMPLE = 4;
    size_t expected;
    switch (feature) {
        case OPTIONS_QUERY: expected = sizeof(OPTIONS); break;
        case ARCHITECTURE: expected = 16; break;
        case FEATURE_LEVELS: expected = sizeof(FeatureLevels); break;
        case FORMAT_SUPPORT: expected = 12; break;
        case MULTISAMPLE: expected = 16; break;
        default:
            logf(Level::Warn, TARGET, "device: a feature query not implemented; refused feature={} size={}", feature,
                 size);
            return E_NOTIMPL;
    }
    if (!data || size != expected) return E_INVALIDARG;
    switch (feature) {
        case OPTIONS_QUERY:
            std::memcpy(data, OPTIONS, sizeof(OPTIONS));
            return S_OK;
        case ARCHITECTURE: {
            auto* a = static_cast<uint32_t*>(data);
            if (a[0] != 0) return E_INVALIDARG;  // one node only
            // Not tile-based; unified, cache-coherent memory.
            a[1] = 0;
            a[2] = 1;
            a[3] = 1;
            return S_OK;
        }
        case FORMAT_SUPPORT: {
            auto* q = static_cast<uint32_t*>(data);
            // shortcut: every use of every format; answer from the host
            // device once there is one.
            q[1] = 0x7fffffff;
            q[2] = 0xffff;
            return S_OK;
        }
        case MULTISAMPLE: {
            auto* q = static_cast<uint32_t*>(data);
            // Format, sample count, flags in; one quality level out for the
            // counts the hardware has.
            q[3] = (q[1] == 1 || q[1] == 2 || q[1] == 4 || q[1] == 8) ? 1 : 0;
            return S_OK;
        }
        default:
            return feature_levels(data);
    }
}

// Device methods 0x1c8 and 0x218: the title's fast path into its
// precompiled pipeline library, tried in one burst at the shader load.
// Both fail here with `out` null, and for each pipeline the title falls
// back to a creation method the layer implements.
HRESULT unknown_pipeline(const void*, const uint8_t*, const uint8_t*, const void** out) {
    if (out) *out = nullptr;
    return E_NOTIMPL;
}

// IUnknown 3, object methods 4, device methods 76 (0x18-0x290), then the
// methods ID3D12Device1 to ID3D12Device8 add, in order: 3, 1, 3, 6, 9, 1,
// 2, 9 (0x298-0x3a0, the console's own among them), then those of
// ID3D12Device9 to ID3D12Device11, whose console layout is unknown. Every
// slot exists so that a call to one we have not written logs it. The
// other modules' slots come first (vicious_gpu_device_methods,
// cpp\gpu\host\devicemethods.cpp); this file's own are set over them.
struct Tables {
    Table<160> device{DEVICE, true};
    Tables() {
        vicious_gpu_device_methods(device.slots, 160);
        device.set(0, &query_interface);         // 0x00
        device.set(7, &node_count);              // 0x38
        device.set(13, &check_feature_support);  // 0x68
        device.set(16, &root_create);            // 0x80
        device.set(36, &fence_create);           // 0x120
        device.set(41, &signature_create);       // 0x148
        device.set(57, &unknown_pipeline);       // 0x1c8
        device.set(67, &unknown_pipeline);       // 0x218
        frame_methods(device.slots);             // 0x270-0x288
        g_device.object.functions = device.slots;
    }
};

}  // namespace

namespace vicious::gpu {

// Whether `iid` names the device: its first interface or a newer level.
bool device_is(const uint8_t* iid) {
    return iid && (std::memcmp(iid, vicious_gpu_device_iid, 16) == 0 || is(iid, LEVEL_IIDS));
}

const void* device_object() {
    static const Tables tables;
    return &g_device;
}

}  // namespace vicious::gpu

extern "C" {

const void* vicious_gpu_device(void) {
    return device_object();
}

int32_t vicious_gpu_device_newer(void) {
    return g_newer.load(std::memory_order_relaxed) ? 1 : 0;
}

int32_t vicious_gpu_device_is(const uint8_t* iid) {
    return device_is(iid) ? 1 : 0;
}

// Device creation: (adapter, parameters, iid, out). The parameters start
// with the interface version; the rest (ring and scratch sizes, features to
// leave out) does not matter to us yet.
vicious_gpu_hresult vicious_gpu_device_create(const void*, const uint32_t* parameters, const uint8_t* iid,
                                              const void** out) {
    if (!parameters || !iid) return E_INVALIDARG;
    uint32_t version = *parameters;
    logf(Level::Info, TARGET, "device: D3D12.X device made version={:#x}", version);
    if (version != CHECKED_VERSION)
        logf(Level::Warn, TARGET, "device: its layouts were checked against version {:#x} only version={:#x}",
             CHECKED_VERSION, version);
    if (!device_is(iid)) {
        logf(Level::Warn, TARGET, "device: asked for as an unknown interface; refused iid={}", guid_text(iid));
        return E_NOINTERFACE;
    }
    if (!out) return S_FALSE;
    if (std::memcmp(iid, LEVEL_IIDS[8].b, 16) == 0) g_newer.store(true, std::memory_order_relaxed);
    return answer(DEVICE, iid, device_object(), out);
}

// What D3D12ConfigureVirtualMemoryX takes and fills in.
struct VirtualMemory {
    uint32_t flags;
    // GPU page table size in 4 MiB pages.
    uint32_t page_table_pages;
    // Memory kept across title processes for the frame buffer.
    uint32_t preserved_bytes;
    // Out: the range graphics addresses fall in.
    uint64_t lowest, highest;
};
static_assert(sizeof(VirtualMemory) == 0x20);

// d3d12_xs!D3D12ConfigureVirtualMemoryX, called before any graphics
// allocation. The inputs size console structures we do not have; the range
// out is all of user space, since GPU addresses are CPU addresses.
vicious_gpu_hresult vicious_gpu_device_configure_vm(void* config_in) {
    auto* config = static_cast<VirtualMemory*>(config_in);
    if (!config) return E_INVALIDARG;
    logf(Level::Debug, TARGET,
         "device: the title's graphics virtual memory configuration flags={} page_table_pages={} preserved_bytes={}",
         config->flags, config->page_table_pages, config->preserved_bytes);
    SYSTEM_INFO info{};
    GetSystemInfo(&info);
    config->lowest = reinterpret_cast<uint64_t>(info.lpMinimumApplicationAddress);
    config->highest = reinterpret_cast<uint64_t>(info.lpMaximumApplicationAddress);
    return S_OK;
}

}  // extern "C"

// The device's DXGI side: the adapter, its factory and its one output, as
// the title asks for them.
#include "gpu/common.h"

namespace vicious::gpu {
bool device_is(const uint8_t* iid);
const void* device_object();
}  // namespace vicious::gpu

namespace {

using namespace vicious::gpu;

constexpr Iid ADAPTER_IIDS[3] = {
    guid(0x2411e7e1, 0x12ac, 0x4ccf, {0xbd, 0x14, 0x97, 0x98, 0xe8, 0x53, 0x4d, 0xc0}),
    guid(0x29038f61, 0x3839, 0x4626, {0x91, 0xfd, 0x08, 0x68, 0x79, 0x01, 0x1a, 0x05}),
    guid(0x0aa1ae0a, 0xfa0e, 0x4b84, {0x86, 0x44, 0xe0, 0x5f, 0xf8, 0xe5, 0xac, 0xb5}),
};
constexpr Iid FACTORY_IIDS[3] = {
    guid(0x7b7166ec, 0x21c7, 0x44ae, {0xb2, 0x1a, 0xc9, 0xae, 0x32, 0x1a, 0xe3, 0x69}),
    guid(0x770aae78, 0xf26f, 0x4dba, {0xa8, 0x29, 0x25, 0x3c, 0x83, 0xd1, 0xb3, 0x87}),
    guid(0x50c83a1c, 0xe072, 0x4c48, {0x87, 0xb0, 0x36, 0x30, 0xfa, 0x36, 0xa6, 0xd0}),
};
constexpr Iid OUTPUT_IIDS[1] = {
    guid(0xae02eedb, 0xc735, 0x4690, {0x8d, 0x52, 0x5a, 0x8d, 0xc2, 0x02, 0x13, 0xaa}),
};

Object g_device, g_adapter, g_factory, g_output;

template <size_t N>
HRESULT query(size_t kind, const uint8_t* iid, const Iid (&known)[N], const void* found, const void** out) {
    return answer(kind, iid, is(iid, known) ? found : nullptr, out);
}

HRESULT device_query(const void* self, const uint8_t* iid, const void** out);
HRESULT device_parent(const void*, const uint8_t* iid, const void** out) {
    return query(DXGI_DEVICE, iid, ADAPTER_IIDS, &g_adapter, out);
}
HRESULT device_adapter(const void*, const void** out) {
    return answer(DXGI_DEVICE, ADAPTER_IIDS[0].b, &g_adapter, out);
}

HRESULT adapter_query(const void* self, const uint8_t* iid, const void** out) {
    return query(ADAPTER, iid, ADAPTER_IIDS, self, out);
}
HRESULT adapter_parent(const void*, const uint8_t* iid, const void** out) {
    return query(ADAPTER, iid, FACTORY_IIDS, &g_factory, out);
}
HRESULT adapter_outputs(const void*, uint32_t index, const void** out) {
    if (index != 0) return NOT_FOUND;
    return answer(ADAPTER, OUTPUT_IIDS[0].b, &g_output, out);
}

struct AdapterDescription {
    uint16_t name[128];
    uint32_t vendor, device, subsystem, revision;
    size_t dedicated_video_memory, dedicated_system_memory, shared_system_memory;
    uint32_t luid[2];
};
static_assert(sizeof(AdapterDescription) == 0x130);

constexpr uint32_t AMD = 0x1002;

HRESULT adapter_description(const void*, AdapterDescription* out) {
    if (!out) return E_INVALIDARG;
    AdapterDescription d{};
    const char* name = "vicious console GPU";
    for (size_t i = 0; name[i] && i < 128; i++) d.name[i] = uint16_t(name[i]);
    size_t gpu_optimal = 0, standard = 0;
    vicious_gpu_console_title_memory(vicious_gpu_console_current(), &gpu_optimal, &standard);
    d.vendor = AMD;
    d.dedicated_video_memory = gpu_optimal;
    d.shared_system_memory = standard;
    d.luid[0] = 1;
    *out = d;
    return S_OK;
}

HRESULT factory_query(const void* self, const uint8_t* iid, const void** out) {
    return query(FACTORY, iid, FACTORY_IIDS, self, out);
}
HRESULT factory_adapters(const void*, uint32_t index, const void** out) {
    if (index != 0) return NOT_FOUND;
    return answer(FACTORY, ADAPTER_IIDS[0].b, &g_adapter, out);
}

HRESULT output_query(const void* self, const uint8_t* iid, const void** out) {
    return query(OUTPUT, iid, OUTPUT_IIDS, self, out);
}
HRESULT output_parent(const void*, const uint8_t* iid, const void** out) {
    return query(OUTPUT, iid, ADAPTER_IIDS, &g_adapter, out);
}

struct Mode {
    uint32_t width, height;
    uint32_t refresh[2];
    uint32_t format, scanlines, scaling, flags;
};
static_assert(sizeof(Mode) == 32);

std::pair<uint32_t, uint32_t> display_size() {
    static const std::pair<uint32_t, uint32_t> size = [] {
        std::pair<uint32_t, uint32_t> s{3840, 2160};
        logf(Level::Info, "vicious_gpu::dxgi", "display: the mode reported to the title width={} height={}", s.first,
             s.second);
        return s;
    }();
    return size;
}

HRESULT modes(const void*, uint32_t, uint32_t, uint32_t* count, Mode* out) {
    if (!count) return E_INVALIDARG;
    if (!out) {
        *count = 1;
        return S_OK;
    }
    if (*count < 1) return MORE_DATA;
    *count = 1;
    auto [width, height] = display_size();
    *out = Mode{width, height, {60, 1}, 0, 1 /* progressive */, 0, 0};
    return S_OK;
}

struct Tables {
    Table<32> device{DXGI_DEVICE, false};
    Table<24> adapter{ADAPTER, false};
    Table<32> factory{FACTORY, false};
    Table<32> output{OUTPUT, false};
    Tables() {
        device.set(0, &device_query);
        device.set(6, &device_parent);   // 0x30
        device.set(7, &device_adapter);  // 0x38
        adapter.set(0, &adapter_query);
        adapter.set(6, &adapter_parent);       // 0x30
        adapter.set(7, &adapter_outputs);      // 0x38
        adapter.set(8, &adapter_description);  // 0x40
        factory.set(0, &factory_query);
        factory.set(7, &factory_adapters);   // 0x38
        factory.set(12, &factory_adapters);  // 0x60, the same for version 1
        output.set(0, &output_query);
        output.set(6, &output_parent);  // 0x30
        output.set(21, &modes);         // 0xa8
        g_device.functions = device.slots;
        g_adapter.functions = adapter.slots;
        g_factory.functions = factory.slots;
        g_output.functions = output.slots;
    }
};

}  // namespace

namespace vicious::gpu {

extern const Iid DXGI_DEVICE_IIDS[3] = {
    guid(0x54ec77fa, 0x1377, 0x44e6, {0x8c, 0x32, 0x88, 0xfd, 0x5f, 0x44, 0xc8, 0x4c}),
    guid(0x77db970f, 0x6276, 0x48ba, {0xba, 0x28, 0x07, 0x01, 0x43, 0xb4, 0x39, 0x2c}),
    guid(0x05008617, 0xfbfd, 0x4051, {0xa7, 0x90, 0x14, 0x48, 0x84, 0xb4, 0xf6, 0xa9}),
};

// The DXGI device object (its tables made on first use).
const void* dxgi_device() {
    static const Tables tables;
    return &g_device;
}

}  // namespace vicious::gpu

namespace {

HRESULT device_query(const void* self, const uint8_t* iid, const void** out) {
    if (device_is(iid)) return answer(DXGI_DEVICE, iid, device_object(), out);
    return query(DXGI_DEVICE, iid, DXGI_DEVICE_IIDS, self, out);
}

}  // namespace

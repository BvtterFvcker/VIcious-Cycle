// d3d12_xs.dll: virtual memory setup, device creation, root signature
// serialization. The device and everything it creates live in the GPU side
// (cpp\gpu); this module names its entries and prepares it for the title's
// device.
#include <windows.h>

#include <string>

#include "bridge/gpu.h"
#include "bridge/gpuhost.h"
#include "bridge/gpupresent.h"
#include "bridge/gpuresource.h"
#include "bridge/hle.h"
#include "bridge/loader.h"
#include "hle/registry.h"

namespace vicious::hle {
namespace {

// A host GPU failure ends the run like a crash: reported to the crash log,
// then the process ends as the console ends a title.
[[noreturn]] void host_gpu_failed(const char* what, size_t len) {
    const std::string line = "vicious: host GPU failure: " + std::string(what, len);
    vicious_loader_log_crash(line.data(), line.size());
    constexpr UINT kDeviceRemoved = 0x887A0005u;  // DXGI_ERROR_DEVICE_REMOVED
    TerminateProcess(GetCurrentProcess(), kDeviceRemoved);
    for (;;) Sleep(INFINITE);  // the process has ended
}

// Device creation; first hands the device the title's general allocator
// (XMemAlloc, which honours the title's hooks) for resource memory.
int32_t WINAPI create_device(const void* adapter, const uint32_t* parameters, const void* iid, void** out) {
    vicious_gpu_resource_use_allocator(vicious_hle_xmem_alloc, vicious_hle_xmem_free);
    vicious_gpu_hostdev_on_failure(host_gpu_failed);
    // VICIOUS_SUBMIT_SPLIT: the handler's memory queries timed.
    if (vicious_gpu_split_on() != 0) vicious_loader_on_memory_query(&vicious_gpu_split_loader_query);
    return vicious_gpu_device_create(adapter, parameters, static_cast<const uint8_t*>(iid),
                                     const_cast<const void**>(out));
}

}  // namespace

const Module& d3d12x_module() {
    static const Module m = [] {
        const auto at = [](const char* name, uintptr_t address) {
            return vicious_hle_export{name, std::char_traits<char>::length(name), address};
        };
        return Module{
            "d3d12x",
            {"d3d12_xs.dll"},
            {
                at("D3D12ConfigureVirtualMemoryX", reinterpret_cast<uintptr_t>(&vicious_gpu_device_configure_vm)),
                exported("D3D12XboxCreateDevice", create_device),
                at("D3D12SerializeRootSignature", reinterpret_cast<uintptr_t>(&vicious_gpu_root_serialize)),
                at("D3D12SerializeVersionedRootSignature",
                   reinterpret_cast<uintptr_t>(&vicious_gpu_root_serialize_versioned)),
                // The AMD upscaler's (Series S).
                at("D3D12CreateRootSignatureDeserializer",
                   reinterpret_cast<uintptr_t>(&vicious_gpu_root_create_deserializer)),
                // A data import: the title reads the id at this address.
                at("IID_ID3D12Device", reinterpret_cast<uintptr_t>(&vicious_gpu_device_iid)),
            },
        };
    }();
    return m;
}

}  // namespace vicious::hle

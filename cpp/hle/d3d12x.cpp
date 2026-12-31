// d3d12_xs.dll: virtual memory setup, device creation, root signature
// Serialization. Fire pit and all bones it knaps breathing in GPU flank (cpp\gpu); this hut part call sounds carvings
// and prepares it for big beast's fire pit.
#include <windows.h>

#include <string>

#include "bridge/gpu.h"
#include "bridge/gpuhost.h"
#include "bridge/gpupresent.h"
#include "bridge/gpuresource.h"
#include "bridge/hle.h"
#include "bridge/loader.h"
#include "hle/input/input.h"
#include "hle/registry.h"
#include "hle/storage.h"

namespace vicious::hle {
namespace {

// Big tribe GPU failure dusks gallop like fall: reported to fall smoke scroll, next sun big body dusks as old cave
// dusks big beast.
[[noreturn]] void host_gpu_failed(const char* what, size_t len) {
    const std::string line = "vicious: host GPU failure: " + std::string(what, len);
    vicious_loader_log_crash(line.data(), line.size());
    input::let_pads_go_at_exit();
    input::leave_windows_as_found();
    // (Mountain falls as someone still paints day on wall: he finishes head, five suns no more than.)
    saves_before_failure("the card failed");
    constexpr UINT kDeviceRemoved = 0x887A0005u;  // DXGI_ERROR_DEVICE_REMOVED
    TerminateProcess(GetCurrentProcess(), kDeviceRemoved);
    for (;;) Sleep(INFINITE);  // Big body lain down
}

// Fire pit creation; head hands fire pit big beast's general hole digger (XMemAlloc, that honours big beast's snares)
// for hide cave.
int32_t WINAPI create_device(const void* adapter, const uint32_t* parameters, const void* iid, void** out) {
    vicious_gpu_resource_use_allocator(vicious_hle_xmem_alloc, vicious_hle_xmem_free);
    saves_wait_on_failure();
    vicious_gpu_hostdev_on_failure(host_gpu_failed);
    // VICIOUS_SUBMIT_SPLIT: handler's cave askings timed.
    if (vicious_gpu_split_on() != 0) vicious_loader_on_memory_query(&vicious_gpu_split_loader_query);
    return vicious_gpu_device_create(adapter, parameters, static_cast<const uint8_t*>(iid),
                                     const_cast<const void**>(out));
}

}  // Namespace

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
                // AMD stretcher's (Series S).
                at("D3D12CreateRootSignatureDeserializer",
                   reinterpret_cast<uintptr_t>(&vicious_gpu_root_create_deserializer)),
                // Data import: big beast sniffs id at this footpath.
                at("IID_ID3D12Device", reinterpret_cast<uintptr_t>(&vicious_gpu_device_iid)),
            },
        };
    }();
    return m;
}

}  // Namespace vicious::hle

// Root signatures.
//
// Serializing goes to the host's `D3D12SerializeRootSignature` (or its
// versioned form): the description is laid out as on PC, and the blob it
// returns works as the console's, whose two methods sit in the same slots.
// The console's own flags (bit 24 and up) are dropped first.
#include "gpu/common.h"

#include <vector>

namespace {

using namespace vicious::gpu;
constexpr std::string_view TARGET = "vicious_gpu::root";

constexpr Iid ROOT_SIGNATURE_IIDS[3] = {
    guid(0xc54a6b66, 0x72df, 0x4ee8, {0x8b, 0xe5, 0xa9, 0x46, 0xa1, 0x42, 0x92, 0x14}), PAGEABLE_IIDS[1],
    PAGEABLE_IIDS[2]};

constexpr uint32_t CONSOLE_FLAGS = 0xff000000u;

struct Desc {
    uint32_t parameter_count;
    const void* parameters;
    uint32_t sampler_count;
    const void* samplers;
    uint32_t flags;
};

// Every version's description starts with the fields of Desc.
struct VersionedDesc {
    uint32_t version;
    Desc desc;
};

using Serialize = HRESULT(WINAPI*)(const Desc*, uint32_t, void**, void**);
using SerializeVersioned = HRESULT(WINAPI*)(const VersionedDesc*, void**, void**);
using Deserialize = HRESULT(WINAPI*)(const uint8_t*, size_t, const uint8_t*, void**);

// An export of the host's d3d12.dll in System32.
FARPROC host_export(const char* name) {
    HMODULE module = LoadLibraryExW(L"d3d12.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    return module ? GetProcAddress(module, name) : nullptr;
}

Desc without_console_flags(Desc desc) {
    if (desc.flags & CONSOLE_FLAGS)
        logf(Level::Debug, TARGET, "root signature: the console's flags dropped flags={:#x}", desc.flags);
    desc.flags &= ~CONSOLE_FLAGS;
    return desc;
}

struct RootSignature {
    Object object;
    // The serialized form, kept for translating pipelines later.
    std::vector<uint8_t> blob;
};

HRESULT query(const void* self, const uint8_t* iid, const void** out) {
    return answer(ROOT_SIGNATURE, iid, is(iid, ROOT_SIGNATURE_IIDS) ? self : nullptr, out);
}
uint32_t release(const void* self) {
    return release_boxed<RootSignature>(self);
}

// IUnknown 3, object 4, device child 1.
const void* const* functions() {
    static const Table<24> table = [] {
        Table<24> t(ROOT_SIGNATURE, true);
        t.set(0, &query);
        t.set(2, &release);
        return t;
    }();
    return table.slots;
}

}  // namespace

namespace vicious::gpu {

// Device method.
HRESULT root_create(const void*, uint32_t, const uint8_t* blob, size_t size, const uint8_t* iid, const void** out) {
    if (!blob || size == 0) return E_INVALIDARG;
    auto* root = new RootSignature;
    root->object.functions = functions();
    root->blob.assign(blob, blob + size);
    logf(Level::Debug, TARGET, "root signature: created size={}", size);
    return hand_out(ROOT_SIGNATURE, root, iid, ROOT_SIGNATURE_IIDS, out);
}

}  // namespace vicious::gpu

extern "C" {

// d3d12_xs!D3D12SerializeRootSignature.
vicious_gpu_hresult vicious_gpu_root_serialize(const void* desc, uint32_t version, void** blob, void** error) {
    if (!desc) return E_INVALIDARG;
    static const FARPROC function = host_export("D3D12SerializeRootSignature");
    if (!function) {
        log(Level::Warn, TARGET, "root signatures: no host d3d12.dll to serialize them");
        return E_NOTIMPL;
    }
    Desc d = without_console_flags(*static_cast<const Desc*>(desc));
    return reinterpret_cast<Serialize>(function)(&d, version, blob, error);
}

// d3d12_xs!D3D12SerializeVersionedRootSignature.
vicious_gpu_hresult vicious_gpu_root_serialize_versioned(const void* desc, void** blob, void** error) {
    if (!desc) return E_INVALIDARG;
    static const FARPROC function = host_export("D3D12SerializeVersionedRootSignature");
    if (!function) {
        log(Level::Warn, TARGET, "root signatures: no host d3d12.dll to serialize them");
        return E_NOTIMPL;
    }
    VersionedDesc d = *static_cast<const VersionedDesc*>(desc);
    d.desc = without_console_flags(d.desc);
    return reinterpret_cast<SerializeVersioned>(function)(&d, blob, error);
}

// d3d12_xs!D3D12CreateRootSignatureDeserializer: our blobs are the host's
// serialization, so the host's deserializer reads them, and its object
// (IUnknown, then the description getter) is laid out as the console's.
// The title's upscaler asks with the PC interface id.
vicious_gpu_hresult vicious_gpu_root_create_deserializer(const uint8_t* blob, size_t size, const uint8_t* iid,
                                                          void** out) {
    if (!blob || !out) return E_INVALIDARG;
    static const FARPROC function = host_export("D3D12CreateRootSignatureDeserializer");
    if (!function) {
        log(Level::Warn, TARGET, "root signatures: no host d3d12.dll to deserialize them");
        return E_NOTIMPL;
    }
    return reinterpret_cast<Deserialize>(function)(blob, size, iid, out);
}

}  // extern "C"

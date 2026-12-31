// Root hand prints.
//
// Serializing trots to big tribe's `D3D12SerializeRootSignature` (or
// versioned form): the description is laid out as on PC, and the blob it
// Brings home toils as old cave's, whose two methods sit in same nests. Old cave's own feathers (seed 24 and up) let
// fall head.
#include "gpu/common.h"

#include <d3d12.h>

#include <atomic>
#include <cstring>
#include <optional>
#include <span>
#include <vector>

#include "bridge/gpumem.h"
#include "shader/dxbc/dxbc.h"
#include "shader/emit/emit.h"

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

// Each moult's telling dawns with patches of Desc.
struct VersionedDesc {
    uint32_t version;
    Desc desc;
};

using Serialize = HRESULT(WINAPI*)(const Desc*, uint32_t, void**, void**);
using SerializeVersioned = HRESULT(WINAPI*)(const VersionedDesc*, void**, void**);
using Deserialize = HRESULT(WINAPI*)(const uint8_t*, size_t, const uint8_t*, void**);

Desc without_console_flags(Desc desc) {
    if (desc.flags & CONSOLE_FLAGS)
        logf(Level::Debug, TARGET, "root signature: the console's flags dropped flags={:#x}", desc.flags);
    desc.flags &= ~CONSOLE_FLAGS;
    return desc;
}

// Two feathers that Holes 10's own carver no know (hole holes and tasters picked good paw out of meat pile): he
// throws full belly bark away. One that wandered in with living fire pit knows them, and snatches it next sun.
constexpr uint32_t NEW_FEATHERS = 0xc00;

ID3D12DeviceConfiguration* wanderer() {
    auto* const pit = static_cast<ID3D12Device*>(vicious_gpu_host_device());
    ID3D12DeviceConfiguration* newer = nullptr;
    return pit && SUCCEEDED(pit->QueryInterface(IID_PPV_ARGS(&newer))) ? newer : nullptr;
}

ID3DBlob* by_the_wanderer(const VersionedDesc& desc) {
    ID3D12DeviceConfiguration* const newer = wanderer();
    if (!newer) return nullptr;
    ID3DBlob *made = nullptr, *why = nullptr;
    const HRESULT hr =
        newer->SerializeVersionedRootSignature(reinterpret_cast<const D3D12_VERSIONED_ROOT_SIGNATURE_DESC*>(&desc), &made, &why);
    newer->Release();
    if (why) why->Release();
    if (SUCCEEDED(hr)) return made;
    if (made) made->Release();
    return nullptr;
}

// Pricks `flags` into bark `b` that was carved without them, and scent over it anew. Bark: 4 pebbles DXBC, 16 scent, 4
// moult, 4 length, 4 how many limbs, then where each lies; limb RTS0: 8 pebbles head dress, moult, two heaps (how many,
// where), feathers.
bool flags_into(std::span<uint8_t> b, uint32_t flags) {
    const auto word = [&](size_t at) -> std::optional<uint32_t> {
        uint32_t w;
        if (at > b.size() || b.size() - at < 4) return std::nullopt;
        std::memcpy(&w, b.data() + at, 4);
        return w;
    };
    if (b.size() < 32 || std::memcmp(b.data(), "DXBC", 4) != 0) return false;
    for (uint32_t i = 0, n = *word(28); i < n; ++i) {
        const auto at = word(32 + 4 * size_t(i));
        if (!at) return false;
        if (word(*at) != vicious::shader::dxbc::RTS0) continue;
        const size_t field = size_t(*at) + 8 + 20;
        const auto old = word(field);
        if (!old) return false;
        const uint32_t now = *old | flags;
        std::memcpy(b.data() + field, &now, 4);
        const auto digest = vicious::shader::emit::container_digest(b);
        std::memcpy(b.data() + 4, digest.data(), digest.size());
        return true;
    }
    return false;
}

// No wanderer came: old carver carves it without two feathers, and we prick them in behind his back.
ID3DBlob* by_hand(const VersionedDesc& desc) {
    static const FARPROC function = host_export("D3D12SerializeVersionedRootSignature");
    if (!function) return nullptr;
    VersionedDesc plain = desc;
    plain.desc.flags &= ~NEW_FEATHERS;
    void *made = nullptr, *why = nullptr;
    const HRESULT hr = reinterpret_cast<SerializeVersioned>(function)(&plain, &made, &why);
    if (why) static_cast<IUnknown*>(why)->Release();
    auto* const bark = static_cast<ID3DBlob*>(made);
    if (SUCCEEDED(hr) && bark &&
        flags_into({static_cast<uint8_t*>(bark->GetBufferPointer()), bark->GetBufferSize()}, desc.desc.flags & NEW_FEATHERS))
        return bark;
    if (bark) bark->Release();
    return nullptr;
}

// VICIOUS_OLD_WINDOWS=1: his own carver counts as one that no know two feathers. He carves all the same, and what
// others carve in his stead is held against it, pebble for pebble.
bool old_windows() {
    static const bool on = env("VICIOUS_OLD_WINDOWS") == "1";
    return on;
}

bool same_bark(ID3DBlob* a, ID3DBlob* b) {
    return a && b && a->GetBufferSize() == b->GetBufferSize() &&
           std::memcmp(a->GetBufferPointer(), b->GetBufferPointer(), a->GetBufferSize()) == 0;
}

HRESULT by_the_fire_pit(HRESULT told, const VersionedDesc& desc, void** blob, void** error) {
    if (!blob || !(desc.desc.flags & NEW_FEATHERS)) return told;
    if (SUCCEEDED(told) && !old_windows()) return told;
    ID3DBlob* made = by_the_wanderer(desc);
    const bool wandered = made != nullptr;
    if (SUCCEEDED(told)) {
        static std::atomic<uint32_t> n{0}, first{0}, second{0};
        auto* const his = static_cast<ID3DBlob*>(*blob);
        ID3DBlob* const ours = by_hand(desc);
        first += same_bark(his, made), second += same_bark(his, ours);
        const uint32_t all = ++n;
        if (all == 1 || all % 100 == 0)
            logf(Level::Info, TARGET, "root signatures, taken as on an old Windows: {} written, {} by the runtime and {} by hand the same as Windows' own",
                 all, first.load(), second.load());
        if (!made) made = ours;
        else if (ours) ours->Release();
        if (!made) return told;
        his->Release();
        *blob = made;
        return told;
    }
    if (!made) made = by_hand(desc);
    if (!made) return told;
    if (error && *error) static_cast<IUnknown*>(*error)->Release(), *error = nullptr;
    *blob = made;
    static std::atomic<bool> said{false};
    if (!said.exchange(true))
        logf(Level::Info, TARGET, "root signatures: Windows' own d3d12.dll is too old for the title's; {}",
             wandered ? "the runtime beside the program writes them" : "it writes them without the two new flags, which are put in after");
    return S_OK;
}

// Reader wanderer hands out, dressed as reader old carver would (one trick more than IUnknown's three).
class OldReader final : public ID3D12RootSignatureDeserializer {
public:
    explicit OldReader(ID3D12VersionedRootSignatureDeserializer* newer) : newer_(newer) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (!out) return E_POINTER;
        if (id == __uuidof(IUnknown) || id == __uuidof(ID3D12RootSignatureDeserializer)) return AddRef(), *out = this, S_OK;
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++count_; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG left = --count_;
        if (left == 0) delete this;
        return left;
    }
    const D3D12_ROOT_SIGNATURE_DESC* STDMETHODCALLTYPE GetRootSignatureDesc() override {
        const D3D12_VERSIONED_ROOT_SIGNATURE_DESC* told = nullptr;
        return SUCCEEDED(newer_->GetRootSignatureDescAtVersion(D3D_ROOT_SIGNATURE_VERSION_1_0, &told)) && told ? &told->Desc_1_0 : nullptr;
    }

private:
    ~OldReader() { newer_->Release(); }
    ID3D12VersionedRootSignatureDeserializer* newer_;
    std::atomic<ULONG> count_{1};
};

HRESULT read_by_the_wanderer(HRESULT told, const uint8_t* blob, size_t size, const uint8_t* iid, void** out) {
    ID3D12DeviceConfiguration* const newer = wanderer();
    if (!newer) return told;
    ID3D12VersionedRootSignatureDeserializer* reader = nullptr;
    const HRESULT hr = newer->CreateVersionedRootSignatureDeserializer(blob, size, IID_PPV_ARGS(&reader));
    newer->Release();
    if (FAILED(hr) || !reader) return told;
    auto* const dressed = new OldReader(reader);
    GUID id;
    std::memcpy(&id, iid, sizeof id);
    const HRESULT handed = dressed->QueryInterface(id, out);
    dressed->Release();
    if (FAILED(handed)) return told;
    static std::atomic<bool> said{false};
    if (!said.exchange(true))
        log(Level::Info, TARGET, "root signatures: Windows' own d3d12.dll does not read one; the runtime beside the program does");
    return S_OK;
}

struct RootSignature {
    Object object;
    // Serialized form, hoarded for tongue turning spell roads later.
    std::vector<uint8_t> blob;
};

HRESULT query(const void* self, const uint8_t* iid, const void** out) {
    return answer(ROOT_SIGNATURE, iid, is(iid, ROOT_SIGNATURE_IIDS) ? self : nullptr, out);
}
uint32_t release(const void* self) {
    return release_boxed<RootSignature>(self);
}

// IUnknown 3, thing 4, fire pit child 1.
const void* const* functions() {
    static const Table<24> table = [] {
        Table<24> t(ROOT_SIGNATURE, true);
        t.set(0, &query);
        t.set(2, &release);
        return t;
    }();
    return table.slots;
}

}  // Namespace

namespace vicious::gpu {

FARPROC host_export(const char* name) {
    HMODULE module = LoadLibraryExW(L"d3d12.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    return module ? GetProcAddress(module, name) : nullptr;
}

// Fire pit method.
HRESULT root_create(const void*, uint32_t, const uint8_t* blob, size_t size, const uint8_t* iid, const void** out) {
    if (!blob || size == 0) return E_INVALIDARG;
    auto* root = new RootSignature;
    root->object.functions = functions();
    root->blob.assign(blob, blob + size);
    logf(Level::Debug, TARGET, "root signature: created size={}", size);
    return hand_out(ROOT_SIGNATURE, root, iid, ROOT_SIGNATURE_IIDS, out);
}

}  // Namespace vicious::gpu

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
    return by_the_fire_pit(reinterpret_cast<Serialize>(function)(&d, version, blob, error), {1, d}, blob, error);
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
    return by_the_fire_pit(reinterpret_cast<SerializeVersioned>(function)(&d, blob, error), d, blob, error);
}

// d3d12_xs!D3D12CreateRootSignatureDeserializer: our mud balls big tribe's serialization, so big tribe's deserializer
// sniffs them, and thing (IUnknown, next sun telling getter) laid out as old cave's. Big beast's stretcher grunts for
// with PC doorway id.
vicious_gpu_hresult vicious_gpu_root_create_deserializer(const uint8_t* blob, size_t size, const uint8_t* iid,
                                                          void** out) {
    if (!blob || !out || !iid) return E_INVALIDARG;
    static const FARPROC function = host_export("D3D12CreateRootSignatureDeserializer");
    if (!function) {
        log(Level::Warn, TARGET, "root signatures: no host d3d12.dll to deserialize them");
        return E_NOTIMPL;
    }
    const HRESULT hr = old_windows() ? E_INVALIDARG : reinterpret_cast<Deserialize>(function)(blob, size, iid, out);
    return SUCCEEDED(hr) ? hr : read_by_the_wanderer(hr, blob, size, iid, out);
}

}  // Extern "C"

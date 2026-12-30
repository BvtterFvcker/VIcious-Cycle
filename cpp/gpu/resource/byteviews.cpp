// Buffer shader resource views by byte offset.
//
// ID3D12Device::CreateShaderResourceView places a buffer view by element
// and, on Microsoft's runtime, takes none that ends past the buffer's first
// 4 GiB: it removes the device (DXGI_ERROR_INVALID_CALL), with or without
// the debug layer, for raw, typed and structured views alike (measured on
// D3D12Core 10.0.26100.9278 and on the Agility SDK's 1.620.2; a raw view
// ending at byte 0xFFFFFFC0 is taken, one ending at 0xFFFFFFF0 is not;
// unordered access views are not held to it; vkd3d-proton takes any). A view
// inside a host copy longer than 4 GiB needs a byte offset; the buffers of
// pieces are far shorter.
//
// ID3D12Device15::TryCreateShaderResourceView with
// D3D12_SRV_DIMENSION_BUFFER_BYTE_OFFSET places the view by a 64-bit byte
// offset and size (Microsoft's D3D12RevisedCreateViews.md), is taken
// anywhere in the buffer, and answers a view it refuses with an error in
// place of the removal. It needs the Agility SDK's runtime (apps/vicious
// names it to the loader) and a driver that reports
// D3D12_OPTIONS22.CreateByteOffsetViewsSupported. Where the device has it
// every buffer view is made that way; where it has not (vkd3d-proton), by
// element as before.
#include "bridge/gpupresent.h"
#include "core/text.h"
#include "gpu/descriptor/whole.h"
#include "gpu/resource/views.h"

#include <oleauto.h>
#include <restrictederrorinfo.h>

#pragma comment(lib, "oleaut32.lib")

namespace vicious::gpu::resource {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::byteviews";

// ID3D12Device15.
constexpr GUID DEVICE15 = {0x76cff76f, 0x1e9b, 0x4450, {0x8c, 0xdc, 0x34, 0xf1, 0xaf, 0x78, 0x8e, 0x5b}};
// D3D12_FEATURE_D3D12_OPTIONS22.
constexpr D3D12_FEATURE OPTIONS22 = D3D12_FEATURE(65);
// D3D12_SRV_DIMENSION_BUFFER_BYTE_OFFSET.
constexpr D3D12_SRV_DIMENSION BYTE_OFFSET = D3D12_SRV_DIMENSION(12);
// ID3D12Device15 adds RegisterTrimNotificationCallback,
// UnregisterTrimNotificationCallback and then TryCreateShaderResourceView to
// ID3D12Device14's methods, which are 83 (IUnknown's 3, ID3D12Object's 4,
// ID3D12Device's 37 and the 39 of Device1 to Device14, as the SDK's d3d12.h
// lists them).
constexpr size_t TRY_CREATE_INDEX = 83 + 2;

// D3D12_SHADER_RESOURCE_VIEW_DESC with its D3D12_BUFFER_SRV_BYTE_OFFSET.
struct Desc {
    DXGI_FORMAT format;
    D3D12_SRV_DIMENSION dimension;
    UINT mapping;
    uint64_t offset;
    uint64_t size;
    UINT stride;
    D3D12_BUFFER_SRV_FLAGS flags;
};
static_assert(sizeof(Desc) == sizeof(D3D12_SHADER_RESOURCE_VIEW_DESC));

using TryCreate = HRESULT(STDMETHODCALLTYPE*)(void* self, ID3D12Resource* buffer, const Desc* desc,
                                              D3D12_CPU_DESCRIPTOR_HANDLE at);

// The device as ID3D12Device15, with its TryCreateShaderResourceView.
struct ByOffset {
    IUnknown* device;
    TryCreate create;
};

// UTF-16 to UTF-8, unpaired surrogates as U+FFFD (String::from_utf16_lossy),
// with the end's spaces and 9..=13 trimmed first.
std::string wide_text(const wchar_t* w, size_t n) {
    while (n > 0 && (w[n - 1] == 32 || (w[n - 1] >= 9 && w[n - 1] <= 13))) n--;
    if (n == 0) return {};
    int bytes = WideCharToMultiByte(CP_UTF8, 0, w, int(n), nullptr, 0, nullptr, nullptr);
    std::string out(size_t(bytes > 0 ? bytes : 0), '\0');
    if (bytes > 0) WideCharToMultiByte(CP_UTF8, 0, w, int(n), out.data(), bytes, nullptr, nullptr);
    return out;
}

std::string bstr_text(BSTR b) { return b ? wide_text(b, SysStringLen(b)) : std::string(); }

// An error as windows-rs makes one from a failed HRESULT: its code and its
// message, the thread's error information's if it has any (taken), else the
// system's text for the code.
struct Error {
    HRESULT code;
    std::string message;
};

Error error_of(HRESULT hr) {
    Error e{hr, {}};
    IErrorInfo* info = nullptr;
    if (GetErrorInfo(0, &info) == S_OK && info) {
        std::string message;
        IRestrictedErrorInfo* restricted = nullptr;
        if (SUCCEEDED(info->QueryInterface(__uuidof(IRestrictedErrorInfo), reinterpret_cast<void**>(&restricted))) &&
            restricted) {
            BSTR fallback = nullptr, details = nullptr, sid = nullptr;
            HRESULT code = S_OK;
            restricted->GetErrorDetails(&fallback, &code, &details, &sid);
            message = bstr_text(details);
            if (message.empty()) message = bstr_text(fallback);
            SysFreeString(fallback);
            SysFreeString(details);
            SysFreeString(sid);
            restricted->Release();
        }
        if (message.empty()) {
            BSTR description = nullptr;
            info->GetDescription(&description);
            message = bstr_text(description);
            SysFreeString(description);
        }
        info->Release();
        e.message = std::move(message);
    } else {
        e.message = core::system_message(DWORD(hr));
    }
    return e;
}

// An HRESULT as windows-rs prints it ({:#010X}).
std::string code_text(HRESULT hr) { return std::format("0x{:08X}", uint32_t(hr)); }

// As the log shows it: "{message} ({code})", or the code alone.
std::string error_display(const Error& e) {
    return e.message.empty() ? code_text(e.code) : std::format("{} ({})", e.message, code_text(e.code));
}

// Debug: Error { code: HRESULT(..), message: ".." }.
std::string error_debug(const Error& e) {
    return std::format("Error {{ code: HRESULT({}), message: {} }}", code_text(e.code), views_quoted(e.message));
}

// Asked of the host device once, and said.
const ByOffset* by_offset(ID3D12Device* device) {
    static const std::optional<ByOffset> BY_OFFSET = [&]() -> std::optional<ByOffset> {
        // D3D12_FEATURE_DATA_D3D12_OPTIONS22: BOOL
        // ShaderExecutionReorderingActuallyReorders, BOOL
        // CreateByteOffsetViewsSupported, UINT Max1DDispatchSize, UINT
        // Max1DDispatchMeshSize.
        int32_t options[4] = {};
        HRESULT asked_hr = device->CheckFeatureSupport(OPTIONS22, options, UINT(sizeof(options)));
        std::optional<Error> asked;
        if (FAILED(asked_hr)) asked = error_of(asked_hr);
        bool supported = !asked && options[1] != 0;
        void* raw = nullptr;
        IUnknown* device15 = nullptr;
        if (SUCCEEDED(device->QueryInterface(DEVICE15, &raw)) && raw) device15 = static_cast<IUnknown*>(raw);
        logf(Level::Info, TARGET,
             "buffer views by byte offset (ID3D12Device15, D3D12_OPTIONS22): without them a view ending past a "
             "buffer's first 4 GiB is refused by Microsoft's runtime, which removes the device device15={} asked={} "
             "supported={}",
             device15 != nullptr, asked ? std::format("Some({})", error_debug(*asked)) : std::string("None"), supported);
        if (!device15) return std::nullopt;
        if (!supported) {
            device15->Release();
            return std::nullopt;
        }
        // A COM object's first word is its table of methods, which for this
        // interface has more than TRY_CREATE_INDEX entries.
        TryCreate create = (*reinterpret_cast<TryCreate* const*>(device15))[TRY_CREATE_INDEX];
        return ByOffset{device15, create};
    }();
    return BY_OFFSET ? &*BY_OFFSET : nullptr;
}

void shown_written([[maybe_unused]] D3D12_CPU_DESCRIPTOR_HANDLE at, [[maybe_unused]] ID3D12Resource* buffer) {
#ifdef VICIOUS_DIAGNOSTICS
    static constexpr std::string_view BY = "as a buffer view";
    vicious_gpu_shows_wrote(at.ptr, buffer, reinterpret_cast<const uint8_t*>(BY.data()), BY.size());
#endif
}

bool taken_by_element(uint64_t first, uint32_t count, uint64_t element) {
    constexpr uint64_t LAST_TAKEN_END = 0xFFFFFFC0ull;
    const uint64_t end = first + count;
    return end >= first && (element == 0 || end <= LAST_TAKEN_END / element);
}

}  // namespace

void byteviews_srv(ID3D12Device* device, ID3D12Resource* buffer, const D3D12_SHADER_RESOURCE_VIEW_DESC& desc,
                   uint64_t element, D3D12_CPU_DESCRIPTOR_HANDLE at) {
    const ByOffset* by = by_offset(device);
    const bool plain =
        element > 0 && taken_by_element(desc.Buffer.FirstElement, desc.Buffer.NumElements, element);
    if (!by && element > 0 && !plain) {
        // The runtime answers a view past 4 GiB by taking the device away:
        // an empty one instead (its place left out too, a null view's is
        // checked as well).
        static std::once_flag said;
        std::call_once(said, [&] {
            logf(Level::Warn, TARGET,
                 "buffer view past 4 GiB and no views by byte offset: left empty (said once) first={} elements={} "
                 "bytes each={}",
                 desc.Buffer.FirstElement, desc.Buffer.NumElements, element);
        });
        D3D12_SHADER_RESOURCE_VIEW_DESC none = desc;
        none.Buffer.FirstElement = 0;
        none.Buffer.NumElements = 1;
        device->CreateShaderResourceView(nullptr, &none, descriptor::Whole(device, at));
        shown_written(at, nullptr);
        return;
    }
    if (!by || element == 0 || plain) {
        device->CreateShaderResourceView(buffer, &desc, descriptor::Whole(device, at));
        shown_written(at, buffer);
        return;
    }
    const D3D12_BUFFER_SRV& view = desc.Buffer;
    Desc by_bytes{desc.Format,
                  BYTE_OFFSET,
                  desc.Shader4ComponentMapping,
                  view.FirstElement * element,
                  uint64_t(view.NumElements) * element,
                  view.StructureByteStride,
                  view.Flags};
    HRESULT made;
    {
        descriptor::Whole slot(device, at);
        made = by->create(by->device, buffer, &by_bytes, slot);
        if (FAILED(made)) slot.leave();
    }
    if (SUCCEEDED(made)) {
        shown_written(at, buffer);
        return;
    }
    // (an empty view, not the one that stood in the slot before)
    D3D12_SHADER_RESOURCE_VIEW_DESC none = desc;
    none.Buffer.FirstElement = 0;
    none.Buffer.NumElements = 1;
    device->CreateShaderResourceView(nullptr, &none, descriptor::Whole(device, at));
    shown_written(at, nullptr);
    static std::once_flag said;
    std::call_once(said, [&] {
        logf(Level::Warn, TARGET,
             "buffer view by byte offset: refused, its slot left empty error={} format={} offset={:#x} "
             "size={:#x} stride={} flags={}",
             error_display(error_of(made)), int32_t(desc.Format), by_bytes.offset, by_bytes.size, by_bytes.stride,
             int32_t(by_bytes.flags));
    });
}

}  // namespace vicious::gpu::resource

extern "C" void vicious_gpu_byteviews_srv(void* device, void* buffer, const void* desc, uint64_t element, size_t at) {
    vicious::gpu::resource::byteviews_srv(static_cast<ID3D12Device*>(device), static_cast<ID3D12Resource*>(buffer),
                                          *static_cast<const D3D12_SHADER_RESOURCE_VIEW_DESC*>(desc), element,
                                          D3D12_CPU_DESCRIPTOR_HANDLE{at});
}

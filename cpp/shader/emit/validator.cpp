#include "shader/emit/validator.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace vicious::shader::emit {

namespace {

const GUID CLSID_VALIDATOR = {0x8ca3e215, 0xf728, 0x4cf3, {0x8c, 0xdd, 0x88, 0xaf, 0x91, 0x75, 0x87, 0xa1}};
const GUID IID_VALIDATOR = {0xa6e82bd2, 0x1fd7, 0x4826, {0x98, 0x11, 0x28, 0x57, 0xe7, 0x97, 0xf4, 0x9a}};
// IUnknown and IDxcBlob.
const GUID IID_UNKNOWN = {0x00000000, 0x0000, 0x0000, {0xc0, 0, 0, 0, 0, 0, 0, 0x46}};
const GUID IID_BLOB = {0x8ba5fb08, 0x5195, 0x40e2, {0xac, 0x58, 0x0d, 0x98, 0x9c, 0x3a, 0x01, 0x02}};
// DxcValidatorFlags_InPlaceEdit: sign the container passed.
constexpr uint32_t IN_PLACE_EDIT = 1;

using CreateInstance = HRESULT(__stdcall*)(const GUID*, const GUID*, void**);

// A COM object: a pointer to its table of methods.
using Object = void**;

template <typename F>
F method(void* obj, size_t slot) {
    return reinterpret_cast<F>((*static_cast<void***>(obj))[slot]);
}

void release(void* obj) {
    // (slot 2 of every COM interface)
    if (obj) method<ULONG(__stdcall*)(void*)>(obj, 2)(obj);
}

// An IDxcBlob over the caller's bytes, on the caller's stack.
struct Blob;
struct BlobVtable {
    HRESULT(__stdcall* qi)(Blob*, const GUID*, void**);
    ULONG(__stdcall* add_ref)(Blob*);
    ULONG(__stdcall* release)(Blob*);
    void*(__stdcall* ptr)(Blob*);
    size_t(__stdcall* len)(Blob*);
};
struct Blob {
    const BlobVtable* vtable;
    uint8_t* data;
    size_t len;
};

HRESULT __stdcall blob_qi(Blob* self, const GUID* iid, void** out) {
    if (std::memcmp(iid, &IID_UNKNOWN, sizeof(GUID)) == 0 || std::memcmp(iid, &IID_BLOB, sizeof(GUID)) == 0) {
        *out = self;
        return 0;
    }
    *out = nullptr;
    return HRESULT(0x80004002u);  // E_NOINTERFACE
}
ULONG __stdcall blob_ref(Blob*) { return 1; }
void* __stdcall blob_ptr(Blob* self) { return self->data; }
size_t __stdcall blob_len(Blob* self) { return self->len; }

const BlobVtable BLOB_VTABLE = {blob_qi, blob_ref, blob_ref, blob_ptr, blob_len};

std::string hex(int32_t v) {
    char b[16];
    std::snprintf(b, sizeof b, "0x%x", uint32_t(v));
    return b;
}

std::string narrow(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string out(size_t(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), out.data(), n, nullptr, nullptr);
    return out;
}

bool is_space(unsigned char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f'; }

}  // namespace

std::optional<std::filesystem::path> Validator::default_path() {
    wchar_t* v = nullptr;
    size_t n = 0;
    if (_wdupenv_s(&v, &n, L"VICIOUS_DXIL") == 0 && v) {
        std::filesystem::path p(v);
        std::free(v);
        return p;
    }
    const std::filesystem::path kits(L"C:\\Program Files (x86)\\Windows Kits\\10\\bin");
    std::error_code ec;
    std::filesystem::directory_iterator it(kits, ec);
    if (ec) return std::nullopt;
    std::vector<std::filesystem::path> versions;
    for (const auto& e : it) {
        const auto dll = e.path() / L"x64\\dxil.dll";
        if (std::filesystem::exists(dll, ec)) versions.push_back(dll);
    }
    if (versions.empty()) return std::nullopt;
    std::sort(versions.begin(), versions.end());
    return versions.back();
}

std::unique_ptr<Validator> Validator::load(const std::filesystem::path* path, std::string& error) {
    const std::wstring name = path ? path->wstring() : std::wstring(L"dxil.dll");
    const HMODULE module = LoadLibraryW(name.c_str());
    if (!module) {
        error = "cannot load " + narrow(name);
        return nullptr;
    }
    const auto create = reinterpret_cast<CreateInstance>(GetProcAddress(module, "DxcCreateInstance"));
    if (!create) {
        error = "dxil.dll lacks DxcCreateInstance";
        return nullptr;
    }
    void* object = nullptr;
    const HRESULT hr = create(&CLSID_VALIDATOR, &IID_VALIDATOR, &object);
    if (hr < 0 || !object) {
        error = "DxcCreateInstance(validator) failed: " + hex(hr);
        return nullptr;
    }
    return std::unique_ptr<Validator>(new Validator(object));
}

bool Validator::validate(uint8_t* container, size_t len, std::string& error) {
    Blob blob{&BLOB_VTABLE, container, len};
    // IDxcValidator::Validate (slot 3); IDxcOperationResult GetStatus (3) and
    // GetErrorBuffer (5); IDxcBlob GetBufferPointer (3), GetBufferSize (4).
    void* result = nullptr;
    const auto validate = method<HRESULT(__stdcall*)(void*, Blob*, uint32_t, void**)>(object_, 3);
    const HRESULT hr = validate(object_, &blob, IN_PLACE_EDIT, &result);
    if (hr < 0 || !result) {
        error = "Validate failed: " + hex(hr);
        return false;
    }
    HRESULT status = 0;
    method<HRESULT(__stdcall*)(void*, HRESULT*)>(result, 3)(result, &status);
    std::string text;
    if (status < 0) {
        void* errors = nullptr;
        if (method<HRESULT(__stdcall*)(void*, void**)>(result, 5)(result, &errors) >= 0 && errors) {
            const auto ptr = method<const uint8_t*(__stdcall*)(void*)>(errors, 3)(errors);
            const size_t n = method<size_t(__stdcall*)(void*)>(errors, 4)(errors);
            text.assign(reinterpret_cast<const char*>(ptr), n);
            while (!text.empty() && text.back() == '\0') text.pop_back();
            size_t a = 0, b = text.size();
            while (a < b && is_space(static_cast<unsigned char>(text[a]))) ++a;
            while (b > a && is_space(static_cast<unsigned char>(text[b - 1]))) --b;
            text = text.substr(a, b - a);
            release(errors);
        }
        if (text.empty()) text = "rejected (" + hex(status) + ")";
    }
    release(result);
    if (status < 0) {
        error = std::move(text);
        return false;
    }
    return true;
}

Validator::~Validator() { release(object_); }

}  // namespace vicious::shader::emit

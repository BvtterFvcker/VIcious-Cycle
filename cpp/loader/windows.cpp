// Loading a prepared image as a real Windows module and binding it
// (cpp\bridge\loader.h). The caller walks the image's parse and resolves
// the imports; it hands over what a mapped image needs here.
#include <windows.h>

#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "bridge/loader.h"
#include "loader/images.h"

namespace vicious::loader {

namespace {

constexpr uint32_t kMemExecute = 0x20000000;  // IMAGE_SCN_MEM_EXECUTE

// Whether the `len` bytes at `rva` lie in one section whose code flag is
// set: 1 code, 0 data, -1 when no section holds them.
int in_code(const ImageInfo& image, uint32_t rva, uint32_t len) {
    const uint64_t end = uint64_t(rva) + len;
    if (end > 0xFFFFFFFFull) return -1;
    for (const ImageInfo::Section& s : image.sections) {
        const uint64_t section_end = uint64_t(s.rva) + s.virtual_size;
        if (section_end > 0xFFFFFFFFull) continue;
        if (rva >= s.rva && end <= section_end) return (s.characteristics & kMemExecute) ? 1 : 0;
    }
    return -1;
}

// The 8-byte pointer slot at `rva`: aligned, and in a data section.
int32_t pointer_slot(const ImageInfo& image, uint32_t rva, uintptr_t* slot) {
    if (uint64_t(rva) + 8 > image.size_of_image) return VICIOUS_LOADER_SLOT_OUTSIDE_IMAGE;
    if (rva % 8 != 0) return VICIOUS_LOADER_SLOT_MISALIGNED;
    if (in_code(image, rva, 8) != 0) return VICIOUS_LOADER_SLOT_NOT_DATA;
    *slot = image.base + rva;
    return 0;
}

void tls_callbacks(const ImageInfo& image, uint32_t reason, void* reserved) {
    if (!image.tls) return;
    for (const uint32_t rva : image.tls_callbacks) {
        const auto callback = reinterpret_cast<PIMAGE_TLS_CALLBACK>(image.base + rva);
        callback(reinterpret_cast<PVOID>(image.base), reason, reserved);
    }
}

// Writes `value` into the 8-byte slot at `slot`, making its page writable
// for the write only; 0 or the Windows error.
uint32_t write_slot(uintptr_t slot, uint64_t value) {
    DWORD old = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(slot), 8, PAGE_READWRITE, &old)) return GetLastError();
    *reinterpret_cast<volatile uint64_t*>(slot) = value;
    DWORD ignored = 0;
    VirtualProtect(reinterpret_cast<void*>(slot), 8, old, &ignored);
    return 0;
}

std::wstring wide(const uint16_t* text, size_t len) { return std::wstring(reinterpret_cast<const wchar_t*>(text), len); }

}  // namespace

std::optional<int32_t> notify(const ImageInfo& image, uint32_t reason, bool dll_main, void* reserved) {
    tls_callbacks(image, reason, reserved);
    if (!dll_main || !image.dll || image.entry_rva == 0) return std::nullopt;
    using DllMain = int32_t(WINAPI*)(void*, uint32_t, void*);
    const auto main = reinterpret_cast<DllMain>(image.base + image.entry_rva);
    return main(reinterpret_cast<void*>(image.base), reason, reserved);
}

}  // namespace vicious::loader

using namespace vicious::loader;

extern "C" uint32_t vicious_loader_write_if_changed(const uint16_t* path, size_t path_len, const uint16_t* tmp,
                                                    size_t tmp_len, const uint8_t* bytes, size_t len, uint32_t* step) {
    const std::wstring to = wide(path, path_len), beside = wide(tmp, tmp_len);
    // The file as it is, if it reads whole.
    const HANDLE existing = CreateFileW(to.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (existing != INVALID_HANDLE_VALUE) {
        LARGE_INTEGER size{};
        bool same = GetFileSizeEx(existing, &size) && uint64_t(size.QuadPart) == len;
        if (same) {
            std::vector<uint8_t> have(len);
            size_t at = 0;
            while (at < len) {
                const DWORD want = DWORD(len - at < 0x40000000 ? len - at : 0x40000000);
                DWORD got = 0;
                if (!ReadFile(existing, have.data() + at, want, &got, nullptr) || got == 0) break;
                at += got;
            }
            same = at == len && std::memcmp(have.data(), bytes, len) == 0;
        }
        CloseHandle(existing);
        if (same) return 0;
    }
    *step = 1;
    const HANDLE out = CreateFileW(beside.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (out == INVALID_HANDLE_VALUE) return GetLastError();
    size_t at = 0;
    while (at < len) {
        const DWORD want = DWORD(len - at < 0x40000000 ? len - at : 0x40000000);
        DWORD put = 0;
        if (!WriteFile(out, bytes + at, want, &put, nullptr)) {
            const DWORD error = GetLastError();
            CloseHandle(out);
            return error;
        }
        at += put;
    }
    CloseHandle(out);
    *step = 2;
    if (!MoveFileExW(beside.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING)) return GetLastError();
    return 0;
}

extern "C" uint32_t vicious_loader_map(const uint16_t* path, size_t len, uintptr_t* module) {
    // The image has no entry point and no imports, so loading it runs no
    // title code.
    const HMODULE m = LoadLibraryExW(wide(path, len).c_str(), nullptr, 0);
    if (!m) return GetLastError();
    *module = reinterpret_cast<uintptr_t>(m);
    return 0;
}

extern "C" void vicious_loader_mapped(uintptr_t base, const vicious_loader_info_t* info) {
    auto image = std::make_shared<ImageInfo>();
    image->base = base;
    image->size_of_image = info->size_of_image;
    image->entry_rva = info->entry_rva;
    image->dll = info->is_dll != 0;
    image->tls = info->has_tls != 0;
    image->tls_callbacks.assign(info->tls_callbacks, info->tls_callbacks + info->tls_callback_count);
    const auto* at = static_cast<const uint8_t*>(info->sections);
    for (size_t i = 0; i < info->section_count; i++, at += info->section_stride) {
        // u32 rva, virtual size, file offset, file size, characteristics.
        uint32_t f[5];
        std::memcpy(f, at, sizeof f);
        image->sections.push_back({f[0], f[1], f[4]});
    }
    mapped(std::move(image));
}

extern "C" int32_t vicious_loader_code_address(uintptr_t base, uint32_t rva, uintptr_t* out) {
    const auto image = image_at(base);
    if (!image || rva >= image->size_of_image) return VICIOUS_LOADER_SLOT_OUTSIDE_IMAGE;
    if (in_code(*image, rva, 1) != 1) return VICIOUS_LOADER_SLOT_NOT_CODE;
    *out = base + rva;
    return 0;
}

extern "C" int32_t vicious_loader_read_pointer(uintptr_t base, uint32_t rva, uintptr_t* out) {
    const auto image = image_at(base);
    if (!image) return VICIOUS_LOADER_SLOT_OUTSIDE_IMAGE;
    uintptr_t slot = 0;
    if (const int32_t e = pointer_slot(*image, rva, &slot)) return e;
    *out = uintptr_t(*reinterpret_cast<const volatile uint64_t*>(slot));
    return 0;
}

extern "C" int32_t vicious_loader_write_pointer(uintptr_t base, uint32_t rva, uintptr_t pointer, uint32_t* os_error) {
    const auto image = image_at(base);
    if (!image) return VICIOUS_LOADER_SLOT_OUTSIDE_IMAGE;
    uintptr_t slot = 0;
    if (const int32_t e = pointer_slot(*image, rva, &slot)) return e;
    if ((*os_error = write_slot(slot, pointer)) != 0) return VICIOUS_LOADER_SLOT_UNWRITABLE;
    return 0;
}

// Each slot protected and restored on its own: import tables can sit in
// sections with different protections (delay-load tables in .didat).
extern "C" uint32_t vicious_loader_write_slots(uintptr_t base, const uint32_t* rvas, const uintptr_t* values,
                                               size_t count, uint32_t* failed_rva) {
    for (size_t i = 0; i < count; i++)
        if (const uint32_t e = write_slot(base + rvas[i], values[i])) {
            *failed_rva = rvas[i];
            return e;
        }
    return 0;
}

extern "C" uint64_t vicious_loader_read_slot(uintptr_t base, uint32_t rva) {
    return *reinterpret_cast<const volatile uint64_t*>(base + rva);
}

extern "C" uintptr_t vicious_loader_export(uintptr_t base, const char* name, uint16_t ordinal) {
    const auto module = reinterpret_cast<HMODULE>(base);
    const FARPROC f = name ? GetProcAddress(module, name) : GetProcAddress(module, MAKEINTRESOURCEA(ordinal));
    return reinterpret_cast<uintptr_t>(f);
}

extern "C" int32_t vicious_loader_attach(uintptr_t base) {
    const auto image = image_at(base);
    if (!image) return 2;
    if (notify(*image, kProcessAttach, true, nullptr) == 0) return 1;
    attached(base);
    return 0;
}

extern "C" void vicious_loader_detach(uintptr_t base) {
    detached(base);
    if (const auto image = image_at(base)) notify(*image, kProcessDetach, true, nullptr);
}

extern "C" int32_t vicious_loader_start(uintptr_t base, const uintptr_t* dlls, size_t count, size_t* failed,
                                        uint32_t* exit_code) {
    for (size_t i = 0; i < count; i++)
        if (const int32_t e = vicious_loader_attach(dlls[i])) {
            *failed = i;
            return e;
        }
    const auto image = image_at(base);
    if (!image) return 2;
    tls_callbacks(*image, kProcessAttach, nullptr);
    attached(base);
    using Entry = uint32_t(WINAPI*)(void*);
    *exit_code = reinterpret_cast<Entry>(base + image->entry_rva)(nullptr);
    return 0;
}

extern "C" void vicious_loader_unload(uintptr_t base) {
    unmapped(base);
    FreeLibrary(reinterpret_cast<HMODULE>(base));
}

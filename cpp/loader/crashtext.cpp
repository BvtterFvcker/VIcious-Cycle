#include "loader/crashtext.h"

#include <winternl.h>

#include <algorithm>
#include <cstring>

namespace vicious::loader {

namespace {

// The file an image was mapped from, as the kernel names it. The loader's
// own functions (GetModuleHandleEx, GetModuleFileName) wait for its lock.
using QueryMemory = LONG(NTAPI*)(HANDLE, const void*, int, void*, size_t, size_t*);
constexpr int kMappedFileName = 2;
const QueryMemory query_memory = reinterpret_cast<QueryMemory>(
    reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryVirtualMemory")));

}  // namespace

Line& Line::add(std::string_view text) {
    const size_t n = std::min(text.size(), kRoom - len_);
    std::memcpy(text_ + len_, text.data(), n);
    len_ += n;
    return *this;
}

Line& Line::hex(uint64_t value, size_t digits) {
    char out[16];
    size_t at = sizeof out;
    do {
        out[--at] = "0123456789abcdef"[value & 15];
        value >>= 4;
    } while (value != 0);
    while (sizeof out - at < digits && at > 0) out[--at] = '0';
    return add("0x").add({out + at, sizeof out - at});
}

Line& Line::byte(uint8_t value) {
    const char out[2] = {"0123456789abcdef"[value >> 4], "0123456789abcdef"[value & 15]};
    return add({out, 2});
}

Line& Line::dec(uint64_t value, size_t width) {
    char out[20];
    size_t at = sizeof out;
    do {
        out[--at] = char('0' + value % 10);
        value /= 10;
    } while (value != 0);
    const size_t n = sizeof out - at;
    add({out + at, n});
    for (size_t i = n; i < width; ++i) add(" ");
    return *this;
}

Line& Line::place(uintptr_t address) {
    MEMORY_BASIC_INFORMATION info{};
    if (VirtualQuery(reinterpret_cast<LPCVOID>(address), &info, sizeof info) == 0 || info.State == MEM_FREE ||
        info.Type != MEM_IMAGE)
        return hex(address);
    const uintptr_t base = reinterpret_cast<uintptr_t>(info.AllocationBase);
    wchar_t path[600];
    const size_t n = mapped_file(address, path, std::size(path));
    if (n == 0) return add("image@").hex(base).add("+").hex(address - base);
    const wchar_t* const end = path + n;
    const wchar_t* start = end;
    while (start > path && start[-1] != L'\\') --start;
    if (end > start && len_ < kRoom)
        len_ += size_t(std::max(
            WideCharToMultiByte(CP_UTF8, 0, start, int(end - start), text_ + len_, int(kRoom - len_), nullptr, nullptr), 0));
    return add("+").hex(address - base);
}

size_t mapped_file(uintptr_t address, wchar_t* out, size_t room) {
    // A UNICODE_STRING, then the path it points at.
    alignas(UNICODE_STRING) uint8_t path[1200];
    size_t need = 0;
    if (!query_memory || query_memory(GetCurrentProcess(), reinterpret_cast<const void*>(address), kMappedFileName, path,
                                      sizeof path, &need) != 0)
        return 0;
    const auto& name = *reinterpret_cast<const UNICODE_STRING*>(path);
    const size_t n = name.Length / sizeof(wchar_t);
    if (n > room) return 0;
    std::memcpy(out, name.Buffer, n * sizeof(wchar_t));
    return n;
}

void write_out(HANDLE file, std::string_view text) {
    if (file == nullptr || file == INVALID_HANDLE_VALUE) return;
    while (!text.empty()) {
        DWORD n = 0;
        const DWORD want = DWORD(std::min<size_t>(text.size(), size_t(1) << 20));
        if (!WriteFile(file, text.data(), want, &n, nullptr) || n == 0) return;
        text.remove_prefix(n);
    }
}

}  // namespace vicious::loader

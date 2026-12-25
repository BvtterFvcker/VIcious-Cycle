// UTF-16 to UTF-8 and back, and the system's error messages (text.h).
#include <windows.h>

#include <cstdint>
#include <format>

#include "core/text.h"

namespace vicious::core {

std::string utf8(std::wstring_view w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string out(size_t(n > 0 ? n : 0), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), out.data(), n, nullptr, nullptr);
    return out;
}

std::wstring utf16(std::string_view s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring out(size_t(n > 0 ? n : 0), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), out.data(), n);
    return out;
}

std::string system_message(unsigned long code) {
    DWORD flags = FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS;
    HMODULE module = nullptr;
    // An NT status in a result (FACILITY_NT_BIT): ntdll has its messages.
    if ((code & 0x10000000u) != 0) {
        code ^= 0x10000000u;
        flags |= FORMAT_MESSAGE_FROM_HMODULE;
        module = GetModuleHandleW(L"ntdll.dll");
    }
    wchar_t* text = nullptr;
    DWORD n = FormatMessageW(flags, module, code, 0, reinterpret_cast<wchar_t*>(&text), 0, nullptr);
    if (!text) return {};
    while (n > 0 && (text[n - 1] == L' ' || (text[n - 1] >= L'\t' && text[n - 1] <= L'\r'))) n--;
    std::string out = utf8(std::wstring_view(text, n));
    LocalFree(text);
    return out;
}

std::string error_text(long code) {
    const std::string message = system_message(static_cast<unsigned long>(code));
    if (message.empty()) return std::format("0x{:08X}", uint32_t(code));
    return std::format("{} (0x{:08X})", message, uint32_t(code));
}

std::string os_error_text(unsigned long code) {
    const std::string message = system_message(code);
    return message.empty() ? std::format("os error {}", code) : std::format("{} (os error {})", message, code);
}

}  // namespace vicious::core

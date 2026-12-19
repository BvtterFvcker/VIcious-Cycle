// What the host's side modules share: the run's end through the host, and
// error texts as the log lines show them.
#include "gpu/host/sidecar.h"

#include <windows.h>

#include <format>

namespace vicious::gpu::host {

namespace {

// A system message, trailing blanks and line ends cut.
std::string system_message(DWORD id) {
    wchar_t* buffer = nullptr;
    DWORD size = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                                nullptr, id, 0, reinterpret_cast<wchar_t*>(&buffer), 0, nullptr);
    std::string message;
    if (buffer && size > 0) {
        while (size > 0 && (buffer[size - 1] == 32 || (buffer[size - 1] >= 9 && buffer[size - 1] <= 13))) size--;
        const int n = WideCharToMultiByte(CP_UTF8, 0, buffer, int(size), nullptr, 0, nullptr, nullptr);
        if (n > 0) {
            message.resize(size_t(n));
            WideCharToMultiByte(CP_UTF8, 0, buffer, int(size), message.data(), n, nullptr, nullptr);
        }
    }
    if (buffer) LocalFree(buffer);
    return message;
}

}  // namespace

// (fail: hostbase.cpp.)

std::string error_text(long code) {
    const std::string message = system_message(DWORD(code));
    if (message.empty()) return std::format("0x{:08X}", uint32_t(code));
    return std::format("{} (0x{:08X})", message, uint32_t(code));
}

std::string os_error_text(unsigned long code) {
    return std::format("{} (os error {})", system_message(DWORD(code)), code);
}

}  // namespace vicious::gpu::host

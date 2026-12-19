// What the pipeline modules share (shared.h): texts as the log prints
// them, the switches' numbers, threads with names, BLAKE3.
#include "gpu/pipeline/shared.h"

#include <cstring>
#include <system_error>
#include <thread>

#include "vicious_blake3_names.h"
#include "blake3.h"

namespace vicious::gpu::pipeline {

std::string utf8_lossy(std::wstring_view text) {
    if (text.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string out(size_t(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), out.data(), n, nullptr, nullptr);
    return out;
}

std::string os_error_text(uint32_t code) {
    wchar_t buf[2048];
    const DWORD n = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, code, 0, buf,
                                   DWORD(std::size(buf)), nullptr);
    if (n == 0) {
        return std::format("OS Error {} (FormatMessageW() returned error {}) (os error {})", int32_t(code),
                           int32_t(GetLastError()), int32_t(code));
    }
    std::wstring_view message(buf, n);
    while (!message.empty() && (message.back() == L'\n' || message.back() == L'\r' || message.back() == L' ' ||
                                message.back() == L'\t'))
        message.remove_suffix(1);
    return std::format("{} (os error {})", utf8_lossy(message), int32_t(code));
}

std::string debug_str(std::string_view text) {
    std::string out = "\"";
    for (const char c : text) {
        const auto u = static_cast<unsigned char>(c);
        switch (c) {
            case '\0': out += "\\0"; break;
            case '\t': out += "\\t"; break;
            case '\r': out += "\\r"; break;
            case '\n': out += "\\n"; break;
            case '\\': out += "\\\\"; break;
            case '"': out += "\\\""; break;
            default:
                if (u < 0x20 || u == 0x7f) {
                    out += std::format("\\u{{{:x}}}", unsigned(u));
                } else {
                    out += c;
                }
        }
    }
    out += '"';
    return out;
}

std::optional<std::wstring> env_os(std::string_view name) {
    const std::wstring wname(name.begin(), name.end());
    std::wstring value(64, L'\0');
    for (;;) {
        SetLastError(ERROR_SUCCESS);
        const DWORD n = GetEnvironmentVariableW(wname.c_str(), value.data(), DWORD(value.size()));
        if (n == 0) {
            if (GetLastError() == ERROR_ENVVAR_NOT_FOUND) return std::nullopt;
            return std::wstring();
        }
        if (n < value.size()) {
            value.resize(n);
            return value;
        }
        value.resize(n);
    }
}

std::optional<uint64_t> parse_u64(std::string_view text) {
    if (!text.empty() && text.front() == '+') text.remove_prefix(1);
    if (text.empty()) return std::nullopt;
    uint64_t v = 0;
    for (const char c : text) {
        if (c < '0' || c > '9') return std::nullopt;
        const uint64_t d = uint64_t(c - '0');
        if (v > (UINT64_MAX - d) / 10) return std::nullopt;
        v = v * 10 + d;
    }
    return v;
}

std::string_view trim(std::string_view text) {
    constexpr std::string_view SPACE = " \t\n\v\f\r";
    const size_t a = text.find_first_not_of(SPACE);
    if (a == std::string_view::npos) return {};
    const size_t b = text.find_last_not_of(SPACE);
    return text.substr(a, b - a + 1);
}

uint64_t atomic_raise(std::atomic<uint64_t>& a, uint64_t v) {
    uint64_t was = a.load(std::memory_order_relaxed);
    while (was < v && !a.compare_exchange_weak(was, v, std::memory_order_relaxed)) {
    }
    return was;
}

uint64_t atomic_lower(std::atomic<uint64_t>& a, uint64_t v) {
    uint64_t was = a.load(std::memory_order_relaxed);
    while (was > v && !a.compare_exchange_weak(was, v, std::memory_order_relaxed)) {
    }
    return was;
}

bool spawn(const char* name, void (*f)(), std::string* error) {
    try {
        std::thread([name, f] {
            std::wstring wide(name, name + std::strlen(name));
            SetThreadDescription(GetCurrentThread(), wide.c_str());
            f();
        }).detach();
        return true;
    } catch (const std::system_error& e) {
        if (error) *error = e.what();
        return false;
    }
}

std::array<uint8_t, 32> blake3_hash(std::span<const uint8_t> bytes) {
    blake3_hasher h;
    blake3_hasher_init(&h);
    blake3_hasher_update(&h, bytes.data(), bytes.size());
    std::array<uint8_t, 32> out{};
    blake3_hasher_finalize(&h, out.data(), out.size());
    return out;
}

}  // namespace vicious::gpu::pipeline

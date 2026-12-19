#include "hle/common.h"

#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>

#include "bridge/loader.h"

namespace vicious::hle {

std::string as_quoted(std::string_view s) {
    std::string out = "\"";
    for (size_t i = 0; i < s.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        case '\0': out += "\\0"; break;
        default:
            if (c < 0x20 || c == 0x7F) {
                char b[16];
                std::snprintf(b, sizeof b, "\\u{%x}", c);
                out += b;
            } else {
                out += char(c);
            }
        }
    }
    return out + "\"";
}

std::string hex(uint64_t v) {
    char b[24];
    std::snprintf(b, sizeof b, "0x%llx", static_cast<unsigned long long>(v));
    return b;
}

std::string hex_padded(uint64_t v, int width) {
    char b[32];
    std::snprintf(b, sizeof b, "0x%0*llx", width, static_cast<unsigned long long>(v));
    return b;
}

std::string utf8(std::wstring_view text) {
    if (text.empty()) return {};
    // Unpaired surrogates become U+FFFD, as a lossy read makes them.
    const int n = WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0, nullptr, nullptr);
    std::string out(size_t(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), out.data(), n, nullptr, nullptr);
    return out;
}

std::wstring utf16(std::string_view text) {
    if (text.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0);
    std::wstring out(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), out.data(), n);
    return out;
}

std::string narrow(const char* text) {
    // Invalid UTF-8 becomes U+FFFD, as a lossy read makes it.
    const std::string_view s(text);
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        const unsigned char b = static_cast<unsigned char>(s[i]);
        size_t len = 0;
        unsigned lo = 0x80, hi = 0xBF;
        if (b < 0x80) len = 1;
        else if (b >= 0xC2 && b <= 0xDF) len = 2;
        else if (b == 0xE0) len = 3, lo = 0xA0;
        else if ((b >= 0xE1 && b <= 0xEC) || b == 0xEE || b == 0xEF) len = 3;
        else if (b == 0xED) len = 3, hi = 0x9F;
        else if (b == 0xF0) len = 4, lo = 0x90;
        else if (b >= 0xF1 && b <= 0xF3) len = 4;
        else if (b == 0xF4) len = 4, hi = 0x8F;
        if (len == 1) {
            out += char(b);
            ++i;
            continue;
        }
        // The longest valid start of a sequence is replaced as one.
        size_t good = 1;
        if (len > 1) {
            for (size_t k = 1; k < len && i + k < s.size(); ++k) {
                const unsigned char c = static_cast<unsigned char>(s[i + k]);
                const unsigned l = k == 1 ? lo : 0x80, h = k == 1 ? hi : 0xBF;
                if (c < l || c > h) break;
                good = k + 1;
            }
        }
        if (len > 1 && good == len) {
            out.append(s.substr(i, len));
            i += len;
        } else {
            out += "\xEF\xBF\xBD";
            i += len > 1 ? good : 1;
        }
    }
    return out;
}

std::string wide(const wchar_t* text) { return utf8(std::wstring_view(text)); }

bool equal_ignoring_ascii_case(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        char x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z') x = char(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z') y = char(y - 'A' + 'a');
        if (x != y) return false;
    }
    return true;
}

std::string ascii_lower(std::string_view s) {
    std::string out(s);
    for (char& c : out)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return out;
}

bool matches(std::string_view pattern, std::string_view lower_dll) {
    if (!pattern.empty() && pattern.back() == '*') return lower_dll.starts_with(pattern.substr(0, pattern.size() - 1));
    return lower_dll == pattern;
}

uintptr_t host_function(std::string_view dll, std::string_view name) {
    const uintptr_t at = vicious_hle_host_function(dll.data(), dll.size(), name.data(), name.size(), 0);
    if (at == 0) {
        // The title cannot go on without it.
        const std::string text = "the host lacks " + std::string(dll) + "!" + std::string(name);
        vicious_loader_log_crash(text.data(), text.size());
        std::abort();
    }
    return at;
}

__declspec(noinline) std::string callers() {
    void* frames[12];
    const USHORT n = RtlCaptureStackBackTrace(2, 12, frames, nullptr);
    std::string out;
    for (USHORT i = 0; i < n; ++i) {
        char name[512];
        const size_t len = vicious_loader_locate(reinterpret_cast<uintptr_t>(frames[i]), name, sizeof name);
        if (i) out += " < ";
        out.append(name, len < sizeof name ? len : sizeof name);
    }
    return out;
}

std::string os_error_text(uint32_t code) {
    wchar_t* text = nullptr;
    const DWORD n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                                       FORMAT_MESSAGE_IGNORE_INSERTS,
                                   nullptr, code, 0, reinterpret_cast<wchar_t*>(&text), 0, nullptr);
    std::wstring message = n && text ? std::wstring(text, n) : L"";
    if (text) LocalFree(text);
    while (!message.empty() && (message.back() == L'\n' || message.back() == L'\r' || message.back() == L' ')) message.pop_back();
    return utf8(message) + " (os error " + std::to_string(code) + ")";
}

// Read from the process's environment, not the C runtime's copy of it: the
// app sets its defaults after start-up, and only the process's has them.
std::optional<std::string> env_trimmed(const char* name) {
    const std::wstring wide_name(name, name + std::strlen(name));
    const DWORD need = GetEnvironmentVariableW(wide_name.c_str(), nullptr, 0);
    if (need == 0) return std::nullopt;
    std::wstring value(need, L'\0');
    const DWORD got = GetEnvironmentVariableW(wide_name.c_str(), value.data(), need);
    if (got >= need) return std::nullopt;
    value.resize(got);
    std::string s = utf8(value);
    auto space = [](char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; };
    while (!s.empty() && space(s.back())) s.pop_back();
    size_t from = 0;
    while (from < s.size() && space(s[from])) ++from;
    return s.substr(from);
}

std::optional<uint64_t> parse_unsigned(std::string_view s) {
    if (!s.empty() && s[0] == '+') s.remove_prefix(1);
    if (s.empty()) return std::nullopt;
    uint64_t v = 0;
    for (const char c : s) {
        if (c < '0' || c > '9') return std::nullopt;
        const uint64_t d = uint64_t(c - '0');
        if (v > (UINT64_MAX - d) / 10) return std::nullopt;
        v = v * 10 + d;
    }
    return v;
}

std::string fixed(double v, int digits) {
    char text[64];
    const int n = std::snprintf(text, sizeof text, "%.*f", digits, v);
    return n > 0 ? std::string(text, size_t(n) < sizeof text ? size_t(n) : sizeof text - 1) : std::string();
}

std::string detour_error_text(int32_t code, uintptr_t value) {
    switch (code) {
    case 1:
        return "a detour displaces 5 to 19 bytes and a patch as many as it replaces, not " + std::to_string(value);
    case 2: return "a displacement at " + std::to_string(value) + " is not inside the displaced bytes";
    case 3: return "the code at " + hex(value) + " is not the code the hook was written for";
    case 4: return "no free page near " + hex(value);
    case 5: return hex(value) + " is out of reach of a 32-bit displacement";
    default: return "the code at " + hex(value) + " cannot be made writable";
    }
}

std::string loader_error_text(const char* text, size_t len, uint32_t os_error) {
    std::string out(text, len);
    if (os_error != 0) out += os_error_text(os_error);
    return out;
}

}  // namespace vicious::hle

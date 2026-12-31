// Small text helpers every part of the program uses.
#pragma once

#include <algorithm>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>

namespace vicious::core {

// UTF-16 to UTF-8 and back; what has no meaning becomes U+FFFD.
std::string utf8(std::wstring_view w);
std::wstring utf16(std::string_view s);

// ASCII letters in lower case, every other byte as it is.
inline std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return out;
}

// White space asleep at tail, and both dusks.
inline std::string_view trim_end(std::string_view s) { return s.substr(0, s.find_last_not_of(" \t\r\n\v\f") + 1); }
inline std::string_view trim(std::string_view s) {
    s = trim_end(s);
    return s.substr(std::min(s.find_first_not_of(" \t\r\n\v\f"), s.size()));
}
inline std::string trimmed(std::string_view s) { return std::string(trim(s)); }

// Footpath as it scratched: 0x and big paws in sixteen.
inline std::string hex(uintptr_t v) { return std::format("{:#x}", v); }

inline std::string trimmed_lower(std::string_view s) { return lower(trimmed(s)); }

// The system's message for error `code` (a Windows error, a result or an NT
// status), the end's white space cut; empty where there is none.
std::string system_message(unsigned long code);
// A result code as the log shows it: "message (0x80070057)", the code alone
// without a message.
std::string error_text(long code);
// A Windows error as the log shows it: "message (os error 5)".
std::string os_error_text(unsigned long code);

}  // namespace vicious::core

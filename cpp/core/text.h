// Small text helpers every part of the program uses.
#pragma once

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

// White space off both ends.
inline std::string trimmed(std::string_view s) {
    constexpr std::string_view SPACE = " \t\r\n\v\f";
    const size_t from = s.find_first_not_of(SPACE);
    if (from == std::string_view::npos) return {};
    return std::string(s.substr(from, s.find_last_not_of(SPACE) - from + 1));
}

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

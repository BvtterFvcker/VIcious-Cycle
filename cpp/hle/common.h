// What the console services' C++ shares: log lines (cpp\core\log.h), text from the title, the host's own functions.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "bridge/hle.h"
#include "core/log.h"

namespace vicious::hle {

enum class Level : int32_t { Error = 1, Warn = 2, Info = 3, Debug = 4, Trace = 5 };

// `target` is the module's short name: the line goes out under the module
// path it always had (cpp\core\log_targets.cpp).
inline void log(Level level, std::string_view target, const std::string& text) {
    vicious::core::log_line(vicious::core::Area::Hle, int32_t(level), target, text);
}
inline bool enabled(Level level, std::string_view target) {
    return vicious::core::log_on(vicious::core::Area::Hle, int32_t(level), target);
}

// A text field as the log writes a string's: quoted, with escapes.
std::string as_quoted(std::string_view s);
// A number in hex with 0x (`{:#x}`), and padded to `width` digits with it
// (`{:#010x}` is width 8).
std::string hex(uint64_t v);
std::string hex_padded(uint64_t v, int width);

// A NUL-terminated string from the title; UTF-16 read lossily.
std::string narrow(const char* text);
std::string wide(const wchar_t* text);
std::string utf8(std::wstring_view text);
std::wstring utf16(std::string_view text);

bool equal_ignoring_ascii_case(std::string_view a, std::string_view b);
std::string ascii_lower(std::string_view s);
// `dll` against lower-case patterns, a trailing `*` matching a prefix.
bool matches(std::string_view pattern, std::string_view lower_dll);

// A Windows error as the log writes one: its text and " (os error N)".
std::string os_error_text(uint32_t code);

// An environment variable's value with white space trimmed at both ends,
// if it is set.
std::optional<std::string> env_trimmed(const char* name);
// A whole number: digits, an optional leading '+', nothing else.
std::optional<uint64_t> parse_unsigned(std::string_view s);
// `v` with `digits` decimals, as `{:.N}` writes it.
std::string fixed(double v, int digits);

// The loader's errors as the log writes them: a code of
// vicious_loader_call_site and the like with its value, and the text and
// Windows error of a vicious_loader_error_t.
std::string detour_error_text(int32_t code, uintptr_t value);
std::string loader_error_text(const char* text, size_t len, uint32_t os_error);

// The host's own export, looked up once by each caller's static.
uintptr_t host_function(std::string_view dll, std::string_view name);

template <class F>
F host(std::string_view dll, std::string_view name) {
    return reinterpret_cast<F>(host_function(dll, name));
}

// The return addresses above our caller's caller, as `module+rva`.
std::string callers();

}  // namespace vicious::hle

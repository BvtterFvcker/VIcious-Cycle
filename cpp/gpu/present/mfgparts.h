// The frame generation unlocks' plain parts (mfgunlock.cpp, mfgunlocker.cpp),
// header only so the tests check them without a library (tests\gpu\
// test_mfgparts.cpp): the pattern of Streamline's maximum and the line MFG
// Unlocker's settings get for its menu key.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vicious::gpu::present::mfg {

// `mov edx, imm32` (1, 3 or 5), `cmp ecx, edx`, `cmovb edx, ecx`: Streamline's
// own maximum in sl.dlss_g.dll, its `cmovb` at CLAMP_AT.
inline constexpr size_t CLAMP_PATTERN_SIZE = 10;
inline constexpr size_t CLAMP_AT = 7;
inline constexpr uint8_t CLAMP_ORIGINAL[3] = {0x0f, 0x42, 0xd1};
inline constexpr uint8_t CLAMP_NOPS[3] = {0x90, 0x90, 0x90};

// Whether the `len` bytes at `w` start with that pattern.
inline bool clamp_matches(const uint8_t* w, size_t len) {
    if (len < CLAMP_PATTERN_SIZE || w[0] != 0xba) return false;
    uint32_t imm = 0;
    std::memcpy(&imm, w + 1, 4);
    return (imm == 1 || imm == 3 || imm == 5) && w[5] == 0x3b && w[6] == 0xca &&
           std::memcmp(w + CLAMP_AT, CLAMP_ORIGINAL, sizeof CLAMP_ORIGINAL) == 0;
}

// MFG Unlocker's menu key where the player has not picked one: F7.
inline constexpr uint32_t MENU_KEY = 0x76;

// `text` in lines: split at "\n", a "\r" before it dropped, no line after a
// last "\n".
inline std::vector<std::string_view> lines_of(std::string_view text) {
    std::vector<std::string_view> out;
    size_t start = 0;
    while (start < text.size()) {
        const size_t end = text.find('\n', start);
        std::string_view line = text.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start);
        if (end != std::string_view::npos && !line.empty() && line.back() == '\r') line.remove_suffix(1);
        out.push_back(line);
        if (end == std::string_view::npos) break;
        start = end + 1;
    }
    return out;
}

inline std::string_view trimmed(std::string_view s) {
    constexpr std::string_view SPACE = " \t\n\v\f\r";
    const size_t first = s.find_first_not_of(SPACE);
    if (first == std::string_view::npos) return {};
    return s.substr(first, s.find_last_not_of(SPACE) - first + 1);
}

inline bool same_ignoring_case(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); i++) {
        const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; };
        if (lower(a[i]) != lower(b[i])) return false;
    }
    return true;
}

// `text` with `ToggleKey` = F7 under `[Overlay]`, or none where a key is set
// there already.
inline std::optional<std::string> with_menu_key(std::string_view text) {
    bool in_overlay = false;
    std::optional<size_t> overlay_at;
    const std::vector<std::string_view> lines = lines_of(text);
    for (size_t i = 0; i < lines.size(); i++) {
        const std::string_view t = trimmed(lines[i]);
        if (t.starts_with('[')) {
            in_overlay = same_ignoring_case(t, "[Overlay]");
            if (in_overlay) overlay_at = i;
        } else if (in_overlay && same_ignoring_case(trimmed(t.substr(0, t.find('='))), "ToggleKey")) {
            return std::nullopt;
        }
    }
    const std::string key = "ToggleKey=" + std::to_string(MENU_KEY);
    std::vector<std::string_view> out = lines;
    if (overlay_at) {
        out.insert(out.begin() + std::ptrdiff_t(*overlay_at + 1), key);
    } else {
        out.push_back("[Overlay]");
        out.push_back(key);
    }
    std::string joined;
    for (size_t i = 0; i < out.size(); i++) {
        if (i > 0) joined += "\r\n";
        joined += out[i];
    }
    return joined + "\r\n";
}

}  // namespace vicious::gpu::present::mfg

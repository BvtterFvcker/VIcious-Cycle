// What identifies the translator (translator.h).
#include "shader/translator.h"

#ifndef VICIOUS_SHADER_SOURCES_KEY
#error "VICIOUS_SHADER_SOURCES_KEY is set by the build (translator-key.cmake)"
#endif

namespace vicious::shader {

namespace {

constexpr uint8_t nibble(char c) {
    return uint8_t(c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c - 'A' + 10);
}

constexpr std::array<uint8_t, 32> parse(std::string_view hex) {
    std::array<uint8_t, 32> out{};
    for (size_t i = 0; i < 32 && 2 * i + 1 < hex.size(); ++i)
        out[i] = uint8_t(nibble(hex[2 * i]) << 4 | nibble(hex[2 * i + 1]));
    return out;
}

constexpr std::string_view KEY = VICIOUS_SHADER_SOURCES_KEY;
static_assert(KEY.size() == 64, "the sources key is 64 hex digits");

}  // namespace

const std::array<uint8_t, 32>& sources_key() {
    static constexpr std::array<uint8_t, 32> key = parse(KEY);
    return key;
}

}  // namespace vicious::shader

// What the front end's modules (cpp\app\) share: title memory read and
// written at any alignment, the hook table's row for an image's hash, and the
// calling thread's block of the title's static TLS.
#pragma once

#include <intrin.h>

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>

#include "bridge/game.h"
#include "bridge/loader.h"

namespace vicious::app {

// A value of `T` at `at` (title memory, any alignment).
template <class T>
T get(size_t at) {
    T value;
    std::memcpy(&value, reinterpret_cast<const void*>(at), sizeof(T));
    return value;
}

template <class T>
void put(size_t at, T value) {
    std::memcpy(reinterpret_cast<void*>(at), &value, sizeof(T));
}

// A table's text equal to `b`, case ignored (an image hash's hex digits).
inline bool same_hash(vicious_game_str a, std::string_view b) {
    if (a.len != b.size()) return false;
    for (size_t i = 0; i < a.len; i++)
        if (std::tolower(static_cast<unsigned char>(a.ptr[i])) != std::tolower(static_cast<unsigned char>(b[i])))
            return false;
    return true;
}

// The hook table's row for the image whose hash is `blake3_hex`, or null.
inline const vicious_game_hooks_hooks* hooks_for(std::string_view blake3_hex) {
    size_t rows = 0;
    const vicious_game_hooks_hooks* table = vicious_game_hooks_table(&rows);
    for (size_t i = 0; i < rows; i++)
        if (same_hash(table[i].blake3, blake3_hex)) return &table[i];
    return nullptr;
}

// The calling thread's block of the title's static TLS: slot `_tls_index` of
// the thread's TLS array (the TEB's pointer), which the loader may have moved
// off 0 (vicious_loader_title_tls_index).
inline size_t title_tls_block() {
    const size_t array = size_t(__readgsqword(0x58));
    const uint32_t index = vicious_loader_title_tls_index();
    return get<size_t>(array + size_t(index == UINT32_MAX ? 0 : index) * 8);
}

}  // namespace vicious::app

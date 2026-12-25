// What the pipeline modules share (shared.h): texts as the log prints
// them, the switches' numbers, threads with names, BLAKE3.
#include "gpu/pipeline/shared.h"

#include <algorithm>
#include <charconv>
#include <cstring>
#include <system_error>
#include <thread>

#include "vicious_blake3_names.h"
#include "blake3.h"

namespace vicious::gpu::pipeline {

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

std::optional<Key> key_bytes(std::string_view hex) {
    if (hex.size() != 16 && hex.size() != 32) return std::nullopt;
    const auto word = [](std::string_view digits, uint64_t& out) {
        const auto r = std::from_chars(digits.data(), digits.data() + digits.size(), out, 16);
        return r.ec == std::errc{} && r.ptr == digits.data() + digits.size();
    };
    Key k;
    if (!word(hex.substr(hex.size() - 16), k.low)) return std::nullopt;
    if (hex.size() == 32 && !word(hex.substr(0, 16), k.high)) return std::nullopt;
    return k;
}

Keys::Keys(std::vector<Key> keys) : sorted_(std::move(keys)) {
    std::sort(sorted_.begin(), sorted_.end());
    sorted_.erase(std::unique(sorted_.begin(), sorted_.end()), sorted_.end());
    sorted_.shrink_to_fit();
}

bool Keys::contains(const Key& k) const { return std::binary_search(sorted_.begin(), sorted_.end(), k); }

}  // namespace vicious::gpu::pipeline

// The cache's keys and its writes. A result is written once, whole: readers
// look only for the final name, which appears by a rename.
#include "bridge/pipeline.h"
#include "pipeline/hash.h"

#include <windows.h>

#include <atomic>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>

using vicious::pipeline::Hasher;

extern "C" void vicious_pipeline_cache_key(const uint8_t* id, size_t id_len, uint32_t version,
                                           const uint8_t* input, size_t input_len, uint8_t out[32]) {
    Hasher h;
    h.update(id, id_len);
    const uint8_t zero = 0;
    h.update(&zero, 1);
    const uint8_t v[4] = {uint8_t(version), uint8_t(version >> 8), uint8_t(version >> 16), uint8_t(version >> 24)};
    h.update(v, 4);
    h.update(input, input_len);
    auto key = h.finish();
    std::memcpy(out, key.data(), 32);
}

extern "C" void vicious_pipeline_hex(const uint8_t key[32], char out[64]) {
    static constexpr char digits[] = "0123456789abcdef";
    for (int i = 0; i < 32; ++i) {
        out[2 * i] = digits[key[i] >> 4];
        out[2 * i + 1] = digits[key[i] & 15];
    }
}

namespace {

uint32_t write_all(HANDLE file, const uint8_t* data, size_t len) {
    while (len > 0) {
        DWORD part = len > 0x40000000 ? 0x40000000 : DWORD(len);
        DWORD wrote = 0;
        if (!WriteFile(file, data, part, &wrote, nullptr)) return GetLastError();
        data += wrote;
        len -= wrote;
    }
    return 0;
}

uint32_t publish(const std::filesystem::path& path, const uint8_t* data, size_t len) {
    std::error_code ec;
    const auto dir = path.parent_path();
    std::filesystem::create_directories(dir, ec);
    if (ec) return uint32_t(ec.value());

    static std::atomic<uint64_t> next{0};
    const auto tmp = dir / (L".tmp-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(next++));
    HANDLE file = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return GetLastError();
    uint32_t err = write_all(file, data, len);
    CloseHandle(file);
    if (err == 0 && !MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) err = GetLastError();
    if (err != 0) DeleteFileW(tmp.c_str());
    return err;
}

}  // namespace

extern "C" uint32_t vicious_pipeline_publish(const uint16_t* path, size_t path_len, const uint8_t* data,
                                             size_t len) {
    try {
        return publish(std::filesystem::path(std::wstring(reinterpret_cast<const wchar_t*>(path), path_len)), data,
                       len);
    } catch (...) {
        return ERROR_OUTOFMEMORY;
    }
}

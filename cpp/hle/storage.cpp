// Persistent local storage: a host folder of the title's own (under the data
// directory, never the cache) with the quota its manifest declares, seen by
// the title as a drive (files.cpp).
#include "hle/storage.h"

#include <windows.h>

#include <algorithm>
#include <string>
#include <vector>

#include "hle/common.h"
#include "hle/files.h"
#include "hle/registry.h"
#include "hle/runtime.h"
#include "hle/xasync.h"
#include "hle/xgameruntime.h"

namespace vicious::hle {

uint64_t disk_free(const std::wstring& dir) {
    ULARGE_INTEGER free{};
    if (GetDiskFreeSpaceExW(dir.c_str(), &free, nullptr, nullptr)) return free.QuadPart;
    return UINT64_MAX;
}

uint64_t folder_bytes(const std::wstring& dir) {
    WIN32_FIND_DATAW data;
    const HANDLE find = FindFirstFileW((dir + L"\\*").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE) return 0;
    uint64_t total = 0;
    do {
        const std::wstring_view name(data.cFileName);
        if (name == L"." || name == L"..") continue;
        const bool link = data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT;
        if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !link) total += folder_bytes(dir + L"\\" + std::wstring(name));
        else if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
            total += uint64_t(data.nFileSizeHigh) << 32 | data.nFileSizeLow;
    } while (FindNextFileW(find, &data));
    FindClose(find);
    return total;
}

namespace {

constexpr Guid kProvider{0xf4faf4d4, 0x2d04, 0x4fce, {0xb3, 0xe0, 0x47, 0x4a, 0x71, 0x3a, 0x3e, 0x84}};
constexpr Guid kIid{0xd29411df, 0x0794, 0x4553, {0x8b, 0x27, 0x95, 0xfc, 0x02, 0xd0, 0xf7, 0x5d}};
// As the title (2026) asks for it; it calls 0x20 (path) and 0x28 (space)
// with the same arguments.
constexpr Guid kIid2026{0x41a4e10c, 0x5a7e, 0x41d9, {0x8c, 0x37, 0x37, 0xbd, 0xe6, 0x2a, 0x07, 0xd6}};

constexpr HRESULT kFail = int32_t(0x80004005u);

// The path titles get: the root of a virtual drive over the folder. On the
// console storage is a drive of its own, and titles rely on it (one keeps
// only what precedes the path's last ":\" and mounts that as a drive, so a
// host folder would make it write to the root of the host's drive). None
// (the path calls fail) before the title is set.
std::optional<std::string> folder() {
    const Title t = title();
    if (t.storage.empty()) return std::nullopt;
    const auto letter = files::mount(t.storage);
    if (!letter) return std::nullopt;
    return utf8(std::wstring(1, *letter)) + ":\\";
}

HRESULT WINAPI path_size(const Object*, size_t* out) {
    const auto path = folder();
    if (!path) return kNotSupported;
    return put(out, path->size() + 1);
}

// A buffer too small for the path fails with E_FAIL, the documented Xbox
// result (a PC gets ERROR_INSUFFICIENT_BUFFER).
HRESULT WINAPI path(const Object*, size_t size, char* buffer, size_t* used) {
    const auto p = folder();
    if (!p) return kNotSupported;
    if (size <= p->size()) return kFail;
    return put_string(*p, size, buffer, used);
}

struct SpaceInfo {
    uint64_t available_free;  // writable now
    uint64_t total_free;      // left in the quota
    uint64_t used;
    uint64_t total;  // the quota
};

SpaceInfo space() {
    const Title t = title();
    const uint64_t used = folder_bytes(t.storage);
    const uint64_t free = t.storage_bytes > used ? t.storage_bytes - used : 0;
    // Writable now: the quota's rest, as far as the host disk allows.
    return {std::min(free, disk_free(t.storage)), free, used, t.storage_bytes};
}

HRESULT WINAPI space_info(const Object*, SpaceInfo* out) { return put(out, space()); }

// Tells our prompts apart from other calls on the same block.
const uint8_t kPrompt = 0;

// There is nobody to ask: granted when the quota has room, else declined.
HRESULT WINAPI prompt_for_space(const Object*, uint64_t bytes, void* block) {
    return xasync::finished(block, &kPrompt, bytes <= space().total_free ? kOk : xasync::kAbort);
}

HRESULT WINAPI prompt_result(const Object*, void* block) { return xasync::get_result(block, &kPrompt, 0, nullptr, nullptr); }

const void* const kMethods[] = {
    reinterpret_cast<const void*>(&missing_at<0>),
    reinterpret_cast<const void*>(&add_ref),
    reinterpret_cast<const void*>(&add_ref),
    reinterpret_cast<const void*>(&path_size),         // 0x18
    reinterpret_cast<const void*>(&path),              // 0x20
    reinterpret_cast<const void*>(&space_info),        // 0x28
    reinterpret_cast<const void*>(&prompt_for_space),  // 0x30
    reinterpret_cast<const void*>(&prompt_result),     // 0x38
};
const Object kObject{kMethods, "persistent local storage"};

}  // namespace

std::vector<vicious_hle_interface> storage_interfaces() {
    return {{kProvider, kIid, &kObject}, {kProvider, kIid2026, &kObject}};
}

}  // namespace vicious::hle

// Persistent local storage's sizes, which saves share (storage.cpp).
#pragma once

#include <cstdint>
#include <string>

namespace vicious::hle {

// What the host disk under `dir` has free (unlimited if unknown).
uint64_t disk_free(const std::wstring& dir);
// The bytes of the files under `dir`, links not followed.
uint64_t folder_bytes(const std::wstring& dir);

}  // namespace vicious::hle

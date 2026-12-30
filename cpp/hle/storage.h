// Persistent local storage's sizes, which saves share (storage.cpp).
#pragma once

#include <cstdint>
#include <string>

namespace vicious::hle {

// What the host disk under `dir` has free (unlimited if unknown).
uint64_t disk_free(const std::wstring& dir);
// The bytes of the files under `dir`, links not followed.
uint64_t folder_bytes(const std::wstring& dir);

// Waits until every save the title handed in is on disk (xgamesave.cpp), `ms`
// at most; false when some are not. Before the process ends.
bool saves_written(uint32_t ms);
// How often the title has asked for what is in a save.
uint64_t saves_read();

}  // namespace vicious::hle

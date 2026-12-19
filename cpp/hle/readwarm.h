// The Windows file cache warmed with what the last run read
// (VICIOUS_READ_WARM): cpp\hle\readwarm.cpp.
#pragma once

#include <windows.h>

#include <cstdint>
#include <string>

namespace vicious::hle::readwarm {

// No file of the list (its reads are not noted).
constexpr uint32_t kNone = UINT32_MAX;

// The cache folder is known: loads the last run's list, starts warming from
// it, and from now on writes this run's list there.
void start(const std::wstring& dir);

// The list's number for the file behind `handle` (opened for reading), or
// kNone.
uint32_t file_of(HANDLE handle);

// A read of `len` bytes at `offset` from file `file` is starting.
void read(uint32_t file, uint64_t offset, uint64_t len);

}  // namespace vicious::hle::readwarm

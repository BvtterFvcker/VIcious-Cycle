// What the loader's C++ files share of crash.cpp: naming code addresses,
// walking a stack, the crash log and stderr.
#pragma once

#include <windows.h>

#include <cstdint>
#include <string>
#include <string_view>

namespace vicious::loader {

// Frames listed per report.
constexpr size_t kMaxFrames = 40;

// `module+rva`, or the bare address.
std::string locate(uintptr_t address);
// Return addresses of a thread's frames from `context` (its stack being
// [low, high)) into `frames` (room for kMaxFrames); how many. Allocates
// nothing: another thread may be suspended holding the heap.
size_t unwind_into(const CONTEXT& context, uintptr_t low, uintptr_t high, uint64_t* frames);
// The frames of the calling thread's stack from `context`, the first left
// out, each named, joined by spaces.
std::string return_addresses(const CONTEXT& context);
// To stderr as it is (no newline added).
void eprint(std::string_view text);
// To stderr and to the crash log.
void eprint_kept(std::string_view text);
// Every other thread's stack, line by line to `out`.
void dump_stacks(void (*out)(std::string_view));
// The memory dump beside the crash log at `crash_log` made ready; written for
// the crash `info`, the line that says how it went (none: not wanted).
void crash_dump_ready(const std::wstring& crash_log);
const char* crash_dump(const EXCEPTION_POINTERS* info);
// Keeps part of the calling thread's stack for a crash report
// (VICIOUS_CRASH_STACK).
void keep_crash_stack();

}  // namespace vicious::loader

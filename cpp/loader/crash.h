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
// Printed to stderr and appended to the crash log, with the title's last
// debug output.
void log_crash(std::string_view text);
// To stderr as it is (no newline added).
void eprint(std::string_view text);

}  // namespace vicious::loader

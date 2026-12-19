// The console's ray-tracing structure builder at its API boundary: the
// title's calls into it, hooked at the title's imports (the front end places
// them), and the title's structure arena its two memory functions go through.
// The builder's prebuild, build, rehydrate and copy are not called while the
// host has ray tracing: the prebuild is answered with the host device's
// sizes, so every size the title holds for a structure and its scratch is the
// host's, and the other three with host structures alone (the ray tracing,
// bridge/gpurt.h). Without host ray tracing the prebuild is the
// builder's own. The imports and the two memory detours are placed together
// or not at all; without them nothing builds the title's structures.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "bridge/gpurt.h"

namespace vicious::gpu::rt::bvh {

inline constexpr std::string_view TARGET = "vicious_gpu::bvh";

// Whether the calls are hooked: only then are host structures built.
bool hooked();
// The bytes of an index buffer in the console's packed format (DXGI format
// 53 in a geometry description) at `ib`, as the builder's triangle loaders
// read it: a 12-byte header whose first dword's low 17 bits count 16-byte
// block records after it, then a dword per triangle (the second header dword
// counts them), then 16-bit indices, which a block record places at up to
// 2 x 0x1FFFF bytes and a triangle's dword up to 254 bytes further. The end
// is taken from the block records (at most 4096 read); 0 if the header
// cannot be read. A piece's address is read from its system copy.
uint64_t packed_indices(uint64_t ib);

// In place of the builder's prebuild (`info`: result, scratch and update
// scratch sizes, 24 bytes), build, rehydrate (an HRESULT; the host build
// does not read the source and answers S_OK) and copy.
void prebuild(size_t builder, const uint8_t* inputs, const uint8_t* stream, uint8_t* info);
void build(size_t list, uint32_t count, const uint8_t* descs);
int32_t rehydrate(size_t list, uint32_t count, const uint8_t* descs, const uint64_t* cpu);
void copy(size_t list, uint64_t dest, uint64_t source, uint32_t mode);

// The hooks are in place; `console_prebuild` is what the prebuild's import
// was bound to, called when the host has no ray tracing.
void now_hooked(size_t console_prebuild);

// The addresses of the title's global that holds its structure arena (an
// allocator object or null) and of its two failure counts (0: not known for
// this build).
void arena_at(size_t global, size_t failures);
// The size of the range the title's arena handed out at `at` (on its 256
// bytes), 0 for an address it did not hand out or without an arena. By the
// allocator's own size entry, which takes a lock of the title's: call it with
// no lock of the layer held.
uint64_t handed_out(uint64_t at);
// Whether `at` lies in the arena's block (the allocator's owns entry); false
// without an arena. A title lock, as handed_out.
bool in_arena(uint64_t at);

#ifdef VICIOUS_DIAGNOSTICS
// The title's count of failed allocations of structure memory since its
// start (the larger of its two counts); none where not known for this build.
std::optional<uint64_t> alloc_failures();
// A compute program that reads title memory by address, or traces a host
// structure, is bound for a dispatch: counted by program for the report.
void walker_bound(std::string_view hash);
// The frame line.
void report(double frames);
// In the timing run: the card's time of each program that walks structures.
void timing_line(const vicious_gpu_command_time* times, size_t n, double frames);
#endif

}  // namespace vicious::gpu::rt::bvh

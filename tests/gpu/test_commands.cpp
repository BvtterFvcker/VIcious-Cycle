// The command modules' checks (cpp\gpu\commands\: barriers, query,
// indirect, poolheap): what their callers read in place or by number.
// The host list and a deferred write as they cross, a texture barrier as
// the C exports keep it, the atomics read with no call, and the numbers the
// two sides name waits, executions, written values, query types, alias
// modes and the report's counters by. Header only: no commands library is
// linked (its modules call the host lists).
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "bridge/gpulist.h"
#include "gpu/commands/barriers.h"
#include "gpu/commands/commands.h"
#include "gpu/commands/poolheap.h"

using namespace vicious::gpu::commands;

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAILED: %s\n", what);
        failures++;
    }
}

}  // namespace

// The structs the callers fill or read: a host list is five pointers
// (`vicious_gpu_host_list`), a written value a kind and a qword; a
// texture barrier as the barriers export lays it out (sync, access and
// layout pairs, the texture, the range, the flags); the guard's counters
// plain qwords.
void test_commands_layouts() {
    check(sizeof(vicious_gpu_host_list) == 5 * sizeof(void*), "layouts: host list");
    check(offsetof(vicious_gpu_host_list, queries) == 3 * sizeof(void*), "layouts: host list's queries");
    check(offsetof(vicious_gpu_host_list, marks) == 4 * sizeof(void*), "layouts: host list's marks");
    check(sizeof(vicious_gpu_written) == 16 && offsetof(vicious_gpu_written, value) == 8, "layouts: written value");
    check(sizeof(Texture) == 64, "layouts: texture barrier");
    check(offsetof(D3D12_TEXTURE_BARRIER, LayoutAfter) == 20, "layouts: texture barrier's layouts");
    check(offsetof(D3D12_TEXTURE_BARRIER, pResource) == 24, "layouts: texture barrier's texture");
    check(offsetof(D3D12_TEXTURE_BARRIER, Subresources) == 32, "layouts: texture barrier's range");
    check(offsetof(D3D12_TEXTURE_BARRIER, Flags) == 56, "layouts: texture barrier's flags");
    check(sizeof(Global) == 16, "layouts: global barrier");
    check(sizeof(std::atomic<uint64_t>) == 8 && std::atomic<uint64_t>::is_always_lock_free,
          "layouts: the guard's counters");
}

// The numbers both sides use.
void test_commands_numbers() {
    check(uint32_t(Wait::ClampAfter) == 0 && uint32_t(Wait::CopyBefore) == 1 && uint32_t(Wait::CopyBetween) == 2 &&
              uint32_t(Wait::CopyAfter) == 3 && uint32_t(Wait::Dump) == 4,
          "numbers: waits");
#ifdef VICIOUS_DIAGNOSTICS
    // Declared in diagnostics builds only (barriers.h).
    check(uint32_t(Execution::BoundOrdered) == 0 && uint32_t(Execution::BoundOpen) == 1 &&
              uint32_t(Execution::Elsewhere) == 2 && uint32_t(Execution::Clamped) == 3,
          "numbers: executions");
#endif
    check(uint32_t(WrittenKind::Value) == 0 && uint32_t(WrittenKind::GpuTimestamp) == 1 &&
              uint32_t(WrittenKind::SystemTimestamp) == 2 && uint32_t(WrittenKind::Mapped) == 3 &&
              uint32_t(WrittenKind::Answer) == 4 && uint32_t(WrittenKind::Own) == 5 && uint32_t(WrittenKind::Add) == 6,
          "numbers: written values");
    const Written w = written(WrittenKind::Answer, 0x1234);
    const auto* c = reinterpret_cast<const vicious_gpu_written*>(&w);
    check(c->kind == 4 && c->value == 0x1234, "numbers: a written value as it crosses");
    check(OCCLUSION == 0 && BINARY_OCCLUSION == 1 && TIMESTAMP == 2 && PIPELINE_STATISTICS == 3,
          "numbers: query types");
    check(int32_t(AliasMode::Auto) == 0 && int32_t(AliasMode::Verify) == 4 && int32_t(AliasMode::Textures) == 5,
          "numbers: alias modes");
    check(ACCESS_SHADER_RESOURCE == 0x80 && ACCESS_COPY_DEST == 0x400 && ACCESS_COPY_SOURCE == 0x800,
          "numbers: accesses");
    check(LAYOUT_COMMON == 0 && LAYOUT_UNORDERED_ACCESS == 3, "numbers: layouts");
    check(WHOLE == Sub{UINT32_MAX, 0, 0, 0, 0, 0}, "numbers: the whole texture");
#ifdef VICIOUS_DIAGNOSTICS
    check(barrier_stats::SITE_TITLE == 15 && barrier_stats::SITE_DUMP == 19 && barrier_stats::SITE_SYNC == 20 &&
              barrier_stats::SITE_CLAMP_AFTER == 24,
          "numbers: barrier sites");
    check(barrier_stats::TWINS_IN == 31 && barrier_stats::TWINS_OUT == 32 && barrier_stats::TWINS_NOT == 33 &&
              barrier_stats::COUNTERS == 34,
          "numbers: twin counters");
#endif
}

// A texture barrier made by `texture_barrier` holds what it was given, in
// the places the barriers export reads.
void test_commands_barrier() {
    const uint32_t sync[2] = {SYNC_ALL_SHADING, SYNC_COPY};
    const uint32_t access[2] = {ACCESS_UNORDERED_ACCESS, ACCESS_COPY_SOURCE};
    const uint32_t layout[2] = {LAYOUT_UNORDERED_ACCESS, LAYOUT_COPY_SOURCE};
    const Sub sub = {2, 1, 0, 1, 0, 1};
    const Texture t = texture_barrier(sync, access, layout, nullptr, sub, 1);
    std::array<uint32_t, 16> words{};
    static_assert(sizeof words == sizeof t);
    std::memcpy(words.data(), &t, sizeof t);
    check(words[0] == SYNC_ALL_SHADING && words[1] == SYNC_COPY, "barrier: syncs");
    check(words[2] == ACCESS_UNORDERED_ACCESS && words[3] == ACCESS_COPY_SOURCE, "barrier: accesses");
    check(words[4] == LAYOUT_UNORDERED_ACCESS && words[5] == LAYOUT_COPY_SOURCE, "barrier: layouts");
    check(words[6] == 0 && words[7] == 0, "barrier: no texture");
    check(words[8] == 2 && words[9] == 1 && words[11] == 1 && words[13] == 1, "barrier: range");
    check(words[14] == 1, "barrier: discard");
    check(FULL.SyncBefore == D3D12_BARRIER_SYNC_ALL && FULL.SyncAfter == D3D12_BARRIER_SYNC_ALL &&
              FULL.AccessBefore == D3D12_BARRIER_ACCESS_COMMON && FULL.AccessAfter == D3D12_BARRIER_ACCESS_COMMON,
          "barrier: everything before and after");
}

int test_commands_failures() { return failures; }

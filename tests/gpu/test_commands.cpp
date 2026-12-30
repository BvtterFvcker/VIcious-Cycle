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
#include <algorithm>
#include <cstring>
#include <random>
#include <vector>

#include "bridge/gpulist.h"
#include "gpu/commands/barriers.h"
#include "gpu/commands/commands.h"
#include "gpu/commands/poolheap.h"
#include "gpu/commands/poolpack.h"
#include "gpu/commands/poolused.h"
#include "gpu/list/list.h"

using namespace vicious::gpu::commands;

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAILED: %s\n", what);
        failures++;
    }
}

// A list's wait for a value: the 32-bit form looks at the bits of its mask and
// at nothing over 32 bits, the 64-bit form at the whole value.
using vicious::gpu::list::ValueWait;
constexpr uint32_t EQUAL = 3, OTHER = 6, AT_LEAST = 7;
static_assert(ValueWait{0x1000, EQUAL, 5, false}.holds_for(5) && !ValueWait{0x1000, EQUAL, 5, false}.holds_for(0xA5));
static_assert(ValueWait{0x1000, EQUAL, 5, false, 0xF}.holds_for(0xA5) && !ValueWait{0x1000, EQUAL, 5, false, 0xF}.holds_for(0xA4));
static_assert(!ValueWait{0x1000, AT_LEAST, 0x10, false, 0xF}.holds_for(0xFF));
static_assert(ValueWait{0x1000, OTHER, 0, false, 0x80000000u}.holds_for(0x80000001u));
static_assert(ValueWait{0x1000, EQUAL, 5, false}.holds_for(0x1'0000'0005ull) && !ValueWait{0x1000, EQUAL, 5, true}.holds_for(0x1'0000'0005ull));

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

// The alias pool's places: no pair overlaps by more than it may, each place on
// its item's alignment, the same places every time, and less room than the
// items take side by side.
void test_commands_pool_pack() {
    std::mt19937 random(7);
    constexpr size_t N = 90;
    std::vector<PoolItem> items(N);
    uint64_t side_by_side = 0;
    for (size_t i = 0; i < N; i++) {
        items[i] = {uint32_t(1 + random() % (i % 3 == 0 ? 400 : 20)), i % 17 == 0 ? 64u : 1u, random() % 1000};
        side_by_side += items[i].pages;
    }
    std::vector<uint32_t> allowed(N * N, 0);
    for (size_t i = 0; i < N; i++)
        for (size_t j = 0; j < i; j++)
            if (random() % 2 != 0)
                allowed[i * N + j] = allowed[j * N + i] = random() % (std::min(items[i].pages, items[j].pages) + 1);
    const std::vector<uint32_t> places = pool_pack(items, allowed);
    check(places == pool_pack(items, allowed), "pool places: the same twice");
    uint64_t top = 0;
    bool aligned = true, within = true;
    for (size_t i = 0; i < N; i++) {
        const int64_t from = places[i], to = from + items[i].pages;
        top = std::max(top, uint64_t(to));
        aligned = aligned && from % items[i].alignment == 0;
        for (size_t j = 0; j < i; j++) {
            const int64_t over = std::min(to, int64_t(places[j]) + items[j].pages) - std::max(from, int64_t(places[j]));
            within = within && over <= int64_t(allowed[i * N + j]);
        }
    }
    check(aligned, "pool places: alignment");
    check(within, "pool places: overlaps");
    check(top < side_by_side, "pool places: room shared");
    check(pool_pack({}, {}).empty(), "pool places: none");

    // Items placed one by one later on: within the room given, on their
    // alignment, over each other by no more than they may.
    std::vector<PoolSpot> there;
    const uint32_t room = uint32_t(top) / 2;
    size_t left_out = 0;
    aligned = within = true;
    for (uint32_t i = 0; i < N; i++) {
        const std::span<const uint32_t> with(&allowed[size_t(i) * N], N);
        const auto at = pool_fit(there, items[i].pages, items[i].alignment, with, room);
        if (!at) {
            left_out++;
            continue;
        }
        const int64_t from = *at, to = from + items[i].pages;
        aligned = aligned && from % items[i].alignment == 0 && to <= room;
        for (const PoolSpot& s : there)
            within = within && std::min(to, int64_t(s.to)) - std::max(from, int64_t(s.from)) <= int64_t(with[s.item]);
        there.push_back({*at, uint32_t(to), i});
    }
    check(aligned && within, "pool places: later ones");
    check(left_out != 0 && left_out != N, "pool places: later ones past the room");
}

// The list of the pool's members used: read as written, a member forgotten
// after its runs without a use, lines that are none left out.
void test_commands_pool_used() {
    const PoolKey a{0, {640, 368, 1, 1, 10, 5}}, b{65536, {640, 368, 1, 1, 10, 5}};
    PoolUsed list;
    check(!list.text(), "pool list: nothing to write");
    list.note(a);
    list.note(b);
    std::string text = list.text().value_or("");
    list.note(b);
    check(!list.text(), "pool list: a use seen again");
    for (uint32_t run = 1; run <= PoolUsed::KEPT_RUNS + 1; run++) {
        PoolUsed next = PoolUsed::read(text);
        check(next.has(a), "pool list: a member used each run");
        check(next.has(b) == (run <= PoolUsed::KEPT_RUNS), "pool list: a member used once");
        next.note(a);
        text = next.text().value_or("");
    }
    const PoolUsed odd = PoolUsed::read("x\n1 2 3\n0 640 368 1 1 10 5 0 9\n65536 640 368 1 1 10 5 0\r\n");
    check(odd.size() == 1 && odd.has(b), "pool list: lines that are none");
    check(PoolUsed::first({15728640, {262144, 1, 1, 1, 0, 4}}), "pool list: one the program brings");
    check(!PoolUsed::first(a), "pool list: one it does not bring");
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

// A discarded texture woken only to be read keeps what the title wrote this frame.
void test_commands_woken() {
    const uint32_t u = LAYOUT_UNDEFINED;
    check(woken_keeps(u, LAYOUT_SHADER_RESOURCE, 1, 8, 7), "woken: written this frame, read");
    check(woken_keeps(u, LAYOUT_SHADER_RESOURCE, 1, 8, 8), "woken: written the frame before, read");
    check(!woken_keeps(u, LAYOUT_SHADER_RESOURCE, 1, 8, 9), "woken: written long ago");
    check(!woken_keeps(u, LAYOUT_SHADER_RESOURCE, 1, 0, 0), "woken: never written");
    check(!woken_keeps(u, LAYOUT_UNORDERED_ACCESS, 1, 8, 7), "woken: to be written");
    check(!woken_keeps(u, LAYOUT_RENDER_TARGET, 1, 8, 7), "woken: to be drawn to");
    check(!woken_keeps(u, LAYOUT_COMMON, 1, 8, 7), "woken: common");
    check(!woken_keeps(u, LAYOUT_SHADER_RESOURCE, 0, 8, 7), "woken: no discard asked");
    check(!woken_keeps(LAYOUT_UNORDERED_ACCESS, LAYOUT_SHADER_RESOURCE, 1, 8, 7), "woken: never slept");
}

int test_commands_failures() { return failures; }

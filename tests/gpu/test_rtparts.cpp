// The host ray tracing's parts of the bottom levels alive (cpp\gpu\rt\
// rtparts.h): the table and offsets stay one entry per bottom level, the
// holds keep only what is there. And the host lists' work: what is left out
// of it stays left out on the list, whichever thread ends that.
#include <cstdint>
#include <cstdio>
#include <memory>
#include <thread>
#include <vector>

#include "gpu/host/host.h"
#include "gpu/rt/rtparts.h"

using namespace vicious::gpu::rt;

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAILED: %s\n", what);
        failures++;
    }
}

}  // namespace

void test_rtparts_aligned_and_filtered() {
    const uint8_t buffers[4] = {1, 2, 3, 4};
    const uint8_t leases[1] = {10};
    const uint8_t spans[1] = {20};
    const uint8_t ranges[2] = {30, 40};
    using Item = PartItem<uint8_t, uint8_t, uint8_t, uint8_t>;
    const Item items[4] = {
        Item{true, 0x01, 0x101, 99, &buffers[0], &leases[0], &spans[0], &ranges[0]},
        Item{false, 0x10, 0x110, 1, &buffers[1], nullptr, nullptr, nullptr},
        Item{false, 0x20, 0x220, 2, &buffers[2], &leases[0], nullptr, &ranges[0]},
        Item{false, 0x30, 0x330, 3, &buffers[3], nullptr, &spans[0], &ranges[1]},
    };
    const auto p = parts_of(std::span<const Item>(items), 3);
    check(p.table == std::vector<uint64_t>{0x10, 0x110, 0x20, 0x220, 0x30, 0x330}, "the table skips the top level");
    check(p.offsets == std::vector<uint32_t>{1, 2, 3}, "one offset per bottom level");
    check(p.buffers == std::vector<uint8_t>{2, 3, 4}, "one buffer per bottom level");
    check(p.leases == std::vector<uint8_t>{10}, "only the leases there");
    check(p.spans == std::vector<uint8_t>{20}, "only the spans there");
    check(p.ranges == std::vector<uint8_t>{30, 40}, "only the ranges there");
}

// A list of nothing but a method table; the dispatch goes through the marks.
void test_listwork_across_threads() {
    using namespace vicious::gpu::host;
    using Method = void (*)(void*, uint32_t, uint32_t, uint32_t);
    constexpr size_t DISPATCH = 14;
    static void* table[256];
    for (void*& m : table) m = reinterpret_cast<void*>(Method([](void*, uint32_t, uint32_t, uint32_t) {}));
    struct {
        void** methods = table;
    } list;
    const size_t slot = listwork_watch(&list, &list);
    check(slot != SIZE_MAX, "the list is watched");
    if (slot == SIZE_MAX) return;
    const auto dispatch = [&] { reinterpret_cast<Method>(list.methods[DISPATCH])(&list, 1, 1, 1); };
    listwork_clear(slot);
    auto quiet = std::make_unique<QuietWork>(slot);
    dispatch();
    std::thread([&] { quiet.reset(); }).join();
    check(!listwork_did(slot), "what is left out is not the list's work");
    dispatch();
    check(listwork_did(slot), "work after it counts, on the thread that began it");
    listwork_clear(slot);
    std::thread([&] {
        quiet = std::make_unique<QuietWork>(slot);
        dispatch();
    }).join();
    quiet.reset();
    check(!listwork_did(slot), "nor when another thread began it");
    dispatch();
    check(listwork_did(slot), "work after it counts, on the thread that ended it");
    {
        const QuietWork outer(slot);
        const QuietWork inner(slot);
        dispatch();
    }
    check(listwork_did(slot), "work of before stays");
    listwork_forget(slot);
}

int test_rtparts_failures() { return failures; }

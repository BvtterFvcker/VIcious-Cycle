// Mirror's watchman on his own (cpp\gpu\mirror\watch.cpp): what he tells of ponds whose leafs are mammoth. All others he
// shouts at are stubbed; just big tribe is true.
#include <cstdint>
#include <cstdio>
#include <optional>
#include <utility>
#include <vector>

#include <windows.h>

#include "gpu/mirror/shared.h"

// Whom watchman shouts at.
extern "C" {
void vicious_gpu_bufobj_layer_writes(size_t, size_t) {}
void vicious_gpu_finals_remapped(size_t, size_t) {}
void vicious_gpu_finals_written(size_t, size_t, int32_t) {}
uint64_t vicious_gpu_split_vq_begin(void) { return 0; }
void vicious_gpu_split_vq_end(uint32_t, uint64_t, uint64_t, uint64_t) {}
int32_t vicious_gpu_stall_doing(uint32_t, uint64_t, uint64_t*) { return 0; }
void vicious_gpu_stall_took(uint32_t) {}
void vicious_gpu_stall_undo(const uint64_t*) {}
void vicious_gpu_texevents_ours(size_t, size_t) {}
void vicious_gpu_titleviews_aliases(size_t, void (*)(void*, size_t), void*) {}
void vicious_gpu_titleviews_gone(size_t, size_t) {}
}

namespace vicious::gpu::mirror {
uint64_t vm_clock() { return 0; }
void vm_count_since(Vm, uint64_t) {}
void vm_spared() {}
void heapfeed_layer_wrote(size_t, size_t) {}
void nativeplace_remapped(size_t, size_t) {}
}  // Namespace vicious::gpu::mirror

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAILED: %s\n", what);
        failures++;
    }
}

// Pond of mammoth leafs: what differs is told, once more sun behind it, and nothing beside it; with kernel's marks and
// without them.
void test_mammoth_pond() {
    using namespace vicious::gpu::mirror;
    constexpr size_t MIB = 1 << 20, LEN = 6 * MIB;
    for (const DWORD watched : {DWORD(MEM_WRITE_WATCH), DWORD(0)}) {
        void* const room = VirtualAlloc(nullptr, LEN + 2 * MIB, MEM_RESERVE | MEM_COMMIT | watched, PAGE_READWRITE);
        if (!room) return check(false, "memory for the pool test");
        const size_t at = (size_t(room) + 2 * MIB - 1) / (2 * MIB) * (2 * MIB);
        auto* const bytes = reinterpret_cast<volatile uint8_t*>(at);
        watch_pond(at, LEN);
        uint64_t before = 0;
        auto told = [&](size_t from, size_t to) {
            std::vector<std::pair<size_t, uint64_t>> written;
            const auto now = watch_writes(at + from, at + to, written, true);
            size_t n = 0;
            for (const auto& [page, when] : written) n += when > before;
            before = now.value_or(0);
            return now ? n : size_t(-1);
        };
        check(told(0, LEN) == LEN / WATCH_PAGE, "a pool of large pages: at first everything counts as written");
        // (Leaf that differed is owed one more telling, at next scratch in its mammoth: three scratches and all is paid.)
        for (int k = 0; k < 3; ++k) {
            for (size_t m = 0; m < LEN; m += 2 * MIB) bytes[m] = 1;
            told(0, LEN);
        }
        check(told(0, LEN) == 0, "a pool of large pages: nothing written, nothing told");
        bytes[3 * MIB + 5] = 7;
        check(told(0, LEN) == 1, "a pool of large pages: one byte is one page of 64 KB");
        bytes[3 * MIB + 5] = 7;
        check(told(0, LEN) == 1, "a pool of large pages: told once more after it");
        bytes[3 * MIB + 5] = 7;
        check(told(0, LEN) == 0, "a pool of large pages: the same bytes again are nothing new");
        // Scratched and scratched back behind telling: twin may have grabbed what lay there betwixt.
        bytes[5 * MIB] = 9;
        check(told(0, LEN) == 1, "a pool of large pages: a change is told");
        bytes[5 * MIB] = 10;
        bytes[5 * MIB] = 9;
        check(told(0, LEN) == 1, "a pool of large pages: a change taken back is told too");
        // Neighbour asked alone: other's scratch in same mammoth leaf is still told when it is asked.
        bytes[2 * MIB + 9] = 3;
        check(told(2 * MIB + WATCH_PAGE, 2 * MIB + 2 * WATCH_PAGE) == 0, "a pool of large pages: a neighbour's write is not mine");
        check(told(2 * MIB, 2 * MIB + WATCH_PAGE) == 1, "a pool of large pages: a write waits until its page is asked for");
        watch_pond_gone(at);
        VirtualFree(room, 0, MEM_RELEASE);
    }
}

}  // Namespace

int main() {
    test_mammoth_pond();
    if (failures == 0) std::printf("watch: all right\n");
    return failures != 0;
}

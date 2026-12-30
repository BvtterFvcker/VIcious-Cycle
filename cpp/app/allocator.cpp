// The allocator behind the program's new and delete: mimalloc
// (third_party\mimalloc).
//
// Until `vicious_allocator_start` (called once the title's image is placed,
// so mimalloc's first reservation of address space comes after it; in a
// Prepare, which places none, at its start), new takes the C runtime's heap.
// From then on new takes mimalloc's: its per-thread heaps hand out and take
// back small blocks without the process heap's lock. Delete gives a block back
// to the heap it came from: mimalloc's when the block lies in its memory, else
// the C runtime's, so blocks made before the start are freed as they were made.
// The title's own memory never comes here (its allocations go through the
// HLE's own calls).
#include <windows.h>

#include <atomic>
#include <cstdlib>
#include <malloc.h>
#include <new>

#include <mimalloc.h>

#include "core/commit.h"
#include "core/pc.h"

namespace {

std::atomic<bool> g_mimalloc{false};

bool mimalloc_now() { return g_mimalloc.load(std::memory_order_relaxed); }

// The C runtime's new: malloc, the new handler while it fails, else bad_alloc
// (or null for the nothrow forms).
void* crt_new(size_t n, bool nothrow) {
    if (n == 0) n = 1;
    for (;;) {
        if (void* p = std::malloc(n)) return p;
        std::new_handler h = std::get_new_handler();
        if (!h) {
            if (nothrow) return nullptr;
            throw std::bad_alloc();
        }
        h();
    }
}

void* crt_new_aligned(size_t n, size_t align, bool nothrow) {
    if (n == 0) n = 1;
    for (;;) {
        if (void* p = _aligned_malloc(n, align)) return p;
        std::new_handler h = std::get_new_handler();
        if (!h) {
            if (nothrow) return nullptr;
            throw std::bad_alloc();
        }
        h();
    }
}

void* mi_new_block(size_t n, bool nothrow) {
    for (;;) {
        if (void* p = mi_malloc(n)) return p;
        std::new_handler h = std::get_new_handler();
        if (!h) {
            if (nothrow) return nullptr;
            throw std::bad_alloc();
        }
        h();
    }
}

void* mi_new_block_aligned(size_t n, size_t align, bool nothrow) {
    for (;;) {
        if (void* p = mi_malloc_aligned(n, align)) return p;
        std::new_handler h = std::get_new_handler();
        if (!h) {
            if (nothrow) return nullptr;
            throw std::bad_alloc();
        }
        h();
    }
}

void* take(size_t n, bool nothrow) { return mimalloc_now() ? mi_new_block(n, nothrow) : crt_new(n, nothrow); }

void* take_aligned(size_t n, std::align_val_t a, bool nothrow) {
    return mimalloc_now() ? mi_new_block_aligned(n, size_t(a), nothrow) : crt_new_aligned(n, size_t(a), nothrow);
}

void give(void* p) noexcept {
    if (!p) return;
    if (mimalloc_now() && mi_is_in_heap_region(p)) mi_free(p);
    else std::free(p);
}

void give_aligned(void* p) noexcept {
    if (!p) return;
    if (mimalloc_now() && mi_is_in_heap_region(p)) mi_free(p);
    else _aligned_free(p);
}

}  // namespace

// New takes mimalloc's heaps from now on.
extern "C" void vicious_allocator_start() {
    // How long freed memory stays with the process before Windows gets it back:
    // 3 s, with little memory 10 ms (mimalloc's own). A burst of streaming frees
    // and asks for hundreds of megabytes within a moment:
    // given back at once, each page was fetched and zeroed anew, with every
    // thread of the process held up as the pages went. It takes 1 to 1.5 GB of
    // memory in play, so a PC with under 20 GB keeps mimalloc's own time.
    MEMORYSTATUSEX pc{};
    pc.dwLength = sizeof pc;
    mi_option_set(mi_option_purge_delay, vicious::core::memory_status(&pc) && pc.ullTotalPhys < (20ull << 30) ? 10 : 3000);
    g_mimalloc.store(true, std::memory_order_relaxed);
    // (Big chief has no field left: no resting time for put-down meat, out with it now.)
    vicious::core::on_handing_back([] { mi_collect(true); }, nullptr);
}

// Whether an address lies in mimalloc's memory (a look in its table, no lock).
extern "C" int32_t vicious_allocator_holds(uintptr_t address) {
    return mimalloc_now() && mi_is_in_heap_region(reinterpret_cast<const void*>(address)) ? 1 : 0;
}

void* operator new(size_t n) { return take(n, false); }
void* operator new[](size_t n) { return take(n, false); }
void* operator new(size_t n, const std::nothrow_t&) noexcept { return take(n, true); }
void* operator new[](size_t n, const std::nothrow_t&) noexcept { return take(n, true); }
void* operator new(size_t n, std::align_val_t a) { return take_aligned(n, a, false); }
void* operator new[](size_t n, std::align_val_t a) { return take_aligned(n, a, false); }
void* operator new(size_t n, std::align_val_t a, const std::nothrow_t&) noexcept { return take_aligned(n, a, true); }
void* operator new[](size_t n, std::align_val_t a, const std::nothrow_t&) noexcept { return take_aligned(n, a, true); }

void operator delete(void* p) noexcept { give(p); }
void operator delete[](void* p) noexcept { give(p); }
void operator delete(void* p, size_t) noexcept { give(p); }
void operator delete[](void* p, size_t) noexcept { give(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { give(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { give(p); }
void operator delete(void* p, std::align_val_t) noexcept { give_aligned(p); }
void operator delete[](void* p, std::align_val_t) noexcept { give_aligned(p); }
void operator delete(void* p, size_t, std::align_val_t) noexcept { give_aligned(p); }
void operator delete[](void* p, size_t, std::align_val_t) noexcept { give_aligned(p); }
void operator delete(void* p, std::align_val_t, const std::nothrow_t&) noexcept { give_aligned(p); }
void operator delete[](void* p, std::align_val_t, const std::nothrow_t&) noexcept { give_aligned(p); }

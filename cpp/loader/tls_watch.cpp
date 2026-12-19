// A write watch on three words of the title's thread-local block (called
// only by the diagnostics build; cpp\bridge\loader.h). A title job frees a
// pointer it reads from one of them and has found a small value there that
// is no pointer, although the title's own code only stores allocation
// results in them. The watch names the code that writes such a value. It is
// a diagnostic, to be deleted once that writer is named.
//
// The words are the pointers of three per-thread lists, at +0x188, +0x198
// and +0x1A8 of the block. A thread watches its own block with debug
// registers DR0 to DR2 (break on write, 8 bytes, local enable), which it
// sets itself before title code runs on it: the title's main thread before
// the title's images attach, and every thread that starts once one is
// attached, from our TLS callback. Threads running before the first attach
// are not watched. A write to this thread's block by another thread does
// not fire (the registers are per thread), nor does one the kernel makes in
// a system call (the registers are armed for user mode only).
//
// Arming is checked twice: the registers are read back, then each word is
// written with the value it holds, which must fire the watch once per word.
//
// A data breakpoint traps once the writing instruction is done, as a
// single-step exception whose DR6 names the register that fired. The
// handler, first in the vectored list, counts each hit; a value that is not
// zero and is below 0x10000 is no pointer, and the first 16 such writes are
// logged at once (the process may die soon after) with the instruction
// pointer and the stack's return addresses.
//
// Windows sets a thread's own debug registers through NtSetContextThread on
// the current thread. Wine's ntdll has wineserver write them through ptrace,
// which fails when the process is already traced; the read-back shows it.
#include <windows.h>
#include <intrin.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <string>

#include "bridge/loader.h"
#include "loader/crash.h"
#include "loader/log.h"

namespace {

using vicious::loader::Level;
using vicious::loader::log;

// The watched words' offsets in the title's thread-local block.
constexpr uintptr_t kWords[3] = {0x188, 0x198, 0x1a8};
// A word below this (and not zero) holds no pointer.
constexpr uint64_t kSmall = 0x10000;
// Small-value writes logged in the process.
constexpr uint32_t kLoggedSmall = 16;

// DR7 for DR0 to DR2: local enables L0, L1, L2, and for each R/W = 01 (data
// write) and LEN = 10 (8 bytes), at bits 16, 20 and 24.
constexpr uint64_t kDr7Ours = 0b01'0101 | (uint64_t(0x999) << 16);
// Every DR7 bit of DR0 to DR2 (enables, conditions and lengths).
constexpr uint64_t kDr7Mask = 0b11'1111 | (uint64_t(0xfff) << 16);
// DR6's BS bit: a single step (trap flag), which is not ours.
constexpr uint64_t kDr6Step = uint64_t(1) << 14;
// CONTEXT_DEBUG_REGISTERS without the architecture bit.
constexpr DWORD kContextDebug = 0x10;

// A thread's state, in a dynamic TLS slot of its own: the low three bits
// say how far arming got, bit 3 that a small value was written, and the
// hits on each word are counted in 20 bits from kCountShift. Not in a
// thread_local: our TLS callback puts the static block back as it was
// after a thread's notices, which would undo what arming wrote.
constexpr uintptr_t kState = 0b111;
constexpr uintptr_t kNone = 0;
constexpr uintptr_t kTesting = 1;  // armed; the test writes are running
constexpr uintptr_t kArmed = 2;
constexpr uintptr_t kNotSet = 3;      // the registers did not read back as set
constexpr uintptr_t kNotFiring = 4;   // read back as set, the test writes did not all fire
constexpr uintptr_t kSmallSeen = 1 << 3;
constexpr unsigned kCountShift[3] = {4, 24, 44};
constexpr uintptr_t kCountMax = 0xf'ffff;

// The dynamic TLS slot holding each thread's state; set when the handler
// is installed (TLS_OUT_OF_INDEXES before).
std::atomic<DWORD> slot{TLS_OUT_OF_INDEXES};

std::atomic<uint32_t> threads_armed{0}, threads_not_set{0}, threads_not_firing{0};
std::atomic<uint64_t> hits{0}, small_hits{0};
std::atomic<uint32_t> logged{0};

// This thread's state. Leaves the thread's last error as it was: the
// handler runs between any two of the title's instructions.
uintptr_t state(DWORD s) {
    const DWORD error = GetLastError();
    const uintptr_t v = reinterpret_cast<uintptr_t>(TlsGetValue(s));
    SetLastError(error);
    return v;
}

void set_state(DWORD s, uintptr_t v) {
    const DWORD error = GetLastError();
    TlsSetValue(s, reinterpret_cast<void*>(v));
    SetLastError(error);
}

uintptr_t count(uintptr_t st, int word) { return (st >> kCountShift[word]) & kCountMax; }

uintptr_t bump(uintptr_t st, int word) {
    return count(st, word) == kCountMax ? st : st + (uintptr_t(1) << kCountShift[word]);
}

// The title's thread-local block on this thread; 0 when it has none.
uintptr_t title_block() {
    const uint32_t index = vicious_loader_title_tls_index();
    if (index == 0xFFFFFFFFu) return 0;
    // The thread's TLS array pointer (TEB+0x58).
    const uintptr_t array = __readgsqword(0x58);
    if (!array) return 0;
    // The array has a slot for every TLS index of the process.
    return *reinterpret_cast<const uintptr_t*>(array + uintptr_t(index) * 8);
}

// The calling thread's debug registers; false when they cannot be read.
bool debug_registers(CONTEXT& c) {
    std::memset(&c, 0, sizeof c);
    c.ContextFlags = CONTEXT_DEBUG_REGISTERS;
    return GetThreadContext(GetCurrentThread(), &c) != 0;
}

void log_small(uintptr_t word, uint64_t value, const CONTEXT* context) {
    char head[160];
    std::snprintf(head, sizeof head, "TLS write watch: thread %lu wrote %#llx to its title block +%#llx; ",
                  GetCurrentThreadId(), static_cast<unsigned long long>(value), static_cast<unsigned long long>(word));
    log(Level::Warn, "tls_watch",
        std::string(head) +
            "the writing instruction is the one before " + vicious::loader::locate(uintptr_t(context->Rip)) +
            " (a data breakpoint traps after the write); return addresses: " + vicious::loader::return_addresses(*context));
}

LONG CALLBACK on_exception(EXCEPTION_POINTERS* info) {
    const EXCEPTION_RECORD& record = *info->ExceptionRecord;
    CONTEXT& context = *info->ContextRecord;
    if (record.ExceptionCode != EXCEPTION_SINGLE_STEP) return EXCEPTION_CONTINUE_SEARCH;
    const DWORD s = slot.load(std::memory_order_relaxed);
    if (s == TLS_OUT_OF_INDEXES) return EXCEPTION_CONTINUE_SEARCH;
    uintptr_t st = state(s);
    if ((st & kState) == kNone || (st & kState) == kNotSet) return EXCEPTION_CONTINUE_SEARCH;
    const uintptr_t block = title_block();
    if (!block) return EXCEPTION_CONTINUE_SEARCH;
    if ((context.ContextFlags & kContextDebug) == 0) {
        // The exception's context lacks the debug registers: they are read
        // and put in it, so that continuing clears DR6 and keeps the rest.
        CONTEXT r;
        if (!debug_registers(r)) return EXCEPTION_CONTINUE_SEARCH;
        context.Dr0 = r.Dr0;
        context.Dr1 = r.Dr1;
        context.Dr2 = r.Dr2;
        context.Dr3 = r.Dr3;
        context.Dr6 = r.Dr6;
        context.Dr7 = r.Dr7;
        context.ContextFlags |= CONTEXT_DEBUG_REGISTERS;
    }
    const DWORD64 registers[3] = {context.Dr0, context.Dr1, context.Dr2};
    uint64_t ours = 0;
    for (int i = 0; i < 3; ++i) {
        if ((context.Dr6 & (uint64_t(1) << i)) == 0 || registers[i] != block + kWords[i]) continue;
        ours |= uint64_t(1) << i;
        st = bump(st, i);
        if ((st & kState) == kTesting) continue;
        hits.fetch_add(1, std::memory_order_relaxed);
        const uint64_t value = *reinterpret_cast<volatile const uint64_t*>(block + kWords[i]);
        if (value != 0 && value < kSmall) {
            st |= kSmallSeen;
            small_hits.fetch_add(1, std::memory_order_relaxed);
            if (logged.fetch_add(1, std::memory_order_relaxed) < kLoggedSmall) log_small(kWords[i], value, &context);
        }
    }
    if (ours == 0) return EXCEPTION_CONTINUE_SEARCH;
    set_state(s, st);
    context.Dr6 &= ~ours;
    // A single step of someone else's as well: theirs to handle.
    if (context.Dr6 & kDr6Step) return EXCEPTION_CONTINUE_SEARCH;
    return EXCEPTION_CONTINUE_EXECUTION;
}

}  // namespace

extern "C" void vicious_loader_tls_watch_install(void) {
    const DWORD s = TlsAlloc();
    if (s == TLS_OUT_OF_INDEXES) {
        log(Level::Debug, "tls_watch", "TLS write watch: no TLS slot free, nothing is watched");
        return;
    }
    DWORD none = TLS_OUT_OF_INDEXES;
    // The handler only acts on single-step exceptions of registers it set.
    if (slot.compare_exchange_strong(none, s)) AddVectoredExceptionHandler(1, on_exception);
}

extern "C" void vicious_loader_tls_watch_arm(void) {
    const DWORD s = slot.load(std::memory_order_relaxed);
    if (s == TLS_OUT_OF_INDEXES) return;
    const uintptr_t block = title_block();
    if (!block) return;
    const DWORD64 targets[3] = {block + kWords[0], block + kWords[1], block + kWords[2]};
    bool set = block % 8 == 0;
    if (set) {
        CONTEXT c;
        set = debug_registers(c);
        if (set) {
            c.ContextFlags = CONTEXT_DEBUG_REGISTERS;
            c.Dr0 = targets[0];
            c.Dr1 = targets[1];
            c.Dr2 = targets[2];
            c.Dr6 = 0;
            c.Dr7 = (c.Dr7 & ~kDr7Mask) | kDr7Ours;
            // Sets only the debug registers of the calling thread.
            set = SetThreadContext(GetCurrentThread(), &c) != 0;
        }
    }
    if (set) {
        CONTEXT back;
        set = debug_registers(back) && back.Dr0 == targets[0] && back.Dr1 == targets[1] && back.Dr2 == targets[2] &&
              (back.Dr7 & kDr7Mask) == kDr7Ours;
    }
    const DWORD thread = GetCurrentThreadId();
    if (!set) {
        set_state(s, kNotSet);
        if (threads_not_set.fetch_add(1, std::memory_order_relaxed) == 0)
            log(Level::Debug, "tls_watch",
                "TLS write watch: the debug registers did not read back as set, this thread is not watched thread=" +
                    std::to_string(thread));
        return;
    }
    set_state(s, kTesting);
    for (DWORD64 target : targets) {
        // The word is in this thread's own block, which no other thread
        // writes, and gets back the value it holds.
        auto* word = reinterpret_cast<volatile uint64_t*>(target);
        *word = *word;
    }
    const uintptr_t tested = state(s);
    if (count(tested, 0) == 1 && count(tested, 1) == 1 && count(tested, 2) == 1) {
        set_state(s, kArmed);
        if (threads_armed.fetch_add(1, std::memory_order_relaxed) == 0)
            log(Level::Debug, "tls_watch",
                "TLS write watch: armed (the first thread) thread=" + std::to_string(thread) +
                    " block=" + std::to_string(block));
    } else {
        set_state(s, kNotFiring);
        if (threads_not_firing.fetch_add(1, std::memory_order_relaxed) == 0)
            log(Level::Debug, "tls_watch",
                "TLS write watch: the debug registers read back as set, but the test writes did not all fire thread=" +
                    std::to_string(thread));
    }
}

extern "C" void vicious_loader_tls_watch_counts(vicious_loader_tls_watch_counts_t* out) {
    out->threads_armed = threads_armed.load(std::memory_order_relaxed);
    out->threads_not_set = threads_not_set.load(std::memory_order_relaxed);
    out->threads_not_firing = threads_not_firing.load(std::memory_order_relaxed);
    out->hits = hits.load(std::memory_order_relaxed);
    out->small_hits = small_hits.load(std::memory_order_relaxed);
}

extern "C" size_t vicious_loader_tls_watch_at_assertion(uintptr_t block, char* out, size_t room) {
    std::string line;
    const DWORD s = slot.load(std::memory_order_relaxed);
    if (s == TLS_OUT_OF_INDEXES) {
        line = "  TLS write watch: not installed";
    } else {
        const uintptr_t st = state(s);
        const char* armed;
        switch (st & kState) {
            case kNone: armed = "this thread was never armed"; break;
            case kTesting: armed = "this thread was armed, its test writes running"; break;
            case kArmed: armed = "this thread was armed"; break;
            case kNotSet: armed = "this thread's debug registers did not read back as set"; break;
            default: armed = "this thread's debug registers read back as set but its test writes did not fire"; break;
        }
        std::string counts;
        for (int i = 0; i < 3; ++i) {
            char part[48];
            std::snprintf(part, sizeof part, "%s+%#llx %llu", i ? ", " : "", static_cast<unsigned long long>(kWords[i]),
                          static_cast<unsigned long long>(count(st, i)));
            counts += part;
        }
        const bool seen = (st & kSmallSeen) != 0;
        line = std::string("  TLS write watch: ") + armed + "; hits on this thread: " + counts +
               "; small-value write recorded on this thread: " + (seen ? "yes" : "no");
        bool small_now = false;
        for (uintptr_t word : kWords) {
            // The words are in `block`, this thread's live block.
            const uint64_t value = *reinterpret_cast<volatile const uint64_t*>(block + word);
            small_now = small_now || (value != 0 && value < kSmall);
        }
        if (small_now && !seen)
            line +=
                "; a word holds a small value no watched write on this thread left: it was written by another thread, "
                "by the kernel during a system call (a hardware breakpoint set this way does not fire on a kernel-mode "
                "write), or before this thread was armed";
        vicious_loader_tls_watch_counts_t c;
        vicious_loader_tls_watch_counts(&c);
        line += "; in the process: " + std::to_string(c.threads_armed) + " threads armed, " +
                std::to_string(c.threads_not_set) + " not set, " + std::to_string(c.threads_not_firing) +
                " not firing, " + std::to_string(c.hits) + " hits, " + std::to_string(c.small_hits) + " small";
    }
    const size_t n = line.size() < room ? line.size() : room;
    std::memcpy(out, line.data(), n);
    return n;
}

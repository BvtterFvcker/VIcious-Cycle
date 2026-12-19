// Reads of title memory in place, without a call into the system, where we
// know the pages are readable before touching them.
//
// A refresh reads title memory through the kernel (copy_mapped,
// ReadProcessMemory of our own process) so that a page that is not there
// (the runtime remapping it, a streamed texture's missing mips) makes the
// read fail instead of faulting. That is a system call per range: 19,592 a
// frame in the refresh phase of one run, 75.9 ms with their bytes, and under
// Wine each one also takes the lock over the process's memory map.
//
// Here the bytes are copied by one rep movsb (readinplace.asm), only where
// the source is known readable from our own notes, decided before the copy
// (watch_read_only_why): every 64 KiB block of the range is view memory we
// made read-only ourselves and the runtime has not remapped since, and the
// copy runs while the runtime cannot remap it (watch_reading_now). Only into
// memory of ours (read_to). Anything else (write-watched heaps, whose
// protection is the title's; blocks open for writing; memory that is no
// title memory, such as the thread stack beside title memory that one run
// read through its guard page) goes through the kernel, as before.
//
// Two kinds of memory are read in place with the guards not asked:
// - a range that lies whole in one of the title's heaps committed at their
//   reservation, the write-combined heap and the coherent heaps
//   (regions_in_committed_heap), with nothing asked at all: the title makes
//   each with one call that reserves and commits it readable and writable,
//   the runtime answers the call with plain committed memory and maps no
//   view into it (XMemVirtualAlloc), the title has no call that changes a
//   protection, and it frees them only as it ends. Buffer objects' and taken
//   buffers' bytes are read from them at every close of a lock;
// - a range that views the runtime mapped show whole (the title views'
//   table), asked while the mapping holds still, for every reader
//   (safecopy_read says why such a view is readable).
//
// A vectored handler stays as a backstop: an access violation or in-page
// error at the routine's one copy instruction sends the thread to the
// failure return, and the kernel then reads the range. The reads above
// expect none; one reader relies on it (safecopy_copy_known of memory that
// may be gone). Guard pages and stack overflows are not taken.
#include "gpu/mirror/shared.h"

extern "C" {
// Copies len bytes from src to dst; 0 if done, 1 if a page faulted (part
// of dst may be written).
uint32_t vicious_read_in_place(uint8_t* dst, const uint8_t* src, size_t len);
// The copy instruction, and where a fault in it goes on.
extern const uint8_t vicious_read_in_place_at[];
extern const uint8_t vicious_read_in_place_fault[];
// As vicious_read_in_place, for len of 32 or more, with AVX2; its loads and
// stores' range, and where a fault in it goes on.
uint32_t vicious_read_small(uint8_t* dst, const uint8_t* src, size_t len);
extern const uint8_t vicious_read_small_at[];
extern const uint8_t vicious_read_small_end[];
extern const uint8_t vicious_read_small_fault[];
}

namespace vicious::gpu::mirror {

namespace {

constexpr const char* TARGET = "vicious_gpu::safecopy";

LONG CALLBACK on_fault(EXCEPTION_POINTERS* info) {
    DWORD code = info->ExceptionRecord->ExceptionCode;
    if (code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_IN_PAGE_ERROR) return EXCEPTION_CONTINUE_SEARCH;
    CONTEXT* context = info->ContextRecord;
    // (VICIOUS_SMALL_COPY: a fault in the AVX2 copy.)
    if (context->Rip >= DWORD64(vicious_read_small_at) && context->Rip < DWORD64(vicious_read_small_end)) {
        context->Rip = DWORD64(vicious_read_small_fault);
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    if (context->Rip != DWORD64(vicious_read_in_place_at)) return EXCEPTION_CONTINUE_SEARCH;
    // Not expected (the source is known readable, the destination is ours):
    // the kernel reads the range, as it would have.
    context->Rip = DWORD64(vicious_read_in_place_fault);
    return EXCEPTION_CONTINUE_EXECUTION;
}

void install() {
    // The handler reads the exception and moves only a thread that faulted
    // on our copy instruction to that routine's failure return.
    static std::once_flag once;
    std::call_once(once, [] { AddVectoredExceptionHandler(1, on_fault); });
}

// Since the last frame-rate line, reads of title memory that went through
// the kernel, by why, as (reads, bytes): 0 into title memory (a title buffer
// copy), 1 unused, 2 the runtime was changing the range's mapping, 3 the
// guards' lock was held, 4 view memory the guards know but do not hold
// read-only now, 5 memory the guards do not keep.
std::atomic<uint64_t> not_in_place_[6][2];

// Outside a step.
constexpr uint8_t NOT_STEP = 0xff;
// In a copy or fill step: HOW_NONE until its first read says how it went;
// NOT_STEP outside one.
thread_local uint8_t step_ = NOT_STEP;

#ifdef VICIOUS_DIAGNOSTICS
constexpr size_t STEP_FROMS = 6;
// The producers of copy and fill steps (the host's StepFrom, same order).
constexpr const char* STEP_FROM_NAMES[STEP_FROMS] = {
    "title buffer-region copies",
    "title whole-buffer copies",
    "fills for table constant views",
    "fills for root constant views not on 256 bytes",
    "fills of upload blocks",
    "fills of texture copy footprints",
};
// Copy and fill steps since the last line, by producer and how their first
// read went, as (steps, bytes).
std::atomic<uint64_t> steps_[STEP_FROMS][HOW_N][2];
#endif

// VICIOUS_SMALL_COPY (on unless `0`, where the processor has AVX2): reads
// of 32 bytes to 4 KiB copied 32 bytes at a time with AVX2, not by
// `rep movsb`, whose start-up costs more than such a copy; longer ones stay
// with `rep movsb`.
constexpr size_t SMALL_LEAST = 32, SMALL_MOST = 4096;
bool small_on() {
    static const bool on = [] {
#ifndef PF_AVX2_INSTRUCTIONS_AVAILABLE
        constexpr DWORD PF_AVX2_INSTRUCTIONS_AVAILABLE = 40;
#endif
        const bool avx2 = IsProcessorFeaturePresent(PF_AVX2_INSTRUCTIONS_AVAILABLE) != 0;
        const bool v = avx2 && env("VICIOUS_SMALL_COPY") != "0";
        logf(Level::Info, TARGET,
             "title memory read in place: 32 bytes to 4 KiB copied with AVX2 (VICIOUS_SMALL_COPY) on={} avx2={}", v,
             avx2);
        return v;
    }();
    return on;
}

// The copy: AVX2 for a small one (VICIOUS_SMALL_COPY), else `rep movsb`.
uint32_t read_in_place(uint8_t* dst, const uint8_t* src, size_t len) {
    if (len >= SMALL_LEAST && len <= SMALL_MOST && small_on()) return vicious_read_small(dst, src, len);
    return vicious_read_in_place(dst, src, len);
}

uint32_t copy_counted(uint8_t* dst, const uint8_t* src, size_t len) {
    uint64_t started = vm_clock();
    uint32_t r = read_in_place(dst, src, len);
    vm_count_since(Vm::ReadInPlace, started);
    return r;
}

}  // namespace

void safecopy_not_in_place(size_t why, size_t len) {
    if (why >= 6) return;
    not_in_place_[why][0].fetch_add(1, std::memory_order_relaxed);
    not_in_place_[why][1].fetch_add(len, std::memory_order_relaxed);
}

void safecopy_step_begin() { step_ = HOW_NONE; }
void safecopy_step_end() { step_ = NOT_STEP; }
uint8_t safecopy_step_how() { return step_; }

void safecopy_step_read(uint8_t how) {
    if (step_ == HOW_NONE) step_ = how;
}

bool safecopy_copy_known(const uint8_t* src, uint8_t* dst, size_t len) {
    install();
    // dst is the caller's mapped writable memory of len bytes; a fault
    // reading the source goes to the failure return.
    return read_in_place(dst, src, len) == 0;
}

// VICIOUS_READ_UNKEPT (on unless `0`; VICIOUS_SPEED_EXTRAS=0 holds it off):
// memory the guards do not keep (write-watched heaps, windows) is read in
// place too, about 5,500 small reads a frame that each went through the
// kernel. A page that is not there faults to the failure return, as any read
// here, and the kernel answers for it; after FAULTS_MOST such faults the
// kernel reads them all again, as a fault costs far more than its call.
bool read_unkept_on() {
    static const bool on = [] {
        const bool v = env("VICIOUS_READ_UNKEPT") != "0" && env("VICIOUS_SPEED_EXTRAS") != "0";
        logf(Level::Info, TARGET,
             "title memory read in place: memory the guards do not keep too (VICIOUS_READ_UNKEPT=0 or "
             "VICIOUS_SPEED_EXTRAS=0 turns it off) on={}",
             v);
        return v;
    }();
    return on;
}
constexpr uint32_t FAULTS_MOST = 256;
std::atomic<uint32_t> UNKEPT_FAULTS{0};

bool safecopy_read(const uint8_t* src, uint8_t* dst, size_t len) {
    install();
    // A heap the title committed at its reservation: no view of the
    // runtime's, so nothing there is remapped or guarded and neither is
    // asked.
    if (regions_in_committed_heap(size_t(src), len)) {
        bool done = copy_counted(dst, src, len) == 0;
        safecopy_step_read(done ? HOW_HEAPS : HOW_FAULTED);
        return done;
    }
    // While the runtime cannot change what the range shows; if it is
    // changing it now, the kernel reads it (and waits for it there).
    auto held = watch_reading_now(size_t(src), len);
    if (!held) {
        safecopy_not_in_place(2, len);
        safecopy_step_read(HOW_CHANGING);
        return false;
    }
    // A source that views the runtime mapped show whole, asked while the
    // mapping holds still: a step's or any other reader's.
    uint8_t taken;
    if (vicious_gpu_titleviews_shown(size_t(src), len)) {
        taken = HOW_VIEWS;
    } else {
        // Known readable, asked while the mapping holds still.
        uint8_t why = watch_read_only_why(size_t(src), len);
        if (why == 3 && len != 0 && read_unkept_on() &&
            UNKEPT_FAULTS.load(std::memory_order_relaxed) < FAULTS_MOST) {
            if (copy_counted(dst, src, len) == 0) {
                safecopy_step_read(HOW_HEAPS);
                return true;
            }
            UNKEPT_FAULTS.fetch_add(1, std::memory_order_relaxed);
        }
        if (why != 0) {
            safecopy_not_in_place(2 + size_t(why), len);
            safecopy_step_read(HOW_NOT_SHOWN);
            return false;
        }
        taken = HOW_GUARDS;
    }
    // The source's pages are committed and read-only by our hand, or shown
    // by views the runtime mapped committed, and stay committed while
    // `held` is held.
    bool done = copy_counted(dst, src, len) == 0;
    safecopy_step_read(done ? taken : HOW_FAULTED);
    return done;
}

void safecopy_count_step(size_t from, uint8_t how, size_t len) {
#ifdef VICIOUS_DIAGNOSTICS
    if (from >= STEP_FROMS) return;
    auto& row = steps_[from][std::min<size_t>(how, HOW_N - 1)];
    row[0].fetch_add(1, std::memory_order_relaxed);
    row[1].fetch_add(len, std::memory_order_relaxed);
#else
    (void)from;
    (void)how;
    (void)len;
#endif
}

void safecopy_steps_line(double frames) {
#ifdef VICIOUS_DIAGNOSTICS
    for (size_t from = 0; from < STEP_FROMS; from++) {
        double r[HOW_N][2];
        double steps = 0, mb = 0;
        for (size_t h = 0; h < HOW_N; h++) {
            r[h][0] = double(steps_[from][h][0].exchange(0, std::memory_order_relaxed)) / frames;
            r[h][1] = double(steps_[from][h][1].exchange(0, std::memory_order_relaxed)) / 1e6 / frames;
            steps += r[h][0];
            mb += r[h][1];
        }
        if (steps == 0.0) continue;
        double kernel = r[HOW_TITLE_DST][0] + r[HOW_NOT_SHOWN][0] + r[HOW_CHANGING][0] + r[HOW_FAULTED][0];
        auto f = [&](uint8_t h) { return std::format("{:.0f} ({:.2f} MB)", r[h][0], r[h][1]); };
        logf(Level::Debug, TARGET,
             "  copy and fill steps per frame, {}: {:.0f} steps, {:.2f} MB; in place by the runtime's views {}, by the "
             "guards' rule {}, in a heap committed at its reservation {}; on the card {}; through the kernel {:.0f}: the "
             "destination title memory {}, views not showing every byte {}, the runtime changing the mapping {}, the "
             "copy in place faulted {}; no read {}",
             STEP_FROM_NAMES[from], steps, mb, f(HOW_VIEWS), f(HOW_GUARDS), f(HOW_HEAPS), f(HOW_CARD), kernel,
             f(HOW_TITLE_DST), f(HOW_NOT_SHOWN), f(HOW_CHANGING), f(HOW_FAULTED), f(HOW_NONE));
    }
#else
    (void)frames;
#endif
}

}  // namespace vicious::gpu::mirror

using namespace vicious::gpu::mirror;

extern "C" {

void vicious_gpu_safecopy_not_in_place_take(uint64_t* out) {
    for (size_t i = 0; i < 6; i++)
        for (size_t j = 0; j < 2; j++) out[i * 2 + j] = not_in_place_[i][j].exchange(0, std::memory_order_relaxed);
}

void vicious_gpu_safecopy_steps_line(double frames) { safecopy_steps_line(frames); }

}  // extern "C"

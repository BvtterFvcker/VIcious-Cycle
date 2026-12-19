// Fills of table constant views done at the list's close, on the thread that
// records it, instead of by the submitting thread at submission. A fill the
// close does not take stays a step of the submission.
//
// A table's constant view reads its bytes from the list's scratch memory,
// filled from title memory (draw's table constants). A fill whose source
// lies in the transient pool, the one reservation labelled GPU execute-read
// (regions' in_execute_read), is done when the title closes the list
// (HostList::close, at the title's Close or at a cut): the GPU never writes
// that memory, so no title copy, shader or flight changes it and no step of
// a submission orders against it; its pages are reused only once the GPU
// passed the submission that released them; the title's upload functions
// write a range before they bind it; and what the title hands its callers to
// write is written by the recording context before it closes the list (the
// premise; the check below counts it).

#include <atomic>
#include <chrono>
#include <cstring>
#include <format>
#include <tuple>
#include <vector>

#include "bridge/gpumirror.h"
#include "bridge/gputitlelist.h"
#include "gpu/common.h"
#include "gpu/draw/drawlist.h"
#include "gpu/mirror/shared.h"

namespace vicious::gpu::fillclose {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::fillclose";

#ifdef VICIOUS_DIAGNOSTICS
// Since the last report: fills done at a close and their bytes, their
// microseconds summed over threads, the closes that did any; fills left to
// the submission with the source outside the transient pool, and the bytes of
// those left; fills held for a close that the submission did (no close
// came); the check's fills compared, different and their bytes that differ.
std::atomic<uint64_t> COUNTS[11] = {};
constexpr size_t DONE = 0, DONE_BYTES = 1, DONE_US = 2, CLOSES = 3, LEFT_ELSEWHERE = 4, LEFT = 5, LEFT_BYTES = 6,
                 UNCLOSED = 7, COMPARED = 8, DIFFERENT = 9, DIFFERENT_BYTES = 10;
void add(size_t i, uint64_t n) { COUNTS[i].fetch_add(n, std::memory_order_relaxed); }
#endif

// Its source in place where views the runtime mapped show it (safecopy's
// read), as the step at submission reads it: while this lives.
struct Step {
    Step() { mirror::safecopy_step_begin(); }
    ~Step() { mirror::safecopy_step_end(); }
    Step(const Step&) = delete;
    Step& operator=(const Step&) = delete;
};

}  // namespace

// A list's fills held for its close: (destination in its scratch memory,
// source in title memory, bytes); with the check, the bytes each copied and
// where they are kept.
struct AtClose {
    std::vector<std::tuple<size_t, size_t, size_t>> fills;
#ifdef VICIOUS_DIAGNOSTICS
    std::vector<uint8_t> kept;
    // (source, bytes, offset in `kept`).
    std::vector<std::tuple<size_t, size_t, size_t>> copied;
#endif

    // Whether a fill of `len` bytes from `src` (made by `from`) is held for
    // the close, then held; else it stays a step of the submission.
    bool hold(size_t dst, size_t src, size_t len, draw::StepFrom from) {
        if (from != draw::StepFrom::FillTable) return false;
        if (vicious_gpu_regions_in_execute_read(src, len) == 0) {
#ifdef VICIOUS_DIAGNOSTICS
            add(LEFT_ELSEWHERE, 1);
            add(LEFT, 1);
            add(LEFT_BYTES, len);
#endif
            return false;
        }
        fills.emplace_back(dst, src, len);
        return true;
    }

    // The held fills, done now on this thread: at the list's close, or
    // (`closed` false) by the submission for a list that came to it without
    // one.
    void run(bool closed) {
        if (fills.empty()) return;
        VICIOUS_GPU_ZONE("list: fills of table constant views at the close");
#ifdef VICIOUS_DIAGNOSTICS
        const auto started = std::chrono::steady_clock::now();
#endif
        for (const auto& [dst, src, len] : fills) {
            Step read;
#ifdef VICIOUS_DIAGNOSTICS
            // With the check, the bytes are kept for check.
            const size_t offset = kept.size();
            kept.resize(offset + len, 0);
            mirror::copy_mapped(kept.data() + offset, reinterpret_cast<const uint8_t*>(src), len, false, __FILE__,
                                __LINE__);
            // `dst` is `len` bytes of the list's scratch memory, which it
            // holds until its reset; `kept` is ours.
            std::memcpy(reinterpret_cast<uint8_t*>(dst), kept.data() + offset, len);
            copied.emplace_back(src, len, offset);
            mirror::safecopy_count_step(size_t(draw::StepFrom::FillTable), mirror::safecopy_step_how(), len);
            add(closed ? DONE_BYTES : LEFT_BYTES, len);
#else
            mirror::copy_mapped(reinterpret_cast<uint8_t*>(dst), reinterpret_cast<const uint8_t*>(src), len, false,
                                __FILE__, __LINE__);
#endif
        }
#ifdef VICIOUS_DIAGNOSTICS
        const uint64_t n = fills.size();
        if (closed) {
            add(DONE, n);
            add(CLOSES, 1);
            add(DONE_US, uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
                                      std::chrono::steady_clock::now() - started)
                                      .count()));
        } else {
            add(UNCLOSED, n);
            add(LEFT, n);
        }
#else
        (void)closed;
#endif
        fills.clear();
    }

#ifdef VICIOUS_DIAGNOSTICS
    // Diagnostics builds, at the list's submission: each fill's bytes, kept at
    // the close, against its source now, which the fill at submission would
    // copy.
    void check() {
        if (copied.empty()) return;
        static std::atomic<uint64_t> said{0};
        std::vector<uint8_t> now;
        for (const auto& [src, len, offset] : copied) {
            now.assign(len, 0);
            {
                // Read as the fill at submission reads it.
                Step read;
                mirror::copy_mapped(now.data(), reinterpret_cast<const uint8_t*>(src), len, false, __FILE__, __LINE__);
            }
            add(COMPARED, 1);
            const uint8_t* then = kept.data() + offset;
            if (std::memcmp(then, now.data(), len) != 0) {
                size_t differ = 0, first = SIZE_MAX;
                for (size_t i = 0; i < len; i++) {
                    if (then[i] != now[i]) {
                        differ++;
                        if (first == SIZE_MAX) first = i;
                    }
                }
                if (first == SIZE_MAX) first = 0;
                add(DIFFERENT, 1);
                add(DIFFERENT_BYTES, differ);
                if (said.fetch_add(1, std::memory_order_relaxed) < 16)
                    logf(Level::Warn, TARGET,
                         "fills of table constant views: one filled at its list's close differs from its source at "
                         "submission: {:#x}+{:#x}, {} bytes, the first at +{:#x} ({}) (the first 16)",
                         src, len, differ, first, mirror::regions_describe(mirror::regions_base_of(src)));
            }
        }
        kept.clear();
        copied.clear();
    }
#endif

    // At the list's reset (the vectors keep their room).
    void reuse() {
        fills.clear();
#ifdef VICIOUS_DIAGNOSTICS
        kept.clear();
        copied.clear();
#endif
    }
};

}  // namespace vicious::gpu::fillclose

using vicious::gpu::fillclose::AtClose;

extern "C" {

void* vicious_gpu_fillclose_new(void) { return new AtClose(); }
void vicious_gpu_fillclose_drop(void* at_close) { delete static_cast<AtClose*>(at_close); }
int32_t vicious_gpu_fillclose_hold(void* at_close, size_t dst, size_t src, size_t len, uint32_t from) {
    return static_cast<AtClose*>(at_close)->hold(dst, src, len, vicious::gpu::draw::StepFrom(from)) ? 1 : 0;
}
void vicious_gpu_fillclose_run(void* at_close, int32_t closed) { static_cast<AtClose*>(at_close)->run(closed != 0); }
int32_t vicious_gpu_fillclose_is_empty(const void* at_close) {
    return static_cast<const AtClose*>(at_close)->fills.empty() ? 1 : 0;
}
void vicious_gpu_fillclose_reuse(void* at_close) { static_cast<AtClose*>(at_close)->reuse(); }

void vicious_gpu_fillclose_check(void* at_close) {
#ifdef VICIOUS_DIAGNOSTICS
    static_cast<AtClose*>(at_close)->check();
#else
    (void)at_close;
#endif
}

// Diagnostics: the report's line, per frame.
void vicious_gpu_fillclose_line(double frames) {
#ifdef VICIOUS_DIAGNOSTICS
    using namespace vicious::gpu;
    using namespace vicious::gpu::fillclose;
    double c[11];
    for (size_t i = 0; i < 11; i++) c[i] = double(COUNTS[i].exchange(0, std::memory_order_relaxed));
    auto f = [&](size_t i) { return c[i] / frames; };
    if (f(DONE) + f(LEFT) == 0.0) return;
    const std::string check =
        std::format("; check: {:.0f} compared with their source at submission, {:.1f} different ({:.0f} bytes)",
                    f(COMPARED), f(DIFFERENT), f(DIFFERENT_BYTES));
    logf(Level::Debug, TARGET,
         "  fills of table constant views per frame: {:.0f} done at their list's close ({:.2f} MB, {:.2f} ms summed "
         "over the recording threads, at {:.0f} closes); {:.0f} left to the submission ({:.2f} MB): {:.0f} with the "
         "source outside the transient pool, {:.0f} held for a close that did not come{}",
         f(DONE), f(DONE_BYTES) / 1e6, f(DONE_US) / 1e3, f(CLOSES), f(LEFT), f(LEFT_BYTES) / 1e6, f(LEFT_ELSEWHERE),
         f(UNCLOSED), check);
#else
    (void)frames;
#endif
}

}  // extern "C"

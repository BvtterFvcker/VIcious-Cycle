// The mesh count report (meshreport.h): its buffer, its view, the 5 s line
// and the exit line.
#include "gpu/rt/meshreport.h"

#include <windows.h>

#include <array>
#include <atomic>
#include <chrono>
#include <format>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "gpu/commands/stall.h"
#include "gpu/common.h"
#include "gpu/host/host.h"
#include "gpu/queue/queue.h"
#include "shader/emit/meshexact.h"
#include "shader/emit/shader.h"

namespace vicious::gpu::rt::meshreport {

namespace {

namespace emit = vicious::shader::emit;
namespace exact = vicious::shader::emit::meshexact;
namespace cell = vicious::shader::emit::mesh_report_cell;
using resource::Com;
using Clock = std::chrono::steady_clock;

// The buffer's dwords.
constexpr size_t DWORDS = size_t(emit::MESH_REPORT_BUCKETS) * emit::MESH_REPORT_DWORDS;
// Cells summed over the buckets.
constexpr size_t CELLS = cell::USED;

struct Made {
    Com<ID3D12Resource> buffer;
    // A persistent mapping.
    const uint32_t* data = nullptr;
};

// (never destroyed: the process's end lets nothing go)
host::Once<std::optional<Made>>& MADE = *new host::Once<std::optional<Made>>();

// The switch's mode.
exact::MeshExact mode() { return exact::mesh_exact_setting().first; }

const Made* made() {
    const std::optional<Made>& m = MADE.get_or_init([]() -> std::optional<Made> {
        const uint64_t bytes = uint64_t(DWORDS) * 4;
        const host::Host* h = host::host();
        if (!h) return std::nullopt;
        auto got = h->shared_buffer(memory::Pool::Diagnostics, bytes);
        if (!got) return std::nullopt;
        host::name(got->first.get(), [] { return std::string("mesh count report"); });
        logf(Level::Info, TARGET,
             "mesh exact (VICIOUS_MESH_EXACT={}): mesh groups add their own counts to the report buffer; a line every "
             "5 s and at exit (not a timing run: the adds cost card time) slot={} bytes={}",
             exact::name(mode()), emit::mesh_report_slot(), bytes);
        return Made{std::move(got->first), reinterpret_cast<const uint32_t*>(got->second)};
    });
    return m ? &*m : nullptr;
}

// What the last line read: each dword of the buffer, the frames presented
// and the time; and the sums since the first read.
struct Seen {
    std::vector<uint32_t> dwords;
    uint64_t frames = 0;
    Clock::time_point at;
    std::array<uint64_t, CELLS> total{};
    uint64_t total_frames = 0;
    std::optional<std::string> summary;
};

std::mutex SEEN_LOCK;
// (never destroyed: the process's end lets nothing go)
std::optional<Seen>& SEEN = *new std::optional<Seen>();

// The report: the translation tally when it changed (always at exit), and
// with a buffer the counts since the last line and since the start.
void line(bool exit) {
    const exact::MeshExact mode = meshreport::mode();
    std::optional<std::string> summary = exact::summary();
    std::lock_guard g(SEEN_LOCK);
    const Clock::time_point now = Clock::now();
    const uint64_t frames = queue::presented();
    const bool first = !SEEN.has_value();
    if (first) SEEN = Seen{std::vector<uint32_t>(DWORDS, 0), frames, now, {}, 0, std::nullopt};
    Seen& s = *SEEN;
    if (summary && (exit || s.summary != summary)) {
        if (exit)
            logf(Level::Info, TARGET, "{} (at exit)", *summary);
        else
            logf(Level::Info, TARGET, "{}", *summary);
        s.summary = std::move(summary);
    }
    if (!exact::counts(mode)) return;
    const std::optional<Made>* got = MADE.get();
    if (!got || !*got) return;
    // The mapping of DWORDS dwords; the card adds to it while it is read: a
    // cell read before an add shows it at the next line.
    const volatile uint32_t* data = (*got)->data;
    std::array<uint64_t, CELLS> window{};
    for (size_t i = 0; i < DWORDS; i++) {
        const uint32_t d = data[i];
        const size_t k = i % emit::MESH_REPORT_DWORDS;
        if (k < CELLS) window[k] += uint64_t(uint32_t(d - s.dwords[i]));
        s.dwords[i] = d;
    }
    const uint64_t window_frames = frames > s.frames ? frames - s.frames : 0;
    const double secs = now > s.at ? std::chrono::duration<double>(now - s.at).count() : 0.0;
    s.frames = frames;
    s.at = now;
    if (first && !exit) {
        // (the first read only sets the base: what came before has no frames
        // to go with)
        return;
    }
    for (size_t k = 0; k < CELLS; k++) s.total[k] += window[k];
    s.total_frames += window_frames;
    auto say = [&](const std::array<uint64_t, CELLS>& w, uint64_t frames) {
        auto per = [&](uint64_t x) { return frames == 0 ? 0.0 : double(x) / double(frames); };
        auto pct = [](uint64_t a, uint64_t b) { return b == 0 ? 0.0 : 100.0 * double(a) / double(b); };
        auto c = [&](uint32_t k) { return w[k]; };
        std::string t = std::format(
            "frames {}, groups/frame {:.0f}, vertices used/declared per frame {:.0f}/{:.0f} ({:.1f} %), primitives "
            "used/declared per frame {:.0f}/{:.0f} ({:.1f} %), groups without a plan per frame {:.0f}",
            frames, per(c(cell::GROUPS)), per(c(cell::VERTICES)), per(c(cell::VERTICES_DECLARED)),
            pct(c(cell::VERTICES), c(cell::VERTICES_DECLARED)), per(c(cell::PRIMITIVES)),
            per(c(cell::PRIMITIVES_DECLARED)), pct(c(cell::PRIMITIVES), c(cell::PRIMITIVES_DECLARED)),
            per(c(cell::FALLBACK_GROUPS)));
        if (mode == exact::MeshExact::Verify) {
            t += std::format(
                "; must be zero: cut_primitives {}, cut_vertices {}, cut_indices {}, over_max {}, unequal {}",
                c(cell::CUT_PRIMITIVES), c(cell::CUT_VERTICES), c(cell::CUT_INDICES), c(cell::OVER_MAX),
                c(cell::UNEQUAL));
        }
        return t;
    };
    if (exit) {
        logf(Level::Info, TARGET, "mesh exact (VICIOUS_MESH_EXACT={}): since start (at exit): {}", exact::name(mode),
             say(s.total, s.total_frames));
    } else {
        logf(Level::Info, TARGET, "mesh exact (VICIOUS_MESH_EXACT={}): last {:.1f} s: {}; since start: {}",
             exact::name(mode), secs, say(window, window_frames), say(s.total, s.total_frames));
    }
}

void at_exit() { line(true); }

DWORD WINAPI report_thread(void*) {
    SetThreadDescription(GetCurrentThread(), L"vicious-mesh-report");
    for (;;) {
        precise_sleep(5'000'000'000ull);
        line(false);
    }
}

// Starts the 5 s line and the exit line, once; says an unknown value.
void start() {
    static std::atomic<bool> STARTED{false};
    if (STARTED.exchange(true, std::memory_order_relaxed)) return;
    const auto& [mode, unknown] = exact::mesh_exact_setting();
    if (unknown && !unknown->empty())
        logf(Level::Warn, TARGET, "VICIOUS_MESH_EXACT: not report, verify, 1 or 0; off value={}",
             host::debug_str(*unknown));
    if (mode == exact::MeshExact::Off) return;
    if (mode == exact::MeshExact::Live) {
        logf(Level::Info, TARGET,
             "mesh exact (VICIOUS_MESH_EXACT=1): mesh programs with a count plan tell the host their own counts; the "
             "others keep the declared maxima (tally every 5 s while it changes, and at exit)");
    }
    commands::stall_on_exit(at_exit);
    if (HANDLE thread = CreateThread(nullptr, 0, report_thread, nullptr, 0, nullptr)) {
        CloseHandle(thread);
    } else {
        logf(Level::Warn, TARGET, "mesh exact: the report thread was not started (lines at exit only) error={}",
             host::os_error_text(GetLastError()));
    }
}

}  // namespace

void show(descriptor::HostHeap& heap, uint32_t first_dynamic) {
    start();
    if (!exact::counts(mode())) return;
    const uint32_t slot = emit::mesh_report_slot();
    if (first_dynamic + 2 != slot) {
        logf(Level::Warn, TARGET,
             "mesh exact: report buffer not shown in a view heap whose slots lie elsewhere first_dynamic={} slot={}",
             first_dynamic, slot);
        return;
    }
    if (const Made* m = made()) heap.raw_uav_at(slot, m->buffer.get(), 0, uint64_t(DWORDS) * 4);
}

bool reserves_slot() { return exact::counts(mode()); }

}  // namespace vicious::gpu::rt::meshreport

// ---- the C names (bridge/gpurt.h) ----

extern "C" {

int32_t vicious_gpu_meshreport_reserves_slot(void) { return vicious::gpu::rt::meshreport::reserves_slot() ? 1 : 0; }

void vicious_gpu_meshreport_show(const void* heap, uint32_t first_dynamic) {
    // The view heap just made (its maker's, borrowed for the call).
    auto* h = static_cast<vicious::gpu::descriptor::HostHeap*>(const_cast<void*>(heap));
    vicious::gpu::rt::meshreport::show(*h, first_dynamic);
}

}  // extern "C"

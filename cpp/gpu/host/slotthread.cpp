// Nests turned to fresh hides by one hunter who does only that.
//
// Fresh hide lies on fire spirit, nest still points at worn one till last trail before twin is walked. Before, hunter
// that hurls sunrise's toil turned all such nests himself and stood till helpers were done, so one great herd held up
// whole hurl. Now nest watcher sleeps by fire, wakes the blink fire spirit says trail walked, turns every nest whose
// hour has come, and lets worn hides go. Hurler turns only nests that show nothing: those cannot wait.
//
// Order stays: nest turns just when all trails before twin are walked (`copied_before_any_reader`), same question as
// before, asked sooner. One watcher, so no nest is turned by two.

#include <semaphore>

#include "gpu/descriptor/descriptor.h"
#include "gpu/host/host.h"
#include "gpu/host/slotthread.h"
#include "gpu/resource/texevents.h"
#ifdef VICIOUS_DIAGNOSTICS
#include "bridge/gpudescriptor.h"
#endif
#include "core/steps.h"

namespace vicious::gpu::host {

namespace {

constexpr std::string_view WATCH = "vicious_gpu::slotthread";
constexpr auto RELAXED = std::memory_order_relaxed;

std::binary_semaphore g_wake{0};
std::atomic<bool> g_woken{false};
// Walks that turned nests, nests, worn ones let go, blinks, longest walk.
std::atomic<uint64_t> g_told[5];

uint64_t blinks(std::chrono::steady_clock::time_point from) {
    return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - from).count());
}

void told() {
    static auto said = std::chrono::steady_clock::now();
    const auto now = std::chrono::steady_clock::now();
    if (now - said < std::chrono::seconds(30)) return;
    said = now;
    uint64_t v[5];
    for (size_t i = 0; i < 5; i++) v[i] = g_told[i].exchange(0, RELAXED);
    logf(Level::Info, WATCH, "slots shown by their own thread, the last 30 s: {} passes, {} slots on their new texture, {} old "
         "ones let go, {:.1f} ms in all, the longest pass {:.2f} ms", v[0], v[1], v[2], double(v[3]) / 1000, double(v[4]) / 1000);
}

void walk() {
    const auto dawn = std::chrono::steady_clock::now();
    const std::vector<uint64_t> due = resource::texevents_due(resource::Due::Shown);
    for (const uint64_t handle : due) {
        descriptor::descriptor_mirror_now(handle);
        resource::texevents_tried(handle);
    }
#ifdef VICIOUS_DIAGNOSTICS
    if (!due.empty()) resource::texevents_flips_took(blinks(dawn));
#endif
    const size_t gone = slots_let_go();
    if (due.empty() && gone == 0) return;
    const uint64_t us = blinks(dawn);
    g_told[0].fetch_add(1, RELAXED);
    g_told[1].fetch_add(due.size(), RELAXED);
    g_told[2].fetch_add(gone, RELAXED);
    g_told[3].fetch_add(us, RELAXED);
    if (us > g_told[4].load(RELAXED)) g_told[4].store(us, RELAXED);
    told();
}

void watcher() {
    SetThreadDescription(GetCurrentThread(), L"vicious-slots");
    // (Short toil others wait behind: he goes first.)
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    for (;;) {
        g_wake.acquire();
        // (Exchange, not store: walk behind it no may look at landings before this stands.)
        (void)g_woken.exchange(false, std::memory_order_acq_rel);
        // (Trail walked while he counted: once more, nobody else comes to say so.)
        do walk();
        while (resource::texevents_slots_due(finished()));
    }
}

}  // Namespace

bool slots_apart() {
    static const bool on = [] {
        if (!core::step_on("F5")) return false;
        try {
            std::thread(watcher).detach();
            resource::texevents_watched();
            return true;
        } catch (const std::system_error&) {
            log(Level::Warn, WATCH, "no thread of their own for the slots of new textures; the submission shows them");
            return false;
        }
    }();
    return on;
}

void slots_landed(bool hurled) {
    if (!slots_apart() || !(hurled ? resource::texevents_slots_wait() : resource::texevents_slots_due(finished()))) return;
    if (!g_woken.exchange(true, std::memory_order_acq_rel)) g_wake.release();
}

// Worn hides whose last trail is walked: nest that still points at one points at nothing.
size_t slots_let_go() {
    size_t gone = 0;
    for (auto& [handle, hosted] : resource::texevents_lingered(finished())) {
        // (Nest points at just that hide which was dug.)
        ID3D12Resource* texture = hosted->made();
        if (texture && descriptor::descriptor_unmake_shown(handle, texture)) {
#ifdef VICIOUS_DIAGNOSTICS
            const std::string_view what = "a released texture of the registry";
            const std::string_view how = "by the end of a linger";
            vicious_gpu_slotfree_nulled(handle, reinterpret_cast<const uint8_t*>(what.data()), what.size(),
                                        reinterpret_cast<const uint8_t*>(how.data()), how.size());
#endif
            resource::texevents_nulled();
            gone++;
        }
    }
    return gone;
}

}  // Namespace vicious::gpu::host

// The upscaler's jitter guard (VICIOUS_JITTER_GUARD, on unless 0).
//
// On the supported build the title picks the next camera jitter step at
// title+0x28f03e8 as a counter divided by the jitter step count at +0x10c
// of the upscaler's state (`div dword [rdi+0x10c]`). With the title's own
// FidelityFX upscaler set up for a 720p output (our upscaler off), that
// count can come back 0 and the divide ends the run (0xc0000094).
//
// The call just before the divide (title+0x28f03db, made with the state's
// +0x128 in rcx, rdi unchanged up to the divide) goes through a thunk that
// sets a count of 0 to 1 first: the divide then gives step 0, the same
// jitter offset every frame. Logged once when it first does, counted at
// exit and in a crash report.
#include <algorithm>
#include <atomic>
#include <string>

#include "hle/guards/guards.h"

namespace vicious::hle::guards {

namespace {

constexpr std::string_view kTarget = "jitterguard";

constexpr size_t CALL_SITE = 0x28f03db;    // call title+0x5f3ffb0, rcx = the state + 0x128
constexpr size_t CALL_TARGET = 0x5f3ffb0;
constexpr uint64_t RCX_TO_COUNT = 0x128 - 0x10c;

constexpr uint8_t kArgument[] = {0x4C, 0x8D, 0xA7, 0x28, 0x01, 0x00, 0x00,  // lea r12, [rdi+0x128]
                                 0x4C, 0x89, 0xF9, 0x49, 0x89, 0x47, 0x10};
constexpr uint8_t kPassed[] = {0x4C, 0x89, 0xE1, 0x4C, 0x89, 0xFA};  // mov rcx, r12; mov rdx, r15
constexpr uint8_t kDivide[] = {0x8B, 0x87, 0x08, 0x01, 0x00, 0x00,   // mov eax, [rdi+0x108]
                               0x31, 0xD2,                           // xor edx, edx
                               0xF7, 0xB7, 0x0C, 0x01, 0x00, 0x00};  // div dword [rdi+0x10c]
const Check kChecks[] = {
    {0x28f03c2, kArgument, "the state's +0x128 put in r12"},
    {0x28f03d5, kPassed, "r12 passed in rcx"},
    {0x28f03e0, kDivide, "the jitter step divide"},
};

std::atomic<bool> placed{false};
std::atomic<uint64_t> fixed_n{0};
std::atomic<bool> said{false};

void before_call(Regs* regs) {
    auto* count = reinterpret_cast<volatile uint32_t*>(regs->rcx - RCX_TO_COUNT);
    if (*count != 0) return;
    *count = 1;
    fixed_n.fetch_add(1, std::memory_order_relaxed);
    if (said.exchange(true, std::memory_order_relaxed)) return;
    try {
        log(Level::Warn, kTarget,
            "jitter guard (VICIOUS_JITTER_GUARD): the upscaler's jitter step count was 0 at frame " +
                std::to_string(frames_begun()) + "; set to 1 before the divide at 0x1428f03e8 (one jitter step " +
                "from now on); logged once");
    } catch (...) {
    }
}

std::string text() { return "jitter guard: counts of 0 set to 1: " + std::to_string(fixed_n.load(std::memory_order_relaxed)); }

}  // namespace

void jitter_guard_install(uintptr_t base, size_t size, bool known_build) {
    const auto raw = env_raw("VICIOUS_JITTER_GUARD");
    if (raw && trimmed_copy(*raw) == "0") {
        log(Level::Info, kTarget, "jitter guard (VICIOUS_JITTER_GUARD=0): off; nothing placed");
        return;
    }
    if (!known_build) {
        log(Level::Warn, kTarget, "jitter guard (VICIOUS_JITTER_GUARD): not a build the hook tables know; nothing placed");
        return;
    }
    const auto bad = differences(base, size, kChecks);
    if (!bad.empty()) {
        std::string list;
        for (const auto& b : bad) list += (list.empty() ? "" : "; ") + b;
        say(Level::Error, kTarget,
            "jitter guard (VICIOUS_JITTER_GUARD): the image's bytes differ from the known build's; nothing placed: " + list);
        return;
    }
    vicious_loader_error_t e{};
    if (vicious_loader_redirect_call(base + CALL_SITE, base + CALL_TARGET, uintptr_t(&before_call), &e) != 0) {
        log(Level::Warn, kTarget,
            "jitter guard (VICIOUS_JITTER_GUARD): the call was not redirected; nothing placed error=" +
                loader_error_text(e.text, std::min(e.len, sizeof e.text), e.os_error));
        return;
    }
    placed.store(true, std::memory_order_relaxed);
    log(Level::Info, kTarget,
        "jitter guard (VICIOUS_JITTER_GUARD=1): image bytes as expected (" + std::to_string(std::size(kChecks)) +
            " places); the call at 0x1428f03db checks the upscaler's jitter step count first: 0 becomes 1, so the " +
            "divide at 0x1428f03e8 cannot fault");
}

void jitter_guard_at_exit() {
    if (placed.load(std::memory_order_relaxed)) log(Level::Info, kTarget, text() + " (since the start)");
}

void jitter_guard_crash_line(const Line& line) {
    if (placed.load(std::memory_order_relaxed)) line("  " + text());
}

}  // namespace vicious::hle::guards

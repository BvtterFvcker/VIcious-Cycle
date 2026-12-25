// Multi frame generation on RTX 40 cards (VICIOUS_DLSSG_UNLOCK), as the MFG
// Unlocker does it (github.com/dashdogy/MFG-Unlocker, MIT; its
// ngx_mfg_gate.h): NVIDIA's frame generation model (nvngx_dlssg.dll, 310.7
// and later) generates more than one frame to each of the title's only on
// RTX 50 cards, behind one branch of its count check. That branch is changed
// in our process's copy, in memory; the file is not touched.
//
// The branch is found by its bytes, `test dl,dl; jz +0x103; mov esi,5`, in
// the module's code sections only. Exactly one match, with `cmp r8d,1` at the
// branch's target, is patched (the near `jz` becomes a short `jmp` over its
// old displacement); anything else (another version, no match, two) is left
// alone, and frame generation stays at one generated frame. Without the
// branch changed, more than one asked for froze the model in the Unlocker's
// reports, so allowed asks for one until it is.
//
// Streamline's own maximum (sl.dlss_g.dll): its plug-in start caches
// min(DLSSG.MultiFrameCountMax, 5), and the model reports 1 on RTX 40, so
// counts above 1 are refused (eErrorInvalidState, 38) whatever the model
// allows. The `cmovb` of that `min` is made three `nop`s, as the MFG Unlocker
// does (patcher.cpp PatchUniqueWrapperMaximumPattern): the cached maximum is
// then the compiled one. Its pattern is in mfgparts.h, with its test.
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <cstring>
#include <format>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "bridge/gpupresent.h"
#include "gpu/common.h"
#include "gpu/present/mfgparts.h"

namespace vicious::gpu::present {
namespace {

using vicious::gpu::Level;
namespace mfg = vicious::gpu::present::mfg;

constexpr std::string_view TARGET = "vicious_gpu::mfg_unlock";

constexpr uint8_t PATTERN[13] = {0x84, 0xd2, 0x0f, 0x84, 0x03, 0x01, 0x00, 0x00, 0xbe, 0x05, 0x00, 0x00, 0x00};
// Where in PATTERN the near `jz` starts, and what it becomes.
constexpr size_t BRANCH_AT = 2;
constexpr uint8_t REPLACEMENT[2] = {0xeb, 0x04};
// The near `jz`'s first two bytes, put back by restore.
constexpr uint8_t ORIGINAL[2] = {0x0f, 0x84};
// `cmp r8d,1`, at the near `jz`'s target.
constexpr uint8_t TARGET_BYTES[4] = {0x41, 0x83, 0xf8, 0x01};
constexpr uint32_t EXECUTE = 0x2000'0000;

// 0 not read yet, 1 off, 2 on.
std::atomic<uint8_t> ASKED{0};

// Whether the unlock is asked for: VICIOUS_DLSSG_UNLOCK (1 or on) at the
// start, then the settings menu's option (vicious_gpu_mfg_unlock_set).
bool on() {
    const uint8_t n = ASKED.load(std::memory_order_relaxed);
    if (n != 0) return n == 2;
    std::string v = vicious::gpu::env("VICIOUS_DLSSG_UNLOCK");
    const std::string_view t = mfg::trimmed(v);
    const bool yes = t == "1" || t == "on" || t == "true" || t == "yes";
    uint8_t expected = 0;
    ASKED.compare_exchange_strong(expected, yes ? 2 : 1, std::memory_order_relaxed);
    return ASKED.load(std::memory_order_relaxed) == 2;
}

// What became of the model module: its base when patched, or why not (said
// once).
struct Patch {
    bool done;      // patched (else refused)
    uintptr_t base; // the module's base
    uintptr_t at;   // the address of the bytes changed (patched)
};

std::mutex STATE_LOCK;
std::optional<Patch> STATE;

constexpr uint8_t CLAMP_UNTRIED = 0;
constexpr uint8_t CLAMP_LIFTED = 1;
constexpr uint8_t CLAMP_REFUSED = 2;
std::atomic<uint8_t> CLAMP{CLAMP_UNTRIED};

// Writes `bytes` over the code at `at`, made writable for the write and put
// back; whether it was written. `at` is code of a loaded module, `n` bytes of
// it.
bool write(uintptr_t at, const uint8_t* bytes, size_t n) {
    DWORD old = 0;
    if (VirtualProtect(reinterpret_cast<void*>(at), n, PAGE_EXECUTE_READWRITE, &old) == 0) return false;
    std::memcpy(reinterpret_cast<void*>(at), bytes, n);
    VirtualProtect(reinterpret_cast<void*>(at), n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(at), n);
    return true;
}

// Puts the model's own bytes back, if it was patched.
void restore() {
    std::lock_guard one(STATE_LOCK);
    if (STATE && STATE->done) {
        // The two bytes patch changed, in the still-loaded model.
        if (write(STATE->at, ORIGINAL, sizeof ORIGINAL)) {
            vicious::gpu::log(Level::Info, TARGET, "DLSS frame generation: the model's own 2x limit is back");
            STATE.reset();
        }
    }
}

// The module's code sections: (start, size).
std::vector<std::pair<uintptr_t, size_t>> code_sections(uintptr_t base) {
    const auto* b = reinterpret_cast<const uint8_t*>(base);
    const auto read32 = [](const uint8_t* p) {
        uint32_t v;
        std::memcpy(&v, p, 4);
        return v;
    };
    const auto read16 = [](const uint8_t* p) {
        uint16_t v;
        std::memcpy(&v, p, 2);
        return v;
    };
    // The headers of a loaded module.
    const uint8_t* nt = b + read32(b + 0x3c);
    const size_t count = read16(nt + 6);
    const size_t optional = read16(nt + 20);
    const uint8_t* first = nt + 24 + optional;
    std::vector<std::pair<uintptr_t, size_t>> out;
    for (size_t i = 0; i < count; i++) {
        const uint8_t* s = first + i * 40;
        const size_t size = read32(s + 8);
        const size_t rva = read32(s + 12);
        const uint32_t flags = read32(s + 36);
        if (flags & EXECUTE) out.emplace_back(base + rva, size);
    }
    return out;
}

// Finds the branch and changes it: the patched address, or why not.
std::pair<uintptr_t, const char*> patch(uintptr_t base) {
    std::optional<uintptr_t> found;
    // The code sections of a loaded module, read in their bounds.
    for (const auto& [start, size] : code_sections(base)) {
        const auto* code = reinterpret_cast<const uint8_t*>(start);
        for (size_t at = 0; at + sizeof PATTERN <= size; at++) {
            if (std::memcmp(code + at, PATTERN, sizeof PATTERN) == 0) {
                if (found) return {0, "the branch is there more than once"};
                found = start + at;
            }
        }
    }
    if (!found) return {0, "the branch is not there (another version of nvngx_dlssg.dll, or already unlocked)"};
    const uintptr_t branch = *found + BRANCH_AT;
    int32_t displacement;
    std::memcpy(&displacement, reinterpret_cast<const void*>(branch + 2), 4);
    const uintptr_t target = branch + 6 + uintptr_t(intptr_t(displacement));
    // The target lies in the section just scanned (a displacement of 0x103 from it).
    if (std::memcmp(reinterpret_cast<const void*>(target), TARGET_BYTES, sizeof TARGET_BYTES) != 0)
        return {0, "the branch's target is not the count check"};
    // Two bytes of the module's code.
    if (!write(branch, REPLACEMENT, sizeof REPLACEMENT)) return {0, "its code could not be made writable"};
    return {branch, nullptr};
}

// Patches the loaded model once; whether it is patched.
bool ensure() {
    // MFG Unlocker changes the model itself: one change, not two.
    if (vicious_gpu_mfg_unlocker_loaded()) return true;
    // A plain lookup of a loaded module.
    const uintptr_t base = reinterpret_cast<uintptr_t>(GetModuleHandleW(L"nvngx_dlssg.dll"));
    std::lock_guard one(STATE_LOCK);
    if (STATE && STATE->done && STATE->base == base) return true;
    if (STATE && !STATE->done && STATE->base == base) return false;
    if (base == 0) return false;
    // The module stays loaded while frame generation runs.
    const auto [at, why] = patch(base);
    if (!why) {
        vicious::gpu::logf(Level::Info, TARGET, "DLSS frame generation: the model's 2x limit is lifted (in memory) offset={:#x}",
                           at - base);
        STATE = Patch{true, base, at};
        return true;
    }
    vicious::gpu::logf(Level::Warn, TARGET, "DLSS frame generation: the model is not unlocked ({}); it stays at 2x", why);
    STATE = Patch{false, base, 0};
    return false;
}

void say(void (*sink)(void* ctx, const uint8_t* text, size_t len), void* ctx, std::string_view text) {
    if (sink) sink(ctx, reinterpret_cast<const uint8_t*>(text.data()), text.size());
}

}  // namespace
}  // namespace vicious::gpu::present

using namespace vicious::gpu::present;
using vicious::gpu::Level;

extern "C" void vicious_gpu_mfg_unlock_set(int32_t on_now) {
    const uint8_t want = on_now ? 2 : 1;
    if (ASKED.exchange(want, std::memory_order_relaxed) == want) return;
    vicious::gpu::logf(Level::Info, TARGET,
                       "DLSS frame generation: multi frame generation unlock (up to 6x on RTX 40) on={}", on_now != 0);
    if (!on_now) restore();
}

extern "C" void vicious_gpu_mfg_unlock_status(void (*sink)(void* ctx, const uint8_t* text, size_t len), void* ctx) {
    if (vicious_gpu_mfg_unlocker_loaded()) {
        say(sink, ctx, on() ? "Not used: MFG Unlocker is loaded and unlocks frame generation itself." : "");
        return;
    }
    const uint8_t clamp = CLAMP.load(std::memory_order_relaxed);
    std::optional<Patch> state;
    {
        std::lock_guard one(STATE_LOCK);
        state = STATE;
    }
    std::string_view text;
    if (!on() && clamp == CLAMP_LIFTED) text = "Off: frame generation held at 2x for the rest of this run.";
    else if (!on()) text = "";
    else if (clamp == CLAMP_UNTRIED) text = "Takes effect at the next start (Streamline's maximum is read at its start).";
    else if (clamp == CLAMP_REFUSED) text = "Not unlocked: this sl.dlss_g.dll does not match (see the run's log); 2x stays.";
    else if (state && state->done) text = "Unlocked: DLSS offers up to 6x.";
    else if (state) text = "Not unlocked: this nvngx_dlssg.dll does not match (see the run's log); 2x stays.";
    else text = "Unlocked when DLSS frame generation starts.";
    say(sink, ctx, text);
}

extern "C" uint32_t vicious_gpu_mfg_unlock_allowed(uint32_t count) {
    if (count <= 1 || vicious_gpu_mfg_unlocker_loaded()) return count;
    if (!on()) {
        // Streamline's maximum was lifted at its start, but the model's check
        // is back: more than one would freeze it.
        return CLAMP.load(std::memory_order_relaxed) == CLAMP_LIFTED ? 1 : count;
    }
    return CLAMP.load(std::memory_order_relaxed) == CLAMP_LIFTED && ensure() ? count : 1;
}

extern "C" void vicious_gpu_mfg_unlock_before_streamline_start(void) {
    if (!on() || vicious_gpu_mfg_unlocker_loaded()) return;
    // A plain lookup of a loaded module.
    const uintptr_t base = reinterpret_cast<uintptr_t>(GetModuleHandleW(L"sl.dlss_g.dll"));
    if (base == 0) {
        vicious::gpu::log(Level::Warn, TARGET,
                          "DLSS frame generation: sl.dlss_g.dll is not loaded at Streamline's start; 2x stays");
        CLAMP.store(CLAMP_REFUSED, std::memory_order_relaxed);
        return;
    }
    std::vector<uintptr_t> found;
    // The code sections of a loaded module, read in their bounds.
    for (const auto& [start, size] : code_sections(base)) {
        const auto* code = reinterpret_cast<const uint8_t*>(start);
        for (size_t at = 0; at + mfg::CLAMP_PATTERN_SIZE <= size; at++)
            if (mfg::clamp_matches(code + at, mfg::CLAMP_PATTERN_SIZE)) found.push_back(start + at);
    }
    if (found.size() != 1) {
        vicious::gpu::logf(Level::Warn, TARGET,
                           "DLSS frame generation: Streamline's maximum is not lifted (another sl.dlss_g.dll version); "
                           "2x stays matches={}",
                           found.size());
        CLAMP.store(CLAMP_REFUSED, std::memory_order_relaxed);
        return;
    }
    const uintptr_t at = found[0];
    // Three bytes of the module's code, before its plug-in start runs.
    if (write(at + mfg::CLAMP_AT, mfg::CLAMP_NOPS, sizeof mfg::CLAMP_NOPS)) {
        vicious::gpu::logf(Level::Info, TARGET,
                           "DLSS frame generation: Streamline's 2x maximum is lifted (in memory) offset={:#x}",
                           at + mfg::CLAMP_AT - base);
        CLAMP.store(CLAMP_LIFTED, std::memory_order_relaxed);
    } else {
        CLAMP.store(CLAMP_REFUSED, std::memory_order_relaxed);
    }
}

extern "C" void vicious_gpu_mfg_unlock_after_streamline_start(void) {
    if (CLAMP.load(std::memory_order_relaxed) == CLAMP_LIFTED && on()) ensure();
}

extern "C" int32_t vicious_gpu_mfg_unlock_unlocked_now(void) {
    return on() && CLAMP.load(std::memory_order_relaxed) == CLAMP_LIFTED ? 1 : 0;
}

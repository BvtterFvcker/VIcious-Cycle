// Upscaler off is native (VICIOUS_UPSCALER=off, Hydrogen phase 6.16b: DLSS
// or native only), and so is a run where DLSS was asked for but cannot answer
// (no NVIDIA card or driver, a hook not placed): DLSS or native, never the
// console's FidelityFX.
//
// Without DLSS the title is left to its own pick of upscaler (title+0x7e93f0):
// its own (6) on a Series X, AMD FidelityFX (7) on a Series S whose caps byte
// has 0x40. The console's FidelityFX (amd_fidelityfx_upscaler_xbox.dll) is
// built for one output, 1920x1080 at the Quality ratio; at the layer's output
// it refuses its setup (a jitter step count of 0, the divide 8.4a.1 guards)
// and shows nothing of the world. So with the upscaler off, on the supported
// build:
// - the pick always answers the title's own (its `cmovne eax, ecx` at
//   title+0x7e9426 becomes a no-op: eax stays 6), so FidelityFX is never
//   made, set up or dispatched;
// - the title's own upscaler's render scale, set to 2/3 when it is made
//   (title+0x28f1e78, `mov dword [rcx+0x90], 2/3`), is 1.0: the world renders
//   at the full output size and nothing is upscaled. Its own anti-aliasing
//   (temporal, so the camera still steps between frames) stays.
// Where DLSS answers nothing is placed here: the DLSS answer detours the same
// pick (apps\vicious run.cpp, which decides before this install runs). One line
// says which path was taken.
#include <algorithm>
#include <string>

#include "bridge/gpupresent.h"
#include "hle/guards/guards.h"

namespace vicious::hle::guards {

namespace {

constexpr std::string_view kTarget = "nativesize";

constexpr size_t PICK_SELECT = 0x7e9426;
constexpr uint8_t kPickSelect[] = {0x0F, 0x45, 0xC1};  // cmovne eax, ecx
constexpr uint8_t kPickNone[] = {0x0F, 0x1F, 0x00};    // nop dword [rax]
constexpr uint8_t kPickAround[] = {
    0xB9, 0x07, 0x00, 0x00, 0x00,  // mov ecx, 7
    0x83, 0xD9, 0x00,              // sbb ecx, 0
    0x84, 0xC0,                    // test al, al
    0xB8, 0x06, 0x00, 0x00, 0x00,  // mov eax, 6
};

constexpr size_t SCALE_SET = 0x28f1e78;
constexpr uint8_t kScaleTwoThirds[] = {0xC7, 0x81, 0x90, 0x00, 0x00, 0x00, 0xAB, 0xAA, 0x2A, 0x3F};
constexpr uint8_t kScaleOne[] = {0xC7, 0x81, 0x90, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x3F};

const Check kChecks[] = {
    {0x7e9417, kPickAround, "the pick's two answers"},
    {PICK_SELECT, kPickSelect, "the pick's choice of FidelityFX"},
    {SCALE_SET, kScaleTwoThirds, "the title's own upscaler's render scale"},
};

// VICIOUS_UPSCALER=off (any case, spaces around), as the DLSS answer reads it.
bool upscaler_off() {
    const auto raw = env_raw("VICIOUS_UPSCALER");
    if (!raw) return false;
    std::string v = trimmed_copy(*raw);
    for (char& c : v) c = char(c | 0x20);
    return v == "off";
}

bool patch(uintptr_t base, size_t rva, const uint8_t* was, const uint8_t* now, size_t len, const char* what) {
    vicious_loader_error_t e{};
    if (vicious_loader_patch_bytes(base + rva, was, len, now, len, &e) == 0) return true;
    say(Level::Error, kTarget,
        std::string("the native upscaler path: ") + what + " not patched; error=" +
            loader_error_text(e.text, std::min(e.len, sizeof e.text), e.os_error));
    return false;
}

}  // namespace

void native_size_install(uintptr_t base, size_t size, bool known_build) {
    const bool off = upscaler_off();
    const bool unused = !off && vicious_gpu_dlss_unused() != 0;
    if (!off && !unused) {
        log(Level::Info, kTarget,
            "upscaler: DLSS answers the title's FidelityFX path (VICIOUS_UPSCALER not off); the native path is not "
            "placed");
        return;
    }
    const char* why = off ? "upscaler off (VICIOUS_UPSCALER=off)" : "DLSS asked but not there in this run";
    if (!known_build) {
        log(Level::Warn, kTarget,
            std::string(why) + ": not a build the hook tables know; the title keeps its own pick (FidelityFX on a Series S)");
        return;
    }
    const auto bad = differences(base, size, kChecks);
    if (!bad.empty()) {
        std::string list;
        for (const auto& b : bad) list += (list.empty() ? "" : "; ") + b;
        say(Level::Error, kTarget,
            std::string(why) + ": the image's bytes differ from the known build's; nothing patched, the title keeps its own "
            "pick: " + list);
        return;
    }
    // The scale first: with the pick patched and the scale not, the world
    // would render at two thirds with no upscaler of ours to say so.
    if (!patch(base, SCALE_SET, kScaleTwoThirds, kScaleOne, sizeof kScaleOne, "the render scale")) return;
    if (!patch(base, PICK_SELECT, kPickSelect, kPickNone, sizeof kPickNone, "the upscaler pick")) {
        patch(base, SCALE_SET, kScaleOne, kScaleTwoThirds, sizeof kScaleOne, "the render scale (put back)");
        return;
    }
    log(Level::Info, kTarget,
        std::string(why) + ": native: the title's own upscaler at render scale 1.0 (the full output size, nothing "
                           "upscaled, its own anti-aliasing); FidelityFX is never picked (pick at 0x1407e93f0 always 6)");
}

}  // namespace vicious::hle::guards

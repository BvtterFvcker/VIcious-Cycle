// Without DLSS the title's own upscaler makes the picture, from two thirds of
// the output size on each side as on the console (1280x720 for 1920x1080):
// with the launcher's DLSS row off (VICIOUS_UPSCALER not `dlss`), and where
// DLSS was asked for but cannot answer (no NVIDIA card or driver, a hook not
// placed).
//
// The title picks between two (title+0x7e93f0): its own (6), and on a Series S
// whose caps byte has 0x40 AMD FidelityFX (7). The console's FidelityFX
// (amd_fidelityfx_upscaler_xbox.dll) is console code of its own that shows
// nothing of the world here (a jitter step count of 0, the divide
// jitter_guard.cpp catches). So on the supported build the pick always
// answers the title's own: its `cmovne eax, ecx` at title+0x7e9426 becomes a
// no-op, eax stays 6, and FidelityFX is never made, set up or dispatched. Its
// render size stays the title's (2/3, title+0x28f1e78).
//
// Between frames the title moves the camera by a part of a pixel, in a pattern
// of 8 steps (the upscaler's +0x1c0, from its constructor). That covers a
// picture drawn at its shown size; at two thirds a side each shown pixel gets
// 4/9 of the samples, and what is thinner than a pixel (far lit windows) comes
// and goes with the pattern. So the pattern has 8 x 1.5 x 1.5 = 18 steps there:
// the same work a frame. VICIOUS_JITTER_STEPS=<2 to 64>: that many (8: the
// title's own).
//
// VICIOUS_FULL_SIZE=1: that part is 1, so the world is drawn at the output size
// and nothing is upscaled; the title's own anti-aliasing over the frames stays,
// with its 8 steps.
//
// Where DLSS answers nothing is placed here: the DLSS answer detours the same
// pick (cpp\app\run.cpp, which decides before this install runs) and gives the
// title's own while the settings have DLSS off. One line says which path was
// taken.
#include <algorithm>
#include <cstdlib>
#include <iterator>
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

constexpr size_t SCALE_SET = 0x28f1e78;  // mov dword [rcx+0x90], the part of the output size
constexpr uint8_t kScaleTwoThirds[] = {0xC7, 0x81, 0x90, 0x00, 0x00, 0x00, 0xAB, 0xAA, 0x2A, 0x3F};
constexpr uint8_t kScaleOne[] = {0xC7, 0x81, 0x90, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x3F};

constexpr size_t STEPS_SET = 0x56d9e6b;  // mov rcx, 8 << 32: 0 at +0x1bc, the steps at +0x1c0
constexpr uint8_t kStepsEight[] = {0x48, 0xB9, 0x00, 0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00};
constexpr unsigned kStepsTitle = 8, kStepsUpscaled = 18;

const Check kChecks[] = {
    {0x7e9417, kPickAround, "the pick's two answers"},
    {PICK_SELECT, kPickSelect, "the pick's choice of FidelityFX"},
    {SCALE_SET, kScaleTwoThirds, "the title's own upscaler's part of the output size"},
    {STEPS_SET, kStepsEight, "the title's own upscaler's steps of the camera's pattern"},
};

}  // namespace

void native_size_install(uintptr_t base, size_t size, bool known_build) {
    const bool off = vicious_gpu_dlss_wanted() == 0;
    if (!off && vicious_gpu_dlss_unused() == 0) {
        log(Level::Info, kTarget, "upscaler: DLSS answers the title's FidelityFX path (VICIOUS_UPSCALER=dlss)");
        return;
    }
    const char* why = off ? "DLSS off (VICIOUS_UPSCALER)" : "DLSS asked but not there in this run";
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
    vicious_loader_error_t e{};
    if (vicious_loader_patch_bytes(base + PICK_SELECT, kPickSelect, sizeof kPickSelect, kPickNone, sizeof kPickNone, &e) != 0) {
        say(Level::Error, kTarget,
            std::string(why) + ": the upscaler pick not patched, the title keeps its own; error=" +
                loader_error_text(e.text, std::min(e.len, sizeof e.text), e.os_error));
        return;
    }
    bool full = env_raw("VICIOUS_FULL_SIZE").value_or("") == "1";
    if (full && vicious_loader_patch_bytes(base + SCALE_SET, kScaleTwoThirds, sizeof kScaleTwoThirds, kScaleOne,
                                           sizeof kScaleOne, &e) != 0) {
        full = false;
        say(Level::Error, kTarget,
            std::string("VICIOUS_FULL_SIZE: the part of the output size not patched; error=") +
                loader_error_text(e.text, std::min(e.len, sizeof e.text), e.os_error));
    }
    unsigned steps = full ? kStepsTitle : kStepsUpscaled;
    if (const auto asked = env_raw("VICIOUS_JITTER_STEPS")) {
        const int n = std::atoi(asked->c_str());
        if (n >= 2 && n <= 64) steps = unsigned(n);
    }
    uint8_t wanted[sizeof kStepsEight];
    std::copy(std::begin(kStepsEight), std::end(kStepsEight), wanted);
    wanted[6] = uint8_t(steps);
    if (steps != kStepsTitle &&
        vicious_loader_patch_bytes(base + STEPS_SET, kStepsEight, sizeof kStepsEight, wanted, sizeof wanted, &e) != 0) {
        steps = kStepsTitle;
        say(Level::Error, kTarget,
            std::string("the steps of the camera's pattern not patched; error=") +
                loader_error_text(e.text, std::min(e.len, sizeof e.text), e.os_error));
    }
    log(Level::Info, kTarget,
        std::string(why) + ": the title's own upscaler, from " + (full ? "the whole" : "two thirds of the") +
            " output size (pick at 0x1407e93f0 always 6), " + std::to_string(steps) + " steps of the camera's pattern");
}

}  // namespace vicious::hle::guards

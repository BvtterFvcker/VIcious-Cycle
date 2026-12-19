// The child guard (VICIOUS_CHILD_GUARD, on unless 0).
//
// On the supported build an entity made of parts keeps its children in an
// array at +0x170 (their count at +0x16c). It hands its state on to each of
// them with a virtual call (title+0xdab0f1) and later asks each what it is
// (title+0xdab162). A child given back in the meantime has zeros where its
// table of functions was: the call reads address 0x28 and the run ends
// (0xc0000005). On the console freed memory keeps its contents, so the title
// never meets this there.
//
// Both loops look at the child first: one with no table is left out, as if it
// were not in the array. Nothing is called on it and nothing written to it;
// every other child is handled by the title's own code.
#include <algorithm>
#include <iterator>
#include <string>

#include "hle/guards/guards.h"

namespace vicious::hle::guards {

namespace {

constexpr std::string_view kTarget = "childguard";

// mov rax, [r15]; call [rax+0x28]: the state handed on to the child r15 is at.
constexpr size_t PASS_ON = 0xdab0ee;
constexpr uint8_t kPassOn[] = {0x49, 0x8B, 0x07, 0xFF, 0x50, 0x28};
// The same call, or on to the loop's next child at +0xdab11f (0x2c past the
// return address).
constexpr uint8_t kPassOnStub[] = {0x49, 0x8B, 0x07,                    // mov rax, [r15]
                                   0x48, 0x85, 0xC0,                    // test rax, rax
                                   0x74, 0x03,                          // je skip
                                   0xFF, 0x60, 0x28,                    // jmp [rax+0x28]
                                   0x48, 0x83, 0x04, 0x24, 0x2C,        // skip: add qword [rsp], 0x2c
                                   0xC3};                               // ret
static_assert(PASS_ON + 5 + 0x2C == 0xdab11f);

// mov edx, 0x1d458290: the first of the questions asked of the child rdi.
constexpr size_t ASK = 0xdab157;
constexpr uint8_t kAsk[] = {0xBA, 0x90, 0x82, 0x45, 0x1D};
// The same, or on to the loop's next child at +0xdab196.
constexpr uint8_t kAskStub[] = {0x48, 0x83, 0x3F, 0x00,                 // cmp qword [rdi], 0
                                0x74, 0x06,                             // je skip
                                0xBA, 0x90, 0x82, 0x45, 0x1D,           // mov edx, 0x1d458290
                                0xC3,                                   // ret
                                0x48, 0x83, 0x04, 0x24, 0x3A,           // skip: add qword [rsp], 0x3a
                                0xC3};                                  // ret
static_assert(ASK + 5 + 0x3A == 0xdab196);

constexpr uint8_t kNextPass[] = {0x8B, 0x86, 0x6C, 0x01, 0x00, 0x00};   // mov eax, [rsi+0x16c]
constexpr uint8_t kNextAsk[] = {0x49, 0x83, 0xC7, 0x08};                // add r15, 8
const Check kChecks[] = {
    {PASS_ON, kPassOn, "the call that hands the state on"},
    {0xdab11f, kNextPass, "the first loop's next child"},
    {ASK, kAsk, "the first question asked"},
    {0xdab196, kNextAsk, "the second loop's next child"},
};

}  // namespace

void child_guard_install(uintptr_t base, size_t size, bool known_build) {
    const auto raw = env_raw("VICIOUS_CHILD_GUARD");
    if (raw && trimmed_copy(*raw) == "0") {
        log(Level::Info, kTarget, "child guard (VICIOUS_CHILD_GUARD=0): off; nothing placed");
        return;
    }
    if (!known_build) {
        log(Level::Warn, kTarget, "child guard (VICIOUS_CHILD_GUARD): not a build the hook tables know; nothing placed");
        return;
    }
    const auto bad = differences(base, size, kChecks);
    if (!bad.empty()) {
        std::string list;
        for (const auto& b : bad) list += (list.empty() ? "" : "; ") + b;
        say(Level::Error, kTarget,
            "child guard (VICIOUS_CHILD_GUARD): the image's bytes differ from the known build's; nothing placed: " + list);
        return;
    }
    const auto place = [&](size_t at, std::span<const uint8_t> old, std::span<const uint8_t> stub) {
        uintptr_t value = 0;
        const int32_t code = vicious_loader_call_stub(base + at, old.data(), old.size(), stub.data(), stub.size(), &value);
        return code == 0 ? std::string() : detour_error_text(code, value);
    };
    const std::string first = place(PASS_ON, kPassOn, kPassOnStub);
    const std::string second = place(ASK, kAsk, kAskStub);
    if (!first.empty() || !second.empty()) {
        log(Level::Warn, kTarget,
            "child guard (VICIOUS_CHILD_GUARD): not placed in full; state handed on: " + (first.empty() ? "placed" : first) +
                "; questions asked: " + (second.empty() ? "placed" : second));
        return;
    }
    log(Level::Info, kTarget,
        "child guard (VICIOUS_CHILD_GUARD=1): image bytes as expected (" + std::to_string(std::size(kChecks)) +
            " places); a child object that was given back is left out where its parent hands its state on and asks "
            "what it is");
}

}  // namespace vicious::hle::guards

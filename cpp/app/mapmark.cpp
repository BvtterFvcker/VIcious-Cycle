// (Man points at drawn land and says "there". Beast sends fast runner to fire mountain to ask what lies under finger, and
// two suns later takes whatever answer hangs on tree. Here mountain is far, runner comes late, and on tree still hangs
// answer to finger of long ago: peg stands there. So place is reckoned at once, with same stick and shadow beast uses each
// sun for what finger is on, and that is hung on tree instead.)
#include "app/mapmark.h"

#include <atomic>
#include <cmath>
#include <format>
#include <limits>
#include <mutex>
#include <string>

#include "app/place.h"
#include "hle/input/input.h"

namespace vicious::app::mapmark {
namespace {

using hle::Level;

constexpr std::string_view TARGET = "app_mapmark";
constexpr uintptr_t PRESS = 0x232'4150, EYE_OF = 0x232'4020, SHADOW = 0x2a7'eb60;
constexpr uintptr_t FINGER_AT = 0x232'46d0;
constexpr uintptr_t ASK = 0x22d'a890, ANSWER = 0x2a7'ec00;
constexpr uintptr_t ASK_AT = 0x232'4198, ANSWER_AT = 0x232'519e;
// (In hand that points: its eye. In eye: hide it looks on, how high ground lies.)
constexpr size_t EYE = 0x30, HIDE = 0x1c0, GROUND = 0x308;

struct alignas(16) Spot {
    float v[4];
};

uintptr_t g_base = 0;
std::atomic<uintptr_t> PRESSED{0};
thread_local uintptr_t t_hand = 0;

// (Which hide was pointed at last, and where on it. Hide 0: nothing reckoned, tree of beast is asked.)
std::mutex g_lock;
uintptr_t g_hide = 0;
Spot g_spot{};

template <class F>
F* fn(uintptr_t rva) {
    return reinterpret_cast<F*>(g_base + rva);
}
template <class T>
T peek(uintptr_t at) {
    return *reinterpret_cast<const volatile T*>(at);
}

uint64_t pressed(uintptr_t hand) {
    // (Finger may have walked on since knock: it points where knock was.)
    if (hand != 0 && hle::input::menu_mouse::map_cursor_active())
        if (const auto click = hle::input::menu_mouse::take_click()) fn<void(uintptr_t, const float*)>(FINGER_AT)(hand, click->data());
    t_hand = hand;
    const uint64_t said = reinterpret_cast<uint64_t (*)(uintptr_t)>(PRESSED.load(std::memory_order_acquire))(hand);
    t_hand = 0;
    return said;
}

// (Land has an end, and very middle of it is what stick says when it hits nothing.)
bool stands(const Spot& s) {
    for (int i = 0; i < 3; i++)
        if (!std::isfinite(s.v[i]) || std::fabs(s.v[i]) >= 50'000.0f) return false;
    return s.v[0] != 0.0f || s.v[1] != 0.0f;
}

uint32_t asked(uintptr_t hide, const Spot* finger) {
    const uint32_t runner = fn<uint32_t(uintptr_t, const Spot*)>(ASK)(hide, finger);
    constexpr float nowhere = std::numeric_limits<float>::quiet_NaN();
    Spot spot{{nowhere, nowhere, nowhere, nowhere}};
    if (hide != 0 && t_hand != 0) {
        const uintptr_t eye = fn<uintptr_t(uintptr_t)>(EYE_OF)(peek<uintptr_t>(t_hand + EYE));
        if (eye != 0 && peek<uintptr_t>(eye + HIDE) == hide) {
            fn<void(uintptr_t, const Spot*, float, Spot*)>(SHADOW)(hide, finger, peek<float>(eye + GROUND), &spot);
            // (Fourth bead is one, as in answer of runner.)
            spot.v[3] = 1.0f;
        }
    }
    std::lock_guard on(g_lock);
    g_spot = spot;
    g_hide = stands(spot) ? hide : 0;
    return runner;
}

uint8_t answered(uintptr_t hide, Spot* out) {
    {
        std::lock_guard on(g_lock);
        if (hide != 0 && g_hide == hide) {
            *out = g_spot;
            g_hide = 0;
            return 1;
        }
    }
    return fn<uint8_t(uintptr_t, Spot*)>(ANSWER)(hide, out);
}

std::string put() {
    constexpr uint8_t EYE_OLD[] = {0x56, 0x57, 0x48, 0x83, 0xec, 0x28};
    constexpr uint8_t SHADOW_OLD[] = {0x48, 0x83, 0xec, 0x28, 0xc5, 0xf8, 0x28, 0xda};
    constexpr uint8_t PRESS_OLD[] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xec, 0x50};
    constexpr uint8_t FINGER_OLD[] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xec, 0x50, 0xc5};
    constexpr uint8_t ANSWER_OLD[] = {0xe8, 0x5d, 0x9a, 0x75, 0x00};
    if (!place::same(g_base + EYE_OF, EYE_OLD) || !place::same(g_base + SHADOW, SHADOW_OLD) ||
        !place::same(g_base + ANSWER_AT, ANSWER_OLD) || !place::same(g_base + FINGER_AT, FINGER_OLD))
        return "not the code this is for";
    // (Hand first, then question, then answer: any one alone leaves all as beast has it.)
    if (std::string why = place::detour(g_base + PRESS, PRESS_OLD, &pressed, PRESSED); !why.empty()) return why;
    if (std::string why = place::call(g_base + ASK_AT, {0xe8, 0xf3, 0x66, 0xfb, 0xff}, &asked); !why.empty()) return why;
    return place::call(g_base + ANSWER_AT, {0xe8, 0x5d, 0x9a, 0x75, 0x00}, &answered);
}

}  // namespace

void install(uintptr_t base) {
    g_base = base;
    const std::string why = put();
    hle::log(why.empty() ? Level::Info : Level::Warn, TARGET,
             why.empty() ? std::string("map: a marker goes where the cursor is, worked out at the press")
                         : std::format("map: a marker may go where an earlier one was set, not placed: {}", why));
}

}  // namespace vicious::app::mapmark

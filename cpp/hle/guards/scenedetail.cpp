// The console's object distance in cutscenes under a preset that lowers it
// (VICIOUS_SCENE_DETAIL=1, the player's choice).
//
// Low and Medium keep detailed models only up to a part of the game's own
// distance, to spare the processor. A cutscene has few things to work out and
// long looks at them, so while one runs the title has its own distance; the
// lower one comes back once play has gone on for 3 seconds, so that a scene's
// cuts do not throw models back and forth. Only values of the two are ever
// written over: the title's 0.0 of a world being taken down stays.
#include <windows.h>

#include <string>

#include "bridge/hle.h"
#include "hle/common.h"
#include "hle/guards/guards.h"
#include "hle/input/input.h"

namespace vicious::hle::guards {
namespace {

constexpr uintptr_t DISTANCE = 0xA15'E200;  // build b99f876b74d4a77f...
constexpr uint64_t BACK_AFTER_MS = 3000;

// The distance wanted at `ms`, `asked` being the player's.
struct Scene {
    uint64_t seen = 0;
    float at(uint64_t ms, bool cutscene, float asked) {
        if (cutscene) seen = ms ? ms : 1;
        if (seen == 0) return asked;
        if (ms - seen < BACK_AFTER_MS) return 1.0f;
        seen = 0;
        return asked;
    }
} scene;

}  // namespace

// Each frame, from the game camera's own call (one thread).
void scene_detail_frame(uintptr_t base) {
    static const bool on = env_trimmed("VICIOUS_SCENE_DETAIL").value_or("") == "1";
    if (!on) return;
    const float asked = vicious_hle_options_object_distance();
    if (!(asked > 0.0f && asked < 1.0f)) return;
    volatile float& now = *reinterpret_cast<volatile float*>(base + DISTANCE);
    const float is = now, want = scene.at(GetTickCount64(), input::skipgate::cutscene(), asked);
    if (is == want || (is != asked && is != 1.0f)) return;
    now = want;
    log(Level::Info, "scenedetail", want == 1.0f ? "cutscene: objects at the console's distance" : "play: objects at the preset's distance again");
}

}  // namespace vicious::hle::guards

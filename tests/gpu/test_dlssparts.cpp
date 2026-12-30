// DLSS's plain parts (cpp\gpu\present\dlssparts.h): the render size taken
// without the title's grid padding past the output's aspect. Header only: no
// library is linked.
#include <array>
#include <cstdint>
#include <cstdio>

#include "gpu/present/dlssparts.h"

using namespace vicious::gpu::present::dlss;

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAILED: %s\n", what);
        failures++;
    }
}

using Size = std::array<uint32_t, 2>;

}  // namespace

void test_dlssparts_crop_grid_padding() {
    check(crop_grid_padding(Size{960, 544}, Size{1920, 1080}) == Size{960, 540}, "crop: 960x544 for 1080p");
    check(crop_grid_padding(Size{1920, 1088}, Size{3840, 2160}) == Size{1920, 1080}, "crop: 1920x1088 for 4K");
    // Nothing past the aspect: as it is.
    check(crop_grid_padding(Size{1280, 720}, Size{1920, 1080}) == Size{1280, 720}, "crop: 1280x720 kept");
    check(crop_grid_padding(Size{1120, 624}, Size{1920, 1080}) == Size{1120, 624}, "crop: 1120x624 kept");
    check(crop_grid_padding(Size{1920, 1072}, Size{1920, 1080}) == Size{1920, 1072}, "crop: 1920x1072 kept");
}

// A full card: DLSS 5's network goes, comes back once there is room, and waits longer each time.
void test_dlssparts_room() {
    constexpr uint64_t MB = 1ull << 20, FULL = 7000 * MB, PICTURES = 32 * MB;
    vicious::gpu::present::dlss::Room room;
    const auto steps = [&](uint64_t used, uint32_t n) {
        bool in = true;
        for (uint32_t i = 0; i < n; i++) in = room.step(used, FULL, PICTURES);
        return in;
    };
    check(steps(FULL, 1000), "room: in on a card that is just full");
    check(steps(FULL + 100 * MB, 11), "room: in for a moment over");
    check(steps(FULL, 1) && steps(FULL + 100 * MB, 11), "room: the count starts again");
    check(!steps(FULL + 100 * MB, 1), "room: out at the twelfth look over");
    check(!steps(FULL - 200 * MB, 1000), "room: out while its pictures and the spare do not fit");
    check(!steps(FULL - 300 * MB, 119) && steps(FULL - 300 * MB, 1), "room: in after 120 looks with room");
    check(!steps(FULL + 300 * MB, 1), "room: out at once far over");
    check(!steps(FULL - 300 * MB, 239) && steps(FULL - 300 * MB, 1), "room: twice the wait the second time");
    for (int i = 0; i < 8; i++) {
        steps(FULL + 300 * MB, 1);
        steps(FULL - 300 * MB, 7200);
    }
    check(!room.out && room.wait == 7200, "room: never more than 7200");
}

int test_dlssparts_failures() { return failures; }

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

int test_dlssparts_failures() { return failures; }

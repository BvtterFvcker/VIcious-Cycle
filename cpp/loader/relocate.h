// Static data of the title's moved out of its image (relocate.cpp): the
// search the move rests on, for the tests.
#pragma once

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include "bridge/loader.h"

namespace vicious::loader::relocate {

// A reference found in the code: the displacement field (its offset in the
// image), and the range it lands in.
struct Site {
    uint32_t field;
    size_t range;
    // The field holds the distance taken off: it moves the other way.
    bool taken = false;
};

struct Found {
    std::vector<Site> sites;
    uint32_t lowest = 0, highest = 0;
    // The image's executable sections, as offsets in the image.
    std::vector<std::pair<uint32_t, uint32_t>> code;
};

// Every reference of the image's code at `base` (a PE32+ image laid out as
// mapped) to the ranges of `moved`, checked against the counts they give.
// False with `error` filled on an error.
bool search(uintptr_t base, const vicious_loader_moved* moved, size_t count, Found& found,
            vicious_loader_move_error& error);

}  // namespace vicious::loader::relocate

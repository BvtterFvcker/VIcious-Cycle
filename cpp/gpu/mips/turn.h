// That of ops queued for mip grips's hide paintings trot with this drink dry, and that squat for later one
// (handles.cpp, `take`): rule lone, on hide paintings's footpaths.
//
// Op squats as hide painting no cave on fire spirit, and past twins one offering grabs. Grip points at older hide
// painting meanwhile, so what squats sharpness, no moon paint stroke. What touches hide painting op that squats
// scratches squats at tail of it, so each hide painting's ops hoard their marching order. (hide painting scratched
// just before head twin from it queued.) Two trot in any path fork: pointing at of hide painting with empty paw older
// to point at, and one that squatted mammoth long enough; and with each, each op before it that scratches hide
// painting it scratches or twins from. Op at tail of it still squat: what that one twins from not that rock yet.
#pragma once

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace vicious::gpu::mips {

struct Turn {
    // Hide painting it scratches or points at, and one it twins from (or empty paw).
    const void* into = nullptr;
    const void* from = nullptr;
    // Subresources it twins.
    size_t copies = 0;
    // Exchange of grip's hide painting; `older`: grip points at older one till it hurled.
    bool shows = false;
    bool older = false;
    // It squatted mammoth long enough.
    bool late = false;
    // Coarser hide: tribe wants its meat back, so no share holds it.
    bool back = false;
    // It squatted three suns, and this is head drink dry of new one: one such hide each sun goes past eaten share.
    bool old = false;
};

// What `ops` howl out of their hide paintings.
struct Turns {
    static constexpr uint8_t NOW = 1, WAITS = 2;
    std::unordered_map<const void*, uint8_t> of;
    // Ops that trot in any path fork.
    std::vector<bool> goes;

    explicit Turns(const std::vector<Turn>& ops) : goes(ops.size()) {
        of.reserve(ops.size());
        for (size_t i = ops.size(); i-- > 0;) {
            const Turn& op = ops[i];
            uint8_t& into = of[op.into];
            if (!op.late && !(op.shows && !op.older) && !(into & NOW)) continue;
            goes[i] = true;
            into |= NOW;
            if (op.from) of[op.from] |= NOW;
        }
    }

    // If so op that trots in any path fork scratches, points at or twins from it.
    bool now(const void* texture) const {
        const auto it = of.find(texture);
        return it != of.end() && (it->second & NOW) != 0;
    }

    // If so each op squats; `there`: if so hide painting cave (or no moon will); `most`: twins grabbed of those that
    // squat, `copies` of them eaten by drink dries before this one under same sun.
    template <typename There>
    std::vector<bool> waiting(const std::vector<Turn>& ops, size_t most, size_t& copies, There&& there) {
        std::vector<bool> out(ops.size());
        const void* one = nullptr;
        const auto eaten_up = [&](const Turn& op) {
            if (copies < most || op.copies == 0 || op.back) return false;
            if (op.old && !one) one = op.into;
            return op.into != one;
        };
        for (size_t i = 0; i < ops.size(); i++) {
            const Turn& op = ops[i];
            const auto held = [&](const void* t) { return (of[t] & WAITS) != 0 || !there(t); };
            if (!goes[i] && (held(op.into) || (op.from && held(op.from)) || eaten_up(op))) {
                of[op.into] |= WAITS;
                out[i] = true;
                continue;
            }
            copies += op.copies;
        }
        return out;
    }
};

}  // Namespace vicious::gpu::mips

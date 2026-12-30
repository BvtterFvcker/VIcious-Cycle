// Which of the ops queued for the mip handles' textures go with this drain,
// and which wait for a later one (handles.cpp, `take`): the rule alone, on
// the textures' addresses.
//
// An op waits while its texture has no memory on the card, and past the
// copies one submission takes. The handle shows its older texture meanwhile,
// so what waits is sharpness, never a draw. What touches a texture an op
// that waits writes waits behind it, so each texture's ops keep their order.
// (A texture is written only before the first copy from it is queued.)
// Two go in any case: the showing of a texture with nothing older to show, and
// one that has waited long enough; and with each, every op before it that
// writes a texture it writes or copies from. An op behind it may still wait:
// what that one copies from may not be there yet.
#pragma once

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace vicious::gpu::mips {

struct Turn {
    // The texture it writes or shows, and the one it copies from (or null).
    const void* into = nullptr;
    const void* from = nullptr;
    // The subresources it copies.
    size_t copies = 0;
    // The exchange of a handle's texture; `older`: the handle shows an older
    // one until it is sent.
    bool shows = false;
    bool older = false;
    // It has waited long enough.
    bool late = false;
};

// What `ops` say of their textures.
struct Turns {
    static constexpr uint8_t NOW = 1, WAITS = 2;
    std::unordered_map<const void*, uint8_t> of;
    // The ops that go in any case.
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

    // Whether an op that goes in any case writes, shows or copies from it.
    bool now(const void* texture) const {
        const auto it = of.find(texture);
        return it != of.end() && (it->second & NOW) != 0;
    }

    // Whether each op waits; `there`: whether a texture has its memory (or never will);
    // `most`: the copies one drain takes of those that may wait.
    template <typename There>
    std::vector<bool> waiting(const std::vector<Turn>& ops, size_t most, There&& there) {
        std::vector<bool> out(ops.size());
        size_t copies = 0;
        for (size_t i = 0; i < ops.size(); i++) {
            const Turn& op = ops[i];
            const auto held = [&](const void* t) { return (of[t] & WAITS) != 0 || !there(t); };
            if (!goes[i] && (held(op.into) || (op.from && held(op.from)) || (copies >= most && op.copies != 0))) {
                of[op.into] |= WAITS;
                out[i] = true;
                continue;
            }
            copies += op.copies;
        }
        return out;
    }
};

}  // namespace vicious::gpu::mips

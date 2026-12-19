// The texture mip drop (mipdrop.h): the rule from the switches, named in
// the log once, and the shapes it moved, counted.
#include "gpu/resource/mipdrop.h"

#include <atomic>
#include <bit>
#include <charconv>
#include <mutex>
#include <string>

#include "gpu/common.h"

namespace vicious::gpu::resource {

namespace {

struct DropRule {
    uint32_t drop;
    uint64_t min_side;
};

// A whole number from the switch `name`, or `fallback` when it is unset or
// not one.
uint64_t switch_number(const char* name, uint64_t fallback) {
    const std::string v = env(name);
    const auto first = v.find_first_not_of(" \t");
    if (first == std::string::npos) return fallback;
    const auto last = v.find_last_not_of(" \t");
    uint64_t n = 0;
    const char* begin = v.data() + first;
    const char* end = v.data() + last + 1;
    const auto [at, ec] = std::from_chars(begin, end, n);
    return ec == std::errc() && at == end ? n : fallback;
}

DropRule drop_rule() {
    const DropRule rule{uint32_t(std::min<uint64_t>(switch_number("VICIOUS_TEXTURE_MIP_DROP", 1), 3)),
                        switch_number("VICIOUS_TEXTURE_MIP_DROP_MIN_SIZE", 1024)};
    static std::once_flag said;
    std::call_once(said, [&] {
        logf(Level::Info, RESOURCE_TARGET,
             "texture mip drop: host copies of placed block-compressed 2D textures with both sides of {} or more "
             "start {} level(s) down (not render targets, depth or UAV textures, not mip handles; at least two "
             "levels kept; VICIOUS_TEXTURE_MIP_DROP=0: off) mip_drop={} min_size={}",
             rule.min_side, rule.drop, rule.drop, rule.min_side);
    });
    return rule;
}

std::atomic<uint64_t> g_moved{0};

}  // namespace

uint32_t texture_mip_drop_first(const uint32_t* key, uint32_t first, bool handle) {
    const DropRule rule = drop_rule();
    if (handle || rule.drop == 0) return first;
    const uint32_t levels = mip_drop_levels(desc_of_words(key), rule.drop, rule.min_side);
    if (levels <= first) return first;
    // Counted once per shape (description and first level shown): the
    // shapes are worked out once and kept. Said at every power of two.
    const uint64_t n = g_moved.fetch_add(1, std::memory_order_relaxed) + 1;
    if (std::has_single_bit(n))
        logf(Level::Debug, RESOURCE_TARGET,
             "texture mip drop: {} texture shapes (description and first level) start further down so far", n);
    return levels;
}

}  // namespace vicious::gpu::resource

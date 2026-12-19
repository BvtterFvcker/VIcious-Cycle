// The texture events' plain rules (cpp\gpu\resource\texevents.h): the
// first level a view shows with VICIOUS_FILLED_LEVELS, the size classes of
// the host textures alive, the runs read at one address, a view's levels
// moved to its host texture, the same texture at another residency or
// another place, and the drains' wait buckets. Header only: no resource
// library is linked for it.
#include <bit>
#include <cstdint>
#include <cstdio>

#include "gpu/resource/texevents.h"

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAILED: %s\n", what);
        failures++;
    }
}

// A texture view's description words: format, dimension, first level and
// count (words 4, 5), the minimum level clamp at `clamp_at`.
std::array<uint32_t, 16> view_of(uint32_t format, uint32_t dimension, uint32_t first, uint32_t count) {
    std::array<uint32_t, 16> w{};
    w[0] = format;
    w[1] = dimension;
    w[4] = first;
    w[5] = count;
    return w;
}

// A resource description key: dimension 3 (2D), `levels` in the high half
// of word 7 over one slice, `width` and `height`.
std::array<uint32_t, 14> key_of(uint32_t levels, uint32_t width, uint32_t height) {
    std::array<uint32_t, 14> k{};
    k[0] = 3;
    k[2] = 0x10000;
    k[3] = 71;
    k[4] = width;
    k[6] = height;
    k[7] = levels << 16 | 1;
    return k;
}

}  // namespace

void test_texevents_levels() {
    using namespace vicious::gpu::resource;
    // All there, or not read yet: the levels the view holds.
    check(texevents_shown_from_levels(0, 0, 12) == 0, "all there: from the levels held");
    check(texevents_shown_from_levels(2, TEXEVENTS_NEVER_READ, 12) == 2, "never read: from the levels held");
    // Not even the smallest level: as before (nothing coarser to show).
    check(texevents_shown_from_levels(2, TEXEVENTS_NONE_THERE, 12) == 2, "none there: from the levels held");
    // Finer levels lacking: from the first one with bytes.
    check(texevents_shown_from_levels(0, 3, 12) == 3, "finer levels lacking: from the first with bytes");
    check(texevents_shown_from_levels(2, 11, 12) == 11, "only the last level there: from it");
    // Past the host texture's levels: as before.
    check(texevents_shown_from_levels(2, 12, 12) == 2, "past the host texture's levels: from the levels held");
}

void test_texevents_sizes() {
    using namespace vicious::gpu::resource;
    check(texevents_size_class(0) == 0, "an empty texture is in the first class");
    check(texevents_size_class(16 << 10) == 0, "16 KiB is in the first class");
    check(texevents_size_class((16 << 10) + 1) == 1, "past 16 KiB the second class");
    check(texevents_size_class(64 << 10) == 2, "64 KiB, a placed texture's least, the third");
    check(texevents_size_class(4 << 20) == 6, "4 MiB is in the last bounded class");
    check(texevents_size_class((4 << 20) + 1) == TEXEVENTS_SIZES.size(), "past 4 MiB the class of more");
}

void test_texevents_runs() {
    using namespace vicious::gpu::resource;
    const std::vector<TexRun> apart = texevents_union({{20, 5}, {0, 10}});
    check(apart == std::vector<TexRun>{{0, 10}, {20, 5}}, "runs apart stay apart, sorted");
    const std::vector<TexRun> touching = texevents_union({{10, 5}, {0, 10}});
    check(touching == std::vector<TexRun>{{0, 15}}, "runs that meet are joined");
    const std::vector<TexRun> inside = texevents_union({{0, 10}, {4, 2}});
    check(inside == std::vector<TexRun>{{0, 10}}, "a run inside another adds nothing");
    const std::vector<TexRun> over = texevents_union({{0, 10}, {8, 10}, {30, 1}});
    check(over == std::vector<TexRun>{{0, 18}, {30, 1}}, "overlapping runs are joined to the farther end");
    check(texevents_union({}).empty(), "no runs, none");
}

void test_texevents_views() {
    using namespace vicious::gpu::resource;
    // 2D (dimension 4): the clamp at word 7.
    std::array<uint32_t, 16> w = view_of(71, 4, 2, 3);
    w[7] = std::bit_cast<uint32_t>(1.5f);
    check(texevents_from_level(w.data(), 1, 3, 5), "a 2D view is a texture's");
    check(w[4] == 2, "the first level moved to the host texture's, from the levels filled");
    check(w[5] == 2, "the count clamped to the levels the view shows there");
    check(std::bit_cast<float>(w[7]) == 0.5f, "the clamp moved by the base");
    // All levels from the first: the count stays all.
    w = view_of(71, 4, 0, UINT32_MAX);
    check(texevents_from_level(w.data(), 2, 2, 3), "a view of all levels");
    check(w[4] == 0 && w[5] == UINT32_MAX, "all levels stay all, from the host texture's first");
    check(std::bit_cast<float>(w[7]) == 0.0f, "a clamp below the base is 0");
    // A first level past the host texture's: its last.
    w = view_of(71, 4, 10, 1);
    check(texevents_from_level(w.data(), 0, 0, 4), "a view past the levels");
    check(w[4] == 3 && w[5] == 1, "past the levels: the last level, one");
    // Cube (dimension 9): the clamp at word 6.
    w = view_of(71, 9, 1, 2);
    w[6] = std::bit_cast<uint32_t>(3.0f);
    check(texevents_from_level(w.data(), 1, 1, 4), "a cube view");
    check(w[4] == 0 && w[5] == 2 && std::bit_cast<float>(w[6]) == 2.0f, "a cube's levels and clamp moved");
    // Not a texture's view.
    w = view_of(71, 1, 0, 1);
    check(!texevents_from_level(w.data(), 0, 0, 1), "a buffer view is not moved");
}

void test_texevents_same() {
    using namespace vicious::gpu::resource;
    const std::array<uint32_t, 14> key = key_of(10, 1024, 512);
    const std::array<uint32_t, 16> old_view = view_of(71, 4, 0, UINT32_MAX);
    std::array<uint32_t, 16> fresh = view_of(71, 4, 2, UINT32_MAX);
    // Another place, the same texture: the same description and view.
    check(texevents_same_but_place(key.data(), old_view.data(), key.data(), old_view.data(), 0, 0),
          "the same view of the same description is the same but for its place");
    check(!texevents_same_but_place(key.data(), old_view.data(), key.data(), fresh.data(), 0, 2),
          "another first level is not the same but for its place");
    const std::array<uint32_t, 14> other = key_of(10, 1024, 256);
    check(!texevents_same_but_place(key.data(), old_view.data(), other.data(), old_view.data(), 0, 0),
          "another description is another texture");
    const std::array<uint32_t, 16> line = view_of(71, 2, 0, UINT32_MAX);
    check(!texevents_same_but_place(key.data(), line.data(), key.data(), line.data(), 0, 0), "1D views are not compared");
    std::array<uint32_t, 16> slices = view_of(71, 5, 0, UINT32_MAX);
    std::array<uint32_t, 16> others = slices;
    others[7] = 2;
    check(!texevents_same_but_place(key.data(), slices.data(), key.data(), others.data(), 0, 0),
          "an array view of other slices is not the same");
    // One texture at two residencies.
    check(texevents_same_texture(key.data(), old_view.data(), key.data(), fresh.data(), 0, 2),
          "the same description at other levels is the same texture");
    check(!texevents_same_texture(key.data(), old_view.data(), key.data(), old_view.data(), 0, 0),
          "the same levels are not a swap-in");
    const std::array<uint32_t, 14> shifted = key_of(8, 256, 128);
    check(texevents_same_texture(key.data(), old_view.data(), shifted.data(), fresh.data(), 0, 0),
          "a description shifted by two levels is the same texture");
    const std::array<uint32_t, 14> wrong = key_of(8, 256, 64);
    check(!texevents_same_texture(key.data(), old_view.data(), wrong.data(), fresh.data(), 0, 0),
          "a shifted description of another height is another texture");
    std::array<uint32_t, 14> format = key;
    format[3] = 72;
    check(!texevents_same_texture(key.data(), old_view.data(), format.data(), fresh.data(), 0, 2),
          "another format in the description is another texture");
    const std::array<uint32_t, 16> view_format = view_of(72, 4, 2, UINT32_MAX);
    check(!texevents_same_texture(key.data(), old_view.data(), key.data(), view_format.data(), 0, 2),
          "a view of another format is another texture");
}

void test_texevents_waits() {
    using namespace vicious::gpu::resource;
    check(texevents_wait_bucket(0) == 0, "drained in its frame");
    check(texevents_wait_bucket(2) == 2, "two frames on");
    check(texevents_wait_bucket(3) == 3 && texevents_wait_bucket(4) == 3, "three to four frames");
    check(texevents_wait_bucket(5) == 4 && texevents_wait_bucket(8) == 4, "five to eight frames");
    check(texevents_wait_bucket(9) == 5, "more");
}

int test_texevents_failures() { return failures; }

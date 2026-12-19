// The view modules' plain rules (cpp\gpu\resource\): the buffer
// object class's flag rule, the view lock's stripes and the seen cache's
// slots, the null buffer reasons and the 16-bit halves' unsigned twins.
// Header only: no resource library is linked for it.
#include <cstdint>
#include <cstdio>

#include "gpu/resource/views.h"

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAILED: %s\n", what);
        failures++;
    }
}

}  // namespace

void test_views_bufobj() {
    using namespace vicious::gpu::resource;
    check(bufobj_flags_out(0x80, 0) == BufOut::GpuWrite, "a GPU-write bind (0x80) leaves the class");
    check(bufobj_flags_out(0x81, 0) == BufOut::GpuWrite, "0x80 with other binds leaves it too");
    check(bufobj_flags_out(0x104, 0) == BufOut::GpuWrite, "bind 0x104 leaves the class");
    check(bufobj_flags_out(0x108, 0) == BufOut::GpuWrite, "bind 0x108 leaves the class");
    check(bufobj_flags_out(0x104, 0x10) == BufOut::GpuWrite, "a GPU write is said before the readback mark");
    check(bufobj_flags_out(0x1, 0x10) == BufOut::Readback, "bit 2 of the GPU's kind (mem_flags bit 4) is a readback");
    check(!bufobj_flags_out(0x1, 0x8).has_value(), "bit 1 of the GPU's kind is no readback");
    check(!bufobj_flags_out(0x100, 0).has_value(), "bind 0x100 alone stays in");
    check(!bufobj_flags_out(0x10C, 0).has_value(), "bind 0x10C is neither 0x104 nor 0x108");
    check(BUF_OUT_WORDS[size_t(BufOut::GpuWrite)] == "a GPU-write bind", "the reasons' words in order");
}

void test_views_viewhold() {
    using namespace vicious::gpu::resource;
    check(viewhold_lock_of(false, 7) == 64, "without stripes the whole lock");
    check(viewhold_lock_of(true, 7) == 7, "a slot's stripe");
    check(viewhold_lock_of(true, 64 + 5) == 5, "stripes wrap at 64");
    check(viewhold_seen_slot(0) == 0, "key 0's slot");
    check(viewhold_seen_slot(1) == 632, "key 1's slot");
    check(viewhold_seen_slot(0x12345678) == 582, "a record key's slot");
    check(viewhold_seen_slot(1ull << 29) == 824, "the high half folds in");
    check(viewhold_seen_slot(~0ull) == 22, "the last key's slot");
}

void test_views_nullviews() {
    using namespace vicious::gpu::resource;
    check(nullviews_buffer_why(0) == 0, "no reason is no buffer reason");
    check(nullviews_buffer_why(9) == 0, "a texture's reason is not a buffer view's");
    check(nullviews_buffer_why(10) == 10, "the first buffer reason");
    check(nullviews_buffer_why(19) == 19, "a later buffer reason");
}

void test_views_halves() {
    using namespace vicious::gpu::resource;
    check(halves_unsigned_twin(10) == 12 && halves_unsigned_twin(14) == 12, "four channels: R16G16B16A16_UINT");
    check(halves_unsigned_twin(34) == 36 && halves_unsigned_twin(38) == 36, "two channels: R16G16_UINT");
    check(halves_unsigned_twin(54) == 57 && halves_unsigned_twin(59) == 57, "one channel: R16_UINT");
    check(halves_unsigned_twin(12) == 0 && halves_unsigned_twin(2) == 0, "no twin for the unsigned or other formats");

    uint32_t typed[10] = {10, 1};
    uint32_t texture[10] = {10, 4};
    uint32_t untyped[10] = {0, 1};
    uint32_t resource[14] = {1};
    uint32_t placed[16] = {54, 1};
    uint32_t placed_texture[14] = {3};
    check(halves_buffer_format({VICIOUS_GPU_VIEW_SHADER, 0, nullptr, typed}) == 10, "a typed shader buffer view");
    check(halves_buffer_format({VICIOUS_GPU_VIEW_UNORDERED, 0, nullptr, typed}) == 10, "a typed unordered one");
    check(halves_buffer_format({VICIOUS_GPU_VIEW_SHADER, 0, nullptr, texture}) == 0, "a texture view has none");
    check(halves_buffer_format({VICIOUS_GPU_VIEW_SHADER, 0, nullptr, untyped}) == 0, "a raw or structured view");
    check(halves_buffer_format({VICIOUS_GPU_VIEW_SHADER, 0, nullptr, nullptr}) == 0, "no description");
    check(halves_buffer_format({VICIOUS_GPU_VIEW_PLACED, 0, resource, placed}) == 54, "a placed buffer view");
    check(halves_buffer_format({VICIOUS_GPU_VIEW_PLACED, 0, placed_texture, placed}) == 0, "over a texture");
    check(halves_buffer_format({VICIOUS_GPU_VIEW_OTHER, 0, nullptr, nullptr}) == 0, "another view");
}

// The failures of this file's checks, for main().
int test_views_failures() { return failures; }

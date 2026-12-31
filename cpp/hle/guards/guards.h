// The layer's guards on the title's code: the hook guard, the record-set guard,
// the stall feed, the rain height range and the screen, crowd and view hooks.
#pragma once

#include <cstdint>
#include <cstring>
#include <exception>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "bridge/hle.h"
#include "bridge/loader.h"
#include "hle/common.h"
#include "hle/gpuside.h"

namespace vicious::hle::guards {

using Regs = vicious_loader_regs_t;
using Line = std::function<void(std::string)>;

// The title's preferred base, for addresses told as the build's.
inline constexpr uint64_t kPreferred = 0x1'4000'0000;

// Frames begun (the GPU side's count).
inline uint64_t frames_begun() { return gpu::frame(); }

// `a` as the build's address when it lies in [base, base + size).
std::string ex(uint64_t a, uint64_t base, uint64_t size);
// Bytes as a list ("[41, 56]").
std::string list_bytes(const uint8_t* b, size_t n);
// Reads `n` bytes at `at` without faulting; false if not all there.
bool safe_read(uint64_t at, void* out, size_t n);
// An environment variable as UTF-8, untrimmed; none when unset or not
// Unicode.
std::optional<std::string> env_raw(const char* name);
// `s` without leading and trailing whitespace.
std::string trimmed_copy(std::string_view s);
// A line on standard error and in the log.
void say(Level level, std::string_view target, const std::string& text);

// One byte run relied on: its RVA, the bytes and what they are.
struct Check {
    size_t rva;
    std::span<const uint8_t> bytes;
    const char* what;
};
// Every difference of `checks` in the image at `base` of `size` bytes.
std::vector<std::string> differences(uintptr_t base, size_t size, std::span<const Check> checks);

// ---- the hook guard (hook_catch.cpp) ----

// A failure caught in hook `name`: counted, told; true when the hook falls
// back to the title's behaviour, false when the failure is to go on.
bool caught(std::string_view name, std::string_view message, bool can_fall_back);
std::string catch_text();
void catch_start();
// Every end-of-run summary line of the guards and the GPU side, once.
void exit_summary();
void crash_lines(const Line& line);

// Runs our part `f` of hook `name`; on a C++ exception `R{}` stands for it.
template <class R = void, class F>
R guard(const char* name, F&& f) {
    try {
        return f();
    } catch (const std::exception& e) {
        caught(name, e.what(), true);
    } catch (...) {
        caught(name, "(not a text)", true);
    }
    if constexpr (!std::is_void_v<R>) return R{};
}

// ---- the record sets (record_guard.cpp) ----

void record_guard_install(uintptr_t base, size_t size, bool known_build);
void record_guard_at_exit();
void record_guard_crash_line(const Line& line);

// ---- the upscaler's jitter guard (jitter_guard.cpp) ----

void jitter_guard_install(uintptr_t base, size_t size, bool known_build);
void jitter_guard_at_exit();
void jitter_guard_crash_line(const Line& line);

// child_guard.cpp
void child_guard_install(uintptr_t base, size_t size, bool known_build);

// ---- the screen effects that can be left out (screen_effects.cpp) ----

enum class ScreenEffect : uint8_t { Vignette, FilmGrain, LensFlare, ChromaticAberration };
void screen_effects_install(uintptr_t base, size_t size, bool known_build);
// Leaves `effect` out of the frames built from now on (`off`), or keeps it.
void screen_effect_set(ScreenEffect effect, bool off);

// ---- crowd and traffic density (population.cpp) ----

enum class Density : uint8_t { People, Vehicles };
void population_install(uintptr_t base, size_t size, bool known_build);
// The share of the title's own density for people or vehicles (0 to 1.5).
void density_set(Density which, double share);
// Chew together of big-beast own farness for rolling beasts (0.5 to 1).
void traffic_distance_set(double share);

// ---- the field of view (fov.cpp) ----

void field_of_view_install(uintptr_t base, size_t size, bool known_build);
// The game camera's field of view as a factor on its own (1: its own).
void field_of_view_set(double k);
// ... in a vehicle; 0: the same.
void field_of_view_driving_set(double k);

// ---- the console's object distance in cutscenes (scenedetail.cpp) ----

void scene_detail_frame(uintptr_t base);

// ---- the camera's shakes (shakes.cpp) ----

void camera_shake_install(uintptr_t base, size_t size, bool known_build);
// Their strength as a part of the game's own (1: its own, 0: none).
void camera_shake_set(double k);

// ---- the title's own upscaler without DLSS (native_size.cpp) ----

void native_size_install(uintptr_t base, size_t size, bool known_build);

// ---- the stall feed (stall_feed.cpp) ----

void stall_feed_at_exit();

}  // namespace vicious::hle::guards

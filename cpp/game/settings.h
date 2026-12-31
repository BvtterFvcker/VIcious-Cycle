// The layer's settings as C++ reads them (the rows are in tables.cpp,
// behind cpp\bridge\game.h): what a choice's number means and what an
// option of the layer's own does when it is left alone.
#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <utility>

#include "bridge/game.h"

namespace vicious::game::settings {

// The title's settings block, as its settings manager copies it.
inline constexpr size_t kBlockSize = 0x6F8;

inline std::string_view text(const vicious_game_str& s) { return {s.ptr, s.len}; }

inline std::span<const vicious_game_settings_setting> all() {
    size_t count = 0;
    const vicious_game_settings_setting* rows = vicious_game_settings_table(&count);
    return {rows, count};
}

// An output size as one choice number: width * 65536 + height, exact in a
// double (both sides are below 65536).
constexpr double size(uint32_t width, uint32_t height) { return double(uint64_t(width) * 65536 + height); }

constexpr std::pair<uint32_t, uint32_t> size_of(double v) {
    const uint64_t n = uint64_t(v);
    return {uint32_t(n >> 16), uint32_t(n & 0xFFFF)};
}

// Whether an output of `w` x `h` is of a shape of its own, not 16:9, that the
// picture can be made in (app\screenshape.cpp): from 5:4 to 32:9, both sides
// even. A size within a hundredth of 16:9 (1366x768) is 16:9.
constexpr bool own_shape(uint32_t w, uint32_t h) {
    if (w < 1024 || w > 7680 || h < 720 || h > 4320 || w % 2 != 0 || h % 2 != 0) return false;
    if (w * 4 < h * 5 || w * 9 > h * 32) return false;
    const uint32_t a = w * 9, b = h * 16;
    return (a > b ? a - b : b - a) * 100 > b;
}

// True for fields of the title's own block; false for the layer's options.
constexpr bool in_block(const vicious_game_settings_target& t) {
    return t.tag == VICIOUS_GAME_SETTINGS_TARGET_FIELD || t.tag == VICIOUS_GAME_SETTINGS_TARGET_OUTPUT_SIZE;
}

// What one of the layer's options does at its default, for the file's
// notes; none for the title's fields (their default is the title's).
constexpr std::optional<std::string_view> layer_default(const vicious_game_settings_target& t) {
    switch (t.tag) {
    case VICIOUS_GAME_SETTINGS_TARGET_UPSCALER: return "off";
    case VICIOUS_GAME_SETTINGS_TARGET_UPSCALER_SCALE: return "quality";
    case VICIOUS_GAME_SETTINGS_TARGET_SHARPENING: return "off";
    case VICIOUS_GAME_SETTINGS_TARGET_REFLEX: return "on";
    case VICIOUS_GAME_SETTINGS_TARGET_FRAME_GENERATION: return "off";
    case VICIOUS_GAME_SETTINGS_TARGET_FRAME_GENERATOR: return "DLSS where the card has it";
    case VICIOUS_GAME_SETTINGS_TARGET_RAY_TRACING: return "full";
    case VICIOUS_GAME_SETTINGS_TARGET_GRAPHICS: return "default";
    case VICIOUS_GAME_SETTINGS_TARGET_FULLSCREEN: return "off";
    case VICIOUS_GAME_SETTINGS_TARGET_MFG_UNLOCK: return "off";
    case VICIOUS_GAME_SETTINGS_TARGET_MFG_UNLOCKER: return "off";
    case VICIOUS_GAME_SETTINGS_TARGET_MEMORY_SAVER: return "auto";
    case VICIOUS_GAME_SETTINGS_TARGET_KEY_ICONS: return "on";
    case VICIOUS_GAME_SETTINGS_TARGET_TEXTURE_DETAIL: return "full";
    case VICIOUS_GAME_SETTINGS_TARGET_ANISOTROPY: return "auto";
    case VICIOUS_GAME_SETTINGS_TARGET_SHARPENER: return "nis";
    case VICIOUS_GAME_SETTINGS_TARGET_SCREEN_VIGNETTE:
    case VICIOUS_GAME_SETTINGS_TARGET_FILM_GRAIN:
    case VICIOUS_GAME_SETTINGS_TARGET_LENS_FLARE:
    case VICIOUS_GAME_SETTINGS_TARGET_CHROMATIC_ABERRATION: return "on";
    case VICIOUS_GAME_SETTINGS_TARGET_CROWD_DENSITY:
    case VICIOUS_GAME_SETTINGS_TARGET_TRAFFIC_DENSITY:
    case VICIOUS_GAME_SETTINGS_TARGET_TRAFFIC_DISTANCE: return "1";
    case VICIOUS_GAME_SETTINGS_TARGET_FIELD_OF_VIEW:
    case VICIOUS_GAME_SETTINGS_TARGET_CAMERA_SHAKE: return "1";
    case VICIOUS_GAME_SETTINGS_TARGET_FIELD_OF_VIEW_DRIVING: return "same";
    case VICIOUS_GAME_SETTINGS_TARGET_HDR:
    case VICIOUS_GAME_SETTINGS_TARGET_HDR_WINDOWS: return "off";
    case VICIOUS_GAME_SETTINGS_TARGET_HDR_PEAK: return "auto";
    case VICIOUS_GAME_SETTINGS_TARGET_HDR_BLACK: return "auto";
    case VICIOUS_GAME_SETTINGS_TARGET_HDR_MENU: return "auto";
    case VICIOUS_GAME_SETTINGS_TARGET_COLOUR_LOOK: return "off";
    case VICIOUS_GAME_SETTINGS_TARGET_PAD_TRIGGERS: return "on";
    default: return std::nullopt;
    }
}

// An option the title takes only at its start: given at the launch by its
// variable, in neither the file nor the menu.
constexpr bool at_launch(const vicious_game_settings_setting& s) { return s.when.tag == VICIOUS_GAME_SETTINGS_WHEN_START; }

}  // namespace vicious::game::settings

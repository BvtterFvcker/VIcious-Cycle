// The translator's switches from the process environment (env.h).
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "core/steps.h"
#include "shader/emit/env.h"
#include "shader/ir/ir.h"

namespace vicious::shader::emit {

// The exe and the parts set their switches with SetEnvironmentVariableW once
// running; getenv reads the C runtime's copy, made at startup, which never
// sees them.
std::optional<std::wstring> env_wide(const wchar_t* name) {
    std::wstring value(64, L'\0');
    for (;;) {
        SetLastError(ERROR_SUCCESS);
        const DWORD got = GetEnvironmentVariableW(name, value.data(), DWORD(value.size()));
        if (got == 0) {
            if (GetLastError() == ERROR_ENVVAR_NOT_FOUND) return std::nullopt;
            return std::wstring();
        }
        if (got < value.size()) {
            value.resize(got);
            return value;
        }
        value.resize(got);  // (got counts the terminating zero)
    }
}

std::optional<std::string> env_var(const char* name) {
    const std::wstring wide_name(name, name + std::char_traits<char>::length(name));
    const auto value = env_wide(wide_name.c_str());
    if (!value) return std::nullopt;
    if (value->empty()) return std::string();
    const int n = WideCharToMultiByte(CP_UTF8, 0, value->data(), int(value->size()), nullptr, 0, nullptr, nullptr);
    std::string out(size_t(n > 0 ? n : 0), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, value->data(), int(value->size()), out.data(), n, nullptr, nullptr);
    return out;
}

// ---- the picture fixes' switches (env.h)

bool signed_scc_on() {
    static const bool on = switch_on("VICIOUS_SIGNED_SCC");
    return on;
}

bool rcp_rounded_on() {
    static const bool on = switch_on("VICIOUS_RCP_ROUNDED");
    return on;
}

bool point_rounding_on() {
    static const bool on = switch_on("VICIOUS_POINT_ROUNDING");
    return on;
}

bool discard_dedup_on() {
    static const bool on = core::step_on("8.7r", "VICIOUS_DISCARD_DEDUP",
                                         "a pixel program's repeated discards of one condition made one");
    return on;
}

bool join_reads_on() {
    static const bool on = switch_on("VICIOUS_JOIN_READS");
    return on;
}

bool mirror_sharpen_on() {
    static const bool on = switch_on("VICIOUS_MIRROR_SHARPEN");
    return on;
}

uint32_t mirror_level() {
    static const uint32_t level = [] {
        const auto v = env_var("VICIOUS_MIRROR_LEVEL");
        return v && v->size() == 1 && (*v)[0] >= '0' && (*v)[0] <= '3' ? uint32_t((*v)[0] - '0') : 2u;
    }();
    return level;
}

bool wide_reflections_on() {
    static const bool on = switch_on("VICIOUS_WIDE_REFLECTIONS");
    return on;
}

bool slot_in_step_on() {
    static const bool on = switch_on("VICIOUS_SLOT_IN_STEP");
    return on;
}

bool plain_mul_on() {
    static const bool on = switch_on("VICIOUS_PLAIN_MUL");
    return on;
}

bool plain_mul_wide_on() {
    static const bool on = plain_mul_on() && switch_on("VICIOUS_PLAIN_MUL_WIDE");
    return on;
}

bool ray_tmin_zero_on() {
    static const bool on = switch_on("VICIOUS_RAY_TMIN_ZERO");
    return on;
}

bool ray_query_guards_on() {
    static const bool on = switch_on("VICIOUS_RAY_QUERY_GUARDS");
    return on;
}

bool tile_alloc_on() {
    static const bool on = switch_on("VICIOUS_TILE_ALLOC");
    return on;
}

bool cascades_unpaired_on() {
    static const bool on = switch_on("VICIOUS_CASCADES_UNPAIRED");
    return on;
}

bool atlas_layout_on() {
    static const bool on = switch_on("VICIOUS_ATLAS_LAYOUT");
    return on;
}

bool compact_color_exports_on() {
    static const bool on = switch_on("VICIOUS_COMPACT_COLOR_EXPORTS");
    return on;
}

uint8_t nan_scrub_mode() {
    static const uint8_t mode = [] {
        const auto v = env_var("VICIOUS_NAN_SCRUB");
        if (!v) return uint8_t(1);
        const std::string t = switch_text(*v);
        if (t == "0" || t == "off") return uint8_t(0);
        return uint8_t(t == "2" ? 2 : 1);
    }();
    return mode;
}

bool lds_first_thread_on() {
    static const bool on = [] {
        const auto v = env_var("VICIOUS_LDS_INIT");
        if (!v) return true;
        const std::string t = switch_text(*v);
        return !(t == "0" || t == "off");
    }();
    return on;
}

bool bounded_scalar_reads_on() {
    static const bool on = switch_on("VICIOUS_BOUNDED_SCALAR_READS");
    return on;
}

bool tbuffer_d16_on() {
    static const bool on = switch_on("VICIOUS_TBUFFER_D16");
    return on;
}

bool water_resolve_full_on() {
    static const bool on = switch_on("VICIOUS_WATER_RESOLVE_FULL");
    return on;
}

bool ray_triangles_only_on() {
    static const bool on = switch_on("VICIOUS_RAY_TRIANGLES_ONLY");
    return on;
}

bool alike_strict_on() {
    static const bool on = switch_on("VICIOUS_ALIKE_STRICT");
    return on;
}

bool native_bfe_on() {
    static const bool on = switch_on("VICIOUS_NATIVE_BFE");
    return on;
}

PictureSwitch picture_switch(size_t i) {
    const char* name = PICTURE_SWITCH_NAMES[i < PICTURE_SWITCHES ? i : PICTURE_SWITCHES - 1];
    switch (i) {
        case 0:
            return {name, signed_scc_on(), "scalar signed add and subtract set the overflow flag the programs read"};
        case 1:
            return {name, rcp_rounded_on(),
                    "a reciprocal that feeds a rounding is made the exactly rounded one (reflections on water in 4x4 "
                    "squares)"};
        case 2:
            return {name, point_rounding_on(),
                    "the sun shadow's min/max pyramid moves its point samples up 1/512 of a texel (dark squares on "
                    "sunlit ground)"};
        case 3:
            return {name, ray_tmin_zero_on(), "a ray query's start distance below +0 (negative or denormal) is +0"};
        case 4:
            return {name, tile_alloc_on(),
                    "on 32-lane cards a 64-lane program's tile list allocation takes one slot per lane (overwritten "
                    "tiles)"};
        case 5:
            return {name, cascades_unpaired_on(),
                    "the six tiled cascade shadow programs are not run as lane pairs on 32-lane cards (dark blocks on "
                    "foliage, fences and clothes)"};
        case 6:
            return {name, atlas_layout_on(),
                    "the local-shadow atlas's two translated writers store the value above the class, as the lighting "
                    "reads it (blocks near lights)"};
        case 7:
            return {name, compact_color_exports_on(),
                    "a pixel program's color exports numbered densely over its enabled targets each go to the target "
                    "they stand for (makeup in mirrors)"};
        case 8:
            return {name, bounded_scalar_reads_on(),
                    "the decoration blur's scalar reads stop at the title's view, zero past it as on the console "
                    "(makeup saturated over the whole face)"};
        case 9:
            return {name, tbuffer_d16_on(),
                    "16-bit typed buffer loads put two channels in each register, as the console does"};
        case 11:
            return {name, ir::empty_wave_loops_kept(),
                    "a skip is kept where a wave with no lane would walk into a loop it never leaves (dark 8 x 8 "
                    "blocks on the water)"};
        case 12:
            return {name, lds_first_thread_on(),
                    "a compute program's constant shared-memory setup by thread 0 of the group is done whatever that "
                    "thread's own lane did (dark 8 x 8 blocks on the water)"};
        case 13:
            return {name, loop_caps(),
                    "a pixel loop past 128 rounds, a vertex or mesh loop past 256 and a compute loop past 4,096 is "
                    "cut short (off: every loop runs to its own exit)"};
        default:
            return {name, water_resolve_full_on(),
                    "the water reflections' temporal resolve at full resolution writes its own pixel, not twice its "
                    "place (no water reflections at global illumination ultra)"};
    }
}

}  // namespace vicious::shader::emit

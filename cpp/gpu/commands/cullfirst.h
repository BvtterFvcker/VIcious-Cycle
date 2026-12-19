// The title's culling on the card never runs without its pipelines
// (`VICIOUS_CULL_FIRST`, on; `=0` as before).
//
// Each frame the title builds a depth pyramid (`CS_InitDepthPyramid3x3`,
// `CS_DepthPyramid2`/`4`, `PS_DownsampleMinDepth`), resets its counts
// (`CS_InitBatchCullDispatchArgs`, `CS_BatchCullInitArgs`,
// `CS_InitTotalCulledMeshlets`, `CS_ClearCulledMeshletOffsets`,
// `CS_AllocBatchCSCullOutput`) and culls (`CS_BatchCullMeshlets` and its
// forms, `CS_Prop_`/`Tree_`/`Grass_`/`Slod_`/`Simple_BatchCull`,
// `CS_Visibility`, `CS_CullMaskPass`) into the counts its indirect mesh
// dispatches read. One of them dropped leaves those draws with another
// frame's counts: trees and objects flicker in and out. So a pipeline with
// one of these programs is waited for however long it takes to make (as
// every pipeline is where the title's watchdog is fed, the pipelines' make),
// and `VICIOUS_SKIP_PIPELINES` does not skip it.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace vicious::gpu::commands {

// The program name a shader container carries (`group:Name_hash`, ending in
// `_Wrapped` in the container).
inline std::optional<std::string_view> cullfirst_program_name(const uint8_t* container, size_t len) {
    constexpr std::string_view END = "_Wrapped";
    const std::string_view all(reinterpret_cast<const char*>(container), container ? len : 0);
    const size_t at = all.find(END);
    if (at == std::string_view::npos) return std::nullopt;
    size_t start = at;
    while (start > 0) {
        const unsigned char b = static_cast<unsigned char>(all[start - 1]);
        const bool name = (b >= '0' && b <= '9') || (b >= 'a' && b <= 'z') || (b >= 'A' && b <= 'Z') || b == '_' || b == ':';
        if (!name) break;
        --start;
    }
    if (at - start < 4) return std::nullopt;
    return all.substr(start, at - start);
}

// A program name without its group (`group:`) and its hash suffix
// (`_445ed429`).
inline std::string_view cullfirst_bare(std::string_view name) {
    const size_t colon = name.rfind(':');
    if (colon != std::string_view::npos) name = name.substr(colon + 1);
    const size_t under = name.rfind('_');
    if (under == std::string_view::npos) return name;
    const std::string_view tail = name.substr(under + 1);
    if (tail.size() != 8) return name;
    for (const char c : tail) {
        const bool hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
        if (!hex) return name;
    }
    return name.substr(0, under);
}

// Whether the program named `name` builds the depth pyramid, resets the
// culling's counts or culls.
inline bool cullfirst_in_chain(std::string_view name) {
    const std::string_view n = cullfirst_bare(name);
    constexpr std::string_view PARTS[] = {"DepthPyramid", "DownsampleMinDepth", "HiZ",          "Hiz",
                                          "BatchCull",    "CullMeshlets",       "CulledMeshlet", "BatchCSCull",
                                          "BatchNoCull",  "CullMaskPass"};
    for (const std::string_view p : PARTS)
        if (n.find(p) != std::string_view::npos) return true;
    return n == "CS_Visibility";
}

// Whether a `stage` shader with `container` is part of the culling chain
// (compute and pixel programs only).
inline bool cullfirst_of_container(std::string_view stage, const uint8_t* container, size_t len) {
    if (stage != "compute" && stage != "pixel") return false;
    const auto name = cullfirst_program_name(container, len);
    return name && cullfirst_in_chain(*name);
}

// `VICIOUS_CULL_FIRST` (on; `=0` off), read once; one line at the first ask.
bool cullfirst_on();

}  // namespace vicious::gpu::commands

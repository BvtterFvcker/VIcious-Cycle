// The translator's types as the offline tools print them (the names their
// reports have always used).
#pragma once

#include <string>

#include "shader/dxbc/dxbc.h"
#include "shader/gfx10/isa.h"
#include "shader/native/native.h"

namespace vicious::tools {

inline const char* stage_debug(shader::native::HwStage s) {
    static const char* names[] = {"Ls", "Hs", "Es", "Gs", "Vs", "Ps", "Ms", "Cs"};
    const size_t i = size_t(s);
    return i < 8 ? names[i] : "?";
}

inline const char* encoding_name(shader::gfx10::Encoding e) {
    static const char* names[] = {"Sop2", "Sopk", "Sop1",  "Sopc",  "Sopp", "Smem", "Vop2",   "Vop1",   "Vopc",   "Vop3",
                                  "Vop3p", "Vintrp", "Ds", "Mubuf", "Mtbuf", "Mimg", "Exp", "Flat", "Global", "Scratch"};
    const size_t i = size_t(e);
    return i < 20 ? names[i] : "?";
}

inline std::string kind_debug(const shader::dxbc::DxilProgram& p) {
    static const char* names[] = {"Pixel",        "Vertex",   "Geometry",   "Hull", "Domain", "Compute",
                                  "Library",      "RayGeneration", "Intersection", "AnyHit", "ClosestHit", "Miss",
                                  "Callable",     "Mesh",     "Amplification", "Node"};
    const size_t i = size_t(p.kind);
    if (i < 16) return names[i];
    return "Unknown(" + std::to_string(p.raw_kind) + ")";
}

inline std::string root_debug(shader::native::RootType r, uint32_t other) {
    using shader::native::RootType;
    switch (r) {
        case RootType::Constants: return "Constants";
        case RootType::Descriptor: return "Descriptor";
        case RootType::Table: return "Table";
        case RootType::ImmediateSampler: return "ImmediateSampler";
        case RootType::ResourceHeap: return "ResourceHeap";
        case RootType::SamplerHeap: return "SamplerHeap";
        default: return "Other(" + std::to_string(other) + ")";
    }
}

inline std::string resource_debug(shader::native::ResourceType k) {
    using shader::native::ResourceKind;
    switch (k.kind) {
        case ResourceKind::Srv: return "Srv";
        case ResourceKind::Sampler: return "Sampler";
        case ResourceKind::Cbv: return "Cbv";
        case ResourceKind::Uav: return "Uav";
        default: return "Other(" + std::to_string(k.n) + ")";
    }
}

inline std::string debug(const shader::native::RootParam& p) {
    return "RootParam { root: " + root_debug(p.root, p.other) +
           ", table_offset_dwords: " + std::to_string(p.table_offset_dwords) + ", sgprs: " + std::to_string(p.sgprs) +
           ", base_register: " + std::to_string(p.base_register) + ", user_data: " + std::to_string(p.user_data) +
           ", slot: " + std::to_string(p.slot) + " }";
}

inline std::string debug(const shader::native::UsedResource& u) {
    return "UsedResource { kind: " + resource_debug(u.kind) + ", root: " + root_debug(u.root, u.other) +
           ", table_offset_dwords: " + std::to_string(u.table_offset_dwords) +
           ", lower_bound: " + std::to_string(u.lower_bound) + ", stride: " + std::to_string(u.stride) +
           ", dwords: " + std::to_string(u.dwords) + ", user_data: " + std::to_string(u.user_data) +
           ", slot: " + std::to_string(u.slot) + " }";
}

}  // namespace vicious::tools

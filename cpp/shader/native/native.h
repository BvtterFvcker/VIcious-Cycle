// A console shader's native programs: stage, wave size, root layout, used
// resources, stage I/O and code, as the console compiler stores them in a
// DXIL part (native.cpp reads them).
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

#include "shader/resource/resource.h"

namespace vicious::shader::native {

using HwStage = resource::Stage;
using resource::RootParam;
using resource::RootType;
using resource::user_sgpr;

// An interpolant's or export's usage: generic (6), clip distance (7), other.
struct Usage {
    enum Kind : uint8_t { Generic, ClipDistance, Other };
    Kind kind = Generic;
    uint8_t n = 0;  // Other's code
    bool operator==(const Usage&) const = default;
};

struct PsInput {
    Usage usage;
    uint8_t row = 0, mask = 0, attr = 0;
    bool flat = false, fp16 = false;
    // Two 16-bit values per dword, the second row from `row2`.
    bool pack2 = false;
    uint8_t row2 = 0;
};

// A vertex attribute the fetch shader loads: channel k into VGPR vgpr + k.
struct VsInput {
    Usage usage;
    uint8_t row = 0, mask = 0, vgpr = 0;
};

// What exp param<param> writes; param bit 7: a mesh shader's per-primitive output.
struct VsOutput {
    Usage usage;
    uint8_t row = 0, param = 0;
    bool fp16 = false, pack2 = false;
};

// The export code of one render target for its full 32-bit format.
struct ExportPatch {
    uint8_t mrt = 0;
    uint32_t offset = 0;  // dwords
    std::vector<uint32_t> code;
};

struct ComputeIo {
    uint32_t rsrc2 = 0;
    std::array<uint32_t, 3> threads{};
    uint8_t user_sgprs() const { return uint8_t(rsrc2 >> 1 & 0x1F); }
    // The SGPRs of the group id x, y, z and of the group info, if enabled.
    std::pair<std::array<std::optional<uint8_t>, 3>, std::optional<uint8_t>> system_sgprs() const {
        uint8_t next = user_sgprs();
        auto take = [&](uint32_t bit) -> std::optional<uint8_t> {
            if ((rsrc2 >> bit & 1) == 0) return std::nullopt;
            return next++;
        };
        std::array<std::optional<uint8_t>, 3> ids;
        ids[0] = take(7);
        ids[1] = take(8);
        ids[2] = take(9);
        return {ids, take(10)};
    }
    uint8_t initialized_sgprs() const {
        const auto [ids, info] = system_sgprs();
        uint8_t end = 0;
        for (const auto& s : ids)
            if (s) end = std::max<uint8_t>(end, uint8_t(*s + 1));
        if (info) end = std::max<uint8_t>(end, uint8_t(*info + 1));
        return uint8_t(std::max(end, user_sgprs()) + (rsrc2 & 1));
    }
    uint8_t thread_id_vgprs() const { return uint8_t((rsrc2 >> 11 & 3) + 1); }
    uint32_t lds_bytes() const { return (rsrc2 >> 15 & 0x1FF) * 512; }
};

struct MeshIo {
    std::vector<VsOutput> outputs;
    uint32_t clip_cntl = 0;  // PA_CL_VS_OUT_CNTL
    uint32_t threads = 0;
    uint32_t max_vertices = 0, max_primitives = 0;
    uint8_t topology = 0;  // 1 lines, 2 triangles
    uint32_t lds_bytes = 0;
};

struct VsIo {
    std::vector<VsInput> inputs;
    std::vector<VsOutput> outputs;
};
struct PsIo {
    std::vector<PsInput> inputs;
    uint32_t input_addr = 0;         // SPI_PS_INPUT_ADDR
    uint32_t db_shader_control = 0;  // DB_SHADER_CONTROL
    uint32_t cb_shader_mask = 0;     // CB_SHADER_MASK: four channel bits per logical color target
    std::vector<ExportPatch> patches;
};

// Inputs and outputs, for the stages whose stage data is read.
using StageIo = std::variant<std::monostate, VsIo, PsIo, ComputeIo, MeshIo>;

enum class ResourceKind : uint8_t { Srv, Sampler, Cbv, Uav, Other };
struct ResourceType {
    ResourceKind kind = ResourceKind::Other;
    uint8_t n = 0;  // Other's code
    bool operator==(const ResourceType&) const = default;
};

struct UsedResource {
    ResourceType kind;
    RootType root = RootType::Other;
    uint32_t other = 0;  // RootType::Other's number
    uint32_t table_offset_dwords = 0, lower_bound = 0, stride = 0;
    uint8_t dwords = 0, user_data = 0, slot = 0;
};

struct NativeProgram {
    HwStage stage = HwStage::Vs;
    bool wave64 = false;
    uint16_t vgprs = 0;
    std::vector<RootParam> layout;
    std::vector<UsedResource> used;
    StageIo io;
    std::vector<uint8_t> code;
    // Words a picture switch changes (byte offset, word), written over the
    // code after the rules by hash (by_hash::effect_words; part of the
    // program's own key).
    std::vector<std::pair<size_t, uint32_t>> effect_words;

    // The code with each render target's export patched for its full 32-bit
    // format (as the console does at pipeline creation for that format), and
    // with the code a program's own rule replaces (by_hash), on the hosts the
    // rule is for. On 32-lane hosts the tile list allocations are each
    // lane's own too (allocate_tiles_per_lane, VICIOUS_TILE_ALLOC).
    std::vector<uint8_t> patched_code() const;
};

// The two tile list allocations of a 64-lane compute program (buffer_atomic_add
// with glc at byte offsets 0 and 32 of one buffer, each in the compiler's
// one-lane-adds-for-the-wave pattern) rewritten so each active lane adds 1
// and takes its own atomic return value as its slot. On a 32-lane host the
// two halves of a console wave can reach the shared allocation on different
// loop passes, and a half without the elected lane takes slots another pass
// reserved (its tiles overwrite earlier ones). False, the code unchanged,
// for any other program.
bool allocate_tiles_per_lane(HwStage stage, bool wave64, std::vector<uint8_t>& code);

// The stage's short name (Ls, Hs, Es, Gs, Vs, Ps, Ms, Cs), as the reports print it.
const char* stage_name(HwStage s);

// The native programs in a DXIL part's data; none for the PC layout. Throws
// ir::Error (dxbc::malformed) for a damaged one.
std::vector<NativeProgram> native_programs(std::span<const uint8_t> part);

}  // namespace vicious::shader::native

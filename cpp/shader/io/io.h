// I/O raising (decision 0003): what a program's input registers, its
// interpolation and its exports mean.
//
// Pixel shaders get the VGPRs SPI_PS_INPUT_ADDR enables, in a fixed order
// (barycentrics, then position, front face...). v_interp_p1 and v_interp_p2
// (and their f16 forms) evaluate an attribute from a pair of barycentrics;
// v_interp_mov reads one vertex's value. After the 32-bit export patch exports
// carry plain 32-bit values: mrt<n> is render target n, mrtz depth, stencil and
// sample mask, null nothing. A lane whose EXEC bit is clear at the export that
// ends the program (done) is discarded: that export's guard after
// structurisation.
//
// Vertex shaders that run as the hardware VS get the vertex id in v0, the
// primitive id in v2 and the instance id in v3; the fetch shader loads channel
// k of each attribute into its VGPR + k. exp pos0 is the position,
// exp param<n> the output with parameter n.
//
// Attributes and outputs are named by their row: a register of the
// container's signature part.
//
// Compute programs get the thread id in the group in v0-v2 and the group id in
// the SGPRs after the user data, as COMPUTE_PGM_RSRC2 enables them.
//
// Mesh programs run as one NGG stage. The program computes its thread index
// from the wave index (s3 bits 24-27) and the lane (v_mbcnt), and its group id
// from v5 of the first lane (v_readfirstlane: the group times the group size).
// Lane n exports vertex n (exp pos, exp param) and primitive n (exp prim:
// 10-bit vertex indices at bits 0, 10, 20, bit 31 culls); param entries with
// bit 7 are per-primitive outputs. One lane sends the output counts
// (s_sendmsg GS_ALLOC_REQ, m0 = vertices | primitives << 12).
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

#include "shader/ir/ir.h"
#include "shader/resource/resource.h"

namespace vicious::shader::io {

using ir::Value;
using resource::Site;
using resource::Stage;

enum class Barycentric : uint8_t {
    PerspectiveSample,
    PerspectiveCenter,
    PerspectiveCentroid,
    PerspectivePullModel,
    LinearSample,
    LinearCenter,
    LinearCentroid,
};

enum class InputKind : uint8_t {
    VertexId,
    PrimitiveId,
    InstanceId,
    Attribute,       // a = row, b = channel
    Barycentric,     // a = kind, b = index (0 i, 1 j, 2 the pull model's w)
    Position,        // a = channel (x, y, z, w)
    FrontFace,
    Ancillary,
    SampleCoverage,
    FixedPosition,
    LineStipple,
    GroupId,          // a = component (an SGPR)
    ThreadIdInGroup,  // a = component (a VGPR)
    GroupInfo,
    MeshGroup,
    MergedWaveInfo,
};

struct Input {
    InputKind kind = InputKind::VertexId;
    uint8_t a = 0, b = 0;
};

// A semantic as the stage data names it: its raw usage byte (6 generic, 7
// clip distance, others as they are).
using Usage = uint8_t;

// An attribute channel of the input signature.
struct Attribute {
    Usage usage = 0;
    uint8_t row = 0;
    uint8_t channel = 0;
    bool high = false;  // the upper f16 half of the channel (packed fp16 inputs)
};

enum class InterpKind : uint8_t { Interpolated, Vertex, Weighted };

struct Interp {
    InterpKind kind = InterpKind::Weighted;
    Attribute attribute;
    Barycentric barycentric = Barycentric::PerspectiveSample;  // Interpolated
    std::vector<Site> first;                                   // Interpolated: the first halves
    uint8_t vertex = 0;                                        // Vertex: 0 P10, 1 P20, 2 P0
};

enum class TargetKind : uint8_t { Color, Depth, Null, Position, Param, Unread, Primitive, PrimitiveParam };

struct Target {
    TargetKind kind = TargetKind::Null;
    uint8_t n = 0;  // Color, Position
    Usage usage = 0;  // Param, PrimitiveParam
    uint8_t row = 0;
};

struct Export {
    Site site{0, 0};
    Target target;
    std::array<Value, 4> values{ir::kNone, ir::kNone, ir::kNone, ir::kNone};  // per channel; kNone: off
    bool compressed = false;
    bool done = false;
};

struct Io {
    std::vector<std::pair<Value, Input>> inputs;
    std::vector<std::pair<Site, Interp>> interps;
    std::vector<Export> exports;
    int16_t initialized_sgprs = -1;  // compute: SGPRs the hardware initializes; -1 other stages
};

enum class StageIoKind : uint8_t { None, Vs, Ps, Cs, Ms };

struct PsInput {
    Usage usage = 0;
    uint8_t row = 0;
    uint8_t attr = 0;
};
struct VsInput {
    uint8_t row = 0, mask = 0, vgpr = 0;
};
struct Output {
    Usage usage = 0;
    uint8_t row = 0;
    uint8_t param = 0;
};

// The stage data raise reads.
struct StageData {
    Stage stage = Stage::Vs;
    StageIoKind io = StageIoKind::None;
    uint32_t input_addr = 0;          // Ps: SPI_PS_INPUT_ADDR
    std::vector<PsInput> ps_inputs;   // Ps
    std::vector<VsInput> vs_inputs;   // Vs
    std::vector<Output> outputs;      // Vs, Ms
    uint32_t rsrc2 = 0;               // Cs: COMPUTE_PGM_RSRC2
};

// The operand reads of an instruction the lowering made itself (true), which
// the IR does not know.
using SyntheticReads = std::function<bool(const ir::Inst&, std::vector<ir::Reg>&)>;

// Raises the I/O of `p`, built from the stage's patched code. Fails for
// stages whose stage data is not read and on constructs not covered yet.
bool raise(const ir::Program& p, const StageData& stage, const SyntheticReads& synthetic, Io& out,
           ir::Error& error);

}  // namespace vicious::shader::io

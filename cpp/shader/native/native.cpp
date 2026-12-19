// Native GFX10 programs that the console compiler stores in a DXIL part.
//
// An XDAT index after the program header lists blobs stored around the
// bitcode; one or more of them hold native programs, zlib-packed (a vertex
// shader can carry two: compiled for use with and without a geometry
// shader). Layout as observed in shipped titles (index offsets are relative
// to the part data):
//
//   +0x18 "XDAT"  u32 entry count, u32 (0x24 seen), then per entry:
//                 u32 kind, u32 offset, u32 size
//   kind 0x0d     "XBCH" u32 version (3), u64 packed size, u64 unpacked
//                 size, zlib stream
//   unpacked      "FSSM" u32 version (0x101), u64 payload size, payload
//   payload +0x00 u64 graphics slot count (6)
//           +0x08 u64 record offsets: LS HS ES GS VS PS (0x08..0x30), mesh
//                 0x48, compute 0x60; unused ones are 0xDEADBEEF_DEADBEEF
//   record  +0x00 u64 code offset, +0x08 u64 code size (payload-relative),
//           +0x14 u32 flags: bit 5 wave32 (else wave64)
//           +0x28 u64 root layout table, +0x30 u64 used-resource table
//                 (payload-relative), +0x38 u32 and +0x3c u32 their counts
//           +0x4c u32 LDS bytes (mesh programs read it here)
//           +0x50 u32 bits 0-9 VGPRs used, bits 20-27 SGPRs used
//   layout  20 B: u32 root type, u32 table offset (dwords), u32 user SGPRs,
//                 u32 base register, u8 first user-data dword, u8 root
//                 slot, u16 0
//   used    20 B: u8 resource type, u8 root type, u16 0, u32 table offset
//                 (dwords), u32 lower bound, u32 stride, u8 descriptor
//                 dwords, u8 first user-data dword, u8 root slot, u8 0
//
// Stage data follows the record; offsets from its end (E = record + 0x54):
//
//   PS  E+0x24  32 inputs of 8 B: u8 usage, u8 signature row, u8 channel
//               mask, u8 attribute (v_interp attr), u8 default, u8 second
//               row (of a packed pair), u8 parameter slot, u8 flags (bit 0
//               flat, 1 linear, 3 fp16, 4 fp16 packed); E+0x124 u32 count
//       E+0x134 u32 SPI_PS_INPUT_ADDR, E+0x138 u32 DB_SHADER_CONTROL
//       E+0x13c u32 CB_SHADER_MASK (four channel bits per logical MRT)
//       E+0x148 u32 export patch size (dwords), E+0x14c 8 patches, one per
//               MRT: u32 code offset (dwords, -1 none), then the export
//               code for each color format in 10 slots of 10 dwords (ZERO,
//               32_R, 32_GR, 32_AR, FP16, UNORM16, SNORM16, UINT16, SINT16,
//               32_ABGR)
//   VS  E+0x24  32 inputs of 5 B: u8 usage, u8 row, u8 channel mask, u8
//               VGPR of channel 0 (channel k in VGPR + k), u8 highest
//               channel; E+0xc4 u32 count
//       E+0xc8  32 outputs of 6 B: u8 usage, u8 row, u8 parameter (exp
//               param<n>), u8 row again, u8 slot, u8 flags (bit 0 fp16,
//               bit 1 two fp16 values per dword); E+0x188 u32 count
//   CS  E+0x24  u32 COMPUTE_PGM_RSRC2, E+0x28 u32 x3 thread-group size
//   MS  E+0xc8  outputs as VS, E+0x188 count; the param byte's bit 7 marks
//               a per-primitive output (PSG1 row)
//       E+0x194 u32 PA_CL_VS_OUT_CNTL (among the NGG registers from E+0x18c)
//       E+0x448 u16 thread-group size in lanes, u16 maximum vertices, u16
//               maximum primitives, u8 user SGPRs, u8 output topology
//               (2 triangles)
//
// Rows are registers of the container's signature parts (ISG1, OSG1).
// Merged stages keep their stage data in another layout (not read). Other
// kinds seen: 0x07 program header + bitcode (or a stub when stripped), 0x0a
// xbop (compiler options), 0x0e a table not decoded yet, 0x10 and 0x12
// 16-byte blobs (0x10 is the shader hash). Unknown versions are refused so
// a format change shows up as an error.
#include "shader/native/native.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <optional>
#include <string_view>

#include "hle/zlib.h"
#include "shader/dxbc/dxbc.h"
#include "shader/emit/by_hash.h"
#include "shader/emit/env.h"
#include "shader/emit/lower.h"
#include "shader/gfx10/isa.h"

namespace vicious::shader::native {
namespace {

using dxbc::malformed;
using dxbc::u32_at;
using dxbc::u64_at;
using Bytes = std::span<const uint8_t>;

constexpr size_t XDAT_OFFSET = 0x18;
constexpr size_t MAX_XDAT_ENTRIES = 64;
constexpr uint32_t KIND_NATIVE = 0x0d;
constexpr uint32_t XBCH_VERSION = 3;
constexpr uint64_t XBCH_HEADER = 0x18;
constexpr uint32_t FSSM_VERSION = 0x101;
constexpr size_t FSSM_HEADER = 0x10;
constexpr uint64_t GRAPHICS_SLOT_COUNT = 6;
// Where each stage's record offset sits in the FSSM payload.
constexpr std::pair<HwStage, size_t> SLOTS[] = {
    {HwStage::Ls, 0x08}, {HwStage::Hs, 0x10}, {HwStage::Es, 0x18}, {HwStage::Gs, 0x20},
    {HwStage::Vs, 0x28}, {HwStage::Ps, 0x30}, {HwStage::Ms, 0x48}, {HwStage::Cs, 0x60},
};
constexpr uint64_t ABSENT = 0xDEADBEEFDEADBEEFull;
constexpr uint64_t RECORD_SIZE = 0x54;
constexpr size_t RECORD_FLAGS = 0x14;
constexpr uint32_t FLAG_WAVE32 = 1u << 5;
constexpr size_t RECORD_REGS = 0x50;
constexpr size_t RECORD_LAYOUT = 0x28;
constexpr size_t RECORD_USED = 0x30;
constexpr size_t RECORD_COUNTS = 0x38;
constexpr uint64_t ENTRY_SIZE = 20;
constexpr uint32_t MAX_SEMANTICS = 32;
constexpr size_t PS_INPUTS = 0x24;
constexpr size_t PS_INPUT_COUNT = 0x124;
constexpr size_t PS_INPUT_ADDR = 0x134;
constexpr size_t PS_DB_SHADER_CONTROL = 0x138;
constexpr size_t PS_CB_SHADER_MASK = 0x13c;
constexpr size_t PS_PATCH_SIZE = 0x148;
constexpr size_t PS_PATCHES = 0x14c;
constexpr size_t PATCH_SLOT_DWORDS = 10;
// The variant that exports every channel as a raw 32-bit value.
constexpr size_t PATCH_FULL = 9;
constexpr size_t PATCH_BYTES = 4 + 10 * PATCH_SLOT_DWORDS * 4;
constexpr size_t MRTS = 8;
constexpr size_t VS_INPUTS = 0x24;
constexpr size_t VS_INPUT_COUNT = 0xc4;
constexpr size_t VS_OUTPUTS = 0xc8;
constexpr size_t VS_OUTPUT_COUNT = 0x188;
constexpr size_t CS_RSRC2 = 0x24;
constexpr size_t CS_THREADS = 0x28;
constexpr size_t RECORD_LDS = 0x4c;
constexpr size_t MS_CLIP_CNTL = 0x194;
constexpr size_t MS_INFO = 0x448;
// Unpacked blobs are a few KiB; refuse to allocate for absurd sizes.
constexpr uint64_t MAX_UNPACKED = uint64_t(16) << 20;

// data[offset .. offset + len] with untrusted 64-bit bounds.
std::optional<Bytes> bytes(Bytes data, uint64_t offset, uint64_t len) {
    if (offset > data.size() || len > data.size() - offset) return std::nullopt;
    return data.subspan(size_t(offset), size_t(len));
}

bool magic(Bytes data, const char (&m)[5]) {
    return data.size() >= 4 && std::memcmp(data.data(), m, 4) == 0;
}

// For entries already sized.
uint32_t le32(const uint8_t* e, size_t at) {
    return uint32_t(e[at]) | uint32_t(e[at + 1]) << 8 | uint32_t(e[at + 2]) << 16 | uint32_t(e[at + 3]) << 24;
}

Usage usage_from_raw(uint8_t raw) {
    switch (raw) {
        case 6:
            return {Usage::Generic, 0};
        case 7:
            return {Usage::ClipDistance, 0};
        default:
            return {Usage::Other, raw};
    }
}

std::pair<RootType, uint32_t> root_from_raw(uint32_t raw) {
    switch (raw) {
        case 0:
            return {RootType::Constants, 0};
        case 1:
            return {RootType::Descriptor, 0};
        case 3:
            return {RootType::Table, 0};
        case 4:
            return {RootType::ImmediateSampler, 0};
        case 5:
            return {RootType::ResourceHeap, 0};
        case 6:
            return {RootType::SamplerHeap, 0};
        default:
            return {RootType::Other, raw};
    }
}

ResourceType resource_from_raw(uint8_t raw) {
    switch (raw) {
        case 0:
            return {ResourceKind::Srv, 0};
        case 1:
            return {ResourceKind::Sampler, 0};
        case 2:
            return {ResourceKind::Cbv, 0};
        case 3:
            return {ResourceKind::Uav, 0};
        default:
            return {ResourceKind::Other, raw};
    }
}

// A zlib stream inflated to exactly `expected` bytes, ending there with its
// checksum right; none for a corrupt, cut, short or longer one.
std::optional<std::vector<uint8_t>> inflate_zlib_exact(Bytes source, size_t expected) {
    std::vector<uint8_t> out(expected);
    const auto n = hle::zlib::inflate(source.data(), source.size(), out.data(), out.size());
    if (!n || *n != expected) return std::nullopt;
    return out;
}

std::vector<uint8_t> unpack(Bytes blob) {
    if (!magic(blob, "XBCH")) throw malformed("native blob lacks XBCH magic");
    if (u32_at(blob, 4) != XBCH_VERSION) throw malformed("unknown XBCH version");
    const uint64_t packed = u64_at(blob, 8);
    const uint64_t unpacked = u64_at(blob, 16);
    if (unpacked > MAX_UNPACKED) throw malformed("implausible XBCH unpacked size");
    const auto stream = bytes(blob, XBCH_HEADER, packed);
    if (!stream) throw malformed("XBCH stream out of bounds");
    auto out = inflate_zlib_exact(*stream, size_t(unpacked));
    if (!out) throw malformed("XBCH stream does not inflate to its stated size");
    return std::move(*out);
}

// The entries of `size` bytes from `at`, with their count at `count_at`.
std::pair<const uint8_t*, size_t> semantics(Bytes data, size_t at, size_t size, size_t count_at) {
    const uint32_t count = u32_at(data, count_at);
    if (count > MAX_SEMANTICS) throw malformed("implausible semantic count");
    const size_t len = size * count;
    if (at > data.size() || len > data.size() - at) throw malformed("stage data out of bounds");
    return {data.data() + at, count};
}

VsIo vs_io(Bytes data) {
    VsIo io;
    {
        const auto [p, n] = semantics(data, VS_INPUTS, 5, VS_INPUT_COUNT);
        for (size_t i = 0; i < n; ++i) {
            const uint8_t* e = p + 5 * i;
            io.inputs.push_back(VsInput{usage_from_raw(e[0]), e[1], uint8_t(e[2] & 0xf), e[3]});
        }
    }
    const auto [p, n] = semantics(data, VS_OUTPUTS, 6, VS_OUTPUT_COUNT);
    for (size_t i = 0; i < n; ++i) {
        const uint8_t* e = p + 6 * i;
        io.outputs.push_back(VsOutput{usage_from_raw(e[0]), e[1], e[2], (e[5] & 1) != 0, (e[5] & 2) != 0});
    }
    return io;
}

PsIo ps_io(Bytes data, size_t code_len) {
    PsIo io;
    {
        const auto [p, n] = semantics(data, PS_INPUTS, 8, PS_INPUT_COUNT);
        for (size_t i = 0; i < n; ++i) {
            const uint8_t* e = p + 8 * i;
            PsInput in;
            in.usage = usage_from_raw(e[0]);
            in.row = e[1];
            in.mask = uint8_t(e[2] & 0xf);
            in.attr = e[3];
            in.flat = (e[7] & 1) != 0;
            in.fp16 = (e[7] & 8) != 0;
            in.pack2 = (e[7] & 0x10) != 0;
            in.row2 = e[5];
            io.inputs.push_back(in);
        }
    }
    const size_t size = u32_at(data, PS_PATCH_SIZE);
    if (size > PATCH_SLOT_DWORDS) throw malformed("implausible export patch size");
    for (size_t mrt = 0; mrt < MRTS; ++mrt) {
        const size_t at = PS_PATCHES + mrt * PATCH_BYTES;
        const uint32_t offset = u32_at(data, at);
        if (offset == UINT32_MAX) continue;
        if ((size_t(offset) + size) * 4 > code_len) throw malformed("export patch outside the code");
        const size_t full = at + 4 + PATCH_FULL * PATCH_SLOT_DWORDS * 4;
        ExportPatch patch;
        patch.mrt = uint8_t(mrt);
        patch.offset = offset;
        for (size_t i = 0; i < size; ++i) patch.code.push_back(u32_at(data, full + 4 * i));
        io.patches.push_back(std::move(patch));
    }
    io.input_addr = u32_at(data, PS_INPUT_ADDR);
    io.db_shader_control = u32_at(data, PS_DB_SHADER_CONTROL);
    io.cb_shader_mask = u32_at(data, PS_CB_SHADER_MASK);
    return io;
}

MeshIo ms_io(Bytes data, uint32_t lds_bytes) {
    MeshIo io;
    io.outputs = vs_io(data).outputs;
    if (MS_INFO + 8 > data.size()) throw malformed("stage data out of bounds");
    const uint8_t* info = data.data() + MS_INFO;
    const auto half = [&](size_t at) { return uint32_t(info[at]) | uint32_t(info[at + 1]) << 8; };
    io.clip_cntl = u32_at(data, MS_CLIP_CNTL);
    io.threads = half(0);
    io.max_vertices = half(2);
    io.max_primitives = half(4);
    io.topology = info[7];
    io.lds_bytes = lds_bytes;
    return io;
}

std::vector<NativeProgram> programs(Bytes fssm) {
    if (!magic(fssm, "FSSM")) throw malformed("native blob lacks FSSM magic");
    if (u32_at(fssm, 4) != FSSM_VERSION) throw malformed("unknown FSSM version");
    const Bytes payload = fssm.subspan(std::min(FSSM_HEADER, fssm.size()));
    if (u64_at(fssm, 8) != uint64_t(payload.size())) throw malformed("FSSM payload size disagrees");
    if (u64_at(payload, 0) != GRAPHICS_SLOT_COUNT) throw malformed("unexpected FSSM slot count");
    std::vector<NativeProgram> out;
    for (const auto& [stage, at] : SLOTS) {
        const uint64_t start = u64_at(payload, at);
        if (start == ABSENT) continue;
        const auto record = bytes(payload, start, RECORD_SIZE);
        if (!record) throw malformed("FSSM record out of bounds");
        const auto code = bytes(payload, u64_at(*record, 0), u64_at(*record, 8));
        if (!code) throw malformed("native code out of bounds");
        const auto vgprs = uint16_t(u32_at(*record, RECORD_REGS) & 0x3FF);
        if (vgprs > 256) throw malformed("implausible VGPR count");
        const auto table = [&](size_t table_at, size_t count_at) -> Bytes {
            const uint64_t len = ENTRY_SIZE * uint64_t(u32_at(*record, count_at));
            if (len == 0) return {};
            const auto t = bytes(payload, u64_at(*record, table_at), len);
            if (!t) throw malformed("FSSM root table out of bounds");
            return *t;
        };
        NativeProgram program;
        program.stage = stage;
        program.vgprs = vgprs;
        const Bytes layout = table(RECORD_LAYOUT, RECORD_COUNTS);
        for (size_t i = 0; i + ENTRY_SIZE <= layout.size(); i += ENTRY_SIZE) {
            const uint8_t* e = layout.data() + i;
            RootParam param;
            std::tie(param.root, param.other) = root_from_raw(le32(e, 0));
            param.table_offset_dwords = le32(e, 4);
            param.sgprs = le32(e, 8);
            param.base_register = le32(e, 12);
            param.user_data = e[16];
            param.slot = e[17];
            program.layout.push_back(param);
        }
        const Bytes used = table(RECORD_USED, RECORD_COUNTS + 4);
        for (size_t i = 0; i + ENTRY_SIZE <= used.size(); i += ENTRY_SIZE) {
            const uint8_t* e = used.data() + i;
            UsedResource r;
            r.kind = resource_from_raw(e[0]);
            std::tie(r.root, r.other) = root_from_raw(e[1]);
            r.table_offset_dwords = le32(e, 4);
            r.lower_bound = le32(e, 8);
            r.stride = le32(e, 12);
            r.dwords = e[16];
            r.user_data = e[17];
            r.slot = e[18];
            program.used.push_back(r);
        }
        // The record is in bounds, so its end is too.
        const Bytes stage_data = payload.subspan(size_t(start + RECORD_SIZE));
        switch (stage) {
            case HwStage::Ps:
                program.io = ps_io(stage_data, code->size());
                break;
            case HwStage::Vs:
                program.io = vs_io(stage_data);
                break;
            case HwStage::Cs: {
                ComputeIo cs;
                cs.rsrc2 = u32_at(stage_data, CS_RSRC2);
                cs.threads = {u32_at(stage_data, CS_THREADS), u32_at(stage_data, CS_THREADS + 4),
                              u32_at(stage_data, CS_THREADS + 8)};
                program.io = cs;
                break;
            }
            case HwStage::Ms:
                program.io = ms_io(stage_data, u32_at(*record, RECORD_LDS));
                break;
            default:
                break;
        }
        program.wave64 = (u32_at(*record, RECORD_FLAGS) & FLAG_WAVE32) == 0;
        program.code.assign(code->begin(), code->end());
        out.push_back(std::move(program));
    }
    return out;
}

// ---- the tile list allocation (VICIOUS_TILE_ALLOC; native.h,
// allocate_tiles_per_lane)

constexpr uint32_t S_NOP = 0xBF80'0000;

// One allocation: the instructions rewritten and their registers.
struct Allocation {
    size_t cmpx = 0, bcnt = 0, lo = 0, first_lane = 0, hi = 0;
    uint8_t count = 0;  // the SGPR the lane count goes to
    uint8_t result = 0;  // the VGPR the atomic returns to
    uint8_t lo_reg = 0, base = 0, hi_reg = 0;
};

std::string_view name_of(const gfx10::Instruction& inst) { return gfx10::opcode_name(inst.encoding, inst.opcode); }

bool same_operand(const vicious_gfx10_operand_t& a, const vicious_gfx10_operand_t& b) {
    return a.kind == b.kind && a.a == b.a && a.b == b.b && a.high == b.high && a.value == b.value;
}

bool one_vgpr(const vicious_gfx10_operand_t& op, uint8_t reg) {
    return op.kind == VICIOUS_GFX10_OP_VECTOR && op.a == reg && op.b == 1;
}

bool one_sgpr(const vicious_gfx10_operand_t& op, uint8_t code) {
    return op.kind == VICIOUS_GFX10_OP_SCALAR && op.a == code && op.b == 1;
}

bool among_sources(const gfx10::Fields& f, bool (*is)(const vicious_gfx10_operand_t&, uint8_t), uint8_t reg) {
    for (uint32_t k = 0; k < f.list_len && k < VICIOUS_GFX10_LIST; ++k)
        if (is(f.list[k], reg)) return true;
    return false;
}

bool covers_vgpr(const vicious_gfx10_operand_t& op, uint8_t reg) {
    return op.kind == VICIOUS_GFX10_OP_VECTOR && op.a <= reg && uint32_t(reg) < uint32_t(op.a) + op.b;
}

// Whether `inst` writes VGPR `reg`.
bool writes_vgpr(const gfx10::Instruction& inst, bool wave64, uint8_t reg) {
    const std::string_view name = name_of(inst);
    const gfx10::Fields f = gfx10::fields(gfx10::view_of(inst), wave64);
    switch (f.form) {
        case VICIOUS_GFX10_F_VALU:
        case VICIOUS_GFX10_F_VINTRP:
        case VICIOUS_GFX10_F_DS:
        case VICIOUS_GFX10_F_FLAT:
            return covers_vgpr(f.dst, reg);
        case VICIOUS_GFX10_F_BUFFER:
            return (name.find("_load_") != name.npos || (name.find("_atomic_") != name.npos && f.glc)) &&
                   covers_vgpr(f.data, reg);
        case VICIOUS_GFX10_F_IMAGE:
            return (name.starts_with("image_load") || name.starts_with("image_sample") ||
                    name.starts_with("image_gather") || name.starts_with("image_get_") ||
                    (name.find("_atomic_") != name.npos && f.glc)) &&
                   covers_vgpr(f.data, reg);
        default:
            return false;
    }
}

// The allocation around the atomic add at `add`, returning to VGPR
// `result`: before it (s_nop and s_waitcnt not counted) v_cmpx_*,
// s_cbranch_execz, s_bcnt1_i32_b64 of the lane count and v_mov_b32 of that
// count into `result`; within ten instructions after it v_mbcnt_lo_u32_b32,
// v_readfirstlane_b32 of `result` into the base, v_mbcnt_hi_u32_b32 of the
// low count, and v_add_nc_u32 of the base and the lane's place; nothing
// between the add and v_mbcnt_hi writing `result`.
std::optional<Allocation> allocation_at(const std::vector<gfx10::Instruction>& insts, bool wave64, size_t add,
                                        uint8_t result) {
    std::array<size_t, 4> before{};
    size_t found = 0;
    for (size_t at = add; at > 0 && found < 4;) {
        --at;
        const std::string_view name = name_of(insts[at]);
        if (name == "s_nop" || name.starts_with("s_waitcnt")) continue;
        before[found++] = at;
    }
    if (found < 4) return std::nullopt;
    Allocation a;
    a.result = result;
    const auto [mov, bcnt, branch, cmpx] = before;
    {
        if (name_of(insts[mov]) != "v_mov_b32") return std::nullopt;
        const gfx10::Fields f = gfx10::fields(gfx10::view_of(insts[mov]), wave64);
        if (f.form != VICIOUS_GFX10_F_VALU || f.has_sdwa || f.dpp != VICIOUS_GFX10_DPP_NONE ||
            !one_vgpr(f.dst, result) || f.list_len != 1)
            return std::nullopt;
        const auto& from = f.list[0];
        if (from.kind != VICIOUS_GFX10_OP_SCALAR || from.b != 1 || from.a > 105) return std::nullopt;
        a.count = from.a;
    }
    {
        if (name_of(insts[bcnt]) != "s_bcnt1_i32_b64") return std::nullopt;
        const gfx10::Fields f = gfx10::fields(gfx10::view_of(insts[bcnt]), wave64);
        if (f.form != VICIOUS_GFX10_F_SOP || !one_sgpr(f.dst, a.count)) return std::nullopt;
        a.bcnt = bcnt;
    }
    if (name_of(insts[branch]) != "s_cbranch_execz") return std::nullopt;
    if (!name_of(insts[cmpx]).starts_with("v_cmpx_")) return std::nullopt;
    a.cmpx = cmpx;
    bool lo = false, first_lane = false, hi = false, slot = false;
    const size_t end = std::min(add + 11, insts.size());
    for (size_t i = add + 1; i < end; ++i) {
        const std::string_view name = name_of(insts[i]);
        const gfx10::Fields f = gfx10::fields(gfx10::view_of(insts[i]), wave64);
        const bool valu = f.form == VICIOUS_GFX10_F_VALU;
        if (!lo) {
            if (name == "v_mbcnt_lo_u32_b32" && valu && f.dst.kind == VICIOUS_GFX10_OP_VECTOR && f.dst.b == 1) {
                lo = true;
                a.lo = i;
                a.lo_reg = f.dst.a;
            }
            continue;
        }
        if (!first_lane) {
            if (name == "v_readfirstlane_b32" && valu && f.dst.kind == VICIOUS_GFX10_OP_SCALAR && f.dst.b == 1 &&
                f.dst.a <= 105 && f.list_len > 0 && one_vgpr(f.list[0], result)) {
                first_lane = true;
                a.first_lane = i;
                a.base = f.dst.a;
            }
            continue;
        }
        if (!hi) {
            if (name == "v_mbcnt_hi_u32_b32" && valu && f.dst.kind == VICIOUS_GFX10_OP_VECTOR && f.dst.b == 1 &&
                among_sources(f, one_vgpr, a.lo_reg)) {
                hi = true;
                a.hi = i;
                a.hi_reg = f.dst.a;
            }
            continue;
        }
        if (name == "v_add_nc_u32" && valu && among_sources(f, one_sgpr, a.base) &&
            among_sources(f, one_vgpr, a.hi_reg)) {
            slot = true;
            break;
        }
    }
    if (!slot) return std::nullopt;
    for (size_t i = add + 1; i < a.hi; ++i)
        if (writes_vgpr(insts[i], wave64, result)) return std::nullopt;
    return a;
}

// `inst`'s first word set to `word`, its other words to s_nop.
void rewrite(std::vector<uint8_t>& code, const gfx10::Instruction& inst, uint32_t word) {
    for (size_t k = 0; k < inst.words.size(); ++k) {
        const uint32_t w = k == 0 ? word : S_NOP;
        for (size_t b = 0; b < 4; ++b) code.at(inst.offset + 4 * k + b) = uint8_t(w >> (8 * b));
    }
}

void rewrite_allocation(std::vector<uint8_t>& code, const std::vector<gfx10::Instruction>& insts,
                        const Allocation& a) {
    // v_cmpx_*: s_nop (every active lane takes part)
    rewrite(code, insts[a.cmpx], S_NOP);
    // s_bcnt1_i32_b64: s_mov_b32 count, 1 (each lane adds 1)
    rewrite(code, insts[a.bcnt], 0xBE80'0381 | uint32_t(a.count) << 16);
    // v_mbcnt_lo_u32_b32: v_mov_b32 lo, 0
    rewrite(code, insts[a.lo], 0x7E00'0280 | uint32_t(a.lo_reg) << 17);
    // v_readfirstlane_b32: s_mov_b32 base, 0
    rewrite(code, insts[a.first_lane], 0xBE80'0380 | uint32_t(a.base) << 16);
    // v_mbcnt_hi_u32_b32: v_mov_b32 hi, result (the lane's own slot)
    rewrite(code, insts[a.hi], 0x7E00'0300 | uint32_t(a.hi_reg) << 17 | a.result);
}

}  // namespace

bool allocate_tiles_per_lane(HwStage stage, bool wave64, std::vector<uint8_t>& code) {
    if (stage != HwStage::Cs || !wave64) return false;
    std::vector<gfx10::Instruction> insts;
    gfx10::Refusal refusal;
    if (!gfx10::decode(code.data(), code.size(), insts, refusal)) return false;
    struct Add {
        size_t at;
        uint8_t result;
        vicious_gfx10_operand_t rsrc;
        int32_t offset;
    };
    std::vector<Add> adds;
    for (size_t i = 0; i < insts.size(); ++i) {
        if (name_of(insts[i]) != "buffer_atomic_add") continue;
        const gfx10::Fields f = gfx10::fields(gfx10::view_of(insts[i]), wave64);
        if (f.form != VICIOUS_GFX10_F_BUFFER || !f.glc || f.data.kind != VICIOUS_GFX10_OP_VECTOR || f.data.b != 1)
            continue;
        adds.push_back({i, f.data.a, f.rsrc, f.offset});
    }
    if (adds.size() != 2) return false;
    if (!same_operand(adds[0].rsrc, adds[1].rsrc)) return false;
    const bool offsets = (adds[0].offset == 0 && adds[1].offset == 32) || (adds[0].offset == 32 && adds[1].offset == 0);
    if (!offsets) return false;
    const auto first = allocation_at(insts, wave64, adds[0].at, adds[0].result);
    const auto second = allocation_at(insts, wave64, adds[1].at, adds[1].result);
    if (!first || !second) return false;
    rewrite_allocation(code, insts, *first);
    rewrite_allocation(code, insts, *second);
    return true;
}

std::vector<uint8_t> NativeProgram::patched_code() const {
    std::vector<uint8_t> out = code;
    emit::by_hash::replace_code(out);
    if (emit::tile_alloc_on() && emit::host_uses_wave32()) allocate_tiles_per_lane(stage, wave64, out);
    for (const auto& [at, word] : effect_words)
        for (size_t b = 0; b < 4; ++b) out.at(at + b) = uint8_t(word >> (8 * b));
    if (const auto* ps = std::get_if<PsIo>(&io)) {
        for (const ExportPatch& p : ps->patches) {
            const size_t at = size_t(p.offset) * 4;
            for (size_t i = 0; i < p.code.size(); ++i) {
                const uint32_t w = p.code[i];
                for (size_t b = 0; b < 4; ++b) out.at(at + 4 * i + b) = uint8_t(w >> (8 * b));
            }
        }
    }
    return out;
}

const char* stage_name(HwStage s) {
    switch (s) {
        case HwStage::Ls: return "Ls";
        case HwStage::Hs: return "Hs";
        case HwStage::Es: return "Es";
        case HwStage::Gs: return "Gs";
        case HwStage::Vs: return "Vs";
        case HwStage::Ps: return "Ps";
        case HwStage::Ms: return "Ms";
        case HwStage::Cs: return "Cs";
    }
    return "?";
}

std::vector<NativeProgram> native_programs(Bytes part) {
    if (part.size() < XDAT_OFFSET + 4 || std::memcmp(part.data() + XDAT_OFFSET, "XDAT", 4) != 0) return {};
    const size_t count = u32_at(part, XDAT_OFFSET + 4);
    if (count > MAX_XDAT_ENTRIES) throw malformed("implausible XDAT entry count");
    std::vector<NativeProgram> out;
    for (size_t i = 0; i < count; ++i) {
        const size_t at = XDAT_OFFSET + 12 + 12 * i;
        if (u32_at(part, at) != KIND_NATIVE) continue;
        const uint64_t offset = u32_at(part, at + 4);
        const uint64_t size = u32_at(part, at + 8);
        const auto blob = bytes(part, offset, size);
        if (!blob) throw malformed("XDAT entry out of bounds");
        const std::vector<uint8_t> fssm = unpack(*blob);
        for (NativeProgram& p : programs(fssm)) out.push_back(std::move(p));
    }
    return out;
}

}  // namespace vicious::shader::native

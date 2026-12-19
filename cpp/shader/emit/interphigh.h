// VICIOUS_INTERP_HIGH_HALF: 16-bit pixel interpolation (v_interp_p2_f16)
// into the HIGH half of its destination register.
//
// The VOP3 form carries op_sel in bits 11 to 14 of its first dword; bit 14
// (op_sel[3]) is the destination half of a 16-bit result, as for every other
// 16-bit VOP3 operation. Distinct from the attribute half the instruction
// reads (bit 8 of its first source field), which the lowering already
// honours.
//
// Modes (unset, `0`, `off`: today's translation byte for byte):
// - `report`: translation unchanged; each program translated this run is
//   scanned once and its v_interp_p2_f16 counted (with op_sel[3], with clamp,
//   with an output modifier, reading the attribute's high half), by stage,
//   with the programs that have any high-half write (`summary`).
// - `1`: the same count, and the f16 interpolation is lowered as the
//   instruction says: the output modifier, then clamp, then one rounding to
//   16 bits, written into the op_sel[3] half with the other kept.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <utility>

#include "shader/ir/ir.h"
#include "shader/native/native.h"

namespace vicious::shader::emit::interphigh {

enum class InterpHigh : uint8_t { Off, Report, Live };

// The switch's value for this mode.
const char* name(InterpHigh m);

// The mode of a switch value (nullopt: unset); the second is the value when
// it is none of the known ones (then off).
std::pair<InterpHigh, std::optional<std::string>> parse(const std::optional<std::string>& v);

// The switch as set (read once), and the value it was set to when that is
// none of the known ones (then off).
const std::pair<InterpHigh, std::optional<std::string>>& interp_high_half_setting();

// The mode translations run in (part of the shader cache's key).
InterpHigh interp_high_half();

// Scans program `p` (hash `hash`, of `stage`) once, with the switch on.
void scan(uint64_t hash, native::HwStage stage, const ir::Program& p);

// The tally as one line (nullopt with the switch off).
std::optional<std::string> summary();

}  // namespace vicious::shader::emit::interphigh

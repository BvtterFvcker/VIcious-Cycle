// Whole-wave sections: code between s_or_saveexec -1 (or s_nand_saveexec 0)
// and the restore of the saved mask runs in every lane of the console's
// wave, the inactive ones included, which is how the compiler expands HLSL
// wave reductions and prefix sums (an identity put into the inactive lanes
// with v_cndmask, then DPP, v_permlanex16 and v_readlane steps). A host lane
// that is elsewhere cannot run that code, so each section is simulated on
// the console's lanes with symbolic values, and a value it leaves is lowered
// by what it turned out to be: the reduction or prefix of one operation over
// the lanes' (masked) inputs, which DXIL's wave operations compute over the
// host's active lanes. No instruction sequence is matched; any step the
// simulation does not model leaves the values it writes unknown.
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <unordered_map>

#include "shader/ir/ir.h"

namespace vicious::shader::emit::wave {

// An associative operation and its identity. AddH: a sum of 16-bit floats in
// the low halves (v_add_f16), each addition rounded to 16 bits: not
// associative, so only the balanced tree over the lanes in their order is
// followed, which is how the compiler sums a wave.
enum class Op : uint8_t { AddU, AddF, AddH, MinU, MaxU, MinI, MaxI, MinF, MaxF, Or, And, Xor };

// What a value a section leaves holds in every lane.
//   K           the constant k
//   Value       the value a
//   Masked      the lane's own (b ? a : k)
//   Active      op over every lane of (b ? a : k)
//   ActiveF64   the low (!flag) or high (flag) 32 bits of the 64-bit float
//               sum over every lane of (c ? f64(a, b) : 0.0)
//   Prefix      op over the lanes below each lane (flag: and including it)
//               of (b ? a : k)
struct Shape {
    enum Kind : uint8_t { K, Value, Masked, Active, ActiveF64, Prefix };
    Kind kind = K;
    Op op = Op::AddU;
    uint32_t k = 0;
    ir::Value a = 0, b = 0, c = 0;
    bool flag = false;
    bool operator==(const Shape&) const = default;
};

// The section starting at an instruction of a block: its restore index and
// the shapes of the values it writes.
struct Section {
    size_t end = 0;
    std::unordered_map<ir::Value, Shape> shapes;
};

// Every whole-wave section of `block`, by start index.
std::map<size_t, Section> sections(const ir::Program& p, size_t block);

}  // namespace vicious::shader::emit::wave

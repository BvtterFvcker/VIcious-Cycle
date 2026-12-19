// The VGPR bases a program rewritten to run two console lanes in each host
// lane (twin.h) carries at the end of its code: the machine words keep the
// console's VGPR numbers, and the upper lanes' copies of an instruction name
// their twins through a base (gfx10::Instruction's vgpr_base_dst and
// vgpr_base_src), which ir::build reads from here.
//
// The last dword is kBasesMagic, the one before it the number of bases, and
// before that each base as two dwords: the instruction's byte offset, then
// its destination base | its source base << 16. Nothing reaches these words
// by control flow, so the decoder never reads them as code.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace vicious::shader::twin {

inline constexpr uint32_t kBasesMagic = 0xF01DBA5E;

struct Base {
    size_t offset = 0;  // byte offset of the instruction
    uint16_t dst = 0, src = 0;
};

// The bases of `code`, in the order they were written (rising offsets);
// none for code that does not end with them.
inline std::vector<Base> vgpr_bases(const uint8_t* code, size_t len) {
    const size_t n = len / 4;
    const auto word = [&](size_t i) {
        return uint32_t(code[4 * i]) | uint32_t(code[4 * i + 1]) << 8 | uint32_t(code[4 * i + 2]) << 16 |
               uint32_t(code[4 * i + 3]) << 24;
    };
    if (n < 2 || word(n - 1) != kBasesMagic) return {};
    const size_t count = word(n - 2);
    if (2 * count + 2 > n) return {};
    const size_t first = n - 2 - 2 * count;
    std::vector<Base> out;
    out.reserve(count);
    for (size_t k = 0; k < count; ++k) {
        const uint32_t b = word(first + 2 * k + 1);
        out.push_back(Base{size_t(word(first + 2 * k)), uint16_t(b), uint16_t(b >> 16)});
    }
    return out;
}

}  // namespace vicious::shader::twin

// (Holes the tribe knows. For each: how it must look round it, and what man must hold in hands when he walks on.)
#pragma once

#include <windows.h>

#include <cstdint>

namespace vicious::loader::waysout {

// (One stone looked at.)
inline uint64_t at(uint64_t address) { return *reinterpret_cast<const volatile uint64_t*>(address); }

// (Ground came rotten, no meat in rdi. Its hook in rax must hang empty, old bone off.)
inline bool map_piece_missing(CONTEXT& c) {
    if (c.Rdi != 0) return false;
    if (c.Rax != 0) *reinterpret_cast<volatile uint64_t*>(c.Rax) = 0;
    return true;
}
// (Same ground called next morning. Empty hook: nobody to wake.)
inline bool map_piece_not_there(CONTEXT& c) { return c.Rax == 0; }

// (Story teller talks in secret tongue. This is the word he means.)
inline uint16_t script_step(uint64_t code) {
    return uint16_t(uint32_t(*reinterpret_cast<const volatile uint16_t*>(code)) * 0x3315u);
}
// (Teller asks "is there one?" and walks left or right by it: then "none" is honest word. Teller walks on without
// looking: we say nothing, let him fall.)
inline bool script_tests_next(uint64_t code) {
    const uint16_t step = script_step(code);
    if (step >= 0x9F && step <= 0xA4) return true;
    if (step < 0x21 || step > 0x2B) return false;
    const uint16_t then = script_step(code + 2);
    return then >= 0xA5 && then <= 0xB5;
}

// (Teller speaks to dead man. r14 gifts on ground, dead man first of them. Gifts away, one empty shell stays: the answer.)
inline bool script_asks_of_nothing(CONTEXT& c) {
    __try {
        if (c.R15 != 0 || c.R14 == 0 || c.R14 > 255) return false;
        const uint64_t machine = at(c.Rsp + 0x58);
        if (machine == 0 || machine + 0x90 != c.R13 || at(at(machine + 0x48)) != c.Rsi) return false;
        const uint64_t values = at(c.R13) - 8 * c.R14;
        if (at(values) != 0 || !script_tests_next(c.Rsi)) return false;
        *reinterpret_cast<volatile uint64_t*>(c.R13) = values + 8;
        c.Rbp = machine;
        c.Rdi = 8 * c.R14;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// (Teller looks in basket nobody made. Empty hand, same as when he reaches past basket's end.)
inline bool script_list_missing(CONTEXT& c) {
    __try {
        return c.Rax == 0 && at(c.R13) == c.Rcx + 16 && at(c.Rcx) == 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// (Which teller. 0: face not seen.)
inline uint32_t script_running(const CONTEXT& c) {
    __try {
        const uint64_t program = at(c.Rsp + 0x50);
        return program == 0 ? 0 : *reinterpret_cast<const volatile uint32_t*>(program + 0x10);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

}  // namespace vicious::loader::waysout

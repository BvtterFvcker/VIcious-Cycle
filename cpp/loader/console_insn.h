// The console CPU's instructions done in software (console_insn.cpp): what
// the crash handler calls, and the pure parts the tests compare.
#pragma once

#include <windows.h>

#include <cstddef>
#include <cstdint>

namespace vicious::loader::console {

// The instructions handled, by what they do.
enum class Kind : uint8_t { None, Clzero, ZeroLoop, Rdpru, Rdpid, Monitorx, Mwaitx, Clwb, Extrq, Insertq, Replaced };

// Where an `extrq` or `insertq` takes its field's length and index from:
// the two immediates (length first), or the source register `reg`.
struct Field {
    bool immediate = false;
    uint8_t len = 0, index = 0;
    int reg = 0;
};

struct Op {
    Kind kind = Kind::None;
    bool addr32 = false;  // Clzero: the address is EAX
    int limit = 0;        // ZeroLoop: the limit register's number
    int reg = 0;          // Rdpid: the destination's number
    bool plain = false;   // Clwb: in the encoding the caller knows
    int dst = 0, src = 0; // Extrq, Insertq
    Field field;
};

// What the bytes at an address are: the op, the address after it (or after
// the loop's `jb`), and whether the bytes ended before the answer was certain.
struct Decoded {
    Op op;
    uint64_t next = 0;
    bool short_ = false;
};

// What the `len` bytes at `ip` are; `live`: a patch switch is 1.
Decoded classify(const uint8_t* bytes, size_t len, uint64_t ip, bool live);

uint64_t extrq(uint64_t value, uint8_t len, uint8_t index);
uint64_t insertq(uint64_t dst, uint64_t src, uint8_t len, uint8_t index);
uint32_t cmp_flags(uint64_t a, uint64_t b);

// A stretch of the zeroing loop's iterations.
struct Run {
    uint64_t iterations, rax;
    uint32_t flags;
    bool more;
};
Run zero_loop_run(uint64_t rax, uint64_t limit, uint64_t max);

// Does the work of the instruction at `ctx.Rip` if it is one the console's
// processor has and this one may lack: -1 (EXCEPTION_CONTINUE_EXECUTION)
// when it did, `ctx` then holding the state the instruction would have
// left; 0 when it did not, `ctx` unchanged.
int32_t emulate(CONTEXT& ctx);

}  // namespace vicious::loader::console

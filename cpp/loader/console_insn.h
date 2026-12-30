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

// What the `len` bytes at `ip` are.
Decoded classify(const uint8_t* bytes, size_t len, uint64_t ip);

uint64_t extrq(uint64_t value, uint8_t len, uint8_t index);
uint64_t insertq(uint64_t dst, uint64_t src, uint8_t len, uint8_t index);
uint32_t cmp_flags(uint64_t a, uint64_t b);

// The most bytes of code that replaces one instruction or loop.
constexpr uint64_t kStubSlot = 96;

// The length of the loop at `q` that zeroes memory a line at a time by `clzero`
// (12 or 15 bytes, the two forms the title has); 0: none in those `len` bytes.
size_t zeroing_loop(const uint8_t* q, size_t len);
// That loop, of `len` bytes at `at`, with plain stores, as code at `stub`, and
// its length: every register and the flags come out as the loop leaves them,
// and the code goes on behind it. False for other bytes or out of reach.
bool zeroing_stub(const uint8_t* loop, size_t len, uint64_t at, uint64_t stub, uint8_t code[kStubSlot], size_t& n);

// `op`, an `extrq` or `insertq` with its field in immediates, as SSE2 code at
// `stub` (16-byte aligned), and its length: every register and the flags come
// out as the instruction leaves them, and the code goes on at `after`. False
// for another op, a field that runs past bit 63, or an `after` out of a near
// jump's reach.
bool field_stub(const Op& op, uint64_t stub, uint64_t after, uint8_t code[kStubSlot], size_t& n);

// The title's two wait instructions as the waits of a processor that has
// WAITPKG in their place (`umonitor`, `umwait`): a thread that waits for a
// value rests until the value is written or its time is up, as on the console.
//
// Arming: `xor ecx, ecx`, `xor edx, edx`, `monitorx` (the address in RAX) and
// `mov rdx, [rdi]` after them; the first seven bytes become `out`, which leaves
// RDX to that load.
constexpr size_t kArmLen = 7, kArmSeen = 10;
bool wait_arm(const uint8_t bytes[kArmSeen], uint8_t out[kArmLen]);
// The wait: `mov ecx, 2`, `xor eax, eax`, `mwaitx` (at most EBX ticks of the
// time stamp counter) and `mov rdx, [rdi]` after them; its first instruction,
// at `at`, becomes the jump `out` to the code `code` at `stub`, `n` bytes long,
// which goes on at that load with RAX, RCX and the flags as the title's own
// instructions leave them. False for other bytes, or a stub out of reach.
constexpr size_t kWaitLen = 10, kWaitSeen = 13, kJumpLen = 5;
bool wait_stub(const uint8_t bytes[kWaitSeen], uint64_t at, uint64_t stub, uint8_t out[kJumpLen], uint8_t code[kStubSlot],
               size_t& n);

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

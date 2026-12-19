// VICIOUS_F16_NATIVE: the console's 16-bit float results, narrowed from the
// f32 the lowering computes them in, by a shorter sequence that gives the
// same bits as the emulation (Lower::f16_bits) for every input.
//
// The emulation costs 43 operations per narrowing (round to nearest even; 27
// toward zero), most of them the path of results below the smallest normal
// half, and the infinity, overflow and NaN selects. The host's own 16-bit
// conversion is not used: nothing in D3D fixes how it rounds, whether half
// denormals survive or which NaN comes out. The short form uses only
// operations whose result D3D fixes exactly: integer arithmetic, bit casts,
// rounding to an integer, and fptoui of an integer-valued float under 2^11.
//
// The short form, on a = |x| bits:
// - normal halves: as the emulation, (a - 0x3800_0000 + 0xFFF + lsb) >> 13
//   (toward zero: (a - 0x3800_0000) >> 13), an overflow to infinity (toward
//   zero: to 0x7BFF, infinity itself kept);
// - below the smallest normal half (a < 0x3880_0000): fptoui(round(f)), f the
//   float whose bits are a + 0x0C00_0000 (|x| * 2^24 exactly), rounded as the
//   mode says; that integer is the half's bits;
// - NaN: the emulation's own NaN (the payload's top 10 bits, quieted);
// - the sign or'ed back.
// Results that are already a half (EXACT_KINDS with no output modifier) skip
// the rounding.
//
// Modes (unset, `0`, `off`: today's translation byte for byte):
// - `report`: translation unchanged; every narrowing the lowering emits is
//   counted by its producing operation, per program and in total.
// - `1`: the short form at every narrowing; the same counts. Part of the
//   shader cache's key, with this value only.
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "shader/native/native.h"

namespace vicious::shader::emit::f16native {

enum class F16Native : uint8_t { Off, Report, Live };

// The switch's value for this mode.
const char* name(F16Native m);

// The mode of a switch value (nullopt: unset); the second is the value when
// it is none of the known ones (then off).
std::pair<F16Native, std::optional<std::string>> parse(const std::optional<std::string>& v);

// The switch as set (read once), and the unknown value it was set to.
const std::pair<F16Native, std::optional<std::string>>& f16_native_setting();

// The mode translations run in.
F16Native f16_native();

// Whether translations take the short form: the only value that changes the
// DXIL, so the only one in the shader cache's key.
inline bool f16_native_live() { return f16_native() == F16Native::Live; }

// Operations per narrowing (code count, before the clean-up passes): the
// emulation, and the short form (rounded; exact).
inline constexpr std::array<uint64_t, 2> OPS_EMULATED = {43, 27};
inline constexpr std::array<uint64_t, 2> OPS_SHORT = {24, 22};
inline constexpr uint64_t OPS_SHORT_EXACT = 19;

// One kind's narrowings in a lowering.
struct Kind {
    uint64_t sites = 0;
    // Of them: results that are already a half (the exact form).
    uint64_t exact = 0;
    // Of them: rounded toward zero (MODE, or v_cvt_pkrtz).
    uint64_t rtz = 0;
    // Operations emitted at them.
    uint64_t ops = 0;
    // Of them: taken in the short form, else kept in the emulation.
    uint64_t short_ = 0;
    // The per-site code counts of the two forms at them: emulation, short form.
    std::array<uint64_t, 2> code = {0, 0};

    void merge(const Kind& k);
};

// A lowering's narrowings by producing operation.
struct Sites {
    std::map<std::string, Kind, std::less<>> by_kind;

    void add(std::string_view kind, bool exact, bool rtz, bool short_, uint64_t ops);
    Kind total() const;
};

// Before a program's forms are tried.
void begin();

// A lowering that produced `dxil`, with its narrowings.
void attempt(std::span<const uint8_t> dxil, Sites sites);

// The program (hash `hash`, of `stage`) was emitted as `dxil`: its standing
// lowering's narrowings counted, once per program.
void settle(uint64_t hash, native::HwStage stage, std::span<const uint8_t> dxil);

// The tally as one line (nullopt with the switch off).
std::optional<std::string> summary();

// One line per program translated this run with a narrowing, most first.
std::vector<std::string> program_lines();

// Producing operations whose f32 result is always a half (or an infinity or
// a NaN) when no output modifier scales it.
inline constexpr std::array<std::string_view, 11> EXACT_KINDS = {
    "v_max_f16",  "v_min_f16",   "v_max3_f16", "v_min3_f16",  "v_med3_f16",   "v_trunc_f16",
    "v_floor_f16", "v_ceil_f16", "v_rndne_f16", "v_pk_max_f16", "v_pk_min_f16",
};

}  // namespace vicious::shader::emit::f16native

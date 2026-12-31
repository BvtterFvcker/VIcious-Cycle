// Which of big beast's sums ours stand in for. Each one's whole hide is sniffed first (his moult, and nobody's snare in
// it already); clan goes in whole or stays out whole.
#include "app/titlesums.h"

#include <intrin.h>

#include <cstring>
#include <format>
#include <span>
#include <string>
#include <vector>

#include "app/place.h"
#include "core/steps.h"
#include "hle/common.h"

namespace vicious::app::titlesums {
namespace {

using hle::Level;

constexpr std::string_view TARGET = "app_titlesums";

// Hide's scent: every pebble of it rubbed in, one by one.
uint64_t scent(uintptr_t at, size_t size) {
    uint64_t s = 0xcbf2'9ce4'8422'2325;
    for (size_t i = 0; i < size; ++i) s = (s ^ reinterpret_cast<const uint8_t*>(at)[i]) * 0x100'0000'01b3;
    return s;
}

// Trick swapped whole, or (`from` no 0) one shout that goes to ours in place of it.
struct Swap {
    uint32_t rva, size;
    uint64_t scent;
    place::Hook ours;
    uint32_t from = 0;
};
struct Clan {
    const char *switch_name, *what;
    std::span<const Swap> swaps;
};

bool lit(const char* name) { return hle::env_trimmed(name) != "0"; }

std::string put_in(uintptr_t base, const Swap& s) {
    if (s.from) {
        uint8_t old[5] = {0xE8};
        const int32_t far_off = int32_t(int64_t(s.rva) - int64_t(s.from) - 5);
        std::memcpy(old + 1, &far_off, 4);
        return place::call(base + s.from, old, s.ours);
    }
    // (Whole hide sniffed right before: head as it lies there is good as any.)
    uint8_t head[16];
    std::memcpy(head, reinterpret_cast<const void*>(base + s.rva), sizeof head);
    return place::replace(base, {.rva = s.rva, .entry = {head, sizeof head}, .rip_relative = {}}, s.ours);
}

void swap(uintptr_t base, const Clan& clan) {
    if (!lit(clan.switch_name)) return hle::log(Level::Info, TARGET, std::format("short sums: {}: the title's own ({}=0)", clan.what, clan.switch_name));
    for (const Swap& s : clan.swaps)
        if (s.size && scent(base + s.rva, s.size) != s.scent)
            return hle::log(Level::Warn, TARGET, std::format("short sums: {}: the title's own, other code at title+{:#x}", clan.what, s.rva));
    for (const Swap& s : clan.swaps)
        if (const std::string why = put_in(base, s); !why.empty())
            return hle::log(Level::Warn, TARGET, std::format("short sums: {}: stopped at title+{:#x}: {}", clan.what, s.from ? s.from : s.rva, why));
    hle::log(Level::Info, TARGET, std::format("short sums: {} ({} places)", clan.what, clan.swaps.size()));
}

// Loop amid big beast's own trick. Whole hide of each is sniffed, then its head becomes shout to ours and leap behind it.
struct Loop {
    uint32_t begin, end;
    uint64_t scent;
    std::vector<uint8_t> before;
    uintptr_t ours;
    std::vector<uint8_t> after;
};

void swap_loops(uintptr_t base, std::string_view what, std::span<const Loop> loops) {
    for (const Loop& l : loops)
        if (scent(base + l.begin, l.end - l.begin) != l.scent)
            return hle::log(Level::Warn, TARGET, std::format("short sums: {}: the title's own, other code at title+{:#x}", what, l.begin));
    for (const Loop& l : loops) {
        std::vector<uint8_t> code = l.before;
        code.insert(code.end(), {0x48, 0xB8});  // mov rax, ours
        for (int i = 0; i < 8; ++i) code.push_back(uint8_t(l.ours >> i * 8));
        code.insert(code.end(), {0xFF, 0xD0});  // call rax
        code.insert(code.end(), l.after.begin(), l.after.end());
        const uint32_t to = l.end - (l.begin + uint32_t(code.size()) + 5);
        code.push_back(0xE9);  // jmp behind loop
        for (int i = 0; i < 4; ++i) code.push_back(uint8_t(to >> i * 8));
        const auto* const at = reinterpret_cast<const uint8_t*>(base + l.begin);
        const std::vector<uint8_t> old(at, at + code.size());
        if (const std::string why = place::patch(base + l.begin, old, code); !why.empty())
            return hle::log(Level::Warn, TARGET, std::format("short sums: {}: stopped at title+{:#x}: {}", what, l.begin, why));
    }
    hle::log(Level::Info, TARGET, std::format("short sums: {} ({} loops)", what, loops.size()));
}

// Wide paws: eight at once, mul and add in one, and grunts for single pebbles.
bool wide_paws() {
    int r[4];
    __cpuid(r, 0);
    if (r[0] < 7) return false;
    __cpuid(r, 1);
    constexpr int FMA = 1 << 12, OSXSAVE = 1 << 27, AVX = 1 << 28;
    if ((r[2] & (FMA | OSXSAVE | AVX)) != (FMA | OSXSAVE | AVX) || (_xgetbv(0) & 6) != 6) return false;
    __cpuidex(r, 7, 0);
    constexpr int BMI1 = 1 << 3, AVX2 = 1 << 5, BMI2 = 1 << 8;
    return (r[1] & (BMI1 | AVX2 | BMI2)) == (BMI1 | AVX2 | BMI2);
}

}  // Namespace

void install(std::string_view blake3_hex, uintptr_t base) {
    if (!place::known_build(blake3_hex)) return;
    if (!wide_paws()) return hle::log(Level::Info, TARGET, "short sums: this processor has no AVX2; the title's own");
    tiles::begin(base);
    stages::begin(base);
    seen::begin(base);
    static const Swap CURVES[] = {{0x51bcb40, 374, 0xad61'8c33'78be'def4, &curves::length},
                                  {0x51bd050, 702, 0xf8cc'54ad'6202'871c, &curves::nearest},
                                  {0x51bcd80, 613, 0x1146'7dc4'e6d1'ffbb, &curves::nearest_drawn},
                                  {0x54a27d0, 647, 0x4885'60af'c8f3'7553, &curves::along}};
    static const Swap TILES[] = {{0x4de9760, 332, 0x4efe'6036'8833'8187, &tiles::put}};
    static const Swap WAITS[] = {{0x4e53ad0, 330, 0x4d73'464f'cd4a'537c, &waits::done}};
    static const Swap BALLS[] = {{0x54c03e0, 327, 0x245e'5781'0ed9'4c86, &balls::holding}};
    static const Swap KEYS[] = {{0x4f3c8c0, 825, 0x83a5'efda'cdb1'e344, &keys::at_time}};
    static const Swap STAGES[] = {{0x4e7eea0, 688, 0x5f20'4bf2'7508'6eff, &stages::done}, {0x4e7f170, 461, 0x2596'ae9a'6ec1'4ae0, &stages::release}};
    static const Swap LINES[] = {{0x4f2ab60, 1405, 0xb110'0251'e903'2131, &seen::lines}};
    static const Swap GRIDS[] = {{0x4efde00, 0, 0x0, &seen::grid_bounds, 0xa45c3},
                                 {0x4efde00, 0, 0x0, &seen::grid_bounds, 0xa52aa},
                                 {0x4e9a620, 0, 0x0, &seen::grid_touched, 0xa5be8},
                                 {0x4e9a620, 0, 0x0, &seen::grid_touched, 0xa5c44},
                                 {0x4e9a620, 0, 0x0, &seen::grid_touched, 0xa5cb9},
                                 {0x4e9a620, 0, 0x0, &seen::grid_touched, 0xa5d2e}};
    static const Swap WORLD[] = {{0x55ae100, 130, 0x0d09'123a'cd88'd51e, &world::give_all_back}};
    const Clan clans[] = {
        {"VICIOUS_STEP_G6", "the world table emptied, sixteen slots at a time, after a broken chain made anew", WORLD},
        {"VICIOUS_SHORT_CURVES", "curves, eight pieces at a time", CURVES},
        {"VICIOUS_SHORT_TILES", "the hiding picture's shapes put into its tiles", TILES},
        {"VICIOUS_SHORT_WAITS", "a finished job taken off the ones that waited for it", WAITS},
        {"VICIOUS_SHORT_BALLS", "the balls that hold a place, eight at a time", BALLS},
        {"VICIOUS_SHORT_KEYS", "what is between two keys of a motion, four tracks at a time", KEYS},
        {"VICIOUS_SHORT_STAGES", "a finished piece and who waited for it", STAGES},
        {"VICIOUS_SHORT_LINES", "what is in view, in one pass", LINES},
        {"VICIOUS_SHORT_GRIDS", "small plants wholly in view, without a look at each field", GRIDS},
    };
    // (VICIOUS_STEP_G2=0: just world table, all sums big beast's own.)
    const std::span<const Clan> all(clans);
    for (const Clan& clan : core::step_on("G2") ? all : all.first(1)) swap(base, clan);
    // Two amid title+0x4e53ef0, where hunt begins.
    const Loop starts[] = {
        // rcx is web, eax hunt: push rax, rcx, rdx, r8, r9; sub rsp, 0x28; mov edx, eax ... and all back
        {0x4e54025, 0x4e54135, 0xf02e'd4bb'e53f'e907,
         {0x50, 0x51, 0x52, 0x41, 0x50, 0x41, 0x51, 0x48, 0x83, 0xEC, 0x28, 0x89, 0xC2},
         reinterpret_cast<uintptr_t>(&waits::begin),
         {0x48, 0x83, 0xC4, 0x28, 0x41, 0x59, 0x41, 0x58, 0x5A, 0x59, 0x58}},
        // rcx = out, rdx = held lie there for big beast's own copy; behind it rcx = r14, rdx = r12, r8 = rbx, r9d = r13d,
        // rax = rdi, as he does himself
        {0x4e5421e, 0x4e545c8, 0x47d5'ef2f'ed28'7d2b, {},
         reinterpret_cast<uintptr_t>(&waits::join),
         {0x4C, 0x89, 0xF1, 0x4C, 0x89, 0xE2, 0x49, 0x89, 0xD8, 0x45, 0x89, 0xE9, 0x48, 0x89, 0xF8}}};
    if (core::step_on("G2") && lit("VICIOUS_SHORT_WAITS")) swap_loops(base, "a job that starts, and who is held", starts);
}

}  // Namespace vicious::app::titlesums

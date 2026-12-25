// The title's two upscaler masks: the surfaces whose picture moves by itself, so
// that the motion vectors do not say where it came from. Without them DLSS
// looks for the last frame of such a surface in the wrong place, and it leaves
// a trail.
//
// The title's upscaler object has a byte at +0x98 for them, which its
// constructor (title+0x56d9c20) clears and nothing sets. It is asked for 1 in
// three places: where the masks are made, where they are filled, and where they
// go into the upscaler's dispatch. The patches ask for 0 there.
//
// Filled by one pass right before each dispatch, from the depth, the stencil
// and the first of the surface pictures: the first mask is one half where the
// stencil's low three bits are 6, or where the surface is marked in its alpha
// (the bit of 32), and 0 elsewhere; the second is 0 all over. (Glass, smoke and
// rain are drawn later and are in none of the three.)
//
// Its groups are 16 pixels a side but stand 14 apart, the first at -1, and the
// title asks for a group each 16: an eighth of the picture at its right and
// lower edges would keep whatever the mask's memory held. The fourth patch asks
// for a group each 14: (size + 12) / 14, as a multiplication by 0x4925 / 2^18,
// exact up to 16384 pixels.
//
// The dispatch's other end is ours (cpp\gpu\present\dlss.cpp, pictures_for).
#include "app/upscalermasks.h"

#include <iterator>
#include <string>

#include "app/place.h"
#include "hle/common.h"

namespace vicious::app::upscalermasks {

namespace {

using hle::Level;

constexpr const char* TARGET = "vicious::upscalermasks";

// cmp byte ptr [rsi or rdi + 98h], 1 (then 0)
constexpr uint8_t ASKS_MADE[2][7] = {{0x80, 0xBE, 0x98, 0, 0, 0, 1}, {0x80, 0xBE, 0x98, 0, 0, 0, 0}};
constexpr uint8_t ASKS[2][7] = {{0x80, 0xBF, 0x98, 0, 0, 0, 1}, {0x80, 0xBF, 0x98, 0, 0, 0, 0}};
// The groups of the filling pass, the width in edx and the height in r8d
// (nothing reads eax after it, and rcx is the pass's list).
constexpr uint8_t GROUPS[2][35] = {
    {0x8D, 0x42, 0x0F,                          // lea eax, [rdx + 0Fh]
     0x83, 0xC2, 0x1E,                          // add edx, 1Eh
     0x41, 0x8D, 0x48, 0x0F,                    // lea ecx, [r8 + 0Fh]
     0x85, 0xC0,                                // test eax, eax
     0x0F, 0x49, 0xD0,                          // cmovns edx, eax
     0x41, 0x83, 0xC0, 0x1E,                    // add r8d, 1Eh
     0xC1, 0xFA, 0x04,                          // sar edx, 4
     0x85, 0xC9,                                // test ecx, ecx
     0x44, 0x0F, 0x49, 0xC1,                    // cmovns r8d, ecx
     0x4C, 0x89, 0xF9,                          // mov rcx, r15
     0x41, 0xC1, 0xF8, 0x04},                   // sar r8d, 4
    {0x83, 0xC2, 0x0C,                          // add edx, 12
     0x69, 0xD2, 0x25, 0x49, 0x00, 0x00,        // imul edx, edx, 4925h
     0xC1, 0xEA, 0x12,                          // shr edx, 18
     0x41, 0x83, 0xC0, 0x0C,                    // add r8d, 12
     0x45, 0x69, 0xC0, 0x25, 0x49, 0x00, 0x00,  // imul r8d, r8d, 4925h
     0x41, 0xC1, 0xE8, 0x12,                    // shr r8d, 18
     0x4C, 0x89, 0xF9,                          // mov rcx, r15
     0x0F, 0x1F, 0x44, 0x00, 0x00}};            // nop

struct Site {
    uintptr_t rva;
    place::Code old, now;
};
constexpr Site SITES[] = {
    {0x28F'094E, ASKS_MADE[0], ASKS_MADE[1]},  // made
    {0x28E'F77F, ASKS[0], ASKS[1]},            // filled
    {0x28E'FD4F, GROUPS[0], GROUPS[1]},        // to the edges
    {0x28F'003C, ASKS[0], ASKS[1]},            // handed over
};

}  // namespace

void install(uintptr_t base) {
    for (size_t i = 0; i < std::size(SITES); i++) {
        const std::string error = place::patch(base + SITES[i].rva, SITES[i].old, SITES[i].now);
        if (error.empty()) continue;
        // (All or none: a mask made and never filled holds anything.)
        while (i-- > 0) (void)place::patch(base + SITES[i].rva, SITES[i].now, SITES[i].old);
        hle::log(Level::Warn, TARGET, "upscaler masks: the title makes none, DLSS is not told which surfaces move by themselves (" + error + ")");
        return;
    }
    hle::log(Level::Info, TARGET, "upscaler masks: the title makes them, DLSS is told which surfaces move by themselves");
}

}  // namespace vicious::app::upscalermasks

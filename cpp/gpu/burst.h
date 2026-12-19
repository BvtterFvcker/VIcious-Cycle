// VICIOUS_BURST_LOG=1: what the extra draws of a burst are (a report only, no
// change of behaviour; off by default, then one cached load a draw).
//
// About every minute, for 5 to 25 s, the draws a frame roughly double, the
// layer's preparing and the title's tick grow with them. The frame line
// counts the draws but does not say which they are: here each draw is counted
// by its title pipeline and the set of targets it draws into, in a map of the
// recording thread's own (its lock is taken by that thread and once a frame by
// the present), and at each present the maps are added up.
//
// Frames under 1,500 draws (menus, loading, pause) are not play and are left
// out; 1 s of them is leaving play, and the first 3 s back are left out too.
// Play is light or heavy. The light reference is the 20th percentile of the
// draws of light frames over the last 150 s; heavy frames never feed it. Heavy
// starts when the draws stay over 1.4 times the reference for 0.5 s (a shorter
// run is a spike) and ends when they stay under 1.2 times it for 1 s. When
// heavy held most of the last 600 s of play (80%), the reference's floor is
// the 20th percentile of every play frame over that time, until heavy falls
// under half of it.
//
// Lines (target vicious_gpu::burst, info): when play is left and comes back;
// when heavy starts and every 2 s while it lasts, the frame's draws against
// the reference, by target class against their light average, and the 12
// pipelines-and-targets furthest above their light average; when heavy ends;
// a summary every 60 s.
#pragma once

#include <cstdint>
#include <memory>
#include <string>

namespace vicious::gpu::burst {

// The targets a key draws into, for its class: colour targets bound, the
// first colour target's size and the depth target's (0x0: none).
struct Shape {
    size_t colours = 0;
    uint32_t colour_w = 0, colour_h = 0;
    uint32_t depth_w = 0, depth_h = 0;
};

// What a key draws, said in the lines.
struct What {
    std::string program;
    std::string targets;
    Shape shape;
};

bool on();
// A draw with title pipeline `pipeline` into the targets numbered `key`: true
// if this thread has counted that key before (counted now); false, and the
// caller gives `drawn_new` its words.
bool drawn_known(size_t pipeline, uint64_t key);
void drawn_new(size_t pipeline, uint64_t key, What what);
// At the title's present: the frame's draws added up and compared.
void frame();

}  // namespace vicious::gpu::burst

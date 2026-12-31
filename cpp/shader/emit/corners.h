// Corners of triangle ray struck, as card's own maker tells them out of hut it built, with no twin of theirs beside it.
//
// NVIDIA's way: writes to nest that holds nothing, which its maker reads as asking and takes out (SLOT_TOLD). Asked
// for once card has proved it on triangle of known corners, seed for seed (gpu/rt/toldcorners.cpp); all other cards,
// and spells by hand, read twins in pond (sites::SLOT_POOL).
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "shader/emit/shader.h"

namespace vicious::shader::emit {

// Set before first spell is turned, and before its bone key is asked.
void set_corners_told();
bool corners_told();

// Nine floats of triangle asking `rq` struck, corner by corner in order of its indices.
std::array<V, 9> told_corners(Shader& s, size_t block, V rq);

// Spell of one finger that throws one ray along +z from (0, 0, 0) at hut t<sites::SLOT_RTAS>, and lays what it struck
// (1: triangle) and nine floats in u<sites::SLOT_POOL>.
std::vector<uint8_t> corners_trial();

}  // Namespace vicious::shader::emit

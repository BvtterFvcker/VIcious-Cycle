// DLSS 5, NVIDIA's neural rendering, over the picture DLSS just upscaled
// (neural.cpp). Opt-in: only with the player's own file.
#pragma once

#include <array>
#include <cstdint>
#include <mutex>
#include <string>

#include "gpu/present/ngx.h"

namespace vicious::gpu::present {

// What a DLSS evaluation read and wrote: host textures, borrowed, the output
// in the unordered access layout, the depth and the motion vectors as shaders
// read them.
struct NeuralInputs {
    void* output;
    void* depth;
    void* vectors;
    std::array<uint32_t, 2> size;          // the output's
    std::array<uint32_t, 2> render;        // the depth's part that holds the picture
    std::array<uint32_t, 2> vectors_size;  // the vectors' part
    std::array<float, 2> vectors_scale;
    bool depth_inverted;
    bool hdr;    // the output is linear HDR, not a 0 to 1 picture
    bool reset;  // the history starts anew
};

// The folder of the player's file (VICIOUS_DLSS5_DIR), one more that NGX looks
// for its models in; empty: not asked for.
const std::string& neural_folder();

// A DLSS evaluation was recorded into the host list `host` (its D3D12 list
// `list`): neural rendering behind it, over the same output. `lock` is the one
// NGX's calls go under, not held here. Whether anything was recorded: the list
// is then in a state of its own.
bool neural_record(const nvngx::Ngx& ngx, std::mutex& lock, const void* host, void* list, const NeuralInputs& in);

// For the settings menu: how it stands, empty where it is not asked for.
std::string neural_status();

}  // namespace vicious::gpu::present

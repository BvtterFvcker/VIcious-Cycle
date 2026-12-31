// The card memory of depth textures' colour twins, shared among them
// (twinroom.cpp).
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include <d3d12.h>

namespace vicious::gpu::memory {

// What one twin has of the shared memory: tiles mapped behind its reserved
// texture while its shaders may write it.
class TwinRoom {
public:
    ~TwinRoom();

private:
    friend std::shared_ptr<TwinRoom> twinroom_make(ID3D12Device*, const D3D12_RESOURCE_DESC&, bool, ID3D12Resource**);
    friend struct TwinRooms;
    struct Run {
        uint32_t heap = 0, at = 0, count = 0;  // tiles
    };
    ID3D12Resource* texture = nullptr;  // counted
    uint32_t tiles = 0, mips = 1, slices = 1;
    // Per subresource: the lists sent so far leave it to the shaders.
    std::vector<uint8_t> open;
    uint32_t opens = 0;
    std::vector<Run> runs;  // none: no memory
    bool wanted = false;
    uint64_t submission = 0;  // the last that used it
    uint64_t at_ms = 0;
};

// A barrier of a list that takes `sub` of the depth texture (the title's six
// words) into the unordered access layout, or out of it.
struct TwinTurn {
    std::shared_ptr<TwinRoom> room;
    std::array<uint32_t, 6> sub{};
    bool into = false;
};

// Twins of farness hide paintings chew cave together: of some three hundred few are scratched in one sunrise.
// VICIOUS_STEP_F9=0: nobody chews together. Fire spirit with no mosaic pieces: nobody too.
bool twinroom_on();
// Any sharer breathing?
bool twinroom_any();
// A twin of `desc` with no memory yet, its texture in `texture`; `open`: the
// title made its depth texture in the unordered access layout. Null where the
// card refuses: the twin has memory of its own.
std::shared_ptr<TwinRoom> twinroom_make(ID3D12Device* device, const D3D12_RESOURCE_DESC& desc, bool open,
                                        ID3D12Resource** texture);
// The turns of a list of submission `number`, in their order; then what they
// need is mapped ahead of the lists (under the submission lock).
void twinroom_turns(const std::vector<TwinTurn>& turns, uint64_t number);
void twinroom_send(uint64_t number);
// The shared memory's bytes.
uint64_t twinroom_bytes();

}  // namespace vicious::gpu::memory

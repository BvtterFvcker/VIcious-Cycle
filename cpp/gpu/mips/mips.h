// Streamed mip levels held on the card only, under handles.
//
// The title's mip streaming kept the address of a range of its memory in a
// texture's memory field (+0x18) and in a job entry, read the levels' bytes
// into that range and made its views at the address. The front end replaces
// those functions and asks this module for a handle where they asked the
// pager for a range: the levels' bytes pass through a buffer of ours for the
// time of their read, are detiled into upload memory and copied into a host
// texture, and the title's views of the texture are host views of the
// handle's texture.
//
// A handle stands for one range of the title's: a level set read whole into
// a range of its own (`Kind::Whole`, one handle per load), or a texture's
// in-place memory from its first in-place residency to its release
// (`Kind::InPlace`: the handle stays while the level set changes under it).
// A third kind is a loaded texture's handle, from its place to its release:
// its bytes come with the place and are detiled there.
//
// Every call may come from any thread and takes no lock of the title's.
// One lock covers the handles, their buffers and the kept textures; it is
// taken before the queue of ops and the texture registry's lock, never under
// either.
//
// Handles: bit 62, a generation of 16 bits (bits 24-39) and an index of 24
// bits (bits 0-23). An index goes back to the end of a queue at its
// handle's release and its generation moves on (never to 0), so a handle
// used after its release names no record (counted).
#pragma once

#include <windows.h>

#include <d3d12.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

#include "bridge/gpumips.h"
#include "gpu/resource/texevents.h"

namespace vicious::gpu::mips {

using resource::Com;

// The module's log target.
constexpr std::string_view TARGET = "vicious_gpu::mips";

// The bit every handle has set and no address has.
constexpr uint64_t HANDLE = VICIOUS_GPU_MIPS_HANDLE;

// Whether `value`, read where the title keeps a texture's memory, is a
// handle (ours or not: the calls count one they do not know).
constexpr bool is_handle(uint64_t value) { return (value & HANDLE) != 0; }

// A host texture as the handle table holds it: the registry's texture,
// shared by the table's holders (a change, a record, the kept store, a
// queued op). The make-ahead worker holds it weakly: once no holder of the
// table is left, the worker leaves it alone.
struct MipTexture {
    resource::TexHostedRef hosted;
    // The heap its texture is placed in and the bytes of its piece there,
    // once looked up (move.cpp, under the table's lock).
    mutable void* heap = nullptr;
    mutable uint64_t heap_bytes = 0;
    mutable bool heap_known = false;
};
using MipTextureRef = std::shared_ptr<const MipTexture>;

// What a drain puts on the queue for the handles, in the order queued.
enum class OpKind : uint32_t {
    // Detiled levels into a change's texture: per subresource, the
    // footprint of its bytes in `buffer`.
    Upload = VICIOUS_GPU_MIPS_UPLOAD,
    // Levels a change keeps, from the texture the handle showed into the
    // change's: (source subresource, destination subresource).
    Copy = VICIOUS_GPU_MIPS_COPY,
    // `into` is the handle's texture from now on: the copies before this go
    // ahead of the submission whose drain has it, and the slots showing the
    // handle are made again after them.
    Shows = VICIOUS_GPU_MIPS_SHOWS,
};

// An op as the drain takes it: the registry's textures, a reference each
// (the table's own holds of them go as the ops are taken).
struct Op {
    OpKind kind = OpKind::Upload;
    resource::TexHostedRef into;
    resource::TexHostedRef from;
    Com<ID3D12Resource> buffer;
    std::vector<std::pair<uint32_t, D3D12_PLACED_SUBRESOURCE_FOOTPRINT>> copies;
    std::vector<std::pair<uint32_t, uint32_t>> subresources;
    uint64_t handle = 0;
};

// What goes ahead of the submission about to start, in order, and how many ops
// wait for a later one (turn.h). `make` makes textures: those of `now` in any
// case, those of `fitting` where the heaps there are have room.
struct Taken {
    std::vector<Op> ops;
    size_t waiting = 0;
};
using Textures = std::vector<resource::TexHosted*>;
using Make = std::function<void(const Textures& now, const Textures& fitting)>;
Taken take(const Make& make);
// The kept textures' look at the card's memory, at each frame's first
// submission; what it took, in microseconds (all 0 at the others).
struct LookTimes {
    uint64_t lock_us = 0, figures_us = 0, drop_us = 0;
    size_t kept = 0, dropped = 0;
};
LookTimes submission();
// The drain sent the uploads queued ahead of `handle`'s exchange: a loaded
// handle's levels are read on the card from here on, and its upload memory
// goes.
void sent(uint64_t handle);
// The drain made `n` slots showing a handle again.
void remade(uint64_t n);

// The title's view of a handle: `resource` (14 words) the texture's
// description, `desc` (16 words) the view's with the handle where the
// address was (words 10 and 11), written at `slot` (0: none).
void view_of(const uint32_t* resource, const uint32_t* desc, uint64_t slot);

// The answer to a resource object asked for at a handle (device method
// 0x428): a mip handle or one not known (success with no object), a loaded
// handle (an object whose texture is this one, in this resting state), or
// refused (said).
struct AtHandle {
    enum class Is { Mip, Loaded, Refused } is = Is::Mip;
    Com<ID3D12Resource> texture;
    uint32_t rest = 0;
};
// An object of description `words` (14) in initial layout `layout` asked
// for at `handle`. At a loaded handle the object names the handle from here
// until `object_gone` (also when its texture cannot be made: then it is
// gone here).
AtHandle object_asked(uint64_t handle, const uint32_t* words, uint32_t layout);
// The layer's object at loaded handle `handle` is gone.
void object_gone(uint64_t handle);
// The title mapped the layer's object at loaded handle `handle`.
void object_mapped(uint64_t handle);
// A texture view (`view`) or object of description `desc` (14 words) at
// `address` in the streaming arena.
void arena_texture(uint64_t address, bool view, const uint32_t* desc);

// The periodic line, beside the allocator's.
void line(double frames);

}  // namespace vicious::gpu::mips

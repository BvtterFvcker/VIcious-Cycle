// The mip handles' C names (bridge/gpumips.h): what the front end and the
// C++ modules of other libraries call (the
// memory lines, the pager, the placed chunks, the storage queue, the
// make-ahead worker, the resource objects, the descriptors).
#include "gpu/mips/table.h"

#include <algorithm>
#include <cstring>
#include <format>

static_assert(sizeof(vicious_gpu_mips_range) == 112 && sizeof(vicious_gpu_mips_loaded) == 80 &&
              sizeof(vicious_gpu_mips_image) == 40);

namespace {

using namespace vicious::gpu::mips;

Range range_of(const vicious_gpu_mips_range& c) {
    Range r;
    r.kind = c.kind == VICIOUS_GPU_MIPS_IN_PLACE ? Kind::InPlace : Kind::Whole;
    r.texinfo = c.texinfo;
    r.class_key = c.class_key;
    std::copy_n(c.desc, r.desc.size(), r.desc.begin());
    r.first = c.first;
    r.size = c.size;
    r.cpu_read = c.cpu_read != 0;
    r.shifted = c.shifted != 0;
    if (c.has_content) r.content = Content{c.content_path, c.content_index};
    if (c.has_slot) r.slot = TitleSlot{c.slot_index, c.slot_entries};
    return r;
}

// An image handed to the caller's sink for the call.
int32_t give(const std::optional<CpuImage>& image, vicious_gpu_mips_image_sink sink, void* ctx) {
    if (!image) return 0;
    vicious_gpu_mips_image out{};
    out.bytes = image->bytes ? image->bytes->data() : nullptr;
    out.len = image->bytes ? image->bytes->size() : 0;
    out.width = image->width;
    out.height = image->height;
    out.depth = image->depth;
    out.row_bytes = image->row_bytes;
    out.rows = image->rows;
    sink(ctx, &out);
    return 1;
}

std::vector<std::pair<size_t, size_t>> chunks_of(const size_t* chunks, size_t n) {
    std::vector<std::pair<size_t, size_t>> out(n);
    for (size_t i = 0; i < n; i++) out[i] = {chunks[2 * i], chunks[2 * i + 1]};
    return out;
}

}  // namespace

extern "C" {

// ---- the front end's calls ----

void vicious_gpu_mips_order_signals(size_t base, size_t slots_rva, int32_t has_hooks, size_t hook_slots,
                                    size_t starved, size_t pressure) {
    std::optional<std::array<size_t, 3>> hooks;
    if (has_hooks != 0) hooks = std::array<size_t, 3>{hook_slots, starved, pressure};
    order::signals(base, slots_rva, hooks);
}

uint64_t vicious_gpu_mips_hand_out(const vicious_gpu_mips_range* range) { return hand_out(range_of(*range)); }

void vicious_gpu_mips_set_levels(uint64_t handle, uint32_t first) { set_levels(handle, first); }

int32_t vicious_gpu_mips_wants_reads(uint64_t handle) { return wants_reads(handle) ? 1 : 0; }

void vicious_gpu_mips_not_read(uint64_t len) { not_read(len); }

uint8_t* vicious_gpu_mips_read_into(uint64_t handle, uint64_t offset, uint64_t len) {
    return read_into(handle, offset, len);
}

void vicious_gpu_mips_issued(uint64_t handle) { issued(handle); }

int32_t vicious_gpu_mips_reads_pending(uint64_t handle) { return reads_pending(handle) ? 1 : 0; }

void vicious_gpu_mips_release(uint64_t handle) { release(handle); }

void vicious_gpu_mips_view(const uint32_t* resource, const uint32_t* desc, uint64_t slot) {
    if (!resource || !desc) {
        premise(UNKNOWN, [] { return std::string("a view of a handle with no description"); });
        return;
    }
    // The caller's descriptions, copied for the call (read unaligned).
    uint32_t r[14], d[16];
    std::memcpy(r, resource, sizeof r);
    std::memcpy(d, desc, sizeof d);
    view_of(r, d, slot, false);
}

int32_t vicious_gpu_mips_cpu_image(uint64_t handle, vicious_gpu_mips_image_sink sink, void* ctx) {
    return give(cpu_image(handle), sink, ctx);
}

uint64_t vicious_gpu_mips_hand_out_loaded(const vicious_gpu_mips_loaded* loaded) {
    Loaded l;
    l.texture = loaded->texture;
    std::copy_n(loaded->desc, l.desc.size(), l.desc.begin());
    l.memory = loaded->memory;
    l.size = loaded->size;
    return hand_out_loaded(l);
}

int32_t vicious_gpu_mips_is_loaded(uint64_t handle) { return is_loaded(handle) ? 1 : 0; }

void vicious_gpu_mips_field_names(uint64_t handle, int32_t names) { field_names(handle, names != 0); }

int32_t vicious_gpu_mips_level_image(uint64_t handle, uint32_t level, vicious_gpu_mips_image_sink sink, void* ctx) {
    return give(level_image(handle, level), sink, ctx);
}

int32_t vicious_gpu_mips_memory_start(uint64_t handle, size_t len, vicious_gpu_mips_bytes_sink sink, void* ctx) {
    const std::optional<std::vector<uint8_t>> bytes = memory_start(handle, len);
    if (!bytes) return 0;
    sink(ctx, bytes->data(), bytes->size());
    return 1;
}

// ---- the other modules' calls ----

uint64_t vicious_gpu_mips_given_up_bytes(void) { return given_up_bytes(); }

void vicious_gpu_mips_given_up(uint64_t discarded, uint64_t reset, uint64_t refused) {
    given_up(discarded, reset, refused);
}

int32_t vicious_gpu_mips_kept(int32_t now_only, uint64_t* bytes) {
    const std::optional<uint64_t> kept = now_only != 0 ? kept_bytes_now() : std::optional<uint64_t>(kept_bytes());
    if (!kept) return 0;
    *bytes = *kept;
    return 1;
}

void vicious_gpu_mips_placed_pages(const size_t* chunks, size_t n, void (*sink)(void* ctx, size_t a, size_t b),
                                   void* ctx) {
    for (const auto& [a, b] : placed_pages(chunks_of(chunks, n))) sink(ctx, a, b);
}

void vicious_gpu_mips_placed_arena_textures(const size_t* chunks, size_t n) {
    placed_arena_textures(chunks_of(chunks, n));
}

int32_t vicious_gpu_mips_destination(uintptr_t at, size_t len, void** hold) {
    *hold = nullptr;
    std::optional<Hold> h;
    switch (destination(size_t(at), len, h)) {
        case Into::Title:
            return 0;
        case Into::Buffer:
            // Ours until the caller gives it back once (landed or dropped).
            *hold = new Hold(std::move(*h));
            return 1;
        case Into::Refused:
            break;
    }
    return 2;
}

void vicious_gpu_mips_landed(void* hold, int32_t ok) {
    std::unique_ptr<Hold> h(static_cast<Hold*>(hold));
    if (h) landed(std::move(*h), ok != 0);
}

void vicious_gpu_mips_drop(void* hold) { delete static_cast<Hold*>(hold); }

int32_t vicious_gpu_mips_ahead_run(void* job) {
    std::unique_ptr<std::weak_ptr<const MipTexture>> weak(static_cast<std::weak_ptr<const MipTexture>*>(job));
    if (!weak) return 0;
    const MipTextureRef h = weak->lock();
    if (!h) return 0;
    if (h->hosted->made() || h->hosted->unmade()) return 1;
    h->hosted->make_ahead();
    return 2;
}

void vicious_gpu_mips_ahead_drop(void* job) { delete static_cast<std::weak_ptr<const MipTexture>*>(job); }

int32_t vicious_gpu_mips_object_asked(uint64_t handle, const uint32_t* words, uint32_t layout, void** texture,
                                      uint32_t* rest) {
    AtHandle at = object_asked(handle, words, layout);
    switch (at.is) {
        case AtHandle::Is::Mip:
            return 0;
        case AtHandle::Is::Refused:
            return 1;
        case AtHandle::Is::Loaded:
            *texture = at.texture.detach();
            *rest = at.rest;
            return 2;
    }
    return 0;
}

void vicious_gpu_mips_object_gone(uint64_t handle) { object_gone(handle); }

void vicious_gpu_mips_object_mapped(uint64_t handle) { object_mapped(handle); }

void vicious_gpu_mips_arena_texture(uint64_t address, int32_t view, const uint32_t* desc) {
    arena_texture(address, view != 0, desc);
}

void vicious_gpu_mips_view_of(const uint32_t* resource, const uint32_t* desc, uint64_t slot, int32_t via_device) {
    view_of(resource, desc, slot, via_device != 0);
}

}  // extern "C"

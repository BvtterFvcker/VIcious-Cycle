// The loaded handles: a loaded texture at its place (`tex_init_loaded_q`,
// replaced whole in the front end) handed out with its texture complete at
// once, the objects the layer makes at such a handle, its levels read back
// for the title's CPU readers, and the pages of its bytes the place gives
// up to the system.
#include "gpu/mips/table.h"

#include <algorithm>
#include <cstring>
#include <format>
#include <set>
#include <tuple>

#include <smmintrin.h>

#include "bridge/gpuhost.h"
#include "bridge/gpumem.h"
#include "bridge/gpurender.h"

namespace vicious::gpu::mips {

namespace {

// The loaded textures handed out on this thread since its last place ended
// (`placed_pages`): handle, memory, bytes.
thread_local std::vector<std::tuple<uint64_t, size_t, size_t>> t_notes;

// How many distinct textures in a resource's chunk `in_chunk` says.
constexpr size_t ARENA_SAID = 64;
std::mutex g_arena_seen_lock;
std::set<std::pair<bool, Words>>& arena_seen() {
    static auto* seen = new std::set<std::pair<bool, Words>>();
    return *seen;
}

// The arena textures a thread notes at most until its next place ends: the
// oldest go first (a thread that never places, a view writer, holds no
// more).
constexpr size_t ARENA_NOTED = 256;
// The arena textures not in a placed chunk made on this thread since its
// last place ended (`arena_texture`): address, view, description.
thread_local std::deque<std::tuple<uint64_t, bool, Words>> t_arena_notes;

// Bytes of loaded textures' pages given up since the start (`given_up`), in
// every build.
std::atomic<uint64_t> g_given_up{0};

uint64_t next_multiple(uint64_t value, uint64_t of) { return (value + of - 1) / of * of; }

MipTextureRef for_loaded(const TexShape& shape) {
    resource::TexHosted* made = resource::TexHosted::make(shape, resource::TEX_MIP_HANDLE, true);
    if (!made) return nullptr;
    return std::make_shared<const MipTexture>(MipTexture{resource::TexHostedRef(made)});
}

// A texture of the title's in a resource's chunk (`arena_texture`). Beside
// the premise's count, each kind and description is said the first time it
// is seen, so a run names what the title makes there (the first ARENA_SAID
// of them).
void in_chunk(uint64_t address, bool view, const Words& desc) {
    const char* kind = view ? "view" : "object";
    premise(ARENA, [&] {
        return std::format("a texture {} at {:#x}, in a resource's chunk, of description {}", kind, address,
                           words_text(desc.data(), desc.size()));
    });
    std::lock_guard g(g_arena_seen_lock);
    auto& seen = arena_seen();
    if (seen.size() < ARENA_SAID && seen.insert({view, desc}).second) {
        logf(Level::Debug, TARGET,
             "mip handles: a texture {} in a resource's chunk of a description not seen there before (number {} of "
             "at most {} said): at {:#x}, description {}",
             kind, seen.size(), ARENA_SAID, address, words_text(desc.data(), desc.size()));
    }
}

// A level's subresources, one per slice, and their footprints packed in a
// read-back buffer of `total` bytes; the rows of each depth slice of a
// subresource and the bytes of a row with no padding; the level's size.
struct Plan {
    std::vector<std::pair<uint32_t, D3D12_PLACED_SUBRESOURCE_FOOTPRINT>> parts;
    uint64_t total = 0;
    uint32_t rows = 0;
    uint32_t row_bytes = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t depth = 0;

    CpuImage image(std::vector<uint8_t> bytes) const {
        return CpuImage{std::make_shared<const std::vector<uint8_t>>(std::move(bytes)), width, height, depth, row_bytes,
                        rows};
    }
};

// The plan of title level `level` of `hosted` (of `shape`).
std::optional<Plan> plan_of(const TexShape& shape, const MipTexture& hosted, uint32_t level) {
    ID3D12Device* device = resource::host_device();
    if (!device) return std::nullopt;
    const D3D12_RESOURCE_DESC& d = hosted.hosted->desc;
    const bool three_d = d.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D;
    const uint32_t slices = three_d ? 1 : std::max<uint32_t>(d.DepthOrArraySize, 1);
    const uint32_t base = shape.base;
    Plan p;
    p.parts.reserve(slices);
    UINT rows = 0;
    UINT64 row_bytes = 0;
    for (uint32_t slice = 0; slice < slices; slice++) {
        const auto sub = subresource(shape, hosted, level, slice);
        if (!sub) return std::nullopt;
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT f{};
        UINT64 bytes = 0;
        p.total = next_multiple(p.total, PLACEMENT);
        device->GetCopyableFootprints(&d, *sub, 1, p.total, &f, &rows, &row_bytes, &bytes);
        if (bytes == UINT64_MAX || bytes == 0) return std::nullopt;
        p.total += bytes;
        p.parts.emplace_back(*sub, f);
    }
    if (level < base) return std::nullopt;
    const uint32_t host_level = level - base;
    p.depth = three_d ? std::max<uint32_t>(uint32_t(d.DepthOrArraySize) >> host_level, 1) : slices;
    p.rows = rows;
    if (row_bytes > UINT32_MAX) return std::nullopt;
    p.row_bytes = uint32_t(row_bytes);
    const uint64_t width = std::max<uint64_t>(d.Width >> host_level, 1);
    if (width > UINT32_MAX) return std::nullopt;
    p.width = uint32_t(width);
    p.height = std::max<uint32_t>(d.Height >> host_level, 1);
    return p;
}

// VICIOUS_MIP_STREAM_READS (on unless `0`): a level read from its upload
// memory, which the CPU maps write-combined (where ordinary reads can block
// for tens of milliseconds), is read with streaming loads 16 bytes at a time
// where a row starts on 16 bytes; the rest as before.
bool stream_reads_on() {
    static const bool on = [] {
        const bool v = env("VICIOUS_MIP_STREAM_READS") != "0";
        logf(Level::Info, TARGET,
             "mip handles: levels read from upload memory not sent yet use streaming loads (VICIOUS_MIP_STREAM_READS) "
             "on={}",
             v);
        return v;
    }();
    return on;
}

// `len` bytes from write-combined `from` to `to`: streaming loads where
// `from` is on 16 bytes.
void stream_copy(uint8_t* to, const uint8_t* from, size_t len) {
    size_t i = 0;
    if ((uintptr_t(from) & 15) == 0) {
        for (; i + 64 <= len; i += 64) {
            const __m128i a = _mm_stream_load_si128(reinterpret_cast<const __m128i*>(from + i));
            const __m128i b = _mm_stream_load_si128(reinterpret_cast<const __m128i*>(from + i + 16));
            const __m128i c = _mm_stream_load_si128(reinterpret_cast<const __m128i*>(from + i + 32));
            const __m128i d = _mm_stream_load_si128(reinterpret_cast<const __m128i*>(from + i + 48));
            _mm_storeu_si128(reinterpret_cast<__m128i*>(to + i), a);
            _mm_storeu_si128(reinterpret_cast<__m128i*>(to + i + 16), b);
            _mm_storeu_si128(reinterpret_cast<__m128i*>(to + i + 32), c);
            _mm_storeu_si128(reinterpret_cast<__m128i*>(to + i + 48), d);
        }
        for (; i + 16 <= len; i += 16)
            _mm_storeu_si128(reinterpret_cast<__m128i*>(to + i),
                             _mm_stream_load_si128(reinterpret_cast<const __m128i*>(from + i)));
    }
    if (i < len) std::memcpy(to + i, from + i, len - i);
}

// The pieces `parts` (footprints from `base`, which holds each) as one plain
// image: per piece, per depth slice, `rows` rows of `row_bytes`. `mapped`:
// `base` is upload memory (VICIOUS_MIP_STREAM_READS).
std::vector<uint8_t> tight(const uint8_t* base,
                           const std::vector<std::pair<uint32_t, D3D12_PLACED_SUBRESOURCE_FOOTPRINT>>& parts,
                           uint32_t rows, uint32_t row_bytes, bool mapped = false) {
    size_t all = 0;
    for (const auto& [_, f] : parts) all += size_t(f.Footprint.Depth) * rows * row_bytes;
    std::vector<uint8_t> out;
    if (mapped && stream_reads_on()) {
        out.resize(all);
        size_t at = 0;
        for (const auto& [_, f] : parts) {
            const size_t pitch = f.Footprint.RowPitch;
            for (size_t row = 0; row < size_t(f.Footprint.Depth) * rows; row++) {
                stream_copy(out.data() + at, base + size_t(f.Offset) + row * pitch, row_bytes);
                at += row_bytes;
            }
        }
        return out;
    }
    out.reserve(all);
    for (const auto& [_, f] : parts) {
        const size_t pitch = f.Footprint.RowPitch;
        for (size_t row = 0; row < size_t(f.Footprint.Depth) * rows; row++) {
            const uint8_t* from = base + size_t(f.Offset) + row * pitch;
            out.insert(out.end(), from, from + row_bytes);
        }
    }
    return out;
}

void bytes_into(void* ctx, const uint8_t* bytes, size_t len) {
    static_cast<std::vector<uint8_t>*>(ctx)->assign(bytes, bytes + len);
}

}  // namespace

// A handle for loaded texture `l`, its texture complete at once: the bytes
// at `l.memory` are detiled here, on the calling thread, into upload memory
// by the full layout of `l.desc` (the levels and places the texture events
// take for the description, `texevents_handle_shape`), and their upload is
// queued for the next submission's drain; the handle shows that texture
// from now on, and its level set never changes. The texture rests in the
// shader-read and copy-source states. Its range is noted for this thread's
// place (`placed_pages`). Never 0.
uint64_t hand_out_loaded(const Loaded& l) {
    VICIOUS_GPU_ZONE("mips: a loaded texture handed out");
    add(LOADED_HANDED, 1);
    const Words key = resource::resource_placed_desc_key(l.desc.data());
    const TexShape* shape = resource::texevents_handle_shape(key.data(), 0);
    const MipTextureRef hosted = shape ? for_loaded(*shape) : nullptr;
    const size_t texture = l.texture;
    Record record;
    record.range.kind = Kind::Whole;
    record.range.texinfo = l.texture;
    record.range.class_key = 0;
    record.range.desc = l.desc;
    record.range.first = 0;
    record.range.size = l.size;
    record.range.cpu_read = false;
    record.range.shifted = false;
    record.key = key;
    record.loaded = std::make_unique<Loading>();
    std::vector<QueuedOp> ops;
    if (shape && hosted && l.memory != 0 && l.size != 0) {
        // The texture's bytes, which the title's own constructor gave the
        // card as its memory: committed and readable, written by the storage
        // read before the place.
        const auto* bytes = reinterpret_cast<const uint8_t*>(l.memory);
        const vicious_tex_layout_t& layout = shape->layout.l();
        const uint32_t mips = layout.desc.mips;
        Detiled d = detile(*shape, hosted, {0, mips}, 0, bytes, size_t(l.size), false, nullptr, LOADED_BYTES, false);
        const uint32_t slices = layout.desc.dimension == VICIOUS_TEX_3D ? 1 : layout.slices;
        const size_t pieces = size_t(mips * slices);
        const size_t missing = pieces - std::min(d.done.size(), pieces);
        if (d.misplaced || missing > 0) {
            premise(PLACE, [&] {
                return std::format(
                    "loaded texture {:#x}: {} of its (level, slice) pieces are not in its {:#x} bytes where the layout "
                    "puts them (size {:#x}): not uploaded",
                    texture, missing, l.size, layout.size);
            });
        }
        if (d.upload && d.upload->kind == OpKind::Upload) {
            record.loaded->unsent = Unsent{d.upload->buffer, d.base, d.upload->copies};
        }
        if (d.upload) ops.push_back(std::move(*d.upload));
        QueuedOp shows;
        shows.kind = OpKind::Shows;
        shows.handle = 0;
        shows.into = hosted;
        ops.push_back(std::move(shows));
        record.shown = Shown{0, shape, hosted};
    } else {
        premise(PLACE, [&] {
            return std::format(
                "the layout library knows no console layout of loaded texture {:#x}'s description, or it has no "
                "bytes: it is not uploaded",
                texture);
        });
    }
    const uint64_t handle = with_mips([&](Mips& m) {
        const uint64_t handle = insert(m, std::move(record));
        if (handle == HANDLE) return handle;
        // The entry and the ops under the queue's lock, as at a change's
        // completion: a drain takes both or neither.
        if (shape && hosted && !ops.empty() && ops.back().kind == OpKind::Shows) {
            ops.back().handle = handle;
            std::lock_guard q(ops_lock());
            resource::texevents_handle_shows(handle, key.data(), 0, shape, hosted->hosted);
            auto& queued = ops_queue();
            for (QueuedOp& op : ops) queued.push_back(std::move(op));
        }
        return handle;
    });
    if (handle != HANDLE) t_notes.emplace_back(handle, l.memory, size_t(l.size));
    return handle;
}

// Whether `handle` is a loaded handle that lives.
bool is_loaded(uint64_t handle) {
    return with_mips([&](Mips& m) {
        size_t why = 0;
        const Record* r = record(m, handle, why);
        return r && r->loaded;
    });
}

// Whether the texture's memory field names loaded handle `handle`: true
// when `tex_create_d3d_resource` has returned and kept it there, false when
// it has not (it kept 0, or took a committed way) and from the replaced
// `tex_release`. The handle is released when neither the field nor an
// object of the layer's names it any more; one that nothing names when the
// front end first says is counted. Idempotent; a handle of the other kind,
// or one not known, is left alone.
void field_names(uint64_t handle, bool names) {
    with_mips([&](Mips& m) {
        size_t why = 0;
        Record* r = record(m, handle, why);
        if (!r || !r->loaded) return;
        Loading& l = *r->loaded;
        const bool first = !l.told;
        l.told = true;
        l.field = names;
        if (l.field || l.objects > 0) return;
        if (first) add(UNNAMED, 1);
        add(LOADED_RELEASED, 1);
        free_handle(m, handle);
    });
}

// An object of description `words` in initial layout `layout` (the title's
// barrier layout) asked for at `handle` (the resource objects' create at an
// address, device method 0x428). At a loaded handle the object names the
// handle from here until `object_gone` (also when its texture cannot be
// made: then it is gone here).
AtHandle object_asked(uint64_t handle, const uint32_t* words_in, uint32_t layout) {
    Words words{};
    std::copy_n(words_in, words.size(), words.begin());
    std::optional<AtHandle::Is> answer;
    const MipTextureRef hosted = with_mips([&](Mips& m) -> MipTextureRef {
        size_t why = 0;
        Record* r = record(m, handle, why);
        if (!r) {
            add(OBJECTS_ASKED, 1);
            premise(why, [&] { return std::format("a resource object asked for at {:#x}", handle); });
            answer = AtHandle::Is::Mip;
            return nullptr;
        }
        if (!r->loaded) {
            add(OBJECTS_ASKED, 1);
            answer = AtHandle::Is::Mip;
            return nullptr;
        }
        const size_t texinfo = r->range.texinfo;
        // The description's layout word (11) names how the memory at the
        // address is tiled. The title leaves it 0 where the place named one,
        // in the place's own tracked path (`tex_create_d3d_resource`, its
        // description made with no swizzle allowed, 0x14193E066) and in the
        // promotion of a placed texture (`tex_ensure_d3d_resource_at_address`
        // 0x1456F7FC0): the object is of the same texels, which the handle's
        // texture holds detiled, so a 0 there is the handle's own.
        Words asked = resource::resource_placed_desc_key(words.data());
        if (asked[11] == 0) asked[11] = r->key[11];
        if (asked != r->key) {
            premise(OTHER_DESC, [&] {
                return std::format(
                    "a resource object asked for at loaded handle {:#x} (texture {:#x}) with description {}, not the "
                    "handle's {}: refused",
                    handle, texinfo, words_text(words.data(), words.size()), words_text(r->key.data(), r->key.size()));
            });
            answer = AtHandle::Is::Refused;
            return nullptr;
        }
        // The layouts that write: render target, unordered access, depth
        // write, copy and resolve destination, and the queue-specific
        // unordered access and copy destination ones.
        constexpr uint32_t WRITES[9] = {2, 3, 4, 8, 10, 20, 23, 26, 29};
        if (std::find(std::begin(WRITES), std::end(WRITES), layout) != std::end(WRITES)) {
            premise(LAYOUT, [&] {
                return std::format(
                    "a resource object asked for at loaded handle {:#x} (texture {:#x}) in layout {}, which writes",
                    handle, texinfo, layout);
            });
        }
        if (!r->shown) {
            premise(PLACE, [&] {
                return std::format("a resource object asked for at loaded handle {:#x}, which has no texture: refused",
                                   handle);
            });
            answer = AtHandle::Is::Refused;
            return nullptr;
        }
        r->loaded->objects += 1;
        return r->shown->hosted;
    });
    if (answer) return AtHandle{*answer, {}, 0};
    // Made outside the handles' lock (the object names the handle already,
    // so it lives meanwhile).
    if (ID3D12Resource* texture = hosted->hosted->texture(resource::TexMaker::Slot)) {
        add(OBJECTS_MADE, 1);
        return AtHandle{AtHandle::Is::Loaded, Com<ID3D12Resource>::share(texture), uint32_t(hosted->hosted->rest)};
    }
    premise(PLACE, [&] {
        return std::format(
            "a resource object asked for at loaded handle {:#x}, whose texture the host did not make: refused", handle);
    });
    object_gone(handle);
    return AtHandle{AtHandle::Is::Refused, {}, 0};
}

// The layer's object at loaded handle `handle` is gone (the title's last
// Release landed, or the object was refused): it names the handle no more.
void object_gone(uint64_t handle) {
    with_mips([&](Mips& m) {
        size_t why = 0;
        Record* r = record(m, handle, why);
        if (!r || !r->loaded) return;
        Loading& l = *r->loaded;
        l.objects = l.objects > 0 ? l.objects - 1 : 0;
        if (!l.told || l.field || l.objects > 0) return;
        add(LOADED_RELEASED, 1);
        free_handle(m, handle);
    });
}

// The title mapped the layer's object at loaded handle `handle`: it is
// given the handle, which faults where it is used as an address.
void object_mapped(uint64_t handle) {
    premise(MAPPED, [&] {
        return std::format("the resource object at loaded handle {:#x} was mapped: given the handle", handle);
    });
}

// A texture view (`view`) or object of the title's, of description `desc`,
// at `address` in the streaming arena. A resource's texture there is a
// loaded texture, at its handle; the title's kind-3 external allocations
// are in the arena too and hold textures of their own at their address (the
// video planes, the composed sets, the render targets made in them), which
// no place covers. So the premise is broken by a texture in a resource's
// physical chunk: one already placed (a streamed final range), or one this
// thread's place is making, which is known only at its end
// (`placed_arena_textures`): the texture is noted for this thread until
// then.
void arena_texture(uint64_t address, bool view, const uint32_t* desc_in) {
    Words desc{};
    std::copy_n(desc_in, desc.size(), desc.begin());
    // Class 0: a streamed resource's physical chunk.
    if (vicious_gpu_finals_in_class(0, size_t(address)) != 0) {
        in_chunk(address, view, desc);
        return;
    }
    if (t_arena_notes.size() == ARENA_NOTED) t_arena_notes.pop_front();
    t_arena_notes.emplace_back(address, view, desc);
}

// At the end of a place on this thread (with the place's physical chunks):
// the arena textures noted on this thread since its last place that lie in
// one of them break the premise; the notes go, whatever they were.
void placed_arena_textures(const std::vector<std::pair<size_t, size_t>>& chunks) {
    std::deque<std::tuple<uint64_t, bool, Words>> notes;
    notes.swap(t_arena_notes);
    for (const auto& [address, view, desc] : notes) {
        const size_t at = size_t(address);
        const bool in = std::any_of(chunks.begin(), chunks.end(),
                                    [&](const auto& c) { return at >= c.first && at - c.first < c.second; });
        if (in) in_chunk(address, view, desc);
    }
}

// The drain sent the uploads queued ahead of `handle`'s exchange (after its
// list is on the graphics queue): a loaded handle's levels are read on the
// card from here on (`level_image`), and its upload memory goes.
void sent(uint64_t handle) {
    with_mips([&](Mips& m) {
        size_t why = 0;
        Record* r = record(m, handle, why);
        if (r && r->loaded) {
            r->loaded->unsent.reset();
            r->loaded->sent = true;
        }
    });
}

// A reader's plain image of title level `level` of loaded handle `handle`'s
// texture: tight rows (of blocks), slices in order. From its upload memory
// while the drain has not sent its upload; else copied on the card into a
// read-back buffer by a list of the layer's own on the graphics queue,
// behind the upload, with a fence of its own, which this thread waits for.
// The texture is in its resting state, which a copy reads, as no list moves
// a texture with no object. None, with the premise said: not a live loaded
// handle, a texture with a resource object (its state is the title's
// lists'), a level not held.
std::optional<CpuImage> level_image(uint64_t handle, uint32_t level) {
    VICIOUS_GPU_ZONE("mips: a loaded level's image");
    std::optional<CpuImage> image;
    MipTextureRef card;
    std::optional<Plan> card_plan;
    const bool got = with_mips([&](Mips& m) -> bool {
        size_t why = 0;
        Record* r = record(m, handle, why);
        if (!r) {
            premise(why, [&] { return std::format("level_image({:#x}, {})", handle, level); });
            return false;
        }
        const size_t texinfo = r->range.texinfo;
        if (!r->loaded) {
            premise(OTHER_KIND, [&] { return std::format("level_image({:#x}, {}) of a mip handle", handle, level); });
            return false;
        }
        const Loading& l = *r->loaded;
        if (l.objects > 0) {
            premise(READ_OBJECT, [&] {
                return std::format(
                    "level {} of loaded texture {:#x} (handle {:#x}) asked for: it has a resource object", level,
                    texinfo, handle);
            });
            return false;
        }
        if (!r->shown) {
            premise(NOT_READ, [&] {
                return std::format("level {} of loaded handle {:#x} asked for: it has no texture", level, handle);
            });
            return false;
        }
        const Shown shown = *r->shown;
        auto plan = plan_of(*shown.shape, *shown.hosted, level);
        if (!plan) {
            premise(NOT_READ, [&] {
                return std::format("level {} of loaded handle {:#x} asked for: it does not hold it", level, handle);
            });
            return false;
        }
        if (l.unsent) {
            const Unsent& u = *l.unsent;
            // Each piece where the detiling put it.
            std::vector<std::pair<uint32_t, D3D12_PLACED_SUBRESOURCE_FOOTPRINT>> at;
            at.reserve(plan->parts.size());
            for (const auto& [sub, _] : plan->parts) {
                auto c = std::find_if(u.copies.begin(), u.copies.end(), [&](const auto& c) { return c.first == sub; });
                if (c == u.copies.end()) {
                    premise(NOT_READ, [&] {
                        return std::format("level {} of loaded handle {:#x} asked for: subresource {} was not detiled",
                                           level, handle, sub);
                    });
                    return false;
                }
                at.emplace_back(sub, c->second);
            }
            // The upload memory's mapping holds each footprint (the buffer
            // is kept under the lock held here).
            image = plan->image(tight(u.base, at, plan->rows, plan->row_bytes, true));
            add(IMAGES_UPLOAD, 1);
            return true;
        }
        if (l.sent) {
            card = shown.hosted;
            card_plan = std::move(plan);
            return true;
        }
        premise(NOT_READ, [&] {
            return std::format("level {} of loaded handle {:#x} asked for: it had no upload memory", level, handle);
        });
        return false;
    });
    if (!got) return std::nullopt;
    if (image) return image;
    const Plan& plan = *card_plan;
    const auto began = std::chrono::steady_clock::now();
    std::vector<uint8_t> bytes;
    int32_t read = 0;
    if (ID3D12Resource* texture = card->hosted->made()) {
        std::vector<uint32_t> subs;
        std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> rows;
        subs.reserve(plan.parts.size());
        rows.reserve(plan.parts.size());
        for (const auto& [sub, f] : plan.parts) {
            subs.push_back(sub);
            rows.push_back(f);
        }
        read = vicious_gpu_hostdev_read_now(texture, subs.data(), rows.data(), plan.parts.size(), plan.total,
                                            &bytes_into, &bytes);
    }
    add(WAIT_US, uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() -
                                                                                 began)
                              .count()));
    if (read == 0) {
        premise(NOT_READ, [&] {
            return std::format("level {} of loaded handle {:#x} could not be read back from the card", level, handle);
        });
        return std::nullopt;
    }
    add(IMAGES_CARD, 1);
    // The read-back buffer's bytes hold each footprint.
    return plan.image(tight(bytes.data(), plan.parts, plan.rows, plan.row_bytes));
}

// The first `len` bytes of loaded handle `handle`'s memory as the title
// placed them (fewer where the texture is smaller), for title code that
// reads a texture's memory itself, with no layout object (the front end's
// `rows_from_memory`): the plain images (`level_image`) of the levels that
// begin there, each put back by the layout the bytes came in. What the
// layout leaves between levels is zero. None, with the premise said: not a
// live loaded handle, a level's image not to be had, a layout with no
// address for an element.
std::optional<std::vector<uint8_t>> memory_start(uint64_t handle, size_t len) {
    VICIOUS_GPU_ZONE("mips: a loaded texture's memory rebuilt");
    const std::optional<MipLayout> found = with_mips([&](Mips& m) -> std::optional<MipLayout> {
        size_t why = 0;
        const Record* r = record(m, handle, why);
        if (!r || !r->loaded || !r->shown) return std::nullopt;
        return layout_of(*r->shown->shape);
    });
    if (!found) {
        premise(NOT_READ, [&] {
            return std::format("the memory of loaded handle {:#x} asked for: it has no texture", handle);
        });
        return std::nullopt;
    }
    const MipLayout& layout = *found;
    const vicious_tex_layout_t& l = layout.l;
    len = std::min<size_t>(len, size_t(l.size));
    const bool three_d = l.desc.dimension == VICIOUS_TEX_3D;
    const uint32_t slices = three_d ? 1 : l.slices;
    std::vector<uint8_t> tiled(size_t(l.size), 0);
    const vicious_tex_view_t v = layout.view();
    for (uint32_t level = 0; level < std::min<uint32_t>(l.desc.mips, layout.levels()); level++) {
        std::optional<CpuImage> image;
        for (uint32_t slice = 0; slice < slices; slice++) {
            if (place(layout, level, slice).first >= uint64_t(len)) continue;
            if (!image) {
                image = level_image(handle, level);
                if (!image) return std::nullopt;
            }
            const CpuImage& i = *image;
            const size_t slice_bytes = size_t(i.row_bytes) * size_t(i.rows);
            const std::vector<uint8_t>& all = *i.bytes;
            const size_t from = three_d ? 0 : size_t(slice) * slice_bytes;
            // None: the image holds no such slice; else the walk's code.
            std::optional<int> put;
            if (from <= all.size()) {
                put = vicious_tex_walk(&v, all.data() + from, all.size() - from, tiled.data(), tiled.size(), level,
                                       slice, size_t(i.row_bytes), slice_bytes, 0);
            }
            if (put != VICIOUS_TEX_OK) {
                premise(NOT_READ, [&] {
                    const char* text = !put                               ? "None"
                                       : *put == VICIOUS_TEX_UNSUPPORTED ? "Some(Err(Unsupported))"
                                       : *put == VICIOUS_TEX_TOO_SMALL   ? "Some(Err(TooSmall))"
                                                                         : "Some(Err(Invalid))";
                    return std::format(
                        "the memory of loaded handle {:#x} asked for: level {} of slice {} is not put back by its "
                        "layout ({})",
                        handle, level, slice, text);
                });
                return std::nullopt;
            }
        }
    }
    tiled.resize(len);
    return tiled;
}

// At the end of a place on this thread (with the place's chunks, title
// addresses and bytes): the 4 KiB pages of the streaming arena that lie
// wholly inside the ranges of the loaded textures handed out on this thread
// since its last place, ranges that touch taken as one, sorted and apart. A
// range is taken only while its handle lives and when it lies inside one of
// the chunks and the arena; the thread's notes go here whatever they were.
std::vector<std::pair<size_t, size_t>> placed_pages(const std::vector<std::pair<size_t, size_t>>& chunks) {
    constexpr size_t SMALL = 4096;
    std::vector<std::tuple<uint64_t, size_t, size_t>> notes;
    notes.swap(t_notes);
    if (notes.empty()) return {};
    std::vector<bool> live;
    live.reserve(notes.size());
    with_mips([&](Mips& m) {
        for (const auto& [h, at, len] : notes) {
            size_t why = 0;
            const Record* r = record(m, h, why);
            live.push_back(r && r->loaded);
        }
    });
    std::vector<std::pair<size_t, size_t>> ranges;
    ranges.reserve(notes.size());
    for (size_t i = 0; i < notes.size(); i++) {
        const auto& [_, at, len] = notes[i];
        if (vicious_gpu_pager_in_arena(at, std::max<size_t>(len, 1)) == 0) {
            add(OUTSIDE_ARENA, 1);
            add(OUTSIDE_BYTES, uint64_t(len));
            continue;
        }
        const bool inside = std::any_of(chunks.begin(), chunks.end(), [&](const auto& c) {
            return at >= c.first && at + len <= c.first + c.second;
        });
        if (!live[i] || !inside) {
            add(NOTES_UNUSED, 1);
            continue;
        }
        ranges.emplace_back(at, at + len);
    }
    std::sort(ranges.begin(), ranges.end());
    std::vector<std::pair<size_t, size_t>> merged;
    merged.reserve(ranges.size());
    for (const auto& [a, b] : ranges) {
        if (!merged.empty() && a <= merged.back().second) {
            merged.back().second = std::max(merged.back().second, b);
        } else {
            merged.emplace_back(a, b);
        }
    }
    size_t noted = 0;
    for (const auto& [a, b] : merged) noted += b - a;
    std::vector<std::pair<size_t, size_t>> pages;
    size_t given = 0;
    for (const auto& [a0, b0] : merged) {
        const size_t a = (a0 + SMALL - 1) / SMALL * SMALL, b = b0 / SMALL * SMALL;
        if (a < b) {
            pages.emplace_back(a, b);
            given += b - a;
        }
    }
    add(SHARED_BYTES, uint64_t(noted - given));
    return pages;
}

// The pages `placed_pages` gave were given up to the system: `discarded`
// bytes by `DiscardVirtualMemory`, `reset` by `MEM_RESET`, `refused` by
// neither (said once).
void given_up(uint64_t discarded, uint64_t reset, uint64_t refused) {
    g_given_up.fetch_add(discarded + reset, RELAXED);
    add(DISCARDED_BYTES, discarded);
    add(RESET_BYTES, reset);
    if (refused > 0) {
        premise(NOT_GIVEN, [&] {
            return std::format("{:#x} bytes of loaded textures' pages the system would not take back", refused);
        });
    }
}

uint64_t given_up_bytes() { return g_given_up.load(RELAXED); }

}  // namespace vicious::gpu::mips

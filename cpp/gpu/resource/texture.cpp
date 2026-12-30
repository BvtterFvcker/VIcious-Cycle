// Host copies of the title's textures beside the statements that fill them
// (`vicious_gpu::texture`; `texevents`, `mips`): what the host
// GPU writes into them by a copy or resolve (`texture_host_written`), the
// copy that brings a view the title placed in another format up to date
// with the texture the host writes in its memory (`texture_alias`), and the
// detiling the statements use (`texture_detile_into`).
//
// A texture the title fills gets its bytes only at a statement of the
// title's or a copy on the card; until the first, its host copy holds
// zeros. Nothing reads title memory at a use. Diagnostics count a use of
// such a texture that neither has reached (`texture_used`).
#include "bridge/gpuhost.h"
#include "gpu/commands/barriers.h"
#include "gpu/resource/resource.h"
#include "gpu/resource/texevents.h"

#include <psapi.h>

#include <algorithm>
#include <format>
#include <map>
#include <unordered_map>

// The threads one large detile runs on (cpp\formats\texture.cpp).
extern "C" uint32_t vicious_tex_detile_threads(void);

namespace vicious::gpu::resource {

namespace {

// The buffer a texture the host writes is copied through into the texture
// of a view the title placed in its memory in another format
// (`texture_alias`): every level of every layer as each of the two formats
// lays it out for a copy (the same bytes: the texels are as wide), the
// written texture's layout first.
struct Through {
    Com<ID3D12Resource> buffer;
    std::vector<std::pair<D3D12_PLACED_SUBRESOURCE_FOOTPRINT, D3D12_PLACED_SUBRESOURCE_FOOTPRINT>> parts;
};

// The most levels times layers `texture_alias` copies (a cube of nine
// levels).
constexpr uint32_t ALIAS_PARTS = 54;

// The copy buffers of `texture_alias`, by the placed view's texture.
std::mutex through_lock;
std::unordered_map<size_t, std::shared_ptr<Through>> through_map;

#ifdef VICIOUS_DIAGNOSTICS
// Diagnostics: the title memory of textures the host copied into, by address: bytes and
// description words 4, 6, 7 and 8 (width, height, layers and levels,
// format), and the resource.
struct Written {
    uint64_t bytes;
    uint32_t width, height, layers_levels, format;
    size_t resource;
};
std::mutex written_lock;
std::map<uint64_t, Written> host_written_at;

// Diagnostics, since the last line and since the start: uses of a texture
// the title fills whose host copy no statement fed and no list wrote
// (`texture_used`).
std::atomic<uint64_t> unfed[2];
#endif

D3D12_RESOURCE_BARRIER transition(ID3D12Resource* resource, D3D12_RESOURCE_STATES before,
                                  D3D12_RESOURCE_STATES after) {
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
    b.Transition.pResource = resource;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = before;
    b.Transition.StateAfter = after;
    return b;
}

// `HostList::uses` for title texture `resource`, whose host copy is `host`.
bool list_uses(const void* list, const Object* resource, HostTexture* host, uint32_t wanted) {
    return vicious_gpu_hostlist_uses(list, resource, host, wanted) != 0;
}

// The text of a heap kind (`host::heap_kind`).
std::string heap_kind(ID3D12Resource* resource) {
    std::string out;
    vicious_gpu_host_heap_kind(
        resource,
        [](void* ctx, const uint8_t* text, size_t len) {
            static_cast<std::string*>(ctx)->assign(reinterpret_cast<const char*>(text), len);
        },
        &out);
    return out;
}

constexpr std::string_view HERE = __FILE__;

bool read_byte(size_t at) {
    uint8_t byte = 0;
    return vicious_gpu_titlemem_read_into(reinterpret_cast<const uint8_t*>(at), &byte, 1,
                                          reinterpret_cast<const uint8_t*>(HERE.data()), HERE.size(), __LINE__) != 0;
}

// The two questions below are not put to `VirtualQuery`, which answers with
// the length of the run of pages in the same state, found by walking the
// page tables to the run's end: 8.8 ms for one question in the title's 1.1
// GB block (round 6). Asked three or more times for each of 3,000 textures
// a frame, the walks took 208-264 ms a frame, and the submitting thread's
// write-watch askings waited behind them (one run: 8-22 askings a frame of
// 6-21 ms each, 46-172 ms).

// Of the kernel's pages that hold `[at, at + len)` (`len > 0`): how many can
// be read, and how many there are; with `all`, it stops at the first that
// cannot. One question to the kernel for up to 256 pages at once
// (`QueryWorkingSetEx`: the state of each page asked about, no walk); a page
// not in the working set may still be there (never touched, or trimmed),
// and a one-byte read through the kernel says. A page that is committed and
// may not be read counts as not there, which is what the callers ask for:
// they read or write the memory next.
std::pair<size_t, size_t> readable(size_t at, size_t len, bool all) {
    constexpr size_t KERNEL_PAGE = 4096;
    size_t last_byte = len - 1 > SIZE_MAX - at ? SIZE_MAX : at + (len - 1);
    size_t first = at / KERNEL_PAGE, last = last_byte / KERNEL_PAGE;
    size_t of = last - first + 1;
    size_t there = 0;
    PSAPI_WORKING_SET_EX_INFORMATION info[256] = {};
    size_t page = first;
    while (page <= last) {
        size_t n = std::min(last - page + 1, std::size(info));
        for (size_t i = 0; i < n; i++)
            info[i].VirtualAddress = reinterpret_cast<void*>((page + i) * KERNEL_PAGE);
        bool asked = K32QueryWorkingSetEx(GetCurrentProcess(), info,
                                          DWORD(n * sizeof(PSAPI_WORKING_SET_EX_INFORMATION))) != 0;
        for (size_t i = 0; i < n; i++) {
            // Bit 0 of the answer: the page is in the working set.
            bool valid = asked && (info[i].VirtualAttributes.Flags & 1) != 0;
            if (valid || read_byte((page + i) * KERNEL_PAGE)) {
                there += 1;
            } else if (all) {
                return {there, of};
            }
        }
        page += n;
    }
    return {there, of};
}

std::string dimension_name(uint32_t code) {
    switch (code) {
        case VICIOUS_TEX_1D: return "Tex1d";
        case VICIOUS_TEX_2D: return "Tex2d";
        default: return "Tex3d";
    }
}

// A layout's description as the log has it (`Desc { ... }`).
std::string layout_desc_text(const vicious_tex_desc_t& d) {
    return std::format(
        "Desc {{ dimension: {}, width: {}, height: {}, depth: {}, mips: {}, element_bytes: {}, block: {}, samples: {}, "
        "swizzle: Swizzle({}) }}",
        dimension_name(d.dimension), d.width, d.height, d.depth, d.mips, d.element_bytes, d.block, d.samples,
        d.swizzle);
}

const char* layout_error_name(int code) {
    switch (code) {
        case VICIOUS_TEX_UNSUPPORTED: return "Unsupported";
        case VICIOUS_TEX_TOO_SMALL: return "TooSmall";
        default: return "Invalid";
    }
}

}  // namespace

// Brings `placed`, the texture of a view the title placed in the memory of
// `source` in another format (`resource_alias_of`), up to date with what the
// host wrote to `source`: the texels of every level and layer are copied as
// they are, through a buffer (the host copies between two formats of one
// texel width in no other way). Recorded the first time the list reads the
// view and again whenever the list used `source` in another way since
// (wrote it). False if the copy cannot be made: the view shows what
// `placed`'s own host copy holds.
bool texture_alias(const void* list, ID3D12GraphicsCommandList* command_list, const Object* placed,
                   const Object* source) {
    constexpr uint32_t COPY_DEST = 0x400, COPY_SOURCE = 0x800;
    ID3D12Resource* const* to_slot = resource_host_resource(placed);
    ID3D12Resource* const* from_slot = resource_host_resource(source);
    if (!to_slot || !from_slot) return false;
    ID3D12Resource* to = *to_slot;
    ID3D12Resource* from = *from_slot;
    ID3D12Device* device = host_device();
    if (!device) return false;
    std::shared_ptr<Through> through;
    {
        std::lock_guard g(through_lock);
        auto found = through_map.find(reinterpret_cast<size_t>(placed));
        if (found != through_map.end()) {
            through = found->second;
        } else {
            D3D12_RESOURCE_DESC of_from = from->GetDesc(), of_to = to->GetDesc();
            // Levels times layers (a volume's slices are one part).
            auto count = [](const D3D12_RESOURCE_DESC& d) {
                uint32_t layers = d.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D ? 1u : uint32_t(d.DepthOrArraySize);
                return uint32_t(d.MipLevels) * layers;
            };
            uint32_t parts = count(of_from);
            if (parts == 0 || parts > ALIAS_PARTS || parts != count(of_to)) return false;
            std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> rows[2] = {
                std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT>(parts),
                std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT>(parts)};
            uint64_t bytes[2] = {0, 0};
            device->GetCopyableFootprints(&of_from, 0, parts, 0, rows[0].data(), nullptr, nullptr, &bytes[0]);
            device->GetCopyableFootprints(&of_to, 0, parts, 0, rows[1].data(), nullptr, nullptr, &bytes[1]);
            bool alike = true;
            for (uint32_t i = 0; i < parts; i++) {
                const auto &a = rows[0][i], &b = rows[1][i];
                const auto &fa = a.Footprint, &fb = b.Footprint;
                if (!(a.Offset == b.Offset && fa.Width == fb.Width && fa.Height == fb.Height &&
                      fa.Depth == fb.Depth && fa.RowPitch == fb.RowPitch)) {
                    alike = false;
                    break;
                }
            }
            if (bytes[0] == 0 || bytes[0] != bytes[1] || !alike) return false;
            Com<ID3D12Resource> buffer(static_cast<ID3D12Resource*>(vicious_gpu_host_uav_buffer(1, bytes[0])));
            if (!buffer) return false;
            name_host(buffer.get(), [&] {
                return std::format("alias copy {}x{} f{} to f{}", of_from.Width, of_from.Height, int(of_from.Format),
                                   int(of_to.Format));
            });
            logf(Level::Debug, TEXTURE_TARGET,
                 "alias copies: a view placed in the memory of a texture the host writes, in another format, is read "
                 "from that texture by a copy on the host view={} texture={} width={} height={} parts={} "
                 "written_as={} read_as={}",
                 static_cast<const void*>(placed), static_cast<const void*>(source), of_from.Width, of_from.Height,
                 parts, int(of_from.Format), int(of_to.Format));
            auto made = std::make_shared<Through>();
            made->buffer = std::move(buffer);
            made->parts.reserve(parts);
            for (uint32_t i = 0; i < parts; i++) made->parts.push_back({rows[0][i], rows[1][i]});
            through_map.insert({reinterpret_cast<size_t>(placed), made});
            through = std::move(made);
        }
    }
    bool first = vicious_gpu_list_first_use(list, reinterpret_cast<size_t>(placed)) != 0;
    // Copied at the list's first use of the view and again after a write of
    // the source in the list, whoever has read the source since.
    // The copy stands where the title reads the view: the source in a layout
    // shaders read it in, which holds a copy's read (`barriers`); the
    // view's own texture is one the title does not track, in the common
    // layout, which holds the copy's write.
    bool written = false;
    auto side = resource_host_side(source), own = resource_host_side(placed);
    if (side) list_uses(list, source, side->host.get(), COPY_SOURCE);
    if (side && own) written = vicious_gpu_hostlist_source_written(list, own->host.get(), side->host.get()) != 0;
    if (!first && !written) return true;
    // (`list::uses`.)
    if (own) list_uses(list, placed, own->host.get(), COPY_DEST);
    auto part = [](ID3D12Resource* texture, size_t index) {
        D3D12_TEXTURE_COPY_LOCATION l{};
        l.pResource = texture;
        l.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        l.SubresourceIndex = uint32_t(index);
        return l;
    };
    auto rows = [&](const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& row) {
        D3D12_TEXTURE_COPY_LOCATION l{};
        l.pResource = through->buffer.get();
        l.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        l.PlacedFootprint = row;
        return l;
    };
    const D3D12_RESOURCE_STATES common = D3D12_RESOURCE_STATE_COMMON, read = D3D12_RESOURCE_STATE_COPY_SOURCE,
                                write = D3D12_RESOURCE_STATE_COPY_DEST;
    formatviews_add(FormatCount::Copies, 1);
#ifdef VICIOUS_DIAGNOSTICS
    {
        std::string op = std::format("alias copy of {} into {}", static_cast<const void*>(source),
                                     static_cast<const void*>(placed));
        vicious_gpu_texture_note_op(list, op.data(), op.size());
    }
    // The timing run's slowest programs: what this copy moves.
    if (vicious_gpu_texture_timing_run() != 0) {
        static constexpr std::string_view OP = "alias copy";
        uint8_t key[512];
        size_t key_len = vicious_gpu_copystat_where_wanted(reinterpret_cast<const uint8_t*>(OP.data()), OP.size(),
                                                           key, sizeof key);
        if (key_len != SIZE_MAX) {
            auto side = [](ID3D12Resource* t) {
                D3D12_RESOURCE_DESC d = t->GetDesc();
                return std::format("{}x{}x{} mips {} f{} {}", d.Width, d.Height, d.DepthOrArraySize, d.MipLevels,
                                   int(d.Format), heap_kind(t));
            };
            uint64_t bytes = through->buffer->GetDesc().Width;
            std::string text = std::format(
                "from {} ({}) through a buffer of {:#x} bytes ({}) into {} ({}): two texture copies of {} parts, {}",
                static_cast<const void*>(source), side(from), bytes, heap_kind(through->buffer.get()),
                static_cast<const void*>(placed), side(to), through->parts.size(),
                first ? "the list's first read of the view" : "the source was used another way since the last copy");
            vicious_gpu_copystat_where_note(key, key_len, reinterpret_cast<const uint8_t*>(text.data()), text.size());
        }
    }
#endif
    // The view's own texture stays in the common layout: what read it ahead of
    // the copy is waited for, and what reads it next waits for the copy.
    using namespace commands;
    const Texture ahead[1] = {barriers_layer_whole(to, {SYNC_ALL_SHADING | SYNC_COPY, SYNC_COPY},
                                                   {ACCESS_SHADER_RESOURCE | ACCESS_COPY_DEST, ACCESS_COPY_DEST},
                                                   {LAYOUT_COMMON, LAYOUT_COMMON}, 0)};
    const Texture behind[1] = {barriers_layer_whole(to, {SYNC_COPY, SYNC_ALL_SHADING | SYNC_COPY},
                                                    {ACCESS_COPY_DEST, ACCESS_SHADER_RESOURCE | ACCESS_COPY_SOURCE},
                                                    {LAYOUT_COMMON, LAYOUT_COMMON}, 0)};
    // The buffer is as big as the footprints and rests in the common state
    // between copies.
    barriers_record_layer(command_list, nullptr, 0, ahead, 1);
    D3D12_RESOURCE_BARRIER to_write = transition(through->buffer.get(), common, write);
    command_list->ResourceBarrier(1, &to_write);
    for (size_t index = 0; index < through->parts.size(); index++) {
        D3D12_TEXTURE_COPY_LOCATION dst = rows(through->parts[index].first), src = part(from, index);
        command_list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    }
    D3D12_RESOURCE_BARRIER to_read = transition(through->buffer.get(), write, read);
    command_list->ResourceBarrier(1, &to_read);
    for (size_t index = 0; index < through->parts.size(); index++) {
        D3D12_TEXTURE_COPY_LOCATION dst = part(to, index), src = rows(through->parts[index].second);
        command_list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    }
    D3D12_RESOURCE_BARRIER to_rest = transition(through->buffer.get(), read, common);
    command_list->ResourceBarrier(1, &to_rest);
    barriers_record_layer(command_list, nullptr, 0, behind, 1);
    vicious_gpu_list_keep(list, through->buffer.get());
    return true;
}

// A host copy or resolve writes `resource`: its contents are on the host,
// not in title memory, which stays as it was (a flag on the resource,
// `resource_host_wrote`).
void texture_host_written(const Object* resource) {
    const bool fresh = resource_note_host_written(resource);
    if (fresh) texevents_object_copied(resource);
#ifdef VICIOUS_DIAGNOSTICS
    // Where its title memory is, for placed views the title reads that
    // memory through (`texture_placed_in_host_written`).
    if (!fresh) return;
    auto memory = resource_texture_memory(resource);
    if (!memory) return;
    auto [at, desc] = *memory;
    Words words = words_of_desc(desc);
    uint64_t bytes = resource_placed_bytes(words.data()).value_or(0);
    if (at && bytes > 0) {
        std::lock_guard g(written_lock);
        host_written_at.insert_or_assign(uint64_t(uintptr_t(at)), Written{bytes, words[4], words[6], words[7],
                                                                          words[8], reinterpret_cast<size_t>(resource)});
    }
#endif
}

#ifdef VICIOUS_DIAGNOSTICS
// A texture the title placed at `address` (description words `desc`) was
// made: says so (the first 200) if it lies in the memory of a texture the
// host copied into (`texture_host_written`). Its own host copy is not where
// the copy wrote: the copied texels are on the card in the other texture,
// and only `texture_alias` brings them to this view.
void texture_placed_in_host_written(uint64_t address, const uint32_t* desc) {
    std::optional<std::pair<uint64_t, Written>> hit;
    {
        std::lock_guard g(written_lock);
        auto it = host_written_at.upper_bound(address);
        if (it != host_written_at.begin()) {
            --it;
            if (address < it->first + it->second.bytes) hit = *it;
        }
    }
    if (!hit) return;
    auto [at, w] = *hit;
    static std::atomic<uint64_t> said{0};
    if (said.fetch_add(1, std::memory_order_relaxed) < 200)
        logf(Level::Debug, TEXTURE_TARGET,
             "placed textures: a view lies in the memory of a texture the host copied into: its own host copy holds "
             "none of what the copy wrote (the first 200) view_address={:#x} view_offset={} view_width={} "
             "view_height={} view_layers_levels={:#x} view_format={} copied_address={:#x} copied_bytes={} "
             "copied_width={} copied_height={} copied_layers_levels={:#x} copied_format={}",
             address, address - at, desc[4], desc[6], desc[7], desc[8], at, w.bytes, w.width, w.height,
             w.layers_levels, w.format);
}
#endif

// The title released a resource.
void texture_forget(size_t resource) {
#ifdef VICIOUS_DIAGNOSTICS
    // Its memory may be given to other textures now (one run: most of the
    // lines of `texture_placed_in_host_written` were views in memory a
    // released texture had held).
    {
        std::lock_guard g(written_lock);
        std::erase_if(host_written_at, [&](const auto& e) { return e.second.resource == resource; });
    }
#endif
    std::lock_guard g(through_lock);
    through_map.erase(resource);
}

// Diagnostics: a use of title texture `resource`, one the title fills
// (`texture_title_written`): a table's read, a copy's source, the
// upscaler's input (not the making of a slot). A host copy the title's
// events feed is counted by them (`texevents::serves`, with its
// check); one no statement fed and no list wrote holds zeros, and is
// counted here and named once per description (the first 64): what it is,
// how it came to be and whether the title's events reach it
// (`resource_describe_at`). A kind named here in the world is a kind of
// texture with no statement.
void texture_used(const Object* resource) {
#ifdef VICIOUS_DIAGNOSTICS
    if (texevents_serves(resource) || resource_host_wrote(resource)) return;
    for (auto& n : unfed) n.fetch_add(1, std::memory_order_relaxed);
    static std::mutex seen_lock;
    static std::vector<std::string> seen;
    auto memory = resource_texture_memory(resource);
    if (!memory) return;
    auto [at, d] = *memory;
    std::string shape = std::format("{}x{}x{}, {} levels, format {}", d.width, d.height,
                                    uint32_t(d.depth_or_array_size), uint32_t(d.mip_levels), d.format);
    {
        std::lock_guard g(seen_lock);
        if (seen.size() >= 64 || std::find(seen.begin(), seen.end(), shape) != seen.end()) return;
        seen.push_back(shape);
    }
    logf(Level::Debug, TEXTURE_TARGET,
         "a texture used before any statement of the title's or copy on the card reached it, of a description not "
         "named yet: {} frame={} address={:#x} texture={}",
         shape, vicious_gpu_frame_count, reinterpret_cast<size_t>(at),
         resource_describe_at(uint64_t(uintptr_t(at)), resource));
#else
    (void)resource;
#endif
}

// Diagnostics: the line of `texture_used`, per frame since the last.
void texture_unfed_line(double frames) {
#ifdef VICIOUS_DIAGNOSTICS
    uint64_t lately = unfed[0].exchange(0, std::memory_order_relaxed);
    logf(Level::Debug, TEXTURE_TARGET,
         "  textures used before any statement of the title's or copy on the card reached them (a table's read, a "
         "copy's source, the upscaler's input; their host copies hold zeros) per frame: {:.2f}, since the start {}",
         double(lately) / frames, unfed[1].load(std::memory_order_relaxed));
#else
    (void)frames;
#endif
}

// Whether a host texture's contents are the title's to state (it fills
// them itself): a texture the host GPU does not render to or write.
bool texture_title_written(ID3D12Resource* texture) {
    constexpr uint32_t TARGET_DEPTH_UNORDERED = 0x7;
    return (uint32_t(texture->GetDesc().Flags) & TARGET_DEPTH_UNORDERED) == 0;
}

// Detiles the subresources `parts` of a texture laid out as `view` from
// `tiled` (its memory from the start, at least as far as the levels named
// reach) into upload memory at `data`. False if one could not be detiled
// (said once).
bool texture_detile_into(const vicious_tex_view_t* view, const uint8_t* tiled, size_t tiled_len, uint8_t* data,
                         const TexturePart* parts, size_t n) {
    VICIOUS_GPU_ZONE("texture: detile");
    // VICIOUS_DETILE_THREADS (cpp\formats\texture.cpp): said once, at the
    // first detile.
    static std::once_flag said_threads;
    std::call_once(said_threads, [] {
        const uint32_t threads = vicious_tex_detile_threads();
        logf(Level::Info, TEXTURE_TARGET,
             "texture: mips of 16 MB and up detiled in bands on {} threads (VICIOUS_DETILE_THREADS) on={}", threads,
             threads > 1);
    });
    for (size_t i = 0; i < n; i++) {
        const TexturePart& p = parts[i];
        const auto& f = p.footprint.Footprint;
        size_t pitch = f.RowPitch;
        size_t len = pitch * size_t(p.rows) * size_t(f.Depth);
        // The caller's upload memory holds every part's footprint.
        uint8_t* linear = data + size_t(p.footprint.Offset);
        int code = vicious_tex_walk(view, tiled, tiled_len, linear, len, p.mip, p.slice, pitch,
                                    pitch * size_t(p.rows), 1);
        if (code != VICIOUS_TEX_OK) {
            static std::once_flag said;
            std::call_once(said, [&] {
                logf(Level::Warn, TEXTURE_TARGET, "texture of a title event not detiled e={} mip={} slice={} desc={}",
                     layout_error_name(code), p.mip, p.slice, layout_desc_text(view->layout->desc));
            });
            return false;
        }
    }
    return true;
}

// Whether `[at, at + len)` is committed memory (streamed textures may be
// unmapped until their pages arrive).
bool texture_committed(const uint8_t* at, size_t len) {
    if (len == 0) return true;
    auto [there, of] = readable(reinterpret_cast<size_t>(at), len, true);
    return there == of;
}

// How many bytes of `[at, at + len)` are committed memory: all of a texture
// that is there, some of one streaming in (its smaller mips lie at the start
// of its memory, and their pages are mapped first), none of one not there.
// With neither the first nor the last page committed the answer is none
// without a look at the pages between (two queries).
uint64_t texture_mapped_bytes(const uint8_t* at, size_t len) {
    if (len == 0) return 0;
    size_t start = reinterpret_cast<size_t>(at);
    size_t end = len > SIZE_MAX - start ? SIZE_MAX : start + len;
    if (!texture_committed(at, 1) && !texture_committed(reinterpret_cast<const uint8_t*>(end - 1), 1)) return 0;
    // By 64 KiB block, one page asked of each: the title's memory is mapped
    // in blocks of that size (the console's page), and the answer is a
    // measure of how much of a texture has arrived, not a promise that every
    // byte can be read. By page, a texture half there cost a failed kernel
    // read for each of its missing pages at each asking: 1,663 textures
    // "uploaded in part", asked every frame, took 90-160 ms a frame.
    constexpr size_t BLOCK = 64 << 10;
    constexpr size_t KERNEL_PAGE = 4096;
    size_t last_byte = len - 1 > SIZE_MAX - start ? SIZE_MAX : start + (len - 1);
    size_t first = start / BLOCK, last = last_byte / BLOCK;
    PSAPI_WORKING_SET_EX_INFORMATION info[256] = {};
    uint64_t there = 0;
    size_t block = first;
    while (block <= last) {
        size_t n = std::min(last - block + 1, std::size(info));
        for (size_t i = 0; i < n; i++) {
            size_t lo = std::max((block + i) * BLOCK, start);
            info[i].VirtualAddress = reinterpret_cast<void*>(lo & ~(KERNEL_PAGE - 1));
        }
        bool asked = K32QueryWorkingSetEx(GetCurrentProcess(), info,
                                          DWORD(n * sizeof(PSAPI_WORKING_SET_EX_INFORMATION))) != 0;
        for (size_t i = 0; i < n; i++) {
            size_t base = (block + i) * BLOCK;
            size_t lo = std::max(base, start);
            size_t hi = std::min(base > SIZE_MAX - BLOCK ? SIZE_MAX : base + BLOCK, end);
            size_t probe = lo & ~(KERNEL_PAGE - 1);
            bool valid = asked && (info[i].VirtualAttributes.Flags & 1) != 0;
            if (valid || read_byte(probe)) there += uint64_t(hi - lo);
        }
        block += n;
    }
    return there;
}

}  // namespace vicious::gpu::resource

// Textures driven by the title's events (`vicious_gpu::texevents`): placed
// views, and texture objects the title fills. Textures the host writes hold
// what the host wrote (texture.cpp), but for a lock of the title's that
// writes one (`texevents_lock_written`).
//
// A texture the title places in memory and views with device method 0x230
// changes only at an event of the title's: the view's creation
// (`tex_init_loaded_q`, `tex_create`), its rewrite with another first
// level, and the release of its memory (a placed chunk's release, the
// pager's unmap). Here:
//
// - At a 0x230 call with a texture view (`texevents_placed`) the host
//   texture holding exactly the levels the view shows is described (a
//   registry entry by start address), or the entry's own is to be filled
//   again for the same description and first level, and its upload is
//   queued in event order. After the call the texture is made by the first
//   that needs it (`TexHosted`), and the levels' bytes are read from the
//   address the view names and detiled into upload memory, by the layer's
//   texture thread or by the drain that reaches the upload first (`Late`):
//   the title keeps the memory a view names as it is until it releases it.
// - A submission puts the queued copies on the host queue ahead of its
//   lists (`Host::texture_send`, `texevents_take`), then makes the slots the
//   events wrote. A slot that shows the same texture at other levels keeps
//   showing it until every list that can read the slot is ordered after
//   the new texture's copy (`texevents_hold`, on every path that makes a
//   slot).
// - Every host view of such a record (`texevents_lookup`) is the entry's
//   texture, found by address and description; no title memory is read for
//   it.
// - A release takes the entries starting in the range out, and the slots
//   showing their textures are made null at the next drain. Releases: a
//   placed chunk's, the pager's unmap, and a mip handle's release.
//
// A view of memory where a texture object lies (one the title created at
// that address, or one the host writes) is not the registry's
// (`texevents_takes`): its texture is the one `resource_texture_at` makes
// for it, filled at that object's events (below), or brought from the
// texture the host writes there (`texture_alias`).
//
// Streamed mip levels are held under handles (`mips`), not in title
// memory. A handle's shown texture is an entry of the registry keyed by the
// handle (no address is a handle): `texevents_lookup`, `texevents_hold` and
// `texevents_linger` serve its views as any entry's; a texture given to a
// handle before any drain sent its copies waits behind the entry until one
// does (`texevents_handle_shows`). Its uploads and card copies are
// `mips`' own; no title memory is read for it. One host texture may
// be the entry of several handles at once, or leave the registry and come
// back under another handle (`mips`, the kept textures): its drain
// state (`ready`, `sent`) is the texture's and stays true, as nothing
// writes it once a handle has shown it; `left` is the registry's, true when
// the last entry holding it has left.
//
// Texture objects the title fills (resource objects: created at an
// address, committed or in a heap, with no target, depth or unordered
// flag) take their contents from the title's events too
// (`resource_evented`), and so do the textures made for views the title
// places at the memory of its own object there. A host copy of such a
// texture is filled whole from its memory when it is made
// (`texevents_object_made`: at its first use; when it has both a statement
// and a slot of the view heap waiting for it, whichever comes second,
// `feed` and `descriptor` `WAITING`; the memory holds what the
// texture's last event left, the initial data its creation tiled in for
// the first), and again at each event: the last Unmap of the Maps open on
// it after a lock that may have written (`texevents_object_unmapped`, the
// lock's mode left by the detour on `tex_unlock`), and the video
// write-back. Video planes are texture objects the decoder writes through
// pointers it keeps, with no lock: at the player's write-back of a decoded
// set (`texevents_video_written`, a detour on
// `tex_bink_writeback_frame_planes`) each present plane is read whole at
// its window-B address. Every such upload goes into the host copies of the
// textures the title fills at the address (the title's own object and the
// textures placed views of its memory show), ahead of the next
// submission's lists (`Host::object_send`, `texevents_take_objects`); from
// it a host copy is fed (`texevents_serves`). Until its first event a host
// copy holds zeros.
//
// A texture whose contents are the host's (a target or unordered access
// flag, or written by a host copy or resolve) is not filled from title
// memory, with one exception: the title's lock that writes it. The last
// Unmap of a lock whose mode may write (as `tex_unlock` states it) says the
// texture's memory holds its contents then, whoever wrote it before; the
// memory goes up whole into the texture's own host copy as for a texture
// the title fills, and a host copy made after it is filled from it
// (`texevents_lock_written`). The texture stays the host's otherwise.
//
// The registry's host textures are made in the copy state and leave each
// drain in their resting state (`TexHosted::rest`: shader read; for a
// loaded handle's, shader read and copy source). No barrier of the title's
// is passed to them and no list moves them, but for a loaded handle's
// texture under a resource object of the title's (`at_handle`): a list
// moves that one for a use its resting state does not hold, and back before
// it closes (`HostList::own_use`).
//
// The queue's lock protects the queue: upload memory is made with no lock
// held and installed under the lock afterwards, what was decided before
// decided again there (`upload_then`).

#pragma once

#include <windows.h>

#include <d3d12.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "bridge/formats.h"
#include "bridge/gputexevents.h"
#include "gpu/resource/resource.h"
#include "gpu/resource/views.h"

namespace vicious::gpu::resource {

constexpr std::string_view TEXEVENTS_TARGET = "vicious_gpu::texevents";
constexpr std::string_view TEXEVENTS_MIPS_TARGET = "vicious_gpu::texevents::mips";

// ---------------------------------------------------------------- plain rules (header only: the tests)

// A texture's first level with all bytes there at its last read
// (`TexHosted`'s `present`): no read of it went into a copy yet.
constexpr uint32_t TEXEVENTS_NEVER_READ = UINT32_MAX;
// Its last read found not even the smallest level's bytes all there.
constexpr uint32_t TEXEVENTS_NONE_THERE = UINT32_MAX - 1;

// The first title level a view of an entry shows with
// `VICIOUS_FILLED_LEVELS`: `held`, or the first level whose bytes were
// there at its last read (`present`) where that is a later level below
// `end` (the host texture's last level + 1, in title levels).
inline uint32_t texevents_shown_from_levels(uint32_t held, uint32_t present, uint32_t end) {
    return present > held && present < end ? present : held;
}

// The bounds of the classes of host textures alive by what a texture takes
// of its heap, in bytes. A texture placed at the default alignment takes
// 64 KiB at least (texheap).
constexpr std::array<uint64_t, 7> TEXEVENTS_SIZES = {16 << 10, 32 << 10, 64 << 10, 128 << 10, 256 << 10, 1 << 20,
                                                     4 << 20};

// The class a texture of `bytes` is in.
inline size_t texevents_size_class(uint64_t bytes) {
    for (size_t i = 0; i < TEXEVENTS_SIZES.size(); i++)
        if (bytes <= TEXEVENTS_SIZES[i]) return i;
    return TEXEVENTS_SIZES.size();
}

// A piece of a texture's memory: offset and length.
using TexRun = std::pair<uint64_t, uint64_t>;

// Several textures' runs at one address as one list: sorted, joined where
// they meet.
inline std::vector<TexRun> texevents_union(std::vector<TexRun> all) {
    std::sort(all.begin(), all.end());
    std::vector<TexRun> out;
    out.reserve(all.size());
    for (auto [at, len] : all) {
        if (!out.empty() && out.back().first + out.back().second >= at) {
            auto& [a, l] = out.back();
            l = std::max(l, at + len - a);
        } else {
            out.emplace_back(at, len);
        }
    }
    return out;
}

// Moves a texture view's levels (description words) to a host texture
// whose level 0 is the title's level `base`, which has `levels` levels and
// was filled from title level `held` on: the most detailed level and the
// level count, clamped to the levels filled, and the minimum level clamp.
// False for a view that is not of a texture.
inline bool texevents_from_level(uint32_t* w, uint32_t base, uint32_t held, uint32_t levels) {
    // Where the minimum level clamp is, by view dimension (1D, 1D array,
    // 2D, 2D array, 3D, cube, cube array); the most detailed level and the
    // level count are words 4 and 5 in all of them.
    size_t clamp_at;
    switch (w[1]) {
        case 2:
        case 8:
        case 9: clamp_at = 6; break;
        case 3:
        case 10: clamp_at = 8; break;
        case 4: clamp_at = 7; break;
        case 5: clamp_at = 9; break;
        default: return false;
    }
    levels = std::max(levels, 1u);
    const uint32_t first = w[4], count = w[5];
    auto sat_sub = [](uint32_t a, uint32_t b) { return a > b ? a - b : 0u; };
    const uint32_t host_first = std::min(sat_sub(std::max(first, held), base), levels - 1);
    if (count == UINT32_MAX) {
        w[5] = UINT32_MAX;
    } else {
        const uint64_t sum = uint64_t(first) + count;
        const uint32_t end = sum > UINT32_MAX ? UINT32_MAX : uint32_t(sum);
        w[5] = std::clamp(sat_sub(sat_sub(end, base), host_first), 1u, levels - host_first);
    }
    w[4] = host_first;
    const float clamp = std::bit_cast<float>(w[clamp_at]);
    w[clamp_at] = std::bit_cast<uint32_t>(std::fmax(clamp - float(base), 0.0f));
    return true;
}

// Whether a slot's view `old` (its resource description key and view
// words) is `fresh` but for its address: the same description and view
// (dimension, format, slices, first level). A fresh range's swap-in names
// the texture so: a fresh -> fresh load's swap-in view the previous level
// count over the new range, a fresh -> in-place load's at the new base, a
// drop to fresh's the submit view's levels over the new range; the old
// memory stays mapped until the release view two frames on. At the same
// address it is the view the slot shows, written again for a host texture
// made since: a drop and a load back to the levels shown, both before the
// slot was made from the drop's record (the title swaps one texture twice
// in a frame), or before the drop's hold ended. `old_first`, `fresh_first`:
// the first level each view shows (`resource_first_mip`).
inline bool texevents_same_but_place(const uint32_t* old_key, const uint32_t* old, const uint32_t* fresh_key,
                                     const uint32_t* fresh, uint32_t old_first, uint32_t fresh_first) {
    // The dimensions `texevents_same_texture` takes: 2D, 2D array, 3D,
    // cube, cube array.
    const uint32_t d = fresh[1];
    const bool dims = d == 4 || d == 5 || d == 8 || d == 9 || d == 10;
    const bool arrays = d == 5 || d == 10;
    return std::equal(old_key, old_key + 14, fresh_key) && old[0] == fresh[0] && old[1] == fresh[1] && dims &&
           (!arrays || (old[6] == fresh[6] && old[7] == fresh[7])) && old_first == fresh_first;
}

// Whether a slot's view `old` (its resource description key and view
// words) and the view `fresh` written there are one texture at two
// residencies: the same view dimension (2D, 2D array, 3D, cube, cube
// array), format and slices; the same resource description, or one with
// its levels shifted (a cube's rewrite passes the description shifted
// right by the first level); other levels shown. Of the title's own slot,
// such a pair is a mip swap-in or drop: a slot the title frees and gives to
// another texture of the same description shows nothing from the free on
// (`texevents_slot_freed`), and is not compared.
//
// The dimensions are those the title's level rewrite writes
// (`desc_rewrite_texture_srv_mip_range`, and the layer's `rewrite_view` in
// its place: 2D, 2D array, 3D, cube), with the cube array. A volume's depth
// is in the slices' half-word of the description, which a shifted
// description halves: a volume is the same texture only with its
// description unshifted. No rewrite writes a 1D view, and the level a 1D
// view shows is not read (`resource_first_mip`): 1D views are not
// compared. `old_first`, `fresh_first`: as for `texevents_same_but_place`.
inline bool texevents_same_texture(const uint32_t* old_key, const uint32_t* old, const uint32_t* fresh_key,
                                   const uint32_t* fresh, uint32_t old_first, uint32_t fresh_first) {
    const uint32_t dimension = fresh[1];
    if (old[0] != fresh[0] || old[1] != dimension ||
        !(dimension == 4 || dimension == 5 || dimension == 8 || dimension == 9 || dimension == 10))
        return false;
    // Arrays: the first slice (face) and the count.
    if ((dimension == 5 || dimension == 10) && (old[6] != fresh[6] || old[7] != fresh[7])) return false;
    // The description's words but size and levels: dimension, alignment,
    // format, samples, layout, flags; slices (the low half of word 7).
    static constexpr size_t SAME_WORDS[] = {0, 2, 3, 8, 9, 10, 11, 12};
    for (size_t i : SAME_WORDS)
        if (old_key[i] != fresh_key[i]) return false;
    if ((old_key[7] & 0xFFFF) != (fresh_key[7] & 0xFFFF)) return false;
    if (std::equal(old_key, old_key + 14, fresh_key)) return old_first != fresh_first;
    const uint32_t old_levels = old_key[7] >> 16, fresh_levels = fresh_key[7] >> 16;
    const uint32_t* big = old_levels > fresh_levels ? old_key : fresh_key;
    const uint32_t* little = old_levels > fresh_levels ? fresh_key : old_key;
    const uint32_t shift = old_levels > fresh_levels ? old_levels - fresh_levels
                                                     : (fresh_levels > old_levels ? fresh_levels - old_levels : 0);
    // Width (word 4; word 5 its high half) and height (word 6).
    return shift >= 1 && shift < 16 && big[5] == 0 && little[5] == 0 &&
           std::max(big[4] >> shift, 1u) == little[4] && std::max(big[6] >> shift, 1u) == little[6];
}

// The bucket of the drains' waits a copy drained `frames` after its event
// is counted in (0, 1, 2, 3-4, 5-8, more).
inline size_t texevents_wait_bucket(uint64_t frames) {
    if (frames <= 2) return size_t(frames);
    if (frames <= 4) return 3;
    if (frames <= 8) return 4;
    return 5;
}

// ---------------------------------------------------------------- per-frame counts (diagnostics builds)

// Four, by event kind (new address, other levels, another texture, the
// same texture again).
constexpr size_t AT_EVENTS = 0;
// Placed views left to a texture object at their address: one the host
// writes, the title's own.
constexpr size_t AT_LEFT_HOST_WRITTEN = 4, AT_LEFT_CREATED = 5;
// No console layout; the host refused the texture.
constexpr size_t AT_NO_LAYOUT = 6, AT_REFUSED = 7;
// Bytes read and detiled by the texture thread, by a drain; uploads a
// drain reached first or over the upload bound; entries read with bytes
// of their shown levels not there; not detiled.
constexpr size_t AT_BYTES_AT_EVENT = 8, AT_BYTES_AT_DRAIN = 9, AT_DEFERRED = 10, AT_MISSING_READS = 11,
                 AT_NOT_DETILED = 12;
// Drains, subresource copies; records made with no host texture (another
// description, no entry); views of another first level, clamped.
constexpr size_t AT_DRAINS = 13, AT_COPIES = 14, AT_NO_TEXTURE_OTHER = 15, AT_NO_TEXTURE_NONE = 16,
                 AT_CLAMPED = 17;
// Events naming memory another entry holds; writes of ours into an entry.
constexpr size_t AT_OVERLAPS = 18, AT_OWN_WRITES = 19;
// Releases: chunk releases, pager unmaps; entries removed; entries
// meeting a released range from before it; queued uploads dropped; slots
// made null.
constexpr size_t AT_RELEASES = 20, AT_UNMAPS = 21, AT_REMOVED = 22, AT_OVERLAP_LEFT = 23, AT_DROPPED = 24,
                 AT_NULLED = 25;
// The check's bytes and microseconds; events' and drains' microseconds.
constexpr size_t AT_CHECK_BYTES = 26, AT_EVENT_US = 27, AT_DRAIN_US = 28, AT_CHECK_US = 29;
// Views of no memory (address 0).
constexpr size_t AT_NO_MEMORY = 30;
// Records of a mip handle with no texture yet (its creation view): null.
constexpr size_t AT_CREATION_NULL = 34;
// Mip handles released.
constexpr size_t AT_HANDLE_RELEASES = 35;
// Video planes: write-backs, of the same set as the player's last; planes
// uploaded; textures uploaded (2), their bytes (2), textures left (2);
// planes with no texture; write-backs that did nothing (3); uses served by
// the events; microseconds; checked and changed at a use.
constexpr size_t AT_VIDEO_WRITEBACKS = 39, AT_VIDEO_SAME_SET = 40, AT_VIDEO_PLANES = 41, AT_VIDEO_TEXTURES = 42,
                 AT_VIDEO_BYTES = 44, AT_VIDEO_LEFT = 46, AT_VIDEO_NO_TEXTURE = 48, AT_VIDEO_SKIP_NO_TEXTURES = 49,
                 AT_VIDEO_SKIP_NOT_PLAYING = 50, AT_VIDEO_SKIP_SET = 51, AT_SERVED = 52, AT_VIDEO_US = 53,
                 AT_VIDEO_CHECKED = 54, AT_VIDEO_CHANGED = 55;
// Texture objects the title fills: created (4, by creation), host copies
// made and filled (4), textures uploaded at their making (2), bytes (2),
// left (2), written by the host.
constexpr size_t AT_OBJECT_CREATED = 56, AT_OBJECT_MADE = 60, AT_MADE_TEXTURES = 64, AT_MADE_BYTES = 66,
                 AT_MADE_LEFT = 68, AT_MADE_HOST_WROTE = 70;
// Unmaps: seen, of read locks, with no mode (2: title-filled, the host's),
// not the last open map, of a texture the host writes, of one not
// following events, written, with no host copy; textures uploaded (2),
// bytes (2), left (2).
constexpr size_t AT_UNMAPS_SEEN = 71, AT_UNMAP_READ = 72, AT_UNMAP_NO_MODE = 73, AT_UNMAP_NOT_LAST = 75,
                 AT_UNMAP_HOST = 76, AT_UNMAP_NOT_EVENTED = 77, AT_UNMAPS_WRITTEN = 78, AT_UNMAP_NO_HOST = 79,
                 AT_UNMAP_TEXTURES = 80, AT_UNMAP_BYTES = 82, AT_UNMAP_LEFT = 84;
// Other texture objects checked and changed at a use; not looked at with a
// map open, over the bytes a frame; Unmaps whose older maps were kept
// open; events a fed texture missed.
constexpr size_t AT_OBJECT_CHECKED = 86, AT_OBJECT_CHANGED = 87, AT_CHECK_MAPPED = 88, AT_CHECK_OVER = 89,
                 AT_UNMAP_KEPT_OPEN = 90, AT_EVENT_LOST = 91;
// Mip handles' textures: waited behind the entry, made the entry by a
// drain, passed over; makings judged on the entry while one waited;
// volumes judged the same texture.
constexpr size_t AT_HANDLE_WAITED = 92, AT_HANDLE_SENT = 93, AT_HANDLE_PASSED = 94, AT_HANDLE_MADE_WAITING = 95,
                 AT_VOLUME_SAME = 96;
// Locks of textures the host writes: uploaded (2), bytes (2), left (2);
// no host copy; depth or multisampled; of one the host wrote by a copy; of
// one a list recorded in a write state.
constexpr size_t AT_LOCK_TEXTURES = 107, AT_LOCK_BYTES = 109, AT_LOCK_LEFT = 111, AT_LOCK_NO_HOST = 113,
                 AT_LOCK_EXCLUDED = 114, AT_LOCK_OF_HOST_WROTE = 115, AT_LOCK_GPU_WROTE = 116;
// Slots made from a record of the registry (6, by what they showed),
// written while a list could run before the copy (6), with nothing
// running (6); holds begun again for a later texture; flips; their
// submissions and frames; given up (6, by why); binds that found their
// slot held; the drain's makings of due slots, microseconds.
constexpr size_t AT_SLOT_MADE = 117, AT_EXPOSED = 123, AT_IDLE = 129, AT_HELD_NEWER = 135, AT_FLIPS = 136,
                 AT_HELD_SUBMISSIONS = 137, AT_HELD_FRAMES = 138, AT_GIVEN_UP = 139, AT_HELD_BINDS = 145,
                 AT_FLIP_US = 146;
// Reads of pieces not all there (4, by reader); bytes of them; reads
// thrown away; the texture thread's and the drains' reading microseconds.
constexpr size_t AT_UNREADABLE = 147, AT_MISSING_BYTES = 151, AT_READ_RELEASED = 152, AT_LATE_US = 153,
                 AT_DRAIN_READ_US = 154;
// Slots showing a released texture: kept on it; made from a record (2: at
// once, held); left on it by a record with no texture yet.
constexpr size_t AT_LINGER_BEGUN = 155, AT_LINGER_MADE = 156, AT_LINGER_KEPT = 158;
// Slots the title freed: showing a texture, held for a record; holds
// begun, renewed, ended, their submissions and frames, ended by a write;
// binds that found the slot so held; nulls of slots with a record naming a
// mip handle the registry has a texture for.
constexpr size_t AT_FREED_SHOWING = 159, AT_FREED_HELD = 160, AT_FREED_BEGUN = 161, AT_FREED_RENEWED = 162,
                 AT_FREED_ENDED = 163, AT_FREED_SUBMISSIONS = 164, AT_FREED_FRAMES = 165, AT_FREED_WRITTEN = 166,
                 AT_FREED_BINDS = 168, AT_NULLED_NAMING = 169;
constexpr size_t AT_COUNTS = 170;

// The counts since the last line (diagnostics builds; nothing otherwise).
extern std::array<std::atomic<uint64_t>, AT_COUNTS> g_texevents_frame;

inline void texevents_add([[maybe_unused]] size_t i, [[maybe_unused]] uint64_t n) {
#ifdef VICIOUS_DIAGNOSTICS
    g_texevents_frame[i].fetch_add(n, std::memory_order_relaxed);
#endif
}

// How an event found the registry: no entry at its address, the same
// description with another first level, another description, the same
// description and first level. The kind of a host texture made for a mip
// handle (`mips`), in `TexHosted`'s counts (no event's kind is
// TEX_AGAIN).
constexpr size_t TEX_NEW = 0, TEX_LEVELS = 1, TEX_OTHER = 2, TEX_AGAIN = 3, TEX_MIP_HANDLE = 3;

// What a slot showed when its host slot is to be made from a record of the
// registry (`texevents_hold`): the texture it is to show (a refill, or a
// copy of a record of the same entry); nothing of the registry (never made,
// made null, a creation view's null, a view that is not the registry's); a
// texture of the registry, but the record is not the slot's own (copied
// into it) and does not name the mip handle the slot shows; another
// texture (another dimension, format, slices or description); the same
// texture at the same address (at other levels: an in-place swap or drop;
// at the same levels: dropped and loaded again, or released and placed
// again, since the slot was made), at another address (a fresh range).
constexpr size_t SHOWED_SAME = 0, SHOWED_NOTHING = 1, SHOWED_COPIED = 2, SHOWED_OTHER = 3, SHOWED_IN_PLACE = 4,
                 SHOWED_MOVED = 5, SHOWED_KINDS = 6;

// Why a hold ended without its flip: the slot shows nothing of the
// registry now (made null since; made from its record at once); its record
// is copied or of another texture now; its record names a view that is not
// the registry's, or none; the texture it waited for left the registry;
// its record names again the view the slot shows (written back); the
// drain's making of a due slot found it still held (no shader-visible heap
// at the handle: none of the others, so 0).
constexpr size_t GAVE_UP_NOTHING = 0, GAVE_UP_OTHER = 1, GAVE_UP_OTHER_VIEW = 2, GAVE_UP_NO_TEXTURE = 3,
                 GAVE_UP_REVERTED = 4, GAVE_UP_NOT_MADE = 5;

// What a doubt about an entry is for: its bytes changed after its event
// (the check), an event named memory it holds, a write of ours landed in
// it, the levels it shows were not all there at its read.
constexpr size_t DOUBT_CHANGED = 0, DOUBT_OVERLAP = 1, DOUBT_OWN_WRITE = 2, DOUBT_NOT_THERE = 3, DOUBT_KINDS = 4;

// ---------------------------------------------------------------- shapes and host textures

// A console layout of a texture (plane 0 of the layout library's texture).
struct TexLayout {
    std::shared_ptr<const vicious_tex_texture_t> t;

    const vicious_tex_layout_t& l() const { return t->layout[0]; }
    // The layout as the layout library reads it.
    vicious_tex_view_t view() const {
        const vicious_tex_pattern_t& p = t->pattern[0];
        return vicious_tex_view_t{&t->layout[0], {p.x, p.y, p.z}, {p.len[0], p.len[1], p.len[2]}};
    }
    uint64_t bytes_from(uint32_t first) const {
        const vicious_tex_view_t v = view();
        return vicious_tex_bytes_from(&v, first);
    }
    bool xor_swizzle() const { return l().desc.swizzle >= 16; }
};

// The uploaded subresources as the host lays them out for a copy (offsets
// from the upload memory's start), and their bytes.
struct TexFootprints {
    std::vector<TexturePart> parts;
    std::vector<uint32_t> subresources;
    uint64_t total = 0;
};

// How the levels of a texture of one description, from one first level,
// go from title memory to the host. Made once per key and kept for good.
struct TexShape {
    // The console layout of the full description, plane 0.
    TexLayout layout;
    // The title level that is the host texture's level 0.
    uint32_t base = 0;
    // The first title level uploaded: the view's first level, or 0 where
    // the layout does not put the levels from it at the start.
    uint32_t held = 0;
    // The host texture's levels.
    uint32_t levels = 0;
    // The bytes from the address that hold the uploaded levels: what the
    // detiling is handed (the whole layout where the levels are one run per
    // slice).
    size_t size = 0;
    // The pieces of those bytes read from title memory, (offset, length):
    // one run from 0. The rest of the `size` bytes is not read.
    std::vector<TexRun> runs;
    // The bytes of the levels shown: the entry's range.
    uint64_t len = 0;
    // The host texture's description (the title's from `base` on).
    Words desc{};
    // The description it was made for (a mip handle's shape: mips).
    Words key{};

    // The footprints, worked out from the description of its host textures
    // (`host`, `TexHosted`'s); null if the host could not.
    const TexFootprints* footprints(const D3D12_RESOURCE_DESC& host) const;
    // The footprints if they were worked out.
    const TexFootprints* footprints_made() const;
    // Whether the levels it shows, at `start`, meet `[from, to)`.
    bool meets(uint64_t start, uint64_t from, uint64_t to) const;

private:
    mutable std::once_flag footprints_once_;
    mutable std::optional<TexFootprints> footprints_;
    mutable std::atomic<bool> footprints_done_{false};
};

// Who needed a registry texture first and so made it.
enum class TexMaker : uint8_t { Thread = 0, Drain = 1, Slot = 2 };

// A host texture of the registry.
//
// The event that makes it only describes it. The texture itself is made by
// the first that needs it (`texture`): the texture thread, handed the
// event's upload at once, before it reads the bytes; or, if they come
// first, the drain that sends the upload or a bind or copy that makes a
// slot showing it. Nothing of the title's call needs it: the call writes a
// record, and the levels' footprints follow from the description. Placing
// a texture in a heap in the title's call took 3.5 ms of a 20 ms stretch of
// the title's serial thread where many views were written (a kernel trace).
//
// Counted: the registry's entries, its queued uploads and the mip handles'
// textures (cpp\gpu\mips) each hold a reference.
class TexHosted {
public:
    // For the levels of `shape`: described, not made yet. Null: the
    // description is no texture's. `loaded`: a loaded handle's texture
    // (`mips`), resting in the shader-read and copy-source states
    // together, which a view and a copy out of it both read with no move
    // (`mips::level_image`).
    static TexHosted* make(const TexShape& shape, size_t kind, bool loaded = false);

    void retain() { refs_.fetch_add(1, std::memory_order_relaxed); }
    void release() {
        if (refs_.fetch_sub(1, std::memory_order_acq_rel) == 1) delete this;
    }

    // `VICIOUS_TEX_MAKE=ahead`, on the worker: its texture made now, unless
    // another made it first.
    void make_ahead() { (void)texture(TexMaker::Thread); }
    // The state its texture is in until a drain moves it (`first`).
    int32_t first_state() const { return first.load(std::memory_order_relaxed); }
    // A drain moved it to the shader-read state, ahead of a submission that
    // is not yet the one readers may rely on (`set_sent` is told that one):
    // a mip handle's texture between its first upload and the completion of
    // its level set.
    void drained() { ready_.store(true, std::memory_order_relaxed); }
    // A read of `shape`'s levels at `address` for a copy into it found
    // `missing` bytes of them not there: the first level from which all
    // were there is noted (`texevents_complete_from`). Returns the level
    // noted before.
    uint32_t read_for_copy(uint64_t address, const TexShape& shape, uint64_t missing);
    // The texture, made now if none needed it before (`by`: who asks; one
    // that asks while another makes it waits for that one's). Null: the
    // host had no memory for it, and has none at any later ask.
    ID3D12Resource* texture(TexMaker by);
    // `texture` for `VICIOUS_VIEW_HOLD` / `VICIOUS_TEX_BEFORE_LOCK`
    // (viewhold): also whether this call ran the make (else another's make,
    // or none, was found).
    std::pair<ID3D12Resource*, bool> texture_noting(TexMaker by);
    // The texture if it was made.
    ID3D12Resource* made() const;
    // Its bytes on the card, if it was made.
    std::optional<uint64_t> bytes() const;
    // The host had no memory for it (it never will).
    bool unmade() const { return made_state_.load(std::memory_order_acquire) == 2; }
    // Whether no ask has made (or refused) its texture yet: a make may be
    // under way on another thread.
    bool not_made_yet() const { return made_state_.load(std::memory_order_acquire) == 0; }
    // An entry of the registry holds it from now on.
    void enter();
    // An entry that held it left the registry: it has left with the last.
    void leave();
    // Whether it has had a drain (it is in the shader-read state).
    bool ready() const { return ready_.load(std::memory_order_relaxed); }
    // Its drain is recorded: its copy went ahead of submission `number`'s
    // lists (the first such number is kept).
    void set_sent(uint64_t number);
    // Whether every list that runs after a write of a slot now is ordered
    // after its first copy: the copy is on the queue, and every submission
    // sent before it has finished (the host's one queue runs them in order).
    bool copied_before_any_reader() const;
    // Its kind for `VICIOUS_TEX_MAKE` (texheap make): a mip handle's
    // (described at a kept-store miss), a loaded handle's, or a placed
    // view's.
    uint8_t make_kind() const;

    // The host's description of it.
    D3D12_RESOURCE_DESC desc{};
    // The title's description it is made from (`TexShape`'s).
    Words title{};
    // The kind of event that made it (not TEX_AGAIN), or TEX_MIP_HANDLE.
    size_t kind = 0;
    // The state each drain leaves it in, where every slot showing it reads
    // it: the shader-read state; with a copy source too for a loaded
    // handle's texture (`TexHosted::make`, `loaded`).
    int32_t rest = 0;
    // The submission whose lists its first drain's copy went ahead of (0:
    // not drained yet): a list of a submission before it may run before the
    // copy (`texevents_hold`).
    std::atomic<uint64_t> sent{0};
    // Copies into it queued and not drained yet.
    std::atomic<uint32_t> queued{0};
    // Its entry left the registry (released, or replaced by a later event
    // at its address): a slot held for it is decided again (`texevents_due`).
    // A mip handle's texture may be the entry of several handles at once,
    // and leave and enter again (`mips`, the kept textures): it has
    // left when the last entry that held it has (`enter`, `leave`, under
    // the registry's lock).
    std::atomic<bool> left{false};
    // The registry's entries that hold it.
    std::atomic<uint32_t> entries{0};
    // The state its texture is in before its first drain
    // (`VICIOUS_TEX_MAKE=recycle`).
    std::atomic<int32_t> first{D3D12_RESOURCE_STATE_COPY_DEST};
    // `VICIOUS_TEX_MAKE=ahead`: the worker made its texture.
    std::atomic<bool> ahead{false};
    // The first title level from which every level's bytes were there at
    // its last read that went into a copy (TEXEVENTS_NEVER_READ,
    // TEXEVENTS_NONE_THERE): its views start there (`VICIOUS_FILLED_LEVELS`,
    // `texevents_find`); for texlevels too.
    std::atomic<uint32_t> present{TEXEVENTS_NEVER_READ};

private:
    TexHosted() = default;
    ~TexHosted();
    TexHosted(const TexHosted&) = delete;
    TexHosted& operator=(const TexHosted&) = delete;

    std::atomic<uint32_t> refs_{1};
    // It has had a drain: it is in the shader-read state.
    std::atomic<bool> ready_{false};
    // The texture and its bytes on the card, once made; state 2: the host
    // had no memory for it.
    std::once_flag made_once_;
    std::atomic<uint8_t> made_state_{0};
    Com<ID3D12Resource> made_texture_;
    uint64_t made_bytes_ = 0;
};
using TexHostedRef = Ref<TexHosted>;

// Why `texevents_lookup` found no host texture for a record: no entry at
// the view's address; an entry of another description (or a view that is
// not of a texture's levels); the view names address 0, a mip slot's
// texture before it has memory (`texevents_placed`); the view is of a mip
// handle with no texture yet, its creation view, written before its reads
// (`mips`).
constexpr int32_t TEX_MISS_NO_ENTRY = 0, TEX_MISS_OTHER = 1, TEX_MISS_NO_MEMORY = 2, TEX_MISS_CREATION = 3;

// What the registry has for a record (`texevents_lookup`): the texture and
// the view words, or why none; counted when a slot or a view is made from
// it (`texevents_found_take`), not when it is only judged (`texevents_hold`).
struct TexFound {
    TexHostedRef hosted;
    std::array<uint32_t, 10> words{};
    // -1: found; else the miss (0 no entry, 1 another description or a view
    // that is not of a texture's levels, 2 no memory: address 0, 3 a mip
    // handle with no texture yet).
    int32_t miss = -1;
    // The count a miss adds to (-1 none).
    int32_t count = -1;
    // The view's first level is not the entry's.
    bool clamped = false;
};
// Counts what a found record's take counts.
void texevents_found_take(int32_t count, bool clamped);

// A making `texevents_hold` let through (the C struct: what the slot
// showed, whether a list could run before the copy, and diagnostics).
using TexMaking = vicious_gpu_texevents_making;

// What `texevents_hold` decided for a making of a registry record: keep
// what the slot shows, or make it now from the record, of what the
// registry had for it when that was decided; with a texture of the
// registry to show, counted once it is made (`texevents_slot_made`).
struct TexHold {
    bool keep = false;
    std::optional<TexMaking> making;
    TexFound found;
};

// An upload into a title texture object's host copy, which the lists'
// state tracking moves (`texevents_take_objects`): the upload memory, and
// per subresource the footprint of its bytes in it.
struct TexObjectUpload {
    HostRef host;
    Com<ID3D12Resource> buffer;
    std::vector<vicious_gpu_texevents_copy> copies;
};

// An upload a drain records: the texture; the upload memory (none: no
// copy) and the copies from it.
struct TexUpload {
    TexHostedRef hosted;
    Com<ID3D12Resource> buffer;
    std::vector<vicious_gpu_texevents_copy> copies;
};

// What a submission puts ahead of its lists (`texevents_take`): slots
// showing a texture whose memory the title released, made null, if they
// still show it, once the lists sent by then have finished
// (`texevents_linger`); the uploads; the slots the events wrote; slots made
// again whatever their record (`VICIOUS_FILLED_LEVELS`).
struct TexDrained {
    std::vector<std::pair<uint64_t, TexHostedRef>> unbind;
    std::vector<TexUpload> uploads;
    std::vector<uint64_t> mirrors;
    std::vector<uint64_t> remakes;
};

// ---------------------------------------------------------------- the registry (texevents.cpp)

// A texture the title placed, by its start address.
struct TexEntry {
    Words key{};
    // The first level its last event showed.
    uint32_t first = 0;
    // Its last event's number and kind (TEX_NEW and the others).
    uint64_t serial = 0;
    size_t kind = 0;
    const TexShape* shape = nullptr;
    TexHostedRef hosted;
    // For the check: the hash of the bytes read for its last upload, and
    // the frame of its last event.
    std::optional<std::array<uint8_t, 32>> hash;
    uint64_t frame = 0;
    // With the check: the title's return chain of its last event.
    std::array<uint64_t, VICIOUS_GPU_WRITERS_DEPTH> chain{};
};

// The view a title slot's host slot was made from, when it shows a texture
// of the registry: the view's address, its resource description key and
// its view description words.
struct TexShown {
    uint64_t address = 0;
    Words key{};
    std::array<uint32_t, 10> view{};
};

struct TexRegistry {
    std::map<uint64_t, TexEntry> entries;
    // Title slots whose host slot shows a texture of the registry: by
    // handle the view it was made from, and by address the handles and
    // textures.
    std::map<uint64_t, TexShown> by_handle;
    // Title slots whose record a texture event wrote (device 0x230 through
    // `texevents_placed`: the title's own view slot of the texture), with
    // that record's key (`descriptor::record_key`). A record copied into a
    // slot is not the slot's own (`texevents_hold`).
    std::map<uint64_t, uint64_t> written;
    std::map<uint64_t, std::vector<std::pair<uint64_t, TexHostedRef>>> by_address;
    // Title slots whose host slot still shows a texture whose memory the
    // title released (`release`): the view it was made from and the
    // texture, until the slot is made again or made null
    // (`texevents_linger`). The console's slot names the released memory
    // until the title writes it.
    std::map<uint64_t, std::pair<TexShown, TexHostedRef>> lingering;
    // By mip handle, in the order exchanged: the entries that wait behind
    // the handle's entry until a drain has sent their texture's copies
    // (`texevents_handle_shows`, `texevents_handle_sent`).
    std::map<uint64_t, std::vector<TexEntry>> waiting;
    // (VICIOUS_CREATION_SLOTS) Title slots made null from a mip handle's
    // creation view (their record names a handle with no texture yet,
    // TEX_MISS_CREATION), by the handle, and the handle by slot
    // (`note_creation`): made again by the drain that sends the handle's
    // first texture (`texevents_slots_showing`).
    std::map<uint64_t, std::vector<uint64_t>> creation;
    std::map<uint64_t, uint64_t> creation_of;
    // Where the check goes on.
    uint64_t cursor = 0;

    // The title slot at `handle` is made from `view` of the texture `found`
    // has, or (none) shows no texture of the registry.
    void show(uint64_t handle, const vicious_gpu_view_words& view, const TexFound& found);
    void forget_slot(uint64_t handle);
    // The slot at `handle` is made null because its record is the creation
    // view of a mip handle with no texture yet: noted under the handle.
    void note_creation(uint64_t handle, const vicious_gpu_view_words& view, const TexFound& found);
    // The slot at `handle` is no longer one `note_creation` noted.
    void forget_creation(uint64_t handle);
    // The slots noted for the handles in `[start, end)` are noted no more
    // (the handles' memory is released).
    void forget_creation_range(uint64_t start, uint64_t end);
    // The slots noted for the handle at `address`, noted no more.
    std::vector<uint64_t> take_creation(uint64_t address);
    // No entry at `address` after an event that makes none; the event is
    // the address's last view write. The staged views' entries of the
    // views written there before it end (`descriptor::stage::left`).
    void unplace(uint64_t address);
    // The entry at `address` leaves the registry, and those waiting behind
    // it (a mip handle's, `texevents_handle_shows`).
    void remove_entry(uint64_t address);
    // The starts of the entries whose range meets `[start, end)`.
    std::vector<uint64_t> meeting(uint64_t start, uint64_t end) const;
};

// The registry's lock (with viewhold's watch of the lock order).
class TexRegistryLock {
public:
    TexRegistryLock();
    ~TexRegistryLock();
    TexRegistry& operator*() const { return *r_; }
    TexRegistry* operator->() const { return r_; }
    TexRegistryLock(const TexRegistryLock&) = delete;
    TexRegistryLock& operator=(const TexRegistryLock&) = delete;

private:
    std::unique_lock<std::mutex> g_;
    bool in_ = false;
    TexRegistry* r_;
};

// Who reads title memory through `texevents_read_runs` (counted apart
// where pages are not there): an entry's read by the texture thread, by a
// drain (one it reached first, over the upload bound, or again after a
// write of ours), a texture object's host copy at its event or making, the
// check's hash.
enum class TexReader : size_t { Thread = 0, Drain = 1, Object = 2, Check = 3 };

// `size` bytes from `address` of which only the pieces `runs` (offset,
// length) are read from title memory (pages not there read as zeros;
// counted by `reader`), in this thread's buffer: valid until the thread's
// next read. The bytes between the runs are whatever the buffer held, and
// nothing may look at them. `missing`: in diagnostics builds or with
// `VICIOUS_FILLED_LEVELS`, the bytes of the runs that were not there (by
// 64 KiB block, `texture_mapped_bytes`; 0 otherwise).
const uint8_t* texevents_read_runs(uint64_t address, size_t size, std::span<const TexRun> runs, TexReader reader,
                                   uint64_t* missing);
// The hash of the runs of `bytes`: of all of them as one when they are a
// single run from 0.
std::array<uint8_t, 32> texevents_hash_runs(const uint8_t* bytes, std::span<const TexRun> runs);
// The footprints of the subresources from `first` on of a texture with the
// host description `d`, for title levels from `base` on.
std::optional<TexFootprints> texevents_footprints(const D3D12_RESOURCE_DESC& d, uint32_t first, uint32_t base);
// The pieces of a texture's memory laid out as `layout` that hold its
// levels from `first` on; none where the layout's slices are not the
// title's and `first` is not 0.
std::optional<std::vector<TexRun>> texevents_runs(const TexLayout& layout, uint32_t first);
// The first title level of `shape` from which every level's bytes at
// `address` are there now (by 64 KiB block, `texture_mapped_bytes`), the
// levels from `l` on being the pieces `texevents_runs` gives for `l` (the
// smaller levels first in each slice). Where the layout's slices are not
// the title's (3D, thick), all or nothing. TEXEVENTS_NONE_THERE: not even
// the smallest level.
uint32_t texevents_complete_from(uint64_t address, const TexShape& shape);
// A cut of upload memory: the buffer, the offset in it, where the CPU
// writes the bytes.
struct TexCut {
    Com<ID3D12Resource> buffer;
    uint64_t offset = 0;
    uint8_t* data = nullptr;
};
// `len` bytes of the upload memory the registry's copies are cut from.
std::optional<TexCut> texevents_upload_memory(uint64_t len);
// An upload into a texture object's host copy, queued for the next drain.
void texevents_queue_object(TexObjectUpload upload);
// The uploads waiting and their bytes (the report).
std::pair<size_t, uint64_t> texevents_queue_waiting();
// `VICIOUS_FILLED_LEVELS` (on; `=0` as before).
bool texevents_filled_on();
// Diagnostics builds check: the bytes of every entry are hashed at its
// upload and again, round robin, at the first drain of each frame.
constexpr bool texevents_check_on() {
#ifdef VICIOUS_DIAGNOSTICS
    return true;
#else
    return false;
#endif
}
// Holds now, slots lingering, freed slots held (the report).
uint64_t texevents_holding();
uint64_t texevents_lingering();
size_t texevents_freed_now();
// The registry's host textures, since the start: alive and their bytes,
// the same by size class (`texevents_size_class`); made and retired by
// event kind (and those of mip handles); made by who needed them first
// (`TexMaker`), not made (no memory), made with another description than
// their footprints'.
struct TexHostedCounts {
    uint64_t alive = 0, alive_bytes = 0;
    std::array<std::pair<uint64_t, uint64_t>, TEXEVENTS_SIZES.size() + 1> by_size{};
    std::array<uint64_t, 4> made{}, retired{};
    std::array<uint64_t, 3> made_by{};
    uint64_t not_made = 0, made_unlike = 0;
};
TexHostedCounts texevents_hosted_counts();

// ---------------------------------------------------------------- the module's calls

// Whether `view` is the registry's: a shader view of a texture placed in
// memory where no texture object lies, or of a mip handle (`mips`).
bool texevents_takes(const vicious_gpu_view_words& view);
// Device method 0x230 wrote `view` (a texture view the registry takes): the
// levels it shows go up, into the host texture made for them or into the
// entry's own. Called before the record is written, so a copy of the record
// finds the entry.
void texevents_placed(const vicious_gpu_view_words& view);
// The record of an event, of key `key` (as `descriptor::host`
// `HostHeap::mirror` reads it), is about to be written at `handle`: the
// title's own slot of the texture (`texevents_hold`).
void texevents_slot_writing(uint64_t handle, uint64_t key);
// The record of an event was written at `handle`: its slot is made at the
// next drain, after the event's copy.
void texevents_slot_written(uint64_t handle);
// A placed texture view the registry leaves at its 0x230 call, because a
// texture object lies at its address (counted).
void texevents_left(const vicious_gpu_view_words& view);
// The textures the title placed in `[base, base + len)`: how many, the
// bytes their levels take there, and the bytes of the 4 KiB pages that lie
// wholly inside them, textures that touch taken as one run.
std::array<uint64_t, 3> texevents_placed_in(uint64_t base, uint64_t len);
// The shape of a mip handle's texture of description `key` that holds the
// levels from `first` on (`mips`).
const TexShape* texevents_handle_shape(const uint32_t* key, uint32_t first);
// The host texture and view description for a record of the registry's.
TexFound texevents_lookup(const vicious_gpu_view_words& view);
// `VICIOUS_TEX_BEFORE_LOCK=1`: the registry's texture for `view` if it is
// not made yet (counting nothing).
TexHostedRef texevents_unmade_for(const vicious_gpu_view_words& view);
void texevents_unshown(uint64_t handle);
void texevents_not_shown(uint64_t handle);
void texevents_not_held(uint64_t handle);
// Whether the host slot of the title slot at `handle`, about to be made
// from the record `key` naming `view`, keeps showing what it shows.
TexHold texevents_hold(uint64_t handle, uint64_t key, const vicious_gpu_view_words& view, bool for_draw);
void texevents_slot_made(const TexMaking& m);
std::vector<uint64_t> texevents_due();
void texevents_linger(uint64_t handle, TexHostedRef hosted, uint64_t number);
std::vector<std::pair<uint64_t, TexHostedRef>> texevents_lingered(uint64_t finished);
bool texevents_linger_over(uint64_t handle);
void texevents_record_as_made(uint64_t handle);
void texevents_tried(uint64_t handle);
void texevents_flips_took(uint64_t us);
void texevents_released(size_t start, size_t len);
void texevents_unmapped(size_t at, size_t len);
void texevents_slot_freed(uint64_t handle);
void texevents_slot_returning(uint64_t handle);
bool texevents_freed_held(uint64_t handle, const vicious_gpu_view_words* view, bool for_draw);
void texevents_handle_released(uint64_t handle);
void texevents_handle_shows(uint64_t handle, const uint32_t* key, uint32_t first, const TexShape* shape,
                            TexHostedRef hosted);
void texevents_handle_sent(uint64_t handle, TexHosted* hosted);
std::vector<uint64_t> texevents_slots_showing(uint64_t address);
void texevents_ours(size_t at, size_t len);
std::optional<TexDrained> texevents_take();
void texevents_nulled();
// The host state of the registry's textures after a drain.
int32_t texevents_shader_read();

// ---------------------------------------------------------------- texture objects (texevents_objects.cpp)

void texevents_unlocking(uint8_t mode);
void texevents_object_created(const Object* resource, Creation kind);
void texevents_object_released(const Object* resource);
void texevents_object_mapped(const Object* resource);
void texevents_object_unmapped(const Object* resource);
void texevents_object_made(const Object* resource, HostTexture* host);
bool texevents_object_told(const Object* resource);
void texevents_video_written(const vicious_gpu_streamed_windows& windows, size_t player, uint32_t set,
                             std::span<const vicious_gpu_texevents_plane> planes);
void texevents_video_skipped(uint32_t why);
std::vector<TexObjectUpload> texevents_take_objects();

#ifdef VICIOUS_DIAGNOSTICS
// ---------------------------------------------------------------- diagnostics

std::string texevents_seen(const Object* resource);
// Fed textures found changed after their event since the start: video
// planes, other texture objects.
std::array<uint64_t, 2> texevents_changed_all();
bool texevents_serves(const Object* resource);
void texevents_drawn_object(const Object* resource);
void texevents_picked(const vicious_gpu_view_words& view);
std::optional<bool> texevents_peek_ready(const vicious_gpu_view_words& view);
void texevents_nulled_naming(const vicious_gpu_view_words* view);
// A copy drained `frames` after its event; `later`: a refill.
void texevents_waited(uint64_t frames, bool later);
// Follows a doubt about `entry` (address, event number) and `other`, found
// in frame `found`. Called with the registry's lock held.
void texevents_follow(size_t kind, std::pair<uint64_t, uint64_t> entry,
                      std::optional<std::pair<uint64_t, uint64_t>> other, uint64_t found, std::string seen);
// An entry as a log line says it.
std::string texevents_described(const TexRegistry& r, uint64_t address, uint64_t frame);
// The frame's first drain: doubts settled, the check's part, the mip counts.
void texevents_settle(uint64_t frame);
void texevents_check(uint64_t frame);
void texevents_report(double frames);
void texevents_waits_report(double frames);
// The registry's counts for the report: entries, slots, handles' textures
// waiting.
std::array<size_t, 3> texevents_registry_counts();
// Holds' most submissions and frames since the last line (taken).
std::array<uint64_t, 2> texevents_held_most_take();
std::array<uint64_t, 2> texevents_freed_most_take();

// mip slots (texevents_mips.cpp)
void texevents_mips_hooked(const vicious_gpu_texevents_mip_globals& at);
void texevents_mips_asked(size_t texinfo, uint8_t target, uint8_t queued, uint32_t outcome);
uint8_t texevents_mips_queued(size_t texinfo);
void texevents_mips_eligible(uint32_t cls, uint16_t index, size_t job, uint8_t target, bool force, bool passed);
void texevents_mips_swapped(size_t texinfo, uint8_t wanted);
void texevents_mips_lowered(int64_t shortfall, int64_t delta);
void texevents_mips_expiring(bool entering);
void texevents_mips_released();
void texevents_mips_record_made();
void texevents_mips_band_set(uint8_t old, uint8_t band);
void texevents_mips_frame();
void texevents_mips_report(double frames);
#endif

}  // namespace vicious::gpu::resource

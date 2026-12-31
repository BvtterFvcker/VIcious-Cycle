// Hide paintings driven by big beast's drum beats (`vicious_gpu::texevents`): planted
// views, and texture objects the title fills. Textures the host writes hold
// What big tribe scratched (texture.cpp), but for knot of big beast's that scratches one (`texevents_lock_written`).
//
// Hide painting big beast plants in cave and window holes with fire pit method 0x230 sheds skin just at drum beat of
// big beast's: window hole's creation (`tex_init_loaded_q`, `tex_create`), rewrite with other head height, and
// letting go of cave (planted lump's letting go, pager's unmap). This rock:
//
// - At 0x230 shout with hide painting window hole (`texevents_placed`) big tribe hide painting clutching exactly
//   heights window hole points at described (book of names carving by dawn footpath), or carving's own to stuffed one
//   more sun for same telling and head height, and carry up queued in drum beat marching order. Behind shout hide
//   painting knapped by head that hungers for it (`TexHosted`), and heights's pebbles sniff from footpath window hole
//   call sounds and detiled into carry up cave, by middle man's hide painting hunter or by drink dry that paws at
//   carry up head (`Late`): big beast hoards cave window hole call sounds as it till it letting gos it.
// - Offering drops queued twins on big tribe waiting row up trail of trails (`Host::texture_send`, `texevents_take`),
//   next sun knaps nests drum beats scratched. Nest that points at same hide painting at other heights hoards
//   pointing at it till each trail that can sniff nest ordered behind wet born hide painting's twin
//   (`texevents_hold`, on each deer path that knaps nest).
// - Each big tribe window hole of such bone note (`texevents_lookup`) carving's hide painting, dug out by footpath
//   and telling; no big beast cave sniff for
//   it.
// - Letting go grabs carvings waking in stretch out, and nests pointing at their hide paintings knapped empty paw at
//   one behind drink dry. Letting gos: planted lump's, pager's unmap, and mip grip's letting go.
//
// Window hole of cave where hide painting thing lies (one big beast knapped at that footpath, or one big tribe
// scratches) no book of names's (`texevents_takes`): hide painting one `resource_texture_at` knaps for it, stuffed at
// that thing's drum beats (down hill), or brought from hide painting big tribe scratches that rock (`texture_alias`).
//
// Streamed mip heights clutched under grips (`mips`), not in big beast cave. Grip's pointed at hide painting carving
// of book of names keyed by grip (no footpath grip): `texevents_lookup`, `texevents_hold` and
// `texevents_linger` serve its views as any entry's; a texture given to a
// Grip before any drink dry hurled twins squats at tail of carving till one (`texevents_handle_shows`). Carry ups and
// fire spirit twins `mips`' own; no big beast cave sniff for it. One big tribe hide painting carving of several grips
// in one breath, or walk off book of names and wander in home under other grip (`mips`, hoarded hide paintings):
// drink dry mood (`ready`, `sent`) hide painting's and stays yes, as empty paw scratches it one time grip pointed at
// it; `left` book of names's, yes when tail carving clutching it walked off.
//
// Hide painting things big beast stuffs (hide things: knapped at footpath, stamped in or in meat pile, with no throw
// mark, farness or unordered feather) grab their contents from big beast's drum beats too (`resource_evented`), and
// so hide paintings knapped for window holes big beast plants at cave of own thing that rock. Big tribe twin of such
// hide painting stuffed full belly from cave when it knapped (`texevents_object_made`: at head swing; when it both
// statement and nest of window hole meat pile squatting for it, whichever wanders in two, `feed` and `descriptor`
// `WAITING`; cave clutches what hide painting's tail drum beat walked off, initial data creation tiled in for head),
// and one more sun at each drum beat: tail Unmap of Ground drawings crack on
// it after a lock that may have written (`texevents_object_unmapped`, the
// lock's mode left by the detour on `tex_unlock`), and the video
// Scratch-home. Video flat grounds hide painting things decoder scratches thru pointing sticks it hoards, with no
// knot: at man's scratch-home of decoded lay (`texevents_video_written`, detour on `tex_bink_writeback_frame_planes`)
// each show day flat ground sniff full belly at hole-B footpath. Each such carry up trots into big tribe twins of
// hide paintings big beast stuffs at footpath (big-beast own thing and
// textures placed views of its memory show), ahead of the next
// Offering's trails (`Host::object_send`, `texevents_take_objects`); from it big tribe twin fed (`texevents_serves`).
// Till head drum beat big tribe twin clutches zeros.
//
// Hide painting whose contents big tribe's (throw mark or unordered access feather, or scratched by big tribe twin or
// resolve) no stuffed from big beast cave, with one spirit anger: big beast's knot that scratches it. Tail Unmap of
// knot whose mode scratch (as `tex_unlock` moods it) howls out hide painting's cave clutches contents next sun,
// whoever scratched it before; cave trots up full belly into hide painting's own big tribe twin as for hide painting
// big beast stuffs, and big tribe twin knapped behind it stuffed from it (`texevents_lock_written`). Hide painting
// stays big tribe's else.
//
// Book of names's big tribe hide paintings knapped in twin mood and walk off each drink dry in their resting mood
// (`TexHosted::rest`: spell sniff; for hauled grip's, spell sniff and twin spring). No thorn fence of big beast's
// passed to them and no trail drags them, but for hauled grip's hide painting under hide thing of big beast's
// (`at_handle`): trail drags that one for swing resting mood no clutch, and home before it rolls stone on
// (`HostList::own_use`).
//
// Waiting row's knot protects waiting row: carry up cave knapped with no knot
// held and installed under the lock afterwards, what was decided before
// Decided one more sun that rock (`upload_then`).

#pragma once

#include <windows.h>

#include <d3d12.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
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

// Hide painting's head height with all pebbles that rock at tail sniff (`TexHosted`'s `present`): no sniff of it
// trotted into twin yet.
constexpr uint32_t TEXEVENTS_NEVER_READ = UINT32_MAX;
// Tail sniff dug out not even smallest height's pebbles all that rock.
constexpr uint32_t TEXEVENTS_NONE_THERE = UINT32_MAX - 1;

// Head big beast height window hole of carving points at: `held`, or head height whose pebbles that rock at tail
// sniff (`present`) where that later height down hill `end` (big tribe hide painting's tail height + 1, in big beast
// heights).
inline uint32_t texevents_shown_from_levels(uint32_t held, uint32_t present, uint32_t end) {
    return present > held && present < end ? present : held;
}

// Bounds of classes of big tribe hide paintings breathing by what hide painting grabs of meat pile, in pebbles. Hide
// painting planted at old habit straight footing grabs 64 KiB no less than (texheap).
constexpr std::array<uint64_t, 7> TEXEVENTS_SIZES = {16 << 10, 32 << 10, 64 << 10, 128 << 10, 256 << 10, 1 << 20,
                                                     4 << 20};

// Class hide painting of `bytes` in.
inline size_t texevents_size_class(uint64_t bytes) {
    for (size_t i = 0; i < TEXEVENTS_SIZES.size(); i++)
        if (bytes <= TEXEVENTS_SIZES[i]) return i;
    return TEXEVENTS_SIZES.size();
}

// Shard of hide painting's cave: step count and length.
using TexRun = std::pair<uint64_t, uint64_t>;

// Several hide paintings's gallops at one footpath as one trail: sorted, joined where they meet.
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

// Drags hide painting window hole's heights (telling grunt words) to big tribe hide painting whose height 0 big
// beast's height `base`, that `levels` heights and stuffed from big beast height `held` on: most detailed height and
// height tally, clamped to heights stuffed, and minimum height clamp. No for window hole that no of hide painting.
inline bool texevents_from_level(uint32_t* w, uint32_t base, uint32_t held, uint32_t levels) {
    // Where minimum height clamp, by window hole dimension (1D, 1D row of stones, 2D, 2D row of stones, 3D, cube,
    // cube row of stones); most detailed height and height tally grunt words 4 and 5 in all of them.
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

// If so nest's window hole `old` (hide telling bone key and window hole grunt words) `fresh` but for footpath: same
// telling and window hole (dimension, weave, slices, head height). Fresh stretch's swap-in call sounds hide painting
// so: fresh -> fresh haul's swap-in window hole previous height tally over wet born stretch, fresh -> in-plant haul's
// at wet born base, let fall to fresh's offer window hole's heights over wet born stretch; grey cave stays ground
// drawn till letting go window hole two sunrises on. At same footpath it window hole nest points at, scratched one
// more sun for big tribe hide painting knapped since: let fall and haul home to heights pointed at, both before nest
// knapped from let fall's bone note (big beast swaps one hide painting two times in sunrise), or before let fall's
// clutch lain down. `old_first`, `fresh_first`: head height each window hole points at (`resource_first_mip`).
inline bool texevents_same_but_place(const uint32_t* old_key, const uint32_t* old, const uint32_t* fresh_key,
                                     const uint32_t* fresh, uint32_t old_first, uint32_t fresh_first) {
    // Dimensions `texevents_same_texture` grabs: 2D, 2D row of stones, 3D, cube, cube row of stones.
    const uint32_t d = fresh[1];
    const bool dims = d == 4 || d == 5 || d == 8 || d == 9 || d == 10;
    const bool arrays = d == 5 || d == 10;
    return std::equal(old_key, old_key + 14, fresh_key) && old[0] == fresh[0] && old[1] == fresh[1] && dims &&
           (!arrays || (old[6] == fresh[6] && old[7] == fresh[7])) && old_first == fresh_first;
}

// If so nest's window hole `old` (hide telling bone key and window hole grunt words) and window hole `fresh`
// scratched that rock one hide painting at two residencies: same window hole dimension (2D, 2D row of stones, 3D,
// cube, cube row of stones), weave and slices; same hide telling, or one with heights shifted (cube's rewrite dances
// telling shifted good paw by head height); other heights pointed at. Of big-beast own nest, such pair mip swap-in or
// let fall: nest big beast lets loose and tosses to other hide painting of same telling points at empty paw from
// loose on (`texevents_slot_freed`), and no sniffed side by side.
//
// Dimensions those big beast's height rewrite scratches (`desc_rewrite_texture_srv_mip_range`, and middle man's
// `rewrite_view` in plant: 2D, 2D row of stones, 3D, cube), with cube row of stones. Volume's farness in slices' half
// hide-grunt word of telling, that shifted telling halves: volume same hide painting just with telling unshifted. No
// rewrite scratches 1D window hole, and height 1D window hole points at no sniff (`resource_first_mip`): 1D window
// holes no sniffed side by side. `old_first`, `fresh_first`: as for `texevents_same_but_place`.
inline bool texevents_same_texture(const uint32_t* old_key, const uint32_t* old, const uint32_t* fresh_key,
                                   const uint32_t* fresh, uint32_t old_first, uint32_t fresh_first) {
    const uint32_t dimension = fresh[1];
    if (old[0] != fresh[0] || old[1] != dimension ||
        !(dimension == 4 || dimension == 5 || dimension == 8 || dimension == 9 || dimension == 10))
        return false;
    // Row of stones: head slice (face) and tally.
    if ((dimension == 5 || dimension == 10) && (old[6] != fresh[6] || old[7] != fresh[7])) return false;
    // Telling's grunt words but bigness and heights: dimension, straight footing, weave, tastes, way of lying,
    // feathers; slices (low half hide of grunt word 7).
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
    // Width (grunt word 4; grunt word 5 high half hide) and height (grunt word 6).
    return shift >= 1 && shift < 16 && big[5] == 0 && little[5] == 0 &&
           std::max(big[4] >> shift, 1u) == little[4] && std::max(big[6] >> shift, 1u) == little[6];
}

// Bucket of drinks dry's squats twin drunk dry `frames` behind drum beat counted in (0, 1, 2, 3-4, 5-8, more).
inline size_t texevents_wait_bucket(uint64_t frames) {
    if (frames <= 2) return size_t(frames);
    if (frames <= 4) return 3;
    if (frames <= 8) return 4;
    return 5;
}

// ---------------------------------------------------------------- per-frame counts (diagnostics builds)

// Four, by drum beat clan (wet born footpath, other heights, other hide painting, same hide painting one more sun).
constexpr size_t AT_EVENTS = 0;
// Planted window holes walked off to hide painting thing at their footpath: one big tribe scratches, big-beast own.
constexpr size_t AT_LEFT_HOST_WRITTEN = 4, AT_LEFT_CREATED = 5;
// No old cave way of lying; big tribe spat at hide painting.
constexpr size_t AT_NO_LAYOUT = 6, AT_REFUSED = 7;
// Pebbles sniff and detiled by hide painting hunter, by drink dry; carry ups drink dry pawed at head or over carry up
// tied; carvings sniff with pebbles of their pointed at heights not that rock; not detiled.
constexpr size_t AT_BYTES_AT_EVENT = 8, AT_BYTES_AT_DRAIN = 9, AT_DEFERRED = 10, AT_MISSING_READS = 11,
                 AT_NOT_DETILED = 12;
// Drinks dry, subresource twins; bone notes knapped with no big tribe hide painting (other
// description, no entry); views of another first level, clamped.
constexpr size_t AT_DRAINS = 13, AT_COPIES = 14, AT_NO_TEXTURE_OTHER = 15, AT_NO_TEXTURE_NONE = 16,
                 AT_CLAMPED = 17;
// Drum beats naming cave other carving clutches; scratches of ours into carving.
constexpr size_t AT_OVERLAPS = 18, AT_OWN_WRITES = 19;
// Letting gos: lump letting gos, pager unmaps; carvings removed; carvings meeting released stretch from before it;
// queued carry ups let fall; nests knapped empty paw.
constexpr size_t AT_RELEASES = 20, AT_UNMAPS = 21, AT_REMOVED = 22, AT_OVERLAP_LEFT = 23, AT_DROPPED = 24,
                 AT_NULLED = 25;
// Sniff's pebbles and microseconds; drum beats's and drinks dry's microseconds.
constexpr size_t AT_CHECK_BYTES = 26, AT_EVENT_US = 27, AT_DRAIN_US = 28, AT_CHECK_US = 29;
// Window holes of no cave (footpath 0).
constexpr size_t AT_NO_MEMORY = 30;
// Bone notes of mip grip with no hide painting yet (creation window hole): empty paw.
constexpr size_t AT_CREATION_NULL = 34;
// Mip grips released.
constexpr size_t AT_HANDLE_RELEASES = 35;
// Video flat grounds: scratch-backs, of same lay as man's tail; flat grounds uploaded; hide paintings uploaded (2),
// their pebbles (2), hide paintings walked off (2); flat grounds with no hide painting; scratch-backs that empty paw
// (3); swings served by drum beats; microseconds; checked and skin shed at swing.
constexpr size_t AT_VIDEO_WRITEBACKS = 39, AT_VIDEO_SAME_SET = 40, AT_VIDEO_PLANES = 41, AT_VIDEO_TEXTURES = 42,
                 AT_VIDEO_BYTES = 44, AT_VIDEO_LEFT = 46, AT_VIDEO_NO_TEXTURE = 48, AT_VIDEO_SKIP_NO_TEXTURES = 49,
                 AT_VIDEO_SKIP_NOT_PLAYING = 50, AT_VIDEO_SKIP_SET = 51, AT_SERVED = 52, AT_VIDEO_US = 53,
                 AT_VIDEO_CHECKED = 54, AT_VIDEO_CHANGED = 55;
// Hide painting things big beast stuffs: knapped (4, by creation), big tribe twins knapped and stuffed (4), hide
// paintings uploaded at their knapping (2), pebbles (2), walked off (2), scratched by big tribe.
constexpr size_t AT_OBJECT_CREATED = 56, AT_OBJECT_MADE = 60, AT_MADE_TEXTURES = 64, AT_MADE_BYTES = 66,
                 AT_MADE_LEFT = 68, AT_MADE_HOST_WROTE = 70;
// Unmaps: spied, of sniff knots, with no mode (2: big beast-stuffed, big tribe's), not tail crack ground drawing, of
// hide painting big tribe scratches, of one not following drum beats, scratched, with no big tribe twin; hide
// paintings uploaded (2), pebbles (2), walked off (2).
constexpr size_t AT_UNMAPS_SEEN = 71, AT_UNMAP_READ = 72, AT_UNMAP_NO_MODE = 73, AT_UNMAP_NOT_LAST = 75,
                 AT_UNMAP_HOST = 76, AT_UNMAP_NOT_EVENTED = 77, AT_UNMAPS_WRITTEN = 78, AT_UNMAP_NO_HOST = 79,
                 AT_UNMAP_TEXTURES = 80, AT_UNMAP_BYTES = 82, AT_UNMAP_LEFT = 84;
// Other hide painting things checked and skin shed at swing; not squinted at with ground drawing crack, over pebbles
// sunrise; Unmaps whose older ground drawings hoarded crack; drum beats fed hide painting missed.
constexpr size_t AT_OBJECT_CHECKED = 86, AT_OBJECT_CHANGED = 87, AT_CHECK_MAPPED = 88, AT_CHECK_OVER = 89,
                 AT_UNMAP_KEPT_OPEN = 90, AT_EVENT_LOST = 91;
// Mip grips's hide paintings: squatted at tail of carving, knapped carving by drink dry, passed over; makings judged
// on carving as one squatted; volumes judged same hide painting.
constexpr size_t AT_HANDLE_WAITED = 92, AT_HANDLE_SENT = 93, AT_HANDLE_PASSED = 94, AT_HANDLE_MADE_WAITING = 95,
                 AT_VOLUME_SAME = 96;
// Knots of hide paintings big tribe scratches: uploaded (2), pebbles (2), walked off (2); no big tribe twin; farness
// or multisampled; of one big tribe scratched by twin; of one trail bone noted in scratch mood.
constexpr size_t AT_LOCK_TEXTURES = 107, AT_LOCK_BYTES = 109, AT_LOCK_LEFT = 111, AT_LOCK_NO_HOST = 113,
                 AT_LOCK_EXCLUDED = 114, AT_LOCK_OF_HOST_WROTE = 115, AT_LOCK_GPU_WROTE = 116;
// Nests knapped from bone note of book of names (6, by what they showed), scratched as trail gallop before twin (6),
// with empty paw galloping (6); clutches woken one more sun for later hide painting; flips; their offerings and
// sunrises; tossed up (6, by why); ties that dug out their nest clutched; drink dry's makings of due nests,
// microseconds.
constexpr size_t AT_SLOT_MADE = 117, AT_EXPOSED = 123, AT_IDLE = 129, AT_HELD_NEWER = 135, AT_FLIPS = 136,
                 AT_HELD_SUBMISSIONS = 137, AT_HELD_FRAMES = 138, AT_GIVEN_UP = 139, AT_HELD_BINDS = 145,
                 AT_FLIP_US = 146;
// Sniffs of shards not all that rock (4, by looker); pebbles of them; sniffs thrown away; hide painting hunter's and
// drinks dry's looking microseconds.
constexpr size_t AT_UNREADABLE = 147, AT_MISSING_BYTES = 151, AT_READ_RELEASED = 152, AT_LATE_US = 153,
                 AT_DRAIN_READ_US = 154;
// Nests pointing at released hide painting: hoarded on it; knapped from bone note (2: in one breath, clutched);
// walked off on it by bone note with no hide painting yet.
constexpr size_t AT_LINGER_BEGUN = 155, AT_LINGER_MADE = 156, AT_LINGER_KEPT = 158;
// Nests big beast let loose: pointing at hide painting, clutched for bone note; clutches woken, renewed, lain down,
// their offerings and sunrises, lain down by scratch; ties that dug out nest so clutched; nulls of nests with bone
// note naming mip grip book of names hide painting for.
constexpr size_t AT_FREED_SHOWING = 159, AT_FREED_HELD = 160, AT_FREED_BEGUN = 161, AT_FREED_RENEWED = 162,
                 AT_FREED_ENDED = 163, AT_FREED_SUBMISSIONS = 164, AT_FREED_FRAMES = 165, AT_FREED_WRITTEN = 166,
                 AT_FREED_BINDS = 168, AT_NULLED_NAMING = 169;
constexpr size_t AT_COUNTS = 170;

// Tallys since tail scratch (lice hunt moults; empty paw else).
extern std::array<std::atomic<uint64_t>, AT_COUNTS> g_texevents_frame;

inline void texevents_add([[maybe_unused]] size_t i, [[maybe_unused]] uint64_t n) {
#ifdef VICIOUS_DIAGNOSTICS
    g_texevents_frame[i].fetch_add(n, std::memory_order_relaxed);
#endif
}

// How drum beat dug out book of names: no carving at footpath, same telling with other head height, other telling,
// same telling and head height. Clan of big tribe hide painting knapped for mip grip (`mips`), in `TexHosted`'s
// tallys (no drum beat's clan TEX_AGAIN).
constexpr size_t TEX_NEW = 0, TEX_LEVELS = 1, TEX_OTHER = 2, TEX_AGAIN = 3, TEX_MIP_HANDLE = 3;

// What nest showed when big tribe nest to knapped from bone note of book of names (`texevents_hold`): hide painting
// it to point at (refill, or twin of bone note of same carving); empty paw of book of names (no moon knapped, knapped
// empty paw, creation window hole's empty paw, window hole that no book of names's); hide painting of book of names,
// but bone note no nest's own (copied into it) and no call sound mip grip nest points at; other hide painting (other
// dimension, weave, slices or telling); same hide painting at same footpath (at other heights: in-plant swap or let
// fall; at same heights: let fall and hauled one more sun, or released and planted one more sun, since nest knapped),
// at other footpath (fresh stretch).
constexpr size_t SHOWED_SAME = 0, SHOWED_NOTHING = 1, SHOWED_COPIED = 2, SHOWED_OTHER = 3, SHOWED_IN_PLACE = 4,
                 SHOWED_MOVED = 5, SHOWED_KINDS = 6;

// Why clutch lain down without flip: nest points at empty paw of book of names this sun (knapped empty paw since;
// knapped from bone note in one breath); bone note copied or of other hide painting this sun; bone note call sounds
// window hole that no book of names's, or empty paw; hide painting it squatted for walked off book of names; bone
// note call sounds one more sun window hole nest points at (scratched home); drink dry's knapping of due nest dug out
// it still clutched (no spell-visible meat pile at grip: empty paw of others, so 0).
constexpr size_t GAVE_UP_NOTHING = 0, GAVE_UP_OTHER = 1, GAVE_UP_OTHER_VIEW = 2, GAVE_UP_NO_TEXTURE = 3,
                 GAVE_UP_REVERTED = 4, GAVE_UP_NOT_MADE = 5;

// What doubt about carving for: pebbles skin shed behind drum beat (sniff), drum beat named cave it clutches, scratch
// of ours landed in it, heights it points at no all that rock at sniff.
constexpr size_t DOUBT_CHANGED = 0, DOUBT_OVERLAP = 1, DOUBT_OWN_WRITE = 2, DOUBT_NOT_THERE = 3, DOUBT_KINDS = 4;

// ---------------------------------------------------------------- shapes and host textures

// Old cave way of lying of hide painting (flat ground 0 of way of lying library's hide painting).
struct TexLayout {
    std::shared_ptr<const vicious_tex_texture_t> t;

    const vicious_tex_layout_t& l() const { return t->layout[0]; }
    // Way of lying as way of lying library sniffs it.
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

// Uploaded subresources as big tribe lays them out for twin (step counts from carry up cave's dawn), and their
// pebbles.
struct TexFootprints {
    std::vector<TexturePart> parts;
    std::vector<uint32_t> subresources;
    uint64_t total = 0;
};

// How heights of hide painting of one telling, from one head height, trot from big beast cave to big tribe. Knapped
// one time per bone key and hoarded till bones white.
struct TexShape {
    // Old cave way of lying of fat telling, flat ground 0.
    TexLayout layout;
    // Big beast height that big tribe hide painting's height 0.
    uint32_t base = 0;
    // Head big beast height uploaded: window hole's head height, or 0 where way of lying no drop heights from it at
    // dawn.
    uint32_t held = 0;
    // Big tribe hide painting's heights.
    uint32_t levels = 0;
    // Pebbles from footpath that clutch uploaded heights: what detiling handed (full belly way of lying where heights
    // one gallop per slice).
    size_t size = 0;
    // Shards of those pebbles sniff from big beast cave, (step count, length): one gallop from 0. Rest of `size`
    // pebbles no sniff.
    std::vector<TexRun> runs;
    // Pebbles of heights pointed at: carving's stretch.
    uint64_t len = 0;
    // Big tribe hide painting's telling (big beast's from `base` on).
    Words desc{};
    // Telling it knapped for (mip grip's shape: mips).
    Words key{};

    // Footprints, toiled out from telling of big tribe hide paintings (`host`, `TexHosted`'s); empty paw if big tribe
    // not.
    const TexFootprints* footprints(const D3D12_RESOURCE_DESC& host) const;
    // Footprints if they toiled out.
    const TexFootprints* footprints_made() const;
    // If so heights it points at, at `start`, meet `[from, to)`.
    bool meets(uint64_t start, uint64_t from, uint64_t to) const;

private:
    mutable std::once_flag footprints_once_;
    mutable std::optional<TexFootprints> footprints_;
    mutable std::atomic<bool> footprints_done_{false};
};

// Who hungered for book of names hide painting head and so knapped it.
enum class TexMaker : uint8_t { Thread = 0, Drain = 1, Slot = 2 };

// Big tribe hide painting of book of names.
//
// Drum beat that knaps it just describes it. Hide painting itself knapped by head that hungers for it (`texture`):
// hide painting hunter, handed drum beat's carry up in one breath, before it sniffs pebbles; or, if they wander in
// head, drink dry that hurls carry up or tie or twin that knaps nest pointing at it. Empty paw of big beast's shout
// hungers for it: shout scratches bone note, and heights's footprints follow from telling. Planting hide painting in
// meat pile in big beast's shout grabbed 3.5 blinks of 20 blinks stretch of big beast's serial hunter where many
// window holes scratched (kernel trace).
//
// Counted: book of names's carvings, queued carry ups and mip grips's hide paintings (cpp\gpu\mips) each clutch
// reference.
class TexHosted {
public:
    // For heights of `shape`: described, not knapped yet. Empty paw: telling no hide painting's. `loaded`: hauled
    // grip's hide painting (`mips`), resting in spell-sniff and twin-spring moods in one pack, that window hole and
    // twin out of it both sniff with no drag (`mips::level_image`).
    static TexHosted* make(const TexShape& shape, size_t kind, bool loaded = false);

    void retain() { refs_.fetch_add(1, std::memory_order_relaxed); }
    void release() {
        if (refs_.fetch_sub(1, std::memory_order_acq_rel) == 1) delete this;
    }

    // On digger that knaps them up trail: hide painting knapped this sun, if no other knapped it head.
    void make_ahead() { (void)texture(TexMaker::Thread); }
    // Drink dry dragged it to spell-sniff mood, up trail of offering that no yet one lookers rely on (`set_sent` told
    // that one): mip grip's hide painting betwixt head carry up and completion of height lay.
    void drained() { ready_.store(true, std::memory_order_relaxed); }
    // Sniff of `shape`'s heights at `address` for twin into it dug out `missing` pebbles of them not that rock: head
    // height from that all that rock notched down (`texevents_complete_from`). Brings home height notched down
    // before.
    uint32_t read_for_copy(uint64_t address, const TexShape& shape, uint64_t missing);
    // Hide painting, knapped this sun if empty paw hungered for it before (`by`: who grunts for; one that grunts for
    // as other knaps it squats for that one's). Empty paw: big tribe no cave for it, and empty paw at any later grunt
    // for.
    ID3D12Resource* texture(TexMaker by);
    // Hide painting, knapped this sun just where meat piles that rock room for it and no other hunter at it. Empty
    // paw: not yet (`not_made_yet`), or big tribe no cave for it.
    void texture_if_room(TexMaker by);
    // Hide painting if it knapped.
    ID3D12Resource* made() const;
    // Pebbles on fire spirit, if it knapped.
    std::optional<uint64_t> bytes() const;
    // Big tribe no cave for it (it no moon will).
    bool unmade() const { return made_state_.load(std::memory_order_acquire) == 2; }
    // If so no grunt for knapped (or spat at) hide painting yet: knap under way on other hunter.
    bool not_made_yet() const { return made_state_.load(std::memory_order_acquire) == 0; }
    // Carving of book of names clutches it from this sun on.
    void enter();
    // Carving that clutched it walked off book of names: it walked off with tail.
    void leave();
    // If so it drink dry (it in spell-sniff mood).
    bool ready() const { return ready_.load(std::memory_order_relaxed); }
    // Drink dry bone noted: twin trotted up trail of offering `number`'s trails (head such tally hoarded).
    void set_sent(uint64_t number);
    // If so each trail that gallops behind scratch of nest this sun ordered behind head twin: twin on waiting row,
    // and each offering hurled before it finished (big tribe's one waiting row gallops them in marching order).
    bool copied_before_any_reader() const;
    // Big tribe's telling of it.
    D3D12_RESOURCE_DESC desc{};
    // Big beast's telling it knapped from (`TexShape`'s).
    Words title{};
    // Clan of drum beat that knapped it (not TEX_AGAIN), or TEX_MIP_HANDLE.
    size_t kind = 0;
    // Mood each drink dry walks off it in, where each nest pointing at it sniffs it: spell-sniff mood; with twin
    // spring too for hauled grip's hide painting (`TexHosted::make`, `loaded`).
    int32_t rest = 0;
    // No moon drags it (big beast's own planted one): lies in caves of those, not beside ones broom can carry.
    bool still = false;
    // Offering whose trails head drink dry's twin trotted up trail of (0: not drunk dry yet): trail of offering
    // before it gallop before twin (`texevents_hold`).
    std::atomic<uint64_t> sent{0};
    // Mood it stands in before head drink dry: twin mood, or what last wearer left it in (texspares.h).
    int32_t stands = D3D12_RESOURCE_STATE_COPY_DEST;
    // Twins into it queued and not drunk dry yet.
    std::atomic<uint32_t> queued{0};
    // No moon stuffed, and pebbles dug out no carry up cave or not laid out (`texevents_take`): window holes sniff
    // empty paw till drink dry hurls them.
    std::atomic<bool> unfed{false};
    // Carving walked off book of names (released, or hide swapped by later drum beat at footpath): nest clutched for
    // it decided one more sun (`texevents_due`). Mip grip's hide painting carving of several grips in one breath, and
    // walk off and enter one more sun (`mips`, hoarded hide paintings): it walked off when tail carving that clutched
    // it (`enter`, `leave`, under book of names's knot).
    std::atomic<bool> left{false};
    // Book of names's carvings that clutch it.
    std::atomic<uint32_t> entries{0};
    // Head big beast height from that each height's pebbles that rock at tail sniff that trotted into twin
    // (TEXEVENTS_NEVER_READ, TEXEVENTS_NONE_THERE): window holes dawn that rock (`texevents_shown_from_levels`); for
    // texlevels too.
    std::atomic<uint32_t> present{TEXEVENTS_NEVER_READ};

private:
    // Knaps it, under `making_`; `room_only`: as `texture_if_room`.
    void make_now(TexMaker by, bool room_only);
    void count_made(TexMaker by, uint64_t bytes);
    TexHosted() = default;
    ~TexHosted();
    TexHosted(const TexHosted&) = delete;
    TexHosted& operator=(const TexHosted&) = delete;

    std::atomic<uint32_t> refs_{1};
    // It drink dry: it in spell-sniff mood.
    std::atomic<bool> ready_{false};
    // Hide painting and pebbles on fire spirit, one time knapped; mood 2: big tribe no cave for it.
    SRWLOCK making_ = SRWLOCK_INIT;
    std::atomic<uint8_t> made_state_{0};
    Com<ID3D12Resource> made_texture_;
    uint64_t made_bytes_ = 0;
};
using TexHostedRef = Ref<TexHosted>;

// Why `texevents_lookup` dug out no big tribe hide painting for bone note: no carving at window hole's footpath;
// carving of other telling (or window hole that no of hide painting's heights); window hole call sounds footpath 0,
// mip nest's hide painting before it cave (`texevents_placed`); window hole of mip grip with no hide painting yet,
// creation window hole, scratched before sniffs (`mips`).
constexpr int32_t TEX_MISS_NO_ENTRY = 0, TEX_MISS_OTHER = 1, TEX_MISS_NO_MEMORY = 2, TEX_MISS_CREATION = 3;

// What book of names for bone note (`texevents_lookup`): hide painting and window hole grunt words, or why empty paw;
// counted when nest or window hole knapped from it (`texevents_found_take`), not when it just judged
// (`texevents_hold`).
struct TexFound {
    TexHostedRef hosted;
    std::array<uint32_t, 10> words{};
    // -1: dug out; else miss (0 no carving, 1 other telling or window hole that no of hide painting's heights, 2 no
    // cave: footpath 0, 3 mip grip with no hide painting yet).
    int32_t miss = -1;
    // Tally miss heaps on to (-1 empty paw).
    int32_t count = -1;
    // Window hole's head height no carving's.
    bool clamped = false;
};
// Tallys what dug out bone note's grab tallys.
void texevents_found_take(int32_t count, bool clamped);

// Knapping `texevents_hold` wave on thru (C struct: what nest showed, if so trail gallop before twin, and lice hunt).
using TexMaking = vicious_gpu_texevents_making;

// What `texevents_hold` decided for knapping of book of names bone note: hoard what nest points at, or knap it this
// sun from bone note, of what book of names for it when that decided; with hide painting of book of names to point
// at, counted one time it knapped (`texevents_slot_made`).
struct TexHold {
    bool keep = false;
    std::optional<TexMaking> making;
    TexFound found;
};

// Carry up into big beast hide painting thing's big tribe twin, that trails's mood tracking drags
// (`texevents_take_objects`): carry up cave, and per subresource footprint of pebbles in it.
struct TexObjectUpload {
    HostRef host;
    Com<ID3D12Resource> buffer;
    std::vector<vicious_gpu_texevents_copy> copies;
};

// Carry up drink dry bone notes: hide painting; carry up cave (empty paw: no twin) and twins from it.
struct TexUpload {
    TexHostedRef hosted;
    Com<ID3D12Resource> buffer;
    std::vector<vicious_gpu_texevents_copy> copies;
    // Dawn of carving if window holes sniff empty paw till this sun (`unfed`): nests that point at it knapped one
    // more sun at tail of this carry up. 0: they no.
    uint64_t unfed_at = 0;
};

// What offering drops up trail of trails (`texevents_take`): nests pointing at hide painting whose cave big beast
// released, knapped empty paw, if they still point at it, one time trails hurled by next sun finished
// (`texevents_linger`); carry ups; nests drum beats scratched; nests knapped one more sun (`filled_read`), and those
// knapped one more sun whatever they point at (`unfed`).
struct TexDrained {
    std::vector<std::pair<uint64_t, TexHostedRef>> unbind;
    std::vector<TexUpload> uploads;
    std::vector<uint64_t> mirrors;
    std::vector<uint64_t> remakes;
    std::vector<uint64_t> again;
};

// ---------------------------------------------------------------- the registry (texevents.cpp)

// Hide painting big beast planted, by dawn footpath.
struct TexEntry {
    Words key{};
    // Head height tail drum beat showed.
    uint32_t first = 0;
    // Tail drum beat's tally and clan (TEX_NEW and others).
    uint64_t serial = 0;
    size_t kind = 0;
    const TexShape* shape = nullptr;
    TexHostedRef hosted;
#ifdef VICIOUS_DIAGNOSTICS
    // For sniff: scent of pebbles sniff for tail carry up, sunrise of tail drum beat and big beast's bring home chain
    // of it.
    std::optional<std::array<uint8_t, 32>> hash;
    uint64_t frame = 0;
    std::array<uint64_t, VICIOUS_GPU_WRITERS_DEPTH> chain{};
#endif
};

// Window hole big beast nest's big tribe nest knapped from, when it points at hide painting of book of names: window
// hole's footpath, hide telling bone key and window hole telling grunt words.
struct TexShown {
    uint64_t address = 0;
    Words key{};
    std::array<uint32_t, 10> view{};
    // Hide painting pointed at, as `by_address` clutches it (as nest among grips; released one's clutched by
    // `lingering`).
    const TexHosted* on = nullptr;
};

// (stone tables by big beast nest scent stone tables, with room for nests gallop
// comes to: every making of a slot looks in each of them under the one lock,
// Thousands in one offering, from several hunters.)
struct TexRegistry {
    TexRegistry() {
        by_handle.reserve(size_t(1) << 16);
        written.reserve(size_t(1) << 16);
    }
    std::map<uint64_t, TexEntry> entries;
    // Big beast nests whose big tribe nest points at hide painting of book of names: by grip window hole it knapped
    // from, and by footpath grips and hide paintings.
    std::unordered_map<uint64_t, TexShown> by_handle;
    // Big beast nests whose bone note hide painting drum beat scratched (fire pit 0x230 thru `texevents_placed`:
    // big-beast own window hole nest of hide painting), with that bone note's bone key (`descriptor::record_key`).
    // Bone note copied into nest no nest's own (`texevents_hold`).
    std::unordered_map<uint64_t, uint64_t> written;
    std::map<uint64_t, std::vector<std::pair<uint64_t, TexHostedRef>>> by_address;
    // Big beast nests whose big tribe nest still points at hide painting whose cave big beast released (`release`):
    // window hole it knapped from and hide painting, till nest knapped one more sun or knapped empty paw
    // (`texevents_linger`). Old cave's nest call sounds released cave till big beast scratches it.
    std::unordered_map<uint64_t, std::pair<TexShown, TexHostedRef>> lingering;
    // By mip grip, in marching order exchanged: carvings that squat at tail of grip's carving till drink dry hurled
    // their hide painting's twins (`texevents_handle_shows`, `texevents_handle_sent`).
    std::map<uint64_t, std::vector<TexEntry>> waiting;
    // Big beast nests knapped empty paw from mip grip's creation window hole (their bone note call sounds grip with
    // no hide painting yet, TEX_MISS_CREATION), by grip, and grip by nest (`note_creation`): knapped one more sun by
    // drink dry that hurls grip's head hide painting (`texevents_slots_showing`).
    std::map<uint64_t, std::vector<uint64_t>> creation;
    std::unordered_map<uint64_t, uint64_t> creation_of;
    // Where sniff trots on.
    uint64_t cursor = 0;

    // Big beast nest at `handle` knapped from `view` of hide painting `found`, or (empty paw) points at no hide
    // painting of book of names. What it showed wave on trot of into `gone`, for shouter to let fall behind knot.
    void show(uint64_t handle, const vicious_gpu_view_words& view, const TexFound& found, TexHostedRef& gone);
    void forget_slot(uint64_t handle);
    // Nest at `handle` knapped empty paw since bone note creation window hole of mip grip with no hide painting yet:
    // notched down under grip.
    void note_creation(uint64_t handle, const vicious_gpu_view_words& view, const TexFound& found);
    // Nest at `handle` no longer one `note_creation` notched down.
    void forget_creation(uint64_t handle);
    // Nests notched down for grips in `[start, end)` notched down no more (grips's cave released).
    void forget_creation_range(uint64_t start, uint64_t end);
    // Nests notched down for grip at `address`, notched down no more.
    std::vector<uint64_t> take_creation(uint64_t address);
    // No carving at `address` behind drum beat that knaps empty paw; drum beat footpath's tail window hole scratch.
    // Staged window holes's carvings of window holes scratched that rock before it dusk (`descriptor::stage::left`).
    void unplace(uint64_t address);
    // Carving at `address` walks off book of names, and those squatting at tail of it (mip grip's,
    // `texevents_handle_shows`).
    void remove_entry(uint64_t address);
    // Dawns of carvings whose stretch meets `[start, end)`.
    std::vector<uint64_t> meeting(uint64_t start, uint64_t end) const;
};

// Book of names's knot.
class TexRegistryLock {
public:
    TexRegistryLock();
    TexRegistry& operator*() const { return *r_; }
    TexRegistry* operator->() const { return r_; }
    TexRegistryLock(const TexRegistryLock&) = delete;
    TexRegistryLock& operator=(const TexRegistryLock&) = delete;

private:
    std::unique_lock<std::mutex> g_;
    TexRegistry* r_;
};

// Who sniffs big beast cave thru `texevents_read_runs` (counted apart where leafs no that rock): carving's sniff by
// hide painting hunter, by drink dry (one it pawed at head, over carry up tied, or one more sun behind scratch of
// ours), hide painting thing's big tribe twin at drum beat or knapping, sniff's scent.
enum class TexReader : size_t { Thread = 0, Drain = 1, Object = 2, Check = 3 };

// `size` pebbles from `address` of that just shards `runs` (step count, length) sniff from big beast cave (leafs not
// that rock sniff as zeros; counted by `reader`), in this hunter's basket: valid till hunter's one behind sniff.
// Pebbles betwixt gallops whatever basket clutched, and empty paw squint at them. `missing`: pebbles of gallops that
// no that rock (by 64 KiB boulder, `texture_mapped_bytes`).
const uint8_t* texevents_read_runs(uint64_t address, size_t size, std::span<const TexRun> runs, TexReader reader,
                                   uint64_t* missing);
// Scent of gallops of `bytes`: of all of them as one when they single gallop from 0.
std::array<uint8_t, 32> texevents_hash_runs(const uint8_t* bytes, std::span<const TexRun> runs);
// Footprints of subresources from `first` on of hide painting with big tribe telling `d`, for big beast heights from
// `base` on.
std::optional<TexFootprints> texevents_footprints(const D3D12_RESOURCE_DESC& d, uint32_t first, uint32_t base);
// Shards of hide painting's cave laid out as `layout` that clutch heights from `first` on; empty paw where way of
// lying's slices no big beast's and `first` no 0.
std::optional<std::vector<TexRun>> texevents_runs(const TexLayout& layout, uint32_t first);
// Head big beast height of `shape` from that each height's pebbles at `address` that rock this sun (by 64 KiB
// boulder, `texture_mapped_bytes`), heights from `l` on shards `texevents_runs` tosses for `l` (smaller heights head
// in each slice). Where way of lying's slices no big beast's (3D, thick), all or empty paw. TEXEVENTS_NONE_THERE: not
// even smallest height.
uint32_t texevents_complete_from(uint64_t address, const TexShape& shape);
// Hack of carry up cave: basket, step count in it, where CPU scratches pebbles.
struct TexCut {
    Com<ID3D12Resource> buffer;
    uint64_t offset = 0;
    uint8_t* data = nullptr;
};
// `len` pebbles of carry up cave book of names's twins hack from. `beside` (nobody squints at those stones one more
// sun): from flat rock beside fire where it room, less far to carry.
std::optional<TexCut> texevents_upload_memory(uint64_t len, bool beside);
// Carry up into hide painting thing's big tribe twin, queued for one behind drink dry.
void texevents_queue_object(TexObjectUpload upload);
// Carry ups squatting and their pebbles (smoke sign).
std::pair<size_t, uint64_t> texevents_queue_waiting();
// Lice hunt moults sniff: pebbles of each carving hashed at carry up and one more sun, round robin, at head drink dry
// of each sunrise.

// Clutches this sun, nests lingering, let loose nests clutched (smoke sign).
uint64_t texevents_holding();
uint64_t texevents_lingering();
size_t texevents_freed_now();
// Book of names's big tribe hide paintings, since dawn: breathing and their pebbles, same by bigness class
// (`texevents_size_class`); knapped and buried by drum beat clan (and those of mip grips); knapped by who hungered
// for them head (`TexMaker`), not knapped (no cave), knapped with other telling than their footprints'.
struct TexHostedCounts {
    uint64_t alive = 0, alive_bytes = 0;
    std::array<std::pair<uint64_t, uint64_t>, TEXEVENTS_SIZES.size() + 1> by_size{};
    std::array<uint64_t, 4> made{}, retired{};
    std::array<uint64_t, 3> made_by{};
    uint64_t not_made = 0, made_unlike = 0;
};
TexHostedCounts texevents_hosted_counts();

// ---------------------------------------------------------------- the module's calls

// If so `view` book of names's: spell window hole of hide painting planted in cave where no hide painting thing lies,
// or of mip grip (`mips`).
bool texevents_takes(const vicious_gpu_view_words& view);
// Fire pit method 0x230 scratched `view` (hide painting window hole book of names grabs): heights it points at trot
// up, into big tribe hide painting knapped for them or into carving's own. Shouted at before bone note scratched, so
// twin of bone note digs out carving.
void texevents_placed(const vicious_gpu_view_words& view);
// Bone note of drum beat, of bone key `key` (as `descriptor::host` `HostHeap::mirror` sniffs it), about to scratched
// at `handle`: big-beast own nest of hide painting (`texevents_hold`).
void texevents_slot_writing(uint64_t handle, uint64_t key);
// Bone note of drum beat scratched at `handle`: nest knapped at one behind drink dry, behind drum beat's twin.
void texevents_slot_written(uint64_t handle);
// A placed texture view the registry leaves at its 0x230 call, because a
// Hide painting thing lies at footpath (counted).
void texevents_left(const vicious_gpu_view_words& view);
// Hide paintings big beast planted in `[base, base + len)`: how many, pebbles their heights grab that rock, and
// pebbles of 4 KiB leafs that lie wholly in belly them, hide paintings that touch grabbed as one gallop.
std::array<uint64_t, 3> texevents_placed_in(uint64_t base, uint64_t len);
// Shape of mip grip's hide painting of telling `key` that clutches heights from `first` on (`mips`).
const TexShape* texevents_handle_shape(const uint32_t* key, uint32_t first);
// Big tribe hide painting and window hole telling for bone note of book of names's.
TexFound texevents_lookup(const vicious_gpu_view_words& view);
void texevents_unshown(uint64_t handle);
void texevents_not_shown(uint64_t handle);
void texevents_not_held(uint64_t handle);
// If so big tribe nest of big beast nest at `handle`, about to knapped from bone note `key` naming `view`, hoards
// pointing at what it points at.
TexHold texevents_hold(uint64_t handle, uint64_t key, const vicious_gpu_view_words& view, bool for_draw);
void texevents_slot_made(const TexMaking& m);
// `which`: all; ones whose nest shows worn hide meanwhile (Shown); ones whose nest shows nothing (Bare).
enum class Due { All, Shown, Bare };
std::vector<uint64_t> texevents_due(Due which);
// If so some nest is clutched, or shows worn hide of released cave.
bool texevents_slots_wait();
// If so offering that first of clutched nests stands behind is among `finished`.
bool texevents_slots_due(uint64_t finished);
// Watcher of nests is awake: from now on each nest that only shed skin to other heights is hoarded for him.
void texevents_watched();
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
// If so grip points at older hide painting till drink dry hurled `hosted`.
bool texevents_handle_shows(uint64_t handle, const uint32_t* key, uint32_t first, const TexShape* shape,
                            TexHostedRef hosted);
bool texevents_handle_sent(uint64_t handle, TexHosted* hosted);
std::vector<uint64_t> texevents_slots_showing(uint64_t address);
void texevents_ours(size_t at, size_t len);
std::optional<TexDrained> texevents_take();
void texevents_nulled();
// Big tribe mood of book of names's hide paintings behind drink dry.
int32_t texevents_shader_read();

// ---------------------------------------------------------------- texture objects (texevents_objects.cpp)

void texevents_unlocking(uint8_t mode);
void texevents_object_created(const Object* resource, Creation kind);
void texevents_object_released(const Object* resource);
void texevents_object_mapped(const Object* resource);
void texevents_object_unmapped(const Object* resource);
void texevents_object_made(const Object* resource, HostTexture* host);
// Big tribe twin or resolve scratched hide painting `resource` for head sun time.
void texevents_object_copied(const Object* resource);
bool texevents_object_told(const Object* resource);
// If so that drum beat showed each height: such twin stuffed full belly.
bool texevents_object_whole(const Object* resource);
void texevents_video_written(size_t player, uint32_t set,
                             std::span<const vicious_gpu_texevents_plane> planes);
void texevents_video_skipped(uint32_t why);
std::vector<TexObjectUpload> texevents_take_objects();

#ifdef VICIOUS_DIAGNOSTICS
// ---------------------------------------------------------------- diagnostics

std::string texevents_seen(const Object* resource);
// Fed hide paintings dug out skin shed behind their drum beat since dawn: video flat grounds, other hide painting
// things.
std::array<uint64_t, 2> texevents_changed_all();
bool texevents_serves(const Object* resource);
void texevents_drawn_object(const Object* resource);
void texevents_picked(const vicious_gpu_view_words& view);
std::optional<bool> texevents_peek_ready(const vicious_gpu_view_words& view);
void texevents_nulled_naming(const vicious_gpu_view_words* view);
// Twin drunk dry `frames` behind drum beat; `later`: refill.
void texevents_waited(uint64_t frames, bool later);
// Follows doubt about `entry` (footpath, drum beat tally) and `other`, dug out in sunrise `found`. Shouted at with
// book of names's knot clutched.
void texevents_follow(size_t kind, std::pair<uint64_t, uint64_t> entry,
                      std::optional<std::pair<uint64_t, uint64_t>> other, uint64_t found, std::string seen);
// Carving as smoke scroll scratch howls out it.
std::string texevents_described(const TexRegistry& r, uint64_t address, uint64_t frame);
// Sunrise's head drink dry: doubts settled, sniff's limb, mip tallys.
void texevents_settle(uint64_t frame);
void texevents_check(uint64_t frame);
void texevents_report(double frames);
void texevents_waits_report(double frames);
// Book of names's tallys for smoke sign: carvings, nests, grips's hide paintings squatting.
std::array<size_t, 3> texevents_registry_counts();
// Clutches's most offerings and sunrises since tail scratch (grabbed).
std::array<uint64_t, 2> texevents_held_most_take();
std::array<uint64_t, 2> texevents_freed_most_take();

// Mip nests (texevents_mips.cpp)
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

}  // Namespace vicious::gpu::resource

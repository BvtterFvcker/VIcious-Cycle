// Streamed resources' physical chunks: written once by the loader, final from
// their placement to their release. The mechanism is finals' (class
// Streamed); this file holds what the pager says.
//
// What the title says. Every streamed resource is placed by its store's place
// function on the streaming thread, and every place function ends with
// xmem_pager_writeback_ranges_if_unaliased_q(map) (0x1450F75C0, its 31
// callers): the walk of the map's physical chunks that writes their cache
// lines back on the console when the pager's two windows are one. No place
// function writes a physical chunk, and no code of the title's was found that
// writes one afterwards. A chunk goes back to the pager through
// xmem_stream_free_single_chunk_q(address, size, is_physical) (0x144F8EB60),
// or, below 0x801 bytes (a chunk of the tiny slab, whose 4 KiB block goes back
// through that function only when it empties) and for a map with a page
// count, through xmem_resource_map_release_q (0x144F8EA40), which walks the
// map's chunks. A freed range can be handed out again at once, also to owners
// that write it and are never placed (external allocations of the request
// pool, whose tiny chunks come from the same slab).
//
// What is done with it. The front end detours the three functions
// (vicious_game's hooks, per build) and tells this file of each placed
// physical chunk (streamed_placed) and each released one (streamed_released).
// A placed chunk's range is final with a new generation; a placement over a
// final range replaces it (the tiny slab handing a range to another
// resource), a release ends it, and so does a write of the layer's own (a
// buffer placed in a chunk keeps its file's bind flags, so the GPU may write
// one). The pages of a placed chunk that hold only loaded textures' bytes,
// which are on the card under their handles from the place on, have their
// content given up (streamed_placed). The pieces of the buffers whose memory
// lies in a chunk are released by the allocator, when the memory comes back
// to it (the pager, pieces).
//
// Where the GPU reads a chunk. A buffer placed in a chunk is read at its
// piece's address (pieces), not in the chunk; anything else at the chunk's
// own address: the arena is published as both of the pager's windows (the
// pager), so the title's moves between them change nothing.
//
// Diagnostics builds count it in the frame lines (streamed_report);
// VICIOUS_STREAMED_FINAL_CHECK=1 checks the title's statement (finals).
#include "gpu/mirror/shadow.h"

#include "bridge/gpumips.h"
#include "bridge/gputexevents.h"

namespace vicious::gpu::mirror {

namespace {

constexpr const char* TARGET = "vicious_gpu::streamed";
constexpr auto RELAXED = std::memory_order_relaxed;

// finals' Class and Ended by value.
constexpr uint8_t CLASS_STREAMED = 0;
constexpr uint8_t ENDED_RELEASED = 1;
constexpr uint8_t ENDED_RELEASED_IN_MAP = 2;

#ifdef VICIOUS_DIAGNOSTICS
// Placements and releases told.
std::atomic<uint64_t> told_[2];
#endif

// The content of pages (title memory, committed; sorted, apart) goes back to
// the system, the range left committed: DiscardVirtualMemory, which on
// Windows takes the pages out of the process's working set at once; where it
// refuses, VirtualAlloc with MEM_RESET (under Wine both come to
// madvise(MADV_DONTNEED) on the range: the memory goes back at once and a
// later read finds zeros). What each did is counted (the mips' given_up).
void give_up(const std::vector<std::pair<size_t, size_t>>& pages) {
    if (pages.empty()) return;
    VICIOUS_GPU_ZONE("streamed: loaded textures' pages given up");
    uint64_t discarded = 0, reset = 0, refused = 0;
    for (auto [a, b] : pages) {
        size_t len = b - a;
        // Committed pages of a chunk the title just placed that hold only
        // loaded textures' bytes, which are on the card now and which nothing
        // reads here again (streamed_placed).
        if (DiscardVirtualMemory(reinterpret_cast<void*>(a), len) == 0) {
            discarded += len;
            continue;
        }
        // As above; the protection is ignored for a reset.
        if (VirtualAlloc(reinterpret_cast<void*>(a), len, MEM_RESET, PAGE_NOACCESS) != nullptr) reset += len;
        else refused += len;
    }
    vicious_gpu_mips_given_up(discarded, reset, refused);
}

}  // namespace

// The title placed a resource whose physical chunks are chunks (address as
// its map names it, bytes): each is final from now on, with a new
// generation, in place of any final range it overlaps. Called by the front
// end's detour of xmem_pager_writeback_ranges_if_unaliased_q, on the thread
// whose place constructors ran.
//
// The loaded textures' pages. The place's loaded textures were handed out
// with their bytes, detiled into upload memory then (the mips' hand-out of
// loaded textures), and noted for this thread. Here the 4 KiB pages that lie
// wholly inside those of this place's chunks (the mips' placed_pages) have
// their content given up to the system with the range left committed
// (give_up). Nothing reads such a page after the place: its bytes are
// textures', whose views and objects are the handles' (a view or an object in
// a resource's chunk is counted, mips); the write watch counts only writes; a
// final range is read only by a host copy that passes over it (and by the
// check, at such a copy); a piece's system copy (pieces) is a buffer's, and
// the page holds no buffer's byte. A later hand-out of the range writes it as
// ever.
void streamed_placed(std::span<const std::pair<size_t, size_t>> told) {
    VICIOUS_GPU_ZONE_FINE("streamed: chunks placed");
#ifdef VICIOUS_DIAGNOSTICS
    told_[0].fetch_add(1, RELAXED);
#endif
    std::vector<std::pair<size_t, size_t>> chunks;
    chunks.reserve(told.size());
    for (auto [title, size] : told)
        if (title != 0 && size != 0) chunks.emplace_back(title, size);
    std::vector<std::pair<size_t, size_t>> given;
    vicious_gpu_mips_placed_pages(
        reinterpret_cast<const size_t*>(chunks.data()), chunks.size(),
        [](void* ctx, size_t a, size_t b) {
            static_cast<std::vector<std::pair<size_t, size_t>>*>(ctx)->emplace_back(a, b);
        },
        &given);
    vicious_gpu_mips_placed_arena_textures(reinterpret_cast<const size_t*>(chunks.data()), chunks.size());
    static constexpr std::string_view WHAT = "a placement";
    for (auto [title, size] : chunks) {
        if (title > SIZE_MAX - size) continue;
        vicious_gpu_finals_make(CLASS_STREAMED, title, title + size, title,
                                     reinterpret_cast<const uint8_t*>(WHAT.data()), WHAT.size());
    }
    give_up(given);
}

// The title finished writing the vertices of a vertex-buffer editor copy whose
// vertex buffer is len bytes at memory (0 if the owner has no copy): its bytes
// go up into the buffer's piece (pieces). Called by the front end's detours of
// the three fill functions, after each returns.
void streamed_filled(size_t memory, size_t len) {
    VICIOUS_GPU_ZONE_FINE("streamed: filled");
    if (memory == 0 || len == 0) return;
    pieces_filled(memory, len);
}

// The title gives the physical chunk at title, size bytes, back to
// the pager: what is final there stops being so. in_map: a physical chunk of
// a map xmem_resource_map_release_q releases other than through
// xmem_stream_free_single_chunk_q. Called before the title's function runs,
// so before the range can be handed out again.
void streamed_released(size_t title, size_t size, bool in_map) {
    VICIOUS_GPU_ZONE_FINE("streamed: released");
    size_t len = std::max<size_t>(size, 1);
    // Textures the title placed there leave texevents.
    vicious_gpu_texevents_released(title, len);
#ifdef VICIOUS_DIAGNOSTICS
    told_[1].fetch_add(1, RELAXED);
#endif
    size_t end = title > SIZE_MAX - len ? SIZE_MAX : title + len;
    vicious_gpu_finals_end(title, end, in_map ? ENDED_RELEASED_IN_MAP : ENDED_RELEASED);
}

#ifdef VICIOUS_DIAGNOSTICS
// The frame lines (finals' report).
void streamed_report(double frames) {
    vicious_gpu_finals_figures c{};
    vicious_gpu_finals_class_figures(CLASS_STREAMED, &c);
    uint64_t told[2] = {told_[0].exchange(0, RELAXED), told_[1].exchange(0, RELAXED)};
    auto per = [&](uint64_t v) { return double(v) / frames; };
    auto mb = [&](uint64_t v) { return double(v) / 1e6 / frames; };
    logf(Level::Debug, TARGET,
         "  streamed chunks: now {} final ranges, {:.1f} MB; per frame {:.1f} placements of {:.1f} chunks ({:.2f} "
         "MB), {:.1f} releases; ranges ended by: a placement over them {:.1f}, a release {:.1f}, a release in a map "
         "(tiny chunks, maps going back whole) {:.1f}, a copy-back of shader writes {:.2f}, another write of ours "
         "{:.2f}; {:.2f} remaps of the runtime's over final ranges (nothing ended); since the start {} ranges ended by "
         "copy-backs (final ranges the GPU wrote)",
         c.now, double(c.now_bytes) / 1e6, per(told[0]), per(c.made), mb(c.made_bytes), per(told[1]),
         per(c.ended[0]), per(c.ended[1]), per(c.ended[2]), per(c.ended[3]), per(c.ended[4]), per(c.remaps),
         c.ever_copied_back);
    logf(Level::Debug, TARGET,
         "  streamed chunks per frame, not asked and not copied because final: buffer refreshes {:.0f} pieces {:.2f} "
         "MB ({:.0f} refreshes with nothing else to do), root views by size {:.0f} pieces {:.2f} MB ({:.0f} whole); "
         "copied once: buffer refreshes {:.0f} ({:.2f} MB), root views by size {:.0f} ({:.2f} MB); root views bound "
         "with a size: {:.0f} inside one final range, {:.1f} partly in final ranges, {:.0f} in none",
         per(c.skips[0]), mb(c.skip_bytes[0]), per(c.skipped_whole[0]), per(c.skips[1]), mb(c.skip_bytes[1]),
         per(c.skipped_whole[1]), per(c.uploads[0]), mb(c.upload_bytes[0]), per(c.uploads[1]), mb(c.upload_bytes[1]),
         per(c.views[0]), per(c.views[1]), per(c.views[2]));
    static constexpr std::array<const char*, 3> READERS = {"other readers", "buffer refreshes", "root views by size"};
    std::string readers;
    for (size_t i = 0; i < READERS.size(); i++) {
        if (!readers.empty()) readers += ", ";
        readers += std::format("{} {:.2f} MB", READERS[i], mb(c.read_inside[i]));
    }
    // finals' Reader: Once 3, Check 4.
    logf(Level::Debug, TARGET,
         "  streamed chunks per frame, read from title memory inside final ranges: {}; once per generation {:.2f} MB; "
         "by the check {:.2f} MB",
         readers, mb(c.read_inside[3]), mb(c.read_inside[4]));
    if (c.check_on)
        logf(Level::Debug, TARGET,
             "  streamed chunks checked (VICIOUS_STREAMED_FINAL_CHECK) per frame: {:.0f} ranges checksummed again "
             "({:.1f} MB read for checksums in all); since the start {} ranges whose title bytes changed while final "
             "(expected 0), {} whose bytes could not be read at their first copy (not checked)",
             per(c.checks), mb(c.check_bytes), c.ever_changed, c.ever_unreadable);
}
#endif

}  // namespace vicious::gpu::mirror

using namespace vicious::gpu::mirror;

extern "C" {

// The front end's calls.
// chunks: n pairs (address, bytes).
void vicious_gpu_streamed_placed(const size_t* chunks, size_t n) {
    streamed_placed({reinterpret_cast<const std::pair<size_t, size_t>*>(chunks), n});
}
void vicious_gpu_streamed_filled(size_t memory, size_t len) { streamed_filled(memory, len); }
// how: 0 a chunk (Release::Chunk), 1 in a map (Release::InMap).
void vicious_gpu_streamed_released(size_t title, size_t size, uint8_t how) {
    streamed_released(title, size, how == 1);
}
#ifdef VICIOUS_DIAGNOSTICS
void vicious_gpu_streamed_report(double frames) { streamed_report(frames); }
#endif

}  // extern "C"

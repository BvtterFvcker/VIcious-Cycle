// The premises of the handles' design that a run could prove wrong, and the
// periodic line: the counts per frame (diagnostics builds) and the premises
// found wrong since the start (every build).
#include "gpu/mips/table.h"

#include <format>
#include <limits>

#include "bridge/gpumem.h"

namespace vicious::gpu::mips {

namespace {

// The premises: a handle not known (not of a handle's shape, or never handed
// out); used after its release; a view or object of another description
// than the handle's; bytes landing past a buffer, at a handle, or twice in a
// buffer (requests that overlap); a buffer never completed; a level's place
// in the layout disagreeing with a read or a loaded texture's bytes; a read
// or issue with no change open; a handle of one kind used as the other; an
// object at a loaded handle in a layout that writes; a loaded handle's
// object mapped; a texture view or object in the streaming arena; a CPU
// reader's texture with an object; a level not read back; pages the system
// would not take back; of the kept textures: a mip texture with no name; a
// name found with another description; a read of a change answered from the
// store; a found texture's bytes differing from its fill; no budget for the
// card's memory.
constexpr const char* PREMISE_NAMES[PREMISES] = {
    "a handle not known",
    "a handle used after its release",
    "a view or an object of another description than the handle's",
    "bytes landing past a transient buffer, at a handle, or twice in a buffer",
    "a buffer never completed (a view of levels whose reads have not landed, a release with reads to land, a failed "
    "read)",
    "a level's place in the layout disagreeing with a read's or a loaded texture's bytes or size",
    "a read or an issue with no change open",
    "a handle of one kind used as the other (a mip handle's call with a loaded handle, or the reverse)",
    "a resource object at a loaded handle asked for in a layout that writes",
    "a loaded handle's resource object mapped",
    "a texture view or object in a resource's chunk of the streaming arena (must be none: loaded textures are at their "
    "handles)",
    "a CPU reader's loaded texture with a resource object (its state is the title's lists')",
    "a loaded texture's level not read back",
    "loaded textures' pages the system would not take back",
    "a mip texture with no name (no file record for its texinfo, or the texinfo before its file's table): never kept",
    "a name found in the store with another description than the change's (the name does not name one texture)",
    "a read made for a change answered from the store",
    "a piece of a found texture detiled again differs from what filled it (VICIOUS_KEPT_CHECK; expected 0)",
    "no budget reported for the card's memory (nothing is kept)",
};

#ifdef VICIOUS_DIAGNOSTICS
uint64_t saturating_sub(uint64_t a, uint64_t b) { return a > b ? a - b : 0; }
#endif

}  // namespace

std::array<std::atomic<uint64_t>, PREMISES> g_wrong{};
std::array<std::atomic<uint64_t>, COUNTS> g_frame{};

void premise_said(size_t kind, const std::string& what) {
    logf(Level::Warn, TARGET,
         "mip handles: a premise is wrong: {}: {} (said once; counted in the line \"mip handles: premises\")",
         PREMISE_NAMES[kind], what);
}

// The drain made `n` slots showing a handle again.
void remade(uint64_t n) { add(SLOTS_REMADE, n); }

// The periodic line, beside the allocator's: in a diagnostics build the
// handles' counts per frame; in every build the premises found wrong since
// the start, when one of the counts moved since the line last said them.
void line(double frames) {
#ifdef VICIOUS_DIAGNOSTICS
    std::array<double, COUNTS> c{};
    for (size_t i = 0; i < COUNTS; i++) c[i] = double(g_frame[i].exchange(0, RELAXED)) / frames;
    auto mb = [&](size_t i) { return c[i] / 1e6; };
    bool any = false;
    for (double n : c) any = any || n > 0.0;
    if (any) {
        size_t live = 0, buffers = 0;
        with_mips([&](Mips& m) {
            for (const Slot& s : m.slots) live += s.record ? 1 : 0;
        });
        {
            Buffers& all = mips::buffers();
            std::lock_guard g(all.lock);
            buffers = all.by_address.size();
        }
        logf(Level::Debug, TARGET,
             "mip handles per frame: handed out {:.2f} whole, {:.2f} in place; level sets grown {:.2f}, shrunk {:.2f}; "
             "released {:.2f}; reads into transient buffers {:.2f}, {:.2f} MB (new blocks {:.2f}, {:.1f} MB idle); detiled {:.2f} MB (reads with no upload "
             "memory {:.2f}, slices not detiled {:.2f}); card copies {:.1f} subresources, {:.2f} MB; views of handles "
             "through device 0x230 {:.2f}; textures exchanged {:.2f}, slots made again {:.1f}; resource objects "
             "asked for at a handle {:.2f}; now {} handles, {} buffers waiting for bytes",
             c[HANDED_WHOLE], c[HANDED_IN_PLACE], c[GROWN], c[SHRUNK], c[RELEASED], c[READS], mb(READ_BYTES),
             c[BLOCKS_MADE], double(blocks_idle()) / 1e6, mb(DETILED_BYTES), c[NO_UPLOAD], c[NOT_DETILED], c[CARD_COPIES], mb(CARD_BYTES),
             c[VIEWS_DEVICE], c[EXCHANGED], c[SLOTS_REMADE], c[OBJECTS_ASKED], live, buffers);
        const double images = std::max(c[IMAGES_CARD], std::numeric_limits<double>::min());
        logf(Level::Debug, TARGET,
             "loaded handles per frame: handed out {:.2f}, released {:.2f} ({:.2f} named by nothing when made); "
             "detiled at the place {:.2f} MB; resource objects made at a handle {:.2f}; level images from upload "
             "memory {:.2f}, read back from the card {:.2f} (waited {:.3f} ms each); pages given up {:.3f} MB "
             "(discarded {:.3f}, reset {:.3f}); texture bytes on shared pages {:.3f} MB; textures outside the arena "
             "{:.2f} ({:.3f} MB); noted textures not taken (released, or outside the place's chunks) {:.2f}",
             c[LOADED_HANDED], c[LOADED_RELEASED], c[UNNAMED], mb(LOADED_BYTES), c[OBJECTS_MADE], c[IMAGES_UPLOAD],
             c[IMAGES_CARD], c[WAIT_US] / 1e3 / images, mb(DISCARDED_BYTES) + mb(RESET_BYTES), mb(DISCARDED_BYTES),
             mb(RESET_BYTES), mb(SHARED_BYTES), c[OUTSIDE_ARENA], mb(OUTSIDE_BYTES), c[NOTES_UNUSED]);
    }
    size_t kept = 0, stored = 0;
    uint64_t kept_bytes = 0;
    with_mips([&](Mips& m) {
        kept = m.store.kept.size();
        kept_bytes = m.store.kept_bytes;
        stored = m.store.by_name.size();
    });
    constexpr size_t FOUND[] = {FROM_SHOWN, FROM_KEPT, NOT_FOUND, KEPT_ENTERED, DROPPED, CHECK_COMPARED,
                                CHECK_UNCOMPARED};
    bool found = false;
    for (size_t i : FOUND) found = found || c[i] > 0.0;
    if (kept > 0 || found) {
        std::string card = "not reported";
        vicious_gpu_figures f{};
        if (vicious_gpu_cardmem_figures(&f) != 0) {
            const uint64_t target = vicious_gpu_cardmem_target(&f), reserve = vicious_gpu_cardmem_reserve(&f);
            std::string heaps;
            uint64_t hb[2] = {0, 0};
            if (vicious_gpu_texheap_bytes(hb) != 0) {
                heaps = std::format(
                    "; the host textures' heaps: {} MB, {} MB of them free ({} MB asked free by the budget now)",
                    hb[0] >> 20, saturating_sub(hb[0], hb[1]) >> 20, saturating_sub(f.used + reserve, target) >> 20);
            }
            card = std::format("{} MB in use against a target of {} MB (a budget of {} MB, the reserve {} MB){}",
                               f.used >> 20, target >> 20, f.budget >> 20, reserve >> 20, heaps);
        }
        logf(Level::Debug, TARGET,
             "kept mip textures per frame: changes answered from a shown texture {:.2f}, from a kept one {:.2f}, not "
             "found {:.2f}; reads not made {:.2f}, {:.2f} MB; textures kept {:.2f}, dropped for the limit {:.2f} "
             "({:.2f} MB), kept ones replaced by a new texture of their name {:.2f}, new textures of a name shown "
             "elsewhere (not indexed) {:.2f}; the check: pieces compared {:.1f}, different {:.2f} (expected 0), with "
             "nothing to compare {:.1f}; now {} kept textures, {:.1f} MB, {} shown; the card: {}",
             c[FROM_SHOWN], c[FROM_KEPT], c[NOT_FOUND], c[READS_SAVED], mb(READ_BYTES_SAVED), c[KEPT_ENTERED],
             c[DROPPED], mb(DROPPED_BYTES), c[SUPERSEDED], c[NOT_INDEXED], c[CHECK_COMPARED], c[CHECK_DIFFERENT],
             c[CHECK_UNCOMPARED], kept, double(kept_bytes) / 1e6, stored - kept, card);
    }
#else
    (void)frames;
#endif
    // Said when a count moved since the line last said them: the counts only
    // rise, so their sum tells.
    static std::atomic<uint64_t> said{0};
    std::array<uint64_t, PREMISES> wrong{};
    uint64_t sum = 0;
    for (size_t i = 0; i < PREMISES; i++) {
        wrong[i] = g_wrong[i].load(RELAXED);
        sum += wrong[i];
    }
    if (sum != said.exchange(sum, RELAXED)) {
        std::string all;
        for (size_t i = 0; i < PREMISES; i++) {
            if (wrong[i] == 0) continue;
            if (!all.empty()) all += "; ";
            all += std::format("{} {}", PREMISE_NAMES[i], wrong[i]);
        }
        logf(Level::Warn, TARGET, "mip handles: premises found wrong since the start (each said once): {}", all);
    }
}

}  // namespace vicious::gpu::mips

// Diagnostics: the textures behind two picture faults, named where the
// other lines only total them. Counts
// only; nothing here changes what is drawn.
//
// - Texture views stages bind (the table and list entries a stage names,
//   `draw` `readable`) whose host texture lacks the bytes of a
//   level inside the view's level range: for a texture of
//   `texevents`' registry, its levels from the one its last read
//   found all there ([`texlevels_bound`]); for a texture object whose host
//   copy the title's events feed, whether pages were missing at its last
//   fill. By texture, most bound first. Programs that pick textures by an
//   index they compute read the heap without a bind: they are not seen
//   here.
// - Host slots made at once to show a registry texture while a list that
//   may run before its first copy was unfinished (what the hold of
//   `texevents::hold` does not cover), by what the slot showed, and
//   of them those a list of a submission not finished then had bound
//   through a table entry ([`texlevels_bind`], [`texlevels_submitted`],
//   [`texlevels_in_flight`]): a draw that read the new texture before its
//   copy.
#include "gpu/resource/resource.h"

#ifdef VICIOUS_DIAGNOSTICS

#include <algorithm>
#include <array>
#include <unordered_map>

#include "bridge/gpumem.h"

namespace vicious::gpu::resource {

namespace {

constexpr std::string_view TEXLEVELS_TARGET = "vicious_gpu::texlevels";

/// `texevents`' marks of a registry texture's first level with
/// bytes there (defined there: `VICIOUS_FILLED_LEVELS` reads them in every
/// build): no read of it copied any; none of its levels there.
constexpr uint32_t LEVEL_NEVER_READ = UINT32_MAX;
constexpr uint32_t LEVEL_NONE_THERE = UINT32_MAX - 1;

/// Not a kind of its own: a registry view whose first level is finer than
/// the host texture holds (the view is clamped to the levels held, so the
/// texture is drawn coarser than the title shows it).
constexpr size_t LEVEL_CLAMPED = 6;
constexpr size_t LEVEL_KINDS = 7;
constexpr const char* LEVEL_KIND_NAMES[LEVEL_KINDS] = {
    "all there",
    "first copy not drained",
    "no bytes ever copied",
    "pages of a viewed level not there at its read",
    "fed",
    "fed, pages not there at its last fill",
    "viewed finer than held",
};

/// Whether a bind of this kind names its texture in the line's table.
bool level_lacking(size_t kind) {
    return kind == TEXLEVELS_NEVER || kind == TEXLEVELS_MISSING || kind == TEXLEVELS_OBJ_MISSING;
}

struct LevelTexEq {
    bool operator()(const vicious_gpu_texlevels_tex& a, const vicious_gpu_texlevels_tex& b) const {
        return a.address == b.address && a.bytes == b.bytes && a.width == b.width && a.height == b.height &&
               a.slices == b.slices && a.mips == b.mips && a.format == b.format &&
               (a.registry != 0) == (b.registry != 0);
    }
};

struct LevelTexHash {
    size_t operator()(const vicious_gpu_texlevels_tex& t) const {
        uint64_t h = 1469598103934665603ull;
        auto mix = [&h](uint64_t v) {
            h ^= v;
            h *= 1099511628211ull;
        };
        mix(t.address);
        mix(t.bytes);
        mix(t.width);
        mix(uint64_t(t.height) << 32 | t.slices);
        mix(uint64_t(t.mips) << 32 | t.format);
        mix(t.registry != 0 ? 1 : 0);
        return size_t(h);
    }
};

/// What the binds of one texture found, since the last line.
struct LevelRow {
    uint64_t binds[LEVEL_KINDS] = {};
    /// The last bind's viewed levels (first, end), the first level the
    /// host texture holds, and the first whose bytes were there (registry;
    /// [`NEVER_READ`], [`NONE_THERE`]).
    uint32_t viewed_first = 0, viewed_end = 0;
    uint32_t held = 0;
    uint32_t present = 0;
};

std::atomic<uint64_t> LEVEL_BOUND[LEVEL_KINDS];
/// (This and the maps below are made once and never destroyed.)
using LevelRows = std::unordered_map<vicious_gpu_texlevels_tex, LevelRow, LevelTexHash, LevelTexEq>;
std::mutex& level_rows_lock = *new std::mutex;
LevelRows& LEVEL_ROWS = *new LevelRows;

/// What the slot showed when it was made at once from a registry record
/// while a list that may run before the new texture's copy was unfinished
/// (as `texevents`' `SHOWED_` classes): the same texture, nothing,
/// a texture with the record copied into the slot, another texture, the
/// same texture at other levels in place, at another address (the last two
/// are held, not made at once).
constexpr size_t SHOWED_CLASSES = 6;
constexpr const char* SHOWED_NAMES[SHOWED_CLASSES] = {
    "the same texture",
    "nothing",
    "a texture, the record copied",
    "another texture",
    "the same texture at other levels in place",
    "at another address",
};
constexpr size_t BEFORE_KINDS = 2;
constexpr const char* BEFORE_NAMES[BEFORE_KINDS] = {"the slot's own record (an event's)", "a record copied into it"};

/// Since the last line: makings at once while exposed, by class, and of
/// them bound by a list in flight ([0], [1]); holds begun while exposed,
/// and of them bound in flight (the reads the hold kept on the old
/// texture); of "another texture", those whose view is the slot's old one
/// but for its address (the same description and first level: a fresh
/// range's swap-in or drop as the title writes it), and of those the ones
/// whose old texture is still in the registry (it could have stood in);
/// of "nothing", by what the slot was made from before.
using TwoCounts = std::atomic<uint64_t>[2];
TwoCounts AT_ONCE[SHOWED_CLASSES];
TwoCounts HELD;
/// Of the holds begun so exposed, those of a slot whose old view is the new
/// one but for its address (a fresh range's swap-in), and of them bound in
/// flight.
TwoCounts HELD_SAME_LEVELS;
TwoCounts MOVED[2];
TwoCounts NOTHING_BEFORE[BEFORE_KINDS];
/// Since the start: makings at once bound in flight, for the first named.
std::atomic<uint64_t> EXPOSED_NAMED{0};

/// By title slot (its record's handle): the last two submissions whose
/// lists bound it through a table entry, newest first.
std::mutex& level_stamps_lock = *new std::mutex;
std::unordered_map<uint64_t, std::array<uint64_t, 2>>& LEVEL_STAMPS =
    *new std::unordered_map<uint64_t, std::array<uint64_t, 2>>;
/// By host list (its address): the title slots of texture views its
/// table entries bound since its reset.
std::mutex& level_binds_lock = *new std::mutex;
std::unordered_map<size_t, std::vector<uint64_t>>& LEVEL_BINDS = *new std::unordered_map<size_t, std::vector<uint64_t>>;

constexpr auto RELAXED = std::memory_order_relaxed;

}  // namespace

bool texlevels_bound(size_t kind, bool clamped) {
    LEVEL_BOUND[std::min(kind, LEVEL_KINDS - 1)].fetch_add(1, RELAXED);
    if (clamped) LEVEL_BOUND[LEVEL_CLAMPED].fetch_add(1, RELAXED);
    return level_lacking(kind) || clamped;
}

void texlevels_row(size_t kind, bool clamped, const vicious_gpu_texlevels_tex& tex, uint32_t first, uint32_t end,
                   uint32_t held, uint32_t present) {
    std::lock_guard g(level_rows_lock);
    LevelRow& row = LEVEL_ROWS[tex];
    row.binds[std::min(kind, LEVEL_KINDS - 1)] += 1;
    if (clamped) row.binds[LEVEL_CLAMPED] += 1;
    row.viewed_first = first;
    row.viewed_end = end;
    row.held = held;
    row.present = present;
}

bool texlevels_exposed(size_t cls, bool held, int32_t moved, uint8_t before, bool in_flight) {
    uint64_t i = in_flight ? 1 : 0;
    if (held) {
        HELD[0].fetch_add(1, RELAXED);
        HELD[1].fetch_add(i, RELAXED);
        if (moved >= 0) {
            HELD_SAME_LEVELS[0].fetch_add(1, RELAXED);
            HELD_SAME_LEVELS[1].fetch_add(i, RELAXED);
        }
        return false;
    }
    cls = std::min(cls, SHOWED_CLASSES - 1);
    AT_ONCE[cls][0].fetch_add(1, RELAXED);
    AT_ONCE[cls][1].fetch_add(i, RELAXED);
    if (moved >= 0) {
        MOVED[0][0].fetch_add(1, RELAXED);
        MOVED[0][1].fetch_add(i, RELAXED);
        if (moved > 0) {
            MOVED[1][0].fetch_add(1, RELAXED);
            MOVED[1][1].fetch_add(i, RELAXED);
        }
    }
    if (cls == 1) {
        size_t b = std::min(size_t(before), BEFORE_KINDS - 1);
        NOTHING_BEFORE[b][0].fetch_add(1, RELAXED);
        NOTHING_BEFORE[b][1].fetch_add(i, RELAXED);
    }
    return in_flight && EXPOSED_NAMED.fetch_add(1, RELAXED) < 16 && enabled(Level::Warn, TEXLEVELS_TARGET);
}

void texlevels_named(size_t cls, std::string_view name) {
    logf(Level::Warn, TEXLEVELS_TARGET,
         "texture events: a slot was made at once to show a texture whose copy had not run, and a list of a "
         "submission not finished then had bound it (a draw read the texture before its bytes) showed=\"{}\" "
         "texture={}",
         SHOWED_NAMES[std::min(cls, SHOWED_CLASSES - 1)], name);
}

void texlevels_bind(size_t list, uint64_t handle) {
    std::lock_guard g(level_binds_lock);
    std::vector<uint64_t>& v = LEVEL_BINDS[list];
    if (v.empty() || v.back() != handle) v.push_back(handle);
}

void texlevels_reset(size_t list) {
    std::lock_guard g(level_binds_lock);
    LEVEL_BINDS.erase(list);
}

void texlevels_submitted(size_t list, uint64_t number) {
    std::vector<uint64_t> handles;
    {
        std::lock_guard g(level_binds_lock);
        auto found = LEVEL_BINDS.find(list);
        if (found != LEVEL_BINDS.end()) handles = found->second;
    }
    if (handles.empty()) return;
    std::lock_guard g(level_stamps_lock);
    for (uint64_t h : handles) {
        std::array<uint64_t, 2>& s = LEVEL_STAMPS[h];
        if (s[0] != number) s = {number, s[0]};
    }
}

bool texlevels_in_flight(uint64_t handle, uint64_t before) {
    uint64_t finished = vicious_gpu_finished();
    std::lock_guard g(level_stamps_lock);
    auto found = LEVEL_STAMPS.find(handle);
    if (found == LEVEL_STAMPS.end()) return false;
    for (uint64_t n : found->second)
        if (n > finished && n < before) return true;
    return false;
}

void texlevels_report(double frames) {
    auto per = [frames](uint64_t n) { return double(n) / frames; };
    uint64_t b[LEVEL_KINDS];
    for (size_t k = 0; k < LEVEL_KINDS; k++) b[k] = LEVEL_BOUND[k].exchange(0, RELAXED);
    std::vector<std::pair<vicious_gpu_texlevels_tex, LevelRow>> rows;
    {
        std::lock_guard g(level_rows_lock);
        rows.assign(LEVEL_ROWS.begin(), LEVEL_ROWS.end());
        LEVEL_ROWS.clear();
    }
    auto total = [](const LevelRow& r) {
        uint64_t t = 0;
        for (uint64_t n : r.binds) t += n;
        return t;
    };
    std::sort(rows.begin(), rows.end(), [&total](const auto& x, const auto& y) {
        uint64_t tx = total(x.second), ty = total(y.second);
        if (tx != ty) return tx > ty;
        return x.first.address < y.first.address;
    });
    auto level = [](uint32_t l) -> std::string {
        if (l == LEVEL_NEVER_READ) return "(no read copied)";
        if (l == LEVEL_NONE_THERE) return "none";
        return std::to_string(l);
    };
    std::string top;
    for (size_t i = 0; i < rows.size() && i < 16; i++) {
        const auto& [t, r] = rows[i];
        std::string why;
        for (size_t k = 0; k < LEVEL_KINDS; k++) {
            if (r.binds[k] == 0 || !(level_lacking(k) || k == LEVEL_CLAMPED)) continue;
            if (!why.empty()) why += ", ";
            why += std::format("{} {:.1f}", LEVEL_KIND_NAMES[k], per(r.binds[k]));
        }
        if (i > 0) top += "; ";
        top += std::format(
            "{} {:#x}+{:#x} {}x{}x{} format {} levels {}: viewed {}-{}, held from {}, bytes there from {}: {}",
            t.registry != 0 ? "placed" : "object", t.address, t.bytes, t.width, t.height, t.slices, t.format, t.mips,
            r.viewed_first, r.viewed_end > 0 ? r.viewed_end - 1 : 0, r.held, level(r.present), why);
    }
    logf(Level::Debug, TEXLEVELS_TARGET,
         "  texture views stages bound lacking levels, per frame (table and list entries a stage names; programs "
         "that pick textures by index are not seen): registry textures with every viewed level's bytes there {:.1f}, "
         "their first copy not drained at the bind (it runs before the list) {:.1f}; lacking the bytes of a viewed "
         "level: no bytes ever copied (uploads dropped) {:.2f}, pages of a viewed level not there at the last read "
         "(zeros) {:.2f}; viewed from a level finer than the host texture holds (clamped, drawn coarser) {:.2f}; "
         "texture objects fed by the title's events {:.1f}, fed with pages not there at the last fill {:.2f}; by "
         "texture, most bound first ({} textures) [{}]",
         per(b[TEXLEVELS_FULL]), per(b[TEXLEVELS_NOT_DRAINED]), per(b[TEXLEVELS_NEVER]), per(b[TEXLEVELS_MISSING]),
         per(b[LEVEL_CLAMPED]), per(b[TEXLEVELS_OBJ_FED]), per(b[TEXLEVELS_OBJ_MISSING]), rows.size(), top);
    auto two = [&per](TwoCounts& a) {
        uint64_t n = a[0].exchange(0, RELAXED), f = a[1].exchange(0, RELAXED);
        return std::format("{:.2f} ({:.2f})", per(n), per(f));
    };
    std::string at_once;
    for (size_t c = 0; c < SHOWED_CLASSES; c++) {
        if (c > 0) at_once += ", ";
        at_once += std::format("{} {}", SHOWED_NAMES[c], two(AT_ONCE[c]));
    }
    std::string before;
    for (size_t c = 0; c < BEFORE_KINDS; c++) {
        if (c > 0) before += ", ";
        before += std::format("{} {}", BEFORE_NAMES[c], two(NOTHING_BEFORE[c]));
    }
    // The rest is read (and taken) only for a line that is written.
    if (!enabled(Level::Debug, TEXLEVELS_TARGET)) return;
    std::string moved = two(MOVED[0]);
    std::string moved_alive = two(MOVED[1]);
    std::string held = two(HELD);
    std::string held_same = two(HELD_SAME_LEVELS);
    log(Level::Debug, TEXLEVELS_TARGET,
        std::format(
            "  texture events per frame, slots made at once to show a registry texture while a list that may run "
            "before its copy was unfinished (what holds do not cover), and in brackets of them those a list of a "
            "submission not finished at the write had bound through a table entry (a draw read the texture before "
            "its copy; programs that pick by index are not seen), by what the slot showed: [{}]; of \"another "
            "texture\", the slot's old view but for its address (same description and first level: a fresh range's "
            "swap-in, held now, so 0) {}, of them with the old texture still in the registry {}; of \"nothing\", by "
            "whose the record is: [{}]; holds begun while so exposed {} (in brackets: reads the hold kept on the old "
            "texture), of them of the slot's old view but for its address {}",
            at_once, moved, moved_alive, before, held, held_same));
}

}  // namespace vicious::gpu::resource

using namespace vicious::gpu::resource;

extern "C" {

void vicious_gpu_texlevels_bind(size_t list, uint64_t handle) { texlevels_bind(list, handle); }

void vicious_gpu_texlevels_reset(size_t list) { texlevels_reset(list); }

void vicious_gpu_texlevels_submitted(size_t list, uint64_t number) { texlevels_submitted(list, number); }

}  // extern "C"

#endif  // VICIOUS_DIAGNOSTICS

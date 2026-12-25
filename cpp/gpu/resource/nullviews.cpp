// Diagnostics: placed texture views that draws read as null.
//
// A placed texture view (device 0x230, no resource object) gets its host
// view from the registry of texevents, or at an object's memory from the
// resource resource::texture_at makes for it. Either can leave the host slot
// null. Counted here per stage bind (a draw's or a dispatch's stage whose
// tables are made): the table entries it reads that hold such a view made
// null, by why and by the stage's program (named by its hash, as the drop
// lines name them), the first few logged in full. Buffer views read as null
// are counted the same way, by their own reasons, on a line of their own,
// and so are the buffer views stages read through raw handles that are
// structured on the host (NULLVIEWS_MISMATCH).
// Apart from the reads: the buffer views made, by how, and those made null,
// by the path that made them and why, on every path (the title slots as the
// title writes them, the title slots made for a draw, the views of a stage's
// lists, root views).
//
// Why a placed texture view's host slot reads nothing (0: it does not).
// Registry: no entry at the address; an entry of another description; the
// view names address 0 (a mip slot's texture before its levels); the host
// refuses the view (levels, slices, format). Made, but its texture's first
// copy is not drained yet (it is before the list runs). At an object's
// memory: no resource made at the address; the resource has no host texture;
// the host refuses the view. Registry again: a view of a mip handle with no
// texture yet (its creation view, mips), null until the title's next view
// write for it (no draw is to read it before then).
//
// NULLVIEWS_MISMATCH is not null: a structured view whose bytes do not start
// on 16 of its host copy, made structured. Translated shaders read untyped
// buffers through raw handles, and D3D12 leaves a raw read through a
// structured view undefined. None is made so: such a view is made raw from
// the 16 bytes at or below its start (the descriptor host's raw_window); the
// count says so.
#include "gpu/resource/views.h"
#include "gpu/diag/flicker.h"

#ifdef VICIOUS_DIAGNOSTICS

#include <algorithm>
#include <map>

namespace vicious::gpu::resource {

namespace {

constexpr std::string_view TARGET = "vicious_gpu::nullviews";
constexpr auto RELAXED = std::memory_order_relaxed;
constexpr size_t REASONS = NULLVIEWS_REASONS;

constexpr std::array<std::string_view, REASONS> NAMES = {
    "",
    "no entry",
    "another description",
    "no memory (address 0)",
    "refused by the host",
    "made, its texture not yet copied",
    "at an object's memory: no resource",
    "at an object's memory: no host texture",
    "at an object's memory: refused by the host",
    "a mip handle's view before its texture (its creation view)",
    "no host copy",
    "not on an element of its copy (a buffer of its own)",
    "not on an element, no buffer on the grid",
    "typeless, channels under 32 bits",
    "no elements",
    "no element inside its copy",
    "raw, refused by the host",
    "refused by the host (format, stride)",
    "unordered, copy not writable",
    "structured, not on 16 bytes (read raw)",
    "root view not on 16 bytes, its program adds no bias",
};

// The path that makes a buffer view (nullviews_path): a title slot as the
// title writes it (device calls, copies of descriptors); a title slot made
// for a draw (its tables, and the whole heap for programs that pick buffers
// by an index they compute); a view of a stage's lists (staged, or a list's
// single slot); a root view.
constexpr size_t PATHS = 4;
constexpr std::array<std::string_view, PATHS> PATH_NAMES = {
    "title slots as written",
    "title slots made for a draw",
    "views of lists",
    "root views",
};
// Buffer views made null since the last line, by path and why.
std::atomic<uint64_t> g_made_null[PATHS][REASONS];

// Typed buffer views made, since the last line: not on an element of their
// copy, made on a buffer of the same bytes on the grid (the shadow's
// on_element), all, then of 12-byte elements; typeless typed views made as
// their float format.
std::atomic<uint64_t> g_buffer_made[3];
// Buffer views made (not null) since the last line, shader views and
// unordered access views, by how: a structured view as a raw view from the
// 16 bytes at or below its bytes, by the bytes it begins early (0, 4, 8, 12:
// the descriptor host's raw_window), and the title's raw view likewise; a
// structured view left structured as its bytes do not start on 16
// (NULLVIEWS_MISMATCH; none is, any start on 4 is made raw); one left
// structured for its stride or size; a typed view.
std::atomic<uint64_t> g_buffer_how[2][NULLVIEWS_HOWS];
constexpr std::array<std::string_view, NULLVIEWS_HOWS> HOW_NAMES = {
    "structured as raw, shift 0",
    "structured as raw, shift 4",
    "structured as raw, shift 8",
    "structured as raw, shift 12",
    "the title's raw, shift 0",
    "the title's raw, shift 4",
    "the title's raw, shift 8",
    "the title's raw, shift 12",
    "structured, not on 16 bytes",
    "structured (stride or size)",
    "typed",
};

// A table entry of a stage bind that reads a null placed texture view.
struct Seen {
    uint8_t why;
    // Root parameter and the entry's dword offset in the table.
    uint8_t slot;
    uint32_t offset;
    // The view's resource description and its own (descriptor's
    // View::Placed).
    std::array<uint32_t, 14> resource;
    std::array<uint32_t, 16> desc;
};

// Why the last placed texture view this thread made reads nothing.
thread_local uint8_t t_made = 0;
// The null entries of the stage bind this thread records.
thread_local std::vector<Seen> t_stage;
// The null buffer entries of that stage bind, by why.
thread_local std::vector<uint8_t> t_buffer_stage;
// Its entries read raw through a structured view (NULLVIEWS_MISMATCH).
thread_local uint64_t t_mismatch_stage = 0;
// The path making views on this thread (NULLVIEWS_PATH_WRITTEN and the
// others).
thread_local uint8_t t_path = NULLVIEWS_PATH_WRITTEN;

using Counts = std::array<uint64_t, REASONS>;

struct Totals {
    // Entries, and stage binds with at least one, by why.
    Counts entries{};
    Counts binds{};
    // Entries by program (stage and hash), by why; since the last line.
    std::map<std::string, Counts> programs;
    // Lines logged in full, in all and per program (since the start).
    uint64_t logged = 0;
    std::map<std::string, uint64_t> logged_by;
};

std::mutex g_totals_lock;
Totals g_totals;
// g_totals of buffer views.
std::mutex g_buffer_totals_lock;
Totals g_buffer_totals;
// Entries read raw through a structured view (NULLVIEWS_MISMATCH), by
// program, and root views made null, by program and why; since the last
// line.
std::mutex g_mismatch_lock;
std::map<std::string, uint64_t> g_mismatch;
std::mutex g_roots_lock;
std::map<std::string, Counts> g_roots;
// Stage binds counted, for the line's denominator.
std::atomic<uint64_t> g_binds{0};

size_t why_index(uint8_t why) { return std::min<size_t>(why, REASONS - 1); }

uint64_t sum(const Counts& n) {
    uint64_t s = 0;
    for (uint64_t v : n) s += v;
    return s;
}

std::string program_of(std::string_view stage, std::string_view hash) { return std::format("{} {}", stage, hash); }

std::string by_why(const Counts& n, double per) {
    std::string out;
    for (size_t i = 1; i < REASONS; i++) {
        if (n[i] == 0) continue;
        if (!out.empty()) out += ", ";
        out += std::format("{} {:.1f}", NAMES[i], double(n[i]) / per);
    }
    return out;
}

// Most first, then by name.
template <typename V>
void sort_programs(std::vector<std::pair<std::string, V>>& v) {
    std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) {
        uint64_t sa, sb;
        if constexpr (std::is_same_v<V, uint64_t>) {
            sa = a.second;
            sb = b.second;
        } else {
            sa = sum(a.second);
            sb = sum(b.second);
        }
        return sa != sb ? sa > sb : a.first < b.first;
    });
}

// u32 words as the lines print a list of them.
std::string words_debug(const uint32_t* w, size_t n) {
    std::string out = "[";
    for (size_t i = 0; i < n; i++) {
        if (i) out += ", ";
        out += std::to_string(w[i]);
    }
    out += "]";
    return out;
}

}  // namespace

void nullviews_made(uint8_t why) { t_made = why; }

void nullviews_made_null(uint8_t why) {
    t_made = why;
    size_t path = std::min<size_t>(t_path, PATHS - 1);
    g_made_null[path][why_index(why)].fetch_add(1, RELAXED);
}

void nullviews_path(uint8_t path) { t_path = path; }

void nullviews_clear() { t_made = 0; }

uint8_t nullviews_last() { return t_made; }

std::string_view nullviews_name(uint8_t why) { return why < REASONS ? NAMES[why] : "an unknown reason"; }

void nullviews_begin() {
    t_stage.clear();
    t_buffer_stage.clear();
    t_mismatch_stage = 0;
}

void nullviews_note(uint8_t why, uint8_t slot, uint32_t offset, const vicious_gpu_view_words& view) {
    if (why == NULLVIEWS_MISMATCH) {
        t_mismatch_stage += 1;
        return;
    }
    if (why >= NULLVIEWS_BUF_FIRST) {
        t_buffer_stage.push_back(why);
        return;
    }
    // A placed texture's shader view only.
    if (why == 0 || view.kind != VICIOUS_GPU_VIEW_PLACED || view.unordered != 0 || !view.resource || !view.desc ||
        view.resource[0] == 1)
        return;
    if (t_stage.size() < 64) {
        Seen s{why, slot, offset, {}, {}};
        std::copy_n(view.resource, 14, s.resource.begin());
        std::copy_n(view.desc, 16, s.desc.begin());
        t_stage.push_back(s);
    }
}

void nullviews_root_made(std::string_view stage, std::string_view hash) {
    uint8_t why = t_made;
    if (why < NULLVIEWS_BUF_FIRST) return;
    std::lock_guard g(g_roots_lock);
    g_roots[program_of(stage, hash)][why_index(why)] += 1;
}

void nullviews_end(std::string_view stage, std::string_view hash) {
    g_binds.fetch_add(1, RELAXED);
    uint64_t mismatched = std::exchange(t_mismatch_stage, 0);
    if (mismatched > 0) {
        std::lock_guard g(g_mismatch_lock);
        g_mismatch[program_of(stage, hash)] += mismatched;
    }
    std::vector<uint8_t> buffers = std::exchange(t_buffer_stage, {});
    if (!buffers.empty()) {
        std::lock_guard g(g_buffer_totals_lock);
        Totals& t = g_buffer_totals;
        Counts& counts = t.programs[program_of(stage, hash)];
        std::array<bool, REASONS> any{};
        for (uint8_t w : buffers) {
            size_t why = why_index(w);
            counts[why] += 1;
            t.entries[why] += 1;
            any[why] = true;
        }
        for (size_t why = 0; why < REASONS; why++) t.binds[why] += any[why] ? 1 : 0;
    }
    std::vector<Seen> seen = std::exchange(t_stage, {});
    if (seen.empty()) return;
    constexpr uint64_t LOGGED = 64;
    constexpr uint64_t LOGGED_EACH = 3;
    std::string program = program_of(stage, hash);
    for (const Seen& s : seen) diag::flicker_empty(program, s.slot, s.offset);
    std::lock_guard g(g_totals_lock);
    Totals& t = g_totals;
    std::array<bool, REASONS> any{};
    Counts& counts = t.programs[program];
    for (const Seen& s : seen) {
        size_t why = why_index(s.why);
        counts[why] += 1;
        any[why] = true;
    }
    for (const Seen& s : seen) {
        size_t why = why_index(s.why);
        t.entries[why] += 1;
        uint64_t& each = t.logged_by[program];
        if (t.logged < LOGGED && each < LOGGED_EACH) {
            t.logged += 1;
            each += 1;
            logf(Level::Warn, TARGET,
                 "placed texture view: a draw reads one made null program={} root={} offset={} why={} address={:#x} "
                 "view={} resource={}",
                 program, s.slot, s.offset, views_quoted(NAMES[why]),
                 uint64_t(s.desc[10]) | (uint64_t(s.desc[11]) << 32), words_debug(s.desc.data(), 10),
                 words_debug(s.resource.data(), 14));
        }
    }
    for (size_t why = 0; why < REASONS; why++) t.binds[why] += any[why] ? 1 : 0;
}

void nullviews_line(double frames) {
    double binds = double(g_binds.exchange(0, RELAXED)) / frames;
    auto take = [](std::mutex& lock, Totals& totals) {
        std::lock_guard g(lock);
        std::tuple<Counts, Counts, std::vector<std::pair<std::string, Counts>>> out{
            std::exchange(totals.entries, {}), std::exchange(totals.binds, {}), {}};
        std::map<std::string, Counts> programs = std::exchange(totals.programs, {});
        std::get<2>(out).assign(std::make_move_iterator(programs.begin()), std::make_move_iterator(programs.end()));
        return out;
    };
    auto top_of = [&](const std::vector<std::pair<std::string, Counts>>& programs) {
        std::string out;
        for (size_t i = 0; i < programs.size() && i < 16; i++) {
            if (i) out += "; ";
            out += std::format("{}: {}", programs[i].first, by_why(programs[i].second, frames));
        }
        return out;
    };
    {
        auto [entries, stage_binds, programs] = take(g_totals_lock, g_totals);
        sort_programs(programs);
        logf(Level::Debug, TARGET,
             "  placed texture views draws read as null, per frame ({:.0f} stage binds): entries by why [{}]; stage "
             "binds with one, by why [{}]; by program, most first ({} programs) [{}]",
             binds, by_why(entries, frames), by_why(stage_binds, frames), programs.size(), top_of(programs));
    }
    {
        auto [entries, stage_binds, programs] = take(g_buffer_totals_lock, g_buffer_totals);
        sort_programs(programs);
        std::array<double, 3> made{};
        for (size_t i = 0; i < 3; i++) made[i] = double(g_buffer_made[i].exchange(0, RELAXED)) / frames;
        logf(Level::Debug, TARGET,
             "  buffer views stages read as null, per frame: entries by why [{}]; stage binds with one, by why [{}]; "
             "by program, most first ({} programs) [{}]; typed views not on an element of their copy made on a buffer "
             "on its grid {:.1f} ({:.1f} of 12-byte elements), typeless typed views made as their float format {:.1f}",
             by_why(entries, frames), by_why(stage_binds, frames), programs.size(), top_of(programs),
             made[NULLVIEWS_MADE_ON_GRID], made[NULLVIEWS_MADE_ON_GRID_12], made[NULLVIEWS_MADE_AS_FLOAT]);
    }
    {
        std::vector<std::pair<std::string, uint64_t>> mismatched;
        {
            std::lock_guard g(g_mismatch_lock);
            std::map<std::string, uint64_t> m = std::exchange(g_mismatch, {});
            mismatched.assign(std::make_move_iterator(m.begin()), std::make_move_iterator(m.end()));
        }
        sort_programs(mismatched);
        uint64_t entries = 0;
        for (const auto& m : mismatched) entries += m.second;
        std::string top;
        for (size_t i = 0; i < mismatched.size() && i < 16; i++) {
            if (i) top += "; ";
            top += std::format("{}: {:.1f}", mismatched[i].first, double(mismatched[i].second) / frames);
        }
        logf(Level::Debug, TARGET,
             "  buffer views stages read raw through a structured view not on 16 bytes, per frame: entries {:.1f}; by "
             "program, most first ({} programs) [{}]",
             double(entries) / frames, mismatched.size(), top);
    }
    auto how = [&](size_t unordered) {
        std::string out;
        for (size_t i = 0; i < NULLVIEWS_HOWS; i++) {
            if (i) out += ", ";
            out += std::format("{} {:.1f}", HOW_NAMES[i], double(g_buffer_how[unordered][i].exchange(0, RELAXED)) / frames);
        }
        return out;
    };
    std::string shader = how(0);
    std::string unordered = how(1);
    std::string nulls;
    for (size_t p = 0; p < PATHS; p++) {
        Counts n{};
        for (size_t i = 0; i < REASONS; i++) n[i] = g_made_null[p][i].exchange(0, RELAXED);
        if (p) nulls += "; ";
        nulls += std::format("{} [{}]", PATH_NAMES[p], by_why(n, frames));
    }
    std::vector<std::pair<std::string, Counts>> roots;
    {
        std::lock_guard g(g_roots_lock);
        std::map<std::string, Counts> m = std::exchange(g_roots, {});
        roots.assign(std::make_move_iterator(m.begin()), std::make_move_iterator(m.end()));
    }
    sort_programs(roots);
    logf(Level::Debug, TARGET,
         "  buffer views made per frame, by how: shader views [{}]; unordered access views [{}]; made null, by path "
         "and why: {}; root views made null, by program ({} programs) [{}]",
         shader, unordered, nulls, roots.size(), top_of(roots));
}

uint64_t nullviews_buffer_how(bool unordered, size_t how, uint64_t n) {
    return g_buffer_how[unordered ? 1 : 0][std::min<size_t>(how, NULLVIEWS_HOWS - 1)].fetch_add(n, RELAXED);
}

uint64_t nullviews_buffer_made(size_t i, uint64_t n) { return g_buffer_made[std::min<size_t>(i, 2)].fetch_add(n, RELAXED); }

}  // namespace vicious::gpu::resource

#endif  // VICIOUS_DIAGNOSTICS

// ---------------------------------------------------------------- the C exports

using namespace vicious::gpu::resource;

namespace {

[[maybe_unused]] std::string_view text_of(const uint8_t* p, size_t n) {
    return p ? std::string_view(reinterpret_cast<const char*>(p), n) : std::string_view();
}

}  // namespace

extern "C" {

#ifdef VICIOUS_DIAGNOSTICS

void vicious_gpu_nullviews_line(double frames) { nullviews_line(frames); }

#endif  // VICIOUS_DIAGNOSTICS

}  // extern "C"
